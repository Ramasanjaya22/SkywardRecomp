// AMD FidelityFX SDK v1.1.4 frame interpolation's pipelines, internal images and dispatches; see frameinterp.h.
//
// The resource table, the per-pass binding lists, the pass order and the dispatch sizes are AMD's, not ours:
// ffx_opticalflow.cpp and ffx_frameinterpolation.cpp decide them, and each pass's GLSL numbers its own bindings (the
// FFX_OPTICALFLOW_BIND_* / FFX_FRAMEINTERPOLATION_BIND_* lines at the top of each file in the SDK). They are written out
// here in the SDK's order rather than derived, because getting one wrong is a validation error at best and a wrong
// picture at worst.
//
// Ported from Longshot's gpu/vk/vk_fsr3fi.cpp (GPL-3.0), used in SkywardRecomp under MIT by the copyright owner's
// permission; Longshot's FSR 3.1 frame interpolation. The shaders are AMD's MIT-licensed SPIR-V
// (frameinterp_shaders/PROVENANCE.md). SkywardRecomp supplies the host seam, not a FidelityFX runtime.
#include "frameinterp.h"

#include <float.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

#define COUNTOF(a) (sizeof(a) / sizeof((a)[0]))

// ---- the schedule and the camera: no Vulkan, so tools/test_frameinterp.c compiles them on their own ----

static const char *const PASS_NAMES[FRAMEINTERP_PASS_COUNT] = {
    "of prepare_luma",
    "of luminance_pyramid",
    "of scd_histogram",
    "of scd_divergence",
    "of search",
    "of filter",
    "of scale",
    "fi reconstruct_and_dilate",
    "fi setup",
    "fi reconstruct_previous_depth",
    "fi game_motion_vector_field",
    "fi game_vector_field_pyramid",
    "fi optical_flow_vector_field",
    "fi disocclusion_mask",
    "fi interpolate",
    "fi inpainting_pyramid",
    "fi inpainting",
};

const char *frameinterp_pass_name(uint8_t pass)
{
    return pass < FRAMEINTERP_PASS_COUNT ? PASS_NAMES[pass] : "unknown";
}

static uint32_t gcd_up(uint32_t n, uint32_t d)
{
    return ((n ? n : 1) + d - 1) / d;
}

uint32_t frameinterp_plan(const FrameInterpPlanIn *in, FrameInterpDispatch *out, uint32_t capacity)
{
    if (!in || !out || in->reset) return 0;
    if (!in->display_width || !in->display_height || !in->render_width || !in->render_height) return 0;

    const uint32_t uw = in->display_width, uh = in->display_height;
    const uint32_t rw = in->render_width, rh = in->render_height;
    uint32_t made = in->made_count > FRAMEINTERP_MAX_MADE ? FRAMEINTERP_MAX_MADE : in->made_count;
    uint32_t n = 0;

#define PUSH(p, lv, x, y, z)                                                        \
    do {                                                                            \
        if (n < capacity) {                                                         \
            out[n].pass = (uint8_t)(p);                                             \
            out[n].level = (uint8_t)(lv);                                           \
            out[n].gx = (x), out[n].gy = (y), out[n].gz = (z);                      \
        }                                                                           \
        n++;                                                                        \
    } while (0)

    uint32_t flow_w[7], flow_h[7];
    flow_w[0] = gcd_up(uw, 8), flow_h[0] = gcd_up(uh, 8);
    for (uint32_t l = 1; l < 7; l++) {
        flow_w[l] = (flow_w[l - 1] + 1) / 2;
        flow_h[l] = (flow_h[l - 1] + 1) / 2;
    }

    // ---- the optical flow, over this frame's luma and the frame before it ----
    // (two pixels across and two down a thread, which is where the double rounding comes from)
    PUSH(FRAMEINTERP_PASS_OF_PREPARE_LUMA, 0, gcd_up(gcd_up(uw, 2), 16), gcd_up(gcd_up(uh, 2), 16), 1);
    PUSH(FRAMEINTERP_PASS_OF_LUMINANCE_PYRAMID, 0, gcd_up(uw, 64), gcd_up(uh, 64), 1);
    // (a 3x3 grid of strata, each with its own 256-bin histogram)
    PUSH(FRAMEINTERP_PASS_OF_SCD_HISTOGRAM, 0, gcd_up(uw / 4 / 3, 32), 16, 3 * 3);
    PUSH(FRAMEINTERP_PASS_OF_SCD_DIVERGENCE, 0, 3 * 3, 3, 1);
    // (the search walks the pyramid from the coarsest level down; 64 threads a group, each covering four luma pixels
    //  across and sixteen rows down)
    for (int32_t l = 6; l >= 0; l--) {
        const uint32_t luma_w = uw >> l, luma_h = uh >> l;
        PUSH(FRAMEINTERP_PASS_OF_SEARCH, l, (gcd_up(luma_w, 4) * 16 + 63) / 64, gcd_up(luma_h, 16), 1);
        PUSH(FRAMEINTERP_PASS_OF_FILTER, l, gcd_up(flow_w[l], 16), gcd_up(flow_h[l], 4), 1);
        if (l > 0)
            PUSH(FRAMEINTERP_PASS_OF_SCALE, l, gcd_up(flow_w[l - 1], 4), gcd_up(flow_h[l - 1], 4), 1);
    }

    // ---- frame interpolation ----
    if (made) {
        const uint32_t render_x = gcd_up(rw, 8), render_y = gcd_up(rh, 8);
        const uint32_t display_x = gcd_up(uw, 8), display_y = gcd_up(uh, 8);
        // (the flow's own grid: eight blocks a group, the last partial block rounded up so the field covers the image)
        const uint32_t flow_x = gcd_up(flow_w[0], 8), flow_y = gcd_up(flow_h[0], 8);
        // (once a game frame: the SDK records it from its prepare entry point; here it opens the interpolation)
        PUSH(FRAMEINTERP_PASS_FI_RECONSTRUCT_AND_DILATE, 0, render_x, render_y, 1);
        for (uint32_t i = 0; i < made; i++) {
            PUSH(FRAMEINTERP_PASS_FI_SETUP, 0, render_x, render_y, 1);
            PUSH(FRAMEINTERP_PASS_FI_RECONSTRUCT_PREVIOUS_DEPTH, 0, render_x, render_y, 1);
            PUSH(FRAMEINTERP_PASS_FI_GAME_MOTION_VECTOR_FIELD, 0, render_x, render_y, 1);
            PUSH(FRAMEINTERP_PASS_FI_GAME_VECTOR_FIELD_PYRAMID, 0, gcd_up(rw, 64), gcd_up(rh, 64), 1);
            PUSH(FRAMEINTERP_PASS_FI_OPTICAL_FLOW_VECTOR_FIELD, 0, flow_x, flow_y, 1);
            PUSH(FRAMEINTERP_PASS_FI_DISOCCLUSION_MASK, 0, render_x, render_y, 1);
            PUSH(FRAMEINTERP_PASS_FI_INTERPOLATE, 0, display_x, display_y, 1);
            PUSH(FRAMEINTERP_PASS_FI_INPAINTING_PYRAMID, 0, gcd_up(uw, 64), gcd_up(uh, 64), 1);
            PUSH(FRAMEINTERP_PASS_FI_INPAINTING, 0, display_x, display_y, 1);
        }
    }
#undef PUSH
    return n < capacity ? n : capacity;
}

bool frameinterp_camera_from_projection(const float p[16], FrameInterpCamera *c)
{
    if (!p || !c) return false;
    *c = (FrameInterpCamera){0};
    if (p[12] != 0.0f || p[13] != 0.0f || p[14] != -1.0f || p[15] != 0.0f) return false;
    if (!(p[0] > 0.0f) || !(p[5] > 0.0f) || !isfinite(p[0]) || !isfinite(p[5])) return false;
    double a = (1.0 - (double)p[10]) * 0.5, b = (double)p[11] * 0.5;
    if (!isfinite(a) || !isfinite(b) || fabs(b) < 1e-12) return false;
    c->flip_depth = b < 0.0;
    if (c->flip_depth) a = 1.0 - a, b = -b;   // (FSR's copy: 1 - d = (1 - a) - b / v)
    // (an infinite projection has a = 0, which puts the far plane at device depth 0 exactly: the SDK's own factor
    //  there is -FLT_EPSILON, so distances stay finite and positive)
    if (a > -FLT_EPSILON) a = -FLT_EPSILON;
    c->device_to_view_depth[0] = (float)a;
    c->device_to_view_depth[1] = (float)b;
    c->device_to_view_depth[2] = 1.0f / p[0];   // (the SDK's 1 / (cot(fov / 2) / aspect))
    c->device_to_view_depth[3] = 1.0f / p[5];   // (1 / cot(fov / 2))
    c->tan_half_fov_x = 1.0f / p[0];
    c->fov_y = 2.0f * (float)atan(1.0 / (double)p[5]);
    c->near_plane = (float)(b / (1.0 - a));
    c->far_plane = a <= -1e-6 ? (float)(-b / a) : FLT_MAX;
    return c->near_plane > 0.0f && isfinite(c->near_plane);
}

// ---- the Vulkan side ----
#ifndef FRAMEINTERP_SCHED_ONLY

#include "../../rt.h"
#include "vk.h"

#include "frameinterp_shaders/fsr3_of_prepare_luma_comp_spv.h"
#include "frameinterp_shaders/fsr3_of_luminance_pyramid_comp_spv.h"
#include "frameinterp_shaders/fsr3_of_generate_scd_histogram_comp_spv.h"
#include "frameinterp_shaders/fsr3_of_compute_scd_divergence_comp_spv.h"
#include "frameinterp_shaders/fsr3_of_compute_optical_flow_v5_comp_spv.h"
#include "frameinterp_shaders/fsr3_of_filter_optical_flow_v5_comp_spv.h"
#include "frameinterp_shaders/fsr3_of_scale_optical_flow_v5_comp_spv.h"
#include "frameinterp_shaders/fsr3_fi_reconstruct_and_dilate_comp_spv.h"
#include "frameinterp_shaders/fsr3_fi_setup_comp_spv.h"
#include "frameinterp_shaders/fsr3_fi_reconstruct_previous_depth_comp_spv.h"
#include "frameinterp_shaders/fsr3_fi_game_motion_vector_field_comp_spv.h"
#include "frameinterp_shaders/fsr3_fi_game_vector_field_inpainting_pyramid_comp_spv.h"
#include "frameinterp_shaders/fsr3_fi_optical_flow_vector_field_comp_spv.h"
#include "frameinterp_shaders/fsr3_fi_disocclusion_mask_comp_spv.h"
#include "frameinterp_shaders/fsr3_fi_interpolate_comp_spv.h"
#include "frameinterp_shaders/fsr3_fi_inpainting_pyramid_comp_spv.h"
#include "frameinterp_shaders/fsr3_fi_inpainting_comp_spv.h"

// ---- the passes and what each one binds ----

enum { T_TEXTURE, T_IMAGE, T_UNIFORM, T_STORAGE };   // sampled texture, storage image, uniform buffer, storage buffer

/// One descriptor, at the binding number its pass's GLSL fixes it to. The numbers are not an index into the list: three
/// of the seventeen passes leave gaps where the SDK's HLSL root signature needed a slot the GLSL does not declare.
typedef struct {
    uint16_t binding;
    uint8_t kind;
} FiBind;

typedef struct {
    const char *name;
    const uint32_t *spv;
    size_t spv_bytes;
    const FiBind *binds;
    size_t bind_count;
    bool sampler;   ///< declares the linear clamp sampler at binding 1000
} FiPassDesc;

// Optical flow. Seven passes, no samplers.
static const FiBind OF_PREPARE_LUMA[] = {{0, T_TEXTURE}, {1, T_IMAGE}, {2, T_UNIFORM}};
static const FiBind OF_LUMINANCE_PYRAMID[] = {{0, T_IMAGE}, {1, T_IMAGE}, {2, T_IMAGE}, {3, T_IMAGE},
                                              {4, T_IMAGE}, {5, T_IMAGE}, {6, T_IMAGE}, {7, T_UNIFORM},
                                              {8, T_UNIFORM}};
static const FiBind OF_SCD_HISTOGRAM[] = {{0, T_TEXTURE}, {1, T_IMAGE}, {2, T_UNIFORM}};
static const FiBind OF_SCD_DIVERGENCE[] = {{0, T_IMAGE}, {1, T_IMAGE}, {2, T_IMAGE}, {3, T_IMAGE}, {4, T_UNIFORM}};
static const FiBind OF_SEARCH[] = {{0, T_TEXTURE}, {1, T_TEXTURE}, {2, T_IMAGE}, {3, T_IMAGE}, {4, T_UNIFORM}};
static const FiBind OF_FILTER[] = {{0, T_TEXTURE}, {1, T_IMAGE}, {2, T_UNIFORM}};
static const FiBind OF_SCALE[] = {{0, T_TEXTURE}, {1, T_TEXTURE}, {2, T_TEXTURE}, {3, T_IMAGE}, {4, T_IMAGE},
                                  {5, T_UNIFORM}};

// Frame interpolation. Ten passes, each with the linear clamp sampler.
static const FiBind FI_RECONSTRUCT_AND_DILATE[] = {{0, T_TEXTURE}, {1, T_TEXTURE}, {2, T_IMAGE}, {3, T_IMAGE},
                                                   {4, T_IMAGE}, {5, T_UNIFORM}};
static const FiBind FI_SETUP[] = {{0, T_TEXTURE}, {1, T_IMAGE}, {2, T_IMAGE}, {3, T_IMAGE}, {4, T_IMAGE},
                                  {5, T_IMAGE}, {6, T_STORAGE}, {7, T_UNIFORM}};
static const FiBind FI_RECONSTRUCT_PREVIOUS_DEPTH[] = {{0, T_TEXTURE}, {1, T_TEXTURE}, {2, T_TEXTURE},
                                                       {3, T_TEXTURE}, {4, T_IMAGE}, {5, T_UNIFORM}};
static const FiBind FI_GAME_MOTION_VECTOR_FIELD[] = {{0, T_TEXTURE}, {1, T_TEXTURE}, {2, T_TEXTURE},
                                                     {3, T_TEXTURE}, {4, T_TEXTURE}, {5, T_IMAGE},
                                                     {6, T_IMAGE}, {7, T_UNIFORM}};
/// The game vector field's inpainting pyramid: two textures, the counter buffer, thirteen mip levels, then both
/// constant blocks. Binding 5 is not declared by the optical-flow vector field pass (its HLSL debug view is absent
/// from the GLSL), so that list jumps from 4 to 6.
static const FiBind FI_GAME_VECTOR_FIELD_PYRAMID[] = {
    {0, T_TEXTURE}, {1, T_TEXTURE}, {2, T_STORAGE}, {3, T_IMAGE}, {4, T_IMAGE},  {5, T_IMAGE},
    {6, T_IMAGE},   {7, T_IMAGE},   {8, T_IMAGE},   {9, T_IMAGE}, {10, T_IMAGE}, {11, T_IMAGE},
    {12, T_IMAGE},  {13, T_IMAGE},  {14, T_IMAGE},  {15, T_IMAGE}, {16, T_UNIFORM}, {17, T_UNIFORM}};
static const FiBind FI_OPTICAL_FLOW_VECTOR_FIELD[] = {{0, T_TEXTURE}, {1, T_TEXTURE}, {2, T_TEXTURE},
                                                      {3, T_TEXTURE}, {4, T_TEXTURE}, {6, T_IMAGE},
                                                      {7, T_IMAGE}, {8, T_UNIFORM}};
static const FiBind FI_DISOCCLUSION_MASK[] = {{0, T_TEXTURE}, {1, T_TEXTURE}, {2, T_TEXTURE}, {3, T_TEXTURE},
                                              {4, T_TEXTURE}, {5, T_TEXTURE}, {6, T_TEXTURE}, {7, T_IMAGE},
                                              {8, T_UNIFORM}};
static const FiBind FI_INTERPOLATE[] = {{0, T_TEXTURE}, {1, T_TEXTURE}, {2, T_TEXTURE}, {3, T_TEXTURE},
                                        {4, T_TEXTURE}, {5, T_TEXTURE}, {6, T_TEXTURE}, {7, T_TEXTURE},
                                        {8, T_STORAGE}, {9, T_IMAGE}, {10, T_UNIFORM}};
static const FiBind FI_INPAINTING_PYRAMID[] = {
    {0, T_TEXTURE}, {1, T_STORAGE}, {2, T_IMAGE},  {3, T_IMAGE},  {4, T_IMAGE},  {5, T_IMAGE},
    {6, T_IMAGE},   {7, T_IMAGE},   {8, T_IMAGE},  {9, T_IMAGE},  {10, T_IMAGE}, {11, T_IMAGE},
    {12, T_IMAGE},  {13, T_IMAGE},  {14, T_IMAGE}, {15, T_UNIFORM}, {16, T_UNIFORM}};
/// Bindings 4 to 6 are the HUD-less and UI inputs this game does not have, which the GLSL does not declare, so the
/// output jumps to 7.
static const FiBind FI_INPAINTING[] = {{0, T_TEXTURE}, {1, T_TEXTURE}, {2, T_TEXTURE},
                                       {3, T_TEXTURE}, {7, T_IMAGE}, {8, T_UNIFORM}};

#define FI_PASS(n, spv, b, s) {n, spv, sizeof spv, b, COUNTOF(b), s}

/// The passes, in the order FrameInterpPass numbers them.
static const FiPassDesc PASSES[FRAMEINTERP_PASS_COUNT] = {
    FI_PASS("of prepare_luma", FSR3_OF_PREPARE_LUMA_COMP_SPV, OF_PREPARE_LUMA, false),
    FI_PASS("of luminance_pyramid", FSR3_OF_LUMINANCE_PYRAMID_COMP_SPV, OF_LUMINANCE_PYRAMID, false),
    FI_PASS("of scd_histogram", FSR3_OF_GENERATE_SCD_HISTOGRAM_COMP_SPV, OF_SCD_HISTOGRAM, false),
    FI_PASS("of scd_divergence", FSR3_OF_COMPUTE_SCD_DIVERGENCE_COMP_SPV, OF_SCD_DIVERGENCE, false),
    FI_PASS("of search", FSR3_OF_COMPUTE_OPTICAL_FLOW_V5_COMP_SPV, OF_SEARCH, false),
    FI_PASS("of filter", FSR3_OF_FILTER_OPTICAL_FLOW_V5_COMP_SPV, OF_FILTER, false),
    FI_PASS("of scale", FSR3_OF_SCALE_OPTICAL_FLOW_V5_COMP_SPV, OF_SCALE, false),
    FI_PASS("fi reconstruct_and_dilate", FSR3_FI_RECONSTRUCT_AND_DILATE_COMP_SPV, FI_RECONSTRUCT_AND_DILATE, true),
    FI_PASS("fi setup", FSR3_FI_SETUP_COMP_SPV, FI_SETUP, true),
    FI_PASS("fi reconstruct_previous_depth", FSR3_FI_RECONSTRUCT_PREVIOUS_DEPTH_COMP_SPV,
            FI_RECONSTRUCT_PREVIOUS_DEPTH, true),
    FI_PASS("fi game_motion_vector_field", FSR3_FI_GAME_MOTION_VECTOR_FIELD_COMP_SPV,
            FI_GAME_MOTION_VECTOR_FIELD, true),
    FI_PASS("fi game_vector_field_pyramid", FSR3_FI_GAME_VECTOR_FIELD_INPAINTING_PYRAMID_COMP_SPV,
            FI_GAME_VECTOR_FIELD_PYRAMID, true),
    FI_PASS("fi optical_flow_vector_field", FSR3_FI_OPTICAL_FLOW_VECTOR_FIELD_COMP_SPV,
            FI_OPTICAL_FLOW_VECTOR_FIELD, true),
    FI_PASS("fi disocclusion_mask", FSR3_FI_DISOCCLUSION_MASK_COMP_SPV, FI_DISOCCLUSION_MASK, true),
    FI_PASS("fi interpolate", FSR3_FI_INTERPOLATE_COMP_SPV, FI_INTERPOLATE, true),
    FI_PASS("fi inpainting_pyramid", FSR3_FI_INPAINTING_PYRAMID_COMP_SPV, FI_INPAINTING_PYRAMID, true),
    FI_PASS("fi inpainting", FSR3_FI_INPAINTING_COMP_SPV, FI_INPAINTING, true),
};
#undef FI_PASS

// ---- the constant blocks ----

/// cbFI, exactly as ffx_frameinterpolation_private.h lays out FrameInterpolationConstants and as the std140 block in
/// ffx_frameinterpolation_callbacks_glsl.h reads it. Every pass reads it by offset, so a field out of place is a wrong
/// picture and not a compile error; the size is asserted because that is the one part of the layout a compiler can
/// check for us.
typedef struct {
    int32_t render_size[2];
    int32_t display_size[2];
    float display_size_rcp[2];
    float camera_near;
    float camera_far;
    int32_t upscaler_target_size[2];
    int32_t mode;
    int32_t reset;
    float device_to_view_depth[4];
    float delta_time;
    int32_t hudless_attached_factor;
    int32_t distortion_field_size[2];
    float optical_flow_scale[2];
    int32_t optical_flow_block_size;
    uint32_t dispatch_flags;
    int32_t max_render_size[2];
    int32_t optical_flow_half_res_mode;
    int32_t num_instances;
    int32_t interpolation_rect_base[2];
    int32_t interpolation_rect_size[2];
    float debug_bar_color[3];
    uint32_t back_buffer_transfer_function;
    float min_max_luminance[2];
    float tan_half_fov;
    /// AMD's _pad1: the made frame's place between the frame before (0) and this one (1), which the patched passes read
    /// (frameinterp_shaders/PROVENANCE.md; AMD's own fix it at 0.5).
    float interpolation_t;
    float jitter[2];
    float motion_vector_scale[2];
} FiConstants;
_Static_assert(sizeof(FiConstants) == 176, "cbFI must match the SDK's layout");

/// cbInpaintingPyramid: the single-pass downsampler's setup, staged twice a frame because the two pyramid passes
/// downsample rectangles of different sizes.
typedef struct {
    uint32_t mips;
    uint32_t num_work_groups;
    uint32_t work_group_offset[2];
} FiPyramidConstants;
_Static_assert(sizeof(FiPyramidConstants) == 16, "cbInpaintingPyramid must match the SDK's layout");

/// cbOF, as ffx_opticalflow_private.h lays out OpticalflowConstants. The pyramid level in it changes between
/// dispatches, which is why there is a slot per level below rather than one block a frame.
typedef struct {
    int32_t input_luma_resolution[2];
    uint32_t pyramid_level;
    uint32_t pyramid_level_count;
    int32_t frame_index;
    uint32_t back_buffer_transfer_function;
    float min_max_luminance[2];
} FiOfConstants;
_Static_assert(sizeof(FiOfConstants) == 32, "cbOF must match the SDK's layout");

/// cbOF_SPD: only numWorkGroupOpticalFlowInputPyramid is read by the luma pyramid (its mip count is fixed at six in the
/// shader itself), but the whole block is written because the GLSL declares it.
typedef struct {
    uint32_t mips;
    uint32_t num_work_groups;
    uint32_t work_group_offset[2];
    uint32_t num_work_groups_pyramid;
    uint32_t pad0, pad1, pad2;
} FiOfSpdConstants;
_Static_assert(sizeof(FiOfSpdConstants) == 32, "cbOF_SPD must match the SDK's layout");

// ---- state ----

/// cbFI's dispatchFlags bits the patched interpolation reads: the HUD kept where it is, and the colour's alpha marking
/// it (AMD's own bits 0 to 2 are debug views, which this backend never sets).
enum { FI_KEEP_STATIC = 1u << 16, FI_HUD_MASK = 1u << 17 };
enum { FI_OF_LEVELS = 7, FI_OF_BLOCK_SIZE = 8, FI_PYRAMID_MIPS = 13 };
enum { FI_SCD_HISTOGRAM_WIDTH = 256 * (3 * 3), FI_COUNTERS_BYTES = 16 };

typedef struct {
    VkImage image;
    VmaAllocation memory;
    VkImageView view;                    ///< every level
    VkImageView levels[FI_PYRAMID_MIPS]; ///< one per level, for the mipped ones
    uint32_t width, height, level_count;
    VkFormat format;
} FiImage;

/// One descriptor of a dispatch: an image view, or a range of a buffer.
typedef struct {
    VkImageView view;
    VkBuffer buffer;
    VkDeviceSize offset;
    VkDeviceSize size;
} FiResource;

typedef struct {
    const FrameInterpHost *host;
    bool tried, ok, failed;
    VkPipeline pipelines[FRAMEINTERP_PASS_COUNT];
    VkDescriptorSetLayout set_layouts[FRAMEINTERP_PASS_COUNT];
    VkPipelineLayout layouts[FRAMEINTERP_PASS_COUNT];
    VkSampler linear;

    // Optical flow's internal images. The luma pyramids ping-pong on frame parity: one holds this frame's luma and the
    // other the frame before it, which is the pair the search works on.
    FiImage of_luma[2];
    FiImage of_flow[2][FI_OF_LEVELS];
    FiImage of_vector;
    FiImage of_confidence;
    FiImage of_scd_histogram, of_scd_previous_histogram, of_scd_temp, of_scd_output;

    // Frame interpolation's internal images. The first three are the SDK's "shared" resources, which its own FSR3
    // pairing fills from the upscaler; here the reconstruct-and-dilate pass fills them.
    FiImage fi_dilated_depth, fi_dilated_motion_vectors, fi_reconstructed_depth_previous;
    FiImage fi_reconstructed_depth_interpolated;
    FiImage fi_game_mv_x, fi_game_mv_y, fi_of_mv_x, fi_of_mv_y;
    FiImage fi_disocclusion_mask, fi_inpainting_pyramid, fi_previous_source, fi_distortion_field;
    FiImage made[FRAMEINTERP_MAX_MADE];

    VkBuffer counters;
    VmaAllocation counters_memory;

    uint32_t width, height, render_width, render_height;
    VkFormat present_format;
    bool sized;
    uint32_t ready;    ///< how many of `made` exist
    uint32_t general;  ///< made[0..general) are in GENERAL
    uint32_t flow_width[FI_OF_LEVELS], flow_height[FI_OF_LEVELS];

    VkDeviceSize slot_fi, slot_pyramid, slot_of, slot_of_spd, frame_stride;
    uint32_t parity;
    int32_t of_frame_index;
    bool first_frame;
    uint64_t sequence;
    bool native_pq, hudless;
    float max_luminance;
    bool in_general;
    int cap;   ///< -1 not asked, 0 no, 1 yes
} FiState;

static FiState g;
static const VkImageSubresourceRange ALL_LEVELS = {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 1};

static void fi_memory_barrier(VkCommandBuffer cmd, VkPipelineStageFlags2 src_stage, VkAccessFlags2 src,
                              VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst)
{
    VkMemoryBarrier2 b = {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = src_stage, b.srcAccessMask = src;
    b.dstStageMask = dst_stage, b.dstAccessMask = dst;
    VkDependencyInfo di = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1, di.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd, &di);
}

static void fi_destroy_image(FiImage *t)
{
    for (uint32_t i = 0; i < t->level_count; i++)
        if (t->levels[i]) vkDestroyImageView(g.host->device, t->levels[i], NULL);
    if (t->view) vkDestroyImageView(g.host->device, t->view, NULL);
    if (t->image) vmaDestroyImage(g.host->allocator, t->image, t->memory);
    memset(t, 0, sizeof *t);
}

/// Retain every view and its image until a later submission covers the old recordings: the host's defer callbacks
/// know how (vk_defer_image / vk_defer_view); a host without them says immediate destruction is safe.
static void fi_drop_image(FiImage *t)
{
    if (!t->image) {
        memset(t, 0, sizeof *t);
        return;
    }
    if (g.host->defer_image) {
        for (uint32_t i = 0; i < t->level_count; i++)
            if (t->levels[i]) g.host->defer_view(t->levels[i]);
        if (t->view) g.host->defer_view(t->view);
        g.host->defer_image(t->image, t->memory);
    } else {
        fi_destroy_image(t);
    }
    memset(t, 0, sizeof *t);
}

static uint32_t fi_all_images(FiImage **all)
{
    uint32_t n = 0;
    all[n++] = &g.of_luma[0];
    all[n++] = &g.of_luma[1];
    for (uint32_t i = 0; i < 2; i++)
        for (uint32_t l = 0; l < FI_OF_LEVELS; l++) all[n++] = &g.of_flow[i][l];
    all[n++] = &g.of_vector;
    all[n++] = &g.of_confidence;
    all[n++] = &g.of_scd_histogram;
    all[n++] = &g.of_scd_previous_histogram;
    all[n++] = &g.of_scd_temp;
    all[n++] = &g.of_scd_output;
    all[n++] = &g.fi_dilated_depth;
    all[n++] = &g.fi_dilated_motion_vectors;
    all[n++] = &g.fi_reconstructed_depth_previous;
    all[n++] = &g.fi_reconstructed_depth_interpolated;
    all[n++] = &g.fi_game_mv_x;
    all[n++] = &g.fi_game_mv_y;
    all[n++] = &g.fi_of_mv_x;
    all[n++] = &g.fi_of_mv_y;
    all[n++] = &g.fi_disocclusion_mask;
    all[n++] = &g.fi_inpainting_pyramid;
    all[n++] = &g.fi_previous_source;
    all[n++] = &g.fi_distortion_field;
    for (uint32_t i = 0; i < FRAMEINTERP_MAX_MADE; i++)
        if (g.made[i].image) all[n++] = &g.made[i];
    return n;
}

/// One of the SDK's internal images: storage and sampled, GENERAL throughout, with a view per level when it has more
/// than one (both pyramids bind their levels separately while the passes that read a pyramid read it as one mipped
/// texture).
static bool fi_make_image(FiImage *t, VkFormat format, uint32_t width, uint32_t height, uint32_t levels)
{
    fi_drop_image(t);
    t->format = format;
    t->width = width ? width : 1;
    t->height = height ? height : 1;
    t->level_count = levels ? (levels > FI_PYRAMID_MIPS ? FI_PYRAMID_MIPS : levels) : 1;

    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = format;
    ci.extent.width = t->width, ci.extent.height = t->height, ci.extent.depth = 1;
    ci.mipLevels = t->level_count;
    ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    // (TRANSFER_SRC as well as DST: the made frames are blitted out of by the present path)
    ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
               VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo ai = {0};
    ai.usage = VMA_MEMORY_USAGE_AUTO;
    if (vmaCreateImage(g.host->allocator, &ci, &ai, &t->image, &t->memory, NULL) != VK_SUCCESS) {
        LOG("[frameinterp] a %ux%u image (format %d) was not made\n", t->width, t->height, (int)format);
        memset(t, 0, sizeof *t);
        return false;
    }
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = t->image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = format;
    vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    vi.subresourceRange.baseMipLevel = 0;
    vi.subresourceRange.levelCount = t->level_count;
    vi.subresourceRange.layerCount = 1;
    if (vkCreateImageView(g.host->device, &vi, NULL, &t->view) != VK_SUCCESS) return false;
    if (t->level_count > 1) {
        for (uint32_t level = 0; level < t->level_count; level++) {
            vi.subresourceRange.baseMipLevel = level;
            vi.subresourceRange.levelCount = 1;
            if (vkCreateImageView(g.host->device, &vi, NULL, &t->levels[level]) != VK_SUCCESS) return false;
        }
    }
    return true;
}

static bool fi_make_pipeline(uint32_t pass)
{
    const FiPassDesc *info = &PASSES[pass];
    VkDescriptorSetLayoutBinding bindings[19];
    uint32_t n = 0;
    for (size_t i = 0; i < info->bind_count; i++) {
        VkDescriptorType type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        switch (info->binds[i].kind) {
        case T_TEXTURE: type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; break;
        case T_IMAGE: type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE; break;
        case T_UNIFORM: type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; break;
        case T_STORAGE: type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER; break;
        }
        bindings[n].binding = info->binds[i].binding;
        bindings[n].descriptorType = type;
        bindings[n].descriptorCount = 1;
        bindings[n].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        bindings[n].pImmutableSamplers = NULL;
        n++;
    }
    if (info->sampler) {
        bindings[n].binding = 1000;
        bindings[n].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        bindings[n].descriptorCount = 1;
        bindings[n].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        bindings[n].pImmutableSamplers = NULL;
        n++;
    }
    VkDescriptorSetLayoutCreateInfo li = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
    li.bindingCount = n;
    li.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(g.host->device, &li, NULL, &g.set_layouts[pass]) != VK_SUCCESS) return false;
    VkPipelineLayoutCreateInfo pi = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pi.setLayoutCount = 1;
    pi.pSetLayouts = &g.set_layouts[pass];
    if (vkCreatePipelineLayout(g.host->device, &pi, NULL, &g.layouts[pass]) != VK_SUCCESS) return false;
    VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = info->spv_bytes;
    mi.pCode = info->spv;
    VkShaderModule m = VK_NULL_HANDLE;
    if (vkCreateShaderModule(g.host->device, &mi, NULL, &m) != VK_SUCCESS) return false;
    VkComputePipelineCreateInfo ci = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.stage.module = m;
    ci.stage.pName = "main";
    ci.layout = g.layouts[pass];
    VkResult made = vkCreateComputePipelines(g.host->device, g.host->pipeline_cache, 1, &ci, NULL,
                                             &g.pipelines[pass]);
    vkDestroyShaderModule(g.host->device, m, NULL);
    if (made != VK_SUCCESS) {
        LOG("[frameinterp] the %s pipeline was not made (%d)\n", info->name, (int)made);
        g.pipelines[pass] = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

/// The one sampler the interpolation passes declare: linear, clamped to the edge. It is the only filtered read in the
/// whole chain (the colour sources and the disocclusion mask are sampled in UV space); every other load is a texelFetch.
static bool fi_make_sampler(void)
{
    VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.minLod = 0.0f, si.maxLod = VK_LOD_CLAMP_NONE;
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    return vkCreateSampler(g.host->device, &si, NULL, &g.linear) == VK_SUCCESS;
}

/// Every storage format the internal images need. A device missing one cannot run the passes, and finding that out here
/// is better than a failed image allocation in the middle of a frame.
static bool fi_formats_supported(void)
{
    static const VkFormat needed[] = {
        VK_FORMAT_R8_UINT,      VK_FORMAT_R8G8_UNORM, VK_FORMAT_R16G16_SINT, VK_FORMAT_R16G16_SFLOAT,
        VK_FORMAT_R32_UINT,     VK_FORMAT_R32_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT,
    };
    for (size_t i = 0; i < COUNTOF(needed); i++) {
        VkFormatProperties props;
        vkGetPhysicalDeviceFormatProperties(g.host->physical, needed[i], &props);
        if (!(props.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) ||
            !(props.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) {
            LOG("[frameinterp] format %d cannot be a storage and sampled image here\n", (int)needed[i]);
            return false;
        }
    }
    return true;
}

/// The device features the compiled passes ask for by capability, which is why they are checked here rather than
/// assumed: the interpolation and inpainting passes write (and inpainting reads) the output through an image declared
/// with no format qualifier (StorageImageRead/WriteWithoutFormat), most internal images are outside Vulkan's mandatory
/// storage set (StorageImageExtendedFormats), and both single-pass downsamplers and the flow search use subgroup
/// arithmetic and quad operations.
static bool fi_features_supported(void)
{
    VkPhysicalDeviceSubgroupProperties sg = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
    VkPhysicalDeviceFeatures2 f2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    VkPhysicalDeviceProperties2 p2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    f2.pNext = &sg;
    p2.pNext = &sg;
    vkGetPhysicalDeviceFeatures2(g.host->physical, &f2);
    vkGetPhysicalDeviceProperties2(g.host->physical, &p2);
    if (!f2.features.shaderStorageImageWriteWithoutFormat || !f2.features.shaderStorageImageReadWithoutFormat) {
        LOG("[frameinterp] this GPU cannot read or write a storage image without a format, which the interpolation "
            "and inpainting passes need for the frame they write\n");
        return false;
    }
    if (!f2.features.shaderStorageImageExtendedFormats) {
        LOG("[frameinterp] this GPU has no extended storage image formats\n");
        return false;
    }
    const VkSubgroupFeatureFlags want =
        VK_SUBGROUP_FEATURE_BASIC_BIT | VK_SUBGROUP_FEATURE_ARITHMETIC_BIT | VK_SUBGROUP_FEATURE_QUAD_BIT;
    if ((sg.supportedOperations & want) != want || !(sg.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT)) {
        LOG("[frameinterp] this GPU's compute stage lacks the subgroup arithmetic or quad operations the pyramid and "
            "flow search passes were compiled with (%#x)\n", (unsigned)sg.supportedOperations);
        return false;
    }
    uint32_t widest = 0;
    for (uint32_t p = 0; p < FRAMEINTERP_PASS_COUNT; p++) {
        uint32_t n = (uint32_t)PASSES[p].bind_count + (PASSES[p].sampler ? 1u : 0u);
        if (n > widest) widest = n;
    }
    if (g.host->max_push_descriptors < widest) {
        LOG("[frameinterp] this GPU takes %u push descriptors and a pass needs %u\n",
            g.host->max_push_descriptors, widest);
        return false;
    }
    return true;
}

/// Aligned constant block offsets; the recording supplies storage for each evaluation. Optical flow keeps a distinct
/// block per pyramid level, plus the block for passes before the pyramid.
static void fi_make_uniform_layout(void)
{
    VkDeviceSize align = 16;
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(g.host->physical, &props);
    if (props.limits.minUniformBufferOffsetAlignment > align) align = props.limits.minUniformBufferOffsetAlignment;
    // (round_up by a power-of-two alignment, as the SDK's own allocation does)
#define ROUND_UP(n) (((n) + align - 1) / align * align)
    g.slot_fi = ROUND_UP(sizeof(FiConstants));
    g.slot_pyramid = ROUND_UP(sizeof(FiPyramidConstants));
    g.slot_of = ROUND_UP(sizeof(FiOfConstants));
    g.slot_of_spd = ROUND_UP(sizeof(FiOfSpdConstants));
    g.frame_stride = FRAMEINTERP_MAX_MADE * g.slot_fi + 2 * g.slot_pyramid + (FI_OF_LEVELS + 1) * g.slot_of +
                     g.slot_of_spd;
#undef ROUND_UP
}

/// Records one pass: its descriptors pushed at the binding numbers its GLSL fixes them to, then the sampler it declares
/// (when it declares one), then the dispatch.
static void fi_record_pass(VkCommandBuffer cmd, uint32_t pass, const FiResource *res, uint32_t count, uint32_t gx,
                           uint32_t gy, uint32_t gz)
{
    const FiPassDesc *info = &PASSES[pass];
    VkDescriptorImageInfo images[18];
    VkDescriptorBufferInfo buffers[18];
    VkWriteDescriptorSet writes[19];
    uint32_t n = 0;
    for (uint32_t i = 0; i < count; i++) {
        VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstBinding = info->binds[i].binding;
        w.descriptorCount = 1;
        if (info->binds[i].kind == T_UNIFORM || info->binds[i].kind == T_STORAGE) {
            buffers[i].buffer = res[i].buffer;
            buffers[i].offset = res[i].offset;
            buffers[i].range = res[i].size;
            w.descriptorType =
                info->binds[i].kind == T_UNIFORM ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            w.pBufferInfo = &buffers[i];
        } else {
            images[i].sampler = VK_NULL_HANDLE;
            images[i].imageView = res[i].view;
            images[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
            w.descriptorType =
                info->binds[i].kind == T_TEXTURE ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
            w.pImageInfo = &images[i];
        }
        writes[n++] = w;
    }
    VkDescriptorImageInfo linear = {g.linear, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
    if (info->sampler) {
        VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstBinding = 1000;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        w.pImageInfo = &linear;
        writes[n++] = w;
    }
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g.pipelines[pass]);
    g.host->cmd_push_descriptor_set(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g.layouts[pass], 0, n, writes);
    vkCmdDispatch(cmd, gx ? gx : 1, gy ? gy : 1, gz ? gz : 1);
    // (every pass reads what the one before it wrote, and the two pyramids read back their own levels across workgroups)
    fi_memory_barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                      VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                      VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
}

/// ffxSpdSetup from ffx_spd.h: the thread group count over a rectangle in 64x64 tiles, the offset of the first tile,
/// and how many mips the downsampler is to write. fixed_mips below zero asks for the count the rectangle's size
/// implies, which is what both inpainting pyramids pass.
static void fi_spd_setup(uint32_t width, uint32_t height, uint32_t groups[2], uint32_t offset[2], uint32_t *mips,
                         int fixed_mips)
{
    offset[0] = offset[1] = 0;
    groups[0] = gcd_up(width, 64);
    groups[1] = gcd_up(height, 64);
    if (fixed_mips >= 0) {
        *mips = (uint32_t)fixed_mips;
        return;
    }
    const float resolution = (float)(width > height ? (width ? width : 1) : (height ? height : 1));
    *mips = (uint32_t)fmin(floor(log2((double)resolution)), 12.0);
}

static void fi_clear_images(VkCommandBuffer cmd, FiImage **imgs, uint32_t n)
{
    const VkClearColorValue zero = {0};
    for (uint32_t i = 0; i < n; i++)
        if (imgs[i]->image) vkCmdClearColorImage(cmd, imgs[i]->image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &ALL_LEVELS);
}

static FiResource fi_tex(VkImageView view)
{
    return (FiResource){view, VK_NULL_HANDLE, 0, 0};
}

static FiResource fi_ubuf(VkBuffer buffer, VkDeviceSize offset, VkDeviceSize size)
{
    return (FiResource){VK_NULL_HANDLE, buffer, offset, size};
}

static FiResource fi_level(const FiImage *t, uint32_t level)
{
    if (t->level_count > 1)
        return fi_tex(t->levels[level < t->level_count ? level : t->level_count - 1]);
    return fi_tex(t->view);
}

// ---- the public API ----

bool frameinterp_init(const FrameInterpHost *host)
{
    if (!host || !host->device || !host->physical || !host->allocator) return false;
    if (g.host) frameinterp_release();
    memset(&g, 0, sizeof g);
    g.host = host;
    g.cap = -1;
    g.first_frame = true;
    return true;
}

bool frameinterp_capable(void)
{
    if (!g.host || !g.host->device) return false;   // (asked before the device is made)
    if (g.cap >= 0) return g.cap != 0;
    g.cap = 0;
    if (!g.host->push_descriptor || !g.host->cmd_push_descriptor_set) {
        LOG("[frameinterp] the host does not enable VK_KHR_push_descriptor, which the passes push every descriptor "
            "through\n");
        return false;
    }
    if (!fi_formats_supported() || !fi_features_supported()) return false;
    g.cap = 1;
    LOG("[frameinterp] AMD FSR 3.1 frame interpolation can run on this GPU\n");
    return true;
}

/// The made frames' images, made[0..n): those not there yet are made and left for generate to take to GENERAL. Only as
/// many as a set has asked for: at 2x one, at 8x seven, each a frame at the display's size.
static bool fi_ensure_made(uint32_t n)
{
    if (n > FRAMEINTERP_MAX_MADE) n = FRAMEINTERP_MAX_MADE;
    if (n <= g.ready) return true;
    for (uint32_t i = g.ready; i < n; i++) {
        if (!fi_make_image(&g.made[i], g.present_format, g.width, g.height, 1)) {
            // (not the end of it: the frames there are kept, and the set asks for as many as there are)
            LOG("[frameinterp] made frame %u of %u could not be made: %u made a frame\n", i + 1, n, i);
            g.ready = i;
            return i > 0;
        }
        g.ready = i + 1;
    }
    LOG("[frameinterp] %u made frame(s) at %ux%u\n", g.ready, g.width, g.height);
    return true;
}

bool frameinterp_prepare(uint32_t width, uint32_t height, uint32_t render_width, uint32_t render_height,
                         VkFormat present_format, uint32_t made_frames)
{
    if (!frameinterp_capable() || g.failed) return false;
    if (!width || !height || !render_width || !render_height || present_format == VK_FORMAT_UNDEFINED) return false;
    // The frame this backend writes is in the format it is presented in, and the interpolation and inpainting passes
    // write it through a storage image. A presented format that cannot be one is the end of it.
    {
        VkFormatProperties props;
        vkGetPhysicalDeviceFormatProperties(g.host->physical, present_format, &props);
        if (!(props.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) ||
            !(props.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) {
            LOG("[frameinterp] the presented format %d cannot be a storage and sampled image here\n",
                (int)present_format);
            g.failed = true;
            return false;
        }
    }
    if (!g.tried) {
        g.tried = true;
        fi_make_uniform_layout();
        VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = FI_COUNTERS_BYTES;
        bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        VmaAllocationCreateInfo ai = {0};
        ai.usage = VMA_MEMORY_USAGE_AUTO;
        g.ok = fi_make_sampler() &&
               vmaCreateBuffer(g.host->allocator, &bi, &ai, &g.counters, &g.counters_memory, NULL) == VK_SUCCESS;
        for (uint32_t p = 0; p < FRAMEINTERP_PASS_COUNT && g.ok; p++) g.ok = fi_make_pipeline(p);
        if (g.ok) LOG("[frameinterp] %d pass pipelines ready\n", FRAMEINTERP_PASS_COUNT);
    }
    if (!g.ok) return false;
    if (g.sized && g.width == width && g.height == height && g.render_width == render_width &&
        g.render_height == render_height && g.present_format == present_format)
        return fi_ensure_made(made_frames);

    const uint32_t rw = render_width, rh = render_height, uw = width, uh = height;
    g.flow_width[0] = gcd_up(uw, FI_OF_BLOCK_SIZE);
    g.flow_height[0] = gcd_up(uh, FI_OF_BLOCK_SIZE);
    for (uint32_t l = 1; l < FI_OF_LEVELS; l++) {
        g.flow_width[l] = (g.flow_width[l - 1] + 1) / 2;
        g.flow_height[l] = (g.flow_height[l - 1] + 1) / 2;
    }
    const uint32_t pyramid_w = uw / 2 ? uw / 2 : 1, pyramid_h = uh / 2 ? uh / 2 : 1;
    const uint32_t pyramid_levels = (uint32_t)fmin(
        (double)FI_PYRAMID_MIPS, floor(log2((double)(pyramid_w > pyramid_h ? pyramid_w : pyramid_h))) + 1.0);
    // (seven luma levels is what the flow asks for, but a window smaller than 64 pixels has fewer mips; fi_level clamps
    //  the index, so a short chain costs accuracy at the coarsest levels rather than an invalid image)
    const uint32_t luma_levels = (uint32_t)fmin(
        (double)FI_OF_LEVELS, floor(log2((double)(uw > uh ? uw : uh))) + 1.0);

    bool made = true;
    for (uint32_t i = 0; i < 2 && made; i++) {
        made = fi_make_image(&g.of_luma[i], VK_FORMAT_R8_UINT, uw, uh, luma_levels);
        for (uint32_t l = 0; l < FI_OF_LEVELS && made; l++)
            made = fi_make_image(&g.of_flow[i][l], VK_FORMAT_R16G16_SINT, g.flow_width[l], g.flow_height[l], 1);
    }
    made = made && fi_make_image(&g.of_vector, VK_FORMAT_R16G16_SINT, g.flow_width[0], g.flow_height[0], 1);
    // (the flow this backend records carries no per-block confidence, and neither does the SDK's: its own dispatch
    //  leaves the binding null and the pass reads zero through it; a cleared image is the same answer in bounds)
    made = made && fi_make_image(&g.of_confidence, VK_FORMAT_R32_UINT, g.flow_width[0], g.flow_height[0], 1);
    made = made && fi_make_image(&g.of_scd_histogram, VK_FORMAT_R32_UINT, FI_SCD_HISTOGRAM_WIDTH, 1, 1);
    made = made && fi_make_image(&g.of_scd_previous_histogram, VK_FORMAT_R32_SFLOAT, FI_SCD_HISTOGRAM_WIDTH, 1, 1);
    made = made && fi_make_image(&g.of_scd_temp, VK_FORMAT_R32_UINT, 3, 1, 1);
    made = made && fi_make_image(&g.of_scd_output, VK_FORMAT_R32_UINT, 3, 1, 1);

    made = made && fi_make_image(&g.fi_dilated_depth, VK_FORMAT_R32_SFLOAT, rw, rh, 1);
    made = made && fi_make_image(&g.fi_dilated_motion_vectors, VK_FORMAT_R16G16_SFLOAT, rw, rh, 1);
    made = made && fi_make_image(&g.fi_reconstructed_depth_previous, VK_FORMAT_R32_UINT, rw, rh, 1);
    made = made && fi_make_image(&g.fi_reconstructed_depth_interpolated, VK_FORMAT_R32_UINT, rw, rh, 1);
    made = made && fi_make_image(&g.fi_game_mv_x, VK_FORMAT_R32_UINT, rw, rh, 1);
    made = made && fi_make_image(&g.fi_game_mv_y, VK_FORMAT_R32_UINT, rw, rh, 1);
    made = made && fi_make_image(&g.fi_of_mv_x, VK_FORMAT_R32_UINT, rw, rh, 1);
    made = made && fi_make_image(&g.fi_of_mv_y, VK_FORMAT_R32_UINT, rw, rh, 1);
    made = made && fi_make_image(&g.fi_disocclusion_mask, VK_FORMAT_R8G8_UNORM, rw, rh, 1);
    made = made && fi_make_image(&g.fi_inpainting_pyramid, VK_FORMAT_R16G16B16A16_SFLOAT, pyramid_w, pyramid_h,
                                 pyramid_levels);
    made = made && fi_make_image(&g.fi_previous_source, present_format, uw, uh, 1);
    made = made && fi_make_image(&g.fi_distortion_field, VK_FORMAT_R8G8_UNORM, 1, 1, 1);
    // (the made frames of the size before: made again at this one, as many as asked, by fi_ensure_made below)
    for (uint32_t i = 0; i < FRAMEINTERP_MAX_MADE; i++) fi_drop_image(&g.made[i]);
    g.ready = g.general = 0;
    if (!made) {
        g.failed = true;
        FiImage *all[48];
        uint32_t n = fi_all_images(all);
        for (uint32_t i = 0; i < n; i++) fi_drop_image(all[i]);
        g.sized = false;
        g.width = g.height = g.render_width = g.render_height = 0;
        return false;
    }
    g.width = uw, g.height = uh, g.render_width = rw, g.render_height = rh;
    g.present_format = present_format;
    g.sized = true;
    g.in_general = false;
    g.first_frame = true;
    g.parity = 0;
    g.of_frame_index = 0;
    LOG("[frameinterp] %ux%u from %ux%u inputs, flow %ux%u, pyramid %ux%u with %u levels (format %d)\n", uw, uh, rw,
        rh, g.flow_width[0], g.flow_height[0], pyramid_w, pyramid_h, pyramid_levels, (int)present_format);
    return fi_ensure_made(made_frames);
}

uint32_t frameinterp_generate(VkCommandBuffer cmd, const FrameInterpInputs *in, const float *times, uint32_t count)
{
    if (!frameinterp_capable() || !in || !cmd) return 0;
    if (!in->color || !in->color_image || !in->depth || !in->motion) return 0;
    if (in->color_format == VK_FORMAT_UNDEFINED) return 0;
    if (!in->width || !in->height || !in->render_width || !in->render_height) return 0;
    if (!(in->camera.device_to_view_depth[1] > 0.0f)) return 0;   // (no camera: frameinterp_camera_from_projection)
    if (count && !times) return 0;
    if (in->native_pq &&
        (!isfinite(in->max_luminance) || in->max_luminance <= 0.0f || in->max_luminance > 10000.0f))
        return 0;
    // (at least one made frame's image even for a set with none: the history below is kept for the next set either way)
    if (!frameinterp_prepare(in->width, in->height, in->render_width, in->render_height, in->color_format,
                             count ? count : 1))
        return 0;
    if (count > g.ready) count = g.ready;

    const FrameInterpSpan span = g.host->transient(g.frame_stride, 16);
    if (!span.buffer || !span.ptr) return 0;
    const VkDeviceSize base = span.offset;

    // Everything this backend owns starts UNDEFINED and lives in GENERAL from here on, as the rest of this renderer's
    // compute resources do. A made frame's image made since (a set asked for more) is taken there alone.
    if (!g.in_general || g.general < g.ready) {
        FiImage *all[48];
        uint32_t n = fi_all_images(all);
        const bool all_of_them = !g.in_general;
        g.in_general = true;
        if (!all_of_them) {
            n = 0;
            for (uint32_t i = g.general; i < g.ready; i++) all[n++] = &g.made[i];
        }
        g.general = g.ready;
        VkImageMemoryBarrier2 to_general[48];
        for (uint32_t i = 0; i < n; i++) {
            to_general[i] = (VkImageMemoryBarrier2){VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            to_general[i].srcStageMask = VK_PIPELINE_STAGE_2_NONE;
            to_general[i].dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            to_general[i].dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            to_general[i].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            to_general[i].newLayout = VK_IMAGE_LAYOUT_GENERAL;
            to_general[i].srcQueueFamilyIndex = to_general[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            to_general[i].image = all[i]->image;
            to_general[i].subresourceRange = ALL_LEVELS;
        }
        VkDependencyInfo di = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = n;
        di.pImageMemoryBarriers = to_general;
        vkCmdPipelineBarrier2(cmd, &di);
        fi_clear_images(cmd, all, n);
        if (all_of_them) vkCmdFillBuffer(cmd, g.counters, 0, FI_COUNTERS_BYTES, 0);
        fi_memory_barrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                          VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                          VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
    }

    const float max_luminance = in->native_pq ? in->max_luminance : 1.0f;
    // (a frame HUD-less after one with the HUD, or the other way: the previous source is not the same kind of colour)
    const bool hudless = in->present != VK_NULL_HANDLE;
    const bool reset = in->reset || g.first_frame || in->sequence != g.sequence + 1 || g.native_pq != in->native_pq ||
                       g.max_luminance != max_luminance || g.hudless != hudless;
    g.hudless = hudless;
    g.first_frame = false;
    if (g.native_pq != in->native_pq || g.max_luminance != max_luminance)
        LOG("[frameinterp] captured present %s, luminance maximum %.0f; colour history reset\n",
            in->native_pq ? "PQ" : "sRGB", max_luminance);
    g.native_pq = in->native_pq, g.max_luminance = max_luminance;
    g.sequence = in->sequence;   // (this frame becomes the next one's previous source below, whatever else happens)

    const int32_t rw = (int32_t)g.render_width, rh = (int32_t)g.render_height;
    const int32_t uw = (int32_t)g.width, uh = (int32_t)g.height;

    FrameInterpPlanIn plan_in = {g.width, g.height, g.render_width, g.render_height, reset ? 0 : count, reset};
    FrameInterpDispatch plan[FRAMEINTERP_MAX_DISPATCHES];
    const uint32_t dispatch_count = frameinterp_plan(&plan_in, plan, FRAMEINTERP_MAX_DISPATCHES);

    // ---- the clears the SDK's dispatch records ----
    {   // (what the game's draws and the present path wrote has to be visible to the first pass)
        fi_memory_barrier(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                          VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                              VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT,
                          VK_PIPELINE_STAGE_2_TRANSFER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                          VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT |
                              VK_ACCESS_2_TRANSFER_WRITE_BIT);
    }
    // The nearest-depth scratch is cleared every frame, to zero because the depth is reversed and the SDK clears it to
    // the far value, which under a reversed depth is zero.
    {
        FiImage *one[] = {&g.fi_reconstructed_depth_previous};
        fi_clear_images(cmd, one, 1);
    }
    if (reset) {
        // A cut, a load or a resize: every history the flow and the scene-change detector carry belongs to a scene
        // that is gone, and the SDK clears exactly this set.
        FiImage *gone[] = {&g.of_scd_temp,  &g.of_scd_output,      &g.of_scd_histogram,
                           &g.of_scd_previous_histogram, &g.of_luma[0], &g.of_luma[1]};
        fi_clear_images(cmd, gone, COUNTOF(gone));
        // The SDK runs its setup pass once on a reset, which is what puts the SPD and frame counters back to zero.
        // This backend records no dispatch on a reset frame, so the same zeroing is done to the buffer directly.
        vkCmdFillBuffer(cmd, g.counters, 0, FI_COUNTERS_BYTES, 0);
    }
    fi_memory_barrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                      VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                      VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);

    // ---- the constant blocks ----
    FiConstants k = {0};
    k.render_size[0] = rw, k.render_size[1] = rh;
    k.display_size[0] = uw, k.display_size[1] = uh;
    k.display_size_rcp[0] = 1.0f / (float)uw, k.display_size_rcp[1] = 1.0f / (float)uh;
    k.camera_near = in->camera.near_plane;   // (not read by the passes: set as the SDK sets them)
    k.camera_far = in->camera.far_plane;
    k.upscaler_target_size[0] = uw, k.upscaler_target_size[1] = uh;
    k.mode = 0;
    k.reset = reset ? 1 : 0;
    memcpy(k.device_to_view_depth, in->camera.device_to_view_depth, sizeof k.device_to_view_depth);
    k.delta_time = in->frame_time_ms;
    // (HUD-less: color is the picture before the HUD and in->present the frame on top of it; else one colour, with
    //  whatever the game drew on it)
    k.hudless_attached_factor = hudless ? 1 : 0;
    k.distortion_field_size[0] = 1, k.distortion_field_size[1] = 1;
    // GetOpticalFlowSize() in the GLSL reads this back as (1 / scale) / block size, so the scale is the reciprocal of
    // the display size and nothing else; it is also what turns a flow vector in luma pixels into the UV motion the
    // vector field packs.
    k.optical_flow_scale[0] = 1.0f / (float)uw, k.optical_flow_scale[1] = 1.0f / (float)uh;
    k.optical_flow_block_size = FI_OF_BLOCK_SIZE;
    // (no debug view, no debug bar; the HUD kept where it is: marked in the colour's alpha, or else guessed)
    k.dispatch_flags = hudless ? 0u : FI_KEEP_STATIC | (in->hud_mask ? FI_HUD_MASK : 0u);
    k.max_render_size[0] = rw, k.max_render_size[1] = rh;
    k.optical_flow_half_res_mode = 0;
    k.num_instances = 1;
    k.interpolation_rect_base[0] = 0, k.interpolation_rect_base[1] = 0;
    k.interpolation_rect_size[0] = uw, k.interpolation_rect_size[1] = uh;
    // fTanHalfFOV is the horizontal half angle's tangent, as ffxFrameInterpolationDispatch builds it from the vertical
    // field of view and the render aspect: 1 / p[0][0] of the scene's projection.
    k.tan_half_fov = in->camera.tan_half_fov_x;
    k.jitter[0] = in->jitter[0], k.jitter[1] = in->jitter[1];
    k.motion_vector_scale[0] = in->motion_scale[0] / (float)rw;
    k.motion_vector_scale[1] = in->motion_scale[1] / (float)rh;
    k.interpolation_t = 0.5f;   // (each made frame's own below; a set with none: AMD's midpoint)

    // The two inpainting pyramids downsample different rectangles -- the game vector field's is at the render size and
    // the frame's is at the display size -- so each gets its own block.
    uint32_t game_groups[2], game_offset[2], game_mips = 0;
    fi_spd_setup((uint32_t)rw, (uint32_t)rh, game_groups, game_offset, &game_mips, -1);
    FiPyramidConstants game_pyramid = {0};
    game_pyramid.mips = game_mips;
    game_pyramid.num_work_groups = game_groups[0] * game_groups[1];
    game_pyramid.work_group_offset[0] = game_offset[0];
    game_pyramid.work_group_offset[1] = game_offset[1];

    uint32_t frame_groups[2], frame_offset[2], frame_mips = 0;
    fi_spd_setup((uint32_t)uw, (uint32_t)uh, frame_groups, frame_offset, &frame_mips, -1);
    FiPyramidConstants frame_pyramid = {0};
    frame_pyramid.mips = frame_mips;
    frame_pyramid.num_work_groups = frame_groups[0] * frame_groups[1];
    frame_pyramid.work_group_offset[0] = frame_offset[0];
    frame_pyramid.work_group_offset[1] = frame_offset[1];

    g.of_frame_index = reset ? 0 : g.of_frame_index + 1;
    FiOfConstants of = {0};
    of.input_luma_resolution[0] = uw, of.input_luma_resolution[1] = uh;
    of.pyramid_level = 0;
    of.pyramid_level_count = FI_OF_LEVELS;
    of.frame_index = g.of_frame_index;
    of.back_buffer_transfer_function = k.back_buffer_transfer_function = in->native_pq ? 1u : 0u;
    of.min_max_luminance[0] = k.min_max_luminance[0] = 0.0f;
    of.min_max_luminance[1] = k.min_max_luminance[1] = in->native_pq ? max_luminance : 1.0f;

    uint32_t luma_groups[2], luma_offset[2], luma_mips = 0;
    // The luma pyramid's own shader hard-codes six mips, so the four the SDK asks ffxSpdSetup for here are never read;
    // the work group count is, and this is where it comes from.
    fi_spd_setup((uint32_t)uw, (uint32_t)uh, luma_groups, luma_offset, &luma_mips, 4);
    FiOfSpdConstants of_spd = {0};
    of_spd.mips = luma_mips;
    of_spd.num_work_groups = luma_groups[0] * luma_groups[1];
    of_spd.work_group_offset[0] = luma_offset[0];
    of_spd.work_group_offset[1] = luma_offset[1];
    of_spd.num_work_groups_pyramid = of_spd.num_work_groups;

    // This recording owns its constants until the submission completes.
    uint8_t *const mapped = (uint8_t *)span.ptr;
    const VkDeviceSize at_fi = 0;   // (made frame i's cbFI at at_fi + i * slot_fi)
    const VkDeviceSize at_game_pyramid = at_fi + FRAMEINTERP_MAX_MADE * g.slot_fi;
    const VkDeviceSize at_frame_pyramid = at_game_pyramid + g.slot_pyramid;
    const VkDeviceSize at_of = at_frame_pyramid + g.slot_pyramid;
    const VkDeviceSize at_of_spd = at_of + (FI_OF_LEVELS + 1) * g.slot_of;
    for (uint32_t i = 0; i < (count ? count : 1); i++) {
        FiConstants made = k;
        // (its place between the two frames; the ends are the game's own frames, not made ones)
        if (i < count) {
            float t = times[i];
            if (t < 0.01f) t = 0.01f;
            if (t > 0.99f) t = 0.99f;
            made.interpolation_t = t;
        }
        memcpy(mapped + at_fi + (VkDeviceSize)i * g.slot_fi, &made, sizeof made);
    }
    memcpy(mapped + at_game_pyramid, &game_pyramid, sizeof game_pyramid);
    memcpy(mapped + at_frame_pyramid, &frame_pyramid, sizeof frame_pyramid);
    memcpy(mapped + at_of, &of, sizeof of);   // (slot 0: the passes before the flow's own pyramid)
    for (uint32_t l = 0; l < FI_OF_LEVELS; l++) {
        FiOfConstants level = of;
        level.pyramid_level = l;
        memcpy(mapped + at_of + (VkDeviceSize)(l + 1) * g.slot_of, &level, sizeof level);
    }
    memcpy(mapped + at_of_spd, &of_spd, sizeof of_spd);

    const FiResource cb_fi0 = fi_ubuf(span.buffer, base + at_fi, g.slot_fi);
    const FiResource cb_game_pyramid = fi_ubuf(span.buffer, base + at_game_pyramid, g.slot_pyramid);
    const FiResource cb_frame_pyramid = fi_ubuf(span.buffer, base + at_frame_pyramid, g.slot_pyramid);
    const FiResource cb_of_spd = fi_ubuf(span.buffer, base + at_of_spd, g.slot_of_spd);
    const FiResource counters = {VK_NULL_HANDLE, g.counters, 0, FI_COUNTERS_BYTES};

    // ---- the dispatches, in the order frameinterp_plan recorded ----
    const uint32_t p = g.parity, q = p ^ 1u;
    const FiResource color = fi_tex(in->color);
    uint32_t made_i = 0;

    for (uint32_t d = 0; d < dispatch_count; d++) {
        const uint32_t pass = plan[d].pass, level = plan[d].level;
        const uint32_t gx = plan[d].gx, gy = plan[d].gy, gz = plan[d].gz;
        switch (pass) {
        case FRAMEINTERP_PASS_OF_PREPARE_LUMA: {
            const FiResource res[] = {color, fi_level(&g.of_luma[p], 0), fi_ubuf(span.buffer, base + at_of,
                                                                                g.slot_of)};
            fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
            break;
        }
        case FRAMEINTERP_PASS_OF_LUMINANCE_PYRAMID: {
            const FiResource res[] = {fi_level(&g.of_luma[p], 0), fi_level(&g.of_luma[p], 1),
                                      fi_level(&g.of_luma[p], 2), fi_level(&g.of_luma[p], 3),
                                      fi_level(&g.of_luma[p], 4), fi_level(&g.of_luma[p], 5),
                                      fi_level(&g.of_luma[p], 6),
                                      fi_ubuf(span.buffer, base + at_of, g.slot_of), cb_of_spd};
            fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
            break;
        }
        case FRAMEINTERP_PASS_OF_SCD_HISTOGRAM: {
            const FiResource res[] = {fi_tex(g.of_luma[p].view), fi_tex(g.of_scd_histogram.view),
                                      fi_ubuf(span.buffer, base + at_of, g.slot_of)};
            fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
            break;
        }
        case FRAMEINTERP_PASS_OF_SCD_DIVERGENCE: {
            const FiResource res[] = {fi_tex(g.of_scd_histogram.view), fi_tex(g.of_scd_previous_histogram.view),
                                      fi_tex(g.of_scd_temp.view), fi_tex(g.of_scd_output.view),
                                      fi_ubuf(span.buffer, base + at_of, g.slot_of)};
            fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
            break;
        }
        case FRAMEINTERP_PASS_OF_SEARCH: {
            // The search writes A, the filter reads A and writes B, and the scale reads B and seeds the next level
            // down. The index arithmetic is the SDK's (isOddFrame != isOddLevel), written as one exclusive or.
            const uint32_t a = (p ^ level) & 1u;
            const FiResource res[] = {fi_level(&g.of_luma[p], level), fi_level(&g.of_luma[q], level),
                                      fi_tex(g.of_flow[a][level].view), fi_tex(g.of_scd_output.view),
                                      fi_ubuf(span.buffer, base + at_of + (VkDeviceSize)(level + 1) * g.slot_of,
                                              g.slot_of)};
            fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
            break;
        }
        case FRAMEINTERP_PASS_OF_FILTER: {
            const uint32_t a = (p ^ level) & 1u, b = a ^ 1u;
            // At the bottom the filter writes the flow the interpolation reads, which is the one resource the two
            // halves of this backend share.
            const FiResource out_flow = level == 0 ? fi_tex(g.of_vector.view) : fi_tex(g.of_flow[b][level].view);
            const FiResource res[] = {fi_tex(g.of_flow[a][level].view), out_flow,
                                      fi_ubuf(span.buffer, base + at_of + (VkDeviceSize)(level + 1) * g.slot_of,
                                              g.slot_of)};
            fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
            break;
        }
        case FRAMEINTERP_PASS_OF_SCALE: {
            const uint32_t a = (p ^ level) & 1u, b = a ^ 1u;
            const FiResource res[] = {fi_level(&g.of_luma[p], level), fi_level(&g.of_luma[q], level),
                                      fi_tex(g.of_flow[b][level].view), fi_tex(g.of_flow[b][level - 1].view),
                                      fi_tex(g.of_scd_output.view),
                                      fi_ubuf(span.buffer, base + at_of + (VkDeviceSize)(level + 1) * g.slot_of,
                                              g.slot_of)};
            fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
            break;
        }
        case FRAMEINTERP_PASS_FI_RECONSTRUCT_AND_DILATE: {
            const FiResource res[] = {fi_tex(in->motion), fi_tex(in->depth),
                                      fi_tex(g.fi_reconstructed_depth_previous.view),
                                      fi_tex(g.fi_dilated_motion_vectors.view), fi_tex(g.fi_dilated_depth.view),
                                      cb_fi0};
            fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
            break;
        }
        default: {
            // (the made frame's own cbFI at its t)
            const FiResource cb_fi =
                fi_ubuf(span.buffer, base + at_fi + (VkDeviceSize)made_i * g.slot_fi, g.slot_fi);
            const FiResource out = fi_tex(g.made[made_i].view);
            switch (pass) {
            case FRAMEINTERP_PASS_FI_SETUP: {
                // The made frame's estimated depth, nearest wins: cleared to zero (the far value under a reversed
                // depth) once per made frame, as the SDK's own dispatch does, so nothing from the frame before it --
                // or from the made frame before this one -- wins here.
                fi_memory_barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                                  VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT,
                                  VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                FiImage *estimated[] = {&g.fi_reconstructed_depth_interpolated};
                fi_clear_images(cmd, estimated, 1);
                fi_memory_barrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                  VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                                  VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
                // Zeroes both vector fields and the disocclusion mask, and moves the frame counter the interpolation
                // reads along.
                const FiResource res[] = {fi_tex(g.of_scd_output.view), fi_tex(g.fi_game_mv_x.view),
                                          fi_tex(g.fi_game_mv_y.view),  fi_tex(g.fi_of_mv_x.view),
                                          fi_tex(g.fi_of_mv_y.view),    fi_tex(g.fi_disocclusion_mask.view),
                                          counters,                     cb_fi};
                fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
                break;
            }
            case FRAMEINTERP_PASS_FI_RECONSTRUCT_PREVIOUS_DEPTH: {
                const FiResource res[] = {fi_tex(g.fi_dilated_motion_vectors.view),
                                          fi_tex(g.fi_dilated_depth.view), color,
                                          fi_tex(g.fi_distortion_field.view),
                                          fi_tex(g.fi_reconstructed_depth_interpolated.view), cb_fi};
                fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
                break;
            }
            case FRAMEINTERP_PASS_FI_GAME_MOTION_VECTOR_FIELD: {
                const FiResource res[] = {fi_tex(g.fi_dilated_motion_vectors.view),
                                          fi_tex(g.fi_dilated_depth.view),
                                          fi_tex(g.fi_previous_source.view), color,
                                          fi_tex(g.fi_distortion_field.view), fi_tex(g.fi_game_mv_x.view),
                                          fi_tex(g.fi_game_mv_y.view), cb_fi};
                fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
                break;
            }
            case FRAMEINTERP_PASS_FI_GAME_VECTOR_FIELD_PYRAMID: {
                const FiResource res[] = {
                    fi_tex(g.fi_game_mv_x.view),     fi_tex(g.fi_game_mv_y.view), counters,
                    fi_level(&g.fi_inpainting_pyramid, 0),  fi_level(&g.fi_inpainting_pyramid, 1),
                    fi_level(&g.fi_inpainting_pyramid, 2),  fi_level(&g.fi_inpainting_pyramid, 3),
                    fi_level(&g.fi_inpainting_pyramid, 4),  fi_level(&g.fi_inpainting_pyramid, 5),
                    fi_level(&g.fi_inpainting_pyramid, 6),  fi_level(&g.fi_inpainting_pyramid, 7),
                    fi_level(&g.fi_inpainting_pyramid, 8),  fi_level(&g.fi_inpainting_pyramid, 9),
                    fi_level(&g.fi_inpainting_pyramid, 10), fi_level(&g.fi_inpainting_pyramid, 11),
                    fi_level(&g.fi_inpainting_pyramid, 12), cb_fi, cb_game_pyramid};
                fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
                break;
            }
            case FRAMEINTERP_PASS_FI_OPTICAL_FLOW_VECTOR_FIELD: {
                const FiResource res[] = {fi_tex(g.of_vector.view),       fi_tex(g.of_confidence.view),
                                          fi_tex(g.fi_dilated_depth.view), fi_tex(g.fi_previous_source.view),
                                          color,                           fi_tex(g.fi_of_mv_x.view),
                                          fi_tex(g.fi_of_mv_y.view),       cb_fi};
                fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
                break;
            }
            case FRAMEINTERP_PASS_FI_DISOCCLUSION_MASK: {
                const FiResource res[] = {fi_tex(g.fi_game_mv_x.view),
                                          fi_tex(g.fi_game_mv_y.view),
                                          fi_tex(g.fi_reconstructed_depth_previous.view),
                                          fi_tex(g.fi_dilated_depth.view),
                                          fi_tex(g.fi_reconstructed_depth_interpolated.view),
                                          fi_tex(g.fi_inpainting_pyramid.view),
                                          fi_tex(g.fi_distortion_field.view),
                                          fi_tex(g.fi_disocclusion_mask.view),
                                          cb_fi};
                fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
                break;
            }
            case FRAMEINTERP_PASS_FI_INTERPOLATE: {
                // The frame itself. Where it could not decide a colour it leaves the alpha low, and the two passes
                // after it fill those pixels in from the pyramid they build over this very output.
                const FiResource res[] = {fi_tex(g.fi_game_mv_x.view),
                                          fi_tex(g.fi_game_mv_y.view),
                                          fi_tex(g.fi_of_mv_x.view),
                                          fi_tex(g.fi_of_mv_y.view),
                                          fi_tex(g.fi_previous_source.view),
                                          color,
                                          fi_tex(g.fi_disocclusion_mask.view),
                                          fi_tex(g.fi_inpainting_pyramid.view),
                                          counters,
                                          out,
                                          cb_fi};
                fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
                break;
            }
            case FRAMEINTERP_PASS_FI_INPAINTING_PYRAMID: {
                const FiResource res[] = {
                    out, counters,
                    fi_level(&g.fi_inpainting_pyramid, 0),  fi_level(&g.fi_inpainting_pyramid, 1),
                    fi_level(&g.fi_inpainting_pyramid, 2),  fi_level(&g.fi_inpainting_pyramid, 3),
                    fi_level(&g.fi_inpainting_pyramid, 4),  fi_level(&g.fi_inpainting_pyramid, 5),
                    fi_level(&g.fi_inpainting_pyramid, 6),  fi_level(&g.fi_inpainting_pyramid, 7),
                    fi_level(&g.fi_inpainting_pyramid, 8),  fi_level(&g.fi_inpainting_pyramid, 9),
                    fi_level(&g.fi_inpainting_pyramid, 10), fi_level(&g.fi_inpainting_pyramid, 11),
                    fi_level(&g.fi_inpainting_pyramid, 12), cb_fi, cb_frame_pyramid};
                fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
                break;
            }
            case FRAMEINTERP_PASS_FI_INPAINTING: {
                // The present backbuffer (binding 2) and the interpolation source (3). HUD-less (in->present): the
                // frame with its HUD, laid over the made frame where it differs from the source. Else the same image:
                // there is nothing to take the HUD from (the patched interpolation keeps it where it is instead).
                const FiResource present = hudless ? fi_tex(in->present) : color;
                const FiResource res[] = {fi_tex(g.of_scd_output.view), fi_tex(g.fi_inpainting_pyramid.view), present,
                                          color, out, cb_fi};
                fi_record_pass(cmd, pass, res, COUNTOF(res), gx, gy, gz);
                made_i++;
                break;
            }
            default: break;
            }
            break;
        }
        }
    }

    // This frame becomes the next one's "previous", and the luma pyramids swap, so the next flow search has the pair
    // it needs. Both happen once a present, not once a made frame.
    {
        fi_memory_barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                          VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                          VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
        const VkImageCopy copy = {{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0},
                                  {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0},
                                  {g.width, g.height, 1}};
        vkCmdCopyImage(cmd, in->color_image, VK_IMAGE_LAYOUT_GENERAL, g.fi_previous_source.image,
                       VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
        fi_memory_barrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                          VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                          VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
    }
    g.parity = q;
    // A reset frame has no history to interpolate from: it records no dispatch at all (frameinterp_plan) and is
    // refused, while the copy above still gives the next frame its previous source.
    return reset ? 0u : count;
}

VkImage frameinterp_made_image(uint32_t i)
{
    return i < g.ready ? g.made[i].image : VK_NULL_HANDLE;
}

void frameinterp_reset(void)
{
    g.first_frame = true;
}

void frameinterp_release(void)
{
    if (!g.host) return;
    FiImage *all[48];
    uint32_t n = fi_all_images(all);
    for (uint32_t i = 0; i < n; i++) fi_drop_image(all[i]);
    for (uint32_t i = 0; i < FRAMEINTERP_PASS_COUNT; i++) {
        if (g.pipelines[i]) vkDestroyPipeline(g.host->device, g.pipelines[i], NULL);
        if (g.layouts[i]) vkDestroyPipelineLayout(g.host->device, g.layouts[i], NULL);
        if (g.set_layouts[i]) vkDestroyDescriptorSetLayout(g.host->device, g.set_layouts[i], NULL);
    }
    if (g.linear) vkDestroySampler(g.host->device, g.linear, NULL);
    if (g.counters) vmaDestroyBuffer(g.host->allocator, g.counters, g.counters_memory);
    const FrameInterpHost *host = g.host;
    memset(&g, 0, sizeof g);
    g.host = host;
    g.cap = -1;
    g.first_frame = true;
    LOG("[frameinterp] released\n");
}

#endif   // FRAMEINTERP_SCHED_ONLY
