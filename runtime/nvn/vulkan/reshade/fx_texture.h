// Longshot's fx_texture.h (GPL-3.0), used here under MIT per the owner's 2026-11-25 exception.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace rt::reshade {

struct TexturePixels {
    uint32_t width, height;
    std::vector<uint8_t> rgba;
};

// Resolved through fx_asset() and confined to `root` by FxFileScope, as Longshot does. ReShade textures are RGBA8,
// at most 4096 x 4096.
std::optional<TexturePixels> load_png(const std::filesystem::path& root, const std::filesystem::path& name,
                                      std::string& diagnostics);

}  // namespace rt::reshade
