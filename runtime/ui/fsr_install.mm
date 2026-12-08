// The "Install FSR 4" row (Linux x86-64): downloads AMD's FSR 4 as the native library the renderer dlopens, from this
// project's release (runtime/ui/fsr_install.h), checks it and installs it in <data folder>/fsr/ - no restart. AMD ships
// FSR 4's Vulkan upscaler as a Windows DLL only; the release CI builds the native .so from AMD's own SDK DLL with the
// MIT-licensed fsr4up-vk (tools/build_fsr_native.sh). The app carries none of it until the player asks.
//
// Like the in-game updater (launcher.mm): HTTPS to this repo's releases only (mods_http_download, update_asset_url_ok),
// the file checked against the release's SHA256SUMS before it is moved into place, and a failed download touches
// nothing that is installed. The row lives in the shared Video page, so the start screen's Settings and the in-game menu
// show it alike. LARECOMP_FSR_LOCAL_DIR=<folder> (test) installs from the asset and SHA256SUMS in that folder instead.
#include "fsr_install.h"

#if defined(__linux__) && defined(__x86_64__)
#include <atomic>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "../cache_sha256.h"
#include "../mods/mods_http.h"
extern "C" {
#include "../nvn/gpu_caps.h"
#include "../paths.h"
#include "../platform.h"
}
#include "option_rows.h"

extern "C" bool vk_fsr_recheck(void);  // runtime/nvn/vulkan/exec.c: probe again, publish to the capability table

enum { FI_IDLE, FI_DOWNLOADING, FI_VERIFYING, FI_DONE, FI_FAILED };
static std::atomic<int> g_state{FI_IDLE};
static std::atomic<double> g_frac{-1};
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static std::string g_err;  // (g_lock) why the last install failed: plain words for the row

static bool path_exists(const std::string &p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

static std::string read_file(const std::string &path, size_t max) {
    std::string text;
    if (FILE *f = fopen(path.c_str(), "rb")) {
        char buf[8192];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0 && text.size() < max) text.append(buf, n);
        fclose(f);
    }
    return text;
}

static std::string file_sha256(const std::string &path) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return "";
    CacheSha256 h;
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) h.add(buf, n);
    fclose(f);
    return h.finish();
}

static bool copy_file(const std::string &src, const std::string &dst) {
    FILE *in = fopen(src.c_str(), "rb"), *out = in ? fopen(dst.c_str(), "wb") : NULL;
    if (!in || !out) {
        if (in) fclose(in);
        if (out) fclose(out);
        return false;
    }
    unsigned char buf[65536];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) ok &= fwrite(buf, 1, n, out) == n;
    fclose(in);
    ok &= fclose(out) == 0;
    return ok;
}

extern "C" {
static bool download_progress(uint64_t done, uint64_t total, void *) {
    if (total) g_frac = (double)done / (double)total;
    return true;
}
}

static void *install_thread(void *) {
    auto fail = [](const std::string &msg) -> void * {
        plat_remove_tree((std::string(rt_data_root()) + "/cache/fsr").c_str());  // (a failed download is not kept)
        pthread_mutex_lock(&g_lock);
        g_err = msg;
        pthread_mutex_unlock(&g_lock);
        g_state = FI_FAILED;
        fprintf(stderr, "[launcher] fsr: %s\n", msg.c_str());
        return NULL;
    };
    const std::string data = rt_data_root();
    const std::string stage = data + "/cache/fsr", dest_dir = data + "/" FSR_NATIVE_DIR;
    plat_remove_tree(stage.c_str());
    mkdir((data + "/cache").c_str(), 0755);
    if (mkdir(stage.c_str(), 0755) != 0 && !path_exists(stage))
        return fail("Couldn't create the download folder in the data folder. Nothing was installed.");
    if (mkdir(dest_dir.c_str(), 0755) != 0 && !path_exists(dest_dir))
        return fail("Couldn't create the fsr folder in the data folder. Nothing was installed.");
    const std::string dl = stage + "/" FSR_NATIVE_ASSET, sums = stage + "/" FSR_NATIVE_SUMS;
    g_frac = -1;
    g_state = FI_DOWNLOADING;
    const char *local = getenv("LARECOMP_FSR_LOCAL_DIR");
    if (local && *local) {  // (test) the files from a folder
        fprintf(stderr, "[launcher] fsr: installing from %s (LARECOMP_FSR_LOCAL_DIR)\n", local);
        if (!copy_file(std::string(local) + "/" FSR_NATIVE_ASSET, dl) || !copy_file(std::string(local) + "/" FSR_NATIVE_SUMS, sums))
            return fail("The test folder has no FSR 4 file and SHA256SUMS. Nothing was installed.");
    } else {
        const std::string asset_url = fsr_native_url(FSR_NATIVE_ASSET), sums_url = fsr_native_url(FSR_NATIVE_SUMS);
        if (asset_url.empty() || sums_url.empty()) return fail("No download address for FSR 4. Nothing was installed.");
        fprintf(stderr, "[launcher] fsr: downloading %s\n", asset_url.c_str());
        {   // the checksum list first: small, and a release that isn't published fails here, quickly and clearly
            ModsHttpOpts opts;
            mods_http_defaults(&opts);
            opts.max_bytes = 1ull << 20;
            char err[256] = "";
            if (!mods_http_download(sums_url.c_str(), sums.c_str(), &opts, err, sizeof err))
                return fail("FSR 4 isn't available to download for this version yet. Nothing was installed.");
        }
        ModsHttpOpts opts;
        mods_http_defaults(&opts);
        opts.max_bytes = 400ull << 20;  // (about 70 MB; a response far past that is not this file)
        opts.progress = download_progress;
        char err[256] = "";
        if (!mods_http_download(asset_url.c_str(), dl.c_str(), &opts, err, sizeof err))
            return fail(err[0] ? err : "The FSR 4 download failed. Nothing was installed.");
    }
    g_state = FI_VERIFYING;
    std::string want;
    if (!update_sha256sums_lookup(read_file(sums, 1u << 20), FSR_NATIVE_ASSET, &want))
        return fail("The checksum list has no entry for FSR 4. Nothing was installed.");
    if (file_sha256(dl) != want) return fail("The downloaded FSR 4 didn't match its checksum. Nothing was installed.");
    unsigned char head[20] = {0};
    if (FILE *f = fopen(dl.c_str(), "rb")) {
        size_t n = fread(head, 1, sizeof head, f);
        fclose(f);
        if (!fsr_looks_like_x64_so(head, n)) return fail("The downloaded FSR 4 isn't a Linux x86-64 library. Nothing was installed.");
    } else
        return fail("Couldn't read the downloaded FSR 4. Nothing was installed.");
    chmod(dl.c_str(), 0755);
    const std::string final_path = dest_dir + "/" FSR_NATIVE_FILE;
    if (rename(dl.c_str(), final_path.c_str()) != 0) {  // (another file system: copy beside, then rename)
        const std::string part = final_path + ".part";
        if (!copy_file(dl, part) || chmod(part.c_str(), 0755) != 0 || rename(part.c_str(), final_path.c_str()) != 0) {
            remove(part.c_str());
            return fail("Couldn't put FSR 4 in the fsr folder of the data folder. Nothing was installed.");
        }
    }
    plat_remove_tree(stage.c_str());
    fprintf(stderr, "[launcher] fsr: installed %s\n", final_path.c_str());
    g_state = FI_DONE;
    return NULL;
}

static void start_install(void) {
    g_state = FI_DOWNLOADING;
    g_frac = -1;
    pthread_t t;
    if (pthread_create(&t, NULL, install_thread, NULL) == 0) pthread_detach(t);
    else {
        pthread_mutex_lock(&g_lock);
        g_err = "Couldn't start the download.";
        pthread_mutex_unlock(&g_lock);
        g_state = FI_FAILED;
    }
}

// The thread finished: the renderer probes the library now, on this (the UI) thread. Returns the state to act on.
static int settle(void) {
    int st = g_state.load();
    if (st != FI_DONE) return st;
    bool ok = vk_fsr_recheck();
    fprintf(stderr, "[launcher] fsr: %s\n", ok ? "loaded, FSR 4 is available" : "installed, but it didn't load here");
    if (ok) {
        g_state = FI_IDLE;
        return FI_IDLE;
    }
    pthread_mutex_lock(&g_lock);
    g_err = "Installed, but it didn't load on this system. The log says why.";
    pthread_mutex_unlock(&g_lock);
    g_state = FI_FAILED;
    return FI_FAILED;
}

// Every start screen frame (launcher.mm): a finished install is settled even with the page closed. LARECOMP_FSR_INSTALL=1
// (test) installs once at the first frame, as if the row had been pressed.
extern "C" void fsr_install_poll(void) {
    if (!fsr_install_platform_ok(UP_LINUX_X64)) return;
    static bool asked;
    if (!asked) {
        asked = true;
        const char *e = getenv("LARECOMP_FSR_INSTALL");
        if (e && *e && atoi(e) && g_state == FI_IDLE && !gpu_caps_available(GPU_ENGINE_FSR) &&
            gpu_caps_why(GPU_ENGINE_FSR) == GPU_WHY_NO_RUNTIME)
            start_install();
    }
    settle();
}

// Where the page draws its upscaler rows (menu.mm): nothing unless FSR's library is the one thing missing.
extern "C" void fsr_install_menu_row(void) {
    if (!fsr_install_platform_ok(UP_LINUX_X64)) return;
    int st = settle();
    if (gpu_caps_available(GPU_ENGINE_FSR) || gpu_caps_why(GPU_ENGINE_FSR) != GPU_WHY_NO_RUNTIME) return;
    char value[64], desc[640];
    snprintf(desc, sizeof desc,
             "AMD ships FSR 4 for Windows only. This downloads a Linux build of it (about 70 MB, made from AMD's own SDK "
             "file and checked against the release's SHA256SUMS) into your data folder; no restart needed.");
    if (st == FI_DOWNLOADING || st == FI_VERIFYING) {
        double f = g_frac.load();
        if (st == FI_VERIFYING) snprintf(value, sizeof value, "Checking...");
        else if (f >= 0) snprintf(value, sizeof value, "Downloading %d%%", (int)(f * 100));
        else snprintf(value, sizeof value, "Downloading...");
        opt_action("Install FSR 4", value, desc);
        return;
    }
    if (st == FI_FAILED) {
        pthread_mutex_lock(&g_lock);
        std::string err = g_err;
        pthread_mutex_unlock(&g_lock);
        static char full[900];
        snprintf(full, sizeof full, "%s\n\n%s", err.c_str(), desc);
        opt_warn_next();
        if (opt_action("Install FSR 4", "Retry", full)) start_install();
        return;
    }
    if (opt_action("Install FSR 4", "Install", desc)) start_install();
}
#endif
