// Safe zip extraction for the launcher's mod browser. A downloaded archive is untrusted input: it gets a staging
// folder of its own, entry names that could leave that folder are refused, and what an archive may expand to is
// capped before any of it is written.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// What an archive may contain. NULL in zip_safe_extract means these defaults; a caller that knows its mod sizes
// may pass tighter ones.
typedef struct {
    uint64_t max_bytes;  // total uncompressed bytes
    uint32_t max_files;  // entries (files and folders)
} ZipSafeLimits;

void zip_safe_default_limits(ZipSafeLimits *limits);

// Extract zip_path into staging_dir (created when missing, folders along the way as the archive names them).
// On success: true, and staging holds the archive's tree for the caller to move into place. On failure: false with
// a plain reason in err (never a zlib or OS error string) and the staging folder is removed whole, so a refusal
// never leaves a half-extracted mod behind. The staging folder belongs to this call: pass a fresh path, a failure
// deletes it. Entries with method 0 (stored) or 8 (deflate) only; zip64, encryption and links are refused.
bool zip_safe_extract(const char *zip_path, const char *staging_dir, const ZipSafeLimits *limits, char *err,
                      size_t err_size);

#ifdef __cplusplus
}
#endif
