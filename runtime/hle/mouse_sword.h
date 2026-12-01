#pragma once
// Mouse as a sword (setting kbm input). Pure and single-threaded: the caller serializes motion and step with
// one mutex. Mouse motion becomes a virtual right stick: camera velocity, an 8-direction slash flick on LMB,
// a thrust pulse on MMB, ZL+R on RMB and an analog aim on M4. No SDL and no libm (see ms_len, ms_snap).
#include <stdbool.h>
#include <stdint.h>

// All tunable (Task 7). MS_NEUTRAL_MS: the stick rests at centre this long before a flick (two frames at 60 Hz).
enum { MS_CAM_WINDOW_MS = 50, MS_SLASH_WINDOW_MS = 100, MS_NEUTRAL_MS = 33, MS_FLICK_MS = 70, MS_THRUST_MS = 60,
       MS_BASH_MS = 60, MS_BASH_COOLDOWN_MS = 220, MS_BUFFER_WINDOW_MS = 180,
       MS_MAX_DELTA = 200, MS_RING = 128, MS_CAM_FLOOR = 8000 };

#define MS_DEFAULT_DEADZONE  4.0f    // (vanilla: the old fixed 4 px threshold)
#define MS_DEFAULT_DIAG_SNAP 0.4142f  // (tan 22.5 deg: the old fixed sector split)
#define MS_MIN_DEADZONE 2.0f
#define MS_MAX_DEADZONE 32.0f
#define MS_MIN_DIAG_SNAP 0.25f
#define MS_MAX_DIAG_SNAP 0.80f

typedef enum {
    SWORD_DIR_NONE = 0,
    SWORD_DIR_UP, SWORD_DIR_UP_RIGHT, SWORD_DIR_RIGHT, SWORD_DIR_DOWN_RIGHT,
    SWORD_DIR_DOWN, SWORD_DIR_DOWN_LEFT, SWORD_DIR_LEFT, SWORD_DIR_UP_LEFT
} SwordDir;

typedef struct { bool lmb, mmb, rmb, aim; } MouseBtns;  // aim = M4 held
typedef struct { bool camera, combat; float sens; float deadzone_px; float diag_snap; bool rmb_bash; } MouseCfg;
typedef struct {
    int32_t rx, ry;     // virtual right stick, pad scale, up = +ry
    bool no_cam;        // flick or aim in flight: Free Camera must not add L
    bool rstick_click;  // thrust (MMB)
    bool lstick_click;  // shield bash / parry pulse (RMB when rmb_bash is enabled)
    bool zl, r;         // RMB
    bool use_item;      // LMB while aiming
} MouseOut;

typedef struct { uint64_t ms; float dx, dy; } MouseSample;
typedef struct MouseSword {
    MouseSample ring[MS_RING];  // recent motion, newest at head-1; samples in the same ms are merged
    uint32_t head, count;
    float pend_x, pend_y;       // motion since the last step, for the aim position
    float aim_x, aim_y;         // aim stick, up = +y
    int32_t last_x, last_y;     // last slash direction, each -1/0/1, up = +y
    bool has_last;
    int32_t flick_x, flick_y;   // direction of the flick in flight, -1/0/1
    uint64_t flick_start, flick_until, thrust_until;  // the flick deflects from flick_start; before it the stick rests
    uint64_t bash_until, bash_cooldown_until;
    bool queued_slash;
    int32_t queued_x, queued_y;
    uint64_t queued_until;
    int32_t live_x, live_y;     // direction of the live swing while LMB is held, -1/0/1
    uint64_t live_rest_until;   // a direction change rests the stick at centre first, so the game sees a new flick
    bool lmb, mmb, rmb;         // previous poll, for the press edges
} MouseSword;

enum { MS_STICK = 32767, MS_DIAG = 23170 };  // 32767 / sqrt(2)

static inline void mouse_sword_reset(MouseSword *m) { *m = (MouseSword){0}; }

static inline float ms_abs(float v) { return v < 0 ? -v : v; }
static inline float ms_clampf(float v, float lim) { return v > lim ? lim : v < -lim ? -lim : v; }
static inline int32_t ms_i32(float v) {  // clamp to the stick range, round to nearest; NaN -> 0
    if (v != v) return 0;
    v = ms_clampf(v, (float)MS_STICK);
    return (int32_t)(v < 0 ? v - 0.5f : v + 0.5f);
}

// Vector length without libm: Newton from |x|+|y| (an upper bound within sqrt(2) of the answer).
static inline float ms_len(float x, float y) {
    float d = x * x + y * y, s = ms_abs(x) + ms_abs(y);
    if (s <= 0) return 0;
    for (int i = 0; i < 6; i++) s = 0.5f * (s + d / s);
    return s;
}

static inline void ms_dir_vec(SwordDir dir, int32_t *ox, int32_t *oy) {
    switch (dir) {
        case SWORD_DIR_UP:         *ox =  0; *oy =  1; break;
        case SWORD_DIR_UP_RIGHT:   *ox =  1; *oy =  1; break;
        case SWORD_DIR_RIGHT:      *ox =  1; *oy =  0; break;
        case SWORD_DIR_DOWN_RIGHT: *ox =  1; *oy = -1; break;
        case SWORD_DIR_DOWN:       *ox =  0; *oy = -1; break;
        case SWORD_DIR_DOWN_LEFT:  *ox = -1; *oy = -1; break;
        case SWORD_DIR_LEFT:       *ox = -1; *oy =  0; break;
        case SWORD_DIR_UP_LEFT:    *ox = -1; *oy =  1; break;
        default:                   *ox =  0; *oy =  0; break;
    }
}

// Resolve a motion sum to one of 8 canonical directions (up = +y; mouse up = sy < 0) with configurable
// deadzone and diagonal snap threshold (tan of half-sector; default 0.4142 = tan(22.5 deg), no atan2).
static inline SwordDir ms_resolve_dir(float sx, float sy, float deadzone_px, float diag_snap) {
    if (!(deadzone_px > 0.0f)) deadzone_px = 0.0f;
    if ((sx == 0.0f && sy == 0.0f) || sx != sx || sy != sy ||
        sx * sx + sy * sy < deadzone_px * deadzone_px) {
        return SWORD_DIR_NONE;
    }
    if (!(diag_snap > 0.0f)) diag_snap = MS_DEFAULT_DIAG_SNAP;
    else if (diag_snap < MS_MIN_DIAG_SNAP) diag_snap = MS_MIN_DIAG_SNAP;
    else if (diag_snap > MS_MAX_DIAG_SNAP) diag_snap = MS_MAX_DIAG_SNAP;

    float ax = ms_abs(sx), ay = ms_abs(sy);
    if (ay <= diag_snap * ax) return sx > 0 ? SWORD_DIR_RIGHT : SWORD_DIR_LEFT;
    if (ax <= diag_snap * ay) return sy < 0 ? SWORD_DIR_UP : SWORD_DIR_DOWN;
    if (sx > 0) return sy < 0 ? SWORD_DIR_UP_RIGHT : SWORD_DIR_DOWN_RIGHT;
    return sy < 0 ? SWORD_DIR_UP_LEFT : SWORD_DIR_DOWN_LEFT;
}

// Snap a motion sum to one of 8 directions (-1/0/1 each, up = +y) using default diag_snap and zero deadzone.
static inline void ms_snap(float sx, float sy, int32_t *ox, int32_t *oy) {
    ms_dir_vec(ms_resolve_dir(sx, sy, 0.0f, MS_DEFAULT_DIAG_SNAP), ox, oy);
}

// Motion of the last window ms, leaving out samples older than since.
static inline void ms_sum(const MouseSword *m, uint64_t now, uint64_t window, uint64_t since, float *sx, float *sy) {
    *sx = *sy = 0;
    for (uint32_t i = 0; i < m->count; i++) {
        const MouseSample *s = &m->ring[(m->head + MS_RING - 1 - i) % MS_RING];
        if (s->ms > now) continue;
        if (now - s->ms >= window || s->ms < since) break;  // older ones are older still
        *sx += s->dx;
        *sy += s->dy;
    }
}

// The mouse camera's floor: a slow mouse still reads as a real deflection. A stick shorter than MS_CAM_FLOOR scales up
// along its own direction (the mouse's, when the stick is centred), so a stick pushed the other way is never flipped.
static inline void ms_camera_floor(int32_t *rx, int32_t *ry, int32_t mx, int32_t my) {
    float x = (float)*rx, y = (float)*ry;
    if (x == 0 && y == 0) x = (float)mx, y = (float)my;
    const float len = ms_len(x, y);
    if (len <= 0 || len >= (float)MS_CAM_FLOOR) return;
    const float k = (float)MS_CAM_FLOOR / len;
    *rx = ms_i32(x * k);
    *ry = ms_i32(y * k);
}

// One SDL motion event; each axis is clamped to +-MS_MAX_DELTA so a warp or a spike cannot fling the stick.
static inline void mouse_sword_motion(MouseSword *m, float dx, float dy, uint64_t now_ms) {
    dx = ms_clampf(dx, (float)MS_MAX_DELTA);
    dy = ms_clampf(dy, (float)MS_MAX_DELTA);
    m->pend_x += dx;
    m->pend_y += dy;
    if (m->count) {
        MouseSample *last = &m->ring[(m->head + MS_RING - 1) % MS_RING];
        if (last->ms == now_ms) {
            last->dx += dx;
            last->dy += dy;
            return;
        }
    }
    // Samples in one ms merge, so a window holds at most one per ms: MS_RING must stay >= MS_SLASH_WINDOW_MS.
    // Only a non-monotonic now_ms (a clock that steps back) could still push the ring past that and drop the oldest.
    m->ring[m->head] = (MouseSample){now_ms, dx, dy};
    m->head = (m->head + 1) % MS_RING;
    if (m->count < MS_RING) m->count++;
}

static inline MouseOut mouse_sword_step(MouseSword *m, MouseBtns b, MouseCfg c, uint64_t now_ms) {
    MouseOut o = {0};
    // A bad sens (NaN, negative, inf from a hand-edited ini) must not reach the int cast: NaN/negative -> 0, cap at 8.
    c.sens = c.sens > 0 ? (c.sens > 8.0f ? 8.0f : c.sens) : 0;
    float dz = (c.deadzone_px > 0 && c.deadzone_px == c.deadzone_px)
                   ? ms_clampf(c.deadzone_px, MS_MAX_DEADZONE)
                   : MS_DEFAULT_DEADZONE;
    float snap = (c.diag_snap > 0 && c.diag_snap == c.diag_snap)
                     ? (c.diag_snap < MS_MIN_DIAG_SNAP ? MS_MIN_DIAG_SNAP
                        : c.diag_snap > MS_MAX_DIAG_SNAP ? MS_MAX_DIAG_SNAP : c.diag_snap)
                     : MS_DEFAULT_DIAG_SNAP;

    if (!c.combat) {
        b = (MouseBtns){0};  // also lets the edge state fall back so a re-enable starts clean
        m->queued_slash = false;
    }
    bool lmb_edge = b.lmb && !m->lmb, mmb_edge = b.mmb && !m->mmb, rmb_edge = b.rmb && !m->rmb;
    m->lmb = b.lmb;
    m->mmb = b.mmb;
    m->rmb = b.rmb;

    if (mmb_edge) {
        m->thrust_until = now_ms + MS_THRUST_MS;
        m->queued_slash = false;
        if (now_ms < m->flick_start) {
            m->flick_until = m->flick_start = 0;
        }
    }
    if (c.rmb_bash && rmb_edge && !b.aim && now_ms >= m->bash_cooldown_until) {
        m->bash_until = now_ms + MS_BASH_MS;
        m->bash_cooldown_until = now_ms + MS_BASH_COOLDOWN_MS;
    }
    o.rstick_click = now_ms < m->thrust_until;
    o.lstick_click = c.combat && c.rmb_bash && now_ms < m->bash_until;
    o.zl = o.r = b.rmb;

    if (b.aim) {
        // Aim: motion since the last step moves a stick position clamped to the circle. 300 px = full deflection.
        const float k = c.sens * (float)MS_STICK / 300.0f;
        m->aim_x += m->pend_x * k;
        m->aim_y -= m->pend_y * k;
        float len = ms_len(m->aim_x, m->aim_y);
        if (len > (float)MS_STICK) {
            m->aim_x *= (float)MS_STICK / len;
            m->aim_y *= (float)MS_STICK / len;
        }
        m->pend_x = m->pend_y = 0;
        m->count = 0;  // the aim motion must not drive the camera once aim is released
        m->queued_slash = false;
        o.rx = ms_i32(m->aim_x);
        o.ry = ms_i32(m->aim_y);
        o.no_cam = true;
        o.use_item = b.lmb;
        return o;
    }
    m->aim_x = m->aim_y = m->pend_x = m->pend_y = 0;

    if (now_ms >= m->flick_until && m->queued_slash) {
        if (now_ms <= m->queued_until && now_ms >= m->thrust_until) {
            m->flick_x = m->queued_x;
            m->flick_y = m->queued_y;
            m->flick_start = now_ms + MS_NEUTRAL_MS;
            m->flick_until = m->flick_start + MS_FLICK_MS;
        }
        m->queued_slash = false;
    }

    if (lmb_edge) {
        float sx, sy;
        ms_sum(m, now_ms, MS_SLASH_WINDOW_MS, 0, &sx, &sy);
        SwordDir d = ms_resolve_dir(sx, sy, dz, snap);
        if (d != SWORD_DIR_NONE) {
            ms_dir_vec(d, &m->last_x, &m->last_y);
            m->has_last = true;
        } else if (!m->has_last) {
            m->last_x = 0;
            m->last_y = 1;  // default: vertical
            m->has_last = true;
        }
        if (now_ms < m->flick_until) {
            m->queued_slash = true;
            m->queued_x = m->last_x;
            m->queued_y = m->last_y;
            m->queued_until = now_ms + MS_BUFFER_WINDOW_MS;
        } else {
            m->flick_x = m->last_x;
            m->flick_y = m->last_y;
            // The stick rests at centre first: a camera turn just before the press must not carry into the swing.
            m->flick_start = now_ms + MS_NEUTRAL_MS;
            m->flick_until = m->flick_start + MS_FLICK_MS;
        }
    }
    if (now_ms < m->flick_until) {
        if (now_ms >= m->flick_start) {
            int32_t mag = (m->flick_x && m->flick_y) ? MS_DIAG : MS_STICK;
            o.rx = m->flick_x * mag;
            o.ry = m->flick_y * mag;
        }
        o.no_cam = true;  // resting and flicking alike: the camera must not add to either
    } else if (b.lmb) {
        // Live swing: while LMB is held the mouse steers the stick (8 directions); the camera stays out of it.
        // Motion up to the end of the press flick or a thrust was that gesture, not this one.
        const uint64_t since = m->flick_until > m->thrust_until ? m->flick_until : m->thrust_until;
        float sx, sy;
        ms_sum(m, now_ms, MS_CAM_WINDOW_MS, since, &sx, &sy);
        int32_t dx, dy;
        ms_dir_vec(ms_resolve_dir(sx, sy, dz, snap), &dx, &dy);
        if (dx != m->live_x || dy != m->live_y) {
            if (m->live_x || m->live_y) m->live_rest_until = now_ms + MS_NEUTRAL_MS;
            m->live_x = dx;
            m->live_y = dy;
        }
        if ((dx || dy) && now_ms >= m->live_rest_until) {
            const int32_t mag = (dx && dy) ? MS_DIAG : MS_STICK;
            o.rx = dx * mag;
            o.ry = dy * mag;
        }
        o.no_cam = true;
    } else if (c.camera) {
        m->live_x = m->live_y = 0;
        // px over MS_CAM_WINDOW_MS is a velocity; 2 px/ms is full deflection, so full = sum * 32767 / (window * 2).
        float sx, sy;
        // Motion until a flick or thrust ended was that gesture, not a turn: counted, it lurches the camera after it.
        const uint64_t since = m->flick_until > m->thrust_until ? m->flick_until : m->thrust_until;
        ms_sum(m, now_ms, MS_CAM_WINDOW_MS, since, &sx, &sy);
        const float k = c.sens * (float)MS_STICK / (MS_CAM_WINDOW_MS * 2.0f);
        o.rx = ms_i32(sx * k);
        o.ry = ms_i32(-sy * k);
    }
    // RMB + LMB together: the shield (R) drops for the swing, ZL keeps the target; R returns once LMB is up.
    if (c.combat && (b.lmb || now_ms < m->flick_until)) o.r = false;
    return o;
}
