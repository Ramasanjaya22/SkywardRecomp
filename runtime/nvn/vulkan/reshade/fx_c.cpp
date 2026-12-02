// C shim over rt::reshade for the C present path.
#include "fx_c.h"

#include "fx_runtime.h"

extern "C" {

bool las_reshade_idle(void) {
    return !rt::reshade::enabled.load(std::memory_order_relaxed) && !rt::reshade::needs_tick.load(std::memory_order_relaxed);
}
bool las_reshade_enabled(void) { return rt::reshade::enabled.load(std::memory_order_acquire); }
void las_reshade_tick(void) {
    if (rt::reshade::needs_tick.load(std::memory_order_acquire)) rt::reshade::tick();
}
bool las_reshade_ready(TexBackend *picture) { return rt::reshade::ready(picture, false); }
bool las_reshade_record(VkCommandBuffer cb, TexBackend *picture) { return rt::reshade::record(cb, picture, 0, false); }
void las_reshade_set_depth_provider(VkImageView (*provider)(uint32_t, uint32_t)) { rt::reshade::set_depth_provider(provider); }

}
