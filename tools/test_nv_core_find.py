#!/usr/bin/env python3
# Issue #34: NGX core lookup beyond System32 (DriverStore, registry FullPath). Windows only; builds and runs the headless
# C test (tools/test_nv_core_find.c) against runtime/hle/nv_core_find.h in a temp folder tree.
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))


def main():
    clang = shutil.which("clang") or "C:/msys64/ucrt64/bin/clang.exe"
    if os.name != "nt" or not os.path.exists(clang):
        print("SKIP: Windows with clang only")
        return 0
    work = tempfile.mkdtemp(prefix="nvcore_")
    exe = os.path.join(work, "test_nv_core_find.exe")
    build = subprocess.run([clang, "-std=gnu11", "-Wall", "-Wextra", "-I", os.path.join(ROOT, "runtime"),
                            os.path.join(ROOT, "tools", "test_nv_core_find.c"), "-o", exe], capture_output=True, text=True)
    if build.returncode != 0:
        sys.stdout.write(build.stdout + build.stderr)
        print("FAIL: build")
        return 1
    run = subprocess.run([exe, os.path.join(work, "store")], capture_output=True, text=True)
    sys.stdout.write(run.stdout + run.stderr)
    shutil.rmtree(work, ignore_errors=True)
    return 1 if run.returncode else 0


if __name__ == "__main__":
    sys.exit(main())
