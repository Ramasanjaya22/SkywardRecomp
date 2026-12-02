"""ReShade import (runtime/reshade_import.h): scan lists presets and shaders/textures, stage copies a dropped bundle,
refuses one over the file cap, accepts a bundle with no presets, skips .ini files without Techniques=. Synthetic
fixtures only (no shader, preset or pack files). Run: python tools/test_reshade_fx.py (Windows: tools/venv via
.agents/run_tests.ps1)."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]


def build(work):
    exe = work / ('fx_probe.exe' if os.name == 'nt' else 'fx_probe')
    subprocess.run([*shlex.split(os.environ.get('CC', 'clang')), '-std=gnu11', '-O1', '-D_FILE_OFFSET_BITS=64',
                    '-Iruntime', 'tools/test_reshade_fx.c', 'runtime/reshade_import.c', '-o', str(exe)],
                   cwd=root, check=True)
    return exe


def run(exe, *args):
    p = subprocess.run([str(exe), *map(str, args)], capture_output=True, text=True, timeout=60)
    return p.returncode, p.stdout.strip()


def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(text if isinstance(text, bytes) else text.encode())


def bundle(base, presets=True):
    rs = base / 'reshade-shaders'
    write(rs / 'Shaders' / 'Fake.fx', 'technique Fake { }')
    write(rs / 'Shaders' / 'CShade' / 'Common.fxh', '#pragma once')
    write(rs / 'Shaders' / 'readme.txt', 'not a shader')
    write(rs / 'Textures' / 'lut.png', b'\x89PNG fake')
    if presets:
        write(base / 'B_Preset.ini', 'Techniques=Fake@Fake.fx\n[Fake.fx]\nA=1\n')
        write(base / 'A_Preset.ini', 'Techniques=Fake@Fake.fx\n')
        write(base / 'ReShade.ini', '[GENERAL]\nEffectSearchPaths=.\\\n')  # no Techniques= on line 1: skipped
    return base


def main():
    with tempfile.TemporaryDirectory(prefix='reshade-fx-') as tmp:
        work = Path(tmp)
        exe = build(work)

        # First scan creates the folders and finds nothing.
        data = work / 'data'
        data.mkdir()
        code, out = run(exe, 'scan', data)
        assert code == 0 and out == 'shaders|0\ntextures|0', out
        for sub in ('presets', 'shaders', 'textures'):
            assert (data / 'reshade' / sub).is_dir(), sub

        # Stage a bundle (also inside a wrapper folder, the way an extracted archive lands), then scan it.
        src = bundle(work / 'drop' / 'Henriko')
        code, out = run(exe, 'stage', data, work / 'drop')
        assert code == 0 and out == 'OK|2', out
        assert (data / 'reshade' / 'shaders' / 'CShade' / 'Common.fxh').is_file()
        assert (data / 'reshade' / 'textures' / 'lut.png').is_file()
        assert not (data / 'reshade' / 'shaders' / 'readme.txt').exists()
        assert not (data / 'reshade' / 'presets' / 'ReShade.ini').exists()
        code, out = run(exe, 'scan', data)
        assert out == 'preset|A_Preset\npreset|B_Preset\nshaders|2\ntextures|1', out

        # A bundle with shaders but no presets stages the shaders and is not an error.
        data2 = work / 'data2'
        data2.mkdir()
        bundle(work / 'drop2', presets=False)
        code, out = run(exe, 'stage', data2, work / 'drop2')
        assert code == 0 and out == 'OK|0', out
        assert (data2 / 'reshade' / 'shaders' / 'Fake.fx').is_file()

        # A folder with no reshade files at all (a textures-only pack) is fine and copies nothing.
        data3 = work / 'data3'
        data3.mkdir()
        write(work / 'plain' / 'textures' / 'a.png', b'x')
        code, out = run(exe, 'stage', data3, work / 'plain')
        assert code == 0 and out == 'OK|0', out
        assert not (data3 / 'reshade').exists()

        # More than 4096 files is refused with a plain reason and nothing is copied.
        data4 = work / 'data4'
        data4.mkdir()
        big = bundle(work / 'big', presets=False)
        for i in range(4100):
            write(big / 'reshade-shaders' / 'Shaders' / ('s%d.fx' % i), 'x')
        code, out = run(exe, 'stage', data4, big)
        assert code == 1 and 'too big' in out, out
        assert not (data4 / 'reshade' / 'shaders').exists()

    print('ok')


if __name__ == '__main__':
    main()
