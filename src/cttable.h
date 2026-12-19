// CT.ENGINE - Cheat Engine table (.CT) model, loading and address resolution
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

enum class VarType { Byte, Bytes2, Bytes4, Bytes8, Float, Double, String, Script, Group, Unsupported };

const char* VarTypeName(VarType t);   // English
int VarTypeSize(VarType t);           // 0 if not a plain value

struct CtEntry {
    int id = 0;
    std::string description;
    VarType type = VarType::Unsupported;
    std::string typeText;              // as written in the file
    std::string address;               // address expression
    std::vector<std::string> offsets;  // in file order (first = applied LAST, like Cheat Engine)
    bool showAsHex = false;
    int depth = 0;                     // nesting level (groups)
    std::string script;                // Auto Assembler text (not executed)

    // runtime
    bool active = false;               // frozen
    std::string value;                 // value to freeze / write
    int hotkeyVk = 0;                  // key chosen in CT.ENGINE (0 = none)
    int hotkeyMods = 0;                // 1 Alt, 2 Ctrl, 4 Shift
    bool custom = false;               // added from the memory scanner
    std::string original;              // value before CT.ENGINE first changed it (for "restore")

    bool IsValue() const { return VarTypeSize(type) > 0; }
};

struct CtTable {
    std::string path;
    std::string fileName;
    std::string processHint;  // e.g. "game.exe" guessed from module names in addresses
    std::vector<CtEntry> entries;
    int scriptCount = 0;
    int valueCount = 0;
};

bool LoadCtFromString(const std::string& xml, CtTable& out, std::string& err);
std::string SaveCtToString(const CtTable& t);  // Cheat Engine compatible XML (groups, pointers, values, scripts)

// ---- address expressions ----------------------------------------------------
// Supports: hex numbers, module names ("game.exe" or "\"game.exe\""), + and -,
// and [expr] for a pointer read. Examples: game.exe+1A2B   "UnityPlayer.dll"+10   [game.exe+40]+8
struct AddressResolver {
    std::function<bool(const std::string& module, uint64_t& base)> moduleBase;
    std::function<bool(uint64_t addr, uint64_t& value)> readPointer;  // reads 4 or 8 bytes depending on target
};

bool EvalAddress(const std::string& expr, const AddressResolver& r, uint64_t& out, std::string& err);
bool ResolveEntry(const CtEntry& e, const AddressResolver& r, uint64_t& out, std::string& err);
bool ParseHexOffset(const std::string& s, int64_t& out);
