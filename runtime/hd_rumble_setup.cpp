// See hd_rumble_setup.h.
#include "hd_rumble_setup.h"

#include <atomic>
#include <pthread.h>
#include <stdio.h>
#include <string>

#include "cache_sha256.h"
#include "hd_rumble.h"
#include "mods/mods_http.h"
#include "paths.h"
#include "platform.h"
#include "rt.h"
#include "ui/update_install.h"  // update_sha256sums_lookup

// The release the vendored bridge and header (runtime/renhdrum/) are from: its DLL is the one tested together with them.
#define HDS_TAG "v0.7.2"
#define HDS_BASE "https://github.com/trzz1214/RenHDrum/releases/download/" HDS_TAG "/"
#define HDS_PAGE "https://github.com/trzz1214/RenHDrum/releases/tag/" HDS_TAG
#define HDS_MAX_DLL (16ull << 20)  // (the real file is about 1 MB)

extern "C" const char *hd_rumble_setup_url(void) { return HDS_PAGE; }

#if defined(__x86_64__) && (defined(_WIN32) || defined(__linux__))  // (RenHDrum ships x86-64 libraries only)
#ifdef _WIN32
#include <windows.h>
#define HDS_FILE "renhdrum.dll"
#else
#define HDS_FILE "librenhdrum.so"
#endif

static std::atomic<int> g_state{HDS_IDLE};
static std::atomic<float> g_frac{-1};
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static std::string g_msg;  // (g_lock)

// Where the library goes: Windows, next to the exe (where the bridge looks); Linux, the data folder (the AppImage's own
// folder is read-only; hd_rumble.c's hos_lib_dir).
static bool lib_dir(std::string *dir) {
#ifdef _WIN32
    char eb[1100];
    if (!plat_exe_path(eb, sizeof eb)) return false;
    std::string p = eb;
    size_t s = p.find_last_of("/\\");
    if (s == std::string::npos) return false;
    *dir = p.substr(0, s + 1);
    return true;
#else
    const char *root = rt_data_root();
    if (!root || !*root) return false;
    *dir = std::string(root) + "/";
    return true;
#endif
}

static bool replace_file(const std::string &from, const std::string &to) {
#ifdef _WIN32
    return MoveFileExA(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
    return rename(from.c_str(), to.c_str()) == 0;
#endif
}

extern "C" bool hd_rumble_setup_supported(void) { return !hd_rumble_embedded_available(); }  // (embedded: nothing to install)

extern "C" bool hd_rumble_setup_dll_present(void) {
    std::string d;
    FILE *f = lib_dir(&d) ? fopen((d + HDS_FILE).c_str(), "rb") : NULL;
    if (f) fclose(f);
    return f != NULL;
}

extern "C" HdSetupState hd_rumble_setup_state(float *frac, char *msg, size_t n) {
    if (frac) *frac = g_frac;
    if (msg && n) {
        pthread_mutex_lock(&g_lock);
        snprintf(msg, n, "%s", g_msg.c_str());
        pthread_mutex_unlock(&g_lock);
    }
    return (HdSetupState)g_state.load();
}

static void *setup_thread(void *) {
    auto finish = [](HdSetupState st, const std::string &m) -> void * {
        pthread_mutex_lock(&g_lock);
        g_msg = m;
        pthread_mutex_unlock(&g_lock);
        g_state = st;
        LOG("[rumble] setup: %s\n", m.c_str());
        return NULL;
    };
    std::string dir;
    if (!lib_dir(&dir)) return finish(HDS_FAILED, "Couldn't find the game's folder. Nothing was installed.");
    const std::string part = dir + HDS_FILE ".part", dll = dir + HDS_FILE;

    std::string sums;
    {
        ModsHttpOpts o;
        mods_http_defaults(&o);
        o.max_bytes = 1ull << 20;
        char err[256] = "";
        auto sink = [](const void *b, size_t len, uint64_t, void *u) -> bool {
            ((std::string *)u)->append((const char *)b, len);
            return true;
        };
        if (!mods_http_get(HDS_BASE "SHA256SUMS", &o, sink, &sums, err, sizeof err))
            return finish(HDS_FAILED, std::string("Couldn't get the checksum list: ") + (err[0] ? err : "download failed") +
                                          " Nothing was installed.");
    }
    std::string want;
    if (!update_sha256sums_lookup(sums, HDS_FILE, &want))
        return finish(HDS_FAILED, "The release's checksum list has no " HDS_FILE ". Nothing was installed.");

    g_frac = -1;
    {
        ModsHttpOpts o;
        mods_http_defaults(&o);
        o.max_bytes = HDS_MAX_DLL;
        o.progress = [](uint64_t done, uint64_t total, void *) -> bool {
            if (total) g_frac = (float)((double)done / (double)total);
            return true;
        };
        char err[256] = "";
        if (!mods_http_download(HDS_BASE HDS_FILE, part.c_str(), &o, err, sizeof err)) {
            remove(part.c_str());
            return finish(HDS_FAILED, std::string(err[0] ? err : "The download failed.") + " Nothing was installed.");
        }
    }
    std::string got;
    if (FILE *f = fopen(part.c_str(), "rb")) {
        CacheSha256 h;
        unsigned char buf[65536];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) h.add(buf, n);
        fclose(f);
        got = h.finish();
    }
    if (got != want) {
        remove(part.c_str());
        return finish(HDS_FAILED, "The download didn't match its checksum. Nothing was installed.");
    }
    if (!replace_file(part, dll)) {
        remove(part.c_str());
        return finish(HDS_FAILED, "Couldn't write " HDS_FILE " (is the folder writable, is the library in use?).");
    }
    return finish(HDS_DONE, "Installed RenHDrum " HDS_TAG ". Restart SkywardRecomp to use it.");
}

extern "C" void hd_rumble_setup_start(void) {
    int idle = HDS_IDLE, failed = HDS_FAILED, done = HDS_DONE;
    if (!g_state.compare_exchange_strong(idle, HDS_DOWNLOADING) &&
        !g_state.compare_exchange_strong(failed, HDS_DOWNLOADING) &&
        !g_state.compare_exchange_strong(done, HDS_DOWNLOADING))
        return;  // (already downloading)
    g_frac = -1;
    pthread_t t;
    if (pthread_create(&t, NULL, setup_thread, NULL) != 0) {
        pthread_mutex_lock(&g_lock);
        g_msg = "Couldn't start the download.";
        pthread_mutex_unlock(&g_lock);
        g_state = HDS_FAILED;
        return;
    }
    pthread_detach(t);
}

#else  // not Windows / Linux x86-64: no library to set up

extern "C" bool hd_rumble_setup_supported(void) { return false; }
extern "C" bool hd_rumble_setup_dll_present(void) { return false; }
extern "C" void hd_rumble_setup_start(void) {}
extern "C" HdSetupState hd_rumble_setup_state(float *frac, char *msg, size_t n) {
    if (frac) *frac = -1;
    if (msg && n) msg[0] = 0;
    return HDS_IDLE;
}
#endif
