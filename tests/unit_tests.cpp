// CT.ENGINE - portable unit tests (XML, CT tables, address resolution, Arabic text). Builds on Windows and Linux.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include "../src/arabic.h"
#include "../src/codewatch.h"
#include "../src/cttable.h"
#include "../src/xml.h"

static int g_fail = 0, g_pass = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (cond) g_pass++;                                                      \
        else { g_fail++; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

static const char* kTable = R"CT(<?xml version="1.0" encoding="utf-8"?>
<CheatTable CheatEngineTableVersion="45">
  <CheatEntries>
    <CheatEntry>
      <ID>0</ID>
      <Description>"Health"</Description>
      <LastState Value="100" RealAddress="00401000"/>
      <VariableType>4 Bytes</VariableType>
      <Address>"Game Test.exe"+1000</Address>
    </CheatEntry>
    <CheatEntry>
      <ID>1</ID>
      <Description>"Players"</Description>
      <GroupHeader>1</GroupHeader>
      <CheatEntries>
        <CheatEntry>
          <ID>2</ID>
          <Description>"Speed &amp; Run"</Description>
          <VariableType>Float</VariableType>
          <Address>game.exe+2000</Address>
          <Offsets>
            <Offset>C</Offset>
            <Offset>10</Offset>
          </Offsets>
        </CheatEntry>
      </CheatEntries>
    </CheatEntry>
    <CheatEntry>
      <ID>3</ID>
      <Description>"God mode"</Description>
      <VariableType>Auto Assembler Script</VariableType>
      <AssemblerScript><![CDATA[[ENABLE]
// <not xml>
[DISABLE]
]]></AssemblerScript>
    </CheatEntry>
    <!-- comment -->
    <CheatEntry>
      <ID>4</ID>
      <Description>"Gold"</Description>
      <VariableType>8 Bytes</VariableType>
      <Address>[game.exe+40]+8</Address>
    </CheatEntry>
  </CheatEntries>
  <UserdefinedSymbols/>
</CheatTable>
)CT";

// fake process memory: module bases and 8-byte pointers
static std::map<std::string, uint64_t> g_mods = {{"game test.exe", 0x400000}, {"game.exe", 0x140000000ULL}};
static std::map<uint64_t, uint64_t> g_mem = {
    {0x140002000ULL, 0x5000}, {0x5010, 0x9000},  // game.exe+2000 -> 0x5000, +10 -> 0x9000, +C final
    {0x140000040ULL, 0x7000},
};

static AddressResolver MakeResolver() {
    AddressResolver r;
    r.moduleBase = [](const std::string& m, uint64_t& b) {
        std::string l = m;
        for (auto& c : l) c = (char)tolower((unsigned char)c);
        auto it = g_mods.find(l);
        if (it == g_mods.end()) return false;
        b = it->second;
        return true;
    };
    r.readPointer = [](uint64_t a, uint64_t& v) {
        auto it = g_mem.find(a);
        if (it == g_mem.end()) return false;
        v = it->second;
        return true;
    };
    return r;
}

static void TestXml() {
    XmlNode root;
    std::string err;
    CHECK(ParseXml("<a x='1' y=\"&lt;2&gt;\"><b>t&#x41;&#66;</b><c/></a>", root, err));
    const XmlNode* a = root.child("a");
    CHECK(a && a->attr("x") == "1" && a->attr("y") == "<2>");
    CHECK(a && a->childText("b") == "tAB");
    CHECK(a && a->child("c") != nullptr);
    CHECK(!ParseXml("<a><b></a>", root, err));
    CHECK(!ParseXml("<a>", root, err));
}

static void TestCt() {
    CtTable t;
    std::string err;
    CHECK(LoadCtFromString(kTable, t, err));
    CHECK(t.entries.size() == 5);
    if (t.entries.size() != 5) return;
    CHECK(t.entries[0].description == "Health" && t.entries[0].type == VarType::Bytes4 && t.entries[0].value == "100");
    CHECK(t.entries[1].type == VarType::Group);
    CHECK(t.entries[2].description == "Speed & Run" && t.entries[2].type == VarType::Float && t.entries[2].depth == 1);
    CHECK(t.entries[2].offsets.size() == 2);
    CHECK(t.entries[3].type == VarType::Script && t.entries[3].script.find("[ENABLE]") != std::string::npos);
    CHECK(t.scriptCount == 1 && t.valueCount == 3);
    CHECK(t.processHint == "Game Test.exe");

    AddressResolver r = MakeResolver();
    uint64_t a = 0;
    CHECK(ResolveEntry(t.entries[0], r, a, err) && a == 0x401000);
    CHECK(ResolveEntry(t.entries[2], r, a, err) && a == 0x900C);
    CHECK(ResolveEntry(t.entries[4], r, a, err) && a == 0x7008);
    CHECK(EvalAddress("game.exe + 10 - 4", r, a, err) && a == 0x14000000CULL);
    CHECK(EvalAddress("00401000", r, a, err) && a == 0x401000);
    CHECK(!EvalAddress("missing.dll+4", r, a, err));
    CHECK(!EvalAddress("[game.exe+99]", r, a, err));
    int64_t o;
    CHECK(ParseHexOffset("-1C", o) && o == -0x1C);
    CHECK(!ParseHexOffset("zz", o));
}

static void TestSaveRoundTrip() {
    CtTable t;
    std::string err;
    CHECK(LoadCtFromString(kTable, t, err));
    CtEntry extra;
    extra.description = "Found <here> & \"there\"";
    extra.type = VarType::Bytes4;
    extra.address = "1A2B3C";
    extra.value = "77";
    extra.custom = true;
    t.entries.push_back(extra);
    std::string xml = SaveCtToString(t);
    CtTable u;
    CHECK(LoadCtFromString(xml, u, err));
    CHECK(u.entries.size() == t.entries.size());
    if (u.entries.size() != t.entries.size()) { printf("%s\n", xml.c_str()); return; }
    for (size_t i = 0; i < t.entries.size(); i++) {
        CHECK(u.entries[i].description == t.entries[i].description);
        CHECK(u.entries[i].type == t.entries[i].type);
        CHECK(u.entries[i].address == t.entries[i].address);
        CHECK(u.entries[i].offsets == t.entries[i].offsets);
        CHECK(u.entries[i].depth == t.entries[i].depth);
        CHECK(u.entries[i].value == t.entries[i].value);
    }
    CHECK(u.entries[3].script.find("[ENABLE]") != std::string::npos);
    CHECK(u.entries[5].id == 5);  // new ids continue after the table's
}

static void TestArabic() {
    CHECK(ArabicVisual("Hello 123") == "Hello 123");
    // "لا" -> lam-alef ligature isolated (U+FEFB)
    CHECK(ArabicVisual("\xd9\x84\xd8\xa7") == "\xef\xbb\xbb");
    // "بب" -> visual: final beh (FE90) then initial beh (FE91)
    CHECK(ArabicVisual("\xd8\xa8\xd8\xa8") == "\xef\xba\x90\xef\xba\x91");
    // mixed: "ملف game.exe" keeps the Latin run in order and puts it on the left
    std::string v = ArabicVisual("\xd9\x85\xd9\x84\xd9\x81 game.exe");
    CHECK(v.rfind("game.exe", 0) == 0);
    CHECK(HasArabic("\xd8\xa8") && !HasArabic("abc"));
}

static void TestCodeDiff() {
    std::vector<uint8_t> a(10000, 0xCC), b = a;
    std::vector<CodeChange> out;
    DiffBytes(a.data(), b.data(), a.size(), 0x401000, out);
    CHECK(out.empty());
    b[100] = 0xE9; b[101] = 0x11; b[104] = 0x22;  // one patch with a small gap: one range
    b[5000] = 0x90;                               // another place
    b[9999] = 0x01;                               // the very last byte
    DiffBytes(a.data(), b.data(), a.size(), 0x401000, out);
    CHECK(out.size() == 3);
    if (out.size() == 3) {
        CHECK(out[0].addr == 0x401000 + 100 && out[0].len == 5 && out[0].before[0] == 0xCC && out[0].after[0] == 0xE9 && out[0].after[4] == 0x22);
        CHECK(out[1].addr == 0x401000 + 5000 && out[1].len == 1);
        CHECK(out[2].addr == 0x401000 + 9999 && out[2].len == 1 && out[2].after[0] == 0x01);
        std::string d = DescribeChange(out[0], 0x400000);
        CHECK(d.find("exe+0x1064 (5 bytes) CC CC CC CC CC -> E9 11 CC CC 22") == 0);
    }
    // ranges further apart than 8 bytes stay separate; the cap holds
    std::vector<uint8_t> c = a;
    for (size_t i = 0; i < 9000; i += 20) c[i] = 0;
    out.clear();
    DiffBytes(a.data(), c.data(), a.size(), 0, out, 50);
    CHECK(out.size() == 50 && out[1].addr == 20);
}

struct FakeMem : CodeMem {
    std::vector<uint8_t> code = std::vector<uint8_t>(8192, 0xCC);
    uint64_t addr = 0x401000;
    int fullReads = 0, siteReads = 0, touches = 0;
    std::vector<CodeChange> lastTouch;
    bool ReadCode(std::vector<CodeSection>& out, uint64_t& base, std::string&) override {
        fullReads++;
        out.clear();
        CodeSection s;
        s.addr = addr;
        s.data = code;
        out.push_back(s);
        base = 0x400000;
        return true;
    }
    bool Read(uint64_t a, void* buf, size_t n) override {
        siteReads++;
        if (a < addr || a + n > addr + code.size()) return false;
        memcpy(buf, code.data() + (a - addr), n);
        return true;
    }
    bool Touch(const std::vector<CodeChange>& ch, std::string&) override { touches++; lastTouch = ch; return true; }
};

static void TestCodeTracker() {
    FakeMem m;
    CodeTracker t;
    std::string err;
    CHECK(t.TakeBaseline(m, err) && t.Bytes() == 8192 && m.fullReads == 1);
    CodeReport r;
    auto run = [&](double from, double to) { for (double x = from; x <= to + 1e-9; x += 0.2) t.Step(m, x, r); };
    // 1) first press: the trainer patches 5 s later at a place nobody knows yet -> found by the 8 s scan
    t.Press("Num1", true, 0);
    run(0, 4.8);
    m.code[0x100] = 0xE9; m.code[0x101] = 0x22; m.code[0x104] = 0x90;
    run(5, 9);
    CHECK(r.changes == 1 && m.touches == 1 && m.fullReads == 2 && r.learned.size() == 1);
    CHECK(!r.learned.empty() && r.learned[0].rva == 0x1100 && r.learned[0].len == 16);
    CHECK(!t.Watching());
    // 2) the same place again (switch off restores the bytes): caught by the quick check within 0.4 s, no full read
    int full = m.fullReads;
    t.Press("Num1", true, 20);
    m.code[0x100] = 0xCC; m.code[0x101] = 0xCC; m.code[0x104] = 0xCC;
    run(20, 20.4);
    CHECK(r.changes == 2 && m.touches == 2 && m.fullReads == full);
    CHECK(m.lastTouch.size() == 1 && m.lastTouch[0].addr == 0x401100);
    run(20.6, 28.2);  // its 8 s scan still runs once (another place may come), then the watch ends
    CHECK(m.fullReads == full + 1 && !t.Watching());
    // 3) a press that changes no code: two scans (8 s and 18 s), then "no change"
    full = m.fullReads;
    t.Press("Num5", true, 40);
    run(40, 58.2);
    CHECK(r.noChange == 1 && m.fullReads == full + 2 && !t.Watching() && m.touches == 2);
    // 4) very late patch (10 s): missed by the 8 s scan, found by the 18 s one
    t.Press("Num7", true, 60);
    run(60, 69.8);
    m.code[0x900] = 0xE9;
    run(70, 78.2);
    CHECK(r.changes == 3 && m.touches == 3 && r.noChange == 1);
    // refresh switched off: found, not touched
    t.Press("Num4", false, 90);
    m.code[0x1500] = 0x11;
    run(90, 98.2);
    CHECK(r.changes == 4 && m.touches == 3);
    // the report lines name the key and how it was found
    bool known = false, late = false;
    for (auto& l : r.lines) {
        known = known || (l.find("Num1") != std::string::npos && l.find("known place") != std::string::npos);
        late = late || (l.find("Num7") != std::string::npos && l.find("full scan, 18 s") != std::string::npos);
    }
    CHECK(known && late);
}

int main(int argc, char** argv) {
    TestCodeDiff();
    TestCodeTracker();
    TestXml();
    TestCt();
    TestArabic();
    TestSaveRoundTrip();
    // optional: dump visual strings for a rendering check
    if (argc > 2 && strcmp(argv[1], "--dump") == 0) {
        std::ifstream in(argv[2]);
        std::string line;
        while (std::getline(in, line)) printf("%s\n", ArabicVisual(line).c_str());
        return 0;
    }
    if (argc > 2 && strcmp(argv[1], "--ct") == 0) {  // print a table as CT.ENGINE reads it
        std::ifstream in(argv[2], std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        CtTable t;
        std::string err;
        if (!LoadCtFromString(ss.str(), t, err)) { printf("error: %s\n", err.c_str()); return 1; }
        printf("hint=%s values=%d scripts=%d\n", t.processHint.c_str(), t.valueCount, t.scriptCount);
        for (auto& e : t.entries) {
            printf("%*s%s | %s | %s |", e.depth * 2, "", e.description.c_str(), VarTypeName(e.type), e.address.c_str());
            for (auto& o : e.offsets) printf(" %s", o.c_str());
            printf(" | last=%s\n", e.value.c_str());
        }
        return 0;
    }
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
