// Minimal, strict-enough JSON flattening parser. It does not allocate per node: scalars go into one growable array
// with fixed-size path/value copies. That is enough for GameBanana's list and item responses and keeps the launcher's
// dependency list unchanged.
#include "mods_json.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_DEPTH = 16, MAX_ITEMS = 20000, MAX_INPUT = 4 << 20 };

typedef struct {
    const char *p, *end;
    ModsJson *out;
    char err[128];
    int depth;
} Parser;

static bool fail(Parser *ps, const char *why) {
    if (!ps->err[0]) snprintf(ps->err, sizeof ps->err, "%s", why);
    return false;
}

static void skip(Parser *ps) {
    while (ps->p < ps->end && (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\r' || *ps->p == '\n')) ps->p++;
}

static bool add(Parser *ps, const char *path, const char *value, bool is_string) {
    ModsJson *j = ps->out;
    if (j->n >= MAX_ITEMS) return fail(ps, "the mod list has too many entries");
    if (j->n == j->cap) {
        int cap = j->cap ? j->cap * 2 : 32;
        ModsJsonItem *items = (ModsJsonItem *)realloc(j->items, (size_t)cap * sizeof *items);
        if (!items) return fail(ps, "the mod list couldn't be read");
        j->items = items, j->cap = cap;
    }
    ModsJsonItem *it = &j->items[j->n++];
    snprintf(it->path, sizeof it->path, "%s", path);
    snprintf(it->value, sizeof it->value, "%s", value);
    it->is_string = is_string;
    return true;
}

static int hex4(Parser *ps) {
    int v = 0;
    for (int i = 0; i < 4; i++) {
        if (ps->p >= ps->end) return -1;
        char c = *ps->p++;
        v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0';
        else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
        else return -1;
    }
    return v;
}

static size_t utf8(char *d, unsigned cp) {
    if (cp < 0x80) { d[0] = (char)cp; return 1; }
    if (cp < 0x800) { d[0] = (char)(0xc0 | (cp >> 6)); d[1] = (char)(0x80 | (cp & 63)); return 2; }
    if (cp < 0x10000) {
        d[0] = (char)(0xe0 | (cp >> 12)); d[1] = (char)(0x80 | ((cp >> 6) & 63)); d[2] = (char)(0x80 | (cp & 63));
        return 3;
    }
    d[0] = (char)(0xf0 | (cp >> 18)); d[1] = (char)(0x80 | ((cp >> 12) & 63));
    d[2] = (char)(0x80 | ((cp >> 6) & 63)); d[3] = (char)(0x80 | (cp & 63));
    return 4;
}

// Parse a quoted string into value (without the quotes).
static bool string(Parser *ps, char *value, size_t cap) {
    if (ps->p >= ps->end || *ps->p != '"') return fail(ps, "the mod list wasn't understood");
    ps->p++;
    size_t n = 0;
    while (ps->p < ps->end) {
        unsigned char c = (unsigned char)*ps->p++;
        if (c == '"') {
            value[n < cap ? n : cap - 1] = 0;
            return true;
        }
        if (c == '\\') {
            if (ps->p >= ps->end) break;
            char e = *ps->p++;
            if (e == 'u') {
                int cp = hex4(ps);
                if (cp < 0) break;
                unsigned code = (unsigned)cp;
                if (code >= 0xd800 && code <= 0xdbff && ps->end - ps->p >= 6 && ps->p[0] == '\\' && ps->p[1] == 'u') {
                    ps->p += 2;
                    int lo = hex4(ps);
                    if (lo >= 0xdc00 && lo <= 0xdfff)
                        code = 0x10000 + ((code - 0xd800) << 10) + (unsigned)(lo - 0xdc00);
                }
                char tmp[4];
                size_t m = utf8(tmp, code);
                if (n + m + 1 >= cap) return fail(ps, "a value in the mod list is too long");
                memcpy(value + n, tmp, m), n += m;
                continue;
            }
            switch (e) {
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            default: c = (unsigned char)e; break;
            }
        } else if (c < 0x20) return fail(ps, "the mod list wasn't understood");
        if (n + 2 >= cap) return fail(ps, "a value in the mod list is too long");
        value[n++] = (char)c;
    }
    return fail(ps, "the mod list wasn't understood");
}

static bool value(Parser *ps, const char *path);

static bool object(Parser *ps, const char *path) {
    ps->p++;  // {
    skip(ps);
    if (ps->p < ps->end && *ps->p == '}') { ps->p++; return true; }
    for (;;) {
        char key[MODS_JSON_VALUE];
        if (!string(ps, key, sizeof key)) return false;
        skip(ps);
        if (ps->p >= ps->end || *ps->p != ':') return fail(ps, "the mod list wasn't understood");
        ps->p++;
        skip(ps);
        char child[MODS_JSON_PATH];
        snprintf(child, sizeof child, "%s%s%s", path, *path ? "/" : "", key);
        if (!value(ps, child)) return false;
        skip(ps);
        if (ps->p < ps->end && *ps->p == ',') { ps->p++; skip(ps); continue; }
        if (ps->p < ps->end && *ps->p == '}') { ps->p++; return true; }
        return fail(ps, "the mod list wasn't understood");
    }
}

static bool array(Parser *ps, const char *path) {
    ps->p++;  // [
    skip(ps);
    if (ps->p < ps->end && *ps->p == ']') { ps->p++; return true; }
    int i = 0;
    for (;;) {
        char child[MODS_JSON_PATH];
        snprintf(child, sizeof child, "%s[%d]", path, i++);
        if (!value(ps, child)) return false;
        skip(ps);
        if (ps->p < ps->end && *ps->p == ',') { ps->p++; skip(ps); continue; }
        if (ps->p < ps->end && *ps->p == ']') { ps->p++; return true; }
        return fail(ps, "the mod list wasn't understood");
    }
}

static bool value(Parser *ps, const char *path) {
    skip(ps);
    if (ps->p >= ps->end) return fail(ps, "the mod list wasn't understood");
    if (++ps->depth > MAX_DEPTH) return fail(ps, "the mod list is too deeply nested");
    bool ok = false;
    if (*ps->p == '{') ok = object(ps, path);
    else if (*ps->p == '[') ok = array(ps, path);
    else if (*ps->p == '"') {
        char s[MODS_JSON_VALUE];
        ok = string(ps, s, sizeof s) && add(ps, path, s, true);
    } else if (*ps->p == '-' || isdigit((unsigned char)*ps->p)) {
        const char *start = ps->p;
        while (ps->p < ps->end && (isdigit((unsigned char)*ps->p) || strchr("-+.eE", *ps->p))) ps->p++;
        char num[128];
        size_t n = (size_t)(ps->p - start);
        if (n >= sizeof num) n = sizeof num - 1;
        memcpy(num, start, n), num[n] = 0;
        ok = add(ps, path, num, false);
    } else {
        static const char *const lits[] = {"true", "false", "null"};
        for (size_t i = 0; i < 3; i++) {
            size_t n = strlen(lits[i]);
            if ((size_t)(ps->end - ps->p) >= n && !memcmp(ps->p, lits[i], n)) {
                ps->p += n;
                ok = add(ps, path, lits[i], false);
                break;
            }
        }
        if (!ok) fail(ps, "the mod list wasn't understood");
    }
    ps->depth--;
    return ok;
}

bool mods_json_parse(const char *text, size_t len, ModsJson *out, char *err, size_t err_size) {
    if (err && err_size) err[0] = 0;
    if (!out) return false;
    out->items = NULL, out->n = out->cap = 0;
    if (!text || len > MAX_INPUT) {
        if (err && err_size) snprintf(err, err_size, "the mod list is too large");
        return false;
    }
    Parser ps = {text, text + len, out, {0}, 0};
    bool ok = value(&ps, "");
    skip(&ps);
    if (ok && ps.p != ps.end) ok = fail(&ps, "the mod list wasn't understood");
    if (!ok) {
        mods_json_free(out);
        if (err && err_size) snprintf(err, err_size, "%s", ps.err[0] ? ps.err : "the mod list wasn't understood");
    }
    return ok;
}

const char *mods_json_get(const ModsJson *j, const char *path) {
    if (!j || !path) return NULL;
    for (int i = 0; i < j->n; i++)
        if (!strcmp(j->items[i].path, path)) return j->items[i].value;
    return NULL;
}

bool mods_json_has(const ModsJson *j, const char *path) { return mods_json_get(j, path) != NULL; }

void mods_json_free(ModsJson *j) {
    if (!j) return;
    free(j->items);
    j->items = NULL, j->n = j->cap = 0;
}
