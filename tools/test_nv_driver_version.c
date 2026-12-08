// Headless test for runtime/hle/nv_driver_version.h (issue #34): NVIDIA's driverVersion packing, and the minimum check.
// Build: clang -std=gnu11 -Wall -Wextra -Iruntime tools/test_nv_driver_version.c
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hle/nv_driver_version.h"
#include "nvn/vulkan/dlss_why.h"

static int failures;

#define CHECK(cond, ...) do { if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

static uint32_t pack(uint32_t major, uint32_t minor, uint32_t patch) {
    return (major << 22) | (minor << 14) | (patch << 6);
}

int main(void) {
    // the reported driver: 617.14 must decode as 617.14 (the bug was reading it as VK_VERSION_* or minor = 0)
    uint32_t v617 = pack(617, 14, 0);
    CHECK(nv_driver_major(v617) == 617, "617.14 major = %u", nv_driver_major(v617));
    CHECK(nv_driver_minor(v617) == 14, "617.14 minor = %u", nv_driver_minor(v617));

    uint32_t v550 = pack(550, 54, 14);  // 550.54.14
    CHECK(nv_driver_major(v550) == 550 && nv_driver_minor(v550) == 54 && nv_driver_patch(v550) == 14,
          "550.54.14 decoded as %u.%u.%u", nv_driver_major(v550), nv_driver_minor(v550), nv_driver_patch(v550));

    uint32_t v570 = pack(570, 86, 16);  // 570.86.16
    CHECK(nv_driver_major(v570) == 570 && nv_driver_minor(v570) == 86, "570.86 decoded as %u.%u",
          nv_driver_major(v570), nv_driver_minor(v570));

    // the decoded fields must not bleed into each other at the field edges
    CHECK(nv_driver_minor(pack(550, 255, 0)) == 255, "minor 255 bled");
    CHECK(nv_driver_major(pack(1023, 0, 0)) == 1023, "major 1023 bled");
    CHECK(nv_driver_minor(pack(550, 0, 63)) == 0, "patch bled into minor");

    // minimum check: at least major.minor
    CHECK(nv_driver_at_least(v617, 550, 0), "617.14 rejected for minimum 550.0");
    CHECK(nv_driver_at_least(v550, 550, 54), "550.54 rejected for minimum 550.54");
    CHECK(!nv_driver_at_least(pack(550, 53, 0), 550, 54), "550.53 accepted for minimum 550.54");
    CHECK(!nv_driver_at_least(pack(549, 255, 0), 550, 0), "549.255 accepted for minimum 550.0");
    CHECK(nv_driver_at_least(pack(551, 0, 0), 550, 54), "551.0 rejected for minimum 550.54");
    CHECK(!nv_driver_at_least(pack(470, 82, 0), 550, 0), "old 470.82 accepted for minimum 550.0");

    CHECK(NV_VENDOR_ID == 0x10DEu, "NV vendor id");

    // every DLSS reason has its own text (the menu and log show it); the missing-core reason is not the version one
    for (int w = DLSS_OK; w < DLSS_WHY_COUNT; w++)
        CHECK(strcmp(dlss_why_text((DlssWhy)w), "unknown") != 0, "DLSS reason %d has no text", w);
    CHECK(strstr(dlss_why_text(DLSS_NO_DRIVER_CORE), "reinstall") != NULL, "missing core text");

    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("test_nv_driver_version: all cases passed\n");
    return 0;
}
