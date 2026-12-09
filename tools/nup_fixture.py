"""Builds small NUP files for the tests, from the specification (https://github.com/a55uka/nup, SPEC.md, 1.0-draft), with
no game data. `build_nup([package, ...])` returns the file's bytes; a package is a dict:
    {'title': int, 'kind': 0 base | 1 update | 2 add-on, 'version': int, 'standalone': bool,
     'exefs': {name: bytes} or None, 'romfs': {'dir/file': bytes} or None}
Files that shrink are stored as zstd when `compress` is set and a zstd library is there (stdlib or `zstandard`)."""
import hashlib
import struct


def zstd_compress(data):
    try:
        from compression import zstd
        return zstd.compress(data)
    except ImportError:
        pass
    try:
        import zstandard
    except ImportError:
        return None
    return zstandard.ZstdCompressor(level=3, write_content_size=True).compress(data)


class _Tree:
    def __init__(self, nodes):
        self.dirs, self.files = [], []  # dirs: [name, [children node ids as ('d'|'f', index)]]
        self.root = self._dir('', nodes)

    def _dir(self, name, tree):
        index = len(self.dirs)
        self.dirs.append([name, []])
        entries = []
        for key in sorted(tree, key=lambda k: k.encode()):
            value = tree[key]
            if isinstance(value, dict):
                entries.append(('d', self._dir(key, value)))
            else:
                self.files.append((key, value))
                entries.append(('f', len(self.files) - 1))
        self.dirs[index][1] = entries
        return index


def _nest(flat):
    root = {}
    for path, data in flat.items():
        parts = path.split('/')
        node = root
        for part in parts[:-1]:
            node = node.setdefault(part, {})
        node[parts[-1]] = data
    return root


def build_nup(packages, compress=False, corrupt_file=None):
    """corrupt_file: a file name whose stored bytes get one bit flipped after its checksum was taken (a damaged NUP)."""
    pool, pool_at = bytearray(), {}

    def string(text):
        raw = text.encode()
        if raw not in pool_at:
            pool_at[raw] = len(pool)
            pool.extend(raw)
        return pool_at[raw], len(raw)

    dirs, files, records = [], [], []
    blob = bytearray()
    for index, package in enumerate(packages):
        top = {}
        if package.get('exefs') is not None:
            top['exefs'] = _nest(package['exefs'])
        if package.get('romfs') is not None:
            top['romfs'] = _nest(package['romfs'])
        tree = _Tree(top)
        dir_base, file_base = len(dirs), len(files)
        # (a node id is a dir index, or dir_count + a file index: the global dir count is known only at the end, so the
        # entries keep their kind until then)
        for name, entries in tree.dirs:
            dirs.append((name, [(kind, dir_base + i if kind == 'd' else file_base + i) for kind, i in entries]))
        for name, data in tree.files:
            stored, codec = data, 0
            if compress and data:
                packed = zstd_compress(data)
                if packed is not None and len(packed) < len(data):
                    stored, codec = packed, 1
            if corrupt_file == name and stored:
                stored = bytes([stored[0] ^ 1]) + stored[1:]
            at = 0
            if stored:
                blob.extend(b'\0' * (-len(blob) % 16))
                at = len(blob)
                blob.extend(stored)
            files.append((name, len(data), at, len(stored), hashlib.sha256(data).digest(), codec))
        top_dirs = {tree.dirs[i][0]: dir_base + i for kind, i in tree.dirs[tree.root][1] if kind == 'd'}
        records.append((package, dir_base + tree.root, top_dirs.get('exefs') if package.get('exefs') is not None else None,
                        top_dirs.get('romfs') if package.get('romfs') is not None else None))
    dir_count = len(dirs)
    slots = []
    dir_bytes = bytearray()
    for name, entries in dirs:
        off, length = string(name)
        dir_bytes += struct.pack('<IIIIQ', off, length, len(slots), len(entries), 0)
        slots += [i if kind == 'd' else dir_count + i for kind, i in entries]
    pkg_bytes = bytearray()
    for package, root, exefs, romfs in records:
        pkg_bytes += struct.pack('<QIIIIBBHIQI20s', package['title'], root, 0xFFFFFFFF if exefs is None else exefs,
                                 0xFFFFFFFF if romfs is None else romfs, package.get('version', 0), package['kind'],
                                 1 if package.get('standalone') else 0, 0, 0, 0, 0, bytes(20))
    names = [string(name) for name, *_ in files]
    toc_size = 0x30 + len(pkg_bytes) + len(dir_bytes) + 0x50 * len(files) + 4 * len(slots) + len(pool)
    blob_offset = (HEADER + toc_size + 15) // 16 * 16
    file_bytes = bytearray()
    for (name, size, at, stored, sha, codec), (off, length) in zip(files, names):
        file_bytes += struct.pack('<IIQQQ32sBBH12s', off, length, size, blob_offset + at if stored else 0, stored, sha,
                                  codec, 0, 0, bytes(12))
    pool_off = 0x30 + len(pkg_bytes) + len(dir_bytes) + len(file_bytes) + 4 * len(slots)
    toc = (b'TOC\x01' + struct.pack('<IQQQQQ', len(packages), dir_count, len(files), pool_off, len(pool), 0) +
           bytes(pkg_bytes) + bytes(dir_bytes) + bytes(file_bytes) + struct.pack(f'<{len(slots)}I', *slots) + bytes(pool))
    assert len(toc) == toc_size, (len(toc), toc_size)
    uuid = hashlib.sha256(b''.join(struct.pack('<QIB', p['title'], p.get('version', 0), p['kind']) for p in packages)).digest()[:16]
    file_size = blob_offset + len(blob)
    sb = (b'NUP\x01' + struct.pack('<HHQQ', HEADER, 1, HEADER, len(toc)) + hashlib.sha256(toc).digest() +
          struct.pack('<QQII', blob_offset, file_size, len(packages), 0) + uuid + bytes(32))
    assert len(sb) == HEADER
    return sb + toc + b'\0' * (blob_offset - HEADER - len(toc)) + bytes(blob)


HEADER = 0x80
