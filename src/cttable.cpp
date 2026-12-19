// CT.ENGINE - Cheat Engine table (.CT) loading and address resolution
#include "cttable.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include "xml.h"

const char* VarTypeName(VarType t) {
    switch (t) {
        case VarType::Byte: return "Byte";
        case VarType::Bytes2: return "2 Bytes";
        case VarType::Bytes4: return "4 Bytes";
        case VarType::Bytes8: return "8 Bytes";
        case VarType::Float: return "Float";
        case VarType::Double: return "Double";
        case VarType::String: return "String";
        case VarType::Script: return "Script";
        case VarType::Group: return "Group";
        default: return "Unsupported";
    }
}

int VarTypeSize(VarType t) {
    switch (t) {
        case VarType::Byte: return 1;
        case VarType::Bytes2: return 2;
        case VarType::Bytes4: return 4;
        case VarType::Bytes8: return 8;
        case VarType::Float: return 4;
        case VarType::Double: return 8;
        default: return 0;
    }
}

static std::string Lower(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

static VarType ParseVarType(const std::string& t) {
    std::string l = Lower(Trim(t));
    if (l == "byte") return VarType::Byte;
    if (l == "2 bytes") return VarType::Bytes2;
    if (l == "4 bytes") return VarType::Bytes4;
    if (l == "8 bytes") return VarType::Bytes8;
    if (l == "float") return VarType::Float;
    if (l == "double") return VarType::Double;
    if (l == "string") return VarType::String;
    if (l == "auto assembler script") return VarType::Script;
    return VarType::Unsupported;
}

static std::string StripQuotes(std::string s) {
    s = Trim(s);
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);
    return s;
}

static void FindProcessHint(const std::string& addr, std::string& hint) {
    if (!hint.empty()) return;
    std::string l = Lower(addr);
    size_t p = l.find(".exe");
    if (p == std::string::npos) return;
    size_t end = p + 4, b = p;
    size_t quotes = (size_t)std::count(l.begin(), l.begin() + p, '"');
    if (quotes % 2 == 1) b = l.rfind('"', p) + 1;  // inside quotes: "My Game.exe"
    else
        while (b > 0 && (isalnum((unsigned char)l[b - 1]) || strchr("_-.()", l[b - 1]))) b--;
    hint = addr.substr(b, end - b);
}

static void ReadEntries(const XmlNode& container, int depth, CtTable& t) {
    for (const XmlNode* n : container.childrenNamed("CheatEntry")) {
        CtEntry e;
        e.id = atoi(n->childText("ID").c_str());
        e.description = StripQuotes(n->childText("Description"));
        e.typeText = Trim(n->childText("VariableType"));
        e.address = Trim(n->childText("Address"));
        e.showAsHex = Trim(n->childText("ShowAsHex")) == "1";
        e.depth = depth;
        if (const XmlNode* offs = n->child("Offsets"))
            for (const XmlNode* o : offs->childrenNamed("Offset")) e.offsets.push_back(Trim(o->text));
        const XmlNode* kids = n->child("CheatEntries");
        bool isGroup = Trim(n->childText("GroupHeader")) == "1" || (e.typeText.empty() && kids);

        if (isGroup) e.type = VarType::Group;
        else e.type = ParseVarType(e.typeText);
        if (e.type == VarType::Script) {
            e.script = n->childText("AssemblerScript");
            t.scriptCount++;
        }
        if (e.IsValue()) t.valueCount++;
        if (const XmlNode* ls = n->child("LastState")) e.value = ls->attr("Value");
        if (e.description.empty()) e.description = e.address.empty() ? "(no name)" : e.address;
        FindProcessHint(e.address, t.processHint);
        t.entries.push_back(e);
        if (kids) ReadEntries(*kids, depth + 1, t);
    }
}

bool LoadCtFromString(const std::string& xml, CtTable& out, std::string& err) {
    XmlNode doc;
    if (!ParseXml(xml, doc, err)) return false;
    const XmlNode* table = doc.child("CheatTable");
    if (!table) { err = "not a Cheat Engine table (no <CheatTable>)"; return false; }
    out.entries.clear();
    out.processHint.clear();
    out.scriptCount = out.valueCount = 0;
    if (const XmlNode* ce = table->child("CheatEntries")) ReadEntries(*ce, 0, out);
    return true;
}

static std::string Esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '&') o += "&amp;";
        else if (c == '<') o += "&lt;";
        else if (c == '>') o += "&gt;";
        else if (c == '"') o += "&quot;";
        else o += c;
    }
    return o;
}

std::string SaveCtToString(const CtTable& t) {
    std::string x = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n<CheatTable CheatEngineTableVersion=\"45\">\r\n  <CheatEntries>\r\n";
    int open = 0;  // nested groups still open
    int nextId = 0;
    for (auto& e : t.entries) nextId = std::max(nextId, e.id + 1);
    for (size_t i = 0; i < t.entries.size(); i++) {
        const CtEntry& e = t.entries[i];
        int depth = std::min(e.depth, open);
        while (open > depth) {
            std::string ind((size_t)(open * 4), ' ');
            x += ind + "</CheatEntries>\r\n" + ind.substr(2) + "</CheatEntry>\r\n";
            open--;
        }
        std::string ind((size_t)(4 + open * 4), ' ');
        int id = e.custom ? nextId++ : e.id;
        x += ind + "<CheatEntry>\r\n";
        x += ind + "  <ID>" + std::to_string(id) + "</ID>\r\n";
        x += ind + "  <Description>\"" + Esc(e.description) + "\"</Description>\r\n";
        if (e.type == VarType::Group) {
            x += ind + "  <GroupHeader>1</GroupHeader>\r\n" + ind + "  <CheatEntries>\r\n";
            open++;
            continue;
        }
        if (!e.value.empty()) x += ind + "  <LastState Value=\"" + Esc(e.value) + "\"/>\r\n";
        if (e.showAsHex) x += ind + "  <ShowAsHex>1</ShowAsHex>\r\n";
        std::string tt = e.type == VarType::Unsupported ? e.typeText : (e.type == VarType::Script ? "Auto Assembler Script" : VarTypeName(e.type));
        x += ind + "  <VariableType>" + Esc(tt) + "</VariableType>\r\n";
        if (e.type == VarType::Script) {
            x += ind + "  <AssemblerScript><![CDATA[" + e.script + "]]></AssemblerScript>\r\n";
        } else if (!e.address.empty()) {
            x += ind + "  <Address>" + Esc(e.address) + "</Address>\r\n";
            if (!e.offsets.empty()) {
                x += ind + "  <Offsets>\r\n";
                for (auto& o : e.offsets) x += ind + "    <Offset>" + Esc(o) + "</Offset>\r\n";
                x += ind + "  </Offsets>\r\n";
            }
        }
        x += ind + "</CheatEntry>\r\n";
    }
    while (open > 0) {
        std::string ind((size_t)(open * 4), ' ');
        x += ind + "</CheatEntries>\r\n" + ind.substr(2) + "</CheatEntry>\r\n";
        open--;
    }
    x += "  </CheatEntries>\r\n</CheatTable>\r\n";
    return x;
}

// ---------------------------------------------------------------------------
bool ParseHexOffset(const std::string& in, int64_t& out) {
    std::string s = Trim(in);
    bool neg = false;
    if (!s.empty() && (s[0] == '-' || s[0] == '+')) { neg = s[0] == '-'; s = Trim(s.substr(1)); }
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s = s.substr(2);
    if (s.empty() || s.size() > 16) return false;
    for (char c : s)
        if (!isxdigit((unsigned char)c)) return false;
    uint64_t v = strtoull(s.c_str(), nullptr, 16);
    out = neg ? -(int64_t)v : (int64_t)v;
    return true;
}

namespace {
struct Eval {
    const std::string& s;
    const AddressResolver& r;
    size_t p = 0;
    std::string err;
    Eval(const std::string& str, const AddressResolver& res) : s(str), r(res) {}

    void ws() { while (p < s.size() && isspace((unsigned char)s[p])) p++; }

    bool term(uint64_t& v) {
        ws();
        if (p >= s.size()) { err = "unexpected end of address"; return false; }
        if (s[p] == '[') {
            p++;
            uint64_t inner;
            if (!sum(inner)) return false;
            ws();
            if (p >= s.size() || s[p] != ']') { err = "missing ]"; return false; }
            p++;
            if (!r.readPointer || !r.readPointer(inner, v)) { err = "cannot read pointer"; return false; }
            return true;
        }
        std::string tok;
        if (s[p] == '"') {
            size_t e = s.find('"', p + 1);
            if (e == std::string::npos) { err = "missing \""; return false; }
            tok = s.substr(p + 1, e - p - 1);
            p = e + 1;
            if (!r.moduleBase || !r.moduleBase(tok, v)) { err = "module not found: " + tok; return false; }
            return true;
        }
        size_t b = p;
        while (p < s.size() && !strchr("+-[]\" \t", s[p])) p++;
        tok = s.substr(b, p - b);
        if (tok.empty()) { err = "bad address"; return false; }
        int64_t hv;
        if (ParseHexOffset(tok, hv)) { v = (uint64_t)hv; return true; }
        if (!r.moduleBase || !r.moduleBase(tok, v)) { err = "module or symbol not found: " + tok; return false; }
        return true;
    }

    bool sum(uint64_t& v) {
        if (!term(v)) return false;
        for (;;) {
            ws();
            if (p >= s.size() || (s[p] != '+' && s[p] != '-')) return true;
            char op = s[p++];
            uint64_t t;
            if (!term(t)) return false;
            v = op == '+' ? v + t : v - t;
        }
    }
};
}  // namespace

bool EvalAddress(const std::string& expr, const AddressResolver& r, uint64_t& out, std::string& err) {
    Eval e(expr, r);
    if (!e.sum(out)) { err = e.err; return false; }
    e.ws();
    if (e.p != expr.size()) { err = "unexpected text in address"; return false; }
    return true;
}

bool ResolveEntry(const CtEntry& e, const AddressResolver& r, uint64_t& out, std::string& err) {
    if (e.address.empty()) { err = "no address"; return false; }
    uint64_t a;
    if (!EvalAddress(e.address, r, a, err)) return false;
    // Cheat Engine stores the offset closest to the base LAST.
    for (size_t i = e.offsets.size(); i-- > 0;) {
        uint64_t ptr;
        if (!r.readPointer || !r.readPointer(a, ptr)) { err = "pointer read failed"; return false; }
        int64_t off;
        if (!ParseHexOffset(e.offsets[i], off)) { err = "bad offset: " + e.offsets[i]; return false; }
        a = ptr + (uint64_t)off;
    }
    out = a;
    return true;
}
