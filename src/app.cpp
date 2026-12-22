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
        std::string armedValue;
        if (settings.LoadArmed(t.fileName, EntryKeyId(e), armedValue)) {
            e.active = true;
            if (!armedValue.empty()) e.value = armedValue;
        }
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
    for (auto& e : table.entries) e.original.clear();  // armed cheats stay on and apply to this game
    announceApplied = ArmedCount() > 0;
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
    LoadTrainerForGame();
    if (!trainer.path.empty() && trainer.autoSeq && seqPid != proc.Pid() && (seqTrainerPid == 0 || seqTrainerPid != trainerPid) && (seq == Seq::Idle || seq == Seq::Done || seq == Seq::Stopped) && PlatformTime() - launchTime > 90.0) {
        StartTrainerSequence(settings.trainerDelay);  // game started outside CT.ENGINE: count from now
        seqPid = proc.Pid();
    }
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
    TickUpdate();
    if (now >= trainerCheckAt) {  // a process list once a second, not every frame
        trainerCheckAt = now + 1.0;
        bool run = TrainerRunning();
        if (run != trainerRunningCached) {
            trainerRunningCached = run;
            PlatformLog(run ? "trainer is running" : "trainer is not running");
        }
        TickTrainerGuard(now);
        RebuildTriggers();
    }
    for (int ti; PlatformTakeTrigger(ti);) PressTrainerKeyFrom((size_t)ti, "screen");
    if (trainerStartAt > 0 && now >= trainerStartAt) { trainerStartAt = -1; StartTrainer(); }
    TickCodeWatch(now);
    if (settings.autoReport) {
        if (proc.Attached() && trainerPid && now - lastAutoReport > 60.0 && autoReportAt < 0) ScheduleAutoReport(0);  // every minute while playing
        if (autoReportAt > 0 && now >= autoReportAt) {
            autoReportAt = -1;
            lastAutoReport = now;
            RunReport(false);
            autoReportPath = reportPath;
            PlatformLog("CT error saved by itself: " + reportPath);
            if (!autoReportToldUser && !reportPath.empty()) {
                autoReportToldUser = true;
                Toast(settings.arabic ? "ملف CT error ينحفظ لحاله بالتنزيلات" : "CT error is saved by itself (Downloads)");
            }
        }
    }
    TickTrainerSequence(now);
    bool watching = now - launchTime < 90.0;  // just launched: follow launchers to the real game
    if (proc.Attached() && !proc.Alive()) {
        proc.Detach();  // cheats stay armed for the next start
        if (!watching) Toast(settings.arabic ? "اللعبة انغلقت" : "The game closed");
        if (!trainer.path.empty()) { TrainerEvent("game closed"); ScheduleAutoReport(1.0); }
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
    if (announceApplied) {
        int applied = 0, armed = 0;
        for (size_t i = 0; i < table.entries.size(); i++)
            if (table.entries[i].active && table.entries[i].IsValue()) { armed++; applied += rt[i].resolved ? 1 : 0; }
        if (armed && applied == armed) {
            announceApplied = false;
            char b[96];
            snprintf(b, sizeof(b), settings.arabic ? "تفعّلت %d تفعيلات تلقائياً" : "%d armed cheats switched on", applied);
            Toast(b);
        }
    }
}

void App::ToggleEntry(size_t i) {
    if (i >= table.entries.size()) return;
    CtEntry& e = table.entries[i];
    if (!e.IsValue()) return;
    bool ar = settings.arabic;
    if (!proc.Attached() || !rt[i].resolved) {
        // no game yet (or not readable yet): arm it, it turns on by itself once the game runs
        if (!e.active && e.value.empty()) {  // needs a value to put in
            editIndex = (int)i;
            editArm = true;
            editBuf[0] = 0;
            Toast(ar ? "اكتب القيمة اللي تريدها، وتتفعل أول ما تشتغل اللعبة" : "Type the value you want; it turns on when the game runs");
            return;
        }
        e.active = !e.active;
        SaveArmedState(i);
        Toast(e.active ? std::string(ar ? "جاهزة، تتفعل أول ما تشتغل اللعبة: " : "Armed, turns on when the game runs: ") + e.description
                       : std::string(ar ? "تم إيقاف: " : "Off: ") + e.description);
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
    SaveArmedState(i);
    Toast(std::string(e.active ? (settings.arabic ? "تم تفعيل: " : "On: ") : (settings.arabic ? "تم إيقاف: " : "Off: ")) + e.description);
}

void App::SaveArmedState(size_t i) {
    if (i >= table.entries.size() || table.entries[i].custom) return;
    const CtEntry& e = table.entries[i];
    settings.SaveArmed(table.fileName, EntryKeyId(e), e.active, e.value);
}

int App::ArmedCount() const {
    int n = 0;
    for (auto& e : table.entries) n += e.active && e.IsValue() ? 1 : 0;
    return n;
}

bool App::SetEntryValue(size_t i, const std::string& text) {
    if (i >= table.entries.size()) return false;
    CtEntry& e = table.entries[i];
    uint8_t tmp[8];
    if (!ValueToBytes(e.type, e.showAsHex, text, tmp)) return false;
    e.value = text;
    if (editArm) {  // value typed before the game runs: arm it
        editArm = false;
        e.active = true;
        SaveArmedState(i);
        return true;
    }
    if (e.active) SaveArmedState(i);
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
    keyPickerOpen = false;
    const int kEsc = 0x1B, kBack = 0x08, kDel = 0x2E;
    bool ar = settings.arabic;
    int target = captureTarget;
    if (target == -2) return false;
    if (vk == kEsc) { captureTarget = -2; return true; }
    if (target <= -1000) {  // the on-screen key that presses trainer key ti
        size_t ti = (size_t)(-1000 - target);
        if (ti < trainer.keys.size()) {
            if (vk == kBack || vk == kDel) trainer.keys[ti].trigger = -1;
            else trainer.keys[ti].trigger = vk;  // modifiers are not used for screen keys
            SaveTrainer();
            int t = TriggerOf(ti);
            Toast(std::string(ar ? "زر الشاشة " : "Screen key ") + (t ? HotkeyName(t, 0) : std::string(ar ? "بدون" : "none")));
        }
        captureTarget = -2;
        RebuildTriggers();
        return true;
    }
    if (target <= -100) {  // a trainer button: any key the trainer uses, including its own combos
        size_t ti = (size_t)(-100 - target);
        if (ti < trainer.keys.size()) {
            if (vk == kBack || vk == kDel) trainer.keys[ti].vk = trainer.keys[ti].mods = 0;
            else { trainer.keys[ti].vk = vk; trainer.keys[ti].mods = mods; }
            SaveTrainer();
            Toast(std::string(ar ? "زر التراينر: " : "Trainer key: ") + (trainer.keys[ti].vk ? HotkeyName(vk, mods) : std::string("-")));
        }
        captureTarget = -2;
        return true;
    }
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
        if (e.active) { e.active = false; SaveArmedState(i); }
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
    LoadTrainerForGame();
    // the trainer comes up shortly before the auto presses, when the game has loaded (attached to the real
    // game process, not a launcher or a first instance that restarts itself)
    if (!trainer.path.empty() && trainer.autoStart)
        trainerStartAt = PlatformTime() + (trainer.autoSeq ? std::max(3.0, settings.trainerDelay - 12.0) : 3.0);
    if (!trainer.path.empty() && trainer.autoSeq) { StartTrainerSequence(settings.trainerDelay); seqPid = proc.Pid(); }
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
    const char* ext = (browseMode == BrowseMode::GameExe || browseMode == BrowseMode::TrainerExe) ? ".exe" : (browseMode == BrowseMode::OpenCt || browseMode == BrowseMode::SaveCt) ? ".ct" : nullptr;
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
        case BrowseMode::TrainerExe:
            browserOpen = false;
            SetTrainerPath(it.path);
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
    return keyPickerOpen || showUpdate || showReport || editTrainerKey >= 0 || browserOpen || showFolderPick || showProcessPicker || editIndex >= 0 || captureTarget != -2 || !history.empty();
}

void App::GoBack() {
    if (captureTarget != -2) { captureTarget = -2; keyPickerOpen = false; return; }
    if (showUpdate) { showUpdate = false; return; }
    if (showReport) { showReport = false; return; }
    if (editTrainerKey >= 0) { editTrainerKey = -1; return; }
    if (browserOpen) {  // inside the browser, back goes up one folder first
        if (!browserDir.empty()) BrowserUp();
        else browserOpen = false;
        return;
    }
    if (showFolderPick) { showFolderPick = false; return; }
    if (showProcessPicker) { showProcessPicker = false; return; }
    if (editIndex >= 0) { editIndex = -1; editArm = false; return; }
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
        // Box64 settings that trade safety for speed: name the risky ones when a game crashed under them
        if (RunningUnderBox64()) {
            std::string em = PlatformEmulatorInfo(), risky;
            auto val = [&](const char* name) -> std::string {
                size_t p = em.find(std::string(name) + "=");
                if (p == std::string::npos) return "";
                p += strlen(name) + 1;
                return em.substr(p, em.find_first_of("\r\n", p) - p);
            };
            struct Safe { const char* name; const char* safe; } safe[] = {
                {"BOX64_DYNAREC_X87DOUBLE", "1"}, {"BOX64_DYNAREC_SAFEFLAGS", "2"}, {"BOX64_DYNAREC_CALLRET", "0"},
                {"BOX64_DYNAREC_FASTROUND", "0"}, {"BOX64_DYNAREC_NATIVEFLAGS", "0"}};
            for (auto& x : safe) {
                std::string v = val(x.name);
                if (!v.empty() && v != x.safe) risky += std::string(risky.empty() ? "" : ", ") + (x.name + 14) + "=" + v + " (" + x.safe + ")";
            }
            if (!risky.empty())
                f.push_back((ar ? "إعدادات Box64 سريعة بس مو آمنة، ممكن تطيّح اللعبة: " : "Box64 settings that trade safety for speed and can crash games: ") + risky +
                            (ar ? ". بين القوسين القيمة الآمنة. غيّرها من الحاوية واختصار CT.ENGINE (Box64 Preset)"
                                : ". The safe value is in brackets. Change it in the container and in CT.ENGINE's shortcut (Box64 Preset)"));
        }
        if (lastLaunchExit == 3)  // abort(): the game stopped itself on an error
            f.push_back(ar ? "رمز 3 يعني اللعبة نفسها وقفت من خطأ. شغّلها من Winlator لوحدها بدون البرنامج والتراينر: إذا تطلع هم، السبب إعدادات Box64 (رجّعها Stability) أو ملفات اللعبة"
                           : "Code 3 means the game stopped itself on an error. Start it from Winlator alone, without CT.ENGINE or the trainer: if it closes too, the cause is the Box64 preset (go back to Stability) or the game files");
    }
    if (!trainer.path.empty()) {
        int sent = 0, notRunning = 0;
        for (auto& l : pressLog) {
            if (l.find(" sent=") == std::string::npos) continue;  // events are in the same log
            sent++;
            if (l.find("trainer_running=0") != std::string::npos) notRunning++;
        }
        if (trainerPid && settings.trainerMute && trainerPid != trainerOwnPid)
            f.push_back(ar ? "التراينر مشغّل من برا البرنامج، فخيار «التراينر بدون صوت» ما انطبق عليه. إذا صوت اللعبة راح: سدّه وخلّي البرنامج يشغّله"
                           : "The trainer was started outside CT.ENGINE, so \"trainer without sound\" did not apply. If the game lost its sound, close it and let CT.ENGINE start it");
        if (trainerQuickExits > 0)
            f.push_back(ar ? "التراينر انسد لحاله خلال ثواني من تشغيله. جرّب تشغّله بنفسك بعد ما تدخل اللعبة، أو شوف إذا يحتاج ملفات ناقصة"
                           : "The trainer closed by itself seconds after it started. Try starting it yourself once inside the game, or check for missing files");
        int seen = 0, tr = 0, last = 0;
        bool inst = false;
        PlatformTranslatorStats(seen, tr, last, inst);
        if (!TrainerRunning())
            f.push_back(ar ? "التراينر مو شغال هسه، فالأزرار تروح للعبة مو للتراينر. شغّله من زر تشغيل التراينر"
                           : "The trainer is not running now, so keys go to the game, not to the trainer. Start it with the trainer button");
        if (notRunning)
            f.push_back(ar ? "قسم من الضغطات صارت والتراينر مسدود. هذني ما توصل له" : "Some presses happened while the trainer was closed; those never reached it");
        if (lastLaunchNeededAdmin && !TrainerRunning())
            f.push_back(ar ? "التراينر يحتاج صلاحيات المسؤول (خطأ 740). وافق على نافذة ويندوز «هل تسمح» لمن تطلع، أو شغّل CT.ENGINE كمسؤول (كليك يمين ← تشغيل كمسؤول)"
                           : "The trainer needs administrator rights (error 740). Allow Windows' prompt when it shows, or run CT.ENGINE as administrator (right click > Run as administrator)");
        if (RunningUnderWine() && trainer.screenKeys && inst && seen > 0 && tr == 0)  // Winlator's screen buttons, not a real keyboard
            f.push_back(ar ? "أزرار الشاشة وصلت للبرنامج بس ولا وحدة منها مربوطة بزر تراينر. اربطها من اسم الزر" : "Screen keys reached CT.ENGINE but none is linked to a trainer key");
        if (codeChanges > 0 && !settings.codeRefresh)
            f.push_back(ar ? "التراينر غيّر كود اللعبة. إذا التفعيل ما يبين باللعبة، شغّل «إنعاش كود اللعبة» من قائمة التراينر (مهم بـ Winlator)"
                           : "The trainer changed the game code. If nothing shows in the game, turn on \"refresh game code\" in the trainer list (matters in Winlator)");
        if (codeChanges > 0 && settings.codeRefresh && codeTouchFails > 0)
            f.push_back(ar ? "إنعاش كود اللعبة فشل مرة أو أكثر. التفاصيل بقسم presses تحت" : "Refreshing the game code failed at least once; details under presses below");
        if (codeNoChange > 0 && codeChanges == 0 && notRunning == 0)
            f.push_back(ar ? "التراينر استلم الأزرار بس ما غيّر ولا بايت بكود اللعبة. يا هو يغيّر قيم بس، يا هو مو مربوط بهاي اللعبة (جرب تسده وتفتحه بعد ما تدخل المرحلة)"
                           : "The trainer got the keys but changed no byte of the game code: it either changes values only, or it is not tied to this game (close it and open it again inside a level)");
        if (sent > notRunning && notRunning == 0 && codeChanges == 0 && codeNoChange == 0)
            f.push_back(ar ? "الأزرار وصلت للتراينر وهو شغال. إذا طلع صوت التفعيل بس ما صار شي باللعبة: غالباً نسخة التراينر ما تطابق نسخة اللعبة (ستيم أو غيرها، ورقم التحديث)، أو التفعيل يحتاج تكون داخل المرحلة مو بالقائمة"
                           : "Keys reached the running trainer. If it beeped but nothing changed in the game, the trainer most likely does not match this game version (store and update number), or the cheat needs you inside a level, not in a menu");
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
    r += "\r\n[trainer]\r\n";
    snprintf(b, sizeof(b), "path=%s running=%d mute=%d started_by_us=%d auto_start=%d auto_seq=%d screen_keys=%d seq=%d done=%zu/%zu delay=%d gap=%d\r\n", trainer.path.c_str(), TrainerRunning() ? 1 : 0, settings.trainerMute ? 1 : 0,
             trainerPid && trainerPid == trainerOwnPid ? (trainerOwnMuted ? 2 : 1) : 0, trainer.autoStart ? 1 : 0, trainer.autoSeq ? 1 : 0, trainer.screenKeys ? 1 : 0, (int)seq, seqDone, seqTotal, settings.trainerDelay, settings.trainerGap);
    r += b;
    {
        int seen = 0, tr = 0, last = 0;
        bool inst = false;
        PlatformTranslatorStats(seen, tr, last, inst);
        snprintf(b, sizeof(b), "screen keys: hook=%d keys_seen=%d translated=%d last_key=%s\r\n", inst ? 1 : 0, seen, tr, last ? HotkeyName(last, 0).c_str() : "-");
        r += b;
    }
    for (size_t i = 0; i < trainer.keys.size(); i++) {
        const TrainerKey& k = trainer.keys[i];
        int t = TriggerOf(i);
        snprintf(b, sizeof(b), "  key%zu %-12s screen=%-4s auto=%d now=%-3s \"%s\"\r\n", i, k.vk ? HotkeyName(k.vk, k.mods).c_str() : "-", t ? HotkeyName(t, 0).c_str() : "-",
                 k.autoPress ? 1 : 0, KeyIsOn(i) ? "on" : "off", k.name.c_str());
        r += b;
    }
    snprintf(b, sizeof(b), "code watch: ready=%d baseline=%zu KB base=0x%llX known_places=%d changes_found=%d no_change=%d refresh=%d done=%d failed=%d bits=%d\r\n",
             codeWorker.Ready() ? 1 : 0, codeWorker.Bytes() / 1024, (unsigned long long)codeWorker.Base(), codeSitesKnown, codeChanges, codeNoChange,
             settings.codeRefresh ? 1 : 0, codeTouches, codeTouchFails, proc.Attached() ? (proc.Is64() ? 64 : 32) : 0);
    r += b;
    {
        std::string em = PlatformEmulatorInfo();
        r += "emulator settings:\r\n" + (em.empty() ? std::string("  (none visible)\r\n") : em);
    }
    r += "presses and events (newest last):\r\n";
    for (auto& l : pressLog) r += "  " + l + "\r\n";
    if (pressLog.empty()) r += "  (none yet)\r\n";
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
    for (auto& dir : PlatformReportDirs()) {  // the program's folder; the others only if it cannot be written
        std::string path = dir + "\\CT error.txt";
        if (PlatformWriteFile(path, text)) { reportPath = path; break; }
    }
    if (!show) return;
    showReport = true;
    browserOpen = showFolderPick = showProcessPicker = false;
}

// ---- trainer ----------------------------------------------------------------------------------
std::string App::TrainerGameKey() const {
    if (proc.Attached()) return LowerAsciiCopy(proc.Exe());
    if (!currentGamePath.empty()) return LowerAsciiCopy(BaseName(currentGamePath));
    return std::string();
}

void App::LoadTrainerForGame() {
    std::string g = TrainerGameKey();
    if (g == trainerGame && !trainer.path.empty()) return;
    Trainer t;
    if (settings.LoadTrainer(g, t)) { trainer = t; trainerGame = g; }
    else if (trainer.path.empty() && settings.LoadTrainer("", t)) { trainer = t; trainerGame = ""; }
    else return;
    SortNum0First();
    RebuildTriggers();
}

void App::SaveTrainer() { settings.SaveTrainer(trainerGame, trainer); }

void App::PickTrainer() {
    if (settings.builtinBrowser) { OpenBrowser(BrowseMode::TrainerExe); return; }
    std::string path;
    if (PlatformPickExe(path)) SetTrainerPath(path);
}

void App::SetTrainerPath(const std::string& path) {
    trainer.path = path;
    trainerGame = TrainerGameKey();
    if (trainer.keys.empty()) TrainerTemplate(0);  // most trainers use the FLiNG keys
    SaveTrainer();
    bool ar = settings.arabic;
    Toast(std::string(ar ? "تم استدعاء التراينر: " : "Trainer added: ") + BaseName(path));
}

bool App::TrainerRunning() const {
    return !trainer.path.empty() && FindProcessByName(BaseName(trainer.path)) != 0;
}

void App::StartTrainer() {
    if (trainer.path.empty()) return;
    if (TrainerRunning()) return;
    unsigned long pid = 0;
    std::string err;
    if (PlatformLaunch(trainer.path, pid, err, false, settings.trainerMute)) {
        trainerOwnPid = pid;
        trainerOwnMuted = settings.trainerMute;
        Toast(std::string(settings.arabic ? "تم تشغيل التراينر: " : "Trainer started: ") + BaseName(trainer.path));
    } else {
        Toast(err);
    }
}

void App::PressTrainerKey(size_t i) { PressTrainerKeyFrom(i, "button"); }

void App::PressTrainerKeyFrom(size_t i, const char* source) {
    if (i >= trainer.keys.size() || !trainer.keys[i].vk) return;
    const TrainerKey k = trainer.keys[i];
    bool running = TrainerRunning();
    std::string front = PlatformForegroundTitle();
    if (keyOn.size() != trainer.keys.size()) keyOn.assign(trainer.keys.size(), false);
    bool wasOn = keyOn[i];
    bool sent = PlatformSendKey(k.vk, k.mods);
    if (sent && running) {
        if (k.vk == 0x24 && k.mods == 0) keyOn.assign(keyOn.size(), false);  // Home: FLiNG "disable all"
        else keyOn[i] = !wasOn;
    }
    if (codeWorker.Ready()) codeWorker.Press(HotkeyName(k.vk, k.mods) + " \"" + k.name + "\"" + (wasOn ? " (off)" : ""), settings.codeRefresh);
    char b[400];
    snprintf(b, sizeof(b), "%.1fs  %-6s  %-10s  \"%s\"  now=%s sent=%d trainer_running=%d game=%s front=\"%s\"", PlatformTime(), source, HotkeyName(k.vk, k.mods).c_str(),
             k.name.c_str(), KeyIsOn(i) ? "on" : "off", sent ? 1 : 0, running ? 1 : 0, proc.Attached() ? proc.Exe().c_str() : "-", front.c_str());
    pressLog.push_back(b);
    if (pressLog.size() > 60) pressLog.erase(pressLog.begin());
    PlatformLog(std::string("trainer press: ") + b);
    ScheduleAutoReport(6.0);  // after the code checks
    bool ar = settings.arabic;
    std::string state = !running ? (ar ? "  (التراينر مو شغال)" : "  (trainer not running)") : KeyIsOn(i) ? (ar ? "  · تشغيل" : "  · on") : (ar ? "  · إطفاء" : "  · off");
    Toast(std::string(ar ? "ضغط " : "Pressed ") + HotkeyName(k.vk, k.mods) + "  ·  " + k.name + state);
    if (wasOn && running && RunningUnderWine() && !(k.vk == 0x24 && k.mods == 0)) {  // switching off can close the game under Box64
        Toast(ar ? "انطفى. بـ Winlator الإطفاء ممكن يسد اللعبة، الأحسن تعيد المرحلة بدال الإطفاء" : "Switched off. In Winlator switching off can close the game; restarting the level is safer");
        toastUntil = PlatformTime() + 6;
    }
}

// FLiNG keys on Winlator's screen buttons: 0-9 -> Num0-Num9, F1-F10 -> Ctrl+Num1..Ctrl+Num0
int App::DefaultTrigger(const TrainerKey& k) {
    const int kNum0 = 0x60, kF1 = 0x70;
    if (k.vk < kNum0 || k.vk > kNum0 + 9) return 0;
    int n = k.vk - kNum0;
    if (k.mods == 0) return '0' + n;
    if (k.mods == 2) return kF1 + (n == 0 ? 9 : n - 1);
    return 0;
}

int App::TriggerOf(size_t i) const {
    if (i >= trainer.keys.size()) return 0;
    const TrainerKey& k = trainer.keys[i];
    int t = k.trigger > 0 ? k.trigger : k.trigger < 0 ? 0 : DefaultTrigger(k);
    if (!t || t == k.vk) return 0;
    for (const TrainerKey& o : trainer.keys)  // never swallow a key the trainer itself listens to
        if (o.vk == t && o.mods == 0) return 0;
    return t;
}

void App::RebuildTriggers() {
    int map[256];
    for (int& m : map) m = -1;
    bool any = false;
    for (size_t i = 0; i < trainer.keys.size(); i++) {
        int t = TriggerOf(i);
        if (t > 0 && t < 256 && map[t] < 0) { map[t] = (int)i; any = true; }
    }
    // only while the trainer runs (otherwise 1, 2, 3 stay normal game keys) and nothing is being typed or picked
    bool on = any && trainer.screenKeys && !trainer.path.empty() && trainerRunningCached && captureTarget == -2 && !keyPickerOpen && editIndex < 0 &&
              editTrainerKey < 0;
    PlatformSetTriggers(map, on);
}

// Num0 goes first (before Num1), Ctrl+Num0 first among the Ctrl keys; default names follow the new order
void App::SortNum0First() {
    const int kNum0 = 0x60;
    auto isDefaultName = [](const std::string& n) {
        for (const char* p : {"تفعيل ", "Cheat "}) {
            std::string pre = p;
            if (n.size() > pre.size() && n.compare(0, pre.size(), pre) == 0 && n.find_first_not_of("0123456789", pre.size()) == std::string::npos) return true;
        }
        return false;
    };
    bool moved = false;
    for (int mods : {0, 2}) {
        int zero = -1, firstGroup = -1;
        for (size_t i = 0; i < trainer.keys.size(); i++) {
            const TrainerKey& k = trainer.keys[i];
            if (k.mods != mods || k.vk < kNum0 || k.vk > kNum0 + 9) continue;
            if (firstGroup < 0) firstGroup = (int)i;
            if (k.vk == kNum0 && zero < 0) zero = (int)i;
        }
        if (zero > firstGroup && firstGroup >= 0) {
            TrainerKey z = trainer.keys[(size_t)zero];
            trainer.keys.erase(trainer.keys.begin() + zero);
            trainer.keys.insert(trainer.keys.begin() + firstGroup, z);
            moved = true;
        }
    }
    if (!moved) return;
    bool ar = settings.arabic;
    for (size_t i = 0; i < trainer.keys.size(); i++)
        if (isDefaultName(trainer.keys[i].name)) trainer.keys[i].name = std::string(ar ? "تفعيل " : "Cheat ") + std::to_string(i + 1);
    SaveTrainer();
    PlatformLog("trainer: Num0 moved to the front");
}

void App::TrainerTemplate(int kind) {
    bool ar = settings.arabic;
    std::vector<TrainerKey> old = trainer.keys;  // a layout keeps your names, auto marks and screen keys
    trainer.keys.clear();
    const int kNum0 = 0x60, kF1 = 0x70, kDecimal = 0x6E, kAdd = 0x6B, kSubtract = 0x6D, kHome = 0x24;
    auto add = [&](int vk, int mods) {
        TrainerKey k;
        k.vk = vk;
        k.mods = mods;
        k.name = std::string(ar ? "تفعيل " : "Cheat ") + std::to_string(trainer.keys.size() + 1);
        trainer.keys.push_back(k);
    };
    if (kind == 0) {  // newer FLiNG trainers: Num0..Num9, Num., Num+, then Ctrl+Num0..Num9
        for (int i = 0; i <= 9; i++) add(kNum0 + i, 0);
        add(kDecimal, 0);
        add(kAdd, 0);
        for (int i = 0; i <= 9; i++) add(kNum0 + i, 2);
    } else if (kind == 2) {  // older FLiNG trainers: Num0..Num9, Num., Num+, Num-, Home (disable all)
        for (int i = 0; i <= 9; i++) add(kNum0 + i, 0);
        add(kDecimal, 0);
        add(kAdd, 0);
        add(kSubtract, 0);
        add(kHome, 0);
        trainer.keys.back().name = ar ? "إطفاء الكل" : "Disable all";
    } else {
        for (int i = 0; i < 12; i++) add(kF1 + i, 0);
    }
    int kept = 0;
    for (TrainerKey& k : trainer.keys)
        for (const TrainerKey& o : old)
            if (o.vk == k.vk && o.mods == k.mods) {
                bool named = !(o.name.rfind(ar ? "تفعيل " : "Cheat ", 0) == 0 && o.name.find_first_not_of("0123456789", ar ? strlen("تفعيل ") : 6) == std::string::npos);
                if (named) k.name = o.name;
                k.autoPress = o.autoPress;
                k.trigger = o.trigger;
                kept += named || o.autoPress ? 1 : 0;
                break;
            }
    SaveTrainer();
    RebuildTriggers();
    if (!old.empty()) {
        char b[160];
        snprintf(b, sizeof(b), ar ? "ترتّبت الأزرار، وبقت أسماءك وتلقائياتك (%d)" : "Keys rearranged; your names and auto marks stay (%d)", kept);
        Toast(b);
    }
}

void App::OpenKeyPicker(int target) {
    captureTarget = target;  // a real keyboard still works while the picker is open
    keyPickerOpen = true;
    keyPickerMods = 0;
}

void App::AddTrainerKey() {
    TrainerKey k;
    k.name = std::string(settings.arabic ? "تفعيل " : "Cheat ") + std::to_string(trainer.keys.size() + 1);
    trainer.keys.push_back(k);
    SaveTrainer();
    OpenKeyPicker(-100 - (int)(trainer.keys.size() - 1));  // pick its key right away
}

void App::RemoveTrainerKey(size_t i) {
    if (i >= trainer.keys.size()) return;
    trainer.keys.erase(trainer.keys.begin() + (long)i);
    SaveTrainer();
}

void App::RemoveTrainer() {
    trainer = Trainer();
    SaveTrainer();
    Toast(settings.arabic ? "تم حذف التراينر" : "Trainer removed");
}

// ---- timed trainer sequence -------------------------------------------------------------------
// Trainer keys switch a cheat on AND off with the same key, so every key is pressed exactly once.
void App::StartTrainerSequence(double delaySeconds) {
    seqKeys.clear();
    for (size_t i = 0; i < trainer.keys.size(); i++)
        if (trainer.keys[i].autoPress && trainer.keys[i].vk) seqKeys.push_back(i);
    seqTotal = seqKeys.size();
    seqDone = 0;
    seqWaitingTrainer = false;
    if (seqKeys.empty()) { seq = Seq::Idle; return; }
    seq = Seq::Waiting;
    seqStartAt = PlatformTime() + delaySeconds;
    char b[128];
    snprintf(b, sizeof(b), "trainer sequence: %zu keys in %.0f s, every %d s", seqTotal, delaySeconds, settings.trainerGap);
    PlatformLog(b);
}

void App::TrainerSequenceNow() {
    if (seq == Seq::Waiting) seqStartAt = PlatformTime();
    else if (seq != Seq::Pressing) { StartTrainerSequence(0); seqPid = proc.Pid(); }
}

void App::StopTrainerSequence() {
    if (seq == Seq::Waiting || seq == Seq::Pressing) {
        seq = Seq::Stopped;
        PlatformLog("trainer sequence stopped by the user");
        Toast(settings.arabic ? "توقف التفعيل التلقائي" : "Auto presses stopped");
    }
}

void App::TickTrainerSequence(double now) {
    if (seq == Seq::Waiting && now >= seqStartAt) {
        seq = Seq::Pressing;
        seqNextAt = now;
    }
    if (seq != Seq::Pressing || now < seqNextAt) return;
    // never press while the trainer is not running: the keys would go to the game itself
    if (!TrainerRunning()) {
        if (!seqWaitingTrainer) {
            seqWaitingTrainer = true;
            PlatformLog("trainer sequence: waiting for the trainer to run");
            if (trainer.autoStart && trainerStartAt < 0) StartTrainer();
        }
        seqNextAt = now + 2.0;
        return;
    }
    seqWaitingTrainer = false;
    // ready means: the trainer has had 6 s to find the game, and the game process has not changed for 8 s
    if (!trainerPid) { seqNextAt = now + 0.5; return; }  // the guard has not seen it yet (checks once a second)
    if (now - trainerSince < 6.0) { seqNextAt = trainerSince + 6.0; return; }
    if (proc.Attached() && now - gamePidSince < 8.0) { seqNextAt = gamePidSince + 8.0; return; }
    if (seqDone == 0) seqTrainerPid = trainerPid;  // this trainer instance gets the auto presses once
    if (seqKeys.empty()) { seq = Seq::Done; return; }
    size_t i = seqKeys.front();
    seqKeys.erase(seqKeys.begin());
    if (i < trainer.keys.size() && KeyIsOn(i)) {  // already on (pressed by hand): pressing again would switch it off
        seqDone++;
        PlatformLog("trainer sequence: " + trainer.keys[i].name + " is already on, not pressed");
    } else if (i < trainer.keys.size()) {
        const TrainerKey k = trainer.keys[i];
        PressTrainerKeyFrom(i, "auto");
        seqDone++;
        char b[200];
        snprintf(b, sizeof(b), "trainer sequence: pressed %s (%s) %zu/%zu", HotkeyName(k.vk, k.mods).c_str(), k.name.c_str(), seqDone, seqTotal);
        PlatformLog(b);
        std::string t = std::string(settings.arabic ? "تفعيل " : "On ") + std::to_string(seqDone) + "/" + std::to_string(seqTotal) + "  ·  " + k.name;
        Toast(t);
    }
    if (seqKeys.empty()) {
        seq = Seq::Done;
        char b[96];
        snprintf(b, sizeof(b), settings.arabic ? "التراينر: تفعّلت %zu تلقائياً" : "Trainer: %zu switched on automatically", seqDone);
        Toast(b);
    } else {
        seqNextAt = now + settings.trainerGap;
    }
}

int App::TrainerSequenceCountdown() {
    if (seq != Seq::Waiting) return -1;
    double left = seqStartAt - PlatformTime();
    return left < 0 ? 0 : (int)(left + 0.999);
}

std::string App::TrainerSequenceStatus() {
    bool ar = settings.arabic;
    char b[128];
    switch (seq) {
        case Seq::Waiting:
            snprintf(b, sizeof(b), ar ? "التفعيل التلقائي بعد %d ثانية" : "Auto presses in %d s", TrainerSequenceCountdown());
            return b;
        case Seq::Pressing:
            if (seqWaitingTrainer) return ar ? "ينتظر التراينر يشتغل" : "Waiting for the trainer";
            if (seqDone == 0) return ar ? "يجهّز: ينتظر التراينر يلگه اللعبة" : "Getting ready: the trainer is finding the game";
            snprintf(b, sizeof(b), ar ? "تفعّل %zu من %zu" : "%zu of %zu on", seqDone, seqTotal);
            return b;
        case Seq::Done:
            snprintf(b, sizeof(b), ar ? "تفعّلت %zu تلقائياً" : "%zu switched on", seqDone);
            return b;
        case Seq::Stopped:
            return ar ? "التفعيل التلقائي متوقف" : "Auto presses stopped";
        default:
            return std::string();
    }
}

// ---- updates ------------------------------------------------------------------------------------
bool App::UpdateMustWait() const { return proc.Attached() || seq == Seq::Waiting || seq == Seq::Pressing; }

void App::RequestUpdate() {
    updateRequested = true;
    Updater::State st = updater.GetState();
    if (st == Updater::NewVersion || st == Updater::DownloadFailed) updater.Download();
}

void App::TickUpdate() {
    Updater::State st = updater.GetState();
    bool ar = settings.arabic;
    if (st == Updater::NewVersion && updater.Latest() != updatePromptedFor) {
        updatePromptedFor = updater.Latest();
        if (settings.autoInstall) RequestUpdate();
        else {
            showUpdate = true;
            toast.clear();  // the window says it already
        }
    }
    if (st == Updater::DownloadFailed && updateRequested) {
        updateRequested = false;
        Toast(std::string(ar ? "فشل تحميل التحديث: " : "Update download failed: ") + updater.Error());
    }
    if (st == Updater::Ready && updateRequested && !UpdateMustWait() && !wantInstall) wantInstall = true;
}

std::string App::UpdateStatus() {
    bool ar = settings.arabic;
    char b[160];
    switch (updater.GetState()) {
        case Updater::Checking: return ar ? "جاري الفحص..." : "Checking...";
        case Updater::UpToDate: return std::string(ar ? "عندك آخر إصدار " : "Up to date ") + CT_VERSION;
        case Updater::NewVersion: return std::string(ar ? "يوجد إصدار جديد " : "New version ") + updater.Latest();
        case Updater::Failed: return ar ? "تعذر الاتصال بـ GitHub" : "Could not reach GitHub";
        case Updater::Downloading:
            snprintf(b, sizeof(b), ar ? "جاري التحميل %d%%" : "Downloading %d%%", (int)(updater.Progress() * 100));
            return b;
        case Updater::Ready:
            if (updateRequested && UpdateMustWait()) return ar ? "جاهز، يتثبت لمن تسد اللعبة" : "Ready, installs when the game closes";
            return std::string(ar ? "جاهز للتثبيت " : "Ready to install ") + updater.Latest();
        case Updater::DownloadFailed: return std::string(ar ? "فشل التحميل: " : "Download failed: ") + updater.Error();
        default: return std::string(ar ? "الإصدار " : "Version ") + CT_VERSION;
    }
}

// ---- trainer guard -------------------------------------------------------------------------------
void App::TrainerEvent(const std::string& line) {
    char b[48];
    snprintf(b, sizeof(b), "%.1fs  event   ", PlatformTime());
    pressLog.push_back(b + line);
    if (pressLog.size() > 60) pressLog.erase(pressLog.begin());
    PlatformLog("trainer guard: " + line);
    ScheduleAutoReport(3.0);
}

// A trainer finds the game once. If the game then replaces its process (a launcher, a restart, a second
// instance), the trainer keeps writing into the old one: its sounds play and nothing happens in the game.
void App::TickTrainerGuard(double now) {
    char b[200];
    unsigned long gp = proc.Attached() ? proc.Pid() : 0;
    if (gp && gp != lastGamePid) {
        snprintf(b, sizeof(b), "game process %lu -> %lu (%s)", lastGamePid, gp, proc.Exe().c_str());
        if (lastGamePid) TrainerEvent(b);
        lastGamePid = gp;
        gamePidSince = now;
    }
    unsigned long tp = trainer.path.empty() ? 0 : FindProcessByName(BaseName(trainer.path));
    if (tp != trainerPid) {
        if (tp) {
            trainerSince = now;
            trainerGamePid = gp;  // a trainer started before the game binds to the first game process
            staleWarned = false;
            snprintf(b, sizeof(b), "trainer up, pid %lu, game pid %lu", tp, gp);
        } else {
            bool quick = now - trainerSince < 5.0;
            if (quick) trainerQuickExits++;
            snprintf(b, sizeof(b), "trainer closed (pid %lu)%s", trainerPid, quick ? " by itself after a few seconds" : "");
        }
        TrainerEvent(b);
        trainerPid = tp;
        keyOn.assign(trainer.keys.size(), false);  // a new trainer starts with every option off
    }
    if (tp && gp && !trainerGamePid) trainerGamePid = gp;
    // stale: the trainer belongs to a game process that is gone, while the game runs on in a new one
    if (!tp || !gp || !trainerGamePid || trainerGamePid == gp || PlatformPidAlive(trainerGamePid)) return;
    bool ar = settings.arabic;
    if (trainer.autoStart) {
        snprintf(b, sizeof(b), "game restarted (%lu -> %lu): restarting the trainer %lu", trainerGamePid, gp, tp);
        TrainerEvent(b);
        bool pressed = seqTrainerPid == tp;
        PlatformKillProcess(tp);
        trainerPid = 0;
        trainerGamePid = 0;
        trainerStartAt = now + 2.0;
        // the new trainer starts with every cheat off: give it the auto presses again
        if (trainer.autoSeq && (pressed || seq == Seq::Done || seq == Seq::Pressing) && seq != Seq::Waiting) {
            StartTrainerSequence(12.0);
            seqPid = gp;
        }
        Toast(ar ? "اللعبة غيّرت نفسها، أعدت تشغيل التراينر حتى يرتبط بيها" : "The game restarted itself; the trainer was restarted to follow it");
        toastUntil = now + 6;
    } else if (!staleWarned) {
        staleWarned = true;
        TrainerEvent("trainer is tied to a closed game process (auto start off: not restarted)");
        Toast(ar ? "التراينر مربوط بنسخة اللعبة القديمة. سدّه وشغّله من جديد" : "The trainer is tied to the old game process. Close it and start it again");
        toastUntil = now + 8;
    }
}

// ---- code watch ----------------------------------------------------------------------------------
// The baseline is taken once the trainer runs and the game has been steady for a while (not at the first
// press, so a press never waits for it). Everything heavy runs on the worker's thread.
void App::TickCodeWatch(double now) {
    unsigned long gp = proc.Attached() ? proc.Pid() : 0;
    // only with the refresh on: switched off, CT.ENGINE does not read the game's code at all (less load under Wine)
    bool want = gp && trainerPid && settings.codeRefresh && now - gamePidSince >= 5.0;
    if (want && codeGamePid != gp) {
        codeGamePid = gp;
        auto saved = settings.LoadCodeSites(proc.Exe());
        std::vector<CodeSite> sites;
        for (auto& x : saved) { CodeSite c; c.rva = x.first; c.len = x.second; sites.push_back(c); }
        codeSitesKnown = (int)sites.size();
        codeWorker.SetGame(gp, sites);
    } else if ((!gp || !settings.codeRefresh) && codeGamePid) {
        codeGamePid = 0;
        codeWorker.SetGame(0, {});
    }
    CodeReport r;
    if (!codeWorker.Poll(r)) return;
    for (auto& l : r.lines) TrainerEvent(l);
    codeChanges += r.changes;
    codeTouches += r.touchOk;
    codeTouchFails += r.touchFail;
    codeNoChange += r.noChange;
    if (!r.learned.empty() && proc.Attached()) {  // remember the places for the next time this game runs
        auto saved = settings.LoadCodeSites(proc.Exe());
        for (auto& c : r.learned) saved.push_back({c.rva, c.len});
        settings.SaveCodeSites(proc.Exe(), saved);
        codeSitesKnown = (int)saved.size();
    }
}

void App::ScheduleAutoReport(double delay) {
    if (!settings.autoReport) return;
    double at = PlatformTime() + delay;
    if (autoReportAt < 0 || at < autoReportAt) autoReportAt = at;
}
