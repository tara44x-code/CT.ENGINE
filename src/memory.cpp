// CT.ENGINE - process attach, memory read/write and value scanner (Windows)
#include "memory.h"

#include "winutil.h"
#include <tlhelp32.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

std::vector<ProcessInfo> ListProcesses() {
    std::vector<ProcessInfo> out;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    DWORD self = GetCurrentProcessId();
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID == 0 || pe.th32ProcessID == self) continue;
            out.push_back({pe.th32ProcessID, ToUtf8(pe.szExeFile)});
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    std::sort(out.begin(), out.end(), [](const ProcessInfo& a, const ProcessInfo& b) { return a.pid > b.pid; });
    return out;
}

unsigned long FindProcessByName(const std::string& exe) {
    std::string want = LowerAscii(exe);
    for (auto& p : ListProcesses())
        if (LowerAscii(p.exe) == want) return p.pid;
    return 0;
}

bool Process::Attach(unsigned long pid, std::string& err) {
    Detach();
    HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!h) {
        char b[96];
        snprintf(b, sizeof(b), "OpenProcess failed (error %lu)", GetLastError());
        err = b;
        return false;
    }
    handle_ = h;
    pid_ = pid;
    BOOL wow = FALSE;
    is64_ = true;
#if defined(_WIN64)
    if (IsWow64Process(h, &wow) && wow) is64_ = false;
#else
    is64_ = false;
#endif
    exe_.clear();
    for (auto& p : ListProcesses())
        if (p.pid == pid) { exe_ = p.exe; break; }
    modules_.clear();
    return true;
}

void Process::Detach() {
    if (handle_) CloseHandle((HANDLE)handle_);
    handle_ = nullptr;
    pid_ = 0;
    modules_.clear();
}

bool Process::Alive() const {
    if (!handle_) return false;
    DWORD code = 0;
    return GetExitCodeProcess((HANDLE)handle_, &code) && code == STILL_ACTIVE;
}

bool Process::Read(uint64_t addr, void* out, size_t size) const {
    if (!handle_) return false;
    SIZE_T got = 0;
    return ReadProcessMemory((HANDLE)handle_, (LPCVOID)(uintptr_t)addr, out, size, &got) && got == size;
}

bool Process::Write(uint64_t addr, const void* data, size_t size) const {
    if (!handle_) return false;
    SIZE_T done = 0;
    if (WriteProcessMemory((HANDLE)handle_, (LPVOID)(uintptr_t)addr, data, size, &done) && done == size) return true;
    // read-only page (e.g. code or .rdata): temporarily make it writable
    DWORD old = 0;
    if (!VirtualProtectEx((HANDLE)handle_, (LPVOID)(uintptr_t)addr, size, PAGE_EXECUTE_READWRITE, &old)) return false;
    BOOL ok = WriteProcessMemory((HANDLE)handle_, (LPVOID)(uintptr_t)addr, data, size, &done);
    DWORD tmp;
    VirtualProtectEx((HANDLE)handle_, (LPVOID)(uintptr_t)addr, size, old, &tmp);
    return ok && done == size;
}

bool Process::ReadPointer(uint64_t addr, uint64_t& out) const {
    if (is64_) return Read(addr, &out, 8);
    uint32_t v = 0;
    if (!Read(addr, &v, 4)) return false;
    out = v;
    return true;
}

void Process::LoadModules() {
    modules_.clear();
    HANDLE snap = INVALID_HANDLE_VALUE;
    for (int tries = 0; tries < 5; tries++) {  // ERROR_BAD_LENGTH can happen while the game loads modules
        snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid_);
        if (snap != INVALID_HANDLE_VALUE || GetLastError() != ERROR_BAD_LENGTH) break;
        Sleep(20);
    }
    if (snap == INVALID_HANDLE_VALUE) return;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    if (Module32FirstW(snap, &me)) {
        do {
            modules_.push_back({LowerAscii(ToUtf8(me.szModule)), (uint64_t)(uintptr_t)me.modBaseAddr});
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
}

bool Process::ModuleBase(const std::string& name, uint64_t& base) {
    std::string want = LowerAscii(name);
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1 || modules_.empty()) LoadModules();
        for (auto& m : modules_)
            if (m.first == want) { base = m.second; return true; }
    }
    return false;
}

AddressResolver Process::Resolver() {
    AddressResolver r;
    r.moduleBase = [this](const std::string& m, uint64_t& b) { return ModuleBase(m, b); };
    r.readPointer = [this](uint64_t a, uint64_t& v) { return ReadPointer(a, v); };
    return r;
}

bool ValueToBytes(VarType t, bool hex, const std::string& text, uint8_t out[8]) {
    memset(out, 0, 8);
    std::string s = text;
    s.erase(std::remove(s.begin(), s.end(), ','), s.end());
    s.erase(std::remove(s.begin(), s.end(), ' '), s.end());
    if (s.empty()) return false;
    char* end = nullptr;
    switch (t) {
        case VarType::Float: {
            float f = strtof(s.c_str(), &end);
            if (*end) return false;
            memcpy(out, &f, 4);
            return true;
        }
        case VarType::Double: {
            double d = strtod(s.c_str(), &end);
            if (*end) return false;
            memcpy(out, &d, 8);
            return true;
        }
        case VarType::Byte:
        case VarType::Bytes2:
        case VarType::Bytes4:
        case VarType::Bytes8: {
            long long v;
            if (hex) v = (long long)strtoull(s.c_str(), &end, 16);
            else if (s[0] == '-') v = strtoll(s.c_str(), &end, 10);
            else v = (long long)strtoull(s.c_str(), &end, 10);
            if (*end) return false;
            memcpy(out, &v, 8);  // little-endian: low bytes first
            return true;
        }
        default: return false;
    }
}

std::string BytesToValue(VarType t, bool hex, const uint8_t* in) {
    char b[64];
    switch (t) {
        case VarType::Float: { float f; memcpy(&f, in, 4); snprintf(b, sizeof(b), "%.3f", f); break; }
        case VarType::Double: { double d; memcpy(&d, in, 8); snprintf(b, sizeof(b), "%.4f", d); break; }
        case VarType::Byte: snprintf(b, sizeof(b), hex ? "%X" : "%u", (unsigned)in[0]); break;
        case VarType::Bytes2: { int16_t v; memcpy(&v, in, 2); if (hex) snprintf(b, sizeof(b), "%X", (unsigned)(uint16_t)v); else snprintf(b, sizeof(b), "%d", (int)v); break; }
        case VarType::Bytes4: { int32_t v; memcpy(&v, in, 4); if (hex) snprintf(b, sizeof(b), "%X", (unsigned)v); else snprintf(b, sizeof(b), "%d", (int)v); break; }
        case VarType::Bytes8: { long long v; memcpy(&v, in, 8); if (hex) snprintf(b, sizeof(b), "%llX", (unsigned long long)v); else snprintf(b, sizeof(b), "%lld", v); break; }
        default: return "?";
    }
    std::string s = b;
    if (t == VarType::Float || t == VarType::Double) {  // trim trailing zeros
        while (s.size() > 1 && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    return s;
}

bool Process::ReadValueText(uint64_t addr, VarType t, bool hex, std::string& out) const {
    int n = VarTypeSize(t);
    if (n <= 0) return false;
    uint8_t buf[8] = {0};
    if (!Read(addr, buf, (size_t)n)) return false;
    out = BytesToValue(t, hex, buf);
    return true;
}

bool Process::WriteValueText(uint64_t addr, VarType t, bool hex, const std::string& text) const {
    int n = VarTypeSize(t);
    uint8_t buf[8];
    if (n <= 0 || !ValueToBytes(t, hex, text, buf)) return false;
    return Write(addr, buf, (size_t)n);
}

// ---- scanner ------------------------------------------------------------------
int Scanner::TypeSize(ScanType t) {
    switch (t) {
        case ScanType::Byte: return 1;
        case ScanType::Int16: return 2;
        case ScanType::Int32: case ScanType::Float: return 4;
        default: return 8;
    }
}

VarType Scanner::ToVarType(ScanType t) {
    switch (t) {
        case ScanType::Byte: return VarType::Byte;
        case ScanType::Int16: return VarType::Bytes2;
        case ScanType::Int32: return VarType::Bytes4;
        case ScanType::Float: return VarType::Float;
        case ScanType::Int64: return VarType::Bytes8;
        default: return VarType::Double;
    }
}

void Scanner::Wait() {
    if (worker_.joinable()) worker_.join();
}

void Scanner::Reset() {
    Wait();
    std::lock_guard<std::mutex> l(mu_);
    addrs_.clear();
    addrs_.shrink_to_fit();
    values_.clear();
    values_.shrink_to_fit();
    hasResults_ = false;
    error_.clear();
    progress_ = 0;
}

size_t Scanner::Count() {
    std::lock_guard<std::mutex> l(mu_);
    return addrs_.size();
}

std::vector<uint64_t> Scanner::Results(size_t max) {
    std::lock_guard<std::mutex> l(mu_);
    return std::vector<uint64_t>(addrs_.begin(), addrs_.begin() + std::min(max, addrs_.size()));
}

std::string Scanner::Error() {
    std::lock_guard<std::mutex> l(mu_);
    return error_;
}

void Scanner::FirstScan(Process* p, ScanType t, const std::string& value) {
    if (busy_) return;
    Wait();
    proc_ = p;
    type_ = t;
    busy_ = true;
    progress_ = 0;
    worker_ = std::thread(&Scanner::RunFirst, this, value);
}

void Scanner::NextScan(NextMode mode, const std::string& value) {
    if (busy_ || !hasResults_) return;
    Wait();
    busy_ = true;
    progress_ = 0;
    worker_ = std::thread(&Scanner::RunNext, this, mode, value);
}

static bool IsRounded(const std::string& v) { return v.find('.') == std::string::npos; }

bool Scanner::Matches(const uint8_t* cur, const uint8_t* prev, NextMode mode, const uint8_t* target, bool rounded) const {
    auto num = [this](const uint8_t* b) -> double {
        switch (type_) {
            case ScanType::Byte: return b[0];
            case ScanType::Int16: { int16_t v; memcpy(&v, b, 2); return v; }
            case ScanType::Int32: { int32_t v; memcpy(&v, b, 4); return v; }
            case ScanType::Int64: { long long v; memcpy(&v, b, 8); return (double)v; }
            case ScanType::Float: { float v; memcpy(&v, b, 4); return v; }
            default: { double v; memcpy(&v, b, 8); return v; }
        }
    };
    bool isFloat = type_ == ScanType::Float || type_ == ScanType::Double;
    switch (mode) {
        case NextMode::Exact:
            if (!isFloat) return memcmp(cur, target, (size_t)TypeSize(type_)) == 0;
            {
                double c = num(cur), t = num(target);
                if (std::isnan(c)) return false;
                return rounded ? std::fabs(c - t) < 0.5 : std::fabs(c - t) < 0.0005 * std::max(1.0, std::fabs(t));
            }
        case NextMode::Increased: return num(cur) > num(prev);
        case NextMode::Decreased: return num(cur) < num(prev);
        case NextMode::Changed: return memcmp(cur, prev, (size_t)TypeSize(type_)) != 0;
        case NextMode::Unchanged: return memcmp(cur, prev, (size_t)TypeSize(type_)) == 0;
    }
    return false;
}

void Scanner::RunFirst(std::string value) {
    const int sz = TypeSize(type_);
    const int align = std::min(sz, 4);
    uint8_t target[8];
    std::vector<uint64_t> addrs;
    std::vector<uint8_t> vals;
    std::string err;
    if (!ValueToBytes(ToVarType(type_), false, value, target)) err = "bad value";
    else if (!proc_ || !proc_->Attached()) err = "no process";
    bool rounded = IsRounded(value);

    if (err.empty()) {
        HANDLE h = (HANDLE)proc_->NativeHandle();
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        uint64_t lo = (uint64_t)(uintptr_t)si.lpMinimumApplicationAddress;
        uint64_t hi = proc_->Is64() ? (uint64_t)(uintptr_t)si.lpMaximumApplicationAddress : 0xFFFFFFFFULL;
        // collect regions first so progress is meaningful
        struct Region { uint64_t base, size; };
        std::vector<Region> regions;
        uint64_t total = 0;
        for (uint64_t a = lo; a < hi;) {
            MEMORY_BASIC_INFORMATION mbi;
            if (VirtualQueryEx(h, (LPCVOID)(uintptr_t)a, &mbi, sizeof(mbi)) != sizeof(mbi)) break;
            uint64_t base = (uint64_t)(uintptr_t)mbi.BaseAddress, size = mbi.RegionSize;
            DWORD prot = mbi.Protect;
            bool writable = (prot & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
            if (mbi.State == MEM_COMMIT && writable && !(prot & (PAGE_GUARD | PAGE_NOACCESS)) && mbi.Type != MEM_MAPPED) {
                regions.push_back({base, size});
                total += size;
            }
            if (base + size <= a) break;
            a = base + size;
        }
        std::vector<uint8_t> buf;
        uint64_t done = 0;
        const uint64_t kChunk = 4 << 20;
        for (auto& r : regions) {
            for (uint64_t off = 0; off < r.size && addrs.size() < kMaxResults; off += kChunk) {
                uint64_t len = std::min(kChunk + 8, r.size - off);
                buf.resize((size_t)len);
                SIZE_T got = 0;
                if (!ReadProcessMemory(h, (LPCVOID)(uintptr_t)(r.base + off), buf.data(), (SIZE_T)len, &got) || got < (SIZE_T)sz) continue;
                uint64_t limit = std::min<uint64_t>(got, kChunk + sz - 1);
                for (uint64_t i = 0; i + sz <= limit && i < kChunk; i += align) {
                    if (Matches(&buf[i], nullptr, NextMode::Exact, target, rounded)) {
                        addrs.push_back(r.base + off + i);
                        vals.insert(vals.end(), &buf[i], &buf[i] + sz);
                        if (addrs.size() >= kMaxResults) break;
                    }
                }
                done += std::min(kChunk, r.size - off);
                progress_ = total ? (float)((double)done / (double)total) : 1.0f;
            }
        }
    }
    {
        std::lock_guard<std::mutex> l(mu_);
        addrs_.swap(addrs);
        values_.swap(vals);
        error_ = err;
        hasResults_ = err.empty();
    }
    progress_ = 1;
    busy_ = false;
}

void Scanner::RunNext(NextMode mode, std::string value) {
    const int sz = TypeSize(type_);
    uint8_t target[8] = {0};
    std::string err;
    if (mode == NextMode::Exact && !ValueToBytes(ToVarType(type_), false, value, target)) err = "bad value";
    bool rounded = IsRounded(value);
    std::vector<uint64_t> addrs, oldA;
    std::vector<uint8_t> vals, oldV;
    {
        std::lock_guard<std::mutex> l(mu_);
        oldA = addrs_;
        oldV = values_;
    }
    if (err.empty()) {
        uint8_t cur[8];
        for (size_t i = 0; i < oldA.size(); i++) {
            if (proc_->Read(oldA[i], cur, (size_t)sz) && Matches(cur, &oldV[i * sz], mode, target, rounded)) {
                addrs.push_back(oldA[i]);
                vals.insert(vals.end(), cur, cur + sz);
            }
            if ((i & 4095) == 0) progress_ = (float)i / (float)std::max<size_t>(1, oldA.size());
        }
    }
    {
        std::lock_guard<std::mutex> l(mu_);
        if (err.empty()) {
            addrs_.swap(addrs);
            values_.swap(vals);
        }
        error_ = err;
    }
    progress_ = 1;
    busy_ = false;
}
