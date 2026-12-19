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
                char b[96];
                snprintf(b, sizeof(b), "launched game closed by itself, exit code %lu (0x%lX)", code, code);
                PlatformLog(b);
                Toast(settings.arabic ? "اللعبة انسدت بعد التشغيل. شغّلها من GameHub أو Winlator واختارها من البرامج الشغالة"
                                      : "The game closed right after starting. Start it from GameHub or Winlator, then pick it from running programs");
                toastUntil = PlatformTime() + 9.0;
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
    return browserOpen || showFolderPick || showProcessPicker || editIndex >= 0 || captureTarget != -2 || !history.empty();
}

void App::GoBack() {
    if (captureTarget != -2) { captureTarget = -2; return; }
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
