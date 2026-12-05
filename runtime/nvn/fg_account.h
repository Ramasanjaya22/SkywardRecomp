// Frame generation's cost, kept apart from the game's own (plan todo 14): the 30 fps hold (pace.c) and dynamic
// resolution (output_scale.c) budget the game's frame - the game's GPU work and the window step's. A frame maker's
// GPU work and the made frames it shows are extra: they run in the display's headroom, not the game's budget. The
// backends' GPU timers count every submission (their figures are raw), so the maker's submissions are noted here and
// the consumers take that share back out. No budget or threshold was raised to make room for it.
//
// Pure C, no Vulkan: the Vulkan backend notes the maker's submissions (exec.c vk_framegen_cmd / gpu_timer_add) and
// its presents; tools/test_pace.c and tools/test_dynres.c note a simulated share the same way, and the controllers
// must not act on it. Metal has no frame generation: its share stays 0 and the accounting is a no-op.
#pragma once
#include <stdint.h>

// The GPU time of the frame maker's submissions so far (ns, cumulative). Atomic: noted on the render thread, read by
// the frame pacer and dynamic resolution on theirs (a frame's reading is a delta, as with the backend's own timer).
void fg_gpu_note(uint64_t ns);
uint64_t fg_gpu_ns(void);

// The presents of one game frame - its real frame included (1: frame generation off or its fallback; 0: nothing was
// shown). Call once per game frame, always: the made frames (presents - 1) are this frame's, never the last one's.
void fg_present_note(uint32_t presents);
// the made frames of the game frame last noted (the [stats] line: "fg X ms (N made)")
uint32_t fg_frame_made(void);
// the made frames shown since the last call, and taken: the FPS counter's share. A made frame is never a game frame:
// the pacer, dynamic resolution and the game's own counters count one per game step (the FPS counter wants them all).
uint64_t fg_made_presents_take(void);
