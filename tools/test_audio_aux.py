"""Aux effect (AuxiliaryBuffer, type 2): send/return rings, wrap, disabled pass-through, parameter validation.
Fake rings in the guest window; no device and no game files. Runs again with LARECOMP_AUDIO_NO_AUX=1 (A/B switch)."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
sdl = subprocess.run(['pkg-config', '--cflags', '--libs-only-L', 'sdl3'],
                     capture_output=True, text=True, check=True).stdout.split()
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / ('audio-aux-test.exe' if os.name == 'nt' else 'audio-aux-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                   ['-std=gnu11', '-O1', 'tools/test_audio_aux.c'] + sdl + ['-lSDL3', '-lm'] +
                   ([] if os.name == 'nt' else ['-pthread']) + ['-o', str(exe)], cwd=ROOT, check=True)
    for extra_env, want in (({}, 'send/return rings'), ({'LARECOMP_AUDIO_NO_AUX': '1'}, 'NO_AUX leaves rings')):
        run = subprocess.run([str(exe)], capture_output=True, text=True, env=dict(os.environ, **extra_env))
        print(run.stderr + run.stdout, end='')
        assert run.returncode == 0 and want in run.stdout, 'audio aux test failed'
