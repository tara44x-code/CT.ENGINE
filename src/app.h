// CT.ENGINE - application state and logic shared by the UI, self-test and window code
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "cttable.h"
#include "memory.h"
#include "settings.h"
#include "updater.h"

struct ImFont;

enum class Screen { Cheats, Scanner, Settings };

struct EntryRuntime {
    bool resolved = false;
    uint64_t addr = 0;
    std::string current;  // value read from the game
    std::string error;
};

struct App {
    Settings settings;
    Process proc;
    Scanner scanner;
    Updater updater;
    CtTable table;
    bool tableLoaded = false;
    std::vector<EntryRuntime> rt;

    Screen screen = Screen::Cheats;
    bool showProcessPicker = false;
    std::vector<ProcessInfo> procList;
    char procFilter[64] = {0};
    char scanValue[64] = {0};
    int scanType = 0;  // index into scan type list
    int nextMode = 0;
    int editIndex = -1;  // entry being edited
    char editBuf[64] = {0};

    int captureTarget = -2;  // waiting for a key press: -1 = open/close key, >= 0 = that cheat, -2 = nothing
    const char* rendererName = "";

    std::string toast;
    double toastUntil = 0;

    // window requests, handled by the platform layer
    bool wantBubble = false;  // collapse to the floating bubble
    bool wantExit = false;
    bool settingsDirty = false;
    bool hotkeysDirty = false;

    // resources set by the platform layer
    unsigned long long logoTex = 0;  // ImTextureID
    float logoAspect = 1.0f;
    ImFont* fontRegular = nullptr;
    ImFont* fontBold = nullptr;
    float scale = 1.0f;

    // logic
    bool LoadCt(const std::string& path, std::string& err);
    bool LoadCtText(const std::string& xml, const std::string& path, std::string& err);
    bool AttachPid(unsigned long pid, std::string& err);
    void TryAutoAttach();
    void Tick();  // ~10 times per second: resolve, freeze, refresh values
    void ToggleEntry(size_t i);
    bool SetEntryValue(size_t i, const std::string& text);
    void AddScanResult(uint64_t addr);
    int ActiveCount() const;
    void SetEntryKey(size_t i, int vk, int mods);  // vk 0 clears
    int RestoreAll();                               // turns everything off and writes the original values back
    bool ExportCt(const std::string& path, std::string& err);
    // called by the window code while captureTarget != -2. returns true when the key was used
    bool OnKeyCaptured(int vk, int mods);
    void Toast(const std::string& text);

    // text helpers (cached Arabic shaping)
    const char* Tr(const char* ar, const char* en);    // picks language, returns display text
    const char* Vis(const std::string& logical);      // display text for any string
    bool Rtl() const { return settings.arabic; }

private:
    std::unordered_map<std::string, std::string> visCache_;
    double lastAutoAttach_ = -10;
    void ResolveAll();
};

// ---- implemented by the platform layer (main.cpp) ----
bool PlatformOpenCtDialog(std::string& path);
bool PlatformReadFile(const std::string& path, std::string& out);
bool PlatformSaveCtDialog(const std::string& suggestedName, std::string& path);
bool PlatformWriteFile(const std::string& path, const std::string& data);
void PlatformOpenUrl(const std::string& url);
void PlatformNotify(const std::string& text);
double PlatformTime();
std::string HotkeyName(int vk, int mods);
