// CT.ENGINE - window, tray icon, floating bubble, shortcuts, start-up log
// Developer: مهند سات لنك  ·  https://github.com/tara44x-code/CT.ENGINE
#include "winutil.h"

#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wincodec.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <map>
#include <mutex>
#include <thread>
#include <string>
#include <vector>

#include "../third_party/imgui/backends/imgui_impl_win32.h"
#include "../third_party/imgui/imgui.h"
#include "app.h"
#include "render.h"
#include "ui.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
int RunSelfTest(App& app, const std::wstring& ctPath, const std::string& exeName, const std::wstring& logPath);
int RunLaunchTest(App& app, const std::wstring& exePath, const std::wstring& logPath);
int RunUpdateTest(App& app, const std::wstring& logPath);
int RunTouchTest(App& app, const std::wstring& exePath, const std::wstring& logPath);

#define IDI_APP 1
#define IDR_FONT_REGULAR 101
#define IDR_FONT_BOLD 102
#define IDR_LOGO 103
#define WM_TRAY (WM_APP + 1)
#define HK_TOGGLE 1
#define HK_ENTRY_BASE 100
#define HK_ENTRY_MAX 600

enum class Mode { Panel, Bubble, Mini, Hidden };

static App g_app;
static HWND g_hwnd = nullptr;
static HINSTANCE g_inst = nullptr;
static Mode g_mode = Mode::Hidden;
static int g_resizeW = 0, g_resizeH = 0;
static NOTIFYICONDATAW g_nid = {};
static bool g_trayAdded = false;
static bool g_bubbleHidden = false;
static float g_dpi = 1.0f;
static bool g_shotMode = false;
static bool g_panelFocused = false;
// bubble dragging
static bool g_drag = false, g_dragMoved = false;
static DWORD g_dragStartTick = 0;
static bool g_msgSawPress = false;   // the bubble got a real mouse message for this press
static HWND g_gameWnd = nullptr;     // the window that had focus before the mini panel took it
static HANDLE g_launchProc = nullptr;
// what happened with input, for the CT error report
static std::vector<std::string> g_events;
static int g_statMsgPress = 0, g_statPollPress = 0, g_statPollTap = 0, g_statMini = 0;
static void Event(const char* fmt, ...) {
    char b[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    SYSTEMTIME t;
    GetLocalTime(&t);
    char line[300];
    snprintf(line, sizeof(line), "%02d:%02d:%02d %s", t.wHour, t.wMinute, t.wSecond, b);
    g_events.push_back(line);
    if (g_events.size() > 80) g_events.erase(g_events.begin());
}
static unsigned long g_launchPid = 0;
static POINT g_dragStart = {}, g_winStart = {};
// logo pixels (decoded once, uploaded to whichever renderer runs)
static std::vector<BYTE> g_logoPx;
static UINT g_logoW = 0, g_logoH = 0;

// ---- start-up log: CT.ENGINE.log next to the program ------------------------------------
static FILE* g_logFile = nullptr;

void Log(const char* fmt, ...) {
    if (!g_logFile) return;
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(g_logFile, "%02d:%02d:%02d.%03d  %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, b);
    fflush(g_logFile);
}

static std::wstring LogPath() { return ExeDir() + L"\\CT.ENGINE.log"; }

static LONG WINAPI CrashFilter(EXCEPTION_POINTERS* ep) {
    DWORD code = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionCode : 0;
    void* addr = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionAddress : nullptr;
    HMODULE mod = nullptr;
    wchar_t modName[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)addr, &mod)) GetModuleFileNameW(mod, modName, MAX_PATH);
    Log("CRASH code=0x%08lX at %p (%s+0x%llX)", code, addr, ToUtf8(modName).c_str(), (unsigned long long)((uintptr_t)addr - (uintptr_t)mod));
    wchar_t msg[700];
    swprintf(msg, 700, L"CT.ENGINE توقف بسبب خطأ\nCT.ENGINE stopped because of an error\n\ncode 0x%08lX\n%s\n\n%s", code, modName, LogPath().c_str());
    if (!g_shotMode) MessageBoxW(nullptr, msg, L"CT.ENGINE", MB_ICONERROR);
    return EXCEPTION_EXECUTE_HANDLER;
}

// ---- platform functions used by the app ------------------------------------------------
double PlatformTime() {
    static LARGE_INTEGER f = {}, t0 = {};
    if (!f.QuadPart) { QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0); }
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)(t.QuadPart - t0.QuadPart) / (double)f.QuadPart;
}

bool PlatformReadFile(const std::string& path, std::string& out) {
    HANDLE h = CreateFileW(ToWide(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz;
    bool ok = GetFileSizeEx(h, &sz) && sz.QuadPart < (64LL << 20);
    if (ok) {
        out.resize((size_t)sz.QuadPart);
        DWORD rd = 0;
        ok = sz.QuadPart == 0 || (ReadFile(h, &out[0], (DWORD)sz.QuadPart, &rd, nullptr) && rd == (DWORD)sz.QuadPart);
    }
    CloseHandle(h);
    return ok;
}

bool PlatformWriteFile(const std::string& path, const std::string& data) {
    HANDLE h = CreateFileW(ToWide(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    bool ok = WriteFile(h, data.data(), (DWORD)data.size(), &wr, nullptr) && wr == data.size();
    CloseHandle(h);
    return ok;
}

static bool FileDialog(bool save, const std::string& suggested, std::string& path) {
    wchar_t file[MAX_PATH * 4] = {0};
    if (save) wcsncpy_s(file, ToWide(suggested).c_str(), _TRUNCATE);
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = L"Cheat Engine table (*.CT)\0*.CT;*.ct\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH * 4;
    ofn.lpstrDefExt = L"CT";
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    // keep the dialog above our always-on-top panel
    SetWindowPos(g_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    if (g_app.settings.panelTopmost) SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (!ok) return false;
    path = ToUtf8(file);
    return true;
}

bool PlatformOpenCtDialog(std::string& path) { return FileDialog(false, "", path); }
bool PlatformSaveCtDialog(const std::string& suggestedName, std::string& path) { return FileDialog(true, suggestedName, path); }

bool PlatformPickExe(std::string& path) {
    wchar_t file[MAX_PATH * 4] = {0};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = L"Game (*.exe)\0*.exe\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH * 4;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    SetWindowPos(g_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    BOOL ok = GetOpenFileNameW(&ofn);
    if (g_app.settings.panelTopmost) SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (!ok) return false;
    path = ToUtf8(file);
    return true;
}

bool PlatformPickFolder(std::string& path) {
    SetWindowPos(g_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    bool ok = false, shown = false;
    IFileOpenDialog* dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
        DWORD opts = 0;
        dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        dlg->SetTitle(g_app.settings.arabic ? L"اختار مجلد اللعبة" : L"Choose the game folder");
        HRESULT hr = dlg->Show(g_hwnd);
        shown = hr == S_OK || hr == HRESULT_FROM_WIN32(ERROR_CANCELLED);
        IShellItem* item = nullptr;
        if (hr == S_OK && SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
                path = ToUtf8(p);
                ok = true;
                CoTaskMemFree(p);
            }
            item->Release();
        }
        dlg->Release();
    }
    if (!shown) {  // older systems: the classic folder browser
        Log("modern folder dialog not available, using the classic one");
        BROWSEINFOW bi = {};
        bi.hwndOwner = g_hwnd;
        bi.lpszTitle = g_app.settings.arabic ? L"اختار مجلد اللعبة" : L"Choose the game folder";
        bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
        if (pidl) {
            wchar_t buf[MAX_PATH * 2] = {0};
            if (SHGetPathFromIDListW(pidl, buf)) { path = ToUtf8(buf); ok = true; }
            CoTaskMemFree(pidl);
        }
    }
    if (g_app.settings.panelTopmost && g_mode == Mode::Panel) SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    return ok;
}

bool PlatformFileExists(const std::string& path) {
    DWORD a = GetFileAttributesW(ToWide(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

long long PlatformFileSize(const std::string& path) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(ToWide(path).c_str(), GetFileExInfoStandard, &d)) return 0;
    return ((long long)d.nFileSizeHigh << 32) | d.nFileSizeLow;
}

static void ListFilesRec(const std::wstring& dir, const std::wstring& ext, int depth, std::vector<std::string>& out) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    std::vector<std::wstring> subdirs;
    do {
        std::wstring n = fd.cFileName;
        if (n == L"." || n == L"..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth > 0) subdirs.push_back(dir + L"\\" + n);
        } else if (n.size() > ext.size() && _wcsicmp(n.c_str() + n.size() - ext.size(), ext.c_str()) == 0) {
            out.push_back(ToUtf8(dir + L"\\" + n));
        }
    } while (out.size() < 400 && FindNextFileW(h, &fd));
    FindClose(h);
    for (auto& d : subdirs)
        if (out.size() < 400) ListFilesRec(d, ext, depth - 1, out);
}

std::vector<std::string> PlatformListFiles(const std::string& dir, const char* ext, int depth) {
    std::vector<std::string> out;
    if (dir.empty()) return out;
    std::wstring d = ToWide(dir);
    while (!d.empty() && (d.back() == L'\\' || d.back() == L'/')) d.pop_back();
    ListFilesRec(d, ToWide(ext), depth, out);
    return out;
}

// The trainer and the game share one sound output in some Android Wine setups (GameNative): the program that
// opens it first keeps it, even a trainer that only plays a beep. Started with Wine's sound drivers disabled,
// the trainer runs and works as usual but has no sound device, so the game keeps its sound.
std::string MutedDllOverrides(const std::string& existing) {
    std::string add = "winealsa.drv,winepulse.drv,wineoss.drv,winecoreaudio.drv=";
    return existing.empty() ? add : existing + ";" + add;
}

static std::wstring EnvironmentWith(const std::wstring& name, const std::wstring& value) {
    std::wstring block;
    wchar_t* env = GetEnvironmentStringsW();
    std::wstring prefix = name + L"=";
    for (wchar_t* e = env; e && *e; e += wcslen(e) + 1)
        if (_wcsnicmp(e, prefix.c_str(), prefix.size()) != 0) block.append(e).push_back(L'\0');
    if (env) FreeEnvironmentStringsW(env);
    block.append(prefix + value).push_back(L'\0');
    block.push_back(L'\0');
    return block;
}

bool PlatformLaunch(const std::string& exe, unsigned long& pid, std::string& err, bool track, bool noSound) {
    std::wstring w = ToWide(exe);
    std::wstring dir = w.substr(0, w.find_last_of(L"\\/"));
    std::wstring cmd = L"\"" + w + L"\"";
    STARTUPINFOW si = {sizeof(si)};
    PROCESS_INFORMATION pi = {};
    std::wstring env;
    if (noSound) {
        wchar_t cur[2048] = {0};
        DWORD n = GetEnvironmentVariableW(L"WINEDLLOVERRIDES", cur, 2048);
        env = EnvironmentWith(L"WINEDLLOVERRIDES", ToWide(MutedDllOverrides(n && n < 2048 ? ToUtf8(cur) : std::string())));
    }
    if (!CreateProcessW(w.c_str(), &cmd[0], nullptr, nullptr, FALSE, noSound ? CREATE_UNICODE_ENVIRONMENT : 0, noSound ? (void*)env.data() : nullptr,
                        dir.empty() ? nullptr : dir.c_str(), &si, &pi)) {
        DWORD e = GetLastError();
        Log("CreateProcess %s failed: %lu", exe.c_str(), e);
        bool ar = g_app.settings.arabic;
        if (e == ERROR_ELEVATION_REQUIRED) {
            // 740: the program asks to run as administrator (most FLiNG trainers). CreateProcess cannot do that;
            // the shell can, with Windows' own "allow?" prompt.
            SHELLEXECUTEINFOW se = {sizeof(se)};
            se.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
            se.lpVerb = L"runas";
            se.lpFile = w.c_str();
            se.lpDirectory = dir.empty() ? nullptr : dir.c_str();
            se.nShow = SW_SHOWNORMAL;
            if (ShellExecuteExW(&se) && se.hProcess) {
                pid = GetProcessId(se.hProcess);
                g_app.lastLaunchNeededAdmin = true;
                Log("started %s as administrator, pid %lu", exe.c_str(), pid);
                if (!track) { CloseHandle(se.hProcess); return true; }
                if (g_launchProc) CloseHandle(g_launchProc);
                g_launchProc = se.hProcess;
                g_launchPid = pid;
                return true;
            }
            DWORD e2 = GetLastError();
            Log("run as administrator %s failed: %lu", exe.c_str(), e2);
            g_app.lastLaunchNeededAdmin = true;
            err = e2 == ERROR_CANCELLED ? (ar ? "يحتاج صلاحيات المسؤول، وانرفضت نافذة السماح" : "Needs administrator rights, and the prompt was declined")
                                        : (ar ? "يحتاج صلاحيات المسؤول. شغّل CT.ENGINE كمسؤول" : "Needs administrator rights. Run CT.ENGINE as administrator");
            return false;
        }
        char b[96];
        snprintf(b, sizeof(b), ar ? "تعذر تشغيل اللعبة (خطأ %lu)" : "Cannot start the game (error %lu)", e);
        err = b;
        return false;
    }
    pid = pi.dwProcessId;
    CloseHandle(pi.hThread);
    if (!track) {  // the trainer: not the game whose exit code we watch
        CloseHandle(pi.hProcess);
        Log("started %s pid %lu%s", exe.c_str(), pid, noSound ? " (without sound, so the game keeps it)" : "");
        return true;
    }
    if (g_launchProc) CloseHandle(g_launchProc);
    g_launchProc = pi.hProcess;  // kept to read the exit code if the game closes itself
    g_launchPid = pid;
    Log("started %s pid %lu", exe.c_str(), pid);
    return true;
}

std::string PlatformProcessPath(unsigned long pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return std::string();
    wchar_t buf[MAX_PATH * 2];
    DWORD n = MAX_PATH * 2;
    std::string out;
    if (QueryFullProcessImageNameW(h, 0, buf, &n)) out = ToUtf8(std::wstring(buf, n));
    CloseHandle(h);
    return out;
}

void PlatformSleep(int ms) { Sleep((DWORD)ms); }

bool PlatformPidAlive(unsigned long pid) {
    if (!pid) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    DWORD c = 0;
    bool alive = GetExitCodeProcess(h, &c) && c == STILL_ACTIVE;
    CloseHandle(h);
    return alive;
}

bool PlatformKillProcess(unsigned long pid) {
    HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
    if (!h) return false;
    bool ok = TerminateProcess(h, 0) != 0;
    WaitForSingleObject(h, 3000);
    CloseHandle(h);
    Log("closed pid %lu: %d", pid, ok ? 1 : 0);
    return ok;
}

bool PlatformLaunchExited(unsigned long pid, unsigned long& exitCode) {
    if (!g_launchProc || pid != g_launchPid) return false;
    DWORD c = 0;
    if (!GetExitCodeProcess(g_launchProc, &c) || c == STILL_ACTIVE) return false;
    exitCode = c;
    return true;
}

void Log(const char* fmt, ...);
void PlatformLog(const std::string& line) { Log("%s", line.c_str()); }

// ---- key translator ---------------------------------------------------------------------------
// Winlator's on-screen 1 2 3 and F1 F2 ... are ordinary keys, while FLiNG trainers listen to Numpad keys.
// A low-level keyboard hook (in its own thread, so a busy panel never delays the game's input) swallows a
// linked screen key and CT.ENGINE presses the trainer's key instead. Our own presses carry a mark and pass.
static const ULONG_PTR kOwnKeyMark = 0x43544B59;  // "CTKY"
static std::atomic<int> g_trigMap[256];
static std::atomic<bool> g_trigOn{false}, g_hookInstalled{false};
static std::atomic<int> g_trigSeen{0}, g_trigDone{0}, g_trigLast{0};
static std::mutex g_trigMu;
static std::vector<int> g_trigQueue;
static bool g_trigDown[256];
static DWORD g_mainThreadId = 0;

static LRESULT CALLBACK KeyHookProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION) {
        const KBDLLHOOKSTRUCT* k = (const KBDLLHOOKSTRUCT*)lp;
        int vk = (int)(k->vkCode & 255);
        bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN, up = wp == WM_KEYUP || wp == WM_SYSKEYUP;
        if (k->dwExtraInfo != kOwnKeyMark && (down || up)) {
            if (down) { g_trigSeen++; g_trigLast = vk; }
            int idx = g_trigMap[vk];
            DWORD fpid = 0;
            HWND fg = GetForegroundWindow();
            if (fg) GetWindowThreadProcessId(fg, &fpid);
            bool ours = fpid == GetCurrentProcessId();  // typing inside CT.ENGINE stays typing
            if (up && g_trigDown[vk]) { g_trigDown[vk] = false; return 1; }
            if (down && idx >= 0 && g_trigOn && !ours) {
                if (!g_trigDown[vk]) {  // the first press only, not the key repeat
                    g_trigDown[vk] = true;
                    {
                        std::lock_guard<std::mutex> l(g_trigMu);
                        if (g_trigQueue.size() < 32) g_trigQueue.push_back(idx);
                    }
                    g_trigDone++;
                    if (g_mainThreadId) PostThreadMessageW(g_mainThreadId, WM_NULL, 0, 0);  // wake the panel
                }
                return 1;  // the game does not get the 1 / F1 itself
            }
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

static void StartKeyHook() {
    static bool started = false;  // once: the thread is detached, so joinable() cannot tell
    if (started) return;
    started = true;
    std::thread([] {
        HHOOK h = SetWindowsHookExW(WH_KEYBOARD_LL, KeyHookProc, GetModuleHandleW(nullptr), 0);
        g_hookInstalled = h != nullptr;
        Log(h ? "key translator: hook installed" : "key translator: hook failed (%lu)", GetLastError());
        if (!h) return;
        MSG m;
        while (GetMessageW(&m, nullptr, 0, 0) > 0) {}
        UnhookWindowsHookEx(h);
    }).detach();
}

void PlatformSetTriggers(const int* map, bool enabled) {
    if (!g_mainThreadId) g_mainThreadId = GetCurrentThreadId();
    for (int i = 0; i < 256; i++) g_trigMap[i] = map[i];
    bool any = false;
    for (int i = 0; i < 256; i++) any = any || map[i] >= 0;
    if (any) StartKeyHook();  // only once a trainer with screen keys exists
    if (g_trigOn != enabled) Log("key translator %s", enabled ? "on" : "off");
    g_trigOn = enabled;
}

bool PlatformTakeTrigger(int& index) {
    std::lock_guard<std::mutex> l(g_trigMu);
    if (g_trigQueue.empty()) return false;
    index = g_trigQueue.front();
    g_trigQueue.erase(g_trigQueue.begin());
    return true;
}

void PlatformTranslatorStats(int& seen, int& translated, int& lastVk, bool& installed) {
    seen = g_trigSeen;
    translated = g_trigDone;
    lastVk = g_trigLast;
    installed = g_hookInstalled;
}

bool PlatformIsElevated() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    TOKEN_ELEVATION el = {};
    DWORD n = 0;
    bool yes = GetTokenInformation(tok, TokenElevation, &el, sizeof(el), &n) && el.TokenIsElevated;
    CloseHandle(tok);
    return yes;
}

// starts this program again as administrator (Windows asks "allow?"); the caller closes this copy on success
bool PlatformRelaunchElevated() {
    wchar_t me[MAX_PATH * 2];
    GetModuleFileNameW(nullptr, me, MAX_PATH * 2);
    SHELLEXECUTEINFOW se = {sizeof(se)};
    se.fMask = SEE_MASK_NOASYNC;
    se.lpVerb = L"runas";
    se.lpFile = me;
    se.lpParameters = L"--elevated";
    se.nShow = SW_SHOWNORMAL;
    bool ok = ShellExecuteExW(&se) != 0;
    Log("relaunch as administrator: %s (%lu)", ok ? "started" : "not started", ok ? 0 : GetLastError());
    return ok;
}

std::string PlatformEmulatorInfo() {
    std::string out;
    wchar_t* env = GetEnvironmentStringsW();
    if (!env) return out;
    int n = 0;
    for (wchar_t* e = env; *e && n < 40; e += wcslen(e) + 1) {
        std::string s = ToUtf8(e), up = s;
        for (auto& c : up) c = (char)toupper((unsigned char)c);
        if (up.rfind("BOX64", 0) == 0 || up.rfind("BOX86", 0) == 0 || up.rfind("WINEESYNC", 0) == 0 || up.rfind("WINEFSYNC", 0) == 0 ||
            up.rfind("WINE_", 0) == 0 || up.rfind("WINEDEBUG", 0) == 0) {
            if (s.size() > 160) s.resize(160);
            out += "  " + s + "\r\n";
            n++;
        }
    }
    FreeEnvironmentStringsW(env);
    return out;
}

std::string PlatformForegroundTitle() {
    HWND w = GetForegroundWindow();
    if (!w) return "-";
    wchar_t t[160] = {0};
    GetWindowTextW(w, t, 160);
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    return ToUtf8(t) + " (pid " + std::to_string(pid) + ")";
}

bool PlatformSendKey(int vk, int mods) {
    // trainers often only listen while the game is in front: hand the game the focus first
    if (g_mode == Mode::Mini && g_gameWnd && IsWindow(g_gameWnd) && GetForegroundWindow() != g_gameWnd) {
        SetForegroundWindow(g_gameWnd);
        Sleep(60);
    }
    auto ext = [](int v) {
        return v == VK_INSERT || v == VK_DELETE || v == VK_HOME || v == VK_END || v == VK_PRIOR || v == VK_NEXT || v == VK_LEFT || v == VK_RIGHT || v == VK_UP ||
               v == VK_DOWN || v == VK_DIVIDE || v == VK_RCONTROL || v == VK_RMENU;
    };
    std::vector<INPUT> in;
    auto key = [&](int v, bool up) {
        INPUT i = {};
        i.type = INPUT_KEYBOARD;
        i.ki.wVk = (WORD)v;
        i.ki.wScan = (WORD)MapVirtualKeyW((UINT)v, MAPVK_VK_TO_VSC);
        i.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (ext(v) ? KEYEVENTF_EXTENDEDKEY : 0);
        i.ki.dwExtraInfo = kOwnKeyMark;  // the key translator lets our own presses through
        in.push_back(i);
    };
    // the key goes out by its own code (not translated through NumLock), so Num1 stays Num1
    UINT sent = 0;
    if (mods & MOD_CONTROL) key(VK_CONTROL, false);
    if (mods & MOD_ALT) key(VK_MENU, false);
    if (mods & MOD_SHIFT) key(VK_SHIFT, false);
    key(vk, false);
    sent += SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
    Sleep(160);  // held long enough for trainers that check the keyboard every 100 ms or so
    in.clear();
    key(vk, true);
    if (mods & MOD_SHIFT) key(VK_SHIFT, true);
    if (mods & MOD_ALT) key(VK_MENU, true);
    if (mods & MOD_CONTROL) key(VK_CONTROL, true);
    sent += SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
    Event("sent key %s (%u events)", HotkeyName(vk, mods).c_str(), sent);
    Log("sent key %s, %u events", HotkeyName(vk, mods).c_str(), sent);
    return sent > 0;
}

void PlatformInputStats(int& msgPresses, int& pollPresses, int& pollTaps, int& miniOpens) {
    msgPresses = g_statMsgPress;
    pollPresses = g_statPollPress;
    pollTaps = g_statPollTap;
    miniOpens = g_statMini;
}

// Where "CT error.txt" goes, in order: the program's own folder; only if that cannot be written (Program Files),
// Documents on Windows or D: (Android Downloads) under Winlator. The first that works is used, nothing else.
std::vector<std::string> PlatformReportDirs() {
    std::vector<std::string> dirs = {ToUtf8(ExeDir())};
    if (RunningUnderWine() && GetFileAttributesW(L"D:\\") != INVALID_FILE_ATTRIBUTES) dirs.push_back("D:");
    wchar_t docs[MAX_PATH];
    if (!RunningUnderWine() && SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, docs))) dirs.push_back(ToUtf8(docs));
    return dirs;
}


bool PlatformListDir(const std::string& dir, std::vector<BrowserItem>& out) {
    std::wstring d = ToWide(dir);
    while (!d.empty() && (d.back() == L'\\' || d.back() == L'/')) d.pop_back();
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((d + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) { Log("cannot open folder %s (error %lu)", dir.c_str(), GetLastError()); return false; }
    do {
        std::wstring n = fd.cFileName;
        if (n == L"." || n == L".." || (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
        BrowserItem it;
        it.name = ToUtf8(n);
        it.path = ToUtf8(d + L"\\" + n);
        it.dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        it.size = ((long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        out.push_back(it);
    } while (out.size() < 3000 && FindNextFileW(h, &fd));
    FindClose(h);
    return true;
}

std::vector<BrowserItem> PlatformDrives() {
    std::vector<BrowserItem> out;
    DWORD mask = GetLogicalDrives();
    bool wine = RunningUnderWine();
    for (int i = 0; i < 26; i++) {
        if (!(mask & (1u << i))) continue;
        wchar_t root[4] = {(wchar_t)(L'A' + i), L':', L'\\', 0};
        UINT type = GetDriveTypeW(root);
        if (type == DRIVE_NO_ROOT_DIR) continue;
        BrowserItem it;
        it.dir = true;
        it.path = ToUtf8(root);
        wchar_t label[MAX_PATH] = {0};
        it.name = ToUtf8(std::wstring(root, 2));
        if (wine && i == 'D' - 'A') it.label = g_app.settings.arabic ? "التنزيلات" : "Downloads";
        else if (wine && i == 'Z' - 'A') it.label = g_app.settings.arabic ? "ذاكرة الجهاز" : "Device storage";
        else if (wine && i == 'C' - 'A') it.label = g_app.settings.arabic ? "ويندوز" : "Windows";
        else if (type != DRIVE_REMOVABLE && type != DRIVE_CDROM && GetVolumeInformationW(root, label, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0) && label[0])
            it.label = ToUtf8(label);
        out.push_back(it);
    }
    return out;
}

// the exe's own icon as a texture (cached; 0 when it has none)
unsigned long long PlatformExeIcon(const std::string& exe) {
    static std::map<std::string, unsigned long long> cache;
    auto it = cache.find(exe);
    if (it != cache.end()) return it->second;
    unsigned long long tex = 0;
    HICON icon = nullptr;
    if (ExtractIconExW(ToWide(exe).c_str(), 0, &icon, nullptr, 1) > 0 && icon) {
        ICONINFO ii = {};
        if (GetIconInfo(icon, &ii)) {
            BITMAP bm = {};
            HBITMAP src = ii.hbmColor ? ii.hbmColor : ii.hbmMask;
            GetObjectW(src, sizeof(bm), &bm);
            int w = bm.bmWidth, h = ii.hbmColor ? bm.bmHeight : bm.bmHeight / 2;
            if (w > 0 && h > 0 && w <= 256 && h <= 256) {
                BITMAPINFO bi = {};
                bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
                bi.bmiHeader.biWidth = w;
                bi.bmiHeader.biHeight = -h;  // top-down
                bi.bmiHeader.biPlanes = 1;
                bi.bmiHeader.biBitCount = 32;
                bi.bmiHeader.biCompression = BI_RGB;
                std::vector<BYTE> px((size_t)w * h * 4), mask((size_t)w * h * 4);
                HDC dc = GetDC(nullptr);
                bool got = ii.hbmColor && GetDIBits(dc, ii.hbmColor, 0, (UINT)h, px.data(), &bi, DIB_RGB_COLORS) == h;
                bool hasAlpha = false;
                for (size_t i = 3; got && i < px.size(); i += 4) hasAlpha |= px[i] != 0;
                if (got && !hasAlpha && ii.hbmMask && GetDIBits(dc, ii.hbmMask, 0, (UINT)h, mask.data(), &bi, DIB_RGB_COLORS) == h)
                    for (size_t i = 0; i < px.size(); i += 4) px[i + 3] = mask[i] ? 0 : 255;  // 1-bit mask: white = transparent
                else if (got && !hasAlpha)
                    for (size_t i = 0; i < px.size(); i += 4) px[i + 3] = 255;
                ReleaseDC(nullptr, dc);
                if (got) {
                    for (size_t i = 0; i < px.size(); i += 4) std::swap(px[i], px[i + 2]);  // BGRA -> RGBA
                    tex = RenderCreateTexture(px.data(), w, h);
                }
            }
            if (ii.hbmColor) DeleteObject(ii.hbmColor);
            if (ii.hbmMask) DeleteObject(ii.hbmMask);
        }
        DestroyIcon(icon);
    }
    cache[exe] = tex;
    return tex;
}

void PlatformOpenUrl(const std::string& url) { ShellExecuteW(nullptr, L"open", ToWide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void PlatformNotify(const std::string& text) {
    // a tray balloon only while the panel is hidden; the panel shows its own toast
    if (g_mode == Mode::Panel || g_shotMode || !g_trayAdded) return;
    NOTIFYICONDATAW n = g_nid;
    n.uFlags = NIF_INFO;
    wcsncpy_s(n.szInfoTitle, L"CT.ENGINE", _TRUNCATE);
    wcsncpy_s(n.szInfo, ToWide(text).c_str(), _TRUNCATE);
    n.dwInfoFlags = NIIF_NONE | NIIF_NOSOUND;
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

std::string HotkeyName(int vk, int mods) {
    std::string s;
    if (mods & MOD_CONTROL) s += "Ctrl+";
    if (mods & MOD_ALT) s += "Alt+";
    if (mods & MOD_SHIFT) s += "Shift+";
    char b[32] = {0};
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) b[0] = (char)vk;
    else if (vk >= VK_F1 && vk <= VK_F24) snprintf(b, sizeof(b), "F%d", vk - VK_F1 + 1);
    else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) snprintf(b, sizeof(b), "Num%d", vk - VK_NUMPAD0);
    else {
        switch (vk) {
            case VK_INSERT: return s + "Insert";
            case VK_DELETE: return s + "Del";
            case VK_HOME: return s + "Home";
            case VK_END: return s + "End";
            case VK_PRIOR: return s + "PgUp";
            case VK_NEXT: return s + "PgDn";
            case VK_SPACE: return s + "Space";
            case VK_TAB: return s + "Tab";
            case VK_RETURN: return s + "Enter";
            case VK_LEFT: return s + "Left";
            case VK_RIGHT: return s + "Right";
            case VK_UP: return s + "Up";
            case VK_DOWN: return s + "Down";
            case VK_PAUSE: return s + "Pause";
            case VK_SCROLL: return s + "ScrollLock";
            case VK_MULTIPLY: return s + "Num*";
            case VK_ADD: return s + "Num+";
            case VK_SUBTRACT: return s + "Num-";
            case VK_DIVIDE: return s + "Num/";
            case VK_DECIMAL: return s + "Num.";
            case VK_XBUTTON1: return s + "Mouse4";
            case VK_XBUTTON2: return s + "Mouse5";
            default: break;
        }
        UINT ch = MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_CHAR) & 0x7FFF;
        if (ch > 32 && ch < 127) b[0] = (char)ch;
        else snprintf(b, sizeof(b), "Key%d", vk);
    }
    return s + b;
}

// ---- resources -------------------------------------------------------------------------------
static bool LoadRc(int id, void** data, DWORD* size) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    if (!r) return false;
    HGLOBAL g = LoadResource(nullptr, r);
    if (!g) return false;
    *data = LockResource(g);
    *size = SizeofResource(nullptr, r);
    return *data && *size;
}

static void DecodeLogo() {
    void* data;
    DWORD size;
    if (!LoadRc(IDR_LOGO, &data, &size)) return;
    IWICImagingFactory* f = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) { Log("WIC not available, no logo"); return; }
    IWICStream* st = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* fr = nullptr;
    IWICFormatConverter* cv = nullptr;
    if (SUCCEEDED(f->CreateStream(&st)) && SUCCEEDED(st->InitializeFromMemory((BYTE*)data, size)) &&
        SUCCEEDED(f->CreateDecoderFromStream(st, nullptr, WICDecodeMetadataCacheOnLoad, &dec)) && SUCCEEDED(dec->GetFrame(0, &fr)) &&
        SUCCEEDED(f->CreateFormatConverter(&cv)) &&
        SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(cv->GetSize(&g_logoW, &g_logoH))) {
        g_logoPx.resize((size_t)g_logoW * g_logoH * 4);
        if (FAILED(cv->CopyPixels(nullptr, g_logoW * 4, (UINT)g_logoPx.size(), g_logoPx.data()))) g_logoPx.clear();
    }
    if (cv) cv->Release();
    if (fr) fr->Release();
    if (dec) dec->Release();
    if (st) st->Release();
    f->Release();
}

static bool SavePng(const std::wstring& path, const std::vector<uint8_t>& rgba, int w, int h) {
    std::vector<BYTE> px(rgba.size());
    for (size_t i = 0; i + 3 < rgba.size(); i += 4) {  // RGBA -> BGRA, opaque
        px[i] = rgba[i + 2];
        px[i + 1] = rgba[i + 1];
        px[i + 2] = rgba[i];
        px[i + 3] = 255;
    }
    IWICImagingFactory* f = nullptr;
    IWICStream* s = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* fr = nullptr;
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateStream(&s)) &&
        SUCCEEDED(s->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) && SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
        SUCCEEDED(enc->Initialize(s, WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) &&
        SUCCEEDED(fr->SetSize((UINT)w, (UINT)h))) {
        WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
        fr->SetPixelFormat(&fmt);
        ok = SUCCEEDED(fr->WritePixels((UINT)h, (UINT)w * 4, (UINT)px.size(), px.data())) && SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit());
    }
    if (fr) fr->Release();
    if (enc) enc->Release();
    if (s) s->Release();
    if (f) f->Release();
    return ok;
}

// ---- window modes ----------------------------------------------------------------------------
static RECT WorkArea() {
    RECT wa;
    HMONITOR mon = MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = {sizeof(mi)};
    if (GetMonitorInfoW(mon, &mi)) wa = mi.rcWork;
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    return wa;
}

static int PanelW() { return (int)(kPanelW * g_app.scale); }
static int PanelH() { return (int)(kPanelH * g_app.scale); }
static int BubbleSize() { return (int)(g_app.settings.bubbleSize * g_dpi); }
static int MiniW() { return (int)(kMiniW * g_app.scale); }
static int MiniH() { return (int)(UiMiniHeight(g_app) * g_app.scale); }

static void ComputeScale() {
    RECT wa = WorkArea();
    float fit = (float)(wa.bottom - wa.top) * 0.96f / (float)kPanelH;
    g_app.scale = std::max(0.6f, std::min(g_dpi, fit));
}

static void SaveCurrentPos() {
    RECT r;
    if (!g_hwnd || !GetWindowRect(g_hwnd, &r)) return;
    if (g_mode == Mode::Panel) { g_app.settings.panelX = r.left; g_app.settings.panelY = r.top; }
    if (g_mode == Mode::Bubble) { g_app.settings.bubbleX = r.left; g_app.settings.bubbleY = r.top; }
}

// the mini panel opens next to the bubble, on the side with room
static void PlaceMini(int& x, int& y, int w, int h) {
    RECT wa = WorkArea();
    int bs = BubbleSize();
    int bx = g_app.settings.bubbleX, by = g_app.settings.bubbleY;
    if (bx == -1 && by == -1) { bx = wa.right - bs - 16; by = wa.top + (wa.bottom - wa.top) / 3; }
    bool rightSide = bx + bs / 2 > (wa.left + wa.right) / 2;
    x = rightSide ? bx - w - 8 : bx + bs + 8;
    y = by;
    if (y + h > wa.bottom) y = wa.bottom - h;
    if (x < wa.left || x + w > wa.right) x = rightSide ? wa.right - w : wa.left;
}

static void Clamp(int& x, int& y, int w, int h) {
    RECT v = {GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN), 0, 0};
    v.right = v.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    v.bottom = v.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    x = std::max((int)v.left, std::min(x, (int)v.right - w));
    y = std::max((int)v.top, std::min(y, (int)v.bottom - h));
}

static void SetMode(Mode m) {
    Mode was = g_mode;
    if (m == Mode::Mini && was != Mode::Mini) {
        HWND fg = GetForegroundWindow();
        g_gameWnd = fg && fg != g_hwnd ? fg : nullptr;
    }
    if (g_mode != Mode::Hidden) SaveCurrentPos();
    g_mode = m;
    g_app.captureTarget = -2;
    ShowWindow(g_hwnd, SW_HIDE);
    if (m == Mode::Hidden) return;
    RECT wa = WorkArea();
    if (m == Mode::Panel) {
        ComputeScale();
        int w = PanelW(), h = PanelH();
        int x = g_app.settings.panelX, y = g_app.settings.panelY;
        if (x == -1 && y == -1) { x = wa.left + (wa.right - wa.left - w) / 2; y = wa.top + (wa.bottom - wa.top - h) / 2; }
        Clamp(x, y, w, h);
        bool top = g_app.settings.panelTopmost;
        SetWindowLongPtrW(g_hwnd, GWL_EXSTYLE, WS_EX_APPWINDOW | (top ? WS_EX_TOPMOST : 0));
        SetWindowRgn(g_hwnd, CreateRoundRectRgn(0, 0, w + 1, h + 1, (int)(44 * g_app.scale), (int)(44 * g_app.scale)), FALSE);
        SetWindowPos(g_hwnd, top ? HWND_TOPMOST : HWND_NOTOPMOST, x, y, w, h, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        SetForegroundWindow(g_hwnd);
        Log("panel %dx%d at %d,%d (scale %.2f)", w, h, x, y, g_app.scale);
    } else if (m == Mode::Bubble) {
        int s = BubbleSize();
        int x = g_app.settings.bubbleX, y = g_app.settings.bubbleY;
        if (x == -1 && y == -1) { x = wa.right - s - 16; y = wa.top + (wa.bottom - wa.top) / 3; }
        Clamp(x, y, s, s);
        bool layered = g_app.settings.bubbleOpacity < 100 && RenderSupportsLayered();
        SetWindowLongPtrW(g_hwnd, GWL_EXSTYLE, WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | (layered ? WS_EX_LAYERED : 0));
        if (layered) SetLayeredWindowAttributes(g_hwnd, 0, (BYTE)(g_app.settings.bubbleOpacity * 255 / 100), LWA_ALPHA);
        SetWindowRgn(g_hwnd, CreateEllipticRgn(0, 0, s + 1, s + 1), FALSE);
        SetWindowPos(g_hwnd, HWND_TOPMOST, x, y, s, s, SWP_FRAMECHANGED | SWP_NOACTIVATE | (g_bubbleHidden ? 0 : SWP_SHOWWINDOW));
        Log("bubble %d at %d,%d", s, x, y);
        if (was == Mode::Mini && g_gameWnd && IsWindow(g_gameWnd)) SetForegroundWindow(g_gameWnd);  // give the game its focus back
    } else if (m == Mode::Mini) {
        int w = MiniW(), h = MiniH(), x, y;
        PlaceMini(x, y, w, h);
        Clamp(x, y, w, h);
        bool focus = g_app.settings.focusMini;
        SetWindowLongPtrW(g_hwnd, GWL_EXSTYLE, WS_EX_TOOLWINDOW | WS_EX_TOPMOST | (focus ? 0 : WS_EX_NOACTIVATE));
        SetWindowRgn(g_hwnd, CreateRoundRectRgn(0, 0, w + 1, h + 1, (int)(36 * g_app.scale), (int)(36 * g_app.scale)), FALSE);
        SetWindowPos(g_hwnd, HWND_TOPMOST, x, y, w, h, SWP_FRAMECHANGED | SWP_SHOWWINDOW | (focus ? 0 : SWP_NOACTIVATE));
        if (focus) {  // a fullscreen game holds the mouse; taking focus lets taps reach the panel
            SetForegroundWindow(g_hwnd);
            SetActiveWindow(g_hwnd);
        }
        Log("mini panel %dx%d at %d,%d (focus %d)", w, h, x, y, focus ? 1 : 0);
        g_statMini++;
        Event("mini panel opened, foreground now %p (ours %p)", (void*)GetForegroundWindow(), (void*)g_hwnd);
    }
    g_app.settingsDirty = true;
}

// the open/close key: bubble -> mini panel -> bubble; from the full panel back to the bubble
static void TogglePanel() { SetMode(g_mode == Mode::Bubble || g_mode == Mode::Hidden ? Mode::Mini : Mode::Bubble); }

// ---- shortcuts ---------------------------------------------------------------------------------
// Each key is registered with Windows so it works while the game has focus. A key Windows refuses
// (already taken) is watched with GetAsyncKeyState instead. While our panel has focus, keys come from
// the window's own key messages, so typing in the panel never triggers anything by mistake.
struct Binding {
    int id, vk, mods, entry;  // entry -1 = open/close panel
    bool registered, down;
};
static std::vector<Binding> g_bind;
static bool g_registered = false;

static void UnregisterAll() {
    for (auto& b : g_bind)
        if (b.registered) { UnregisterHotKey(g_hwnd, b.id); b.registered = false; }
    g_registered = false;
}

static void RegisterAll() {
    UnregisterAll();
    if (g_shotMode) return;
    const UINT kNoRepeat = 0x4000;  // MOD_NOREPEAT
    for (auto& b : g_bind) {
        b.registered = RegisterHotKey(g_hwnd, b.id, (UINT)b.mods | kNoRepeat, (UINT)b.vk) || RegisterHotKey(g_hwnd, b.id, (UINT)b.mods, (UINT)b.vk);
        if (!b.registered) Log("shortcut %s is taken by another program, watching it instead", HotkeyName(b.vk, b.mods).c_str());
    }
    g_registered = true;
}

static void RebuildBindings() {
    UnregisterAll();
    g_bind.clear();
    g_bind.push_back({HK_TOGGLE, g_app.settings.toggleVk, g_app.settings.toggleMods, -1, false, false});
    for (size_t i = 0; i < g_app.table.entries.size() && HK_ENTRY_BASE + (int)i < HK_ENTRY_MAX; i++) {
        const CtEntry& e = g_app.table.entries[i];
        if (e.hotkeyVk) g_bind.push_back({HK_ENTRY_BASE + (int)i, e.hotkeyVk, e.hotkeyMods, (int)i, false, false});
    }
    if (!g_panelFocused) RegisterAll();
}

static void Trigger(const Binding& b) {
    Event("shortcut %s -> %s", HotkeyName(b.vk, b.mods).c_str(), b.entry < 0 ? "panel" : "cheat");
    if (b.entry < 0) TogglePanel();
    else g_app.ToggleEntry((size_t)b.entry);
}

static int CurrentMods(bool async) {
    auto down = [async](int vk) { return async ? (GetAsyncKeyState(vk) & 0x8000) != 0 : (GetKeyState(vk) & 0x8000) != 0; };
    return (down(VK_CONTROL) ? MOD_CONTROL : 0) | (down(VK_MENU) ? MOD_ALT : 0) | (down(VK_SHIFT) ? MOD_SHIFT : 0);
}

static void PollUnregistered() {
    if (g_panelFocused || !g_registered) return;
    for (size_t i = 0; i < g_bind.size(); i++) {
        Binding& b = g_bind[i];
        if (b.registered) continue;
        bool now = (GetAsyncKeyState(b.vk) & 0x8000) != 0 && CurrentMods(true) == b.mods;
        bool fire = now && !b.down;
        b.down = now;
        if (fire) { Binding copy = b; Trigger(copy); return; }  // Trigger may rebuild the list
    }
}

// A fullscreen game can hold the mouse so the bubble never gets mouse messages. Watch the button and
// the cursor ourselves: a short press on the bubble that no message reported is still a tap.
static void PollBubbleTap() {
    static bool wasDown = false, pressOnBubble = false;
    static POINT start = {};
    static DWORD startTick = 0;
    bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    POINT c;
    GetCursorPos(&c);
    RECT r;
    bool inside = g_mode == Mode::Bubble && !g_bubbleHidden && GetWindowRect(g_hwnd, &r) && PtInRect(&r, c);
    if (down && !wasDown) {
        pressOnBubble = inside;
        if (g_mode == Mode::Bubble) {
            RECT br = {};
            GetWindowRect(g_hwnd, &br);
            Event("button down at %ld,%ld  bubble %ld,%ld-%ld,%ld  inside=%d", c.x, c.y, br.left, br.top, br.right, br.bottom, inside ? 1 : 0);
            if (inside) g_statPollPress++;
        }
        start = c;
        startTick = GetTickCount();
        g_msgSawPress = false;
    }
    if (!down && wasDown && pressOnBubble) {
        pressOnBubble = false;
        int tol = std::max(14, BubbleSize() / 4);
        bool tap = abs(c.x - start.x) <= tol && abs(c.y - start.y) <= tol && GetTickCount() - startTick < 800;
        if (tap && !g_msgSawPress && !g_drag && g_mode == Mode::Bubble) {
            Log("bubble tap seen by polling (the game holds the mouse)");
            Event("tap on the bubble seen by polling");
            g_statPollTap++;
            SetMode(Mode::Mini);
        }
    }
    wasDown = down;
}

// ---- tray icon and menu -----------------------------------------------------------------------
static void SyncTray() {
    bool want = g_app.settings.showTray && !g_shotMode;
    if (want == g_trayAdded) return;
    if (want) {
        g_nid = {};
        g_nid.cbSize = sizeof(g_nid);
        g_nid.hWnd = g_hwnd;
        g_nid.uID = 1;
        g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        g_nid.uCallbackMessage = WM_TRAY;
        g_nid.hIcon = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
        wcsncpy_s(g_nid.szTip, L"CT.ENGINE", _TRUNCATE);
        g_trayAdded = Shell_NotifyIconW(NIM_ADD, &g_nid) != FALSE;
        Log("tray icon %s", g_trayAdded ? "added" : "not available");
        if (!g_trayAdded) g_app.settings.showTray = false;
    } else {
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        g_trayAdded = false;
    }
}

static void ShowMenu() {
    bool ar = g_app.settings.arabic;
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, ar ? L"فتح اللوحة" : L"Open panel");
    AppendMenuW(m, MF_STRING, 4, ar ? L"إطفاء الكل وإرجاع القيم" : L"All off, restore values");
    if (g_trayAdded) AppendMenuW(m, MF_STRING | (g_bubbleHidden ? 0 : MF_CHECKED), 2, ar ? L"إظهار الدائرة العائمة" : L"Show floating bubble");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 3, ar ? L"خروج" : L"Exit");
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(g_hwnd);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY | (ar ? TPM_LAYOUTRTL : 0), p.x, p.y, 0, g_hwnd, nullptr);
    DestroyMenu(m);
    if (cmd == 1) SetMode(Mode::Panel);
    else if (cmd == 2) {
        g_bubbleHidden = !g_bubbleHidden;
        if (g_mode == Mode::Bubble) ShowWindow(g_hwnd, g_bubbleHidden ? SW_HIDE : SW_SHOWNOACTIVATE);
    } else if (cmd == 3) g_app.wantExit = true;
    else if (cmd == 4) g_app.RestoreAll();
}

// ---- window procedure ---------------------------------------------------------------------------
static bool IsModifierKey(WPARAM vk) {
    return vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_LCONTROL || vk == VK_RCONTROL ||
           vk == VK_LMENU || vk == VK_RMENU || vk == VK_LWIN || vk == VK_RWIN || vk == VK_CAPITAL || vk == VK_NUMLOCK;
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_mode != Mode::Bubble && ImGui::GetCurrentContext() && ImGui::GetIO().BackendPlatformUserData && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return true;
    switch (msg) {
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) { g_resizeW = LOWORD(lp); g_resizeH = HIWORD(lp); }
            return 0;
        case WM_ACTIVATE:
            g_panelFocused = LOWORD(wp) != WA_INACTIVE && g_mode == Mode::Panel;
            if (g_panelFocused) UnregisterAll();  // keys go to the panel itself while it is in front
            else RegisterAll();
            break;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (IsModifierKey(wp)) break;
            if (g_app.captureTarget != -2) {
                g_app.OnKeyCaptured((int)wp, CurrentMods(false));
                return 0;
            }
            if (g_panelFocused && !(lp & (1 << 30)) && !ImGui::GetIO().WantTextInput) {
                int mods = CurrentMods(false);
                for (auto& b : g_bind)
                    if (b.vk == (int)wp && b.mods == mods) { Binding copy = b; Trigger(copy); return 0; }
            }
            if (msg == WM_SYSKEYDOWN) break;
            return 0;
        case WM_XBUTTONDOWN:
            if (g_app.captureTarget != -2) {
                g_app.OnKeyCaptured(HIWORD(wp) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2, CurrentMods(false));
                return TRUE;
            }
            break;
        case WM_NCHITTEST:
            if (g_mode == Mode::Panel) {
                POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
                ScreenToClient(hwnd, &p);
                float s = g_app.scale;
                int w = PanelW();
                if (p.y >= 0 && p.y < (int)(78 * s)) {
                    int bx0 = g_app.Rtl() ? (int)(20 * s) : w - (int)(64 * s);  // leave the minimize button clickable
                    if (!(p.x >= bx0 && p.x <= bx0 + (int)(44 * s))) return HTCAPTION;
                }
                return HTCLIENT;
            }
            if (g_mode == Mode::Mini) {  // drag the mini panel by its header, away from its buttons
                POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
                ScreenToClient(hwnd, &p);
                float s = g_app.scale;
                int w = MiniW(), btn = (int)(92 * s);
                bool onButtons = g_app.Rtl() ? p.x < btn : p.x > w - btn;
                if (p.y >= 0 && p.y < (int)(46 * s) && !onButtons) return HTCAPTION;
                return HTCLIENT;
            }
            break;
        case WM_MOUSEACTIVATE:
            if (g_mode == Mode::Bubble) return MA_NOACTIVATE;  // never steal focus from the game
            if (g_mode == Mode::Mini) return g_app.settings.focusMini ? MA_ACTIVATE : MA_NOACTIVATE;
            break;
        case WM_LBUTTONDOWN:
            if (g_mode == Mode::Bubble) {
                SetCapture(hwnd);
                g_drag = true;
                g_msgSawPress = true;
                g_dragStartTick = GetTickCount();
                g_statMsgPress++;
                Event("bubble got a mouse message (press)");
                g_dragMoved = false;
                GetCursorPos(&g_dragStart);
                RECT r;
                GetWindowRect(hwnd, &r);
                g_winStart = {r.left, r.top};
                return 0;
            }
            break;
        case WM_MOUSEMOVE:
            if (g_mode == Mode::Bubble && g_drag) {
                POINT p;
                GetCursorPos(&p);
                int dx = p.x - g_dragStart.x, dy = p.y - g_dragStart.y;
                int tol = std::max(14, BubbleSize() / 4);  // fingers wobble: small moves still count as a tap
                if (abs(dx) > tol || abs(dy) > tol) g_dragMoved = true;
                if (g_dragMoved) SetWindowPos(hwnd, HWND_TOPMOST, g_winStart.x + dx, g_winStart.y + dy, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
                return 0;
            }
            break;
        case WM_LBUTTONUP:
            if (g_mode == Mode::Bubble && g_drag) {
                g_drag = false;
                ReleaseCapture();
                if (g_dragMoved) { SaveCurrentPos(); g_app.settingsDirty = true; }
                else SetMode(Mode::Mini);  // a tap opens the small panel over the game
                return 0;
            }
            break;
        case WM_RBUTTONUP:
            if (g_mode == Mode::Bubble) { ShowMenu(); return 0; }
            break;
        case WM_HOTKEY:
            for (auto& b : g_bind)
                if (b.id == (int)wp) { Binding copy = b; Trigger(copy); break; }
            return 0;
        case WM_TRAY:
            if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == WM_LBUTTONDBLCLK) SetMode(Mode::Panel);
            else if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU) ShowMenu();
            return 0;
        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == SC_KEYMENU) return 0;
            break;
        case WM_CLOSE:
            SetMode(Mode::Bubble);  // closing hides to the bubble; exit is in the menu and settings
            return 0;
        case WM_DESTROY:
            if (hwnd == g_hwnd && !g_shotMode) PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static HWND CreateMainWindow() {
    return CreateWindowExW(WS_EX_APPWINDOW, L"CT.ENGINE.window", L"CT.ENGINE", WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU, 100, 100, kPanelW, kPanelH, nullptr, nullptr,
                           g_inst, nullptr);
}

// ---- rendering -----------------------------------------------------------------------------------
static void RenderFrame(Mode kind) {
    if (g_resizeW && g_resizeH) {
        RenderResize(g_resizeW, g_resizeH);
        g_resizeW = g_resizeH = 0;
    }
    RenderNewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    if (kind == Mode::Bubble) UiDrawBubble(g_app);
    else if (kind == Mode::Mini) UiDrawMini(g_app);
    else UiDrawPanel(g_app);
    ImGui::Render();
    RECT r;
    GetClientRect(g_hwnd, &r);
    RenderDraw(r.right, r.bottom);
}

// Renders each screen and saves PNGs (used by the automated checks on GitHub).
static int RunScreenshots(const std::wstring& dir, const std::wstring& ct) {
    CreateDirectoryW(dir.c_str(), nullptr);
    std::string err;
    if (!ct.empty()) g_app.LoadCt(ToUtf8(ct), err);
    for (int i = 0; i < 20 && !g_app.proc.Attached(); i++) { g_app.Tick(); Sleep(100); }
    auto sized = [](int w, int h) {  // top-left corner, so the whole window is on screen (OpenGL reads only visible pixels)
        SetWindowPos(g_hwnd, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    };
    int fails = 0;
    auto shot = [&](const wchar_t* name, Mode kind) {
        std::vector<uint8_t> px;
        int w = 0, h = 0;
        for (int f = 0; f < 4; f++) {
            g_app.Tick();
            RenderFrame(kind);
            if (f == 3 && !RenderReadPixels(px, w, h)) px.clear();
            RenderPresent(false);
        }
        if (px.empty() || !SavePng(dir + L"\\" + name + L".png", px, w, h)) { fails++; Log("screenshot %s failed", ToUtf8(name).c_str()); }
    };
    g_app.scale = 1.0f;
    UiApplyStyle(g_app);
    sized(PanelW(), PanelH());
    ShowWindow(g_hwnd, SW_SHOWNOACTIVATE);  // OpenGL only draws into a visible window
    for (size_t i = 0; i < g_app.table.entries.size(); i++)
        if (g_app.table.entries[i].IsValue()) { g_app.ToggleEntry(i); break; }
    for (size_t i = 0; i < g_app.table.entries.size(); i++)  // a plain letter key, as used in Winlator
        if (g_app.table.entries[i].description == "Ammo") g_app.table.entries[i].hotkeyVk = 'G', g_app.table.entries[i].hotkeyMods = 0;
    g_app.toast.clear();
    shot(L"1-cheats", Mode::Panel);
    g_app.showProcessPicker = true;
    g_app.procList = ListProcesses();
    shot(L"2-choose-game", Mode::Panel);
    g_app.showProcessPicker = false;
    for (size_t i = 0; i < g_app.table.entries.size(); i++)
        if (g_app.table.entries[i].IsValue()) { g_app.editIndex = (int)i; snprintf(g_app.editBuf, sizeof(g_app.editBuf), "999999"); break; }
    shot(L"3-edit-value", Mode::Panel);
    g_app.editIndex = -1;
    g_app.captureTarget = 2;
    shot(L"3b-pick-key", Mode::Panel);
    g_app.captureTarget = -2;
    g_app.screen = Screen::Scanner;
    snprintf(g_app.scanValue, sizeof(g_app.scanValue), "500");
    if (g_app.proc.Attached()) {
        g_app.scanner.FirstScan(&g_app.proc, ScanType::Int32, "500");
        g_app.scanner.Wait();
    }
    shot(L"4-scanner", Mode::Panel);
    g_app.screen = Screen::Settings;
    shot(L"5-settings", Mode::Panel);
    g_app.settings.arabic = false;
    g_app.settings.theme = 1;
    g_app.screen = Screen::Cheats;
    shot(L"6-cheats-english-pink", Mode::Panel);
    g_app.settings.arabic = true;
    g_app.settings.theme = 0;
    // games: library and the exe list of a folder (the CT's folder holds TestGame.exe)
    std::string gdir = DirName(ToUtf8(ct));
    g_app.settings.library = {{gdir + "\\TestGame.exe", ToUtf8(ct)}, {gdir + "\\unit_tests.exe", ""}};
    g_app.screen = Screen::Games;
    shot(L"8-games", Mode::Panel);
    g_app.folderPicked = gdir;
    g_app.folderExes = GameExeCandidates(PlatformListFiles(gdir, ".exe", 2));
    g_app.showFolderPick = true;
    shot(L"8b-folder-exes", Mode::Panel);
    g_app.showFolderPick = false;
    g_app.OpenBrowser(BrowseMode::GameExe);
    g_app.BrowserEnter("");
    shot(L"8c-browser-drives", Mode::Panel);
    g_app.BrowserEnter(gdir);
    shot(L"8d-browser-folder", Mode::Panel);
    g_app.browserOpen = false;
    g_app.screen = Screen::Cheats;
    sized(MiniW(), MiniH());
    shot(L"9-mini-panel", Mode::Mini);
    sized(BubbleSize(), BubbleSize());
    shot(L"7-bubble", Mode::Bubble);
    ShowWindow(g_hwnd, SW_HIDE);
    return fails ? 3 : 0;
}

static const char* ModeName(Mode m) { return m == Mode::Panel ? "panel" : m == Mode::Bubble ? "bubble" : m == Mode::Mini ? "mini" : "hidden"; }

std::string PlatformDiagnostics() {
    std::string r;
    char b[512];
    typedef const char*(__cdecl * WineVer)();
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    WineVer wv = nt ? (WineVer)GetProcAddress(nt, "wine_get_version") : nullptr;
    snprintf(b, sizeof(b), "os=%s%s%s\r\n", wv ? "Wine " : "Windows", wv ? wv() : "", !wv ? "" : RunningUnderBox64() ? " (Box64, Android)" : " (Linux PC)");
    r += b;
    BOOL wow = FALSE;
    IsWow64Process(GetCurrentProcess(), &wow);
    snprintf(b, sizeof(b), "drawing=%s dpi=%.2f scale=%.2f mode=%s bubble_hidden=%d square_bubble=%d\r\n", RenderName(), g_dpi, g_app.scale, ModeName(g_mode), g_bubbleHidden ? 1 : 0,
             g_app.squareBubble ? 1 : 0);
    r += b;
    RECT wa = WorkArea(), wr = {};
    GetWindowRect(g_hwnd, &wr);
    snprintf(b, sizeof(b), "screen=%dx%d work=%ld,%ld-%ld,%ld window=%ld,%ld-%ld,%ld\r\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), wa.left, wa.top, wa.right, wa.bottom,
             wr.left, wr.top, wr.right, wr.bottom);
    r += b;
    HWND fg = GetForegroundWindow();
    wchar_t title[128] = {0}, cls[64] = {0};
    DWORD fpid = 0;
    if (fg) { GetWindowTextW(fg, title, 128); GetClassNameW(fg, cls, 64); GetWindowThreadProcessId(fg, &fpid); }
    RECT fr = {};
    if (fg) GetWindowRect(fg, &fr);
    snprintf(b, sizeof(b), "foreground=\"%s\" class=%s pid=%lu rect=%ld,%ld-%ld,%ld ours=%d\r\n", ToUtf8(title).c_str(), ToUtf8(cls).c_str(), fpid, fr.left, fr.top, fr.right, fr.bottom,
             fg == g_hwnd ? 1 : 0);
    r += b;
    snprintf(b, sizeof(b), "settings: tray=%d(added %d) focus_mini=%d browser=%d renderer=%d topmost=%d bubble=%d opacity=%d\r\n", g_app.settings.showTray ? 1 : 0, g_trayAdded ? 1 : 0,
             g_app.settings.focusMini ? 1 : 0, g_app.settings.builtinBrowser ? 1 : 0, g_app.settings.renderer, g_app.settings.panelTopmost ? 1 : 0, g_app.settings.bubbleSize,
             g_app.settings.bubbleOpacity);
    r += b;
    snprintf(b, sizeof(b), "input: bubble_messages=%d bubble_polled_presses=%d polled_taps=%d mini_opened=%d\r\n", g_statMsgPress, g_statPollPress, g_statPollTap, g_statMini);
    r += b;
    r += "shortcuts:";
    for (auto& k : g_bind) r += " " + HotkeyName(k.vk, k.mods) + (k.registered ? "(ok)" : g_registered ? "(watched)" : "(off: panel focused)");
    r += "\r\n\r\n[events]\r\n";
    for (auto& e : g_events) r += e + "\r\n";
    r += "\r\n[log]\r\n";
    std::string log;
    if (g_logFile) fflush(g_logFile);
    FILE* f = _wfopen(LogPath().c_str(), L"rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        long start = n > 12000 ? n - 12000 : 0;
        fseek(f, start, SEEK_SET);
        log.resize((size_t)(n - start));
        if (!log.empty()) log.resize(fread(&log[0], 1, log.size(), f));
        fclose(f);
    }
    for (char ch : log) r += ch == '\n' ? std::string("\r\n") : std::string(1, ch);
    return r;
}

// ---- entry point ------------------------------------------------------------------------------
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    g_inst = inst;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args(argv, argv + argc);
    LocalFree(argv);
    auto arg = [&](size_t i) { return i < args.size() ? args[i] : std::wstring(); };
    auto has = [&](const wchar_t* f) { return std::find(args.begin(), args.end(), std::wstring(f)) != args.end(); };
    bool selftest = arg(1) == L"--selftest";
    g_shotMode = arg(1) == L"--shot";

    if (g_shotMode) CreateDirectoryW(arg(2).c_str(), nullptr);
    if (!selftest && arg(1) != L"--selftest-launch" && arg(1) != L"--selftest-update" && arg(1) != L"--selftest-touch") g_logFile = _wfopen((g_shotMode ? arg(2) + L"\\CT.ENGINE.log" : LogPath()).c_str(), L"w");
    SetUnhandledExceptionFilter(CrashFilter);
    Log("CT.ENGINE %s starting", CT_VERSION);
    {
        typedef const char*(__cdecl * WineVer)();
        HMODULE nt = GetModuleHandleW(L"ntdll.dll");
        WineVer wv = nt ? (WineVer)GetProcAddress(nt, "wine_get_version") : nullptr;
        Log("system: %s", wv ? (std::string("Wine ") + wv()).c_str() : "Windows");
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool justUpdated = has(L"--updated") || has(L"--rolledback") || has(L"--elevated");  // the previous copy is closing
    if (!selftest && !g_shotMode && arg(1) != L"--selftest-launch" && arg(1) != L"--selftest-update" && arg(1) != L"--selftest-touch") {
        HANDLE mtx = CreateMutexW(nullptr, TRUE, L"CT.ENGINE.single.instance");
        for (int i = 0; justUpdated && mtx && GetLastError() == ERROR_ALREADY_EXISTS && i < 40; i++) {  // the previous version is closing
            CloseHandle(mtx);
            Sleep(150);
            mtx = CreateMutexW(nullptr, TRUE, L"CT.ENGINE.single.instance");
        }
        if (mtx && GetLastError() == ERROR_ALREADY_EXISTS) {
            HWND other = FindWindowW(L"CT.ENGINE.window", nullptr);
            DWORD_PTR res = 0;
            if (other && SendMessageTimeoutW(other, WM_TRAY, 0, WM_LBUTTONUP, SMTO_ABORTIFHUNG, 2000, &res)) {
                Log("already running, showed the other copy");
                return 0;
            }
            Log("an older copy did not answer, starting anyway");
        }
    }
    g_app.settings.Load();
    if (selftest) return RunSelfTest(g_app, arg(2), ToUtf8(arg(3)), arg(4).empty() ? L"selftest.log" : arg(4));
    if (arg(1) == L"--selftest-launch") return RunLaunchTest(g_app, arg(2), arg(3).empty() ? L"launchtest.log" : arg(3));
    if (arg(1) == L"--selftest-touch") return RunTouchTest(g_app, arg(2), arg(3).empty() ? L"touchtest.log" : arg(3));
    if (arg(1) == L"--selftest-update") return RunUpdateTest(g_app, arg(2).empty() ? L"updatetest.log" : arg(2));

    ImGui_ImplWin32_EnableDpiAwareness();
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wc.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW);
    wc.lpszClassName = L"CT.ENGINE.window";
    RegisterClassExW(&wc);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    void* fdata;
    DWORD fsize;
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    if (LoadRc(IDR_FONT_REGULAR, &fdata, &fsize)) g_app.fontRegular = io.Fonts->AddFontFromMemoryTTF(fdata, (int)fsize, 16.0f, &cfg);
    if (LoadRc(IDR_FONT_BOLD, &fdata, &fsize)) g_app.fontBold = io.Fonts->AddFontFromMemoryTTF(fdata, (int)fsize, 16.0f, &cfg);
    if (!g_app.fontRegular) g_app.fontRegular = io.Fonts->AddFontDefault();
    if (!g_app.fontBold) g_app.fontBold = g_app.fontRegular;
    DecodeLogo();

    // drawing engine: OpenGL inside Wine (Winlator/GameHub), DirectX 11 on Windows; the other one if the first fails
    Backend first = RunningUnderWine() ? Backend::OpenGL : Backend::DX11;
    if (g_app.settings.renderer == 1) first = Backend::DX11;
    if (g_app.settings.renderer == 2) first = Backend::OpenGL;
    if (has(L"--dx11")) first = Backend::DX11;
    if (has(L"--opengl")) first = Backend::OpenGL;
    Backend order[2] = {first, first == Backend::DX11 ? Backend::OpenGL : Backend::DX11};
    std::string errs;
    for (Backend b : order) {
        g_hwnd = CreateMainWindow();
        if (!g_hwnd) { Log("CreateWindow failed (error %lu)", GetLastError()); break; }
        std::string err;
        Log("trying %s", b == Backend::DX11 ? "DirectX 11" : "OpenGL");
        if (RenderInit(g_hwnd, b, err)) break;
        errs += std::string(b == Backend::DX11 ? "DirectX 11: " : "OpenGL: ") + err + "\n";
        HWND dead = g_hwnd;
        g_hwnd = nullptr;
        DestroyWindow(dead);  // a fresh window for the next engine
    }
    if (!g_hwnd || RenderBackend() == Backend::None) {
        Log("no drawing engine works");
        std::wstring m = L"تعذر تشغيل الرسم (DirectX 11 و OpenGL)\nNo drawing engine works.\n\n" + ToWide(errs) + L"\n" + LogPath();
        MessageBoxW(nullptr, m.c_str(), L"CT.ENGINE", MB_ICONERROR);
        return 1;
    }
    g_app.rendererName = RenderName();
    g_app.squareBubble = RunningUnderWine();  // Winlator's X server ignores window shapes
    Log("drawing with %s", RenderName());
    ImGui_ImplWin32_Init(g_hwnd);
    g_dpi = ImGui_ImplWin32_GetDpiScaleForHwnd(g_hwnd);
    if (g_dpi < 0.5f) g_dpi = 1.0f;
    ComputeScale();
    if (!g_logoPx.empty()) {
        g_app.logoTex = RenderCreateTexture(g_logoPx.data(), (int)g_logoW, (int)g_logoH);
        g_app.logoAspect = (float)g_logoW / (float)g_logoH;
    }
    UiApplyStyle(g_app);

    if (g_shotMode) {
        std::wstring ct = arg(3).rfind(L"--", 0) == 0 ? L"" : arg(3);
        int rc = RunScreenshots(arg(2), ct);
        Log("screenshots done, code %d", rc);
        ImGui_ImplWin32_Shutdown();
        RenderShutdown();
        ImGui::DestroyContext();
        DestroyWindow(g_hwnd);
        if (g_logFile) fclose(g_logFile);
        return rc;
    }

    SyncTray();
    if (!g_app.settings.lastCt.empty()) {
        std::string err;
        if (!g_app.LoadCt(g_app.settings.lastCt, err)) Log("last CT not loaded: %s", err.c_str());
    }
    g_app.TryAutoAttach();
    RebuildBindings();
    if (g_app.settings.autoUpdate) g_app.updater.Check();
    SetMode(has(L"--tray") ? Mode::Bubble : Mode::Panel);
    g_app.toast.clear();
    Updater::CleanupAfterUpdate();
    if (has(L"--updated")) {
        std::string from;
        for (size_t i = 0; i + 1 < args.size(); i++)
            if (args[i] == L"--updated") from = ToUtf8(args[i + 1]);
        g_app.Toast(std::string(g_app.settings.arabic ? "تم التحديث إلى " : "Updated to ") + CT_VERSION + (from.empty() ? "" : "  (" + from + ")"));
        g_app.toastUntil = PlatformTime() + 6;
        Log("started after an update from %s", from.c_str());
    }
    if (has(L"--elevated"))
        g_app.Toast(PlatformIsElevated() ? (g_app.settings.arabic ? "البرنامج شغال كمسؤول" : "Running as administrator")
                                         : (g_app.settings.arabic ? "ما انطت صلاحيات المسؤول" : "Administrator rights were not given"));
    if (has(L"--rolledback")) g_app.Toast(std::string(g_app.settings.arabic ? "رجعت للإصدار " : "Back to version ") + CT_VERSION);
    Log("ready");

    double lastTick = 0, lastTop = 0, lastSave = 0;
    int lastTheme = g_app.settings.theme, lastBubble = g_app.settings.bubbleSize, lastOpacity = g_app.settings.bubbleOpacity;
    bool lastTopmost = g_app.settings.panelTopmost;
    Updater::State lastUpd = Updater::Idle;
    bool running = true;
    while (running) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) running = false;
        }
        if (!running) break;
        double now = PlatformTime();
        if (now - lastTick >= 0.1) { g_app.Tick(); lastTick = now; }
        PollUnregistered();
        PollBubbleTap();
        if (g_app.updater.GetState() != lastUpd) {
            lastUpd = g_app.updater.GetState();
            if (lastUpd == Updater::Downloading && g_app.settings.autoInstall)
                g_app.Toast(std::string(g_app.settings.arabic ? "جاري تحميل التحديث " : "Downloading update ") + g_app.updater.Latest());
            if (lastUpd == Updater::Ready && g_app.updateRequested && g_app.UpdateMustWait())
                g_app.Toast(g_app.settings.arabic ? "التحديث جاهز، يتثبت لمن تسد اللعبة" : "Update ready, installs when the game closes");
        }
        if (g_app.wantExit) { DestroyWindow(g_hwnd); g_app.wantExit = false; continue; }
        if (g_app.wantInstall || g_app.wantRollback) {  // swap the exe, start the other version, close this one
            bool roll = g_app.wantRollback;
            g_app.wantInstall = g_app.wantRollback = false;
            g_app.settings.Save();
            std::string err;
            bool ok = roll ? Updater::Rollback(err) : g_app.updater.Install(err);
            if (ok) { Log(roll ? "rolled back, restarting" : "update installed, restarting"); DestroyWindow(g_hwnd); continue; }
            g_app.updateRequested = false;
            g_app.Toast(std::string(g_app.settings.arabic ? "ما تم التحديث: " : "Not updated: ") + err);
            Log("update/rollback failed: %s", err.c_str());
        }
        if (g_app.wantBubble) { g_app.wantBubble = false; SetMode(Mode::Bubble); }
        if (g_app.wantPanel) { g_app.wantPanel = false; SetMode(Mode::Panel); }
        if (g_mode == Mode::Mini) {  // grow or shrink with the number of cheats
            static int lastH = 0;
            int h = MiniH();
            RECT r;
            GetWindowRect(g_hwnd, &r);
            if (h != r.bottom - r.top && h != lastH) {
                SetWindowRgn(g_hwnd, CreateRoundRectRgn(0, 0, MiniW() + 1, h + 1, (int)(36 * g_app.scale), (int)(36 * g_app.scale)), FALSE);
                SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, MiniW(), h, SWP_NOMOVE | SWP_NOACTIVATE);
            }
            lastH = h;
        }
        if (g_app.hotkeysDirty) { RebuildBindings(); g_app.hotkeysDirty = false; }
        SyncTray();
        if (lastTopmost != g_app.settings.panelTopmost && g_mode == Mode::Panel)
            SetWindowPos(g_hwnd, g_app.settings.panelTopmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        lastTopmost = g_app.settings.panelTopmost;
        if (lastTheme != g_app.settings.theme || lastBubble != g_app.settings.bubbleSize || lastOpacity != g_app.settings.bubbleOpacity) {
            lastTheme = g_app.settings.theme;
            lastBubble = g_app.settings.bubbleSize;
            lastOpacity = g_app.settings.bubbleOpacity;
            g_app.settingsDirty = true;
        }
        if (g_app.settingsDirty && now - lastSave > 1.0) {
            SaveCurrentPos();
            g_app.settings.Save();
            g_app.settingsDirty = false;
            lastSave = now;
        }
        if ((g_mode == Mode::Bubble || g_mode == Mode::Mini) && now - lastTop > 1.0 && !g_drag) {  // games like to cover topmost windows
            if (!g_bubbleHidden) SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            lastTop = now;
        }
        if (g_mode == Mode::Hidden || (g_mode == Mode::Bubble && g_bubbleHidden)) { Sleep(30); continue; }
        RenderFrame(g_mode);
        RenderPresent(true);
        if (g_mode == Mode::Bubble) Sleep(15);  // the bubble barely changes; keep the game's frame rate
    }
    Log("exit");
    SaveCurrentPos();
    g_app.settings.Save();
    if (g_trayAdded) Shell_NotifyIconW(NIM_DELETE, &g_nid);
    UnregisterAll();
    ImGui_ImplWin32_Shutdown();
    RenderShutdown();
    ImGui::DestroyContext();
    CoUninitialize();
    if (g_logFile) fclose(g_logFile);
    return 0;
}
