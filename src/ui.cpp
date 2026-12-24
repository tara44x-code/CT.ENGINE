// CT.ENGINE - user interface
#include "ui.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "../third_party/imgui/imgui.h"
#include "app.h"

namespace {

std::string LowerAsciiStr(const std::string& s) {
    std::string o = s;
    for (auto& c : o)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return o;
}

// ---- palette ---------------------------------------------------------------
ImU32 Hex(unsigned rgb, int a = 255) { return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, a); }
const unsigned kBg = 0x0B0D17, kCard = 0x11142A, kCard2 = 0x141830, kBorder = 0x23284A, kText = 0xEEF1FF, kMuted = 0xB4BCDC,
               kOff = 0x2A2F4D, kGreen = 0x39FF9A, kPink = 0xFF2BD6, kRed = 0xFF5A6E, kNav = 0x090B14;
const unsigned kAccents[4] = {0x22E6FF, 0xFF2BD6, 0x39FF9A, 0xA970FF};
const unsigned kSoft = 0xE2E6F8;  // labels on buttons and cards: bright enough to read on a phone

App* A = nullptr;
float Sc(float v) { return v * A->scale; }
unsigned Accent() { return kAccents[A->settings.theme & 3]; }

// every text size goes through the user's text size (Settings > Text size); measuring and drawing agree
ImVec2 TextSize(ImFont* f, float size, const char* t) { return f->CalcTextSizeA(size * A->TextScale(), FLT_MAX, 0.0f, t); }

// A horizontal lane between l and r; "start" is the reading edge (right in Arabic, left in English).
struct Lane {
    float l, r;
    bool rtl;
    float Start(float off, float w) const { return rtl ? r - off - w : l + off; }
    float End(float off, float w) const { return rtl ? l + off : r - off - w; }
    float Width() const { return r - l; }
};

void Text(ImDrawList* dl, ImFont* f, float size, ImVec2 p, unsigned rgb, const char* t, int alpha = 255) {
    dl->AddText(f, Sc(size) * A->TextScale(), p, Hex(rgb, alpha), t);
}

// Text placed at `off` from the lane's start edge. Returns its width.
float TextStart(ImDrawList* dl, const Lane& ln, float off, float y, ImFont* f, float size, unsigned rgb, const char* t, int alpha = 255) {
    float w = TextSize(f, Sc(size), t).x;
    Text(dl, f, size, ImVec2(ln.Start(off, w), y), rgb, t, alpha);
    return w;
}

// Shortens a LOGICAL string until its display form fits.
std::string Fit(const std::string& logical, ImFont* f, float size, float maxW) {
    if (TextSize(f, Sc(size), A->Vis(logical)).x <= maxW) return logical;
    std::string s = logical;
    while (!s.empty()) {
        do { s.pop_back(); } while (!s.empty() && ((unsigned char)s.back() & 0xC0) == 0x80);
        if (!s.empty()) s.pop_back();  // drop the lead byte of the trimmed char too, if any partial left
        std::string t = s + "\xE2\x80\xA6";
        if (TextSize(f, Sc(size), A->Vis(t)).x <= maxW) return t;
    }
    return "\xE2\x80\xA6";
}

// the game we expect (from the CT table or last time) goes to the top of the list
void SortProcesses(std::vector<ProcessInfo>& v) {
    std::string hint = LowerAsciiStr(A->table.processHint), last = LowerAsciiStr(A->settings.lastProcess);
    std::stable_partition(v.begin(), v.end(), [&](const ProcessInfo& p) {
        std::string l = LowerAsciiStr(p.exe);
        return (!hint.empty() && l == hint) || (!last.empty() && l == last);
    });
}

bool Hit(const char* id, ImVec2 p, ImVec2 sz) {
    ImGui::SetCursorScreenPos(p);
    return ImGui::InvisibleButton(id, ImVec2(std::max(1.0f, sz.x), std::max(1.0f, sz.y)));
}

void Card(ImDrawList* dl, ImVec2 p, ImVec2 sz, unsigned border = kBorder, int borderA = 255, unsigned fill = kCard) {
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(fill), Sc(16));
    dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(border, borderA), Sc(16), 0, Sc(1));
}

// Pill button. style 0 = filled accent, 1 = outline, 2 = danger outline
bool Button(const char* id, ImVec2 p, ImVec2 sz, const char* label, int style = 0, bool enabled = true) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool clicked = Hit(id, p, sz) && enabled;
    bool hov = ImGui::IsItemHovered() && enabled;
    ImVec2 q(p.x + sz.x, p.y + sz.y);
    unsigned acc = Accent();
    int a = enabled ? 255 : 90;
    if (style == 0) {
        if (enabled) dl->AddRectFilled(ImVec2(p.x - 2, p.y - 2), ImVec2(q.x + 2, q.y + 2), Hex(acc, hov ? 70 : 40), Sc(12));
        dl->AddRectFilled(p, q, Hex(acc, a), Sc(10));
    } else {
        unsigned c = style == 2 ? kRed : 0x2E3456;
        dl->AddRectFilled(p, q, Hex(kCard2, hov ? 255 : 200), Sc(10));
        dl->AddRect(p, q, Hex(c, a), Sc(10), 0, Sc(1));
    }
    ImFont* f = A->fontBold;
    float fs = 13;
    ImVec2 ts = TextSize(f, Sc(fs), label);
    float room = sz.x - Sc(10);
    if (ts.x > room) {  // a long label in a big text size: shrink it to the button instead of spilling out
        fs = std::max(8.0f, fs * room / ts.x);
        ts = TextSize(f, Sc(fs), label);
    }
    unsigned tc = style == 0 ? 0x07080F : style == 2 ? kRed : kSoft;
    dl->PushClipRect(p, q, true);
    Text(dl, f, fs, ImVec2(p.x + (sz.x - ts.x) * 0.5f, p.y + (sz.y - ts.y) * 0.5f), tc, label, a);
    dl->PopClipRect();
    return clicked;
}

// Toggle switch. "On" puts the knob on the lane's end side (left in Arabic, right in English).
bool Toggle(const char* id, ImVec2 p, bool on, bool enabled = true, float w = 52, float h = 30) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    w = Sc(w);
    h = Sc(h);
    bool clicked = Hit(id, p, ImVec2(w, h)) && enabled;
    unsigned acc = Accent();
    ImVec2 q(p.x + w, p.y + h);
    if (on && enabled) dl->AddRectFilled(ImVec2(p.x - 3, p.y - 3), ImVec2(q.x + 3, q.y + 3), Hex(acc, 50), h);
    dl->AddRectFilled(p, q, on ? Hex(acc, enabled ? 255 : 90) : Hex(kOff, enabled ? 255 : 120), h * 0.5f);
    bool knobLeft = A->Rtl() ? on : !on;
    float r = h * 0.5f - Sc(3);
    ImVec2 c(knobLeft ? p.x + h * 0.5f : q.x - h * 0.5f, p.y + h * 0.5f);
    dl->AddCircleFilled(c, r, IM_COL32(255, 255, 255, enabled ? 255 : 120));
    return clicked;
}

// ---- icons (24x24 grid scaled into a box) --------------------------------
ImVec2 G(ImVec2 o, float s, float x, float y) { return ImVec2(o.x + x * s / 24.0f, o.y + y * s / 24.0f); }

void IconBolt(ImDrawList* dl, ImVec2 o, float s, ImU32 c, bool fill) {
    ImVec2 pts[6] = {G(o, s, 13, 2), G(o, s, 3, 14), G(o, s, 12, 14), G(o, s, 11, 22), G(o, s, 21, 10), G(o, s, 12, 10)};
    if (fill) {  // two convex halves: the concave fill left a notch in the bolt
        ImVec2 top[4] = {G(o, s, 13, 2), G(o, s, 3, 14), G(o, s, 12.4f, 14), G(o, s, 12.6f, 10)};
        ImVec2 bot[4] = {G(o, s, 11.6f, 10), G(o, s, 21, 10), G(o, s, 11, 22), G(o, s, 12.4f, 14)};
        dl->AddConvexPolyFilled(top, 4, c);
        dl->AddConvexPolyFilled(bot, 4, c);
    }
    else dl->AddPolyline(pts, 6, c, ImDrawFlags_Closed, Sc(2));
}
void IconSearch(ImDrawList* dl, ImVec2 o, float s, ImU32 c) {
    dl->AddCircle(G(o, s, 11, 11), 7 * s / 24, c, 0, Sc(2));
    dl->AddLine(G(o, s, 16.5f, 16.5f), G(o, s, 21, 21), c, Sc(2));
}
void IconGear(ImDrawList* dl, ImVec2 o, float s, ImU32 c) {
    ImVec2 ctr = G(o, s, 12, 12);
    dl->AddCircle(ctr, 3.2f * s / 24, c, 0, Sc(2));
    dl->AddCircle(ctr, 7.2f * s / 24, c, 0, Sc(2));
    for (int k = 0; k < 8; k++) {
        float an = k * 3.14159265f / 4;
        ImVec2 d(cosf(an), sinf(an));
        dl->AddLine(ImVec2(ctr.x + d.x * 7.2f * s / 24, ctr.y + d.y * 7.2f * s / 24), ImVec2(ctr.x + d.x * 10.5f * s / 24, ctr.y + d.y * 10.5f * s / 24), c, Sc(2.4f));
    }
}
void IconFile(ImDrawList* dl, ImVec2 o, float s, ImU32 c) {
    ImVec2 pts[5] = {G(o, s, 14, 3), G(o, s, 6, 3), G(o, s, 6, 21), G(o, s, 18, 21), G(o, s, 18, 7)};
    dl->AddPolyline(pts, 5, c, ImDrawFlags_Closed, Sc(1.8f));
    dl->AddLine(G(o, s, 14, 3), G(o, s, 14, 7), c, Sc(1.8f));
    dl->AddLine(G(o, s, 14, 7), G(o, s, 18, 7), c, Sc(1.8f));
    dl->AddLine(G(o, s, 9, 14), G(o, s, 15, 14), c, Sc(1.8f));
}
void IconX(ImDrawList* dl, ImVec2 o, float s, ImU32 c) {
    dl->AddLine(G(o, s, 6, 6), G(o, s, 18, 18), c, Sc(2.2f));
    dl->AddLine(G(o, s, 18, 6), G(o, s, 6, 18), c, Sc(2.2f));
}
void IconMinus(ImDrawList* dl, ImVec2 o, float s, ImU32 c) { dl->AddLine(G(o, s, 5, 12), G(o, s, 19, 12), c, Sc(2.2f)); }
void IconPlus(ImDrawList* dl, ImVec2 o, float s, ImU32 c) {
    dl->AddLine(G(o, s, 5, 12), G(o, s, 19, 12), c, Sc(2.2f));
    dl->AddLine(G(o, s, 12, 5), G(o, s, 12, 19), c, Sc(2.2f));
}

void IconPad(ImDrawList* dl, ImVec2 o, float s, ImU32 c) {
    dl->AddRect(G(o, s, 2, 7), G(o, s, 22, 18), c, 5 * s / 24, 0, Sc(2));
    dl->AddLine(G(o, s, 7, 10), G(o, s, 7, 15), c, Sc(2));
    dl->AddLine(G(o, s, 4.5f, 12.5f), G(o, s, 9.5f, 12.5f), c, Sc(2));
    dl->AddCircleFilled(G(o, s, 16, 11), 1.4f * s / 24 + 0.6f, c);
    dl->AddCircleFilled(G(o, s, 18.5f, 14), 1.4f * s / 24 + 0.6f, c);
}
void IconFolder(ImDrawList* dl, ImVec2 o, float s, ImU32 c) {
    ImVec2 pts[6] = {G(o, s, 3, 6), G(o, s, 9, 6), G(o, s, 11, 8), G(o, s, 21, 8), G(o, s, 21, 19), G(o, s, 3, 19)};
    dl->AddPolyline(pts, 6, c, ImDrawFlags_Closed, Sc(1.8f));
}
void IconExpand(ImDrawList* dl, ImVec2 o, float s, ImU32 c) {
    dl->AddRect(G(o, s, 4, 4), G(o, s, 20, 20), c, 3 * s / 24, 0, Sc(2));
    dl->AddLine(G(o, s, 4, 9), G(o, s, 20, 9), c, Sc(2));
}
void IconBack(ImDrawList* dl, ImVec2 o, float s, ImU32 c) {  // points to where you came from: right in Arabic, left in English
    bool rtl = A->Rtl();
    float tip = rtl ? 19 : 5, tail = rtl ? 5 : 19, wing = rtl ? 13 : 11;
    dl->AddLine(G(o, s, tail, 12), G(o, s, tip, 12), c, Sc(2.4f));
    dl->AddLine(G(o, s, tip, 12), G(o, s, wing, 6), c, Sc(2.4f));
    dl->AddLine(G(o, s, tip, 12), G(o, s, wing, 18), c, Sc(2.4f));
}
void IconUp(ImDrawList* dl, ImVec2 o, float s, ImU32 c) {
    dl->AddLine(G(o, s, 12, 19), G(o, s, 12, 5), c, Sc(2.4f));
    dl->AddLine(G(o, s, 12, 5), G(o, s, 6, 11), c, Sc(2.4f));
    dl->AddLine(G(o, s, 12, 5), G(o, s, 18, 11), c, Sc(2.4f));
}
void IconDrive(ImDrawList* dl, ImVec2 o, float s, ImU32 c) {
    dl->AddRect(G(o, s, 3, 8), G(o, s, 21, 17), c, 2 * s / 24, 0, Sc(1.8f));
    dl->AddCircleFilled(G(o, s, 17, 12.5f), 1.3f * s / 24 + 0.5f, c);
}
void IconPlay(ImDrawList* dl, ImVec2 o, float s, ImU32 c) {
    dl->AddTriangleFilled(G(o, s, 7, 4), G(o, s, 7, 20), G(o, s, 20, 12), c);
}

bool IconButton(const char* id, ImVec2 p, float size, void (*icon)(ImDrawList*, ImVec2, float, ImU32)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool c = Hit(id, p, ImVec2(size, size));
    bool hov = ImGui::IsItemHovered();
    dl->AddRectFilled(p, ImVec2(p.x + size, p.y + size), Hex(kCard2, hov ? 255 : 220), Sc(12));
    dl->AddRect(p, ImVec2(p.x + size, p.y + size), Hex(0x262B47), Sc(12), 0, Sc(1));
    float is = size * 0.45f;
    icon(dl, ImVec2(p.x + (size - is) / 2, p.y + (size - is) / 2), is, Hex(kSoft));
    return c;
}

// ---- pieces ------------------------------------------------------------------
const float kHeaderH = 80, kNavH = 74;

// back: closes the open window first, then goes to the previous screen
void DrawBackButton(float W) {
    Lane ln{Sc(20), W - Sc(20), A->Rtl()};
    if (!A->CanGoBack()) return;  // nothing to go back to: keep the header clean
    ImVec2 p(ln.End(Sc(52), Sc(44)), Sc(18));
    ImGui::PushID("back");
    bool c = IconButton("##back", p, Sc(44), IconBack);
    ImGui::PopID();
    ImGui::GetWindowDrawList()->AddRect(p, ImVec2(p.x + Sc(44), p.y + Sc(44)), Hex(Accent(), 160), Sc(12), 0, Sc(1.2f));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("رجوع", "Back"));
    if (c) A->GoBack();
}

void DrawHeader(float W) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Lane ln{Sc(20), W - Sc(20), A->Rtl()};
    float logo = Sc(48);
    float lx = ln.Start(0, logo), ly = Sc(16);
    if (A->logoTex) {
        float w = logo, h = logo;
        if (A->logoAspect > 1) h = logo / A->logoAspect;
        else w = logo * A->logoAspect;
        dl->AddImage((ImTextureID)A->logoTex, ImVec2(lx + (logo - w) / 2, ly + (logo - h) / 2), ImVec2(lx + (logo + w) / 2, ly + (logo + h) / 2));
    } else {
        dl->AddRect(ImVec2(lx, ly), ImVec2(lx + logo, ly + logo), Hex(Accent()), Sc(14), 0, Sc(1.5f));
    }
    float tx = logo + Sc(12);
    float tw = TextStart(dl, ln, tx, Sc(17), A->fontBold, 21, Accent(), "CT.ENGINE");
    (void)tw;
    std::string ver = std::string(A->settings.arabic ? "الإصدار " : "Version ") + CT_VERSION;
    TextStart(dl, ln, tx, Sc(44), A->fontRegular, 13, kMuted, A->Vis(ver));
    if (IconButton("##min", ImVec2(ln.End(0, Sc(44)), Sc(18)), Sc(44), IconMinus)) A->wantBubble = true;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("تصغير إلى الدائرة العائمة", "Minimize to the floating bubble"));
    DrawBackButton(W);
}

void DrawNav(float W, float H) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float y = H - Sc(kNavH);
    dl->AddRectFilled(ImVec2(0, y), ImVec2(W, H), Hex(kNav), Sc(22), ImDrawFlags_RoundCornersBottom);
    dl->AddLine(ImVec2(0, y), ImVec2(W, y), Hex(0x1E2236), Sc(1));
    struct Item { Screen s; const char* ar; const char* en; int icon; };
    Item items[4] = {{Screen::Cheats, "التفعيلات", "Cheats", 0}, {Screen::Games, "ألعابي", "Games", 3},
                     {Screen::Scanner, "بحث الذاكرة", "Scanner", 1}, {Screen::Settings, "الإعدادات", "Settings", 2}};
    Lane ln{0, W, A->Rtl()};
    float cw = W / 4;
    for (int i = 0; i < 4; i++) {
        float x = ln.Start(i * cw, cw);
        bool sel = A->screen == items[i].s;
        ImU32 c = sel ? Hex(Accent()) : Hex(kMuted);
        char id[16];
        snprintf(id, sizeof(id), "##nav%d", i);
        if (Hit(id, ImVec2(x, y + Sc(4)), ImVec2(cw, Sc(kNavH - 8)))) {
            A->GoTo(items[i].s);
            A->showProcessPicker = false;
        }
        float is = Sc(24);
        ImVec2 io(x + (cw - is) / 2, y + Sc(12));
        if (items[i].icon == 0) IconBolt(dl, io, is, c, false);
        else if (items[i].icon == 1) IconSearch(dl, io, is, c);
        else if (items[i].icon == 3) IconPad(dl, io, is, c);
        else IconGear(dl, io, is, c);
        const char* t = A->Tr(items[i].ar, items[i].en);
        ImFont* f = sel ? A->fontBold : A->fontRegular;
        ImVec2 ts = TextSize(f, Sc(12), t);
        dl->AddText(f, Sc(12) * A->TextScale(), ImVec2(x + (cw - ts.x) / 2, y + Sc(40)), c, t);
    }
}

// status card: which game we are attached to
void DrawStatusCard(float W, float y) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p(Sc(20), y), sz(W - Sc(40), Sc(66));
    Card(dl, p, sz);
    Lane ln{p.x + Sc(16), p.x + sz.x - Sc(16), A->Rtl()};
    bool on = A->proc.Attached();
    float dot = Sc(10);
    ImVec2 dc(ln.Start(0, dot) + dot / 2, y + sz.y / 2);
    if (on) dl->AddCircleFilled(dc, dot, Hex(kGreen, 50));
    dl->AddCircleFilled(dc, dot / 2, on ? Hex(kGreen) : Hex(kRed));
    float tx = dot + Sc(12);
    TextStart(dl, ln, tx, y + Sc(11), A->fontBold, 15, kText, on ? A->Tr("متصل باللعبة", "Attached to the game") : A->Tr("غير متصل", "Not attached"));
    std::string sub;
    if (on) {
        char b[160];
        snprintf(b, sizeof(b), "%s  ·  PID %lu  ·  %s", A->proc.Exe().c_str(), A->proc.Pid(), A->proc.Is64() ? "x64" : "x86");
        sub = b;
    } else {
        sub = A->settings.arabic ? "شغّل اللعبة ثم اضغط اختيار" : "Start the game, then press Choose";
    }
    float bw = Sc(76);
    sub = Fit(sub, A->fontRegular, 12.5f, ln.Width() - tx - bw - Sc(10));
    TextStart(dl, ln, tx, y + Sc(36), A->fontRegular, 12.5f, kMuted, A->Vis(sub));
    if (Button("##pick", ImVec2(ln.End(0, bw), y + Sc(15)), ImVec2(bw, Sc(36)), on ? A->Tr("تغيير", "Change") : A->Tr("اختيار", "Choose"), on ? 1 : 0)) {
        A->showProcessPicker = true;
        A->procList = ListProcesses();
        SortProcesses(A->procList);
        A->procFilter[0] = 0;
    }
}

void DrawCtCard(float W, float y) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p(Sc(20), y), sz(W - Sc(40), Sc(66));
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(kCard), Sc(16));
    // dashed neon border
    unsigned acc = Accent();
    {
        float x0 = p.x, y0 = p.y, x1 = p.x + sz.x, y1 = p.y + sz.y, d = Sc(7), g = Sc(5), r = Sc(16);
        dl->AddRect(p, ImVec2(x1, y1), Hex(acc, 40), r, 0, Sc(1));
        for (float x = x0 + r; x < x1 - r; x += d + g) {
            dl->AddLine(ImVec2(x, y0), ImVec2(std::min(x + d, x1 - r), y0), Hex(acc), Sc(1.2f));
            dl->AddLine(ImVec2(x, y1), ImVec2(std::min(x + d, x1 - r), y1), Hex(acc), Sc(1.2f));
        }
        for (float yy = y0 + r; yy < y1 - r; yy += d + g) {
            dl->AddLine(ImVec2(x0, yy), ImVec2(x0, std::min(yy + d, y1 - r)), Hex(acc), Sc(1.2f));
            dl->AddLine(ImVec2(x1, yy), ImVec2(x1, std::min(yy + d, y1 - r)), Hex(acc), Sc(1.2f));
        }
    }
    Lane ln{p.x + Sc(16), p.x + sz.x - Sc(16), A->Rtl()};
    float is = Sc(28);
    IconFile(dl, ImVec2(ln.Start(0, is), y + (sz.y - is) / 2), is, Hex(acc));
    float tx = is + Sc(12), bw = Sc(104);
    std::string name, sub;
    if (A->tableLoaded) {
        name = A->table.fileName;
        char b[160];
        if (A->settings.arabic) snprintf(b, sizeof(b), "%d تفعيلات  ·  %d سكربت", A->table.valueCount, A->table.scriptCount);
        else snprintf(b, sizeof(b), "%d cheats  ·  %d script(s)", A->table.valueCount, A->table.scriptCount);
        sub = b;
    } else {
        name = A->settings.arabic ? "لا يوجد ملف CT" : "No CT file";
        sub = A->settings.arabic ? "استدعِ جدول Cheat Engine للعبة" : "Load a Cheat Engine table";
    }
    float maxw = ln.Width() - tx - bw - Sc(10);
    TextStart(dl, ln, tx, y + Sc(11), A->fontBold, 15, kText, A->Vis(Fit(name, A->fontBold, 15, maxw)));
    TextStart(dl, ln, tx, y + Sc(36), A->fontRegular, 12.5f, kMuted, A->Vis(Fit(sub, A->fontRegular, 12.5f, maxw)));
    if (Button("##loadct", ImVec2(ln.End(0, bw), y + Sc(15)), ImVec2(bw, Sc(36)), A->Tr("استدعاء CT", "Load CT"))) A->LoadCtDialog();
}

void DrawTrainerCard(float W, float y) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p(Sc(20), y), sz(W - Sc(40), Sc(58));
    bool has = !A->trainer.path.empty();
    bool running = has && A->TrainerRunning();
    Card(dl, p, sz, running ? kGreen : kBorder, running ? 150 : 255);
    Lane ln{p.x + Sc(14), p.x + sz.x - Sc(14), A->Rtl()};
    float is = Sc(26);
    IconPad(dl, ImVec2(ln.Start(0, is), y + (sz.y - is) / 2), is, Hex(0xFFC857));
    float tx = is + Sc(10);
    float bw = Sc(92);
    float maxw = ln.Width() - tx - bw - Sc(44);
    bool ar = A->settings.arabic;
    if (!has) {
        TextStart(dl, ln, tx, y + Sc(9), A->fontBold, 14, kText, A->Tr("التراينر", "Trainer"));
        TextStart(dl, ln, tx, y + Sc(31), A->fontRegular, 11.5f, kMuted,
                  A->Vis(Fit(ar ? "مثل FLiNG: البرنامج يضغط أزراره بدالك" : "Like FLiNG: CT.ENGINE presses its keys for you", A->fontRegular, 11.5f, ln.Width() - tx - bw - Sc(10))));
        if (Button("##trpick", ImVec2(ln.End(0, bw), y + Sc(12)), ImVec2(bw, Sc(34)), A->Tr("استدعاء تراينر", "Add trainer"))) A->PickTrainer();
        return;
    }
    TextStart(dl, ln, tx, y + Sc(9), A->fontBold, 14, kText, A->Vis(Fit(BaseName(A->trainer.path), A->fontBold, 14, maxw)));
    char b[96];
    snprintf(b, sizeof(b), ar ? "%zu أزرار  ·  %s" : "%zu keys  ·  %s", A->trainer.keys.size(), running ? (ar ? "شغال" : "running") : (ar ? "مو شغال" : "not running"));
    std::string st = A->TrainerSequenceStatus();
    bool active = A->seq == App::Seq::Waiting || A->seq == App::Seq::Pressing;
    TextStart(dl, ln, tx, y + Sc(31), A->fontRegular, 11.5f, active ? 0xFFC857 : running ? kGreen : kMuted,
              A->Vis(Fit(active ? st : std::string(b), A->fontRegular, 11.5f, maxw)));
    if (IconButton("##trdel", ImVec2(ln.End(0, Sc(32)), y + Sc(13)), Sc(32), IconX)) A->RemoveTrainer();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("حذف التراينر", "Remove the trainer"));
    if (Button("##trrun", ImVec2(ln.End(Sc(40), bw), y + Sc(12)), ImVec2(bw, Sc(34)), running ? A->Tr("شغال", "Running") : A->Tr("تشغيل", "Start"), running ? 1 : 0, !running))
        A->StartTrainer();
}

std::string TypeLabel(VarType t) {
    if (!A->settings.arabic) return VarTypeName(t);
    switch (t) {
        case VarType::Byte: return "1 بايت";
        case VarType::Bytes2: return "2 بايت";
        case VarType::Bytes4: return "4 بايت";
        case VarType::Bytes8: return "8 بايت";
        case VarType::Float: return "عشري";
        case VarType::Double: return "عشري مزدوج";
        default: return VarTypeName(t);
    }
}

std::string EntrySub(size_t i) {
    const CtEntry& e = A->table.entries[i];
    const EntryRuntime& r = A->rt[i];
    bool ar = A->settings.arabic;
    if (e.type == VarType::Script) return ar ? "سكربت Auto Assembler (غير مدعوم بعد)" : "Auto Assembler script (not supported yet)";
    if (!e.IsValue()) return std::string(ar ? "نوع غير مدعوم: " : "Unsupported type: ") + e.typeText;
    std::string s;
    if (!A->proc.Attached() && e.active) s = std::string(ar ? "جاهزة، تتفعل أول ما تشتغل اللعبة: " : "Armed, turns on when the game runs: ") + e.value;
    else if (!A->proc.Attached()) s = ar ? "اضغط حتى تجهّزها قبل اللعبة" : "Tap to arm it before the game";
    else if (!r.resolved) s = std::string(ar ? "خطأ: " : "Error: ") + r.error;
    else if (e.active) s = std::string(ar ? "مثبتة على " : "Locked at ") + e.value;
    else s = std::string(ar ? "القيمة الحالية " : "Current ") + (r.current.empty() ? "?" : r.current);
    return s + "  ·  " + TypeLabel(e.type);
}

void DrawTrainerKeys(ImDrawList* dl, float cw, bool rtl) {
    bool ar = A->settings.arabic;
    ImVec2 hp = ImGui::GetCursorScreenPos();
    Lane hl{hp.x, hp.x + cw, rtl};
    float gw = TextStart(dl, hl, Sc(4), hp.y + Sc(6), A->fontBold, 14, 0xFFC857, A->Tr("أزرار التراينر", "Trainer keys"));
    float lx0 = rtl ? hl.l : hl.l + gw + Sc(14), lx1 = rtl ? hl.r - gw - Sc(14) : hl.r;
    dl->AddLine(ImVec2(lx0, hp.y + Sc(16)), ImVec2(lx1, hp.y + Sc(16)), Hex(0xFFC857, 60), Sc(1));
    ImGui::Dummy(ImVec2(cw, Sc(32)));
    int removeAt = -1;
    for (size_t i = 0; i < A->trainer.keys.size(); i++) {
        TrainerKey& k = A->trainer.keys[i];
        ImVec2 p = ImGui::GetCursorScreenPos();
        float rh = Sc(58);
        ImGui::PushID(1000 + (int)i);
        Card(dl, p, ImVec2(cw, rh), k.autoPress ? 0xFFC857 : kBorder, k.autoPress ? 130 : 255);
        Lane in{p.x + Sc(12), p.x + cw - Sc(12), rtl};
        float pw = Sc(58);
        if (Button("##press", ImVec2(in.End(0, pw), p.y + (rh - Sc(34)) / 2), ImVec2(pw, Sc(34)), A->Tr("ضغط", "Press"), 0, k.vk != 0)) A->PressTrainerKey(i);
        float used = pw + Sc(8);
        if (Toggle("##auto", ImVec2(in.End(used, Sc(40)), p.y + (rh - Sc(22)) / 2), k.autoPress, true, 40, 22)) { k.autoPress = !k.autoPress; A->SaveTrainer(); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("ينضغط تلقائياً بعد تشغيل اللعبة", "Pressed automatically after the game starts"));
        used += Sc(48);
        bool capturing = A->captureTarget == -100 - (int)i;
        std::string hk = capturing ? std::string(A->Tr("اضغط زر…", "Press a key…")) : k.vk ? HotkeyName(k.vk, k.mods) : std::string(A->Tr("+ زر", "+ key"));
        ImVec2 ts = TextSize(A->fontBold, Sc(11), hk.c_str());
        float chW = ts.x + Sc(14), chH = Sc(24);
        ImVec2 cpos(in.End(used, chW), p.y + (rh - chH) / 2);
        if (Hit("##tkey", cpos, ImVec2(chW, chH))) A->OpenKeyPicker(-100 - (int)i);
        dl->AddRectFilled(cpos, ImVec2(cpos.x + chW, cpos.y + chH), capturing ? Hex(Accent(), 140) : Hex(0x1A1E38), Sc(7));
        dl->AddRect(cpos, ImVec2(cpos.x + chW, cpos.y + chH), capturing ? Hex(Accent()) : Hex(0x2E3456), Sc(7), 0, Sc(1));
        Text(dl, A->fontBold, 11, ImVec2(cpos.x + Sc(7), cpos.y + (chH - ts.y) / 2), k.vk ? kSoft : kMuted, hk.c_str());
        used += chW + Sc(8);
        float maxw = in.Width() - used;
        TextStart(dl, in, 0, p.y + Sc(9), A->fontBold, 14, kText, A->Vis(Fit(k.name, A->fontBold, 14, maxw)));
        int trig = A->TriggerOf(i);
        std::string sub;
        if (trig && A->trainer.screenKeys) sub = std::string(ar ? "زر الشاشة " : "screen ") + HotkeyName(trig, 0);
        if (k.autoPress) sub += std::string(sub.empty() ? "" : "  ·  ") + (ar ? "تلقائي" : "auto");
        bool on = A->KeyIsOn(i) && A->trainerPid;
        if (on) sub = std::string(ar ? "شغال" : "ON") + (sub.empty() ? "" : "  ·  " + sub);
        if (sub.empty()) sub = ar ? "اضغط الاسم حتى تغيّره" : "tap the name to edit";
        TextStart(dl, in, 0, p.y + Sc(33), A->fontRegular, 11.5f, on ? kGreen : k.autoPress ? 0xFFC857 : trig ? 0x7FE7FF : kMuted, A->Vis(Fit(sub, A->fontRegular, 11.5f, maxw)));
        if (Hit("##tname", ImVec2(rtl ? in.r - maxw : in.l, p.y), ImVec2(maxw, rh))) {
            A->editTrainerKey = (int)i;
            snprintf(A->editBuf, sizeof(A->editBuf), "%s", k.name.c_str());
        }
        ImGui::PopID();
        ImGui::SetCursorScreenPos(p);
        ImGui::Dummy(ImVec2(cw, rh + Sc(6)));
    }
    (void)removeAt;
    // the timed sequence: status + press now / stop
    {
        ImVec2 sp = ImGui::GetCursorScreenPos();
        Lane sl{sp.x, sp.x + cw, rtl};
        float h2 = (cw - Sc(8)) / 2;
        bool active = A->seq == App::Seq::Waiting || A->seq == App::Seq::Pressing;
        int autoCount = 0;
        for (auto& k : A->trainer.keys) autoCount += k.autoPress && k.vk ? 1 : 0;
        std::string st = A->TrainerSequenceStatus();
        if (st.empty() && !A->trainer.autoSeq) st = ar ? "التفعيل التلقائي مطفي (شغّله من تحت)" : "Auto presses are off (switch below)";
        if (st.empty()) {
            char b[160];
            snprintf(b, sizeof(b), ar ? "%d أزرار تلقائية: بعد %d ثانية من تشغيل اللعبة، وحدة كل %d ثواني" : "%d auto keys: %d s after the game starts, one every %d s", autoCount,
                     A->settings.trainerDelay, A->settings.trainerGap);
            st = b;
        }
        TextStart(dl, sl, 0, sp.y, A->fontBold, 12.5f, 0xFFC857, A->Vis(Fit(st, A->fontBold, 12.5f, cw)));
        if (Button("##seqnow", ImVec2(sl.Start(0, h2), sp.y + Sc(24)), ImVec2(h2, Sc(34)), A->Tr("فعّل التلقائي الحين", "Press auto keys now"), 0,
                   autoCount > 0 && A->seq != App::Seq::Pressing))
            A->TrainerSequenceNow();
        if (Button("##seqstop", ImVec2(sl.Start(h2 + Sc(8), h2), sp.y + Sc(24)), ImVec2(h2, Sc(34)), A->Tr("إيقاف", "Stop"), 2, active)) A->StopTrainerSequence();
        ImGui::SetCursorScreenPos(sp);
        ImGui::Dummy(ImVec2(cw, Sc(68)));
    }
    // footer: add a key, templates, start with the game
    ImVec2 fp = ImGui::GetCursorScreenPos();
    float half = (cw - Sc(8)) / 2;
    Lane fl{fp.x, fp.x + cw, rtl};
    if (Button("##tadd", ImVec2(fl.Start(0, half), fp.y), ImVec2(half, Sc(34)), A->Tr("+ زر", "+ key"), 1)) A->AddTrainerKey();
    if (Button("##tfkeys", ImVec2(fl.Start(half + Sc(8), half), fp.y), ImVec2(half, Sc(34)), A->Tr("ترتيب أزرار F1 - F12", "Layout: F1 - F12"), 1)) A->TrainerTemplate(1);
    if (Button("##tfling", ImVec2(fl.Start(0, half), fp.y + Sc(42)), ImVec2(half, Sc(34)), A->Tr("ترتيب FLiNG الجديد", "Layout: FLiNG new"), 1)) A->TrainerTemplate(0);
    if (Button("##tflingold", ImVec2(fl.Start(half + Sc(8), half), fp.y + Sc(42)), ImVec2(half, Sc(34)), A->Tr("ترتيب FLiNG القديم", "Layout: FLiNG old"), 1)) A->TrainerTemplate(2);
    float ay = fp.y + Sc(88);
    TextStart(dl, fl, 0, ay + Sc(4), A->fontRegular, 12.5f, kText, A->Tr("يشتغل ويه اللعبة", "Start with the game"));
    if (Toggle("##tauto", ImVec2(fl.End(0, Sc(46)), ay), A->trainer.autoStart, true, 46, 26)) { A->trainer.autoStart = !A->trainer.autoStart; A->SaveTrainer(); }
    char lb[120];
    snprintf(lb, sizeof(lb), ar ? "التفعيل التلقائي بعد %d ثانية" : "Auto presses after %d s", A->settings.trainerDelay);
    TextStart(dl, fl, 0, ay + Sc(42), A->fontRegular, 12.5f, kText, A->Vis(lb));
    if (Toggle("##tautoseq", ImVec2(fl.End(0, Sc(46)), ay + Sc(38)), A->trainer.autoSeq, true, 46, 26)) {
        A->trainer.autoSeq = !A->trainer.autoSeq;
        if (!A->trainer.autoSeq) A->StopTrainerSequence();
        A->SaveTrainer();
    }
    TextStart(dl, fl, 0, ay + Sc(80), A->fontRegular, 12.5f, kText, A->Tr("أزرار شاشة Winlator تشغّل التراينر", "Winlator screen keys press the trainer"));
    TextStart(dl, fl, 0, ay + Sc(98), A->fontRegular, 10.5f, kMuted, A->Tr("0-9 تصير Numpad  ·  F1-F10 تصير Ctrl+Numpad", "0-9 become Numpad  ·  F1-F10 become Ctrl+Numpad"));
    if (Toggle("##tscreen", ImVec2(fl.End(0, Sc(46)), ay + Sc(80)), A->trainer.screenKeys, true, 46, 26)) {
        A->trainer.screenKeys = !A->trainer.screenKeys;
        A->SaveTrainer();
        A->RebuildTriggers();
    }
    TextStart(dl, fl, 0, ay + Sc(122), A->fontRegular, 12.5f, kText, A->Tr("إنعاش كود اللعبة بعد التفعيل", "Refresh game code after a press"));
    TextStart(dl, fl, 0, ay + Sc(140), A->fontRegular, 10.5f, kMuted, A->Tr("مهم بـ Winlator، حتى Box64 يشوف تغيير التراينر", "For Winlator: lets Box64 see the trainer's change"));
    if (Toggle("##tcode", ImVec2(fl.End(0, Sc(46)), ay + Sc(122)), A->settings.codeRefresh, true, 46, 26)) {
        A->settings.codeRefresh = !A->settings.codeRefresh;
        A->settingsDirty = true;
    }
    TextStart(dl, fl, 0, ay + Sc(164), A->fontRegular, 12.5f, kText, A->Tr("حفظ ملف CT error تلقائياً", "Save CT error by itself"));
    TextStart(dl, fl, 0, ay + Sc(182), A->fontRegular, 10.5f, kMuted, A->Tr("وانت داخل اللعبة، بدون ما تضغط شي", "While you play, no button needed"));
    if (Toggle("##tarep", ImVec2(fl.End(0, Sc(46)), ay + Sc(164)), A->settings.autoReport, true, 46, 26)) {
        A->settings.autoReport = !A->settings.autoReport;
        A->settingsDirty = true;
    }
    TextStart(dl, fl, 0, ay + Sc(206), A->fontRegular, 12.5f, kText, A->Tr("شغّل التراينر بدون صوت", "Start the trainer without sound"));
    TextStart(dl, fl, 0, ay + Sc(224), A->fontRegular, 10.5f, kMuted, A->Tr("حتى ما ياخذ صوت اللعبة (GameNative)", "So it cannot take the game's sound (GameNative)"));
    if (Toggle("##tmute", ImVec2(fl.End(0, Sc(46)), ay + Sc(206)), A->settings.trainerMute, true, 46, 26)) {
        A->settings.trainerMute = !A->settings.trainerMute;
        A->settingsDirty = true;
        if (A->TrainerRunning()) A->Toast(A->settings.arabic ? "ينطبق من التشغيل الجاي للتراينر" : "Applies the next time the trainer starts");
    }
    ImGui::SetCursorScreenPos(fp);
    float extra = 0;
    if (A->lastLaunchNeededAdmin && !RunningUnderWine() && !PlatformIsElevated()) {  // the trainer wants administrator rights
        TextStart(dl, fl, 0, ay + Sc(250), A->fontRegular, 11.5f, 0xFFC857, A->Tr("التراينر يحتاج صلاحيات المسؤول", "The trainer needs administrator rights"));
        if (Button("##elevate", ImVec2(fl.l, ay + Sc(272)), ImVec2(fl.Width(), Sc(38)), A->Tr("أعد تشغيل CT.ENGINE كمسؤول", "Restart CT.ENGINE as administrator"), 0)) {
            A->SaveTrainer();
            A->settings.Save();
            if (PlatformRelaunchElevated()) A->wantExit = true;
            else A->Toast(A->settings.arabic ? "ما انطت الصلاحيات" : "Not allowed");
        }
        extra = 84;
    }
    ImGui::Dummy(ImVec2(cw, Sc(336 + extra)));
}

void DrawCheatList(float W, float y, float h) {
    ImDrawList* pdl = ImGui::GetWindowDrawList();
    Lane head{Sc(20), W - Sc(20), A->Rtl()};
    float tw0 = TextStart(pdl, head, 0, y, A->fontBold, 16, kText, A->Tr("التفعيلات", "Cheats"));
    char b[64];
    snprintf(b, sizeof(b), A->settings.arabic ? "%d مفعّلة" : "%d on", A->ActiveCount());
    TextStart(pdl, head, tw0 + Sc(8), y + Sc(3), A->fontRegular, 12.5f, kMuted, A->Vis(b));
    {
        float bw = Sc(74), bh = Sc(28), by = y - Sc(5);
        bool any = A->tableLoaded && !A->table.entries.empty();
        if (Button("##restore", ImVec2(head.End(0, bw), by), ImVec2(bw, bh), A->Tr("استرجاع", "Restore"), 1, any)) A->RestoreAll();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("إطفاء الكل وإرجاع القيم الأصلية", "Turn all off and put the original values back"));
        if (Button("##export", ImVec2(head.End(bw + Sc(8), bw), by), ImVec2(bw, bh), A->Tr("تصدير", "Export"), 1, any)) A->ExportDialog();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("حفظ التفعيلات وقيمها وعناوين البحث كملف CT", "Save cheats, values and scanner addresses as a CT file"));
    }

    ImGui::SetCursorScreenPos(ImVec2(Sc(20), y + Sc(30)));
    ImGui::BeginChild("##list", ImVec2(W - Sc(40), h - Sc(30)), 0, ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetCursorScreenPos();
    float cw = ImGui::GetContentRegionAvail().x;
    bool rtl = A->Rtl();
    if (!A->tableLoaded || A->table.entries.empty()) {
        const char* m1 = A->Tr("لا توجد تفعيلات بعد", "No cheats yet");
        const char* m2 = A->Tr("استدعِ ملف CT أو أضف عناوين من بحث الذاكرة", "Load a CT file or add addresses from the scanner");
        ImVec2 s1 = TextSize(A->fontBold, Sc(15), m1), s2 = TextSize(A->fontRegular, Sc(12.5f), m2);
        Text(dl, A->fontBold, 15, ImVec2(o.x + (cw - s1.x) / 2, o.y + Sc(60)), kText, m1);
        Text(dl, A->fontRegular, 12.5f, ImVec2(o.x + (cw - s2.x) / 2, o.y + Sc(86)), kMuted, m2);
        ImGui::Dummy(ImVec2(cw, Sc(120)));
    }
    if (A->tableLoaded && A->table.valueCount == 0 && A->table.scriptCount > 0) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        float h = Sc(112);
        Card(dl, p, ImVec2(cw, h), 0xFFB020, 170);
        Lane in{p.x + Sc(14), p.x + cw - Sc(14), rtl};
        TextStart(dl, in, 0, p.y + Sc(10), A->fontBold, 14, 0xFFB020, A->Tr("هذا الملف كله سكربتات", "This file is scripts only"));
        TextStart(dl, in, 0, p.y + Sc(34), A->fontRegular, 12, kText,
                  A->Vis(Fit(A->settings.arabic ? "سكربتات Auto Assembler ما تشتغل بهذا الإصدار بعد" : "Auto Assembler scripts do not run in this version yet", A->fontRegular, 12, in.Width())));
        TextStart(dl, in, 0, p.y + Sc(54), A->fontRegular, 12, kMuted,
                  A->Vis(Fit(A->settings.arabic ? "استخدم بحث الذاكرة، أو ملف CT بيه عناوين" : "Use the memory scanner, or a CT file with addresses", A->fontRegular, 12, in.Width())));
        float bw = (in.Width() - Sc(8)) / 2;
        if (Button("##toscan", ImVec2(in.Start(0, bw), p.y + Sc(76)), ImVec2(bw, Sc(28)), A->Tr("بحث الذاكرة", "Memory scanner"))) A->GoTo(Screen::Scanner);
        if (Button("##toreport", ImVec2(in.Start(bw + Sc(8), bw), p.y + Sc(76)), ImVec2(bw, Sc(28)), A->Tr("فحص المشاكل", "Problem check"), 1)) A->RunReport();
        ImGui::SetCursorScreenPos(p);
        ImGui::Dummy(ImVec2(cw, h + Sc(10)));
    }
    for (size_t i = 0; A->tableLoaded && i < A->table.entries.size(); i++) {
        CtEntry& e = A->table.entries[i];
        ImVec2 p = ImGui::GetCursorScreenPos();
        float indent = Sc(10) * std::min(e.depth, 3);
        Lane row{p.x + (rtl ? 0 : indent), p.x + cw - (rtl ? indent : 0), rtl};
        ImGui::PushID((int)i);
        if (e.type == VarType::Group) {
            float gw = TextStart(dl, row, Sc(4), p.y + Sc(6), A->fontBold, 14, Accent(), A->Vis(Fit(e.description, A->fontBold, 14, row.Width() - Sc(30))));
            float lx0 = rtl ? row.l : row.l + gw + Sc(14), lx1 = rtl ? row.r - gw - Sc(14) : row.r;
            dl->AddLine(ImVec2(lx0, p.y + Sc(16)), ImVec2(lx1, p.y + Sc(16)), Hex(Accent(), 60), Sc(1));
            ImGui::Dummy(ImVec2(cw, Sc(32)));
            ImGui::PopID();
            continue;
        }
        float rh = Sc(60);
        bool usable = e.IsValue();
        ImVec2 cp(row.l, p.y), csz(row.Width(), rh);
        Card(dl, cp, csz, e.active ? Accent() : kBorder, e.active ? 110 : 255);
        Lane in{row.l + Sc(14), row.r - Sc(14), rtl};
        // toggle + hotkey chip at the end side
        float tgW = Sc(52), tgH = Sc(30);
        if (Toggle("##tg", ImVec2(in.End(0, tgW), p.y + (rh - tgH) / 2), e.active, usable)) A->ToggleEntry(i);
        float used = tgW + Sc(10);
        if (usable) {
            bool capturing = A->captureTarget == (int)i;
            std::string hk = capturing ? std::string(A->Tr("اضغط زر…", "Press a key…")) : e.hotkeyVk ? HotkeyName(e.hotkeyVk, e.hotkeyMods) : std::string(A->Tr("+ اختصار", "+ key"));
            ImVec2 ts = TextSize(A->fontBold, Sc(11), hk.c_str());
            float chW = ts.x + Sc(14), chH = Sc(24);
            ImVec2 cpos(in.End(used, chW), p.y + (rh - chH) / 2);
            if (Hit("##key", cpos, ImVec2(chW, chH))) A->OpenKeyPicker((int)i);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("اضغط لتغيير الاختصار", "Click to change the shortcut"));
            unsigned acc = Accent();
            if (capturing) {
                float pulse = 0.55f + 0.45f * sinf((float)PlatformTime() * 6.0f);
                dl->AddRectFilled(cpos, ImVec2(cpos.x + chW, cpos.y + chH), Hex(acc, (int)(70 + 120 * pulse)), Sc(7));
            } else {
                dl->AddRectFilled(cpos, ImVec2(cpos.x + chW, cpos.y + chH), Hex(0x1A1E38), Sc(7));
            }
            dl->AddRect(cpos, ImVec2(cpos.x + chW, cpos.y + chH), capturing ? Hex(acc) : Hex(0x2E3456), Sc(7), 0, Sc(1));
            Text(dl, A->fontBold, 11, ImVec2(cpos.x + Sc(7), cpos.y + (chH - ts.y) / 2), capturing ? kText : e.hotkeyVk ? kSoft : kMuted, hk.c_str());
            used += chW + Sc(10);
        }
        float maxw = in.Width() - used;
        int alpha = usable ? 255 : 130;
        TextStart(dl, in, 0, p.y + Sc(9), A->fontBold, 15, kText, A->Vis(Fit(e.description, A->fontBold, 15, maxw)), alpha);
        const EntryRuntime& r = A->rt[i];
        bool err = usable && A->proc.Attached() && !r.resolved;
        TextStart(dl, in, 0, p.y + Sc(33), A->fontRegular, 12, err ? kRed : kMuted, A->Vis(Fit(EntrySub(i), A->fontRegular, 12, maxw)), alpha);
        // tap on the text to edit the value
        if (usable && Hit("##edit", ImVec2(rtl ? in.r - maxw : in.l, p.y), ImVec2(maxw, rh))) {
            A->editIndex = (int)i;
            std::string v = !e.value.empty() ? e.value : r.current;
            snprintf(A->editBuf, sizeof(A->editBuf), "%s", v.c_str());
        }
        if (usable && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("اضغط لتعديل القيمة", "Click to edit the value"));
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y));
        ImGui::Dummy(ImVec2(cw, rh + Sc(8)));
        ImGui::PopID();
    }
    if (!A->trainer.path.empty()) DrawTrainerKeys(dl, cw, rtl);
    ImGui::EndChild();
}

void DrawCheatsScreen(float W, float H) {
    float y = Sc(kHeaderH);
    DrawStatusCard(W, y);
    DrawCtCard(W, y + Sc(76));
    DrawTrainerCard(W, y + Sc(152));
    float ly = y + Sc(222);
    DrawCheatList(W, ly, H - Sc(kNavH) - ly - Sc(8));
}

// ---- scanner ------------------------------------------------------------------
void StyledInput(const char* id, char* buf, size_t n, float x, float y, float w, ImGuiInputTextFlags fl = 0) {
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::SetNextItemWidth(w);
    ImGui::InputText(id, buf, n, fl);
}

bool StyledCombo(const char* id, int* cur, const std::vector<std::string>& visItems, float x, float y, float w) {
    std::vector<const char*> ptrs;
    for (auto& s : visItems) ptrs.push_back(s.c_str());
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::SetNextItemWidth(w);
    return ImGui::Combo(id, cur, ptrs.data(), (int)ptrs.size());
}

void DrawScannerScreen(float W, float H) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool ar = A->settings.arabic, rtl = A->Rtl();
    float y = Sc(kHeaderH);
    ImVec2 p(Sc(20), y), sz(W - Sc(40), Sc(196));
    Card(dl, p, sz);
    Lane in{p.x + Sc(16), p.x + sz.x - Sc(16), rtl};
    float half = (in.Width() - Sc(10)) / 2;
    bool attached = A->proc.Attached();
    bool busy = A->scanner.Busy();

    TextStart(dl, in, 0, y + Sc(12), A->fontBold, 13, kMuted, A->Tr("القيمة", "Value"));
    TextStart(dl, in, half + Sc(10), y + Sc(12), A->fontBold, 13, kMuted, A->Tr("النوع", "Type"));
    StyledInput("##sv", A->scanValue, sizeof(A->scanValue), in.Start(0, half), y + Sc(34), half, ImGuiInputTextFlags_CharsScientific);
    std::vector<std::string> types = {A->Tr("4 بايت (عدد صحيح)", "4 Bytes"), A->Tr("عشري Float", "Float"), A->Tr("8 بايت", "8 Bytes"),
                                      A->Tr("مزدوج Double", "Double"), A->Tr("بايت واحد", "Byte"), A->Tr("2 بايت", "2 Bytes")};
    ImGui::BeginDisabled(A->scanner.HasResults() || busy);
    StyledCombo("##st", &A->scanType, types, in.Start(half + Sc(10), half), y + Sc(34), half);
    ImGui::EndDisabled();

    const ScanType kTypes[6] = {ScanType::Int32, ScanType::Float, ScanType::Int64, ScanType::Double, ScanType::Byte, ScanType::Int16};
    float by = y + Sc(80), bh = Sc(38);
    if (Button("##first", ImVec2(in.Start(0, half), by), ImVec2(half, bh), A->Tr("بحث جديد", "New scan"), 0, attached && !busy && A->scanValue[0])) {
        A->scanner.FirstScan(&A->proc, kTypes[std::max(0, std::min(A->scanType, 5))], A->scanValue);
    }
    bool canNext = attached && !busy && A->scanner.HasResults() && (A->nextMode != 0 || A->scanValue[0]);
    if (Button("##next", ImVec2(in.Start(half + Sc(10), half), by), ImVec2(half, bh), A->Tr("بحث تالي", "Next scan"), 1, canNext)) {
        const NextMode modes[5] = {NextMode::Exact, NextMode::Increased, NextMode::Decreased, NextMode::Changed, NextMode::Unchanged};
        A->scanner.NextScan(modes[A->nextMode % 5], A->scanValue);
    }
    std::vector<std::string> modes = {A->Tr("نفس القيمة المكتوبة", "Exact value"), A->Tr("زادت", "Increased"), A->Tr("نقصت", "Decreased"),
                                      A->Tr("تغيّرت", "Changed"), A->Tr("ما تغيّرت", "Unchanged")};
    StyledCombo("##nm", &A->nextMode, modes, in.Start(0, half), y + Sc(132), half);
    if (Button("##reset", ImVec2(in.Start(half + Sc(10), half), y + Sc(130)), ImVec2(half, Sc(36)), A->Tr("إعادة من البداية", "Reset"), 1, !busy)) A->scanner.Reset();
    if (!attached) TextStart(dl, in, 0, y + Sc(172), A->fontRegular, 12, kRed, A->Tr("اختر اللعبة أولاً من شاشة التفعيلات", "Choose the game first on the Cheats screen"));
    else if (busy) {
        float pw = in.Width();
        float px = in.l, py = y + Sc(178);
        dl->AddRectFilled(ImVec2(px, py), ImVec2(px + pw, py + Sc(6)), Hex(kOff), Sc(3));
        float pr = std::max(0.02f, std::min(1.0f, A->scanner.Progress()));
        if (rtl) dl->AddRectFilled(ImVec2(px + pw * (1 - pr), py), ImVec2(px + pw, py + Sc(6)), Hex(Accent()), Sc(3));
        else dl->AddRectFilled(ImVec2(px, py), ImVec2(px + pw * pr, py + Sc(6)), Hex(Accent()), Sc(3));
    } else if (!A->scanner.Error().empty()) {
        TextStart(dl, in, 0, y + Sc(172), A->fontRegular, 12, kRed, A->Tr("قيمة غير صحيحة", "Invalid value"));
    }

    // results
    float ry = y + Sc(208);
    Lane head{Sc(20), W - Sc(20), rtl};
    size_t count = A->scanner.Count();
    char b[96];
    snprintf(b, sizeof(b), ar ? "النتائج: %zu" : "Results: %zu", count);
    TextStart(dl, head, 0, ry, A->fontBold, 15, kText, A->Vis(b));
    if (count > 200) {
        const char* t = A->Tr("يُعرض أول 200", "showing first 200");
        float tw = TextSize(A->fontRegular, Sc(12), t).x;
        Text(dl, A->fontRegular, 12, ImVec2(head.End(0, tw), ry + Sc(3)), kMuted, t);
    }
    ImGui::SetCursorScreenPos(ImVec2(Sc(20), ry + Sc(28)));
    ImGui::BeginChild("##res", ImVec2(W - Sc(40), H - Sc(kNavH) - ry - Sc(36)), 0, ImGuiWindowFlags_NoBackground);
    ImDrawList* cdl = ImGui::GetWindowDrawList();
    float cw = ImGui::GetContentRegionAvail().x;
    if (!busy && A->scanner.HasResults()) {
        std::vector<uint64_t> res = A->scanner.Results(200);
        VarType vt = Scanner::ToVarType(A->scanner.Type());
        for (size_t i = 0; i < res.size(); i++) {
            ImVec2 rp = ImGui::GetCursorScreenPos();
            float rh = Sc(42);
            cdl->AddRectFilled(rp, ImVec2(rp.x + cw, rp.y + rh), Hex(kCard), Sc(12));
            Lane rl{rp.x + Sc(12), rp.x + cw - Sc(12), rtl};
            char addr[32];
            snprintf(addr, sizeof(addr), "%llX", (unsigned long long)res[i]);
            std::string val;
            if (!A->proc.ReadValueText(res[i], vt, false, val)) val = "?";
            TextStart(cdl, rl, 0, rp.y + Sc(12), A->fontBold, 13.5f, kText, addr);
            float aw = TextSize(A->fontBold, Sc(13.5f), addr).x;
            TextStart(cdl, rl, aw + Sc(16), rp.y + Sc(12), A->fontRegular, 13.5f, Accent(), val.c_str());
            ImGui::PushID((int)i);
            float bs = Sc(30);
            ImVec2 bp(rl.End(0, bs), rp.y + (rh - bs) / 2);
            if (IconButton("##add", bp, bs, IconPlus)) A->AddScanResult(res[i]);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("أضف إلى التفعيلات", "Add to cheats"));
            ImGui::PopID();
            ImGui::SetCursorScreenPos(rp);
            ImGui::Dummy(ImVec2(cw, rh + Sc(6)));
        }
    } else if (!busy) {
        const char* m = A->Tr("اكتب القيمة اللي تشوفها باللعبة واضغط بحث جديد", "Type a value you see in the game, then New scan");
        ImVec2 s = TextSize(A->fontRegular, Sc(12.5f), m);
        ImVec2 o = ImGui::GetCursorScreenPos();
        Text(cdl, A->fontRegular, 12.5f, ImVec2(o.x + (cw - s.x) / 2, o.y + Sc(30)), kMuted, m);
        ImGui::Dummy(ImVec2(cw, Sc(60)));
    }
    ImGui::EndChild();
}

// ---- games ------------------------------------------------------------------------
std::string GameTitle(const std::string& exe) {
    std::string n = BaseName(exe);
    if (n.size() > 4 && LowerAsciiStr(n.substr(n.size() - 4)) == ".exe") n = n.substr(0, n.size() - 4);
    return n;
}

void GameIcon(ImDrawList* dl, ImVec2 p, float sz, const std::string& exe) {
    unsigned long long tex = PlatformExeIcon(exe);
    if (tex) {
        dl->AddImageRounded((ImTextureID)tex, p, ImVec2(p.x + sz, p.y + sz), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, Sc(8));
        return;
    }
    dl->AddRectFilled(p, ImVec2(p.x + sz, p.y + sz), Hex(kCard2), Sc(10));
    dl->AddRect(p, ImVec2(p.x + sz, p.y + sz), Hex(Accent(), 120), Sc(10), 0, Sc(1));
    float is = sz * 0.6f;
    IconPad(dl, ImVec2(p.x + (sz - is) / 2, p.y + (sz - is) / 2), is, Hex(Accent()));
}

void DrawGamesScreen(float W, float H) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool rtl = A->Rtl();
    float y = Sc(kHeaderH);
    ImVec2 p(Sc(20), y), sz(W - Sc(40), Sc(124));
    Card(dl, p, sz);
    Lane in{p.x + Sc(16), p.x + sz.x - Sc(16), rtl};
    TextStart(dl, in, 0, y + Sc(12), A->fontBold, 15, kText, A->Tr("شغّل لعبة", "Start a game"));
    TextStart(dl, in, 0, y + Sc(36), A->fontRegular, 12, kMuted,
              A->Vis(Fit(A->settings.arabic ? "اختار ملف اللعبة أو مجلدها، والبرنامج يشغّلها ويتصل بيها" : "Pick the game file or its folder; CT.ENGINE starts it and attaches",
                         A->fontRegular, 12, in.Width())));
    float half = (in.Width() - Sc(10)) / 2;
    if (Button("##gexe", ImVec2(in.Start(0, half), y + Sc(66)), ImVec2(half, Sc(42)), A->Tr("ملف اللعبة (exe)", "Game file (exe)"))) A->PickGameExe();
    if (Button("##gdir", ImVec2(in.Start(half + Sc(10), half), y + Sc(66)), ImVec2(half, Sc(42)), A->Tr("مجلد اللعبة", "Game folder"))) A->PickGameFolder();

    float ly = y + Sc(140);
    Lane head{Sc(20), W - Sc(20), rtl};
    TextStart(dl, head, 0, ly, A->fontBold, 16, kText, A->Tr("مكتبة الألعاب", "Library"));
    ImGui::SetCursorScreenPos(ImVec2(Sc(20), ly + Sc(30)));
    ImGui::BeginChild("##lib", ImVec2(W - Sc(40), H - Sc(kNavH) - ly - Sc(38)), 0, ImGuiWindowFlags_NoBackground);
    ImDrawList* cdl = ImGui::GetWindowDrawList();
    float cw = ImGui::GetContentRegionAvail().x;
    auto& lib = A->settings.library;
    if (lib.empty()) {
        const char* m = A->Tr("أي لعبة تشغّلها من هنا تنحفظ بالمكتبة", "Games you start here are kept in this list");
        float tw = TextSize(A->fontRegular, Sc(12.5f), m).x;
        ImVec2 o = ImGui::GetCursorScreenPos();
        Text(cdl, A->fontRegular, 12.5f, ImVec2(o.x + (cw - tw) / 2, o.y + Sc(30)), kMuted, m);
        ImGui::Dummy(ImVec2(cw, Sc(60)));
    }
    std::string running = A->proc.Attached() ? LowerAsciiStr(A->proc.Exe()) : std::string();
    int removeAt = -1, playAt = -1;
    for (size_t i = 0; i < lib.size(); i++) {
        const LibraryGame& g = lib[i];
        ImVec2 rp = ImGui::GetCursorScreenPos();
        float rh = Sc(68);
        bool isRunning = !running.empty() && LowerAsciiStr(BaseName(g.path)) == running;
        Card(cdl, rp, ImVec2(cw, rh), isRunning ? kGreen : kBorder, isRunning ? 140 : 255);
        Lane rl{rp.x + Sc(12), rp.x + cw - Sc(12), rtl};
        float ic = Sc(44);
        GameIcon(cdl, ImVec2(rl.Start(0, ic), rp.y + (rh - ic) / 2), ic, g.path);
        ImGui::PushID((int)i);
        float pb = Sc(76), xb = Sc(30);
        if (Button("##play", ImVec2(rl.End(0, pb), rp.y + (rh - Sc(38)) / 2), ImVec2(pb, Sc(38)), isRunning ? A->Tr("شغالة", "Running") : A->Tr("تشغيل", "Play"), isRunning ? 1 : 0, !isRunning))
            playAt = (int)i;
        if (IconButton("##rm", ImVec2(rl.End(pb + Sc(8), xb), rp.y + (rh - xb) / 2), xb, IconX)) removeAt = (int)i;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("حذف من المكتبة (الملفات ما تنحذف)", "Remove from the list (files stay)"));
        float tx = ic + Sc(12), maxw = rl.Width() - tx - pb - xb - Sc(20);
        TextStart(cdl, rl, tx, rp.y + Sc(12), A->fontBold, 15, kText, A->Vis(Fit(GameTitle(g.path), A->fontBold, 15, maxw)));
        std::string sub = g.ct.empty() ? std::string(A->settings.arabic ? "بدون ملف CT" : "No CT file") : "CT: " + BaseName(g.ct);
        TextStart(cdl, rl, tx, rp.y + Sc(38), A->fontRegular, 12, g.ct.empty() ? kMuted : Accent(), A->Vis(Fit(sub, A->fontRegular, 12, maxw)));
        ImGui::PopID();
        ImGui::SetCursorScreenPos(rp);
        ImGui::Dummy(ImVec2(cw, rh + Sc(8)));
    }
    ImGui::EndChild();
    if (playAt >= 0) {
        std::string err;
        if (!A->LaunchGame(lib[(size_t)playAt].path, err)) A->Toast(err);
    } else if (removeAt >= 0) {
        A->LibraryRemove((size_t)removeAt);
    }
}

void DrawFolderPick(float W, float H) {
    ImDrawList* fg = ImGui::GetWindowDrawList();
    bool rtl = A->Rtl();
    fg->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(4, 5, 10, 215), Sc(22));
    ImVec2 p(Sc(14), Sc(60)), sz(W - Sc(28), H - Sc(80));
    fg->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(kBg), Sc(18));
    fg->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(Accent(), 120), Sc(18), 0, Sc(1));
    Lane in{p.x + Sc(16), p.x + sz.x - Sc(16), rtl};
    TextStart(fg, in, 0, p.y + Sc(16), A->fontBold, 17, kText, A->Tr("اختار ملف التشغيل", "Pick the game exe"));
    if (IconButton("##fclose", ImVec2(in.End(0, Sc(36)), p.y + Sc(10)), Sc(36), IconX)) A->showFolderPick = false;
    TextStart(fg, in, 0, p.y + Sc(46), A->fontRegular, 12, kMuted, A->Vis(Fit(A->folderPicked, A->fontRegular, 12, in.Width())));
    TextStart(fg, in, 0, p.y + Sc(66), A->fontRegular, 12, kMuted, A->Tr("الأكبر حجماً بالعادة هو اللعبة", "The biggest one is usually the game"));
    ImGui::SetCursorScreenPos(ImVec2(in.l, p.y + Sc(94)));
    ImGui::BeginChild("##flist", ImVec2(in.Width() + Sc(6), sz.y - Sc(106)), 0, ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cw = ImGui::GetContentRegionAvail().x;
    std::string pick;
    for (size_t i = 0; i < A->folderExes.size(); i++) {
        const std::string& e = A->folderExes[i];
        ImVec2 rp = ImGui::GetCursorScreenPos();
        float rh = Sc(56);
        ImGui::PushID((int)i);
        bool click = Hit("##f", rp, ImVec2(cw, rh));
        bool hov = ImGui::IsItemHovered();
        dl->AddRectFilled(rp, ImVec2(rp.x + cw, rp.y + rh), Hex(hov ? kCard2 : kCard), Sc(12));
        if (i == 0) dl->AddRect(rp, ImVec2(rp.x + cw, rp.y + rh), Hex(kGreen, 160), Sc(12), 0, Sc(1));
        Lane rl{rp.x + Sc(12), rp.x + cw - Sc(12), rtl};
        float ic = Sc(36);
        GameIcon(dl, ImVec2(rl.Start(0, ic), rp.y + (rh - ic) / 2), ic, e);
        char size[32];
        snprintf(size, sizeof(size), "%.1f MB", (double)PlatformFileSize(e) / (1024.0 * 1024.0));
        float sw = TextSize(A->fontRegular, Sc(12), size).x;
        Text(dl, A->fontRegular, 12, ImVec2(rl.End(0, sw), rp.y + Sc(20)), kMuted, size);
        float tx = ic + Sc(10), maxw = rl.Width() - tx - sw - Sc(12);
        TextStart(dl, rl, tx, rp.y + Sc(9), A->fontBold, 14, kText, A->Vis(Fit(BaseName(e), A->fontBold, 14, maxw)));
        std::string rel = e.size() > A->folderPicked.size() ? e.substr(A->folderPicked.size()) : e;
        TextStart(dl, rl, tx, rp.y + Sc(32), A->fontRegular, 11.5f, kMuted, A->Vis(Fit(rel, A->fontRegular, 11.5f, maxw)));
        if (click) pick = e;
        ImGui::PopID();
        ImGui::SetCursorScreenPos(rp);
        ImGui::Dummy(ImVec2(cw, rh + Sc(6)));
    }
    ImGui::EndChild();
    if (!pick.empty()) {
        A->showFolderPick = false;
        std::string err;
        if (!A->LaunchGame(pick, err)) A->Toast(err);
    }
}

// ---- file browser --------------------------------------------------------------------
void DrawBrowser(float W, float H) {
    ImDrawList* fg = ImGui::GetWindowDrawList();
    bool rtl = A->Rtl(), ar = A->settings.arabic;
    fg->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(4, 5, 10, 215), Sc(22));
    ImVec2 p(Sc(14), Sc(70)), sz(W - Sc(28), H - Sc(84));
    fg->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(kBg), Sc(18));
    fg->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(Accent(), 120), Sc(18), 0, Sc(1));
    Lane in{p.x + Sc(14), p.x + sz.x - Sc(14), rtl};
    const char* title = "";
    switch (A->browseMode) {
        case BrowseMode::GameExe: title = A->Tr("اختار ملف اللعبة (exe)", "Choose the game exe"); break;
        case BrowseMode::GameFolder: title = A->Tr("اختار مجلد اللعبة", "Choose the game folder"); break;
        case BrowseMode::OpenCt: title = A->Tr("اختار ملف CT", "Choose a CT file"); break;
        case BrowseMode::SaveCt: title = A->Tr("حفظ ملف CT", "Save a CT file"); break;
        case BrowseMode::TrainerExe: title = A->Tr("اختار ملف التراينر (exe)", "Choose the trainer exe"); break;
    }
    TextStart(fg, in, 0, p.y + Sc(14), A->fontBold, 16, kText, title);
    if (IconButton("##bclose", ImVec2(in.End(0, Sc(34)), p.y + Sc(8)), Sc(34), IconX)) { A->browserOpen = false; return; }
    // path bar: drives + up + current folder
    float py = p.y + Sc(50), bs = Sc(38);
    bool root = A->browserDir.empty();
    if (IconButton("##bdrives", ImVec2(in.Start(0, bs), py), bs, IconDrive)) A->BrowserEnter("");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("الأقراص", "Drives"));
    if (!root && IconButton("##bup", ImVec2(in.Start(bs + Sc(8), bs), py), bs, IconUp)) A->BrowserUp();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("مجلد للأعلى", "Up one folder"));
    float pathX = bs * 2 + Sc(16), pathW = in.Width() - pathX;
    ImVec2 pp(in.Start(pathX, pathW), py);
    fg->AddRectFilled(pp, ImVec2(pp.x + pathW, pp.y + bs), Hex(0x0E1122), Sc(10));
    fg->AddRect(pp, ImVec2(pp.x + pathW, pp.y + bs), Hex(kBorder), Sc(10), 0, Sc(1));
    std::string shown = root ? std::string(ar ? "الأقراص" : "Drives") : A->browserDir;
    if (!root) {  // keep the end of a long path visible
        while (shown.size() > 4 && TextSize(A->fontRegular, Sc(12.5f), shown.c_str()).x > pathW - Sc(20)) shown = "\xE2\x80\xA6" + shown.substr(shown.find_first_of("\\/", 4) == std::string::npos ? shown.size() : shown.find_first_of("\\/", 4));
    }
    const char* sv = root ? A->Vis(shown) : shown.c_str();
    float sw = TextSize(A->fontRegular, Sc(12.5f), sv).x;
    Text(fg, A->fontRegular, 12.5f, ImVec2(root && rtl ? pp.x + pathW - Sc(10) - sw : pp.x + Sc(10), pp.y + Sc(11)), kText, sv);

    // footer for folder / save modes
    bool folderMode = A->browseMode == BrowseMode::GameFolder, saveMode = A->browseMode == BrowseMode::SaveCt;
    float footer = (folderMode || saveMode) ? Sc(64) : 0;
    float ly = py + bs + Sc(10);
    if (root) {
        TextStart(fg, in, 0, ly, A->fontRegular, 11.5f, kMuted,
                  A->Vis(Fit(ar ? "داخل Winlator الألعاب بالعادة بقرص D (التنزيلات) أو C" : "In Winlator games are usually on drive D (Downloads) or C",
                             A->fontRegular, 11.5f, in.Width())));
        ly += Sc(24);
    }
    ImGui::SetCursorScreenPos(ImVec2(in.l, ly));
    ImGui::BeginChild("##blist", ImVec2(in.Width() + Sc(6), p.y + sz.y - ly - footer - Sc(10)), 0, ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cw = ImGui::GetContentRegionAvail().x;
    int chosen = -1;
    for (size_t i = 0; i < A->browserItems.size(); i++) {
        const BrowserItem& it = A->browserItems[i];
        ImVec2 rp = ImGui::GetCursorScreenPos();
        float rh = Sc(48);
        ImGui::PushID((int)i);
        bool click = Hit("##b", rp, ImVec2(cw, rh));
        bool hov = ImGui::IsItemHovered();
        dl->AddRectFilled(rp, ImVec2(rp.x + cw, rp.y + rh), Hex(hov ? kCard2 : kCard), Sc(12));
        Lane rl{rp.x + Sc(12), rp.x + cw - Sc(12), rtl};
        float ic = Sc(26);
        ImVec2 ip(rl.Start(0, ic), rp.y + (rh - ic) / 2);
        bool isExe = !it.dir && LowerAsciiStr(it.name).size() > 4 && LowerAsciiStr(it.name).substr(it.name.size() - 4) == ".exe";
        if (root) IconDrive(dl, ip, ic, Hex(Accent()));
        else if (it.dir) IconFolder(dl, ip, ic, Hex(0xFFC857));
        else if (isExe) GameIcon(dl, ip, ic, it.path);
        else IconFile(dl, ip, ic, Hex(Accent()));
        std::string right = root ? it.label : std::string();
        if (!it.dir && it.size > 0) {
            char b[32];
            snprintf(b, sizeof(b), it.size > (1 << 20) ? "%.1f MB" : "%.0f KB", it.size > (1 << 20) ? (double)it.size / (1 << 20) : (double)it.size / 1024.0);
            right = b;
        }
        const char* rv = A->Vis(right);
        float rw = right.empty() ? 0 : TextSize(A->fontRegular, Sc(12), rv).x;
        if (rw > 0) Text(dl, A->fontRegular, 12, ImVec2(rl.End(0, rw), rp.y + Sc(16)), root ? Accent() : kMuted, rv);
        float tx = ic + Sc(12), maxw = rl.Width() - tx - rw - Sc(10);
        if (root) TextStart(dl, rl, tx, rp.y + Sc(14), A->fontBold, 15, kText, it.name.c_str());  // "D:" exactly as written
        else TextStart(dl, rl, tx, rp.y + Sc(15), A->fontBold, 14, kText, A->Vis(Fit(it.name, A->fontBold, 14, maxw)));
        if (click) chosen = (int)i;
        ImGui::PopID();
        ImGui::SetCursorScreenPos(rp);
        ImGui::Dummy(ImVec2(cw, rh + Sc(6)));
    }
    if (A->browserItems.empty()) {
        const char* m = root ? A->Tr("ما لكيت أقراص", "No drives found") : A->Tr("المجلد فارغ", "This folder is empty");
        float tw = TextSize(A->fontRegular, Sc(12.5f), m).x;
        ImVec2 o = ImGui::GetCursorScreenPos();
        Text(dl, A->fontRegular, 12.5f, ImVec2(o.x + (cw - tw) / 2, o.y + Sc(30)), kMuted, m);
        ImGui::Dummy(ImVec2(cw, Sc(60)));
    }
    ImGui::EndChild();
    if (chosen >= 0) { BrowserItem it = A->browserItems[(size_t)chosen]; A->BrowserChoose(it); }
    if (folderMode) {
        float fy = p.y + sz.y - footer + Sc(8);
        if (Button("##bhere", ImVec2(in.l, fy), ImVec2(in.Width(), Sc(44)), A->Tr("اختيار هذا المجلد", "Use this folder"), 0, !root)) A->BrowserChooseHere();
    } else if (saveMode) {
        float fy = p.y + sz.y - footer + Sc(10);
        float bw = Sc(100);
        ImGui::SetCursorScreenPos(ImVec2(rtl ? in.l + bw + Sc(8) : in.l, fy + Sc(2)));
        ImGui::SetNextItemWidth(in.Width() - bw - Sc(8));
        ImGui::InputText("##bname", A->browserName, sizeof(A->browserName));
        if (Button("##bsave", ImVec2(in.End(0, bw), fy), ImVec2(bw, Sc(42)), A->Tr("حفظ هنا", "Save here"), 0, !root && A->browserName[0])) A->BrowserChooseHere();
    }
}

// ---- new version window --------------------------------------------------------------
std::vector<std::string> WrapWords(const std::string& t, ImFont* f, float size, float maxw) {
    std::vector<std::string> lines;
    size_t st = 0;
    while (st <= t.size()) {  // each paragraph, then words
        size_t nl = t.find('\n', st);
        std::string para = t.substr(st, nl == std::string::npos ? std::string::npos : nl - st);
        std::string cur, word;
        for (size_t k = 0; k <= para.size(); k++) {
            if (k == para.size() || para[k] == ' ') {
                if (!word.empty()) {
                    std::string trial = cur.empty() ? word : cur + " " + word;
                    if (!cur.empty() && TextSize(f, Sc(size), A->Vis(trial)).x > maxw) { lines.push_back(cur); cur = word; }
                    else cur = trial;
                }
                word.clear();
            } else word += para[k];
        }
        if (!cur.empty()) lines.push_back(cur);
        if (nl == std::string::npos) break;
        st = nl + 1;
    }
    return lines;
}

void DrawUpdate(float W, float H) {
    ImDrawList* fg = ImGui::GetWindowDrawList();
    bool rtl = A->Rtl(), ar = A->settings.arabic;
    fg->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(4, 5, 10, 215), Sc(22));
    ImVec2 p(Sc(14), Sc(70)), sz(W - Sc(28), H - Sc(84));
    fg->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(kBg), Sc(18));
    fg->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(kGreen, 150), Sc(18), 0, Sc(1));
    Lane in{p.x + Sc(14), p.x + sz.x - Sc(14), rtl};
    TextStart(fg, in, 0, p.y + Sc(14), A->fontBold, 17, kGreen, A->Tr("يوجد إصدار جديد", "A new version is out"));
    if (IconButton("##uclose", ImVec2(in.End(0, Sc(34)), p.y + Sc(8)), Sc(34), IconX)) { A->showUpdate = false; return; }
    std::string lat = A->updater.Latest();
    if (!lat.empty() && (lat[0] == 'v' || lat[0] == 'V')) lat.erase(0, 1);
    std::string vers = std::string("v") + CT_VERSION + "  \xE2\x86\x92  v" + lat;  // LTR: old -> new
    float vw = TextSize(A->fontBold, Sc(15), vers.c_str()).x;
    Text(fg, A->fontBold, 15, ImVec2(rtl ? in.r - vw : in.l, p.y + Sc(44)), kText, vers.c_str());
    // notes
    float footer = Sc(110);
    ImGui::SetCursorScreenPos(ImVec2(in.l, p.y + Sc(76)));
    ImGui::BeginChild("##unotes", ImVec2(in.Width() + Sc(6), sz.y - Sc(76) - footer), 0, ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cw = ImGui::GetContentRegionAvail().x;
    std::string notes = A->updater.Notes();
    if (notes.empty()) notes = ar ? "ما اكو ملاحظات لهذا الإصدار" : "No notes for this version";
    std::vector<std::string> lines = WrapWords(notes, A->fontRegular, 12.5f, cw - Sc(8));
    ImVec2 o = ImGui::GetCursorScreenPos();
    for (size_t i = 0; i < lines.size() && i < 60; i++) TextStart(dl, Lane{o.x, o.x + cw, rtl}, 0, o.y + i * Sc(20), A->fontRegular, 12.5f, kSoft, A->Vis(lines[i]));
    ImGui::Dummy(ImVec2(cw, std::min<size_t>(lines.size(), 60) * Sc(20) + Sc(10)));
    ImGui::EndChild();
    // status + buttons
    float fy = p.y + sz.y - footer + Sc(6);
    Updater::State st = A->updater.GetState();
    std::string status = A->UpdateStatus();
    if (st == Updater::Downloading) {
        float pw = in.Width(), pr = std::max(0.02f, A->updater.Progress());
        fg->AddRectFilled(ImVec2(in.l, fy + Sc(24)), ImVec2(in.l + pw, fy + Sc(30)), Hex(kOff), Sc(3));
        if (rtl) fg->AddRectFilled(ImVec2(in.l + pw * (1 - pr), fy + Sc(24)), ImVec2(in.l + pw, fy + Sc(30)), Hex(kGreen), Sc(3));
        else fg->AddRectFilled(ImVec2(in.l, fy + Sc(24)), ImVec2(in.l + pw * pr, fy + Sc(30)), Hex(kGreen), Sc(3));
    }
    TextStart(fg, in, 0, fy, A->fontRegular, 12, st == Updater::DownloadFailed ? kRed : kMuted, A->Vis(Fit(status, A->fontRegular, 12, in.Width())));
    float half = (in.Width() - Sc(8)) / 2, by = fy + Sc(44);
    bool busy = st == Updater::Downloading || (st == Updater::Ready && A->updateRequested);
    if (Button("##unow", ImVec2(in.Start(0, half), by), ImVec2(half, Sc(42)), A->Tr("حدّث الحين", "Update now"), 0, !busy)) A->RequestUpdate();
    if (Button("##ulater", ImVec2(in.Start(half + Sc(8), half), by), ImVec2(half, Sc(42)), busy ? A->Tr("إخفاء", "Hide") : A->Tr("لاحقاً", "Later"), 1)) A->showUpdate = false;
}

// ---- problem analysis window --------------------------------------------------------
void DrawReport(float W, float H) {
    ImDrawList* fg = ImGui::GetWindowDrawList();
    bool rtl = A->Rtl();
    fg->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(4, 5, 10, 215), Sc(22));
    ImVec2 p(Sc(14), Sc(70)), sz(W - Sc(28), H - Sc(84));
    fg->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(kBg), Sc(18));
    fg->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(Accent(), 120), Sc(18), 0, Sc(1));
    Lane in{p.x + Sc(14), p.x + sz.x - Sc(14), rtl};
    TextStart(fg, in, 0, p.y + Sc(14), A->fontBold, 16, kText, A->Tr("نتيجة الفحص", "Analysis"));
    if (IconButton("##rclose", ImVec2(in.End(0, Sc(34)), p.y + Sc(8)), Sc(34), IconX)) { A->showReport = false; return; }
    ImGui::SetCursorScreenPos(ImVec2(in.l, p.y + Sc(54)));
    ImGui::BeginChild("##rlist", ImVec2(in.Width() + Sc(6), sz.y - Sc(64)), 0, ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cw = ImGui::GetContentRegionAvail().x;
    // each finding wrapped by words into lines that fit
    for (size_t i = 0; i < A->reportFindings.size(); i++) {
        std::vector<std::string> lines;
        std::string cur, word;
        const std::string& t = A->reportFindings[i];
        float maxw = cw - Sc(40);
        auto push = [&]() { if (!cur.empty()) lines.push_back(cur); cur.clear(); };
        for (size_t k = 0; k <= t.size(); k++) {
            if (k == t.size() || t[k] == ' ') {
                std::string trial = cur.empty() ? word : cur + " " + word;
                if (!cur.empty() && TextSize(A->fontRegular, Sc(13), A->Vis(trial)).x > maxw) { push(); cur = word; }
                else cur = trial;
                word.clear();
            } else word += t[k];
        }
        push();
        ImVec2 rp = ImGui::GetCursorScreenPos();
        float rh = Sc(18) + lines.size() * Sc(20);
        Card(dl, rp, ImVec2(cw, rh), i == 0 ? 0xFFB020 : kBorder, i == 0 ? 160 : 255);
        Lane rl{rp.x + Sc(12), rp.x + cw - Sc(12), rtl};
        dl->AddCircleFilled(ImVec2(rl.Start(0, Sc(8)) + Sc(4), rp.y + Sc(19)), Sc(4), i == 0 ? Hex(0xFFB020) : Hex(kMuted));
        for (size_t k = 0; k < lines.size(); k++) TextStart(dl, rl, Sc(16), rp.y + Sc(10) + k * Sc(20), A->fontRegular, 13, kText, A->Vis(lines[k]));
        ImGui::Dummy(ImVec2(cw, rh + Sc(8)));
    }
    ImVec2 o = ImGui::GetCursorScreenPos();
    if (!A->reportPath.empty()) {
        TextStart(dl, Lane{o.x, o.x + cw, rtl}, 0, o.y + Sc(6), A->fontBold, 13, kGreen, A->Tr("انحفظ ملف CT error هنا:", "CT error saved to:"));
        float yy = o.y + Sc(28);
        size_t st = 0;
        while (st <= A->reportPath.size()) {
            size_t nl = A->reportPath.find('\n', st);
            std::string line = A->reportPath.substr(st, nl == std::string::npos ? std::string::npos : nl - st);
            Text(dl, A->fontRegular, 12, ImVec2(rtl ? o.x + cw - TextSize(A->fontRegular, Sc(12), line.c_str()).x : o.x, yy), kText, line.c_str());
            yy += Sc(20);
            if (nl == std::string::npos) break;
            st = nl + 1;
        }
        TextStart(dl, Lane{o.x, o.x + cw, rtl}, 0, yy + Sc(6), A->fontRegular, 12, kMuted,
                  A->Vis(Fit(A->settings.arabic ? "داخل Winlator تلكاه بمجلد التنزيلات بالجهاز" : "In Winlator it is in the phone's Downloads folder", A->fontRegular, 12, cw)));
        ImGui::Dummy(ImVec2(cw, yy - o.y + Sc(30)));
    } else {
        TextStart(dl, Lane{o.x, o.x + cw, rtl}, 0, o.y + Sc(6), A->fontBold, 13, kRed, A->Tr("ما انحفظ الملف", "Could not save the file"));
        ImGui::Dummy(ImVec2(cw, Sc(30)));
    }
    ImGui::EndChild();
}

// ---- settings ----------------------------------------------------------------
bool SettingToggleRow(ImDrawList* dl, const Lane& in, float y, const char* id, const char* label, bool* v) {
    TextStart(dl, in, 0, y + Sc(11), A->fontBold, 14, kText, label);
    bool c = Toggle(id, ImVec2(in.End(0, Sc(46)), y + Sc(9)), *v, true, 46, 26);
    if (c) *v = !*v;
    return c;
}

void DrawSettingsScreen(float W, float H) {
    bool rtl = A->Rtl();
    float top = Sc(kHeaderH);
    ImGui::SetCursorScreenPos(ImVec2(Sc(20), top));
    ImGui::BeginChild("##set", ImVec2(W - Sc(40) + Sc(8), H - Sc(kNavH) - top - Sc(6)), 0, ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetCursorScreenPos();
    float cw = W - Sc(40);
    float y = o.y;
    Settings& s = A->settings;
    auto section = [&](float h) {
        Card(dl, ImVec2(o.x, y), ImVec2(cw, h));
        return Lane{o.x + Sc(16), o.x + cw - Sc(16), rtl};
    };

    // theme
    {
        Lane in = section(Sc(118));
        TextStart(dl, in, 0, y + Sc(12), A->fontBold, 13, kMuted, A->Tr("الثيم", "Theme"));
        const char* names[4][2] = {{"سماوي", "Cyan"}, {"وردي", "Pink"}, {"أخضر", "Green"}, {"بنفسجي", "Purple"}};
        float cell = in.Width() / 4;
        for (int i = 0; i < 4; i++) {
            float x = in.Start(i * cell, cell);
            ImVec2 c(x + cell / 2, y + Sc(62));
            char id[16];
            snprintf(id, sizeof(id), "##th%d", i);
            if (Hit(id, ImVec2(c.x - Sc(26), c.y - Sc(26)), ImVec2(Sc(52), Sc(72)))) { s.theme = i; A->settingsDirty = true; }
            if (s.theme == i) dl->AddCircleFilled(c, Sc(28), Hex(kAccents[i], 50));
            dl->AddCircleFilled(c, Sc(23), Hex(kBg));
            dl->AddCircle(c, Sc(23), Hex(kAccents[i]), 0, Sc(2));
            dl->AddCircleFilled(c, Sc(11), Hex(kAccents[i]));
            const char* t = A->Tr(names[i][0], names[i][1]);
            float tw = TextSize(A->fontBold, Sc(11.5f), t).x;
            Text(dl, A->fontBold, 11.5f, ImVec2(c.x - tw / 2, c.y + Sc(30)), kSoft, t);
        }
        y += Sc(118) + Sc(12);
    }
    // text size
    {
        Lane in = section(Sc(96));
        TextStart(dl, in, 0, y + Sc(12), A->fontBold, 13, kMuted, A->Tr("حجم الخط", "Text size"));
        const char* names[3][2] = {{"عادي", "Normal"}, {"كبير", "Large"}, {"أكبر", "Larger"}};
        float gap = Sc(8), bw = (in.Width() - 2 * gap) / 3;
        for (int i = 0; i < 3; i++) {
            char id[16];
            snprintf(id, sizeof(id), "##ts%d", i);
            if (Button(id, ImVec2(in.Start(i * (bw + gap), bw), y + Sc(42)), ImVec2(bw, Sc(40)), A->Tr(names[i][0], names[i][1]), s.textSize == i ? 0 : 1)) {
                s.textSize = i;
                A->settingsDirty = true;
            }
        }
        y += Sc(96) + Sc(12);
    }
    // bubble
    {
        float h = Sc(222);
        Lane in = section(h);
        TextStart(dl, in, 0, y + Sc(12), A->fontBold, 13, kMuted, A->Tr("الدائرة العائمة", "Floating bubble"));
        TextStart(dl, in, 0, y + Sc(40), A->fontBold, 14, kText, A->Tr("حجم الدائرة", "Bubble size"));
        ImGui::SetCursorScreenPos(ImVec2(in.l, y + Sc(64)));
        ImGui::SetNextItemWidth(in.Width());
        if (ImGui::SliderInt("##bs", &s.bubbleSize, 40, 96, "%d px")) A->settingsDirty = true;
        TextStart(dl, in, 0, y + Sc(110), A->fontBold, 14, kText, A->Tr("الشفافية", "Opacity"));
        ImGui::SetCursorScreenPos(ImVec2(in.l, y + Sc(134)));
        ImGui::SetNextItemWidth(in.Width());
        if (ImGui::SliderInt("##bo", &s.bubbleOpacity, 30, 100, "%d%%")) A->settingsDirty = true;
        TextStart(dl, in, 0, y + Sc(188), A->fontBold, 14, kText, A->Tr("فتح وإغلاق اللوحة", "Open / close panel"));
        bool capturing = A->captureTarget == -1;
        std::string kn = capturing ? std::string(A->Tr("اضغط زر…", "Press a key…")) : HotkeyName(s.toggleVk, s.toggleMods);
        float kw = TextSize(A->fontBold, Sc(12), kn.c_str()).x + Sc(18);
        ImVec2 kp(in.End(0, kw), y + Sc(182));
        if (Hit("##togglekey", kp, ImVec2(kw, Sc(30)))) A->OpenKeyPicker(-1);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("اضغط لتغيير الزر", "Click to change the key"));
        if (capturing) dl->AddRectFilled(kp, ImVec2(kp.x + kw, kp.y + Sc(30)), Hex(Accent(), 90), Sc(8));
        dl->AddRect(kp, ImVec2(kp.x + kw, kp.y + Sc(30)), Hex(Accent()), Sc(8), 0, Sc(1));
        Text(dl, A->fontBold, 12, ImVec2(kp.x + Sc(9), kp.y + Sc(7)), capturing ? kText : Accent(), kn.c_str());
        y += h + Sc(12);
    }
    // toggles
    {
        float rowH = Sc(46);
        float h = rowH * 8 + Sc(12);
        Lane in = section(h);
        float yy = y + Sc(6);
        if (SettingToggleRow(dl, in, yy, "##au", A->Tr("تحديث تلقائي", "Check updates automatically"), &s.autoUpdate)) A->settingsDirty = true;
        yy += rowH;
        if (SettingToggleRow(dl, in, yy, "##sw", A->Tr("تشغيل مع ويندوز", "Start with Windows"), &s.startWithWindows)) {
            ApplyStartWithWindows(s.startWithWindows);
            A->settingsDirty = true;
        }
        yy += rowH;
        if (SettingToggleRow(dl, in, yy, "##nt", A->Tr("إشعار عند كل تفعيل", "Notify on every toggle"), &s.notify)) A->settingsDirty = true;
        yy += rowH;
        if (SettingToggleRow(dl, in, yy, "##tp", A->Tr("اللوحة فوق كل النوافذ", "Panel always on top"), &s.panelTopmost)) A->settingsDirty = true;
        yy += rowH;
        if (SettingToggleRow(dl, in, yy, "##fm", A->Tr("اللوحة الصغيرة تستلم اللمس (Winlator)", "Mini panel takes touch (Winlator)"), &s.focusMini)) A->settingsDirty = true;
        yy += rowH;
        if (SettingToggleRow(dl, in, yy, "##fb", A->Tr("متصفح ملفات CT.ENGINE", "CT.ENGINE file browser"), &s.builtinBrowser)) A->settingsDirty = true;
        yy += rowH;
        if (SettingToggleRow(dl, in, yy, "##tray", A->Tr("أيقونة جنب الساعة (ويندوز)", "Icon next to the clock (Windows)"), &s.showTray)) A->settingsDirty = true;
        yy += rowH;
        TextStart(dl, in, 0, yy + Sc(11), A->fontBold, 14, kText, A->Tr("اللغة", "Language"));
        float segW = Sc(78);
        if (Button("##en", ImVec2(in.End(0, segW), yy + Sc(6)), ImVec2(segW, Sc(32)), "English", s.arabic ? 1 : 0)) { s.arabic = false; A->settingsDirty = true; }
        if (Button("##ar", ImVec2(in.End(segW + Sc(8), segW), yy + Sc(6)), ImVec2(segW, Sc(32)), A->Vis("العربية"), s.arabic ? 0 : 1)) { s.arabic = true; A->settingsDirty = true; }
        y += h + Sc(12);
    }
    // drawing engine
    {
        float h = Sc(124);
        Lane in = section(h);
        TextStart(dl, in, 0, y + Sc(12), A->fontBold, 13, kMuted, A->Tr("طريقة الرسم", "Drawing engine"));
        std::string now = std::string(s.arabic ? "يشتغل الآن: " : "Now using: ") + A->rendererName;
        const char* nv = A->Vis(now);
        float nw = TextSize(A->fontRegular, Sc(12), nv).x;
        Text(dl, A->fontRegular, 12, ImVec2(in.End(0, nw), y + Sc(13)), kMuted, nv);
        const char* labels[3] = {A->Tr("تلقائي", "Auto"), "DirectX 11", "OpenGL"};
        float seg = (in.Width() - Sc(16)) / 3;
        for (int i = 0; i < 3; i++) {
            char id[16];
            snprintf(id, sizeof(id), "##rd%d", i);
            if (Button(id, ImVec2(in.Start(i * (seg + Sc(8)), seg), y + Sc(40)), ImVec2(seg, Sc(34)), labels[i], s.renderer == i ? 0 : 1)) {
                s.renderer = i;
                A->settingsDirty = true;
                A->Toast(s.arabic ? "يتطبق بعد إعادة تشغيل البرنامج" : "Applies after restarting CT.ENGINE");
            }
        }
        TextStart(dl, in, 0, y + Sc(88), A->fontRegular, 11.5f, kMuted,
                  A->Vis(Fit(s.arabic ? "إذا النافذة ما تطلع داخل Winlator اختار OpenGL" : "If the window stays blank in Winlator, pick OpenGL",
                             A->fontRegular, 11.5f, in.Width())));
        y += h + Sc(12);
    }
    // trainer auto presses
    {
        float h = Sc(170);
        Lane in = section(h);
        TextStart(dl, in, 0, y + Sc(12), A->fontBold, 13, kMuted, A->Tr("التفعيل التلقائي للتراينر", "Trainer auto presses"));
        char b[96];
        snprintf(b, sizeof(b), s.arabic ? "الانتظار بعد تشغيل اللعبة: %d ثانية" : "Wait after the game starts: %d s", s.trainerDelay);
        TextStart(dl, in, 0, y + Sc(38), A->fontBold, 13.5f, kText, A->Vis(b));
        ImGui::SetCursorScreenPos(ImVec2(in.l, y + Sc(60)));
        ImGui::SetNextItemWidth(in.Width());
        if (ImGui::SliderInt("##tdelay", &s.trainerDelay, 10, 180, "%d s")) A->settingsDirty = true;
        snprintf(b, sizeof(b), s.arabic ? "بين كل تفعيل والثاني: %d ثواني" : "Between two presses: %d s", s.trainerGap);
        TextStart(dl, in, 0, y + Sc(102), A->fontBold, 13.5f, kText, A->Vis(b));
        ImGui::SetCursorScreenPos(ImVec2(in.l, y + Sc(124)));
        ImGui::SetNextItemWidth(in.Width());
        if (ImGui::SliderInt("##tgap", &s.trainerGap, 1, 15, "%d s")) A->settingsDirty = true;
        y += h + Sc(12);
    }
    // problem check
    {
        float h = Sc(96);
        Lane in = section(h);
        TextStart(dl, in, 0, y + Sc(13), A->fontBold, 15, kText, A->Tr("فحص المشاكل", "Problem check"));
        TextStart(dl, in, 0, y + Sc(38), A->fontRegular, 11.5f, kMuted,
                  A->Vis(Fit(s.arabic ? "يحلل السبب ويحفظ ملف CT error ترسله للمطور" : "Finds the cause and saves a CT error file to send", A->fontRegular, 11.5f, in.Width())));
        if (Button("##report", ImVec2(in.l, y + Sc(58)), ImVec2(in.Width(), Sc(30)), A->Tr("حلّل وسوّي ملف CT error", "Analyse and save CT error"))) A->RunReport();
        y += h + Sc(12);
    }
    // updates
    {
        bool canRollback = Updater::CanRollback();
        float h = Sc(canRollback ? 214 : 170);
        Lane in = section(h);
        TextStart(dl, in, 0, y + Sc(13), A->fontBold, 15, kText, A->Tr("التحديثات", "Updates"));
        Updater::State st = A->updater.GetState();
        unsigned col = st == Updater::NewVersion || st == Updater::Ready ? kGreen : (st == Updater::Failed || st == Updater::DownloadFailed) ? kRed : kMuted;
        TextStart(dl, in, 0, y + Sc(38), A->fontRegular, 12, col, A->Vis(Fit(A->UpdateStatus(), A->fontRegular, 12, in.Width())));
        if (st == Updater::Downloading) {
            float px = in.l, py = y + Sc(60), pw = in.Width(), pr = std::max(0.02f, A->updater.Progress());
            dl->AddRectFilled(ImVec2(px, py), ImVec2(px + pw, py + Sc(6)), Hex(kOff), Sc(3));
            if (A->Rtl()) dl->AddRectFilled(ImVec2(px + pw * (1 - pr), py), ImVec2(px + pw, py + Sc(6)), Hex(Accent()), Sc(3));
            else dl->AddRectFilled(ImVec2(px, py), ImVec2(px + pw * pr, py + Sc(6)), Hex(Accent()), Sc(3));
        }
        bool newer = st == Updater::NewVersion || st == Updater::Ready || st == Updater::DownloadFailed;
        bool busy = st == Updater::Checking || st == Updater::Downloading;
        if (Button("##upd", ImVec2(in.l, y + Sc(74)), ImVec2(in.Width(), Sc(38)), newer ? A->Tr("حدّث الحين", "Update now") : A->Tr("تحقق من التحديث", "Check for update"), 0,
                   !busy && !(st == Updater::Ready && A->updateRequested))) {
            if (newer) A->RequestUpdate();
            else A->updater.Check();
        }
        if (SettingToggleRow(dl, in, y + Sc(118), "##ai", A->Tr("ثبّت التحديث بدون ما يسألني", "Install updates without asking"), &s.autoInstall)) A->settingsDirty = true;
        if (canRollback &&
            Button("##rollback", ImVec2(in.l, y + Sc(166)), ImVec2(in.Width(), Sc(36)),
                   A->UpdateMustWait() ? A->Tr("رجوع للإصدار السابق (سد اللعبة أولاً)", "Previous version (close the game first)") : A->Tr("رجوع للإصدار السابق", "Back to the previous version"), 1,
                   !A->UpdateMustWait()))
            A->wantRollback = true;
        y += h + Sc(12);
    }
    // about
    {
        float h = Sc(134);
        Lane in = section(h);
        float lg = Sc(56);
        float lx = in.Start(0, lg);
        if (A->logoTex) {
            float w = lg, hh = lg;
            if (A->logoAspect > 1) hh = lg / A->logoAspect;
            else w = lg * A->logoAspect;
            dl->AddImage((ImTextureID)A->logoTex, ImVec2(lx + (lg - w) / 2, y + Sc(14) + (lg - hh) / 2), ImVec2(lx + (lg + w) / 2, y + Sc(14) + (lg + hh) / 2));
        }
        float tx = lg + Sc(12);
        TextStart(dl, in, tx, y + Sc(16), A->fontBold, 16, Accent(), "CT.ENGINE");
        std::string dev = std::string(s.arabic ? "المطور: " : "Developer: ") + CT_DEVELOPER;
        TextStart(dl, in, tx, y + Sc(42), A->fontRegular, 13, kText, A->Vis(dev));
        if (Button("##url", ImVec2(in.l, y + Sc(82)), ImVec2(in.Width(), Sc(38)), A->Tr("رابط المشروع على GitHub", "Project page on GitHub"), 1))
            PlatformOpenUrl(CT_PROJECT_URL);
        y += h + Sc(12);
    }
    if (Button("##exit", ImVec2(o.x, y), ImVec2(cw, Sc(42)), A->Tr("خروج من البرنامج", "Exit CT.ENGINE"), 2)) A->wantExit = true;
    y += Sc(42) + Sc(10);
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(cw, y - o.y));
    ImGui::EndChild();
}

// ---- overlays ----------------------------------------------------------------
void DrawProcessPicker(float W, float H) {
    ImDrawList* fg = ImGui::GetWindowDrawList();
    bool rtl = A->Rtl();
    fg->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(4, 5, 10, 215), Sc(22));
    ImVec2 p(Sc(14), Sc(60)), sz(W - Sc(28), H - Sc(80));
    fg->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(kBg), Sc(18));
    fg->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(Accent(), 120), Sc(18), 0, Sc(1));
    Lane in{p.x + Sc(16), p.x + sz.x - Sc(16), rtl};
    TextStart(fg, in, 0, p.y + Sc(16), A->fontBold, 17, kText, A->Tr("اختر اللعبة", "Choose the game"));
    if (IconButton("##pclose", ImVec2(in.End(0, Sc(36)), p.y + Sc(10)), Sc(36), IconX)) A->showProcessPicker = false;
    TextStart(fg, in, 0, p.y + Sc(46), A->fontRegular, 12, kMuted, A->Tr("شغّل اللعبة من هنا، أو اختارها من البرامج الشغالة", "Start the game from here, or pick it from running programs"));
    {
        float half = (in.Width() - Sc(10)) / 2;
        if (Button("##pexe", ImVec2(in.Start(0, half), p.y + Sc(70)), ImVec2(half, Sc(40)), A->Tr("ملف اللعبة (exe)", "Game file (exe)"))) A->PickGameExe();
        if (Button("##pdir", ImVec2(in.Start(half + Sc(10), half), p.y + Sc(70)), ImVec2(half, Sc(40)), A->Tr("مجلد اللعبة", "Game folder"))) A->PickGameFolder();
    }
    TextStart(fg, in, 0, p.y + Sc(124), A->fontBold, 13, kMuted, A->Tr("البرامج الشغالة", "Running programs"));
    float sy = p.y + Sc(148);
    StyledInput("##pf", A->procFilter, sizeof(A->procFilter), in.l, sy, in.Width() - Sc(46));
    if (A->procFilter[0] == 0) {
        const char* ph = A->Tr("بحث بالاسم...", "Search by name...");
        float pw = TextSize(A->fontRegular, Sc(13), ph).x;
        Text(fg, A->fontRegular, 13, ImVec2(rtl ? in.l + in.Width() - Sc(46) - pw - Sc(10) : in.l + Sc(10), sy + Sc(8)), kMuted, ph, 160);
    }
    if (IconButton("##prefresh", ImVec2(in.r - Sc(38), sy - Sc(2)), Sc(38), IconSearch)) {
        A->procList = ListProcesses();
        SortProcesses(A->procList);
    }
    ImGui::SetCursorScreenPos(ImVec2(in.l, sy + Sc(48)));
    ImGui::BeginChild("##plist", ImVec2(in.Width() + Sc(6), p.y + sz.y - sy - Sc(60)), 0, ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cw = ImGui::GetContentRegionAvail().x;
    std::string filt = LowerAsciiStr(A->procFilter);
    std::string hint = LowerAsciiStr(A->table.processHint), last = LowerAsciiStr(A->settings.lastProcess);
    static const char* kSkip[] = {"wine", "wineserver", "services.exe", "explorer.exe", "winedevice.exe", "plugplay.exe", "svchost.exe",
                                  "rpcss.exe", "conhost.exe", "tabtip.exe", "start.exe", "winhandler.exe", "ct.engine.exe", "system", "csrss.exe", "lsass.exe", "smss.exe", "wininit.exe", "winlogon.exe", "dwm.exe"};
    int shown = 0;
    for (size_t i = 0; i < A->procList.size(); i++) {
        const ProcessInfo& pi = A->procList[i];
        std::string low = LowerAsciiStr(pi.exe);
        if (!filt.empty() && low.find(filt) == std::string::npos) continue;
        bool skip = false;
        for (const char* s : kSkip) skip |= low == s;
        if (skip && filt.empty()) continue;
        bool good = (!hint.empty() && low == hint) || (!last.empty() && low == last);
        ImVec2 rp = ImGui::GetCursorScreenPos();
        float rh = Sc(44);
        ImGui::PushID((int)i);
        bool click = Hit("##p", rp, ImVec2(cw, rh));
        bool hov = ImGui::IsItemHovered();
        dl->AddRectFilled(rp, ImVec2(rp.x + cw, rp.y + rh), Hex(hov ? kCard2 : kCard), Sc(12));
        if (good) dl->AddRect(rp, ImVec2(rp.x + cw, rp.y + rh), Hex(kGreen, 160), Sc(12), 0, Sc(1));
        Lane rl{rp.x + Sc(12), rp.x + cw - Sc(12), rtl};
        char pid[32];
        snprintf(pid, sizeof(pid), "PID %lu", pi.pid);
        float pw = TextSize(A->fontRegular, Sc(12), pid).x;
        TextStart(dl, rl, 0, rp.y + Sc(12), A->fontBold, 14, kText, A->Vis(Fit(pi.exe, A->fontBold, 14, rl.Width() - pw - Sc(12))));
        Text(dl, A->fontRegular, 12, ImVec2(rl.End(0, pw), rp.y + Sc(14)), kMuted, pid);
        if (click) {
            std::string err;
            if (A->AttachPid(pi.pid, err)) A->showProcessPicker = false;
            else A->Toast(std::string(A->settings.arabic ? "تعذر الاتصال: " : "Cannot attach: ") + err);
        }
        ImGui::PopID();
        ImGui::SetCursorScreenPos(rp);
        ImGui::Dummy(ImVec2(cw, rh + Sc(6)));
        shown++;
    }
    if (shown == 0) {
        const char* m = A->Tr("ما لكيت برامج. شغّل اللعبة واضغط تحديث", "No programs found. Start the game and refresh");
        float tw = TextSize(A->fontRegular, Sc(12.5f), m).x;
        ImVec2 o = ImGui::GetCursorScreenPos();
        Text(dl, A->fontRegular, 12.5f, ImVec2(o.x + (cw - tw) / 2, o.y + Sc(30)), kMuted, m);
        ImGui::Dummy(ImVec2(cw, Sc(60)));
    }
    ImGui::EndChild();
}

void DrawEditPopup(float W, float H) {
    if (A->editIndex < 0 || A->editIndex >= (int)A->table.entries.size()) { A->editIndex = -1; return; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool rtl = A->Rtl();
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(4, 5, 10, 200), Sc(22));
    ImVec2 sz(W - Sc(48), Sc(190)), p(Sc(24), (H - Sc(190)) / 2);
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(kBg), Sc(18));
    dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(Accent(), 140), Sc(18), 0, Sc(1));
    Lane in{p.x + Sc(16), p.x + sz.x - Sc(16), rtl};
    CtEntry& e = A->table.entries[(size_t)A->editIndex];
    TextStart(dl, in, 0, p.y + Sc(16), A->fontBold, 16, kText, A->Vis(Fit(e.description, A->fontBold, 16, in.Width())));
    std::string sub = A->editArm ? std::string(A->settings.arabic ? "القيمة اللي تتثبت لمن تشتغل اللعبة: " : "Value to lock when the game runs: ") + TypeLabel(e.type)
                                 : std::string(A->settings.arabic ? "القيمة الجديدة: " : "New value: ") + TypeLabel(e.type);
    TextStart(dl, in, 0, p.y + Sc(44), A->fontRegular, 12.5f, kMuted, A->Vis(sub));
    static int focusFrames = 0;
    if (!ImGui::IsAnyItemActive() && focusFrames < 2) { ImGui::SetKeyboardFocusHere(0); focusFrames++; }
    bool enter = false;
    ImGui::SetCursorScreenPos(ImVec2(in.l, p.y + Sc(72)));
    ImGui::SetNextItemWidth(in.Width());
    enter = ImGui::InputText("##ev", A->editBuf, sizeof(A->editBuf), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    float bw = (in.Width() - Sc(10)) / 2;
    bool save = Button("##esave", ImVec2(in.Start(0, bw), p.y + Sc(124)), ImVec2(bw, Sc(40)), A->Tr("حفظ وتطبيق", "Save & apply"));
    bool cancel = Button("##ecancel", ImVec2(in.Start(bw + Sc(10), bw), p.y + Sc(124)), ImVec2(bw, Sc(40)), A->Tr("إلغاء", "Cancel"), 1);
    if (enter || save) {
        if (A->SetEntryValue((size_t)A->editIndex, A->editBuf)) { A->editIndex = -1; focusFrames = 0; A->Toast(A->settings.arabic ? "تم حفظ القيمة" : "Value saved"); }
        else A->Toast(A->settings.arabic ? "قيمة غير صحيحة" : "Invalid value");
    }
    if (cancel || ImGui::IsKeyPressed(ImGuiKey_Escape)) { A->editIndex = -1; A->editArm = false; focusFrames = 0; }
}

void DrawKeyPicker(float W, float H) {
    ImDrawList* fg = ImGui::GetWindowDrawList();
    bool rtl = A->Rtl(), ar = A->settings.arabic;
    fg->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(4, 5, 10, 215), Sc(22));
    ImVec2 p(Sc(10), Sc(70)), sz(W - Sc(20), H - Sc(80));
    fg->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(kBg), Sc(18));
    fg->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(Accent(), 120), Sc(18), 0, Sc(1));
    Lane in{p.x + Sc(12), p.x + sz.x - Sc(12), rtl};
    bool screenPick = A->captureTarget <= -1000;
    TextStart(fg, in, 0, p.y + Sc(12), A->fontBold, 16, kText, screenPick ? A->Tr("اختار زر الشاشة", "Choose the screen key") : A->Tr("اختار المفتاح", "Choose the key"));
    if (IconButton("##kpclose", ImVec2(in.End(0, Sc(34)), p.y + Sc(8)), Sc(34), IconX)) { A->keyPickerOpen = false; A->captureTarget = -2; return; }
    TextStart(fg, in, 0, p.y + Sc(38), A->fontRegular, 11.5f, kMuted,
              screenPick ? A->Tr("أو اضغط زر شاشة Winlator نفسه هسه", "Or tap the Winlator screen button itself now") : A->Tr("أو اضغط الزر من الكيبورد إذا عندك", "Or press it on a keyboard if you have one"));
    // Ctrl / Alt / Shift (held together with the key)
    const char* mn[3] = {"Ctrl", "Alt", "Shift"};
    const int mv[3] = {2, 1, 4};
    float mw = (in.Width() - Sc(16)) / 3;
    for (int i = 0; i < 3 && !screenPick; i++) {  // a screen key is a single button: no Ctrl/Alt/Shift
        char id[16];
        snprintf(id, sizeof(id), "##kpm%d", i);
        bool on = (A->keyPickerMods & mv[i]) != 0;
        if (Button(id, ImVec2(in.Start(i * (mw + Sc(8)), mw), p.y + Sc(60)), ImVec2(mw, Sc(34)), mn[i], on ? 0 : 1)) A->keyPickerMods ^= mv[i];
    }
    if (screenPick) A->keyPickerMods = 0;
    float footer = Sc(54), top = screenPick ? Sc(62) : Sc(104);
    ImGui::SetCursorScreenPos(ImVec2(in.l, p.y + top));
    ImGui::BeginChild("##kplist", ImVec2(in.Width() + Sc(6), sz.y - top - footer), 0, ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cw = ImGui::GetContentRegionAvail().x;
    struct K { const char* label; int vk; };
    struct Sec { const char* ar; const char* en; std::vector<K> keys; };
    static const std::vector<Sec> secs = {
        {"النمباد (أرقام جنب الكيبورد)", "Numpad", {{"Num 1", 0x61}, {"Num 2", 0x62}, {"Num 3", 0x63}, {"Num 4", 0x64}, {"Num 5", 0x65}, {"Num 6", 0x66}, {"Num 7", 0x67}, {"Num 8", 0x68}, {"Num 9", 0x69}, {"Num 0", 0x60}, {"Num .", 0x6E}, {"Num +", 0x6B}, {"Num -", 0x6D}, {"Num *", 0x6A}, {"Num /", 0x6F}}},
        {"F1 - F12", "F1 - F12", {{"F1", 0x70}, {"F2", 0x71}, {"F3", 0x72}, {"F4", 0x73}, {"F5", 0x74}, {"F6", 0x75}, {"F7", 0x76}, {"F8", 0x77}, {"F9", 0x78}, {"F10", 0x79}, {"F11", 0x7A}, {"F12", 0x7B}}},
        {"مفاتيح التنقل والأسهم", "Navigation and arrows", {{"Insert", 0x2D}, {"Home", 0x24}, {"PgUp", 0x21}, {"Del", 0x2E}, {"End", 0x23}, {"PgDn", 0x22}, {"Up", 0x26}, {"Down", 0x28}, {"Left", 0x25}, {"Right", 0x27}, {"Pause", 0x13}, {"Space", 0x20}, {"Tab", 0x09}, {"Enter", 0x0D}}},
        {"الأرقام", "Numbers", {{"1", '1'}, {"2", '2'}, {"3", '3'}, {"4", '4'}, {"5", '5'}, {"6", '6'}, {"7", '7'}, {"8", '8'}, {"9", '9'}, {"0", '0'}}},
        {"الحروف", "Letters", {{"A", 'A'}, {"B", 'B'}, {"C", 'C'}, {"D", 'D'}, {"E", 'E'}, {"F", 'F'}, {"G", 'G'}, {"H", 'H'}, {"I", 'I'}, {"J", 'J'}, {"K", 'K'}, {"L", 'L'}, {"M", 'M'},
                                  {"N", 'N'}, {"O", 'O'}, {"P", 'P'}, {"Q", 'Q'}, {"R", 'R'}, {"S", 'S'}, {"T", 'T'}, {"U", 'U'}, {"V", 'V'}, {"W", 'W'}, {"X", 'X'}, {"Y", 'Y'}, {"Z", 'Z'}}},
    };
    const int cols = 5;
    float gap = Sc(6), bw = (cw - gap * (cols - 1)) / cols, bh = Sc(40);
    int picked = 0;
    static const size_t keyOrder[] = {0, 1, 2, 3, 4}, screenOrder[] = {3, 1, 0, 2, 4};  // Winlator buttons: numbers first
    for (size_t oi = 0; oi < secs.size(); oi++) {
        size_t si = screenPick ? screenOrder[oi] : keyOrder[oi];
        ImVec2 hp = ImGui::GetCursorScreenPos();
        TextStart(dl, Lane{hp.x, hp.x + cw, rtl}, 0, hp.y + Sc(4), A->fontBold, 12.5f, Accent(), A->Tr(secs[si].ar, secs[si].en));
        ImGui::Dummy(ImVec2(cw, Sc(26)));
        ImVec2 gp = ImGui::GetCursorScreenPos();
        Lane gl{gp.x, gp.x + cw, rtl};
        const auto& keys = secs[si].keys;
        for (size_t k = 0; k < keys.size(); k++) {
            int c = (int)(k % cols), r = (int)(k / cols);
            ImVec2 bp(gl.Start(c * (bw + gap), bw), gp.y + r * (bh + gap));
            char id[24];
            snprintf(id, sizeof(id), "##kp%zu_%zu", si, k);
            if (Button(id, bp, ImVec2(bw, bh), keys[k].label, 1)) picked = keys[k].vk;
        }
        int rows = (int)((keys.size() + cols - 1) / cols);
        ImGui::SetCursorScreenPos(gp);
        ImGui::Dummy(ImVec2(cw, rows * (bh + gap) + Sc(8)));
    }
    ImGui::EndChild();
    if (picked) { A->OnKeyCaptured(picked, A->keyPickerMods); return; }
    // footer: remove / cancel
    float fy = p.y + sz.y - footer + Sc(8), half = (in.Width() - Sc(8)) / 2;
    bool canClear = A->captureTarget != -1;
    if (Button("##kpclear", ImVec2(in.Start(0, half), fy), ImVec2(half, Sc(40)), screenPick ? A->Tr("بدون زر شاشة", "No screen key") : A->Tr("بدون اختصار", "No key"), 2, canClear)) A->OnKeyCaptured(0x08, 0);
    if (Button("##kpcancel", ImVec2(in.Start(half + Sc(8), half), fy), ImVec2(half, Sc(40)), A->Tr("إلغاء", "Cancel"), 1)) { A->keyPickerOpen = false; A->captureTarget = -2; }
    (void)ar;
}

void DrawTrainerName(float W, float H) {
    if (A->editTrainerKey < 0 || A->editTrainerKey >= (int)A->trainer.keys.size()) { A->editTrainerKey = -1; return; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool rtl = A->Rtl();
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(4, 5, 10, 200), Sc(22));
    ImVec2 sz(W - Sc(48), Sc(236)), p(Sc(24), (H - Sc(236)) / 2);
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(kBg), Sc(18));
    dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(0xFFC857, 160), Sc(18), 0, Sc(1));
    Lane in{p.x + Sc(16), p.x + sz.x - Sc(16), rtl};
    TextStart(dl, in, 0, p.y + Sc(16), A->fontBold, 16, kText, A->Tr("اسم زر التراينر", "Trainer key name"));
    TextStart(dl, in, 0, p.y + Sc(42), A->fontRegular, 12, kMuted, A->Tr("مثلاً: صحة لا نهائية", "e.g. Infinite health"));
    ImGui::SetCursorScreenPos(ImVec2(in.l, p.y + Sc(68)));
    ImGui::SetNextItemWidth(in.Width());
    bool enter = ImGui::InputText("##tn", A->editBuf, sizeof(A->editBuf), ImGuiInputTextFlags_EnterReturnsTrue);
    float bw = (in.Width() - Sc(16)) / 3;
    size_t i = (size_t)A->editTrainerKey;
    {
        int t = A->TriggerOf(i);
        bool ar = A->settings.arabic;
        std::string lbl = std::string(ar ? "زر الشاشة " : "Screen key ") + (t ? HotkeyName(t, 0) : std::string(ar ? "بدون" : "none"));
        if (Button("##tnscreen", ImVec2(in.l, p.y + Sc(118)), ImVec2(in.Width(), Sc(38)), A->Vis(lbl), 1)) {
            A->trainer.keys[i].name = A->editBuf;
            A->editTrainerKey = -1;
            A->OpenKeyPicker(-1000 - (int)i);
            return;
        }
    }
    p.y += Sc(52);
    if (Button("##tnsave", ImVec2(in.Start(0, bw), p.y + Sc(120)), ImVec2(bw, Sc(40)), A->Tr("حفظ", "Save")) || enter) {
        A->trainer.keys[i].name = A->editBuf;
        A->SaveTrainer();
        A->editTrainerKey = -1;
    } else if (Button("##tndel", ImVec2(in.Start(bw + Sc(8), bw), p.y + Sc(120)), ImVec2(bw, Sc(40)), A->Tr("حذف الزر", "Delete"), 2)) {
        A->RemoveTrainerKey(i);
        A->editTrainerKey = -1;
    } else if (Button("##tncancel", ImVec2(in.Start(2 * bw + Sc(16), bw), p.y + Sc(120)), ImVec2(bw, Sc(40)), A->Tr("إلغاء", "Cancel"), 1)) {
        A->editTrainerKey = -1;
    }
}

void DrawToast(float W, float H) {
    bool capture = A->captureTarget != -2 && !A->keyPickerOpen;
    if (!capture && (A->toast.empty() || PlatformTime() > A->toastUntil)) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const char* t = capture ? A->Tr("اضغط الزر اللي تريده  ·  Esc إلغاء  ·  Backspace حذف", "Press the key you want  ·  Esc cancel  ·  Backspace remove")
                            : A->Vis(A->toast);
    float fs = 13;
    ImVec2 ts = TextSize(A->fontBold, Sc(fs), t);
    float room = W - Sc(40) - Sc(48);
    if (ts.x > room) {  // too long for the screen: smaller text, all of it readable
        fs = std::max(8.0f, fs * room / ts.x);
        ts = TextSize(A->fontBold, Sc(fs), t);
    }
    float w = std::min(W - Sc(40), ts.x + Sc(48)), h = Sc(40);
    ImVec2 p((W - w) / 2, H - Sc(kNavH) - h - Sc(12));
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), Hex(kBg, 240), Sc(14));
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), Hex(kGreen, 120), Sc(14), 0, Sc(1));
    bool rtl = A->Rtl();
    float dotX = rtl ? p.x + w - Sc(18) : p.x + Sc(18);
    dl->AddCircleFilled(ImVec2(dotX, p.y + h / 2), Sc(4), Hex(kGreen));
    float tx = rtl ? p.x + w - Sc(32) - ts.x : p.x + Sc(32);
    dl->PushClipRect(ImVec2(p.x + Sc(8), p.y), ImVec2(p.x + w - Sc(8), p.y + h), true);
    dl->AddText(A->fontBold, Sc(fs) * A->TextScale(), ImVec2(tx, p.y + (h - ts.y) / 2), Hex(kText), t);
    dl->PopClipRect();
}

}  // namespace

void UiApplyStyle(App& a) {
    A = &a;
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowPadding = ImVec2(0, 0);
    st.WindowBorderSize = 0;
    st.ChildBorderSize = 0;
    st.FrameRounding = 10 * a.scale;
    st.FramePadding = ImVec2(10 * a.scale, 9 * a.scale);
    st.GrabRounding = 8 * a.scale;
    st.GrabMinSize = 18 * a.scale;
    st.PopupRounding = 12 * a.scale;
    st.ScrollbarSize = 16 * a.scale;  // a bar you can drag with a finger, like on Windows
    st.ScrollbarRounding = 8 * a.scale;
    st.ItemSpacing = ImVec2(8 * a.scale, 0);
    st.FrameBorderSize = 1;
    unsigned acc = kAccents[a.settings.theme & 3];
    ImVec4* c = st.Colors;
    auto v = [](unsigned rgb, float al = 1.0f) { return ImVec4(((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, al); };
    c[ImGuiCol_WindowBg] = v(kBg);
    c[ImGuiCol_ChildBg] = v(kBg, 0);
    c[ImGuiCol_PopupBg] = v(kCard2);
    c[ImGuiCol_Border] = v(kBorder);
    c[ImGuiCol_FrameBg] = v(0x0E1122);
    c[ImGuiCol_FrameBgHovered] = v(kCard2);
    c[ImGuiCol_FrameBgActive] = v(kCard2);
    c[ImGuiCol_Text] = v(kText);
    c[ImGuiCol_TextDisabled] = v(kMuted);
    c[ImGuiCol_SliderGrab] = v(acc);
    c[ImGuiCol_SliderGrabActive] = v(acc);
    c[ImGuiCol_Button] = v(kCard2);
    c[ImGuiCol_ButtonHovered] = v(0x1A1E38);
    c[ImGuiCol_Header] = v(acc, 0.25f);
    c[ImGuiCol_HeaderHovered] = v(acc, 0.35f);
    c[ImGuiCol_HeaderActive] = v(acc, 0.45f);
    c[ImGuiCol_ScrollbarBg] = v(kCard2, 0.95f);         // a visible track
    c[ImGuiCol_ScrollbarGrab] = v(acc, 0.7f);           // the handle in the theme colour
    c[ImGuiCol_ScrollbarGrabHovered] = v(acc, 0.9f);
    c[ImGuiCol_ScrollbarGrabActive] = v(acc);
    c[ImGuiCol_TextSelectedBg] = v(acc, 0.35f);
    c[ImGuiCol_NavCursor] = v(acc);
    c[ImGuiCol_CheckMark] = v(acc);
}

static int g_lastTheme = -1;

void UiDrawPanel(App& a) {
    A = &a;
    if (g_lastTheme != a.settings.theme) { UiApplyStyle(a); g_lastTheme = a.settings.theme; }
    ImGuiIO& io = ImGui::GetIO();
    float W = io.DisplaySize.x, H = io.DisplaySize.y;
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(W, H));
    bool escBack = ImGui::IsKeyPressed(ImGuiKey_Escape) && a.editIndex < 0 && a.editTrainerKey < 0 && a.captureTarget == -2 && !io.WantTextInput;
    ImGui::PushFont(a.fontRegular, 15 * a.scale * a.TextScale());
    ImGui::Begin("##panel", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), Hex(kBg), Sc(22));
    dl->AddRect(ImVec2(0.5f, 0.5f), ImVec2(W - 0.5f, H - 0.5f), Hex(Accent(), 70), Sc(22), 0, Sc(1));
    DrawHeader(W);
    bool modal = a.showUpdate || a.keyPickerOpen || a.showProcessPicker || a.editIndex >= 0 || a.showFolderPick || a.browserOpen || a.showReport || a.editTrainerKey >= 0;
    if (modal) ImGui::BeginDisabled();
    switch (a.screen) {
        case Screen::Cheats: DrawCheatsScreen(W, H); break;
        case Screen::Games: DrawGamesScreen(W, H); break;
        case Screen::Scanner: DrawScannerScreen(W, H); break;
        case Screen::Settings: DrawSettingsScreen(W, H); break;
    }
    DrawNav(W, H);
    if (modal) ImGui::EndDisabled();
    ImGui::End();
    if (modal) {  // a separate window so it sits above the panel's scrolling lists
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImVec2(W, H));
        // its own window on top: it receives every click, so nothing behind it can be pressed
        ImGui::Begin("##overlay", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings);
        if (a.keyPickerOpen) DrawKeyPicker(W, H);
        else if (a.showUpdate) DrawUpdate(W, H);
        else if (a.showReport) DrawReport(W, H);
        else if (a.editTrainerKey >= 0) DrawTrainerName(W, H);
        else if (a.browserOpen) DrawBrowser(W, H);
        else if (a.showFolderPick) DrawFolderPick(W, H);
        else if (a.showProcessPicker) DrawProcessPicker(W, H);
        else DrawEditPopup(W, H);
        DrawBackButton(W);  // stays usable above the open window
        ImGui::End();
    }
    if (escBack && a.CanGoBack()) a.GoBack();
    DrawToast(W, H);
    ImGui::PopFont();
}

void UiDrawBubble(App& a) {
    A = &a;
    ImGuiIO& io = ImGui::GetIO();
    float W = io.DisplaySize.x, H = io.DisplaySize.y;
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(W, H));
    ImGui::Begin("##bubble", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                                          ImGuiWindowFlags_NoInputs);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 c(W / 2, H / 2);
    float r = std::min(W, H) / 2;
    unsigned acc = Accent();
    if (a.squareBubble) {  // no round window shape here: a rounded square that fills the window
        float rr = r * 0.45f;
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), Hex(0x07080F));
        for (int k = 0; k < 5; k++) dl->AddRect(ImVec2(2 + k * 1.6f, 2 + k * 1.6f), ImVec2(W - 2 - k * 1.6f, H - 2 - k * 1.6f), Hex(acc, 150 - k * 28), rr, 0, 2.0f);
    } else {
        dl->AddCircleFilled(c, r, Hex(0x07080F), 64);
        for (int k = 0; k < 6; k++) dl->AddCircle(c, r - 2 - k * 1.6f, Hex(acc, 150 - k * 24), 64, 2.0f);
    }
    float is = r * 0.95f;
    IconBolt(dl, ImVec2(c.x - is / 2, c.y - is / 2), is, Hex(acc), true);
    int n = a.ActiveCount();
    if (n > 0) {
        float br = std::max(7.0f, r * 0.3f);
        ImVec2 bc(c.x + r * 0.52f, c.y - r * 0.52f);
        dl->AddCircleFilled(bc, br, Hex(kPink), 32);
        char b[8];
        snprintf(b, sizeof(b), "%d", std::min(n, 99));
        ImVec2 ts = TextSize(a.fontBold, br * 1.3f, b);
        dl->AddText(a.fontBold, br * 1.3f, ImVec2(bc.x - ts.x / 2, bc.y - ts.y / 2), IM_COL32_WHITE, b);
    }
    if (!a.proc.Attached()) dl->AddCircleFilled(ImVec2(c.x - r * 0.52f, c.y + r * 0.52f), std::max(4.0f, r * 0.13f), Hex(kRed));
    int cd = a.TrainerSequenceCountdown();
    bool pressing = a.seq == App::Seq::Pressing;
    if (cd >= 0 || pressing) {  // trainer auto presses: seconds left, or "k/n" while pressing
        char b[16];
        if (cd >= 0) snprintf(b, sizeof(b), "%d", cd);
        else snprintf(b, sizeof(b), "%zu/%zu", a.seqDone, a.seqTotal);
        float fs = std::max(9.0f, r * 0.42f);
        ImVec2 ts = TextSize(a.fontBold, fs, b);
        ImVec2 bp(c.x - ts.x / 2 - 3, c.y + r * 0.55f - ts.y / 2 - 1);
        dl->AddRectFilled(bp, ImVec2(bp.x + ts.x + 6, bp.y + ts.y + 2), Hex(0x07080F, 220), 4);
        dl->AddText(a.fontBold, fs, ImVec2(bp.x + 3, bp.y + 1), Hex(0xFFC857), b);
    }
    ImGui::End();
}

// ---- mini panel over the game ------------------------------------------------------
static int MiniRows(App& a, int* groups) {
    int rows = a.trainer.path.empty() ? 0 : (int)a.trainer.keys.size(), g = a.trainer.path.empty() ? 0 : 1;
    for (auto& e : a.table.entries) {
        if (e.IsValue()) rows++;
        else if (e.type == VarType::Group) g++;
    }
    if (groups) *groups = g;
    return rows;
}

float UiMiniHeight(App& a) {
    int groups = 0;
    int rows = MiniRows(a, &groups);
    float h = 84 + 56;  // header + status, footer
    h += rows ? rows * 52.0f + groups * 28.0f : 90.0f;
    return std::max(220.0f, std::min(h, 500.0f));
}

void UiDrawMini(App& a) {
    A = &a;
    if (g_lastTheme != a.settings.theme) { UiApplyStyle(a); g_lastTheme = a.settings.theme; }
    ImGuiIO& io = ImGui::GetIO();
    float W = io.DisplaySize.x, H = io.DisplaySize.y;
    bool rtl = a.Rtl();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(W, H));
    ImGui::PushFont(a.fontRegular, 14 * a.scale * a.TextScale());
    ImGui::Begin("##mini", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    unsigned acc = Accent();
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), Hex(kBg, 245), Sc(18));
    dl->AddRect(ImVec2(0.5f, 0.5f), ImVec2(W - 0.5f, H - 0.5f), Hex(acc, 120), Sc(18), 0, Sc(1.2f));
    Lane ln{Sc(14), W - Sc(14), rtl};
    // header: bolt + name at the start, open-full and close at the end
    float is = Sc(22);
    IconBolt(dl, ImVec2(ln.Start(0, is), Sc(14)), is, Hex(acc), true);
    TextStart(dl, ln, is + Sc(8), Sc(15), a.fontBold, 15, acc, "CT.ENGINE");
    float bs = Sc(34);
    if (IconButton("##mclose", ImVec2(ln.End(0, bs), Sc(9)), bs, IconMinus)) a.wantBubble = true;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", a.Tr("رجوع للدائرة", "Back to the bubble"));
    if (IconButton("##mfull", ImVec2(ln.End(bs + Sc(8), bs), Sc(9)), bs, IconExpand)) a.wantPanel = true;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", a.Tr("فتح اللوحة الكاملة", "Open the full panel"));
    // status
    bool on = a.proc.Attached();
    float sy = Sc(52);
    float dot = Sc(8);
    dl->AddCircleFilled(ImVec2(ln.Start(0, dot) + dot / 2, sy + Sc(8)), dot / 2, on ? Hex(kGreen) : Hex(kRed));
    char cnt[48];
    snprintf(cnt, sizeof(cnt), a.settings.arabic ? "%d مفعّلة" : "%d on", a.ActiveCount());
    const char* cv = a.Vis(cnt);
    float cw0 = TextSize(a.fontRegular, Sc(12), cv).x;
    Text(dl, a.fontRegular, 12, ImVec2(ln.End(0, cw0), sy + Sc(1)), kMuted, cv);
    std::string st = on ? a.proc.Exe() : std::string(a.settings.arabic ? "غير متصل باللعبة" : "Not attached");
    TextStart(dl, ln, dot + Sc(8), sy, a.fontRegular, 12.5f, on ? kText : kRed, a.Vis(Fit(st, a.fontRegular, 12.5f, ln.Width() - dot - cw0 - Sc(20))));
    dl->AddLine(ImVec2(Sc(14), Sc(78)), ImVec2(W - Sc(14), Sc(78)), Hex(0x1E2236), Sc(1));

    // list
    float footer = Sc(56);
    ImGui::SetCursorScreenPos(ImVec2(Sc(10), Sc(84)));
    ImGui::BeginChild("##mlist", ImVec2(W - Sc(16), H - Sc(84) - footer), 0, ImGuiWindowFlags_NoBackground);
    ImDrawList* cdl = ImGui::GetWindowDrawList();
    float cw = ImGui::GetContentRegionAvail().x;
    if (MiniRows(a, nullptr) == 0) {
        const char* m = a.Tr("ماكو تفعيلات. افتح اللوحة واستدعِ ملف CT", "No cheats. Open the panel and load a CT file");
        ImVec2 o = ImGui::GetCursorScreenPos();
        bool scriptsOnly = a.tableLoaded && a.table.scriptCount > 0;
        std::string f = Fit(scriptsOnly ? (a.settings.arabic ? "ملف CT كله سكربتات وما تشتغل بعد" : "This CT is scripts only (not supported yet)")
                                        : (a.settings.arabic ? "ماكو تفعيلات. افتح اللوحة واستدعِ ملف CT" : "No cheats. Open the panel and load a CT file"),
                            a.fontRegular, 12.5f, cw - Sc(10));
        (void)m;
        const char* fv = a.Vis(f);
        float tw = TextSize(a.fontRegular, Sc(12.5f), fv).x;
        Text(cdl, a.fontRegular, 12.5f, ImVec2(o.x + (cw - tw) / 2, o.y + Sc(30)), kMuted, fv);
        ImGui::Dummy(ImVec2(cw, Sc(70)));
    }
    for (size_t i = 0; a.tableLoaded && i < a.table.entries.size(); i++) {
        CtEntry& e = a.table.entries[i];
        ImVec2 rp = ImGui::GetCursorScreenPos();
        Lane rl{rp.x + Sc(4), rp.x + cw - Sc(4), rtl};
        ImGui::PushID((int)i);
        if (e.type == VarType::Group) {
            TextStart(cdl, rl, Sc(4), rp.y + Sc(5), a.fontBold, 12.5f, acc, a.Vis(Fit(e.description, a.fontBold, 12.5f, rl.Width())));
            ImGui::Dummy(ImVec2(cw, Sc(28)));
            ImGui::PopID();
            continue;
        }
        if (!e.IsValue()) { ImGui::PopID(); continue; }
        float rh = Sc(46);
        Card(cdl, rp, ImVec2(cw, rh), e.active ? acc : kBorder, e.active ? 120 : 255);
        Lane in{rp.x + Sc(12), rp.x + cw - Sc(12), rtl};
        if (Toggle("##t", ImVec2(in.End(0, Sc(46)), rp.y + (rh - Sc(26)) / 2), e.active, true, 46, 26)) a.ToggleEntry(i);
        float maxw = in.Width() - Sc(56);
        std::string val;
        if (e.hotkeyVk) val = HotkeyName(e.hotkeyVk, e.hotkeyMods) + "  ·  ";
        const EntryRuntime& r = a.rt[i];
        val += e.active ? e.value : (r.current.empty() ? "-" : r.current);
        TextStart(cdl, in, 0, rp.y + Sc(6), a.fontBold, 13.5f, kText, a.Vis(Fit(e.description, a.fontBold, 13.5f, maxw)));
        TextStart(cdl, in, 0, rp.y + Sc(26), a.fontRegular, 11, kMuted, a.Vis(Fit(val, a.fontRegular, 11, maxw)));
        ImGui::PopID();
        ImGui::SetCursorScreenPos(rp);
        ImGui::Dummy(ImVec2(cw, rh + Sc(6)));
    }
    if (!a.trainer.path.empty()) {
        ImVec2 hp = ImGui::GetCursorScreenPos();
        TextStart(cdl, Lane{hp.x + Sc(4), hp.x + cw - Sc(4), rtl}, Sc(4), hp.y + Sc(5), a.fontBold, 12.5f, 0xFFC857, a.Tr("التراينر", "Trainer"));
        ImGui::Dummy(ImVec2(cw, Sc(28)));
        std::string st = a.TrainerSequenceStatus();
        if (!st.empty()) {
            ImVec2 sp = ImGui::GetCursorScreenPos();
            Lane sl{sp.x + Sc(4), sp.x + cw - Sc(4), rtl};
            bool active = a.seq == App::Seq::Waiting || a.seq == App::Seq::Pressing;
            float bw = Sc(64);
            TextStart(cdl, sl, 0, sp.y + Sc(7), a.fontRegular, 12, kText, a.Vis(Fit(st, a.fontRegular, 12, sl.Width() - (active ? 2 * bw + Sc(12) : 0))));
            if (active) {
                if (Button("##mseqstop", ImVec2(sl.End(0, bw), sp.y), ImVec2(bw, Sc(30)), a.Tr("إيقاف", "Stop"), 2)) a.StopTrainerSequence();
                if (a.seq == App::Seq::Waiting && Button("##mseqnow", ImVec2(sl.End(bw + Sc(6), bw), sp.y), ImVec2(bw, Sc(30)), a.Tr("الحين", "Now"))) a.TrainerSequenceNow();
            }
            ImGui::SetCursorScreenPos(sp);
            ImGui::Dummy(ImVec2(cw, Sc(38)));
        }
        for (size_t i = 0; i < a.trainer.keys.size(); i++) {
            const TrainerKey& k = a.trainer.keys[i];
            ImVec2 rp = ImGui::GetCursorScreenPos();
            float rh = Sc(46);
            ImGui::PushID(2000 + (int)i);
            Card(cdl, rp, ImVec2(cw, rh));
            Lane in{rp.x + Sc(12), rp.x + cw - Sc(12), rtl};
            float pw = Sc(54);
            if (Button("##mp", ImVec2(in.End(0, pw), rp.y + (rh - Sc(30)) / 2), ImVec2(pw, Sc(30)), a.Tr("ضغط", "Press"), 0, k.vk != 0)) a.PressTrainerKey(i);
            float maxw = in.Width() - pw - Sc(10);
            TextStart(cdl, in, 0, rp.y + Sc(6), a.fontBold, 13.5f, kText, a.Vis(Fit(k.name, a.fontBold, 13.5f, maxw)));
            TextStart(cdl, in, 0, rp.y + Sc(26), a.fontRegular, 11, kMuted, (k.vk ? HotkeyName(k.vk, k.mods) : std::string("-")).c_str());
            ImGui::PopID();
            ImGui::SetCursorScreenPos(rp);
            ImGui::Dummy(ImVec2(cw, rh + Sc(6)));
        }
    }
    ImGui::EndChild();
    // footer
    float fy = H - footer + Sc(8);
    float half = (W - Sc(28) - Sc(8)) / 2;
    if (Button("##mrestore", ImVec2(ln.Start(0, half), fy), ImVec2(half, Sc(36)), a.Tr("استرجاع الكل", "Restore all"), 1, a.tableLoaded)) a.RestoreAll();
    if (Button("##mpanel", ImVec2(ln.Start(half + Sc(8), half), fy), ImVec2(half, Sc(36)), a.Tr("اللوحة الكاملة", "Full panel"))) a.wantPanel = true;
    ImGui::End();
    DrawToast(W, H + Sc(kNavH) - footer);
    ImGui::PopFont();
}
