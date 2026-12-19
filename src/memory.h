// CT.ENGINE - process attach, memory read/write and value scanner (Windows)
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "cttable.h"

struct ProcessInfo {
    unsigned long pid = 0;
    std::string exe;  // UTF-8
};

std::vector<ProcessInfo> ListProcesses();
unsigned long FindProcessByName(const std::string& exe);  // case-insensitive, 0 if none

class Process {
public:
    ~Process() { Detach(); }
    bool Attach(unsigned long pid, std::string& err);
    void Detach();
    bool Attached() const { return handle_ != nullptr; }
    bool Alive() const;
    bool Is64() const { return is64_; }
    unsigned long Pid() const { return pid_; }
    const std::string& Exe() const { return exe_; }

    bool Read(uint64_t addr, void* out, size_t size) const;
    bool Write(uint64_t addr, const void* data, size_t size) const;
    bool ReadPointer(uint64_t addr, uint64_t& out) const;
    bool ModuleBase(const std::string& name, uint64_t& base);

    AddressResolver Resolver();

    // value helpers (text <-> bytes) for CT entry types
    bool ReadValueText(uint64_t addr, VarType t, bool hex, std::string& out) const;
    bool WriteValueText(uint64_t addr, VarType t, bool hex, const std::string& text) const;

    void* NativeHandle() const { return handle_; }

private:
    void* handle_ = nullptr;
    unsigned long pid_ = 0;
    bool is64_ = true;
    std::string exe_;
    std::vector<std::pair<std::string, uint64_t>> modules_;  // lower-case name -> base, cached
    void LoadModules();
};

bool ValueToBytes(VarType t, bool hex, const std::string& text, uint8_t out[8]);
std::string BytesToValue(VarType t, bool hex, const uint8_t* in);

// ---- memory scanner ---------------------------------------------------------
enum class ScanType { Int32, Float, Int64, Double, Byte, Int16 };
enum class NextMode { Exact, Increased, Decreased, Changed, Unchanged };

class Scanner {
public:
    ~Scanner() { Wait(); }
    void FirstScan(Process* p, ScanType t, const std::string& value);
    void NextScan(NextMode mode, const std::string& value);
    void Reset();
    bool Busy() const { return busy_; }
    float Progress() const { return progress_; }
    size_t Count();
    ScanType Type() const { return type_; }
    bool HasResults() const { return hasResults_; }
    std::vector<uint64_t> Results(size_t max);
    std::string Error();
    void Wait();

    static int TypeSize(ScanType t);
    static VarType ToVarType(ScanType t);

    static const size_t kMaxResults = 4000000;

private:
    void RunFirst(std::string value);
    void RunNext(NextMode mode, std::string value);
    bool Matches(const uint8_t* cur, const uint8_t* prev, NextMode mode, const uint8_t* target, bool rounded) const;

    Process* proc_ = nullptr;
    ScanType type_ = ScanType::Int32;
    std::thread worker_;
    std::atomic<bool> busy_{false};
    std::atomic<float> progress_{0};
    std::mutex mu_;
    std::vector<uint64_t> addrs_;
    std::vector<uint8_t> values_;  // previous values, TypeSize each
    std::string error_;
    bool hasResults_ = false;
};
