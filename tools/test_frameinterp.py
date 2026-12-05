"""The FSR 3.1 frame interpolation schedule, without a GPU; no game files or Vulkan device are used.

Compiles runtime/nvn/vulkan/frameinterp.c with FRAMEINTERP_SCHED_ONLY (the pure dispatch-order function and the camera
derivation) together with tools/test_frameinterp.c, which asserts the seventeen passes in AMD's order, a single made
frame's golden dispatch record and hash, content-sized extents, the made-frame repeats, and zero dispatches on reset.
"""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / ('frameinterp-test.exe' if os.name == 'nt' else 'frameinterp-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                   ['-std=gnu11', '-DFRAMEINTERP_SCHED_ONLY', '-Wall', '-Wextra',
                    'runtime/nvn/vulkan/frameinterp.c', 'tools/test_frameinterp.c',
                    '-o', str(exe), '-lm'],
                   cwd=ROOT, check=True)
    result = subprocess.run([str(exe)], cwd=ROOT, capture_output=True, text=True)
    print(result.stdout, end='')
    print(result.stderr, end='')
    assert result.returncode == 0, f'test_frameinterp exited {result.returncode}'
    # The harness says nothing if a check were skipped: the OK line is the one only a full run prints.
    assert 'test_frameinterp: OK' in result.stdout, result.stdout
    assert '17 passes' in result.stdout, result.stdout
    assert 'reset 0' in result.stdout, result.stdout
