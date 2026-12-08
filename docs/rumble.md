# Controller rumble

HID commands 201/206 pass the recompiled SDK's vibration values to the existing
SDL gamepad. No new game events are synthesized. The SDK vibration graph and
effect decoder remain recompiled.

The input bridge publishes values under a spinlock; the UI thread that owns
the gamepad sends SDL_RumbleGamepad calls. Commands 202, 204 and 205 provide
requested-state readback and permission; 211 reports recognized virtual devices
mounted. Device initialization retains the existing HLE shortcut.

## Mapping and lifetime

The four-float value contains low amplitude/frequency and high amplitude/frequency.
Finite amplitudes are clamped to [0,1], rounded to [0,65535], and mapped to SDL's
low/high motors. Each motor receives the maximum across the two Switch sides,
so duplicated left/right effects do not double their strength. Invalid amplitudes
produce zero. Only player 1 is supported, matching the existing input bridge.

This approximates HD Rumble: SDL_RumbleGamepad cannot preserve the original
frequencies in Hz or independently reproduce both Joy-Cons' spatial effects.
Strength has not been calibrated against original hardware.

Guest values are latched and carry no duration. The host renews a 250 ms effect
every 100 ms while frames progress. Menu/focus changes, disconnect, reset and
normal exit clear/stop output. A render stall longer than 250 ms clears values;
if the UI itself stalls, SDL's outstanding effect expires. These timings are
host watchdog policy, not durations decoded from the game.

## HD Rumble (RenHDrum, Windows and Linux x86-64)

[RenHDrum](https://github.com/trzz1214/RenHDrum) rebuilds Switch HD Rumble for the Switch Pro Controller (USB and
Bluetooth), DualSense / Edge (HD Haptics), Xbox One / Series pads, and experimentally Switch 2 Pro and Steam Controller
(2026) grips. The Windows x64 and Linux x86-64 builds have its library **inside the exe** (`runtime/hd_rumble_embed.c`):
`make` fetches the pinned v0.7.2 release (`tools/fetch_renhdrum.sh`, sha256 checked) and embeds it, so there is nothing for
the player to install. Linux loads it from an anonymous in-memory file (nothing is written to disk); Windows, whose loader
needs a file, writes `renhdrum.dll` next to the exe when it is missing or older than the bridge (a newer one the user put
there stays; on Linux a `librenhdrum.so` in the data folder wins). Where it is not embedded because the fetch failed at build time, the Controls tab offers
the download instead (below); on macOS and ARM64 (Windows, Linux) there is no library, no HD Rumble, and the SDL rumble above is used. `HOS_RENHDRUM=0` turns it off for one run.

- `runtime/renhdrum/` is RenHDrum's own `recomp-c` bridge, vendored (MIT; commit in its README), with a small POSIX port
  for Linux (`rh_posix_compat.h`; the Windows code is as upstream). It loads the library by full path from the exe's folder
  (Windows) or the data folder (Linux), checks the version, and drives each pad it supports from its own worker
  thread. `runtime/hd_rumble.c` is the only glue: the three host functions the bridge calls, and a no-op version of
  everything for other platforms.
- The guest's raw values (`input_rumble_send`) go to the bridge as they arrive, before SDL's downmix. Output the poll
  holds back (menu open, window not focused, Rumble off, render stall, PermitVibration off) sends neutral values once and
  forwards nothing until it ends. A pad RenHDrum drives (`hd_rumble_active`) gets no `SDL_RumbleGamepad` calls, so the two
  never fight; any other pad keeps the SDL rumble. Only the pad the game reads is attached (player 1).
- Setup from the Controls tab (only a build without the embedded library, Windows / Linux x86-64): with no usable library the HD Rumble section shows its state and an
  **Install RenHDrum** row (**Reinstall** when a DLL is there but was refused) plus **RenHDrum on GitHub**. Install
  downloads `renhdrum.dll` and `SHA256SUMS` from RenHDrum's release `v0.7.2` (the version the vendored bridge is from)
  over HTTPS, refuses a file whose SHA-256 differs, and only then moves it to its place (next to the exe, or the data folder on Linux; `runtime/hd_rumble_setup.cpp`).
  The library is read once per start, so a **Restart now** row follows the install on the start screen: it saves the settings
  and starts SkywardRecomp again in place (`launcher_restart`, the same restart as the data-folder change). In game that row
  is not offered (a restart would drop the running game); quit to the start screen first. Nothing is executed.
- Rumble (Controls tab) stays the master switch; "Rumble strength" is greyed out while RenHDrum drives the pad, its
  own strength rows (from the core's table, so a new DLL can add one) take over. Settings are saved in `renhdrum.ini`
  beside the exe, written by the bridge.
- Quit: `input_rumble_shutdown` (window closed) and an `atexit` handler (the guest's ExitProcess) call `rh_shutdown`,
  which zeroes the motors, releases the DualSense speaker and triggers and closes the HID handles.
- Not wired: DualSense game-aware triggers and controller-speaker game sounds (they need a game-state layer / per-sound
  audio hook; the settings rows that need them are hidden), and the RenHDrum "Test rumble" button.
- Linux: the controller's hidraw node must be readable for the pad to be driven (a Pro Controller, DualSense, Xbox over
  Bluetooth); Steam's udev rules (`steam-devices`) cover them, or use RenHDrum's
  [rules](https://github.com/trzz1214/RenHDrum/blob/main/docs/integration/linux-macos.md#linux-udev-rules-hidraw-access).
  A pad RenHDrum does not recognise (for example a GameSir G7 Pro, which SDL reports as a standard pad) keeps the SDL
  rumble. A PipeWire / PulseAudio name for the DualSense's USB audio may differ from what the bridge looks for; if the
  speaker does not start, the log (`[rumble]`) says so and the pad falls back to plain rumble.
- On by default (the core's recommended settings, nothing to set up on first use); a controller RenHDrum can't drive keeps
  the standard SDL rumble: no library, no matching pad, HD Rumble switched off, or a generic gamepad that refuses RenHDrum's
  sends 25 times in a row (it is handed back to the standard rumble and the log says so).
- Other controllers: RenHDrum's own code claims a Switch Pro, DualSense, Xbox One and Steam Controller. This port also
  gives the Xbox translation (grips only, unless SDL reports trigger motors) to **any other gamepad whose SDL joystick has
  rumble** (Xbox-style third-party pads, DualShock 4, 8BitDo, ...), so a pad is not left out just because RenHDrum has no
  protocol for it. Nintendo and Steam pads keep their own handling.
- Pads with a HID rumble report but no SDL rumble (Linux): `runtime/hid_pid_rumble.h` finds the Xbox-style "HID PID" output
  report in the pad's report descriptor (exact layout match) and `runtime/hd_rumble.c` writes it (the packet SDL's own Xbox One
  driver sends) for the motors RenHDrum translates; the bridge's `SDL_RumbleJoystick` calls go through `hos_rumble_joy` first.
  A GameSir G7 Pro in HID mode is the known case. Its hidraw node is root-only, so the Controls tab offers
  **Enable controller rumble**: on a click it asks the system (pkexec) to install one udev rule for that maker (docs/linux.md);
  nothing is asked at start-up. `hd_rumble_access*` in `runtime/hd_rumble.c`.
  Tested: the descriptor of a real G7 Pro (`tools/test_hid_pid_rumble.c`), the status messages and the whole permission flow with a
  stand-in pkexec / udevadm (the rule's text, the states); **not** the real authorization prompt or the motors.
- Not tested on hardware with a pad RenHDrum supports: the Windows build was only cross-compiled, and on Linux the library
  loaded, installed with its checksum, and set / reset its options, but no Pro Controller, DualSense or Xbox pad was on hand.
  Treat it as experimental until someone reports it. `tools/test_rumble.c` covers the hand-off
  with a recording fake.

HD Rumble by RenHDrum (Three-Dola), https://github.com/trzz1214/RenHDrum

## Required timer fix

The game's vibration graph uses a 5 ms TimerEvent. The kernel must return
WaitProcessWideKeyAtomic timeout without owning the mutex: the SDK acquires it
after timeout. Acquiring it in both places deadlocks the update thread. This
behavior is already present on beta_5 (8a8f74f); no separate kernel PR is required.

## Tests

From an MSYS2 UCRT64 shell at the repository root:

```sh
clang -O2 $(pkg-config --cflags sdl3) tools/test_rumble.c $(pkg-config --libs sdl3) -o build/test_rumble.exe
build/test_rumble.exe
clang -O2 $(pkg-config --cflags sdl3) tools/test_sdl_rumble.c $(pkg-config --libs sdl3) -o build/test_sdl_rumble.exe
build/test_sdl_rumble.exe
```

The input/HID regression compiles the real bridge with a fake SDL sink and tests
malformed requests, amplitude mapping/mixing, readback, permission, renewal,
stop/stall, focus/menu, reconnect, unsupported output and reset. The SDL test
uses a virtual controller to verify amplitude, duration expiry and immediate
stop; it never vibrates physical controllers. The kernel regression verifies
timeout ownership and successful/contended wakeups. Assertions stay enabled
under optimized builds.

Validated on Windows x86-64/Vulkan with an Xbox controller. The user confirmed
in-game rumble with a wired connection. Wireless did not vibrate in this setup;
standalone SDL and XInput tests also failed to produce perceptible vibration,
so its cause remains unresolved. Metal and Linux were not built or tested.

## References

- https://wiki.libsdl.org/SDL3/SDL_RumbleGamepad
- https://github.com/switchbrew/libnx/blob/master/nx/source/services/hid.c
- https://github.com/switchbrew/libnx/blob/master/nx/include/switch/services/hid.h
- https://github.com/switchbrew/libnx/blob/master/nx/source/kernel/condvar.c

libnx is independent homebrew documentation, not official Nintendo SDK material.
