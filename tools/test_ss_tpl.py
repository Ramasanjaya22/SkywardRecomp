"""SS layout archives (runtime/nvn/ss_tpl.h): U8 walk and TPL decode; header only, no SDL."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / ('ss-tpl-test.exe' if os.name == 'nt' else 'ss-tpl-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) + ['-std=gnu11', '-Wall', '-Werror', 'tools/test_ss_tpl.c',
                                                                  '-o', str(exe)], cwd=ROOT, check=True)
    subprocess.run([str(exe)], check=True)
