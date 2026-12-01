"""audren sink downmix math (runtime/audio_downmix.h, #29): the per-input-count fold, mono on both ears, quad
surrounds, 5.1 centre / LFE / surrounds, and the clamp. Game-free."""
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent


def test_audio_downmix():
    if not shutil.which("clang"):
        print("audio downmix: SKIP clang not found on PATH (MSYS2 UCRT64)")
        return
    with tempfile.TemporaryDirectory() as directory:
        exe = Path(directory) / ("audio-downmix-test.exe" if os.name == "nt" else "audio-downmix-test")
        subprocess.run(
            shlex.split(os.environ.get("CC", "clang")) +
            ["-std=gnu11", "-I.", "-x", "c", "tools/test_audio_downmix.c", "-lm", "-o", str(exe)],
            cwd=ROOT, check=True,
        )
        run = subprocess.run([str(exe)], capture_output=True, text=True)
        print(run.stderr + run.stdout, end="")
        assert run.returncode == 0 and "audio downmix: ok" in run.stdout


if __name__ == "__main__":
    test_audio_downmix()
