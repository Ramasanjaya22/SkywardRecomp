"""A decrypted package (.dnsp) needs no prod.keys: its NCA header and sections are in the clear, so tools/extract.py
reads the ExeFS without AES (issue #36). Checked here: the ExeFS comes out with no keys, a tampered plaintext header is
still refused by its FS hash, and an encrypted NCA with no keys is refused with the reason. Synthetic containers, no game
data."""
import hashlib
import struct
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import extract

BLOCK = 0x200


def pfs0(files):
    """A PFS0 (or an ExeFS) of files: [(name, data)], the layout tools/extract.py's partition_entries reads."""
    entries, names, data = b'', b'', b''
    for name, blob in files:
        entries += struct.pack('<QQII', len(data), len(blob), len(names), 0)
        names += name.encode() + b'\0'
        data += blob
    return b'PFS0' + struct.pack('<III', len(files), len(names), 0) + entries + names + data


def plain_nca(exefs_files, tamper=False):
    """A decrypted Program NCA: NCA3 in the clear at 0x200, one plain AES-CTR ExeFS section at 0xc00."""
    pfs = pfs0(exefs_files)
    hashes = b''.join(hashlib.sha256(pfs[p:p + BLOCK]).digest() for p in range(0, len(pfs), BLOCK))
    body = hashes + pfs
    body += b'\0' * (-len(body) % 512)
    fs = bytearray(0x200)
    fs[2], fs[3], fs[4] = 1, 2, 3  # fs[2:4] == b'\x01\x02', AES-CTR
    struct.pack_into('<II', fs, 0x28, BLOCK, 2)  # block size, hash levels
    struct.pack_into('<QQQQ', fs, 0x30, 0, len(hashes), len(hashes), len(pfs))
    fs[8:40] = hashlib.sha256(hashes).digest()
    hdr = bytearray(0xc00)
    hdr[0x200:0x204] = b'NCA3'
    struct.pack_into('<Q', hdr, 0x208, 0xc00 + len(body))  # NCA size
    hdr[0x205] = 0  # Program content
    struct.pack_into('<Q', hdr, 0x210, int(extract.GAME_TITLE_ID, 16))
    struct.pack_into('<II', hdr, 0x240, 0xc00 // 512, (0xc00 + len(body)) // 512)
    hdr[0x400:0x600] = fs
    hdr[0x280:0x2A0] = hashlib.sha256(bytes(fs)).digest()
    if tamper:  # one byte of the FS header changes after its hash was written
        hdr[0x400] ^= 1
    return bytes(hdr) + body


def encrypted_nca():
    """Bytes with no NCA3 magic at 0x200: what an encrypted header looks like to the reader."""
    return bytes(0xc00 + 0x200)


with tempfile.TemporaryDirectory() as directory:
    directory = Path(directory)
    npdm, main = b'npdm-bytes', b'main-code'
    exefs = [('main.npdm', npdm), ('main', main)]

    # 1. a decrypted package, no keys: the ExeFS comes out byte-identical
    game = directory / 'base.dnsp'
    game.write_bytes(pfs0([('0123456789abcdef0123456789abcdef.nca', plain_nca(exefs))]))
    out = directory / 'a' / 'exefs'
    manifest = extract.extract_exefs(game, None, out)
    assert (out / 'main.npdm').read_bytes() == npdm and (out / 'main').read_bytes() == main, 'ExeFS differs'
    assert manifest['program']['plain'] is True and manifest['container'] == 'nsp', manifest['program']

    # 2. the same plaintext NCA with a tampered FS header: refused by the hash, keys or not
    game.write_bytes(pfs0([('0123456789abcdef0123456789abcdef.nca', plain_nca(exefs, tamper=True))]))
    try:
        extract.extract_exefs(game, None, directory / 'b' / 'exefs')
    except ValueError as error:
        assert 'FS header hash' in str(error), error
    else:
        raise AssertionError('a tampered plaintext FS header must be refused')

    # 3. an encrypted NCA with no keys: refused, and the reason says prod.keys is needed
    game.write_bytes(pfs0([('0123456789abcdef0123456789abcdef.nca', encrypted_nca())]))
    try:
        extract.extract_exefs(game, None, directory / 'c' / 'exefs')
    except ValueError as error:
        assert 'prod.keys is needed' in str(error), error
    else:
        raise AssertionError('an encrypted package without keys must be refused')

print('test_extract_plain: ok')
