// CT.ENGINE - minimal XML reader (enough for Cheat Engine .CT tables)
#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct XmlNode {
    std::string name;
    std::string text;  // concatenated text + CDATA directly inside this element
    std::vector<std::pair<std::string, std::string>> attrs;
    std::vector<std::unique_ptr<XmlNode>> children;

    const XmlNode* child(const char* n) const;
    std::vector<const XmlNode*> childrenNamed(const char* n) const;
    std::string childText(const char* n) const;  // "" if missing
    std::string attr(const char* n) const;       // "" if missing
};

// Parses a whole document. `root` receives a synthetic node whose children are the top-level elements.
bool ParseXml(const std::string& src, XmlNode& root, std::string& err);

std::string Trim(const std::string& s);
