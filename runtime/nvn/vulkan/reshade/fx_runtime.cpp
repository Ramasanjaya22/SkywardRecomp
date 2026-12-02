// Longshot's fx_runtime.cpp (GPL-3.0), used here under MIT per the owner's 2026-11-25 exception.
#include "fx_runtime.h"

#include "fx_files.h"
#include "fx_pipeline_cache.h"
#include "fx_preset.h"
#include "fx_texture.h"

// vk.h, record.h and paths.h declare the runtime's C functions (see fx_pipeline_cache.cpp); the device, the recorder
// and the data root come from there instead of Longshot's dev/vk_internal.h and vk_paths.h.
extern "C" {
#include "../../../paths.h"
#include "../record.h"
#include "../vk.h"
}

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

namespace rt::reshade {

std::atomic<bool> enabled{false};
std::atomic<bool> needs_tick{false};
std::atomic<bool> depth_requested{false};

namespace {

namespace fs = std::filesystem;
constexpr int user_preset = 1;  // the only preset here: the file named by presets/selected.txt
// The backend has no VK_KHR_push_descriptor: Longshot's per-pass push set is a regular set allocated from the current
// submission (vk_alloc_set) and written through rec_UpdateDescriptorSets, so the real limit is the backend's descriptor
// sets, not dev.max_push_descriptors. A pass with more sampled textures than render() writes at once is refused.
constexpr size_t max_sampled_textures = 16;
constexpr VkFormat sdr_format = VK_FORMAT_R8G8B8A8_SRGB;
constexpr VkFormat code_format = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat hdr_format = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkShaderStageFlags graphics = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
constexpr VkImageSubresourceLayers color_layers{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
static std::atomic<bool> preview_bypassed{false};
static DepthProvider depth_provider = nullptr;

struct Scene {
    uint32_t width, height;
    VkFormat format;
    bool hdr;
    bool operator==(const Scene& other) const {
        return width == other.width && height == other.height && format == other.format && hdr == other.hdr;
    }
    bool operator!=(const Scene& other) const { return !(*this == other); }
};

struct Image {
    VkImage image{};
    VmaAllocation allocation{};
    VkImageView code{}, srgb{};
    VkFormat code_view_format = code_format;
    uint32_t width = 0, height = 0;

    ~Image() {
        if (code) vkDestroyImageView(g_vk.dev, code, nullptr);
        if (srgb) vkDestroyImageView(g_vk.dev, srgb, nullptr);
        if (image) vmaDestroyImage(g_vk.vma, image, allocation);
    }
    Image() = default;
    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;

    bool make(uint32_t w, uint32_t h, VkImageUsageFlags usage, bool fp16 = false) {
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        if (!fp16) ci.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = fp16 ? hdr_format : sdr_format;
        ci.extent = {w, h, 1};
        this->width = w;
        this->height = h;
        ci.mipLevels = ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.usage = usage;
        ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VmaAllocationCreateInfo ai{};
        ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        if (vmaCreateImage(g_vk.vma, &ci, &ai, &image, &allocation, nullptr) != VK_SUCCESS) return false;
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = image;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        code_view_format = vi.format = fp16 ? hdr_format : code_format;
        if (vkCreateImageView(g_vk.dev, &vi, nullptr, &code) != VK_SUCCESS) return false;
        if (fp16) return true;
        vi.format = sdr_format;
        return vkCreateImageView(g_vk.dev, &vi, nullptr, &srgb) == VK_SUCCESS;
    }
};

struct Buffer {
    VkBuffer buffer{};
    VmaAllocation allocation{};
    ~Buffer() {
        if (buffer) vmaDestroyBuffer(g_vk.vma, buffer, allocation);
    }
    Buffer() = default;
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    bool make(const uint8_t* bytes, size_t size, VkBufferUsageFlags usage) {
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = size;
        bi.usage = usage;
        bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        VmaAllocationCreateInfo ai{};
        ai.usage = VMA_MEMORY_USAGE_AUTO;
        ai.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
        if (vmaCreateBuffer(g_vk.vma, &bi, &ai, &buffer, &allocation, nullptr) != VK_SUCCESS) return false;
        void* map = nullptr;
        if (vmaMapMemory(g_vk.vma, allocation, &map) != VK_SUCCESS) return false;
        std::memcpy(map, bytes, size);
        vmaUnmapMemory(g_vk.vma, allocation);
        return vmaFlushAllocation(g_vk.vma, allocation, 0, size) == VK_SUCCESS;
    }
};

struct Binding {
    uint32_t binding;
    VkSampler sampler;
    bool srgb;
    bool depth;
    const Image* image;  // null for this pass's COLOR input
};

struct Pass {
    std::vector<Binding> bindings;
    VkDescriptorSetLayout samples{};
    VkPipelineLayout layout{};
    VkPipeline pipeline{};
    VkBuffer uniform_buffer{};  // set 0, binding 0 (this effect's uniforms)
    VkDeviceSize uniform_size = 0;
    bool srgb_write = false;
    bool copy_scene = false;
    VkAttachmentLoadOp load = VK_ATTACHMENT_LOAD_OP_CLEAR;
    Image* target = nullptr;  // null for the ping-pong scene buffer

    ~Pass() {
        if (pipeline) vkDestroyPipeline(g_vk.dev, pipeline, nullptr);
        if (layout) vkDestroyPipelineLayout(g_vk.dev, layout, nullptr);
        if (samples) vkDestroyDescriptorSetLayout(g_vk.dev, samples, nullptr);
        for (const auto& b : bindings) vkDestroySampler(g_vk.dev, b.sampler, nullptr);
    }
};

struct Resource {
    Image image;
    std::unique_ptr<Buffer> upload;
    bool ready = false;  // a file or a target written by an earlier pass of this effect
};

struct Program {
    Scene scene{};
    Image scene_ping[2];
    bool initialized = false;
    bool depth = false;
    uint64_t uploaded_at = 0;
    size_t resource_bytes = 0;
    VkDescriptorSetLayout uniforms{};
    std::vector<std::unique_ptr<Buffer>> buffers;
    std::vector<std::unique_ptr<Resource>> resources;
    std::vector<std::unique_ptr<Pass>> passes;

    ~Program() {
        passes.clear();
        if (uniforms) vkDestroyDescriptorSetLayout(g_vk.dev, uniforms, nullptr);
    }
};

struct Request {
    int preset = 0;
    std::string name;
    uint64_t revision = 0;
};

struct Prepared {
    uint64_t revision;
    Scene scene;
    std::unique_ptr<Program> program;
    std::string message;
};

struct State {
    std::mutex mutex;
    Request request;
    std::string message;
    std::future<Prepared> work;
    std::optional<std::pair<uint64_t, Scene>> attempted;
    std::unique_ptr<Program> active;
    uint64_t active_revision = 0;
    std::optional<uint64_t> preview_start;
    bool show_requested_only = false;
    std::vector<std::pair<uint64_t, std::unique_ptr<Program>>> retired;
};

State& state() {
    // As for the renderer's other long-lived Vulkan state, the process owns the device and this state.
    static auto* const instance = new State;
    return *instance;
}

fs::path user_root() {
    const char* root = rt_data_root();
    if (!root || !*root) return {};
    return fs::u8path(root) / "reshade";
}

std::string utf8(const fs::path& path) { return path.u8string(); }  // C++17: u8string() is std::string

std::string read_selection() {
    const auto root = user_root();
    if (root.empty()) return {};
    const auto path = fx_asset(root, fs::u8path("selected.txt"));
    if (path.empty()) return {};
    const std::vector<fs::path> roots{root};
    const FxFileScope scope(roots);
    std::string name;
    if (!read_fx_file(path, name) || name.size() > 255 || name.find_first_of("/\\\r\n:") != name.npos) return {};
    return name;
}

bool blend_or_mask(const reshadefx::pass& pass) {
    return pass.blend_enable[0] || pass.render_target_write_mask[0] != 0xf;
}

bool graphics_pass(const reshadefx::pass& pass, const Scene& scene) {
    const bool scene_target = pass.render_target_names[0].empty();
    return pass.cs_entry_point.empty() && !pass.vs_entry_point.empty() && !pass.ps_entry_point.empty() &&
           pass.num_vertices == 3 && pass.topology == reshadefx::primitive_topology::triangle_list &&
           pass.storage_bindings.empty() && !pass.stencil_enable &&
           std::all_of(std::begin(pass.render_target_names) + 1, std::end(pass.render_target_names),
                       [](const auto& name) { return name.empty(); }) &&
           (!scene_target || ((!pass.viewport_width || pass.viewport_width == scene.width) &&
                              (!pass.viewport_height || pass.viewport_height == scene.height)));
}

VkBlendFactor blend_factor(reshadefx::blend_factor factor) {
    constexpr VkBlendFactor factors[] = {
        VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE,
        VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
        VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
        VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
    };
    const auto index = static_cast<unsigned>(factor);
    return index < sizeof(factors) / sizeof(factors[0]) ? factors[index] : VK_BLEND_FACTOR_MAX_ENUM;
}

VkBlendOp blend_op(reshadefx::blend_op op) {
    constexpr VkBlendOp ops[] = {VK_BLEND_OP_ADD, VK_BLEND_OP_SUBTRACT, VK_BLEND_OP_REVERSE_SUBTRACT,
                                 VK_BLEND_OP_MIN, VK_BLEND_OP_MAX};
    const auto index = static_cast<unsigned>(op) - 1;
    return index < sizeof(ops) / sizeof(ops[0]) ? ops[index] : VK_BLEND_OP_MAX_ENUM;
}

template <class T>
bool number(std::string_view value, uint8_t* to) {
    T x{};
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.remove_suffix(1);
    if (value.empty()) return false;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), x);
    if (error != std::errc{} || end != value.data() + value.size()) return false;
    if constexpr (std::is_same<T, float>::value)
        if (!std::isfinite(x)) return false;
    std::memcpy(to, &x, sizeof(x));
    return true;
}

bool uniform_bytes(const reshadefx::uniform& u, const FxPresetSection* values, std::vector<uint8_t>& bytes) {
    const auto count = u.type.rows;
    bool from_source = false;
    for (const auto& annotation : u.annotations) {
        if (annotation.name == "source") from_source = true;
    }
    if (!u.type.is_numeric() || u.type.is_array() || u.type.is_matrix() || count < 1 || count > 4 ||
        u.offset > bytes.size() || count * 4 > bytes.size() - u.offset || from_source) return false;
    auto* dst = bytes.data() + u.offset;
    if (u.has_initializer_value) std::memcpy(dst, u.initializer_value.as_uint, count * 4);
    if (!values) return true;
    const auto preset = values->find(u.name);
    if (preset == values->end()) return true;
    std::string_view value = preset->second;
    for (size_t i = 0; i < count; ++i) {
        const auto comma = value.find(',');
        if ((i + 1 == count) != (comma == value.npos)) return false;
        const auto item = value.substr(0, comma);
        const bool written = u.type.is_floating_point() ? number<float>(item, dst) :
                             u.type.is_signed() ? number<int32_t>(item, dst) : number<uint32_t>(item, dst);
        if (!written) return false;
        dst += 4;
        if (comma != value.npos) value.remove_prefix(comma + 1);
    }
    return true;
}

// The effect's uniform values live in a host-visible buffer bound at set 0. Longshot wrote one descriptor set from
// its own pool here; the backend's sets belong to a submission, so the set is made in render() and this keeps the
// bytes instead.
bool make_uniforms(Program& p, const FxEffect& effect, const FxPresetSection* values, VkBuffer& buffer,
                   VkDeviceSize& size, std::string& error) {
    if (!effect.module.total_uniform_size) return true;
    if (effect.module.total_uniform_size > 16384) return false;
    std::vector<uint8_t> bytes(effect.module.total_uniform_size);
    for (const auto& u : effect.module.uniforms) {
        if (!uniform_bytes(u, values, bytes)) {
            error = "Unsupported or invalid uniform " + u.name;
            return false;
        }
    }
    auto data = std::make_unique<Buffer>();
    if (!data->make(bytes.data(), bytes.size(), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT)) return false;
    buffer = data->buffer;
    size = static_cast<VkDeviceSize>(bytes.size());
    p.buffers.push_back(std::move(data));
    return true;
}

VkSamplerAddressMode address(reshadefx::texture_address_mode mode) {
    switch (mode) {
    case reshadefx::texture_address_mode::wrap: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    case reshadefx::texture_address_mode::mirror: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case reshadefx::texture_address_mode::border: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    default: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    }
}

using Resources = std::map<std::string, Resource*, std::less<>>;

const reshadefx::texture* find_texture(const FxEffect& effect, const std::string& unique_name) {
    for (const auto& tex : effect.module.textures)
        if (tex.unique_name == unique_name) return &tex;
    return nullptr;
}

Resource* make_resource(Program& p, Resources& resources, const reshadefx::texture& tex,
                        const fs::path& root, std::string& error) {
    if (auto it = resources.find(tex.unique_name); it != resources.end()) return it->second;
    const bool fp16 = tex.format == reshadefx::texture_format::rgba16f;
    if (!tex.semantic.empty() || tex.type != reshadefx::texture_type::texture_2d || tex.levels != 1 || tex.storage_access ||
        (!fp16 && tex.format != reshadefx::texture_format::rgba8) ||
        !tex.width || !tex.height || tex.width > 4096 || tex.height > 4096) {
        error = "Unsupported texture format or dimensions for " + tex.name + " (requires 2D RGBA8 or RGBA16F)";
        return nullptr;
    }
    const reshadefx::annotation* source = nullptr;
    for (const auto& annotation : tex.annotations)
        if (annotation.name == "source") source = &annotation;
    const auto bytes = size_t(tex.width) * tex.height * (fp16 ? 8 : 4);
    if (p.resources.size() >= 24 || p.resource_bytes + bytes > 128 * 1024 * 1024) {
        error = "ReShade resources exceed the preset limit";
        return nullptr;
    }
    auto res = std::make_unique<Resource>();
    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT;
    if (source) {
        if (tex.render_target || fp16) {
            error = "PNG sources require a read-only RGBA8 texture";
            return nullptr;
        }
        const auto pixels = load_png(root, fs::u8path(source->value.string_data), error);
        if (!pixels) return nullptr;
        if (pixels->width != tex.width || pixels->height != tex.height) {
            error = "Texture dimensions do not match " + tex.name;
            return nullptr;
        }
        res->upload = std::make_unique<Buffer>();
        if (!res->upload->make(pixels->rgba.data(), pixels->rgba.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) return nullptr;
        res->ready = true;
        usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    } else if (tex.render_target) {
        usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    } else {
        error = "Texture " + tex.name + " requires a PNG source or a render pass";
        return nullptr;
    }
    if (fp16) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(g_vk.phys, hdr_format, &properties);
        constexpr auto required = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        if ((properties.optimalTilingFeatures & required) != required) return nullptr;
    }
    if (!res->image.make(tex.width, tex.height, usage, fp16)) return nullptr;
    auto* resource = res.get();
    p.resource_bytes += bytes;
    p.resources.push_back(std::move(res));
    resources.emplace(tex.unique_name, resource);
    return resource;
}

bool make_bindings(Program& program, Pass& out, const FxEffect& effect, const reshadefx::pass& in,
                   Resources& resources, const fs::path& root, std::string& error) {
    if (in.sampler_bindings.size() > max_sampled_textures) return false;
    std::vector<VkDescriptorSetLayoutBinding> bindings;
    for (const auto& binding : in.sampler_bindings) {
        const auto& s = effect.module.samplers.at(binding.index);
        const auto* texture = find_texture(effect, s.texture_name);
        if (!texture || (!texture->semantic.empty() && texture->semantic != "COLOR" && texture->semantic != "DEPTH")) {
            error = "Unsupported texture input " + (texture ? texture->semantic : s.texture_name);
            return false;
        }
        const bool depth = texture->semantic == "DEPTH";
        if (depth && s.srgb) {
            error = "Depth is a linear scalar texture";
            return false;
        }
        program.depth |= depth;
        if (program.scene.hdr && texture->semantic == "COLOR" && s.srgb) {
            error = "Linear HDR COLOR cannot be sampled as sRGB";
            return false;
        }
        const Image* image = nullptr;
        if (texture->semantic.empty()) {
            auto* resource = make_resource(program, resources, *texture, root, error);
            if (!resource) return false;
            image = &resource->image;
            if (s.srgb && !image->srgb) {
                error = "RGBA16F texture " + texture->name + " cannot be sampled as sRGB";
                return false;
            }
            if (!resource->ready || image == out.target) {
                error = "Pass reads " + texture->name + " before it has a separate output to sample";
                return false;
            }
        }
        if (s.filter == reshadefx::filter_mode::anisotropic) return false;
        const auto filter = static_cast<unsigned>(s.filter);
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.minFilter = (!depth && (filter & 0x10)) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        si.magFilter = (!depth && (filter & 0x4)) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        si.mipmapMode = (!depth && (filter & 1)) ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        si.addressModeU = address(s.address_u);
        si.addressModeV = address(s.address_v);
        si.addressModeW = address(s.address_w);
        VkSampler sampler{};
        if (vkCreateSampler(g_vk.dev, &si, nullptr, &sampler) != VK_SUCCESS) return false;
        out.bindings.push_back({binding.entry_point_binding, sampler, s.srgb, depth, image});
        bindings.push_back({binding.entry_point_binding, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, graphics, nullptr});
    }
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = static_cast<uint32_t>(bindings.size());
    li.pBindings = bindings.data();
    return vkCreateDescriptorSetLayout(g_vk.dev, &li, nullptr, &out.samples) == VK_SUCCESS;
}

bool make_pipeline(Program& p, Pass& pass, const FxEffect& effect, const reshadefx::pass& in,
                   VkPipelineCache cache, unsigned& cache_hits) {
    const VkDescriptorSetLayout sets[] = {p.uniforms, pass.samples};
    VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    li.setLayoutCount = 2;
    li.pSetLayouts = sets;
    if (vkCreatePipelineLayout(g_vk.dev, &li, nullptr, &pass.layout) != VK_SUCCESS) return false;

    struct Modules {
        VkShaderModule modules[2]{};
        ~Modules() {
            for (auto module : modules)
                if (module) vkDestroyShaderModule(g_vk.dev, module, nullptr);
        }
    } modules;
    const std::string* names[] = {&in.vs_entry_point, &in.ps_entry_point};
    VkPipelineShaderStageCreateInfo stages[2]{};
    for (int i = 0; i < 2; i++) {
        const FxShader* shader = nullptr;
        for (const auto& candidate : effect.shaders)
            if (candidate.name == *names[i]) shader = &candidate;
        if (!shader) return false;
        VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        sm.codeSize = shader->spirv.size() * sizeof(uint32_t);
        sm.pCode = shader->spirv.data();
        if (vkCreateShaderModule(g_vk.dev, &sm, nullptr, &modules.modules[i]) != VK_SUCCESS) return false;
        stages[i] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = modules.modules[i];
        stages[i].pName = shader->name.c_str();
    }

    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState blend{};
    blend.colorWriteMask = in.render_target_write_mask[0] & 0xf;
    blend.blendEnable = in.blend_enable[0];
    blend.srcColorBlendFactor = blend_factor(in.source_color_blend_factor[0]);
    blend.dstColorBlendFactor = blend_factor(in.dest_color_blend_factor[0]);
    blend.colorBlendOp = blend_op(in.color_blend_op[0]);
    blend.srcAlphaBlendFactor = blend_factor(in.source_alpha_blend_factor[0]);
    blend.dstAlphaBlendFactor = blend_factor(in.dest_alpha_blend_factor[0]);
    blend.alphaBlendOp = blend_op(in.alpha_blend_op[0]);
    if (blend.srcColorBlendFactor == VK_BLEND_FACTOR_MAX_ENUM || blend.dstColorBlendFactor == VK_BLEND_FACTOR_MAX_ENUM ||
        blend.srcAlphaBlendFactor == VK_BLEND_FACTOR_MAX_ENUM || blend.dstAlphaBlendFactor == VK_BLEND_FACTOR_MAX_ENUM ||
        blend.colorBlendOp == VK_BLEND_OP_MAX_ENUM || blend.alphaBlendOp == VK_BLEND_OP_MAX_ENUM) return false;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &blend;
    const VkDynamicState dynamics[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    ds.dynamicStateCount = 2;
    ds.pDynamicStates = dynamics;
    const auto& output = pass.target ? *pass.target : p.scene_ping[0];
    const VkFormat format = pass.srgb_write ? sdr_format : output.code_view_format;
    if (blend.blendEnable) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(g_vk.phys, format, &properties);
        if (!(properties.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT)) return false;
    }
    VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    ri.colorAttachmentCount = 1;
    ri.pColorAttachmentFormats = &format;
    VkGraphicsPipelineCreateInfo gi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    VkPipelineCreationFeedback feedback{};
    VkPipelineCreationFeedbackCreateInfo feedback_info{VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO};
    feedback_info.pNext = &ri;
    feedback_info.pPipelineCreationFeedback = &feedback;
    gi.pNext = &feedback_info;
    gi.stageCount = 2;
    gi.pStages = stages;
    gi.pVertexInputState = &vi;
    gi.pInputAssemblyState = &ia;
    gi.pViewportState = &vp;
    gi.pRasterizationState = &rs;
    gi.pMultisampleState = &ms;
    gi.pColorBlendState = &cb;
    gi.pDynamicState = &ds;
    gi.layout = pass.layout;
    const bool made = vkCreateGraphicsPipelines(g_vk.dev, cache, 1, &gi, nullptr, &pass.pipeline) == VK_SUCCESS;
    if (made && (feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT)) ++cache_hits;
    return made;
}

bool make_targets(Program& p) {
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(g_vk.phys, p.scene.format, &properties);
    constexpr auto blit = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
    if ((properties.optimalTilingFeatures & blit) != blit) return false;
    vkGetPhysicalDeviceFormatProperties(g_vk.phys, p.scene.hdr ? hdr_format : sdr_format, &properties);
    constexpr auto color = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if ((properties.optimalTilingFeatures & (blit | color)) != (blit | color)) return false;
    vkGetPhysicalDeviceFormatProperties(g_vk.phys, p.scene.hdr ? hdr_format : code_format, &properties);
    if ((properties.optimalTilingFeatures & color) != color) return false;
    for (auto& image : p.scene_ping) {
        if (!image.make(p.scene.width, p.scene.height, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                                              VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                        p.scene.hdr)) return false;
    }
    VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, graphics, nullptr};
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 1;
    li.pBindings = &binding;
    return vkCreateDescriptorSetLayout(g_vk.dev, &li, nullptr, &p.uniforms) == VK_SUCCESS;
}

Prepared prepare(Request request, Scene scene) {
    const auto start = std::chrono::steady_clock::now();
    Prepared result{request.revision, scene, {}, {}};
    try {
        const auto root = user_root();
        if (root.empty()) {
            result.message = "No data folder for ReShade presets";
            return result;
        }
        const auto shaders = root / shaders_folder;
        const auto preset = load_preset(root / presets_folder, fs::u8path(request.name), result.message);
        if (!preset) return result;
        if (scene.hdr != preset->linear_hdr) {
            result.message = scene.hdr ? "This preset is SDR, but the output is HDR" : "This preset needs HDR output";
            return result;
        }
        if (preset->techniques.empty() || preset->techniques.size() > 32) {
            result.message = "Select a preset with 1 to 32 enabled techniques";
            return result;
        }
        auto program = std::make_unique<Program>();
        program->scene = scene;
        if (!make_targets(*program)) {
            result.message = "Cannot make the ReShade targets on this device";
            return result;
        }
        const FxCompileOptions options{scene.width, scene.height, 60000, scene.hdr ? 2u : 1u,
                                       scene.hdr ? 10u : 28u, scene.hdr ? 16u : 8u};
        struct Compiled {
            FxEffect effect;
            VkBuffer uniform_buffer;
            VkDeviceSize uniform_size;
            Resources resources;
        };
        std::map<std::string, Compiled, std::less<>> compiled;
        const PipelineCache cache;
        unsigned cache_hits = 0;
        for (auto id : preset->techniques) {
            const bool unnamed_file = id.shader.empty();
            if (unnamed_file) id.shader = id.name + ".fx";
            auto it = compiled.find(id.shader);
            if (it == compiled.end()) {
                bool ambiguous = false;
                const auto path = fx_shader(shaders, fs::u8path(id.shader), ambiguous);
                if (path.empty()) {
                    if (ambiguous) result.message = "More than one " + id.shader + "; give the shader's relative path";
                    else if (unnamed_file) result.message = "Name the shader explicitly as " + id.name + "@shader.fx";
                    else result.message = "Missing shader " + id.shader + " in reshade/shaders";
                    return result;
                }
                const auto filename = utf8(path.filename());
                auto effect = compile_fx(path, std::vector<fs::path>{shaders}, options, result.message,
                                         preset_definitions(*preset, filename));
                if (!effect) return result;
                VkBuffer uniform_buffer{};
                VkDeviceSize uniform_size = 0;
                const auto settings = preset->shader_options.find(filename);
                result.message = "Cannot prepare uniforms for " + id.shader;
                if (!make_uniforms(*program, *effect, settings == preset->shader_options.end() ? nullptr : &settings->second,
                                   uniform_buffer, uniform_size, result.message)) return result;
                it = compiled.emplace(id.shader, Compiled{std::move(*effect), uniform_buffer, uniform_size, {}}).first;
            }
            auto& info = it->second;
            const reshadefx::technique* tech = nullptr;
            for (const auto& candidate : info.effect.module.techniques)
                if (candidate.name == id.name) tech = &candidate;
            if (!tech || tech->passes.empty()) {
                result.message = "Missing technique " + id.name + " in " + id.shader;
                return result;
            }
            for (const auto& source : tech->passes) {
                if (!graphics_pass(source, scene) || program->passes.size() >= 64) {
                    result.message = "Unsupported pass in " + id.name + " (requires a fullscreen graphics pass)";
                    return result;
                }
                if (scene.hdr && source.render_target_names[0].empty() && source.srgb_write_enable) {
                    result.message = "Linear HDR output cannot use SRGBWriteEnable";
                    return result;
                }
                auto pass = std::make_unique<Pass>();
                pass->srgb_write = source.srgb_write_enable;
                pass->uniform_buffer = info.uniform_buffer;
                pass->uniform_size = info.uniform_size;
                result.message = "Cannot create Vulkan pipeline for " + id.name;
                Resource* target = nullptr;
                if (!source.render_target_names[0].empty()) {
                    const auto* texture = find_texture(info.effect, source.render_target_names[0]);
                    if (!texture) return result;
                    target = make_resource(*program, info.resources, *texture, root / textures_folder, result.message);
                    if (!target || target->upload || (source.viewport_width && source.viewport_width != target->image.width) ||
                        (source.viewport_height && source.viewport_height != target->image.height)) return result;
                    pass->target = &target->image;
                    if (pass->srgb_write && !target->image.srgb) {
                        result.message = "RGBA16F target " + texture->name + " cannot use SRGBWriteEnable";
                        return result;
                    }
                }
                if (!source.clear_render_targets && blend_or_mask(source)) {
                    pass->copy_scene = !target;
                    if (!target || target->ready) pass->load = VK_ATTACHMENT_LOAD_OP_LOAD;
                }
                if (!make_bindings(*program, *pass, info.effect, source, info.resources, root / textures_folder,
                                   result.message) ||
                    !make_pipeline(*program, *pass, info.effect, source, cache.handle(), cache_hits)) return result;
                if (target) target->ready = true;
                program->passes.push_back(std::move(pass));
            }
        }
        bool scene_written = false;
        for (const auto& pass : program->passes)
            if (pass->target == nullptr) scene_written = true;
        if (!scene_written) {
            result.message = "The preset does not write to the gameplay scene";
            return result;
        }
        cache.save();
        const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start);
        fprintf(stderr, "[vk] ReShade: prepared in %.1f ms, Vulkan pipeline cache %u/%zu hits\n", elapsed.count(),
                cache_hits, program->passes.size());
        result.program = std::move(program);
        result.message = scene.hdr ? "Ready for linear HDR gameplay" : "Ready for SDR gameplay";
    } catch (const std::exception& e) {
        result.message = e.what();
    }
    return result;
}

void retire(State& s) {
    if (s.active) s.retired.emplace_back(vk_pending_seq(), std::move(s.active));
}

void blit(VkCommandBuffer cmd, VkImage from, VkImage to, const Scene& scene) {
    const VkOffset3D end{static_cast<int32_t>(scene.width), static_cast<int32_t>(scene.height), 1};
    const VkImageBlit region{color_layers, {{0, 0, 0}, end}, color_layers, {{0, 0, 0}, end}};
    rec_CmdBlitImage(cmd, from, VK_IMAGE_LAYOUT_GENERAL, to, VK_IMAGE_LAYOUT_GENERAL, 1, &region, VK_FILTER_NEAREST);
}

void render(VkCommandBuffer cmd, Program& p, VkImage image, VkImageView depth) {
    if (!p.initialized) {
        std::vector<VkImageMemoryBarrier2> barriers;
        auto transition = [&](VkImage handle) {
            VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = handle;
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            barriers.push_back(barrier);
        };
        for (const auto& ping : p.scene_ping) transition(ping.image);
        for (const auto& resource : p.resources) transition(resource->image.image);
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount = static_cast<uint32_t>(barriers.size());
        dependency.pImageMemoryBarriers = barriers.data();
        rec_CmdPipelineBarrier2(cmd, &dependency);
        for (const auto& resource : p.resources) {
            if (!resource->upload) continue;
            VkBufferImageCopy copy{};
            copy.imageSubresource = color_layers;
            copy.imageExtent = {resource->image.width, resource->image.height, 1};
            rec_CmdCopyBufferToImage(cmd, resource->upload->buffer, resource->image.image, VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
        }
        p.uploaded_at = vk_pending_seq();
        if (p.uploaded_at) needs_tick.store(true, std::memory_order_release);
        p.initialized = true;
        fprintf(stderr, "[vk] ReShade: recording %zu pass(es) at %ux%u before the HUD (%s%s)\n", p.passes.size(),
                p.scene.width, p.scene.height, p.scene.hdr ? "linear HDR" : "SDR",
                p.depth ? ", gameplay depth" : "");
    }
    vk_full_barrier(cmd);
    blit(cmd, image, p.scene_ping[0].image, p.scene);
    unsigned read = 0;
    for (const auto& pass : p.passes) {
        vk_full_barrier(cmd);
        const auto& input = p.scene_ping[read];
        const auto& output = pass->target ? *pass->target : p.scene_ping[read ^ 1];
        const auto width = output.width, height = output.height;
        if (pass->copy_scene) {
            const VkImageCopy copy{color_layers, {}, color_layers, {}, {width, height, 1}};
            rec_CmdCopyImage(cmd, input.image, VK_IMAGE_LAYOUT_GENERAL, output.image, VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
            vk_full_barrier(cmd);
        }
        // Set 0: this effect's uniforms. Set 1: the pass's sampled textures. Both belong to this submission; the
        // backend's descriptor sets are written and bound through rec_* (record.c's recorder thread makes the calls).
        VkDescriptorSet uniform_set{};
        if (pass->uniform_buffer) {
            uniform_set = vk_alloc_set(p.uniforms);
            const VkDescriptorBufferInfo info{pass->uniform_buffer, 0, pass->uniform_size};
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet = uniform_set;
            write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            write.descriptorCount = 1;
            write.pBufferInfo = &info;
            rec_UpdateDescriptorSets(1, &write);
        }
        std::array<VkDescriptorImageInfo, max_sampled_textures> images{};
        std::array<VkWriteDescriptorSet, max_sampled_textures> writes{};
        for (size_t i = 0; i < pass->bindings.size(); ++i) {
            const auto& b = pass->bindings[i];
            const auto& texture = b.image ? *b.image : input;
            images[i] = {b.sampler, b.depth ? depth : b.srgb ? texture.srgb : texture.code, VK_IMAGE_LAYOUT_GENERAL};
            auto& w = writes[i];
            w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstBinding = b.binding;
            w.descriptorCount = 1;
            w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            w.pImageInfo = &images[i];
        }
        VkDescriptorSet sample_set{};
        if (!pass->bindings.empty()) {
            sample_set = vk_alloc_set(pass->samples);
            for (size_t i = 0; i < pass->bindings.size(); ++i) writes[i].dstSet = sample_set;
            rec_UpdateDescriptorSets(static_cast<uint32_t>(pass->bindings.size()), writes.data());
        }
        VkRenderingAttachmentInfo attachment{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        attachment.imageView = pass->srgb_write ? output.srgb : output.code;
        attachment.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        attachment.loadOp = pass->load;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea.extent = {width, height};
        ri.layerCount = ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &attachment;
        rec_CmdBeginRendering(cmd, &ri);
        const VkViewport viewport{0.0f, float(height), float(width), -float(height), 0.0f, 1.0f};
        const VkRect2D scissor{{0, 0}, {width, height}};
        rec_CmdSetViewport(cmd, 0, 1, &viewport);
        rec_CmdSetScissor(cmd, 0, 1, &scissor);
        rec_CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pass->pipeline);
        if (uniform_set)
            rec_CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pass->layout, 0, 1, &uniform_set, 0, nullptr);
        if (sample_set)
            rec_CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pass->layout, 1, 1, &sample_set, 0, nullptr);
        rec_CmdDraw(cmd, 3, 1, 0, 0);
        rec_CmdEndRendering(cmd);
        if (!pass->target) read ^= 1;
    }
    vk_full_barrier(cmd);
    blit(cmd, p.scene_ping[read].image, image, p.scene);
    vk_full_barrier(cmd);
}

}  // namespace

void preview_bypass(bool bypass) { preview_bypassed.store(bypass, std::memory_order_relaxed); }

static void request_preset(State& s, int preset, std::string name, bool reload, bool exact) {
    s.show_requested_only = exact;
    if (!reload && s.request.preset == preset && s.request.name == name) return;
    s.request = {preset, std::move(name), s.request.revision + 1};
    s.message = preset ? "Waiting for the gameplay scene" : "Off";
    enabled.store(preset != 0, std::memory_order_release);
    if (!preset) depth_requested.store(false, std::memory_order_release);
    needs_tick.store(true, std::memory_order_release);
}

void select_off() {
    auto& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.request.preset && !enabled.load(std::memory_order_acquire)) return;
    request_preset(s, 0, {}, true, false);
}

void select_user(std::string name) {
    const auto root = user_root();
    if (root.empty() || fx_asset(root / presets_folder, fs::u8path(name)).empty()) return;
    const auto file = root / "selected.txt";
    const auto temporary = root / "selected.tmp";
    std::error_code error;
    if (fs::exists(fs::symlink_status(temporary, error))) fs::remove(temporary, error);
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out << name;
    out.close();
    if (out) fs::rename(temporary, file, error);
    auto& s = state();
    std::lock_guard lock(s.mutex);
    request_preset(s, user_preset, std::move(name), true, false);
}

void preview_select(int preset, std::string user_file) {
    auto& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.preview_start) s.preview_start = s.request.revision;
    request_preset(s, preset ? user_preset : 0, std::move(user_file), false, true);
}

void preview_end(int saved_preset) {
    auto name = saved_preset ? read_selection() : std::string{};
    auto& s = state();
    std::lock_guard lock(s.mutex);
    const bool changed = s.preview_start && *s.preview_start != s.request.revision;
    s.preview_start.reset();
    request_preset(s, saved_preset ? user_preset : 0, std::move(name), false, changed);
    preview_bypass(false);
}

std::vector<std::string> user_presets() {
    std::vector<std::string> names;
    const auto root = user_root();
    if (root.empty()) return names;
    const auto dir = root / presets_folder;
    std::error_code error;
    for (fs::directory_iterator it(dir, error), end; !error && it != end; it.increment(error)) {
        const auto filename = it->path().filename();
        if (filename.extension() == ".ini" && !fx_asset(dir, filename).empty()) names.push_back(utf8(filename));
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string user_selection() { return read_selection(); }

std::string status() {
    if (!enabled.load(std::memory_order_acquire)) return {};
    auto& s = state();
    std::lock_guard lock(s.mutex);
    return s.message;
}

void set_depth_provider(DepthProvider provider) { depth_provider = provider; }

void tick() {
    auto& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.request.preset) retire(s);
    if (s.work.valid() && s.work.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto done = s.work.get();
        if (s.request.preset && done.revision == s.request.revision) {
            s.message = done.message;
            if (done.program) {
                retire(s);
                s.active = std::move(done.program);
                s.active_revision = done.revision;
                depth_requested.store(s.active->depth, std::memory_order_release);
            }
            fprintf(stderr, "[vk] ReShade: %s\n", s.message.c_str());
        }
    }
    if (!s.retired.empty() || (s.active && s.active->uploaded_at)) {
        const auto completed = vk_completed_seq();
        s.retired.erase(std::remove_if(s.retired.begin(), s.retired.end(),
                                       [completed](const auto& retired) {
                                           return retired.first && retired.first <= completed;
                                       }),
                        s.retired.end());
        if (s.active && s.active->uploaded_at && s.active->uploaded_at <= completed) {
            for (const auto& resource : s.active->resources) resource->upload.reset();
            s.active->uploaded_at = 0;
        }
    }
    needs_tick.store(s.work.valid() || !s.retired.empty() || (s.active && (s.active->uploaded_at || !s.request.preset)),
                     std::memory_order_release);
}

// Starts the preparation for this picture when needed and answers whether record() would grade it now (the present
// path asks before it copies the image).
static bool poll(TexBackend* picture, bool native_hdr) {
    // Longshot also checked the image's usage; TexBackend keeps none, and textures.c makes the present image with
    // TRANSFER_SRC | TRANSFER_DST (the present path blits from it and uploads into it).
    if (!picture || !picture->image || picture->layers != 1 || picture->base_type != VK_IMAGE_VIEW_TYPE_2D ||
        picture->samples != VK_SAMPLE_COUNT_1_BIT ||
        (picture->format != VK_FORMAT_B10G11R11_UFLOAT_PACK32 && !(native_hdr && picture->format == hdr_format)))
        return false;
    const Scene scene{picture->width, picture->height, picture->format, native_hdr};
    auto& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.request.preset) return false;
    const auto key = std::pair<uint64_t, Scene>{s.request.revision, scene};
    if (!s.work.valid() && (!s.attempted || *s.attempted != key)) {
        s.attempted = key;
        try {
            s.work = std::async(std::launch::async, prepare, s.request, scene);
            s.message = "Preparing ReShade preset";
            needs_tick.store(true, std::memory_order_release);
        } catch (const std::exception& e) {
            s.message = e.what();
        }
    }
    if (!s.active || s.active->scene != scene || preview_bypassed.load(std::memory_order_relaxed) ||
        (s.show_requested_only && s.active_revision != s.request.revision)) return false;
    if (s.active->depth && !(depth_provider && depth_provider(scene.width, scene.height))) return false;
    return true;
}

bool ready(TexBackend* picture, bool native_hdr) { return poll(picture, native_hdr); }

bool record(VkCommandBuffer cmd, TexBackend* picture, uint32_t level, bool native_hdr) {
    if (level || !poll(picture, native_hdr)) return false;
    auto& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.active) return false;
    VkImageView depth = VK_NULL_HANDLE;
    if (s.active->depth) {
        depth = depth_provider ? depth_provider(picture->width, picture->height) : VK_NULL_HANDLE;
        if (!depth) return false;
    }
    render(cmd, *s.active, picture->image, depth);
    return true;
}

}  // namespace rt::reshade
