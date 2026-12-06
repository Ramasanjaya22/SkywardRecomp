// C shim over rt::reshade for the C present path.
#include "fx_c.h"

#include "fx_runtime.h"

#include <stdio.h>

#include <string>

extern "C" {

bool las_reshade_idle(void) {
    return !rt::reshade::enabled.load(std::memory_order_relaxed) && !rt::reshade::needs_tick.load(std::memory_order_relaxed);
}
bool las_reshade_enabled(void) { return rt::reshade::enabled.load(std::memory_order_acquire); }
bool las_reshade_select(const char *preset_file) {
    if (!preset_file || !*preset_file) return false;
    rt::reshade::select_user(preset_file);
    return rt::reshade::user_selection() == preset_file;
}
void las_reshade_select_off(void) { rt::reshade::select_off(); }
bool las_reshade_restore(void) { return rt::reshade::restore_user(); }
static void copy_out(const std::string &s, char *out, size_t n) {
    if (n) snprintf(out, n, "%s", s.c_str());
}
void las_reshade_user_selection(char *out, size_t n) { copy_out(rt::reshade::user_selection(), out, n); }
void las_reshade_status(char *out, size_t n) { copy_out(rt::reshade::status(), out, n); }
void las_reshade_tick(void) {
    if (rt::reshade::needs_tick.load(std::memory_order_acquire)) rt::reshade::tick();
}
bool las_reshade_ready(TexBackend *picture) { return rt::reshade::ready(picture, false); }
bool las_reshade_record(VkCommandBuffer cb, TexBackend *picture) { return rt::reshade::record(cb, picture, 0, false); }
void las_reshade_set_depth_provider(VkImageView (*provider)(uint32_t, uint32_t)) { rt::reshade::set_depth_provider(provider); }
void las_reshade_set_depth_orientation(int reversed) { rt::reshade::set_depth_orientation(reversed); }

}
