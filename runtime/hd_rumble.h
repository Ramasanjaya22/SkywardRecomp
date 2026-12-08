// RenHDrum (https://github.com/trzz1214/RenHDrum): Switch HD Rumble on Pro Controller, DualSense and Xbox pads, and any other
// gamepad SDL can vibrate.
//
// Windows and Linux x86-64, with the library embedded in the exe (runtime/hd_rumble_embed.c; docs/rumble.md). Elsewhere every
// call here is a no-op / returns false and the SDL rumble in hle/input.c works as before.
// Pads are attached from the UI thread (as input_rumble_poll); hd_rumble_vibration comes from guest threads.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void hd_rumble_attach(void *gamepad);    // the pad the game uses (SDL_Gamepad*): RenHDrum may take it over
void hd_rumble_detach(void *gamepad);    // before SDL_CloseGamepad
bool hd_rumble_active(void *gamepad);    // RenHDrum drives this pad: the host must not rumble it itself
// raw guest values (RumbleValue: low amp / Hz, high amp / Hz), side 0 left / 1 right
void hd_rumble_vibration(int side, float low_amp, float low_hz, float high_amp, float high_hz);
void hd_rumble_silence(void);            // neutral values on both sides (menu, focus lost, rumble off)
void hd_rumble_shutdown(void);           // every exit path: motors, speaker and triggers off, HID closed
// The library inside the exe (runtime/hd_rumble_embed.c): NULL when none (then it is installed from the Controls tab).
const void *hd_rumble_embedded(size_t *size);
bool hd_rumble_embedded_available(void);

// Linux: a controller that can rumble over HID but whose HID device only root can open (a GameSir G7 Pro in its HID mode).
// One user action, started only by a click in the Controls tab, asks the system (its own authorization prompt, polkit's
// pkexec) to let this user open that maker's controllers: a udev rule, written once. Nothing runs at start-up, nothing is
// asked unprompted.
typedef enum {
    HDA_NONE,     // nothing to do: the controller opens, or none needs it
    HDA_ASK,      // offer the button; hd_rumble_access_allow() on click
    HDA_WAITING,  // the system's authorization prompt is up
    HDA_FAILED,   // not granted / failed: msg says why; the button is offered again
    HDA_MANUAL,   // this session can't ask (no pkexec, or restricted privileges): hd_rumble_access_command() is the way
} HdAccessState;
HdAccessState hd_rumble_access(char *pad_name, size_t n, char *msg, size_t msg_n);
void hd_rumble_access_allow(void);
const char *hd_rumble_access_command(void);  // the same thing as one terminal command; NULL when not needed

// Controls tab. hd_rumble_status is NULL when RenHDrum is not part of this build.
const char *hd_rumble_status(void);
int hd_rumble_option_count(void);
// Row i of the core's settings table (only rows that make sense here); false past the last or when unavailable.
typedef struct {
    const char *key, *label, *help, *choices;  // choices: "A|B|C" for kind 2
    const char *requires_key;                  // only matters while this row is non-zero (NULL: always)
    int kind, min, max, step, def;             // kind: 0 on/off, 1 number, 2 choice (value = index)
    bool advanced;
} HdRumbleOption;
bool hd_rumble_option_at(int i, HdRumbleOption *out);
bool hd_rumble_option_get(const char *key, int *out);
bool hd_rumble_option_set(const char *key, int value);
void hd_rumble_option_reset(void);

#ifdef __cplusplus
}
#endif
