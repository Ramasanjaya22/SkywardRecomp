"""Per-instruction replacements applied by gen.py (guest address -> function(gen, addr) returning C code).

Only SS HD's own sites: the frame controller (frame rate setting), the culling aspects (ultrawide) and the cheat
sites. HOOKS (site -> (instruction word, jump targets, what for): gen.py emits rt_hook, runtime/hle/hooks.c) is empty.
"""
import struct
from game_addresses import ADDRESS as A

PATCHES, HOOKS = {}, {}


# SS HD's frame controller (runtime/hle/framepace.c, the frame rate setting): `fdiv s0, s0, s1` is its 10-frame
# average in vsyncs (1.5 or more: present interval 2, a 1.0 timestep and a 33.33 ms period; else 1, 0.5, 16.67 - the
# same flags pick all three), and `str s0, [x8, #0xd38]` 0x64 on stores the timestep (1/30 s units) to FRAME_TIMESTEP;
# s0 then feeds the game's accumulator, so both get the setting's value; the period follows (_frame_period). Auto: the
# game's own values.
FRAME_CTRL_INTERVAL_SITE = A.FRAME_CTRL_INTERVAL_SITE


def _word(gen, a):
    return struct.unpack_from('<I', gen.nso.image, a - gen.base)[0]


def _frame_avg(gen, a):
    w = _word(gen, a)
    assert w == 0x1e211800, hex(w)  # fdiv s0, s0, s1
    return ('{ extern float rt_frame_interval_avg(float); float n, d; memcpy(&n, &c->v[0], 4); memcpy(&d, &c->v[1], 4); '
            'float f = rt_frame_interval_avg(n / d); c->v[0] = 0; memcpy(&c->v[0], &f, 4); }'
            f'  /* {a:#x}: fdiv s0, s0, s1 (frame controller average) */')


def _x8_page(gen, a):
    adrp = _word(gen, a)
    assert adrp & 0x9f00001f == 0x90000008, hex(adrp)  # adrp x8, FRAME_TIMESTEP's page
    off = ((adrp >> 5 & 0x7ffff) << 2 | adrp >> 29 & 3) << 12
    return (a & ~0xfff) + (off - (1 << 33) if off & 1 << 32 else off)


def _frame_timestep(gen, a):
    w = _word(gen, a)
    assert w == 0xbd0d3900, hex(w)  # str s0, [x8, #0xd38]
    assert _x8_page(gen, a - 0x10) + 0xd38 == A.FRAME_TIMESTEP
    return ('{ extern float rt_frame_timestep(float); float o; memcpy(&o, &c->v[0], 4); float f = rt_frame_timestep(o); '
            'c->v[0] = 0; memcpy(&c->v[0], &f, 4); memcpy((void *)(uintptr_t)(c->x[8] + 0xd38), &f, 4); }'
            f'  /* {a:#x}: str s0, [x8, #0xd38] (frame timestep) */')


# 0x88 on, `str s1, [x8, #0xd3c]` stores the period in ms (x8 reloaded by the same adrp 0x8 before): its readers add
# rate x period every frame, so it follows the timestep too
def _frame_period(gen, a):
    w = _word(gen, a)
    assert w == 0xbd0d3d01, hex(w)  # str s1, [x8, #0xd3c]
    assert _x8_page(gen, a - 0x8) + 0xd3c == A.FRAME_TIMESTEP + 4
    return ('{ extern float rt_frame_period(float); float o; memcpy(&o, &c->v[1], 4); float f = rt_frame_period(o); '
            'c->v[1] = 0; memcpy(&c->v[1], &f, 4); memcpy((void *)(uintptr_t)(c->x[8] + 0xd3c), &f, 4); }'
            f'  /* {a:#x}: str s1, [x8, #0xd3c] (frame period) */')


if FRAME_CTRL_INTERVAL_SITE:  # (0: a version without the site - the setting stays Auto, framepace.c)
    PATCHES[FRAME_CTRL_INTERVAL_SITE] = _frame_avg
    PATCHES[FRAME_CTRL_INTERVAL_SITE + 0x64] = _frame_timestep
    PATCHES[FRAME_CTRL_INTERVAL_SITE + 0x88] = _frame_period


# SS HD's g3d scene gather culls against its own frustum: `ldr s10, [x8, #0x1c4]` loads the current g3d camera's
# projection aspect (CameraData +0xb0, set to the camera's width / height on its perspective path), and
# tan(fovy / 2) x near x s10 becomes the frustum's right edge (left = -right) for FRUSTUM::Set; s10 has no other use.
# The host draws the 3D view wider than 16:9 by scaling clip x (exec.c wide_k), so the game's 16:9 frustum culled
# objects in the side bands while they were on screen. The frustum widens by the same factor; the projection, which
# reads the same camera field elsewhere, stays 16:9.
G3D_CULL_ASPECT_SITE = A.G3D_CULL_ASPECT_SITE


def _g3d_cull_aspect(gen, a):
    w = _word(gen, a)
    assert w == 0xbd41c50a, hex(w)  # ldr s10, [x8, #0x1c4]
    return ('{ extern float rt_g3d_cull_aspect(float); float o; memcpy(&o, (const void *)(uintptr_t)(c->x[8] + 0x1c4), 4); '
            'float f = rt_g3d_cull_aspect(o); c->v[10] = 0; memcpy(&c->v[10], &f, 4); }'
            f'  /* {a:#x}: ldr s10, [x8, #0x1c4] (culling frustum aspect) */')


if G3D_CULL_ASPECT_SITE:
    PATCHES[G3D_CULL_ASPECT_SITE] = _g3d_cull_aspect


# The camera's own frustum (camera +0xf0, FRUSTUM::Set from the camera update) is a second, separate cull: actors test
# their world box against its box and planes (1.0.1 0x7000df58d4, from the actor draw gate; doors use it) and are not
# drawn when it says outside. Its right edge is tan(fovy / 2) x near x s10, with s10 = viewport width / height
# (`fdiv s10, s1, s2`; s10 has no other use). At 16:9 a door turning into an ultrawide side band was skipped while on
# screen. Widened like the g3d frustum; the projection is built elsewhere and stays 16:9.
ACTOR_CULL_ASPECT_SITE = A.ACTOR_CULL_ASPECT_SITE


def _actor_cull_aspect(gen, a):
    w = _word(gen, a)
    assert w == 0x1e22182a, hex(w)  # fdiv s10, s1, s2
    return ('{ extern float rt_actor_cull_aspect(float); float n, d; memcpy(&n, &c->v[1], 4); memcpy(&d, &c->v[2], 4); '
            'float f = rt_actor_cull_aspect(n / d); c->v[10] = 0; memcpy(&c->v[10], &f, 4); }'
            f'  /* {a:#x}: fdiv s10, s1, s2 (camera culling frustum aspect) */')


if ACTOR_CULL_ASPECT_SITE:
    PATCHES[ACTOR_CULL_ASPECT_SITE] = _actor_cull_aspect


# Issue #56 (crash entering the Bazaar): the shared actor method at vtable slot 8 walks its listener list
# (sentinel at +0xd8, head at +0x100, node stride via +0x28, listener+arg pair at +0x10) and calls each
# listener's slot 10 with no null check. The reporter's log faults on `ldr x8, [x0]` with x0 (the listener
# loaded from a node) all zeros while the node register still pointed at a mapped node on the scene change:
# either a listener was unlinked and zeroed behind the walk, or the walk reached a node linked before its
# listener was set. A null listener is not notified on Switch either way (nothing to call), so the loop body
# skips a null listener, and a null node or next pointer ends the walk at the sentinel. With a valid listener
# every replacement loads and calls exactly what the original instruction did, return address included.
NOTIFY_NULL_LISTENER_SITE = A.NOTIFY_NULL_LISTENER_SITE


def _notify_load_pair(gen, a):
    w = _word(gen, a)
    assert w == 0xa94106a0, hex(w)  # ldp x0, x1, [x21, #0x10]
    return ('{ uint64_t lo = 0, hi = 0; if (c->x[21]) { memcpy(&lo, (const void *)(uintptr_t)(c->x[21] + 16), 8); '
            'memcpy(&hi, (const void *)(uintptr_t)(c->x[21] + 24), 8); } c->x[0] = lo; c->x[1] = hi; }'
            f'  /* {a:#x}: ldp x0, x1, [x21, #0x10] (issue #56: a null node reads as a null listener) */')


def _notify_load_vtable(gen, a):
    w = _word(gen, a)
    assert w == 0xf9400008, hex(w)  # ldr x8, [x0]
    return ('{ c->x[8] = 0; if (c->x[0]) memcpy(&c->x[8], (const void *)(uintptr_t)c->x[0], 8); }'
            f'  /* {a:#x}: ldr x8, [x0] (issue #56: no vtable load for a null listener) */')


def _notify_load_slot(gen, a):
    w = _word(gen, a)
    assert w == 0xf9402908, hex(w)  # ldr x8, [x8, #0x50]
    return ('{ if (c->x[0]) memcpy(&c->x[8], (const void *)(uintptr_t)(c->x[8] + 0x50), 8); else c->x[8] = 0; }'
            f'  /* {a:#x}: ldr x8, [x8, #0x50] (issue #56: no slot load for a null listener) */')


def _notify_call(gen, a):
    w = _word(gen, a)
    assert w == 0xd63f0100, hex(w)  # blr x8
    return ('{ extern void rt_skip_null_listener(void); if (c->x[0]) { c->pc = c->x[8]; c->x[30] = '
            f'{a + 4:#x}ull; rt_dispatch(c); }} else rt_skip_null_listener(); }}'
            f'  /* {a:#x}: blr x8 (issue #56: a null listener is skipped, not called) */')


def _notify_next(gen, a):
    w = _word(gen, a)
    assert w == 0xf94016b5, hex(w)  # ldr x21, [x21, #0x28]
    return ('{ uint64_t n = 0; if (c->x[21]) memcpy(&n, (const void *)(uintptr_t)(c->x[21] + 0x28), 8); '
            'c->x[21] = n ? n : c->x[20]; }'
            f'  /* {a:#x}: ldr x21, [x21, #0x28] (issue #56: a null next ends the walk at the sentinel) */')


if NOTIFY_NULL_LISTENER_SITE:
    PATCHES[NOTIFY_NULL_LISTENER_SITE] = _notify_load_pair
    PATCHES[NOTIFY_NULL_LISTENER_SITE + 4] = _notify_load_vtable
    PATCHES[NOTIFY_NULL_LISTENER_SITE + 8] = _notify_load_slot
    PATCHES[NOTIFY_NULL_LISTENER_SITE + 12] = _notify_call
    PATCHES[NOTIFY_NULL_LISTENER_SITE + 16] = _notify_next


# Skyward Sword HD cheats (runtime/ui/cheats.mm, Issue #23): the community Switch sites whose original words are
# verified in both supported builds. A site keeps the game's own instruction when its setting is off, so the menu
# toggles it live; the opcode assert stops the lift instead of changing another instruction on a shifted build.
SS_INVINCIBLE_SITE = A.SS_INVINCIBLE_SITE
SS_MOVE_SPEED_SITE = A.SS_MOVE_SPEED_SITE
SS_RUN_SPEED_SITE = A.SS_RUN_SPEED_SITE
SS_BEETLE_TIME_SITE = A.SS_BEETLE_TIME_SITE
SS_HIT_RANGE_SITE = A.SS_HIT_RANGE_SITE
SS_GAME_SPEED_SITE = A.SS_GAME_SPEED_SITE


def _ss_invincible(gen, a):
    w = _word(gen, a)
    assert w == 0xd10583ff, hex(w)  # sub sp, sp, #0x160 (the damage function's entry)
    return ('{ extern int rt_ss_invincible(void); if (rt_ss_invincible()) return; c->sp -= 0x160; }'
            f'  /* {a:#x}: sub sp, sp, #0x160 (invincibility: the function is skipped) */')


def _ss_move_speed(gen, a):
    w = _word(gen, a)
    assert w == 0x1e2e100f, hex(w)  # fmov s15, #1.0
    return ('{ extern float rt_ss_move_speed(void); float f = rt_ss_move_speed(); c->v[15] = 0; '
            'memcpy(&c->v[15], &f, 4); }'
            f'  /* {a:#x}: fmov s15, #1.0 (walk speed) */')


def _ss_run_speed(gen, a):
    w = _word(gen, a)
    assert w == 0x1e2e1000, hex(w)  # fmov s0, #1.0
    return ('{ extern float rt_ss_run_speed(void); float f = rt_ss_run_speed(); c->v[0] = 0; '
            'memcpy(&c->v[0], &f, 4); }'
            f'  /* {a:#x}: fmov s0, #1.0 (sprint speed) */')


def _ss_beetle_time(gen, a):
    w = _word(gen, a)
    assert w == 0x4b090108, hex(w)  # sub w8, w8, w9 (the Beetle's flight timer)
    return ('{ extern int rt_ss_beetle(void); c->x[8] = rt_ss_beetle() ? 0x360u '
            ': (uint32_t)((uint32_t)c->x[8] - (uint32_t)c->x[9]); }'
            f'  /* {a:#x}: sub w8, w8, w9 (Beetle timer) */')


if SS_INVINCIBLE_SITE:
    PATCHES[SS_INVINCIBLE_SITE] = _ss_invincible
if SS_MOVE_SPEED_SITE:
    PATCHES[SS_MOVE_SPEED_SITE] = _ss_move_speed
if SS_RUN_SPEED_SITE:
    PATCHES[SS_RUN_SPEED_SITE] = _ss_run_speed
def _ss_hit_range(gen, a):
    w = _word(gen, a)
    assert w == 0x1e2e1001, hex(w)  # fmov s1, #1.0 (the community off word)
    return ('{ extern int rt_ss_hit_range(void); float one = 1.0f; '
            'if (rt_ss_hit_range()) { c->v[2] = 0; memcpy(&c->v[2], &one, 4); } '
            'else { c->v[1] = 0; memcpy(&c->v[1], &one, 4); } }'
            f'  /* {a:#x}: fmov s1, #1.0 (hit range: community on/off word) */')


def _ss_game_speed(gen, a):
    w = _word(gen, a)
    assert w == 0x1e2c1000, hex(w)  # fmov s0, #0.5 (the community normal word)
    return ('{ extern float rt_ss_game_speed(void); float f = rt_ss_game_speed(); c->v[0] = 0; '
            'memcpy(&c->v[0], &f, 4); }'
            f'  /* {a:#x}: fmov s0, #0.5 (game speed: community word for the setting) */')


if SS_BEETLE_TIME_SITE:
    PATCHES[SS_BEETLE_TIME_SITE] = _ss_beetle_time
if SS_HIT_RANGE_SITE:
    PATCHES[SS_HIT_RANGE_SITE] = _ss_hit_range
if SS_GAME_SPEED_SITE:
    PATCHES[SS_GAME_SPEED_SITE] = _ss_game_speed
