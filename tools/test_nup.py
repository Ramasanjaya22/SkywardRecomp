"""NUP (NX Package) support: tools/nup_reader.py reads the container, tools/extract.py turns a .nup into exefs/ + romfs/
folders. Synthetic files built from the specification by tools/nup_fixture.py, no game data, no keys.

Checked: the packages and trees are read (raw and, with a zstd library, compressed files); a damaged file, a cut copy, a
wrong header, a changed table of contents and a name that could leave its folder are each refused with the reason; the
base game alone is written as exefs/ + romfs/ and verified against the expected hashes; a base holding its update, or
a second .nup holding it, gives the update's ExeFS with its RomFS files over the base's; a wrong ExeFS, an update-only
.nup, another game's .nup and a mix of .nup and .nsp are refused; the command line does the same."""
import hashlib
import json
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import extract
import nup_reader
from nup_fixture import build_nup, zstd_compress

BASE_ID, UPDATE_ID = int(extract.GAME_TITLE_ID, 16), int(extract.UPDATE_TITLE_ID, 16)
CAN_COMPRESS = zstd_compress(b'x' * 1000) is not None


def sha(data):
    return hashlib.sha256(data).hexdigest()


def exefs(tag):
    return {'main': f'main-{tag}'.encode() * 50, 'sdk': f'sdk-{tag}'.encode() * 50, 'rtld': f'rtld-{tag}'.encode() * 50,
            'main.npdm': b'npdm'}


EXEFS_BASE, EXEFS_UPD = exefs('1.0.0'), exefs('1.0.1')
ROMFS_BASE = {'region_common/a.bin': b'a' * 5000, 'region_common/sub/b.bin': bytes(range(256)) * 20,
              'region_common/empty.bin': b'', 'top.txt': b'hello'}
ROMFS_UPD = {'region_common/a.bin': b'A' * 6000, 'region_common/new.bin': b'new'}
VERSIONS = {
    '1.0.0': {'display_version': '1.0.0', 'version': 0, 'exefs_sha256': {n: sha(d) for n, d in EXEFS_BASE.items()}},
    '1.0.1': {'display_version': '1.0.1', 'version': 65536, 'exefs_sha256': {n: sha(d) for n, d in EXEFS_UPD.items()}},
}
BASE = {'title': BASE_ID, 'kind': 0, 'version': 0, 'exefs': EXEFS_BASE, 'romfs': ROMFS_BASE}
UPDATE = {'title': BASE_ID, 'kind': 1, 'version': 65536, 'exefs': EXEFS_UPD, 'romfs': ROMFS_UPD}


def refused(call, *words):
    try:
        call()
    except ValueError as error:
        for word in words:
            assert word in str(error), (word, str(error))
        return
    raise AssertionError(f'not refused (wanted {words})')


def tree(root):
    return {p.relative_to(root).as_posix(): p.read_bytes() for p in sorted(root.rglob('*')) if p.is_file()}


def put(directory, name, data):
    path = directory / name
    path.write_bytes(data)
    return path


def check_reader(work, compress):
    nup = put(work, 'game.nup', build_nup([BASE, UPDATE], compress=compress))
    with nup_reader.Nup(str(nup)) as n:
        assert [(p.kind_name, p.title_id, p.version) for p in n.packages] == [('base', BASE_ID, 0), ('update', BASE_ID, 65536)]
        got = {'/'.join(p): n.read_file(f) for p, f in n.romfs(n.packages[0])}
        assert got == ROMFS_BASE, got.keys()
        assert {p[0]: n.read_file(f) for p, f in n.exefs(n.packages[1])} == EXEFS_UPD
        if compress and CAN_COMPRESS:
            assert any(f.codec == nup_reader.CODEC_ZSTD for _, f in n.romfs(n.packages[0])), 'nothing was compressed'
    assert nup_reader.is_nup(nup) and not nup_reader.is_nup(work / 'missing.nup')

    data = build_nup([BASE], compress=compress)
    refused(lambda: nup_reader.Nup(str(put(work, 'cut.nup', data[:len(data) - 7]))), 'incomplete')
    refused(lambda: nup_reader.Nup(str(put(work, 'magic.nup', b'PFS0' + data[4:]))), 'magic')
    refused(lambda: nup_reader.Nup(str(put(work, 'tiny.nup', data[:20]))), 'small')
    toc = bytearray(data)
    toc[0x80 + 0x30 + 3] ^= 1  # a byte of the table of contents changes: its checksum no longer matches
    refused(lambda: nup_reader.Nup(str(put(work, 'toc.nup', bytes(toc)))), 'checksum')
    flags = bytearray(data)
    flags[0x4C] = 1  # unknown superblock flags: a reader must reject them
    refused(lambda: nup_reader.Nup(str(put(work, 'flags.nup', bytes(flags)))), 'features')
    # one stored byte of a file flips: the file's own SHA-256 catches it as it is read
    bad = put(work, 'bad.nup', build_nup([BASE], compress=compress, corrupt_file='top.txt'))
    with nup_reader.Nup(str(bad)) as n:
        node = dict(('/'.join(p), f) for p, f in n.romfs(n.packages[0]))['top.txt']
        refused(lambda: n.read_file(node), 'top.txt', 'damaged')
    # a name that climbs out of its folder is a label, never a path
    evil = put(work, 'evil.nup', build_nup([dict(BASE, romfs={'region_common/../../x': b'x'})]))
    refused(lambda: nup_reader.Nup(str(evil)), 'Unsafe name')


def extract_to(out, base, update=None):
    return extract.extract_nup(base, update, out, VERSIONS)


def check_extract(work, compress):
    only = put(work, 'only.nup', build_nup([BASE], compress=compress))
    both = put(work, 'both.nup', build_nup([BASE, UPDATE], compress=compress))
    upd_only = put(work, 'upd.nup', build_nup([dict(UPDATE, standalone=True)], compress=compress))

    out = work / 'o1'
    assert extract_to(out, only) == '1.0.0'
    assert tree(out / 'exefs') == EXEFS_BASE
    assert tree(out / 'romfs') == ROMFS_BASE
    manifest = json.loads((out / 'extraction-manifest.json').read_text())
    assert manifest['container'] == 'nup' and not manifest['update'] and manifest['romfs_files'] == len(ROMFS_BASE)

    out = work / 'o2'  # the update inside the same file: its ExeFS, its RomFS over the base's
    assert extract_to(out, both, both) == '1.0.1' and extract_to(work / 'o2b', both) == '1.0.1'
    assert tree(out / 'exefs') == EXEFS_UPD
    assert tree(out / 'romfs') == {**ROMFS_BASE, **ROMFS_UPD}
    assert tree(out / 'exefs') == tree(work / 'o2b' / 'exefs') and tree(out / 'romfs') == tree(work / 'o2b' / 'romfs')

    out = work / 'o3'  # the update in a second file (it has no base of its own)
    assert extract_to(out, only, upd_only) == '1.0.1'
    assert tree(out / 'exefs') == EXEFS_UPD and tree(out / 'romfs') == {**ROMFS_BASE, **ROMFS_UPD}

    out = work / 'o4'  # an update without a RomFS: the base's stays
    no_romfs = put(work, 'noromfs.nup', build_nup([BASE, dict(UPDATE, romfs=None)], compress=compress))
    assert extract_to(out, no_romfs) == '1.0.1' and tree(out / 'romfs') == ROMFS_BASE

    # a rerun replaces what an earlier run left
    (out / 'romfs' / 'stale.bin').write_bytes(b'old')
    extract_to(out, only)
    assert 'stale.bin' not in tree(out / 'romfs') and tree(out / 'exefs') == EXEFS_BASE

    # refusals, each with its reason, and nothing left that looks extracted
    wrong = put(work, 'wrong.nup', build_nup([dict(BASE, exefs=exefs('other'))], compress=compress))
    out = work / 'o5'
    refused(lambda: extract_to(out, wrong), 'not Skyward Sword HD 1.0.0')
    assert not (out / 'exefs').exists()
    refused(lambda: extract_to(work / 'o6', put(work, 'unk.nup', build_nup([dict(BASE, exefs=exefs('a')), dict(UPDATE, exefs=exefs('b'))]))),
            'not a version SkywardRecomp supports')
    refused(lambda: extract_to(work / 'o7', upd_only), 'no Skyward Sword HD base game', 'as the base')
    other = put(work, 'other.nup', build_nup([dict(BASE, title=0x0100F43008C44000)]))
    refused(lambda: extract_to(work / 'o8', other), 'no Skyward Sword HD base game')
    dlc = put(work, 'dlc.nup', build_nup([{'title': BASE_ID + 0x1001, 'kind': 2, 'version': 0, 'romfs': {'a': b'a'}}]))
    refused(lambda: extract_to(work / 'o9', dlc), 'no Skyward Sword HD base game')
    refused(lambda: extract_to(work / 'o10', put(work, 'noexefs.nup', build_nup([dict(BASE, exefs=None)]))), 'no ExeFS')
    refused(lambda: extract_to(work / 'o11', put(work, 'noromfs2.nup', build_nup([dict(BASE, romfs=None)]))), 'no RomFS')
    refused(lambda: extract_to(work / 'o12', put(work, 'nomain.nup', build_nup([dict(BASE, exefs={'x': b'y'})]))), 'main')
    # a damaged file is found while it is written, not later
    damaged = put(work, 'damaged.nup', build_nup([BASE], compress=compress, corrupt_file='top.txt'))
    refused(lambda: extract_to(work / 'o13', damaged), 'top.txt')


def check_command_line(work):
    """tools/extract.py itself, with the real expected hashes: a .nup of something else is refused, and the .nup / .nsp mixes too."""
    script = str(Path(__file__).resolve().parent / 'extract.py')
    only = put(work, 'cli.nup', build_nup([BASE]))
    nsp = put(work, 'cli.nsp', b'PFS0' + bytes(12))

    def run(*args):
        return subprocess.run([sys.executable, script, *args, '--work', str(work / 'cli_work'), '--flat'],
                              capture_output=True, text=True)

    p = run('--base', str(only))
    assert p.returncode != 0 and 'not Skyward Sword HD 1.0.0' in p.stderr, (p.stdout, p.stderr)
    assert not (work / 'cli_work' / 'extracted' / 'exefs').exists()
    p = run('--base', str(nsp), '--update', str(only))
    assert p.returncode != 0 and 'update can only be applied to a base game in a .nup' in p.stderr, p.stderr
    p = run('--base', str(only), '--update', str(nsp))
    assert p.returncode != 0 and 'not from an .nsp' in p.stderr, p.stderr


def main():
    with tempfile.TemporaryDirectory(prefix='nup-') as tmp:
        tmp = Path(tmp)
        modes = [False] + ([True] if CAN_COMPRESS else [])
        for compress in modes:
            work = tmp / ('zstd' if compress else 'raw')
            work.mkdir()
            check_reader(work, compress)
            check_extract(work, compress)
        check_command_line(tmp)
    if not CAN_COMPRESS:
        print('(no zstd library here: the compressed-file cases were skipped; install zstandard to run them)')
    print('NUP: read, verified and written as exefs/ + romfs/, with the update over the base; bad files refused')


if __name__ == '__main__':
    main()
