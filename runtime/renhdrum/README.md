# RenHDrum bridge (vendored)

From https://github.com/trzz1214/RenHDrum, commit `923d65c8559ba0e4ef14555c0b03b032430fe293` (0.7.2):

- `renhdrum.h` - `include/renhdrum.h`, unchanged
- `renhdrum_recomp_bridge.h` - `integrations/recomp-c/bridge/`, unchanged
- `renhdrum_recomp_bridge.c` - the same file with a **POSIX port**: the Windows code is kept as it was; what differs is
  marked `#ifdef _WIN32` (wide paths become `RhChar` / `RH_T()`, library loading by full path with `dlopen`, the library
  folder from `hos_lib_dir()`, an optional `hos_lib_override()` path for an embedded library). `diff` it against the upstream file at that commit to see all of it.
- `rh_posix_compat.h` - ours: the few Win32 calls the bridge uses (SRW locks, Interlocked*, threads, waitable timers,
  `GetProcAddress`) on pthreads, atomics, `clock_nanosleep` and `dlsym`
- `LICENSE-MIT` - the core's MIT license (MIT OR Apache-2.0; we use MIT)

Built on Windows and Linux (x86-64; the library is x86-64 only). It loads `renhdrum.dll` (beside the exe) / `librenhdrum.so`
(an in-memory copy of the one embedded in the exe, or one in the data folder) at run time; the library is **not** in this
repository: `tools/fetch_renhdrum.sh` fetches the pinned release at build time (see docs/rumble.md). `runtime/hd_rumble.c`
supplies what the bridge expects from its host (`hos_log`, `hos_now_ns`, `hos_sdl_init`, `hos_lib_dir`, `hos_lib_override`).

HD Rumble by RenHDrum (Three-Dola), https://github.com/trzz1214/RenHDrum
