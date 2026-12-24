// CT.ENGINE - application state and logic shared by the UI, self-test and window code
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "cttable.h"
#include "memory.h"
#include "settings.h"
#include "codewatch.h"
#include "updater.h"

struct ImFont;

enum class Screen { Cheats, Games, Scanner, Settings };

struct BrowserItem {
    std::string name, path;
    std::string label;  // drives: volume name
    bool dir = false;
    long long size = 0;
};
enum class BrowseMode { GameExe, GameFolder, OpenCt, SaveCt, TrainerExe };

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
    bool editArm = false;
    int editTrainerKey = -1;  // trainer button being renamed

    // trainer (an exe like FLiNG's that listens to keys): CT.ENGINE runs it and presses its keys
    Trainer trainer;
    std::string trainerGame;       // whose trainer is loaded ("" = global)
    double trainerStartAt = -1;    // start it this many seconds after the game
    // the timed sequence: after the game starts, wait, then press each "auto" key once, one at a time
    enum class Seq { Idle, Waiting, Pressing, Done, Stopped };
    Seq seq = Seq::Idle;
    double seqStartAt = 0, seqNextAt = 0;
    std::vector<size_t> seqKeys;   // trainer key indexes still to press, in order
    size_t seqDone = 0, seqTotal = 0;
    bool seqWaitingTrainer = false;
    unsigned long seqPid = 0;      // the game this sequence ran for (never twice for the same game)
    bool announceApplied = false;  // say once how many armed cheats were applied after attaching
    char editBuf[64] = {0};

    // games started from CT.ENGINE
    std::string currentGamePath;   // exe we launched (for the library)
    unsigned long launchedPid = 0;
    std::string launchDir;         // lower-case folder of that exe
    double launchTime = -1000;
    bool launchExitReported = false;
    bool squareBubble = false;     // no window shapes (Winlator): draw the bubble as a rounded square
    bool showFolderPick = false;   // list of exe files found in a chosen folder
    std::string folderPicked;
    std::vector<std::string> folderExes;

    // CT.ENGINE's own file browser
    bool browserOpen = false;
    BrowseMode browseMode = BrowseMode::GameExe;
    std::string browserDir;  // "" = list of drives
    std::vector<BrowserItem> browserItems;
    char browserName[128] = {0};  // file name when saving

    std::vector<Screen> history;  // for the back button

    // updates
    bool showUpdate = false;        // the "new version" window
    bool updateRequested = false;   // download it and install as soon as no game is running
    bool wantInstall = false;       // the window code swaps the exe and restarts
    bool wantRollback = false;
    std::string updatePromptedFor;  // tag already offered this session

    // problem analysis ("CT error" report)
    bool showReport = false;
    std::vector<std::string> reportFindings;
    std::string reportPath;

    bool keyPickerOpen = false;  // on-screen keyboard to choose a key (phones have no keyboard)
    int keyPickerMods = 0;
    int captureTarget = -2;  // waiting for a key press: -1 = open/close key, >= 0 = that cheat, -2 = nothing
    const char* rendererName = "";

    std::string toast;
    double toastUntil = 0;

    // window requests, handled by the platform layer
    bool wantBubble = false;  // collapse to the floating bubble
    bool wantPanel = false;   // open the full panel (from the mini panel)
    bool wantExit = false;
    bool settingsDirty = false;
    bool hotkeysDirty = false;

    // resources set by the platform layer
    unsigned long long logoTex = 0;  // ImTextureID
    float logoAspect = 1.0f;
    ImFont* fontRegular = nullptr;
    ImFont* fontBold = nullptr;
    float scale = 1.0f;
    float TextScale() const { static const float k[3] = {1.0f, 1.15f, 1.3f}; return k[settings.textSize < 0 ? 0 : settings.textSize > 2 ? 2 : settings.textSize]; }

    // logic
    bool LoadCt(const std::string& path, std::string& err);
    bool LoadCtText(const std::string& xml, const std::string& path, std::string& err);
    bool AttachPid(unsigned long pid, std::string& err);
    void TryAutoAttach();
    void Tick();  // ~10 times per second: resolve, freeze, refresh values
    // on-screen keys (Winlator buttons) -> trainer keys, and a log of every trainer press
    int TriggerOf(size_t i) const;              // the screen key for trainer key i (0 = none)
    static int DefaultTrigger(const TrainerKey& k);
    void RebuildTriggers();                     // hands the table to the key translator
    void PressTrainerKeyFrom(size_t i, const char* source);
    void SortNum0First();
    std::vector<std::string> pressLog;          // newest last, for the CT error report
    bool trainerRunningCached = false;
    // trainer guard: which game process the running trainer belongs to
    unsigned long trainerPid = 0, trainerGamePid = 0, seqTrainerPid = 0, lastGamePid = 0;
    double trainerSince = 0, gamePidSince = 0;
    bool staleWarned = false;
    int trainerQuickExits = 0;
    bool lastLaunchNeededAdmin = false;  // Windows answered 740: the trainer or game wants administrator rights
    unsigned long trainerOwnPid = 0;  // the trainer CT.ENGINE started itself
    bool trainerOwnMuted = false;  // the trainer closed within seconds of starting
    void TickTrainerGuard(double now);
    // code watch: did the trainer change the game's code, and refresh it for Box64
    CodeWorker codeWorker;        // reads the game on its own thread
    unsigned long codeGamePid = 0;
    int codeChanges = 0, codeTouches = 0, codeTouchFails = 0, codeNoChange = 0, codeSitesKnown = 0;
    void TickCodeWatch(double now);
    // which trainer options are on (presses since this trainer started; Home switches all off)
    std::vector<bool> keyOn;
    bool KeyIsOn(size_t i) const { return i < keyOn.size() && keyOn[i]; }
    // the CT error file, written by itself (no button needed while the game is in front)
    double autoReportAt = -1, lastAutoReport = -1e9;
    bool autoReportToldUser = false;
    std::string autoReportPath;
    void ScheduleAutoReport(double delay);
    void TrainerEvent(const std::string& line);
    double trainerCheckAt = 0;
    void TickUpdate();
    void RequestUpdate();                 // "update now"
    bool UpdateMustWait() const;          // a game is running or trainer keys are being pressed
    std::string UpdateStatus();
    void ToggleEntry(size_t i);
    void SaveArmedState(size_t i);
    // trainer
    std::string TrainerGameKey() const;
    void LoadTrainerForGame();
    void SaveTrainer();
    void PickTrainer();
    void SetTrainerPath(const std::string& path);
    bool TrainerRunning() const;
    void StartTrainer();
    void PressTrainerKey(size_t i);
    void TrainerTemplate(int kind);  // 0 FLiNG new, 1 F1..F12, 2 FLiNG old (Numpad + . - Home)
    void OpenKeyPicker(int target);  // target like captureTarget
    void AddTrainerKey();
    void RemoveTrainerKey(size_t i);
    void RemoveTrainer();
    void StartTrainerSequence(double delaySeconds);  // from now
    void TrainerSequenceNow();                       // skip the wait
    void StopTrainerSequence();
    void TickTrainerSequence(double now);
    std::string TrainerSequenceStatus();             // "" when nothing is going on
    int TrainerSequenceCountdown();                  // seconds left before the first press, -1 if not waiting
    int ArmedCount() const;
    bool SetEntryValue(size_t i, const std::string& text);
    void AddScanResult(uint64_t addr);
    int ActiveCount() const;
    void SetEntryKey(size_t i, int vk, int mods);  // vk 0 clears
    int RestoreAll();
    bool LaunchGame(const std::string& exePath, std::string& err);
    void PickGameExe();      // file dialog -> launch
    void PickGameFolder();   // folder dialog -> exe list (or launch if only one)
    void LibraryTouch(const std::string& exePath, const std::string& ctPath);
    void LibraryRemove(size_t i);
    std::string FindCtFor(const std::string& exePath);
    void GameFolderChosen(const std::string& dir);
    void LoadCtDialog();
    void ExportDialog();
    // file browser
    void OpenBrowser(BrowseMode m);
    void BrowserEnter(const std::string& dir);  // "" shows the drives
    void BrowserUp();
    void BrowserChoose(const BrowserItem& it);
    void BrowserChooseHere();                   // folder mode: this folder / save mode: save here
    // navigation
    std::vector<std::string> Diagnose();          // plain-language findings, most important first
    std::string BuildReport();                    // the full "CT error" text
    void RunReport();                             // writes the files and opens the findings window
    void RunReport(bool show);
    void GoTo(Screen s);
    bool CanGoBack() const;
    void GoBack();  // library, profile or a .CT file next to the game                               // turns everything off and writes the original values back
    bool ExportCt(const std::string& path, std::string& err);
    // called by the window code while captureTarget != -2. returns true when the key was used
    bool OnKeyCaptured(int vk, int mods);
    void Toast(const std::string& text);

    // text helpers (cached Arabic shaping)
    const char* Tr(const char* ar, const char* en);    // picks language, returns display text
    const char* Vis(const std::string& logical);      // display text for any string
    bool Rtl() const { return settings.arabic; }
    unsigned long lastLaunchExit = 0;  // exit code of a launched game that closed itself
    bool lastLaunchExited = false;

private:
    std::unordered_map<std::string, std::string> visCache_;
    double lastAutoAttach_ = -10;
    void ResolveAll();
};

std::string BaseName(const std::string& path);
std::string DirName(const std::string& path);
std::string LowerAsciiCopy(std::string s);
// keeps the exe files that look like the game (drops installers, crash reporters...), biggest first
std::vector<std::string> GameExeCandidates(const std::vector<std::string>& exes);

// ---- implemented by the platform layer (main.cpp) ----
bool PlatformOpenCtDialog(std::string& path);
bool PlatformReadFile(const std::string& path, std::string& out);
bool PlatformSaveCtDialog(const std::string& suggestedName, std::string& path);
bool PlatformWriteFile(const std::string& path, const std::string& data);
void PlatformOpenUrl(const std::string& url);
void PlatformNotify(const std::string& text);
double PlatformTime();
void PlatformSleep(int ms);
bool PlatformPickExe(std::string& path);
bool PlatformPickFolder(std::string& path);
bool PlatformFileExists(const std::string& path);
long long PlatformFileSize(const std::string& path);
// files with this extension (lower-case, e.g. ".exe") in dir and its sub-folders up to `depth` levels
std::vector<std::string> PlatformListFiles(const std::string& dir, const char* ext, int depth);
bool PlatformLaunch(const std::string& exe, unsigned long& pid, std::string& err, bool track = true, bool noSound = false);
std::string MutedDllOverrides(const std::string& existing);  // WINEDLLOVERRIDES that keeps Wine's sound drivers away  // starts in the exe's own folder; track = watch it as the game
bool PlatformPidAlive(unsigned long pid);
bool PlatformKillProcess(unsigned long pid);
std::string PlatformProcessPath(unsigned long pid);
bool PlatformLaunchExited(unsigned long pid, unsigned long& exitCode);  // only for games started with PlatformLaunch
void PlatformLog(const std::string& line);
std::string PlatformDiagnostics();                 // system, window, drawing, shortcuts, input events, log tail
std::vector<std::string> PlatformReportDirs();     // where to save "CT error.txt"
// presses a key for a trainer (gives the game the focus first, so trainers that only listen in-game work)
bool PlatformSendKey(int vk, int mods);  // false if Windows refused the key presses
void PlatformInputStats(int& msgPresses, int& pollPresses, int& pollTaps, int& miniOpens);                                // full exe path of a process
unsigned long long PlatformExeIcon(const std::string& exe);                         // ImTextureID, 0 if none
bool PlatformListDir(const std::string& dir, std::vector<BrowserItem>& out);       // folders and files, unsorted
std::vector<BrowserItem> PlatformDrives();                                          // C:\, D:\ ... with labels in name
std::string HotkeyName(int vk, int mods);

// key translator: a keyboard hook (own thread) that turns on-screen keys into trainer keys
void PlatformSetTriggers(const int* map256, bool enabled);  // map[vk] = trainer key index or -1
bool PlatformTakeTrigger(int& index);                       // next on-screen press to handle
void PlatformTranslatorStats(int& seen, int& translated, int& lastVk, bool& installed);
std::string PlatformForegroundTitle();
std::string PlatformEmulatorInfo();
bool PlatformIsElevated();        // Windows: running as administrator
bool PlatformRelaunchElevated();  // start again as administrator (the caller then closes this copy)  // BOX64_*, BOX86_*, WINE* settings visible to the program (Winlator)
