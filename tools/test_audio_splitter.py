"""Splitter routing (#29): a stereo voice through its splitter's own destinations stays left/right. Game-free."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
sdl = subprocess.run(['pkg-config', '--cflags', '--libs-only-L', 'sdl3'],
                     capture_output=True, text=True, check=True).stdout.split()
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / ('audio-splitter-test.exe' if os.name == 'nt' else 'audio-splitter-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                   ['-std=gnu11', '-O1', 'tools/test_audio_splitter.c'] + sdl + ['-lSDL3', '-lm'] +
                   ([] if os.name == 'nt' else ['-pthread']) + ['-o', str(exe)], cwd=ROOT, check=True)
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    print(run.stderr + run.stdout, end='')
    assert run.returncode == 0 and 'splitter routing' in run.stdout, 'audio splitter test failed'
