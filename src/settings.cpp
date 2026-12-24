// CT.ENGINE - settings
#include "settings.h"

#include "winutil.h"

#include <cstdio>
#include <cstdlib>

// The INI must be UTF-16 (with a BOM): without it Windows' profile functions store text in the ANSI code page,
// and Arabic names, folders and cheat names come back as "????". An older ANSI file is converted once.
void MakeIniUnicode(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    std::string old;
    if (f != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER sz = {};
        if (GetFileSizeEx(f, &sz) && sz.QuadPart > 0 && sz.QuadPart < (16 << 20)) {
            old.resize((size_t)sz.QuadPart);
            DWORD rd = 0;
            if (!ReadFile(f, &old[0], (DWORD)old.size(), &rd, nullptr)) rd = 0;
            old.resize(rd);
        }
        CloseHandle(f);
        if (old.size() >= 2 && (unsigned char)old[0] == 0xFF && (unsigned char)old[1] == 0xFE) return;  // already Unicode
    }
    std::wstring text;
    if (old.size() >= 3 && (unsigned char)old[0] == 0xEF && (unsigned char)old[1] == 0xBB && (unsigned char)old[2] == 0xBF) {
        text = ToWide(old.substr(3));  // UTF-8 (some Wine setups)
    } else if (!old.empty()) {
        // UTF-8 without a BOM if it decodes as such, otherwise the ANSI code page it was written in
        int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, old.data(), (int)old.size(), nullptr, 0);
        UINT cp = n > 0 ? CP_UTF8 : CP_ACP;
        n = MultiByteToWideChar(cp, 0, old.data(), (int)old.size(), nullptr, 0);
        text.resize((size_t)n);
        MultiByteToWideChar(cp, 0, old.data(), (int)old.size(), &text[0], n);
    }
    std::wstring tmp = path + L".tmp";
    HANDLE w = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (w == INVALID_HANDLE_VALUE) return;
    DWORD wr = 0;
    const unsigned char bom[2] = {0xFF, 0xFE};
    bool ok = WriteFile(w, bom, 2, &wr, nullptr) && (text.empty() || WriteFile(w, text.data(), (DWORD)(text.size() * sizeof(wchar_t)), &wr, nullptr));
    CloseHandle(w);
    if (ok) MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    else DeleteFileW(tmp.c_str());
}

static std::wstring IniPath() {
    static std::wstring path;
    if (path.empty()) {
        path = ExeDir() + L"\\\\CT.ENGINE.ini";
        MakeIniUnicode(path);
    }
    return path;
}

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
    textSize = std::min(2, std::max(0, GetInt(L"text_size", 1)));
    bubbleSize = GetInt(L"bubble_size", 60);
    if (bubbleSize < 40 || bubbleSize > 96) bubbleSize = 60;
    bubbleOpacity = GetInt(L"bubble_opacity", 100);
    if (bubbleOpacity < 30 || bubbleOpacity > 100) bubbleOpacity = 100;
    autoUpdate = GetInt(L"auto_update", 1) != 0;
    autoInstall = GetInt(L"auto_install", 0) != 0;
    codeRefresh = GetInt(L"code_refresh", RunningUnderBox64() ? 1 : 0) != 0;
    autoReport = GetInt(L"auto_report", 1) != 0;
    trainerMute = GetInt(L"trainer_mute", RunningUnderBox64() ? 1 : 0) != 0;
    startWithWindows = GetInt(L"start_with_windows", 0) != 0;
    notify = GetInt(L"notify", 1) != 0;
    panelTopmost = GetInt(L"panel_topmost", 1) != 0;
    arabic = GetInt(L"arabic", 1) != 0;
    showTray = GetInt(L"show_tray", RunningUnderWine() ? 0 : 1) != 0;
    builtinBrowser = GetInt(L"builtin_browser", RunningUnderWine() ? 1 : 0) != 0;
    focusMini = GetInt(L"focus_mini", RunningUnderWine() ? 1 : 0) != 0;
    trainerDelay = GetInt(L"trainer_delay", 50);
    if (trainerDelay < 10 || trainerDelay > 180) trainerDelay = 50;
    trainerGap = GetInt(L"trainer_gap", 5);
    if (trainerGap < 1 || trainerGap > 15) trainerGap = 5;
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
    PutInt(L"text_size", textSize);
    PutInt(L"bubble_size", bubbleSize);
    PutInt(L"bubble_opacity", bubbleOpacity);
    PutInt(L"auto_update", autoUpdate);
    PutInt(L"auto_install", autoInstall);
    PutInt(L"code_refresh", codeRefresh);
    PutInt(L"auto_report", autoReport);
    PutInt(L"trainer_mute", trainerMute);
    PutInt(L"start_with_windows", startWithWindows);
    PutInt(L"notify", notify);
    PutInt(L"panel_topmost", panelTopmost);
    PutInt(L"arabic", arabic);
    PutInt(L"show_tray", showTray);
    PutInt(L"renderer", renderer);
    PutInt(L"builtin_browser", builtinBrowser);
    PutInt(L"focus_mini", focusMini);
    PutInt(L"trainer_delay", trainerDelay);
    PutInt(L"trainer_gap", trainerGap);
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

bool Settings::LoadArmed(const std::string& ctName, const std::string& entryKey, std::string& value) const {
    std::string v = GetStr(L"armed", KeyId(ctName, entryKey).c_str());
    if (v.size() < 2 || v[0] != '1' || v[1] != '|') return false;
    value = v.substr(2);
    return true;
}

void Settings::SaveArmed(const std::string& ctName, const std::string& entryKey, bool on, const std::string& value) const {
    if (on) PutStr(L"armed", KeyId(ctName, entryKey).c_str(), "1|" + value);
    else WritePrivateProfileStringW(L"armed", KeyId(ctName, entryKey).c_str(), nullptr, IniPath().c_str());
}

static std::wstring TrainerSection(const std::string& game) { return L"trainer " + ToWide(LowerAscii(game.empty() ? "global" : game)); }

bool Settings::LoadTrainer(const std::string& game, Trainer& t) const {
    std::wstring sec = TrainerSection(game);
    t = Trainer();
    t.path = GetStr(sec.c_str(), L"path");
    if (t.path.empty()) return false;
    t.autoStart = GetStr(sec.c_str(), L"auto_start") != "0";
    t.autoSeq = GetStr(sec.c_str(), L"auto_seq") != "0";
    t.screenKeys = GetStr(sec.c_str(), L"screen_keys") != "0";
    int n = atoi(GetStr(sec.c_str(), L"count").c_str());
    for (int i = 0; i < n && i < 64; i++) {
        TrainerKey k;
        k.name = GetStr(sec.c_str(), (L"name" + std::to_wstring(i)).c_str());
        if (k.name.find_first_not_of("? ") == std::string::npos)  // lost to an old ANSI settings file ("????")
            k.name = std::string(arabic ? "تفعيل " : "Cheat ") + std::to_string(i + 1);
        int a = 0, m = 0, v = 0, tr = 0;
        sscanf(GetStr(sec.c_str(), (L"key" + std::to_wstring(i)).c_str()).c_str(), "%d:%d:%d:%d", &m, &v, &a, &tr);
        k.trigger = tr;
        k.mods = m & 7;
        k.vk = v;
        k.autoPress = a != 0;
        t.keys.push_back(k);
    }
    return true;
}

void Settings::SaveTrainer(const std::string& game, const Trainer& t) const {
    std::wstring sec = TrainerSection(game);
    WritePrivateProfileStringW(sec.c_str(), nullptr, nullptr, IniPath().c_str());
    if (t.path.empty()) return;
    PutStr(sec.c_str(), L"path", t.path);
    PutStr(sec.c_str(), L"auto_start", t.autoStart ? "1" : "0");
    PutStr(sec.c_str(), L"auto_seq", t.autoSeq ? "1" : "0");
    PutStr(sec.c_str(), L"screen_keys", t.screenKeys ? "1" : "0");
    PutStr(sec.c_str(), L"count", std::to_string(t.keys.size()));
    for (size_t i = 0; i < t.keys.size(); i++) {
        PutStr(sec.c_str(), (L"name" + std::to_wstring(i)).c_str(), t.keys[i].name);
        PutStr(sec.c_str(), (L"key" + std::to_wstring(i)).c_str(),
               std::to_string(t.keys[i].mods) + ":" + std::to_string(t.keys[i].vk) + ":" + (t.keys[i].autoPress ? "1" : "0") + ":" +
                   std::to_string(t.keys[i].trigger));
    }
}

bool RunningUnderWine() {
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    return nt && GetProcAddress(nt, "wine_get_version") != nullptr;
}

// Box64 (Winlator, GameNative, GameHub on Android): x86 code is translated, so trainer patches need the code
// refresh, and the sound output may belong to one program. On a Linux PC Wine runs the code directly.
bool RunningUnderBox64() {
    if (!RunningUnderWine()) return false;
    wchar_t v[8];
    return GetEnvironmentVariableW(L"BOX64_DYNAREC", v, 8) > 0 || GetEnvironmentVariableW(L"BOX64_LD_LIBRARY_PATH", v, 8) > 0 ||
           GetEnvironmentVariableW(L"BOX64_RCFILE", v, 8) > 0 || GetEnvironmentVariableW(L"BOX86_DYNAREC", v, 8) > 0;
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

std::vector<std::pair<uint32_t, uint32_t>> Settings::LoadCodeSites(const std::string& game) const {
    std::vector<std::pair<uint32_t, uint32_t>> out;
    std::wstring sec = L"codesites " + ToWide(game);
    int n = atoi(GetStr(sec.c_str(), L"count").c_str());
    for (int i = 0; i < n && i < 64; i++) {
        unsigned r = 0, l = 0;
        if (sscanf(GetStr(sec.c_str(), (L"s" + std::to_wstring(i)).c_str()).c_str(), "%x:%u", &r, &l) == 2 && l) out.push_back({r, l});
    }
    return out;
}

void Settings::SaveCodeSites(const std::string& game, const std::vector<std::pair<uint32_t, uint32_t>>& s) const {
    std::wstring sec = L"codesites " + ToWide(game);
    PutStr(sec.c_str(), L"count", std::to_string(s.size()));
    for (size_t i = 0; i < s.size(); i++) {
        char b[40];
        snprintf(b, sizeof(b), "%X:%u", s[i].first, s[i].second);
        PutStr(sec.c_str(), (L"s" + std::to_wstring(i)).c_str(), b);
    }
}
