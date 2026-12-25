// Two controllers as one player's pair of detached Joy-Con (runtime/hle/input.c, "Two Joy-Con"): each half shows up as a
// gamepad of its own (joycon2cpp makes one virtual DualShock 4 per Joy-Con), with its own gyro. The game
// gets what a Switch gives it: the JoyDual style, one merged button state and two six-axis sensors, so its own 1:1
// motion code runs. Pure math and tables: no game, no SDL calls (tools/test_dual_joycon.c).
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "gyro_bias.h"
#include "sixaxis_motion.h"

enum { DUAL_LEFT = 0, DUAL_RIGHT = 1 };
enum { NPAD_STYLE_FULLKEY = 1u << 0, NPAD_STYLE_JOYDUAL = 1u << 2 };
// NpadJoyDualState attributes: IsConnected, IsLeftConnected, IsRightConnected
enum { NPAD_DUAL_ATTRIBUTES = 1u << 0 | 1u << 2 | 1u << 4 };
// Native sensor handle: style index, player, device index (one byte each), as the vibration handles
#define DUAL_SENSOR_STYLE 5u
static inline uint32_t dual_sensor_handle(uint32_t player, int side) {
    return DUAL_SENSOR_STYLE | (player & 0xFF) << 8 | (uint32_t)side << 16;
}
static inline int dual_sensor_side(uint32_t h) { return (h & 0xFF) == DUAL_SENSOR_STYLE ? (int)(h >> 16 & 1) : -1; }

// Host buttons (SDL_GamepadButton bits, triggers at ltrigger / rtrigger) of the two halves -> those of one controller.
// A half only gives the buttons it has; its stick click may come as either stick's.
typedef struct { int south, east, west, north, back, start, lstick, rstick, lshoulder, rshoulder, up, down, left, right, ltrigger, rtrigger; } DualButtons;
static inline uint32_t dual_merge_buttons(const DualButtons *n, uint32_t l, uint32_t r) {
    const uint32_t lm = 1u << n->back | 1u << n->lshoulder | 1u << n->up | 1u << n->down | 1u << n->left | 1u << n->right | 1u << n->ltrigger;
    const uint32_t rm = 1u << n->south | 1u << n->east | 1u << n->west | 1u << n->north | 1u << n->start | 1u << n->rshoulder | 1u << n->rtrigger;
    const uint32_t click = 1u << n->lstick | 1u << n->rstick;
    return (l & lm) | (r & rm) | (l & click ? 1u << n->lstick : 0) | (r & click ? 1u << n->rstick : 0);
}
// A half has one stick, reported as the left or the right one: the one that is pushed.
static inline void dual_pick_stick(int32_t lx, int32_t ly, int32_t rx, int32_t ry, int32_t *x, int32_t *y) {
    const int64_t l = (int64_t)lx * lx + (int64_t)ly * ly, r = (int64_t)rx * rx + (int64_t)ry * ry;
    if (l >= r) *x = lx, *y = ly;
    else *x = rx, *y = ry;
}

typedef struct {
    float acc[3], vel[3], angle[3], q[4];  // g, rotations / s, rotations, body to world (Switch axes)
    uint64_t t;                            // last gyro sample, ns
    bool have_acc, levelled;
    float acc_raw_g[3];                    // SDL axes, for the bias tracker
    GyroBias bias;
    int64_t samples;
} DualSensor;

static inline void dual_sensor_reset(DualSensor *s) { memset(s, 0, sizeof *s), s->q[3] = 1; }

#define DUAL_LEVEL_GAIN 0.6f  // rad/s of correction per unit of tilt error: slow, a swing's own acceleration must not bend it

// acc_sdl: m/s^2, SDL axes
static inline void dual_sensor_accel(DualSensor *s, const SixAxisMap *m, const float acc_sdl[3]) {
    float v[3];
    sixaxis_map(m, acc_sdl, v);
    for (int i = 0; i < 3; i++) s->acc[i] = -v[i] / 9.80665f, s->acc_raw_g[i] = acc_sdl[i] / 9.80665f;
    s->have_acc = true;
}

// The tilt error (body axes, rad for small angles) between measured gravity and the orientation's, 0 while the pad is
// swung (then the accelerometer reads more than gravity).
static inline bool dual_tilt_error(const DualSensor *s, float e[3]) {
    const float n = sqrtf(s->acc[0] * s->acc[0] + s->acc[1] * s->acc[1] + s->acc[2] * s->acc[2]);
    if (!s->have_acc || !(n > 0.85f && n < 1.15f)) return false;
    float d[9];
    sixaxis_dir_from_q(s->q, d);
    const float up[3] = {-s->acc[0] / n, -s->acc[1] / n, -s->acc[2] / n}, est[3] = {d[2], d[5], d[8]};
    e[0] = up[1] * est[2] - up[2] * est[1];
    e[1] = up[2] * est[0] - up[0] * est[2];
    e[2] = up[0] * est[1] - up[1] * est[0];
    return true;
}

// gyro_sdl: rad/s, SDL axes; t: ns, the arrival time
static inline void dual_sensor_gyro(DualSensor *s, const SixAxisMap *m, const float gyro_sdl[3], uint64_t t) {
    float dt = s->t && t > s->t ? (float)((double)(t - s->t) * 1e-9) : 0;
    s->t = t;
    if (dt > 0.1f) dt = 0;  // (a stalled stream is not one long turn)
    float g[3], v[3], w[3], e[3];
    if (dt > 0) gyro_bias_update(&s->bias, gyro_sdl, s->have_acc ? s->acc_raw_g : NULL, dt);
    gyro_bias_apply(&s->bias, gyro_sdl, g);
    sixaxis_map(m, g, v);
    for (int i = 0; i < 3; i++) s->vel[i] = v[i] / (2 * (float)M_PI), s->angle[i] += s->vel[i] * dt, w[i] = s->vel[i];
    if (!s->levelled && dual_tilt_error(s, e)) {  // first gravity reading: level at once, heading stays 0
        for (int k = 0; k < 64 && dual_tilt_error(s, e); k++) {
            float d[9], step[3] = {e[0] / (float)M_PI, e[1] / (float)M_PI, e[2] / (float)M_PI};
            sixaxis_dir_from_q(s->q, d);
            const float n = sqrtf(s->acc[0] * s->acc[0] + s->acc[1] * s->acc[1] + s->acc[2] * s->acc[2]);
            // (upside down: no error direction, give it one)
            if (-(s->acc[0] * d[2] + s->acc[1] * d[5] + s->acc[2] * d[8]) / n < -0.99f) step[0] += 0.05f;
            sixaxis_integrate(s->q, step, 0.8f);
        }
        s->levelled = true;
    } else if (dual_tilt_error(s, e)) {
        for (int i = 0; i < 3; i++) w[i] += DUAL_LEVEL_GAIN * e[i] / (2 * (float)M_PI);
    }
    sixaxis_integrate(s->q, w, dt);
    s->samples++;
}
