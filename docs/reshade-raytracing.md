# Ray tracing through ReShade

SkywardRecomp doesn't draw hardware rays, and the Video tab has no ray-tracing setting. Ray-traced lighting comes from a
ReShade preset running in the ported FX runtime. That covers the screen-space kind: RTGI-style effects cast their rays
through the depth buffer and need no RT hardware at all.

## What a preset needs

[RTGI](https://www.martysmods.com/rtgi/) is the reference. It works from
[depth data alone](https://www.martysmods.com/depth-buffer/), casting rays through the frame in screen space. The
game's own lighting is left alone; the effect adds its shading on top of the picture.

The port feeds the preset the frame's camera depth. The present path hands the runtime a depth view sized like the
picture and crop-blitted from the world draw, through `las_reshade_set_depth_provider`
(`runtime/nvn/vulkan/reshade/fx_c.h`). A preset asks for that view by declaring its texture as `: DEPTH`:

```hlsl
texture DepthBuffer : DEPTH;
sampler DepthSampler { Texture = DepthBuffer; };
```

Depth comes from the camera motion capture, so it exists when the selected upscaler is temporal (FSR 3.1, FSR Native AA,
DLSS or DLAA) or when `LARECOMP_VK_MOTION=1` is set. Without that capture there's no world depth, and a depth preset
stays off the frame while the log says `[vk] ReShade: this preset samples DEPTH and the frame has no world depth yet`.
Menus and loading screens have no world depth either. The preset picks up again when the game does.

## What doesn't run

Only `.fx` effects run. The port is the ReShade FX compiler and renderer: it reads a preset, compiles the FX code and
draws the passes. ReShade itself isn't shipped, and neither are its add-ons.

ReShade 6 added hardware ray tracing and mesh shaders as add-on APIs: `command_list::build_acceleration_structure`,
`command_list::dispatch_rays` and `command_list::dispatch_mesh`. These are C++ entry points for add-on DLLs, and this
port has no add-on loader. A `.fx` that calls one fails to compile, with the symbol named:

```
error X3004: undeclared identifier or no matching intrinsic overload for 'reshade::api::command_list::dispatch_rays'
```

`__RESHADE__` is defined as 60000, so a preset's version check passes. That number advertises the FX language level,
not the add-on API.

## Install and select

Presets go in `<data folder>/reshade/presets/`, shaders and includes in `<data folder>/reshade/shaders/`, textures in
`<data folder>/reshade/textures/`. The start screen's Visuals page lists the presets and switches one on. A scripted
run selects one with `LARECOMP_RESHADE`, as on [debug-hooks.md](debug-hooks.md).
