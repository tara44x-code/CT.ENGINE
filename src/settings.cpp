// CT.ENGINE - settings
#include "settings.h"

#include "winutil.h"

#include <cstdio>

static std::wstring IniPath() { return ExeDir() + L"\\CT.ENGINE.ini"; }

static int GetInt(const wchar_t* key, int def) {
    return (int)GetPrivateProfileIntW(L"settings", key, def, IniPath().c_str());
}
static std::string GetStr(const wchar_t* sec, const wchar_t* key) {
    wchar_t buf[1024] = {0};
    GetPrivateProfileStringW(sec, key, L"", buf, 1024, IniPath().c_str());
    return ToUtf8(buf);
}
static void PutInt(const wchar_t* key, int v) {
    WritePrivateProfileStringW(L"settings", key, std::to_wstring(v).c_str(), IniPath().c_str());
}
static void PutStr(const wchar_t* sec, const wchar_t* key, const std::string& v) {
    WritePrivateProfileStringW(sec, key, ToWide(v).c_str(), IniPath().c_str());
}

void Settings::Load() {
    theme = GetInt(L"theme", 0) & 3;
    bubbleSize = GetInt(L"bubble_size", 60);
    if (bubbleSize < 40 || bubbleSize > 96) bubbleSize = 60;
    bubbleOpacity = GetInt(L"bubble_opacity", 100);
    if (bubbleOpacity < 30 || bubbleOpacity > 100) bubbleOpacity = 100;
    autoUpdate = GetInt(L"auto_update", 1) != 0;
    startWithWindows = GetInt(L"start_with_windows", 0) != 0;
    notify = GetInt(L"notify", 1) != 0;
    panelTopmost = GetInt(L"panel_topmost", 1) != 0;
    arabic = GetInt(L"arabic", 1) != 0;
    showTray = GetInt(L"show_tray", RunningUnderWine() ? 0 : 1) != 0;
    builtinBrowser = GetInt(L"builtin_browser", RunningUnderWine() ? 1 : 0) != 0;
    focusMini = GetInt(L"focus_mini", RunningUnderWine() ? 1 : 0) != 0;
    lastBrowseDir = GetStr(L"settings", L"last_browse_dir");
    renderer = GetInt(L"renderer", 0);
    if (renderer < 0 || renderer > 2) renderer = 0;
    toggleVk = GetInt(L"toggle_vk", 0x2D);
    toggleMods = GetInt(L"toggle_mods", 0) & 7;
    if (toggleVk <= 0 || toggleVk > 0xFE) { toggleVk = 0x2D; toggleMods = 0; }
    panelX = GetInt(L"panel_x", -1);
    panelY = GetInt(L"panel_y", -1);
    bubbleX = GetInt(L"bubble_x", -1);
    bubbleY = GetInt(L"bubble_y", -1);
    lastProcess = GetStr(L"settings", L"last_process");
    lastCt = GetStr(L"settings", L"last_ct");
    library.clear();
    int n = (int)GetPrivateProfileIntW(L"library", L"count", 0, IniPath().c_str());
    for (int i = 0; i < n && i < 50; i++) {
        LibraryGame g;
        g.path = GetStr(L"library", (L"game" + std::to_wstring(i)).c_str());
        g.ct = GetStr(L"library", (L"ct" + std::to_wstring(i)).c_str());
        if (!g.path.empty()) library.push_back(g);
    }
}

void Settings::Save() const {
    PutInt(L"theme", theme);
    PutInt(L"bubble_size", bubbleSize);
    PutInt(L"bubble_opacity", bubbleOpacity);
    PutInt(L"auto_update", autoUpdate);
    PutInt(L"start_with_windows", startWithWindows);
    PutInt(L"notify", notify);
    PutInt(L"panel_topmost", panelTopmost);
    PutInt(L"arabic", arabic);
    PutInt(L"show_tray", showTray);
    PutInt(L"renderer", renderer);
    PutInt(L"builtin_browser", builtinBrowser);
    PutInt(L"focus_mini", focusMini);
    PutStr(L"settings", L"last_browse_dir", lastBrowseDir);
    PutInt(L"toggle_vk", toggleVk);
    PutInt(L"toggle_mods", toggleMods);
    PutInt(L"panel_x", panelX);
    PutInt(L"panel_y", panelY);
    PutInt(L"bubble_x", bubbleX);
    PutInt(L"bubble_y", bubbleY);
    PutStr(L"settings", L"last_process", lastProcess);
    PutStr(L"settings", L"last_ct", lastCt);
    WritePrivateProfileStringW(L"library", nullptr, nullptr, IniPath().c_str());  // rewrite the whole list
    PutStr(L"library", L"count", std::to_string(library.size()));
    for (size_t i = 0; i < library.size(); i++) {
        PutStr(L"library", (L"game" + std::to_wstring(i)).c_str(), library[i].path);
        PutStr(L"library", (L"ct" + std::to_wstring(i)).c_str(), library[i].ct);
    }
}

std::string Settings::ProfileFor(const std::string& exe) const {
    return exe.empty() ? std::string() : GetStr(L"profiles", ToWide(LowerAscii(exe)).c_str());
}

void Settings::SetProfile(const std::string& exe, const std::string& ctPath) const {
    if (!exe.empty()) PutStr(L"profiles", ToWide(LowerAscii(exe)).c_str(), ctPath);
}

static std::wstring KeyId(const std::string& ctName, const std::string& entryKey) {
    std::wstring k = ToWide(LowerAscii(ctName) + "|" + entryKey);
    for (auto& c : k)
        if (c == L'=' || c == L'[' || c == L']' || c == L';') c = L'_';
    return k;
}

bool Settings::LoadEntryKey(const std::string& ctName, const std::string& entryKey, int& vk, int& mods) const {
    std::string v = GetStr(L"keys", KeyId(ctName, entryKey).c_str());
    int m = 0, k = 0;
    if (v.empty() || sscanf(v.c_str(), "%d:%d", &m, &k) != 2) return false;
    mods = m & 7;
    vk = k;
    return true;
}

void Settings::SaveEntryKey(const std::string& ctName, const std::string& entryKey, int vk, int mods) const {
    PutStr(L"keys", KeyId(ctName, entryKey).c_str(), std::to_string(mods) + ":" + std::to_string(vk));
}

bool RunningUnderWine() {
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    return nt && GetProcAddress(nt, "wine_get_version") != nullptr;
}

void ApplyStartWithWindows(bool on) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return;
    if (on) {
        wchar_t path[MAX_PATH];
        DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
        std::wstring v = L"\"" + std::wstring(path, n) + L"\" --tray";
        RegSetValueExW(k, L"CT.ENGINE", 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(k, L"CT.ENGINE");
    }
    RegCloseKey(k);
}
