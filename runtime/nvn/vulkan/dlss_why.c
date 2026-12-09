#include "dlss_why.h"

// NGX's answer, told with whether the runtime was found anywhere NGX is pointed (Longshot's vk_dlss.cpp does the same
// after NGX says no: a runtime found in none of the folders is the likely reason, with one there the GPU)
DlssWhy dlss_why_of_caps(bool needs_driver, bool available, int folders_with_runtime)
{
    // (issue #34: with the runtime in no folder NGX looks, its driver verdict is not about the driver — a current
    // driver was told it was too old. Only an "available" keeps the engine: NGX then found a runtime itself.)
    if (needs_driver && folders_with_runtime > 0) return DLSS_NEEDS_DRIVER;
    if (available) return DLSS_OK;
    return folders_with_runtime > 0 ? DLSS_NEEDS_RTX : DLSS_NO_RUNTIME;
}

const char *dlss_why_text(DlssWhy why)
{
    switch (why) {
    case DLSS_OK:           return "available";
    case DLSS_SWITCH_OFF:   return "LARECOMP_VK_DLSS=0";
    case DLSS_NO_SDK:       return "this build doesn't include DLSS (the x86-64 releases do)";
#ifdef _WIN32
    case DLSS_NO_RUNTIME:   return "nvngx_dlss.dll not found: put it next to the game's exe";
#else
    case DLSS_NO_RUNTIME:   return "libnvidia-ngx-dlss.so not found: put it next to the game's exe";
#endif
    case DLSS_NEEDS_RTX:    return "DLSS needs an NVIDIA RTX GPU";
    case DLSS_NEEDS_DRIVER: return "NVIDIA's driver is too old for DLSS";
    case DLSS_NO_DRIVER_CORE: return "NVIDIA's driver files (_nvngx) are missing: reinstall the NVIDIA driver";
    case DLSS_NOT_STARTED:  return "DLSS starts with the game: choose it, then restart";
    case DLSS_CRASHED:      return "NVIDIA's DLSS crashed the game on an earlier start: it is tried again after a driver update";
    default:                return "unknown";
    }
}

bool dlss_ngx_wanted(bool dlss_or_dlaa_chosen, bool upscaler_auto, bool recommended_pending, bool forced_on)
{
    return dlss_or_dlaa_chosen || upscaler_auto || recommended_pending || forced_on;
}

const char *dlss_runtime_name(void)
{
#ifdef _WIN32
    return "nvngx_dlss.dll";
#else
    return "libnvidia-ngx-dlss.so";
#endif
}

const char *dlssg_why_text(DlssgWhy why)
{
    switch (why) {
    case DLSSG_OK:           return "available";
    case DLSSG_NOT_CHECKED:  return "not checked yet (device init sets this)";
    case DLSSG_SWITCH_OFF:   return "LARECOMP_VK_DLSS=0";
    case DLSSG_NO_SDK:       return "this build doesn't include DLSS Frame Generation (the x86-64 releases do)";
#ifdef _WIN32
    case DLSSG_NO_RUNTIME:   return "nvngx_dlssg.dll not found: put it next to the game's exe";
#else
    case DLSSG_NO_RUNTIME:   return "libnvidia-ngx-dlssg.so not found: put it next to the game's exe";
#endif
    case DLSSG_NEEDS_RTX40:  return "DLSS Frame Generation needs an NVIDIA RTX 40 or newer GPU (with hardware GPU scheduling on Windows)";
    case DLSSG_NEEDS_DRIVER: return "NVIDIA's driver is too old for DLSS Frame Generation";
    default:                 return "unknown";
    }
}

const char *dlssg_runtime_name(void)
{
#ifdef _WIN32
    return "nvngx_dlssg.dll";
#else
    return "libnvidia-ngx-dlssg.so";
#endif
}
