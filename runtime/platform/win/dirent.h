// <dirent.h> on Windows (runtime/platform/win comes first in the include path): MinGW's wide functions with UTF-8 names.
// MinGW's readdir goes through the C runtime's _findnext, which copies the name into 260 bytes with strcpy_s. The app runs
// with UTF-8 as its code page (windows.manifest), so a name of about 90 Chinese or Japanese letters is longer than that, and
// the runtime then ends the program at once (exception c0000409): one such file in Downloads closed the launcher when it
// looked for prod.keys (issue #121). The wide functions take every name Windows allows (255 UTF-16 units: 765 UTF-8 bytes).
#pragma once
#include_next <dirent.h>
#include <stdlib.h>
#include <windows.h>

struct plat_dirent { char d_name[768]; };
typedef struct { _WDIR *w; struct plat_dirent e; } PlatDir;

static inline PlatDir *plat_opendir(const char *path) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
    wchar_t *w = n > 0 ? (wchar_t *)malloc((size_t)n * sizeof *w) : NULL;
    PlatDir *d = w ? (PlatDir *)calloc(1, sizeof *d) : NULL;
    if (d) {
        MultiByteToWideChar(CP_UTF8, 0, path, -1, w, n);
        d->w = _wopendir(w);
        if (!d->w) free(d), d = NULL;
    }
    free(w);
    return d;
}
static inline struct plat_dirent *plat_readdir(PlatDir *d) {
    struct _wdirent *e;
    while ((e = _wreaddir(d->w)))
        if (WideCharToMultiByte(CP_UTF8, 0, e->d_name, -1, d->e.d_name, sizeof d->e.d_name, NULL, NULL) > 0) return &d->e;
    return NULL;
}
static inline int plat_closedir(PlatDir *d) {
    const int r = _wclosedir(d->w);
    free(d);
    return r;
}
static inline void plat_rewinddir(PlatDir *d) { _wrewinddir(d->w); }
static inline long plat_telldir(PlatDir *d) { return _wtelldir(d->w); }
static inline void plat_seekdir(PlatDir *d, long at) { _wseekdir(d->w, at); }

#define DIR PlatDir
#define dirent plat_dirent
#define opendir plat_opendir
#define readdir plat_readdir
#define closedir plat_closedir
#define rewinddir plat_rewinddir
#define telldir plat_telldir
#define seekdir plat_seekdir
