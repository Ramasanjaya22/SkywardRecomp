// Browser state and one worker thread. All public calls are safe from the UI thread; only snapshot() copies state out.
#include "mods_manager.h"

#include "arch_safe.h"
#include "mods_catalog.h"
#include "mods_http.h"
#include "mods_install.h"
#include "platform.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define P 1024
enum { JOB_REFRESH = 1, JOB_INSTALL = 2, JOB_INSTALL_LOCAL = 3 };

typedef struct {
    char root[P];
    char local[P];  // JOB_INSTALL_LOCAL: the file the player picked
    bool ready;
    pthread_mutex_t lock;
    pthread_t thread;
    bool thread_on;
    int job, index;
    bool cancel;
    ModsSnapshot s;
    // Thumbnails of the page on screen: the last requested ids and how many download threads are still running.
    int thumb_ids[8], thumb_n, thumb_running;
} Manager;

static Manager g = {{0}, {0}, false, PTHREAD_MUTEX_INITIALIZER, 0, false, 0, 0, false, {0}, {0}, 0, 0};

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

static bool progress(uint64_t done, uint64_t total, void *user) {
    (void)user;
    pthread_mutex_lock(&g.lock);
    bool keep = !g.cancel;
    g.s.done = done, g.s.total = total;
    if (keep) snprintf(g.s.status, sizeof g.s.status, "Downloading… %llu MB of %llu MB",
                       (unsigned long long)(done >> 20), (unsigned long long)(total >> 20));
    pthread_mutex_unlock(&g.lock);
    return keep;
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
        u->enabled = list.items[i].enabled;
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
    pthread_mutex_lock(&g.lock);
    load_installed_locked();
    pthread_mutex_unlock(&g.lock);
}

// Thumbnails are optional: a failure just leaves that row without a picture. Files stay in the cache so the next
// launcher start (and every page turn) shows them without a download.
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

static void *worker(void *arg) {
    int job = (intptr_t)arg;
    if (job == JOB_REFRESH) {
        ModsCatalog cat = {0};
        char err[256] = {0};
        char cache[P], cdir[P];
        snprintf(cache, sizeof cache, "%s/cache", g.root);
        snprintf(cdir, sizeof cdir, "%s/cache/mods", g.root);
        mkdir(cache, 0755);
        mkdir(cdir, 0755);
        status("Loading mods…");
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
    } else if (job == JOB_INSTALL) {
        ModsUiItem item;
        memset(&item, 0, sizeof item);
        pthread_mutex_lock(&g.lock);
        if (g.index >= 0 && g.index < g.s.browse_n) item = g.s.browse[g.index];
        pthread_mutex_unlock(&g.lock);
        if (!item.id) { errorf("that mod has no downloadable file"); goto done; }
        char dir[P], zip[P], staging[P], err[256] = {0};
        int file_id = item.file_id;
        char url[512];
        snprintf(url, sizeof url, "%s", item.url);
        snprintf(dir, sizeof dir, "%s/cache/mods", g.root);
        if (!url[0]) {  // the list carries no file: look it up once, now
            status("Looking up %s…", item.title);
            if (!mods_catalog_resolve(item.id, &file_id, url, sizeof url, NULL, err, sizeof err)) {
                errorf("%s", err);
                goto done;
            }
        }
        snprintf(zip, sizeof zip, "%s/%d-%d.arc", dir, item.id, file_id);  // format is sniffed, not named
        snprintf(staging, sizeof staging, "%s/stage-%d-%d", dir, item.id, file_id);
        char cache[P];
        snprintf(cache, sizeof cache, "%s/cache", g.root);
        mkdir(cache, 0755);
        mkdir(dir, 0755);
        status("Downloading %s…", item.title);
        ModsHttpOpts opts;
        mods_http_defaults(&opts);
        opts.progress = progress;
        opts.max_bytes = 4ull << 30;  // the unpacker applies its own expansion caps too
        if (!mods_http_download(url, zip, &opts, err, sizeof err)) {
            errorf("%s", err);
            remove(zip);
            goto done;
        }
        status("Unpacking…");
        plat_remove_tree(staging);  // a fresh staging folder for this attempt
        if (!mods_unpack(zip, staging, NULL, err, sizeof err)) {
            errorf("%s", err);
            remove(zip);
            goto done;
        }
        status("Installing…");
        if (!mods_install_from_staging(g.root, staging, item.title, item.id, file_id, err, sizeof err))
            errorf("%s", err);
        else status("Installed — restart the game to use it");
        remove(zip);
        plat_remove_tree(staging);
        pthread_mutex_lock(&g.lock);
        load_installed_locked();
        pthread_mutex_unlock(&g.lock);
    } else if (job == JOB_INSTALL_LOCAL) {
        char path[P], staging[P], dir[P], cache[P], err[256] = {0};
        pthread_mutex_lock(&g.lock);
        snprintf(path, sizeof path, "%s", g.local);
        pthread_mutex_unlock(&g.lock);
        snprintf(cache, sizeof cache, "%s/cache", g.root);
        snprintf(dir, sizeof dir, "%s/cache/mods", g.root);
        mkdir(cache, 0755);
        mkdir(dir, 0755);
        snprintf(staging, sizeof staging, "%s/stage-local", dir);
        const char *base = path;
        for (const char *c = path; *c; c++)
            if (*c == '/' || *c == '\\') base = c + 1;
        char title[160];
        snprintf(title, sizeof title, "%s", base);
        char *dot = strrchr(title, '.');
        if (dot && dot != title) *dot = 0;  // "MyMod.zip" -> "MyMod"
        status("Installing %s…", title);
        plat_remove_tree(staging);
        if (!mods_unpack(path, staging, NULL, err, sizeof err)) {
            errorf("%s", err);
            goto done;
        }
        if (!mods_install_from_staging(g.root, staging, title, 0, 0, err, sizeof err)) errorf("%s", err);
        else status("Installed — restart the game to use it");
        plat_remove_tree(staging);
        pthread_mutex_lock(&g.lock);
        load_installed_locked();
        pthread_mutex_unlock(&g.lock);
    }
done:
    pthread_mutex_lock(&g.lock);
    g.s.busy = false, g.s.done = g.s.total = 0, g.job = 0;
    pthread_mutex_unlock(&g.lock);
    return NULL;
}

static bool start_job(int job, int index) {
    if (!g.ready) return false;
    pthread_mutex_lock(&g.lock);
    if (g.s.busy) { pthread_mutex_unlock(&g.lock); return false; }
    g.s.busy = true, g.cancel = false, g.job = job, g.index = index;
    g.s.error[0] = 0, g.s.done = g.s.total = 0;
    pthread_mutex_unlock(&g.lock);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    int rc = pthread_create(&g.thread, &attr, worker, (void *)(intptr_t)job);
    pthread_attr_destroy(&attr);
    if (rc) {
        pthread_mutex_lock(&g.lock);
        g.s.busy = false;
        snprintf(g.s.error, sizeof g.s.error, "the mod job couldn't start");
        pthread_mutex_unlock(&g.lock);
        return false;
    }
    return true;
}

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

bool mods_manager_thumbs_pending(void) {
    pthread_mutex_lock(&g.lock);
    bool pending = g.thumb_running > 0;
    pthread_mutex_unlock(&g.lock);
    return pending;
}

void mods_manager_refresh(void) { start_job(JOB_REFRESH, -1); }
void mods_manager_install(int index) { start_job(JOB_INSTALL, index); }
void mods_manager_install_local(const char *path) {
    if (!g.ready || !path || !*path) return;
    pthread_mutex_lock(&g.lock);
    snprintf(g.local, sizeof g.local, "%s", path);
    pthread_mutex_unlock(&g.lock);
    start_job(JOB_INSTALL_LOCAL, -1);
}
void mods_manager_cancel(void) {
    pthread_mutex_lock(&g.lock);
    g.cancel = true;
    snprintf(g.s.status, sizeof g.s.status, "Cancelling…");
    pthread_mutex_unlock(&g.lock);
}

void mods_manager_toggle(const char *name, bool enabled) {
    if (!g.ready) return;
    char err[256];
    if (!mods_install_set_enabled(g.root, name, enabled, err, sizeof err)) errorf("%s", err);
    else { status(enabled ? "Mod turned on — restart needed" : "Mod turned off — restart needed"); }
    pthread_mutex_lock(&g.lock);
    load_installed_locked();
    pthread_mutex_unlock(&g.lock);
}

void mods_manager_remove(const char *name) {
    if (!g.ready) return;
    char err[256];
    if (!mods_install_remove(g.root, name, err, sizeof err)) errorf("%s", err);
    else status("Mod removed");
    pthread_mutex_lock(&g.lock);
    load_installed_locked();
    pthread_mutex_unlock(&g.lock);
}

void mods_manager_snapshot(ModsSnapshot *out) {
    if (!out) return;
    pthread_mutex_lock(&g.lock);
    *out = g.s;
    pthread_mutex_unlock(&g.lock);
}

bool mods_manager_busy(void) {
    pthread_mutex_lock(&g.lock);
    bool busy = g.s.busy;
    pthread_mutex_unlock(&g.lock);
    return busy;
}
