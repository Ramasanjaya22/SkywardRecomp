// Longshot's fx_texture.cpp (GPL-3.0), used here under MIT per the owner's 2026-11-25 exception.
#include "fx_texture.h"
#include "fx_files.h"

#include "../../texpack_packs.h"

namespace rt::reshade {

std::optional<TexturePixels> load_png(const std::filesystem::path& root, const std::filesystem::path& name,
                                      std::string& diagnostics) {
    const auto real = fx_asset(root, name);
    if (real.empty()) {
        const auto text = name.u8string();
        diagnostics = "Missing texture " + text + " in reshade/textures";
        return std::nullopt;
    }
    // Longshot read the bytes itself and handed them to stb_image. The runtime's own PNG decoder takes the path, so
    // the scope check and the 16 MiB limit stay on read_fx_file() and the decode runs on the same confined file.
    const FxFileScope scope(std::vector<std::filesystem::path>{root});
    std::string bytes;
    if (!read_fx_file(real, bytes, 16 * 1024 * 1024)) {
        diagnostics = "Cannot read ReShade PNG (file limit 16 MiB)";
        return std::nullopt;
    }
    const auto utf8 = real.u8string();
    // The header check keeps a declared size over 4096 from decoding at all (the decoder itself allows 16384), which
    // is the same limit stb was built with (STBI_MAX_DIMENSIONS 4096).
    uint32_t width = 0, height = 0;
    if (!texpack_packs_png_dims(utf8.c_str(), &width, &height) || width > 4096 || height > 4096) {
        diagnostics = "ReShade textures must be valid PNG images up to 4096 x 4096";
        return std::nullopt;
    }
    TexPackPng png{};
    if (!texpack_packs_png_load(utf8.c_str(), &png) || !png.rgba || !png.w || !png.h || png.w > 4096 ||
        png.h > 4096) {
        texpack_packs_png_free(&png);
        diagnostics = "ReShade textures must be valid PNG images up to 4096 x 4096";
        return std::nullopt;
    }
    TexturePixels pixels{png.w, png.h, {}};
    pixels.rgba.assign(png.rgba, png.rgba + static_cast<size_t>(png.w) * png.h * 4);
    texpack_packs_png_free(&png);
    return pixels;
}

}  // namespace rt::reshade
