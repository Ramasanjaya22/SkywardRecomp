#include "reshade_import.h"

#include "platform.h"  // win_compat.h: POSIX mkdir(path, mode) on Windows

#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>  // strcasecmp
#include <sys/stat.h>

#define P 1024
#define MAX_DEPTH 12

static bool is_dir(const char *p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static int mkdirs(const char *path) {
    char p[P];
    snprintf(p, sizeof p, "%s", path);
    for (char *c = p + 1; *c; c++) {
        if (*c != '/' && *c != '\\') continue;
        if (c[-1] == ':' || c[-1] == '/' || c[-1] == '\\') continue;
        char was = *c;
        *c = 0;
        int bad = mkdir(p, 0755) && errno != EEXIST;
        *c = was;
        if (bad) return -1;
    }
    return mkdir(p, 0755) && errno != EEXIST ? -1 : 0;
}

static bool has_ext(const char *name, const char *a, const char *b) {
    const char *dot = strrchr(name, '.');
    return dot && (!strcasecmp(dot, a) || (b && !strcasecmp(dot, b)));
}

static bool is_shader(const char *n) { return has_ext(n, ".fx", ".fxh"); }
static bool is_texture(const char *n) { return has_ext(n, ".png", NULL); }

// Does the preset's first line carry "Techniques="? Other .ini files in a bundle (ReShade.ini, tool configs) don't.
static bool is_preset(const char *path) {
    FILE *f = fopen(path, "rb");
    char line[4096];
    bool ok = f && fgets(line, sizeof line, f) && strstr(line, "Techniques=");
    if (f) fclose(f);
    return ok;
}

typedef struct {
    int files;
    uint64_t bytes;
} Tally;

static bool copy_file(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb"), *out = NULL;
    char buf[65536];
    bool ok = false;
    if (!in) return false;
    out = fopen(dst, "wb");
    if (out) {
        size_t got;
        while ((got = fread(buf, 1, sizeof buf, in)) > 0)
            if (fwrite(buf, 1, got, out) != got) break;
        ok = !got && !ferror(in);
    }
    fclose(in);
    if (out && fclose(out)) ok = false;
    if (!ok) remove(dst);
    return ok;
}

// Walk src for files `want` accepts: tally them, and copy them under dst too when dst is not empty.
static bool walk(const char *src, const char *dst, bool (*want)(const char *), Tally *t, int depth) {
    if (depth > MAX_DEPTH) return true;
    DIR *d = opendir(src);
    if (!d) return true;
    bool ok = true;
    struct dirent *e;
    while (ok && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char s[P], o[P];
        snprintf(s, sizeof s, "%s/%s", src, e->d_name);
        snprintf(o, sizeof o, "%s/%s", dst, e->d_name);
        struct stat st;
        if (stat(s, &st)) continue;
        if (S_ISDIR(st.st_mode)) {
            ok = walk(s, dst[0] ? o : "", want, t, depth + 1);
        } else if (S_ISREG(st.st_mode) && want(e->d_name)) {
            t->files++;
            t->bytes += (uint64_t)st.st_size;
            if (dst[0]) ok = !mkdirs(dst) && copy_file(s, o);
        }
    }
    closedir(d);
    return ok;
}

static int cmp_name(const void *a, const void *b) { return strcasecmp((const char *)a, (const char *)b); }

bool reshade_import_scan(const char *root, ReshadeImportScan *out) {
    memset(out, 0, sizeof *out);
    static const char *const sub[3] = {"presets", "shaders", "textures"};
    char dir[P];
    for (int i = 0; i < 3; i++) {
        snprintf(dir, sizeof dir, "%s/reshade/%s", root, sub[i]);
        if (mkdirs(dir)) return false;
    }
    snprintf(dir, sizeof dir, "%s/reshade/presets", root);
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && (e = readdir(d)) && out->presets_n < RESHADE_IMPORT_MAX_PRESETS) {
        size_t n = strlen(e->d_name);
        // Exact ".ini": the runtime lists and selects presets by that exact name, so "Foo.INI" would show here and never load.
        if (e->d_name[0] == '.' || n < 5 || strcmp(e->d_name + n - 4, ".ini") || n - 4 >= sizeof out->presets[0]) continue;
        memcpy(out->presets[out->presets_n], e->d_name, n - 4);
        out->presets[out->presets_n++][n - 4] = 0;
    }
    if (d) closedir(d);
    qsort(out->presets, (size_t)out->presets_n, sizeof out->presets[0], cmp_name);
    Tally t = {0};
    snprintf(dir, sizeof dir, "%s/reshade/shaders", root);
    walk(dir, "", is_shader, &t, 0);
    out->shaders = t.files;
    t = (Tally){0};
    snprintf(dir, sizeof dir, "%s/reshade/textures", root);
    walk(dir, "", is_texture, &t, 0);
    out->textures = t.files;
    return true;
}

// The folder named `want` (any case) directly inside dir, as a path in out.
static bool find_child(const char *dir, const char *want, char *out, size_t n) {
    DIR *d = opendir(dir);
    struct dirent *e;
    bool found = false;
    while (d && !found && (e = readdir(d))) {
        if (strcasecmp(e->d_name, want)) continue;
        snprintf(out, n, "%s/%s", dir, e->d_name);
        found = is_dir(out);
    }
    if (d) closedir(d);
    return found;
}

// An archive usually extracts into one wrapper folder, so look one level down for reshade-shaders as well.
static bool find_bundle(const char *src, char *base, size_t n) {
    char tmp[P];
    if (find_child(src, "reshade-shaders", tmp, sizeof tmp)) return snprintf(base, n, "%s", src) > 0;
    DIR *d = opendir(src);
    struct dirent *e;
    bool found = false;
    while (d && !found && (e = readdir(d))) {
        char sub[P];
        if (e->d_name[0] == '.') continue;
        snprintf(sub, sizeof sub, "%s/%s", src, e->d_name);
        if (is_dir(sub) && find_child(sub, "reshade-shaders", tmp, sizeof tmp)) found = snprintf(base, n, "%s", sub) > 0;
    }
    if (d) closedir(d);
    return found;
}

// Root *.ini presets of one folder: tally them, and copy them into dst when it is not empty.
static bool ini_pass(const char *dir, const char *dst, Tally *t, int *n) {
    DIR *d = opendir(dir);
    struct dirent *e;
    bool ok = true;
    while (ok && d && (e = readdir(d))) {
        char s[P], o[P];
        struct stat st;
        snprintf(s, sizeof s, "%s/%s", dir, e->d_name);
        if (e->d_name[0] == '.' || !has_ext(e->d_name, ".ini", NULL) || stat(s, &st) || !S_ISREG(st.st_mode) ||
            !is_preset(s))
            continue;
        t->files++, t->bytes += (uint64_t)st.st_size, (*n)++;
        snprintf(o, sizeof o, "%s/%s", dst, e->d_name);
        if (dst[0]) ok = copy_file(s, o);
    }
    if (d) closedir(d);
    return ok;
}

bool reshade_import_stage(const char *root, const char *src_root, int *presets_staged, char *err, size_t err_size) {
    int n = 0;
    if (presets_staged) *presets_staged = 0;
    char base[P] = {0}, shaders[P] = {0}, textures[P] = {0}, rs[P], out[3][P];
    bool bundle = find_bundle(src_root, base, sizeof base);
    bool two = bundle && strcmp(base, src_root);  // the presets may sit in the wrapper folder or beside reshade-shaders
    if (bundle && find_child(base, "reshade-shaders", rs, sizeof rs)) {
        find_child(rs, "Shaders", shaders, sizeof shaders);
        find_child(rs, "Textures", textures, sizeof textures);
    }
    snprintf(out[0], P, "%s/reshade/presets", root);
    snprintf(out[1], P, "%s/reshade/shaders", root);
    snprintf(out[2], P, "%s/reshade/textures", root);

    // Count first, so a refused bundle leaves nothing half-copied.
    Tally t = {0};
    ini_pass(src_root, "", &t, &n);
    if (two) ini_pass(base, "", &t, &n);
    if (*shaders) walk(shaders, "", is_shader, &t, 0);
    if (*textures) walk(textures, "", is_texture, &t, 0);
    if (t.files > RESHADE_IMPORT_MAX_FILES || t.bytes > RESHADE_IMPORT_MAX_BYTES) {
        snprintf(err, err_size, "this ReShade bundle is too big (over %d files or 1 GB)", RESHADE_IMPORT_MAX_FILES);
        return false;
    }
    if (!t.files) return true;  // a textures-only pack: nothing for ReShade, not an error

    n = 0;
    t = (Tally){0};
    bool ok = !mkdirs(out[0]) && ini_pass(src_root, out[0], &t, &n);
    if (ok && two) ok = ini_pass(base, out[0], &t, &n);
    if (ok && *shaders) ok = !mkdirs(out[1]) && walk(shaders, out[1], is_shader, &t, 0);
    if (ok && *textures) ok = !mkdirs(out[2]) && walk(textures, out[2], is_texture, &t, 0);
    if (!ok) {
        snprintf(err, err_size, "the ReShade files couldn't be copied");
        return false;
    }
    if (presets_staged) *presets_staged = n;
    return true;
}

// Like walk's copy, but a file the destination already has is left alone.
static bool seed_walk(const char *src, const char *dst, bool (*want)(const char *), int *added, int depth) {
    if (depth > MAX_DEPTH) return true;
    DIR *d = opendir(src);
    if (!d) return true;
    bool ok = true;
    struct dirent *e;
    while (ok && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char s[P], o[P];
        snprintf(s, sizeof s, "%s/%s", src, e->d_name);
        snprintf(o, sizeof o, "%s/%s", dst, e->d_name);
        struct stat st, have;
        if (stat(s, &st)) continue;
        if (S_ISDIR(st.st_mode)) {
            ok = seed_walk(s, o, want, added, depth + 1);
        } else if (S_ISREG(st.st_mode) && want(e->d_name) && stat(o, &have)) {
            ok = !mkdirs(dst) && copy_file(s, o);
            if (ok) (*added)++;
        }
    }
    closedir(d);
    return ok;
}

static bool is_ini_preset(const char *name) { return has_ext(name, ".ini", NULL); }

static bool read_line(const char *path, char *out, size_t n) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    bool ok = fgets(out, (int)n, f) != NULL;
    fclose(f);
    if (ok) out[strcspn(out, "\r\n")] = 0;
    return ok;
}

bool reshade_import_seed(const char *root, const char *defaults, int *added) {
    int n = 0;
    if (added) *added = 0;
    char version[64], have[64], path[P], dst[P];
    snprintf(path, sizeof path, "%s/version.txt", defaults);
    if (!read_line(path, version, sizeof version) || !version[0]) return true;
    snprintf(dst, sizeof dst, "%s/reshade", root);
    snprintf(path, sizeof path, "%s/defaults.txt", dst);
    if (read_line(path, have, sizeof have) && !strcmp(have, version)) return true;

    bool ok = !mkdirs(dst);
    static const struct { const char *dir; bool (*want)(const char *); } parts[] = {
        {"shaders", is_shader}, {"textures", is_texture}, {"presets", is_ini_preset}};
    for (int i = 0; ok && i < 3; i++) {
        char s[P], o[P];
        snprintf(s, sizeof s, "%s/%s", defaults, parts[i].dir);
        snprintf(o, sizeof o, "%s/%s", dst, parts[i].dir);
        ok = seed_walk(s, o, parts[i].want, &n, 0);
    }
    char notice[P], notice_dst[P];
    struct stat st;
    snprintf(notice, sizeof notice, "%s/NOTICES.md", defaults);
    snprintf(notice_dst, sizeof notice_dst, "%s/NOTICES.md", dst);
    if (ok && !stat(notice, &st) && stat(notice_dst, &st) && (ok = copy_file(notice, notice_dst))) n++;
    if (!ok) return false;
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    ok = fprintf(f, "%s\n", version) > 0;
    if (fclose(f)) ok = false;
    if (added) *added = n;
    return ok;
}

bool reshade_import_remember(const char *root, bool on) {
    char dir[P], path[P];
    snprintf(dir, sizeof dir, "%s/reshade", root);
    if (mkdirs(dir)) return false;
    snprintf(path, sizeof path, "%s/enabled.txt", dir);
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool ok = fputc(on ? '1' : '0', f) != EOF;
    return fclose(f) == 0 && ok;
}

bool reshade_import_wanted(const char *root) {
    char path[P];
    snprintf(path, sizeof path, "%s/reshade/enabled.txt", root);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    const int c = fgetc(f);
    fclose(f);
    return c == '1';
}
