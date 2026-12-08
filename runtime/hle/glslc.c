// glslc (subsdk0) is bound as three HLE stubs. Game shaders come from the host translator working on the NVN
// binary, so the runtime GLSL compiler is not on the render path. The 90-second run never reached glslcCompile,
// and glslcInitialize's result is unchecked at its only call site (main 0x7000e2d0c8..0x7000e2d110).
// These no-ops are intentional: keep the observed return 0 so boot is unchanged, but drop the UNIMPLEMENTED log.
#include "../hle.h"
#include "../rt.h"

HLE_FUNC("glslcInitialize", glslc_initialize) { LOG("[DIAG] glslcInitialize lr=%llx x0=%llx\n", (unsigned long long)c->x[30], (unsigned long long)c->x[0]); c->x[0] = 0; }
HLE_FUNC("glslcSetAllocator", glslc_set_allocator) { LOG("[DIAG] glslcSetAllocator lr=%llx\n", (unsigned long long)c->x[30]); c->x[0] = 0; }
HLE_FUNC("glslcCompile", glslc_compile) {
    // DIAG(linkle): prove whether missing Linkle submeshes hit runtime glslcCompile!
    static int n = 0;
    n++;
    LOG("[DIAG] glslcCompile #%d lr=%llx obj=%llx\n", n, (unsigned long long)c->x[30], (unsigned long long)c->x[0]);
    c->x[0] = 0;
}
