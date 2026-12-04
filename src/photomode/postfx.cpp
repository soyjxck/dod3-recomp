/*
 * The photo mode's post-processing (depth of field, bloom, colour grading
 * and the area's LUT, motion blur, the blood on screen) and the logo's
 * placements.
 *
 * The engine makes the post-process scene proxies anew every frame, on the
 * game thread (UPostProcessEffect::CreateSceneProxy), and only then hands
 * them to the render thread. src/patches/sysset.cpp calls
 * dod3_photomode_apply_postfx with each new proxy before it is handed over,
 * so the render thread never sees a proxy being written. Nothing has to be
 * put back when the photo mode ends: the next frame's proxies are the game's
 * own. Only the LUT blender keeps what it made from the last grading, so it
 * is told to make its LUT again for a few frames after an override ends.
 */
#include <math.h>
#include <stdint.h>
#include <atomic>
#include <mutex>
#include "cpu/eboot.h"
#include "cpu/ppu.h"
#include "input/freecam.h"
#include "photomode/internal.h"
#include "photomode/photomode.h"

namespace {

std::mutex s_postfx_mu;
Dod3PhotoPostFx s_postfx{};
Dod3PhotoSceneSnapshot s_scene_snap{};
std::atomic<int> s_lut_dirty_frames{ 0 };   /* frames left in which the LUT is made again */

}  // namespace

namespace dod3photo {

void postfx_on_exit()
{
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    if (s_postfx.color_override) s_lut_dirty_frames = 4;
    s_postfx = Dod3PhotoPostFx{};
    s_scene_snap = Dod3PhotoSceneSnapshot{};
}

void postfx_tick_autofocus(float pawn_dist)
{
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    if (s_postfx.dof_mode == 2 && s_postfx.dof_auto_focus) s_postfx.dof_focus_dist = pawn_dist;
}

}  // namespace dod3photo

void dod3_photomode_get_postfx(Dod3PhotoPostFx* out)
{
    if (!out) return;
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    *out = s_postfx;
}

void dod3_photomode_set_postfx(const Dod3PhotoPostFx& in)
{
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    if (s_postfx.color_override && !in.color_override) s_lut_dirty_frames = 4;
    s_postfx = in;
    if (s_postfx.color_override) s_lut_dirty_frames = 4;
}

void dod3_photomode_reset_postfx()
{
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    if (s_postfx.color_override) s_lut_dirty_frames = 4;
    s_postfx = Dod3PhotoPostFx{};
}

void dod3_photomode_apply_preset(int preset_id)
{
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    const bool was_color = s_postfx.color_override;
    const int keep_grid = s_postfx.grid_mode;
    const int keep_letterbox = s_postfx.letterbox_mode;
    const bool keep_blood = s_postfx.hide_blood;
    const bool keep_logo_enabled = s_postfx.logo_enabled;
    const float keep_logo_x = s_postfx.logo_x;
    const float keep_logo_y = s_postfx.logo_y;
    const float keep_logo_scale = s_postfx.logo_scale;
    const float keep_logo_rotation = s_postfx.logo_rotation;
    const float keep_logo_opacity = s_postfx.logo_opacity;
    const int keep_logo_preset = s_postfx.logo_preset;

    Dod3PhotoPostFx p{};
    p.grid_mode = keep_grid;
    p.letterbox_mode = keep_letterbox;
    p.hide_blood = keep_blood;
    p.logo_enabled = keep_logo_enabled;
    p.logo_x = keep_logo_x;
    p.logo_y = keep_logo_y;
    p.logo_scale = keep_logo_scale;
    p.logo_rotation = keep_logo_rotation;
    p.logo_opacity = keep_logo_opacity;
    p.logo_preset = keep_logo_preset;

    switch (preset_id) {
    case 0: /* Game Default */ p.active_preset = 0; break;
    case 1:   /* Clean */
        p.active_preset = 1;
        p.dof_mode = 1;
        p.bloom_mode = 0;
        p.motion_blur_mode = 1;
        p.color_override = true;
        p.lut_strength = 0.0f;
        p.exposure_ev = 0.05f;
        p.contrast = 1.05f;
        p.saturation = 1.05f;
        break;
    case 2:   /* Portrait */
        p.active_preset = 2;
        p.dof_mode = 2;
        p.dof_auto_focus = true;
        p.dof_focus_dist = 300.0f;
        p.dof_inner_radius = 90.0f;
        p.dof_blur_kernel = 18.0f;
        p.dof_near_blur = 0.65f;
        p.dof_far_blur = 0.90f;
        p.dof_falloff = 2.2f;
        p.bloom_mode = 2;
        p.bloom_scale = 1.15f;
        p.bloom_threshold = 1.0f;
        p.bloom_kernel = 18.0f;
        p.motion_blur_mode = 1;
        p.color_override = true;
        p.lut_strength = 0.65f;
        p.exposure_ev = 0.08f;
        p.contrast = 1.08f;
        p.shadow_lift = 0.01f;
        p.saturation = 1.08f;
        p.temperature = 0.10f;
        break;
    case 3:   /* Noir */
        p.active_preset = 3;
        p.dof_mode = 0;
        p.bloom_mode = 2;
        p.bloom_scale = 1.35f;
        p.bloom_threshold = 0.85f;
        p.bloom_kernel = 22.0f;
        p.motion_blur_mode = 1;
        p.color_override = true;
        p.lut_strength = 0.0f;
        p.exposure_ev = -0.05f;
        p.contrast = 1.32f;
        p.shadow_lift = -0.04f;
        p.saturation = 0.0f;
        break;
    case 4:   /* Dreamy */
        p.active_preset = 4;
        p.dof_mode = 2;
        p.dof_auto_focus = true;
        p.dof_focus_dist = 320.0f;
        p.dof_inner_radius = 120.0f;
        p.dof_blur_kernel = 22.0f;
        p.dof_near_blur = 0.70f;
        p.dof_far_blur = 0.85f;
        p.dof_falloff = 1.5f;
        p.bloom_mode = 2;
        p.bloom_scale = 2.20f;
        p.bloom_threshold = 0.65f;
        p.bloom_kernel = 32.0f;
        p.bloom_tint[0] = 1.0f;
        p.bloom_tint[1] = 0.94f;
        p.bloom_tint[2] = 0.96f;
        p.motion_blur_mode = 1;
        p.color_override = true;
        p.lut_strength = 0.50f;
        p.exposure_ev = 0.15f;
        p.contrast = 0.92f;
        p.shadow_lift = 0.04f;
        p.saturation = 0.92f;
        p.temperature = 0.18f;
        p.tint = 0.12f;
        break;
    case 5:   /* Vibrant */
        p.active_preset = 5;
        p.dof_mode = 0;
        p.bloom_mode = 2;
        p.bloom_scale = 1.25f;
        p.bloom_threshold = 0.95f;
        p.bloom_kernel = 20.0f;
        p.motion_blur_mode = 1;
        p.color_override = true;
        p.lut_strength = 0.25f;
        p.exposure_ev = 0.05f;
        p.contrast = 1.14f;
        p.shadow_lift = -0.015f;
        p.saturation = 1.45f;
        p.temperature = 0.08f;
        p.tint = -0.04f;
        break;
    default: p.active_preset = 0; break;
    }

    if (was_color && !p.color_override) s_lut_dirty_frames = 4;
    if (p.color_override) s_lut_dirty_frames = 4;
    s_postfx = p;
}

void dod3_photomode_apply_logo_preset(int preset_id)
{
    struct LogoPreset {
        float x, y, scale, rotation;
    };
    static constexpr LogoPreset kLogoPresets[9] = {
        { 0.16f, 0.14f, 0.52f, 0.0f }, /* 0: Top Left */
        { 0.50f, 0.17f, 0.78f, 0.0f }, /* 1: Top Center */
        { 0.84f, 0.14f, 0.52f, 0.0f }, /* 2: Top Right */
        { 0.16f, 0.86f, 0.52f, 0.0f }, /* 3: Bottom Left */
        { 0.50f, 0.83f, 0.78f, 0.0f }, /* 4: Bottom Center */
        { 0.84f, 0.86f, 0.52f, 0.0f }, /* 5: Bottom Right */
        { 0.50f, 0.50f, 1.15f, 0.0f }, /* 6: Center Hero */
        { 0.20f, 0.80f, 0.65f, -12.0f }, /* 7: Tilted Left */
        { 0.09f, 0.50f, 0.68f, -90.0f }, /* 8: Vertical Edge */
    };
    if (preset_id < 0 || preset_id >= 9) return;
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    const LogoPreset& lp = kLogoPresets[preset_id];
    s_postfx.logo_enabled = true;
    s_postfx.logo_x = lp.x;
    s_postfx.logo_y = lp.y;
    s_postfx.logo_scale = lp.scale;
    s_postfx.logo_rotation = lp.rotation;
    s_postfx.logo_preset = preset_id;
}

bool dod3_photomode_scene_snapshot(Dod3PhotoSceneSnapshot* out)
{
    if (!out) return false;
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    *out = s_scene_snap;
    return s_scene_snap.valid;
}

bool dod3_photomode_focus_character(float* out_dist)
{
    Dod3FreeCamState cam{};
    if (!dod3_freecam_get_state(&cam) || cam.pawn_distance <= 0.0f) return false;
    {
        std::lock_guard<std::mutex> lk(s_postfx_mu);
        s_postfx.dof_focus_dist = cam.pawn_distance;
    }
    if (out_dist) *out_dist = cam.pawn_distance;
    return true;
}

bool dod3_photomode_hide_blood()
{
    if (!dod3_photomode_active()) return false;
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    return s_postfx.hide_blood;
}

void dod3_photomode_apply_postfx(ppu_context* ctx, uint32_t proxy, bool is_uber)
{
#ifdef DOD3_FN_UBER_CREATE_PROXY
    using namespace dod3photo;
    const bool active = dod3_photomode_active();
    /* the usual case, the photo mode off: one load, nothing else */
    if (!active && s_lut_dirty_frames.load(std::memory_order_relaxed) <= 0) return;
    if (!proxy || !readable(proxy, is_uber ? 0x124u : 0x70u)) return;

    if (!active) {
        (void)ctx;
        if (is_uber) {
            int left = s_lut_dirty_frames.load();
            bool need_rebuild = false;
            while (left > 0 && !(need_rebuild = s_lut_dirty_frames.compare_exchange_weak(left, left - 1))) {}
            if (need_rebuild) {
                const uint32_t flags = vm_read32(proxy + DOD3_O_UBER_PROXY_LUT_CHANGED);
                vm_write32(proxy + DOD3_O_UBER_PROXY_LUT_CHANGED, flags | 0x80000000u);
            }
        }
        return;
    }

    /* Capture live game post-process defaults before overriding. */
    Dod3PhotoSceneSnapshot snap{};
    snap.valid = true;
    snap.dof_falloff = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_FALLOFF), 0.25f, 8.0f);
    snap.dof_blur_kernel = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLUR_KERNEL), 0.5f, 32.0f);
    snap.dof_near_blur = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLUR_NEAR), 0.0f, 1.0f);
    snap.dof_far_blur = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLUR_FAR), 0.0f, 1.0f);
    snap.dof_inner_radius = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_FOCUS_RADIUS), 0.0f, 4000.0f);
    const float raw_fd = guest_float(proxy + DOD3_O_DOF_PROXY_FOCUS_DIST);
    snap.dof_focus_dist = (isfinite(raw_fd) && raw_fd >= 10.0f && raw_fd <= 15000.0f) ? raw_fd : 350.0f;
    snap.bloom_scale = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_SCALE), 0.0f, 4.0f);
    snap.bloom_threshold = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_THRESH), 0.0f, 4.0f);
    snap.bloom_kernel = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_KERNEL), 1.0f, 64.0f);
    for (int i = 0; i < 3; i++)
        snap.bloom_tint[i] = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_TINT + (uint32_t)i * 4u), 0.0f, 1.0f);

    Dod3PhotoPostFx cfg{};
    bool rebuild_lut_restoring = false;
    {
        std::lock_guard<std::mutex> lk(s_postfx_mu);
        s_scene_snap = snap;
        cfg = s_postfx;
        if (is_uber && !cfg.color_override && s_lut_dirty_frames.load() > 0) {
            s_lut_dirty_frames--;
            rebuild_lut_restoring = true;
        }
    }

    /* Depth of Field */
    if (cfg.dof_mode == 1) {
        vm_write32(proxy + DOD3_O_DOF_PROXY_BLUR_NEAR, 0u);
        vm_write32(proxy + DOD3_O_DOF_PROXY_BLUR_MIN, 0u);
        vm_write32(proxy + DOD3_O_DOF_PROXY_BLUR_FAR, 0u);
    } else if (cfg.dof_mode == 2) {
        vm_write8(proxy + DOD3_O_DOF_PROXY_FOCUS_TYPE, 0); /* FOCUS_Distance */
        set_guest_float(proxy + DOD3_O_DOF_PROXY_FOCUS_DIST, clampf(cfg.dof_focus_dist, 1.0f, 50000.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_FOCUS_RADIUS, clampf(cfg.dof_inner_radius, 0.0f, 10000.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLUR_KERNEL, clampf(cfg.dof_blur_kernel, 0.5f, 32.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLUR_NEAR, clampf(cfg.dof_near_blur, 0.0f, 1.0f));
        vm_write32(proxy + DOD3_O_DOF_PROXY_BLUR_MIN, 0u);
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLUR_FAR, clampf(cfg.dof_far_blur, 0.0f, 1.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_FALLOFF, clampf(cfg.dof_falloff, 0.1f, 16.0f));
    }

    /* Bloom */
    if (cfg.bloom_mode == 1) {
        vm_write32(proxy + DOD3_O_DOF_PROXY_BLOOM_SCALE, 0u);
    } else if (cfg.bloom_mode == 2) {
        const float old_k = guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_KERNEL);
        const float new_k = clampf(cfg.bloom_kernel, 1.0f, 64.0f);
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_SCALE, clampf(cfg.bloom_scale, 0.0f, 4.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_THRESH, clampf(cfg.bloom_threshold, 0.0f, 4.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_KERNEL, new_k);
        for (int i = 0; i < 3; i++)
            set_guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_TINT + (uint32_t)i * 4u,
                            clampf(cfg.bloom_tint[i], 0.0f, 1.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_TINT + 12u, 1.0f);
        if (is_uber) {
            if (isfinite(old_k) && old_k > 0.01f) {
                const float ratio = new_k / old_k;
                for (uint32_t i = 0; i < 3; i++) {
                    const float s = guest_float(proxy + DOD3_O_UBER_PROXY_BLOOM_SCALES + i * 4u);
                    if (isfinite(s)) set_guest_float(proxy + DOD3_O_UBER_PROXY_BLOOM_SCALES + i * 4u, s * ratio);
                }
            } else {
                set_guest_float(proxy + DOD3_O_UBER_PROXY_BLOOM_SCALES + 0u, 0.25f * new_k);
                set_guest_float(proxy + DOD3_O_UBER_PROXY_BLOOM_SCALES + 4u, 1.0f * new_k);
                set_guest_float(proxy + DOD3_O_UBER_PROXY_BLOOM_SCALES + 8u, 3.0f * new_k);
            }
        }
    }

    if (!is_uber) return;

    /* Motion Blur */
    if (cfg.motion_blur_mode == 1)
        vm_write32(proxy + DOD3_O_UBER_PROXY_MOTION_BLUR, 0u);
    else if (cfg.motion_blur_mode == 2)
        vm_write32(proxy + DOD3_O_UBER_PROXY_MOTION_BLUR, 1u);

    /* Color Grading & Area LUT Strength */
    if (cfg.color_override) {
        vm_write32(proxy + DOD3_O_UBER_PROXY_SCENE_EFFECT, 1u);

        const float grade_s = clampf(cfg.lut_strength, 0.0f, 1.0f);
        auto safe_f = [](uint32_t ea, float fallback, float lo) {
            const float v = guest_float(ea);
            if (!isfinite(v)) return fallback;
            return v < lo ? lo : v;
        };

        float g_sh[3], g_hl[3], g_mt[3], g_col[3];
        for (uint32_t i = 0; i < 3; i++) {
            const float raw_sh = guest_float(proxy + DOD3_O_UBER_PROXY_SHADOWS + i * 4u);
            g_sh[i] = isfinite(raw_sh) ? raw_sh : 0.0f;
            g_hl[i] = safe_f(proxy + DOD3_O_UBER_PROXY_HIGHLIGHTS + i * 4u, 1.0f, 0.05f);
            g_mt[i] = safe_f(proxy + DOD3_O_UBER_PROXY_MIDTONES + i * 4u, 1.0f, 0.05f);
            const float raw_col = guest_float(proxy + DOD3_O_UBER_PROXY_COLORIZE + i * 4u);
            g_col[i] = isfinite(raw_col) ? clampf(raw_col, 0.05f, 4.0f) : 1.0f;
        }
        const float raw_desat = guest_float(proxy + DOD3_O_UBER_PROXY_DESAT);
        const float g_desat = isfinite(raw_desat) ? clampf(raw_desat, -1.0f, 1.0f) : 0.0f;

        const float exp_mul = powf(2.0f, -cfg.exposure_ev);
        const float user_col[3] = {
            clampf(1.0f + cfg.temperature * 0.30f + cfg.tint * 0.15f, 0.2f, 2.0f),
            clampf(1.0f - cfg.tint * 0.25f, 0.2f, 2.0f),
            clampf(1.0f - cfg.temperature * 0.30f + cfg.tint * 0.15f, 0.2f, 2.0f),
        };

        for (uint32_t i = 0; i < 3; i++) {
            const float base_sh = g_sh[i] * grade_s;
            const float base_hl = 1.0f + (g_hl[i] - 1.0f) * grade_s;
            const float base_mt = 1.0f + (g_mt[i] - 1.0f) * grade_s;
            const float base_col = 1.0f + (g_col[i] - 1.0f) * grade_s;

            set_guest_float(proxy + DOD3_O_UBER_PROXY_SHADOWS + i * 4u, clampf(base_sh - cfg.shadow_lift, -0.5f, 0.5f));
            set_guest_float(proxy + DOD3_O_UBER_PROXY_HIGHLIGHTS + i * 4u,
                            clampf(base_hl * exp_mul, 0.05f, 8.0f)); /* shader takes 1/HighLights: never 0 */
            set_guest_float(proxy + DOD3_O_UBER_PROXY_MIDTONES + i * 4u, clampf(base_mt * cfg.contrast, 0.2f, 3.0f));
            set_guest_float(proxy + DOD3_O_UBER_PROXY_COLORIZE + i * 4u, clampf(base_col * user_col[i], 0.2f, 2.0f));
        }
        const float base_desat = g_desat * grade_s;
        set_guest_float(proxy + DOD3_O_UBER_PROXY_DESAT,
                        clampf(1.0f - (1.0f - base_desat) * cfg.saturation, -1.0f, 1.0f));

        if (grade_s < 0.999f && ctx) {
            const float neutral_w = (grade_s <= 0.001f) ? 1.0f : (1.0f - grade_s);
            const uint64_t saved_r3 = ctx->gpr[3];
            const uint64_t saved_lr = ctx->lr;
            ctx->gpr[3] = proxy + DOD3_O_UBER_PROXY_LUT_TEX_DATA;
            ctx->gpr[4] = 0; /* NULL = neutral identity LUT */
            ctx->fpr[1] = (double)neutral_w;
            DOD3_FN_LUT_PUSH(ctx);
            dod3_drain(ctx);
            ctx->gpr[3] = saved_r3;
            ctx->lr = saved_lr;
        }

        const uint32_t flags = vm_read32(proxy + DOD3_O_UBER_PROXY_LUT_CHANGED);
        vm_write32(proxy + DOD3_O_UBER_PROXY_LUT_CHANGED, flags | 0x80000000u);
    } else if (rebuild_lut_restoring) {
        const uint32_t flags = vm_read32(proxy + DOD3_O_UBER_PROXY_LUT_CHANGED);
        vm_write32(proxy + DOD3_O_UBER_PROXY_LUT_CHANGED, flags | 0x80000000u);
    }
#else
    (void)ctx;
    (void)proxy;
    (void)is_uber;
#endif
}
