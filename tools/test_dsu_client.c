// Headless test for runtime/hle/dsu_client.h (issue #48): CRC32, the controller-data request, and the parser's accept
// and refuse cases. Build: clang -std=gnu11 -Wall -Wextra -Iruntime tools/test_dsu_client.c
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hle/dsu_client.h"

static int failures;

#define CHECK(cond, ...) do { if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

// A server packet: header (magic, version, payload length, CRC of the whole packet, sender id), then the payload.
static size_t build(uint8_t *p, const char *magic, uint16_t ver, uint16_t payload_len, const uint8_t *payload, size_t plen) {
    memset(p, 0, DSU_HDR + payload_len);
    memcpy(p, magic, 4);
    p[4] = ver & 0xFF, p[5] = ver >> 8;
    p[6] = payload_len & 0xFF, p[7] = payload_len >> 8;
    dsu_wr32(p + 12, 0x1234);
    if (plen) memcpy(p + DSU_HDR, payload, plen);
    dsu_wr32(p + 8, dsu_crc32_packet(p, DSU_HDR + payload_len));
    return DSU_HDR + payload_len;
}

// The controller-data payload: type 0x100002, then the 76-byte body.
static size_t data_payload(uint8_t *b) {
    uint8_t body[DSU_DATA_BODY] = {0};
    body[0] = 1;   // slot 1
    body[11] = 1;  // connected
    dsu_wr32(body + 12, 42);
    dsu_wr32(body + 44, 123456789u), dsu_wr32(body + 48, 0);  // motion timestamp, low word
    float accel[3] = {0.0f, 0.5f, 1.0f}, gyro[3] = {10.5f, -20.25f, 3.0f};
    for (int i = 0; i < 3; i++) {
        uint32_t u;
        memcpy(&u, &accel[i], 4), dsu_wr32(body + 52 + 4 * i, u);
        memcpy(&u, &gyro[i], 4), dsu_wr32(body + 64 + 4 * i, u);
    }
    dsu_wr32(b, DSU_MSG_DATA);
    memcpy(b + 4, body, sizeof body);
    return 4 + sizeof body;
}

int main(void) {
    // CRC32 known vector (the standard check value for "123456789")
    {
        uint32_t c = dsu_crc_run(0xFFFFFFFFu, (const uint8_t *)"123456789", 9);
        CHECK(~c == 0xCBF43926u, "CRC32('123456789') = %08x", ~c);
    }

    // the request: "DSUC", version 1001, 12-byte payload (type 0x100002), CRC over the 28 bytes with the field zeroed
    uint8_t req[64];
    size_t rn = dsu_request(req, sizeof req, 0xABCD);
    CHECK(rn == 28, "request length %zu", rn);
    CHECK(memcmp(req, "DSUC", 4) == 0, "request magic");
    CHECK(dsu_rd16(req + 4) == DSU_PROTO && dsu_rd16(req + 6) == 12, "request version/length");
    CHECK(dsu_rd32(req + 16) == DSU_MSG_DATA, "request type");
    uint32_t crc = dsu_rd32(req + 8);
    dsu_wr32(req + 8, 0);
    CHECK(crc == dsu_crc32_packet(req, rn), "request CRC mismatch");
    CHECK(dsu_request(req, 10, 1) == 0, "request into a too small buffer must fail");

    // a valid controller packet: every field read back
    uint8_t payload[4 + DSU_DATA_BODY];
    size_t plen = data_payload(payload);
    uint8_t pkt[DSU_PKT_MAX];
    size_t n = build(pkt, "DSUS", DSU_PROTO, (uint16_t)plen, payload, plen);
    DsuPad d = {0};
    CHECK(dsu_parse(pkt, n, &d), "valid packet refused");
    CHECK(d.slot == 1 && d.connected && d.packet == 42, "slot %d connected %d packet %u", d.slot, d.connected, d.packet);
    CHECK(d.motion_us == 123456789u, "motion timestamp %llu", (unsigned long long)d.motion_us);
    CHECK(fabsf(d.gyro[0] - 10.5f) < 1e-6f && fabsf(d.gyro[1] + 20.25f) < 1e-6f && fabsf(d.gyro[2] - 3.0f) < 1e-6f,
          "gyro %f %f %f", d.gyro[0], d.gyro[1], d.gyro[2]);
    CHECK(fabsf(d.accel[2] - 1.0f) < 1e-6f && fabsf(d.accel[1] - 0.5f) < 1e-6f, "accel");

    // a longer packet (a server that pads its payload) is fine too: the CRC covers all of it
    uint8_t big[DSU_HDR + 4 + DSU_DATA_BODY + 8];
    size_t bn = build(big, "DSUS", DSU_PROTO, (uint16_t)(plen + 8), payload, plen);
    DsuPad e = {0};
    CHECK(dsu_parse(big, bn, &e) && e.packet == 42, "padded packet refused");

    // refusals: each leaves out untouched
    DsuPad keep = {.slot = 3, .packet = 7};
    uint8_t bad[DSU_PKT_MAX];
    memcpy(bad, pkt, n);
    bad[30] ^= 0x10;  // a body bit: the CRC fails
    CHECK(!dsu_parse(bad, n, &keep) && keep.slot == 3 && keep.packet == 7, "CRC mismatch accepted");
    CHECK(!dsu_parse(pkt, n - 1, &keep), "packet shorter than its length accepted");
    CHECK(!dsu_parse(pkt, 19, &keep), "truncated header accepted");

    uint8_t other[DSU_PKT_MAX];
    size_t on = build(other, "DSUC", DSU_PROTO, (uint16_t)plen, payload, plen);
    CHECK(!dsu_parse(other, on, &keep), "client-magic packet accepted");
    on = build(other, "DSUS", 1002, (uint16_t)plen, payload, plen);
    CHECK(!dsu_parse(other, on, &keep), "protocol 1002 accepted");
    uint8_t info[4 + DSU_DATA_BODY];
    memcpy(info, payload, plen);
    dsu_wr32(info, 0x100001);  // controller info, not data
    on = build(other, "DSUS", DSU_PROTO, (uint16_t)plen, info, plen);
    CHECK(!dsu_parse(other, on, &keep), "controller-info message accepted as data");
    on = build(other, "DSUS", DSU_PROTO, 40, payload, 40);  // length too short for the body
    CHECK(!dsu_parse(other, on, &keep), "short body accepted");

    // a NaN gyro with a correct CRC: refused (the last good state stays)
    uint8_t nan_body[4 + DSU_DATA_BODY];
    memcpy(nan_body, payload, plen);
    dsu_wr32(nan_body + 4 + 64, 0x7FC00000u);  // quiet NaN
    on = build(other, "DSUS", DSU_PROTO, (uint16_t)plen, nan_body, plen);
    CHECK(!dsu_parse(other, on, &keep) && keep.slot == 3, "NaN gyro accepted");

    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("test_dsu_client: all cases passed\n");
    return 0;
}
