#!/usr/bin/env python3
"""SS's game scene signal (runtime/hle/game_scene.h): game_in_play() is true while the game's scene object exists. No game
files, no GPU."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / ('scene-test.exe' if os.name == 'nt' else 'scene-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) + ['-std=gnu11', '-Wall', '-Wextra', '-Iruntime',
                   'tools/test_game_scene.c', '-o', str(exe)], cwd=ROOT, check=True)
    r = subprocess.run([str(exe)], capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout, r.stderr)
    print(r.stdout.strip())
