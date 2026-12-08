#!/usr/bin/env python3
"""Build commands the docs name must exist. No game files needed.

The build docs are the instructions a new contributor (or agent) follows first; a `make <target>` or
`tools/<script>` they name that no longer exists sends them down a dead path. This walks the build docs,
collects make targets from backticked commands and command lines, and tools/ paths from anywhere, and
fails for any that the Makefile or the tree does not have (the docs-hooks test's sibling for build prose).
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DOCS = [ROOT / n for n in ("README.md", "CONTRIBUTING.md")] + sorted((ROOT / "docs").glob("*.md"))
BACKTICK = re.compile(r"`([^`]*)`")
TOOLS_PATH = re.compile(r"tools/([A-Za-z0-9_./-]+)")
# `make` counts only in command position: first token, or after VAR=val / sudo / time / env / '(' — in a
# package list ("apt install make pkg-config") it is a noun, not the command.
PREFIX = {"sudo", "time", "env", "("}


def make_targets_named(cmd):
    out = []
    for line in cmd.splitlines():
        toks = line.split()
        for i, tok in enumerate(toks):
            if tok != "make" or i + 1 >= len(toks):
                continue
            if all(t in PREFIX or re.match(r"[A-Za-z_][A-Za-z0-9_]*=", t) for t in toks[:i]):
                t = toks[i + 1]
                if re.fullmatch(r"[A-Za-z0-9_][A-Za-z0-9_.-]*", t):
                    out.append(t)
    return out


def make_targets():
    text = (ROOT / "Makefile").read_text(encoding="utf-8", errors="replace")
    return set(re.findall(r"^([A-Za-z0-9_.-]+):", text, re.M))


def main():
    targets = make_targets()
    failed = 0
    for doc in DOCS:
        if not doc.exists():
            continue
        text = doc.read_text(encoding="utf-8", errors="replace")
        cmds = [m.group(1) for m in BACKTICK.finditer(text)]
        cmds += [ln.strip() for ln in text.splitlines() if ln.strip().startswith("make ")]
        for cmd in cmds:
            for t in make_targets_named(cmd):
                if t not in targets:
                    print(f"FAIL: {doc.relative_to(ROOT)}: make {t} is not a Makefile target")
                    failed += 1
        for m in TOOLS_PATH.finditer(text):
            rel = "tools/" + m.group(1).rstrip(".")
            if rel == "tools/venv" or rel.startswith("tools/venv/"):
                continue  # (created by `make tools-venv`, as the docs themselves say)
            if not (ROOT / rel).exists():
                print(f"FAIL: {doc.relative_to(ROOT)}: {rel} does not exist")
                failed += 1
    print(f"test_docs_build: {failed} failed" if failed else "test_docs_build: all documented build commands exist")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
