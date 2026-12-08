// SKY-28: the optional NVIDIA DLSS / DLAA engine on the shared temporal chain. Ported from Longshot's vk_dlss.cpp
// (the owner's code, MIT here), reduced to this chain's inputs. NVIDIA's NGX SDK is not in this repo (its license):
// a build with LARECOMP_NGX_SDK compiles the engine in; without it only the stubs at the end are here. The DLSS
// runtime (nvngx_dlss.dll; Linux libnvidia-ngx-dlss.so.<version>) and Frame Generation's (nvngx_dlssg.dll; Linux
// libnvidia-ngx-dlssg.so.<version>) are looked for in LARECOMP_VK_DLSS_DIR, then the exe's folder and its ngx/ subfolder,
// then the data folder (where a player puts files the game uses); the x86-64 releases ship them beside the exe. NGX's
// core (_nvngx.dll; Linux libnvidia-ngx.so.1) comes with NVIDIA's driver and must never sit beside the game.
#include "dlss.h"

#include "../../hle/nv_core_find.h"
#include "../../hle/nv_driver_version.h"
#include "../../paths.h"
#include "../../rt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <dlfcn.h>
#include <unistd.h>
#endif

#ifdef LARECOMP_NGX

#include <nvsdk_ngx_defs_dlssg.h>  // (FrameGeneration_Available and the DLSS-G runtime's parameters: not in nvsdk_ngx_defs.h)
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_vk.h>
#include <nvsdk_ngx_vk.h>

static const char *const kProjectId = "5a2c9f4e-3b1d-4c7a-9e2f-6d8b0c1a4f37";

typedef struct {
    VkInstance inst;
    VkDevice dev;
    VkPhysicalDevice phys;
    NVSDK_NGX_Parameter *caps, *params;
    NVSDK_NGX_Handle *feature;
    uint32_t f_ow, f_oh;   // the output the feature was made for
    int f_mode;
    bool tried, ngx;
    DlssWhy why;
    DlssgWhy dlssg;  // DLSSG_NOT_CHECKED until dlssg_probe, once dlss_init has the device
    bool dlssg_tried;
    wchar_t wdirs[4][1024];
    const wchar_t *wpaths[4];
    int npaths;
} DlssLib;

static DlssLib g;
static DlssFrame g_frame;

static void log_why_once(void)
{
    if (g.why != DLSS_OK) LOG("[temporal] dlss: unavailable: %s\n", dlss_why_text(g.why));
    else LOG("[temporal] dlss%s\n", g.f_mode == NVSDK_NGX_PerfQuality_Value_DLAA ? " (DLAA)" : "");
}

// One folder NGX may find its runtimes in: its UTF-8 spelling (log, and the Linux file checks) and its wide one (NGX
// takes wide strings; on Windows every file check uses it too, so the folder's name never goes through a code page:
// issue #58, a player whose game sits in a non-ASCII folder saw "runtime files not found" with the DLL beside the exe).
// wide[0] == 0: no spelling NGX can take (Linux: a folder named past ASCII).
typedef struct {
    char utf8[1024];
    wchar_t wide[1024];
} RtDir;

// A path for NGX, which takes wide strings. Linux: NGX turns them back into bytes in the "C" locale, which fails past
// ASCII (Longshot's vk_dlss.cpp wide()), so a folder named otherwise is skipped.
static bool widen(const char *s, wchar_t *out, size_t n)
{
#ifdef _WIN32
    return MultiByteToWideChar(CP_UTF8, 0, s, -1, out, (int)n) > 0;
#else
    size_t i = 0;
    for (; s[i] && i + 1 < n; i++) {
        if ((unsigned char)s[i] >= 0x80) { LOG("[temporal] dlss: %s is not all ASCII, which NGX doesn't take\n", s); return false; }
        out[i] = (wchar_t)s[i];
    }
    out[i] = 0;
    return !s[i];
#endif
}

#ifdef _WIN32
static bool rtdir_from_wide(RtDir *d, const wchar_t *w)
{
    if (!w || !*w || wcslen(w) >= 1024) return false;
    wcscpy(d->wide, w);
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, d->utf8, (int)sizeof d->utf8, NULL, NULL)) snprintf(d->utf8, sizeof d->utf8, "?");
    return true;
}

static bool rtdir_from_utf8(RtDir *d, const char *s)
{
    if (!s || !*s || strlen(s) >= sizeof d->utf8) return false;
    snprintf(d->utf8, sizeof d->utf8, "%s", s);
    return widen(s, d->wide, 1024);
}
#else
static bool rtdir_from_utf8(RtDir *d, const char *s)
{
    if (!s || !*s || strlen(s) >= sizeof d->utf8) return false;
    snprintf(d->utf8, sizeof d->utf8, "%s", s);
    if (!widen(s, d->wide, 1024)) d->wide[0] = 0;
    return true;
}
#endif

// The folder holding the exe, and its ngx/ subfolder when sub is set
static bool exe_dir(RtDir *d, const char *sub)
{
#ifdef _WIN32
    wchar_t exe[1024];
    DWORD len = GetModuleFileNameW(NULL, exe, 1024);
    if (!len || len >= 1024) return false;
    wchar_t *slash = wcsrchr(exe, L'\\');
    if (slash) *slash = 0;
    if (sub) {
        wchar_t w[1100];
        if (swprintf(w, 1100, L"%ls\\%hs", exe, sub) < 0) return false;
        return rtdir_from_wide(d, w);
    }
    return rtdir_from_wide(d, exe);
#else
    char exe[1024], p[1100];
    ssize_t len = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (len <= 0) return false;
    exe[len] = 0;
    char *slash = strrchr(exe, '/');
    if (slash) *slash = 0;
    if (sub) { snprintf(p, sizeof p, "%s/%s", exe, sub); return rtdir_from_utf8(d, p); }
    return rtdir_from_utf8(d, exe);
#endif
}

// <dir>/<name> exists (Linux: any file whose name starts with it: NGX takes the newest <name>.<version> it finds)
static bool runtime_present(const RtDir *dir, const char *name)
{
#ifdef _WIN32
    wchar_t p[1200];
    if (swprintf(p, 1200, L"%ls\\%hs", dir->wide, name) < 0) return false;
    return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
#else
    DIR *d = opendir(dir->utf8);
    if (!d) return false;
    bool found = false;
    for (struct dirent *de; !found && (de = readdir(d));)
        found = !strncmp(de->d_name, name, strlen(name));
    closedir(d);
    return found;
#endif
}

// The folders NGX looks for its runtimes in: LARECOMP_VK_DLSS_DIR, the exe's folder and its ngx/ subfolder, then the
// data folder (issue #34: players put the DLLs where the game's files are, not only beside the exe). The exe's folder
// is always searched: LARECOMP_VK_DLSS_DIR adds a folder, it never replaces the exe's (it did, before issue #58).
static int runtime_dirs(RtDir dirs[4])
{
    int nd = 0;
#ifdef _WIN32
    wchar_t env[1024];
    DWORD el = GetEnvironmentVariableW(L"LARECOMP_VK_DLSS_DIR", env, 1024);
    if (el && el < 1024 && rtdir_from_wide(&dirs[nd], env)) nd++;
#else
    const char *env = getenv("LARECOMP_VK_DLSS_DIR");
    if (env && *env && rtdir_from_utf8(&dirs[nd], env)) nd++;
#endif
    if (nd < 4 && exe_dir(&dirs[nd], NULL)) nd++;
    if (nd < 4 && exe_dir(&dirs[nd], "ngx")) nd++;
    const char *root = rt_data_root();
    if (nd < 4 && root && *root && rtdir_from_utf8(&dirs[nd], root)) nd++;
    return nd;
}

static DlssWhy probe(void)
{
    if (g.tried) return g.why;
    g.tried = true;
    const char *e = getenv("LARECOMP_VK_DLSS");
    if (e && *e && !atoi(e)) { g.why = DLSS_SWITCH_OFF; return g.why; }
    // Not NVIDIA, or no NGX from the driver: NVIDIA's static loader crashes when the driver's core is absent (seen on
    // AMD with _nvngx.dll), so the GPU and the core are checked before NGX is touched.
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(g.phys, &props);
    if (props.vendorID != 0x10DE) { g.why = DLSS_NEEDS_RTX; return g.why; }
#ifdef _WIN32
    // Recent drivers keep the core in their DriverStore package (registered under NGXCore), not System32 (#34).
    // NGX's static loader loads _nvngx.dll by name and crashes its init when it cannot find it (#51, 0.8.7): checking
    // it exists was not enough, its folder must join the DLL search path. The System32-only gate (0.8.8) stopped the
    // crash by making DLSS unavailable on those drivers instead. (a missing core is not a driver-version verdict)
    wchar_t coredir[MAX_PATH + 16];
    if (!nv_core_dir(coredir, MAX_PATH + 16)) { g.why = DLSS_NO_DRIVER_CORE; return g.why; }
    AddDllDirectory(coredir);  // (kept for the process: feature creation may load the core again, later)
    LOG("[temporal] dlss: _nvngx.dll in %ls, starting NGX\n", coredir);  // (a crash right after this line is NGX's init)
#else
    void *core = dlopen("libnvidia-ngx.so.1", RTLD_LAZY | RTLD_LOCAL);
    if (!core) { g.why = DLSS_NO_DRIVER_CORE; return g.why; }
    dlclose(core);
#endif
    RtDir dirs[4];
    int nd = runtime_dirs(dirs);
    g.npaths = 0;
    for (int i = 0; i < nd; i++) {
        // (each folder searched is in the log, with the verdict: Longshot's vk_dlss.cpp names them too)
        const bool present = runtime_present(&dirs[i], dlss_runtime_name());
        LOG("[temporal] dlss: %s %s in %s\n", dlss_runtime_name(), present ? "found" : "not found", dirs[i].utf8);
        if (!present || !dirs[i].wide[0]) continue;
        wcscpy(g.wdirs[g.npaths], dirs[i].wide);
        g.wpaths[g.npaths] = g.wdirs[g.npaths];
        g.npaths++;
    }
    // NGX's own files: Windows the exe's folder; Linux the data folder (an AppImage's exe folder is read-only)
    wchar_t appdata[1024];
#ifdef _WIN32
    DWORD n = GetModuleFileNameW(NULL, appdata, 1024);
    if (!n || n >= 1024) { g.why = DLSS_NO_RUNTIME; return g.why; }
    wchar_t *slash = wcsrchr(appdata, L'\\');
    if (slash) *slash = 0;
#else
    if (!widen(rt_data_root(), appdata, 1024)) widen("/tmp", appdata, 1024);
#endif
    NVSDK_NGX_FeatureCommonInfo info;
    memset(&info, 0, sizeof info);
    info.PathListInfo.Path = g.wpaths;
    info.PathListInfo.Length = (unsigned)g.npaths;
    if (NVSDK_NGX_FAILED(NVSDK_NGX_VULKAN_Init_with_ProjectID(
            kProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", appdata, g.inst, g.phys, g.dev, vkGetInstanceProcAddr,
            vkGetDeviceProcAddr, &info, NVSDK_NGX_Version_API))) {
        g.why = DLSS_NEEDS_RTX;  // (no NGX from the driver: not an NVIDIA GPU, or an old driver)
        return g.why;
    }
    LOG("[temporal] dlss: NGX started\n");
    if (NVSDK_NGX_FAILED(NVSDK_NGX_VULKAN_GetCapabilityParameters(&g.caps)) || !g.caps) {
        g.why = DLSS_NEEDS_RTX;
        return g.why;
    }
    int available = 0, needs_driver = 0;
    unsigned major = 0, minor = 0;
    NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_SuperSampling_Available, &available);
    NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &needs_driver);
    NVSDK_NGX_Parameter_GetUI(g.caps, NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMajor, &major);
    NVSDK_NGX_Parameter_GetUI(g.caps, NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMinor, &minor);
    // (g.npaths: the folders that hold the runtime. None, and NGX says no: the runtime is the likely reason, not the GPU)
    g.why = dlss_why_of_caps(needs_driver, available, g.npaths);
    if (g.why == DLSS_OK) {
        if (NVSDK_NGX_FAILED(NVSDK_NGX_VULKAN_AllocateParameters(&g.params)) || !g.params) g.why = DLSS_NEEDS_RTX;
        else g.ngx = true;
    }
    if (g.why == DLSS_NEEDS_DRIVER)  // (the installed driver, decoded, next to NGX's minimum: a 617.14 report shows which)
        LOG("[temporal] dlss: needs NVIDIA's driver %u.%u or newer (installed %u.%u.%u)\n", major, minor,
            nv_driver_major(props.driverVersion), nv_driver_minor(props.driverVersion), nv_driver_patch(props.driverVersion));
    return g.why;
}

// Whether DLSS Frame Generation could run here. NVIDIA's own answer is authoritative for the GPU, the driver and
// Windows' hardware GPU scheduling (none of those is queryable through Vulkan), but it never makes the engine available
// on its own: its runtime must sit where NGX looks, and this reason starts as NOT_CHECKED before the device exists.
static DlssgWhy dlssg_probe(void)
{
    if (!g.tried) return DLSSG_NOT_CHECKED;  // (dlss_init probes both, after the device is made)
    if (g.dlssg_tried) return g.dlssg;
    g.dlssg_tried = true;
    // (the switch and the GPU / driver / NGX checks are DLSS's to make: g.why has them once probe() ran)
    if (g.why == DLSS_SWITCH_OFF) return g.dlssg = DLSSG_SWITCH_OFF;
    if (g.why == DLSS_NEEDS_DRIVER) return g.dlssg = DLSSG_NEEDS_DRIVER;
    if (g.why == DLSS_NO_RUNTIME) return g.dlssg = DLSSG_NO_RUNTIME;
    if (g.why != DLSS_OK) return g.dlssg = DLSSG_NEEDS_RTX40;  // (no NGX / an RTX 20-30: its reason is the GPU's)
    int available = 0, needs_driver = 0;
    unsigned major = 0, minor = 0;
    NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_FrameGeneration_Available, &available);
    NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_FrameGeneration_NeedsUpdatedDriver, &needs_driver);
    NVSDK_NGX_Parameter_GetUI(g.caps, NVSDK_NGX_Parameter_FrameGeneration_MinDriverVersionMajor, &major);
    NVSDK_NGX_Parameter_GetUI(g.caps, NVSDK_NGX_Parameter_FrameGeneration_MinDriverVersionMinor, &minor);
    if (needs_driver) {
        LOG("[temporal] dlss-g: needs NVIDIA's driver %u.%u or newer\n", major, minor);
        return g.dlssg = DLSSG_NEEDS_DRIVER;
    }
    if (!available) return g.dlssg = DLSSG_NEEDS_RTX40;
    RtDir dirs[4];
    int nd = runtime_dirs(dirs);
    for (int i = 0; i < nd; i++)
        if (runtime_present(&dirs[i], dlssg_runtime_name())) return g.dlssg = DLSSG_OK;
    return g.dlssg = DLSSG_NO_RUNTIME;
}

// The quality mode whose recommended render size best matches ours (Longshot's mode_for, reduced).
static NVSDK_NGX_PerfQuality_Value pick_mode(uint32_t ow, uint32_t oh, uint32_t rw, uint32_t rh)
{
    static const NVSDK_NGX_PerfQuality_Value scaled[] = {NVSDK_NGX_PerfQuality_Value_MaxQuality,
                                                         NVSDK_NGX_PerfQuality_Value_Balanced,
                                                         NVSDK_NGX_PerfQuality_Value_MaxPerf,
                                                         NVSDK_NGX_PerfQuality_Value_UltraPerformance};
    NVSDK_NGX_PerfQuality_Value best = NVSDK_NGX_PerfQuality_Value_MaxQuality;
    double best_miss = 1e9;
    for (int i = 0; i < 4; i++) {
        unsigned w = 0, h = 0, xw = 0, xh = 0, nw = 0, nh = 0;
        float sharp = 0;
        if (NVSDK_NGX_FAILED(NGX_DLSS_GET_OPTIMAL_SETTINGS(g.caps, ow, oh, scaled[i], &w, &h, &xw, &xh, &nw, &nh, &sharp)))
            continue;
        if (!w) continue;
        double miss = (double)(w > rw ? w - rw : rw - w) / (double)w + (double)(h > rh ? h - rh : rh - h) / (double)h;
        if (miss < best_miss) best_miss = miss, best = scaled[i];
    }
    return best;
}

static bool make_feature(uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh)
{
    bool dlaa = rw == ow && rh == oh;
    NVSDK_NGX_PerfQuality_Value mode = dlaa ? NVSDK_NGX_PerfQuality_Value_DLAA : pick_mode(ow, oh, rw, rh);
    if (g.feature && g.f_ow == ow && g.f_oh == oh && g.f_mode == (int)mode) return true;
    if (g.feature) { NVSDK_NGX_VULKAN_ReleaseFeature(g.feature); g.feature = NULL; }
    NVSDK_NGX_DLSS_Create_Params cp;
    memset(&cp, 0, sizeof cp);
    uint32_t cw = dlaa ? ow : rw, ch = dlaa ? oh : rh;
    cp.Feature.InWidth = cw, cp.Feature.InHeight = ch;
    cp.Feature.InTargetWidth = ow, cp.Feature.InTargetHeight = oh;
    cp.Feature.InPerfQualityValue = mode;
    cp.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
    NVSDK_NGX_Result r = NGX_VULKAN_CREATE_DLSS_EXT(g_frame.cb, 1, 1, &g.feature, g.params, &cp);
    if (NVSDK_NGX_FAILED(r) || !g.feature) {
        LOG("[temporal] dlss: its feature was not made (%#x) for %ux%u -> %ux%u\n", (unsigned)r, rw, rh, ow, oh);
        g.feature = NULL;
        return false;
    }
    g.f_ow = ow, g.f_oh = oh, g.f_mode = (int)mode;
    LOG("[temporal] dlss: feature %ux%u -> %ux%u, mode %d\n", cw, ch, ow, oh, (int)mode);
    return true;
}

static NVSDK_NGX_Resource_VK res_view(VkImageView view, VkImage img, VkFormat fmt, uint32_t w, uint32_t h,
                                      VkImageAspectFlags aspect, bool write)
{
    VkImageSubresourceRange r = {aspect, 0, 1, 0, 1};
    return NVSDK_NGX_Create_ImageView_Resource_VK(view, img, r, fmt, w, h, write);
}

static bool dlss_start(void *ctx, uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh, bool hdr)
{
    (void)ctx, (void)hdr;
    if (probe() != DLSS_OK) return false;
    return make_feature(rw, rh, ow, oh);
}

static bool dlss_prepare(void *ctx, const TemporalInputs *in)
{
    (void)ctx;
    if (!in) return false;
    return make_feature(in->render_w, in->render_h, in->display_w, in->display_h);
}

static bool dlss_evaluate(void *ctx, const TemporalInputs *in)
{
    (void)ctx;
    if (!g.ngx || !g.feature || !g_frame.cb) return false;
    if (!g_frame.has_jitter) return false;
    NVSDK_NGX_Resource_VK color = res_view(g_frame.color_view, g_frame.color, g_frame.color_format, g_frame.color_w,
                                           g_frame.color_h, VK_IMAGE_ASPECT_COLOR_BIT, false);
    bool d32 = g_frame.depth_format == VK_FORMAT_D32_SFLOAT || g_frame.depth_format == VK_FORMAT_D32_SFLOAT_S8_UINT;
    NVSDK_NGX_Resource_VK depth = res_view(g_frame.depth_view, g_frame.depth, g_frame.depth_format, g_frame.depth_w,
                                           g_frame.depth_h, d32 ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT,
                                           false);
    NVSDK_NGX_Resource_VK mv = res_view(g_frame.motion_view, g_frame.motion, g_frame.motion_format, g_frame.motion_w,
                                        g_frame.motion_h, VK_IMAGE_ASPECT_COLOR_BIT, false);
    NVSDK_NGX_Resource_VK output = res_view(g_frame.output_view, g_frame.output, g_frame.output_format,
                                            g_frame.output_w, g_frame.output_h, VK_IMAGE_ASPECT_COLOR_BIT, true);
    NVSDK_NGX_VK_DLSS_Eval_Params ep;
    memset(&ep, 0, sizeof ep);
    ep.Feature.pInColor = &color;
    ep.Feature.pInOutput = &output;
    ep.pInDepth = &depth;
    ep.pInMotionVectors = &mv;
    ep.InJitterOffsetX = g_frame.jitter_x;
    ep.InJitterOffsetY = g_frame.jitter_y;
    ep.InRenderSubrectDimensions.Width = g_frame.color_w;
    ep.InRenderSubrectDimensions.Height = g_frame.color_h;
    ep.InReset = (in && in->reset) || g_frame.force_reset ? 1 : 0;
    ep.InMVScaleX = 1.0f;
    ep.InMVScaleY = 1.0f;
    NVSDK_NGX_Result r = NGX_VULKAN_EVALUATE_DLSS_EXT(g_frame.cb, g.feature, g.params, &ep);
    return !NVSDK_NGX_FAILED(r);
}

static void dlss_release(void *ctx)
{
    (void)ctx;
    if (g.feature) NVSDK_NGX_VULKAN_ReleaseFeature(g.feature);
    g.feature = NULL;
    g.f_ow = g.f_oh = 0;
}

static const TemporalEngine g_engine = {"dlss", dlss_start, dlss_prepare, dlss_evaluate, dlss_release, NULL};

void dlss_init(VkInstance instance, VkDevice dev, VkPhysicalDevice phys)
{
    if (g.tried) return;
    g.inst = instance, g.dev = dev, g.phys = phys;
    probe();
    log_why_once();
    DlssgWhy fg = dlssg_probe();
    if (fg != DLSSG_OK) LOG("[temporal] dlss-g: unavailable: %s\n", dlssg_why_text(fg));
    else LOG("[temporal] dlss-g\n");
}

void dlss_shutdown(void)
{
    dlss_release(NULL);
    if (g.ngx) NVSDK_NGX_VULKAN_Shutdown1(g.dev);
    g.ngx = false;
}

DlssWhy dlss_why(void) { return probe(); }
bool dlss_available(void) { return probe() == DLSS_OK; }
DlssgWhy dlssg_why(void) { return dlssg_probe(); }
bool dlssg_available(void) { return dlssg_why() == DLSSG_OK; }
const TemporalEngine *dlss_engine(void) { return dlss_available() ? &g_engine : NULL; }
const TemporalEngine *dlaa_engine(void) { return dlss_available() ? &g_engine : NULL; }
void dlss_set_frame(const DlssFrame *frame) { if (frame) g_frame = *frame; }

#else  // no NGX SDK in this build

void dlss_init(VkInstance instance, VkDevice dev, VkPhysicalDevice phys) { (void)instance, (void)dev, (void)phys; }
void dlss_shutdown(void) {}
DlssWhy dlss_why(void) { static bool logged; if (!logged) { logged = true; LOG("[temporal] dlss: unavailable: %s\n", dlss_why_text(DLSS_NO_SDK)); } return DLSS_NO_SDK; }
bool dlss_available(void) { return false; }
DlssgWhy dlssg_why(void) { static bool logged; if (!logged) { logged = true; LOG("[temporal] dlss-g: unavailable: %s\n", dlssg_why_text(DLSSG_NO_SDK)); } return DLSSG_NO_SDK; }
bool dlssg_available(void) { return false; }
const TemporalEngine *dlss_engine(void) { return NULL; }
const TemporalEngine *dlaa_engine(void) { return NULL; }
void dlss_set_frame(const DlssFrame *frame) { (void)frame; }

#endif
