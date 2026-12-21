// CT.ENGINE - portable part of the code watch: where two copies of the game's code differ
#include <cstdio>

#include "codewatch.h"

void DiffBytes(const uint8_t* a, const uint8_t* b, size_t n, uint64_t base, std::vector<CodeChange>& out, size_t maxOut) {
    size_t i = 0;
    while (i < n && out.size() < maxOut) {
        if (a[i] == b[i]) {  // skip equal bytes 8 at a time where possible
            if (i + 8 <= n && *(const uint64_t*)(const void*)(a + i) == *(const uint64_t*)(const void*)(b + i)) i += 8;
            else i++;
            continue;
        }
        size_t s = i, e = i + 1, gap = 0;
        for (size_t j = i + 1; j < n; j++) {
            if (a[j] != b[j]) { e = j + 1; gap = 0; }
            else if (++gap >= 8) break;
        }
        CodeChange c;
        c.addr = base + s;
        c.len = (uint32_t)(e - s);
        for (size_t k = 0; k < 8 && s + k < n; k++) { c.before[k] = a[s + k]; c.after[k] = b[s + k]; }
        out.push_back(c);
        i = e;
    }
}

std::string DescribeChange(const CodeChange& c, uint64_t moduleBase) {
    char b[160];
    int n = snprintf(b, sizeof(b), "exe+0x%llX (%u bytes) ", (unsigned long long)(c.addr - moduleBase), c.len);
    unsigned show = c.len < 8 ? c.len : 8;
    for (unsigned k = 0; k < show && n < 150; k++) n += snprintf(b + n, sizeof(b) - n, "%02X ", c.before[k]);
    n += snprintf(b + n, sizeof(b) - n, "->");
    for (unsigned k = 0; k < show && n < 155; k++) n += snprintf(b + n, sizeof(b) - n, " %02X", c.after[k]);
    return b;
}
