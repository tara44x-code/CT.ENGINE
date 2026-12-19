// CT.ENGINE - settings saved in CT.ENGINE.ini next to the program
#pragma once
#include <string>
#include <vector>

struct LibraryGame {
    std::string path;  // game exe
    std::string ct;    // CT table used with it ("" if none yet)
};

struct Settings {
    int theme = 0;            // 0 cyan, 1 pink, 2 green, 3 purple
    int bubbleSize = 60;      // px
    int bubbleOpacity = 100;  // %
    bool autoUpdate = true;
    bool startWithWindows = false;
    bool notify = true;
    bool panelTopmost = true;
    bool arabic = true;
    bool showTray = true;     // icon next to the clock (Windows only; Android has no tray)
    int renderer = 0;         // 0 auto (OpenGL under Wine/Winlator, DirectX 11 on Windows), 1 DirectX 11, 2 OpenGL
    bool builtinBrowser = true;
    bool focusMini = true;       // the mini panel takes touch/mouse focus and gives it back to the game (Winlator)  // CT.ENGINE's own file browser (Windows' dialogs are unreliable inside Winlator)
    std::string lastBrowseDir;
    int toggleVk = 0x2D;      // key that opens/closes the panel (default Insert)
    int toggleMods = 0;       // 1 Alt, 2 Ctrl, 4 Shift
    int panelX = -1, panelY = -1;
    int bubbleX = -1, bubbleY = -1;
    std::string lastProcess;  // exe name to auto-attach
    std::string lastCt;       // last loaded table
    std::vector<LibraryGame> library;  // games started from CT.ENGINE, most recent first

    void Load();
    void Save() const;
    std::string ProfileFor(const std::string& exe) const;  // CT path remembered for this game
    void SetProfile(const std::string& exe, const std::string& ctPath) const;
    // cheat keys chosen by the user, remembered per CT file and entry. returns false if none saved
    bool LoadEntryKey(const std::string& ctName, const std::string& entryKey, int& vk, int& mods) const;
    void SaveEntryKey(const std::string& ctName, const std::string& entryKey, int vk, int mods) const;
};

void ApplyStartWithWindows(bool on);
bool RunningUnderWine();  // Winlator, GameHub and other Wine-based launchers
