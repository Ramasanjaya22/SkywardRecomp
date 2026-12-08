// The presenter's owned images and its N-presents-per-game-frame schedule (presenter.c). device.c uses it only while a
// frame maker runs; without one, the direct path that draws into the acquired window image is unchanged.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "vk.h"
#include "present_slots.h"

typedef struct Presenter Presenter;

typedef struct {
    int presents;      // window images presented (the real frame counted)
    bool recreate;     // acquire or present asked for a new swapchain
    bool shot_ready;   // `shot` was copied and its submission finished
    const char *why;   // why fewer presents than asked
} PresentOutcome;

Presenter *presenter_create(void);
// The owned display-size picture and the transparent UI image; recreated when the size or format changes (the GPU is
// made idle first). False: no memory, the caller keeps the direct path.
bool presenter_target(Presenter *p, VkFormat fmt, uint32_t w, uint32_t h);
// The swapchain was made again (the device idle): the slots' semaphores, fences and window indexes are stale.
void presenter_swapchain_recreated(Presenter *p);
// Before this frame's picture is drawn: the previous frame's copies must have stopped reading it. Bounded wait.
bool presenter_reuse_picture(Presenter *p);

VkImage presenter_picture(const Presenter *p);
VkImageView presenter_picture_view(const Presenter *p);
VkImage presenter_ui_image(const Presenter *p);
VkImageView presenter_ui_view(const Presenter *p);
// The UI image's one layout transition (UNDEFINED -> GENERAL) is recorded by device.c into the frame's submission.
bool presenter_ui_needs_layout(const Presenter *p);
void presenter_ui_layout_done(Presenter *p);
// device.c began a rendering into the picture: its layout is COLOR_ATTACHMENT_OPTIMAL again.
void presenter_picture_layout_rendering(Presenter *p);
// The picture's layout moved elsewhere (the frame maker samples it in GENERAL): the presenter's next copy starts
// there. The picture is re-rendered from UNDEFINED each frame, so this only matters within one frame.
void presenter_picture_layout(Presenter *p, VkImageLayout layout);
const char *presenter_why(const Presenter *p);

// Present `want` window images of the picture. `after`: the timeline value of the picture's submission, which every
// copy waits for. `ui`: compose the UI image over the first present. `shot`: copy the first window image into
// `shot_buf` at `shot_off` (the caller reads it once this returns shot_ready). The recorder must be drained: the
// presenter acquires and presents on this thread.
PresentOutcome presenter_present(Presenter *p, uint64_t after, bool ui, int want, bool shot, VkBuffer shot_buf,
                                 uint64_t shot_off);

// The frame-generation form (plan todo 10): the real picture first (UI composed over it), then `nmade` made frames,
// one window image each, in order. Never a made frame without its real frame: the real present is first, and a failure
// before it presents nothing. `nmade` is cut to the presenter's slots. The made images must be in GENERAL (the frame
// maker leaves them there) and complete with the picture's submission (`after`).
PresentOutcome presenter_present_frames(Presenter *p, uint64_t after, bool ui, const VkImage *made, int nmade,
                                        bool shot, VkBuffer shot_buf, uint64_t shot_off);
