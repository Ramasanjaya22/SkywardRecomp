#!/usr/bin/env python3
"""Compile and run the present slot scheduler (runtime/nvn/vulkan/present_slots.h): N window images per game frame,
slots cycled in order, a stale slot dropped, and zero slots / overflow answered with a reason instead of a wait."""
import os
from pathlib import Path
import shlex
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
exe = ROOT / "build" / ("test_present_slots.exe" if os.name == "nt" else "test_present_slots")
exe.parent.mkdir(exist_ok=True)
r = subprocess.run(shlex.split(os.environ.get("CC", "cc")) +
                   ["-std=gnu11", "-O1", "-Wall", "-Wextra", "-Iruntime", "tools/test_present_slots.c",
                    "-o", str(exe)],
                   cwd=ROOT, capture_output=True, text=True)
sys.stdout.write(r.stdout)
sys.stderr.write(r.stderr)
if r.returncode:
    sys.exit(r.returncode)
r = subprocess.run([str(exe)], cwd=ROOT, capture_output=True, text=True)
sys.stdout.write(r.stdout)
sys.stderr.write(r.stderr)
sys.exit(r.returncode)
