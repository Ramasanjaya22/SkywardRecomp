#!/usr/bin/env python3
# Issue #48: the DSU (Cemuhook) packet parser and CRC32 (runtime/hle/dsu_client.h). Builds and runs the headless C test
# (tools/test_dsu_client.c) with no SDL and no game files.
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))


def find_clang():
    for cand in (shutil.which("clang"), "C:/msys64/ucrt64/bin/clang.exe"):
        if cand and os.path.exists(cand):
            return cand
    return None


def main():
    clang = find_clang()
    if not clang:
        print("SKIP: clang not found")
        return 0
    out = os.path.join(tempfile.mkdtemp(prefix="dsu_"), "test_dsu_client" + (".exe" if os.name == "nt" else ""))
    src = os.path.join(ROOT, "tools", "test_dsu_client.c")
    build = subprocess.run([clang, "-std=gnu11", "-Wall", "-Wextra", "-I", os.path.join(ROOT, "runtime"), src, "-o", out],
                           capture_output=True, text=True)
    if build.returncode != 0:
        sys.stdout.write(build.stdout + build.stderr)
        print("FAIL: build")
        return 1
    run = subprocess.run([out], capture_output=True, text=True)
    sys.stdout.write(run.stdout + run.stderr)
    if run.returncode != 0:
        print(f"FAIL: test exit {run.returncode}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
