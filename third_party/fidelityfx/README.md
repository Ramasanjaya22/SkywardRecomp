# AMD FidelityFX SDK headers (FSR API)

Unmodified MIT-licensed headers from AMD's FidelityFX SDK v2.4.0
(<https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK>): `api/include/` and
`upscalers/include/` of that tag. See `LICENSE.md`.

SkywardRecomp compiles only these headers (`runtime/nvn/vulkan/fsr.c`). AMD's signed
`amd_fidelityfx_loader_vk.dll` and `amd_fidelityfx_upscaler_vk.dll` are **not** vendored:
they are loaded from the user's PC at run time (`LARECOMP_VK_FSR_DIR` or the exe's folder),
and FSR is off when they are absent.
