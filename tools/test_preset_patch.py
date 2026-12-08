"""Preset patcher check: comments, unknown keys and CRLF survive a save.
Builds tools/test_preset_patch.cpp, which includes runtime/ui/preset_patch.h.
Run: python tools/test_preset_patch.py (Windows: MSYS2 UCRT64 bash with /ucrt64/bin on PATH)."""

import os
import shlex
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]


def build(work: Path) -> Path:
    exe = work / ("preset_patch_probe.exe" if os.name == "nt" else "preset_patch_probe")
    cxx = shlex.split(os.environ.get("CXX") or os.environ.get("CC") or "clang++")
    subprocess.run(
        [*cxx, "-std=c++17", "-O1", "-Iruntime", "tools/test_preset_patch.cpp", "-o", str(exe)],
        cwd=root,
        check=True,
    )
    return exe


def main() -> None:
    with tempfile.TemporaryDirectory() as td:
        exe = build(Path(td))
        subprocess.run([str(exe)], cwd=root, check=True)


if __name__ == "__main__":
    main()
