// Browser state, the list worker and independent install jobs. Every public call is safe from the UI thread; only
// snapshot() copies state out. Installs run on their own threads, so the player may start the game while one runs.
#include "mods_manager.h"

#include "arch_safe.h"
#include "mods_catalog.h"
#include "mods_http.h"
#include "mods_install.h"
#include "platform.h"
#include "../reshade_import.h"

#include <dirent.h>
#include <pthread.h>
#include <stdarg.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define P 1024

typedef struct {
    bool used, finished, ok, cancel, folder, cancelled;  // folder: the picked folder itself is the staging (no unzip)
    int id, file_id;
    char title[160], url[512], local[1100], raw_path[256];  // raw_path: url is a plain file, not an archive
    uint64_t done, total, raw_size;
    char status[128], err[256], stage[128];  // stage: the step a failed install stopped on
} Job;

typedef struct {
    char root[P];
    bool ready;
    pthread_mutex_t lock;
    ModsSnapshot s;       // refresh state and the copied lists
    Job jobs[MODS_UI_MAX_JOBS];
    int thumb_ids[8], thumb_n, thumb_running;
} Manager;

static Manager g = {.root = {0},
                    .ready = false,
                    .lock = PTHREAD_MUTEX_INITIALIZER,
                    .s = {0},
                    .jobs = {{0}},
                    .thumb_ids = {0},
                    .thumb_n = 0,
                    .thumb_running = 0};

static void status(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    pthread_mutex_lock(&g.lock);
    vsnprintf(g.s.status, sizeof g.s.status, fmt, ap);
    pthread_mutex_unlock(&g.lock);
    va_end(ap);
}
static void errorf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    pthread_mutex_lock(&g.lock);
    vsnprintf(g.s.error, sizeof g.s.error, fmt, ap);
    g.s.status[0] = 0;
    pthread_mutex_unlock(&g.lock);
    va_end(ap);
}

static void load_installed_locked(void) {
    ModsInstalledList list = {0};
    mods_installed_load(g.root, &list);
    g.s.installed_n = 0;
    for (int i = 0; i < list.n && g.s.installed_n < MODS_UI_MAX_INSTALLED; i++) {
        ModsUiItem *u = &g.s.installed[g.s.installed_n++];
        memset(u, 0, sizeof *u);
        snprintf(u->name, sizeof u->name, "%s", list.items[i].name);
        snprintf(u->title, sizeof u->title, "%s", list.items[i].title);
        u->id = list.items[i].source_id;
        u->file_id = list.items[i].file_id;
        u->type = list.items[i].type;
        u->files_n = list.items[i].files_n;
        u->bytes = list.items[i].bytes;
        u->enabled = list.items[i].enabled;
        u->health = list.items[i].health;
        u->installed = true;
    }
    mods_installed_free(&list);
    for (int i = 0; i < g.s.browse_n; i++)
        for (int k = 0; k < g.s.installed_n; k++)
            if (g.s.browse[i].id && g.s.browse[i].id == g.s.installed[k].id)
                g.s.browse[i].installed = true;
}

void mods_manager_init(const char *data_root) {
    if (g.ready || !data_root) return;
    snprintf(g.root, sizeof g.root, "%s", data_root);
    g.ready = true;
    mods_install_sweep(g.root);  // what a cut-short install left behind never shows in Installed
    pthread_mutex_lock(&g.lock);
    load_installed_locked();
    pthread_mutex_unlock(&g.lock);
}

// ------------------------------------------------------------------ install jobs (async)
static void job_status(Job *j, const char *s) {
    pthread_mutex_lock(&g.lock);
    snprintf(j->status, sizeof j->status, "%s", s);
    pthread_mutex_unlock(&g.lock);
}

static bool job_progress(uint64_t done, uint64_t total, void *user) {
    Job *j = (Job *)user;
    pthread_mutex_lock(&g.lock);
    j->done = done, j->total = total;
    bool keep = !j->cancel;
    pthread_mutex_unlock(&g.lock);
    return keep;
}

typedef struct {
    Job *j;
    uint64_t base, total;  // this part's bytes already counted + the whole set's size
} PartProg;

static bool part_progress(uint64_t done, uint64_t total, void *user) {
    PartProg *p = (PartProg *)user;
    // Direct-URL installs carry no file sizes: the size the server reports is the whole size.
    return job_progress(p->total ? p->base + done : done, p->total ? p->total : total, p->j);
}

// The pack's textures first, then any ReShade presets and shaders the same drop carries (a bundle with none is fine).
static bool install_staged(const char *root, const char *staging, const char *title, int id, int file_id, int replace,
                           char *err, size_t err_size) {
    // The textures are installed by then, so a bundle ReShade refuses (too big) is a note on a finished install, not a
    // failed job: err carries the reason and the caller shows it on the "Installed" line.
    if (!mods_install_from_staging(root, staging, title, id, file_id, replace, err, err_size)) return false;
    reshade_import_stage(root, staging, NULL, err, err_size);
    return true;
}

// Pulls one download into dst. A transfer that stops short of the size the host promised is named as a lost
// connection, so a half file is never unpacked.
static bool fetch_part(const char *url, const char *dst, uint64_t expect, PartProg *pg, char *err, size_t n) {
    ModsHttpOpts o;
    mods_http_defaults(&o);
    o.progress = part_progress, o.user = pg;
    o.max_bytes = 4ull << 30;  // the unpacker applies its own expansion caps too
    if (!mods_http_download(url, dst, &o, err, n)) return false;
    struct stat sb;
    if (expect && (stat(dst, &sb) || (uint64_t)sb.st_size != expect)) {
        remove(dst);
        snprintf(err, n, "the download stopped early (connection lost?): try again");
        return false;
    }
    return true;
}

static bool unpack_into(Job *j, const char *archive, const char *dst, char *err, size_t n) {
    job_status(j, "Extracting...");
    if (mods_unpack(archive, dst, NULL, err, n)) return true;
    if (!err[0]) snprintf(err, n, "the archive is corrupt or incomplete");
    return false;
}

// Every install writes into one staging folder, mods/.staging/<id> (local files: local-<slot>). It is removed on every
// exit path, so a cancelled or failed install leaves nothing half-built for Installed to list.
// A catalog download's part file: "<id>-<file>.arc" for a single archive (its format is sniffed, not named), else the
// server's own name for the part, folder-free. The saved copy under cache/downloads uses the same names.
static void catalog_part_name(int id, const ModsParts *parts, int i, char *out, size_t n) {
    if (parts->n == 1) {
        snprintf(out, n, "%d-%d.arc", id, parts->parts[0].file_id);
        return;
    }
    const char *bs = parts->parts[i].name;
    for (const char *c = bs; *c; c++)
        if (*c == '/' || *c == '\\') bs = c + 1;
    snprintf(out, n, "%s", bs);
}

static void *install_worker(void *arg) {
    Job *j = (Job *)arg;
    char title[160], url[512], local[1100], raw_path[256], err[256] = {0};
    int id, file_id, slot;
    bool folder;
    uint64_t raw_size;
    pthread_mutex_lock(&g.lock);
    snprintf(title, sizeof title, "%s", j->title);
    snprintf(url, sizeof url, "%s", j->url);
    snprintf(local, sizeof local, "%s", j->local);
    snprintf(raw_path, sizeof raw_path, "%s", j->raw_path);
    id = j->id, file_id = j->file_id, folder = j->folder, raw_size = j->raw_size;
    slot = (int)(j - g.jobs);
    pthread_mutex_unlock(&g.lock);

    char mods_dir[P], staging_root[P], stage[P], extract[P], zip[P] = {0}, parts_dir[P];
    snprintf(mods_dir, sizeof mods_dir, "%s/mods", g.root);
    snprintf(staging_root, sizeof staging_root, "%s/.staging", mods_dir);
    if (id) snprintf(stage, sizeof stage, "%s/%d", staging_root, id);
    else snprintf(stage, sizeof stage, "%s/local-%d", staging_root, slot);
    snprintf(extract, sizeof extract, "%s/extract", stage);
    snprintf(parts_dir, sizeof parts_dir, "%s/parts", stage);
    mkdir(mods_dir, 0755);
    mkdir(staging_root, 0755);
    plat_remove_tree(stage);
    mkdir(stage, 0755);
    bool ok = true;

    if (folder) {  // the picked folder is read-only staging: no unpack, no cleanup of the player's folder
        job_status(j, "Installing...");
        ok = install_staged(g.root, local, title, 0, 0, 1, err, sizeof err);
    } else if (*local) {  // a file the player picked
        ok = unpack_into(j, local, extract, err, sizeof err);
        if (ok) {
            job_status(j, "Installing...");
            ok = install_staged(g.root, extract, title, 0, 0, 1, err, sizeof err);
        }
    } else if (*raw_path) {  // a file hosted outside GameBanana (the voice bank): saved as-is, then installed
        char dst[P];
        mkdir(parts_dir, 0755);
        snprintf(dst, sizeof dst, "%s/%s", parts_dir, raw_path);
        for (char *c = dst + strlen(parts_dir) + 1; *c; c++)  // its folders
            if (*c == '/') *c = 0, mkdir(dst, 0755), *c = '/';
        job_status(j, "Downloading...");
        ModsHttpOpts o;
        mods_http_defaults(&o);
        o.progress = job_progress, o.user = j;
        o.max_bytes = raw_size;
        struct stat sb;
        if (!mods_http_download(url, dst, &o, err, sizeof err)) {
            ok = false;
        } else if (stat(dst, &sb) || (uint64_t)sb.st_size != raw_size) {  // a page in place of the file
            snprintf(err, sizeof err, "the download wasn't the mod's file (the host may have changed it)");
            ok = false;
        } else {
            job_status(j, "Installing...");
            ok = install_staged(g.root, parts_dir, title, id, file_id, 1, err, sizeof err);
        }
    } else {
        ModsParts parts = {0};
        char first[256] = {0};
        if (url[0]) {  // a direct download: a set of one under a generated name
            parts.n = 1;
            parts.parts[0].file_id = file_id;
            snprintf(parts.parts[0].name, sizeof parts.parts[0].name, "%d-%d.arc", id, file_id);
            snprintf(parts.parts[0].url, sizeof parts.parts[0].url, "%s", url);
        } else {  // the list carries no file: look up the set once, now
            job_status(j, "Looking up...");
            ok = mods_catalog_resolve_parts(id, file_id, &parts, first, sizeof first, err, sizeof err);
        }
        mkdir(parts_dir, 0755);
        // The archive is kept under cache/downloads/mods/<id>-<file>, so an install (or a reinstall) after a removal
        // needs no second download. A saved copy is used only when every part is there at its full size.
        char cdir[P];
        snprintf(cdir, sizeof cdir, "%s/cache/downloads/mods/%d-%d", g.root, id, parts.parts[0].file_id);
        bool from_cache = ok && id > 0 && parts.n > 0;
        for (int i = 0; from_cache && i < parts.n; i++) {
            char name[256], path[P];
            catalog_part_name(id, &parts, i, name, sizeof name);
            snprintf(path, sizeof path, "%s/%s", cdir, name);
            struct stat sb;
            if (stat(path, &sb) || sb.st_size <= 0 || (parts.parts[i].size && (uint64_t)sb.st_size != parts.parts[i].size))
                from_cache = false;
        }
        if (from_cache) job_status(j, "Using the saved download");
        const char *part_paths[MODS_MAX_PARTS] = {0};
        char parts_buf[MODS_MAX_PARTS][P];
        uint64_t base = 0;
        for (int i = 0; ok && i < parts.n; i++) {
            char name[256];
            catalog_part_name(id, &parts, i, name, sizeof name);  // (the server's name, folder-free)
            char *dst = parts_buf[i];
            snprintf(dst, P, "%s/%s", from_cache ? cdir : parts_dir, name);
            part_paths[i] = dst;
            if (from_cache) continue;
            char st[96];
            if (parts.n > 1) snprintf(st, sizeof st, "Downloading part %d of %d...", i + 1, parts.n);
            else snprintf(st, sizeof st, "Downloading...");
            job_status(j, st);
            PartProg pg = {j, base, parts.size};
            ok = fetch_part(parts.parts[i].url, dst, parts.parts[i].size, &pg, err, sizeof err);
            base += parts.parts[i].size;
        }
        // Keep what was downloaded (moved out of the staging folder before it is deleted)
        bool have_cache = from_cache;
        if (ok && !from_cache && id > 0 && parts.n > 0) {
            char dl[P];
            snprintf(dl, sizeof dl, "%s/cache", g.root), mkdir(dl, 0755);
            snprintf(dl, sizeof dl, "%s/cache/downloads", g.root), mkdir(dl, 0755);
            snprintf(dl, sizeof dl, "%s/cache/downloads/mods", g.root), mkdir(dl, 0755);
            plat_remove_tree(cdir);  // an older copy that didn't match: replaced by this one
            if (rename(parts_dir, cdir) == 0) {
                have_cache = true;
                for (int i = 0; i < parts.n; i++) {
                    char name[256];
                    catalog_part_name(id, &parts, i, name, sizeof name);
                    snprintf(parts_buf[i], P, "%s/%s", cdir, name);
                }
            }
        }
        if (ok && parts.n > 1) {
            // A multi-part rar is one archive split across files; libarchive does not follow the volumes, so join
            // them in part order and unpack the result (SKY-62).
            job_status(j, "Joining parts...");
            snprintf(zip, sizeof zip, "%s/%d-%d.rar", stage, id, parts.parts[0].file_id);
            ok = arch_join_files(zip, part_paths, parts.n, err, sizeof err);
        } else if (ok) {
            snprintf(zip, sizeof zip, "%s", part_paths[0]);
        }
        if (ok) ok = unpack_into(j, zip, extract, err, sizeof err);
        if (!ok && have_cache) plat_remove_tree(cdir);  // a download that won't unpack is not kept: the next try fetches it
        if (ok) {
            job_status(j, "Installing...");
            ok = install_staged(g.root, extract, title, id, parts.parts[0].file_id, 1, err, sizeof err);
        }
    }

    plat_remove_tree(stage);  // success or not: the staging folder goes
    pthread_mutex_lock(&g.lock);
    bool cancelled = j->cancel;
    j->ok = ok, j->finished = true, j->cancelled = !ok && cancelled;
    if (!ok) {
        snprintf(j->stage, sizeof j->stage, "%s", j->status);  // the step it stopped on, for Details
        snprintf(j->err, sizeof j->err, "%s", cancelled ? "cancelled" : (err[0] ? err : "the install failed"));
        snprintf(j->status, sizeof j->status, "%s", cancelled ? "Cancelled" : "Failed");
    } else {
        g.s.restart_pending = true;
        if (err[0]) snprintf(j->status, sizeof j->status, "Installed, presets skipped: %s", err);
        else snprintf(j->status, sizeof j->status, "Installed");
    }
    load_installed_locked();
    pthread_mutex_unlock(&g.lock);
    return NULL;
}

static void start_install(const char *title, int id, int file_id, const char *url, const char *local, bool folder,
                          const char *raw_path, uint64_t raw_size) {
    if (!g.ready) return;
    pthread_mutex_lock(&g.lock);
    for (int i = 0; i < MODS_UI_MAX_JOBS; i++)  // one install per mod at a time
        if (g.jobs[i].used && !g.jobs[i].finished && id && g.jobs[i].id == id) {
            pthread_mutex_unlock(&g.lock);
            return;
        }
    Job *j = NULL;
    for (int i = 0; i < MODS_UI_MAX_JOBS; i++)
        if (!g.jobs[i].used) { j = &g.jobs[i]; break; }
    if (!j) {
        snprintf(g.s.error, sizeof g.s.error, "too many installs at once; wait for one to finish");
        pthread_mutex_unlock(&g.lock);
        return;
    }
    memset(j, 0, sizeof *j);
    j->used = true, j->ok = true, j->id = id, j->file_id = file_id, j->folder = folder;
    snprintf(j->title, sizeof j->title, "%s", title);
    if (url) snprintf(j->url, sizeof j->url, "%s", url);
    if (local) snprintf(j->local, sizeof j->local, "%s", local);
    if (raw_path) snprintf(j->raw_path, sizeof j->raw_path, "%s", raw_path);
    j->raw_size = raw_size;
    snprintf(j->status, sizeof j->status, "Queued");
    pthread_mutex_unlock(&g.lock);

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t t;
    if (pthread_create(&t, &attr, install_worker, j)) {
        pthread_mutex_lock(&g.lock);
        j->used = false;
        snprintf(g.s.error, sizeof g.s.error, "the install couldn't start");
        pthread_mutex_unlock(&g.lock);
    }
    pthread_attr_destroy(&attr);
}

// ------------------------------------------------------------------ thumbnails
static void *thumb_worker(void *arg) {
    (void)arg;
    int ids[8];
    char urls[8][512];
    int n;
    pthread_mutex_lock(&g.lock);
    n = g.thumb_n;
    for (int i = 0; i < n; i++) {
        ids[i] = g.thumb_ids[i];
        urls[i][0] = 0;
        for (int k = 0; k < g.s.browse_n; k++)
            if (g.s.browse[k].id == ids[i]) {
                snprintf(urls[i], sizeof urls[i], "%s", g.s.browse[k].image);
                break;
            }
    }
    pthread_mutex_unlock(&g.lock);
    char dir[P];
    snprintf(dir, sizeof dir, "%s/cache/mods/thumbs", g.root);
    mkdir(dir, 0755);
    ModsHttpOpts opts;
    mods_http_defaults(&opts);
    opts.max_bytes = 4u << 20;
    opts.timeout_ms = 10000;
    for (int i = 0; i < n; i++) {
        if (!urls[i][0] || !ids[i]) continue;
        char path[P], err[256];
        snprintf(path, sizeof path, "%s/%d.jpg", dir, ids[i]);
        FILE *f = fopen(path, "rb");
        if (f) { fclose(f); continue; }
        mods_http_download(urls[i], path, &opts, err, sizeof err);
    }
    pthread_mutex_lock(&g.lock);
    g.thumb_running--;
    pthread_mutex_unlock(&g.lock);
    return NULL;
}

// ------------------------------------------------------------------ list worker
static void *worker(void *arg) {
    (void)arg;
    ModsCatalog cat = {0};
    char err[256] = {0};
    char cache[P], cdir[P];
    snprintf(cache, sizeof cache, "%s/cache", g.root);
    snprintf(cdir, sizeof cdir, "%s/cache/mods", g.root);
    mkdir(cache, 0755);
    mkdir(cdir, 0755);
    status("Loading mods...");
    if (mods_catalog_fetch(&cat, g.root, err, sizeof err)) {
        pthread_mutex_lock(&g.lock);
        g.s.browse_n = 0;
        for (int i = 0; i < cat.n && g.s.browse_n < MODS_UI_MAX_BROWSE; i++) {
            ModsUiItem *u = &g.s.browse[g.s.browse_n++];
            memset(u, 0, sizeof *u);
            u->id = cat.items[i].id, u->file_id = cat.items[i].file_id;
            snprintf(u->title, sizeof u->title, "%s", cat.items[i].name);
            snprintf(u->category, sizeof u->category, "%s", cat.items[i].category);
            snprintf(u->author, sizeof u->author, "%s", cat.items[i].author);
            snprintf(u->image, sizeof u->image, "%s", cat.items[i].image);
            snprintf(u->file, sizeof u->file, "%s", cat.items[i].file);
            snprintf(u->url, sizeof u->url, "%s", cat.items[i].url);
            snprintf(u->name, sizeof u->name, "%d-%s", u->id, cat.items[i].name);
        }
        load_installed_locked();
        snprintf(g.s.status, sizeof g.s.status, "%d mods found", g.s.browse_n);
        g.s.error[0] = 0;
        pthread_mutex_unlock(&g.lock);
    } else {
        errorf("%s", err);
    }
    mods_catalog_free(&cat);
    pthread_mutex_lock(&g.lock);
    g.s.busy = false;
    pthread_mutex_unlock(&g.lock);
    return NULL;
}

// ------------------------------------------------------------------ public calls
void mods_manager_request_thumbs(const int *ids, int n) {
    if (!g.ready || !ids || n <= 0) return;
    if (n > 8) n = 8;
    pthread_mutex_lock(&g.lock);
    bool same = n == g.thumb_n;
    for (int i = 0; same && i < n; i++) same = ids[i] == g.thumb_ids[i];
    if (same) {
        pthread_mutex_unlock(&g.lock);
        return;
    }
    for (int i = 0; i < n; i++) g.thumb_ids[i] = ids[i];
    g.thumb_n = n, g.thumb_running++;
    pthread_mutex_unlock(&g.lock);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t t;
    if (pthread_create(&t, &attr, thumb_worker, NULL)) {
        pthread_mutex_lock(&g.lock);
        g.thumb_running--;
        pthread_mutex_unlock(&g.lock);
    }
    pthread_attr_destroy(&attr);
}

// Forget which thumbnails were asked for, so the next request fetches them again (the textures went with the device).
void mods_manager_reset_thumbs(void) {
    pthread_mutex_lock(&g.lock);
    g.thumb_n = 0;
    memset(g.thumb_ids, 0, sizeof g.thumb_ids);
    pthread_mutex_unlock(&g.lock);
}

bool mods_manager_thumbs_pending(void) {
    pthread_mutex_lock(&g.lock);
    bool pending = g.thumb_running > 0;
    pthread_mutex_unlock(&g.lock);
    return pending;
}

void mods_manager_refresh(void) {
    if (!g.ready) return;
    pthread_mutex_lock(&g.lock);
    if (g.s.busy) {
        pthread_mutex_unlock(&g.lock);
        return;
    }
    g.s.busy = true, g.s.error[0] = 0;
    pthread_mutex_unlock(&g.lock);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t t;
    if (pthread_create(&t, &attr, worker, NULL)) {
        pthread_mutex_lock(&g.lock);
        g.s.busy = false;
        snprintf(g.s.error, sizeof g.s.error, "the mod list couldn't load");
        pthread_mutex_unlock(&g.lock);
    }
    pthread_attr_destroy(&attr);
}

void mods_manager_install(int index) {
    if (!g.ready) return;
    pthread_mutex_lock(&g.lock);
    ModsUiItem item;
    memset(&item, 0, sizeof item);
    if (index >= 0 && index < g.s.browse_n) item = g.s.browse[index];
    pthread_mutex_unlock(&g.lock);
    if (item.id) start_install(item.title, item.id, item.file_id, item.url, NULL, false, NULL, 0);
}

void mods_manager_install_local(const char *path) {
    if (!g.ready || !path || !*path) return;
    const char *base = path;
    for (const char *c = path; *c; c++)
        if (*c == '/' || *c == '\\') base = c + 1;
    char title[160];
    snprintf(title, sizeof title, "%s", base);
    char *dot = strrchr(title, '.');
    if (dot && dot != title) *dot = 0;  // "MyMod.zip" -> "MyMod"
    start_install(title, 0, 0, NULL, path, false, NULL, 0);
}

void mods_manager_install_local_folder(const char *dir) {
    if (!g.ready || !dir || !*dir) return;
    size_t n = strlen(dir);
    while (n > 1 && (dir[n - 1] == '/' || dir[n - 1] == '\\')) n--;
    size_t start = 0;
    for (size_t i = 0; i + 1 < n; i++)
        if (dir[i] == '/' || dir[i] == '\\') start = i + 1;
    char title[160];
    size_t len = n - start;
    if (len >= sizeof title) len = sizeof title - 1;
    memcpy(title, dir + start, len), title[len] = 0;
    if (!title[0]) snprintf(title, sizeof title, "Texture pack");
    start_install(title, 0, 0, NULL, dir, true, NULL, 0);
}

void mods_manager_install_linkle(int mod, int file) {
    if (!g.ready || mod < 0 || mod >= MODS_LINKLE_N) return;
    const ModsLinkleMod *m = &mods_linkle[mod];
    if (file < 0 || file >= m->files_n) file = 0;
    char title[160], url[512];
    if (m->files[file].label) snprintf(title, sizeof title, "%s - %s", m->title, m->files[file].label);
    else snprintf(title, sizeof title, "%s", m->title);
    if (m->raw_url) snprintf(url, sizeof url, "%s", m->raw_url);
    else url[0] = 0;  // no url: the worker looks the file set up, pinned to our file id
    start_install(title, m->id, m->files[file].file_id, url, NULL, false, m->raw_path, m->raw_size);
}

void mods_manager_cancel(void) {
    pthread_mutex_lock(&g.lock);
    for (int i = 0; i < MODS_UI_MAX_JOBS; i++)
        if (g.jobs[i].used && !g.jobs[i].finished) g.jobs[i].cancel = true;
    pthread_mutex_unlock(&g.lock);
}

bool mods_manager_active(int mod_id) {
    bool active = false;
    pthread_mutex_lock(&g.lock);
    for (int i = 0; i < MODS_UI_MAX_JOBS; i++)
        if (g.jobs[i].used && !g.jobs[i].finished && mod_id && g.jobs[i].id == mod_id) active = true;
    pthread_mutex_unlock(&g.lock);
    return active;
}

void mods_manager_dismiss(int slot) {
    if (slot < 0 || slot >= MODS_UI_MAX_JOBS) return;
    pthread_mutex_lock(&g.lock);
    if (g.jobs[slot].used && g.jobs[slot].finished) g.jobs[slot].used = false;
    pthread_mutex_unlock(&g.lock);
}

bool mods_manager_note_pending(void) {
    bool pending = false;
    pthread_mutex_lock(&g.lock);
    for (int i = 0; i < MODS_UI_MAX_JOBS; i++)
        if (g.jobs[i].used && g.jobs[i].finished && g.jobs[i].ok) pending = true;
    pthread_mutex_unlock(&g.lock);
    return pending;
}

// The failed-switch banner (lock held): the mod's name, the cause, and the Details line.
static void op_failed(const char *name, int action, const char *err) {
    ModsOpError *op = &g.s.op;
    op->set = true, op->action = action;
    snprintf(op->name, sizeof op->name, "%s", name);
    op->title[0] = 0;
    for (int i = 0; i < g.s.installed_n; i++)
        if (!strcmp(g.s.installed[i].name, name)) snprintf(op->title, sizeof op->title, "%s", g.s.installed[i].title);
    if (!op->title[0]) snprintf(op->title, sizeof op->title, "%s", name);
    snprintf(op->cause, sizeof op->cause, "%s", err[0] ? err : "the change didn't go through");
    const char *what = action == MODS_OP_ON ? "switch on" : action == MODS_OP_OFF ? "switch off" : action == MODS_OP_REMOVE ? "remove" : "reorder";
    snprintf(op->detail, sizeof op->detail, "%s %s: %s", what, name, op->cause);
}

void mods_manager_toggle(const char *name, bool enabled) {
    if (!g.ready) return;
    char err[256] = {0};
    bool ok = mods_install_set_enabled(g.root, name, enabled, err, sizeof err);
    pthread_mutex_lock(&g.lock);
    if (ok) g.s.restart_pending = true, g.s.op.set = false;
    else op_failed(name, enabled ? MODS_OP_ON : MODS_OP_OFF, err);
    load_installed_locked();
    pthread_mutex_unlock(&g.lock);
}

// The saved downloads (cache/downloads): their size, and clearing them. Clearing waits while an install is running,
// since that install may be moving its archive into the cache.
static uint64_t tree_bytes(const char *dir, int depth) {
    DIR *d = depth > 8 ? NULL : opendir(dir);
    if (!d) return 0;
    uint64_t total = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[1100];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat sb;
        if (stat(p, &sb)) continue;
        total += S_ISDIR(sb.st_mode) ? tree_bytes(p, depth + 1) : (uint64_t)sb.st_size;
    }
    closedir(d);
    return total;
}

uint64_t mods_download_cache_bytes(const char *root) {
    char dir[1100];
    snprintf(dir, sizeof dir, "%s/cache/downloads", root ? root : ".");
    return tree_bytes(dir, 0);
}

bool mods_download_cache_clear(const char *root) {
    pthread_mutex_lock(&g.lock);
    bool busy = false;
    for (int i = 0; i < MODS_UI_MAX_JOBS; i++)
        if (g.jobs[i].used && !g.jobs[i].finished) busy = true;
    pthread_mutex_unlock(&g.lock);
    if (busy) return false;
    char dir[1100];
    snprintf(dir, sizeof dir, "%s/cache/downloads", root ? root : ".");
    plat_remove_tree(dir);
    return true;
}

void mods_manager_remove(const char *name, bool delete_files) {
    if (!g.ready) return;
    char err[256] = {0};
    bool ok = mods_install_remove(g.root, name, delete_files, err, sizeof err);
    pthread_mutex_lock(&g.lock);
    if (ok) g.s.restart_pending = true, g.s.op.set = false;
    else op_failed(name, MODS_OP_REMOVE, err);
    load_installed_locked();
    pthread_mutex_unlock(&g.lock);
}

void mods_manager_move(const char *name, int dir) {
    if (!g.ready) return;
    bool ok = mods_order_move(g.root, name, dir);
    pthread_mutex_lock(&g.lock);
    if (ok) g.s.restart_pending = true, g.s.op.set = false;
    else op_failed(name, MODS_OP_NONE, "the load order couldn't be saved (the mods folder may be read-only)");
    pthread_mutex_unlock(&g.lock);
}

void mods_manager_retry_op(void) {
    if (!g.ready) return;
    pthread_mutex_lock(&g.lock);
    ModsOpError op = g.s.op;
    pthread_mutex_unlock(&g.lock);
    if (!op.set) return;
    if (op.action == MODS_OP_ON || op.action == MODS_OP_OFF) mods_manager_toggle(op.name, op.action == MODS_OP_ON);
    else if (op.action == MODS_OP_REMOVE) mods_manager_remove(op.name, false);  // a retry never deletes files
}

void mods_manager_dismiss_op(void) {
    pthread_mutex_lock(&g.lock);
    g.s.op.set = false;
    pthread_mutex_unlock(&g.lock);
}

void mods_manager_clear_restart(void) {
    pthread_mutex_lock(&g.lock);
    g.s.restart_pending = false;
    pthread_mutex_unlock(&g.lock);
}

// One install's own Cancel: its download stops at the next chunk; the rest of the install is not started.
void mods_manager_cancel_slot(int slot) {
    if (slot < 0 || slot >= MODS_UI_MAX_JOBS) return;
    pthread_mutex_lock(&g.lock);
    if (g.jobs[slot].used && !g.jobs[slot].finished) g.jobs[slot].cancel = true;
    pthread_mutex_unlock(&g.lock);
}

// Retry for a failed or cancelled install: the same source again, in a fresh staging folder.
void mods_manager_retry(int slot) {
    if (!g.ready || slot < 0 || slot >= MODS_UI_MAX_JOBS) return;
    char title[160], url[512], local[1100], raw_path[256];
    int id, file_id;
    bool folder;
    uint64_t raw_size;
    pthread_mutex_lock(&g.lock);
    Job *j = &g.jobs[slot];
    if (!j->used || !j->finished || j->ok) {
        pthread_mutex_unlock(&g.lock);
        return;
    }
    snprintf(title, sizeof title, "%s", j->title);
    snprintf(url, sizeof url, "%s", j->url);
    snprintf(local, sizeof local, "%s", j->local);
    snprintf(raw_path, sizeof raw_path, "%s", j->raw_path);
    id = j->id, file_id = j->file_id, folder = j->folder, raw_size = j->raw_size;
    j->used = false;  // the failed entry is replaced by the new attempt
    pthread_mutex_unlock(&g.lock);
    start_install(title, id, file_id, url, local, folder, raw_path, raw_size);
}

void mods_manager_snapshot(ModsSnapshot *out) {
    if (!out) return;
    pthread_mutex_lock(&g.lock);
    *out = g.s;
    out->jobs_n = 0;
    for (int i = 0; i < MODS_UI_MAX_JOBS; i++) {
        if (!g.jobs[i].used) continue;
        ModsJobUi *u = &out->jobs[out->jobs_n++];
        snprintf(u->title, sizeof u->title, "%s", g.jobs[i].title);
        snprintf(u->status, sizeof u->status, "%s", g.jobs[i].status);
        snprintf(u->err, sizeof u->err, "%s", g.jobs[i].err);
        u->done = g.jobs[i].done, u->total = g.jobs[i].total;
        u->id = g.jobs[i].id, u->slot = i, u->ok = g.jobs[i].ok, u->finished = g.jobs[i].finished;
        u->cancelled = g.jobs[i].cancelled;
        snprintf(u->stage, sizeof u->stage, "%s", g.jobs[i].stage);
    }
    pthread_mutex_unlock(&g.lock);
}

bool mods_manager_busy(void) {
    pthread_mutex_lock(&g.lock);
    bool busy = g.s.busy;
    pthread_mutex_unlock(&g.lock);
    return busy;
}
