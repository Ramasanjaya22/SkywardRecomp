// Public GameBanana Core API: newest SS HD mods, then one detail call per mod for its newest .zip/.7z/.rar file.
#include "mods_catalog.h"

#include "mods_http.h"
#include "mods_json.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LIST_URLS = 40, BUF_CAP = 2 << 20 };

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
        int cap = c->cap ? c->cap * 2 : 8;
        ModsCatalogItem *items = (ModsCatalogItem *)realloc(c->items, (size_t)cap * sizeof *items);
        if (!items) return false;
        c->items = items, c->cap = cap;
    }
    c->items[c->n++] = *it;
    return true;
}

// "part1.", "part01.", "pack_11part2." ...: one piece of a split rar, which a single download cannot install.
static bool looks_multipart(const char *s) {
    for (const char *p = s; *p; p++) {
        if (tolower((unsigned char)p[0]) != 'p' || tolower((unsigned char)p[1]) != 'a' ||
            tolower((unsigned char)p[2]) != 'r' || tolower((unsigned char)p[3]) != 't')
            continue;
        const char *d = p + 4;
        if (*d < '0' || *d > '9') continue;
        while (*d >= '0' && *d <= '9') d++;
        if (*d == '.') return true;
    }
    return false;
}

// Formats runtime/mods/arch_safe.c can unpack. Multi-part rar (part1/part2) is not offered: one download would be
// only a piece of the mod, and the plain "couldn't be unpacked" refusal is worse than not listing it.
static bool ends_archive(const char *s) {
    size_t n = strlen(s);
    if (n >= 4 && !strcasecmp(s + n - 4, ".zip")) return true;
    if (n >= 3 && !strcasecmp(s + n - 3, ".7z")) return true;
    if (n >= 4 && !strcasecmp(s + n - 4, ".rar")) return !looks_multipart(s);
    return false;
}

// GameBanana descriptions are HTML: keep the text, drop tags, collapse whitespace, stop at the buffer.
static void plain_blurb(const char *html, char *out, size_t n) {
    size_t k = 0;
    bool in_tag = false, space = false;
    for (const char *c = html; *c && k + 1 < n; c++) {
        if (*c == '<') { in_tag = true; continue; }
        if (*c == '>') { in_tag = false, space = true; continue; }
        if (in_tag) continue;
        if (*c == '\r' || *c == '\n' || *c == '\t' || *c == ' ') { space = true; continue; }
        if (space && k) out[k++] = ' ';
        space = false;
        out[k++] = *c;
    }
    out[k] = 0;
}

static bool detail(int id, ModsCatalogItem *out) {
    char url[512], err[256];
    snprintf(url, sizeof url,
             "https://api.gamebanana.com/Core/Item/Data?itemtype=Mod&itemid=%d"
             "&fields=name,description,Owner().name,Preview().sSubFeedImageUrl(),Files().aFiles()"
             "&return_keys=1&format=json", id);
    Buf b;
    if (!fetch(url, &b, err, sizeof err)) return false;
    ModsJson j;
    bool ok = mods_json_parse(b.buf, b.len, &j, err, sizeof err);
    free(b.buf);
    if (!ok) return false;
    const char *name = mods_json_get(&j, "name");
    if (!name || !*name) { mods_json_free(&j); return false; }
    memset(out, 0, sizeof *out);
    snprintf(out->name, sizeof out->name, "%s", name);
    const char *desc = mods_json_get(&j, "description");
    if (desc) plain_blurb(desc, out->desc, sizeof out->desc);
    const char *owner = mods_json_get(&j, "Owner().name");
    if (owner) snprintf(out->author, sizeof out->author, "%s", owner);
    const char *img = mods_json_get(&j, "Preview().sSubFeedImageUrl()");
    if (img && !strncmp(img, "https://", 8)) snprintf(out->image, sizeof out->image, "%s", img);
    out->id = id;
    char path[MODS_JSON_PATH];
    int best = 0;
    uint64_t best_time = 0;
    const char *prefix = "Files().aFiles()/";
    size_t plen = strlen(prefix);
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
            const char *link = mods_json_get(&j, path);
            if (!link || strncmp(link, "https://", 8)) continue;
            best = (int)strtol(row, NULL, 10), best_time = when;
            snprintf(out->file, sizeof out->file, "%s", file);
            snprintf(out->url, sizeof out->url, "%s", link);
            snprintf(path, sizeof path, "Files().aFiles()/%s/_nFilesize", row);
            const char *size = mods_json_get(&j, path);
            out->size = size ? strtoull(size, NULL, 10) : 0;
        }
    }
    mods_json_free(&j);
    return best != 0;
}

bool mods_catalog_fetch(ModsCatalog *c, char *err, size_t err_size) {
    if (err && err_size) err[0] = 0;
    if (!c) return false;
    mods_catalog_free(c);
    // The filtered v11 list covers all 34 SS HD mods; the old Core list is a fallback for API changes.
    static const char *const lists[] = {
        "https://gamebanana.com/apiv11/Mod/Index?_aFilters%5BGeneric_Game%5D=12657&_nPerpage=50&_nPage=1",
        "https://api.gamebanana.com/Core/List/New?page=1&itemtype=Mod&gameid=12657&format=json",
    };
    Buf b;
    bool v11 = true;
    if (!fetch(lists[0], &b, err, err_size)) {
        v11 = false;
        if (!fetch(lists[1], &b, err, err_size)) {
            if (err && err_size) snprintf(err, err_size, "the mod list couldn't be downloaded (check your connection)");
            return false;
        }
    }
    ModsJson j;
    bool ok = mods_json_parse(b.buf, b.len, &j, err, err_size);
    free(b.buf);
    if (!ok) return false;
    for (int i = 0; i < LIST_URLS; i++) {
        char path[96];
        if (v11) snprintf(path, sizeof path, "_aRecords[%d]/_idRow", i);
        else snprintf(path, sizeof path, "[%d][1]", i);
        const char *id = mods_json_get(&j, path);
        if (!id) break;
        if (!v11) {
            snprintf(path, sizeof path, "[%d][0]", i);
            const char *type = mods_json_get(&j, path);
            if (!type || strcmp(type, "Mod")) continue;
        }
        ModsCatalogItem it;
        if (detail((int)strtol(id, NULL, 10), &it) && !push(c, &it)) break;
    }
    mods_json_free(&j);
    if (!c->n) {
        if (err && err_size) snprintf(err, err_size, "no downloadable mods were found");
        mods_catalog_free(c);
        return false;
    }
    return true;
}
