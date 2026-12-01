"""Launcher UI tokens (docs/superpowers/specs/2026-12-01-launcher-visual-overhaul-design.md): every colour comes
from runtime/ui/palette.h, the effects are gone, the type scale is fixed, and the text is readable over the worst
background the Home screen can put behind it. No game files."""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
UI = ROOT / "runtime/ui"
PAL = (UI / "palette.h").read_text(encoding="utf-8")

problems = []


def fail(where, why):
    problems.append(f"{where}: {why}")


def pal_rgb(name):
    m = re.search(r"#define\s+" + name + r"\s+IM_COL32\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)", PAL)
    if not m:
        fail("palette.h", f"{name} is not an IM_COL32 token")
        return None
    return tuple(int(x) for x in m.groups())


def pal_rgba(name):
    m = re.search(r"#define\s+" + name + r"\s+ImVec4\(\s*([\d.]+)f?\s*,\s*([\d.]+)f?\s*,\s*([\d.]+)f?\s*,"
                  r"\s*([\d.]+)f?\s*\)", PAL)
    if not m:
        fail("palette.h", f"{name} is not an ImVec4 token")
        return None
    r, g, b, a = (float(x) for x in m.groups())
    return (r * 255, g * 255, b * 255, a)


def lum(rgb):
    def ch(c):
        c /= 255.0
        return c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4
    return 0.2126 * ch(rgb[0]) + 0.7152 * ch(rgb[1]) + 0.0722 * ch(rgb[2])


def contrast(a, b):
    la, lb = lum(a), lum(b)
    return (max(la, lb) + 0.05) / (min(la, lb) + 0.05)


def over(fg_rgba, bg_rgb):
    a = fg_rgba[3]
    return tuple(a * fg_rgba[i] + (1 - a) * bg_rgb[i] for i in range(3))


# 1. Effects and draw-time font scaling are gone.
for path in sorted(UI.glob("*.mm")):
    text = path.read_text(encoding="utf-8")
    rel = path.relative_to(ROOT).as_posix()
    for i, line in enumerate(text.splitlines(), 1):
        for dead in ("text_fx", "sparkle", "SetWindowFontScale"):
            if dead in line:
                fail(f"{rel}:{i}", f"{dead} must not exist")
        m = re.search(r"FontGlobalScale\s*=\s*([^;]+);", line)
        if m and m.group(1).strip() not in ("s", "scale", "s * 0.5f"):
            fail(f"{rel}:{i}", f'FontGlobalScale = {m.group(1).strip()!r} (allowed: s, scale, s * 0.5f)')

# 2. No numeric colour literal outside palette.h.
for path in sorted(UI.glob("*.mm")):
    for i, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if re.search(r"\bIM_COL32\(\s*\d", line) or re.search(r"\bImVec4\(\s*[\d.]", line):
            fail(f"{path.relative_to(ROOT).as_posix()}:{i}", "colour literal; use a palette.h token (PAL_*)")

# 3. The type scale exists and matches the contract (launcher atlas / 0.75, shell atlas).
LAUNCHER = (UI / "launcher.mm").read_text(encoding="utf-8")
MENU = (UI / "menu.mm").read_text(encoding="utf-8")
for name, text, want in (("launcher.mm", LAUNCHER, ("34", "51", "69", "101", "160")),
                         ("menu.mm", MENU, ("26", "38", "52"))):
    sizes = re.findall(r"AddFontFromFileTTF\([^,]+, (\d+(?:\.\d+)?)", text)
    for w in want:
        if w not in sizes:
            fail(name, f"type scale size {w} px missing from the font atlas (found {sorted(set(sizes))})")

# 4. Contrast of the text tokens over the worst background each is used on.
bright = (0xE6, 0xF0, 0xFF)
panel = pal_rgba("PAL_PANEL_V4")
home = pal_rgba("PAL_PANEL_HOME_V4")
if panel and home:
    bg_panel, bg_home = over(panel, bright), over(home, bright)
    for name, want in (("PAL_TEXT", 4.5), ("PAL_TEXT2", 4.5), ("PAL_DIM", 4.5)):
        rgb = pal_rgb(name)
        if not rgb:
            continue
        for where, bg in (("panel", bg_panel), ("home card", bg_home)):
            r = contrast(rgb, bg)
            if r < want:
                fail("palette.h", f"{name} on the {where} over bright art is {r:.1f}:1 (needs {want}:1)")

# 5. The bottom scrim covers the corner text.
m = re.search(r"kBottomScrim\[\]\[2\]\s*=\s*\{", LAUNCHER)
if not m:
    fail("launcher.mm", "no kBottomScrim table: corner text sits on bare artwork")
else:
    tail = LAUNCHER[m.end():m.end() + 300]
    stops = [(float(a), float(b)) for a, b in re.findall(r"\{\s*([\d.]+)f?\s*,\s*([\d.]+)f?\s*\}", tail)]
    if not stops:
        fail("launcher.mm", "kBottomScrim is empty")
    else:
        if any(stops[i][1] > stops[i + 1][1] for i in range(len(stops) - 1)):
            fail("launcher.mm", f"kBottomScrim stops are not monotonic: {stops}")
        if stops[-1][1] < 0.70:
            fail("launcher.mm", f"kBottomScrim ends at {stops[-1][1]:.2f} (needs >= 0.70)")
        else:
            bg = over((0, 0, 0, stops[-1][1]), bright)
            rgb = pal_rgb("PAL_TEXT2")
            if rgb and contrast(rgb, bg) < 4.5:
                fail("launcher.mm", f"corner text over the scrim is {contrast(rgb, bg):.1f}:1 (needs 4.5:1)")

if problems:
    print("\n".join(problems))
    print(f"\n{len(problems)} problem(s)")
    sys.exit(1)
print("OK: palette, effects, type scale, contrast and scrim")
