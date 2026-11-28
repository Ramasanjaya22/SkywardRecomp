#include "dlss_why.h"

const char *dlss_why_text(DlssWhy why)
{
    switch (why) {
    case DLSS_OK:           return "available";
    case DLSS_SWITCH_OFF:   return "LARECOMP_VK_DLSS=0";
    case DLSS_NO_SDK:       return "built without NVIDIA's NGX SDK (LARECOMP_NGX_SDK)";
    case DLSS_NO_RUNTIME:   return "nvngx_dlss.dll not found";
    case DLSS_NEEDS_RTX:    return "DLSS needs an NVIDIA RTX GPU";
    case DLSS_NEEDS_DRIVER: return "NVIDIA's driver is too old for DLSS";
    default:                return "unknown";
    }
}

const char *dlss_runtime_name(void)
{
#ifdef _WIN32
    return "nvngx_dlss.dll";
#else
    return "libnvidia-ngx-dlss.so";
#endif
}
