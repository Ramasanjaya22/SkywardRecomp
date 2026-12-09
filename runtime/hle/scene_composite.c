// The scene composite: each frame the game composites its finished scene into the window image with one unblended
// full-screen draw that samples the scene image, then draws the HUD on top (blended). The renderers (runtime/nvn/renderer.m,
// vulkan/exec.c) find that draw, so the runtime knows when the world is on screen - not the pause menu, title or file select
// (frame pacing: runtime/nvn/pace.c) - and what size the game rendered the scene at (LARECOMP_LOG_SCENE).
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include "../rt.h"

uint64_t renderer_present_count(void);

static uint64_t g_scene_frame = ~0ull;  // the scene composite was drawn

// Could an image of sw x sh be the scene, composited into a w x h window image? The game's dynamic resolution rendered
// busy scenes smaller (1536x864, 1280x720 into a 1920x1080 window image: the outdoors, D8), so any size from half the
// window's width up, at its aspect ratio; the scratch draws into the window images sample a quarter of it or less.
bool scene_composite_size(uint32_t sw, uint32_t sh, uint32_t w, uint32_t h) {
    uint64_t a = (uint64_t)sw * h, b = (uint64_t)sh * w;
    return sw * 2 >= w && sw <= w && sh <= h && (a > b ? a - b : b - a) * 100 <= (uint64_t)w * h;
}

// LARECOMP_LOG_SCENE=<n>: every n presented frames, log the size of the scene image the game composited into the window
// image (guest sizes, as the game allocated them: its main pass resolution) - checks the game's dynamic resolution.
void scene_size_log(bool composite, uint32_t sw, uint32_t sh, uint32_t w, uint32_t h) {
    static long every = -1;
    static uint64_t last = ~0ull;
    if (every < 0) every = getenv("LARECOMP_LOG_SCENE") ? atol(getenv("LARECOMP_LOG_SCENE")) : 0;
    if (every <= 0 || !composite) return;
    uint64_t f = renderer_present_count();
    if (f / every == last) return;
    last = f / every;
    LOG("[scene] frame %llu scene %ux%u window image %ux%u\n", (unsigned long long)f, sw, sh, w, h);
}

// The renderer found the scene composite in the draw it is translating.
void scene_composite_seen(void) { g_scene_frame = renderer_present_count(); }

// The world is on screen (its composite drawn this frame or the last three: the render thread can be a frame or two
// behind the game's) - not the pause menu, title or file select. (Frame pacing: runtime/nvn/pace.c.)
bool world_on_screen(void) {
    uint64_t f = g_scene_frame;
    return f != ~0ull && renderer_present_count() - f <= 3;
}
