// CT.ENGINE - code watch (Windows): read the game's executable sections; Touch from inside the game
#include <windows.h>

#include <algorithm>
#include <cstring>

#include "codewatch.h"
#include "memory.h"

void Log(const char* fmt, ...);

size_t CodeWatch::Bytes() const {
    size_t n = 0;
    for (auto& s : secs_) n += s.data.size();
    return n;
}

bool CodeWatch::FindPadding(size_t need, uint64_t& addr) const {
    for (int fill : {0xCC, 0x00}) {  // filler between functions, or the unused end of the last code page
        for (auto& s : secs_) {
            size_t run = 0;
            for (size_t i = 0; i < s.data.size(); i++) {
                run = s.data[i] == fill ? run + 1 : 0;
                if (run >= need + 16) { addr = s.addr + i + 1 - run + 8; return true; }  // keep 8 bytes clear on each side
            }
        }
    }
    return false;
}

bool CodeWatch::ReadSections(Process& p, std::vector<Sec>& out, std::string& err) {
    out.clear();
    uint64_t base = 0;
    if (!p.ModuleBase(p.Exe(), base) || !base) { err = "main module not found"; return false; }
    IMAGE_DOS_HEADER dos{};
    if (!p.Read(base, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE) { err = "no MZ header"; return false; }
    DWORD sig = 0;
    IMAGE_FILE_HEADER fh{};
    uint64_t nt = base + (uint32_t)dos.e_lfanew;
    if (!p.Read(nt, &sig, 4) || sig != IMAGE_NT_SIGNATURE || !p.Read(nt + 4, &fh, sizeof(fh))) { err = "no PE header"; return false; }
    uint64_t sh = nt + 4 + sizeof(fh) + fh.SizeOfOptionalHeader;  // same layout for 32-bit and 64-bit games
    size_t total = 0;
    for (unsigned i = 0; i < fh.NumberOfSections && i < 96; i++) {
        IMAGE_SECTION_HEADER s{};
        if (!p.Read(sh + i * sizeof(s), &s, sizeof(s))) break;
        if (!(s.Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        size_t size = std::max<size_t>(s.Misc.VirtualSize, s.SizeOfRawData);
        size = (size + 4095) & ~(size_t)4095;
        if (!size || total + size > (160u << 20)) continue;  // a sane limit for one game's code
        Sec sec;
        sec.addr = base + s.VirtualAddress;
        sec.data.assign(size, 0);
        const size_t chunk = 1 << 20;
        for (size_t off = 0; off < size; off += chunk) {
            size_t n = std::min(chunk, size - off);
            if (p.Read(sec.addr + off, sec.data.data() + off, n)) continue;
            for (size_t pg = 0; pg < n; pg += 4096) p.Read(sec.addr + off + pg, sec.data.data() + off + pg, std::min<size_t>(4096, n - pg));
        }
        total += size;
        out.push_back(std::move(sec));
    }
    base_ = base;
    if (out.empty()) { err = "no executable section"; return false; }
    return true;
}

bool CodeWatch::Snapshot(Process& p, std::string& err) {
    if (!ReadSections(p, secs_, err)) { secs_.clear(); return false; }
    pid_ = p.Pid();
    return true;
}

bool CodeWatch::Diff(Process& p, std::vector<CodeChange>& out, std::string& err) {
    out.clear();
    if (secs_.empty() || pid_ != p.Pid()) { err = "no baseline for this game"; return false; }
    std::vector<Sec> now;
    if (!ReadSections(p, now, err)) return false;
    for (auto& n : now)
        for (auto& o : secs_)
            if (o.addr == n.addr && o.data.size() == n.data.size()) DiffBytes(o.data.data(), n.data.data(), n.data.size(), n.addr, out);
    secs_ = std::move(now);
    return true;
}

// DWORD WINAPI Touch(table): rewrite every byte of each range in place (see tools/stubs/*.asm)
static const unsigned char kTouch64[] = {0x4C, 0x8B, 0x01, 0x4C, 0x8D, 0x49, 0x08, 0x4D, 0x85, 0xC0, 0x74, 0x21, 0x49, 0x8B, 0x11, 0x4D,
                                         0x8B, 0x51, 0x08, 0x4D, 0x85, 0xD2, 0x74, 0x0C, 0x8A, 0x02, 0x88, 0x02, 0x48, 0xFF, 0xC2, 0x49,
                                         0xFF, 0xCA, 0xEB, 0xEF, 0x49, 0x83, 0xC1, 0x10, 0x49, 0xFF, 0xC8, 0xEB, 0xDA, 0x31, 0xC0, 0xC3};
static const unsigned char kTouch32[] = {0x56, 0x57, 0x8B, 0x4C, 0x24, 0x0C, 0x8B, 0x31, 0x8D, 0x79, 0x04, 0x85, 0xF6, 0x74, 0x17,
                                         0x8B, 0x17, 0x8B, 0x4F, 0x04, 0x85, 0xC9, 0x74, 0x08, 0x8A, 0x02, 0x88, 0x02, 0x42, 0x49,
                                         0xEB, 0xF4, 0x83, 0xC7, 0x08, 0x4E, 0xEB, 0xE5, 0x5F, 0x5E, 0x31, 0xC0, 0xC2, 0x04, 0x00};

bool TouchCodeFromInside(Process& p, const std::vector<CodeChange>& changes, std::string& err) {
    if (changes.empty()) return true;
    HANDLE h = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_QUERY_INFORMATION, FALSE, p.Pid());
    if (!h) { err = "OpenProcess " + std::to_string(GetLastError()); return false; }
    bool is64 = p.Is64();
    // table: count, then (addr, len) pairs, in the game's pointer size
    std::vector<uint8_t> table;
    auto put = [&](uint64_t v) {
        if (is64) table.insert(table.end(), (uint8_t*)&v, (uint8_t*)&v + 8);
        else { uint32_t w = (uint32_t)v; table.insert(table.end(), (uint8_t*)&w, (uint8_t*)&w + 4); }
    };
    put(changes.size());
    for (auto& c : changes) { put(c.addr); put(c.len); }
    const unsigned char* code = is64 ? kTouch64 : kTouch32;
    size_t codeLen = is64 ? sizeof(kTouch64) : sizeof(kTouch32);
    size_t size = 256 + table.size();
    void* mem = VirtualAllocEx(h, nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    bool ok = false;
    std::vector<std::pair<uint64_t, DWORD>> prot;  // pages made writable, with their old protection
    if (!mem) err = "VirtualAllocEx " + std::to_string(GetLastError());
    else if (!is64 && (uint64_t)(uintptr_t)mem > 0xFFFFFFF0ull) err = "memory above 4 GB in a 32-bit game";
    else {
        SIZE_T w = 0;
        if (!WriteProcessMemory(h, mem, code, codeLen, &w) || !WriteProcessMemory(h, (uint8_t*)mem + 256, table.data(), table.size(), &w)) {
            err = "WriteProcessMemory " + std::to_string(GetLastError());
        } else {
            for (auto& c : changes) {  // code pages are read+execute: let the game write to them for a moment
                uint64_t a = c.addr & ~4095ull, e = (c.addr + c.len + 4095) & ~4095ull;
                for (uint64_t pg = a; pg < e; pg += 4096) {
                    bool seen = false;
                    for (auto& x : prot) seen = seen || x.first == pg;
                    if (seen) continue;
                    DWORD old = 0;
                    if (VirtualProtectEx(h, (void*)(uintptr_t)pg, 4096, PAGE_EXECUTE_READWRITE, &old)) prot.push_back({pg, old});
                }
            }
            HANDLE t = CreateRemoteThread(h, nullptr, 0, (LPTHREAD_START_ROUTINE)mem, (uint8_t*)mem + 256, 0, nullptr);
            if (!t) err = "CreateRemoteThread " + std::to_string(GetLastError());
            else {
                DWORD wr = WaitForSingleObject(t, 5000), code2 = 1;
                GetExitCodeThread(t, &code2);
                CloseHandle(t);
                if (wr != WAIT_OBJECT_0) err = "the touch did not finish";
                else if (code2 != 0) err = "the touch returned " + std::to_string(code2);
                else ok = true;
            }
            for (auto& x : prot) { DWORD tmp; VirtualProtectEx(h, (void*)(uintptr_t)x.first, 4096, x.second, &tmp); }
        }
    }
    if (mem && ok) VirtualFreeEx(h, mem, 0, MEM_RELEASE);  // if it never finished, leave it: the thread may still run
    CloseHandle(h);
    Log("code touch: %zu ranges, %zu pages, %s %s", changes.size(), prot.size(), ok ? "ok" : "failed", err.c_str());
    return ok;
}
