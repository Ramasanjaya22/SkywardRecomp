# AMD FidelityFX SDK headers (FSR API)

Unmodified MIT-licensed headers from AMD's FidelityFX SDK v2.4.0
(<https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK>): `api/include/` and
`upscalers/include/` of that tag. See `LICENSE.md`.

SkywardRecomp compiles only these headers (`runtime/nvn/vulkan/fsr.c`). AMD's signed
`amd_fidelityfx_loader_vk.dll` and `amd_fidelityfx_upscaler_vk.dll` are **not** vendored:
`tools/fetch_fsr.sh` fetches them (sha256-checked) next to the exe, the Windows x64 release
ships them, and they are loaded at run time (`LARECOMP_VK_FSR_DIR` or the exe's folder).
AMD ships no Linux build: there the start screen installs a native `amd_fidelityfx_upscaler_vk.so`
made from the same DLL (`tools/build_fsr_native.sh`, `runtime/ui/fsr_install.mm`) into the data folder's `fsr/`.
FSR is off when the libraries are absent.
