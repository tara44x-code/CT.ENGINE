// CT.ENGINE - settings saved in CT.ENGINE.ini next to the program
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct LibraryGame {
    std::string path;  // game exe
    std::string ct;    // CT table used with it ("" if none yet)
};

struct TrainerKey {
    std::string name;
    int vk = 0, mods = 0;  // the key the trainer listens to
    bool autoPress = false;  // pressed by itself after the game starts
    int trigger = 0;         // on-screen key (Winlator buttons) that presses it: 0 = the usual one, -1 = none
};

struct Trainer {
    std::string path;  // trainer exe ("" = none)
    std::vector<TrainerKey> keys;
    bool autoStart = true;  // start it together with the game
    bool autoSeq = true;    // press the "auto" keys by themselves after the game starts
    bool screenKeys = true; // translate Winlator's on-screen 0-9 / F1-F10 into the trainer's keys
};

struct Settings {
    int theme = 0;            // 0 cyan, 1 pink, 2 green, 3 purple
    int textSize = 1;         // 0 normal, 1 large, 2 larger
    int bubbleSize = 60;      // px
    int bubbleOpacity = 100;  // %
    bool autoUpdate = true;
    bool autoInstall = false;    // download and install a new version without asking
    bool codeRefresh = false;    // after a trainer press, let the game rewrite changed code (Box64 in Winlator)
    bool autoReport = true;
    bool trainerMute = false;    // start the trainer with Wine's sound drivers off, so it cannot take the game's sound      // keep "CT error.txt" up to date by itself while a game runs
    bool startWithWindows = false;
    bool notify = true;
    bool panelTopmost = true;
    bool arabic = true;
    bool showTray = true;     // icon next to the clock (Windows only; Android has no tray)
    int renderer = 0;         // 0 auto (OpenGL under Wine/Winlator, DirectX 11 on Windows), 1 DirectX 11, 2 OpenGL
    bool builtinBrowser = true;
    bool focusMini = true;
    int trainerDelay = 50;       // seconds after the game starts before the "auto" trainer keys are pressed
    int trainerGap = 5;          // seconds between two of those presses (one press per key)       // the mini panel takes touch/mouse focus and gives it back to the game (Winlator)  // CT.ENGINE's own file browser (Windows' dialogs are unreliable inside Winlator)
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
    // cheats switched on before the game starts: applied automatically, remembered per CT file
    // trainer remembered per game (by game exe name; "global" when no game is known)
    bool LoadTrainer(const std::string& game, Trainer& t) const;
    void SaveTrainer(const std::string& game, const Trainer& t) const;
    // places in a game's code that its trainer patches (learned by the code watch), "rva:len"
    std::vector<std::pair<uint32_t, uint32_t>> LoadCodeSites(const std::string& game) const;
    void SaveCodeSites(const std::string& game, const std::vector<std::pair<uint32_t, uint32_t>>& s) const;
    bool LoadArmed(const std::string& ctName, const std::string& entryKey, std::string& value) const;
    void SaveArmed(const std::string& ctName, const std::string& entryKey, bool on, const std::string& value) const;
};

void ApplyStartWithWindows(bool on);
bool RunningUnderWine();  // Winlator, GameHub and other Wine-based launchers
bool RunningUnderBox64(); // Wine on Android (Box64): code refresh and trainer mute are on by default
void MakeIniUnicode(const std::wstring& path);  // the settings file as UTF-16, converting an old one
