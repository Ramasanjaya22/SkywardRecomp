"""7z/rar/zip unpacker (runtime/mods/arch_safe.c): sniffing, extraction, caps and staging cleanup on refusal.
Builds tools/test_arch_safe.c with the real unpacker; fixtures tools/fixtures/hello.{7z,rar} are synthetic.
Run: python tools/test_arch_safe.py (Windows: MSYS2 UCRT64 bash with /ucrt64/bin on PATH; needs libarchive)."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
fixtures = root / 'tools' / 'fixtures'


def build(work):
    exe = work / ('arch_probe.exe' if os.name == 'nt' else 'arch_probe')
    subprocess.run([*shlex.split(os.environ.get('CC', 'clang')), '-std=gnu11', '-O1', '-D_FILE_OFFSET_BITS=64',
                    '-Iruntime', 'tools/test_arch_safe.c', 'runtime/mods/arch_safe.c', 'runtime/zip_safe.c',
                    '-o', str(exe), '-larchive', '-lz'],
                   cwd=root, check=True)
    return exe


def run(exe, *args):
    p = subprocess.run([str(exe), *map(str, args)], capture_output=True, text=True, timeout=30)
    return p.returncode, p.stdout.strip()


def extract(work, exe, archive, name):
    staging = work / name
    code, out = run(exe, archive, staging, 1 << 20, 100)
    assert code == 0, out
    assert (staging / 'romfs' / 'test.txt').read_bytes() == b'hello'
    assert run(exe, archive, staging, 1 << 20, 100)[0] == 0  # staging may be re-created over an existing tree
    return staging


def main():
    with tempfile.TemporaryDirectory(prefix='arch-safe-') as tmp:
        work = Path(tmp)
        exe = build(work)

        # Both formats are sniffed from the file's first bytes, not its extension.
        for ext in ('7z', 'rar'):
            src = fixtures / f'hello.{ext}'
            assert src.exists(), f'missing fixture {src}'
            extract(work, exe, src, f'out-{ext}')

        # A size cap refuses the whole archive and leaves no staging folder behind.
        staging = work / 'over-cap'
        code, out = run(exe, fixtures / 'hello.7z', staging, 1, 100)
        assert code == 1 and 'more data than allowed' in out, out
        assert not staging.exists(), 'a refusal must remove the staging folder'

        # Too many entries is refused the same way.
        staging = work / 'too-many'
        code, out = run(exe, fixtures / 'hello.rar', staging, 1 << 20, 1)
        assert code == 1 and 'too many files' in out, out
        assert not staging.exists(), 'a refusal must remove the staging folder'

        # A file that is not an archive at all fails cleanly instead of crashing the unpacker.
        junk = work / 'junk.bin'
        junk.write_bytes(b'not an archive at all')
        staging = work / 'junk-out'
        code, out = run(exe, junk, staging, 1 << 20, 100)
        assert code == 1 and out, out
        assert not staging.exists(), 'a refusal must remove the staging folder'

        # Multi-part rar (SKY-62): libarchive does not follow the volumes, so the manager joins them in part order
        # and unpacks the joined file.
        content = b'skywardrecomp multi-part fixture\n' * 1200
        parts = [fixtures / f'multi.{p}.rar' for p in ('part1', 'part2', 'part3')]
        joined = work / 'joined.rar'
        code, out = run(exe, 'join', joined, *parts)
        assert code == 0, out
        assert joined.read_bytes() == b''.join(p.read_bytes() for p in parts)
        staging = work / 'set-out'
        code, out = run(exe, joined, staging, 1 << 20, 100)
        assert code == 0, out
        assert (staging / 'romfs' / 'test.txt').read_bytes() == content

        # One volume on its own, or a set with a part missing, is refused whole and leaves nothing behind. The size
        # check in arch_safe.c (entry size vs bytes written) refuses the lone volume on every libarchive version.
        staging = work / 'one-out'
        code, out = run(exe, parts[0], staging, 1 << 20, 100)
        assert code == 1 and out, out
        assert not staging.exists(), 'a refusal must remove the staging folder'
        broken = work / 'broken.rar'
        assert run(exe, 'join', broken, parts[0], parts[2])[0] == 0
        staging = work / 'broken-out'
        code, out = run(exe, broken, staging, 1 << 20, 100)
        assert code == 1 and out, out
        assert not staging.exists(), 'a refusal must remove the staging folder'
    print('7z/rar unpacker: sniffing, extraction, caps, multi-part join and cleanup all work')


if __name__ == '__main__':
    main()
