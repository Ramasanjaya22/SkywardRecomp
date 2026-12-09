#!/usr/bin/env python3
"""The NGX crash guard (runtime/nvn/vulkan/dlss_guard.h): a note written around each NGX call, so a start that finds one
left behind keeps NVIDIA's NGX off instead of crashing the same way again. No GPU, no NVIDIA files, no game files."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    directory = Path(directory)
    exe = directory / ('guard-test.exe' if os.name == 'nt' else 'guard-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) + ['-std=gnu11', '-Wall', '-Wextra', '-Iruntime',
                   'tools/test_dlss_guard.c', '-o', str(exe)], cwd=ROOT, check=True)
    scratch = directory / 'data'
    scratch.mkdir()
    r = subprocess.run([str(exe), str(scratch)], capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout, r.stderr)
    print(r.stdout.strip())
