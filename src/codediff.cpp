// CT.ENGINE - portable part of the code watch: where two copies of the game's code differ
#include <cstdio>
#include <cstring>

#include "codewatch.h"

void DiffBytes(const uint8_t* a, const uint8_t* b, size_t n, uint64_t base, std::vector<CodeChange>& out, size_t maxOut) {
    size_t i = 0;
    while (i < n && out.size() < maxOut) {
        if (a[i] == b[i]) {  // skip equal bytes 8 at a time where possible
            if (i + 8 <= n && *(const uint64_t*)(const void*)(a + i) == *(const uint64_t*)(const void*)(b + i)) i += 8;
            else i++;
            continue;
        }
        size_t s = i, e = i + 1, gap = 0;
        for (size_t j = i + 1; j < n; j++) {
            if (a[j] != b[j]) { e = j + 1; gap = 0; }
            else if (++gap >= 8) break;
        }
        CodeChange c;
        c.addr = base + s;
        c.len = (uint32_t)(e - s);
        for (size_t k = 0; k < 8 && s + k < n; k++) { c.before[k] = a[s + k]; c.after[k] = b[s + k]; }
        out.push_back(c);
        i = e;
    }
}

std::string DescribeChange(const CodeChange& c, uint64_t moduleBase) {
    char b[160];
    int n = snprintf(b, sizeof(b), "exe+0x%llX (%u bytes) ", (unsigned long long)(c.addr - moduleBase), c.len);
    unsigned show = c.len < 8 ? c.len : 8;
    for (unsigned k = 0; k < show && n < 150; k++) n += snprintf(b + n, sizeof(b) - n, "%02X ", c.before[k]);
    n += snprintf(b + n, sizeof(b) - n, "->");
    for (unsigned k = 0; k < show && n < 155; k++) n += snprintf(b + n, sizeof(b) - n, " %02X", c.after[k]);
    return b;
}

// ---- tracker -------------------------------------------------------------------------------------
void CodeReport::Add(const CodeReport& o) {
    lines.insert(lines.end(), o.lines.begin(), o.lines.end());
    learned.insert(learned.end(), o.learned.begin(), o.learned.end());
    changes += o.changes;
    touchOk += o.touchOk;
    touchFail += o.touchFail;
    noChange += o.noChange;
}

size_t CodeTracker::Bytes() const {
    size_t n = 0;
    for (auto& s : secs_) n += s.data.size();
    return n;
}

bool CodeTracker::TakeBaseline(CodeMem& m, std::string& err) {
    secs_.clear();
    watches_.clear();
    if (!m.ReadCode(secs_, base_, err)) { secs_.clear(); return false; }
    return !secs_.empty();
}

bool CodeTracker::FindPadding(size_t need, uint64_t& addr) const {
    for (int fill : {0xCC, 0x00}) {  // filler between functions, or the unused end of the last code page
        for (auto& s : secs_) {
            size_t run = 0;
            for (size_t i = 0; i < s.data.size(); i++) {
                run = s.data[i] == fill ? run + 1 : 0;
                if (run >= need + 16) { addr = s.addr + i + 1 - run + 8; return true; }
            }
        }
    }
    return false;
}

uint8_t* CodeTracker::BaseBytes(uint64_t addr, size_t n) {
    for (auto& s : secs_)
        if (addr >= s.addr && addr + n <= s.addr + s.data.size()) return s.data.data() + (addr - s.addr);
    return nullptr;
}

void CodeTracker::Press(const std::string& key, bool refresh, double now) {
    if (!Ready()) return;
    Watch w;
    w.key = key;
    w.refresh = refresh;
    w.t0 = now;
    watches_.push_back(w);
    lastPoll_ = -1e9;  // look at the known places right away
}

bool CodeTracker::FullDiff(CodeMem& m, std::vector<CodeChange>& out, std::string& err) {
    std::vector<CodeSection> now;
    uint64_t base = 0;
    if (!m.ReadCode(now, base, err)) return false;
    for (auto& n : now)
        for (auto& o : secs_)
            if (o.addr == n.addr && o.data.size() == n.data.size()) DiffBytes(o.data.data(), n.data.data(), n.data.size(), n.addr, out);
    secs_ = std::move(now);
    return true;
}

void CodeTracker::SiteDiff(CodeMem& m, std::vector<CodeChange>& out) {
    for (auto& s : sites_) {
        uint64_t a = base_ + s.rva;
        size_t n = s.len < 64 ? s.len : 64;
        uint8_t* old = BaseBytes(a, n);
        uint8_t cur[64];
        if (!old || !n || !m.Read(a, cur, n)) continue;
        size_t before = out.size();
        DiffBytes(old, cur, n, a, out);
        if (out.size() != before) memcpy(old, cur, n);  // the new bytes become the baseline here too
    }
}

void CodeTracker::Handle(CodeMem& m, Watch& w, std::vector<CodeChange>& ch, CodeReport& out, const char* how) {
    if (ch.empty()) return;
    w.found = true;
    out.changes++;
    size_t bytes = 0;
    for (auto& c : ch) bytes += c.len;
    char b[220];
    snprintf(b, sizeof(b), "code   %s: the trainer changed the game code, %zu places, %zu bytes (%s)", w.key.c_str(), ch.size(), bytes, how);
    out.lines.push_back(b);
    for (size_t i = 0; i < ch.size() && i < 4; i++) out.lines.push_back("         " + DescribeChange(ch[i], base_));
    for (auto& c : ch) {  // remember the place for this game: next time it is caught within 0.4 s
        CodeSite s;
        s.rva = (uint32_t)(c.addr - base_);
        s.len = c.len < 16 ? 16 : c.len;
        bool known = false;
        for (auto& k : sites_) known = known || (s.rva >= k.rva && s.rva < k.rva + k.len);
        if (!known && sites_.size() < 64) { sites_.push_back(s); out.learned.push_back(s); }
    }
    if (w.refresh) {
        std::string err;
        bool ok = m.Touch(ch, err);
        ok ? out.touchOk++ : out.touchFail++;
        snprintf(b, sizeof(b), "code   refresh from inside the game: %s %s", ok ? "done" : "failed", err.c_str());
        out.lines.push_back(b);
    }
}

void CodeTracker::Step(CodeMem& m, double now, CodeReport& out) {
    if (!Ready() || watches_.empty()) return;
    Watch& w = watches_.back();  // changes belong to the newest press
    if (!sites_.empty() && now - lastPoll_ >= kPollEvery) {
        lastPoll_ = now;
        std::vector<CodeChange> ch;
        SiteDiff(m, ch);
        char how[48];
        snprintf(how, sizeof(how), "known place, %.1f s", now - w.t0);
        Handle(m, w, ch, out, how);
    }
    for (size_t i = 0; i < watches_.size();) {
        Watch& x = watches_[i];
        double age = now - x.t0;
        bool last = i + 1 == watches_.size();
        bool due = (!x.scanned && age >= kFirstScan) || (x.scanned && !x.found && age >= kLateScan);
        if (due && last) {  // older presses are covered by the newest one's scans
            std::vector<CodeChange> ch;
            std::string err;
            if (!FullDiff(m, ch, err)) out.lines.push_back("code   " + x.key + ": cannot read the game code (" + err + ")");
            char how[48];
            snprintf(how, sizeof(how), "full scan, %.0f s", age);
            Handle(m, x, ch, out, how);
            bool wasScanned = x.scanned;
            x.scanned = true;
            if (x.found || wasScanned) {
                if (!x.found) {
                    out.noChange++;
                    out.lines.push_back("code   " + x.key + ": no change in the game code (the trainer changed only values, or this option has no code)");
                }
                watches_.erase(watches_.begin() + (long)i);
                continue;
            }
        } else if (!last && age >= kLateScan) {
            watches_.erase(watches_.begin() + (long)i);
            continue;
        }
        i++;
    }
}
