// Longshot's fx_pipeline_cache.cpp (GPL-3.0), used here under MIT per the owner's 2026-11-25 exception.
#include "fx_pipeline_cache.h"

// vk.h and paths.h declare the runtime's C functions (vk.h's callers include it under extern "C", see
// runtime/nvn/vulkan/imgui_glue.cpp); the device and the data root come from there instead of Longshot's dev/vk_paths.
extern "C" {
#include "../../../paths.h"
#include "../vk.h"
}

#include <unistd.h>

#include <cstring>
#include <fstream>
#include <vector>

namespace rt::reshade {
namespace {

constexpr size_t file_limit = 16 * 1024 * 1024;

bool matches_device(const std::vector<char>& bytes) {
    VkPipelineCacheHeaderVersionOne header{};
    if (bytes.size() < sizeof(header)) return false;
    std::memcpy(&header, bytes.data(), sizeof(header));
    return header.headerSize >= sizeof(header) && header.headerSize <= bytes.size() &&
           header.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE && header.vendorID == g_vk.props.vendorID &&
           header.deviceID == g_vk.props.deviceID &&
           std::memcmp(header.pipelineCacheUUID, g_vk.props.pipelineCacheUUID, VK_UUID_SIZE) == 0;
}

}  // namespace

PipelineCache::PipelineCache() {
    const char* root = rt_data_root();
    if (root && *root) path_ = std::filesystem::path(root) / "cache" / "reshade_vulkan.bin";
    std::vector<char> bytes;
    if (!path_.empty()) {
        std::ifstream file(path_, std::ios::binary | std::ios::ate);
        const auto size = file.tellg();
        if (size > 0 && size <= static_cast<std::streamoff>(file_limit)) {
            bytes.resize(static_cast<size_t>(size));
            if (!file.seekg(0).read(bytes.data(), static_cast<std::streamsize>(bytes.size())) ||
                !matches_device(bytes))
                bytes.clear();
        }
    }
    VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    ci.initialDataSize = bytes.size();
    ci.pInitialData = bytes.data();
    if (vkCreatePipelineCache(g_vk.dev, &ci, nullptr, &cache_) != VK_SUCCESS && !bytes.empty()) {
        ci.initialDataSize = 0;
        ci.pInitialData = nullptr;
        (void)vkCreatePipelineCache(g_vk.dev, &ci, nullptr, &cache_);
    }
}

PipelineCache::~PipelineCache() {
    if (cache_) vkDestroyPipelineCache(g_vk.dev, cache_, nullptr);
}

void PipelineCache::save() const {
    if (!cache_ || path_.empty()) return;
    size_t size = 0;
    if (vkGetPipelineCacheData(g_vk.dev, cache_, &size, nullptr) != VK_SUCCESS || !size || size > file_limit) return;
    std::vector<char> bytes(size);
    if (vkGetPipelineCacheData(g_vk.dev, cache_, &size, bytes.data()) != VK_SUCCESS) return;
    std::error_code error;
    std::filesystem::create_directories(path_.parent_path(), error);
    if (error) return;
    auto temporary = path_;
    temporary += "." + std::to_string(getpid()) + ".tmp";
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(size));
    out.close();
    if (out) {
        std::filesystem::rename(temporary, path_, error);
        if (!error) return;
    }
    std::filesystem::remove(temporary, error);
}

}  // namespace rt::reshade
