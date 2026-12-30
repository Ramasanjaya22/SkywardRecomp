/* Game-free check of the ultrawide HUD placement rule (runtime/hle/widescreen_hud.h, SKY-85), with panes measured in the game:
 * in play the hearts, the D-pad and the item buttons each move as one group; in a menu nothing moves and its bands reach the
 * window's edges with no gap between them. */
#include <assert.h>
#include <stdio.h>

#include "../runtime/hle/widescreen_hud.h"

static const float W = 3440.0f / 2560.0f;
static float at(HudPane p, bool menu, float x) {  // where the pane's point x ends up, 0 the window's middle, W its edge
    float lo, hi;
    widescreen_hud_box(&p, menu, false, false, false, W, &lo, &hi);
    return lo + (x + 1.0f) * 0.5f * (hi - lo);
}
static bool near(float a, float b) { return fabsf(a - b) < 1e-4f; }

int main(void) {
    // ten hearts, their glow and their fill: all by the same distance (the tenth used to stay 0.25 behind)
    for (int i = 0; i < 10; i++) {
        const float x = -0.985f + 0.045f * (float)i;
        HudPane glow = {x, x + 0.117f, 0.762f, 0.971f}, fill = {x + 0.029f, x + 0.088f, 0.815f, 0.919f};
        assert(near(at(glow, false, glow.xl) - glow.xl, 1.0f - W) && near(at(fill, false, fill.xl) - fill.xl, 1.0f - W));
    }
    HudPane dpad = {-0.896f, -0.760f, -0.633f, -0.500f}, button = {0.804f, 0.937f, 0.574f, 0.811f};
    assert(near(at(dpad, false, -0.9f), -0.9f + 1.0f - W) && near(at(button, false, 0.9f), 0.9f + W - 1.0f));
    // the message box, its corner ornaments, a centred icon and a wide pane stay
    HudPane stay[] = {{-0.6f, 0.6f, -0.9f, -0.4f}, {-0.66f, -0.59f, -0.07f, 0.05f}, {0.575f, 0.645f, -0.4f, -0.3f}, {-0.1f, 0.1f, 0.7f, 0.9f}};
    for (int i = 0; i < 4; i++) assert(near(at(stay[i], false, stay[i].xl), stay[i].xl));

    // Quest Logs: the band over the whole box makes the frame a menu and fills the window; one that starts under the title keeps
    // its start and reaches the edge, also when it runs past the box; the title, a heart and the button hints stay
    HudPane top = {-1.0f, 1.0f, 0.93f, 1.015f}, line = {-0.771f, 1.0f, 0.915f, 0.930f}, past = {0.254f, 1.654f, 0.774f, 0.915f};
    assert(widescreen_hud_band(&top) == 3 && near(at(top, true, -1), -W) && near(at(top, true, 1), W));
    assert(near(at(line, true, line.xl), line.xl) && near(at(line, true, 1), W));
    assert(near(at(past, true, past.xl), past.xl) && near(at(past, true, 1), W));
    HudPane left = {-1.0f, 0.2f, 0.8f, 0.9f};
    assert(near(at(left, true, -1), -W) && near(at(left, true, 0.2f), 0.2f));
    HudPane title = {-0.812f, -0.338f, 0.730f, 0.996f}, back = {0.905f, 0.957f, -0.900f, -0.808f};
    assert(near(at(title, true, -0.8f), -0.8f) && near(at(back, true, 0.95f), 0.95f));
    HudPane screen = {-1, 1, -1, 1};  // a whole picture is not a band: never stretched
    assert(!widescreen_hud_band(&screen) && near(at(screen, true, 1), 1) && near(at(screen, false, 1), 1));

    // over the HUD, measured at 32:9 (issue #71): the dimming behind Controls fills the window, so does the map's paper; both,
    // and a help card, are where a screen starts; its title then stays, which alone would go to the side
    HudPane dim = {-1.0f, 1.0f, -1.111f, 1.111f}, map = {-1.970f, 1.970f, -1.781f, 1.781f}, card = {-0.847f, -0.262f, 0.163f, 0.933f};
    float lo, hi;
    widescreen_hud_box(&dim, false, true, true, false, 2.0f, &lo, &hi);
    assert(near(lo, -2.0f) && near(hi, 2.0f));
    widescreen_hud_box(&map, false, true, true, false, 2.0f, &lo, &hi);
    assert(near(lo, -2.0f) && near(hi, 2.0f));
    widescreen_hud_box(&map, false, true, false, false, 2.0f, &lo, &hi);  // a real picture is never stretched
    assert(near(lo, -1.0f) && near(hi, 1.0f));
    // the shades around the map: the sides go out with the paper, top and bottom widen
    HudPane left_shade = {-1.017f, -0.689f, -1.0f, 1.0f}, right_shade = {0.698f, 1.027f, -1.0f, 1.0f}, top_shade = {-1.336f, 1.336f, 0.667f, 1.018f};
    widescreen_hud_box(&left_shade, false, true, true, true, 2.0f, &lo, &hi);
    assert(near(lo, -2.0f) && near(hi, 0.0f));
    widescreen_hud_box(&right_shade, false, true, true, true, 2.0f, &lo, &hi);
    assert(near(lo, 0.0f) && near(hi, 2.0f));
    widescreen_hud_box(&top_shade, false, true, true, true, 2.0f, &lo, &hi);
    assert(near(lo, -2.0f) && near(hi, 2.0f));
    // Gear's band ends: plain colour at the edge goes on to the window's, the pattern over it stays
    HudPane end = {-1.001f, -0.770f, 0.770f, 0.919f};
    widescreen_hud_box(&end, true, false, true, true, 2.0f, &lo, &hi);
    assert(near(lo + (end.xl + 1.0f) * 0.5f * (hi - lo), -2.0f - 0.001f * (2.0f - 0.770f) / 0.23f) && near(lo + (end.xh + 1.0f) * 0.5f * (hi - lo), end.xh));
    widescreen_hud_box(&end, true, false, true, false, 2.0f, &lo, &hi);
    assert(near(lo, -1.0f) && near(hi, 1.0f));
    assert(widescreen_hud_full(&dim) && widescreen_hud_full(&map) && widescreen_hud_card(&card) && !widescreen_hud_full(&card));
    // a card's title, "Controls" under the cards, and the name plate of a screen, which reaches the box's left edge
    HudPane part[] = {{-0.599f, -0.513f, 0.736f, 0.812f}, {0.685f, 0.814f, 0.056f, 0.129f}, {-0.990f, -0.257f, 0.669f, 0.953f}};
    assert(widescreen_hud_side(&part[0]) == -1 && widescreen_hud_side(&part[1]) == 1 && widescreen_hud_band(&part[2]) == 1);
    for (int i = 0; i < 3; i++) {
        widescreen_hud_box(&part[i], false, true, true, false, 2.0f, &lo, &hi);
        assert(near(lo, -1.0f) && near(hi, 1.0f));
    }
    // nothing of the HUD in play starts a screen: a heart, the message box, the D-pad, a button
    HudPane hud[] = {{-0.985f, -0.868f, 0.762f, 0.971f}, {-0.6f, 0.6f, -0.9f, -0.4f}, dpad, button};
    for (int i = 0; i < 4; i++) assert(!widescreen_hud_full(&hud[i]) && !widescreen_hud_card(&hud[i]));

    // a pane from its uniforms and vertices; without vertices, its origin; not an orthographic layout: no pane
    float u[48] = {0};
    u[0] = 0.00328947f, u[5] = 0.00438596f, u[15] = 1.0f, u[16] = 0.6333f, u[21] = 0.8444f, u[19] = 265.188f, u[23] = -194.982f;
    float v[4][6] = {{-20, 10}, {20, 10}, {20, -10}, {-20, -10}};
    HudPane p;
    assert(widescreen_hud_pane_192(u, (const uint8_t *)v, sizeof v[0], 4, &p));
    assert(near(p.xh - p.xl, 40 * 0.6333f * 0.00328947f) && near(0.5f * (p.xl + p.xh), 265.188f * 0.00328947f) && p.yh > p.yl);
    assert(widescreen_hud_pane_192(u, NULL, 0, 0, &p) && p.xl == p.xh && near(p.xl, 0.87233f));
    u[15] = 0.5f;
    assert(!widescreen_hud_pane_192(u, NULL, 0, 0, &p));
    puts("widescreen hud: ok");
    return 0;
}
