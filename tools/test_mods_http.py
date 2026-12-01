"""HTTPS transport (runtime/mods/mods_http.h): HTTPS-only, size cap, cancel, and (opt-in) a real GET.
Run: python tools/test_mods_http.py; set LARECOMP_MODS_LIVE=1 to include the network GET."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
windows = os.name == 'nt'


def main():
    with tempfile.TemporaryDirectory(prefix='mods-http-') as tmp:
        exe = Path(tmp) / ('mods_http_probe.exe' if windows else 'mods_http_probe')
        cmd = [*shlex.split(os.environ.get('CC', 'clang')), '-std=gnu11', '-O1', '-Iruntime',
               'tools/test_mods_http.c', 'runtime/mods/mods_http.c']
        cmd += ['-lwinhttp'] if windows else ['-lcurl']
        subprocess.run([*cmd, '-o', str(exe)], cwd=root, check=True)
        env = dict(os.environ)
        if os.environ.get('LARECOMP_MODS_LIVE') == '1': env['LARECOMP_MODS_LIVE'] = '1'
        p = subprocess.run([str(exe)], cwd=root, capture_output=True, text=True, env=env, timeout=60)
        assert p.returncode == 0, p.stderr.strip() or p.stdout.strip()
        print('mods http:', p.stdout.strip())


if __name__ == '__main__':
    main()
