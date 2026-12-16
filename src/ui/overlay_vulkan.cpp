/* The in-game layer over the Vulkan engine's frames (rsx_overlay_set,
 * RSX_OVERLAY_VULKAN), wherever the game runs on it -- Linux, Android, the
 * games consoles, Windows with RSX_BACKEND=vulkan: ImGui through its Vulkan
 * backend, drawn into the window's image (a console's: the display's) after
 * the frame and before the present, with dynamic rendering (the engine's
 * device has it). src/ui/overlay.cpp composes what it shows, as for Direct3D
 * 12 and Metal; this file is the Vulkan backend's part, as overlay_metal.mm
 * is Metal's.
 *
 * What it shows (ui/overlay.h): what the other renderers' layers do -- the
 * trophy pop-ups, the game's message dialogs, the performance read-out
 * (DOD3_PERF_OVERLAY), the "Preparing shaders" bar while the engine builds
 * its pipeline list ahead (ui/warmup_bar.h), and on Windows the photo mode's
 * panel. DOD3_VULKAN_LAYER=0 keeps the bar alone, for a console short of
 * memory: the layer then takes itself off once the bar is over for the run
 * and frees what it made, so frames after it pay nothing. ImGui and its
 * backend are set up on the first frame with something to show. Off Windows
 * the layer takes no input: a console's pad is the game's.
 *
 * Its cost: ImGui's font atlas, which grows with the glyphs and sizes drawn
 * from 512 x 128 (RGBA8, in the device's memory, with a copy in the
 * process's), the icons of the trophies shown (120 x 120 each, at most 48),
 * and a few small buffers. The log says what its textures take when that
 * changes, and on a console how much memory is left. */
#include "ui/overlay_vulkan.h"

/* On Android this layer and the on-screen pad share the engine's single
 * overlay slot: dod3_overlay_vulkan_frame draws both, and
 * dod3_overlay_vulkan_install installs the pad (tp_init_android). */
#ifdef DOD3_OVERLAY_VK

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include "imgui.h"
#include "backends/imgui_impl_vulkan.h"
#include "rsx_draw_engine.h"   /* rsx_overlay_set */
#ifdef __ANDROID__
#include "os/android/touchpad/touchpad_bridge.h"   /* the on-screen pad, drawn in the layer's frames */
#endif
#ifdef PS3RECOMP_HOST_CONSOLE
#include "console_prof.h"   /* ps3_console_heap_budget */
#endif

#include <algorithm>
#include <cstdio>
#include <cstring>

/* src/ui/overlay.cpp: is there anything to show (1, the context made current;
 * 0 not this frame; -1 never again), the frame's ImGui up to ImGui::Render,
 * the layer given up, and the layer gone (its context freed, after the
 * backend's shutdown) */
int dod3_overlay_vulkan_begin();
void dod3_overlay_vulkan_compose(const rsx_overlay_frame* f, void (*new_frame)(void*), void* arg);
void dod3_overlay_vulkan_failed();
void dod3_overlay_vulkan_end(void (*shutdown)());

namespace {

/* ImGui's descriptor pool: the font atlas (two while it grows) and the
 * trophies' icons (overlay.cpp keeps at most 48) */
constexpr uint32_t kDescriptors = 64;

struct Backend {
    bool tried = false, ok = false;
    bool gone = false;      /* over for the run (leave) */
    VkFormat format = VK_FORMAT_UNDEFINED;
    PFN_vkCmdBeginRendering begin = nullptr;
    PFN_vkCmdEndRendering end = nullptr;
    uint32_t frames = 0;    /* ImGui_ImplVulkan_InitInfo::ImageCount: its buffers' round */
    uint32_t idle = 0;      /* frames presented since the layer was over */
    size_t tex_bytes = 0;   /* the textures' size last logged */
};
Backend g;
PFN_vkGetInstanceProcAddr g_gipa;
VkInstance g_instance;

/* As for the console's launcher (src/ui/ui_console.cpp): a driver none of
 * whose memory types is device-local (NVK on the Switch: one memory, the
 * processor's and the GPU's) leaves ImGui's backend no type for its textures
 * -- it asks for DEVICE_LOCAL, gets index 0xFFFFFFFF, and the driver reads
 * its type table out of bounds with it. On such a device every type is the
 * device's own memory, so ImGui is shown them as device-local; a driver with
 * a device-local type is left as it is. */
PFN_vkGetPhysicalDeviceMemoryProperties g_driver_memory_properties;
VKAPI_ATTR void VKAPI_CALL memory_properties(VkPhysicalDevice phys, VkPhysicalDeviceMemoryProperties* p)
{
    g_driver_memory_properties(phys, p);
    for (uint32_t i = 0; i < p->memoryTypeCount; i++)
        if (p->memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) return;
    for (uint32_t i = 0; i < p->memoryTypeCount; i++) p->memoryTypes[i].propertyFlags |= VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
}

PFN_vkVoidFunction load(const char* name, void*)
{
    if (!strcmp(name, "vkGetPhysicalDeviceMemoryProperties")) {
        g_driver_memory_properties = (PFN_vkGetPhysicalDeviceMemoryProperties)g_gipa(g_instance, name);
        return g_driver_memory_properties ? (PFN_vkVoidFunction)memory_properties : nullptr;
    }
    return g_gipa(g_instance, name);
}

/* a call of ImGui's backend that failed: logged (the first few) */
void vk_check(VkResult r)
{
    static int said;
    if (r == VK_SUCCESS || said >= 8) return;
    said++;
    fprintf(stderr, "[overlay] a Vulkan call of the in-game layer failed (%d)\n", (int)r);
}

/* the console's memory left, for the log ("" off a console) */
void memory_note(char* out, size_t n)
{
    out[0] = 0;
#ifdef PS3RECOMP_HOST_CONSOLE
    size_t left = 0, all = 0;
    ps3_console_heap_budget(&left, &all);
    if (all) snprintf(out, n, "; memory: %zu of %zu MiB left", left >> 20, all >> 20);
#else
    (void)n;
#endif
}

/* ImGui's Vulkan backend for this device and the window's format, in the
 * layer's context (current), the first time. */
bool backend_ready(const rsx_overlay_frame* f)
{
    if (g.tried) return g.ok;
    g.tried = true;
    g_gipa = (PFN_vkGetInstanceProcAddr)f->get_instance_proc_addr;
    g_instance = (VkInstance)f->instance;
    if (!g_gipa || !g_instance) return false;
    g.begin = (PFN_vkCmdBeginRendering)g_gipa(g_instance, "vkCmdBeginRendering");
    g.end = (PFN_vkCmdEndRendering)g_gipa(g_instance, "vkCmdEndRendering");
    if (!g.begin || !g.end) return false;
    g.format = (VkFormat)f->format;
    if (!ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_3, load)) return false;
    ImGui_ImplVulkan_InitInfo ii{};
    ii.ApiVersion = VK_API_VERSION_1_3;
    ii.Instance = g_instance;
    ii.PhysicalDevice = (VkPhysicalDevice)f->physical_device;
    ii.Device = (VkDevice)f->device;
    ii.QueueFamily = f->queue_family;
    ii.Queue = (VkQueue)f->queue;
    ii.DescriptorPoolSize = kDescriptors;
    ii.MinImageCount = 2;
    /* its vertex buffers go round this many frames: more than the engine may
     * have in flight, so none is written while read */
    ii.ImageCount = g.frames = std::max<uint32_t>(f->image_count, f->frames_in_flight) + 1;
    ii.UseDynamicRendering = true;
    ii.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    ii.PipelineInfoMain.PipelineRenderingCreateInfo = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR };
    ii.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    ii.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &g.format;
    ii.CheckVkResultFn = vk_check;
    if (!ImGui_ImplVulkan_Init(&ii)) return false;
    g.ok = true;
    char mem[80];
    memory_note(mem, sizeof mem);
    fprintf(stderr, "[overlay] in-game layer on (Vulkan, format %u, %ux%u)%s\n", f->format, f->width, f->height, mem);
    return true;
}

/* the textures ImGui keeps (the font atlas, the icons), logged when their size changes */
void log_textures()
{
    size_t bytes = 0;
    int n = 0, aw = 0, ah = 0;
    for (ImTextureData* t : ImGui::GetPlatformIO().Textures) {
        if (t->Status == ImTextureStatus_Destroyed) continue;
        bytes += (size_t)t->Width * t->Height * t->BytesPerPixel;
        n++;
    }
    if (bytes == g.tex_bytes) return;
    g.tex_bytes = bytes;
    if (ImTextureData* a = ImGui::GetIO().Fonts->TexData) aw = a->Width, ah = a->Height;
    char mem[80];
    memory_note(mem, sizeof mem);
    fprintf(stderr, "[overlay] its textures: %d, %zu KiB (the font atlas %dx%d), as much again in the process%s\n", n,
            bytes >> 10, aw, ah, mem);
}

void vk_new_frame(void*) { ImGui_ImplVulkan_NewFrame(); }

/* The bar alone, and it is over for the run: the layer goes. Its textures and
 * buffers once the frames it drew in are done -- the engine waits for a frame
 * a few presents later, fewer than the backend's round -- and its context
 * with them; nothing at all if it never drew. */
void leave()
{
    if (g.ok && ++g.idle <= g.frames) return;
    dod3_overlay_vulkan_end(g.ok ? ImGui_ImplVulkan_Shutdown : nullptr);
    if (g.ok) {
        char mem[80];
        memory_note(mem, sizeof mem);
        fprintf(stderr, "[overlay] the Vulkan layer is over for the run: its textures and context freed%s\n", mem);
    }
    g.ok = false;
    g.gone = true;
}

/* The layer's part of a frame: ImGui's pass, when there is anything to show
 * (true when it recorded one). */
bool layer_frame(const rsx_overlay_frame* f)
{
    if (g.gone) return false;   /* over for the run (leave); Android keeps the frames for its pad */
    const int show = dod3_overlay_vulkan_begin();
    if (show < 0) {
        leave();
        return false;
    }
    if (!show) return false;   /* nothing to show this frame */
    if (!backend_ready(f)) {
        fprintf(stderr, "[overlay] ImGui's Vulkan backend did not start: the in-game layer is off\n");
        dod3_overlay_vulkan_failed();
        return false;
    }
    /* Swap chain format changed (HDR toggled on or off): rebuild ImGui's
     * main pipeline for the new attachment format so side-menu text and
     * overlays keep rendering immediately. */
    if ((VkFormat)f->format != g.format) {
        g.format = (VkFormat)f->format;
        ImGui_ImplVulkan_PipelineInfo pi{};
        pi.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
        pi.PipelineRenderingCreateInfo = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR };
        pi.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
        pi.PipelineRenderingCreateInfo.pColorAttachmentFormats = &g.format;
        ImGui_ImplVulkan_CreateMainPipeline(&pi);
        fprintf(stderr, "[overlay] recreated Vulkan pipeline for format %u\n", f->format);
    }
    dod3_overlay_vulkan_compose(f, vk_new_frame, nullptr);
    VkRenderingAttachmentInfo ca{ VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
    ca.imageView = (VkImageView)(uintptr_t)f->target;
    ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;   /* over the frame */
    ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri{ VK_STRUCTURE_TYPE_RENDERING_INFO };
    ri.renderArea.extent = { f->width, f->height };
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &ca;
    const VkCommandBuffer cmd = (VkCommandBuffer)f->list;
    g.begin(cmd, &ri);
    /* (a texture made or grown is uploaded here first, on the engine's queue,
     * which the backend waits for: the frame it happens on is a little late) */
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
    g.end(cmd);
    log_textures();
    return true;
}

#ifdef __ANDROID__
/* Between two passes on the window's image (the pad's, the layer's): the
 * second loads what the first stored. */
void pass_barrier(const rsx_overlay_frame* f)
{
    static PFN_vkCmdPipelineBarrier barrier;
    static bool tried;
    if (!tried) {
        tried = true;
        const auto gipa = (PFN_vkGetInstanceProcAddr)f->get_instance_proc_addr;
        if (gipa && f->instance) barrier = (PFN_vkCmdPipelineBarrier)gipa((VkInstance)f->instance, "vkCmdPipelineBarrier");
        if (!barrier) fprintf(stderr, "[overlay] no vkCmdPipelineBarrier: the pad's and the layer's passes go unordered\n");
    }
    if (!barrier) return;
    VkMemoryBarrier mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    mb.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier((VkCommandBuffer)f->list, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
}
#endif

}  // namespace

/* Android: the on-screen pad in every frame, the layer's pass or none, under
 * it or over it (tp_overlay_draw); the engine has one overlay function. A
 * pass that drew is ordered before the next (pass_barrier). */
void dod3_overlay_vulkan_frame(const rsx_overlay_frame* f, void*)
{
    if (f->api != RSX_OVERLAY_VULKAN || !f->width || !f->height || !f->target || !f->list) return;
#ifdef __ANDROID__
    if (tp_overlay_draw(f, 0)) pass_barrier(f);
    if (layer_frame(f)) pass_barrier(f);
    tp_overlay_draw(f, 1);
#else
    layer_frame(f);
#endif
}

void dod3_overlay_vulkan_install()
{
#ifdef __ANDROID__
    tp_init_android();
#endif
    rsx_overlay_set(dod3_overlay_vulkan_frame, nullptr);
}

#else

void dod3_overlay_vulkan_install() {}
void dod3_overlay_vulkan_frame(const struct rsx_overlay_frame*, void*) {}

#endif
