#ifndef SKYWARD_NV_DRIVER_VERSION_H
#define SKYWARD_NV_DRIVER_VERSION_H

// Decodes VkPhysicalDeviceProperties::driverVersion for NVIDIA (vendorID 0x10DE). NVIDIA packs it itself, not as
// VK_VERSION_*: major = bits 22..31, minor = bits 14..21, patch = bits 6..13 (617.14 is 617 / 14). Other vendors pack
// their own way and are not decoded here. Pure C: no Vulkan, SDL or cpu.h types (tools/test_nv_driver_version.c).

#include <stdbool.h>
#include <stdint.h>

#define NV_VENDOR_ID 0x10DEu

static inline uint32_t nv_driver_major(uint32_t v) { return (v >> 22) & 0x3FFu; }
static inline uint32_t nv_driver_minor(uint32_t v) { return (v >> 14) & 0xFFu; }
static inline uint32_t nv_driver_patch(uint32_t v) { return (v >> 6) & 0xFFu; }

// True when the NVIDIA driver is at least major.minor (lexicographic on the decoded numbers).
static inline bool nv_driver_at_least(uint32_t v, uint32_t major, uint32_t minor) {
    uint32_t dmaj = nv_driver_major(v), dmin = nv_driver_minor(v);
    return dmaj > major || (dmaj == major && dmin >= minor);
}

#endif
