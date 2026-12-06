// Longshot's fx_files.h (GPL-3.0), used here under MIT per the owner's 2026-11-25 exception.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace rt::reshade {

// Canonicalize before opening any asset, including includes produced by a preprocessor macro.
std::filesystem::path fx_asset(const std::filesystem::path& root, const std::filesystem::path& name);
std::filesystem::path fx_shader(const std::filesystem::path& root, const std::filesystem::path& name,
                                bool& ambiguous);
std::filesystem::path resolve_fx_include(const std::filesystem::path& source, const std::filesystem::path& name,
                                        const std::vector<std::filesystem::path>& includes);
bool read_fx_file(const std::filesystem::path& path, std::string& data, size_t limit = 2 * 1024 * 1024);

class FxFileScope {
public:
    explicit FxFileScope(const std::vector<std::filesystem::path>& roots);
    ~FxFileScope();
    FxFileScope(const FxFileScope&) = delete;
    FxFileScope& operator=(const FxFileScope&) = delete;

private:
    std::vector<std::filesystem::path> previous_;
};

}  // namespace rt::reshade
