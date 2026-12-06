#!/usr/bin/env python3
"""The video/frame-generation hooks the docs name must exist in the code. No game files needed.

A documented switch with no reader is a promise the player (and the next agent) will trust and the game
will ignore, which is how the frame-generation hook sat documented-but-missing before it landed. This
walks docs/*.md, collects every LARECOMP_* name, and fails for any in the video / frame-generation family
that no runtime/ or tools/ file mentions. Names left over from the earlier codebase are reported as a
count, not a failure: they are a separate cleanup, not this check's subject.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DOCS = sorted((ROOT / "docs").glob("*.md"))
CODE_DIRS = [ROOT / "runtime", ROOT / "tools"]
HOOK = re.compile(r"LARECOMP_[A-Z0-9_]+")
# The family this project's video work owns: frame generation, the two censuses, and the renderer switches
# that sit beside them.
OWNED = re.compile(r"^LARECOMP_(INTERP|HUD_CENSUS|ACTOR_CENSUS|WINDOW_SHOT|VK_FSR|VK_JITTER|VK_ANTILAG"
                   r"|TEST_GPU_CAPS)")


def code_text():
    out = []
    for d in CODE_DIRS:
        for p in d.rglob("*"):
            if p.suffix in {".c", ".h", ".cpp", ".mm", ".m", ".py", ".sh", ".metal"}:
                out.append(p.read_text(encoding="utf-8", errors="replace"))
    return "\n".join(out)


def main():
    code = code_text()
    documented = {}
    for doc in DOCS:
        for name in HOOK.findall(doc.read_text(encoding="utf-8", errors="replace")):
            documented.setdefault(name, []).append(doc.name)
    owned = {n: d for n, d in documented.items() if OWNED.match(n)}
    legacy = sorted(n for n in documented if n not in owned and n not in code)
    missing = sorted(n for n in owned if n not in code)
    for name in missing:
        print(f"FAIL {name}: documented in {', '.join(sorted(set(owned[name])))} but no runtime/ or tools/ "
              f"file mentions it")
    if legacy:
        print(f"note: {len(legacy)} older documented hook(s) have no code either (separate cleanup): "
              f"{', '.join(legacy[:6])}{' ...' if len(legacy) > 6 else ''}")
    if missing:
        print(f"\n{len(missing)} video/frame-generation hook(s) with no code")
        return 1
    print(f"OK: {len(owned)} video/frame-generation hooks documented and present in the code")
    return 0


if __name__ == "__main__":
    sys.exit(main())
