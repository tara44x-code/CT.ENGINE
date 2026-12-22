// CT.ENGINE - end-to-end self test against the bundled TestGame.exe
// Usage: CT.ENGINE.exe --selftest TestGame.CT TestGame.exe [log file]
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "app.h"
#include "winutil.h"

static FILE* g_log = nullptr;
static int g_fails = 0;

static void Log(const char* fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    if (g_log) { fprintf(g_log, "%s\n", b); fflush(g_log); }
}

static void Expect(bool ok, const char* what) {
    Log("%s  %s", ok ? "PASS" : "FAIL", what);
    if (!ok) g_fails++;
}

static int FindEntry(App& a, const char* name) {
    for (size_t i = 0; i < a.table.entries.size(); i++)
        if (a.table.entries[i].description == name) return (int)i;
    return -1;
}

static void Ticks(App& a, int n) {
    for (int i = 0; i < n; i++) { a.Tick(); Sleep(100); }
}

int RunSelfTest(App& a, const std::wstring& ctPath, const std::string& exeName, const std::wstring& logPath) {
    g_log = _wfopen(logPath.c_str(), L"w");
    a.settings = Settings();  // defaults, nothing from the ini
    a.settings.notify = false;
    Log("CT.ENGINE %s self test", CT_VERSION);

    std::string err;
    bool loaded = a.LoadCt(ToUtf8(ctPath), err);
    Expect(loaded, "load CT table");
    if (!loaded) { Log("  error: %s", err.c_str()); fclose(g_log); return 2; }
    Log("  entries=%zu values=%d scripts=%d hint=%s", a.table.entries.size(), a.table.valueCount, a.table.scriptCount, a.table.processHint.c_str());
    Expect(a.table.processHint == exeName, "process name guessed from the table");

    unsigned long pid = 0;
    for (int i = 0; i < 100 && !pid; i++) { pid = FindProcessByName(exeName); if (!pid) Sleep(100); }
    Expect(pid != 0, "find the game process");
    if (!pid) { fclose(g_log); return 2; }
    if (!a.proc.Attached()) Expect(a.AttachPid(pid, err), "attach to the game");
    else Expect(a.proc.Pid() == pid, "auto attach to the game");
    Log("  pid=%lu x64=%d", pid, a.proc.Is64() ? 1 : 0);

    Ticks(a, 3);
    for (size_t i = 0; i < a.table.entries.size(); i++) {
        const CtEntry& e = a.table.entries[i];
        if (!e.IsValue()) continue;
        const EntryRuntime& r = a.rt[i];
        Log("  [%s] addr=%llX resolved=%d value=%s %s", e.description.c_str(), (unsigned long long)r.addr, r.resolved ? 1 : 0, r.current.c_str(), r.error.c_str());
        Expect(r.resolved && !r.current.empty(), ("resolve and read: " + e.description).c_str());
    }

    // write once
    int money = FindEntry(a, "Money");
    Expect(money >= 0, "table has Money");
    if (money >= 0) {
        Expect(a.SetEntryValue((size_t)money, "999999"), "write Money = 999999");
        Ticks(a, 2);
        Expect(a.rt[(size_t)money].current == "999999", "read back Money");
    }

    // freeze: the game lowers Health every 200 ms
    int health = FindEntry(a, "Health");
    Expect(health >= 0, "table has Health");
    if (health >= 0) {
        Ticks(a, 6);
        int before = atoi(a.rt[(size_t)health].current.c_str());
        a.table.entries[(size_t)health].value = "100";
        a.ToggleEntry((size_t)health);
        Expect(a.table.entries[(size_t)health].active, "freeze Health on");
        Ticks(a, 25);
        int frozen = atoi(a.rt[(size_t)health].current.c_str());
        Log("  health before=%d frozen=%d", before, frozen);
        Expect(frozen >= 99 && frozen <= 100, "Health stays at 100 while frozen");
        a.ToggleEntry((size_t)health);
        Ticks(a, 8);
        int after = atoi(a.rt[(size_t)health].current.c_str());
        Log("  health after unfreeze=%d", after);
        Expect(after < 99, "Health drops again after unfreeze");
    }

    // pointer chain
    int run = FindEntry(a, "Run speed");
    Expect(run >= 0, "table has Run speed (pointer)");
    if (run >= 0) {
        Expect(a.SetEntryValue((size_t)run, "5.5"), "write Run speed = 5.5 through the pointer");
        Ticks(a, 2);
        Expect(fabs(atof(a.rt[(size_t)run].current.c_str()) - 5.5) < 0.001, "read back Run speed");
    }

    // scripts must be reported, never executed
    int script = FindEntry(a, "God mode (script)");
    if (script >= 0) {
        a.ToggleEntry((size_t)script);
        Expect(!a.table.entries[(size_t)script].active, "script entries stay off (not supported yet)");
    }

    // scanner: find Money by value, then narrow it
    if (money >= 0) {
        uint64_t want = a.rt[(size_t)money].addr;
        a.scanner.FirstScan(&a.proc, ScanType::Int32, "999999");
        a.scanner.Wait();
        size_t n1 = a.scanner.Count();
        bool found = false;
        for (uint64_t x : a.scanner.Results(Scanner::kMaxResults)) found |= x == want;
        Log("  first scan results=%zu", n1);
        Expect(found, "scanner finds Money (first scan)");
        a.SetEntryValue((size_t)money, "123457");
        Ticks(a, 2);
        a.scanner.NextScan(NextMode::Exact, "123457");
        a.scanner.Wait();
        size_t n2 = a.scanner.Count();
        found = false;
        for (uint64_t x : a.scanner.Results(Scanner::kMaxResults)) found |= x == want;
        Log("  next scan results=%zu", n2);
        Expect(found && n2 <= n1, "scanner narrows to Money (next scan)");
        a.scanner.NextScan(NextMode::Unchanged, "");
        a.scanner.Wait();
        Expect(a.scanner.Count() >= 1, "scanner unchanged mode");
        // float scan with rounding
        a.scanner.Reset();
        a.scanner.FirstScan(&a.proc, ScanType::Float, "5.5");
        a.scanner.Wait();
        Expect(a.scanner.Count() >= 1, "float scan finds 5.5");
        // the money we wrote proves the game saw it
        a.SetEntryValue((size_t)money, "999999");
        Ticks(a, 3);
    }

    // the "CT error" report is written and holds the main sections
    a.RunReport(false);
    std::string rep;
    bool wrote = PlatformReadFile(DirName(ToUtf8(ExeDir() + L"\\x")) + "\\CT error.txt", rep);
    Expect(wrote && rep.find("[findings]") != std::string::npos && rep.find("[ct table]") != std::string::npos && rep.find("[running programs]") != std::string::npos,
           "CT error report written with findings, table and programs");
    Expect(a.reportPath == ToUtf8(ExeDir() + L"\\CT error.txt"), "CT error is saved only in the program's folder (not the desktop)");
    {   // Arabic in the settings file: names, folders and cheat names must come back as written
        std::wstring ini = ExeDir() + L"\\CT.ENGINE.ini";
        unsigned char head[2] = {0, 0};
        if (FILE* f = _wfopen(ini.c_str(), L"rb")) { fread(head, 1, 2, f); fclose(f); }
        Expect(head[0] == 0xFF && head[1] == 0xFE, "settings file is Unicode (UTF-16 BOM)");
        Trainer t;
        t.path = "D:\\ألعاب\\مدرب.exe";
        TrainerKey k;
        k.vk = 0x61;
        k.name = "صحة لا نهائية";
        t.keys.push_back(k);
        a.settings.SaveTrainer("arabic-test.exe", t);
        Trainer back;
        bool ok = a.settings.LoadTrainer("arabic-test.exe", back);
        Log("  saved and read back: %s | %s", back.path.c_str(), back.keys.empty() ? "-" : back.keys[0].name.c_str());
        Expect(ok && back.path == t.path && back.keys.size() == 1 && back.keys[0].name == "صحة لا نهائية", "Arabic trainer name and folder are kept in the settings file");
        // an old settings file (ANSI, or UTF-8 from some Wine setups) is converted once, nothing lost
        std::wstring old = ExeDir() + L"\\ini-convert-test.ini";
        if (FILE* f = _wfopen(old.c_str(), L"wb")) { fputs("[settings]\r\ntheme=3\r\n[x]\r\nname=\xD8\xB5\xD8\xAD\xD8\xA9\r\n", f); fclose(f); }  // name = UTF-8 "صحة"
        MakeIniUnicode(old);
        wchar_t v1[64] = {0}, v2[64] = {0};
        GetPrivateProfileStringW(L"settings", L"theme", L"", v1, 64, old.c_str());
        GetPrivateProfileStringW(L"x", L"name", L"", v2, 64, old.c_str());
        Expect(std::wstring(v1) == L"3" && ToUtf8(v2) == "صحة", "an old UTF-8 settings file is converted and keeps its values");
        WritePrivateProfileStringW(L"x", L"more", L"تجربة", old.c_str());
        wchar_t v3[64] = {0};
        GetPrivateProfileStringW(L"x", L"more", L"", v3, 64, old.c_str());
        Expect(ToUtf8(v3) == "تجربة", "new Arabic values are written and read back after the conversion");
        DeleteFileW(old.c_str());
    }
    Log("%s: %d failure(s)", g_fails ? "FAILED" : "ALL PASSED", g_fails);
    fclose(g_log);
    return g_fails ? 1 : 0;
}

// CT.ENGINE.exe --selftest-launch C:\\path\\TestGame.exe [log]
// Starts the game the way the Games tab does and checks: started from its folder, attached, CT found next to it.
int RunLaunchTest(App& a, const std::wstring& exePath, const std::wstring& logPath) {
    g_log = _wfopen(logPath.c_str(), L"w");
    g_fails = 0;
    a.settings = Settings();
    a.settings.notify = false;
    std::string exe = ToUtf8(exePath);
    Log("CT.ENGINE %s launch test: %s", CT_VERSION, exe.c_str());
    std::vector<std::string> exes = GameExeCandidates(PlatformListFiles(DirName(exe), ".exe", 2));
    bool listed = false;
    for (auto& e : exes) listed |= LowerAsciiCopy(e) == LowerAsciiCopy(exe);
    Log("  folder exes: %zu", exes.size());
    Expect(listed, "game folder scan lists TestGame.exe");
    std::string ct = a.FindCtFor(exe);
    Log("  CT found: %s", ct.c_str());
    Expect(LowerAsciiCopy(BaseName(ct)) == "testgame.ct", "CT next to the game is found");
    a.settings.SaveArmed("TestGame.CT", "2:Money", false, "");  // start clean
    std::string err;
    // arm Money before the game exists: it must be applied by itself once the game runs
    Expect(a.LoadCt(ct, err), "load the CT before the game");
    int m = FindEntry(a, "Money");
    if (m >= 0) {
        a.table.entries[(size_t)m].value = "4242";
        a.ToggleEntry((size_t)m);
        Expect(a.table.entries[(size_t)m].active && !a.proc.Attached(), "Money armed before the game starts");
    }
    Expect(a.LaunchGame(exe, err), "start the game from CT.ENGINE");
    if (!err.empty()) Log("  error: %s", err.c_str());
    Expect(a.tableLoaded && a.table.fileName == "TestGame.CT", "its CT loaded automatically");
    Expect(a.proc.Attached() && a.proc.Pid() == a.launchedPid, "attached to the started game");
    std::string path = LowerAsciiCopy(PlatformProcessPath(a.launchedPid));
    Log("  started path: %s", path.c_str());
    Expect(path == LowerAsciiCopy(exe), "process path matches the chosen exe");
    Ticks(a, 5);
    int health = FindEntry(a, "Health");
    Expect(health >= 0 && a.rt[(size_t)health].resolved && !a.rt[(size_t)health].current.empty(), "reads Health from the started game");
    if (m >= 0) {
        Log("  Money after start: %s", a.rt[(size_t)m].current.c_str());
        Expect(a.rt[(size_t)m].current == "4242", "armed Money applied automatically after start");
    }
    // a trainer key: TestGame adds 10 ammo on Num1, like a trainer listening to its keys
    int ammo = FindEntry(a, "Ammo");
    if (ammo >= 0) {
        int before = atoi(a.rt[(size_t)ammo].current.c_str());
        bool sent = PlatformSendKey(0x61 /* Num1 */, 0);
        Ticks(a, 6);
        int after = atoi(a.rt[(size_t)ammo].current.c_str());
        Log("  ammo before=%d after=%d sent=%d", before, after, sent ? 1 : 0);
        if (sent) Expect(after == before + 10, "trainer key press reaches the game (Num1 = +10 ammo)");
        else Log("WARN  SendInput refused here (no input desktop); key test skipped");

        // timed sequence: wait, then each "auto" key exactly once; keys without "auto" are never pressed
        if (sent) {
            a.trainer = Trainer();
            a.trainer.path = exe;  // TestGame plays the trainer here: it is running and reacts to Num1
            a.trainer.autoStart = false;
            TrainerKey k1;
            k1.name = "Ammo +10";
            k1.vk = 0x61;
            k1.autoPress = true;
            TrainerKey k2 = k1;
            k2.name = "Manual only";
            k2.autoPress = false;
            a.trainer.keys = {k1, k2};
            a.settings.trainerGap = 1;
            int base = atoi(a.rt[(size_t)ammo].current.c_str());
            a.StartTrainerSequence(2.0);
            Expect(a.seq == App::Seq::Waiting && a.TrainerSequenceCountdown() >= 1, "sequence waits before pressing");
            Ticks(a, 10);  // 1 s: still waiting
            Expect(atoi(a.rt[(size_t)ammo].current.c_str()) == base, "nothing pressed during the wait");
            for (int i = 0; i < 80 && a.seq != App::Seq::Done; i++) Ticks(a, 1);
            Ticks(a, 30);  // 3 s more: a second press would show up here
            int got = atoi(a.rt[(size_t)ammo].current.c_str());
            Log("  sequence: state=%d done=%zu/%zu ammo %d -> %d", (int)a.seq, a.seqDone, a.seqTotal, base, got);
            Expect(a.seq == App::Seq::Done && a.seqDone == 1 && a.seqTotal == 1, "sequence pressed only the auto key");
            Expect(got == base + 10, "each auto key pressed exactly once (+10 ammo, not +20)");

            // screen keys: Winlator's "1" button is the top-row 1, the trainer wants Num1
            a.seq = App::Seq::Idle;
            a.trainer.keys = {k1};
            a.trainer.keys[0].autoPress = false;
            a.trainerCheckAt = 0;
            Ticks(a, 3);
            int bs = atoi(a.rt[(size_t)ammo].current.c_str());
            Expect(a.TriggerOf(0) == '1' && a.trainerRunningCached, "Num1 is linked to the on-screen 1 while the trainer runs");
            auto tap = [](WORD vk) {  // like a key from Winlator's screen: not marked as ours
                INPUT in[2] = {};
                in[0].type = in[1].type = INPUT_KEYBOARD;
                in[0].ki.wVk = in[1].ki.wVk = vk;
                in[1].ki.dwFlags = KEYEVENTF_KEYUP;
                SendInput(1, &in[0], sizeof(INPUT));
                Sleep(150);
                SendInput(1, &in[1], sizeof(INPUT));
            };
            tap('1');
            Ticks(a, 8);
            int as = atoi(a.rt[(size_t)ammo].current.c_str());
            int seen = 0, tr = 0, last = 0;
            bool inst = false;
            PlatformTranslatorStats(seen, tr, last, inst);
            Log("  screen key: hook=%d seen=%d translated=%d last=%d ammo %d -> %d", inst ? 1 : 0, seen, tr, last, bs, as);
            Expect(inst && tr >= 1, "the key translator caught the on-screen 1");
            Expect(as == bs + 10, "on-screen 1 pressed the trainer's Num1 (+10 ammo)");
            // switched off: the 1 is left alone
            a.trainer.screenKeys = false;
            a.trainerCheckAt = 0;
            Ticks(a, 3);
            tap('1');
            Ticks(a, 8);
            Expect(atoi(a.rt[(size_t)ammo].current.c_str()) == as, "with screen keys off, 1 stays a normal key");
            a.trainer.screenKeys = true;
            // the press log for the CT error report
            std::string rep = a.BuildReport();
            Expect(rep.find("[trainer]") != std::string::npos && rep.find("screen  ") != std::string::npos, "report lists the trainer presses");
            // Num0 goes before Num1 in old saved lists
            a.trainer.keys.clear();
            for (int v : {0x61, 0x62, 0x60}) { TrainerKey t; t.vk = v; t.name = "Cheat " + std::to_string(a.trainer.keys.size() + 1); a.trainer.keys.push_back(t); }
            a.SortNum0First();
            Expect(a.trainer.keys[0].vk == 0x60 && a.trainer.keys[0].name.size() > 2 && a.trainer.keys[0].name.compare(a.trainer.keys[0].name.size() - 2, 2, " 1") == 0 &&
                       a.trainer.keys[1].vk == 0x61, "Num0 moves before Num1");
            a.TrainerTemplate(0);
            Expect(a.trainer.keys[0].vk == 0x60 && a.trainer.keys[12].vk == 0x60 && a.trainer.keys[12].mods == 2, "FLiNG template starts with Num0 and Ctrl+Num0");
            Expect(a.TriggerOf(0) == '0' && a.TriggerOf(13) == 0x70, "screen keys: 0 -> Num0, F1 -> Ctrl+Num1");
            a.trainer = Trainer();
            a.trainerCheckAt = 0;
            Ticks(a, 2);
        }
    }
    {   // a trainer started without sound gets Wine's sound drivers switched off; other settings stay
        std::wstring out = ExeDir() + L"\\envtest.txt";
        DeleteFileW(out.c_str());
        SetEnvironmentVariableW(L"CT_TEST_ENV_OUT", out.c_str());
        SetEnvironmentVariableW(L"WINEDLLOVERRIDES", L"d3d9=n");
        unsigned long tpid = 0;
        std::string e;
        Expect(PlatformLaunch(exe, tpid, e, false, true), "started a program without sound");
        std::string got;
        for (int i = 0; i < 50 && got.empty(); i++) {
            Sleep(100);
            if (FILE* f = _wfopen(out.c_str(), L"rb")) { char b[512] = {0}; fread(b, 1, sizeof(b) - 1, f); fclose(f); got = b; }
        }
        Log("  it received WINEDLLOVERRIDES=%s", got.c_str());
        Expect(got == "d3d9=n;winealsa.drv,winepulse.drv,wineoss.drv,winecoreaudio.drv=", "it receives the sound drivers off, and the old overrides stay");
        PlatformKillProcess(tpid);
        DeleteFileW(out.c_str());
        Expect(PlatformLaunch(exe, tpid, e, false, false), "started a program normally");
        got.clear();
        for (int i = 0; i < 50 && got.empty(); i++) {
            Sleep(100);
            if (FILE* f = _wfopen(out.c_str(), L"rb")) { char b[512] = {0}; size_t n = fread(b, 1, sizeof(b) - 1, f); fclose(f); got = n ? b : "(empty)"; }
        }
        Expect(got == "d3d9=n", "without the option nothing changes");
        PlatformKillProcess(tpid);
        SetEnvironmentVariableW(L"CT_TEST_ENV_OUT", nullptr);
        SetEnvironmentVariableW(L"WINEDLLOVERRIDES", nullptr);
        DeleteFileW(out.c_str());
    }
    {   // trainer guard: the game replaces its process; the trainer must follow it, not stay on the dead one
        std::wstring fake = ExeDir() + L"\\FakeTrainer.exe";
        CopyFileW(exePath.c_str(), fake.c_str(), FALSE);
        a.trainer = Trainer();
        a.trainer.path = ToUtf8(fake);
        a.trainer.autoStart = true;
        a.trainer.autoSeq = false;
        a.trainerGame = a.TrainerGameKey();
        a.SaveTrainer();
        a.trainerCheckAt = 0;
        a.StartTrainer();
        for (int i = 0; i < 60 && !a.trainerPid; i++) Ticks(a, 1);
        unsigned long t1 = a.trainerPid, g1 = a.proc.Pid();
        Log("  guard: trainer %lu tied to game %lu", t1, a.trainerGamePid);
        Expect(t1 && a.trainerGamePid == g1, "guard ties the trainer to the game process");
        HANDLE gh = OpenProcess(PROCESS_TERMINATE, FALSE, g1);  // the game restarts itself
        if (gh) { TerminateProcess(gh, 0); CloseHandle(gh); }
        Sleep(400);
        Ticks(a, 3);
        std::string e;
        Expect(a.LaunchGame(exe, e), "the game comes back as a new process");
        for (int i = 0; i < 120 && (a.trainerPid == 0 || a.trainerPid == t1); i++) Ticks(a, 1);
        Log("  guard: game %lu -> %lu, trainer %lu -> %lu (old alive=%d), tied to %lu", g1, a.proc.Pid(), t1, a.trainerPid, PlatformPidAlive(t1) ? 1 : 0, a.trainerGamePid);
        Expect(a.trainerPid && a.trainerPid != t1 && !PlatformPidAlive(t1), "the stale trainer was closed and started again");
        Expect(a.trainerGamePid == a.proc.Pid() && a.proc.Pid() != g1, "the new trainer is tied to the new game process");
        std::string rep = a.BuildReport();
        Expect(rep.find("restarting the trainer") != std::string::npos, "the report shows the trainer restart");
        PlatformKillProcess(a.trainerPid);
        a.trainer = Trainer();
        a.trainerGame = a.TrainerGameKey();
        a.SaveTrainer();
        a.trainerCheckAt = 0;
        Ticks(a, 2);
    }
    Expect(!a.settings.library.empty() && LowerAsciiCopy(a.settings.library[0].path) == LowerAsciiCopy(exe) &&
               LowerAsciiCopy(BaseName(a.settings.library[0].ct)) == "testgame.ct",
           "game added to the library with its CT");
    // close the game: CT.ENGINE must notice
    HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, a.launchedPid);
    if (h) { TerminateProcess(h, 0); CloseHandle(h); }
    Sleep(500);
    a.launchTime = -1000;  // past the launcher watch
    Ticks(a, 3);
    Expect(!a.proc.Attached(), "notices the game closed");
    Log("%s: %d failure(s)", g_fails ? "FAILED" : "ALL PASSED", g_fails);
    fclose(g_log);
    return g_fails ? 1 : 0;
}

// CT.ENGINE.exe --selftest-update [log]
// Real update round trip against the published releases: check, download, verify, swap, roll back.
int RunUpdateTest(App& a, const std::wstring& logPath) {
    g_log = _wfopen(logPath.c_str(), L"w");
    g_fails = 0;
    wchar_t me[MAX_PATH * 2];
    GetModuleFileNameW(nullptr, me, MAX_PATH * 2);
    std::wstring exe = me, old = ExeDir() + L"\\CT.ENGINE.old.exe";
    Log("CT.ENGINE %s update test in %s", CT_VERSION, ToUtf8(ExeDir()).c_str());
    Expect(Updater::FileVersion(exe) == CT_VERSION, "own file version matches the program version");
    a.updater.Check();
    for (int i = 0; i < 300 && a.updater.GetState() == Updater::Checking; i++) Sleep(100);
    Updater::State st = a.updater.GetState();
    Log("  newest release: %s state=%d %s", a.updater.Latest().c_str(), (int)st, a.updater.Error().c_str());
    Expect(st == Updater::UpToDate || st == Updater::NewVersion, "update check reads the releases");
    if (st != Updater::UpToDate && st != Updater::NewVersion) { fclose(g_log); return 1; }
    std::string latest = a.updater.Latest();
    std::string notes = a.updater.Notes();
    Log("  notes: %zu chars", notes.size());
    a.updater.Download();
    for (int i = 0; i < 1200 && a.updater.GetState() == Updater::Downloading; i++) Sleep(100);
    Log("  download state=%d progress=%.2f %s", (int)a.updater.GetState(), a.updater.Progress(), a.updater.Error().c_str());
    Expect(a.updater.GetState() == Updater::Ready, "release exe downloaded and verified (size, sha256, version)");
    std::string err;
    if (a.updater.GetState() == Updater::Ready) {
        Expect(a.updater.Install(err, false), "swap: the running exe is replaced");
        if (!err.empty()) Log("  error: %s", err.c_str());
        std::string now = Updater::FileVersion(exe), prev = Updater::FileVersion(old);
        Log("  after swap: CT.ENGINE.exe=%s CT.ENGINE.old.exe=%s", now.c_str(), prev.c_str());
        Expect(CompareVersions(now, latest) == 0, "CT.ENGINE.exe is now the downloaded version");
        Expect(prev == CT_VERSION && Updater::CanRollback(), "the previous version is kept for a rollback");
        Expect(Updater::Rollback(err, false), "roll back");
        Log("  after rollback: CT.ENGINE.exe=%s old_left=%d", Updater::FileVersion(exe).c_str(), Updater::CanRollback() ? 1 : 0);
        Expect(Updater::FileVersion(exe) == CT_VERSION && !Updater::CanRollback(), "rollback restores this version");
    }
    Log("%s: %d failure(s)", g_fails ? "FAILED" : "ALL PASSED", g_fails);
    fclose(g_log);
    return g_fails ? 1 : 0;
}

// CT.ENGINE.exe --selftest-touch <game.exe> [log]
// Plays a trainer on a running game (64-bit or 32-bit): patch a few bytes of its code from outside, find
// them with the code watch, then make the game rewrite them from inside. The game must keep running.
int RunTouchTest(App& a, const std::wstring& exePath, const std::wstring& logPath) {
    g_log = _wfopen(logPath.c_str(), L"w");
    g_fails = 0;
    std::string exe = ToUtf8(exePath), err;
    unsigned long pid = 0;
    Log("CT.ENGINE %s code touch test on %s", CT_VERSION, exe.c_str());
    Expect(PlatformLaunch(exe, pid, err, false), "game started");
    Sleep(1500);
    bool att = false;
    for (int i = 0; i < 40 && !att; i++) { att = a.proc.Attach(pid, err); if (!att) Sleep(100); }
    Expect(att, "attached");
    if (!att) { fclose(g_log); return 1; }
    Log("  game is %d-bit", a.proc.Is64() ? 64 : 32);
    CodeMem* mem = NewGameCodeMem(a.proc);
    CodeTracker w;
    DWORD t0 = GetTickCount();
    Expect(w.TakeBaseline(*mem, err), "game code copied");
    Log("  code: %zu KB at base 0x%llX in %lu ms %s", w.Bytes() / 1024, (unsigned long long)w.Base(), GetTickCount() - t0, err.c_str());
    uint64_t at = 0;
    Expect(w.FindPadding(16, at), "found filler bytes to patch");
    if (at) {
        uint8_t orig[5] = {};
        a.proc.Read(at, orig, 5);
        const uint8_t nop[5] = {0x90, 0x90, 0x90, 0x90, 0x90};
        CodeReport r;
        w.Press("test-on", true, 0);
        Expect(a.proc.Write(at, nop, 5), "patched 5 bytes from outside (like a trainer)");
        w.Step(*mem, 1.0, r);
        Expect(r.changes == 0, "unknown place: not seen before the full scan");
        w.Step(*mem, CodeTracker::kFirstScan + 0.1, r);
        for (auto& l : r.lines) Log("  %s", l.c_str());
        Expect(r.changes == 1 && r.touchOk == 1 && r.touchFail == 0, "full scan finds the patch and the game rewrites it from inside");
        Expect(r.learned.size() == 1 && r.learned[0].rva == (uint32_t)(at - w.Base()), "the place is learned for next time");
        uint8_t back[5] = {};
        a.proc.Read(at, back, 5);
        Expect(memcmp(back, nop, 5) == 0, "the bytes are unchanged by the touch");
        MEMORY_BASIC_INFORMATION mbi = {};
        VirtualQueryEx((HANDLE)a.proc.NativeHandle(), (void*)(uintptr_t)at, &mbi, sizeof(mbi));
        Log("  page protection after: 0x%lX", mbi.Protect);
        Expect(!(mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY)), "code page protection restored (not writable)");
        // switching off: the trainer puts the old bytes back; the known place is caught at once
        CodeReport r2;
        w.Press("test-off", true, 20);
        a.proc.Write(at, orig, 5);
        w.Step(*mem, 20.0, r2);
        for (auto& l : r2.lines) Log("  %s", l.c_str());
        Expect(r2.changes == 1 && r2.touchOk == 1, "switch off is caught at the known place right away and refreshed");
        Sleep(500);
        Expect(a.proc.Alive(), "the game is still running");
        // the worker thread end to end: baseline by itself, a press, a patch, a refresh
        {
            CodeWorker cw;
            cw.SetGame(pid, {});
            for (int i = 0; i < 100 && !cw.Ready(); i++) Sleep(100);
            Expect(cw.Ready() && cw.Bytes() == w.Bytes(), "worker thread copied the game code");
            cw.Press("worker", true);
            Sleep(300);
            a.proc.Write(at, nop, 5);
            CodeReport all, part;
            for (int i = 0; i < 140 && all.touchOk == 0; i++) { Sleep(100); if (cw.Poll(part)) all.Add(part); }
            for (auto& l : all.lines) Log("  worker: %s", l.c_str());
            Expect(all.changes >= 1 && all.touchOk >= 1, "worker found and refreshed the patch in the background");
            a.proc.Write(at, orig, 5);
            cw.SetGame(0, {});
        }
        Expect(a.proc.Alive(), "the game is still running at the end");
    }
    delete mem;
    HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (h) { TerminateProcess(h, 0); CloseHandle(h); }
    Log("%s: %d failure(s)", g_fails ? "FAILED" : "ALL PASSED", g_fails);
    fclose(g_log);
    return g_fails ? 1 : 0;
}
