"""Mouse prompt map (runtime/prompt_mouse.h); header only, no SDL."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / ('prompt-mouse-test.exe' if os.name == 'nt' else 'prompt-mouse-test')
    subprocess.run(shlex.split(os.environ.get('CC', 'clang')) + ['-std=gnu11', '-Wall', '-Werror', 'tools/test_prompt_mouse.c',
                                                                  '-o', str(exe)], cwd=ROOT, check=True)
    subprocess.run([str(exe)], check=True)
