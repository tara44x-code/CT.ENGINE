// CT.ENGINE - drawing backends
#include "render.h"

#include <d3d11.h>
#include <GL/gl.h>

#include <cstdio>
#include <cstring>

#include "../third_party/imgui/backends/imgui_impl_dx11.h"
#include "../third_party/imgui/backends/imgui_impl_opengl2.h"
#include "../third_party/imgui/imgui.h"

void Log(const char* fmt, ...);

static Backend g_backend = Backend::None;
static HWND g_wnd = nullptr;
// DirectX 11
static ID3D11Device* g_dev = nullptr;
static ID3D11DeviceContext* g_ctx = nullptr;
static IDXGISwapChain* g_swap = nullptr;
static ID3D11RenderTargetView* g_rtv = nullptr;
static std::vector<ID3D11ShaderResourceView*> g_srvs;
// OpenGL
static HDC g_dc = nullptr;
static HGLRC g_rc = nullptr;
static std::vector<GLuint> g_glTex;
typedef BOOL(WINAPI* SwapIntervalFn)(int);
static SwapIntervalFn g_swapInterval = nullptr;

Backend RenderBackend() { return g_backend; }
const char* RenderName() { return g_backend == Backend::DX11 ? "DirectX 11" : g_backend == Backend::OpenGL ? "OpenGL" : "-"; }
bool RenderSupportsLayered() { return g_backend == Backend::DX11; }

static void Hr(const char* what, HRESULT hr, std::string& err) {
    char b[128];
    snprintf(b, sizeof(b), "%s failed (0x%08lX)", what, (unsigned long)hr);
    err = b;
    Log("  %s", b);
}

static void CreateRT() {
    ID3D11Texture2D* bb = nullptr;
    if (SUCCEEDED(g_swap->GetBuffer(0, IID_PPV_ARGS(&bb)))) {
        g_dev->CreateRenderTargetView(bb, nullptr, &g_rtv);
        bb->Release();
    }
}

static void ReleaseDx() {
    for (auto* s : g_srvs) s->Release();
    g_srvs.clear();
    if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
    if (g_swap) { g_swap->Release(); g_swap = nullptr; }
    if (g_ctx) { g_ctx->Release(); g_ctx = nullptr; }
    if (g_dev) { g_dev->Release(); g_dev = nullptr; }
}

static void ReleaseGl() {
    if (g_rc) {
        if (!g_glTex.empty()) glDeleteTextures((GLsizei)g_glTex.size(), g_glTex.data());
        g_glTex.clear();
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(g_rc);
        g_rc = nullptr;
    }
    if (g_dc) { ReleaseDC(g_wnd, g_dc); g_dc = nullptr; }
}

static bool InitDx11(HWND hwnd, std::string& err) {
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
    if (FAILED(hr)) {
        Log("  hardware DirectX 11 failed (0x%08lX), trying WARP", (unsigned long)hr);
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 3, D3D11_SDK_VERSION, &sd, &g_swap, &g_dev, &got, &g_ctx);
    }
    if (FAILED(hr)) { Hr("D3D11CreateDeviceAndSwapChain", hr, err); ReleaseDx(); return false; }
    Log("  DirectX 11 device ok, feature level 0x%X", (unsigned)got);
    CreateRT();
    if (!g_rtv) { err = "no render target"; ReleaseDx(); return false; }
    ImGui_ImplDX11_Init(g_dev, g_ctx);
    // the shaders are compiled at run time (d3dcompiler_47.dll); some Wine setups do not have it
    if (!ImGui_ImplDX11_CreateDeviceObjects()) {
        err = "shader compiler (d3dcompiler_47.dll) not available";
        Log("  %s", err.c_str());
        ImGui_ImplDX11_Shutdown();
        ReleaseDx();
        return false;
    }
    return true;
}

static bool InitGl(HWND hwnd, std::string& err) {
    g_dc = GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    pfd.iLayerType = PFD_MAIN_PLANE;
    int pf = ChoosePixelFormat(g_dc, &pfd);
    if (!pf || !SetPixelFormat(g_dc, pf, &pfd)) {
        char b[96];
        snprintf(b, sizeof(b), "SetPixelFormat failed (error %lu)", GetLastError());
        err = b;
        Log("  %s", b);
        ReleaseGl();
        return false;
    }
    g_rc = wglCreateContext(g_dc);
    if (!g_rc || !wglMakeCurrent(g_dc, g_rc)) {
        char b[96];
        snprintf(b, sizeof(b), "wglCreateContext failed (error %lu)", GetLastError());
        err = b;
        Log("  %s", b);
        ReleaseGl();
        return false;
    }
    const char* ver = (const char*)glGetString(GL_VERSION);
    const char* ren = (const char*)glGetString(GL_RENDERER);
    Log("  OpenGL %s on %s", ver ? ver : "?", ren ? ren : "?");
    if (!ver) { err = "no OpenGL version"; ReleaseGl(); return false; }
    g_swapInterval = (SwapIntervalFn)wglGetProcAddress("wglSwapIntervalEXT");
    ImGui_ImplOpenGL2_Init();
    if (!ImGui_ImplOpenGL2_CreateDeviceObjects()) {
        err = "OpenGL device objects failed";
        ImGui_ImplOpenGL2_Shutdown();
        ReleaseGl();
        return false;
    }
    return true;
}

bool RenderInit(HWND hwnd, Backend b, std::string& err) {
    g_wnd = hwnd;
    bool ok = b == Backend::DX11 ? InitDx11(hwnd, err) : InitGl(hwnd, err);
    g_backend = ok ? b : Backend::None;
    return ok;
}

void RenderShutdown() {
    if (g_backend == Backend::DX11) { ImGui_ImplDX11_Shutdown(); ReleaseDx(); }
    if (g_backend == Backend::OpenGL) { ImGui_ImplOpenGL2_Shutdown(); ReleaseGl(); }
    g_backend = Backend::None;
}

void RenderNewFrame() {
    if (g_backend == Backend::DX11) ImGui_ImplDX11_NewFrame();
    else ImGui_ImplOpenGL2_NewFrame();
}

void RenderResize(int w, int h) {
    if (g_backend != Backend::DX11 || w <= 0 || h <= 0) return;
    if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
    g_swap->ResizeBuffers(0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, 0);
    CreateRT();
}

void RenderDraw(int w, int h) {
    const float c[4] = {0.043f, 0.051f, 0.09f, 1.0f};
    if (g_backend == Backend::DX11) {
        g_ctx->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_ctx->ClearRenderTargetView(g_rtv, c);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    } else {
        glViewport(0, 0, w, h);
        glClearColor(c[0], c[1], c[2], c[3]);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());
    }
}

void RenderPresent(bool vsync) {
    if (g_backend == Backend::DX11) {
        HRESULT hr = g_swap->Present(vsync ? 1 : 0, 0);
        if (hr == DXGI_STATUS_OCCLUDED) Sleep(16);
    } else {
        if (g_swapInterval) {
            static int last = -1;
            if (last != (vsync ? 1 : 0)) { g_swapInterval(vsync ? 1 : 0); last = vsync ? 1 : 0; }
        }
        SwapBuffers(g_dc);
        if (!g_swapInterval && vsync) Sleep(14);
    }
}

unsigned long long RenderCreateTexture(const void* rgba, int w, int h) {
    if (g_backend == Backend::DX11) {
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = (UINT)w;
        td.Height = (UINT)h;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA sd = {rgba, (UINT)w * 4, 0};
        ID3D11Texture2D* tex = nullptr;
        ID3D11ShaderResourceView* srv = nullptr;
        if (FAILED(g_dev->CreateTexture2D(&td, &sd, &tex))) return 0;
        g_dev->CreateShaderResourceView(tex, nullptr, &srv);
        tex->Release();
        if (!srv) return 0;
        g_srvs.push_back(srv);
        return (unsigned long long)(uintptr_t)srv;
    }
    if (g_backend == Backend::OpenGL) {
        GLuint t = 0;
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        g_glTex.push_back(t);
        return (unsigned long long)t;
    }
    return 0;
}

bool RenderReadPixels(std::vector<uint8_t>& rgba, int& w, int& h) {
    if (g_backend == Backend::DX11) {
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
                w = (int)d.Width;
                h = (int)d.Height;
                rgba.resize((size_t)w * h * 4);
                for (int y = 0; y < h; y++) memcpy(&rgba[(size_t)y * w * 4], (const uint8_t*)m.pData + (size_t)y * m.RowPitch, (size_t)w * 4);
                g_ctx->Unmap(st, 0);
                ok = true;
            }
            st->Release();
        }
        bb->Release();
        return ok;
    }
    if (g_backend == Backend::OpenGL) {
        RECT r;
        GetClientRect(g_wnd, &r);
        w = r.right;
        h = r.bottom;
        std::vector<uint8_t> tmp((size_t)w * h * 4);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadBuffer(GL_BACK);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, tmp.data());
        rgba.resize(tmp.size());
        for (int y = 0; y < h; y++) memcpy(&rgba[(size_t)y * w * 4], &tmp[(size_t)(h - 1 - y) * w * 4], (size_t)w * 4);  // bottom-up -> top-down
        return true;
    }
    return false;
}
