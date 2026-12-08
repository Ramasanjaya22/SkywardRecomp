// Rumble over the "HID PID" output report that Xbox-compatible HID gamepads carry (the layout of the Xbox One Bluetooth
// pad's descriptor, which SDL's own hidapi Xbox One driver writes): report <id>, an enable byte (one bit per motor), four
// magnitudes 0..100 (left trigger, right trigger, left grip, right grip), duration, start delay, loop count.
// Some third-party pads (GameSir G7 Pro in its HID mode, 3537:6700) have it but no kernel force feedback and no SDL driver,
// so SDL reports "no rumble" for them. Pure functions: tools/test_hid_pid_rumble.c.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define HID_PID_PACKET_SIZE 9

// The report id of the simple rumble report in a HID report descriptor, or -1 when it has none. The match is the exact
// Microsoft layout (enable actuators 4 bits + 4 padding, 4 magnitudes 0..100 of 8 bits) behind "ReportID, Collection(Logical)".
static inline int hid_pid_report_id(const uint8_t *d, size_t n) {
    static const uint8_t sig[] = {
        0x09, 0x97, 0x15, 0x00, 0x25, 0x01, 0x75, 0x04, 0x95, 0x01, 0x91, 0x02,  // Usage DC Enable Actuators: 4 bits
        0x15, 0x00, 0x25, 0x00, 0x75, 0x04, 0x95, 0x01, 0x91, 0x03,              // 4 bits of padding
        0x09, 0x70, 0x15, 0x00, 0x25, 0x64, 0x75, 0x08, 0x95, 0x04, 0x91, 0x02,  // Usage Magnitude: 4 x 0..100
    };
    for (size_t i = 4; i + sizeof sig <= n; i++)
        if (!memcmp(d + i, sig, sizeof sig) && d[i - 4] == 0x85 && d[i - 2] == 0xA1 && d[i - 1] == 0x02)
            return d[i - 3];
    return -1;
}

// 16-bit amplitude to the report's 0..100 (what SDL's Xbox One driver does: / 655)
static inline uint8_t hid_pid_magnitude(uint16_t a) {
    unsigned m = a / 655u;
    return (uint8_t)(m > 100 ? 100 : m);
}

// The packet SDL's Xbox One driver sends: all four motors enabled, long duration, stopped by a packet of zeros
static inline void hid_pid_packet(uint8_t out[HID_PID_PACKET_SIZE], int report_id, uint8_t left_trigger,
                                  uint8_t right_trigger, uint8_t left_grip, uint8_t right_grip) {
    out[0] = (uint8_t)report_id, out[1] = 0x0F;
    out[2] = left_trigger, out[3] = right_trigger, out[4] = left_grip, out[5] = right_grip;
    out[6] = 0xFF, out[7] = 0x00, out[8] = 0xEB;
}
