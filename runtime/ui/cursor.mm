// The mouse cursor over our UI: Kenney's Cursor Pack hand (CC0), recoloured cream with a navy edge, from the embedded
// 64 px image (assets/cursor_data.h). A native SDL cursor, so the OS draws and scales it - nothing to blur, no draw
// list to keep in sync with the pointer, and it shows even when the game's input code hid the system cursor.
#include <SDL3/SDL.h>

#include "cursor.h"
#include "assets/cursor_data.h"

static SDL_Cursor *g_cursor;
static bool g_tried;

static SDL_Cursor *cursor_get(void) {
    if (g_tried) return g_cursor;
    g_tried = true;
    SDL_Surface *s = SDL_CreateSurfaceFrom(kCursorW, kCursorH, SDL_PIXELFORMAT_ARGB8888, (void *)kCursorBGRA,
                                           kCursorW * 4);
    if (s) {
        g_cursor = SDL_CreateColorCursor(s, kCursorHotX, kCursorHotY);
        SDL_DestroySurface(s);
    }
    return g_cursor;
}

void ui_cursor_use(bool on) {
    if (on) {
        if (SDL_Cursor *c = cursor_get()) SDL_SetCursor(c);
        SDL_ShowCursor();
        return;
    }
    SDL_SetCursor(NULL);
}
