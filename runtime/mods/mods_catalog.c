// GameBanana mod list for the launcher. One Index request returns name, author, category and preview for every mod;
// the list is cached as JSON so a later launch (or an offline one) needs no network. The download file is resolved
// separately, once, when the player installs.
#include "mods_catalog.h"

#include "mods_http.h"
#include "mods_json.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

enum { LIST_CAP = 50, BUF_CAP = 4 << 20, CACHE_TTL = 3600 };

typedef struct { char *buf; size_t len, cap; } Buf;

static bool buf_sink(const void *p, size_t n, uint64_t total, void *u) {
    (void)total;
    Buf *b = (Buf *)u;
    if (b->len + n + 1 > b->cap) return false;
    memcpy(b->buf + b->len, p, n);
    b->len += n;
    b->buf[b->len] = 0;
    return true;
}

static bool fetch(const char *url, Buf *b, char *err, size_t err_size) {
    b->buf = (char *)malloc(BUF_CAP);
    if (!b->buf) { snprintf(err, err_size, "the mod list couldn't be read"); return false; }
    b->len = 0, b->cap = BUF_CAP;
    ModsHttpOpts opts;
    mods_http_defaults(&opts);
    opts.max_bytes = BUF_CAP;
    opts.timeout_ms = 20000;
    bool ok = mods_http_get(url, &opts, buf_sink, b, err, err_size);
    if (!ok) { free(b->buf); b->buf = NULL; }
    return ok;
}

void mods_catalog_free(ModsCatalog *c) {
    if (!c) return;
    free(c->items);
    c->items = NULL, c->n = c->cap = 0;
}

static bool push(ModsCatalog *c, const ModsCatalogItem *it) {
    if (c->n == c->cap) {
        int cap = c->cap ? c->cap * 2 : 16;
        ModsCatalogItem *items = (ModsCatalogItem *)realloc(c->items, (size_t)cap * sizeof *items);
        if (!items) return false;
        c->items = items, c->cap = cap;
    }
    c->items[c->n++] = *it;
    return true;
}

// Formats runtime/mods/arch_safe.c can unpack. Multi-part rar is not offered: one download would be only a piece.
static bool ends_archive(const char *s) {
    size_t n = strlen(s);
    if (n >= 4 && !strcasecmp(s + n - 4, ".zip")) return true;
    if (n >= 3 && !strcasecmp(s + n - 3, ".7z")) return true;
    if (n < 4 || strcasecmp(s + n - 4, ".rar")) return false;
    for (const char *p = s; p[0] && p[1] && p[2] && p[3]; p++) {  // part1., part01., pack_11part2.: a split archive
        if (tolower((unsigned char)p[0]) != 'p' || tolower((unsigned char)p[1]) != 'a' ||
            tolower((unsigned char)p[2]) != 'r' || tolower((unsigned char)p[3]) != 't')
            continue;
        const char *d = p + 4;
        if (*d < '0' || *d > '9') continue;
        while (*d >= '0' && *d <= '9') d++;
        if (*d == '.') return false;
    }
    return true;
}

// ---------------------------------------------------------------- list (one request)
static void parse_index(const char *text, size_t len, ModsCatalog *c, char *err, size_t err_size) {
    ModsJson j;
    if (!mods_json_parse(text, len, &j, err, err_size)) return;
    for (int i = 0; i < LIST_CAP; i++) {
        char path[128];
        snprintf(path, sizeof path, "_aRecords[%d]/_idRow", i);
        const char *id = mods_json_get(&j, path);
        if (!id) break;
        ModsCatalogItem it;
        memset(&it, 0, sizeof it);
        it.id = (int)strtol(id, NULL, 10);
        snprintf(path, sizeof path, "_aRecords[%d]/_sName", i);
        const char *name = mods_json_get(&j, path);
        if (!name || !*name) continue;
        snprintf(it.name, sizeof it.name, "%s", name);
        snprintf(path, sizeof path, "_aRecords[%d]/_aSubmitter/_sName", i);
        const char *author = mods_json_get(&j, path);
        if (author) snprintf(it.author, sizeof it.author, "%s", author);
        snprintf(path, sizeof path, "_aRecords[%d]/_aRootCategory/_sName", i);
        const char *cat = mods_json_get(&j, path);
        if (cat) snprintf(it.category, sizeof it.category, "%s", cat);
        char path2[160];
        snprintf(path, sizeof path, "_aRecords[%d]/_aPreviewMedia/_aImages[0]/_sBaseUrl", i);
        snprintf(path2, sizeof path2, "_aRecords[%d]/_aPreviewMedia/_aImages[0]/_sFile220", i);
        const char *base = mods_json_get(&j, path), *file = mods_json_get(&j, path2);
        if (base && file && !strncmp(base, "https://", 8))
            snprintf(it.image, sizeof it.image, "%s/%s", base, file);
        if (!push(c, &it)) break;
    }
    mods_json_free(&j);
}

static bool read_all(const char *path, Buf *b) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    if (fseek(f, 0, SEEK_END)) { fclose(f); return false; }
    long sz = ftell(f);
    if (sz < 0) { fclose(f); return false; }
    rewind(f);
    b->len = (size_t)sz, b->cap = b->len + 1;
    b->buf = (char *)malloc(b->cap);
    if (!b->buf || fread(b->buf, 1, b->len, f) != b->len) { free(b->buf); b->buf = NULL; fclose(f); return false; }
    b->buf[b->len] = 0;
    fclose(f);
    return true;
}

static bool cache_fresh(const char *path) {
    struct stat st;
    if (stat(path, &st)) return false;
    return (time_t)st.st_mtime + CACHE_TTL > time(NULL);
}

bool mods_catalog_fetch(ModsCatalog *c, const char *root, char *err, size_t err_size) {
    if (err && err_size) err[0] = 0;
    if (!c) return false;
    mods_catalog_free(c);
    char cache[1100] = {0};
    if (root && *root) snprintf(cache, sizeof cache, "%s/cache/mods/catalog.json", root);
    Buf b = {0};
    bool from_net = false;
    bool got = *cache && cache_fresh(cache) && read_all(cache, &b);
    if (!got) {
        // The filtered v11 list carries every SS HD mod in one response; the old Core list is a fallback.
        static const char *const url =
            "https://gamebanana.com/apiv11/Mod/Index?_aFilters%5BGeneric_Game%5D=12657&_nPerpage=50&_nPage=1"
            "&_csvProperties=_idRow,_sName,_aSubmitter,_aPreviewMedia,_aRootCategory";
        if (fetch(url, &b, err, err_size)) {
            got = from_net = true;
        } else if (*cache && read_all(cache, &b)) {
            got = true;  // offline or the API is down: an older list still beats an empty page
        }
    }
    if (!got) {
        if (err && err_size && !err[0]) snprintf(err, err_size, "the mod list couldn't be downloaded (check your connection)");
        return false;
    }
    parse_index(b.buf, b.len, c, err, err_size);
    if (from_net && c->n && *cache) {  // a failed or empty response is never cached as fresh
        FILE *f = fopen(cache, "wb");
        if (f) {
            fwrite(b.buf, 1, b.len, f);
            fclose(f);
        }
    }
    free(b.buf);
    if (!c->n) {
        if (err && err_size && !err[0]) snprintf(err, err_size, "no mods were found");
        mods_catalog_free(c);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- one mod's file (install only)
bool mods_catalog_resolve(int id, int *file_id, char *url, size_t url_size, uint64_t *size, char *err,
                          size_t err_size) {
    char link[512] = {0}, api[512];
    snprintf(api, sizeof api,
             "https://api.gamebanana.com/Core/Item/Data?itemtype=Mod&itemid=%d"
             "&fields=Files().aFiles()&return_keys=1&format=json", id);
    Buf b;
    if (!fetch(api, &b, err, err_size)) return false;
    ModsJson j;
    bool ok = mods_json_parse(b.buf, b.len, &j, err, err_size);
    free(b.buf);
    if (!ok) return false;
    int best = 0;
    uint64_t best_time = 0, best_size = 0;
    const char *prefix = "Files().aFiles()/";
    size_t plen = strlen(prefix);
    char path[MODS_JSON_PATH];
    for (int k = 0; k < j.n; k++) {
        const char *p = j.items[k].path;
        if (strncmp(p, prefix, plen)) continue;
        const char *slash = strchr(p + plen, '/');
        if (!slash || strcmp(slash, "/_idRow")) continue;
        char row[32];
        size_t rn = (size_t)(slash - (p + plen));
        if (!rn || rn >= sizeof row) continue;
        memcpy(row, p + plen, rn), row[rn] = 0;
        snprintf(path, sizeof path, "Files().aFiles()/%s/_sFile", row);
        const char *file = mods_json_get(&j, path);
        if (!file || !ends_archive(file)) continue;
        snprintf(path, sizeof path, "Files().aFiles()/%s/_bIsArchived", row);
        const char *archived = mods_json_get(&j, path);
        if (archived && !strcmp(archived, "true")) continue;
        snprintf(path, sizeof path, "Files().aFiles()/%s/_tsDateAdded", row);
        const char *ts = mods_json_get(&j, path);
        uint64_t when = ts ? strtoull(ts, NULL, 10) : 0;
        if (!best || when >= best_time) {
            snprintf(path, sizeof path, "Files().aFiles()/%s/_sDownloadUrl", row);
            const char *dl = mods_json_get(&j, path);
            if (!dl || strncmp(dl, "https://", 8)) continue;
            best = (int)strtol(row, NULL, 10), best_time = when;
            snprintf(link, sizeof link, "%s", dl);
            snprintf(path, sizeof path, "Files().aFiles()/%s/_nFilesize", row);
            const char *sz = mods_json_get(&j, path);
            best_size = sz ? strtoull(sz, NULL, 10) : 0;
        }
    }
    mods_json_free(&j);
    if (!best) {
        if (err && err_size) snprintf(err, err_size, "this mod has no downloadable zip, 7z or rar");
        return false;
    }
    *file_id = best;
    if (size) *size = best_size;
    snprintf(url, url_size, "%s", link);
    return true;
}
