// Setup for HD Rumble (runtime/hd_rumble.h) from the Controls tab: download renhdrum.dll beside the exe.
//
// Windows and Linux x86-64 (hd_rumble_setup_supported). The file comes from RenHDrum's own GitHub release, pinned to the version the
// vendored bridge was built against (runtime/renhdrum/README.md), over HTTPS, and is checked against the release's
// SHA256SUMS before it replaces anything. Nothing is run. The new library is used from the next start.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { HDS_IDLE, HDS_DOWNLOADING, HDS_DONE, HDS_FAILED } HdSetupState;

bool hd_rumble_setup_supported(void);
bool hd_rumble_setup_dll_present(void);  // renhdrum.dll beside the exe (usable or not)
void hd_rumble_setup_start(void);        // download + verify + install on a worker thread; ignored while one runs
// The state now; *frac 0..1 while downloading (-1 unknown); msg: a plain sentence for the UI (done / failed).
HdSetupState hd_rumble_setup_state(float *frac, char *msg, size_t n);
const char *hd_rumble_setup_url(void);   // the RenHDrum release page, for the "Open page" row

#ifdef __cplusplus
}
#endif
