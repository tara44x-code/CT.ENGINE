// CT.ENGINE - window, DirectX 11, tray icon, floating bubble and hotkeys
// Developer: مهند سات لنك  ·  https://github.com/tara44x-code/CT.ENGINE
#include "winutil.h"

#include <commdlg.h>
#include <d3d11.h>
#include <shellapi.h>
#include <wincodec.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "../third_party/imgui/backends/imgui_impl_dx11.h"
#include "../third_party/imgui/backends/imgui_impl_win32.h"
#include "../third_party/imgui/imgui.h"
#include "app.h"
#include "ui.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
int RunSelfTest(App& app, const std::wstring& ctPath, const std::string& exeName, const std::wstring& logPath);

#define IDI_APP 1
#define IDR_FONT_REGULAR 101
#define IDR_FONT_BOLD 102
#define IDR_LOGO 103
#define WM_TRAY (WM_APP + 1)
#define HK_TOGGLE 1
#define HK_ENTRY_BASE 100

enum class Mode { Panel, Bubble, Hidden };

static App g_app;
static HWND g_hwnd = nullptr;
static Mode g_mode = Mode::Hidden;
static ID3D11Device* g_dev = nullptr;
static ID3D11DeviceContext* g_ctx = nullptr;
static IDXGISwapChain* g_swap = nullptr;
static ID3D11RenderTargetView* g_rtv = nullptr;
static ID3D11ShaderResourceView* g_logoSrv = nullptr;
static UINT g_resizeW = 0, g_resizeH = 0;
static NOTIFYICONDATAW g_nid = {};
static bool g_bubbleHidden = false;
static float g_dpi = 1.0f;
static bool g_shotMode = false;
// bubble dragging
static bool g_drag = false, g_dragMoved = false;
static POINT g_dragStart = {}, g_winStart = {};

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

bool PlatformOpenCtDialog(std::string& path) {
    wchar_t file[MAX_PATH * 4] = {0};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = L"Cheat Engine table (*.CT)\0*.CT;*.ct\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH * 4;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    // keep the dialog above our always-on-top panel
    SetWindowPos(g_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    BOOL ok = GetOpenFileNameW(&ofn);
    if (g_app.settings.panelTopmost) SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (!ok) return false;
    path = ToUtf8(file);
    return true;
}

void PlatformOpenUrl(const std::string& url) { ShellExecuteW(nullptr, L"open", ToWide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void PlatformNotify(const std::string& text) {
    // a tray balloon only while the panel is hidden; the panel shows its own toast
    if (g_mode == Mode::Panel || g_shotMode || !g_nid.cbSize) return;
    NOTIFYICONDATAW n = g_nid;
    n.uFlags = NIF_INFO;
    wcsncpy_s(n.szInfoTitle, L"CT.ENGINE", _TRUNCATE);
    wcsncpy_s(n.szInfo, ToWide(text).c_str(), _TRUNCATE);
    n.dwInfoFlags = NIIF_NONE | NIIF_NOSOUND;
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

std::string HotkeyName(int vk) {
    if (vk >= VK_F1 && vk <= VK_F24) return "Ctrl+F" + std::to_string(vk - VK_F1 + 1);
    return "?";
}

// ---- resources ------------------------------------------------------------------------
static bool LoadRc(int id, void** data, DWORD* size) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    if (!r) return false;
    HGLOBAL g = LoadResource(nullptr, r);
    if (!g) return false;
    *data = LockResource(g);
    *size = SizeofResource(nullptr, r);
    return *data && *size;
}

static void LoadLogo() {
    void* data;
    DWORD size;
    if (!LoadRc(IDR_LOGO, &data, &size)) return;
    IWICImagingFactory* f = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return;
    IWICStream* st = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* fr = nullptr;
    IWICFormatConverter* cv = nullptr;
    UINT w = 0, h = 0;
    std::vector<BYTE> px;
    if (SUCCEEDED(f->CreateStream(&st)) && SUCCEEDED(st->InitializeFromMemory((BYTE*)data, size)) &&
        SUCCEEDED(f->CreateDecoderFromStream(st, nullptr, WICDecodeMetadataCacheOnLoad, &dec)) && SUCCEEDED(dec->GetFrame(0, &fr)) &&
        SUCCEEDED(f->CreateFormatConverter(&cv)) &&
        SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(cv->GetSize(&w, &h))) {
        px.resize((size_t)w * h * 4);
        if (FAILED(cv->CopyPixels(nullptr, w * 4, (UINT)px.size(), px.data()))) px.clear();
    }
    if (cv) cv->Release();
    if (fr) fr->Release();
    if (dec) dec->Release();
    if (st) st->Release();
    f->Release();
    if (px.empty()) return;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w;
    td.Height = h;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd = {px.data(), w * 4, 0};
    ID3D11Texture2D* tex = nullptr;
    if (FAILED(g_dev->CreateTexture2D(&td, &sd, &tex))) return;
    g_dev->CreateShaderResourceView(tex, nullptr, &g_logoSrv);
    tex->Release();
    g_app.logoTex = (unsigned long long)(uintptr_t)g_logoSrv;
    g_app.logoAspect = (float)w / (float)h;
}

// ---- D3D --------------------------------------------------------------------------------
static void CreateRT() {
    ID3D11Texture2D* bb = nullptr;
    if (SUCCEEDED(g_swap->GetBuffer(0, IID_PPV_ARGS(&bb)))) {
        g_dev->CreateRenderTargetView(bb, nullptr, &g_rtv);
        bb->Release();
    }
}
static void CleanupRT() {
    if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
}

static bool CreateDevice(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 3, D3D11_SDK_VERSION, &sd, &g_swap, &g_dev, &got, &g_ctx);
    if (FAILED(hr))  // no GPU driver (virtual machines, some emulators): software renderer
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 3, D3D11_SDK_VERSION, &sd, &g_swap, &g_dev, &got, &g_ctx);
    if (FAILED(hr)) return false;
    CreateRT();
    return true;
}

static void CleanupDevice() {
    CleanupRT();
    if (g_logoSrv) g_logoSrv->Release();
    if (g_swap) g_swap->Release();
    if (g_ctx) g_ctx->Release();
    if (g_dev) g_dev->Release();
}

// ---- window modes ---------------------------------------------------------------------------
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

static void ComputeScale() {
    RECT wa = WorkArea();
    float fit = (float)(wa.bottom - wa.top) * 0.96f / (float)kPanelH;
    g_app.scale = std::max(0.6f, std::min(g_dpi, fit));
}

static void SaveCurrentPos() {
    RECT r;
    if (!GetWindowRect(g_hwnd, &r)) return;
    if (g_mode == Mode::Panel) { g_app.settings.panelX = r.left; g_app.settings.panelY = r.top; }
    if (g_mode == Mode::Bubble) { g_app.settings.bubbleX = r.left; g_app.settings.bubbleY = r.top; }
}

static void Clamp(int& x, int& y, int w, int h) {
    RECT v = {GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN), 0, 0};
    v.right = v.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    v.bottom = v.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    x = std::max((int)v.left, std::min(x, (int)v.right - w));
    y = std::max((int)v.top, std::min(y, (int)v.bottom - h));
}

static void SetMode(Mode m) {
    if (g_mode != Mode::Hidden) SaveCurrentPos();
    g_mode = m;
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
    } else {
        int s = BubbleSize();
        int x = g_app.settings.bubbleX, y = g_app.settings.bubbleY;
        if (x == -1 && y == -1) { x = wa.right - s - 16; y = wa.top + (wa.bottom - wa.top) / 3; }
        Clamp(x, y, s, s);
        bool layered = g_app.settings.bubbleOpacity < 100;
        SetWindowLongPtrW(g_hwnd, GWL_EXSTYLE, WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | (layered ? WS_EX_LAYERED : 0));
        if (layered) SetLayeredWindowAttributes(g_hwnd, 0, (BYTE)(g_app.settings.bubbleOpacity * 255 / 100), LWA_ALPHA);
        SetWindowRgn(g_hwnd, CreateEllipticRgn(0, 0, s + 1, s + 1), FALSE);
        SetWindowPos(g_hwnd, HWND_TOPMOST, x, y, s, s, SWP_FRAMECHANGED | SWP_NOACTIVATE | (g_bubbleHidden ? 0 : SWP_SHOWWINDOW));
    }
    g_app.settingsDirty = true;
}

static void TogglePanel() {
    if (g_mode == Mode::Panel) SetMode(Mode::Bubble);
    else SetMode(Mode::Panel);
}

static void RegisterHotkeys() {
    for (int k = 0; k < 24; k++) UnregisterHotKey(g_hwnd, HK_ENTRY_BASE + k);
    UnregisterHotKey(g_hwnd, HK_TOGGLE);
    const UINT kNoRepeat = 0x4000;  // MOD_NOREPEAT
    if (!RegisterHotKey(g_hwnd, HK_TOGGLE, kNoRepeat, VK_INSERT)) RegisterHotKey(g_hwnd, HK_TOGGLE, 0, VK_INSERT);
    for (auto& e : g_app.table.entries) {
        if (e.hotkeyVk < VK_F1 || e.hotkeyVk > VK_F12) continue;
        int id = HK_ENTRY_BASE + (e.hotkeyVk - VK_F1);
        if (!RegisterHotKey(g_hwnd, id, MOD_CONTROL | kNoRepeat, e.hotkeyVk)) RegisterHotKey(g_hwnd, id, MOD_CONTROL, e.hotkeyVk);
    }
}

static void ShowTrayMenu() {
    bool ar = g_app.settings.arabic;
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, ar ? L"فتح اللوحة" : L"Open panel");
    AppendMenuW(m, MF_STRING | (g_bubbleHidden ? 0 : MF_CHECKED), 2, ar ? L"إظهار الدائرة العائمة" : L"Show floating bubble");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 3, ar ? L"خروج" : L"Exit");
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(g_hwnd);
    UINT flags = TPM_RETURNCMD | TPM_NONOTIFY | (ar ? TPM_LAYOUTRTL : 0);
    int cmd = TrackPopupMenu(m, flags, p.x, p.y, 0, g_hwnd, nullptr);
    DestroyMenu(m);
    if (cmd == 1) SetMode(Mode::Panel);
    else if (cmd == 2) {
        g_bubbleHidden = !g_bubbleHidden;
        if (g_mode == Mode::Bubble) ShowWindow(g_hwnd, g_bubbleHidden ? SW_HIDE : SW_SHOWNOACTIVATE);
    } else if (cmd == 3) g_app.wantExit = true;
}

static void AddTrayIcon() {
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAY;
    g_nid.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wcsncpy_s(g_nid.szTip, L"CT.ENGINE", _TRUNCATE);
    Shell_NotifyIconW(NIM_ADD, &g_nid);
}

// ---- window procedure -----------------------------------------------------------------------
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_mode != Mode::Bubble && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return true;
    switch (msg) {
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) { g_resizeW = LOWORD(lp); g_resizeH = HIWORD(lp); }
            return 0;
        case WM_NCHITTEST:
            if (g_mode == Mode::Panel) {
                POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
                ScreenToClient(hwnd, &p);
                float s = g_app.scale;
                int w = PanelW();
                if (p.y >= 0 && p.y < (int)(78 * s)) {
                    // leave the minimize button clickable
                    int bx0 = g_app.Rtl() ? (int)(20 * s) : w - (int)(64 * s);
                    if (!(p.x >= bx0 && p.x <= bx0 + (int)(44 * s))) return HTCAPTION;
                }
                return HTCLIENT;
            }
            break;
        case WM_MOUSEACTIVATE:
            if (g_mode == Mode::Bubble) return MA_NOACTIVATE;  // never steal focus from the game
            break;
        case WM_LBUTTONDOWN:
            if (g_mode == Mode::Bubble) {
                SetCapture(hwnd);
                g_drag = true;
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
                if (abs(dx) > 4 || abs(dy) > 4) g_dragMoved = true;
                if (g_dragMoved) SetWindowPos(hwnd, HWND_TOPMOST, g_winStart.x + dx, g_winStart.y + dy, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
                return 0;
            }
            break;
        case WM_LBUTTONUP:
            if (g_mode == Mode::Bubble && g_drag) {
                g_drag = false;
                ReleaseCapture();
                if (g_dragMoved) { SaveCurrentPos(); g_app.settingsDirty = true; }
                else SetMode(Mode::Panel);
                return 0;
            }
            break;
        case WM_RBUTTONUP:
            if (g_mode == Mode::Bubble) { ShowTrayMenu(); return 0; }
            break;
        case WM_HOTKEY:
            if (wp == HK_TOGGLE) TogglePanel();
            else if (wp >= HK_ENTRY_BASE && wp < HK_ENTRY_BASE + 24) {
                int vk = VK_F1 + (int)(wp - HK_ENTRY_BASE);
                for (size_t i = 0; i < g_app.table.entries.size(); i++)
                    if (g_app.table.entries[i].hotkeyVk == vk) { g_app.ToggleEntry(i); break; }
            }
            return 0;
        case WM_TRAY:
            if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == WM_LBUTTONDBLCLK) SetMode(Mode::Panel);
            else if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU) ShowTrayMenu();
            return 0;
        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == SC_KEYMENU) return 0;
            break;
        case WM_CLOSE:
            SetMode(Mode::Bubble);  // closing hides to the bubble; exit is in the tray menu and settings
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---- rendering ----------------------------------------------------------------------------------
static void RenderFrame(bool bubble) {
    if (g_resizeW && g_resizeH) {
        CleanupRT();
        g_swap->ResizeBuffers(0, g_resizeW, g_resizeH, DXGI_FORMAT_UNKNOWN, 0);
        g_resizeW = g_resizeH = 0;
        CreateRT();
    }
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    if (bubble) UiDrawBubble(g_app);
    else UiDrawPanel(g_app);
    ImGui::Render();
    const float clear[4] = {0.043f, 0.051f, 0.09f, 1.0f};
    g_ctx->OMSetRenderTargets(1, &g_rtv, nullptr);
    g_ctx->ClearRenderTargetView(g_rtv, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

static bool SaveBackbufferPng(const std::wstring& path) {
    ID3D11Texture2D* bb = nullptr;
    if (FAILED(g_swap->GetBuffer(0, IID_PPV_ARGS(&bb)))) return false;
    D3D11_TEXTURE2D_DESC d;
    bb->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    d.MiscFlags = 0;
    ID3D11Texture2D* st = nullptr;
    bool ok = false;
    if (SUCCEEDED(g_dev->CreateTexture2D(&d, nullptr, &st))) {
        g_ctx->CopyResource(st, bb);
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(g_ctx->Map(st, 0, D3D11_MAP_READ, 0, &m))) {
            std::vector<BYTE> px((size_t)d.Width * d.Height * 4);
            for (UINT y = 0; y < d.Height; y++) {
                const BYTE* src = (const BYTE*)m.pData + (size_t)y * m.RowPitch;
                BYTE* dst = &px[(size_t)y * d.Width * 4];
                for (UINT x = 0; x < d.Width; x++) {  // RGBA -> BGRA, opaque
                    dst[x * 4 + 0] = src[x * 4 + 2];
                    dst[x * 4 + 1] = src[x * 4 + 1];
                    dst[x * 4 + 2] = src[x * 4 + 0];
                    dst[x * 4 + 3] = 255;
                }
            }
            g_ctx->Unmap(st, 0);
            IWICImagingFactory* f = nullptr;
            IWICStream* s = nullptr;
            IWICBitmapEncoder* enc = nullptr;
            IWICBitmapFrameEncode* fr = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateStream(&s)) &&
                SUCCEEDED(s->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) && SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
                SUCCEEDED(enc->Initialize(s, WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) &&
                SUCCEEDED(fr->SetSize(d.Width, d.Height))) {
                WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
                fr->SetPixelFormat(&fmt);
                ok = SUCCEEDED(fr->WritePixels(d.Height, d.Width * 4, (UINT)px.size(), px.data())) && SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit());
            }
            if (fr) fr->Release();
            if (enc) enc->Release();
            if (s) s->Release();
            if (f) f->Release();
        }
        st->Release();
    }
    bb->Release();
    return ok;
}

// Renders each screen offscreen and saves PNGs (used by the automated checks on GitHub).
static int RunScreenshots(const std::wstring& dir, const std::wstring& ct) {
    g_shotMode = true;
    CreateDirectoryW(dir.c_str(), nullptr);
    std::string err;
    if (!ct.empty()) g_app.LoadCt(ToUtf8(ct), err);
    for (int i = 0; i < 20 && !g_app.proc.Attached(); i++) { g_app.Tick(); Sleep(100); }
    auto sized = [](int w, int h) {
        SetWindowPos(g_hwnd, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    };
    auto shot = [&](const wchar_t* name, bool bubble) {
        for (int f = 0; f < 4; f++) {
            g_app.Tick();
            RenderFrame(bubble);
            g_swap->Present(0, 0);
        }
        bool ok = SaveBackbufferPng(dir + L"\\" + name + L".png");
        return ok ? 0 : 1;
    };
    int fails = 0;
    g_app.scale = 1.0f;
    UiApplyStyle(g_app);
    sized(PanelW(), PanelH());
    // a frozen entry so the "on" state shows
    for (size_t i = 0; i < g_app.table.entries.size(); i++)
        if (g_app.table.entries[i].IsValue()) { g_app.ToggleEntry(i); break; }
    g_app.toast.clear();
    fails += shot(L"1-cheats", false);
    g_app.showProcessPicker = true;
    g_app.procList = ListProcesses();
    fails += shot(L"2-choose-game", false);
    g_app.showProcessPicker = false;
    for (size_t i = 0; i < g_app.table.entries.size(); i++)
        if (g_app.table.entries[i].IsValue()) { g_app.editIndex = (int)i; snprintf(g_app.editBuf, sizeof(g_app.editBuf), "999999"); break; }
    fails += shot(L"3-edit-value", false);
    g_app.editIndex = -1;
    g_app.screen = Screen::Scanner;
    snprintf(g_app.scanValue, sizeof(g_app.scanValue), "500");
    if (g_app.proc.Attached()) {
        g_app.scanner.FirstScan(&g_app.proc, ScanType::Int32, "500");
        g_app.scanner.Wait();
    }
    fails += shot(L"4-scanner", false);
    g_app.screen = Screen::Settings;
    fails += shot(L"5-settings", false);
    g_app.settings.arabic = false;
    g_app.settings.theme = 1;
    g_app.screen = Screen::Cheats;
    fails += shot(L"6-cheats-english-pink", false);
    g_app.settings.arabic = true;
    g_app.settings.theme = 0;
    sized(BubbleSize(), BubbleSize());
    fails += shot(L"7-bubble", true);
    return fails ? 3 : 0;
}

// ---- entry point -----------------------------------------------------------------------------
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args(argv, argv + argc);
    LocalFree(argv);
    auto arg = [&](size_t i) { return i < args.size() ? args[i] : std::wstring(); };
    bool selftest = arg(1) == L"--selftest";
    bool shots = arg(1) == L"--shot";
    bool startTray = arg(1) == L"--tray";

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (!selftest && !shots) {
        HANDLE mtx = CreateMutexW(nullptr, TRUE, L"CT.ENGINE.single.instance");
        if (mtx && GetLastError() == ERROR_ALREADY_EXISTS) {
            HWND other = FindWindowW(L"CT.ENGINE.window", nullptr);
            if (other) PostMessageW(other, WM_TRAY, 0, WM_LBUTTONUP);  // show the running copy
            return 0;
        }
    }
    g_app.settings.Load();
    if (selftest) return RunSelfTest(g_app, arg(2), ToUtf8(arg(3)), arg(4).empty() ? L"selftest.log" : arg(4));

    ImGui_ImplWin32_EnableDpiAwareness();
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wc.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW);
    wc.lpszClassName = L"CT.ENGINE.window";
    RegisterClassExW(&wc);
    g_hwnd = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"CT.ENGINE", WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU, 100, 100, kPanelW, kPanelH, nullptr, nullptr, inst, nullptr);
    if (!g_hwnd || !CreateDevice(g_hwnd)) {
        MessageBoxW(nullptr, L"DirectX 11 is not available.\nتعذر تشغيل DirectX 11.", L"CT.ENGINE", MB_ICONERROR);
        return 1;
    }
    g_dpi = ImGui_ImplWin32_GetDpiScaleForHwnd(g_hwnd);
    if (g_dpi < 0.5f) g_dpi = 1.0f;
    ComputeScale();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_dev, g_ctx);
    void* fdata;
    DWORD fsize;
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    if (LoadRc(IDR_FONT_REGULAR, &fdata, &fsize)) g_app.fontRegular = io.Fonts->AddFontFromMemoryTTF(fdata, (int)fsize, 16.0f, &cfg);
    if (LoadRc(IDR_FONT_BOLD, &fdata, &fsize)) g_app.fontBold = io.Fonts->AddFontFromMemoryTTF(fdata, (int)fsize, 16.0f, &cfg);
    if (!g_app.fontRegular) g_app.fontRegular = io.Fonts->AddFontDefault();
    if (!g_app.fontBold) g_app.fontBold = g_app.fontRegular;
    LoadLogo();
    UiApplyStyle(g_app);

    if (shots) {
        int rc = RunScreenshots(arg(2), arg(3));
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        CleanupDevice();
        DestroyWindow(g_hwnd);
        return rc;
    }

    AddTrayIcon();
    if (!g_app.settings.lastCt.empty()) {
        std::string err;
        g_app.LoadCt(g_app.settings.lastCt, err);
    }
    g_app.TryAutoAttach();
    RegisterHotkeys();
    if (g_app.settings.autoUpdate) g_app.updater.Check();
    SetMode(startTray ? Mode::Bubble : Mode::Panel);
    g_app.toast.clear();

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
        if (g_app.updater.GetState() != lastUpd) {
            lastUpd = g_app.updater.GetState();
            if (lastUpd == Updater::NewVersion) g_app.Toast(std::string(g_app.settings.arabic ? "يوجد تحديث جديد " : "Update available ") + g_app.updater.Latest());
        }
        if (g_app.wantExit) { DestroyWindow(g_hwnd); g_app.wantExit = false; continue; }
        if (g_app.wantBubble) { g_app.wantBubble = false; SetMode(Mode::Bubble); }
        if (g_app.hotkeysDirty) { RegisterHotkeys(); g_app.hotkeysDirty = false; }
        if (lastTopmost != g_app.settings.panelTopmost && g_mode == Mode::Panel) {
            SetWindowPos(g_hwnd, g_app.settings.panelTopmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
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
        if (g_mode == Mode::Bubble && now - lastTop > 1.0 && !g_drag) {  // games like to cover topmost windows
            if (!g_bubbleHidden) SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            lastTop = now;
        }
        if (g_mode == Mode::Hidden || (g_mode == Mode::Bubble && g_bubbleHidden)) { Sleep(50); continue; }
        RenderFrame(g_mode == Mode::Bubble);
        HRESULT hr = g_swap->Present(1, 0);
        if (hr == DXGI_STATUS_OCCLUDED) Sleep(16);
        if (g_mode == Mode::Bubble) Sleep(15);  // the bubble barely changes; keep the game's frame rate
    }
    SaveCurrentPos();
    g_app.settings.Save();
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    for (auto& e : g_app.table.entries) e.active = false;
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDevice();
    CoUninitialize();
    return 0;
}
