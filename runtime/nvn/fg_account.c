// Frame generation's cost, kept apart from the game's own (plan todo 14); see fg_account.h.
#include "fg_account.h"

static uint64_t g_fg_gpu_ns;     // cumulative: the maker's submissions' GPU ns
static uint64_t g_made_pending;  // made frames shown since the FPS counter last took them
static uint32_t g_frame_made;    // made frames of the game frame last noted

void fg_gpu_note(uint64_t ns) {
    if (!ns) return;
    __atomic_add_fetch(&g_fg_gpu_ns, ns, __ATOMIC_RELAXED);
}

uint64_t fg_gpu_ns(void) { return __atomic_load_n(&g_fg_gpu_ns, __ATOMIC_RELAXED); }

void fg_present_note(uint32_t presents) {
    uint32_t made = presents > 1 ? presents - 1 : 0;  // (a frame's first present is its real one)
    __atomic_store_n(&g_frame_made, made, __ATOMIC_RELAXED);
    if (made) __atomic_add_fetch(&g_made_pending, made, __ATOMIC_RELAXED);
}

uint32_t fg_frame_made(void) { return __atomic_load_n(&g_frame_made, __ATOMIC_RELAXED); }

uint64_t fg_made_presents_take(void) { return __atomic_exchange_n(&g_made_pending, 0, __ATOMIC_RELAXED); }
