// SS's layout archives (romfs Layout/*.arc): U8 archives of TPL textures (GameCube / Wii GX formats, big-endian).
// The game decodes a TPL into what it uploads: GX RGBA8 (6) and RGB5A3 (5) as RGBA8, GX IA8 (3) as RG8 (intensity,
// alpha). Pure and bounds-checked (the bytes are the player's files): tools/test_ss_tpl.c.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static inline uint32_t ss_be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static inline uint32_t ss_be32(const uint8_t *p) { return ss_be16(p) << 16 | ss_be16(p + 2); }

// Calls fn(path, bytes, size, u) for every file ("timg/tr_aBtn_00.tpl"); returns how many, or -1: not a U8 archive
static inline int ss_u8_walk(const uint8_t *d, size_t len, void (*fn)(const char *, const uint8_t *, uint32_t, void *),
                             void *u) {
    if (len < 0x20 || ss_be32(d) != 0x55AA382D) return -1;
    size_t root = ss_be32(d + 4);
    if (root + 12 > len) return -1;
    size_t n = ss_be32(d + root + 8), strtab = root + n * 12;
    if (!n || n > len / 12 || strtab > len) return -1;
    struct { size_t end, plen; } stack[16];
    int sp = 0, files = 0;
    char path[512] = "";
    size_t plen = 0;
    for (size_t i = 1; i < n; i++) {
        const uint8_t *e = d + root + i * 12;
        while (sp && i >= stack[sp - 1].end) plen = stack[--sp].plen, path[plen] = 0;
        size_t name = strtab + (ss_be32(e) & 0xFFFFFF), nl = 0;
        while (name + nl < len && d[name + nl]) nl++;
        if (name + nl >= len || plen + nl + 2 > sizeof path) return -1;
        uint32_t off = ss_be32(e + 4), size = ss_be32(e + 8);
        if (e[0] == 1) {
            if (sp == 16) return -1;
            stack[sp].end = size, stack[sp++].plen = plen;
            memcpy(path + plen, d + name, nl), plen += nl, path[plen++] = '/', path[plen] = 0;
        } else {
            if ((uint64_t)off + size > len) return -1;
            memcpy(path + plen, d + name, nl), path[plen + nl] = 0;
            fn(path, d + off, size, u);
            path[plen] = 0;
            files++;
        }
    }
    return files;
}

// The TPL's first image, decoded (*img: malloc'd, w * h * bpp, rows top first); returns its GX format, or -1: not a
// TPL, truncated, or a format SS's glyphs don't use
static inline int ss_tpl_decode(const uint8_t *t, size_t len, uint32_t *w, uint32_t *h, uint32_t *bpp, uint8_t **img) {
    if (len < 0x0C || ss_be32(t) != 0x0020AF30 || !ss_be32(t + 4)) return -1;
    size_t tab = ss_be32(t + 8);
    if (tab + 4 > len) return -1;
    size_t ih = ss_be32(t + tab);
    if (ih + 12 > len) return -1;
    uint32_t H = ss_be16(t + ih), W = ss_be16(t + ih + 2), fmt = ss_be32(t + ih + 4);
    size_t at = ss_be32(t + ih + 8);
    if (!W || !H || (fmt != 6 && fmt != 5 && fmt != 3)) return -1;
    uint32_t tw = (W + 3) / 4, th = (H + 3) / 4, B = fmt == 3 ? 2 : 4;
    if (at + (uint64_t)tw * th * (fmt == 6 ? 64 : 32) > len) return -1;
    uint8_t *o = calloc((size_t)W * H, B);
    if (!o) return -1;
    const uint8_t *p = t + at;
    for (uint32_t ty = 0; ty < th; ty++)
        for (uint32_t tx = 0; tx < tw; tx++, p += fmt == 6 ? 64 : 32)  // (4x4 tiles; RGBA8: 16 AR pairs, 16 GB pairs)
            for (uint32_t i = 0; i < 16; i++) {
                uint32_t x = tx * 4 + i % 4, y = ty * 4 + i / 4;
                if (x >= W || y >= H) continue;
                uint8_t *q = o + ((size_t)y * W + x) * B;
                if (fmt == 6) { q[0] = p[2 * i + 1], q[1] = p[32 + 2 * i], q[2] = p[33 + 2 * i], q[3] = p[2 * i]; continue; }
                if (fmt == 3) { q[0] = p[2 * i + 1], q[1] = p[2 * i]; continue; }
                uint32_t v = ss_be16(p + 2 * i);
                if (v & 0x8000) {  // (bit expansion as Dolphin's decoder; unchecked against a real SS upload)
                    for (int c = 0; c < 3; c++) { uint32_t k = v >> (10 - 5 * c) & 31; q[c] = (uint8_t)(k << 3 | k >> 2); }
                    q[3] = 255;
                } else {
                    for (int c = 0; c < 3; c++) q[c] = (uint8_t)((v >> (8 - 4 * c) & 15) * 17);
                    uint32_t a = v >> 12 & 7;
                    q[3] = (uint8_t)(a << 5 | a << 2 | a >> 1);
                }
            }
    *w = W, *h = H, *bpp = B, *img = o;
    return (int)fmt;
}
