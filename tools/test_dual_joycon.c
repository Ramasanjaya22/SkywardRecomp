// "Two Joy-Con": two SDL virtual gamepads with a gyro, real SDL events, the real input.c: one JoyDual controller with
// two sensors for the game. Never touches a physical pad.
#include <SDL3/SDL.h>
static void input_reset(void);
static void input_load_user_mappings(void);
static bool input_user_blocked(const SDL_Event *e);
static int input_pad_family(void);
static void input_handle_event(const SDL_Event *e);
static void input_frame(uint64_t frame);
static uint64_t input_buttons_now(void);
#include "../runtime/hle.h"
#include "../runtime/ipc.h"
#undef HLE_FUNC
#define HLE_FUNC(sym, fn) static void fn(Cpu *c)
#undef RT_ON_RESET
#define RT_ON_RESET(fn) static void fn(void)
#undef SERVICE
#define SERVICE(name, fn) static void fn(Service *s, IpcReq *req, IpcResp *resp)
static bool list_fails;  // (SDL_GetGamepads fails, as when SDL runs out of memory)
static SDL_JoystickID *test_get_gamepads(int *n) { return list_fails ? NULL : SDL_GetGamepads(n); }
#define SDL_GetGamepads test_get_gamepads
#include "../runtime/hle/input.c"
#undef SDL_GetGamepads
#include "../runtime/services/hid_set.c"
#undef NDEBUG
#include <assert.h>

bool menu_is_open(void) { return false; }
uint64_t renderer_present_count(void) { return 0; }
void bridge_poll(uint64_t now) { (void)now; }  // (runtime/bridge.c, off by default)
bool menu_input_captured(void) { return false; }  // (no overlay menu or name entry up: the keys and pad are the game's)
Settings g_settings;
KEvent *kernel_create_event_pair(uint32_t *w, uint32_t *r) { abort(); }
KSharedMem *kernel_create_shared_memory(uint64_t size, void (*on_map)(KSharedMem *), uint32_t *handle) { abort(); }
Service *service_new(const char *n, ServiceHandler h, void *state) { abort(); }
void ipc_return_object(IpcResp *r, Service *s) { abort(); }
int game_in_play(void) { abort(); }
int bind_label_family(void) { abort(); }
void dsu_poll(uint64_t now_ms) { (void)now_ms; }  // (no DSU server in this test: input.c's flick poll finds no motion)
bool dsu_motion(double *pitch_dps, double *yaw_dps, uint64_t now_ms) { (void)pitch_dps, (void)yaw_dps, (void)now_ms; return false; }
// (no RenHDrum in this test: input.c hands it the game's pad and rumble, and finds it drives none - SDL's own rumble stays)
void hd_rumble_attach(void *gamepad) { (void)gamepad; }
void hd_rumble_detach(void *gamepad) { (void)gamepad; }
bool hd_rumble_active(void *gamepad) { (void)gamepad; return false; }
void hd_rumble_vibration(int side, float low_amp, float low_hz, float high_amp, float high_hz) {
    (void)side, (void)low_amp, (void)low_hz, (void)high_amp, (void)high_hz;
}
void hd_rumble_silence(void) {}
void hd_rumble_shutdown(void) {}
uint64_t g_watch_lo, g_watch_hi;  // (kernel.c: the watchpoint debug hook, unset)
void warp_test_poll(Cpu *c) { (void)c; }
int16_t g_bind_pad[BIND_PAD_COUNT], g_bind_key[BIND_KEY_COUNT];  // (A on the bottom button, as by default)

static SDL_JoystickID attach_sensors(const char *name, int sensors) {
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD, d.naxes = 6, d.nbuttons = 15, d.axis_mask = 0x3f, d.button_mask = 0x7fff;
    static const SDL_VirtualJoystickSensorDesc sens[2] = {{SDL_SENSOR_GYRO, 200.0f}, {SDL_SENSOR_ACCEL, 200.0f}};
    d.sensors = sens, d.nsensors = sensors;
    d.name = name, d.vendor_id = 0x1209, d.product_id = 0x0001;
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
    assert(id && SDL_OpenJoystick(id));  // (open already, as the start screen leaves every controller)
    return id;
}
static SDL_JoystickID attach(const char *name) { return attach_sensors(name, 2); }
static void pump(void) {  // the event loop: every event to input.c, as ui_run does
    SDL_UpdateJoysticks();
    SDL_Event e;
    while (SDL_PollEvent(&e)) input_handle_event(&e);
}
static void button(SDL_JoystickID id, int b, bool down) {
    assert(SDL_SetJoystickVirtualButton(SDL_GetJoystickFromID(id), b, down));
    pump();
}
static void axis(SDL_JoystickID id, int a, int16_t v) {
    assert(SDL_SetJoystickVirtualAxis(SDL_GetJoystickFromID(id), a, v));
    pump();
}
static bool close_to(float a, float b, float eps) { return fabsf(a - b) < eps; }

// ---- what the game reads
static uint32_t player = 0;
static uint32_t style(void) { Cpu c = {0}; c.x[0] = (uintptr_t)&player; hid_style_set(&c); return (uint32_t)c.x[0]; }
static void state(void (*fn)(Cpu *), uint8_t out[0x28]) {
    Cpu c = {0};
    c.x[0] = (uintptr_t)out, c.x[1] = (uintptr_t)&player;
    fn(&c);
}
static int handles(uint32_t style_bits, uint32_t out[2]) {
    Cpu c = {0};
    c.x[0] = (uintptr_t)out, c.x[1] = 2, c.x[2] = (uintptr_t)&player, c.x[3] = style_bits;
    hid_sixaxis_handles(&c);
    return (int)c.x[0];
}
typedef struct { int64_t dt, n; float acc[3], vel[3], ang[3], dir[9]; uint32_t attr; } Six;
_Static_assert(sizeof(Six) == 0x60 && offsetof(Six, dir) == 0x34 && offsetof(Six, attr) == 0x58, "SixAxisSensorState");
static Six six(uint32_t h) {
    Six s;
    Cpu c = {0};
    c.x[0] = (uintptr_t)&s, c.x[1] = (uintptr_t)&h;
    hid_get_sixaxis_state(&c);
    return s;
}

static void math(void) {
    SixAxisMap m;
    assert(sixaxis_parse_map("x,-z,y", &m));
    const float g = 9.80665f, still[3] = {0, 0, 0}, flat[3] = {0, g, 0};
    DualSensor s;
    dual_sensor_reset(&s);
    uint64_t t = 1000000000;
    dual_sensor_accel(&s, &m, flat);
    dual_sensor_gyro(&s, &m, still, t);
    float d[9];
    sixaxis_dir_from_q(s.q, d);
    assert(close_to(s.acc[2], -1, 1e-4f) && close_to(d[0], 1, 1e-3f) && close_to(d[8], 1, 1e-3f));
    // a quarter turn about the vertical in half a second: SDL +y (left), 1:1 in the orientation
    const float turn[3] = {0, (float)M_PI, 0};
    for (int i = 0; i < 100; i++) dual_sensor_gyro(&s, &m, turn, t += 5000000);
    sixaxis_dir_from_q(s.q, d);
    assert(close_to(s.vel[2], 0.5f, 1e-3f) && close_to(d[1], 1, 0.02f) && close_to(d[8], 1, 0.01f));
    // still for a minute with a constant drift of 1 deg/s: the bias tracker takes it off
    const float drift[3] = {0.01745f, 0.01745f, 0};
    for (int i = 0; i < 12000; i++) dual_sensor_accel(&s, &m, flat), dual_sensor_gyro(&s, &m, drift, t += 5000000);
    float before[9];
    sixaxis_dir_from_q(s.q, before);
    for (int i = 0; i < 2000; i++) dual_sensor_accel(&s, &m, flat), dual_sensor_gyro(&s, &m, drift, t += 5000000);
    sixaxis_dir_from_q(s.q, d);
    for (int i = 0; i < 9; i++) assert(close_to(d[i], before[i], 0.01f));
    assert(close_to(d[8], 1, 0.01f));
    // picked up in any position, the first reading levels it: gravity in the world is always down
    const float poses[6][3] = {{0, g, 0}, {0, -g, 0}, {g, 0, 0}, {-g, 0, 0}, {0, 0, g}, {0, 0, -g}};
    for (int p = 0; p < 6; p++) {
        dual_sensor_reset(&s);
        dual_sensor_accel(&s, &m, poses[p]);
        dual_sensor_gyro(&s, &m, still, t);
        sixaxis_dir_from_q(s.q, d);
        const float down = s.acc[0] * d[2] + s.acc[1] * d[5] + s.acc[2] * d[8];
        if (!close_to(down, -1, 0.02f)) { fprintf(stderr, "pose %d: world z of gravity %f\n", p, down); abort(); }
    }
    // a tilt of 30 degrees the gyro never reported comes back by gravity
    dual_sensor_reset(&s);
    dual_sensor_accel(&s, &m, flat);
    dual_sensor_gyro(&s, &m, still, t);
    s.q[0] = sinf(0.2618f), s.q[3] = cosf(0.2618f);
    for (int i = 0; i < 2000; i++) dual_sensor_accel(&s, &m, flat), dual_sensor_gyro(&s, &m, still, t += 5000000);
    sixaxis_dir_from_q(s.q, d);
    assert(close_to(d[8], 1, 0.01f));
}

int main(void) {
#ifdef _WIN32
    _set_error_mode(_OUT_TO_STDERR);  // (a failed check prints, no dialog)
#endif
    math();
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    const char *off[] = {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_IOKIT, SDL_HINT_JOYSTICK_MFI, SDL_HINT_JOYSTICK_RAWINPUT,
                         SDL_HINT_JOYSTICK_WGI, SDL_HINT_JOYSTICK_GAMEINPUT, SDL_HINT_JOYSTICK_DIRECTINPUT,
                         SDL_HINT_XINPUT_ENABLED};
    for (size_t i = 0; i < sizeof off / sizeof *off; i++) SDL_SetHint(off[i], "0");  // (physical controllers: left alone)
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, "0x1209/0x0001");
    assert(SDL_Init(SDL_INIT_GAMEPAD));
    const int16_t def[] = {SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_WEST,
        SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
        SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PADB_LTRIGGER, PADB_RTRIGGER, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_BACK,
        SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_DOWN};
    memcpy(g_bind_pad, def, sizeof def);
    g_settings.stick_outer_range = 1, g_settings.gyro_sens = 1, g_settings.gyro_aim = true;
    g_settings.dual_joycon = true;
    SDL_JoystickID l = attach("left (virtual)");
    SDL_Event none = {0};
    input_handle_event(&none);
    pump();
    uint8_t s[0x28];
    assert(!input_dual_active() && style() == NPAD_STYLE_FULLKEY);  // (one half: an ordinary controller)
    SDL_JoystickID gyro_only = attach_sensors("no accelerometer (virtual)", 1);
    pump();
    assert(!input_dual_active() && style() == NPAD_STYLE_FULLKEY);  // (not a half: nothing would keep it level)
    assert(SDL_DetachVirtualJoystick(gyro_only));
    pump();
    list_fails = true;
    SDL_JoystickID r = attach("right (virtual)");
    pump();
    assert(!input_dual_active());
    list_fails = false;
    dual_refresh();  // (the next poll, no controller event: it looks again)
    assert(input_dual_active() && style() == NPAD_STYLE_JOYDUAL && dual_side_of(l) == DUAL_LEFT && dual_side_of(r) == DUAL_RIGHT);

    // both held at once: ZL on the left, A on the right, both sticks (each half sends its own as the left stick)
    axis(l, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767);
    button(r, SDL_GAMEPAD_BUTTON_EAST, true);
    axis(l, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    axis(r, SDL_GAMEPAD_AXIS_LEFTY, -32768);
    assert(pad_buttons == (1ull << BTN_ZL | 1ull << BTN_A));
    assert(pad_lx > 32000 && pad_ly == 0 && pad_rx == 0 && pad_ry > 32000);
    state(hid_state_dual, s);
    assert((*(uint64_t *)(s + 8) & 0xFFFF) == (1ull << BTN_ZL | 1ull << BTN_A) && *(uint32_t *)(s + 32) == 0x15);
    assert(*(int32_t *)(s + 16) > 32000 && *(int32_t *)(s + 28) > 32000);
    state(hid_state_fullkey, s);
    assert(!*(uint32_t *)(s + 32) && !*(uint64_t *)(s + 8));  // (no Pro Controller next to them)
    axis(l, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);  // (a trigger rests at the low end)
    axis(l, SDL_GAMEPAD_AXIS_LEFTX, 0);
    axis(r, SDL_GAMEPAD_AXIS_LEFTY, 0);
    button(r, SDL_GAMEPAD_BUTTON_EAST, false);
    assert(!pad_buttons);

    // two sensors: turning one leaves the other at rest
    uint32_t h[2] = {0};
    assert(handles(NPAD_STYLE_JOYDUAL, h) == 2 && h[0] != h[1] && dual_sensor_side(h[0]) == 0 && dual_sensor_side(h[1]) == 1);
    const float turn[3] = {0, 3.14159265f, 0}, rest[3] = {0, 0, 0}, up[3] = {0, 9.80665f, 0};
    for (int i = 0; i < 20; i++) {
        const uint64_t now = SDL_GetTicksNS();
        assert(SDL_SendJoystickVirtualSensorData(SDL_GetJoystickFromID(l), SDL_SENSOR_ACCEL, now, up, 3));
        assert(SDL_SendJoystickVirtualSensorData(SDL_GetJoystickFromID(l), SDL_SENSOR_GYRO, now, rest, 3));
        assert(SDL_SendJoystickVirtualSensorData(SDL_GetJoystickFromID(r), SDL_SENSOR_ACCEL, now, up, 3));
        assert(SDL_SendJoystickVirtualSensorData(SDL_GetJoystickFromID(r), SDL_SENSOR_GYRO, now, turn, 3));
        pump();
        SDL_Delay(5);
    }
    Six a = six(h[0]), b = six(h[1]);
    assert(a.attr == 1 && b.attr == 1 && close_to(a.acc[2], -1, 1e-3f) && close_to(b.acc[2], -1, 1e-3f));
    assert(close_to(a.vel[2], 0, 1e-3f) && close_to(b.vel[2], 0.5f, 1e-2f));
    assert(close_to(a.dir[0], 1, 1e-3f) && b.ang[2] > 0.02f && b.dir[1] > 0.1f);

    // swapped, then off in the menu
    g_settings.dual_joycon_swap = true;
    dual_refresh();
    assert(dual_side_of(l) == DUAL_RIGHT && dual_side_of(r) == DUAL_LEFT);
    g_settings.dual_joycon = false;
    dual_refresh();
    assert(!input_dual_active() && style() == NPAD_STYLE_FULLKEY);
    button(r, SDL_GAMEPAD_BUTTON_EAST, true);
    assert(pad_buttons == 1ull << BTN_A && input_active_pad() == r);
    button(r, SDL_GAMEPAD_BUTTON_EAST, false);
    g_settings.dual_joycon = true, g_settings.dual_joycon_swap = false;
    dual_refresh();
    assert(input_dual_active());

    // one half goes away in use: an ordinary controller, nothing stays held; back again: a pair
    button(l, SDL_GAMEPAD_BUTTON_DPAD_UP, true);
    assert(pad_buttons == 1ull << BTN_UP);
    assert(SDL_DetachVirtualJoystick(l));
    pump();
    assert(!input_dual_active() && !pad_buttons && input_active_pad() == r && style() == NPAD_STYLE_FULLKEY);
    l = attach("left (virtual)");
    pump();
    assert(input_dual_active());

    // the half that is not the active pad goes away: the prompts are the other one's again
    SDL_JoystickID other = input_active_pad() == l ? r : l, stays = other == l ? r : l;
    assert(input_pad_family() == 0 && dual_pad[dual_side_of(stays)] == pad);
    assert(SDL_DetachVirtualJoystick(other));
    pump();
    assert(!input_dual_active() && input_active_pad() == stays);
    assert(input_pad_family() && input_pad_family() == input_family_of_type(SDL_GetGamepadType(pad)));
    SDL_Quit();
    puts("PASS: two Joy-Con: JoyDual style, merged buttons and sticks, two sensors, swap, off, unplug, no accelerometer, failed list");
    return 0;
}
