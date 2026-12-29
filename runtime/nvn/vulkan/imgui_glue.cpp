// Dear ImGui's Vulkan backend on our device (start screen and in-game menu; both draw inside the window image's
// dynamic rendering begun by vk_frame_begin).
#include "imgui.h"
#include "imgui_impl_vulkan.h"
#include <vector>

extern "C" {
#include "vk.h"
#include "record.h"
}

// imgui_impl_vulkan.cpp: fixed vertex input draws nothing on this driver while dynamic vertex input is enabled.
extern "C" int las_imgui_dyn_vertex = 0;

// Descriptor sets of one context's pool: the font, the start screen's own pictures and the Mods page's (mods_page.mm
// keeps at most PICS_MAX). An empty pool must never be asked: ImGui_ImplVulkan_AddTexture writes to the set without
// looking at the result, and the driver crashes (issue #114).
enum { POOL_SETS = 256 };
struct GlueTex { ImGuiContext *ctx; uint64_t id; VkImage img; VmaAllocation mem; VkImageView view; };
static std::vector<GlueTex> g_tex;  // (the render thread's)

// Per ImGui context (the start screen and the in-game menu each have one, and the start screen comes back after an
// in-place reboot while the menu's context lives on): the backend keeps its data in the current context.
extern "C" bool vk_imgui_backend_init(void) {
    if (ImGui::GetIO().BackendRendererUserData) return true;
    las_imgui_dyn_vertex = g_vk.vids;
    ImGui_ImplVulkan_InitInfo ii = {};
    ii.ApiVersion = VK_API_VERSION_1_3;
    ii.Instance = g_vk.inst;
    ii.PhysicalDevice = g_vk.phys;
    ii.Device = g_vk.dev;
    ii.QueueFamily = g_vk.qfam;
    ii.Queue = g_vk.queue;
    ii.DescriptorPoolSize = POOL_SETS;
    ii.MinImageCount = 2;
    ii.ImageCount = (g_vk.sc_count > 3 ? g_vk.sc_count : 3) + 1;  // vertex buffers rotate per image: cover frames in flight
    ii.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    ii.PipelineCache = g_vk.pcache;
    ii.UseDynamicRendering = true;
    ii.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR;
    ii.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    ii.PipelineRenderingCreateInfo.pColorAttachmentFormats = &g_vk.sc_format;
    bool ok = ImGui_ImplVulkan_Init(&ii);
    if (!ok) LOG("[vk] ImGui Vulkan backend init failed\n");
    // The font texture now (the fonts were added before this): ImGui uploads it with a submission and a queue wait of
    // its own, which its NewFrame would otherwise make at the first frame, while the recorder thread (record.c) may
    // be submitting. Here the recorder is drained first, so the queue is idle.
    if (ok) {
        rec_drain();
        ImGui_ImplVulkan_CreateFontsTexture();
    }
    return ok;
}

extern "C" void vk_imgui_backend_shutdown(void) {
    if (!ImGui::GetIO().BackendRendererUserData) return;
    rec_drain();  // (the queue is the recorder's: idle for the wait below)
    vkDeviceWaitIdle(g_vk.dev);
    ImGui_ImplVulkan_Shutdown();
    for (size_t i = g_tex.size(); i-- > 0;)  // (the sets went with the pool)
        if (g_tex[i].ctx == ImGui::GetCurrentContext()) g_tex.erase(g_tex.begin() + (long)i);
}

// A static RGBA8 image for ImGui (start screen background). Returns the ImTextureID, 0 when it can't be made.
extern "C" uint64_t vk_imgui_texture_rgba(const void *rgba, int w, int h) {
    int used = 1;  // (the font's)
    for (const GlueTex &t : g_tex) used += t.ctx == ImGui::GetCurrentContext();
    if (used >= POOL_SETS) {
        static bool said;
        if (!said) LOG("[vk] ImGui: all %d picture slots are taken; a picture is left out\n", (int)POOL_SETS);
        said = true;
        return 0;
    }
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = VK_FORMAT_R8G8B8A8_UNORM;
    ci.extent = {(uint32_t)w, (uint32_t)h, 1};
    ci.mipLevels = 1;
    ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo ai = {};
    ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    VkImage img;
    VmaAllocation mem;
    if (vmaCreateImage(g_vk.vma, &ci, &ai, &img, &mem, NULL) != VK_SUCCESS) return 0;
    VkCommandBuffer cb = vk_upload_cmd();
    vk_image_init_layout(cb, img, VK_IMAGE_ASPECT_COLOR_BIT);
    VkSpan s = vk_transient_copy(rgba, (uint64_t)w * h * 4, 16);
    VkBufferImageCopy rg = {};
    rg.bufferOffset = s.off;
    rg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    rg.imageExtent = {(uint32_t)w, (uint32_t)h, 1};
    rec_CmdCopyBufferToImage(cb, s.buf, img, VK_IMAGE_LAYOUT_GENERAL, 1, &rg);
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = VK_FORMAT_R8G8B8A8_UNORM;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView view;
    if (vkCreateImageView(g_vk.dev, &vi, NULL, &view) != VK_SUCCESS) { vk_defer_image(img, mem); return 0; }
    uint64_t id = (uint64_t)ImGui_ImplVulkan_AddTexture(vk_default_sampler(true), view, VK_IMAGE_LAYOUT_GENERAL);
    g_tex.push_back({ImGui::GetCurrentContext(), id, img, mem, view});
    return id;
}

// Gives a picture back. Its set is freed at once, so only for one that no frame the GPU may still be drawing shows.
extern "C" void vk_imgui_texture_free(uint64_t id) {
    for (size_t i = 0; i < g_tex.size(); i++)
        if (g_tex[i].id == id && g_tex[i].ctx == ImGui::GetCurrentContext()) {
            ImGui_ImplVulkan_RemoveTexture((VkDescriptorSet)id);
            vk_defer_view(g_tex[i].view);
            vk_defer_image(g_tex[i].img, g_tex[i].mem);
            g_tex.erase(g_tex.begin() + (long)i);
            return;
        }
}
