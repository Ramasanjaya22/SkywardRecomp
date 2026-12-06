// DSU motion client (issue #48): a Cemuhook-protocol server (DSUController, DSU Server on a phone...) sends its gyro over
// UDP, and that gyro swings the sword the way a controller's own gyro does (input.c: motion_swing_dir / the flick).
// Polled from the input thread, non-blocking: one request every second keeps the server sending, and a packet older
// than DSU_FRESH_MS counts as no motion. Packet parsing is pure (runtime/hle/dsu_client.h, tools/test_dsu_client.c).
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define BAD_SOCK INVALID_SOCKET
#define sock_close closesocket
#else
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock_t;
#define BAD_SOCK (-1)
#define sock_close close
#endif

#include "dsu.h"
#include "hle.h"
#include "hle/dsu_client.h"
#include "settings.h"

enum { REQ_EVERY_MS = 1000, DSU_FRESH_MS = 200, DSU_SENDER = 0x534B5955 /* "SKYU" */, DSU_SLOT = 0 };

static sock_t g_sock = BAD_SOCK;
static struct sockaddr_storage g_dest;
static socklen_t g_dest_len;
static char g_open_host[sizeof g_settings.dsu_host];
static int g_open_port;
static uint64_t g_next_req_ms, g_last_ms;
static DsuPad g_pad;
static bool g_have_pad;

static void dsu_close(void) {
    if (g_sock != BAD_SOCK) sock_close(g_sock);
    g_sock = BAD_SOCK;
    g_have_pad = false;
}

// Opens a non-blocking UDP socket to the setting's host and port (resolved here, once per open).
static bool dsu_open(void) {
#ifdef _WIN32
    static bool wsa_started;
    if (!wsa_started) {
        WSADATA wsa;
        wsa_started = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
        if (!wsa_started) return false;
    }
#endif
    char port[8];
    snprintf(port, sizeof port, "%d", g_settings.dsu_port);
    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(g_settings.dsu_host, port, &hints, &res) != 0 || !res) return false;
    sock_t s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s == BAD_SOCK) {
        freeaddrinfo(res);
        return false;
    }
#ifdef _WIN32
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
#else
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
    memcpy(&g_dest, res->ai_addr, res->ai_addrlen);
    g_dest_len = (socklen_t)res->ai_addrlen;
    freeaddrinfo(res);
    g_sock = s;
    snprintf(g_open_host, sizeof g_open_host, "%s", g_settings.dsu_host);
    g_open_port = g_settings.dsu_port;
    LOG("[dsu] polling %s:%d\n", g_open_host, g_open_port);
    return true;
}

// Called every input poll. Off: nothing is open. On: sends the request when due, reads what the server sent.
void dsu_poll(uint64_t now_ms) {
    if (!g_settings.dsu_enabled) {
        dsu_close();
        return;
    }
    // a changed address or port reopens the socket
    if (g_sock != BAD_SOCK && (g_open_port != g_settings.dsu_port || strcmp(g_open_host, g_settings.dsu_host) != 0)) dsu_close();
    if (g_sock == BAD_SOCK && !dsu_open()) {
        g_next_req_ms = now_ms + REQ_EVERY_MS;  // (retried later, not every poll)
        return;
    }
    if (now_ms >= g_next_req_ms) {
        uint8_t req[64];
        size_t n = dsu_request(req, sizeof req, DSU_SENDER);
        sendto(g_sock, (const char *)req, (int)n, 0, (const struct sockaddr *)&g_dest, (socklen_t)g_dest_len);
        g_next_req_ms = now_ms + REQ_EVERY_MS;
    }
    for (int i = 0; i < 16; i++) {  // a bounded drain: a flood of packets can't stall the poll
        uint8_t pkt[DSU_PKT_MAX + 64];
        int got = (int)recv(g_sock, (char *)pkt, sizeof pkt, 0);
        if (got <= 0) break;  // (nothing yet, or an ICMP error from a server that isn't running: no data)
        DsuPad d;
        if (dsu_parse(pkt, (size_t)got, &d) && d.slot == DSU_SLOT && d.connected) {
            g_pad = d;
            g_have_pad = true;
            g_last_ms = now_ms;
        }
    }
}

// The newest gyro of slot 0 while it is fresh: pitch and yaw in deg/s (the server's own units). False: no fresh motion.
bool dsu_motion(double *pitch_dps, double *yaw_dps, uint64_t now_ms) {
    if (!g_settings.dsu_enabled || !g_have_pad || now_ms - g_last_ms > DSU_FRESH_MS) return false;
    *pitch_dps = g_pad.gyro[0];
    *yaw_dps = g_pad.gyro[1];
    return true;
}
