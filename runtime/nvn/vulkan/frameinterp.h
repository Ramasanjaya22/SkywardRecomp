// AMD FidelityFX SDK v1.1.4 frame interpolation and optical flow (shaders MIT, Copyright (C) 2024 Advanced Micro
// Devices, Inc.; see frameinterp_shaders/PROVENANCE.md): the seventeen compute passes, their resource table, bindings
// and dispatch sizes. Ported from Longshot's gpu/vk/vk_fsr3fi.{h,cpp} (GPL-3.0) and used in SkywardRecomp under MIT by
// the copyright owner's permission. Longshot's FSR 3.1 frame interpolation.
//
// The renderer makes nothing here by itself: frameinterp_generate records AMD's passes into the caller's command buffer
// once per game frame, and the caller shows frameinterp_made_image(i) as a made frame. No FidelityFX runtime is linked
// and no AMD DLL is loaded. Where the device cannot run the passes, frameinterp_capable() says so once and the caller
// shows the real frame.
//
// SkywardRecomp's own host seam: a FrameInterpHost supplies the device, queue, allocator, the transient uniform memory
// and deferred destruction; FrameInterpInputs is the whole input contract, at the size the picture is presented (not
// the render size), with the previous present kept here, the scene's depth and motion, the camera, jitter, frame time,
// the motion scale, the caller's sequence number, and the HUD hook (alpha mask or a HUD-less colour plus the presented
// frame).
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// The most made frames between two of the game's: Frame generation's 8x.
#define FRAMEINTERP_MAX_MADE 7

/// The seventeen passes, in the order AMD's ffx_opticalflow.cpp and ffx_frameinterpolation.cpp record them.
typedef enum {
    FRAMEINTERP_PASS_OF_PREPARE_LUMA = 0,
    FRAMEINTERP_PASS_OF_LUMINANCE_PYRAMID,
    FRAMEINTERP_PASS_OF_SCD_HISTOGRAM,
    FRAMEINTERP_PASS_OF_SCD_DIVERGENCE,
    FRAMEINTERP_PASS_OF_SEARCH,
    FRAMEINTERP_PASS_OF_FILTER,
    FRAMEINTERP_PASS_OF_SCALE,
    FRAMEINTERP_PASS_FI_RECONSTRUCT_AND_DILATE,
    FRAMEINTERP_PASS_FI_SETUP,
    FRAMEINTERP_PASS_FI_RECONSTRUCT_PREVIOUS_DEPTH,
    FRAMEINTERP_PASS_FI_GAME_MOTION_VECTOR_FIELD,
    FRAMEINTERP_PASS_FI_GAME_VECTOR_FIELD_PYRAMID,
    FRAMEINTERP_PASS_FI_OPTICAL_FLOW_VECTOR_FIELD,
    FRAMEINTERP_PASS_FI_DISOCCLUSION_MASK,
    FRAMEINTERP_PASS_FI_INTERPOLATE,
    FRAMEINTERP_PASS_FI_INPAINTING_PYRAMID,
    FRAMEINTERP_PASS_FI_INPAINTING,
    FRAMEINTERP_PASS_COUNT
} FrameInterpPass;

/// Every dispatch the chain makes in one game frame: the pass, its pyramid level for the optical-flow passes that run
/// once a level (0 elsewhere), and the content-sized workgroup count. One entry per vkCmdDispatch, so the record is the
/// whole schedule and not a summary of it.
typedef struct {
    uint8_t pass;
    uint8_t level;
    uint32_t gx, gy, gz;
} FrameInterpDispatch;

/// The optical-flow chain at any size: prepare_luma, luminance_pyramid, scd_histogram and scd_divergence, then the
/// seven pyramid levels' search and filter, and the six scales between levels.
#define FRAMEINTERP_OF_DISPATCHES (4 + 7 * 2 + 6)
/// The whole chain at the 8x maximum: the optical flow, reconstruct-and-dilate once a game frame, and nine passes for
/// each of the seven made frames.
#define FRAMEINTERP_MAX_DISPATCHES (FRAMEINTERP_OF_DISPATCHES + 1 + 9 * FRAMEINTERP_MAX_MADE)

typedef struct {
    uint32_t display_width, display_height;
    uint32_t render_width, render_height;
    uint32_t made_count;
    /// A cut, a load or a resize: the history belongs to a scene that is gone and the chain records nothing this
    /// frame (frameinterp_generate still clears it and keeps this frame as the next one's previous source).
    bool reset;
} FrameInterpPlanIn;

/// Fills out with the dispatches of one game frame and returns how many were written (0 on reset, or when capacity is
/// too small to hold them all). The order is AMD's; every extent is computed from the content sizes, never fixed.
uint32_t frameinterp_plan(const FrameInterpPlanIn *in, FrameInterpDispatch *out, uint32_t capacity);

const char *frameinterp_pass_name(uint8_t pass);

/// The scene's camera, from its own projection: the four device-to-view-depth factors the disocclusion passes compare
/// depths with (the SDK's setupDeviceDepthToViewSpaceDepthParams), the horizontal half-FOV tangent frame interpolation
/// scales its disocclusion test by, and the planes. Plain functions, no Vulkan; tests/test_frameinterp.c checks them.
typedef struct {
    /// view distance = [1] / (device depth - [0]); view x = [2] * ndc x * distance, y = [3] * ndc y * distance.
    float device_to_view_depth[4];
    float tan_half_fov_x;
    float fov_y;               ///< radians
    float near_plane, far_plane;
    bool flip_depth;           ///< the game's depth runs 0 at the near plane; FSR's copy is 1 - it
} FrameInterpCamera;

/// Camera of a row-major perspective projection whose clip depth is NVN's -1 to 1 (the w row 0 0 -1 0). False for a
/// projection that is not one (no perspective, no depth range, a degenerate field of view).
bool frameinterp_camera_from_projection(const float p[16], FrameInterpCamera *c);

#ifndef FRAMEINTERP_SCHED_ONLY
#include <vulkan/vulkan.h>
#if __has_include(<vma/vk_mem_alloc.h>)
#include <vma/vk_mem_alloc.h>
#else
#include <vk_mem_alloc.h>  // (Debian / Ubuntu libvulkan-memory-allocator-dev)
#endif

/// Host-visible uniform memory that lives until the recording it belongs to has completed (vk_transient).
typedef struct {
    VkBuffer buffer;
    uint64_t offset;
    void *ptr;
} FrameInterpSpan;

/// What the renderer supplies once, before the first frame.
typedef struct {
    VkPhysicalDevice physical;
    VkDevice device;
    VkQueue queue;              ///< the queue the caller records for (the passes only use its command buffer)
    uint32_t queue_family;
    VmaAllocator allocator;
    VkPipelineCache pipeline_cache;   // VK_NULL_HANDLE is fine

    // The passes push every descriptor at the binding numbers AMD's GLSL fixes (vk_fsr3fi.cpp's layout). A host that
    // does not enable VK_KHR_push_descriptor cannot run them: frameinterp_capable() says so and logs once.
    bool push_descriptor;
    PFN_vkCmdPushDescriptorSetKHR cmd_push_descriptor_set;
    uint32_t max_push_descriptors;

    /// Host-visible storage for each recording's constant blocks; the renderer's transient ring is one.
    FrameInterpSpan (*transient)(uint64_t size, uint64_t alignment);
    /// Destruction once every submission that may use the object has completed (vk_defer_image / vk_defer_view).
    void (*defer_image)(VkImage image, VmaAllocation memory);
    void (*defer_view)(VkImageView view);
} FrameInterpHost;

/// One game frame's inputs. The colour is the frame the game has just finished, at the size it is presented; the frame
/// before it is kept here. The depth (reversed) and motion are the scene's at the render size, with motion_scale taking
/// a vector to render pixels (the SDK's LOW_RES_MOTION_VECTORS permutation).
typedef struct {
    VkImageView color;
    VkImage color_image;
    VkFormat color_format;      ///< the presented format; the made frame is written in it
    bool native_pq;             ///< the presented encoding, independent of its UNORM storage
    /// The colour's alpha marks the HUD (0 where the game drew it over its picture). False: the HUD is guessed as the
    /// pixels the same in both frames.
    bool hud_mask;
    /// The frame as presented, HUD on it, when color is the picture before the HUD (AMD's HUD-less mode). Null: color is
    /// the presented frame itself.
    VkImageView present;
    float max_luminance;        ///< nits for PQ; ignored for SDR
    uint32_t width, height;

    VkImageView depth;
    VkImageView motion;
    uint32_t render_width, render_height;
    float motion_scale[2];      ///< to render pixels (1 for vectors already in them)
    float jitter[2];

    FrameInterpCamera camera;
    float frame_time_ms;

    /// A cut, a load or a resize: every history the preparation passes read belongs to a scene that is gone. The frame
    /// records no dispatch (frameinterp_plan: zero on reset) and makes no frame; the caller shows the real one.
    bool reset;
    /// The caller's count of its frames (one a present). When the last frame given was not the one before this, the
    /// kept source is not this frame's predecessor and the call resets.
    uint64_t sequence;
} FrameInterpInputs;

/// Takes the host handles. Call once, after the device is made. False when the host lacks what the passes need.
bool frameinterp_init(const FrameInterpHost *host);

/// Whether this device and host can run the passes: storage formats, image features, subgroup operations and push
/// descriptors. Asked once; the one line saying why it cannot is logged once.
bool frameinterp_capable(void);

/// Makes the pipelines and the internal images for these sizes, and at least `made_frames` made-frame images (again when
/// the sizes or the presented format change, and more made frames when a set asks for more).
bool frameinterp_prepare(uint32_t width, uint32_t height, uint32_t render_width, uint32_t render_height,
                         VkFormat present_format, uint32_t made_frames);

/// Records `count` made frames between the frame before and this one, made frame i at times[i] (0: the frame before,
/// 1: this one; kept within 0.01 to 0.99) into made_image(i). Returns how many were made: 0 when it cannot (a reset
/// frame, the inputs not usable), which leaves the caller to show the real frame. Called once a game frame, with count
/// 0 too (Auto, a refresh that shows the game's own frame): the history the next set interpolates from is kept either
/// way.
uint32_t frameinterp_generate(VkCommandBuffer cmd, const FrameInterpInputs *in, const float *times, uint32_t count);

/// Made frame i of the last frameinterp_generate, or VK_NULL_HANDLE.
VkImage frameinterp_made_image(uint32_t i);

/// Forgets the sequence, so the next frame is a reset frame.
void frameinterp_reset(void);

/// Forgets every image and pipeline: frame generation off. The next prepare makes them again.
void frameinterp_release(void);
#endif
