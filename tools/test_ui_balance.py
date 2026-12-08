"""ImGui style/state push-pop balance per runtime/ui page.

An unbalanced PushStyleColor / PushID / BeginChild silently corrupts the next
frame or crashes, and only manual QA would catch it. This scans every page and
fails on a mismatch.
Run: python tools/test_ui_balance.py
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

# option_rows.mm opens its child in one helper and closes it in another.
ALLOWLIST = {"option_rows.mm"}


def audit(path: Path):
    text = re.sub(r"//[^\n]*", "", path.read_text(encoding="utf-8", errors="replace"))

    def count(pattern: str) -> int:
        return len(re.findall(pattern, text))

    def pop_sum(pattern: str) -> int:
        total = 0
        for m in re.finditer(pattern + r"\(\s*(\d+)?\s*\)", text):
            total += int(m.group(1)) if m.group(1) else 1
        return total

    pairs = {
        "PushStyleColor": (count(r"ImGui::PushStyleColor\("), pop_sum("ImGui::PopStyleColor")),
        "PushStyleVar": (count(r"ImGui::PushStyleVar\("), pop_sum("ImGui::PopStyleVar")),
        "PushID": (count(r"ImGui::PushID\("), count(r"ImGui::PopID\(")),
        "BeginChild": (count(r"ImGui::BeginChild\("), count(r"ImGui::EndChild\(")),
        "BeginDisabled": (count(r"ImGui::BeginDisabled\("), count(r"ImGui::EndDisabled\(")),
        "BeginCombo": (count(r"ImGui::BeginCombo\("), count(r"ImGui::EndCombo\(")),
        "BeginTooltip": (count(r"ImGui::BeginTooltip\("), count(r"ImGui::EndTooltip\(")),
        "BeginPopupModal": (count(r"ImGui::BeginPopupModal\("), count(r"ImGui::EndPopup\(")),
        "ClipRect": (count(r"->PushClipRect\("), count(r"->PopClipRect\(")),
        "Indent": (count(r"ImGui::Indent\("), count(r"ImGui::Unindent\(")),
    }
    return {name: v for name, v in pairs.items() if v[0] != v[1]}


def main() -> None:
    bad = 0
    for page in sorted((ROOT / "runtime" / "ui").glob("*.mm")):
        if page.name in ALLOWLIST:
            continue
        mismatches = audit(page)
        for name, (push, pop) in mismatches.items():
            print(f"FAIL {page.name}: {name} push={push} pop={pop}")
            bad += 1
    if bad:
        sys.exit(1)
    print("ui balance: every page pushes and pops its ImGui state evenly")


if __name__ == "__main__":
    main()
