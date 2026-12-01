"""A cartridge image (.xci) as a game package (tools/extract.py): the root HFS0's secure partition yields the same
absolute .nca entries a PFS0 .nsp gives, so the extraction is shared; damaged or non-package files are refused with a
reason. Synthetic container structure, no game data."""
import struct
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import extract


def hfs0(files):
    """An HFS0 filesystem holding files: [(name, data)]. Entry: offset, size, name offset, hashed size, padding,
    sha-256 (zeros: the container parser reads only the first five)."""
    entries, names, data = b'', b'', b''
    for name, blob in files:
        entries += struct.pack('<QQII', len(data), len(blob), len(names), 0).ljust(0x20, b'\0') + b'\0' * 32
        names += name.encode() + b'\0'
        data += blob
    return b'HFS0' + struct.pack('<III', len(files), len(names), 0) + entries + names + data


def xci(secure_files, partitions=('update', 'normal', 'logo', 'secure'), prefix=extract.GAMECARD_PREFIX):
    """A gamecard image whose secure partition holds secure_files: the header's "HEAD" magic, padding to the fixed
    root HFS0 offset, then the root HFS0 over the partitions."""
    root = 0xf000  # the header's root HFS0 offset, from the header start
    image = bytearray(b'\0' * (prefix + extract.GAMECARD_HEAD)) + b'HEAD'
    image += b'\0' * (extract.GAMECARD_ROOT_FIELD - 4) + struct.pack('<Q', root)
    image += b'\0' * (prefix + root - len(image))
    parts = {name: hfs0([(name + '.bin', b'p' * 16)]) for name in partitions}
    if 'secure' in parts:
        parts['secure'] = hfs0(secure_files)
    return bytes(image + hfs0(list(parts.items())))


with tempfile.TemporaryDirectory() as directory:
    directory = Path(directory)

    # the secure partition's .nca files, as the absolute entries a .nsp gives too
    nca_a, nca_b = b'A' * 0xc00, b'B' * 0x20
    path = directory / 'game.xci'
    for prefix in (extract.GAMECARD_PREFIX, 0):  # with the key area in front, and the usual image without it
        path.write_bytes(xci([('aaaa.nca', nca_a), ('bbbb.cnmt.nca', nca_b)], prefix=prefix))
        with path.open('rb') as f:
            kind, entries = extract.container_entries(f, path.stat().st_size)
            assert kind == 'xci' and [e[0] for e in entries] == ['aaaa.nca', 'bbbb.cnmt.nca'], entries
            for (_, offset, length), want in zip(entries, (nca_a, nca_b)):
                assert extract.read_at(f, offset, length) == want, 'the entry points at its data'

    # no secure partition, no gamecard magic: refused, each with its reason
    path.write_bytes(xci([], partitions=('update', 'normal')))  # (no 'secure' partition)
    with path.open('rb') as f:
        try:
            extract.container_entries(f, path.stat().st_size)
        except ValueError as error:
            assert 'secure' in str(error), error
        else:
            raise AssertionError("a gamecard image without a 'secure' partition must be refused")
    path.write_bytes(b'this is not a switch package at all')
    with path.open('rb') as f:
        try:
            extract.container_entries(f, path.stat().st_size)
        except ValueError as error:
            assert 'Expected a game package' in str(error), error
        else:
            raise AssertionError('a file that is neither PFS0 nor a gamecard image must be refused')

print('the .xci container parsing works (the secure partition gives .nca entries; damaged files are refused)')
