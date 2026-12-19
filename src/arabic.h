// CT.ENGINE - Arabic shaping + simple bidi so Arabic shows correctly in ImGui (which draws left-to-right only)
#pragma once
#include <string>

// Returns the text in VISUAL order with Arabic letters joined (presentation forms).
// Text without Arabic letters is returned unchanged.
std::string ArabicVisual(const std::string& utf8);

bool HasArabic(const std::string& utf8);
