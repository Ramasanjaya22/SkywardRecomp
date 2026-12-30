# Vulkan per-GPU defaults

Some Vulkan settings are on by default only for certain GPUs or drivers, because they were measured or needed there.
Each default was tested on one driver, so other drivers with the same vendor get it untested. If a report comes from
one of these GPUs and looks like a rendering or speed bug, turn the default off with its switch (an environment
variable, `=0` off, `=1` on) and see if the problem goes away. The log names each choice and whether it came from the
switch or the default for that GPU (`[vk] ...` lines near the start).

The defaults are set in `runtime/nvn/vulkan/exec.c` (`vk_exec_init` and nearby) and `runtime/nvn/vulkan/device.c`.

Vendor IDs: 0x13B5 Arm (Mali), 0x8086 Intel, 0x1002 AMD.

| Default | Where it's on | Tested on | Added | Switch |
|---|---|---|---|---|
| Placeholder colour attachment for depth-only passes | Intel | UHD 630 on Windows (a driver crash without it, #8, #46) | | `LARECOMP_VK_PLACEHOLDER_COLOR` |
| The last GPU steps logged on a device lost (diagnosis only, draws the same) | Intel on Windows, Vulkan 1.3.215 and older | not tested on that driver: for reports #108 (HD 530) and #122 (Iris Plus, Ice Lake) | | `LARECOMP_VK_DEVLOST_TRACE` |
| Shader branch stacks in variables, not arrays | Intel | Arc 140T, driver 101.9150 (device lost in the light loop without it); not tried on the GPUs of #108 (HD 530) and #122 (Iris Plus) | lost between 1 and 16 Nov 2026, restored | `LARECOMP_VK_STACK_ARRAYS` (`=1` arrays, `=0` variables) |
| Guest heap as driver memory | RADV, PanVK | PanVK (Mali-G610), RADV | #564, #483 | `LARECOMP_VK_HEAP_DMABUF` |
| Shader memory through copies (no heap import) | drivers without `VK_EXT_external_memory_host` | PanVK | #556 | none (automatic) |
| Guest heap imported in chunks as the game binds them (not pinned whole) | Windows, any GPU | RX 9060 XT (4.1 GB working set at the title screen down to 1.3-1.4 GB, same fps) | ba9327d0 | `LARECOMP_VK_GMEM_LAZY` |
| Anti-Lag 2 (cut the render queue before present) | AMD (0x1002), with `VK_AMD_anti_lag` | AMD Vulkan driver | roadmap §4 | `LARECOMP_VK_ANTILAG` |
| AMD FSR 3.1 / 4 temporal upscaler (opt-in in the Video tab; needs AMD's DLLs) | any GPU AMD lists an upscaler for | RX 9060 XT (in-game check pending) | SKY-26 | `LARECOMP_VK_FSR` (`=0` hides the row), `LARECOMP_VK_FSR_DIR` |
| First-run / "Quality preset" High: FSR Native AA (FSR 4 on RDNA 4), 120 fps target, frame generation Auto | High tier (video memory) with an FSR or DLSS engine available | RX 9060 XT at 4K (check pending, see the 2026-12-07 plan) | | `LARECOMP_VK_FSR=0` (no FSR engine; a card with DLSS still gets the preset through DLSS), or change the three rows in Video |

## Adding a default

Key it by vendor ID (or driver ID when one vendor has several drivers), give it a `LARECOMP_VK_*` switch that works
both ways, log the choice, say in a comment which driver it was measured on, and add a row here.
