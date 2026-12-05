#!/usr/bin/env python3
"""Compile and run the pure-C capability table test (no GPU, no game files, no Vulkan).

Two builds: this host's, and one with __APPLE__ defined, which exercises the macOS gate (Vulkan-only engine ids clamp
to MetalFX) on a machine whose compiler is not macOS."""
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
build = ROOT / "build"
build.mkdir(exist_ok=True)

SRC = ["-std=gnu11", "-O1", "-Wall", "-Wextra", "-Iruntime",
       "runtime/nvn/gpu_caps.c", "tools/test_gpu_caps.c"]


def run(args):
    r = subprocess.run(args, cwd=ROOT, capture_output=True, text=True)
    if r.stdout:
        sys.stdout.write(r.stdout)
    if r.stderr:
        sys.stderr.write(r.stderr)
    return r.returncode


def build_and_run(name, extra):
    binary = build / name
    rc = run(["cc", *SRC, *extra, "-o", str(binary)])
    if rc:
        return rc
    return run([str(binary)])


rc = build_and_run("test_gpu_caps", [])
if rc:
    sys.exit(rc)
if sys.platform != "darwin":  # the host build already has the gate on macOS
    rc = build_and_run("test_gpu_caps_macos", ["-D__APPLE__"])
sys.exit(rc)
