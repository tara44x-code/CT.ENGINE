// CT.ENGINE - watches the game's own code around trainer presses.
// A trainer that "beeps but does nothing" either never wrote into this game, or wrote into code that an
// emulator (Box64 in Winlator) already translated and keeps running from its translated copy. The watch
// tells the two apart, and Touch makes the game rewrite the changed bytes itself so Box64 notices them.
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

// portable: byte ranges where a and b differ (ranges closer than 8 bytes are merged), at most maxOut
void DiffBytes(const uint8_t* a, const uint8_t* b, size_t n, uint64_t base, std::vector<CodeChange>& out, size_t maxOut = 256);
std::string DescribeChange(const CodeChange& c, uint64_t moduleBase);  // "exe+0x1234 (5 bytes) E8 12.. -> E9 00.."

class Process;
class CodeWatch {
public:
    // copies the executable sections of the game's main module (the baseline)
    bool Snapshot(Process& p, std::string& err);
    // compares with the baseline; the new bytes become the baseline
    bool Diff(Process& p, std::vector<CodeChange>& out, std::string& err);
    bool Has() const { return !secs_.empty(); }
    void Clear() { secs_.clear(); pid_ = 0; }
    unsigned long Pid() const { return pid_; }
    uint64_t Base() const { return base_; }
    size_t Bytes() const;
    bool FindPadding(size_t need, uint64_t& addr) const;  // a run of 0xCC filler between functions (tests)

private:
    struct Sec {
        uint64_t addr = 0;
        std::vector<uint8_t> data;
    };
    bool ReadSections(Process& p, std::vector<Sec>& out, std::string& err);
    unsigned long pid_ = 0;
    uint64_t base_ = 0;
    std::vector<Sec> secs_;
};

// makes the game itself write each changed byte back (same value): an emulator that translated that code
// sees a write to it and throws its old translation away. ok=false with err if it could not run.
bool TouchCodeFromInside(Process& p, const std::vector<CodeChange>& changes, std::string& err);
