// CT.ENGINE - application logic
#include "app.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "arabic.h"

static const int kVkF1 = 0x70;

std::string BaseName(const std::string& p) {
    size_t s = p.find_last_of("\\/");
    return s == std::string::npos ? p : p.substr(s + 1);
}

std::string DirName(const std::string& p) {
    size_t s = p.find_last_of("\\/");
    return s == std::string::npos ? std::string() : p.substr(0, s);
}

std::string LowerAsciiCopy(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

std::vector<std::string> GameExeCandidates(const std::vector<std::string>& exes) {
    static const char* kSkip[] = {"unins", "setup", "install", "redist", "vcredist", "vc_redist", "dxsetup", "directx", "dotnet", "crashhandler",
                                  "crashreport", "crashpad", "bugreport", "errorreport", "ue4prereq", "ueprereq", "prereq", "easyanticheat", "battleye",
                                  "uninstall", "updater", "notification_helper", "cefsharp", "ct.engine", "testgame_helper"};
    std::vector<std::pair<long long, std::string>> keep;
    for (auto& e : exes) {
        std::string n = LowerAsciiCopy(BaseName(e));
        bool skip = false;
        for (const char* k : kSkip) skip |= n.find(k) != std::string::npos;
        if (!skip) keep.push_back({PlatformFileSize(e), e});
    }
    std::sort(keep.begin(), keep.end(), [](const std::pair<long long, std::string>& a, const std::pair<long long, std::string>& b) { return a.first > b.first; });
    std::vector<std::string> out;
    for (auto& k : keep) out.push_back(k.second);
    return out;
}

static std::string EntryKeyId(const CtEntry& e) { return std::to_string(e.id) + ":" + e.description; }

const char* App::Vis(const std::string& logical) {
    auto it = visCache_.find(logical);
    if (it != visCache_.end()) return it->second.c_str();
    if (visCache_.size() > 4000) visCache_.clear();  // values change all the time; keep the cache bounded
    return visCache_.emplace(logical, ArabicVisual(logical)).first->second.c_str();
}

const char* App::Tr(const char* ar, const char* en) { return Vis(settings.arabic ? ar : en); }

void App::Toast(const std::string& text) {
    toast = text;
    toastUntil = PlatformTime() + 2.5;
    if (settings.notify) PlatformNotify(text);
}

bool App::LoadCt(const std::string& path, std::string& err) {
    std::string data;
    if (!PlatformReadFile(path, data)) { err = settings.arabic ? "تعذر فتح الملف" : "Cannot open the file"; return false; }
    return LoadCtText(data, path, err);
}

bool App::LoadCtText(const std::string& xml, const std::string& path, std::string& err) {
    CtTable t;
    if (!LoadCtFromString(xml, t, err)) return false;
    t.path = path;
    t.fileName = BaseName(path);
    // default keys Ctrl+F1..F12; any key the user picked before for this table wins
    int k = 0;
    for (auto& e : t.entries) {
        if (!e.IsValue()) continue;
        if (k < 12) { e.hotkeyVk = kVkF1 + k++; e.hotkeyMods = 2; }
        int vk, mods;
        if (settings.LoadEntryKey(t.fileName, EntryKeyId(e), vk, mods)) { e.hotkeyVk = vk; e.hotkeyMods = mods; }
    }
    table = std::move(t);
    rt.assign(table.entries.size(), EntryRuntime());
    tableLoaded = true;
    settings.lastCt = path;
    if (proc.Attached()) settings.SetProfile(proc.Exe(), path);
    if (!currentGamePath.empty() && !path.empty()) LibraryTouch(currentGamePath, path);
    settingsDirty = hotkeysDirty = true;
    if (!proc.Attached()) TryAutoAttach();
    ResolveAll();
    return true;
}

bool App::AttachPid(unsigned long pid, std::string& err) {
    for (auto& e : table.entries) { e.active = false; e.original.clear(); }
    if (!proc.Attach(pid, err)) return false;
    rt.assign(table.entries.size(), EntryRuntime());
    settings.lastProcess = proc.Exe();
    settingsDirty = true;
    if (!tableLoaded) {
        std::string prof = settings.ProfileFor(proc.Exe()), e2;
        if (!prof.empty()) LoadCt(prof, e2);
    } else if (!table.path.empty()) {
        settings.SetProfile(proc.Exe(), table.path);
    }
    ResolveAll();
    Toast(std::string(settings.arabic ? "تم الاتصال: " : "Attached: ") + proc.Exe());
    return true;
}

void App::TryAutoAttach() {
    if (PlatformTime() - launchTime < 90.0 && !launchDir.empty()) return;  // the launch watcher decides
    lastAutoAttach_ = PlatformTime();
    std::vector<std::string> names;
    if (!table.processHint.empty()) names.push_back(table.processHint);
    if (!settings.lastProcess.empty()) names.push_back(settings.lastProcess);
    for (auto& n : names) {
        unsigned long pid = FindProcessByName(n);
        std::string err;
        if (pid && AttachPid(pid, err)) return;
    }
}

void App::ResolveAll() {
    if (rt.size() != table.entries.size()) rt.assign(table.entries.size(), EntryRuntime());
    if (!proc.Attached()) {
        for (auto& r : rt) r = EntryRuntime();
        return;
    }
    AddressResolver res = proc.Resolver();
    for (size_t i = 0; i < table.entries.size(); i++) {
        const CtEntry& e = table.entries[i];
        EntryRuntime& r = rt[i];
        if (!e.IsValue()) continue;
        r.error.clear();
        r.resolved = ResolveEntry(e, res, r.addr, r.error);
    }
}

void App::Tick() {
    double now = PlatformTime();
    bool watching = now - launchTime < 90.0;  // just launched: follow launchers to the real game
    if (proc.Attached() && !proc.Alive()) {
        proc.Detach();
        for (auto& e : table.entries) e.active = false;
        if (!watching) Toast(settings.arabic ? "اللعبة انغلقت" : "The game closed");
    }
    if (watching) {
        std::string hint = LowerAsciiCopy(table.processHint);
        std::string err;
        if (proc.Attached() && !hint.empty() && LowerAsciiCopy(proc.Exe()) != hint) {
            unsigned long pid = FindProcessByName(table.processHint);  // the table names the real game exe
            if (pid && pid != proc.Pid()) AttachPid(pid, err);
        }
        unsigned long code = 0;
        if (!launchExitReported && !proc.Attached() && launchedPid && now - launchTime > 4.0 && PlatformLaunchExited(launchedPid, code)) {
            // the game we started is gone and nothing from its folder replaced it
            bool replaced = false;
            for (auto& p : ListProcesses()) {
                std::string path = LowerAsciiCopy(PlatformProcessPath(p.pid));
                replaced |= !path.empty() && path.compare(0, launchDir.size(), launchDir) == 0;
            }
            if (!replaced) {
                launchExitReported = true;
                lastLaunchExited = true;
                lastLaunchExit = code;
                char b[96];
                snprintf(b, sizeof(b), "launched game closed by itself, exit code %lu (0x%lX)", code, code);
                PlatformLog(b);
                Toast(settings.arabic ? "اللعبة انسدت بعد التشغيل. شغّلها من GameHub أو Winlator واختارها من البرامج الشغالة"
                                      : "The game closed right after starting. Start it from GameHub or Winlator, then pick it from running programs");
                toastUntil = PlatformTime() + 9.0;
                RunReport(false);  // keep a CT error file with the details
            }
        }
        if (!proc.Attached() && !launchDir.empty() && now - lastAutoAttach_ > 1.0) {
            lastAutoAttach_ = now;
            unsigned long best = 0;
            for (auto& p : ListProcesses()) {  // a process started from the game's folder
                std::string path = LowerAsciiCopy(PlatformProcessPath(p.pid));
                if (path.empty() || path.compare(0, launchDir.size(), launchDir) != 0) continue;
                if (!best || (!hint.empty() && LowerAsciiCopy(p.exe) == hint)) best = p.pid;
            }
            if (best) AttachPid(best, err);
        }
    }
    if (!proc.Attached()) {
        if (PlatformTime() - lastAutoAttach_ > 2.0) TryAutoAttach();
        if (!proc.Attached()) { ResolveAll(); return; }
    }
    ResolveAll();
    for (size_t i = 0; i < table.entries.size(); i++) {
        CtEntry& e = table.entries[i];
        EntryRuntime& r = rt[i];
        if (!e.IsValue() || !r.resolved) { r.current.clear(); continue; }
        if (e.active && !e.value.empty()) proc.WriteValueText(r.addr, e.type, e.showAsHex, e.value);
        if (!proc.ReadValueText(r.addr, e.type, e.showAsHex, r.current)) {
            r.current.clear();
            r.error = "read failed";
        }
    }
}

void App::ToggleEntry(size_t i) {
    if (i >= table.entries.size()) return;
    CtEntry& e = table.entries[i];
    if (!e.IsValue()) return;
    if (!proc.Attached()) {
        Toast(settings.arabic ? "اختر اللعبة أولاً" : "Choose the game first");
        return;
    }
    EntryRuntime& r = rt[i];
    if (!e.active && !r.resolved) {
        Toast(std::string(settings.arabic ? "العنوان غير صالح: " : "Bad address: ") + r.error);
        return;
    }
    e.active = !e.active;
    if (e.active) {
        if (e.original.empty()) e.original = r.current;
        if (e.value.empty()) e.value = r.current;
        proc.WriteValueText(r.addr, e.type, e.showAsHex, e.value);
    }
    Toast(std::string(e.active ? (settings.arabic ? "تم تفعيل: " : "On: ") : (settings.arabic ? "تم إيقاف: " : "Off: ")) + e.description);
}

bool App::SetEntryValue(size_t i, const std::string& text) {
    if (i >= table.entries.size()) return false;
    CtEntry& e = table.entries[i];
    uint8_t tmp[8];
    if (!ValueToBytes(e.type, e.showAsHex, text, tmp)) return false;
    e.value = text;
    if (proc.Attached() && rt[i].resolved) {
        if (e.original.empty()) proc.ReadValueText(rt[i].addr, e.type, e.showAsHex, e.original);
        proc.WriteValueText(rt[i].addr, e.type, e.showAsHex, text);
    }
    return true;
}

void App::AddScanResult(uint64_t addr) {
    if (!tableLoaded) {
        table = CtTable();
        table.fileName = settings.arabic ? "قائمتي" : "My list";
        tableLoaded = true;
    }
    CtEntry e;
    char b[64];
    snprintf(b, sizeof(b), "%llX", (unsigned long long)addr);
    e.address = b;
    e.description = std::string(settings.arabic ? "عنوان " : "Address ") + b;
    e.type = Scanner::ToVarType(scanner.Type());
    e.typeText = VarTypeName(e.type);
    e.custom = true;
    std::string cur;
    if (proc.ReadValueText(addr, e.type, false, cur)) e.value = cur;
    int used = 0;
    for (auto& x : table.entries)
        if (x.hotkeyVk) used++;
    if (used < 12) {
        for (int k = 0; k < 12; k++) {
            bool taken = false;
            for (auto& x : table.entries) taken |= x.hotkeyVk == kVkF1 + k && x.hotkeyMods == 2;
            if (!taken) { e.hotkeyVk = kVkF1 + k; e.hotkeyMods = 2; break; }
        }
    }
    table.entries.push_back(e);
    table.valueCount++;
    rt.push_back(EntryRuntime());
    hotkeysDirty = true;
    Toast(settings.arabic ? "تمت الإضافة إلى التفعيلات" : "Added to the cheat list");
}

int App::ActiveCount() const {
    int n = 0;
    for (auto& e : table.entries) n += e.active ? 1 : 0;
    return n;
}

void App::SetEntryKey(size_t i, int vk, int mods) {
    if (i >= table.entries.size()) return;
    CtEntry& e = table.entries[i];
    e.hotkeyVk = vk;
    e.hotkeyMods = vk ? mods : 0;
    if (!e.custom) settings.SaveEntryKey(table.fileName, EntryKeyId(e), e.hotkeyVk, e.hotkeyMods);
    hotkeysDirty = true;
}

bool App::OnKeyCaptured(int vk, int mods) {
    const int kEsc = 0x1B, kBack = 0x08, kDel = 0x2E;
    bool ar = settings.arabic;
    int target = captureTarget;
    if (target == -2) return false;
    if (vk == kEsc) { captureTarget = -2; return true; }
    if (target >= (int)table.entries.size()) { captureTarget = -2; return true; }
    if (vk == kBack || vk == kDel) {
        if (target >= 0) {
            SetEntryKey((size_t)target, 0, 0);
            Toast(ar ? "تم حذف الاختصار" : "Shortcut removed");
        }
        captureTarget = -2;
        return true;
    }
    if (target >= 0 && vk == settings.toggleVk && mods == settings.toggleMods) {
        Toast(ar ? "هذا زر فتح اللوحة، اختر غيره" : "That key opens the panel, pick another");
        return true;
    }
    std::string name = HotkeyName(vk, mods);
    if (target == -1) {
        for (size_t i = 0; i < table.entries.size(); i++)  // a cheat using this key gives it up
            if (table.entries[i].hotkeyVk == vk && table.entries[i].hotkeyMods == mods) SetEntryKey(i, 0, 0);
        settings.toggleVk = vk;
        settings.toggleMods = mods;
        settingsDirty = hotkeysDirty = true;
        Toast(std::string(ar ? "زر فتح اللوحة: " : "Panel key: ") + name);
    } else {
        for (size_t i = 0; i < table.entries.size(); i++)
            if ((int)i != target && table.entries[i].hotkeyVk == vk && table.entries[i].hotkeyMods == mods) SetEntryKey(i, 0, 0);
        SetEntryKey((size_t)target, vk, mods);
        Toast(std::string(ar ? "الاختصار: " : "Shortcut: ") + name);
    }
    captureTarget = -2;
    return true;
}

int App::RestoreAll() {
    int n = 0;
    ResolveAll();
    for (size_t i = 0; i < table.entries.size(); i++) {
        CtEntry& e = table.entries[i];
        e.active = false;
        if (e.original.empty()) continue;
        if (proc.Attached() && rt[i].resolved && proc.WriteValueText(rt[i].addr, e.type, e.showAsHex, e.original)) n++;
        e.original.clear();
    }
    Toast(settings.arabic ? (n ? "رجعت القيم الأصلية وانطفت كل التفعيلات" : "انطفت كل التفعيلات") : (n ? "Original values restored, all cheats off" : "All cheats off"));
    return n;
}

bool App::ExportCt(const std::string& path, std::string& err) {
    if (!tableLoaded || table.entries.empty()) { err = settings.arabic ? "ماكو تفعيلات للتصدير" : "Nothing to export"; return false; }
    CtTable copy = table;
    for (auto& e : copy.entries)  // the export keeps the values you set
        if (e.IsValue() && e.value.empty()) e.value = rt.size() == table.entries.size() ? rt[&e - &copy.entries[0]].current : "";
    if (!PlatformWriteFile(path, SaveCtToString(copy))) { err = settings.arabic ? "تعذر حفظ الملف" : "Cannot save the file"; return false; }
    return true;
}

// ---- games ---------------------------------------------------------------------------------
std::string App::FindCtFor(const std::string& exePath) {
    std::string low = LowerAsciiCopy(exePath);
    for (auto& g : settings.library)
        if (LowerAsciiCopy(g.path) == low && !g.ct.empty() && PlatformFileExists(g.ct)) return g.ct;
    std::string prof = settings.ProfileFor(BaseName(exePath));
    if (!prof.empty() && PlatformFileExists(prof)) return prof;
    std::vector<std::string> cts = PlatformListFiles(DirName(exePath), ".ct", 1);
    std::string stem = LowerAsciiCopy(BaseName(exePath));
    if (stem.size() > 4) stem = stem.substr(0, stem.size() - 4);
    for (auto& c : cts) {  // same name as the game first
        std::string n = LowerAsciiCopy(BaseName(c));
        if (n.size() > 3 && n.substr(0, n.size() - 3) == stem) return c;
    }
    return cts.empty() ? std::string() : cts[0];
}

void App::LibraryTouch(const std::string& exePath, const std::string& ctPath) {
    std::string low = LowerAsciiCopy(exePath);
    LibraryGame g{exePath, ctPath};
    for (size_t i = 0; i < settings.library.size(); i++)
        if (LowerAsciiCopy(settings.library[i].path) == low) {
            if (g.ct.empty()) g.ct = settings.library[i].ct;
            settings.library.erase(settings.library.begin() + (long)i);
            break;
        }
    settings.library.insert(settings.library.begin(), g);
    if (settings.library.size() > 30) settings.library.resize(30);
    settingsDirty = true;
}

void App::LibraryRemove(size_t i) {
    if (i >= settings.library.size()) return;
    settings.library.erase(settings.library.begin() + (long)i);
    settingsDirty = true;
}

bool App::LaunchGame(const std::string& exePath, std::string& err) {
    bool ar = settings.arabic;
    if (!PlatformFileExists(exePath)) { err = ar ? "ملف اللعبة مو موجود" : "The game file is missing"; return false; }
    currentGamePath = exePath;
    std::string ct = FindCtFor(exePath), e2;
    if (!ct.empty() && ct != table.path) LoadCt(ct, e2);
    unsigned long pid = 0;
    if (!PlatformLaunch(exePath, pid, err)) return false;
    launchedPid = pid;
    launchExitReported = false;
    launchDir = LowerAsciiCopy(DirName(exePath));
    launchTime = PlatformTime();
    lastAutoAttach_ = launchTime;
    std::string aerr;
    for (int i = 0; i < 20 && !proc.Attached(); i++) {  // the process exists right away; give it a moment
        if (AttachPid(pid, aerr)) break;
        PlatformSleep(50);
    }
    LibraryTouch(exePath, tableLoaded ? table.path : std::string());
    GoTo(Screen::Cheats);
    std::string name = BaseName(exePath);
    Toast(std::string(ar ? "تم تشغيل " : "Started ") + name + (tableLoaded ? "" : (ar ? "  ·  استدعِ ملف CT" : "  ·  load a CT file")));
    return true;
}

void App::PickGameExe() {
    if (settings.builtinBrowser) { OpenBrowser(BrowseMode::GameExe); return; }
    std::string path, err;
    if (!PlatformPickExe(path)) return;
    if (!LaunchGame(path, err)) Toast(err);
}

void App::PickGameFolder() {
    if (settings.builtinBrowser) { OpenBrowser(BrowseMode::GameFolder); return; }
    std::string dir;
    if (PlatformPickFolder(dir)) GameFolderChosen(dir);
}

void App::LoadCtDialog() {
    if (settings.builtinBrowser) { OpenBrowser(BrowseMode::OpenCt); return; }
    std::string path, err;
    if (!PlatformOpenCtDialog(path)) return;
    if (LoadCt(path, err)) Toast(std::string(settings.arabic ? "تم تحميل " : "Loaded ") + table.fileName);
    else Toast(std::string(settings.arabic ? "خطأ في الملف: " : "File error: ") + err);
}

static std::string ExportName(const CtTable& t) {
    std::string name = t.fileName.empty() ? "CT.ENGINE.CT" : t.fileName;
    std::string low = LowerAsciiCopy(name);
    if (low.size() < 3 || low.substr(low.size() - 3) != ".ct") name += ".CT";
    return name;
}

void App::ExportDialog() {
    if (settings.builtinBrowser) { OpenBrowser(BrowseMode::SaveCt); return; }
    std::string path, err;
    if (!PlatformSaveCtDialog(ExportName(table), path)) return;
    if (ExportCt(path, err)) Toast(std::string(settings.arabic ? "تم الحفظ: " : "Saved: ") + BaseName(path));
    else Toast(err);
}

void App::GameFolderChosen(const std::string& dir) {
    std::vector<std::string> exes = GameExeCandidates(PlatformListFiles(dir, ".exe", 3));
    bool ar = settings.arabic;
    if (exes.empty()) { Toast(ar ? "ما لكيت ملف تشغيل (exe) بهذا المجلد" : "No .exe found in this folder"); return; }
    if (exes.size() == 1) {
        std::string err;
        if (!LaunchGame(exes[0], err)) Toast(err);
        return;
    }
    folderPicked = dir;
    folderExes = exes;
    showFolderPick = true;
    showProcessPicker = false;
}

// ---- file browser ---------------------------------------------------------------------------
void App::OpenBrowser(BrowseMode m) {
    browseMode = m;
    browserOpen = true;
    showProcessPicker = false;
    showFolderPick = false;
    if (m == BrowseMode::SaveCt) snprintf(browserName, sizeof(browserName), "%s", ExportName(table).c_str());
    std::string start = settings.lastBrowseDir;
    if ((m == BrowseMode::OpenCt || m == BrowseMode::SaveCt) && !table.path.empty()) start = DirName(table.path);
    if (start.empty() && !settings.library.empty()) start = DirName(DirName(settings.library[0].path));
    BrowserEnter(start);
}

void App::BrowserEnter(const std::string& dir) {
    std::vector<BrowserItem> items;
    if (dir.empty() || !PlatformListDir(dir, items)) {
        browserDir.clear();
        browserItems = PlatformDrives();
        return;
    }
    const char* ext = browseMode == BrowseMode::GameExe ? ".exe" : (browseMode == BrowseMode::OpenCt || browseMode == BrowseMode::SaveCt) ? ".ct" : nullptr;
    std::vector<BrowserItem> keep;
    for (auto& it : items) {
        if (it.dir) { keep.push_back(it); continue; }
        if (!ext) continue;  // folder mode shows folders only
        std::string low = LowerAsciiCopy(it.name);
        size_t n = strlen(ext);
        if (low.size() > n && low.compare(low.size() - n, n, ext) == 0) keep.push_back(it);
    }
    std::sort(keep.begin(), keep.end(), [](const BrowserItem& a, const BrowserItem& b) {
        if (a.dir != b.dir) return a.dir;
        return LowerAsciiCopy(a.name) < LowerAsciiCopy(b.name);
    });
    browserDir = dir;
    browserItems = keep;
    settings.lastBrowseDir = dir;
    settingsDirty = true;
}

void App::BrowserUp() {
    std::string d = browserDir;
    while (!d.empty() && (d.back() == '\\' || d.back() == '/')) d.pop_back();
    size_t s = d.find_last_of("\\/");
    if (s == std::string::npos) BrowserEnter("");  // "C:" -> drives
    else BrowserEnter(d.substr(0, s + 1 == 3 && d[1] == ':' ? 3 : s));  // keep "C:\" for the root
}

void App::BrowserChoose(const BrowserItem& it) {
    if (it.dir) { BrowserEnter(it.path); return; }
    std::string err;
    switch (browseMode) {
        case BrowseMode::GameExe:
            browserOpen = false;
            if (!LaunchGame(it.path, err)) Toast(err);
            break;
        case BrowseMode::OpenCt:
            browserOpen = false;
            if (LoadCt(it.path, err)) Toast(std::string(settings.arabic ? "تم تحميل " : "Loaded ") + table.fileName);
            else Toast(std::string(settings.arabic ? "خطأ في الملف: " : "File error: ") + err);
            break;
        case BrowseMode::SaveCt:
            snprintf(browserName, sizeof(browserName), "%s", it.name.c_str());  // overwrite this one
            break;
        default: break;
    }
}

void App::BrowserChooseHere() {
    if (browserDir.empty()) return;
    std::string err;
    if (browseMode == BrowseMode::GameFolder) {
        browserOpen = false;
        GameFolderChosen(browserDir);
    } else if (browseMode == BrowseMode::SaveCt) {
        std::string name = browserName;
        if (name.empty()) return;
        std::string low = LowerAsciiCopy(name);
        if (low.size() < 3 || low.substr(low.size() - 3) != ".ct") name += ".CT";
        std::string dir = browserDir;
        if (dir.back() != '\\' && dir.back() != '/') dir += "\\";
        if (ExportCt(dir + name, err)) { browserOpen = false; Toast(std::string(settings.arabic ? "تم الحفظ: " : "Saved: ") + name); }
        else Toast(err);
    }
}

// ---- back button ------------------------------------------------------------------------------
void App::GoTo(Screen s) {
    if (s == screen) return;
    history.push_back(screen);
    if (history.size() > 20) history.erase(history.begin());
    screen = s;
}

bool App::CanGoBack() const {
    return showReport || browserOpen || showFolderPick || showProcessPicker || editIndex >= 0 || captureTarget != -2 || !history.empty();
}

void App::GoBack() {
    if (captureTarget != -2) { captureTarget = -2; return; }
    if (showReport) { showReport = false; return; }
    if (browserOpen) {  // inside the browser, back goes up one folder first
        if (!browserDir.empty()) BrowserUp();
        else browserOpen = false;
        return;
    }
    if (showFolderPick) { showFolderPick = false; return; }
    if (showProcessPicker) { showProcessPicker = false; return; }
    if (editIndex >= 0) { editIndex = -1; return; }
    if (!history.empty()) {
        screen = history.back();
        history.pop_back();
    }
}

// ---- problem analysis -----------------------------------------------------------------------
static std::string ScriptCommands(const std::string& script) {
    // which Auto Assembler features a script uses (tells what CT.ENGINE must support to run it)
    static const char* kCmds[] = {"aobscanmodule", "aobscanregion", "aobscan", "alloc", "dealloc", "label", "registersymbol", "unregistersymbol",
                                  "globalalloc", "createthread", "loadlibrary", "readmem", "{$lua}", "{$asm}", "assert", "define", "db ", "dw ", "dd ", "dq ",
                                  "nop", "jmp", "call", "mov", "movss", "fld", "fstp"};
    std::string low = LowerAsciiCopy(script), out;
    for (const char* c : kCmds)
        if (low.find(c) != std::string::npos) out += std::string(out.empty() ? "" : ", ") + c;
    return out;
}

std::vector<std::string> App::Diagnose() {
    std::vector<std::string> f;
    bool ar = settings.arabic;
    if (lastLaunchExited) {
        char b[200];
        snprintf(b, sizeof(b),
                 ar ? "اللعبة انسدت لحالها بعد ما شغّلها البرنامج (رمز %lu). شغّلها من GameHub أو Winlator واختارها من البرامج الشغالة"
                    : "The game closed by itself after CT.ENGINE started it (code %lu). Start it from GameHub/Winlator and pick it from running programs",
                 lastLaunchExit);
        f.push_back(b);
    }
    if (!proc.Attached())
        f.push_back(ar ? "البرنامج مو متصل بأي لعبة. شغّل اللعبة واضغط اختيار" : "Not attached to any game. Start the game and press Choose");
    if (!tableLoaded)
        f.push_back(ar ? "ماكو ملف CT محمّل" : "No CT file loaded");
    else if (table.valueCount == 0 && table.scriptCount > 0)
        f.push_back(ar ? "كل تفعيلات ملف CT سكربتات Auto Assembler، والبرنامج ما يدعمها بعد. لهذا ماكو شي يتفعل"
                       : "Every cheat in this CT is an Auto Assembler script, which CT.ENGINE does not run yet. That is why nothing turns on");
    else if (table.scriptCount > 0) {
        char b[160];
        snprintf(b, sizeof(b), ar ? "%d من التفعيلات سكربتات Auto Assembler وما تشتغل بعد. الباقي (%d) يشتغل" : "%d cheats are Auto Assembler scripts (not supported yet); the other %d work",
                 table.scriptCount, table.valueCount);
        f.push_back(b);
    }
    if (proc.Attached() && tableLoaded) {
        int bad = 0;
        std::string first;
        for (size_t i = 0; i < table.entries.size() && i < rt.size(); i++)
            if (table.entries[i].IsValue() && !rt[i].resolved) {
                if (!bad) first = table.entries[i].description + ": " + rt[i].error;
                bad++;
            }
        if (bad) {
            char b[300];
            snprintf(b, sizeof(b), ar ? "%d عنوان ما انحسب (مثال: %s). يمكن الجدول لنسخة ثانية من اللعبة" : "%d addresses could not be resolved (e.g. %s). The table may be for another game version", bad,
                     first.c_str());
            f.push_back(b);
        }
        if (!table.processHint.empty() && LowerAsciiCopy(table.processHint) != LowerAsciiCopy(proc.Exe())) {
            f.push_back(std::string(ar ? "ملف CT مكتوب للعبة " : "The CT is written for ") + table.processHint + (ar ? " بس البرنامج متصل ويه " : " but CT.ENGINE is attached to ") + proc.Exe());
        }
    }
    int msg = 0, poll = 0, taps = 0, minis = 0;
    PlatformInputStats(msg, poll, taps, minis);
    if (msg == 0 && poll == 0)
        f.push_back(ar ? "ما وصل أي ضغط للدائرة لحد الآن (اللعبة ماسكة اللمس). استخدم زر الاختصار" : "No press has reached the bubble so far (the game holds input). Use the shortcut key");
    if (f.empty()) f.push_back(ar ? "ما لكيت مشكلة واضحة. أرسل ملف CT error حتى نشوف التفاصيل" : "No obvious problem found. Send the CT error file for details");
    return f;
}

std::string App::BuildReport() {
    std::string r;
    char b[512];
    r += "CT.ENGINE - CT error report\r\n";
    r += "===========================\r\n";
    r += std::string("version ") + CT_VERSION + "\r\n\r\n";
    r += "[findings]\r\n";
    bool ar = settings.arabic;
    settings.arabic = false;  // the analysis in English for the developer
    for (auto& x : Diagnose()) r += "- " + x + "\r\n";
    settings.arabic = ar;
    for (auto& x : Diagnose()) r += "- " + x + "\r\n";
    r += "\r\n[system]\r\n" + PlatformDiagnostics() + "\r\n";

    r += "[game]\r\n";
    snprintf(b, sizeof(b), "attached=%d exe=%s pid=%lu x64=%d alive=%d\r\n", proc.Attached() ? 1 : 0, proc.Exe().c_str(), proc.Pid(), proc.Is64() ? 1 : 0, proc.Alive() ? 1 : 0);
    r += b;
    snprintf(b, sizeof(b), "launched=%s pid=%lu exited=%d exit_code=%lu (0x%lX)\r\n", currentGamePath.c_str(), launchedPid, lastLaunchExited ? 1 : 0, lastLaunchExit, lastLaunchExit);
    r += b;
    r += "\r\n[ct table]\r\n";
    snprintf(b, sizeof(b), "loaded=%d file=%s\r\nprocess_hint=%s values=%d scripts=%d entries=%zu\r\n", tableLoaded ? 1 : 0, table.path.c_str(), table.processHint.c_str(),
             table.valueCount, table.scriptCount, table.entries.size());
    r += b;
    for (size_t i = 0; i < table.entries.size() && i < 200; i++) {
        const CtEntry& e = table.entries[i];
        std::string offs;
        for (auto& o : e.offsets) offs += o + " ";
        snprintf(b, sizeof(b), "#%zu id=%d depth=%d type=%s desc=\"%s\" addr=\"%s\" offsets=[%s]", i, e.id, e.depth, e.typeText.empty() ? VarTypeName(e.type) : e.typeText.c_str(),
                 e.description.c_str(), e.address.c_str(), offs.c_str());
        r += b;
        if (e.IsValue() && i < rt.size()) {
            snprintf(b, sizeof(b), " resolved=%d at=%llX value=%s err=%s active=%d set=%s", rt[i].resolved ? 1 : 0, (unsigned long long)rt[i].addr, rt[i].current.c_str(), rt[i].error.c_str(),
                     e.active ? 1 : 0, e.value.c_str());
            r += b;
        }
        r += "\r\n";
        if (e.type == VarType::Script) {
            r += "   uses: " + ScriptCommands(e.script) + "\r\n";
            std::string sc = e.script.substr(0, 3000);
            r += "   ----- script -----\r\n" + sc + (e.script.size() > 3000 ? "\r\n   ...(cut)" : "") + "\r\n   ------------------\r\n";
        }
    }
    r += "\r\n[running programs]\r\n";
    int n = 0;
    for (auto& p : ListProcesses()) {
        if (n++ > 80) break;
        snprintf(b, sizeof(b), "%6lu  %s  %s\r\n", p.pid, p.exe.c_str(), PlatformProcessPath(p.pid).c_str());
        r += b;
    }
    r += "\r\n[library]\r\n";
    for (auto& g : settings.library) r += g.path + "  |  " + g.ct + "\r\n";
    return r;
}

void App::RunReport() { RunReport(true); }

void App::RunReport(bool show) {
    std::string text = "\xEF\xBB\xBF" + BuildReport();  // UTF-8 mark so phones and Notepad show Arabic
    reportFindings = Diagnose();
    reportPath.clear();
    for (auto& dir : PlatformReportDirs()) {
        std::string path = dir + "\\CT error.txt";
        if (PlatformWriteFile(path, text)) reportPath += (reportPath.empty() ? "" : "\n") + path;
    }
    if (!show) return;
    showReport = true;
    browserOpen = showFolderPick = showProcessPicker = false;
}
