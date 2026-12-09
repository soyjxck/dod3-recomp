/*
 * The launcher's window layer on a games console (ui/ui.h): the console's
 * display through Vulkan, ImGui's Vulkan backend, and the pad.
 *
 * A console has no windows: the launcher draws on the same display the game
 * draws on later, through the runtime's console layer (host_console.h: the
 * driver's entry point, the display's surface and size, the pad). Everything
 * made here -- the instance, the surface, the device, the swapchain and the
 * textures -- is destroyed again by ui_shutdown, before the game's renderer
 * makes its own. The launcher's pages are the desktop's (src/ui/launcher.cpp),
 * with what a console has no use for left out there.
 *
 * The pad drives ImGui's gamepad navigation: the D-pad and the left stick
 * move, Cross presses, Circle goes back, L1 and R1 change the Settings tab.
 * There is no mouse, no keyboard and no file picker.
 *
 * Tests: DOD3_SETUP_GRAB=<prefix> as on the desktop: while <prefix>.req
 * exists, the next frame is written to <prefix>.ppm and the request removed.
 */
#include "ui/ui.h"

#include "host_console.h"
#include "console_prof.h"   /* ps3_console_heap_budget */

#include "imgui.h"
#define IMGUI_IMPL_VULKAN_NO_PROTOTYPES
#include "backends/imgui_impl_vulkan.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#ifndef PS3RECOMP_HOST_CONSOLE
#error "src/ui/ui_console.cpp is for a console build (the runtime's PS3RECOMP_CONSOLE)"
#endif

namespace dod3setup {

namespace {

/* the Vulkan calls made here, through the driver's own entry point */
#define UI_VK_FUNCS(X)                                                                                                  \
    X(vkCreateInstance) X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceQueueFamilyProperties) \
    X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)                                \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR) X(vkGetPhysicalDeviceMemoryProperties) X(vkDestroySurfaceKHR)               \
    X(vkCreateDevice) X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkCreateSwapchainKHR)                 \
    X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR)                  \
    X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateRenderPass) X(vkDestroyRenderPass) X(vkCreateFramebuffer)     \
    X(vkDestroyFramebuffer) X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers)                 \
    X(vkResetCommandBuffer) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkCmdBeginRenderPass)                       \
    X(vkCmdEndRenderPass) X(vkCmdPipelineBarrier) X(vkCmdCopyImageToBuffer) X(vkCreateFence) X(vkDestroyFence)          \
    X(vkWaitForFences) X(vkResetFences) X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkQueueSubmit)                    \
    X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkAllocateMemory) X(vkFreeMemory)          \
    X(vkBindBufferMemory) X(vkMapMemory) X(vkUnmapMemory)

struct Vk {
    PFN_vkGetInstanceProcAddr gipa = nullptr;
#define UI_VK_DECL(name) PFN_##name name = nullptr;
    UI_VK_FUNCS(UI_VK_DECL)
#undef UI_VK_DECL
    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkQueue queue = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_B8G8R8A8_UNORM;
    VkExtent2D extent{};
    bool can_copy = false;   /* the swapchain's images can be read back (the test grab) */
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    std::vector<VkFramebuffer> framebuffers;
    VkRenderPass pass = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence done = VK_NULL_HANDLE;
    VkSemaphore acquired = VK_NULL_HANDLE, rendered = VK_NULL_HANDLE;
};

Vk g;
bool g_imgui = false, g_backend = false, g_first_present = true;
std::chrono::steady_clock::time_point g_last;
uint16_t g_buttons = 0;   /* the pad's buttons the frame before */

/* A driver none of whose memory types is device-local (NVK on the Switch:
 * one memory, the processor's and the GPU's) leaves ImGui's backend with no
 * type for its textures: it asks for DEVICE_LOCAL, gets index 0xFFFFFFFF,
 * and the driver reads its type table out of bounds with it. On such a
 * device every type is the device's own memory, so ImGui is shown them as
 * device-local; a driver with a device-local type is left as it is. */
PFN_vkGetPhysicalDeviceMemoryProperties g_driver_memory_properties = nullptr;
VKAPI_ATTR void VKAPI_CALL memory_properties(VkPhysicalDevice phys, VkPhysicalDeviceMemoryProperties* p)
{
    g_driver_memory_properties(phys, p);
    for (uint32_t i = 0; i < p->memoryTypeCount; i++)
        if (p->memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) return;
    for (uint32_t i = 0; i < p->memoryTypeCount; i++) p->memoryTypes[i].propertyFlags |= VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
}

PFN_vkVoidFunction vk_fn(const char* name, void*)
{
    if (!strcmp(name, "vkGetPhysicalDeviceMemoryProperties")) {
        g_driver_memory_properties = (PFN_vkGetPhysicalDeviceMemoryProperties)g.gipa(g.instance, name);
        return g_driver_memory_properties ? (PFN_vkVoidFunction)memory_properties : nullptr;
    }
    return g.gipa(g.instance, name);
}

bool check(VkResult r, const char* what)
{
    if (r == VK_SUCCESS) return true;
    fprintf(stderr, "[launcher] %s failed (%d)\n", what, (int)r);
    return false;
}

void destroy_all()
{
    if (g.device) g.vkDeviceWaitIdle(g.device);
    if (g_backend) ImGui_ImplVulkan_Shutdown();
    g_backend = false;
    if (g_imgui) ImGui::DestroyContext();
    g_imgui = false;
    if (g.device) {
        for (VkFramebuffer f : g.framebuffers) g.vkDestroyFramebuffer(g.device, f, nullptr);
        for (VkImageView v : g.views) g.vkDestroyImageView(g.device, v, nullptr);
        if (g.pass) g.vkDestroyRenderPass(g.device, g.pass, nullptr);
        if (g.swapchain) g.vkDestroySwapchainKHR(g.device, g.swapchain, nullptr);
        if (g.done) g.vkDestroyFence(g.device, g.done, nullptr);
        if (g.acquired) g.vkDestroySemaphore(g.device, g.acquired, nullptr);
        if (g.rendered) g.vkDestroySemaphore(g.device, g.rendered, nullptr);
        if (g.pool) g.vkDestroyCommandPool(g.device, g.pool, nullptr);
        g.vkDestroyDevice(g.device, nullptr);
    }
    if (g.surface) g.vkDestroySurfaceKHR(g.instance, g.surface, nullptr);
    if (g.instance) g.vkDestroyInstance(g.instance, nullptr);
    const PFN_vkGetInstanceProcAddr gipa = g.gipa;
    g = Vk();
    g.gipa = gipa;
}

bool load_instance_functions()
{
    bool ok = true;
#define UI_VK_LOAD(name)                                                                \
    g.name = (PFN_##name)g.gipa(g.instance, #name);                                     \
    if (!g.name) {                                                                      \
        fprintf(stderr, "[launcher] the driver has no %s\n", #name);                    \
        ok = false;                                                                     \
    }
    UI_VK_FUNCS(UI_VK_LOAD)
#undef UI_VK_LOAD
    return ok;
}

bool make_device()
{
    uint32_t n = 1;
    VkResult r = g.vkEnumeratePhysicalDevices(g.instance, &n, &g.phys);
    if ((r != VK_SUCCESS && r != VK_INCOMPLETE) || !n) return check(VK_ERROR_INITIALIZATION_FAILED, "no graphics device");
    uint32_t qn = 0;
    g.vkGetPhysicalDeviceQueueFamilyProperties(g.phys, &qn, nullptr);
    std::vector<VkQueueFamilyProperties> qf(qn);
    g.vkGetPhysicalDeviceQueueFamilyProperties(g.phys, &qn, qf.data());
    bool found = false;
    for (uint32_t i = 0; i < qn && !found; i++) {
        VkBool32 present = VK_FALSE;
        g.vkGetPhysicalDeviceSurfaceSupportKHR(g.phys, i, g.surface, &present);
        if ((qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
            g.family = i;
            found = true;
        }
    }
    if (!found) return check(VK_ERROR_INITIALIZATION_FAILED, "no queue that draws and presents");
    const float prio = 1.0f;
    VkDeviceQueueCreateInfo q{ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    q.queueFamilyIndex = g.family;
    q.queueCount = 1;
    q.pQueuePriorities = &prio;
    const char* ext = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    VkDeviceCreateInfo d{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    d.queueCreateInfoCount = 1;
    d.pQueueCreateInfos = &q;
    d.enabledExtensionCount = 1;
    d.ppEnabledExtensionNames = &ext;
    if (!check(g.vkCreateDevice(g.phys, &d, nullptr, &g.device), "vkCreateDevice")) return false;
    g.vkGetDeviceQueue(g.device, g.family, 0, &g.queue);
    return true;
}

bool make_swapchain()
{
    VkSurfaceCapabilitiesKHR caps;
    if (!check(g.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g.phys, g.surface, &caps), "the surface's capabilities"))
        return false;
    uint32_t w = 0, h = 0;
    ps3_console_display_size(&w, &h);
    g.extent = caps.currentExtent.width != 0xFFFFFFFFu ? caps.currentExtent : VkExtent2D{ w, h };
    uint32_t fn = 0;
    g.vkGetPhysicalDeviceSurfaceFormatsKHR(g.phys, g.surface, &fn, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(fn);
    g.vkGetPhysicalDeviceSurfaceFormatsKHR(g.phys, g.surface, &fn, formats.data());
    if (!fn) return check(VK_ERROR_FORMAT_NOT_SUPPORTED, "no surface format");
    VkSurfaceFormatKHR pick = formats[0];
    for (const VkSurfaceFormatKHR& f : formats)   /* ImGui's colours are meant as they are: no sRGB encoding */
        if (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) {
            pick = f;
            break;
        }
    g.format = pick.format;
    g.can_copy = (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
    VkSwapchainCreateInfoKHR s{ VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    s.surface = g.surface;
    s.minImageCount = std::max(2u, caps.minImageCount);
    if (caps.maxImageCount && s.minImageCount > caps.maxImageCount) s.minImageCount = caps.maxImageCount;
    s.imageFormat = pick.format;
    s.imageColorSpace = pick.colorSpace;
    s.imageExtent = g.extent;
    s.imageArrayLayers = 1;
    s.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | (g.can_copy ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0);
    s.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    s.preTransform = caps.currentTransform;
    s.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    s.presentMode = VK_PRESENT_MODE_FIFO_KHR;   /* every driver has it: the display's refresh */
    s.clipped = VK_TRUE;
    if (!check(g.vkCreateSwapchainKHR(g.device, &s, nullptr, &g.swapchain), "vkCreateSwapchainKHR")) return false;
    uint32_t n = 0;
    g.vkGetSwapchainImagesKHR(g.device, g.swapchain, &n, nullptr);
    g.images.resize(n);
    g.vkGetSwapchainImagesKHR(g.device, g.swapchain, &n, g.images.data());

    VkAttachmentDescription a{};
    a.format = g.format;
    a.samples = VK_SAMPLE_COUNT_1_BIT;
    a.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    a.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkAttachmentReference ref{ 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &ref;
    VkSubpassDependency dep{};
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo rp{ VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    rp.attachmentCount = 1;
    rp.pAttachments = &a;
    rp.subpassCount = 1;
    rp.pSubpasses = &sub;
    rp.dependencyCount = 1;
    rp.pDependencies = &dep;
    if (!check(g.vkCreateRenderPass(g.device, &rp, nullptr, &g.pass), "vkCreateRenderPass")) return false;
    for (VkImage img : g.images) {
        VkImageViewCreateInfo v{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        v.image = img;
        v.viewType = VK_IMAGE_VIEW_TYPE_2D;
        v.format = g.format;
        v.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        VkImageView view;
        if (!check(g.vkCreateImageView(g.device, &v, nullptr, &view), "vkCreateImageView")) return false;
        g.views.push_back(view);
        VkFramebufferCreateInfo f{ VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
        f.renderPass = g.pass;
        f.attachmentCount = 1;
        f.pAttachments = &view;
        f.width = g.extent.width;
        f.height = g.extent.height;
        f.layers = 1;
        VkFramebuffer fb;
        if (!check(g.vkCreateFramebuffer(g.device, &f, nullptr, &fb), "vkCreateFramebuffer")) return false;
        g.framebuffers.push_back(fb);
    }
    VkCommandPoolCreateInfo cp{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    cp.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cp.queueFamilyIndex = g.family;
    if (!check(g.vkCreateCommandPool(g.device, &cp, nullptr, &g.pool), "vkCreateCommandPool")) return false;
    VkCommandBufferAllocateInfo ca{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    ca.commandPool = g.pool;
    ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ca.commandBufferCount = 1;
    if (!check(g.vkAllocateCommandBuffers(g.device, &ca, &g.cmd), "vkAllocateCommandBuffers")) return false;
    VkFenceCreateInfo fc{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    fc.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VkSemaphoreCreateInfo sc{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    return check(g.vkCreateFence(g.device, &fc, nullptr, &g.done), "vkCreateFence") &&
           check(g.vkCreateSemaphore(g.device, &sc, nullptr, &g.acquired), "vkCreateSemaphore") &&
           check(g.vkCreateSemaphore(g.device, &sc, nullptr, &g.rendered), "vkCreateSemaphore");
}

/* DOD3_SETUP_GRAB: the request file, if there is one */
std::string grab_request()
{
    const char* pre = getenv("DOD3_SETUP_GRAB");
    if (!pre || !*pre || !g.can_copy) return std::string();
    struct stat st;
    const std::string req = std::string(pre) + ".req";
    return stat(req.c_str(), &st) == 0 ? std::string(pre) : std::string();
}

/* the image just drawn (in TRANSFER_SRC layout, the copy recorded and done)
 * written as <prefix>.ppm */
void grab_write(const std::string& prefix, VkBuffer buf, VkDeviceMemory mem)
{
    void* p = nullptr;
    if (g.vkMapMemory(g.device, mem, 0, VK_WHOLE_SIZE, 0, &p) != VK_SUCCESS) return;
    const uint8_t* px = (const uint8_t*)p;
    const bool bgr = g.format == VK_FORMAT_B8G8R8A8_UNORM || g.format == VK_FORMAT_B8G8R8A8_SRGB;
    const std::string tmp = prefix + ".ppm.tmp";
    if (FILE* f = fopen(tmp.c_str(), "wb")) {
        fprintf(f, "P6\n%u %u\n255\n", g.extent.width, g.extent.height);
        std::vector<uint8_t> row(g.extent.width * 3);
        for (uint32_t y = 0; y < g.extent.height; y++) {
            const uint8_t* s = px + (size_t)y * g.extent.width * 4;
            for (uint32_t x = 0; x < g.extent.width; x++) {
                row[x * 3 + 0] = s[x * 4 + (bgr ? 2 : 0)];
                row[x * 3 + 1] = s[x * 4 + 1];
                row[x * 3 + 2] = s[x * 4 + (bgr ? 0 : 2)];
            }
            fwrite(row.data(), 1, row.size(), f);
        }
        fclose(f);
        rename(tmp.c_str(), (prefix + ".ppm").c_str());
    }
    g.vkUnmapMemory(g.device, mem);
    unlink((prefix + ".req").c_str());
}

/* The pad's state as ImGui's gamepad keys (ImGuiConfigFlags_NavEnableGamepad). */
void feed_pad()
{
    ps3_console_pad pad;
    if (!ps3_console_pad_read(0, &pad)) pad.buttons = 0, pad.lx = pad.ly = 128;
    ImGuiIO& io = ImGui::GetIO();
    static const struct {
        uint16_t bit;
        ImGuiKey key;
    } map[] = {
        { PS3_CONSOLE_PAD_CROSS, ImGuiKey_GamepadFaceDown },   { PS3_CONSOLE_PAD_CIRCLE, ImGuiKey_GamepadFaceRight },
        { PS3_CONSOLE_PAD_TRIANGLE, ImGuiKey_GamepadFaceUp },  { PS3_CONSOLE_PAD_SQUARE, ImGuiKey_GamepadFaceLeft },
        { PS3_CONSOLE_PAD_UP, ImGuiKey_GamepadDpadUp },        { PS3_CONSOLE_PAD_DOWN, ImGuiKey_GamepadDpadDown },
        { PS3_CONSOLE_PAD_LEFT, ImGuiKey_GamepadDpadLeft },    { PS3_CONSOLE_PAD_RIGHT, ImGuiKey_GamepadDpadRight },
        { PS3_CONSOLE_PAD_L1, ImGuiKey_GamepadL1 },            { PS3_CONSOLE_PAD_R1, ImGuiKey_GamepadR1 },
        { PS3_CONSOLE_PAD_L2, ImGuiKey_GamepadL2 },            { PS3_CONSOLE_PAD_R2, ImGuiKey_GamepadR2 },
        { PS3_CONSOLE_PAD_START, ImGuiKey_GamepadStart },      { PS3_CONSOLE_PAD_SELECT, ImGuiKey_GamepadBack },
    };
    for (const auto& m : map)
        if ((pad.buttons ^ g_buttons) & m.bit) io.AddKeyEvent(m.key, (pad.buttons & m.bit) != 0);
    g_buttons = pad.buttons;
    /* the left stick, as ImGui's analog keys (a dead zone of a quarter) */
    const auto axis = [](uint8_t v, bool positive) {
        const float f = ((float)v - 128.0f) / 127.0f;
        const float a = positive ? f : -f;
        return a > 0.25f ? std::min(1.0f, (a - 0.25f) / 0.75f) : 0.0f;
    };
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickLeft, axis(pad.lx, false) > 0, axis(pad.lx, false));
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickRight, axis(pad.lx, true) > 0, axis(pad.lx, true));
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickUp, axis(pad.ly, false) > 0, axis(pad.ly, false));
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown, axis(pad.ly, true) > 0, axis(pad.ly, true));
}

}  // namespace

bool ui_init(const char* title, int width, int height, const std::string& font_path, float font_px)
{
    (void)title;
    (void)width;
    (void)height;
    (void)font_path;
    (void)font_px;
    g.gipa = (PFN_vkGetInstanceProcAddr)ps3_console_vk_loader();
    if (!g.gipa) return false;
    g.vkCreateInstance = (PFN_vkCreateInstance)g.gipa(VK_NULL_HANDLE, "vkCreateInstance");
    const char* exts[8];
    const int n = ps3_console_vk_instance_extensions(exts, 8);
    if (!g.vkCreateInstance || n < 0) return false;
    VkApplicationInfo app{ VK_STRUCTURE_TYPE_APPLICATION_INFO };
    app.pApplicationName = "dod3 launcher";
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ic{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    ic.pApplicationInfo = &app;
    ic.enabledExtensionCount = (uint32_t)n;
    ic.ppEnabledExtensionNames = exts;
    if (!check(g.vkCreateInstance(&ic, nullptr, &g.instance), "vkCreateInstance")) return false;
    uint64_t surface = 0;
    if (!load_instance_functions() || ps3_console_vk_create_surface((void*)g.instance, &surface) != 0) {
        destroy_all();
        return false;
    }
    g.surface = (VkSurfaceKHR)surface;
    if (!make_device() || !make_swapchain()) {
        destroy_all();
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    g_imgui = true;
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    io.BackendPlatformName = "dod3_console";
    io.DisplaySize = ImVec2((float)g.extent.width, (float)g.extent.height);
    if (!ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_1, vk_fn)) {
        fprintf(stderr, "[launcher] ImGui could not load the Vulkan functions\n");
        destroy_all();
        return false;
    }
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = VK_API_VERSION_1_1;
    info.Instance = g.instance;
    info.PhysicalDevice = g.phys;
    info.Device = g.device;
    info.QueueFamily = g.family;
    info.Queue = g.queue;
    info.DescriptorPoolSize = 64;
    info.MinImageCount = 2;
    info.ImageCount = (uint32_t)std::max<size_t>(2, g.images.size());
    info.PipelineInfoMain.RenderPass = g.pass;
    info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    if (!ImGui_ImplVulkan_Init(&info)) {
        destroy_all();
        return false;
    }
    g_backend = true;
    g_first_present = true;
    g_buttons = 0;
    g_last = std::chrono::steady_clock::now();
    size_t left = 0, all = 0;   /* the console's flexible memory (0 where there is no such thing) */
    ps3_console_heap_budget(&left, &all);
    fprintf(stderr, "[launcher] on the display at %ux%u (%zu images); memory: %zu of %zu MiB left\n", g.extent.width,
            g.extent.height, g.images.size(), left >> 20, all >> 20);
    return true;
}

bool ui_frame_begin()
{
    if (ps3_console_pump() != 0) return false;   /* the system asks the title to close */
    ImGuiIO& io = ImGui::GetIO();
    const auto now = std::chrono::steady_clock::now();
    io.DeltaTime = std::max(1e-4f, std::chrono::duration<float>(now - g_last).count());
    g_last = now;
    io.DisplaySize = ImVec2((float)g.extent.width, (float)g.extent.height);
    feed_pad();
    ImGui_ImplVulkan_NewFrame();
    ImGui::NewFrame();
    return true;
}

void ui_frame_end()
{
    ImGui::Render();
    ImDrawData* dd = ImGui::GetDrawData();
    g.vkWaitForFences(g.device, 1, &g.done, VK_TRUE, UINT64_MAX);
    uint32_t index = 0;
    VkResult r = g.vkAcquireNextImageKHR(g.device, g.swapchain, UINT64_MAX, g.acquired, VK_NULL_HANDLE, &index);
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return;
    g.vkResetFences(g.device, 1, &g.done);
    g.vkResetCommandBuffer(g.cmd, 0);
    VkCommandBufferBeginInfo bi{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    g.vkBeginCommandBuffer(g.cmd, &bi);
    VkClearValue clear{};
    clear.color = { { 0.0f, 0.0f, 0.0f, 1.0f } };
    VkRenderPassBeginInfo rb{ VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    rb.renderPass = g.pass;
    rb.framebuffer = g.framebuffers[index];
    rb.renderArea.extent = g.extent;
    rb.clearValueCount = 1;
    rb.pClearValues = &clear;
    g.vkCmdBeginRenderPass(g.cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    ImGui_ImplVulkan_RenderDrawData(dd, g.cmd);
    g.vkCmdEndRenderPass(g.cmd);

    /* a test's grab: the image copied out between drawing and presenting */
    const std::string grab = grab_request();
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    if (!grab.empty()) {
        VkBufferCreateInfo bc{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        bc.size = (VkDeviceSize)g.extent.width * g.extent.height * 4;
        bc.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (g.vkCreateBuffer(g.device, &bc, nullptr, &buf) == VK_SUCCESS) {
            VkMemoryRequirements req;
            g.vkGetBufferMemoryRequirements(g.device, buf, &req);
            VkPhysicalDeviceMemoryProperties mp;
            g.vkGetPhysicalDeviceMemoryProperties(g.phys, &mp);
            uint32_t type = UINT32_MAX;
            const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            for (uint32_t i = 0; i < mp.memoryTypeCount && type == UINT32_MAX; i++)
                if ((req.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) type = i;
            VkMemoryAllocateInfo ma{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
            ma.allocationSize = req.size;
            ma.memoryTypeIndex = type;
            if (type == UINT32_MAX || g.vkAllocateMemory(g.device, &ma, nullptr, &mem) != VK_SUCCESS ||
                g.vkBindBufferMemory(g.device, buf, mem, 0) != VK_SUCCESS) {
                if (mem) g.vkFreeMemory(g.device, mem, nullptr);
                g.vkDestroyBuffer(g.device, buf, nullptr);
                buf = VK_NULL_HANDLE;
                mem = VK_NULL_HANDLE;
            }
        }
        if (buf) {
            VkImageMemoryBarrier b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
            b.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            b.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            b.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = g.images[index];
            b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
            g.vkCmdPipelineBarrier(g.cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                   0, 0, nullptr, 0, nullptr, 1, &b);
            VkBufferImageCopy c{};
            c.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
            c.imageExtent = { g.extent.width, g.extent.height, 1 };
            g.vkCmdCopyImageToBuffer(g.cmd, g.images[index], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &c);
            b.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            b.dstAccessMask = 0;
            b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            g.vkCmdPipelineBarrier(g.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0,
                                   nullptr, 0, nullptr, 1, &b);
        }
    }
    g.vkEndCommandBuffer(g.cmd);
    const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.waitSemaphoreCount = 1;
    si.pWaitSemaphores = &g.acquired;
    si.pWaitDstStageMask = &stage;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &g.cmd;
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores = &g.rendered;
    if (g.vkQueueSubmit(g.queue, 1, &si, g.done) != VK_SUCCESS) return;
    if (buf) {
        g.vkWaitForFences(g.device, 1, &g.done, VK_TRUE, UINT64_MAX);
        grab_write(grab, buf, mem);
        g.vkDestroyBuffer(g.device, buf, nullptr);
        g.vkFreeMemory(g.device, mem, nullptr);
    }
    if (g_first_present) {   /* the console's splash goes once there is a picture */
        ps3_console_first_frame();
        g_first_present = false;
    }
    VkPresentInfoKHR pi{ VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &g.rendered;
    pi.swapchainCount = 1;
    pi.pSwapchains = &g.swapchain;
    pi.pImageIndices = &index;
    g.vkQueuePresentKHR(g.queue, &pi);
}

void ui_shutdown()
{
#if defined(__SWITCH__)
    /* On a Switch OLED the game ended a second or two after the launcher's
     * objects were destroyed, with no crash report: the driver hands its
     * images to the system's compositor as they are (zero-copy), which may
     * still show the last of them. Here they are kept (and the GPU waited
     * for) until the process ends; DOD3_LAUNCHER_KEEP_VK=0 destroys them. */
    const char* keep = getenv("DOD3_LAUNCHER_KEEP_VK");
    if (!keep || strcmp(keep, "0") != 0) {
        if (g.device) g.vkDeviceWaitIdle(g.device);
        fprintf(stderr, "[launcher] its Vulkan objects are kept (DOD3_LAUNCHER_KEEP_VK=0 destroys them)\n");
        return;
    }
#endif
    destroy_all();
    size_t left = 0, all = 0;
    ps3_console_heap_budget(&left, &all);
    fprintf(stderr, "[launcher] its Vulkan objects are destroyed; memory: %zu of %zu MiB left\n", left >> 20, all >> 20);
}

/* No file pickers on a console: the files to install are put in the title's
 * install folder instead. */
std::vector<std::filesystem::path> ui_pick_files(const char*, const std::vector<std::pair<std::string, std::string>>&)
{
    return {};
}
std::filesystem::path ui_pick_folder(const char*) { return {}; }

}  // namespace dod3setup
