/* The port's layer over the Vulkan engine's frames on Linux (rsx_overlay_set,
 * RSX_OVERLAY_VULKAN): ImGui through its Vulkan backend, drawn into the
 * window's image after the frame and before the present, with dynamic
 * rendering (the engine's device has it).
 *
 * For now it draws one thing: the "Preparing shaders" bar while the engine
 * builds its pipeline list ahead (rsx_warmup.h), shown once the warm-up has
 * run 0.75 s -- a warm launch, 0.5 s on a Steam Deck, shows nothing -- and
 * faded out when it is over. ImGui is set up only when the bar is first
 * shown, and the layer takes itself off once the bar is gone, so frames after
 * it pay nothing. DOD3_SHADER_BAR=0 leaves it out. */
#include "ui/overlay_vulkan.h"

#if defined(__linux__) && !defined(__ANDROID__) && !defined(PS3RECOMP_HOST_CONSOLE)

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include "imgui.h"
#include "backends/imgui_impl_vulkan.h"
#include "rsx_draw_engine.h"   /* rsx_overlay_set */
#include "rsx_warmup.h"
#include "ui/look.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

using Clock = std::chrono::steady_clock;

struct Layer {
    bool tried = false, ok = false;
    ImGuiContext* ctx = nullptr;
    VkFormat format = VK_FORMAT_UNDEFINED;
    PFN_vkCmdBeginRendering begin = nullptr;
    PFN_vkCmdEndRendering end = nullptr;
    dod3setup::look::Fonts fonts;
    Clock::time_point last{}, running_since{};
    bool seen_running = false;
    float alpha = 0.0f;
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

std::string grouped(uint32_t v)
{
    std::string s = std::to_string(v);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert((size_t)i, ",");
    return s;
}

/* A stand-in for the shared bar (src/ui/warmup_bar.h, the Windows session's):
 * the title, the count and the bar, bottom centre, in the launcher's look. */
void draw_bar(ImDrawList* dl, float w, float h, const rsx_warmup_state& st, float a)
{
    const float k = h / 720.0f;
    const float pw = 380.0f * k, ph = 62.0f * k, x0 = (w - pw) * 0.5f, y0 = h - ph - 36.0f * k;
    const auto col = [a](int r, int gr, int b, float al) { return IM_COL32(r, gr, b, (int)(255.0f * al * a)); };
    dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + pw, y0 + ph), col(12, 12, 14, 0.82f), 10.0f * k);
    const float pad = 16.0f * k;
    const char* title = "Preparing shaders";
    const std::string count = grouped(st.built + st.failed) + " / " + grouped(st.total);
    ImFont* tf = g.fonts.semibold ? g.fonts.semibold : ImGui::GetFont();
    ImFont* cf = g.fonts.regular ? g.fonts.regular : ImGui::GetFont();
    const float ts = 15.0f * k, cs = 13.0f * k;
    dl->AddText(tf, ts, ImVec2(x0 + pad, y0 + pad - 2.0f * k), col(240, 240, 242, 1.0f), title);
    const ImVec2 csz = cf->CalcTextSizeA(cs, 1e9f, 0.0f, count.c_str());
    dl->AddText(cf, cs, ImVec2(x0 + pw - pad - csz.x, y0 + pad), col(160, 160, 168, 1.0f), count.c_str());
    const float by = y0 + ph - pad - 5.0f * k, bw = pw - 2.0f * pad;
    const float frac = st.total ? (float)(st.built + st.failed) / (float)st.total : 1.0f;
    dl->AddRectFilled(ImVec2(x0 + pad, by), ImVec2(x0 + pad + bw, by + 5.0f * k), col(255, 255, 255, 0.12f), 2.5f * k);
    dl->AddRectFilled(ImVec2(x0 + pad, by), ImVec2(x0 + pad + bw * std::min(1.0f, frac), by + 5.0f * k),
                      col(214, 40, 50, 1.0f), 2.5f * k);
}

void frame(const rsx_overlay_frame* f, void*)
{
    if (f->api != RSX_OVERLAY_VULKAN) return;
    rsx_warmup_state st{};
    if (!rsx_warmup_progress(&st)) {
        /* none: the engine registers its warm-up before its first present,
         * so none is coming */
        rsx_overlay_set(nullptr, nullptr);
        return;
    }
    const Clock::time_point now = Clock::now();
    const float dt = g.last.time_since_epoch().count() ? std::chrono::duration<float>(now - g.last).count() : 0.0f;
    g.last = now;
    if (st.running && !g.seen_running) { g.seen_running = true; g.running_since = now; }
    const bool want = st.running && now - g.running_since >= std::chrono::milliseconds(750);
    g.alpha = want ? std::min(1.0f, g.alpha + dt * 4.0f) : std::max(0.0f, g.alpha - dt * 3.0f);
    if (!st.running && g.alpha <= 0.0f) {   /* over, and faded or never shown: off for good */
        rsx_overlay_set(nullptr, nullptr);
        return;
    }
    if (g.alpha <= 0.0f || !layer_init(f) || (VkFormat)f->format != g.format) return;
    ImGuiContext* before = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(g.ctx);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)f->width, (float)f->height);
    io.DeltaTime = std::max(1e-4f, dt);
    ImGui_ImplVulkan_NewFrame();
    ImGui::NewFrame();
    draw_bar(ImGui::GetForegroundDrawList(), (float)f->width, (float)f->height, st, g.alpha);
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
