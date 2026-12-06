// Safe zip extraction (runtime/zip_safe.h). The archive is untrusted: the central directory is read and checked
// in full before anything is written, every entry lands inside the caller's staging folder, and a refusal removes
// that folder whole - a failed install never leaves half a mod behind.
#include "zip_safe.h"
#include "platform.h"  // (Windows: POSIX mkdir; plat_remove_tree for the cleanup on a refusal)

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

#ifdef _WIN32
#define FSEEK64 _fseeki64
#define FTELL64 _ftelli64
#else
#define FSEEK64 fseeko
#define FTELL64 ftello
#endif

enum {
    SIG_LOCAL = 0x04034b50,
    SIG_CENTRAL = 0x02014b50,
    SIG_EOCD = 0x06054b50,
    EOCD_MIN = 22,                 // the end-of-central-directory record without a comment
    EOCD_MAX = EOCD_MIN + 0xffff,  // a comment may fill 64 KB: read that much from the end to find the record
    CENTRAL_MIN = 46,              // a central-directory record without name, extra field and comment
    CD_MAX = 64 << 20,             // a file list beyond this is refused before it is allocated
    PATH_LEN = 1024,               // staging folder + entry name
    IO_CHUNK = 65536,
};

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// One central-directory record (name copied out: the file list buffer is released before extraction).
typedef struct {
    char name[PATH_LEN];
    uint16_t name_len, flags, method, unix_type;
    uint32_t crc, csize, usize, local_off, rec_len;
    bool is_dir;
} ZipEntry;

// The name comes from the network: refuse anything that could write outside the staging folder. Backslash counts
// as a separator - zips from Windows tools use it, and "a\..\b" escapes just the same. A colon is a drive letter
// ("C:..", drive-relative on Windows) or an alternate data stream, never a mod file.
static bool name_safe(const char *name) {
    if (name[0] == '/' || name[0] == '\\') return false;
    for (const char *c = name; *c; c++)
        if (*c == ':') return false;
    const char *comp = name;
    for (const char *c = name;; c++) {
        if (*c && *c != '/' && *c != '\\') continue;
        if (c - comp == 2 && comp[0] == '.' && comp[1] == '.') return false;
        if (!*c) break;
        comp = c + 1;
    }
    return true;
}

// Windows reads these names as devices whatever the folder around them ("stage/NUL" is the NUL device, not a
// file), so they are refused on every platform: a mod that needs them could not install on Windows anyway.
static bool device_name(const char *name) {
    static const char *const reserved[] = {"con",  "prn",  "aux",  "nul",  "com1", "com2", "com3", "com4",
                                           "com5", "com6", "com7", "com8", "com9", "lpt1", "lpt2", "lpt3",
                                           "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"};
    for (const char *comp = name; *comp;) {
        const char *end = comp;
        while (*end && *end != '/' && *end != '\\') end++;
        size_t base = 0;  // CON.txt is still the console
        while (base < (size_t)(end - comp) && comp[base] != '.') base++;
        for (size_t i = 0; i < sizeof reserved / sizeof *reserved; i++) {
            if (strlen(reserved[i]) != base) continue;
            bool same = true;
            for (size_t j = 0; j < base; j++) {
                char a = comp[j];
                if (a >= 'A' && a <= 'Z') a += 32;
                if (a != reserved[i][j]) same = false;
            }
            if (same) return true;
        }
        comp = *end ? end + 1 : end;
    }
    return false;
}

// Parse the central-directory record at p (end: one past the buffer): fill e, or say why the archive is refused.
static const char *parse_entry(const uint8_t *p, const uint8_t *end, ZipEntry *e) {
    if ((size_t)(end - p) < CENTRAL_MIN || rd32(p) != SIG_CENTRAL) return "the zip archive is damaged";
    e->flags = rd16(p + 8);
    e->method = rd16(p + 10);
    e->crc = rd32(p + 16);
    e->csize = rd32(p + 20);
    e->usize = rd32(p + 24);
    e->name_len = rd16(p + 28);
    e->rec_len = CENTRAL_MIN + (uint32_t)rd16(p + 28) + rd16(p + 30) + rd16(p + 32);
    e->unix_type = (uint16_t)((rd32(p + 38) >> 16) & 0xf000);  // external attributes: a Unix maker's file type
    e->local_off = rd32(p + 42);
    if ((size_t)(end - p) < e->rec_len) return "the zip archive is damaged";
    if (!e->name_len) return "the zip archive is damaged";
    if (e->name_len >= PATH_LEN) return "a file name in the zip archive is too long";
    memcpy(e->name, p + CENTRAL_MIN, e->name_len);
    e->name[e->name_len] = 0;
    // zip64 keeps a big archive's real sizes in the extra field and marks these as 0xffffffff: not read here
    if (e->csize == 0xffffffffu || e->usize == 0xffffffffu || e->local_off == 0xffffffffu)
        return "the zip archive is in an unsupported format";
    if (e->flags & 1) return "the zip archive is password-protected";
    if (e->method != 0 && e->method != 8)
        return "the zip archive uses a compression method this launcher doesn't support";
    // Only regular files and folders come out: a link would point at and a special file would replace whatever
    // the archive likes outside of what it is allowed to touch.
    if (e->unix_type == 0xa000) return "the zip archive contains a link";
    if (e->unix_type && e->unix_type != 0x8000 && e->unix_type != 0x4000)
        return "the zip archive contains a special file";
    if (!name_safe(e->name)) return "an entry name in the zip archive escapes the staging folder";
    if (device_name(e->name)) return "an entry name in the zip archive isn't allowed";
    e->is_dir = e->name[e->name_len - 1] == '/' || e->name[e->name_len - 1] == '\\' || e->unix_type == 0x4000;
    return NULL;
}

// Make every folder along path (paths.c does the same): the archive carries folder entries only sometimes.
static int mkdirs(const char *path) {
    char p[PATH_LEN];
    snprintf(p, sizeof p, "%s", path);
    for (char *c = p + 1; *c; c++) {
        if (*c != '/' && *c != '\\') continue;
        // "C:/..." and doubled separators have no directory to create at the prefix: mkdir("C:") fails ENOENT on
        // Windows, which would make every absolute staging path look unwritable.
        if (c > p && (c[-1] == ':' || c[-1] == '/' || c[-1] == '\\')) continue;
        char was = *c;
        *c = 0;
        int bad = mkdir(p, 0755) && errno != EEXIST;
        *c = was;
        if (bad) return -1;
    }
    size_t n = strlen(p);  // a folder entry ends in a separator; a trailing one is not a name Windows mkdir takes
    while (n > 1 && (p[n - 1] == '/' || p[n - 1] == '\\')) p[--n] = 0;
    return mkdir(p, 0755) && errno != EEXIST ? -1 : 0;
}

// Copy one entry's data out of the archive into out: stored (0) as it is, deflate (8) through zlib's raw
// inflater. Sizes and the checksum come from the central directory - a stream that disagrees with them is what a
// lying archive looks like, and it is refused here (its bytes never reach a complete file).
static const char *stream_entry(FILE *f, const ZipEntry *e, FILE *out) {
    uint8_t in[IO_CHUNK], buf[IO_CHUNK];
    uLong crc = crc32(0L, Z_NULL, 0);
    uint32_t produced = 0;
    int64_t remaining = e->csize;
    if (e->method == 0) {
        if (e->csize != e->usize) return "the zip archive is damaged";
        while (remaining > 0) {
            size_t want = remaining < (int64_t)sizeof in ? (size_t)remaining : sizeof in;
            size_t got = fread(in, 1, want, f);
            if (!got) return "the zip archive is damaged";
            if (fwrite(in, 1, got, out) != got) return "the extracted files couldn't be written";
            crc = crc32(crc, in, (uInt)got);
            produced += (uint32_t)got;
            remaining -= (int64_t)got;
        }
    } else {
        z_stream zs;
        memset(&zs, 0, sizeof zs);
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return "the zip archive couldn't be unpacked";
        const char *why = NULL;
        for (;;) {
            if (!zs.avail_in && remaining > 0) {
                size_t want = remaining < (int64_t)sizeof in ? (size_t)remaining : sizeof in;
                size_t got = fread(in, 1, want, f);
                if (!got) { why = "the zip archive is damaged"; break; }
                zs.next_in = in;
                zs.avail_in = (uInt)got;
                remaining -= (int64_t)got;
            }
            zs.next_out = buf;
            zs.avail_out = sizeof buf;
            // (not Z_FINISH on the last read: when the output outgrows buf it returns Z_BUF_ERROR, not Z_OK)
            int ret = inflate(&zs, Z_NO_FLUSH);
            size_t have = sizeof buf - zs.avail_out;
            // More than the central directory promised: the size the caps were checked against was a lie
            if (produced + have > e->usize) { why = "the zip archive is damaged"; break; }
            if (have && fwrite(buf, 1, have, out) != have) {
                why = "the extracted files couldn't be written";
                break;
            }
            if (have) {
                crc = crc32(crc, buf, (uInt)have);
                produced += (uint32_t)have;
            }
            if (ret == Z_STREAM_END) break;
            // Z_FINISH answers Z_BUF_ERROR when the output buffer filled before the stream ended: call again. A stream that
            // really stopped is caught by the no-progress test below.
            if (ret != Z_OK && ret != Z_BUF_ERROR) { why = "the zip archive is damaged"; break; }
            if (!have && !zs.avail_in && !remaining) {  // no progress left in the data: not a whole stream
                why = "the zip archive is damaged";
                break;
            }
        }
        inflateEnd(&zs);
        if (why) return why;
    }
    if (produced != e->usize || (uint32_t)crc != e->crc) return "the zip archive is damaged";
    return NULL;
}

void zip_safe_default_limits(ZipSafeLimits *limits) {
    limits->max_bytes = 4ull << 30;  // a texture pack fits; anything larger is not a mod
    limits->max_files = 100000;
}

bool zip_safe_extract(const char *zip_path, const char *staging_dir, const ZipSafeLimits *limits, char *err,
                      size_t err_size) {
    const char *why = NULL;
    FILE *f = NULL;
    uint8_t *tail = NULL, *cd = NULL;
    bool staging_usable = false;
    if (err && err_size) err[0] = 0;
    ZipSafeLimits defaults;
    if (!limits) {
        zip_safe_default_limits(&defaults);
        limits = &defaults;
    }

    if (!staging_dir || !*staging_dir || strlen(staging_dir) >= PATH_LEN) {
        why = "couldn't create the staging folder";
        goto out;  // (nothing to clean: the folder was never usable)
    }
    staging_usable = true;
    if (!zip_path || !*zip_path) {
        why = "the downloaded file couldn't be read";
        goto out;
    }

    f = fopen(zip_path, "rb");
    if (!f) {
        why = "the downloaded file couldn't be read";
        goto out;
    }
    if (FSEEK64(f, 0, SEEK_END)) {
        why = "the downloaded file couldn't be read";
        goto out;
    }
    int64_t size = FTELL64(f);
    if (size < 0) {
        why = "the downloaded file couldn't be read";
        goto out;
    }
    if (size < EOCD_MIN) {
        why = "the downloaded file isn't a zip archive";
        goto out;
    }

    // The end record sits at the very end (its own comment may fill the 64 KB before it): read that much and
    // scan back for it, so no forward search over a multi-gigabyte download is needed.
    size_t tail_len = size < EOCD_MAX ? (size_t)size : EOCD_MAX;
    tail = (uint8_t *)malloc(tail_len);
    if (!tail || FSEEK64(f, size - (int64_t)tail_len, SEEK_SET) || fread(tail, 1, tail_len, f) != tail_len) {
        why = "the downloaded file couldn't be read";
        goto out;
    }
    int64_t eocd = -1;
    for (size_t i = tail_len - EOCD_MIN + 1; i-- > 0;) {
        if (rd32(tail + i) == SIG_EOCD && i + EOCD_MIN + rd16(tail + i + 20) == tail_len) {
            eocd = (int64_t)i;
            break;
        }
    }
    if (eocd < 0) {
        why = "the downloaded file isn't a zip archive";
        goto out;
    }
    const uint8_t *e = tail + eocd;
    if (rd16(e + 4) || rd16(e + 6)) {  // written from more than one disk: never one file on disk
        why = "the zip archive is in an unsupported format";
        goto out;
    }
    uint32_t entries = rd16(e + 10), cd_size = rd32(e + 12), cd_off = rd32(e + 16);
    if (entries == 0xffff || cd_size == 0xffffffffu || cd_off == 0xffffffffu) {  // zip64 markers
        why = "the zip archive is in an unsupported format";
        goto out;
    }
    if (cd_off > (uint64_t)size || cd_size > (uint64_t)size - cd_off) {
        why = "the zip archive is damaged";
        goto out;
    }
    if (entries > limits->max_files) {
        why = "the zip archive has too many files";
        goto out;
    }
    if (cd_size < (uint64_t)entries * CENTRAL_MIN || cd_size > CD_MAX) {
        why = "the zip archive is damaged";
        goto out;
    }
    cd = cd_size ? (uint8_t *)malloc(cd_size) : NULL;
    if (cd_size && (!cd || FSEEK64(f, cd_off, SEEK_SET) || fread(cd, 1, cd_size, f) != cd_size)) {
        why = "the downloaded file couldn't be read";
        goto out;
    }

    // First pass over the whole file list: every name, method and type checked and what the archive claims it
    // will expand to added up, before a single byte is written.
    uint64_t expanded = 0;
    const uint8_t *p = cd, *end = cd ? cd + cd_size : NULL;
    for (uint32_t i = 0; i < entries; i++) {
        ZipEntry ent;
        const char *bad = parse_entry(p, end, &ent);
        if (bad) {
            why = bad;
            goto out;
        }
        if (ent.usize > limits->max_bytes - expanded) {  // (expanded never grows past max_bytes: checked here)
            why = "the zip archive expands to more data than allowed";
            goto out;
        }
        expanded += ent.usize;
        p += ent.rec_len;
    }

    if (mkdirs(staging_dir)) {
        why = "couldn't create the staging folder";
        goto out;
    }

    // Second pass: seek to each entry's local header and stream it out. The local name and extra field may
    // differ in length from the central copy, so the data offset comes from the local record.
    size_t staging_len = strlen(staging_dir);
    p = cd;
    for (uint32_t i = 0; i < entries; i++) {
        ZipEntry ent;
        const char *bad = parse_entry(p, end, &ent);
        if (bad) {
            why = bad;
            goto out;
        }
        p += ent.rec_len;
        if (staging_len + 1 + ent.name_len + 1 > PATH_LEN) {
            why = "a file name in the zip archive is too long";
            goto out;
        }
        char path[PATH_LEN];
        memcpy(path, staging_dir, staging_len);
        path[staging_len] = '/';
        for (uint32_t k = 0; k < ent.name_len; k++) {  // fold the backslashes Windows tools put in names
            char c = ent.name[k];
            path[staging_len + 1 + k] = c == '\\' ? '/' : c;
        }
        path[staging_len + 1 + ent.name_len] = 0;

        if (ent.is_dir) {
            if (mkdirs(path)) {
                why = "the extracted files couldn't be written";
                goto out;
            }
            continue;
        }
        char dir[PATH_LEN];
        memcpy(dir, path, staging_len + 1 + ent.name_len + 1);
        char *slash = strrchr(dir, '/');  // always one: staging folder + '/' before the name
        *slash = 0;
        if (mkdirs(dir)) {
            why = "the extracted files couldn't be written";
            goto out;
        }

        if (FSEEK64(f, ent.local_off, SEEK_SET)) {
            why = "the zip archive is damaged";
            goto out;
        }
        uint8_t lh[30];
        if (fread(lh, 1, sizeof lh, f) != sizeof lh || rd32(lh) != SIG_LOCAL) {
            why = "the zip archive is damaged";
            goto out;
        }
        int64_t data_off = (int64_t)ent.local_off + 30 + rd16(lh + 26) + rd16(lh + 28);  // (no uint32 wrap)
        if (FSEEK64(f, data_off, SEEK_SET)) {
            why = "the zip archive is damaged";
            goto out;
        }
        FILE *out_file = fopen(path, "wb");
        if (!out_file) {
            why = "the extracted files couldn't be written";
            goto out;
        }
        bad = stream_entry(f, &ent, out_file);
        if (fclose(out_file) && !bad) bad = "the extracted files couldn't be written";
        if (bad) {
            why = bad;
            goto out;
        }
    }

out:
    if (f) fclose(f);
    free(tail);
    free(cd);
    if (why) {
        if (staging_usable) plat_remove_tree(staging_dir);  // a refusal leaves nothing half-extracted
        if (err && err_size) snprintf(err, err_size, "%s", why);
        return false;
    }
    return true;
}
