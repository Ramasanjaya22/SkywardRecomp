#ifndef SKYWARD_DSU_CLIENT_H
#define SKYWARD_DSU_CLIENT_H

// DSU (Cemuhook UDP) client packets: the motion source of a DSUController-style server (a phone, DSU Server...). Pure C:
// no sockets, SDL or game headers (tools/test_dsu_client.c). The socket lives in runtime/dsu.c.
//
// Wire format (little endian): a 16-byte header - "DSUS" (server) or "DSUC" (client), protocol version u16 (1001),
// payload length u16 (counts from the message type), CRC32 u32 (of the whole packet with this field zeroed), sender id
// u32. The payload starts with a message type u32; controller data (0x100002) carries, after the type, a 76-byte body:
// slot, state, model, connection, MAC, battery, connected, packet number, buttons, sticks, analog buttons, touch, motion
// timestamp (u64), accelerometer x/y/z (g) and gyro pitch/yaw/roll (deg/s), each a float.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    DSU_HDR = 16,
    DSU_PROTO = 1001,
    DSU_MSG_DATA = 0x100002,
    DSU_DATA_BODY = 76,  // after the message type
    DSU_PKT_MAX = 100,   // the largest packet a server sends (header + type + body)
};

typedef struct {
    int slot;            // 0..3, the controller slot the server reports
    bool connected;      // the server says the slot has a controller
    uint32_t packet;     // the server's packet number (it counts up while the controller reports)
    uint64_t motion_us;  // the server's motion timestamp, microseconds
    float accel[3];      // g
    float gyro[3];       // deg/s: pitch (x), yaw (y), roll (z)
} DsuPad;

// CRC32 (zlib / IEEE 802.3, reflected, poly 0xEDB88320): the running value c (start 0xFFFFFFFF) over n bytes.
static inline uint32_t dsu_crc_run(uint32_t c, const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return c;
}

// CRC32 of a whole packet of n bytes, its CRC field (bytes 8..11) taken as zero, as the protocol defines it.
static inline uint32_t dsu_crc32_packet(const uint8_t *p, size_t n) {
    static const uint8_t zero4[4] = {0, 0, 0, 0};
    uint32_t c = dsu_crc_run(0xFFFFFFFFu, p, 8);
    c = dsu_crc_run(c, zero4, 4);
    return ~dsu_crc_run(c, p + 12, n - 12);
}

static inline uint32_t dsu_rd32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static inline uint16_t dsu_rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static inline uint64_t dsu_rd64(const uint8_t *p) { return (uint64_t)dsu_rd32(p) | (uint64_t)dsu_rd32(p + 4) << 32; }
static inline float dsu_rdf(const uint8_t *p) {
    uint32_t u = dsu_rd32(p);
    float f;
    memcpy(&f, &u, sizeof f);
    return f;
}
static inline void dsu_wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}

// A controller-data request for every slot ("all"), sent as "DSUC" from sender id id: the server answers with the
// slots it has. Returns the packet length (28), or 0 if cap is too small.
static inline size_t dsu_request(uint8_t *out, size_t cap, uint32_t id) {
    const size_t n = DSU_HDR + 4 + 1 + 1 + 6;  // header, type, the request's flags, slot, mac (28 bytes)
    if (cap < n) return 0;
    memset(out, 0, n);
    memcpy(out, "DSUC", 4);
    out[4] = DSU_PROTO & 0xFF, out[5] = DSU_PROTO >> 8;
    out[6] = (uint8_t)((n - DSU_HDR) & 0xFF), out[7] = (uint8_t)((n - DSU_HDR) >> 8);
    dsu_wr32(out + 12, id);
    dsu_wr32(out + 16, DSU_MSG_DATA);
    dsu_wr32(out + 8, dsu_crc32_packet(out, n));
    return n;
}

// Parses one server packet into out. False (out untouched): not a DSU packet, another protocol version or message,
// a length that doesn't fit, a CRC mismatch, or a non-finite motion value (the caller keeps its last good state).
static inline bool dsu_parse(const uint8_t *p, size_t n, DsuPad *out) {
    if (n < DSU_HDR + 4 || memcmp(p, "DSUS", 4) != 0) return false;
    if (dsu_rd16(p + 4) != DSU_PROTO) return false;
    size_t len = dsu_rd16(p + 6);
    if (len < 4 + DSU_DATA_BODY || DSU_HDR + len > n) return false;
    if (dsu_rd32(p + 16) != DSU_MSG_DATA) return false;
    if (dsu_rd32(p + 8) != dsu_crc32_packet(p, DSU_HDR + len)) return false;
    const uint8_t *b = p + DSU_HDR + 4;  // the controller-data body (inside the packet: len >= 4 + DSU_DATA_BODY)
    DsuPad d;
    d.slot = b[0] & 3;
    d.connected = b[11] != 0;
    d.packet = dsu_rd32(b + 12);
    d.motion_us = dsu_rd64(b + 44);
    for (int i = 0; i < 3; i++) {
        d.accel[i] = dsu_rdf(b + 52 + 4 * i);
        d.gyro[i] = dsu_rdf(b + 64 + 4 * i);
        if (!(d.accel[i] == d.accel[i]) || !(d.gyro[i] == d.gyro[i])) return false;
    }
    *out = d;
    return true;
}

#endif
