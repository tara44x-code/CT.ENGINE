// Developer tool: renders CT.ENGINE's real UI code (src/ui.cpp, src/app.cpp) on Linux with a tiny software
// rasterizer, using a fake game process, and writes PPM images. Lets the layout be checked without Windows.
// Build: see tools/preview/build.sh
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "../../src/app.h"
#include "../../src/ui.h"
#include "../../third_party/imgui/imgui.h"
#include "../../third_party/imgui/imgui_internal.h"

// ---------------- fake platform ----------------
static double g_time = 0;
static bool g_mini = false;
double PlatformTime() { return g_time; }
bool PlatformOpenCtDialog(std::string&) { return false; }
bool PlatformReadFile(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::stringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}
void PlatformOpenUrl(const std::string&) {}
void PlatformNotify(const std::string&) {}
std::string HotkeyName(int vk, int mods) {
    std::string s = (mods & 2) ? "Ctrl+" : "";
    if (vk >= 0x70 && vk <= 0x87) return s + "F" + std::to_string(vk - 0x70 + 1);
    if (vk >= 0x60 && vk <= 0x69) return s + "Num" + std::to_string(vk - 0x60);
    return s + std::string(1, (char)vk);
}
bool PlatformSaveCtDialog(const std::string&, std::string&) { return false; }
void PlatformSleep(int) {}
bool PlatformPickExe(std::string&) { return false; }
bool PlatformPickFolder(std::string&) { return false; }
bool PlatformFileExists(const std::string&) { return true; }
long long PlatformFileSize(const std::string& p) { return p.find("Game") != std::string::npos ? 48000000 : 650000; }
std::vector<std::string> PlatformListFiles(const std::string&, const char*, int) { return {}; }
static unsigned long g_fakeTrainerPid = 0;  // a pretend trainer process "T.exe"
static bool g_fakeOldGameAlive = true;
static bool g_lastLaunchMuted = false;
std::string MutedDllOverrides(const std::string& e) { std::string a = "winealsa.drv,winepulse.drv,wineoss.drv,winecoreaudio.drv="; return e.empty() ? a : e + ";" + a; }
bool PlatformLaunch(const std::string& exe, unsigned long& pid, std::string&, bool, bool noSound) {
    g_lastLaunchMuted = noSound;
    if (exe.find("T.exe") != std::string::npos) { g_fakeTrainerPid = g_fakeTrainerPid ? g_fakeTrainerPid + 1 : 7000; pid = g_fakeTrainerPid; return true; }
    pid = 4120; return true;
}
bool PlatformPidAlive(unsigned long pid) { return pid == 4120 ? g_fakeOldGameAlive : pid != 0; }
static int g_killed = 0;
bool PlatformKillProcess(unsigned long pid) { if (pid == g_fakeTrainerPid) g_fakeTrainerPid = 0; g_killed++; return true; }
std::string PlatformProcessPath(unsigned long) { return ""; }
unsigned long long PlatformExeIcon(const std::string&) { return 0; }
bool PlatformLaunchExited(unsigned long, unsigned long&) { return false; }
void PlatformLog(const std::string&) {}
static int g_sentVk = 0, g_sentMods = 0, g_sentCount = 0;
bool PlatformSendKey(int vk, int mods) { g_sentVk = vk; g_sentMods = mods; g_sentCount++; return true; }
// key translator stubs: the map is kept so tests can look at it, and "screen" presses can be queued by hand
static int g_trig[256];
static bool g_trigOn = false;
static std::vector<int> g_trigQ;
void PlatformSetTriggers(const int* m, bool on) { for (int i = 0; i < 256; i++) g_trig[i] = m[i]; g_trigOn = on; }
bool PlatformTakeTrigger(int& i) { if (g_trigQ.empty()) return false; i = g_trigQ.front(); g_trigQ.erase(g_trigQ.begin()); return true; }
void PlatformTranslatorStats(int& seen, int& tr, int& last, bool& inst) { seen = tr = last = 0; inst = g_trigOn; }
std::string PlatformForegroundTitle() { return "preview"; }
static bool g_relaunched = false;
bool PlatformIsElevated() { return false; }
bool PlatformRelaunchElevated() { g_relaunched = true; return true; }
static std::string g_fakeEmu = "  BOX64_DYNAREC_BIGBLOCK=1\r\n";
static bool g_fakeBox64 = false;
std::string PlatformEmulatorInfo() { return g_fakeEmu; }
bool RunningUnderBox64() { return g_fakeBox64; }
// code watch: the real tracker on a pretend 64 KB of game code, stepped by the preview clock (no thread);
// tests change g_fakeCode to play the trainer
static std::vector<uint8_t> g_fakeCode(65536, 0xCC);
static int g_touches = 0;
struct FakeGameMem : CodeMem {
    bool ReadCode(std::vector<CodeSection>& out, uint64_t& base, std::string&) override {
        out.clear(); CodeSection c; c.addr = 0x401000; c.data = g_fakeCode; out.push_back(c); base = 0x400000; return true;
    }
    bool Read(uint64_t a, void* buf, size_t n) override {
        if (a < 0x401000 || a + n > 0x401000 + g_fakeCode.size()) return false;
        memcpy(buf, g_fakeCode.data() + (a - 0x401000), n); return true;
    }
    bool Touch(const std::vector<CodeChange>&, std::string&) override { g_touches++; return true; }
};
struct CodeWorker::Impl { FakeGameMem mem; CodeTracker t; unsigned long pid = 0; };
CodeWorker::CodeWorker() : d_(new Impl) {}
CodeWorker::~CodeWorker() { delete d_; }
void CodeWorker::SetGame(unsigned long pid, const std::vector<CodeSite>& sites) {
    d_->pid = pid; d_->t.Reset();
    std::string e;
    if (pid && d_->t.TakeBaseline(d_->mem, e)) d_->t.SetSites(sites);
}
void CodeWorker::Press(const std::string& key, bool refresh) { d_->t.Press(key, refresh, g_time); }
bool CodeWorker::Poll(CodeReport& r) {
    r = CodeReport();
    d_->t.Step(d_->mem, g_time, r);
    return !r.lines.empty() || r.changes || r.noChange || !r.learned.empty();
}
bool CodeWorker::Ready() const { return d_->t.Ready(); }
size_t CodeWorker::Bytes() const { return d_->t.Bytes(); }
uint64_t CodeWorker::Base() const { return d_->t.Base(); }
unsigned long CodeWorker::Pid() const { return d_->pid; }
static std::vector<std::pair<uint32_t, uint32_t>> g_sites;
static bool g_fakeWine = false;
bool RunningUnderWine() { return g_fakeWine; }
std::vector<std::pair<uint32_t, uint32_t>> Settings::LoadCodeSites(const std::string&) const { return g_sites; }
void Settings::SaveCodeSites(const std::string&, const std::vector<std::pair<uint32_t, uint32_t>>& s) const { g_sites = s; }
// what the hook would do with a screen key
static bool ScreenTap(int vk) { if (!g_trigOn || g_trig[vk & 255] < 0) return false; g_trigQ.push_back(g_trig[vk & 255]); return true; }
bool Settings::LoadTrainer(const std::string&, Trainer&) const { return false; }
void Settings::SaveTrainer(const std::string&, const Trainer&) const {}
bool Settings::LoadArmed(const std::string&, const std::string&, std::string&) const { return false; }
void Settings::SaveArmed(const std::string&, const std::string&, bool, const std::string&) const {}
std::string PlatformDiagnostics() { return "os=preview\r\n"; }
std::vector<std::string> PlatformReportDirs() { return {"C:\\Games\\CT.ENGINE", "D:"}; }
void PlatformInputStats(int& a, int& b, int& c, int& d) { a = 0; b = 3; c = 0; d = 0; }
bool PlatformListDir(const std::string& dir, std::vector<BrowserItem>& out) {
    out = {{"Hollow Knight", dir + "\\Hollow Knight", "", true, 0}, {"Portable", dir + "\\Portable", "", true, 0},
           {"TestGame.exe", dir + "\\TestGame.exe", "", false, 210000}, {"setup.exe", dir + "\\setup.exe", "", false, 3500000}, {"notes.txt", dir + "\\notes.txt", "", false, 100}};
    return true;
}
std::vector<BrowserItem> PlatformDrives() {
    return {{"C:", "C:\\", "ويندوز", true, 0}, {"D:", "D:\\", "التنزيلات", true, 0}, {"Z:", "Z:\\", "ذاكرة الجهاز", true, 0}};
}
bool PlatformWriteFile(const std::string&, const std::string&) { return true; }
bool Settings::LoadEntryKey(const std::string&, const std::string&, int&, int&) const { return false; }
void Settings::SaveEntryKey(const std::string&, const std::string&, int, int) const {}

void Settings::Load() {}
void Settings::Save() const {}
std::string Settings::ProfileFor(const std::string&) const { return ""; }
void Settings::SetProfile(const std::string&, const std::string&) const {}
void ApplyStartWithWindows(bool) {}
// updater stubs: CT_PREVIEW_UPDATE=1 pretends v9.9.9 is out (for the update window shots/tests)
static bool g_fakeRollback = false;
Updater::~Updater() {}
void Updater::Check() { state_ = getenv("CT_PREVIEW_UPDATE") ? NewVersion : UpToDate; }
void Updater::Download() { state_ = Ready; progress_ = 1; }
std::string Updater::Latest() { return getenv("CT_PREVIEW_UPDATE") ? "v9.9.9" : "v" CT_VERSION; }
std::string Updater::PageUrl() { return ""; }
std::string Updater::Notes() { return "تحديث تلقائي: يحمّل الإصدار الجديد ويتحقق منه ويبدله ويعيد التشغيل.\nزر رجوع للإصدار السابق.\nThe update waits while a game is running."; }
std::string Updater::Error() { return ""; }
bool Updater::Install(std::string&, bool) { return true; }
bool Updater::CanRollback() { return g_fakeRollback; }
bool Updater::Rollback(std::string&, bool) { return true; }
std::string Updater::FileVersion(const std::wstring&) { return CT_VERSION; }
void Updater::CleanupAfterUpdate() {}

// fake memory: TestGame layout with .ctdata at +5000, module base 0x140000000
static std::map<uint64_t, uint8_t> g_mem;
static void Poke(uint64_t a, const void* p, size_t n) { for (size_t i = 0; i < n; i++) g_mem[a + i] = ((const uint8_t*)p)[i]; }
static void SeedMemory() {
    uint64_t d = 0x140005000ULL;
    int32_t h = 87, am = 30, mo = 500;
    float sp = 1.0f, run = 2.5f;
    uint64_t player = 0x20000, stats = 0x30000;
    Poke(d, &h, 4); Poke(d + 4, &am, 4); Poke(d + 8, &mo, 4); Poke(d + 12, &sp, 4); Poke(d + 16, &player, 8);
    Poke(player + 0x10, &stats, 8); Poke(stats + 0xC, &run, 4);
}
std::vector<ProcessInfo> ListProcesses() {
    return {{4120, "TestGame.exe"}, {3988, "explorer.exe"}, {3500, "Steam.exe"}, {2876, "wine"}, {2004, "HollowGame-Win64-Shipping.exe"}, {1904, "conhost.exe"}};
}
unsigned long FindProcessByName(const std::string& exe) { return exe == "TestGame.exe" ? 4120 : exe == "T.exe" ? g_fakeTrainerPid : 0; }
bool Process::Attach(unsigned long pid, std::string&) { handle_ = (void*)1; pid_ = pid; exe_ = "TestGame.exe"; is64_ = true; return true; }
void Process::Detach() { handle_ = nullptr; }
bool Process::Alive() const { return handle_ != nullptr; }
bool Process::Read(uint64_t a, void* out, size_t n) const {
    for (size_t i = 0; i < n; i++) {
        auto it = g_mem.find(a + i);
        if (it == g_mem.end()) { if (a < 0x10000) return false; ((uint8_t*)out)[i] = 0; continue; }
        ((uint8_t*)out)[i] = it->second;
    }
    return true;
}
bool Process::Write(uint64_t a, const void* p, size_t n) const { Poke(a, p, n); return true; }
bool Process::ReadPointer(uint64_t a, uint64_t& out) const { return Read(a, &out, 8); }
bool Process::ModuleBase(const std::string& name, uint64_t& base) {
    std::string l = name;
    for (auto& c : l) c = (char)tolower((unsigned char)c);
    if (l == "testgame.exe") { base = 0x140000000ULL; return true; }
    return false;
}
void Process::LoadModules() {}
AddressResolver Process::Resolver() {
    AddressResolver r;
    r.moduleBase = [this](const std::string& m, uint64_t& b) { return ModuleBase(m, b); };
    r.readPointer = [this](uint64_t a, uint64_t& v) { return ReadPointer(a, v); };
    return r;
}
bool ValueToBytes(VarType t, bool, const std::string& text, uint8_t out[8]) {
    memset(out, 0, 8);
    char* e;
    if (t == VarType::Float) { float f = strtof(text.c_str(), &e); memcpy(out, &f, 4); return !*e; }
    if (t == VarType::Double) { double d = strtod(text.c_str(), &e); memcpy(out, &d, 8); return !*e; }
    long long v = strtoll(text.c_str(), &e, 10);
    memcpy(out, &v, 8);
    return !*e;
}
std::string BytesToValue(VarType t, bool, const uint8_t* in) {
    char b[64];
    if (t == VarType::Float) { float f; memcpy(&f, in, 4); snprintf(b, sizeof(b), "%g", f); }
    else if (t == VarType::Double) { double d; memcpy(&d, in, 8); snprintf(b, sizeof(b), "%g", d); }
    else { int32_t v; memcpy(&v, in, 4); snprintf(b, sizeof(b), "%d", v); }
    return b;
}
bool Process::ReadValueText(uint64_t a, VarType t, bool hex, std::string& out) const {
    uint8_t b[8] = {0};
    if (!Read(a, b, (size_t)VarTypeSize(t))) return false;
    out = BytesToValue(t, hex, b);
    return true;
}
bool Process::WriteValueText(uint64_t a, VarType t, bool hex, const std::string& text) const {
    uint8_t b[8];
    if (!ValueToBytes(t, hex, text, b)) return false;
    return Write(a, b, (size_t)VarTypeSize(t));
}
int Scanner::TypeSize(ScanType) { return 4; }
VarType Scanner::ToVarType(ScanType) { return VarType::Bytes4; }
void Scanner::Wait() {}
void Scanner::Reset() { addrs_.clear(); hasResults_ = false; }
size_t Scanner::Count() { return addrs_.size(); }
std::vector<uint64_t> Scanner::Results(size_t max) { return std::vector<uint64_t>(addrs_.begin(), addrs_.begin() + std::min(max, addrs_.size())); }
std::string Scanner::Error() { return ""; }
void Scanner::FirstScan(Process*, ScanType t, const std::string&) {
    type_ = t;
    addrs_ = {0x140005008ULL, 0x2A3F10ULL, 0x7FF61C20ULL, 0x1F8C4A0ULL, 0x23B0004ULL};
    for (auto a : addrs_) if (a != 0x140005008ULL) { int32_t v = 500; Poke(a, &v, 4); }
    hasResults_ = true;
}
void Scanner::NextScan(NextMode, const std::string&) {}

// ---------------- software rasterizer ----------------
struct Tex { int w = 0, h = 0; std::vector<uint8_t> rgba; };
static std::map<ImTextureID, Tex> g_tex;
static ImTextureID g_nextId = 1;
static int W, H;
static std::vector<float> fb;  // RGB float

static void HandleTextures(ImDrawData* dd) {
    if (!dd->Textures) return;
    for (ImTextureData* t : *dd->Textures) {
        if (t->Status == ImTextureStatus_WantCreate || t->Status == ImTextureStatus_WantUpdates) {
            ImTextureID id = t->Status == ImTextureStatus_WantCreate ? g_nextId++ : t->GetTexID();
            Tex& x = g_tex[id];
            x.w = t->Width;
            x.h = t->Height;
            x.rgba.resize((size_t)x.w * x.h * 4);
            const uint8_t* px = (const uint8_t*)t->GetPixels();
            for (int i = 0; i < x.w * x.h; i++) {
                if (t->Format == ImTextureFormat_RGBA32) memcpy(&x.rgba[i * 4], px + i * 4, 4);
                else { x.rgba[i * 4] = x.rgba[i * 4 + 1] = x.rgba[i * 4 + 2] = 255; x.rgba[i * 4 + 3] = px[i]; }
            }
            t->SetTexID(id);
            t->SetStatus(ImTextureStatus_OK);
        } else if (t->Status == ImTextureStatus_WantDestroy) {
            t->SetTexID(ImTextureID_Invalid);
            t->SetStatus(ImTextureStatus_Destroyed);
        }
    }
}

static void Sample(const Tex& t, float u, float v, float out[4]) {
    // bilinear
    float x = u * t.w - 0.5f, y = v * t.h - 0.5f;
    int x0 = (int)floorf(x), y0 = (int)floorf(y);
    float fx = x - x0, fy = y - y0;
    float acc[4] = {0, 0, 0, 0};
    for (int k = 0; k < 4; k++) {
        int xx = std::min(std::max(x0 + (k & 1), 0), t.w - 1), yy = std::min(std::max(y0 + (k >> 1), 0), t.h - 1);
        float wgt = ((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fy : 1 - fy);
        const uint8_t* p = &t.rgba[((size_t)yy * t.w + xx) * 4];
        for (int c = 0; c < 4; c++) acc[c] += wgt * p[c] / 255.0f;
    }
    memcpy(out, acc, sizeof(acc));
}

static void Render(ImDrawData* dd, float bg[3]) {
    fb.assign((size_t)W * H * 3, 0);
    for (int i = 0; i < W * H; i++) { fb[i * 3] = bg[0]; fb[i * 3 + 1] = bg[1]; fb[i * 3 + 2] = bg[2]; }
    for (ImDrawList* dl : dd->CmdLists) {
        const ImDrawVert* vb = dl->VtxBuffer.Data;
        const ImDrawIdx* ib = dl->IdxBuffer.Data;
        for (const ImDrawCmd& cmd : dl->CmdBuffer) {
            if (cmd.UserCallback) continue;
            auto it = g_tex.find(cmd.GetTexID());
            const Tex* tex = it == g_tex.end() ? nullptr : &it->second;
            int cx0 = std::max(0, (int)cmd.ClipRect.x), cy0 = std::max(0, (int)cmd.ClipRect.y);
            int cx1 = std::min(W, (int)ceilf(cmd.ClipRect.z)), cy1 = std::min(H, (int)ceilf(cmd.ClipRect.w));
            for (unsigned e = 0; e + 2 < cmd.ElemCount; e += 3) {
                const ImDrawVert& a = vb[cmd.VtxOffset + ib[cmd.IdxOffset + e]];
                const ImDrawVert& b = vb[cmd.VtxOffset + ib[cmd.IdxOffset + e + 1]];
                const ImDrawVert& c = vb[cmd.VtxOffset + ib[cmd.IdxOffset + e + 2]];
                float area = (b.pos.x - a.pos.x) * (c.pos.y - a.pos.y) - (b.pos.y - a.pos.y) * (c.pos.x - a.pos.x);
                if (fabsf(area) < 1e-6f) continue;
                int x0 = std::max(cx0, (int)floorf(std::min({a.pos.x, b.pos.x, c.pos.x}))), x1 = std::min(cx1, (int)ceilf(std::max({a.pos.x, b.pos.x, c.pos.x})));
                int y0 = std::max(cy0, (int)floorf(std::min({a.pos.y, b.pos.y, c.pos.y}))), y1 = std::min(cy1, (int)ceilf(std::max({a.pos.y, b.pos.y, c.pos.y})));
                for (int y = y0; y < y1; y++)
                    for (int x = x0; x < x1; x++) {
                        float px = x + 0.5f, py = y + 0.5f;
                        float w0 = ((b.pos.x - px) * (c.pos.y - py) - (b.pos.y - py) * (c.pos.x - px)) / area;
                        float w1 = ((c.pos.x - px) * (a.pos.y - py) - (c.pos.y - py) * (a.pos.x - px)) / area;
                        float w2 = 1 - w0 - w1;
                        if (w0 < -1e-5f || w1 < -1e-5f || w2 < -1e-5f) continue;
                        float col[4];
                        for (int k = 0; k < 4; k++) {
                            float ca = ((a.col >> (8 * k)) & 255) / 255.0f, cb = ((b.col >> (8 * k)) & 255) / 255.0f, cc = ((c.col >> (8 * k)) & 255) / 255.0f;
                            col[k] = ca * w0 + cb * w1 + cc * w2;
                        }
                        if (tex) {
                            float t[4];
                            Sample(*tex, a.uv.x * w0 + b.uv.x * w1 + c.uv.x * w2, a.uv.y * w0 + b.uv.y * w1 + c.uv.y * w2, t);
                            for (int k = 0; k < 4; k++) col[k] *= t[k];
                        }
                        float* d = &fb[((size_t)y * W + x) * 3];
                        for (int k = 0; k < 3; k++) d[k] = d[k] * (1 - col[3]) + col[k] * col[3];
                    }
            }
        }
    }
}

static void Save(const char* path) {
    FILE* f = fopen(path, "wb");
    fprintf(f, "P6 %d %d 255\n", W, H);
    for (float v : fb) fputc((int)std::min(255.0f, std::max(0.0f, v * 255.0f + 0.5f)), f);
    fclose(f);
}

static std::vector<char> ReadAll(const char* p) {
    std::ifstream in(p, std::ios::binary);
    return std::vector<char>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    const char* root = argc > 1 ? argv[1] : ".";
    const char* ct = argc > 2 ? argv[2] : nullptr;
    const char* out = argc > 3 ? argv[3] : "/tmp";
    float scale = argc > 4 ? (float)atof(argv[4]) : 1.0f;
    SeedMemory();
    static App app;
    app.scale = scale;
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.Fonts->TexDesiredFormat = ImTextureFormat_RGBA32;
    static std::vector<char> f1 = ReadAll((std::string(root) + "/res/DejaVuSans.ttf").c_str()), f2 = ReadAll((std::string(root) + "/res/DejaVuSans-Bold.ttf").c_str());
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    app.fontRegular = io.Fonts->AddFontFromMemoryTTF(f1.data(), (int)f1.size(), 16, &cfg);
    app.fontBold = io.Fonts->AddFontFromMemoryTTF(f2.data(), (int)f2.size(), 16, &cfg);
    // logo (raw RGBA: "w h\n" header then bytes)
    {
        std::ifstream in("/tmp/logo.rgba", std::ios::binary);
        int lw = 0, lh = 0;
        if (in >> lw >> lh) {
            in.get();
            Tex t;
            t.w = lw;
            t.h = lh;
            t.rgba.resize((size_t)lw * lh * 4);
            in.read((char*)t.rgba.data(), (std::streamsize)t.rgba.size());
            g_tex[1000] = t;
            app.logoTex = 1000;
            app.logoAspect = (float)lw / lh;
        }
    }
    if (const char* ts = getenv("CT_PREVIEW_TEXT")) app.settings.textSize = atoi(ts);  // render the screens at another text size
    UiApplyStyle(app);
    std::string err;
    if (ct && !app.LoadCt(ct, err)) printf("CT error: %s\n", err.c_str());
    app.Tick();

    struct Scene { const char* name; bool bubble; void (*setup)(App&); };
    auto frames = [&](bool bubble, const char* name) {
        for (int f = 0; f < 4; f++) {
            g_time += 0.05;
            io.DisplaySize = ImVec2((float)W, (float)H);
            io.DeltaTime = 0.05f;
            io.AddMousePosEvent(-1000, -1000);
            app.Tick();
            ImGui::NewFrame();
            if (bubble) UiDrawBubble(app);
            else if (g_mini) UiDrawMini(app);
            else UiDrawPanel(app);
            ImGui::Render();
            HandleTextures(ImGui::GetDrawData());
        }
        float bg[3] = {0.2f, 0.2f, 0.22f};
        Render(ImGui::GetDrawData(), bg);
        std::string p = std::string(out) + "/" + name + ".ppm";
        Save(p.c_str());
        printf("wrote %s\n", p.c_str());
    };
    W = (int)(kPanelW * scale);
    H = (int)(kPanelH * scale);
    // ---- click tests: press a point for a few frames, then release
    int clickFails = 0;
    auto click = [&](float x, float y) {
        for (int f = 0; f < 6; f++) {
            g_time += 0.05;
            io.DisplaySize = ImVec2((float)W, (float)H);
            io.DeltaTime = 0.05f;
            io.AddMousePosEvent(x * scale, y * scale);
            if (f == 2) io.AddMouseButtonEvent(0, true);
            if (f == 3) io.AddMouseButtonEvent(0, false);
            ImGui::NewFrame();
            UiDrawPanel(app);
            ImGui::Render();
            HandleTextures(ImGui::GetDrawData());
        }
    };
    auto expect = [&](bool ok, const char* what) { printf("%s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) clickFails++; };
    app.settings.builtinBrowser = true;
    app.showProcessPicker = true;  app.procList = ListProcesses();
    click(270, 150);  // "Game file (exe)" button in the choose-game window
    expect(app.browserOpen && app.browseMode == BrowseMode::GameExe && !app.showProcessPicker, "choose game -> Game file opens the browser");
    click(94, 40);    // back: inside the browser at the drives list it closes the browser
    expect(!app.browserOpen, "back button closes the browser");
    app.showProcessPicker = true;
    click(115, 150);  // "Game folder" button
    expect(app.browserOpen && app.browseMode == BrowseMode::GameFolder, "choose game -> Game folder opens the browser");
    click(49, 104);   // X close (browser card starts at y 70)
    expect(!app.browserOpen, "X closes the browser");
    app.showProcessPicker = true;
    click(94, 40);
    expect(!app.showProcessPicker, "back button closes the choose-game window");
    app.screen = Screen::Cheats; app.history.clear();
    click(244, 700);  // nav: Games tab (second from the right)
    expect(app.screen == Screen::Games, "nav opens Games");
    click(94, 40);
    expect(app.screen == Screen::Cheats, "back returns to the previous screen");
    // on-screen key picker: choose Num 3 for a trainer key by touch
    app.trainer.path = "D:\\T.exe";
    app.TrainerTemplate(2);
    app.OpenKeyPicker(-100);
    click(195, 222);
    expect(!app.keyPickerOpen && app.trainer.keys[0].vk == 0x63 && app.captureTarget == -2, "key picker: tapping Num 3 sets the trainer key");
    app.OpenKeyPicker(-100);
    click(282, 152);  // Ctrl on (start side in Arabic = right)
    click(195, 222);
    expect(app.trainer.keys[0].vk == 0x63 && app.trainer.keys[0].mods == 2, "key picker: Ctrl + Num 3");
    expect(app.trainer.keys.size() == 14 && app.trainer.keys[13].vk == 0x24, "FLiNG old template ends with Home");
    // FLiNG templates start with Num0; screen keys follow the template
    app.TrainerTemplate(0);
    expect(app.trainer.keys[0].vk == 0x60 && app.trainer.keys[1].vk == 0x61 && app.trainer.keys[12].vk == 0x60 && app.trainer.keys[12].mods == 2, "FLiNG new template starts with Num0");
    expect(app.TriggerOf(0) == '0' && app.TriggerOf(1) == '1' && app.TriggerOf(13) == 0x70 && app.TriggerOf(10) == 0, "screen keys: 0-9 -> Num0-9, F1 -> Ctrl+Num1, Num. none");
    // the translator is on only while the trainer runs
    app.trainerCheckAt = 1e18;
    app.trainerRunningCached = false; app.RebuildTriggers();
    expect(!ScreenTap('1'), "screen 1 untouched while the trainer is closed");
    app.trainerRunningCached = true; app.RebuildTriggers();
    g_sentCount = 0;
    expect(ScreenTap('1'), "screen 1 caught while the trainer runs");
    app.Tick();
    expect(g_sentCount == 1 && g_sentVk == 0x61 && g_sentMods == 0, "screen 1 presses Num1");
    expect(!app.pressLog.empty() && app.pressLog.back().find("screen") != std::string::npos, "the press is in the log");
    ScreenTap(0x71); app.Tick();
    expect(g_sentVk == 0x62 && g_sentMods == 2, "screen F2 presses Ctrl+Num2");
    app.trainer.screenKeys = false; app.RebuildTriggers();
    expect(!ScreenTap('1'), "switch off: screen keys left alone");
    app.trainer.screenKeys = true;
    // choose another screen key from the picker: 5 for the first key
    app.OpenKeyPicker(-1000);
    app.RebuildTriggers();
    expect(!g_trigOn, "translator pauses while a key is being chosen");
    click(54, 177);   // "5" (numbers come first for screen keys)
    expect(!app.keyPickerOpen && app.trainer.keys[0].trigger == '5' && app.TriggerOf(0) == '5', "picker sets the screen key to 5");
    app.OpenKeyPicker(-1000);
    click(280, 684);  // "no screen key"
    expect(app.TriggerOf(0) == 0 && app.trainer.keys[0].trigger == -1, "screen key can be removed");
    {   // trainer guard: presses wait until the trainer had time to find the game, never twice for one trainer
        auto advance = [&](double sec) { for (double t = 0; t < sec; t += 0.1) { g_time += 0.1; app.Tick(); } };
        app.trainer.path = "D:\\T.exe";
        app.trainer.autoStart = true; app.trainer.autoSeq = true;
        app.TrainerTemplate(0);
        app.trainer.keys[1].autoPress = true;
        app.trainer.keys[1].name = "صحة لا نهائية";
        app.TrainerTemplate(2);  // another layout keeps the name and the auto mark
        expect(app.trainer.keys[1].vk == 0x61 && app.trainer.keys[1].autoPress && app.trainer.keys[1].name == "صحة لا نهائية", "layout change keeps names and auto marks");
        g_fakeTrainerPid = 0; app.trainerPid = 0; app.trainerCheckAt = 0;
        app.StartTrainer();
        app.StartTrainerSequence(1.0);
        g_sentCount = 0;
        advance(3.0);
        expect(app.trainerPid == 7000 && g_sentCount == 0, "no press in the first seconds after the trainer starts");
        advance(6.0);
        expect(g_sentCount == 1 && g_sentVk == 0x61 && app.seq == App::Seq::Done && app.seqTrainerPid == 7000, "auto key pressed once the trainer is ready");
        app.launchTime = -1000; app.seqPid = 0;
        std::string e; app.AttachPid(4120, e);
        expect(app.seq == App::Seq::Done, "reattaching does not press the auto keys again for the same trainer");
        // code watch: baseline by itself, a late patch found, the place learned, switch-off caught at once
        app.settings.codeRefresh = true; app.settings.autoReport = true;
        g_touches = 0; app.codeChanges = app.codeNoChange = 0; g_sites.clear();
        advance(6.0);
        expect(app.codeWorker.Ready() && app.codeGamePid == 4120, "the game code is copied by itself once trainer and game run");
        double rep0 = app.lastAutoReport;
        expect(app.KeyIsOn(1), "Num1 is on from the auto press above");
        app.keyOn.assign(app.trainer.keys.size(), false);  // as after a fresh trainer start
        app.PressTrainerKeyFrom(1, "button");
        expect(app.KeyIsOn(1), "first press: the option is on");
        advance(3.0);
        g_fakeCode[0x2000] = 0xE9; g_fakeCode[0x2001] = 0x10; g_fakeCode[0x2004] = 0x90;  // the trainer patches 3 s later
        advance(6.0);
        bool found = false;
        for (auto& l : app.pressLog) found = found || (l.find("changed the game code, 1 places, 5 bytes (full scan, 8 s)") != std::string::npos);
        expect(found && app.codeChanges == 1 && g_touches == 1, "a late patch is found by the 8 s scan and refreshed");
        expect(g_sites.size() == 1 && g_sites[0].first == 0x3000, "the place is saved for this game");
        advance(3.0);
        expect(app.lastAutoReport > rep0 && app.BuildReport().find("exe+0x3000 (5 bytes) CC CC CC CC CC -> E9 10 CC CC 90") != std::string::npos,
               "CT error is saved by itself and shows the change");
        app.PressTrainerKeyFrom(1, "button");  // switch off: the trainer puts the bytes back
        expect(!app.KeyIsOn(1), "second press: the option is off");
        g_fakeCode[0x2000] = 0xCC; g_fakeCode[0x2001] = 0xCC; g_fakeCode[0x2004] = 0xCC;
        advance(0.5);
        expect(app.codeChanges == 2 && g_touches == 2, "switch-off at a known place is refreshed within half a second");
        advance(9.0);
        int nc0 = app.codeNoChange;
        app.PressTrainerKeyFrom(2, "button");  // nothing changes this time
        advance(17.0);
        expect(app.codeNoChange == nc0, "no verdict before the late scan");
        advance(2.0);
        expect(app.codeNoChange == nc0 + 1 && g_touches == 2, "a press without a code change is reported after the late scan");
        app.settings.codeRefresh = false;
        app.PressTrainerKeyFrom(1, "button");
        g_fakeCode[0x5000] = 0x01;
        advance(9.0);
        expect(g_touches == 2 && app.codeChanges == 2 && !app.codeWorker.Ready() && app.codeGamePid == 0,
               "refresh switched off: CT.ENGINE stops reading the game code at all");
        g_fakeCode[0x5000] = 0xCC;
        auto f = app.Diagnose();
        bool hint = false;
        for (auto& x : f) hint = hint || x.find("إنعاش") != std::string::npos || x.find("refresh") != std::string::npos;
        expect(hint, "the report advises turning the refresh on");
        // the auto presses never switch off an option that is already on
        app.trainer.keys[4].autoPress = true;
        app.keyOn[4] = true;
        expect(app.KeyIsOn(1), "Num1 is on (pressed by hand)");
        g_sentCount = 0;
        app.StartTrainerSequence(0.5);
        advance(12.0);
        expect(app.seq == App::Seq::Done && g_sentCount == 0 && app.KeyIsOn(1) && app.KeyIsOn(4), "auto presses skip options that are already on");
        app.settings.codeRefresh = true;
        g_fakeTrainerPid = 0; app.trainerCheckAt = 0; advance(1.2);
        app.trainer = Trainer(); app.trainerPid = 0; app.seq = App::Seq::Idle; app.seqTrainerPid = 0;
    }
    {   // a trainer that closes by itself right after starting is named in the report; events are not counted as presses
        auto advance = [&](double sec) { for (double t = 0; t < sec; t += 0.1) { g_time += 0.1; app.Tick(); } };
        app.trainer.path = "D:\\T.exe"; app.trainer.autoStart = false; app.trainer.autoSeq = false;
        app.pressLog.clear(); app.trainerQuickExits = 0; app.trainerCheckAt = 0;
        g_fakeTrainerPid = 0; app.StartTrainer(); advance(1.2);
        g_fakeTrainerPid = 0; advance(1.2);
        auto f = app.Diagnose();
        bool quick = false, wrong = false;
        for (auto& x : f) { quick = quick || x.find("closed by itself") != std::string::npos || x.find("انسد لحاله") != std::string::npos;
                            wrong = wrong || x.find("Keys reached") != std::string::npos || x.find("الأزرار وصلت") != std::string::npos; }
        expect(app.trainerQuickExits == 1 && quick, "a trainer that closes right after starting is reported");
        expect(!wrong, "no \"keys reached the trainer\" finding when nothing was pressed");
        // without sound: the trainer CT.ENGINE starts gets Wine's sound drivers off; one started outside is named
        app.settings.trainerMute = true; app.trainerCheckAt = 0;
        g_fakeTrainerPid = 0; app.StartTrainer(); advance(1.2);
        expect(g_lastLaunchMuted && app.trainerOwnPid == app.trainerPid && app.BuildReport().find("mute=1 started_by_us=2") != std::string::npos,
               "the trainer is started without sound");
        g_fakeTrainerPid = 9999; app.trainerCheckAt = 0; advance(1.2);  // someone started it outside CT.ENGINE
        f = app.Diagnose();
        bool outside = false;
        for (auto& x : f) outside = outside || x.find("outside CT.ENGINE") != std::string::npos || x.find("من برا البرنامج") != std::string::npos;
        expect(outside, "a trainer started outside CT.ENGINE is named (no-sound could not apply)");
        expect(MutedDllOverrides("") == "winealsa.drv,winepulse.drv,wineoss.drv,winecoreaudio.drv=" &&
               MutedDllOverrides("d3d9=n") == "d3d9=n;winealsa.drv,winepulse.drv,wineoss.drv,winecoreaudio.drv=", "existing overrides are kept");
        app.settings.trainerMute = false;
        app.trainer = Trainer(); app.trainerPid = 0; g_fakeTrainerPid = 0; app.trainerCheckAt = 0; advance(1.2);
    }
    {   // a game that crashed under risky Box64 settings: the report names them with the safe value
        app.lastLaunchExited = true; app.lastLaunchExit = 3; g_fakeBox64 = true;
        g_fakeEmu = "  BOX64_DYNAREC_FORWARD=512\r\n  BOX64_DYNAREC_NATIVEFLAGS=1\r\n  BOX64_DYNAREC_CALLRET=1\r\n  BOX64_DYNAREC_SAFEFLAGS=1\r\n"
                    "  BOX64_DYNAREC_BIGBLOCK=3\r\n  BOX64_DYNAREC_FASTROUND=1\r\n  BOX64_DYNAREC_X87DOUBLE=0\r\n";
        std::string all;
        for (auto& x : app.Diagnose()) all += x + "\n";
        expect(all.find("X87DOUBLE=0 (1)") != std::string::npos && all.find("SAFEFLAGS=1 (2)") != std::string::npos &&
               all.find("CALLRET=1 (0)") != std::string::npos && all.find("NATIVEFLAGS=1 (0)") != std::string::npos && all.find("BIGBLOCK") == std::string::npos,
               "a crash under risky Box64 settings names each one with its safe value");
        g_fakeEmu = "  BOX64_DYNAREC_SAFEFLAGS=2\r\n  BOX64_DYNAREC_X87DOUBLE=1\r\n  BOX64_DYNAREC_CALLRET=0\r\n";
        all.clear();
        for (auto& x : app.Diagnose()) all += x + "\n";
        expect(all.find("Box64 settings that trade") == std::string::npos && all.find("إعدادات Box64 سريعة") == std::string::npos, "safe Box64 settings: no warning");
        app.lastLaunchExited = false; g_fakeBox64 = false; g_fakeEmu = "  BOX64_DYNAREC_BIGBLOCK=1\r\n";
    }
    // the auto presses switch
    app.trainer.autoSeq = false;
    app.seq = App::Seq::Idle;
    app.trainerCheckAt = 0;
    app.trainer = Trainer();
    app.editIndex = 2;  // Money
    snprintf(app.editBuf, sizeof(app.editBuf), "777");
    click(275, 409);    // "Save & apply" in the edit window
    expect(app.editIndex == -1 && app.table.entries[2].value == "777", "edit window Save button writes the value");
    {   // updates
        setenv("CT_PREVIEW_UPDATE", "1", 1);
        app.updater.Check(); app.updatePromptedFor.clear(); app.Tick();
        expect(app.showUpdate && app.toast.empty(), "new version opens the update window");
        click(110, 666);  // later
        expect(!app.showUpdate && !app.updateRequested, "Later closes the window without updating");
        app.Tick();
        expect(!app.showUpdate, "the same version is not offered twice");
        app.showUpdate = true;
        bool attached = app.proc.Attached();
        click(280, 666);  // update now
        app.Tick();
        expect(app.updateRequested && app.updater.GetState() == Updater::Ready, "Update now downloads");
        expect(app.wantInstall == !attached, "install waits while a game is attached");
        if (attached) {
            app.proc.Detach(); app.Tick();
            expect(app.wantInstall, "install starts once the game is closed");
            std::string e; app.AttachPid(4120, e);
        }
        app.wantInstall = false; app.updateRequested = false; app.showUpdate = false;
        // install without asking
        app.settings.autoInstall = true;
        app.updater.Check(); app.updatePromptedFor.clear(); app.Tick();
        expect(!app.showUpdate && app.updateRequested, "auto install: no window, the download starts by itself");
        app.settings.autoInstall = false; app.wantInstall = false; app.updateRequested = false;
        unsetenv("CT_PREVIEW_UPDATE");
        app.updater.Check(); app.toast.clear();
    }
    {   // the scrollbar of the cheat list can be dragged with a finger (touch is a mouse in Winlator)
        app.screen = Screen::Cheats;
        app.showUpdate = app.showReport = app.browserOpen = app.showProcessPicker = app.keyPickerOpen = false;
        app.captureTarget = -2; app.editIndex = -1; app.editTrainerKey = -1;
        click(5, 5);
        ImGuiWindow* list = nullptr;
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) if (strstr(w->Name, "##list") && w->Active) list = w;
        expect(list && list->ScrollMax.y > 0 && list->ScrollbarY, "the cheat list shows a scrollbar");
        if (list) {
            list->Scroll.y = list->ScrollTarget.y = 0;
            click(5, 5);
            ImRect bar = ImGui::GetWindowScrollbarRect(list, ImGuiAxis_Y);
            float gx = (bar.Min.x + bar.Max.x) / 2 / scale, gy = (bar.Min.y + 30) / scale;  // the handle at the top
            expect(bar.GetWidth() >= 14 * scale * 0.9f, "the scrollbar is wide enough for a finger");
            for (int f = 0; f < 12; f++) {  // press on the handle, drag down, let go
                g_time += 0.05;
                io.DisplaySize = ImVec2((float)W, (float)H);
                io.DeltaTime = 0.05f;
                io.AddMousePosEvent(gx * scale, (gy + (f < 2 ? 0 : std::min(10, f - 2) * 12)) * scale);
                if (f == 1) io.AddMouseButtonEvent(0, true);
                if (f == 11) io.AddMouseButtonEvent(0, false);
                ImGui::NewFrame();
                UiDrawPanel(app);
                ImGui::Render();
                HandleTextures(ImGui::GetDrawData());
            }
            expect(list->Scroll.y > list->ScrollMax.y * 0.3f, "dragging the scrollbar down scrolls the list");
        }
    }
    printf("click tests: %d failure(s)\n", clickFails);
    if (clickFails && getenv("CT_CLICK_TESTS_ONLY")) return 1;
    if (getenv("CT_CLICK_TESTS_ONLY")) return 0;
    app.screen = Screen::Cheats; app.history.clear(); app.toast.clear();
    // freeze the first value
    for (size_t i = 0; i < app.table.entries.size(); i++)
        if (app.table.entries[i].IsValue()) { app.ToggleEntry(i); break; }
    app.rendererName = "OpenGL";
    app.SetEntryKey(1, 'G', 0);  // a plain letter, as you would use in Winlator
    app.captureTarget = 2;
    frames(false, "1-cheats");
    app.captureTarget = -2;
    app.showProcessPicker = true;
    app.procList = ListProcesses();
    frames(false, "2-choose-game");
    app.showProcessPicker = false;
    app.editIndex = 2;
    snprintf(app.editBuf, sizeof(app.editBuf), "999999");
    frames(false, "3-edit-value");
    app.editIndex = -1;
    app.screen = Screen::Scanner;
    snprintf(app.scanValue, sizeof(app.scanValue), "500");
    app.scanner.FirstScan(&app.proc, ScanType::Int32, "500");
    frames(false, "4-scanner");
    app.screen = Screen::Settings;
    frames(false, "5-settings");
    for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) if (strstr(w->Name, "##set")) w->Scroll.y = w->ScrollMax.y, w->ScrollTarget.y = 100000;
    frames(false, "5b-settings-lower");
    {   // a new version is out: the window, then the updates card with a rollback
        setenv("CT_PREVIEW_UPDATE", "1", 1);
        app.updater.Check();
        app.updatePromptedFor.clear();
        frames(false, "14-update-window");
        app.showUpdate = false;
        g_fakeRollback = true;
        frames(false, "14b-update-card");
        g_fakeRollback = false;
        unsetenv("CT_PREVIEW_UPDATE");
        app.updater.Check();
        app.toast.clear();
    }
    {   // a scripts-only table, like the DMC one, and the analysis window
        CtTable keep = app.table;
        std::vector<EntryRuntime> keepRt = app.rt;
        std::string e2;
        app.LoadCtText("<CheatTable><CheatEntries><CheatEntry><ID>0</ID><Description>\"Unlimited Mission Timer\"</Description><VariableType>Auto Assembler Script</VariableType><AssemblerScript>[ENABLE]\naobscanmodule(INJECT,Game.exe,F3 0F 11 40 10)\n[DISABLE]\n</AssemblerScript></CheatEntry></CheatEntries></CheatTable>",
                       "D:\\Games\\DMC\\DMC-DevilMayCry.CT", e2);
        app.screen = Screen::Cheats;
        frames(false, "10-scripts-only");
        app.RunReport();
        frames(false, "11-analysis");
        app.showReport = false;
        app.table = keep; app.rt = keepRt;
    }
    // trainer card + keys (FLiNG template), one key automatic
    app.trainer.path = "D:\\Trainers\\Rise of the Tomb Raider v1.0 Plus 23 Trainer.exe";
    app.TrainerTemplate(0);
    app.trainer.keys[0].name = "صحة لا نهائية";
    app.trainer.keys[0].autoPress = true;
    app.trainer.keys[1].name = "ذخيرة لا نهائية";
    app.screen = Screen::Cheats;
    app.StartTrainerSequence(38);
    frames(false, "12-trainer");
    app.OpenKeyPicker(-101);
    frames(false, "12d-key-picker");
    app.keyPickerOpen = false; app.captureTarget = -2;
    {
        // scroll the list to show the trainer keys
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) if (strstr(w->Name, "##list")) w->Scroll.y = w->ScrollMax.y, w->ScrollTarget.y = 100000;
        frames(false, "12b-trainer-keys");
        unsigned long tp = app.trainerPid;
        app.trainerPid = 7000;
        app.keyOn.assign(app.trainer.keys.size(), false);
        if (app.keyOn.size() > 2) { app.keyOn[0] = true; app.keyOn[2] = true; }
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) if (strstr(w->Name, "##list")) w->Scroll.y = w->ScrollTarget.y = std::max(0.f, w->ScrollMax.y - 1530);
        frames(false, "12g-trainer-on");
        app.lastLaunchNeededAdmin = true;
        for (int k = 0; k < 2; k++) {  // the page grows by the button: scroll again after it has been laid out
            for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
                if (strstr(w->Name, "##list")) w->Scroll.y = w->ScrollTarget.y = std::max(0.f, w->ScrollMax.y - 10);
            frames(false, "12h-trainer-admin");
        }
        g_relaunched = false; app.wantExit = false;
        click(195, 362);
        expect(g_relaunched && app.wantExit, "\"restart as administrator\" relaunches CT.ENGINE elevated and closes this copy");
        app.wantExit = false;
        app.lastLaunchNeededAdmin = false;
        app.trainerPid = tp;
        app.keyOn.clear();
    }
    app.editTrainerKey = 0;
    snprintf(app.editBuf, sizeof(app.editBuf), "%s", app.trainer.keys[0].name.c_str());
    frames(false, "12e-trainer-key-edit");
    app.editTrainerKey = -1;
    app.OpenKeyPicker(-1000);
    frames(false, "12f-screen-key-picker");
    app.keyPickerOpen = false; app.captureTarget = -2;
    W = (int)(kMiniW * scale); H = (int)(UiMiniHeight(app) * scale); g_mini = true;
    frames(false, "12c-mini-trainer");
    g_mini = false; W = (int)(kPanelW * scale); H = (int)(kPanelH * scale);
    // a cheat armed before the game: detach and look at the list
    app.proc.Detach();
    app.toast.clear();
    frames(false, "13-armed-before-game");
    std::string e3; app.AttachPid(4120, e3);
    app.trainer = Trainer();
    app.settings.arabic = false;
    app.settings.theme = 1;
    app.screen = Screen::Cheats;
    frames(false, "6-cheats-english-pink");
    app.settings.arabic = true;
    app.settings.theme = 0;
    app.settings.library = {{"D:\\Games\\Hollow Knight\\hollow_knight.exe", "D:\\Games\\Hollow Knight\\HollowKnight.CT"},
                            {"D:\\Games\\TestGame\\TestGame.exe", "D:\\Games\\TestGame\\TestGame.CT"},
                            {"E:\\Portable\\OldGame\\game.exe", ""}};
    app.screen = Screen::Games;
    frames(false, "8-games");
    app.folderPicked = "D:\\Games\\Hollow Knight";
    app.folderExes = {"D:\\Games\\Hollow Knight\\hollow_knight.exe", "D:\\Games\\Hollow Knight\\tools\\launcher.exe"};
    app.showFolderPick = true;
    frames(false, "8b-folder");
    app.showFolderPick = false;
    app.history = {Screen::Cheats};
    app.OpenBrowser(BrowseMode::GameExe);
    app.BrowserEnter("");
    frames(false, "8c-browser-drives");
    app.BrowserEnter("D:\\Games");
    frames(false, "8d-browser-folder");
    app.browseMode = BrowseMode::GameFolder;
    app.BrowserEnter("D:\\Games");
    frames(false, "8e-browser-pickfolder");
    app.browserOpen = false;
    app.screen = Screen::Cheats;
    W = (int)(kMiniW * scale);
    H = (int)(UiMiniHeight(app) * scale);
    g_mini = true;
    frames(false, "9-mini");
    g_mini = false;
    W = H = (int)(60 * scale);
    frames(true, "7-bubble");
    app.trainer.keys = {TrainerKey{"x", 0x61, 0, true}};
    app.StartTrainerSequence(42);
    app.squareBubble = true;
    frames(true, "7c-bubble-countdown");
    app.squareBubble = false;
    app.seq = App::Seq::Idle;
    app.squareBubble = true;
    frames(true, "7b-bubble-square");
    // no table / not attached
    static App empty;
    (void)empty;
    return 0;
}
