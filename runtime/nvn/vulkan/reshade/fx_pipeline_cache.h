// Longshot's fx_pipeline_cache.h (GPL-3.0), used here under MIT per the owner's 2026-11-25 exception.
#pragma once

#include <vulkan/vulkan.h>

#include <filesystem>

namespace rt::reshade {

// The ReShade pipelines' cache: <data root>/cache/reshade_vulkan.bin, kept only when its header names this device.
class PipelineCache {
public:
    PipelineCache();
    ~PipelineCache();
    PipelineCache(const PipelineCache&) = delete;
    PipelineCache& operator=(const PipelineCache&) = delete;

    VkPipelineCache handle() const { return cache_; }
    void save() const;

private:
    std::filesystem::path path_;
    VkPipelineCache cache_{};
};

}  // namespace rt::reshade
