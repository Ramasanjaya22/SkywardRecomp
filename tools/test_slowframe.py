"""Slow-frame log (runtime/nvn/slowframe.c): load-window frames are only counted unless LARECOMP_SLOW_FRAME_LOADS=1."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / ('slowframe-test.exe' if os.name == 'nt' else 'slowframe-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) +
                   ['-std=gnu11', '-D_FILE_OFFSET_BITS=64', '-Iruntime', '-Iruntime/nvn', 'tools/test_slowframe.c',
                    'runtime/nvn/slowframe.c', '-o', str(exe)], cwd=ROOT, check=True)

    def lines(mode):
        run = subprocess.run([str(exe), *mode], capture_output=True, text=True)
        assert run.returncode == 0, run.stderr
        return [l for l in (run.stderr + run.stdout).splitlines() if l.startswith('[slow] frame')]

    default = lines([])
    assert len(default) == 1 and 'Dungeon' in default[0] and '(load)' not in default[0], default  # the load frame is only counted
    loads = lines(['loads'])
    assert len(loads) == 2, loads
    assert '(load)' in loads[0] and 'Dungeon' in loads[0] and '(load)' not in loads[1], loads  # the load frame, then the play frame
    print('slowframe: load-window frames are logged only with LARECOMP_SLOW_FRAME_LOADS=1')
