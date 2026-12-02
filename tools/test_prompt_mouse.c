// runtime/prompt_mouse.h: which mouse button a prompt glyph shows while the keyboard / mouse is the last input.
#include <assert.h>
#include <stdio.h>

#include "../runtime/prompt_mouse.h"

int main(void) {
    assert(prompt_mouse(BIND_R, true, true, false, false) == PROMPT_MOUSE_RMB);
    assert(prompt_mouse(BIND_ZL, true, true, false, false) == PROMPT_MOUSE_RMB);
    assert(prompt_mouse(BIND_ZL, true, true, true, false) == PROMPT_MOUSE_M4);  // aiming: Mouse 4 holds ZL
    assert(prompt_mouse(BIND_R, true, true, true, false) == PROMPT_MOUSE_RMB);
    assert(prompt_mouse(PROMPT_SLOT_RS_TILT, true, true, false, false) == PROMPT_MOUSE_LMB);
    assert(prompt_mouse(BIND_RSTICK, true, true, false, false) == PROMPT_MOUSE_MMB);
    assert(prompt_mouse(BIND_ZL, false, true, false, false) == PROMPT_MOUSE_NONE);  // a pad was last
    assert(prompt_mouse(BIND_ZL, true, false, false, false) == PROMPT_MOUSE_NONE);  // mouse combat off
    assert(prompt_mouse(BIND_ZL, true, true, false, true) == PROMPT_MOUSE_NONE);   // a key is bound: the key shows
    assert(prompt_mouse(PROMPT_SLOT_RS_TILT, true, true, false, true) == PROMPT_MOUSE_NONE);
    static const int none[] = {BIND_A, BIND_B, BIND_X, BIND_Y, BIND_LSTICK, BIND_L, BIND_ZR, BIND_PLUS, BIND_MINUS, BIND_UP};
    for (unsigned i = 0; i < sizeof none / sizeof *none; i++)
        assert(prompt_mouse(none[i], true, true, false, false) == PROMPT_MOUSE_NONE);
    puts("prompt mouse ok");
    return 0;
}
