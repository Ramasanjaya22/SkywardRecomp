// runtime/nvn/ss_tpl.h: U8 archive walk and TPL (GX) decode into what SS uploads (RGBA8, or RG8 for IA8).
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../runtime/nvn/ss_tpl.h"

static void be16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void be32(uint8_t *p, uint32_t v) { be16(p, v >> 16); be16(p + 2, v); }

// A TPL with one 4x4 image of GX format `fmt`, data `px` (one tile)
static size_t make_tpl(uint8_t *t, uint32_t fmt, const uint8_t *px, size_t n) {
    memset(t, 0, 0x60);
    be32(t, 0x0020AF30), be32(t + 4, 1), be32(t + 8, 0x0C), be32(t + 0x0C, 0x20);
    be16(t + 0x20, 4), be16(t + 0x22, 4), be32(t + 0x24, fmt), be32(t + 0x28, 0x40);
    memcpy(t + 0x40, px, n);
    return 0x40 + n;
}

static int seen;
static void on_file(const char *path, const uint8_t *f, uint32_t n, void *u) {
    (void)u;
    if (!strcmp(path, "timg/tr_aBtn_00.tpl")) { assert(n == 3 && !memcmp(f, "abc", 3)); seen |= 1; }
    else if (!strcmp(path, "blyt/x.brlyt")) { assert(n == 2); seen |= 2; }
    else assert(!"unexpected path");
}

int main(void) {
    // GX RGBA8: one tile = 16 AR pairs, then 16 GB pairs
    uint8_t px[64], t[0x100], *img;
    for (int i = 0; i < 16; i++) px[2 * i] = (uint8_t)(200 + i), px[2 * i + 1] = (uint8_t)i, px[32 + 2 * i] = (uint8_t)(i + 50), px[33 + 2 * i] = (uint8_t)(i + 100);
    size_t n = make_tpl(t, 6, px, 64);
    uint32_t w, h, bpp;
    assert(ss_tpl_decode(t, n, &w, &h, &bpp, &img) == 6 && w == 4 && h == 4 && bpp == 4);
    for (int i = 0; i < 16; i++) assert(img[i * 4] == i && img[i * 4 + 1] == i + 50 && img[i * 4 + 2] == i + 100 && img[i * 4 + 3] == 200 + i);
    free(img);
    // IA8: (alpha, intensity) per pixel -> RG8 (intensity, alpha)
    for (int i = 0; i < 16; i++) px[2 * i] = (uint8_t)(10 + i), px[2 * i + 1] = (uint8_t)(90 + i);
    n = make_tpl(t, 3, px, 32);
    assert(ss_tpl_decode(t, n, &w, &h, &bpp, &img) == 3 && bpp == 2);
    for (int i = 0; i < 16; i++) assert(img[i * 2] == 90 + i && img[i * 2 + 1] == 10 + i);
    free(img);
    // RGB5A3: opaque 5:5:5 and 3:4:4:4
    be16(px, 0x8000 | 31 << 10 | 0 << 5 | 16); be16(px + 2, 0x7000 | 0xF << 8 | 0x8 << 4 | 0x0);
    for (int i = 2; i < 16; i++) be16(px + 2 * i, 0);
    n = make_tpl(t, 5, px, 32);
    assert(ss_tpl_decode(t, n, &w, &h, &bpp, &img) == 5 && bpp == 4);
    assert(img[0] == 255 && img[1] == 0 && img[2] == 132 && img[3] == 255);
    assert(img[4] == 255 && img[5] == 136 && img[6] == 0 && img[7] == 255);
    free(img);
    // refused: unknown format, truncated data, bad magic
    n = make_tpl(t, 14, px, 32);
    assert(ss_tpl_decode(t, n, &w, &h, &bpp, &img) < 0);
    n = make_tpl(t, 6, px, 64);
    assert(ss_tpl_decode(t, n - 1, &w, &h, &bpp, &img) < 0);
    t[1] = 0;
    assert(ss_tpl_decode(t, n, &w, &h, &bpp, &img) < 0);

    // U8: root, dir "timg" (2 nodes), file, then file "x.brlyt" in dir "blyt"
    uint8_t a[0x200] = {0};
    be32(a, 0x55AA382D), be32(a + 4, 0x20);
    uint8_t *nd = a + 0x20;
    const char names[] = "\0timg\0tr_aBtn_00.tpl\0blyt\0x.brlyt";
    // node: type<<24 | name offset, data offset (dir: parent), size (dir: next node index)
    uint32_t node[5][3] = {{1u << 24, 0, 5}, {1u << 24 | 1, 0, 3}, {6, 0x100, 3}, {1u << 24 | 21, 0, 5}, {26, 0x110, 2}};
    for (int i = 0; i < 5; i++) be32(nd + 12 * i, node[i][0]), be32(nd + 12 * i + 4, node[i][1]), be32(nd + 12 * i + 8, node[i][2]);
    memcpy(nd + 60, names, sizeof names);
    memcpy(a + 0x100, "abc", 3), memcpy(a + 0x110, "xy", 2);
    assert(ss_u8_walk(a, sizeof a, on_file, NULL) == 2 && seen == 3);
    assert(ss_u8_walk(a, 0x40, on_file, NULL) < 0);  // (truncated: no node read past the end)
    a[0] = 0;
    assert(ss_u8_walk(a, sizeof a, on_file, NULL) < 0);
    puts("ss tpl ok");
    return 0;
}
