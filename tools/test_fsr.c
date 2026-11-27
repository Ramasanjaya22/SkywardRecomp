// Static checks for the FSR availability/version decisions (no game files, no Vulkan, no AMD DLLs).
#include "nvn/vulkan/fsr_why.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

int main(void)
{
    CHECK(fsr_version_kind("4.0.0") == 4);
    CHECK(fsr_version_kind("4.1.2") == 4);
    CHECK(fsr_version_kind("FSR 4.0.0") == 4);
    CHECK(fsr_version_kind("3.1.4") == 3);
    CHECK(fsr_version_kind("3.0.9") == 0);   // FSR 3.0 is not the 3.1 the issue asks for
    CHECK(fsr_version_kind("2.0.0") == 0);
    CHECK(fsr_version_kind(NULL) == 0);

    CHECK(fsr_version_better(NULL, "3.1.0"));
    CHECK(fsr_version_better("3.1.5", "4.0.0"));
    CHECK(fsr_version_better("4.0.0", "4.1.0"));
    CHECK(fsr_version_better("4.0.1", "4.0.2"));
    CHECK(!fsr_version_better("4.1.0", "4.1.0"));   // keep AMD's first of equal versions
    CHECK(!fsr_version_better("4.2.0", "3.1.9"));
    CHECK(!fsr_version_better("4.0.0", "nonsense"));

    for (int i = 0; i < FSR_WHY_COUNT; i++) {
        const char *t = fsr_why_text((FsrWhy)i);
        CHECK(t && *t);
    }
    // camera planes: view = identity, vp = a known OpenGL-style perspective.
    float ident[16] = {0};
    for (int i = 0; i < 4; i++) ident[i * 4 + i] = 1.0f;
    double p[16] = {0};
    const double n = 0.1, f = 100.0, fovy = 1.2, t = 1.0 / tan(fovy / 2);
    p[0] = t; p[5] = t; p[10] = -(f + n) / (f - n); p[11] = -1; p[14] = -2 * f * n / (f - n);
    double gn = 0, gf = 0, gfov = 0;
    CHECK(fsr_camera_planes(p, ident, &gn, &gf, &gfov));
    CHECK(fabs(gn - n) < 1e-6 && fabs(gf - f) < 1e-4 && fabs(gfov - fovy) < 1e-6);
    CHECK(!fsr_camera_planes(p, (const float[16]){0}, &gn, &gf, &gfov));  // singular view

    printf("fsr: %d checks failed\n", fails);
    return fails != 0;
}
