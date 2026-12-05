# FSR 3.1 frame interpolation and optical flow SPIR-V

Seventeen compute passes, seven of AMD's optical flow over two frames' luma and ten of frame
interpolation over the game's motion and depth. Each `fsr3_{of,fi}_*_comp_spv.h` holds one pass as
`const uint32_t ...[]`: SPIR-V 1.3, AMD's GLSL compiled ahead of time. No FidelityFX host library is
linked and no AMD runtime is loaded.

- **Shader licence:** AMD FidelityFX SDK shaders, MIT. Copyright (C) 2024 Advanced Micro Devices, Inc.
  The notice is `third_party/fidelityfx/LICENSE.md` in this repository; keep it with any distribution.
- **Upstream:** https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK, v1.1.4, commit
  `c6efa6bf7f2027b3ec94f28578bb5965eabb9e55`. The passes are
  `sdk/src/backends/vk/shaders/{frameinterpolation,opticalflow}/*.glsl` over the SDK's
  `include/FidelityFX/gpu/` headers.
- **Build options:** `-DFFX_GPU=1 -DFFX_GLSL=1` for the optical flow;
  `-DFFX_FRAMEINTERPOLATION_OPTION_INVERTED_DEPTH=1
  -DFFX_FRAMEINTERPOLATION_OPTION_LOW_RES_MOTION_VECTORS=1
  -DFFX_FRAMEINTERPOLATION_OPTION_JITTERED_MOTION_VECTORS=0` for frame interpolation. Target
  environment `spirv1.3`.
- **Origin:** Longshot's `gpu/vk/shaders/fsr3_{of,fi}_*_comp_spv.h` (GPL-3.0), copied with the
  copyright owner's permission and used in SkywardRecomp under MIT. Longshot's FSR 3.1 frame interpolation.
- **Generator:** Longshot's `scripts/shaders.py fsr3` (`tests/test_fsr3_shaders.py` checks the baked
  words against a rebuild). The SDK sources are not vendored here, so the generator is
  documentation, not a command this repository runs.

## The four patches the baked words carry

AMD's interpolation fixes the made frame at the midpoint (t = 0.5). Longshot patches the SDK's GPU
headers on a copy at build time (`FI_PATCHES` in `scripts/shaders.py`) so that a made frame can sit
anywhere between the two game frames, and so that the HUD stays where it is. The baked words above
already carry these edits:

1. `cbFI._pad1` becomes `fInterpolationT` (the made frame's place, 0 the frame before, 1 this one);
   the vector fields keep half the motion and scale it at use (`PrevScale` = 2t, `CurrScale` =
   2(1 - t)); the blend uses t and 1 - t. At t = 0.5 every scale is 1 and the passes are AMD's.
2. `dispatchFlags` bit 16 (`kKeepStatic`) keeps a pixel that is the same in both frames while the
   scene there moves: the HUD, or a flat colour where this frame's pixel is right too.
3. `dispatchFlags` bit 17 (`kHudMask`) says the colour's alpha marks the HUD (0 where the renderer
   drew it over the picture), in this frame and the previous one.
4. HUD-less inpainting takes the presented frame's overlay whole (`fStaticFactor = 1`) instead of
   AMD's difference-weighted factor.

`runtime/nvn/vulkan/frameinterp.c` fills what the patched passes read (`fInterpolationT`,
`dispatchFlags`).
