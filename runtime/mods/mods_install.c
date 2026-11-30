// Staging -> installed mod mapper. The runtime already reads <data>/mods/<name>/romfs and <data>/textures; this file
// only places files there, records what it placed in a manifest, and can undo or disable that placement.
#include "mods_install.h"

#include "platform.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>  // strcasecmp (the romfs folder name is matched case-insensitively)
#include <sys/stat.h>

#define P 1024
#define MAX_DEPTH 16
#define MAX_COPY_BYTES (8ull << 30)
#define MAX_COPY_FILES 100000
#define MAX_TEXTURES 4096

#ifdef _WIN32
#define MKDIR(path) mkdir(path, 0755)  // platform/win_compat.h maps this to _mkdir
#else
#define MKDIR(path) mkdir(path, 0755)
#endif

typedef struct {
    char *items;
    int n, count;
} Names;

bool mods_name_disabled(const char *name) { return name && !strncmp(name, "off_", 4); }

static void join(char *out, size_t n, const char *a, const char *b) {
    snprintf(out, n, "%s/%s", a, b);
}

static int mkdirs(const char *path) {
    char p[P];
    snprintf(p, sizeof p, "%s", path);
    for (char *c = p + 1; *c; c++) {
        if (*c != '/' && *c != '\\') continue;
        if (c > p && (c[-1] == ':' || c[-1] == '/' || c[-1] == '\\')) continue;
        char was = *c;
        *c = 0;
        int bad = MKDIR(p) && errno != EEXIST;
        *c = was;
        if (bad) return -1;
    }
    size_t n = strlen(p);
    while (n > 1 && (p[n - 1] == '/' || p[n - 1] == '\\')) p[--n] = 0;
    return MKDIR(p) && errno != EEXIST ? -1 : 0;
}

static bool is_dir(const char *p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}
static bool is_file(const char *p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static void safe_name(const char *title, int source_id, char *out, size_t n) {
    char part[80];
    size_t k = 0;
    for (const char *c = title; *c && k < sizeof part - 1; c++) {
        char ch = *c;
        if (ch >= 'A' && ch <= 'Z') ch += 32;
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) part[k++] = ch;
        else if (ch && k && part[k - 1] != '-' && k < sizeof part - 2) part[k++] = '-';
    }
    while (k && part[k - 1] == '-') k--;
    part[k] = 0;
    if (!*part) snprintf(part, sizeof part, "mod");
    snprintf(out, n, "%d-%s", source_id, part);
}

static bool copy_file(const char *src, const char *dst, uint64_t *total) {
    FILE *in = fopen(src, "rb"), *out = NULL;
    char buf[65536];
    bool ok = false;
    if (!in) goto done;
    out = fopen(dst, "wb");
    if (!out) goto done;
    size_t got;
    while ((got = fread(buf, 1, sizeof buf, in)) > 0) {
        if (*total + got > MAX_COPY_BYTES) goto done;
        if (fwrite(buf, 1, got, out) != got) goto done;
        *total += got;
    }
    ok = !ferror(in);
done:
    if (in) fclose(in);
    if (out) fclose(out);
    if (!ok) remove(dst);
    return ok;
}

static bool copy_tree(const char *src, const char *dst, uint64_t *total, int *files, int depth, char *err,
                      size_t err_size) {
    if (depth > MAX_DEPTH || ++*files > MAX_COPY_FILES) {
        snprintf(err, err_size, "this mod has too many files");
        return false;
    }
    if (mkdirs(dst)) {
        snprintf(err, err_size, "the mod files couldn't be written");
        return false;
    }
    DIR *d = opendir(src);
    if (!d) {
        snprintf(err, err_size, "this mod's files couldn't be read");
        return false;
    }
    struct dirent *e;
    bool ok = true;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char s[P], t[P];
        join(s, sizeof s, src, e->d_name);
        join(t, sizeof t, dst, e->d_name);
        if (is_dir(s)) ok = copy_tree(s, t, total, files, depth + 1, err, err_size);
        else if (is_file(s)) ok = copy_file(s, t, total);
        else continue;  // links and special files are not mod files
        if (!ok) {
            if (!err[0]) snprintf(err, err_size, "the mod files couldn't be written");
            break;
        }
    }
    closedir(d);
    return ok;
}

// The last resort: a zip that wraps its files in folders of its own (<Mod>/<Sub>/romfs, seen on GameBanana). Find the
// romfs folder by name, the way the emulators do (yuzu's FindSubdirectoryCaseless), up to two folders deep.
static bool find_romfs_dir(const char *dir, int depth, char *out, size_t n) {
    if (depth > 2) return false;
    DIR *d = opendir(dir);
    if (!d) return false;
    bool found = false;
    struct dirent *e;
    while (!found && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[P];
        join(p, sizeof p, dir, e->d_name);
        if (!is_dir(p)) continue;
        if (!strcasecmp(e->d_name, "romfs")) { snprintf(out, n, "%s", p); found = true; }
        else found = find_romfs_dir(p, depth + 1, out, n);
    }
    closedir(d);
    return found;
}

static bool romfs_source(const char *staging, char *out, size_t n) {
    static const char *const tails[] = {
        "romfs",
        "mods",
        "atmosphere/contents/01002DA013484000/romfs",
        "contents/01002DA013484000/romfs",
    };
    for (size_t i = 0; i < sizeof tails / sizeof *tails; i++) {
        char p[P];
        join(p, sizeof p, staging, tails[i]);
        if (!is_dir(p)) continue;
        if (i == 1) {  // a mod pack with one mod folder inside: mods/<name>/romfs
            DIR *d = opendir(p);
            if (d) {
                struct dirent *e;
                while ((e = readdir(d))) {
                    char q[P];
                    join(q, sizeof q, p, e->d_name);
                    char r[P];
                    join(r, sizeof r, q, "romfs");
                    if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && is_dir(r)) {
                        snprintf(out, n, "%s", r);
                        closedir(d);
                        return true;
                    }
                }
                closedir(d);
            }
            continue;
        }
        snprintf(out, n, "%s", p);
        return true;
    }
    return find_romfs_dir(staging, 0, out, n);
}

static bool texture_name(const char *name) {
    size_t n = strlen(name);
    if (n < 40) return false;
    bool dds = n > 4 && (!strcmp(name + n - 4, ".dds") || !strcmp(name + n - 4, ".png"));
    if (!dds) return false;
    int hex = 0;
    for (size_t i = 0; i + 4 <= n; i++) {
        char c = name[i];
        bool h = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        hex = h ? hex + 1 : 0;
        if (hex == 32) return true;  // Kenji-NX hash in the file name
    }
    return false;
}

static bool names_have(const Names *names, const char *base) {
    const char *p = names->items;
    for (int i = 0; i < names->count; i++) {
        if (!strcmp(p, base)) return true;
        p += strlen(p) + 1;
    }
    return false;
}

static bool collect_textures(const char *dir, Names *names, int depth) {
    if (depth > MAX_DEPTH) return false;
    DIR *d = opendir(dir);
    if (!d) return false;
    struct dirent *e;
    bool ok = true;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[P];
        join(p, sizeof p, dir, e->d_name);
        if (is_dir(p)) ok = collect_textures(p, names, depth + 1);
        else if (is_file(p) && texture_name(e->d_name) && !names_have(names, e->d_name) && names->count < MAX_TEXTURES) {
            size_t len = strlen(e->d_name) + 1;
            char *more = (char *)realloc(names->items, (size_t)names->n + len);
            if (!more) { ok = false; break; }
            names->items = more;
            memcpy(names->items + names->n, e->d_name, len);
            names->n += (int)len, names->count++;
        }
        if (!ok) break;
    }
    closedir(d);
    return ok;
}

static const char *find_texture(const char *staging, const char *base, char *out, size_t n) {
    DIR *d = opendir(staging);
    if (!d) return NULL;
    struct dirent *e;
    const char *found = NULL;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[P];
        join(p, sizeof p, staging, e->d_name);
        if (is_dir(p)) {
            found = find_texture(p, base, out, n);
            if (found) break;
        } else if (is_file(p) && !strcmp(e->d_name, base)) {
            snprintf(out, n, "%s", p);
            found = out;
            break;
        }
    }
    closedir(d);
    return found;
}

static bool write_manifest(const char *root, const ModsInstalled *m) {
    char path[P];
    snprintf(path, sizeof path, "%s/mods/manifests/%s.txt", root, m->name);
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "name=%s\ntitle=%s\nsource=%d\nfile=%d\ntype=%d\nenabled=%d\nfiles=%s\n", m->name, m->title,
            m->source_id, m->file_id, m->type, m->enabled ? 1 : 0, m->files);
    bool ok = !ferror(f);
    fclose(f);
    return ok;
}

static bool push(ModsInstalledList *l, const ModsInstalled *m) {
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 8;
        ModsInstalled *items = (ModsInstalled *)realloc(l->items, (size_t)cap * sizeof *items);
        if (!items) return false;
        l->items = items, l->cap = cap;
    }
    l->items[l->n++] = *m;
    return true;
}

static bool split_kv(const char *line, char *key, size_t kn, char *val, size_t vn) {
    const char *eq = strchr(line, '=');
    if (!eq) return false;
    size_t k = (size_t)(eq - line);
    if (!k || k >= kn) return false;
    memcpy(key, line, k), key[k] = 0;
    snprintf(val, vn, "%s", eq + 1);
    return true;
}

static bool load_one(const char *path, ModsInstalledList *out) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    ModsInstalled m;
    memset(&m, 0, sizeof m);
    char line[32768];
    while (fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        if (n && line[n - 1] == '\n') line[n - 1] = 0;
        char key[32], val[32768];
        if (!split_kv(line, key, sizeof key, val, sizeof val)) continue;
        if (!strcmp(key, "name")) snprintf(m.name, sizeof m.name, "%s", val);
        else if (!strcmp(key, "title")) snprintf(m.title, sizeof m.title, "%s", val);
        else if (!strcmp(key, "source")) m.source_id = atoi(val);
        else if (!strcmp(key, "file")) m.file_id = atoi(val);
        else if (!strcmp(key, "type")) m.type = atoi(val);
        else if (!strcmp(key, "enabled")) m.enabled = atoi(val) != 0;
        else if (!strcmp(key, "files")) snprintf(m.files, sizeof m.files, "%s", val);
    }
    fclose(f);
    return *m.name && (m.type == MODS_TYPE_ROMFS || m.type == MODS_TYPE_TEXTURES) && push(out, &m);
}

bool mods_installed_load(const char *root, ModsInstalledList *out) {
    if (!out) return false;
    out->items = NULL, out->n = out->cap = 0;
    if (!root) return false;
    char dir[P];
    snprintf(dir, sizeof dir, "%s/mods/manifests", root);
    DIR *d = opendir(dir);
    if (!d) return true;  // a fresh install: nothing to list
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char path[P];
        join(path, sizeof path, dir, e->d_name);
        if (is_file(path)) load_one(path, out);
    }
    closedir(d);
    return true;
}

void mods_installed_free(ModsInstalledList *l) {
    if (!l) return;
    free(l->items);
    l->items = NULL, l->n = l->cap = 0;
}

bool mods_install_from_staging(const char *root, const char *staging, const char *title, int source_id, int file_id,
                               char *err, size_t err_size) {
    if (err && err_size) err[0] = 0;
    if (!root || !staging || !*root || !*staging) {
        if (err && err_size) snprintf(err, err_size, "the mod couldn't be installed");
        return false;
    }
    char manifest_dir[P];
    snprintf(manifest_dir, sizeof manifest_dir, "%s/mods/manifests", root);
    if (mkdirs(manifest_dir)) {
        if (err && err_size) snprintf(err, err_size, "the mod folder couldn't be created");
        return false;
    }
    ModsInstalled m;
    memset(&m, 0, sizeof m);
    m.source_id = source_id, m.file_id = file_id, m.enabled = true;
    snprintf(m.title, sizeof m.title, "%s", title ? title : "Mod");
    char mpath[P];
    safe_name(m.title, source_id, m.name, sizeof m.name);
    snprintf(mpath, sizeof mpath, "%s/mods/manifests/%s.txt", root, m.name);
    if (is_file(mpath)) {
        if (err && err_size) snprintf(err, err_size, "this mod is already installed");
        return false;
    }
    char src[P], target[P];
    uint64_t total = 0;
    int files = 0;
    if (romfs_source(staging, src, sizeof src)) {
        m.type = MODS_TYPE_ROMFS;
        snprintf(target, sizeof target, "%s/mods/%s/romfs", root, m.name);
        if (!copy_tree(src, target, &total, &files, 0, err, err_size) || !files) {
            char parent[P];
            snprintf(parent, sizeof parent, "%s/mods/%s", root, m.name);
            plat_remove_tree(parent);
            if (err && err_size && !err[0]) snprintf(err, err_size, "this mod has no files the launcher can use");
            return false;
        }
    } else {
        Names names = {NULL, 0, 0};
        if (!collect_textures(staging, &names, 0) || !names.count) {
            free(names.items);
            if (err && err_size) snprintf(err, err_size, "this mod isn't a romfs mod or a texture pack");
            return false;
        }
        m.type = MODS_TYPE_TEXTURES;
        snprintf(target, sizeof target, "%s/textures", root);
        if (mkdirs(target)) {
            free(names.items);
            if (err && err_size) snprintf(err, err_size, "the texture folder couldn't be created");
            return false;
        }
        bool ok = true;
        for (int i = 0; i < names.count; i++) {
            const char *base = names.items + (i ? 0 : 0);  // names are NUL-separated in order
            for (int k = 0; k < i; k++) base += strlen(base) + 1;
            char dst[P], found[P];
            join(dst, sizeof dst, target, base);
            if (strlen(m.files) + strlen(base) + 2 >= sizeof m.files) {
                if (err && err_size) snprintf(err, err_size, "this texture pack has too many files");
                ok = false; break;
            }
            if (is_file(dst)) { ok = false; break; }
            if (!find_texture(staging, base, found, sizeof found) || !copy_file(found, dst, &total)) { ok = false; break; }
            if (*m.files) strcat(m.files, ";");
            strcat(m.files, base);
        }
        free(names.items);
        if (!ok) {
            char *p = m.files;
            for (;;) {
                char *next = strchr(p, ';');
                if (next) *next = 0;
                char dst[P];
                join(dst, sizeof dst, target, p);
                remove(dst);
                if (!next) break;
                p = next + 1;
            }
            if (err && err_size && !err[0]) snprintf(err, err_size, "a texture with that name is already installed");
            return false;
        }
    }
    if (!write_manifest(root, &m)) {
        if (m.type == MODS_TYPE_ROMFS) {
            char parent[P];
            snprintf(parent, sizeof parent, "%s/mods/%s", root, m.name);
            plat_remove_tree(parent);
        } else {
            char *p = m.files;
            for (;;) {
                char *next = strchr(p, ';');
                if (next) *next = 0;
                char dst[P];
                join(dst, sizeof dst, target, p);
                remove(dst);
                if (!next) break;
                p = next + 1;
            }
        }
        if (err && err_size) snprintf(err, err_size, "the mod's install record couldn't be written");
        return false;
    }
    return true;
}

static bool find_manifest(const char *root, const char *name, char *path, size_t n, ModsInstalled *m) {
    if (!name || !*name || strchr(name, '/') || strchr(name, '\\') || strstr(name, "..")) return false;
    char safe[128];
    size_t i = 0;
    for (; i < sizeof safe - 1 && name[i]; i++) {
        char c = name[i];
        safe[i] = ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-') ? c : 0;
        if (!safe[i]) return false;
    }
    safe[i] = 0;
    snprintf(path, n, "%s/mods/manifests/%s.txt", root, safe);
    if (!is_file(path)) return false;
    ModsInstalledList list = {0};
    bool ok = load_one(path, &list) && list.n == 1;
    if (ok) *m = list.items[0];
    mods_installed_free(&list);
    return ok;
}

// Each texture file lives in textures/ when enabled and in mods/off_<name>/ when disabled.
static bool move_textures(const char *root, const ModsInstalled *m, bool enabled) {
    char off[P], src[P], dst[P];
    snprintf(off, sizeof off, "%s/mods/off_%s", root, m->name);
    if (mkdirs(off)) return false;
    char filebuf[sizeof m->files];
    snprintf(filebuf, sizeof filebuf, "%s", m->files);
    char *p = filebuf;
    for (;;) {
        char base[P];
        snprintf(base, sizeof base, "%s", p);
        if (*base) {
            if (enabled) {
                snprintf(src, sizeof src, "%s/mods/off_%s/%s", root, m->name, base);
                snprintf(dst, sizeof dst, "%s/textures/%s", root, base);
            } else {
                snprintf(src, sizeof src, "%s/textures/%s", root, base);
                snprintf(dst, sizeof dst, "%s/%s", off, base);
            }
            if (is_file(src) && rename(src, dst)) return false;
        }
        char *next = strchr(p, ';');
        if (!next) break;
        *next = 0, p = next + 1;
    }
    return true;
}

bool mods_install_set_enabled(const char *root, const char *name, bool enabled, char *err, size_t err_size) {
    if (err && err_size) err[0] = 0;
    char path[P];
    ModsInstalled m;
    if (!root || !find_manifest(root, name, path, sizeof path, &m)) {
        if (err && err_size) snprintf(err, err_size, "that mod isn't installed");
        return false;
    }
    if (m.enabled == enabled) return true;
    bool ok;
    if (m.type == MODS_TYPE_ROMFS) {
        char on[P], off[P];
        snprintf(on, sizeof on, "%s/mods/%s", root, m.name);
        snprintf(off, sizeof off, "%s/mods/off_%s", root, m.name);
        ok = rename(enabled ? off : on, enabled ? on : off) == 0;
    } else ok = move_textures(root, &m, enabled);
    if (!ok) {
        if (err && err_size) snprintf(err, err_size, "the mod couldn't be switched (restart the launcher?)");
        return false;
    }
    m.enabled = enabled;
    if (!write_manifest(root, &m)) {
        if (err && err_size) snprintf(err, err_size, "the mod's install record couldn't be updated");
        return false;
    }
    return true;
}

bool mods_install_remove(const char *root, const char *name, char *err, size_t err_size) {
    if (err && err_size) err[0] = 0;
    char path[P];
    ModsInstalled m;
    if (!root || !find_manifest(root, name, path, sizeof path, &m)) {
        if (err && err_size) snprintf(err, err_size, "that mod isn't installed");
        return false;
    }
    if (m.type == MODS_TYPE_ROMFS) {
        char p[P];
        snprintf(p, sizeof p, "%s/mods/%s", root, m.name);
        plat_remove_tree(p);
        snprintf(p, sizeof p, "%s/mods/off_%s", root, m.name);
        plat_remove_tree(p);
    } else {
        char filebuf[sizeof m.files];
        snprintf(filebuf, sizeof filebuf, "%s", m.files);
        char *p = filebuf;
        for (;;) {
            char target[P];
            if (m.enabled) snprintf(target, sizeof target, "%s/textures/%s", root, p);
            else snprintf(target, sizeof target, "%s/mods/off_%s/%s", root, m.name, p);
            if (*p) remove(target);
            char *next = strchr(p, ';');
            if (!next) break;
            *next = 0, p = next + 1;
        }
        char dir[P];
        snprintf(dir, sizeof dir, "%s/mods/off_%s", root, m.name);
        plat_remove_tree(dir);
    }
    if (remove(path)) {
        if (err && err_size) snprintf(err, err_size, "the mod's install record couldn't be removed");
        return false;
    }
    return true;
}
