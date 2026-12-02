"""Pack-size plan (runtime/nvn/texpack_packs.h): an upscaled pack uploads at its own size, the size cap clamps it,
the pack keeps its own mip chain, DDS packs need an exact 1/2/4/8 multiple of the guest, and PNG dimensions come
from the IHDR. Builds tools/test_texpack_packs.c against the real pack code; PNG fixtures are written here with
zlib + struct, so no game files and no image library are needed.
Run: python tools/test_texpack_packs.py (Windows: MSYS2 UCRT64 bash with /ucrt64/bin on PATH)."""
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile
import zlib

root = Path(__file__).resolve().parents[1]


def build(work):
    exe = work / ('texpack_probe.exe' if os.name == 'nt' else 'texpack_probe')
    subprocess.run([*shlex.split(os.environ.get('CC', 'clang')), '-std=c11', '-O1', '-Wall',
                    '-I.', '-Iruntime', '-Iruntime/nvn', 'tools/test_texpack_packs.c',
                    'runtime/nvn/texpack_packs.c', '-lz', '-o', str(exe)], cwd=root, check=True)
    return exe


def run(exe, *args):
    p = subprocess.run([str(exe), *map(str, args)], capture_output=True, text=True, timeout=30)
    return p.returncode, p.stdout.strip()


def expect(exe, want, *args):
    got = run(exe, *args)
    assert got == want, f'{args}: expected {want}, got {got}'


def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)


def write_png(path, w, h):
    pixels = b''.join(b'\x00' + b'\x00' * (w * 4) for _ in range(h))
    path.write_bytes(b'\x89PNG\r\n\x1a\n'
                     + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0))
                     + chunk(b'IDAT', zlib.compress(pixels))
                     + chunk(b'IEND', b''))


def main():
    with tempfile.TemporaryDirectory(prefix='texpack-packs-') as tmp:
        work = Path(tmp)
        exe = build(work)

        # An upscaled pack uploads at its own level-0 size and keeps its own chain: 512 has 10 levels.
        expect(exe, (0, 'plan|512|512|10'), 'plan', 128, 128, 8, 512, 512, 10, 0)

        # The cap clamps the pack and the mips are recomputed for the capped size: 2048 has 12 levels.
        expect(exe, (0, 'plan|2048|2048|12'), 'plan', 128, 128, 8, 4096, 4096, 13, 2048)

        # A pack built from per-mip files keeps the chain it provides, even when the size would allow more.
        expect(exe, (0, 'plan|1024|1024|5'), 'plan', 128, 128, 8, 1024, 1024, 5, 0)

        # A DDS needs an exact 1/2/4/8 multiple of the guest: 4 is accepted, 3 is refused.
        expect(exe, (0, 'plan|512|512|10'), 'plan', 128, 128, 8, 512, 512, 10, 0)
        expect(exe, (1, 'refuse'), 'plan', 128, 128, 8, 384, 384, 9, 0)

        # The cap never upscales a pack smaller than the guest texture: upload stays guest-sized.
        code, out = run(exe, 'plan', 512, 512, 10, 128, 128, 8, 2048)
        assert code == 0 and out.split('|')[:3] == ['plan', '512', '512'], out

        # PNG dimensions come from the IHDR; a file that is not a PNG is refused.
        one = work / 'one.png'
        four = work / 'four.png'
        bad = work / 'bad.png'
        write_png(one, 1, 1)
        write_png(four, 4, 4)
        bad.write_bytes(b'not a png at all')
        expect(exe, (0, 'png|1|1'), 'pngdims', one)
        expect(exe, (0, 'png|4|4'), 'pngdims', four)
        expect(exe, (1, 'refuse'), 'pngdims', bad)
    print('pack plan: pack size, cap, per-mip chain, DDS multiple rule and PNG IHDR all work')


if __name__ == '__main__':
    main()
