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
const unsigned kBg = 0x0B0D17, kCard = 0x11142A, kCard2 = 0x141830, kBorder = 0x23284A, kText = 0xEEF1FF, kMuted = 0x8B93B8,
               kOff = 0x2A2F4D, kGreen = 0x39FF9A, kPink = 0xFF2BD6, kRed = 0xFF5A6E, kNav = 0x090B14;
const unsigned kAccents[4] = {0x22E6FF, 0xFF2BD6, 0x39FF9A, 0xA970FF};

App* A = nullptr;
float Sc(float v) { return v * A->scale; }
unsigned Accent() { return kAccents[A->settings.theme & 3]; }

ImVec2 TextSize(ImFont* f, float size, const char* t) { return f->CalcTextSizeA(size, FLT_MAX, 0.0f, t); }

// A horizontal lane between l and r; "start" is the reading edge (right in Arabic, left in English).
struct Lane {
    float l, r;
    bool rtl;
    float Start(float off, float w) const { return rtl ? r - off - w : l + off; }
    float End(float off, float w) const { return rtl ? l + off : r - off - w; }
    float Width() const { return r - l; }
};

void Text(ImDrawList* dl, ImFont* f, float size, ImVec2 p, unsigned rgb, const char* t, int alpha = 255) {
    dl->AddText(f, Sc(size), p, Hex(rgb, alpha), t);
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
    ImVec2 ts = TextSize(f, Sc(13), label);
    unsigned tc = style == 0 ? 0x07080F : style == 2 ? kRed : 0xC9CEEA;
    Text(dl, f, 13, ImVec2(p.x + (sz.x - ts.x) * 0.5f, p.y + (sz.y - ts.y) * 0.5f), tc, label, a);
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
    if (fill) dl->AddConcavePolyFilled(pts, 6, c);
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

bool IconButton(const char* id, ImVec2 p, float size, void (*icon)(ImDrawList*, ImVec2, float, ImU32)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool c = Hit(id, p, ImVec2(size, size));
    bool hov = ImGui::IsItemHovered();
    dl->AddRectFilled(p, ImVec2(p.x + size, p.y + size), Hex(kCard2, hov ? 255 : 220), Sc(12));
    dl->AddRect(p, ImVec2(p.x + size, p.y + size), Hex(0x262B47), Sc(12), 0, Sc(1));
    float is = size * 0.45f;
    icon(dl, ImVec2(p.x + (size - is) / 2, p.y + (size - is) / 2), is, Hex(0xC9CEEA));
    return c;
}

// ---- pieces ------------------------------------------------------------------
const float kHeaderH = 80, kNavH = 74;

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
}

void DrawNav(float W, float H) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float y = H - Sc(kNavH);
    dl->AddRectFilled(ImVec2(0, y), ImVec2(W, H), Hex(kNav), Sc(22), ImDrawFlags_RoundCornersBottom);
    dl->AddLine(ImVec2(0, y), ImVec2(W, y), Hex(0x1E2236), Sc(1));
    struct Item { Screen s; const char* ar; const char* en; int icon; };
    Item items[3] = {{Screen::Cheats, "التفعيلات", "Cheats", 0}, {Screen::Scanner, "بحث الذاكرة", "Scanner", 1}, {Screen::Settings, "الإعدادات", "Settings", 2}};
    Lane ln{0, W, A->Rtl()};
    float cw = W / 3;
    for (int i = 0; i < 3; i++) {
        float x = ln.Start(i * cw, cw);
        bool sel = A->screen == items[i].s;
        ImU32 c = sel ? Hex(Accent()) : Hex(kMuted);
        char id[16];
        snprintf(id, sizeof(id), "##nav%d", i);
        if (Hit(id, ImVec2(x, y + Sc(4)), ImVec2(cw, Sc(kNavH - 8)))) {
            A->screen = items[i].s;
            A->showProcessPicker = false;
        }
        float is = Sc(24);
        ImVec2 io(x + (cw - is) / 2, y + Sc(12));
        if (items[i].icon == 0) IconBolt(dl, io, is, c, false);
        else if (items[i].icon == 1) IconSearch(dl, io, is, c);
        else IconGear(dl, io, is, c);
        const char* t = A->Tr(items[i].ar, items[i].en);
        ImFont* f = sel ? A->fontBold : A->fontRegular;
        ImVec2 ts = TextSize(f, Sc(12), t);
        dl->AddText(f, Sc(12), ImVec2(x + (cw - ts.x) / 2, y + Sc(40)), c, t);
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
    if (Button("##loadct", ImVec2(ln.End(0, bw), y + Sc(15)), ImVec2(bw, Sc(36)), A->Tr("استدعاء CT", "Load CT"))) {
        std::string path, err;
        if (PlatformOpenCtDialog(path)) {
            if (A->LoadCt(path, err)) A->Toast(std::string(A->settings.arabic ? "تم تحميل " : "Loaded ") + A->table.fileName);
            else A->Toast(std::string(A->settings.arabic ? "خطأ في الملف: " : "File error: ") + err);
        }
    }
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
    if (!A->proc.Attached()) s = ar ? "غير متصل" : "Not attached";
    else if (!r.resolved) s = std::string(ar ? "خطأ: " : "Error: ") + r.error;
    else if (e.active) s = std::string(ar ? "مثبتة على " : "Locked at ") + e.value;
    else s = std::string(ar ? "القيمة الحالية " : "Current ") + (r.current.empty() ? "?" : r.current);
    return s + "  ·  " + TypeLabel(e.type);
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
        if (Button("##export", ImVec2(head.End(bw + Sc(8), bw), by), ImVec2(bw, bh), A->Tr("تصدير", "Export"), 1, any)) {
            std::string path, err;
            std::string name = A->table.fileName.empty() ? "CT.ENGINE.CT" : A->table.fileName;
            if (name.size() < 3 || (name.substr(name.size() - 3) != ".CT" && name.substr(name.size() - 3) != ".ct")) name += ".CT";
            if (PlatformSaveCtDialog(name, path)) {
                if (A->ExportCt(path, err)) A->Toast(std::string(A->settings.arabic ? "تم الحفظ: " : "Saved: ") + path.substr(path.find_last_of("\\/") + 1));
                else A->Toast(err);
            }
        }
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
        if (Toggle("##tg", ImVec2(in.End(0, tgW), p.y + (rh - tgH) / 2), e.active, usable && A->proc.Attached())) A->ToggleEntry(i);
        float used = tgW + Sc(10);
        if (usable) {
            bool capturing = A->captureTarget == (int)i;
            std::string hk = capturing ? std::string(A->Tr("اضغط زر…", "Press a key…")) : e.hotkeyVk ? HotkeyName(e.hotkeyVk, e.hotkeyMods) : std::string(A->Tr("+ اختصار", "+ key"));
            ImVec2 ts = TextSize(A->fontBold, Sc(11), hk.c_str());
            float chW = ts.x + Sc(14), chH = Sc(24);
            ImVec2 cpos(in.End(used, chW), p.y + (rh - chH) / 2);
            if (Hit("##key", cpos, ImVec2(chW, chH))) A->captureTarget = capturing ? -2 : (int)i;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("اضغط لتغيير الاختصار", "Click to change the shortcut"));
            unsigned acc = Accent();
            if (capturing) {
                float pulse = 0.55f + 0.45f * sinf((float)PlatformTime() * 6.0f);
                dl->AddRectFilled(cpos, ImVec2(cpos.x + chW, cpos.y + chH), Hex(acc, (int)(70 + 120 * pulse)), Sc(7));
            } else {
                dl->AddRectFilled(cpos, ImVec2(cpos.x + chW, cpos.y + chH), Hex(0x1A1E38), Sc(7));
            }
            dl->AddRect(cpos, ImVec2(cpos.x + chW, cpos.y + chH), capturing ? Hex(acc) : Hex(0x2E3456), Sc(7), 0, Sc(1));
            Text(dl, A->fontBold, 11, ImVec2(cpos.x + Sc(7), cpos.y + (chH - ts.y) / 2), capturing ? kText : e.hotkeyVk ? 0xC9CEEA : kMuted, hk.c_str());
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
    ImGui::EndChild();
}

void DrawCheatsScreen(float W, float H) {
    float y = Sc(kHeaderH);
    DrawStatusCard(W, y);
    DrawCtCard(W, y + Sc(76));
    float ly = y + Sc(158);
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
            Text(dl, A->fontBold, 11.5f, ImVec2(c.x - tw / 2, c.y + Sc(30)), 0xC9CEEA, t);
        }
        y += Sc(118) + Sc(12);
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
        if (Hit("##togglekey", kp, ImVec2(kw, Sc(30)))) A->captureTarget = capturing ? -2 : -1;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", A->Tr("اضغط لتغيير الزر", "Click to change the key"));
        if (capturing) dl->AddRectFilled(kp, ImVec2(kp.x + kw, kp.y + Sc(30)), Hex(Accent(), 90), Sc(8));
        dl->AddRect(kp, ImVec2(kp.x + kw, kp.y + Sc(30)), Hex(Accent()), Sc(8), 0, Sc(1));
        Text(dl, A->fontBold, 12, ImVec2(kp.x + Sc(9), kp.y + Sc(7)), capturing ? kText : Accent(), kn.c_str());
        y += h + Sc(12);
    }
    // toggles
    {
        float rowH = Sc(46);
        float h = rowH * 6 + Sc(12);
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
                  A->Vis(Fit(s.arabic ? "إذا ما تطلع النافذة بـ Winlator اختار OpenGL" : "If the window stays blank in Winlator, pick OpenGL",
                             A->fontRegular, 11.5f, in.Width())));
        y += h + Sc(12);
    }
    // updates
    {
        float h = Sc(74);
        Lane in = section(h);
        TextStart(dl, in, 0, y + Sc(13), A->fontBold, 15, kText, A->Tr("التحديثات", "Updates"));
        std::string st;
        bool ar = s.arabic;
        switch (A->updater.GetState()) {
            case Updater::Checking: st = ar ? "جاري الفحص..." : "Checking..."; break;
            case Updater::UpToDate: st = std::string(ar ? "عندك آخر إصدار " : "Up to date ") + CT_VERSION; break;
            case Updater::NewVersion: st = std::string(ar ? "يوجد إصدار جديد " : "New version ") + A->updater.Latest(); break;
            case Updater::Failed: st = ar ? "تعذر الاتصال بالإنترنت" : "Could not reach GitHub"; break;
            default: st = std::string(ar ? "الإصدار " : "Version ") + CT_VERSION; break;
        }
        float bw = Sc(128);
        TextStart(dl, in, 0, y + Sc(40), A->fontRegular, 12, A->updater.GetState() == Updater::NewVersion ? kGreen : kMuted,
                  A->Vis(Fit(st, A->fontRegular, 12, in.Width() - bw - Sc(10))));
        bool newer = A->updater.GetState() == Updater::NewVersion;
        if (Button("##upd", ImVec2(in.End(0, bw), y + Sc(18)), ImVec2(bw, Sc(38)), newer ? A->Tr("تحميل التحديث", "Download update") : A->Tr("تحقق من التحديث", "Check for update"),
                   0, A->updater.GetState() != Updater::Checking)) {
            if (newer) PlatformOpenUrl(A->updater.PageUrl());
            else A->updater.Check();
        }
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
    Hit("##pickbg", ImVec2(0, 0), ImVec2(W, H));  // swallow clicks behind
    fg->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(kBg), Sc(18));
    fg->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(Accent(), 120), Sc(18), 0, Sc(1));
    Lane in{p.x + Sc(16), p.x + sz.x - Sc(16), rtl};
    TextStart(fg, in, 0, p.y + Sc(16), A->fontBold, 17, kText, A->Tr("اختر اللعبة", "Choose the game"));
    if (IconButton("##pclose", ImVec2(in.End(0, Sc(36)), p.y + Sc(10)), Sc(36), IconX)) A->showProcessPicker = false;
    TextStart(fg, in, 0, p.y + Sc(46), A->fontRegular, 12, kMuted, A->Tr("داخل Winlator اختر ملف اللعبة (exe) مو wine أو explorer", "In Winlator pick the game's .exe, not wine or explorer"));
    StyledInput("##pf", A->procFilter, sizeof(A->procFilter), in.l, p.y + Sc(70), in.Width() - Sc(46));
    if (A->procFilter[0] == 0) {
        const char* ph = A->Tr("بحث بالاسم...", "Search by name...");
        float pw = TextSize(A->fontRegular, Sc(13), ph).x;
        Text(fg, A->fontRegular, 13, ImVec2(rtl ? in.l + in.Width() - Sc(46) - pw - Sc(10) : in.l + Sc(10), p.y + Sc(78)), kMuted, ph, 160);
    }
    if (IconButton("##prefresh", ImVec2(in.r - Sc(38), p.y + Sc(68)), Sc(38), IconSearch)) {
        A->procList = ListProcesses();
        SortProcesses(A->procList);
    }
    ImGui::SetCursorScreenPos(ImVec2(in.l, p.y + Sc(118)));
    ImGui::BeginChild("##plist", ImVec2(in.Width() + Sc(6), sz.y - Sc(130)), 0, ImGuiWindowFlags_NoBackground);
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
    Hit("##editbg", ImVec2(0, 0), ImVec2(W, H));
    ImVec2 sz(W - Sc(48), Sc(190)), p(Sc(24), (H - Sc(190)) / 2);
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(kBg), Sc(18));
    dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), Hex(Accent(), 140), Sc(18), 0, Sc(1));
    Lane in{p.x + Sc(16), p.x + sz.x - Sc(16), rtl};
    CtEntry& e = A->table.entries[(size_t)A->editIndex];
    TextStart(dl, in, 0, p.y + Sc(16), A->fontBold, 16, kText, A->Vis(Fit(e.description, A->fontBold, 16, in.Width())));
    std::string sub = std::string(A->settings.arabic ? "القيمة الجديدة: " : "New value: ") + TypeLabel(e.type);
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
    if (cancel || ImGui::IsKeyPressed(ImGuiKey_Escape)) { A->editIndex = -1; focusFrames = 0; }
}

void DrawToast(float W, float H) {
    bool capture = A->captureTarget != -2;
    if (!capture && (A->toast.empty() || PlatformTime() > A->toastUntil)) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const char* t = capture ? A->Tr("اضغط الزر اللي تريده  ·  Esc إلغاء  ·  Backspace حذف", "Press the key you want  ·  Esc cancel  ·  Backspace remove")
                            : A->Vis(A->toast);
    ImVec2 ts = TextSize(A->fontBold, Sc(13), t);
    float w = std::min(W - Sc(40), ts.x + Sc(48)), h = Sc(40);
    ImVec2 p((W - w) / 2, H - Sc(kNavH) - h - Sc(12));
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), Hex(kBg, 240), Sc(14));
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), Hex(kGreen, 120), Sc(14), 0, Sc(1));
    bool rtl = A->Rtl();
    float dotX = rtl ? p.x + w - Sc(18) : p.x + Sc(18);
    dl->AddCircleFilled(ImVec2(dotX, p.y + h / 2), Sc(4), Hex(kGreen));
    float tx = rtl ? p.x + w - Sc(32) - ts.x : p.x + Sc(32);
    dl->PushClipRect(ImVec2(p.x + Sc(8), p.y), ImVec2(p.x + w - Sc(8), p.y + h), true);
    dl->AddText(A->fontBold, Sc(13), ImVec2(tx, p.y + (h - ts.y) / 2), Hex(kText), t);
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
    st.ScrollbarSize = 6 * a.scale;
    st.ScrollbarRounding = 4 * a.scale;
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
    c[ImGuiCol_ScrollbarBg] = v(kBg, 0);
    c[ImGuiCol_ScrollbarGrab] = v(kOff);
    c[ImGuiCol_ScrollbarGrabHovered] = v(acc, 0.6f);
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
    ImGui::PushFont(a.fontRegular, 15 * a.scale);
    ImGui::Begin("##panel", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), Hex(kBg), Sc(22));
    dl->AddRect(ImVec2(0.5f, 0.5f), ImVec2(W - 0.5f, H - 0.5f), Hex(Accent(), 70), Sc(22), 0, Sc(1));
    DrawHeader(W);
    bool modal = a.showProcessPicker || a.editIndex >= 0;
    if (modal) ImGui::BeginDisabled();
    switch (a.screen) {
        case Screen::Cheats: DrawCheatsScreen(W, H); break;
        case Screen::Scanner: DrawScannerScreen(W, H); break;
        case Screen::Settings: DrawSettingsScreen(W, H); break;
    }
    DrawNav(W, H);
    if (modal) ImGui::EndDisabled();
    ImGui::End();
    if (modal) {  // a separate window so it sits above the panel's scrolling lists
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImVec2(W, H));
        ImGui::Begin("##overlay", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings);
        if (a.showProcessPicker) DrawProcessPicker(W, H);
        else DrawEditPopup(W, H);
        ImGui::End();
    }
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
    dl->AddCircleFilled(c, r, Hex(0x07080F), 64);
    for (int k = 0; k < 6; k++) dl->AddCircle(c, r - 2 - k * 1.6f, Hex(acc, 150 - k * 24), 64, 2.0f);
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
    ImGui::End();
}
