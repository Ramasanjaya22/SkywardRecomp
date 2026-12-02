#ifndef SKYWARD_DLSS_WHY_H
#define SKYWARD_DLSS_WHY_H

#include <stdbool.h>

// Why the optional NVIDIA DLSS engine cannot run. Pure data: no Vulkan, no NVIDIA types (tools/test_dlss.py).
typedef enum {
    DLSS_OK = 0,
    DLSS_SWITCH_OFF,   // LARECOMP_VK_DLSS=0
    DLSS_NO_SDK,       // built without NVIDIA's NGX SDK (LARECOMP_NGX_SDK)
    DLSS_NO_RUNTIME,   // DLSS runtime (nvngx_dlss.dll / libnvidia-ngx-dlss.so.*) not found beside the exe or in LARECOMP_VK_DLSS_DIR
    DLSS_NEEDS_RTX,    // NGX started but DLSS is not available (not an RTX GPU)
    DLSS_NEEDS_DRIVER, // NVIDIA's driver is too old for DLSS
    DLSS_WHY_COUNT
} DlssWhy;

const char *dlss_why_text(DlssWhy why);

// The runtime file name NGX loads on this OS.
const char *dlss_runtime_name(void);

#endif
