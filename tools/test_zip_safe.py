"""Safe zip extraction (runtime/zip_safe.h): a mod archive is unpacked into a staging folder, and a zip that would
write outside it, expand past the caps, carry a link or use another compression method is refused with a plain
reason, leaving nothing behind. Builds tools/test_zip_safe.c with the real runtime/zip_safe.c (zlib); the zips are
synthesized in a temp folder, no game data.
Run: python tools/test_zip_safe.py (Windows: MSYS2 UCRT64 bash with /ucrt64/bin on PATH so clang is found)."""
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile
import zipfile

root = Path(__file__).resolve().parents[1]


def build(work):
    exe = work / ('test_zip_safe.exe' if os.name == 'nt' else 'test_zip_safe')
    subprocess.run([*shlex.split(os.environ.get('CC', 'clang')), '-std=gnu11', '-O1', '-Iruntime',
                    'tools/test_zip_safe.c', 'runtime/zip_safe.c', '-lz', '-o', str(exe)],
                   cwd=root, check=True)
    return exe


def run(exe, zip_path, staging, max_bytes=1 << 40, max_files=100000):
    result = subprocess.run([str(exe), str(zip_path), str(staging), str(max_bytes), str(max_files)],
                            capture_output=True, text=True, timeout=60)
    return result.returncode, result.stdout.strip()


def refused(exe, zip_path, staging, reason_part, **caps):
    code, reason = run(exe, zip_path, staging, **caps)
    assert code == 1, f'expected a refusal, got: {reason!r}'
    assert reason_part in reason, f'reason {reason!r} should mention {reason_part!r}'
    assert not staging.exists(), f'the staging folder must be gone after a refusal ({reason!r})'


def normal_zip(path):
    with zipfile.ZipFile(path, 'w') as z:
        z.writestr('readme.txt', 'hello mod')
        z.writestr('data/file.bin', bytes(range(256)) * 4)
        z.writestr('stored.txt', b'stored payload', compress_type=zipfile.ZIP_STORED)
        # all its compressed bytes fit one read, its output many: the last read must not end the stream early
        z.writestr('data/zeros.bin', bytes(1 << 20), compress_type=zipfile.ZIP_DEFLATED)


def main():
    with tempfile.TemporaryDirectory(prefix='zip-safe-') as temporary:
        work = Path(temporary)
        exe = build(work)
        zips = work / 'zips'
        zips.mkdir()

        # A normal archive: both methods, nested folders, extracted and left in staging for the caller.
        good = zips / 'good.zip'
        normal_zip(good)
        staging = work / 'stage-good'
        code, out = run(exe, good, staging)
        assert code == 0 and out == 'OK', out
        assert (staging / 'readme.txt').read_text() == 'hello mod'
        assert (staging / 'data' / 'file.bin').read_bytes() == bytes(range(256)) * 4
        assert (staging / 'stored.txt').read_bytes() == b'stored payload'
        assert (staging / 'data' / 'zeros.bin').read_bytes() == bytes(1 << 20)

        # A deflate entry that expands far past the I/O chunk (a texture full of one colour): zlib answers Z_BUF_ERROR when
        # the output buffer fills before the stream ends, which is not damage. Reported as 'damaged' on real 4K packs.
        big = zips / 'big.zip'
        with zipfile.ZipFile(big, 'w', zipfile.ZIP_DEFLATED) as z:
            z.writestr('flat.bin', bytes(5_000_000))
        staging = work / 'stage-big'
        code, out = run(exe, big, staging)
        assert code == 0 and out == 'OK', out
        assert (staging / 'flat.bin').read_bytes() == bytes(5_000_000)

        # Path traversal, absolute path and nested ".." never leave the staging folder.
        for name, entry in [('traversal', '../evil.txt'), ('absolute', '/abs.txt'),
                            ('nested-traversal', 'mod/../../up.txt'), ('device', 'sub/CON.txt')]:
            bad = zips / f'{name}.zip'
            with zipfile.ZipFile(bad, 'w') as z:
                z.writestr(entry, 'nope')
            staging = work / f'stage-{name}'
            refused(exe, bad, staging, 'escapes the staging folder' if name != 'device' else "isn't allowed")

        # A zip bomb (one entry expanding past the byte cap) and an entry whose central-directory size was
        # patched down: both refused, before or while writing, staging gone either way.
        bomb = zips / 'bomb.zip'
        with zipfile.ZipFile(bomb, 'w') as z:
            z.writestr('big.bin', b'\0' * (1 << 20), compress_type=zipfile.ZIP_STORED)
        staging = work / 'stage-bomb'
        refused(exe, bomb, staging, 'expands to more data than allowed', max_bytes=1 << 16)

        lying = zips / 'lying.zip'
        normal_zip(lying)
        data = bytearray(lying.read_bytes())
        central = data.index(b'PK\x01\x02')
        struct.pack_into('<I', data, central + 24, 0)  # declares 0 bytes, stores more
        lying.write_bytes(data)
        staging = work / 'stage-lying'
        refused(exe, lying, staging, 'damaged')

        # More entries than the file-count cap.
        many = zips / 'many.zip'
        with zipfile.ZipFile(many, 'w') as z:
            for i in range(3):
                z.writestr(f'f{i}.txt', 'x')
        staging = work / 'stage-many'
        refused(exe, many, staging, 'too many files', max_files=2)

        # A symlink entry (Unix mode in the high half of the external attributes).
        link = zips / 'link.zip'
        with zipfile.ZipFile(link, 'w') as z:
            info = zipfile.ZipInfo('link')
            info.create_system = 3  # Unix, so the mode half is read as a file mode
            info.compress_type = zipfile.ZIP_STORED
            info.external_attr = 0o120777 << 16
            z.writestr(info, '../../etc/passwd')
        staging = work / 'stage-link'
        refused(exe, link, staging, 'contains a link')

        # A compression method this launcher does not support (patched into the headers).
        method = zips / 'method.zip'
        normal_zip(method)
        data = bytearray(method.read_bytes())
        local = data.index(b'PK\x03\x04')
        struct.pack_into('<H', data, local + 8, 99)
        central = data.index(b'PK\x01\x02')
        struct.pack_into('<H', data, central + 10, 99)
        method.write_bytes(data)
        staging = work / 'stage-method'
        refused(exe, method, staging, 'compression method')

        # Not a zip at all.
        broken = zips / 'broken.bin'
        broken.write_bytes(b'this is not a zip archive')
        staging = work / 'stage-broken'
        refused(exe, broken, staging, "isn't a zip archive")

    print('safe zip extraction: extraction, refusals and staging cleanup all work')


if __name__ == '__main__':
    main()
