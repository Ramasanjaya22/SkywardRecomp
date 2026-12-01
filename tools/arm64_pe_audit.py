#!/usr/bin/env python3
"""Audit every .exe/.dll in a package by PE header, not by name or folder.

Usage: python3 tools/arm64_pe_audit.py <package-dir> [--report OUT.txt] [--allow LIST.json]

Exit codes: 0 all binaries allowed, 1 a binary failed, 2 bad arguments.
Allow list is a JSON array of relative paths (forward slashes). Only use it for a
binary that is intentionally x64 and documented as running under ARM64 emulation.
ARM64EC is never allowed implicitly.
"""
import argparse
import json
import os
import struct
import sys

MACHINES = {
    0x014c: "x86",
    0x01c0: "ARM",
    0x01c4: "ARMNT",
    0x0200: "IA64",
    0x8664: "x64",
    0xaa64: "ARM64",
    0xa641: "ARM64EC",
    0xa64e: "ARM64X",
}


def pe_machine(path):
    try:
        with open(path, "rb") as f:
            dos = f.read(64)
            if len(dos) < 64 or dos[:2] != b"MZ":
                return "invalid", "no MZ"
            off = struct.unpack_from("<I", dos, 0x3c)[0]
            if off <= 0 or off > 1 << 24:
                return "invalid", "bad e_lfanew"
            f.seek(off)
            head = f.read(26)
            if len(head) < 26 or head[:4] != b"PE\0\0":
                return "invalid", "no PE signature"
            machine = struct.unpack_from("<H", head, 4)[0]
            magic = struct.unpack_from("<H", head, 24)[0]
            if magic == 0x10b:
                bits = "PE32"
            elif magic == 0x20b:
                bits = "PE32+"
            else:
                return "invalid", "bad optional magic %#x" % magic
            return MACHINES.get(machine, "unknown"), "%s machine=0x%04x" % (bits, machine)
    except OSError as e:
        return "invalid", str(e)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("package", nargs="?")
    ap.add_argument("--file", help="audit a single executable/DLL")
    ap.add_argument("--report")
    ap.add_argument("--allow")
    a = ap.parse_args()
    if a.file:
        kind, detail = pe_machine(a.file)
        print("ARM64 FILE AUDIT: %s -> %s (%s)" % (a.file, kind, detail))
        return 0 if kind == "ARM64" else 1
    if not a.package or not os.path.isdir(a.package):
        print("ARM64 PACKAGE AUDIT FAIL: not a directory: %s" % a.package)
        return 2
    allow = set()
    if a.allow:
        with open(a.allow, encoding="utf-8") as f:
            allow = set(json.load(f))

    groups = {}
    failures = []
    total = 0
    for root, dirs, files in os.walk(a.package):
        dirs.sort()
        for name in sorted(files):
            if not name.lower().endswith((".exe", ".dll")):
                continue
            total += 1
            full = os.path.join(root, name)
            rel = os.path.relpath(full, a.package).replace("\\", "/")
            kind, detail = pe_machine(full)
            groups.setdefault(kind, []).append("%s (%s)" % (rel, detail))
            if kind != "ARM64" and rel not in allow:
                failures.append((rel, kind, detail, rel in allow))

    lines = ["ARM64 PACKAGE ARCHITECTURE AUDIT", ""]
    for kind in sorted(groups):
        lines.append("%s:" % kind)
        lines.extend("  " + x for x in groups[kind])
        lines.append("")
    lines.append("TOTAL: %d" % total)
    if failures:
        lines.append("FAIL:")
        for rel, kind, detail, allowed in failures:
            lines.append("  %s -> %s (%s)%s" % (rel, kind, detail, " [allowed]" if allowed else ""))
    text = "\n".join(lines) + "\n"
    print(text, end="")
    if a.report:
        with open(a.report, "w", encoding="utf-8") as f:
            f.write(text)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
