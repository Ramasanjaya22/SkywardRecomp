"""The SS HD cheat helpers (runtime/hle/ss_cheats.h); no game files are used."""
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
if not shutil.which("clang") and "CC" not in os.environ:
    print("ss_cheats: SKIP clang not found on PATH (MSYS2 UCRT64)")
else:
    with tempfile.TemporaryDirectory() as directory:
        exe = Path(directory) / ("ss-cheats-test.exe" if os.name == "nt" else "ss-cheats-test")
        subprocess.run(shlex.split(os.environ.get("CC", "clang")) +
                       ["-std=gnu11", "-Wall", "-Iruntime", "tools/test_ss_cheats.c", "-lm", "-o", str(exe)],
                       cwd=ROOT, check=True)
        subprocess.run([str(exe)], check=True)
