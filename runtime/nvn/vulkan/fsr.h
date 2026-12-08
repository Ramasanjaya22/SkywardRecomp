#ifndef SKYWARD_FSR_H
#define SKYWARD_FSR_H

// Optional AMD FSR 3.1 / 4 engine on the shared temporal chain (SKY-26). The AMD DLLs are never bundled in the app:
// they are loaded from LARECOMP_VK_FSR_DIR or the exe's folder (Windows zip), and on Linux also from the data folder's
// fsr/, where the start screen installs the native library (runtime/ui/fsr_install.mm). Without them nothing here runs
// and the existing upscalers are untouched.
#include <vulkan/vulkan.h>

#include "../temporal_chain.h"
#include "fsr_why.h"

// What the Vulkan renderer supplies for the frame the engine dispatches. The engine keeps the pointers,
// so the caller must set them again before each chain frame (they change with the post images).
typedef struct FsrFrame {
    VkCommandBuffer cb;
    VkImage color, depth, motion, output;      // colour RGBA8, depth R32F/D32F, motion RG16F, output RGBA8
    VkFormat color_format, depth_format, motion_format, output_format;
    uint32_t color_w, color_h, depth_w, depth_h, motion_w, motion_h, output_w, output_h;
    bool depth_reversed;
    bool force_reset;                          // motion_run reset (first frame, viewport change, singular camera)
    bool has_jitter;                           // exact jitter applied to the scene camera this frame
    float jitter_x, jitter_y;
    float near_z, far_z, fov_y;                // derived from the scene's view-projection
} FsrFrame;

// With a live Vulkan device (called from vk_exec_init). Probing is lazy and happens once.
void fsr_init(VkDevice dev, VkPhysicalDevice phys);
void fsr_shutdown(void);

FsrWhy fsr_why(void);
bool fsr_available(void);
bool fsr_recheck(void);  // the library was installed while running: probe again (only while none is loaded)
const TemporalEngine *fsr_engine(void);
void fsr_set_frame(const FsrFrame *frame);

#endif
