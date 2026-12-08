// Longshot's fx_preset.cpp (GPL-3.0), used here under MIT per the owner's 2026-11-25 exception.
#include "fx_preset.h"
#include "fx_files.h"

#include <algorithm>

namespace rt::reshade {

namespace {
std::string_view trim(std::string_view text) {
    constexpr std::string_view whitespace = " \r\t";
    const auto first = text.find_first_not_of(whitespace);
    if (first == text.npos) return {};
    return text.substr(first, text.find_last_not_of(whitespace) - first + 1);
}

std::vector<std::string> split_list(std::string_view text) {
    // ReShade INI escapes a literal comma by doubling it.
    std::vector<std::string> list;
    std::string part;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != ',') {
            part += text[i];
        } else if (i + 1 < text.size() && text[i + 1] == ',') {
            part += ',';
            ++i;
        } else {
            list.emplace_back(trim(part));
            part.clear();
        }
    }
    if (!part.empty()) list.emplace_back(trim(part));
    return list;
}

FxTechnique technique(std::string_view text) {
    const auto at = text.rfind('@');
    if (at == text.npos) return {std::string(text), {}};
    return {std::string(text.substr(0, at)), std::string(text.substr(at + 1))};
}

void add_definitions(FxDefinitions& out, std::string_view text) {
    for (const auto& definition : split_list(text)) {
        const auto equals = definition.find('=');
        const auto key = trim(std::string_view(definition).substr(0, equals));
        if (key.empty()) continue;
        const auto value = (equals == definition.npos || equals + 1 == definition.size()) ? "1" : definition.substr(equals + 1);
        auto previous = std::find_if(out.begin(), out.end(), [&](const FxDefinitions::value_type& item) {
            return item.first == key;
        });
        if (previous != out.end()) previous->second = value;
        else out.emplace_back(key, value);
    }
}
}  // namespace

std::optional<FxPreset> parse_preset(std::string_view text, std::string& diagnostics) {
    diagnostics.clear();
    if (text.size() >= 3 && text.compare(0, 3, "\xef\xbb\xbf") == 0) text.remove_prefix(3);
    std::map<std::string, FxPresetSection, std::less<>> sections;
    std::string name;
    size_t begin = 0;
    while (begin <= text.size()) {
        const auto newline = text.find('\n', begin);
        const auto end = newline == text.npos ? text.size() : newline;
        const auto line = trim(text.substr(begin, end - begin));
        if (!line.empty() && line[0] != ';' && line[0] != '#') {
            if (line.size() >= 2 && line.front() == '[' && line.back() == ']') {
                name = trim(line.substr(1, line.size() - 2));
            } else {
                const auto equals = line.find('=');
                if (equals != line.npos) sections[name][std::string(trim(line.substr(0, equals)))] = trim(line.substr(equals + 1));
            }
        }
        if (newline == text.npos) break;
        begin = newline + 1;
    }

    auto root = sections.extract("");
    if (root.empty() || root.mapped().find("Techniques") == root.mapped().end()) {
        diagnostics = "The preset is missing Techniques";
        return std::nullopt;
    }

    FxPreset preset;
    const auto& color_space = root.mapped()["LongshotColorSpace"];
    if (color_space == "LinearHDR") preset.linear_hdr = true;
    else if (!color_space.empty() && color_space != "SDR") {
        diagnostics = "Unsupported LongshotColorSpace (use SDR or LinearHDR)";
        return std::nullopt;
    }
    add_definitions(preset.definitions, root.mapped()["PreprocessorDefinitions"]);
    std::vector<FxTechnique> enabled;
    for (const auto& id : split_list(root.mapped()["Techniques"])) {
        auto item = technique(id);
        if (item.name.empty() || (id.find('@') != id.npos && item.shader.empty())) {
            diagnostics = "Invalid ReShade technique identifier: " + id;
            return std::nullopt;
        }
        enabled.push_back(std::move(item));
    }
    for (const auto& id : split_list(root.mapped()["TechniqueSorting"])) {
        const auto order = technique(id);
        auto it = std::find(enabled.begin(), enabled.end(), order);
        if (it == enabled.end() && order.shader.empty() &&
            std::count_if(enabled.begin(), enabled.end(), [&](const FxTechnique& item) { return item.name == order.name; }) == 1)
            it = std::find_if(enabled.begin(), enabled.end(), [&](const FxTechnique& item) { return item.name == order.name; });
        if (it != enabled.end()) {
            preset.techniques.push_back(std::move(*it));
            enabled.erase(it);
        }
    }
    for (auto& item : enabled) preset.techniques.push_back(std::move(item));
    preset.shader_options = std::move(sections);
    return preset;
}

std::optional<FxPreset> load_preset(const std::filesystem::path& root, const std::filesystem::path& name,
                                    std::string& diagnostics) {
    const FxFileScope scope(std::vector<std::filesystem::path>{root});
    const auto file = fx_asset(root, name);
    std::string text;
    if (file.empty() || !read_fx_file(file, text)) {
        diagnostics = "Could not read the ReShade preset";
        return std::nullopt;
    }
    return parse_preset(text, diagnostics);
}

FxDefinitions preset_definitions(const FxPreset& preset, std::string_view shader) {
    FxDefinitions result = preset.definitions;
    if (auto section = preset.shader_options.find(shader); section != preset.shader_options.end()) {
        if (auto item = section->second.find("PreprocessorDefinitions"); item != section->second.end())
            add_definitions(result, item->second);
    }
    return result;
}

}  // namespace rt::reshade
