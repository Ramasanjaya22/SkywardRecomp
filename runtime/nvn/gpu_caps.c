#include "gpu_caps.h"

// The table. Bilinear is the fallback on every backend; FSR 1 and MetalFX are built into their renderer, so their
// answer is known here. The vendors' temporal engines need a probe (the DLL / SDK and the GPU), so they start at
// GPU_WHY_NOT_CHECKED until device init calls gpu_caps_set_available(). The planned engines are in no build yet, so
// they stay unavailable with that reason.
//
// Vulkan-only rows read GPU_WHY_OTHER_OS on macOS so the menu can explain a value saved on Windows; the id itself is
// clamped to MetalFX there by gpu_caps_gate() below.
#ifdef __APPLE__
#define VK_FSR1_AVAILABLE false
#define VK_FSR1_WHY GPU_WHY_OTHER_OS
#define VK_PROBE_WHY GPU_WHY_OTHER_OS
#define METALFX_AVAILABLE true
#define METALFX_WHY GPU_WHY_OK
#else
#define VK_FSR1_AVAILABLE true
#define VK_FSR1_WHY GPU_WHY_OK
#define VK_PROBE_WHY GPU_WHY_NOT_CHECKED
#define METALFX_AVAILABLE false
#define METALFX_WHY GPU_WHY_OTHER_OS
#endif

static GpuCapsRow g_rows[] = {
    { GPU_ENGINE_BILINEAR, "Bilinear", false, true, GPU_WHY_OK },
    { GPU_ENGINE_METALFX, "MetalFX", false, METALFX_AVAILABLE, METALFX_WHY },
    { GPU_ENGINE_FSR1, "AMD FSR 1", true, VK_FSR1_AVAILABLE, VK_FSR1_WHY },
    { GPU_ENGINE_FSR, "AMD FSR 3.1 / 4", true, false, VK_PROBE_WHY },
    { GPU_ENGINE_DLSS, "NVIDIA DLSS", true, false, VK_PROBE_WHY },
    { GPU_ENGINE_DLAA, "NVIDIA DLAA", true, false, VK_PROBE_WHY },
    { GPU_ENGINE_FSR_AA, "AMD FSR Native AA", true, false, VK_PROBE_WHY },
    { GPU_ENGINE_FSR_FI, "AMD FSR Frame Interpolation", true, false, GPU_WHY_NOT_IMPLEMENTED },
    { GPU_ENGINE_DLSS_G, "NVIDIA DLSS Frame Generation", true, false, GPU_WHY_NOT_IMPLEMENTED },
    { GPU_ENGINE_ANTI_LAG2, "AMD Radeon Anti-Lag 2", true, false, GPU_WHY_NOT_IMPLEMENTED },
    { GPU_ENGINE_REFLEX, "NVIDIA Reflex", true, false, GPU_WHY_NOT_IMPLEMENTED },
};

#undef VK_FSR1_AVAILABLE
#undef VK_FSR1_WHY
#undef VK_PROBE_WHY
#undef METALFX_AVAILABLE
#undef METALFX_WHY

int gpu_caps_count(void) { return (int)(sizeof g_rows / sizeof g_rows[0]); }

const GpuCapsRow *gpu_caps_at(int i) { return i >= 0 && i < gpu_caps_count() ? &g_rows[i] : NULL; }

const GpuCapsRow *gpu_caps_row(GpuEngine id) {
    for (int i = 0; i < gpu_caps_count(); i++)
        if (g_rows[i].id == id) return &g_rows[i];
    return NULL;
}

bool gpu_caps_available(GpuEngine id) {
    const GpuCapsRow *r = gpu_caps_row(id);
    return r && r->available;
}

GpuWhy gpu_caps_why(GpuEngine id) {
    const GpuCapsRow *r = gpu_caps_row(id);
    return r ? r->why : GPU_WHY_COUNT;
}

bool gpu_caps_set_available(GpuEngine id, bool available, GpuWhy why) {
    for (int i = 0; i < gpu_caps_count(); i++) {
        if (g_rows[i].id != id) continue;
        g_rows[i].available = available;
        // Unavailable with no reason would leave the menu with a blank "Unavailable:"; the probe's not-yet state is the
        // honest one when a caller passes GPU_WHY_OK for a failure.
        g_rows[i].why = available ? GPU_WHY_OK : (why == GPU_WHY_OK ? GPU_WHY_NOT_CHECKED : why);
        return true;
    }
    return false;
}

const char *gpu_caps_name(GpuEngine id) {
    const GpuCapsRow *r = gpu_caps_row(id);
    return r ? r->name : "";
}

const char *gpu_caps_reason_text(GpuWhy why) {
    switch (why) {
    case GPU_WHY_OK:              return "available";
    case GPU_WHY_SWITCH_OFF:      return "turned off by the LARECOMP_VK_* switch";
    case GPU_WHY_NO_RUNTIME:      return "the engine's runtime files were not found beside the game";
    case GPU_WHY_NOT_BUILT:       return "this build does not include the engine";
    case GPU_WHY_NEEDS_GPU:       return "the GPU does not support the engine";
    case GPU_WHY_NO_EXTENSION:    return "the GPU or driver lacks a Vulkan feature the engine needs";
    case GPU_WHY_OTHER_OS:        return "not available on this OS";
    case GPU_WHY_NOT_IMPLEMENTED: return "planned: not in this build yet";
    case GPU_WHY_NOT_CHECKED:     return "not checked yet (device init sets this)";
    default:                      return "unknown";
    }
}

GpuEngine gpu_caps_gate(GpuEngine id) {
#ifdef __APPLE__
    const GpuCapsRow *r = gpu_caps_row(id);
    if (r && r->vulkan_only) return GPU_ENGINE_METALFX;
#endif
    return id;
}
