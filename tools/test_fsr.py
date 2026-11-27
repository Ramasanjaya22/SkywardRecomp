#!/usr/bin/env python3
"""Compile and run the pure-C FSR availability/version test (no DLLs or game files)."""
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
binary = ROOT / "build" / "test_fsr"
binary.parent.mkdir(exist_ok=True)

r = subprocess.run(
    ["cc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Iruntime",
     "runtime/nvn/vulkan/fsr_why.c", "tools/test_fsr.c", "-lm", "-o", str(binary)],
    cwd=ROOT, capture_output=True, text=True)
if r.returncode:
    sys.stdout.write(r.stdout)
    sys.stderr.write(r.stderr)
    sys.exit(r.returncode)

r = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
sys.stdout.write(r.stdout)
sys.stderr.write(r.stderr)
sys.exit(r.returncode)
