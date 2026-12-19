#!/usr/bin/env python3
"""Writes TestGame.CT for a built TestGame.exe.

The game keeps its values in a PE section named .ctdata, so the table can use
"TestGame.exe+<offset>" addresses. This script reads that section's address
from the exe and writes a Cheat Engine table that matches it.

usage: make_test_ct.py TestGame.exe TestGame.CT
"""
import struct
import sys


def section_rva(exe_path, name):
    data = open(exe_path, "rb").read()
    if data[:2] != b"MZ":
        raise SystemExit("not a PE file")
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise SystemExit("bad PE signature")
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    opt_size = struct.unpack_from("<H", data, pe + 20)[0]
    sec = pe + 24 + opt_size
    for i in range(nsec):
        off = sec + i * 40
        sname = data[off:off + 8].rstrip(b"\0").decode("ascii", "replace")
        vaddr = struct.unpack_from("<I", data, off + 12)[0]
        if sname == name:
            return vaddr
    raise SystemExit("section %s not found" % name)


def entry(i, desc, vtype, address, offsets=(), value=None, extra=""):
    offs = ""
    if offsets:
        offs = "\n      <Offsets>\n" + "".join("        <Offset>%s</Offset>\n" % o for o in offsets) + "      </Offsets>"
    last = '\n      <LastState Value="%s"/>' % value if value is not None else ""
    return """    <CheatEntry>
      <ID>%d</ID>
      <Description>"%s"</Description>%s
      <VariableType>%s</VariableType>
      <Address>%s</Address>%s%s
    </CheatEntry>
""" % (i, desc, last, vtype, address, offs, extra)


def main():
    exe, out = sys.argv[1], sys.argv[2]
    rva = section_rva(exe, ".ctdata")
    base = "TestGame.exe"

    def a(o):
        return "%s+%X" % (base, rva + o)

    body = ""
    body += entry(0, "Health", "4 Bytes", a(0x0), value=100)
    body += entry(1, "Ammo", "4 Bytes", a(0x4), value=99)
    body += entry(2, "Money", "4 Bytes", a(0x8), value=999999)
    body += entry(3, "Speed", "Float", a(0xC), value=2)
    # a group with a pointer chain: [TestGame.exe+data+10] -> +10 -> +C
    # Cheat Engine lists the LAST offset first.
    body += """    <CheatEntry>
      <ID>4</ID>
      <Description>"Player"</Description>
      <GroupHeader>1</GroupHeader>
      <CheatEntries>
"""
    body += entry(5, "Run speed", "Float", a(0x10), offsets=("C", "10"), value=5)
    body += """      </CheatEntries>
    </CheatEntry>
"""
    body += """    <CheatEntry>
      <ID>6</ID>
      <Description>"God mode (script)"</Description>
      <VariableType>Auto Assembler Script</VariableType>
      <AssemblerScript><![CDATA[[ENABLE]
// scripts are shown but not executed by CT.ENGINE yet
[DISABLE]
]]></AssemblerScript>
    </CheatEntry>
"""
    doc = """<?xml version="1.0" encoding="utf-8"?>
<CheatTable CheatEngineTableVersion="45">
  <CheatEntries>
%s  </CheatEntries>
</CheatTable>
""" % body
    open(out, "w", encoding="utf-8", newline="\r\n").write(doc)
    print("wrote %s (.ctdata at +%X)" % (out, rva))


if __name__ == "__main__":
    main()
