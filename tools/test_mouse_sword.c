#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include "hle/mouse_sword.h"

static MouseOut step(MouseSword *m, MouseBtns b, uint64_t t) {
    MouseCfg c = {true, true, 1.0f};
    return mouse_sword_step(m, b, c, t);
}

// An LMB press at t: the stick rests (no deflection, camera off) and the flick deflects MS_NEUTRAL_MS later.
// Returns the output of the first flick step.
static MouseOut flick_at(MouseSword *m, uint64_t t) {
    MouseOut o = step(m, (MouseBtns){.lmb = true}, t);
    assert(o.rx == 0 && o.ry == 0 && o.no_cam);
    return step(m, (MouseBtns){.lmb = true}, t + MS_NEUTRAL_MS);
}

static void near(int32_t got, int32_t want) { assert(got >= want - 1 && got <= want + 1); }

int main(void) {
    const MouseBtns none = {0};
    const MouseBtns lmb = {.lmb = true};
    const MouseBtns mmb = {.mmb = true};
    const MouseBtns rmb = {.rmb = true};
    const MouseBtns aim = {.aim = true};
    const MouseBtns aim_lmb = {.aim = true, .lmb = true};
    MouseOut o;

    // Camera: the last MS_CAM_WINDOW_MS of motion is a velocity, 2 px/ms is full deflection.
    {
        MouseSword m = {0};
        mouse_sword_motion(&m, 100, 0, 0);
        o = step(&m, none, 10);
        assert(o.rx == 32767 && o.ry == 0 && !o.no_cam);
        o = step(&m, none, 200);
        assert(o.rx == 0);
    }
    {
        MouseSword m = {0};
        mouse_sword_motion(&m, 0, -100, 0);  // mouse up = stick up
        o = step(&m, none, 10);
        assert(o.ry == 32767 && o.rx == 0);
    }
    {
        // Brief said motion(50,0) -> 16383 at sens 0.5, but the formula gives 8191 for 50 and 16383 for 100.
        MouseSword m = {0};
        MouseCfg c = {true, true, 0.5f};
        mouse_sword_motion(&m, 50, 0, 0);
        o = mouse_sword_step(&m, none, c, 10);
        near(o.rx, 8191);
        MouseSword n = {0};
        mouse_sword_motion(&n, 100, 0, 0);
        o = mouse_sword_step(&n, none, c, 10);
        near(o.rx, 16383);
    }
    {
        MouseSword m = {0};
        MouseCfg c = {false, true, 1.0f};
        mouse_sword_motion(&m, 100, 100, 0);
        o = mouse_sword_step(&m, none, c, 10);
        assert(o.rx == 0 && o.ry == 0);
    }

    // Slash: LMB press snaps the last MS_SLASH_WINDOW_MS of motion to 8 directions. The stick rests MS_NEUTRAL_MS
    // first, then the flick holds MS_FLICK_MS.
    {
        MouseSword m = {0};
        mouse_sword_motion(&m, 80, 0, 0);
        o = flick_at(&m, 50);
        assert(o.rx == 32767 && o.ry == 0 && o.no_cam);
        o = step(&m, lmb, 50 + MS_NEUTRAL_MS + MS_FLICK_MS - 1);
        assert(o.no_cam);
        o = step(&m, lmb, 50 + MS_NEUTRAL_MS + MS_FLICK_MS + 1);  // still held: no second flick
        assert(o.no_cam && o.rx == 0);  // held: the live swing owns the stick, the camera stays out
        o = step(&m, lmb, 400);
        assert(o.no_cam && o.rx == 0 && o.ry == 0);
    }
    {
        MouseSword m = {0};
        mouse_sword_motion(&m, -80, 0, 0);
        o = flick_at(&m, 50);
        assert(o.rx == -32767 && o.ry == 0);
    }
    {
        MouseSword m = {0};
        mouse_sword_motion(&m, 0, 80, 0);
        o = flick_at(&m, 50);
        assert(o.rx == 0 && o.ry == -32767);
    }
    {
        MouseSword m = {0};
        mouse_sword_motion(&m, 70, -70, 0);
        o = flick_at(&m, 50);
        assert(o.rx == 23170 && o.ry == 23170);
    }

    // A camera turn just before the press does not carry into the swing: the stick rests first.
    {
        MouseSword m = {0};
        mouse_sword_motion(&m, 10, 0, 0);
        o = step(&m, none, 10);
        assert(o.rx > 0);  // the camera is turning right
        o = step(&m, lmb, 30);
        assert(o.rx == 0 && o.ry == 0 && o.no_cam);
        o = step(&m, lmb, 30 + MS_NEUTRAL_MS - 1);
        assert(o.rx == 0 && o.no_cam);
        o = step(&m, lmb, 30 + MS_NEUTRAL_MS);
        assert(o.rx == 32767 && o.ry == 0 && o.no_cam);
    }

    // Click with no motion: vertical by default, then the last direction.
    {
        MouseSword m = {0};
        o = flick_at(&m, 50);
        assert(o.ry == 32767 && o.rx == 0 && o.no_cam);
    }
    {
        MouseSword m = {0};
        mouse_sword_motion(&m, 80, 0, 0);
        o = flick_at(&m, 50);
        assert(o.rx == 32767);
        o = step(&m, none, 200);
        o = flick_at(&m, 500);  // no motion in the window: reuse right
        assert(o.rx == 32767 && o.ry == 0 && o.no_cam);
    }

    // combat off: the buttons do nothing.
    {
        MouseSword m = {0};
        MouseCfg c = {true, false, 1.0f};
        MouseBtns all = {true, true, true, true};
        mouse_sword_motion(&m, 80, 0, 0);
        o = mouse_sword_step(&m, all, c, 10);
        assert(!o.rstick_click && !o.zl && !o.r && !o.use_item && !o.no_cam);
        near(o.rx, 26214);  // only the camera: 80 px / 50 ms
    }

    // Thrust: one pulse per MMB press.
    {
        MouseSword m = {0};
        o = step(&m, mmb, 0);
        assert(o.rstick_click);
        o = step(&m, mmb, MS_THRUST_MS - 1);
        assert(o.rstick_click);
        o = step(&m, mmb, MS_THRUST_MS + 1);
        assert(!o.rstick_click);
        o = step(&m, none, MS_THRUST_MS + 5);
        assert(!o.rstick_click);
        o = step(&m, mmb, 500);
        assert(o.rstick_click);
    }

    // RMB: target + shield while held.
    {
        MouseSword m = {0};
        o = step(&m, rmb, 0);
        assert(o.zl && o.r);
        o = step(&m, none, 10);
        assert(!o.zl && !o.r);
    }

    // Aim (M4): the mouse is an analog stick, camera is off, LMB uses the item.
    {
        MouseSword m = {0};
        o = step(&m, aim, 0);
        mouse_sword_motion(&m, 150, 0, 0);
        o = step(&m, aim, 5);
        near(o.rx, 16383);
        assert(o.ry == 0 && o.no_cam);
        mouse_sword_motion(&m, 200, 0, 6);
        mouse_sword_motion(&m, 200, 0, 6);
        mouse_sword_motion(&m, 0, -200, 6);
        mouse_sword_motion(&m, 0, -200, 6);
        mouse_sword_motion(&m, 0, -200, 6);
        o = step(&m, aim, 7);
        assert(o.rx > 0 && o.ry > 0);
        assert((int64_t)o.rx * o.rx + (int64_t)o.ry * o.ry <= (int64_t)32768 * 32768);
        o = step(&m, none, 10);  // released: back to the camera, nothing left over
        assert(o.rx == 0 && o.ry == 0 && !o.no_cam);
    }
    {
        MouseSword m = {0};
        o = step(&m, aim, 0);
        mouse_sword_motion(&m, 10000, 0, 0);  // counts as MS_MAX_DELTA
        o = step(&m, aim, 5);
        near(o.rx, 21844);
    }
    {
        MouseSword m = {0};
        o = step(&m, aim, 0);
        o = step(&m, aim_lmb, 10);
        assert(o.use_item && o.rx == 0 && o.ry == 0 && o.no_cam);
        o = step(&m, aim, 20);
        assert(!o.use_item);
    }

    // Reset: the remembered direction and any swing in flight are gone.
    {
        MouseSword m = {0};
        mouse_sword_motion(&m, 80, 0, 0);
        o = flick_at(&m, 50);
        assert(o.rx == 32767);
        mouse_sword_reset(&m);
        o = step(&m, none, 60);
        assert(!o.no_cam && o.rx == 0 && o.ry == 0);
        o = flick_at(&m, 1000);
        assert(o.ry == 32767 && o.rx == 0);
    }

    // A 1 kHz mouse (1 px/ms for 200 ms): the ring must hold every window, camera and slash alike.
    {
        MouseSword m = {0};
        for (uint64_t t = 0; t < 200; t++) mouse_sword_motion(&m, 1, 0, t);
        o = step(&m, none, 199);
        near(o.rx, 16383);  // 50 px in the 50 ms window
        o = flick_at(&m, 199);  // 100 px in the 100 ms window: right
        assert(o.rx == 32767 && o.ry == 0 && o.no_cam);
    }

    // A NaN or infinite sens (a bad ini) must not reach the int cast or poison the aim position.
    {
        const float bad[2] = {NAN, INFINITY};
        for (int i = 0; i < 2; i++) {
            MouseCfg c = {true, true, bad[i]};
            MouseSword m = {0};
            o = mouse_sword_step(&m, none, c, 0);  // no motion
            assert(o.rx == 0 && o.ry == 0);
            mouse_sword_motion(&m, 100, -100, 1);
            o = mouse_sword_step(&m, none, c, 2);  // camera
            assert(o.rx >= -32767 && o.rx <= 32767 && o.ry >= -32767 && o.ry <= 32767);
            o = mouse_sword_step(&m, aim, c, 3);  // aim, no motion
            assert(o.rx == 0 && o.ry == 0);
            mouse_sword_motion(&m, 150, 150, 4);
            o = mouse_sword_step(&m, aim, c, 5);  // aim with motion
            assert(o.rx >= -32767 && o.rx <= 32767 && o.ry >= -32767 && o.ry <= 32767);
            o = mouse_sword_step(&m, none, c, 6);  // released: recovers
            assert(o.rx == 0 && o.ry == 0 && !o.no_cam);
            MouseCfg ok = {true, true, 1.0f};
            o = mouse_sword_step(&m, aim, ok, 7);
            mouse_sword_motion(&m, 150, 0, 7);
            o = mouse_sword_step(&m, aim, ok, 8);
            near(o.rx, 16383);  // aim works again with a sane sens
        }
    }

    // After a flick or thrust the camera leaves out the motion made until it ended: no lurch, later motion counts.
    {
        MouseSword m = {0};
        mouse_sword_motion(&m, 80, 0, 40);
        o = flick_at(&m, 50);  // flick ends at end
        const uint64_t end = 50 + MS_NEUTRAL_MS + MS_FLICK_MS;
        mouse_sword_motion(&m, 60, 0, end - 10);  // follow-through inside the flick
        o = step(&m, none, end + 1);
        assert(!o.no_cam && o.rx == 0 && o.ry == 0);
        mouse_sword_motion(&m, 100, 0, end + 5);
        o = step(&m, none, end + 10);
        assert(o.rx == 32767);
    }
    {
        MouseSword m = {0};
        o = step(&m, mmb, 0);  // thrust until MS_THRUST_MS
        mouse_sword_motion(&m, 100, 0, MS_THRUST_MS - 10);
        o = step(&m, none, MS_THRUST_MS + 1);
        assert(o.rx == 0);
    }

    // The camera floor: a deflection shorter than MS_CAM_FLOOR scales up along its own direction (the mouse's when the
    // stick is centred). Longer ones, and a centred stick with no mouse, pass unchanged.
    {
        int32_t x, y;
        x = 1000, y = 0;
        ms_camera_floor(&x, &y, 1, 0);
        assert(x == MS_CAM_FLOOR && y == 0);
        x = -1000, y = 0;  // the mouse pulls the other way: the stick keeps its own direction
        ms_camera_floor(&x, &y, 5, 0);
        assert(x == -MS_CAM_FLOOR && y == 0);
        x = 0, y = 0;  // centred: the mouse's direction
        ms_camera_floor(&x, &y, 0, -3);
        assert(x == 0 && y == -MS_CAM_FLOOR);
        x = 1000, y = 1000;
        ms_camera_floor(&x, &y, 0, 0);
        near(x, 5657);
        near(y, 5657);
        x = -3000, y = 4000;  // length 5000: scaled by 1.6
        ms_camera_floor(&x, &y, 0, 0);
        near(x, -4800);
        near(y, 6400);
        x = 30000, y = 0;
        ms_camera_floor(&x, &y, 1, 0);
        assert(x == 30000 && y == 0);
        x = 0, y = 0;
        ms_camera_floor(&x, &y, 0, 0);
        assert(x == 0 && y == 0);
    }

    // Phase 2: Canonical 8-direction resolver + ms_dir_vec + ms_snap.
    {
        struct { float sx, sy; SwordDir dir; int32_t vx, vy; } cases[] = {
            {  0.0f,   0.0f, SWORD_DIR_NONE,        0,  0 },
            {  0.0f, -20.0f, SWORD_DIR_UP,          0,  1 },
            { 20.0f, -20.0f, SWORD_DIR_UP_RIGHT,    1,  1 },
            { 20.0f,   0.0f, SWORD_DIR_RIGHT,       1,  0 },
            { 20.0f,  20.0f, SWORD_DIR_DOWN_RIGHT,  1, -1 },
            {  0.0f,  20.0f, SWORD_DIR_DOWN,        0, -1 },
            {-20.0f,  20.0f, SWORD_DIR_DOWN_LEFT,  -1, -1 },
            {-20.0f,   0.0f, SWORD_DIR_LEFT,       -1,  0 },
            {-20.0f, -20.0f, SWORD_DIR_UP_LEFT,    -1,  1 },
        };
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            SwordDir d = ms_resolve_dir(cases[i].sx, cases[i].sy, MS_DEFAULT_DEADZONE, MS_DEFAULT_DIAG_SNAP);
            assert(d == cases[i].dir);
            int32_t vx = 99, vy = 99;
            ms_dir_vec(d, &vx, &vy);
            assert(vx == cases[i].vx && vy == cases[i].vy);
            int32_t sx = 99, sy = 99;
            ms_snap(cases[i].sx, cases[i].sy, &sx, &sy);
            assert(sx == cases[i].vx && sy == cases[i].vy);
        }
    }

    // Phase 2: Custom deadzone_px & diag_snap + sanitization of NaN/negative/huge values.
    {
        assert(ms_resolve_dir(8.0f, 0.0f, 12.0f, MS_DEFAULT_DIAG_SNAP) == SWORD_DIR_NONE);
        assert(ms_resolve_dir(15.0f, 0.0f, 12.0f, MS_DEFAULT_DIAG_SNAP) == SWORD_DIR_RIGHT);
        assert(ms_resolve_dir(100.0f, -50.0f, 0.0f, MS_DEFAULT_DIAG_SNAP) == SWORD_DIR_UP_RIGHT);
        assert(ms_resolve_dir(100.0f, -50.0f, 0.0f, 0.65f) == SWORD_DIR_RIGHT);
        assert(ms_resolve_dir(100.0f, -80.0f, 0.0f, 0.65f) == SWORD_DIR_UP_RIGHT);

        // Sanitization inside ms_resolve_dir.
        assert(ms_resolve_dir(1.0f, 0.0f, -5.0f, -1.0f) == SWORD_DIR_RIGHT);
        assert(ms_resolve_dir(1.0f, 0.0f, NAN, NAN) == SWORD_DIR_RIGHT);
        assert(ms_resolve_dir(NAN, 0.0f, 4.0f, 0.4142f) == SWORD_DIR_NONE);
        assert(ms_resolve_dir(100.0f, -15.0f, 0.0f, 0.05f) == SWORD_DIR_RIGHT);    // clamped to 0.25f
        assert(ms_resolve_dir(100.0f, -25.0f, 0.0f, 0.05f) == SWORD_DIR_RIGHT); // 25 <= 0.25*100
        assert(ms_resolve_dir(100.0f, -80.0f, 0.0f, 5.0f) == SWORD_DIR_RIGHT);     // clamped to 0.80f
        assert(ms_resolve_dir(100.0f, -90.0f, 0.0f, 5.0f) == SWORD_DIR_UP_RIGHT);  // 90 > 0.80*100

        // End-to-end via mouse_sword_step: custom deadzone_px (12 px) and diag_snap (0.65).
        MouseSword m = {0};
        MouseCfg cfg = {true, true, 1.0f, 12.0f, 0.65f, false};
        mouse_sword_motion(&m, 0.0f, -20.0f, 0);  // establish UP
        o = mouse_sword_step(&m, lmb, cfg, 10);
        assert(o.rx == 0 && o.ry == 0 && o.no_cam);
        o = mouse_sword_step(&m, lmb, cfg, 10 + MS_NEUTRAL_MS);
        assert(o.rx == 0 && o.ry == MS_STICK);
        uint64_t after1 = 10 + MS_NEUTRAL_MS + MS_FLICK_MS + 10;
        o = mouse_sword_step(&m, none, cfg, after1);

        // 8 px right is below 12 px deadzone -> reuses UP.
        mouse_sword_motion(&m, 8.0f, 0.0f, after1 + 5);
        o = mouse_sword_step(&m, lmb, cfg, after1 + 10);
        o = mouse_sword_step(&m, lmb, cfg, after1 + 10 + MS_NEUTRAL_MS);
        assert(o.rx == 0 && o.ry == MS_STICK);
        uint64_t after2 = after1 + 10 + MS_NEUTRAL_MS + MS_FLICK_MS + 10;
        o = mouse_sword_step(&m, none, cfg, after2);

        // (100, -50) with diag_snap 0.65 -> RIGHT (not UP_RIGHT).
        mouse_sword_motion(&m, 100.0f, -50.0f, after2 + 5);
        o = mouse_sword_step(&m, lmb, cfg, after2 + 10);
        o = mouse_sword_step(&m, lmb, cfg, after2 + 10 + MS_NEUTRAL_MS);
        assert(o.rx == MS_STICK && o.ry == 0);
        uint64_t after3 = after2 + 10 + MS_NEUTRAL_MS + MS_FLICK_MS + 10;
        o = mouse_sword_step(&m, none, cfg, after3);

        // (100, -80) with diag_snap 0.65 -> UP_RIGHT.
        mouse_sword_motion(&m, 100.0f, -80.0f, after3 + 5);
        o = mouse_sword_step(&m, lmb, cfg, after3 + 10);
        o = mouse_sword_step(&m, lmb, cfg, after3 + 10 + MS_NEUTRAL_MS);
        assert(o.rx == MS_DIAG && o.ry == MS_DIAG);

        // Sanitization inside mouse_sword_step: huge deadzone clamps to 32, NaN/neg falls back to 4/0.4142.
        MouseSword n = {0};
        MouseCfg huge_dz = {true, true, 1.0f, 200.0f, 5.0f, false};
        mouse_sword_motion(&n, 20.0f, 0.0f, 0);  // < 32 px -> ignored, defaults to UP
        o = mouse_sword_step(&n, lmb, huge_dz, 10);
        o = mouse_sword_step(&n, lmb, huge_dz, 10 + MS_NEUTRAL_MS);
        assert(o.rx == 0 && o.ry == MS_STICK);
        uint64_t t_huge = 10 + MS_NEUTRAL_MS + MS_FLICK_MS + 10;
        o = mouse_sword_step(&n, none, huge_dz, t_huge);
        mouse_sword_motion(&n, 70.0f, 0.0f, t_huge + 5);  // >= 32 px -> RIGHT
        o = mouse_sword_step(&n, lmb, huge_dz, t_huge + 10);
        o = mouse_sword_step(&n, lmb, huge_dz, t_huge + 10 + MS_NEUTRAL_MS);
        assert(o.rx == MS_STICK && o.ry == 0);

        MouseSword p = {0};
        MouseCfg bad_cfg = {true, true, 1.0f, NAN, -1.0f, false};
        mouse_sword_motion(&p, 3.0f, 0.0f, 0);  // < 4 px default -> UP
        o = mouse_sword_step(&p, lmb, bad_cfg, 10);
        o = mouse_sword_step(&p, lmb, bad_cfg, 10 + MS_NEUTRAL_MS);
        assert(o.rx == 0 && o.ry == MS_STICK);
    }

    // Phase 3: Mid-flick LMB buffering + expiry.
    {
        MouseSword m = {0};
        mouse_sword_motion(&m, 80.0f, 0.0f, 0);
        o = flick_at(&m, 60);  // flick 1 (RIGHT): rest [60..93), flick [93..163)
        assert(o.rx == MS_STICK && o.ry == 0 && o.no_cam);
        o = step(&m, none, 105);
        assert(o.rx == MS_STICK && o.ry == 0 && o.no_cam);

        // Press LMB mid-flick at t=110 (past 100 ms from t=0) with UP motion: flick 1 continues, UP is buffered.
        mouse_sword_motion(&m, 0.0f, -80.0f, 109);
        o = step(&m, lmb, 110);
        assert(o.rx == MS_STICK && o.ry == 0 && o.no_cam);
        const uint64_t f2_start = 60 + MS_NEUTRAL_MS + MS_FLICK_MS;  // 163
        o = step(&m, none, f2_start - 1);  // t=162: still flick 1
        assert(o.rx == MS_STICK && o.ry == 0 && o.no_cam);

        // At t=163 flick 1 ends and buffered flick 2 starts with MS_NEUTRAL_MS rest.
        o = step(&m, none, f2_start);
        assert(o.rx == 0 && o.ry == 0 && o.no_cam);
        o = step(&m, none, f2_start + MS_NEUTRAL_MS - 1);
        assert(o.rx == 0 && o.ry == 0 && o.no_cam);
        o = step(&m, none, f2_start + MS_NEUTRAL_MS);
        assert(o.rx == 0 && o.ry == MS_STICK && o.no_cam);
        o = step(&m, none, f2_start + MS_NEUTRAL_MS + MS_FLICK_MS);
        assert(!o.no_cam && o.rx == 0 && o.ry == 0);

        // Expired buffer is discarded.
        MouseSword e = {0};
        mouse_sword_motion(&e, 80.0f, 0.0f, 0);
        o = step(&e, lmb, 0);  // flick 1 ends at 103
        o = step(&e, none, 10);
        mouse_sword_motion(&e, 0.0f, -80.0f, 14);
        o = step(&e, lmb, 15);  // buffered until 15 + MS_BUFFER_WINDOW_MS = 195
        o = step(&e, none, 15 + MS_BUFFER_WINDOW_MS + 1);
        assert(!o.no_cam && o.rx == 0 && o.ry == 0);
    }

    // Phase 3: MMB thrust cancels resting flick and queued slash.
    {
        MouseSword m = {0};
        mouse_sword_motion(&m, 80.0f, 0.0f, 0);
        o = step(&m, lmb, 0);  // resting until MS_NEUTRAL_MS (33)
        assert(o.rx == 0 && o.no_cam);
        o = step(&m, mmb, 10);  // cancels resting flick
        assert(o.rstick_click && !o.no_cam && o.rx == 0);
        o = step(&m, none, MS_NEUTRAL_MS);
        assert(!o.no_cam && o.rx == 0 && o.ry == 0);

        MouseSword q = {0};
        mouse_sword_motion(&q, 80.0f, 0.0f, 0);
        o = flick_at(&q, 0);  // deflecting [33..103)
        o = step(&q, none, 40);
        mouse_sword_motion(&q, 0.0f, -80.0f, 45);
        o = step(&q, lmb, 50);  // buffers flick 2
        o = step(&q, mmb, 60);  // cancels queued flick 2
        assert(o.rstick_click);
        o = step(&q, none, MS_NEUTRAL_MS + MS_FLICK_MS);  // t=103: flick 1 done, flick 2 cancelled
        assert(!o.no_cam && o.rx == 0 && o.ry == 0);
    }

    // Phase 4: RMB shield bash pulse (lstick_click), cooldown, rmb_bash=false, and aim suppression.
    {
        MouseSword m = {0};
        MouseCfg bash_on = {true, true, 1.0f, 4.0f, 0.4142f, true};
        o = mouse_sword_step(&m, rmb, bash_on, 100);
        assert(o.zl && o.r && o.lstick_click);
        o = mouse_sword_step(&m, rmb, bash_on, 100 + MS_BASH_MS - 1);
        assert(o.zl && o.r && o.lstick_click);
        o = mouse_sword_step(&m, rmb, bash_on, 100 + MS_BASH_MS);
        assert(o.zl && o.r && !o.lstick_click);

        // Cooldown blocks re-trigger before 100 + MS_BASH_COOLDOWN_MS.
        o = mouse_sword_step(&m, none, bash_on, 170);
        assert(!o.zl && !o.r && !o.lstick_click);
        o = mouse_sword_step(&m, rmb, bash_on, 200);
        assert(o.zl && o.r && !o.lstick_click);

        // Cooldown elapsed: fresh RMB press triggers bash again.
        o = mouse_sword_step(&m, none, bash_on, 250);
        o = mouse_sword_step(&m, rmb, bash_on, 100 + MS_BASH_COOLDOWN_MS);
        assert(o.zl && o.r && o.lstick_click);

        // rmb_bash = false: never pulses lstick_click.
        MouseSword off = {0};
        MouseCfg bash_off = {true, true, 1.0f, 4.0f, 0.4142f, false};
        o = mouse_sword_step(&off, rmb, bash_off, 100);
        assert(o.zl && o.r && !o.lstick_click);

        // Aiming suppresses bash pulse even with rmb_bash = true.
        MouseSword aim_m = {0};
        MouseBtns aim_rmb = {.aim = true, .rmb = true};
        o = mouse_sword_step(&aim_m, aim_rmb, bash_on, 100);
        assert(o.zl && o.r && !o.lstick_click && o.no_cam);
    }
    // Live swing: LMB held, the mouse keeps steering the stick after the press flick (8 directions).
    {
        MouseSword m = {0};
        MouseCfg cfg = {true, true, 1.0f, 4.0f, 0.4142f, false};
        MouseBtns lmb = {.lmb = true};
        uint64_t t = 1000;
        mouse_sword_step(&m, lmb, cfg, t);  // press, no motion: default vertical flick
        t += MS_NEUTRAL_MS + MS_FLICK_MS + 1;
        mouse_sword_motion(&m, 20, 0, t);  // right
        o = mouse_sword_step(&m, lmb, cfg, t);
        assert(o.no_cam && o.rx == MS_STICK && o.ry == 0);
        t += MS_CAM_WINDOW_MS + 1;  // motion stopped: stick rests, camera still out
        o = mouse_sword_step(&m, lmb, cfg, t);
        assert(o.no_cam && o.rx == 0 && o.ry == 0);
        mouse_sword_motion(&m, -20, 0, t);  // reversal rests at centre first
        o = mouse_sword_step(&m, lmb, cfg, t);
        assert(o.rx == 0 && o.ry == 0);
        t += MS_NEUTRAL_MS;
        o = mouse_sword_step(&m, lmb, cfg, t);
        assert(o.rx == -MS_STICK && o.ry == 0);
        mouse_sword_motion(&m, 0, -20, t + 1);  // diagonal up-left
        mouse_sword_motion(&m, -20, 0, t + 1);
        o = mouse_sword_step(&m, lmb, cfg, t + 1);
        assert(o.rx <= 0 && o.ry >= 0);
        MouseBtns none2 = {0};
        o = mouse_sword_step(&m, none2, cfg, t + 2);  // released: camera drives again
        assert(!o.no_cam);
    }
    // RMB + LMB together: ZL stays, R (shield) drops while the swing is on, returns after LMB is released.
    {
        MouseSword m = {0};
        MouseCfg cfg = {true, true, 1.0f, 4.0f, 0.4142f, false};
        MouseBtns both = {.lmb = true, .rmb = true}, rmb_only = {.rmb = true};
        o = mouse_sword_step(&m, rmb_only, cfg, 1000);
        assert(o.zl && o.r);
        o = mouse_sword_step(&m, both, cfg, 1010);
        assert(o.zl && !o.r);
        o = mouse_sword_step(&m, rmb_only, cfg, 1200);
        assert(o.zl && o.r);
    }
    return 0;
}
