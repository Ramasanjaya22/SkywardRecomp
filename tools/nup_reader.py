"""A reader for NUP (NX Package) files: the container format for unencrypted Switch game dumps, version 1.0-draft
(https://github.com/a55uka/nup, SPEC.md, MIT). Written here from that specification; it reads a file's packages (base,
update, add-on) and their ExeFS / RomFS trees, and checks what the spec says a reader must: the superblock, the TOC's
SHA-256, every offset and size against the file, unknown codecs / kinds / flags, and each file's SHA-256 as it is read.

Nothing in a NUP is encrypted, so no key is involved. Zstandard (codec 1) comes from the stdlib's compression.zstd
(Python 3.14+) or the `zstandard` package, whichever is installed; a NUP with only raw files needs neither.
"""
import hashlib
import struct
from dataclasses import dataclass

MAGIC = b'NUP\x01'
HEADER_SIZE = 0x80
TOC_MAGIC = b'TOC\x01'
NO_DIR = 0xFFFFFFFF
KIND_BASE, KIND_UPDATE, KIND_ADDON = 0, 1, 2
KIND_NAMES = {0: 'base', 1: 'update', 2: 'add-on', 3: 'add-on update', 4: 'system'}
CODEC_RAW, CODEC_ZSTD = 0, 1
MAX_TOC = 256 << 20  # a TOC this big is a corrupt file, not a game
CHUNK = 1 << 20


class NupError(ValueError):
    """The file is not a usable NUP; the message says why in plain words."""


def _require(condition, message):
    if not condition:
        raise NupError(message)


@dataclass(frozen=True)
class Package:
    index: int
    title_id: int
    root_dir: int
    exefs_dir: int
    romfs_dir: int
    version: int
    kind: int
    flags: int

    @property
    def kind_name(self):
        return KIND_NAMES.get(self.kind, f'kind {self.kind}')

    @property
    def standalone_update(self):
        return bool(self.flags & 1)


@dataclass(frozen=True)
class FileNode:
    name: str
    size: int
    extent_offset: int
    extent_size: int
    sha256: bytes
    codec: int


def _decompressor():
    try:
        from compression import zstd  # Python 3.14+
        return zstd.ZstdDecompressor()
    except ImportError:
        pass
    try:
        import zstandard
    except ImportError:
        raise NupError('This NUP has compressed files and the extractor has no Zstandard support: install the '
                       '"zstandard" Python package (python -m pip install zstandard).') from None
    return zstandard.ZstdDecompressor().decompressobj()


def _name(blob):
    try:
        text = blob.decode('utf-8')
    except UnicodeDecodeError:
        raise NupError('A name in the file is not valid UTF-8') from None
    # names are labels, never paths (SPEC 6.1.5): one that could leave its folder is refused
    _require(text not in ('', '.', '..') and not any(c in text for c in '/\\\0'), f'Unsafe name in the file: {text!r}')
    return text


class Nup:
    """An open NUP. Use as a context manager (or call close())."""

    def __init__(self, path):
        self.path = path
        self._f = open(path, 'rb')
        try:
            self._load()
        except Exception:
            self._f.close()
            raise

    def close(self):
        self._f.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    # ---- parsing
    def _read(self, offset, size):
        self._f.seek(offset)
        data = self._f.read(size)
        _require(len(data) == size, 'The file is cut short (an incomplete download or copy?)')
        return data

    def _load(self):
        self._f.seek(0, 2)
        actual = self._f.tell()
        _require(actual >= HEADER_SIZE, 'Too small to be a NUP')
        sb = self._read(0, HEADER_SIZE)
        _require(sb[:4] == MAGIC, 'Not a NUP file (wrong magic), or a NUP of a newer major version')
        header_size, header_version, toc_offset, toc_size = struct.unpack_from('<HHQQ', sb, 4)
        toc_sha = sb[0x18:0x38]
        blob_offset, file_size, package_count, flags = struct.unpack_from('<QQII', sb, 0x38)
        _require(header_size >= HEADER_SIZE and toc_offset == header_size, 'Damaged NUP header')
        _require(blob_offset % 16 == 0 and blob_offset >= toc_offset + toc_size, 'Damaged NUP layout')
        _require(file_size == actual, f'The file is {actual} bytes but says it is {file_size}: an incomplete download or copy?')
        _require(toc_offset + toc_size <= file_size and 0x30 <= toc_size <= MAX_TOC, 'Damaged NUP table of contents')
        _require(package_count >= 1, 'The NUP has no packages')
        _require(flags == 0, 'The NUP uses features this reader does not know')
        toc = self._read(toc_offset, toc_size)
        _require(hashlib.sha256(toc).digest() == toc_sha, "The NUP's table of contents is damaged (checksum mismatch)")
        _require(toc[:4] == TOC_MAGIC, 'Damaged NUP table of contents')
        n_pkg, dir_count, file_count, pool_off, pool_size = struct.unpack_from('<IQQQQ', toc, 4)
        _require(n_pkg == package_count, 'Damaged NUP table of contents')
        pkg_at = 0x30
        dir_at = pkg_at + 0x40 * n_pkg
        file_at = dir_at + 0x18 * dir_count
        child_at = file_at + 0x50 * file_count
        _require(dir_count < 1 << 24 and file_count < 1 << 24 and child_at <= toc_size and
                 pool_off + pool_size <= toc_size, 'Damaged NUP table of contents')
        self.blob_offset, self.file_size = blob_offset, file_size
        self._pool = toc[pool_off:pool_off + pool_size]
        self.packages = []
        for i in range(n_pkg):
            title, root, exefs, romfs, version, kind, pflags = struct.unpack_from('<QIIIIBB', toc, pkg_at + 0x40 * i)
            _require(kind < 5, f'Package {i} is of a kind this reader does not know ({kind})')
            for d in (root, exefs, romfs):
                _require(d == NO_DIR or d < dir_count, 'Damaged NUP package record')
            _require(root < dir_count, 'Damaged NUP package record')
            self.packages.append(Package(i, title, root, exefs, romfs, version, kind, pflags))
        self._dirs = [struct.unpack_from('<IIII', toc, dir_at + 0x18 * i) for i in range(dir_count)]
        self._files = []
        for i in range(file_count):
            name_off, name_len, size, ext_off, ext_size = struct.unpack_from('<IIQQQ', toc, file_at + 0x50 * i)
            sha = toc[file_at + 0x50 * i + 0x20:file_at + 0x50 * i + 0x40]
            codec = toc[file_at + 0x50 * i + 0x40]
            _require(codec in (CODEC_RAW, CODEC_ZSTD), f'A file uses a compression this reader does not know ({codec})')
            if size == 0:
                _require(ext_size == 0 and codec == CODEC_RAW, 'Damaged NUP file record')
            else:
                _require(ext_off % 16 == 0 and blob_offset <= ext_off <= file_size - ext_size,
                         'A file of the NUP lies outside it (damaged)')
                _require(codec != CODEC_RAW or ext_size == size, 'Damaged NUP file record')
            _require(name_off + name_len <= len(self._pool), 'Damaged NUP name table')
            self._files.append(FileNode(_name(self._pool[name_off:name_off + name_len]), size, ext_off, ext_size, sha, codec))
        slots = sum(d[3] for d in self._dirs)
        _require(child_at + 4 * slots <= toc_size, 'Damaged NUP table of contents')
        self._children = struct.unpack_from(f'<{slots}I', toc, child_at)
        for first, count in ((d[2], d[3]) for d in self._dirs):
            _require(first + count <= slots, 'Damaged NUP directory record')
        self._dir_names = [_name(self._pool[d[0]:d[0] + d[1]]) if d[1] else '' for d in self._dirs]

    # ---- trees
    def walk(self, directory):
        """[(path parts tuple, FileNode)] of every file under dirs[directory], sorted. Cycles and repeats are refused."""
        out, seen, todo = [], set(), [(directory, ())]
        while todo:
            index, prefix = todo.pop()
            _require(index not in seen, 'Damaged NUP: a directory appears twice')
            seen.add(index)
            first, count = self._dirs[index][2], self._dirs[index][3]
            for node in self._children[first:first + count]:
                if node < len(self._dirs):
                    todo.append((node, prefix + (self._dir_names[node],)))
                else:
                    _require(node - len(self._dirs) < len(self._files), 'Damaged NUP directory record')
                    file = self._files[node - len(self._dirs)]
                    out.append((prefix + (file.name,), file))
        paths = [p for p, _ in out]
        _require(len(set(paths)) == len(paths), 'Damaged NUP: two files with one name')
        return sorted(out, key=lambda item: item[0])

    def exefs(self, package):
        return self.walk(package.exefs_dir) if package.exefs_dir != NO_DIR else []

    def romfs(self, package):
        return self.walk(package.romfs_dir) if package.romfs_dir != NO_DIR else []

    # ---- contents
    def chunks(self, node):
        """The file's bytes in pieces, decompressed; its SHA-256 is checked before the last piece is handed over."""
        digest, written = hashlib.sha256(), 0
        decoder = _decompressor() if node.codec == CODEC_ZSTD and node.size else None
        offset, left = node.extent_offset, node.extent_size
        pending = None
        while left > 0:
            chunk = self._read(offset, min(CHUNK, left))
            offset, left = offset + len(chunk), left - len(chunk)
            if decoder:
                try:
                    chunk = decoder.decompress(chunk)
                except Exception as error:
                    raise NupError(f'{node.name}: damaged compressed data ({error})') from None
            digest.update(chunk)
            written += len(chunk)
            if pending:
                yield pending
            pending = chunk
        _require(written == node.size and digest.digest() == node.sha256,
                 f'{node.name} does not match its checksum: the NUP is damaged (an incomplete download or copy?)')
        if pending:
            yield pending

    def copy_file(self, node, destination):
        """Write the file to destination (a Path), decompressed and checked."""
        destination.parent.mkdir(parents=True, exist_ok=True)
        with destination.open('wb') as out:
            for chunk in self.chunks(node):
                out.write(chunk)

    def read_file(self, node):
        """The whole file's bytes (for small ones: the ExeFS files)."""
        return b''.join(self.chunks(node))


def is_nup(path):
    try:
        with open(path, 'rb') as f:
            return f.read(4) == MAGIC
    except OSError:
        return False
