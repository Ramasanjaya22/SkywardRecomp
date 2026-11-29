"""Stick deadzone math (runtime/stick.h, #25): calibrated centre, radial deadzone, rescale and range cap. Game-free."""
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent


def test_stick_deadzone():
    if not shutil.which("clang"):
        print("stick deadzone: SKIP clang not found on PATH (MSYS2 UCRT64)")
        return
    with tempfile.TemporaryDirectory() as directory:
        exe = Path(directory) / ("stick-test.exe" if os.name == "nt" else "stick-test")
        subprocess.run(
            shlex.split(os.environ.get("CC", "clang")) +
            ["-std=gnu11", "-I.", "-x", "c", "tools/test_stick.c", "-lm", "-o", str(exe)],
            cwd=ROOT, check=True,
        )
        run = subprocess.run([str(exe)], capture_output=True, text=True)
        print(run.stderr + run.stdout, end="")
        assert run.returncode == 0 and "stick deadzone: ok" in run.stdout


if __name__ == "__main__":
    test_stick_deadzone()
