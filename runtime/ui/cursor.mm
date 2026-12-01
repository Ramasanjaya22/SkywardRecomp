// The mouse cursor over our UI: the Master Sword, drawn (no image, so it scales and stays in the palette). The system
// cursor is hidden while it draws; the focus ring is the cursor whenever a pad or the keyboard was used last.
#include <SDL3/SDL.h>
#include <math.h>

#include "imgui.h"
#include "palette.h"

extern "C" bool input_kbm_last(void);  // runtime/hle/input.c: the mouse or keyboard was used last

void ui_cursor_use(bool on) {
    static int state = -1;
    if (on) {
        SDL_HideCursor();  // (input.c shows it again on a mouse move: keep it hidden while our UI draws its own)
        state = 1;
        return;
    }
    if (state == 0) return;
    state = 0;
    SDL_ShowCursor();
}

void ui_cursor_draw(float scale) {
    if (!input_kbm_last()) return;
    ImGuiIO &io = ImGui::GetIO();
    if (io.MousePos.x < 0 || io.MousePos.y < 0 || io.MousePos.x > io.DisplaySize.x || io.MousePos.y > io.DisplaySize.y)
        return;
    const float u = scale * 1.35f;
    const ImVec2 p = io.MousePos;
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    const ImVec2 tip(p.x + 1 * u, p.y + 1 * u);
    const ImVec2 b0(p.x + 8 * u, p.y + 18 * u), b1(p.x + 3 * u, p.y + 23 * u);
    dl->AddTriangleFilled(tip, b0, b1, PAL_TEXT);
    dl->AddTriangle(tip, b0, b1, PAL_NAVY, 2 * u);
    const ImVec2 g0(p.x + 1 * u, p.y + 17 * u), g1(p.x + 13 * u, p.y + 13 * u);
    dl->AddLine(g0, g1, PAL_WARN, 3 * u);
    const ImVec2 h0(p.x + 11 * u, p.y + 17 * u), h1(p.x + 16 * u, p.y + 24 * u);
    dl->AddLine(h0, h1, PAL_ACCENT, 3.5f * u);
    dl->AddCircleFilled(ImVec2(p.x + 17 * u, p.y + 26 * u), 2.2f * u, PAL_WARN);
}
