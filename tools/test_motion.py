"""Motion mapping (runtime/motion.h, SKY-64): gyro swing direction, stick values, resting bias. Game-free."""
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent


def test_motion_mapping():
    if not shutil.which("clang"):
        print("motion mapping: SKIP clang not found on PATH (MSYS2 UCRT64)")
        return
    with tempfile.TemporaryDirectory() as directory:
        exe = Path(directory) / ("motion-test.exe" if os.name == "nt" else "motion-test")
        subprocess.run(
            shlex.split(os.environ.get("CC", "clang")) +
            ["-std=gnu11", "-I.", "-x", "c", "tools/test_motion.c", "-lm", "-o", str(exe)],
            cwd=ROOT, check=True,
        )
        run = subprocess.run([str(exe)], capture_output=True, text=True)
        print(run.stderr + run.stdout, end="")
        assert run.returncode == 0 and "motion mapping: ok" in run.stdout


if __name__ == "__main__":
    test_motion_mapping()
