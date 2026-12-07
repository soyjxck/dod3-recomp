/* The in-game layer over the Metal renderer's frames (rsx_overlay_set,
 * RSX_OVERLAY_METAL): the trophy pop-up, the game's message dialogs, the
 * "Preparing shaders" bar and the performance read-out, as on Direct3D 12
 * (src/ui/overlay.cpp composes them; this file is the Metal backend's part).
 * Drawn into the window's texture after the frame, before the present, with
 * a render pass that loads it; nothing is set up, and nothing drawn, on a
 * frame with nothing to show. */
#include "imgui.h"
#include "backends/imgui_impl_metal.h"
#include "rsx_draw_engine.h"

#import <Metal/Metal.h>

#include <cmath>
#include <cstdint>
#include <cstdio>

bool dod3_overlay_metal_begin();
void dod3_overlay_metal_compose(const rsx_overlay_frame* f, void (*new_frame)(void*), void* arg);
void dod3_overlay_metal_failed();

namespace {

bool g_backend;   /* ImGui_ImplMetal_Init done (in the overlay's context) */

void metal_new_frame(void* rpd)
{
    ImGui_ImplMetal_NewFrame((__bridge MTLRenderPassDescriptor*)rpd);
}

MTLRenderPassDescriptor* pass_over(id<MTLTexture> t)
{
    MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
    rpd.colorAttachments[0].texture = t;
    rpd.colorAttachments[0].loadAction = MTLLoadActionLoad;   /* over the frame */
    rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
    return rpd;
}

/* An HDR window (RSX_HDR: RGBA16Float, extended linear sRGB) takes linear
 * values, and ImGui's colours are sRGB's: dark panels came out grey. The
 * vertices' colours to linear, once a frame, before either pass; 1.0 stays
 * 1.0, the SDR white of the EDR layer. (Icons keep their texels: the art is
 * small, and a texture of its own would mean a backend of our own.) */
void to_linear(ImDrawData* dd)
{
    static uint8_t lut[256];
    static bool made;
    if (!made) {
        for (int i = 0; i < 256; i++) {
            const float c = (float)i / 255.0f;
            const float l = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
            lut[i] = (uint8_t)std::lround(l * 255.0f);
        }
        made = true;
    }
    for (ImDrawList* dl : dd->CmdLists)
        for (ImDrawVert& v : dl->VtxBuffer) {
            const ImU32 c = v.col;
            v.col = (c & IM_COL32_A_MASK) | ((ImU32)lut[(c >> IM_COL32_R_SHIFT) & 0xFF] << IM_COL32_R_SHIFT) |
                    ((ImU32)lut[(c >> IM_COL32_G_SHIFT) & 0xFF] << IM_COL32_G_SHIFT) |
                    ((ImU32)lut[(c >> IM_COL32_B_SHIFT) & 0xFF] << IM_COL32_B_SHIFT);
        }
}

void draw_into(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* rpd)
{
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rpd];
    if (!enc) return;
    [enc pushDebugGroup:@"dod3 overlay"];
    ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), cb, enc);
    [enc popDebugGroup];
    [enc endEncoding];
}

}  // namespace

void dod3_overlay_metal_frame(const rsx_overlay_frame* f, void*)
{
    if (f->api != RSX_OVERLAY_METAL || !f->width || !f->height || !f->target || !f->list) return;
    if (!dod3_overlay_metal_begin()) return;   /* nothing to show this frame */
    @autoreleasepool {
        if (!g_backend) {
            if (!ImGui_ImplMetal_Init((__bridge id<MTLDevice>)f->device)) {
                fprintf(stderr, "[overlay] the Metal backend did not start: the in-game layer is off\n");
                dod3_overlay_metal_failed();
                return;
            }
            g_backend = true;
            fprintf(stderr, "[overlay] in-game layer on (Metal, format %u)\n", f->format);
        }
        id<MTLCommandBuffer> cb = (__bridge id<MTLCommandBuffer>)f->list;
        id<MTLTexture> target = (__bridge id<MTLTexture>)(void*)(uintptr_t)f->target;
        MTLRenderPassDescriptor* rpd = pass_over(target);
        dod3_overlay_metal_compose(f, metal_new_frame, (__bridge void*)rpd);
        if (target.pixelFormat == MTLPixelFormatRGBA16Float) to_linear(ImGui::GetDrawData());
        draw_into(cb, rpd);
        /* the window grab (PS3RECOMP_METAL_WINDOW_GRAB) shows what the window does */
        if (f->image) {
            id<MTLTexture> grab = (__bridge id<MTLTexture>)(void*)(uintptr_t)f->image;
            if (grab.pixelFormat == target.pixelFormat && grab.width == target.width && grab.height == target.height)
                draw_into(cb, pass_over(grab));
        }
    }
}
