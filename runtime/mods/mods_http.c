// HTTPS transport for the mod browser: WinHTTP on Windows, CFNetwork on macOS, libcurl on Linux.
// Kept dependency-light on purpose: these are the platforms' own HTTP stacks except Linux, where libcurl is the
// small, maintained option named in SKY-45. Everything else in the mod browser is plain C.
#include "mods_http.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#else
#include <curl/curl.h>
#endif

enum { CHUNK = 16384, MAX_REDIRECTS = 5 };

void mods_http_defaults(ModsHttpOpts *opts) {
    if (!opts) return;
    opts->max_bytes = 64ull << 20;  // a mod zip; larger downloads are refused before they start
    opts->timeout_ms = 30000;
    opts->progress = NULL;
    opts->user = NULL;
}

static bool https_url(const char *url) {
    return url && !strncmp(url, "https://", 8) && url[8];
}

#ifdef _WIN32

static char *to_utf8(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char *s = (char *)malloc((size_t)n);
    if (s && WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL) != n) { free(s); return NULL; }
    return s;
}
static wchar_t *to_wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof *w);
    if (w && MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) != n) { free(w); return NULL; }
    return w;
}

// WinHTTP's synchronous API: one session per call, no global state, safe from the browser's worker thread.
static bool winhttp_get(const char *url, const ModsHttpOpts *opts, ModsHttpSink sink, void *user, char *err,
                        size_t err_size, int redirects) {
    if (redirects > MAX_REDIRECTS) { snprintf(err, err_size, "too many redirects"); return false; }
    wchar_t *wurl = to_wide(url);
    if (!wurl) { snprintf(err, err_size, "the download couldn't start"); return false; }
    URL_COMPONENTSW uc;
    memset(&uc, 0, sizeof uc);
    uc.dwStructSize = sizeof uc;
    uc.dwSchemeLength = uc.dwHostNameLength = uc.dwUrlPathLength = uc.dwExtraInfoLength = (DWORD)-1;
    wchar_t scheme[16], host[256], path[4096], extra[4096];
    uc.lpszScheme = scheme, uc.dwSchemeLength = 16;
    uc.lpszHostName = host, uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path, uc.dwUrlPathLength = 4096;
    uc.lpszExtraInfo = extra, uc.dwExtraInfoLength = 4096;
    BOOL cracked = WinHttpCrackUrl(wurl, 0, 0, &uc);
    free(wurl);
    if (!cracked || uc.nScheme != INTERNET_SCHEME_HTTPS) {
        snprintf(err, err_size, "only HTTPS downloads are allowed");
        return false;
    }
    HINTERNET session = WinHttpOpen(L"SkywardRecomp/1 (mod browser)", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) { snprintf(err, err_size, "the download couldn't start"); return false; }
    WinHttpSetTimeouts(session, (int)opts->timeout_ms, (int)opts->timeout_ms, (int)opts->timeout_ms,
                       (int)opts->timeout_ms);
    HINTERNET conn = WinHttpConnect(session, host, uc.nPort, 0);
    HINTERNET req = NULL;
    if (conn) {
        wchar_t full[8192];
        swprintf(full, 8192, L"%ls%ls", path, extra);
        req = WinHttpOpenRequest(conn, L"GET", full, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 WINHTTP_FLAG_SECURE);
    }
    if (!req) {
        snprintf(err, err_size, "the download couldn't start");
        if (conn) WinHttpCloseHandle(conn);
        WinHttpCloseHandle(session);
        return false;
    }
    if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(req, NULL)) {
        snprintf(err, err_size, "the download couldn't connect");
        WinHttpCloseHandle(req), WinHttpCloseHandle(conn), WinHttpCloseHandle(session);
        return false;
    }
    DWORD status = 0, slen = sizeof status;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &slen,
                        WINHTTP_NO_HEADER_INDEX);
    if (status >= 300 && status < 400) {
        wchar_t wloc[4096] = {0};
        DWORD n = sizeof wloc;
        bool redirected = WinHttpQueryHeaders(req, WINHTTP_QUERY_LOCATION, NULL, wloc, &n, WINHTTP_NO_HEADER_INDEX);
        WinHttpCloseHandle(req), WinHttpCloseHandle(conn), WinHttpCloseHandle(session);
        char *loc = redirected ? to_utf8(wloc) : NULL;
        if (!loc || !https_url(loc)) {
            free(loc);
            snprintf(err, err_size, "the download redirected somewhere unsafe");
            return false;
        }
        bool again = winhttp_get(loc, opts, sink, user, err, err_size, redirects + 1);
        free(loc);
        return again;
    }
    if (status != 200) {
        snprintf(err, err_size, "the download wasn't available");
        WinHttpCloseHandle(req), WinHttpCloseHandle(conn), WinHttpCloseHandle(session);
        return false;
    }
    uint64_t total = 0;
    DWORD v = 0, vn = sizeof v;
    if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, NULL, &v, &vn,
                            WINHTTP_NO_HEADER_INDEX) && v)
        total = v;
    if (total > opts->max_bytes) {
        snprintf(err, err_size, "the download is too large");
        WinHttpCloseHandle(req), WinHttpCloseHandle(conn), WinHttpCloseHandle(session);
        return false;
    }
    bool ok = true, cancelled = false;
    uint64_t done = 0;
    char buf[CHUNK];
    for (;;) {
        DWORD got = 0;
        if (!WinHttpReadData(req, buf, sizeof buf, &got)) { snprintf(err, err_size, "the download was interrupted"); ok = false; break; }
        if (!got) break;
        if (done + got > opts->max_bytes) { snprintf(err, err_size, "the download is too large"); ok = false; break; }
        if (opts->progress && !opts->progress(done + got, total, opts->user)) { cancelled = true; ok = false; break; }
        if (!sink(buf, got, total, user)) { snprintf(err, err_size, "the download couldn't be saved"); ok = false; break; }
        done += got;
    }
    if (cancelled) snprintf(err, err_size, "download was cancelled");
    WinHttpCloseHandle(req), WinHttpCloseHandle(conn), WinHttpCloseHandle(session);
    return ok;
}

#elif defined(__APPLE__)

// CFNetwork's C API needs no Objective-C and no new framework: CoreFoundation is already linked for the app.
static bool apple_get(const char *url, const ModsHttpOpts *opts, ModsHttpSink sink, void *user, char *err,
                      size_t err_size, int redirects) {
    if (redirects > MAX_REDIRECTS) { snprintf(err, err_size, "too many redirects"); return false; }
    CFStringRef s = CFStringCreateWithCString(NULL, url, kCFStringEncodingUTF8);
    CFURLRef u = CFURLCreateWithString(NULL, s, NULL);
    CFRelease(s);
    if (!u) { snprintf(err, err_size, "only HTTPS downloads are allowed"); return false; }
    CFHTTPMessageRef msg = CFHTTPMessageCreateRequest(NULL, CFSTR("GET"), u, kCFHTTPVersion1_1);
    CFStringRef agent = CFStringCreateWithCString(NULL, "SkywardRecomp/1 (mod browser)", kCFStringEncodingUTF8);
    CFHTTPMessageSetHeaderFieldValue(msg, CFSTR("User-Agent"), agent);
    CFRelease(agent);
    CFReadStreamRef stream = CFReadStreamCreateForHTTPRequest(NULL, msg);
    CFRelease(msg), CFRelease(u);
    if (!stream) { snprintf(err, err_size, "the download couldn't start"); return false; }
    CFBooleanRef yes = kCFBooleanTrue;
    CFReadStreamSetProperty(stream, kCFStreamPropertyHTTPShouldAutoredirect, yes);
    CFNumberRef ms = CFNumberCreate(NULL, kCFNumberSInt32Type, &opts->timeout_ms);
    CFReadStreamSetProperty(stream, kCFStreamPropertyReadTimeout, ms);
    CFRelease(ms);
    if (!CFReadStreamOpen(stream)) {
        snprintf(err, err_size, "the download couldn't connect");
        CFRelease(stream);
        return false;
    }
    CFHTTPMessageRef response = (CFHTTPMessageRef)CFReadStreamCopyProperty(stream, kCFStreamPropertyHTTPResponseHeader);
    CFIndex status = response ? CFHTTPMessageGetResponseStatusCode(response) : 0;
    if (status == 0) {
        snprintf(err, err_size, "the download couldn't connect");
        if (response) CFRelease(response);
        CFRelease(stream);
        return false;
    }
    if (response) CFRelease(response);
    if (status != 200) {
        snprintf(err, err_size, "the download wasn't available");
        CFRelease(stream);
        return false;
    }
    uint64_t total = 0, done = 0;
    bool ok = true, cancelled = false;
    UInt8 buf[CHUNK];
    while (ok) {
        CFIndex got = CFReadStreamRead(stream, buf, sizeof buf);
        if (got < 0) { snprintf(err, err_size, "the download was interrupted"); ok = false; break; }
        if (!got) break;
        if (done + (uint64_t)got > opts->max_bytes) { snprintf(err, err_size, "the download is too large"); ok = false; break; }
        if (opts->progress && !opts->progress(done + (uint64_t)got, total, opts->user)) { cancelled = true; ok = false; break; }
        if (!sink(buf, (size_t)got, total, user)) { snprintf(err, err_size, "the download couldn't be saved"); ok = false; break; }
        done += (uint64_t)got;
    }
    if (cancelled) snprintf(err, err_size, "download was cancelled");
    CFRelease(stream);
    return ok;
}

#else

typedef struct {
    ModsHttpSink sink;
    void *user;
    const ModsHttpOpts *opts;
    bool ok;
    char err[160];
} CurlCtx;

static size_t curl_write(char *p, size_t n, size_t m, void *ud) {
    CurlCtx *x = (CurlCtx *)ud;
    size_t len = n * m;
    if (x->opts->progress && !x->opts->progress(0, 0, x->opts->user)) {
        x->ok = false, snprintf(x->err, sizeof x->err, "download was cancelled");
        return 0;
    }
    if (!x->sink(p, len, 0, x->user)) {
        x->ok = false, snprintf(x->err, sizeof x->err, "the download couldn't be saved");
        return 0;
    }
    return len;
}

static bool linux_get(const char *url, const ModsHttpOpts *opts, ModsHttpSink sink, void *user, char *err,
                      size_t err_size) {
    CURL *c = curl_easy_init();
    if (!c) { snprintf(err, err_size, "the download couldn't start"); return false; }
    CurlCtx ctx = {sink, user, opts, true, {0}};
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, (long)MAX_REDIRECTS);
#if LIBCURL_VERSION_NUM >= 0x071503
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
    curl_easy_setopt(c, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
#endif
    curl_easy_setopt(c, CURLOPT_USERAGENT, "SkywardRecomp/1 (mod browser)");
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, (long)opts->timeout_ms);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, curl_write);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &ctx);
    CURLcode rc = curl_easy_perform(c);
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(c);
    if (!ctx.ok) { snprintf(err, err_size, "%s", ctx.err); return false; }
    if (rc == CURLE_ABORTED_BY_CALLBACK) { snprintf(err, err_size, "download was cancelled"); return false; }
    if (rc != CURLE_OK) { snprintf(err, err_size, status == 403 ? "the download wasn't available" : "the download couldn't connect"); return false; }
    return true;
}

#endif

bool mods_http_get(const char *url, const ModsHttpOpts *opts, ModsHttpSink sink, void *user, char *err,
                   size_t err_size) {
    if (err && err_size) err[0] = 0;
    if (!https_url(url)) {
        if (err && err_size) snprintf(err, err_size, "only HTTPS downloads are allowed");
        return false;
    }
    ModsHttpOpts defaults;
    if (!opts) { mods_http_defaults(&defaults); opts = &defaults; }
    if (!sink) {
        if (err && err_size) snprintf(err, err_size, "the download couldn't be saved");
        return false;
    }
    char fallback[160];
    if (!err || !err_size) { err = fallback; err_size = sizeof fallback; }
#ifdef _WIN32
    return winhttp_get(url, opts, sink, user, err, err_size, 0);
#elif defined(__APPLE__)
    return apple_get(url, opts, sink, user, err, err_size, 0);
#else
    return linux_get(url, opts, sink, user, err, err_size);
#endif
}

struct FileCtx { FILE *f; const char *path; };
static bool file_sink(const void *bytes, size_t len, uint64_t total, void *user) {
    (void)total;
    struct FileCtx *ctx = (struct FileCtx *)user;
    return fwrite(bytes, 1, len, ctx->f) == len;
}

bool mods_http_download(const char *url, const char *path, const ModsHttpOpts *opts, char *err, size_t err_size) {
    if (!path || !*path) {
        if (err && err_size) snprintf(err, err_size, "the download couldn't be saved");
        return false;
    }
    struct FileCtx ctx;
    ctx.path = path;
    ctx.f = fopen(path, "wb");
    if (!ctx.f) {
        if (err && err_size) snprintf(err, err_size, "the download couldn't be saved");
        return false;
    }
    bool ok = mods_http_get(url, opts, file_sink, &ctx, err, err_size);
    if (fclose(ctx.f) && ok) {
        if (err && err_size) snprintf(err, err_size, "the download couldn't be saved");
        ok = false;
    }
    if (!ok) remove(path);
    return ok;
}
