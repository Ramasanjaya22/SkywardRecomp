#!/usr/bin/env python3
"""The frame-generation scheduler's pure rules (runtime/nvn/vulkan/framegen_sched.h), without a GPU: Off makes no
frames, Fixed(3) makes two per real frame, the maker's cap and the image budget clamp with their reason, Auto
degrades to Off without refresh headroom, the idle release is at exactly 120 presents, a made frame is never planned
without its real frame, and a mode / scanout / re-present / dynamic-resolution transition records none. No game files
are used (plan todo 10)."""
import os
import shlex
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
binary = ROOT / "build" / ("test_framegen_sched.exe" if os.name == "nt" else "test_framegen_sched")
binary.parent.mkdir(exist_ok=True)
r = subprocess.run(
    shlex.split(os.environ.get("CC", "cc"))
    + ["-std=gnu11", "-O1", "-Wall", "-Wextra", "-DFRAMEGEN_SCHED_PURE_ONLY", "-Iruntime",
       "tools/test_framegen_sched.c", "-o", str(binary)],
    cwd=ROOT, capture_output=True, text=True)
sys.stdout.write(r.stdout)
sys.stderr.write(r.stderr)
if r.returncode:
    sys.exit(r.returncode)
r = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
sys.stdout.write(r.stdout)
sys.stderr.write(r.stderr)
if r.returncode:
    sys.exit(r.returncode)
if "test_framegen_sched: OK" not in r.stdout:
    print("test_framegen_sched: the harness printed no OK line")
    sys.exit(1)
