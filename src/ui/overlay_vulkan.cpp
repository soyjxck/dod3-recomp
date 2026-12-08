/* The port's layer over the Vulkan engine's frames on Linux (rsx_overlay_set,
 * RSX_OVERLAY_VULKAN): ImGui through its Vulkan backend, drawn into the
 * window's image after the frame and before the present, with dynamic
 * rendering (the engine's device has it).
 *
 * For now it draws one thing: the "Preparing shaders" bar while the engine
 * builds its pipeline list ahead (src/ui/warmup_bar.h, the bar every port
 * shares: when it shows, its fades, Escape to skip). ImGui is set up only
 * when the bar is first shown, and the layer takes itself off once the bar
 * is over for the run, so frames after it pay nothing. DOD3_SHADER_BAR=0
 * leaves it out. */
#include "ui/overlay_vulkan.h"

#if defined(__linux__) && !defined(__ANDROID__) && !defined(PS3RECOMP_HOST_CONSOLE)

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include "imgui.h"
#include "backends/imgui_impl_vulkan.h"
#include "input/kbm.h"   /* Esc for the shader bar */
#include "rsx_draw_engine.h"   /* rsx_overlay_set */
#include "ui/look.h"
#include "ui/warmup_bar.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace {

using Clock = std::chrono::steady_clock;

struct Layer {
    bool tried = false, ok = false;
    ImGuiContext* ctx = nullptr;
    VkFormat format = VK_FORMAT_UNDEFINED;
    PFN_vkCmdBeginRendering begin = nullptr;
    PFN_vkCmdEndRendering end = nullptr;
    dod3setup::look::Fonts fonts;
    Clock::time_point last{};
};
Layer g;
PFN_vkGetInstanceProcAddr g_gipa;
VkInstance g_instance;

PFN_vkVoidFunction load(const char* name, void*) { return g_gipa(g_instance, name); }

/* ImGui and its Vulkan backend for this device and window format, the first
 * time the bar is to be drawn. */
bool layer_init(const rsx_overlay_frame* f)
{
    if (g.tried) return g.ok;
    g.tried = true;
    g_gipa = (PFN_vkGetInstanceProcAddr)f->get_instance_proc_addr;
    g_instance = (VkInstance)f->instance;
    if (!g_gipa || !g_instance) return false;
    g.begin = (PFN_vkCmdBeginRendering)g_gipa(g_instance, "vkCmdBeginRendering");
    g.end = (PFN_vkCmdEndRendering)g_gipa(g_instance, "vkCmdEndRendering");
    if (!g.begin || !g.end) return false;
    ImGuiContext* before = ImGui::GetCurrentContext();
    g.ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(g.ctx);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.BackendPlatformName = "dod3_vulkan_layer";
    io.DisplaySize = ImVec2((float)f->width, (float)f->height);
    dod3setup::look::load_fonts(g.fonts);
    g.format = (VkFormat)f->format;
    bool ok = ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_3, load);
    if (ok) {
        ImGui_ImplVulkan_InitInfo ii{};
        ii.ApiVersion = VK_API_VERSION_1_3;
        ii.Instance = g_instance;
        ii.PhysicalDevice = (VkPhysicalDevice)f->physical_device;
        ii.Device = (VkDevice)f->device;
        ii.QueueFamily = f->queue_family;
        ii.Queue = (VkQueue)f->queue;
        ii.DescriptorPoolSize = 16;
        ii.MinImageCount = 2;
        /* its vertex buffers go round this many frames: more than the
         * engine may have in flight, so none is written while read */
        ii.ImageCount = std::max<uint32_t>(f->image_count, f->frames_in_flight) + 1;
        ii.UseDynamicRendering = true;
        ii.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
        ii.PipelineInfoMain.PipelineRenderingCreateInfo = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR };
        ii.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
        ii.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &g.format;
        ok = ImGui_ImplVulkan_Init(&ii);
    }
    if (!ok) {
        fprintf(stderr, "[overlay/vulkan] ImGui's Vulkan backend did not start: no shader bar\n");
        ImGui::DestroyContext(g.ctx);
        g.ctx = nullptr;
    }
    ImGui::SetCurrentContext(before);
    g.ok = ok;
    return ok;
}

void frame(const rsx_overlay_frame* f, void*)
{
    if (f->api != RSX_OVERLAY_VULKAN) return;
    /* once a frame (the bar's clock), and the only caller of it here */
    const bool shaders = dod3_warmup_bar_wanted();
    if (dod3_warmup_bar_finished()) {   /* over for the run: off for good */
        rsx_overlay_set(nullptr, nullptr);
        return;
    }
    if (shaders) dod3_kbm_bar_poll();   /* Esc to skip, also before the game reads its pad */
    const Clock::time_point now = Clock::now();
    const float dt = g.last.time_since_epoch().count() ? std::chrono::duration<float>(now - g.last).count() : 0.0f;
    g.last = now;
    if (!shaders || !layer_init(f) || (VkFormat)f->format != g.format) return;
    ImGuiContext* before = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(g.ctx);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)f->width, (float)f->height);
    io.DeltaTime = std::max(1e-4f, dt);
    ImGui_ImplVulkan_NewFrame();
    ImGui::NewFrame();
    dod3_warmup_bar_draw(g.fonts, (float)f->width, (float)f->height);
    ImGui::Render();
    VkRenderingAttachmentInfo ca{ VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
    ca.imageView = (VkImageView)(uintptr_t)f->target;
    ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri{ VK_STRUCTURE_TYPE_RENDERING_INFO };
    ri.renderArea.extent = { f->width, f->height };
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &ca;
    const VkCommandBuffer cmd = (VkCommandBuffer)f->list;
    g.begin(cmd, &ri);
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
    g.end(cmd);
    ImGui::SetCurrentContext(before);
}

}  // namespace

void dod3_overlay_vulkan_install()
{
    const char* e = getenv("DOD3_SHADER_BAR");
    if (e && e[0] == '0') return;
    rsx_overlay_set(frame, nullptr);
}

#else

void dod3_overlay_vulkan_install() {}

#endif
