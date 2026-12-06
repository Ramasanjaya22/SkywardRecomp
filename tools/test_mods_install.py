"""Install mapper (runtime/mods/mods_install.h): Eden/yuzu layout, manifest and .files, enable/disable, removal,
conflicts, order and refusals. Builds tools/test_mods_install.c with the real mapper; fixtures are synthetic folders
with no game data. Run: python tools/test_mods_install.py (Windows: MSYS2 UCRT64 bash with /ucrt64/bin on PATH)."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
LOAD = Path('load') / '01002DA013484000'


def build(work):
    exe = work / ('mods_probe.exe' if os.name == 'nt' else 'mods_probe')
    subprocess.run([*shlex.split(os.environ.get('CC', 'clang')), '-std=gnu11', '-O1', '-D_FILE_OFFSET_BITS=64',
                    '-Iruntime', 'tools/test_mods_install.c', 'runtime/mods/mods_install.c', '-o', str(exe)],
                   cwd=root, check=True)
    return exe


def run(exe, *args):
    p = subprocess.run([str(exe), *map(str, args)], capture_output=True, text=True, timeout=30)
    return p.returncode, p.stdout.strip()


def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(text if isinstance(text, bytes) else text.encode())


def main():
    with tempfile.TemporaryDirectory(prefix='mods-install-') as tmp:
        work = Path(tmp)
        exe = build(work)
        data = work / 'data'
        data.mkdir()

        # A plain romfs mod lands in load/<title id>/<id-title>/romfs, with a manifest and its file list.
        stage = work / 'stage-romfs'
        write(stage / 'romfs' / 'Streaming' / 'TitleScreen.bfarc', b'romfs bytes')
        code, out = run(exe, 'install', data, stage, 'No HUD', 741857, 1892964)
        assert code == 0, out
        name = '741857-no-hud'
        assert (data / LOAD / name / 'romfs' / 'Streaming' / 'TitleScreen.bfarc').read_bytes() == b'romfs bytes'
        code, out = run(exe, 'list', data)
        assert out == f'{name}|No HUD|741857|1892964|1|on', out
        assert run(exe, 'files', data, name) == (0, 'Streaming/TitleScreen.bfarc'), run(exe, 'files', data, name)

        # Disable renames the folder (the runtime's mod scanner skips the off_ prefix); re-enable restores it.
        assert run(exe, 'skip', name) == (0, 'load')
        assert run(exe, 'toggle', data, name, 0) == (0, 'OK')
        assert not (data / LOAD / name).exists() and (data / LOAD / ('off_' + name)).exists()
        assert run(exe, 'skip', 'off_' + name) == (0, 'skip')
        assert '|off' in run(exe, 'list', data)[1]
        assert run(exe, 'toggle', data, name, 1) == (0, 'OK')
        assert (data / LOAD / name).exists() and not (data / LOAD / ('off_' + name)).exists()

        # Atmosphere and SD-root layouts normalize into the same place.
        for index, prefix in enumerate(['atmosphere/contents/01002DA013484000', 'contents/01002DA013484000']):
            stage = work / f'stage-atmo-{index}'
            write(stage / prefix / 'romfs' / 'Actor' / 'Link.bfres', b'voice')
            assert run(exe, 'install', data, stage, f'Atlas {index}', 100 + index, 200 + index)[0] == 0
            assert (data / LOAD / f'{100 + index}-atlas-{index}' / 'romfs' / 'Actor' / 'Link.bfres').exists()

        # A plain GameBanana zip wraps the mod in its own folder: <stage>/<Mod>/romfs.
        stage = work / 'stage-wrapped'
        write(stage / 'My Mod' / 'romfs' / 'Actor' / 'Link.bfres', b'wrapped')
        assert run(exe, 'install', data, stage, 'Wrapped Mod', 300, 400)[0] == 0
        assert (data / LOAD / '300-wrapped-mod' / 'romfs' / 'Actor' / 'Link.bfres').read_bytes() == b'wrapped'

        # A zip that wraps the mod twice (<Mod>/<Sub>/romfs) still installs.
        stage = work / 'stage-nested'
        write(stage / 'Linkle - HW' / 'Linkle' / 'romfs' / 'Layout' / 'Map2D.arc', b'nested')
        assert run(exe, 'install', data, stage, 'Nested Pack', 646616, 1729175)[0] == 0
        assert (data / LOAD / '646616-nested-pack' / 'romfs' / 'Layout' / 'Map2D.arc').read_bytes() == b'nested'

        # Two mods that place one path conflict; the first in the list wins.
        stage = work / 'stage-clash'
        write(stage / 'romfs' / 'Actor' / 'Link.bfres', b'other voice')
        assert run(exe, 'install', data, stage, 'Clash', 900, 901)[0] == 0
        code, out = run(exe, 'conflicts', data)
        assert code == 0, out
        assert 'Actor/Link.bfres|100-atlas-0|101-atlas-1' in out, out
        assert 'mod|900-clash|0|1' in out, out

        # Moving a mod up puts it first in mods/order.txt and flips the conflict winner.
        for _ in range(12):
            run(exe, 'order', data, '900-clash', -1)
        assert (data / 'mods' / 'order.txt').read_text().splitlines()[0] == '900-clash'
        code, out = run(exe, 'conflicts', data)
        assert 'Actor/Link.bfres|900-clash|100-atlas-0' in out, out

        # A texture pack lands in textures/; disabling moves its files aside, removing deletes them and the manifest.
        hashed = 'tex2d_' + 'a' * 32 + '_1024x1024x1.dds'
        stage = work / 'stage-tex'
        write(stage / 'textures' / hashed, b'DDSDATA')
        assert run(exe, 'install', data, stage, '4K Pack', 700646, 1234)[0] == 0
        texname = '700646-4k-pack'
        assert (data / 'textures' / hashed).read_bytes() == b'DDSDATA'
        assert run(exe, 'toggle', data, texname, 0) == (0, 'OK')
        assert not (data / 'textures' / hashed).exists()
        assert (data / 'mods' / ('off_' + texname) / hashed).read_bytes() == b'DDSDATA'
        assert run(exe, 'toggle', data, texname, 1) == (0, 'OK')
        assert (data / 'textures' / hashed).exists()
        assert run(exe, 'remove', data, texname) == (0, 'OK')
        assert not (data / 'textures' / hashed).exists()
        assert not (data / 'mods' / 'manifests' / f'{texname}.txt').exists()

        # One texture pack often repeats a hash-named file in two folders; install it once, not twice.
        stage = work / 'stage-dupe'
        dup = 'tex2d_' + 'b' * 32 + '_512x512x1.dds'
        write(stage / 'a' / dup, b'DUP')
        write(stage / 'b' / dup, b'DUP')
        assert run(exe, 'install', data, stage, 'Dup Pack', 777, 888) == (0, 'OK')
        assert (data / 'textures' / dup).read_bytes() == b'DUP'

        # Unsupported layouts, exefs-only packs and another title id are refused in plain words, leaving nothing behind.
        stage = work / 'stage-bad'
        write(stage / 'readme.txt', 'not a mod')
        before = run(exe, 'list', data)[1]
        code, out = run(exe, 'install', data, stage, 'Broken', 999, 999)
        assert code == 1 and "isn't a romfs mod or a texture pack" in out, out

        stage = work / 'stage-exefs'
        write(stage / 'exefs' / 'main', b'code')
        code, out = run(exe, 'install', data, stage, 'Code Mod', 998, 998)
        assert code == 1 and "can't apply those" in out, out

        stage = work / 'stage-other'
        write(stage / 'atmosphere/contents/01007EF00011E000/romfs' / 'a.bfarc', b'not ours')
        code, out = run(exe, 'install', data, stage, 'Other Game', 997, 997)
        assert code == 1 and "isn't a romfs mod or a texture pack" in out, out
        assert run(exe, 'list', data)[1] == before

        stage = work / 'stage-collision'
        write(stage / hashed, b'other pack')
        write(data / 'textures' / hashed, b'KEEP')
        code, out = run(exe, 'install', data, stage, 'Collision', 888, 777)
        assert code == 1 and 'already installed' in out, out
        assert (data / 'textures' / hashed).read_bytes() == b'KEEP'
        code, out = run(exe, 'install', data, work / 'stage-romfs', 'No HUD', 741857, 1892964)
        assert code == 1 and 'already installed' in out, out

        # Removing a romfs mod deletes its folder and its manifest.
        assert run(exe, 'remove', data, name) == (0, 'OK')
        assert not (data / LOAD / name).exists()
        assert not (data / 'mods' / 'manifests' / f'{name}.txt').exists()
        assert not (data / 'mods' / 'manifests' / f'{name}.files').exists()

        # A folder put in by hand has no install record: it is still listed, its GameBanana id read from its name.
        write(data / LOAD / '676564-female-voice' / 'romfs' / 'Sound' / 'WZSound.brsar', b'RSAR')
        listed = run(exe, 'list', data)[1].splitlines()
        assert '676564-female-voice|676564-female-voice|676564|0|1|on' in listed, listed
    print('install mapper: layouts, manifest, .files, conflicts, order, toggle, remove and refusals all work')


if __name__ == '__main__':
    main()
