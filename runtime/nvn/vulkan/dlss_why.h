#ifndef SKYWARD_DLSS_WHY_H
#define SKYWARD_DLSS_WHY_H

#include <stdbool.h>

// Why the optional NVIDIA DLSS engine cannot run. Pure data: no Vulkan, no NVIDIA types (tools/test_dlss.py).
typedef enum {
    DLSS_OK = 0,
    DLSS_SWITCH_OFF,   // LARECOMP_VK_DLSS=0
    DLSS_NO_SDK,       // built without NVIDIA's NGX SDK (LARECOMP_NGX_SDK)
    DLSS_NO_RUNTIME,   // DLSS runtime (nvngx_dlss.dll / libnvidia-ngx-dlss.so.*) not beside the exe, in the data folder, or in LARECOMP_VK_DLSS_DIR
    DLSS_NEEDS_RTX,    // NGX started but DLSS is not available (not an RTX GPU)
    DLSS_NEEDS_DRIVER, // NVIDIA's driver is too old for DLSS (NGX's own verdict)
    DLSS_NO_DRIVER_CORE, // NVIDIA's driver core (_nvngx.dll / libnvidia-ngx.so.1) is missing: not a version verdict
    DLSS_WHY_COUNT
} DlssWhy;

const char *dlss_why_text(DlssWhy why);

// The reason once NGX is running: its NeedsUpdatedDriver and Available answers, and how many folders hold the runtime.
// DLSS_OK means NGX says yes (the caller still has to allocate its parameters). Pure: tools/test_gpu_caps.py.
DlssWhy dlss_why_of_caps(bool needs_driver, bool available, int folders_with_runtime);

// The runtime file name NGX loads on this OS.
const char *dlss_runtime_name(void);

// Why the optional NVIDIA DLSS Frame Generation engine (DLSS-G / MFG) cannot run: the same shape as DlssWhy, kept apart
// because the two runtimes and the GPU requirements differ (DLSS-G needs an RTX 40+ and hardware GPU scheduling on
// Windows). DLSSG_NOT_CHECKED is the initial state: only device init's probe, with the runtime present and NVIDIA's own
// answer, may turn it into DLSSG_OK.
typedef enum {
    DLSSG_OK = 0,
    DLSSG_NOT_CHECKED,  // device init has not probed it yet
    DLSSG_SWITCH_OFF,   // LARECOMP_VK_DLSS=0
    DLSSG_NO_SDK,       // built without NVIDIA's NGX SDK (LARECOMP_NGX_SDK)
    DLSSG_NO_RUNTIME,   // nvngx_dlssg.dll / libnvidia-ngx-dlssg.so.* not beside the exe, in the data folder, or in LARECOMP_VK_DLSS_DIR
    DLSSG_NEEDS_RTX40,  // not an RTX 40/50, or NVIDIA reports no frame generation (HWS off on Windows)
    DLSSG_NEEDS_DRIVER, // NVIDIA's driver is too old for DLSS Frame Generation
    DLSSG_WHY_COUNT
} DlssgWhy;

const char *dlssg_why_text(DlssgWhy why);

// The Frame Generation runtime file name NGX loads on this OS.
const char *dlssg_runtime_name(void);

#endif
