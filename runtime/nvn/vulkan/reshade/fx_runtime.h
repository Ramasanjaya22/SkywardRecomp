// Longshot's fx_runtime.h (GPL-3.0), used here under MIT per the owner's 2026-11-25 exception.
#pragma once

#include <vulkan/vulkan.h>

#include <atomic>
#include <string>
#include <vector>

struct TexBackend;  // (vk.h: the backend's image record)

namespace rt::reshade {

// The player's files: <data root>/reshade/{presets,shaders,textures}. Nothing creates these folders yet; the import
// step (Task 4) does, and user_presets() only reads what is already there.
constexpr const char *presets_folder = "presets";
constexpr const char *shaders_folder = "shaders";
constexpr const char *textures_folder = "textures";

// Off and empty until the player picks a preset. No state is allocated with Off.
extern std::atomic<bool> enabled;
extern std::atomic<bool> needs_tick;       // the render thread must call tick() this frame
extern std::atomic<bool> depth_requested;  // the selected preset samples the frame's camera depth

// There are no built-in presets here (Longshot's fx_builtin.h and fx_clarity.h are dropped), so Longshot's
// select(int) is split in two: select_off() stops the effect, select_user() stores the selection and enables it.
// The only preset there is comes from presets/selected.txt.
void select_off();
void select_user(std::string name);
// The saved ON/OFF choice (reshade/enabled.txt, written by the two calls above): read once, at the first present or
// the first Visuals page, so the player's post-processing comes back on after a restart. True when it was restored.
bool restore_user();
// Preview (a hover in the launcher): show one preset without saving it, then restore saved_preset (0 = Off, 1 = the
// saved selection).
void preview_bypass(bool bypass);
void preview_select(int preset, std::string user_file);
void preview_end(int saved_preset);
std::vector<std::string> user_presets();  // presets/*.ini, sorted by file name
std::string user_selection();
std::string status();
// Render thread only. tick() takes finished preparations and retires old programs; status() is the launcher's line.
void tick();
// Grade `picture` at mip `level` in place. The menu overlay is recorded after this, so it is never graded.
// True when record() would grade `picture` now (also starts its preparation): the present path asks before copying.
bool ready(TexBackend *picture, bool native_hdr);
bool record(VkCommandBuffer cmd, TexBackend *picture, uint32_t level, bool native_hdr);

// The frame's camera depth view for a preset that samples DEPTH, supplied by the present path while depth_requested
// is set (Task 3 wires exec.c's camera depth here). Null: record() refuses to run a depth preset.
using DepthProvider = VkImageView (*)(uint32_t width, uint32_t height);
void set_depth_provider(DepthProvider provider);
// The game's depth direction: 1 reversed (near = 1), 0 standard, -1 not known yet (taken as standard). A change
// re-prepares the preset once, through the scene key.
void set_depth_orientation(int reversed);

}  // namespace rt::reshade
