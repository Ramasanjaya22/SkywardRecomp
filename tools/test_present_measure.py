#!/usr/bin/env python3
"""Compile and run the LARECOMP_INTERP=measure present-count decision (runtime/nvn/vulkan/interp_measure.h):
a fixed 60 Hz display gets two presents per game frame; a zero or absurd refresh gets one and a reason."""
import os
from pathlib import Path
import shlex
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
exe = ROOT / "build" / ("test_present_measure.exe" if os.name == "nt" else "test_present_measure")
exe.parent.mkdir(exist_ok=True)
r = subprocess.run(shlex.split(os.environ.get("CC", "cc")) +
                   ["-std=gnu11", "-O1", "-Wall", "-Wextra", "-Iruntime", "tools/test_present_measure.c",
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
