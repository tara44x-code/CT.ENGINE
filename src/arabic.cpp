// CT.ENGINE - Arabic shaping + simple bidi
#include "arabic.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <vector>

namespace {

struct Forms { char32_t ch, iso, fin, ini, med; };  // ini/med == 0 -> joins to the previous letter only

const Forms kForms[] = {
    {0x0621, 0xFE80, 0, 0, 0},              {0x0622, 0xFE81, 0xFE82, 0, 0},         {0x0623, 0xFE83, 0xFE84, 0, 0},
    {0x0624, 0xFE85, 0xFE86, 0, 0},         {0x0625, 0xFE87, 0xFE88, 0, 0},         {0x0626, 0xFE89, 0xFE8A, 0xFE8B, 0xFE8C},
    {0x0627, 0xFE8D, 0xFE8E, 0, 0},         {0x0628, 0xFE8F, 0xFE90, 0xFE91, 0xFE92}, {0x0629, 0xFE93, 0xFE94, 0, 0},
    {0x062A, 0xFE95, 0xFE96, 0xFE97, 0xFE98}, {0x062B, 0xFE99, 0xFE9A, 0xFE9B, 0xFE9C}, {0x062C, 0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0},
    {0x062D, 0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4}, {0x062E, 0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8}, {0x062F, 0xFEA9, 0xFEAA, 0, 0},
    {0x0630, 0xFEAB, 0xFEAC, 0, 0},         {0x0631, 0xFEAD, 0xFEAE, 0, 0},         {0x0632, 0xFEAF, 0xFEB0, 0, 0},
    {0x0633, 0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4}, {0x0634, 0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8}, {0x0635, 0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC},
    {0x0636, 0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0}, {0x0637, 0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4}, {0x0638, 0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8},
    {0x0639, 0xFEC9, 0xFECA, 0xFECB, 0xFECC}, {0x063A, 0xFECD, 0xFECE, 0xFECF, 0xFED0}, {0x0640, 0x0640, 0x0640, 0x0640, 0x0640},
    {0x0641, 0xFED1, 0xFED2, 0xFED3, 0xFED4}, {0x0642, 0xFED5, 0xFED6, 0xFED7, 0xFED8}, {0x0643, 0xFED9, 0xFEDA, 0xFEDB, 0xFEDC},
    {0x0644, 0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0}, {0x0645, 0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4}, {0x0646, 0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8},
    {0x0647, 0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC}, {0x0648, 0xFEED, 0xFEEE, 0, 0},         {0x0649, 0xFEEF, 0xFEF0, 0, 0},
    {0x064A, 0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4}, {0x067E, 0xFB56, 0xFB57, 0xFB58, 0xFB59}, {0x0686, 0xFB7A, 0xFB7B, 0xFB7C, 0xFB7D},
    {0x0698, 0xFB8A, 0xFB8B, 0, 0},         {0x06A4, 0xFB6A, 0xFB6B, 0xFB6C, 0xFB6D}, {0x06A9, 0xFB8E, 0xFB8F, 0xFB90, 0xFB91},
    {0x06AF, 0xFB92, 0xFB93, 0xFB94, 0xFB95}, {0x06CC, 0xFBFC, 0xFBFD, 0xFBFE, 0xFBFF},
};

const Forms* FindForms(char32_t c) {
    for (const Forms& f : kForms)
        if (f.ch == c) return &f;
    return nullptr;
}

bool IsTransparent(char32_t c) { return (c >= 0x064B && c <= 0x065F) || c == 0x0670; }
bool JoinsForward(const Forms* f) { return f && f->ini != 0; }  // dual-joining

bool IsRtl(char32_t c) {
    return (c >= 0x0590 && c <= 0x05FF) || (c >= 0x0600 && c <= 0x065F) || (c >= 0x066A && c <= 0x06EF) ||
           (c >= 0x06FA && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF);
}
bool IsStrongLtr(char32_t c) {
    if (c < 0x80) return isalnum((int)c) != 0;
    if (c >= 0x0660 && c <= 0x0669) return true;  // Arabic-Indic digits keep LTR order
    if (c >= 0x06F0 && c <= 0x06F9) return true;
    return c >= 0x00C0 && !IsRtl(c) && !(c >= 0x2000 && c <= 0x206F) && c != 0x00D7 && c != 0x00F7;
}

std::u32string Decode(const std::string& s) {
    std::u32string out;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        char32_t cp;
        int n;
        if (c < 0x80) { cp = c; n = 1; }
        else if ((c >> 5) == 6) { cp = c & 0x1F; n = 2; }
        else if ((c >> 4) == 14) { cp = c & 0x0F; n = 3; }
        else if ((c >> 3) == 30) { cp = c & 0x07; n = 4; }
        else { out += U'?'; i++; continue; }
        if (i + n > s.size()) { out += U'?'; break; }
        for (int k = 1; k < n; k++) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
        out += cp;
        i += n;
    }
    return out;
}

std::string Encode(const std::u32string& s) {
    std::string out;
    for (char32_t cp : s) {
        if (cp < 0x80) out += (char)cp;
        else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
        else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 0x3F)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
    }
    return out;
}

std::u32string Shape(const std::u32string& in) {
    std::u32string out;
    const size_t n = in.size();
    auto prevLetter = [&](size_t i) -> const Forms* {
        while (i-- > 0) {
            if (IsTransparent(in[i])) continue;
            return FindForms(in[i]);
        }
        return nullptr;
    };
    auto nextIndex = [&](size_t i) -> size_t {
        for (size_t k = i + 1; k < n; k++)
            if (!IsTransparent(in[k])) return k;
        return n;
    };
    for (size_t i = 0; i < n; i++) {
        const Forms* f = FindForms(in[i]);
        if (!f) { out += in[i]; continue; }
        bool prevJoins = JoinsForward(prevLetter(i));
        size_t ni = nextIndex(i);
        const Forms* nf = ni < n ? FindForms(in[ni]) : nullptr;

        if (in[i] == 0x0644 && nf) {  // lam + alef ligatures
            char32_t lig = 0;
            switch (in[ni]) {
                case 0x0622: lig = 0xFEF5; break;
                case 0x0623: lig = 0xFEF7; break;
                case 0x0625: lig = 0xFEF9; break;
                case 0x0627: lig = 0xFEFB; break;
                default: break;
            }
            if (lig) {
                out += prevJoins ? lig + 1 : lig;
                for (size_t k = i + 1; k < ni; k++) out += in[k];  // keep harakat
                i = ni;
                continue;
            }
        }
        bool nextJoins = JoinsForward(f) && nf != nullptr && nf->fin != 0;
        char32_t g;
        if (prevJoins && nextJoins) g = f->med;
        else if (prevJoins) g = f->fin ? f->fin : f->iso;
        else if (nextJoins) g = f->ini;
        else g = f->iso;
        out += g;
    }
    return out;
}

char32_t Mirror(char32_t c) {
    switch (c) {
        case '(': return ')'; case ')': return '(';
        case '[': return ']'; case ']': return '[';
        case '{': return '}'; case '}': return '{';
        case '<': return '>'; case '>': return '<';
        case 0x00AB: return 0x00BB; case 0x00BB: return 0x00AB;
        default: return c;
    }
}

}  // namespace

bool HasArabic(const std::string& utf8) {
    for (char32_t c : Decode(utf8))
        if (IsRtl(c)) return true;
    return false;
}

std::string ArabicVisual(const std::string& utf8) {
    std::u32string s = Decode(utf8);
    bool any = false;
    for (char32_t c : s)
        if (IsRtl(c)) { any = true; break; }
    if (!any) return utf8;
    s = Shape(s);

    // classify: 1 = RTL, 0 = Latin/LTR letters, 2 = number, -1 = neutral
    std::vector<int> cls(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        char32_t c = s[i];
        bool digit = (c >= '0' && c <= '9') || (c >= 0x0660 && c <= 0x0669) || (c >= 0x06F0 && c <= 0x06F9);
        cls[i] = IsRtl(c) && !digit ? 1 : digit ? 2 : IsStrongLtr(c) ? 0 : -1;
    }
    // a number that follows Latin text belongs to it (x64, F12)
    for (size_t i = 0; i < s.size(); i++) {
        if (cls[i] != 2) continue;
        size_t k = i;
        while (k > 0 && (cls[k - 1] == -1 || cls[k - 1] == 2)) k--;
        if (k > 0 && cls[k - 1] == 0) {
            size_t j = i;
            while (j < s.size() && cls[j] == 2) cls[j++] = 0;
            i = j - 1;
        }
    }
    // neutrals: one separator inside a word or number stays with it (game.exe, 1.0.0, 999,999);
    // spaces between two Latin words stay Latin; everything else follows the right-to-left base
    for (size_t i = 0; i < s.size(); i++) {
        if (cls[i] != -1) continue;
        size_t j = i;
        while (j < s.size() && cls[j] == -1) j++;
        int before = i > 0 ? cls[i - 1] : 1;
        int after = j < s.size() ? cls[j] : 1;
        int v = 1;
        if (before == 0 && after == 0) v = 0;
        else if (j - i == 1 && before == after && before == 2 && s[i] < 128 && strchr(".,:/", (int)s[i])) v = 2;
        for (size_t k = i; k < j; k++) cls[k] = v;
        i = j - 1;
    }
    // runs -> visual order
    std::u32string out;
    out.reserve(s.size());
    size_t end = s.size();
    while (end > 0) {
        size_t b = end - 1;
        int c = cls[b];
        while (b > 0 && cls[b - 1] == c) b--;
        if (c == 1)
            for (size_t k = end; k-- > b;) out += Mirror(s[k]);
        else
            out.append(s, b, end - b);
        end = b;
    }
    return Encode(out);
}
