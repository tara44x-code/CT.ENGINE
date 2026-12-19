// CT.ENGINE - minimal XML reader
#include "xml.h"

#include <cstdlib>
#include <cstring>

const XmlNode* XmlNode::child(const char* n) const {
    for (auto& c : children)
        if (c->name == n) return c.get();
    return nullptr;
}

std::vector<const XmlNode*> XmlNode::childrenNamed(const char* n) const {
    std::vector<const XmlNode*> out;
    for (auto& c : children)
        if (c->name == n) out.push_back(c.get());
    return out;
}

std::string XmlNode::childText(const char* n) const {
    const XmlNode* c = child(n);
    return c ? c->text : std::string();
}

std::string XmlNode::attr(const char* n) const {
    for (auto& a : attrs)
        if (a.first == n) return a.second;
    return std::string();
}

std::string Trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && (unsigned char)s[b] <= ' ') b++;
    while (e > b && (unsigned char)s[e - 1] <= ' ') e--;
    return s.substr(b, e - b);
}

namespace {

void AppendUtf8(std::string& out, unsigned long cp) {
    if (cp < 0x80) out += (char)cp;
    else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
    else if (cp < 0x110000) { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 0x3F)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
}

std::string DecodeEntities(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '&') { out += s[i]; continue; }
        size_t semi = s.find(';', i);
        if (semi == std::string::npos || semi - i > 10) { out += s[i]; continue; }
        std::string ent = s.substr(i + 1, semi - i - 1);
        if (ent == "lt") out += '<';
        else if (ent == "gt") out += '>';
        else if (ent == "amp") out += '&';
        else if (ent == "quot") out += '"';
        else if (ent == "apos") out += '\'';
        else if (!ent.empty() && ent[0] == '#') {
            unsigned long cp = (ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X')) ? strtoul(ent.c_str() + 2, nullptr, 16)
                                                                                     : strtoul(ent.c_str() + 1, nullptr, 10);
            AppendUtf8(out, cp);
        } else { out += s.substr(i, semi - i + 1); }
        i = semi;
    }
    return out;
}

struct Parser {
    const std::string& s;
    size_t p = 0;
    std::string err;
    explicit Parser(const std::string& src) : s(src) {}

    bool starts(const char* t) const { return s.compare(p, strlen(t), t) == 0; }
    void skipWs() { while (p < s.size() && (unsigned char)s[p] <= ' ') p++; }
    bool skipPast(const char* t) {
        size_t f = s.find(t, p);
        if (f == std::string::npos) { err = std::string("missing ") + t; return false; }
        p = f + strlen(t);
        return true;
    }
    static bool nameChar(char c) { return c && !strchr(" \t\r\n/>=<\"'", c); }

    // Parses content until </closing> (or end of input when closing is empty).
    bool parseContent(XmlNode& node, const std::string& closing) {
        while (p < s.size()) {
            if (s[p] != '<') {
                size_t next = s.find('<', p);
                if (next == std::string::npos) next = s.size();
                node.text += DecodeEntities(s.substr(p, next - p));
                p = next;
                continue;
            }
            if (starts("<!--")) { if (!skipPast("-->")) return false; continue; }
            if (starts("<![CDATA[")) {
                size_t b = p + 9, e = s.find("]]>", b);
                if (e == std::string::npos) { err = "unterminated CDATA"; return false; }
                node.text += s.substr(b, e - b);
                p = e + 3;
                continue;
            }
            if (starts("<?")) { if (!skipPast("?>")) return false; continue; }
            if (starts("<!")) { if (!skipPast(">")) return false; continue; }
            if (starts("</")) {
                p += 2;
                size_t b = p;
                while (p < s.size() && nameChar(s[p])) p++;
                std::string nm = s.substr(b, p - b);
                if (!skipPast(">")) return false;
                if (nm != closing) { err = "mismatched </" + nm + "> expected </" + closing + ">"; return false; }
                return true;
            }
            // element
            p++;
            auto child = std::make_unique<XmlNode>();
            size_t b = p;
            while (p < s.size() && nameChar(s[p])) p++;
            child->name = s.substr(b, p - b);
            if (child->name.empty()) { err = "empty tag name"; return false; }
            bool selfClose = false;
            for (;;) {
                skipWs();
                if (p >= s.size()) { err = "unexpected end in tag"; return false; }
                if (s[p] == '/') { selfClose = true; if (!skipPast(">")) return false; break; }
                if (s[p] == '>') { p++; break; }
                size_t ab = p;
                while (p < s.size() && nameChar(s[p])) p++;
                std::string an = s.substr(ab, p - ab);
                if (an.empty()) { err = "bad attribute"; return false; }
                skipWs();
                std::string av;
                if (p < s.size() && s[p] == '=') {
                    p++;
                    skipWs();
                    if (p >= s.size()) { err = "bad attribute value"; return false; }
                    char q = s[p];
                    if (q == '"' || q == '\'') {
                        size_t e = s.find(q, p + 1);
                        if (e == std::string::npos) { err = "unterminated attribute"; return false; }
                        av = DecodeEntities(s.substr(p + 1, e - p - 1));
                        p = e + 1;
                    } else {
                        size_t vb = p;
                        while (p < s.size() && nameChar(s[p])) p++;
                        av = s.substr(vb, p - vb);
                    }
                }
                child->attrs.emplace_back(an, av);
            }
            if (!selfClose) {
                std::string nm = child->name;
                if (!parseContent(*child, nm)) return false;
            }
            node.children.push_back(std::move(child));
        }
        if (!closing.empty()) { err = "missing </" + closing + ">"; return false; }
        return true;
    }
};

}  // namespace

bool ParseXml(const std::string& src, XmlNode& root, std::string& err) {
    Parser ps(src);
    // skip UTF-8 BOM
    if (src.size() >= 3 && (unsigned char)src[0] == 0xEF && (unsigned char)src[1] == 0xBB && (unsigned char)src[2] == 0xBF) ps.p = 3;
    root = XmlNode();
    if (!ps.parseContent(root, "")) { err = ps.err; return false; }
    return true;
}
