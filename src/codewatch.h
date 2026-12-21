// CT.ENGINE - watches the game's own code around trainer presses.
// A trainer that "beeps but does nothing" in Winlator has usually patched code that Box64 already translated:
// Box64 keeps running its old translation. The tracker finds what the trainer changed and has the game
// rewrite those bytes itself (Touch), so Box64 sees a write and translates the code again.
// Trainers patch late (they search the game first, slow under Box64), so the tracker keeps watching:
// the places it learned for this game are checked every 0.4 s, the whole code at 8 s and 18 s.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct CodeChange {
    uint64_t addr = 0;
    uint32_t len = 0;
    uint8_t before[8] = {}, after[8] = {};  // first bytes, for the report
};

// byte ranges where a and b differ (ranges closer than 8 bytes are merged), at most maxOut
void DiffBytes(const uint8_t* a, const uint8_t* b, size_t n, uint64_t base, std::vector<CodeChange>& out, size_t maxOut = 256);
std::string DescribeChange(const CodeChange& c, uint64_t moduleBase);  // "exe+0x1234 (5 bytes) E8 12.. -> E9 00.."

struct CodeSection {
    uint64_t addr = 0;
    std::vector<uint8_t> data;
};
struct CodeSite {  // a place a trainer patched in this game, relative to the exe
    uint32_t rva = 0, len = 0;
};

// what the tracker needs from the game (Windows: ReadProcessMemory; tests: a fake)
class CodeMem {
public:
    virtual ~CodeMem() {}
    virtual bool ReadCode(std::vector<CodeSection>& out, uint64_t& base, std::string& err) = 0;  // executable sections of the exe
    virtual bool Read(uint64_t addr, void* buf, size_t n) = 0;
    virtual bool Touch(const std::vector<CodeChange>& ch, std::string& err) = 0;  // rewrite from inside the game
};

struct CodeReport {
    std::vector<std::string> lines;
    std::vector<CodeSite> learned;
    int changes = 0, touchOk = 0, touchFail = 0, noChange = 0;
    void Add(const CodeReport& o);
};

class CodeTracker {
public:
    bool TakeBaseline(CodeMem& m, std::string& err);
    void Reset() { secs_.clear(); watches_.clear(); base_ = 0; }
    bool Ready() const { return !secs_.empty(); }
    void SetSites(const std::vector<CodeSite>& s) { sites_ = s; }
    const std::vector<CodeSite>& Sites() const { return sites_; }
    void Press(const std::string& key, bool refresh, double now);
    void Step(CodeMem& m, double now, CodeReport& out);  // call often (every ~0.2 s)
    bool Watching() const { return !watches_.empty(); }
    size_t Bytes() const;
    uint64_t Base() const { return base_; }
    bool FindPadding(size_t need, uint64_t& addr) const;  // filler bytes in the code (tests)

    static constexpr double kPollEvery = 0.4, kFirstScan = 8.0, kLateScan = 18.0;

private:
    struct Watch {
        std::string key;
        bool refresh = true, found = false, scanned = false;
        double t0 = 0;
    };
    bool FullDiff(CodeMem& m, std::vector<CodeChange>& out, std::string& err);
    void SiteDiff(CodeMem& m, std::vector<CodeChange>& out);
    void Handle(CodeMem& m, Watch& w, std::vector<CodeChange>& ch, CodeReport& out, const char* how);
    uint8_t* BaseBytes(uint64_t addr, size_t n);
    std::vector<CodeSection> secs_;
    uint64_t base_ = 0;
    std::vector<CodeSite> sites_;
    std::vector<Watch> watches_;
    double lastPoll_ = -1e9;
};

// Windows: the tracker on its own thread, so reading the game never stalls the panel or the screen keys
class Process;
class CodeWorker {
public:
    CodeWorker();
    ~CodeWorker();
    void SetGame(unsigned long pid, const std::vector<CodeSite>& sites);  // pid 0: stop
    void Press(const std::string& key, bool refresh);
    bool Poll(CodeReport& out);  // what happened since the last call
    bool Ready() const;
    size_t Bytes() const;
    uint64_t Base() const;
    unsigned long Pid() const;

private:
    struct Impl;
    Impl* d_;
};

// the game's memory as the tracker sees it (Windows)
CodeMem* NewGameCodeMem(Process& p);  // delete when done
// makes the game itself write each changed byte back (same value); used by the Windows CodeMem
bool TouchCodeFromInside(Process& p, const std::vector<CodeChange>& changes, std::string& err);
