"""The fatal path's watchdog (runtime/fatal_timeout.c, issue #19): armed for 1 s, a process that then blocks for 30 s
- a modal crash dialog that cannot be dismissed - must be ended by the OS within a few seconds, not just at some point.
Game-free: links runtime/fatal_timeout.c alone."""
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parent.parent

# The watchdog's own kill only: SIGALRM (returncode -14) on POSIX, TerminateProcess(..., 3) on Windows.
KILL_CODES = {3, -14, 128 + 14}
ARMED_SECS = 1
MAX_SECS = 5  # (wide: the alarm fires at ARMED_SECS on a loaded runner; anything past this is not the watchdog)


def test_fatal_timeout():
    if not shutil.which("clang"):
        print("fatal timeout: SKIP clang not found on PATH (MSYS2 UCRT64)")
        return
    with tempfile.TemporaryDirectory() as directory:
        exe = Path(directory) / ("fatal-timeout-test.exe" if os.name == "nt" else "fatal-timeout-test")
        subprocess.run(
            shlex.split(os.environ.get("CC", "clang")) +
            ["-std=gnu11", "-Wall", "-I.", "-x", "c", "tools/test_fatal_timeout.c", "runtime/fatal_timeout.c",
             "-o", str(exe)],
            cwd=ROOT, check=True,
        )
        env = dict(os.environ)
        env.pop("LARECOMP_FATAL_DIALOG_SECS", None)  # (the C check arms 1 s itself)
        start = time.monotonic()
        try:
            run = subprocess.run([str(exe)], capture_output=True, text=True, env=env, timeout=MAX_SECS * 2)
        except subprocess.TimeoutExpired:
            raise AssertionError(f"fatal timeout: still blocked after {MAX_SECS * 2} s, the watchdog did not fire")
        elapsed = time.monotonic() - start
        print(run.stderr + run.stdout, end="")
        assert run.returncode in KILL_CODES, f"fatal timeout: ended with {run.returncode}, not the watchdog's kill"
        assert elapsed < MAX_SECS, f"fatal timeout: ended after {elapsed:.1f} s, armed for {ARMED_SECS} s"
        print(f"fatal timeout: ok (status {run.returncode}, ended after {elapsed:.2f} s)")


if __name__ == "__main__":
    test_fatal_timeout()
