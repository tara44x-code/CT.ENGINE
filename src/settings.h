// CT.ENGINE - settings saved in CT.ENGINE.ini next to the program
#pragma once
#include <string>

struct Settings {
    int theme = 0;            // 0 cyan, 1 pink, 2 green, 3 purple
    int bubbleSize = 60;      // px
    int bubbleOpacity = 100;  // %
    bool autoUpdate = true;
    bool startWithWindows = false;
    bool notify = true;
    bool panelTopmost = true;
    bool arabic = true;
    int panelX = -1, panelY = -1;
    int bubbleX = -1, bubbleY = -1;
    std::string lastProcess;  // exe name to auto-attach
    std::string lastCt;       // last loaded table

    void Load();
    void Save() const;
    std::string ProfileFor(const std::string& exe) const;  // CT path remembered for this game
    void SetProfile(const std::string& exe, const std::string& ctPath) const;
};

void ApplyStartWithWindows(bool on);
