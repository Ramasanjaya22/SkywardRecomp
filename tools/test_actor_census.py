#!/usr/bin/env python3
"""Compile and run the pure-C dynamic-object draw census classifier test (no GPU, no game files)."""
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
binary = ROOT / "build" / "test_actor_census"
binary.parent.mkdir(exist_ok=True)

r = subprocess.run(
    ["cc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Iruntime",
     "runtime/nvn/vulkan/actor_census.c", "tools/test_actor_census.c", "-o", str(binary), "-lm"],
    cwd=ROOT, capture_output=True, text=True)
if r.returncode:
    sys.stdout.write(r.stdout)
    sys.stderr.write(r.stderr)
    sys.exit(r.returncode)
r = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
sys.stdout.write(r.stdout)
sys.stderr.write(r.stderr)
sys.exit(r.returncode)
