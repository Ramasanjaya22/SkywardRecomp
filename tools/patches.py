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


# Issues #56, #62, #69 (crash entering the Bazaar): an actor's sound list (the SS decomp's dAcBase_c::mSoundList:
# sentinel owner+0xd8, head +0x100; a node's actor at +0x08, source at +0x10, next at +0x28) is walked by five loops in
# the whole of main, each `csel node, sentinel, head, eq` before it and `ldr node, [node, #0x28]` / `cmp` / `b.ne` at
# its end: postExecute's calc in three classes, preDelete's stop and shutdown. The reporters' list had the fortune
# teller's own node linked on into a dead actor's list, and the walks faulted in its zeroed memory. Both instructions go
# through runtime/hle/sound_list.c, which accepts a node only when it is the owner's own (its actor at +0x08) and else
# ends the walk at the last good node and repairs the list; a list the game built right takes the game's own path.
# (site: the csel; node / sentinel registers; the next load's offset from the csel)
SOUND_LIST_WALKS = [(A.SOUND_LIST_WALK_1, 21, 20, 0x1c), (A.SOUND_LIST_WALK_2, 21, 20, 0x1c),
                    (A.SOUND_LIST_WALK_3, 22, 21, 0x1c), (A.SOUND_LIST_WALK_4, 22, 20, 0x20),
                    (A.SOUND_LIST_WALK_5, 21, 20, 0x30)]


def _sound_list_walk(node, sent):
    def first(gen, a):
        w = _word(gen, a)
        head = (w >> 16) & 31
        assert w & ~(31 << 16) == 0x9a800000 | sent << 5 | node, hex(w)  # csel node, sent, head, eq
        return (f'{{ extern uint64_t rt_sound_list_first(uint64_t, uint64_t); '
                f'c->x[{node}] = rt_sound_list_first(c->x[{head}], c->x[{sent}]); }}'
                f'  /* {a:#x}: csel x{node}, x{sent}, x{head}, eq (issue #69: the first node, if it is the actor\'s own) */')

    def next_(gen, a):
        w = _word(gen, a)
        assert w == 0xf9401400 | node << 5 | node, hex(w)  # ldr node, [node, #0x28]
        assert _word(gen, a + 4) == 0xeb00001f | sent << 16 | node << 5, hex(_word(gen, a + 4))  # cmp node, sent
        return (f'{{ extern uint64_t rt_sound_list_next(uint64_t, uint64_t); '
                f'c->x[{node}] = rt_sound_list_next(c->x[{node}], c->x[{sent}]); }}'
                f'  /* {a:#x}: ldr x{node}, [x{node}, #0x28] (issue #69: the next node, if it is the actor\'s own) */')
    return first, next_


for _site, _node, _sent, _next in SOUND_LIST_WALKS:
    if _site:
        PATCHES[_site], PATCHES[_site + _next] = _sound_list_walk(_node, _sent)


# Who links a node twice (issue #69): the NPC's SoundInfo::initSource appends its node (npc+0x428) to the list of the
# node's actor (npc+0x430) with no check that it is linked already. The load of that actor, just before the append, also
# hands the node, the actor and initSource's caller (its saved lr at sp+0x18) to rt_sound_info_append_check, which
# reports a node that is already linked and changes nothing.
NPC_SOUND_INFO_APPEND_SITE = A.NPC_SOUND_INFO_APPEND_SITE


def _npc_sound_info_append(gen, a):
    w = _word(gen, a)
    assert w == 0xf9421a6a, hex(w)  # ldr x10, [x19, #0x430]
    assert _word(gen, a - 0x24) == 0xa9017bfd, hex(_word(gen, a - 0x24))  # stp x29, x30, [sp, #0x10] (lr at sp+0x18)
    return ('{ extern void rt_sound_info_append_check(uint64_t, uint64_t, uint64_t); uint64_t v, lr; '
            'memcpy(&v, (const void *)(uintptr_t)(c->x[19] + 0x430), 8); memcpy(&lr, (const void *)(uintptr_t)(c->sp + 0x18), 8); '
            'c->x[10] = v; rt_sound_info_append_check(c->x[19] + 0x428, v, lr); }'
            f'  /* {a:#x}: ldr x10, [x19, #0x430] (issue #69: report a node appended while already linked) */')


if NPC_SOUND_INFO_APPEND_SITE:
    PATCHES[NPC_SOUND_INFO_APPEND_SITE] = _npc_sound_info_append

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
