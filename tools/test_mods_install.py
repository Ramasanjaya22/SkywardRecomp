"""Install mapper (runtime/mods/mods_install.h): Eden/yuzu layout, manifest and .files, enable/disable, removal,
conflicts, order and refusals. Builds tools/test_mods_install.c with the real mapper; fixtures are synthetic folders
with no game data. Run: python tools/test_mods_install.py (Windows: MSYS2 UCRT64 bash with /ucrt64/bin on PATH)."""
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile
import zlib

root = Path(__file__).resolve().parents[1]
LOAD = Path('load') / '01002DA013484000'


def build(work):
    exe = work / ('mods_probe.exe' if os.name == 'nt' else 'mods_probe')
    subprocess.run([*shlex.split(os.environ.get('CC', 'clang')), '-std=gnu11', '-O1', '-D_FILE_OFFSET_BITS=64',
                    '-Iruntime', 'tools/test_mods_install.c', 'runtime/mods/mods_install.c',
                    'runtime/nvn/texpack_packs.c', '-lz', '-o', str(exe)],
                   cwd=root, check=True)
    return exe


def run(exe, *args):
    p = subprocess.run([str(exe), *map(str, args)], capture_output=True, text=True, timeout=30)
    return p.returncode, p.stdout.strip()


def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(text if isinstance(text, bytes) else text.encode())


def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)


def write_png(path, w, h):
    pixels = b''.join(b'\x00' + b'\x00' * (w * 4) for _ in range(h))
    write(path, b'\x89PNG\r\n\x1a\n'
          + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0))
          + chunk(b'IDAT', zlib.compress(pixels))
          + chunk(b'IEND', b''))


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

        # A yuzu package (yuzu/load/<title id>/<Mod>/romfs, GameBanana's Hero of Time) installs too.
        stage = work / 'stage-yuzu'
        write(stage / 'yuzu' / 'load' / '01002DA013484000' / 'OOTLink' / 'romfs' / 'Object' / 'NX' / 'ObjectPack.arc', b'yuzu')
        assert run(exe, 'install', data, stage, 'Yuzu Pack', 387107, 823989)[0] == 0
        assert (data / LOAD / '387107-yuzu-pack' / 'romfs' / 'Object' / 'NX' / 'ObjectPack.arc').read_bytes() == b'yuzu'

        # A romfs of empty folders (the mod's real file is a separate download) is refused, not installed as nothing.
        stage = work / 'stage-empty'
        (stage / 'romfs' / 'Sound').mkdir(parents=True)
        code, out = run(exe, 'install', data, stage, 'Empty Voice', 950, 951)
        assert code != 0 and 'no files' in out, (code, out)
        assert not (data / LOAD / '950-empty-voice').exists()

        # Two mods that place one path conflict; the first in the list wins, and a mod just installed goes first.
        stage = work / 'stage-clash'
        write(stage / 'romfs' / 'Actor' / 'Link.bfres', b'other voice')
        assert run(exe, 'install', data, stage, 'Clash', 900, 901)[0] == 0
        code, out = run(exe, 'conflicts', data)
        assert code == 0, out
        assert (data / 'mods' / 'order.txt').read_text().splitlines()[0] == '900-clash'
        assert 'Actor/Link.bfres|900-clash|' in out and 'mod|900-clash|3|0' in out, out

        # Moving a mod down flips the conflict winner; turning it off and on again puts it back on top.
        for _ in range(12):
            run(exe, 'order', data, '900-clash', 1)
        assert (data / 'mods' / 'order.txt').read_text().splitlines()[-1] == '900-clash'
        code, out = run(exe, 'conflicts', data)
        assert 'Actor/Link.bfres|300-wrapped-mod|' in out and 'mod|900-clash|0|' in out, out
        assert run(exe, 'toggle', data, '900-clash', 0)[0] == 0 and run(exe, 'toggle', data, '900-clash', 1)[0] == 0
        assert (data / 'mods' / 'order.txt').read_text().splitlines()[0] == '900-clash'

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

        # The size line: a pack of real PNGs reports its disk bytes and each PNG's full RGBA8 footprint as VRAM.
        png_pack = work / 'PNG Pack'
        png_names = ['tex2d_' + 'c' * 32 + '_4x4x1.png', 'tex2d_' + 'd' * 32 + '_4x4x1.png']
        for n in png_names:
            write_png(png_pack / 'textures' / n, 4, 4)
        assert run(exe, 'install', data, png_pack, 'PNG Pack', 5, 6) == (0, 'OK')
        png_disk = sum((png_pack / 'textures' / n).stat().st_size for n in png_names)
        assert run(exe, 'bytes', data, '5-png-pack') == (0, f'{png_disk}|{2 * (4 * 4 * 4)}')
        # The estimate follows the pack's files into mods/off_<name>/ while it is switched off.
        assert run(exe, 'toggle', data, '5-png-pack', 0) == (0, 'OK')
        assert run(exe, 'bytes', data, '5-png-pack') == (0, f'{png_disk}|{2 * (4 * 4 * 4)}')
        assert run(exe, 'toggle', data, '5-png-pack', 1) == (0, 'OK')

        # One texture pack often repeats a hash-named file in two folders; install it once, not twice.
        stage = work / 'stage-dupe'
        dup = 'tex2d_' + 'b' * 32 + '_512x512x1.dds'
        write(stage / 'a' / dup, b'DUP')
        write(stage / 'b' / dup, b'DUP')
        assert run(exe, 'install', data, stage, 'Dup Pack', 777, 888) == (0, 'OK')
        assert (data / 'textures' / dup).read_bytes() == b'DUP'
        # A DDS is block-compressed: it counts on disk and as 0 VRAM (the estimate says so).
        assert run(exe, 'bytes', data, '777-dup-pack') == (0, '3|0')

        # A real 4K pack: 600 Kenji-named files inside the Ryujinx portable bundle, over the old inline 16 KB list.
        # The downloaded folder is the staging tree itself: the installer reads it and never writes it.
        def kenji(i):
            return f'tex2d_{i:032x}_1024x1024x1.png'
        big_names = [kenji(i) for i in range(600)]
        portable = work / 'Zelda 4K download'
        texdir = portable / 'portable' / 'mods' / 'contents' / '01002da013484000' / 'textures'
        for n in big_names:
            write(texdir / n, b'PNG!')
        write(portable / 'Ryujinx.exe', b'not textures')
        write(portable / 'presets' / 'Ultra.ini', b'not textures')
        big_title = 'Zelda Skyward Sword 4K 1.1.0c (Switch) (4K)'
        big_name = '0-zelda-skyward-sword-4k-1-1-0c-switch-4k'
        code, out = run(exe, 'install', data, portable, big_title, 0, 0)
        assert code == 0, out
        assert all((data / 'textures' / n).read_bytes() == b'PNG!' for n in big_names)
        side = data / 'mods' / 'manifests' / f'{big_name}.files'
        assert len(side.read_text().splitlines()) == 600
        manifest = (data / 'mods' / 'manifests' / f'{big_name}.txt').read_text()
        assert 'files=' not in manifest, manifest
        assert run(exe, 'stats', data, big_name) == (0, '600|2400')

        # Reinstalling the same pack updates in place: 598 files, the two orphans go, the first file is overwritten.
        update = work / 'Zelda 4K update'
        updated = big_names[:598]
        for i, n in enumerate(updated):
            write(update / 'portable' / 'mods' / 'contents' / '01002da013484000' / 'textures' / n,
                  b'NEW!!' if i == 0 else b'PNG!')
        code, out = run(exe, 'install', data, update, big_title, 0, 0, 1)
        assert code == 0, out
        assert (data / 'textures' / big_names[0]).read_bytes() == b'NEW!!'
        assert not (data / 'textures' / big_names[598]).exists()
        assert not (data / 'textures' / big_names[599]).exists()
        assert len(side.read_text().splitlines()) == 598
        assert run(exe, 'stats', data, big_name) == (0, '598|2393')  # 5 bytes + 597 x 4
        assert 'enabled=1' in (data / 'mods' / 'manifests' / f'{big_name}.txt').read_text()
        # Without replace the same install still refuses and touches nothing.
        code, out = run(exe, 'install', data, update, big_title, 0, 0)
        assert code == 1 and 'already installed' in out, out
        assert (data / 'textures' / big_names[0]).read_bytes() == b'NEW!!'

        # Disable moves every listed file, not just one; enable moves them all back.
        assert run(exe, 'toggle', data, big_name, 0) == (0, 'OK')
        assert not any((data / 'textures' / n).exists() for n in updated)
        assert all((data / 'mods' / ('off_' + big_name) / n).exists() for n in updated)
        assert run(exe, 'stats', data, big_name) == (0, '598|2393')
        # Another pack can't claim a basename this one owns, even while it is switched off.
        overlap = work / 'stage-overlap'
        write(overlap / big_names[0], b'other')
        code, out = run(exe, 'install', data, overlap, 'Overlap Pack', 701, 1, 1)
        assert code == 1 and 'already installed' in out, out
        # Updating while switched off keeps it off: the files land in off_<name>/, not in textures/.
        code, out = run(exe, 'install', data, update, big_title, 0, 0, 1)
        assert code == 0, out
        assert not (data / 'textures' / big_names[0]).exists()
        assert (data / 'mods' / ('off_' + big_name) / big_names[0]).exists()
        assert 'enabled=0' in (data / 'mods' / 'manifests' / f'{big_name}.txt').read_text()
        assert run(exe, 'stats', data, big_name) == (0, '598|2393')
        assert run(exe, 'toggle', data, big_name, 1) == (0, 'OK')
        assert all((data / 'textures' / n).exists() for n in updated)
        assert not any((data / 'mods' / ('off_' + big_name) / n).exists() for n in updated)

        # Remove drops the record and the sidecar but keeps the pack's files (moved to cache/removed), never deleting them.
        assert run(exe, 'remove', data, big_name) == (0, 'OK')
        assert not any((data / 'textures' / n).exists() for n in big_names)
        assert not (data / 'mods' / ('off_' + big_name)).exists()
        kept = list((data / 'cache' / 'removed').glob(big_name + '-tex-*'))
        assert len(kept) == 1 and all((kept[0] / n).exists() for n in updated), kept
        assert not (data / 'mods' / 'manifests' / f'{big_name}.txt').exists()
        assert not (data / 'mods' / 'manifests' / f'{big_name}.files').exists()

        # Old installs kept the list inline in the manifest; two overlapping packs still report their shared
        # basename, and loading migrates each inline list to the .files sidecar.
        old_a, old_b = ['shared-tex.png', 'a.png'], ['shared-tex.png', 'b.png']
        for old_name, files in [('0-old-a', old_a), ('0-old-b', old_b)]:
            write(data / 'mods' / 'manifests' / f'{old_name}.txt',
                  f'name={old_name}\ntitle=Old {old_name}\ntype=2\nenabled=1\nfiles={";".join(files)}\n')
        code, out = run(exe, 'conflicts', data)
        assert code == 0, out
        assert 'shared-tex.png|0-old-a|0-old-b' in out, out
        assert (data / 'mods' / 'manifests' / '0-old-a.files').read_text().splitlines() == old_a
        assert (data / 'mods' / 'manifests' / '0-old-b.files').read_text().splitlines() == old_b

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
