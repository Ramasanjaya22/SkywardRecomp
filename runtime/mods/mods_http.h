// HTTPS-only downloader for the launcher's mod browser. No file is executed: the caller decides what to do with the
// bytes. Every refusal is a plain message fit for the UI, never an OS/library error string.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Bytes as they arrive. Return false to stop (the caller reports "download was cancelled").
typedef bool (*ModsHttpSink)(const void *bytes, size_t len, uint64_t total, void *user);
// Called after each chunk. Return false to cancel.
typedef bool (*ModsHttpProgress)(uint64_t done, uint64_t total, void *user);

typedef struct {
    uint64_t max_bytes;     // refuse a response larger than this (before and while reading)
    uint32_t timeout_ms;    // connection and per-read timeout
    ModsHttpProgress progress;
    void *user;
} ModsHttpOpts;

void mods_http_defaults(ModsHttpOpts *opts);

// GET url, hand the body to sink. HTTPS only; redirects are followed (at most 5, each still HTTPS).
bool mods_http_get(const char *url, const ModsHttpOpts *opts, ModsHttpSink sink, void *user, char *err, size_t err_size);

// GET url into a new file. Big files (>= 8 MB) from a server that honours ranges are fetched in parallel slices, the
// way a download manager does: the CDN throttles each connection, so several connections reach the line's real speed.
// On failure the file is removed. err is always a short, plain reason.
bool mods_http_download(const char *url, const char *path, const ModsHttpOpts *opts, char *err, size_t err_size);

#ifdef __cplusplus
}
#endif
