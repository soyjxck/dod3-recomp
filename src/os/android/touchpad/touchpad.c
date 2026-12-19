#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "rsx_draw_engine.h"
#include "shaders_spv.h"
#include "touchpad_bridge.h"

/* --- Push Constant layout matching overlay.vert / overlay.frag --- */
typedef struct {
    float cx, cy, hw, hh;
    float shape, icon, alpha, pressed;
    float radius, border_px, screen_w, screen_h;
    float r, g, b, border_alpha;
} PushConst;

/* --- PS3 Pad State (matches CellPadHostInput in cellPad.h) --- */
typedef struct CellPadHostInput {
    uint16_t buttons;
    uint8_t lx, ly, rx, ry;
    uint8_t l2, r2;
} CellPadHostInput;

/* --- Global state --- */
static int g_initialized = 0;

/* Vulkan device & functions (resolved lazily in tp_overlay_cb) */
static VkDevice g_vk_dev = VK_NULL_HANDLE;
static int g_vk_procs_ok = 0;
static PFN_vkCreateShaderModule p_CreateShaderModule = NULL;
static PFN_vkDestroyShaderModule p_DestroyShaderModule = NULL;
static PFN_vkCreatePipelineLayout p_CreatePipelineLayout = NULL;
static PFN_vkDestroyPipelineLayout p_DestroyPipelineLayout = NULL;
static PFN_vkCreateGraphicsPipelines p_CreateGraphicsPipelines = NULL;
static PFN_vkDestroyPipeline p_DestroyPipeline = NULL;
static PFN_vkDeviceWaitIdle p_DeviceWaitIdle = NULL;
static PFN_vkCmdBeginRendering p_CmdBeginRendering = NULL;
static PFN_vkCmdEndRendering p_CmdEndRendering = NULL;
static PFN_vkCmdBindPipeline p_CmdBindPipeline = NULL;
static PFN_vkCmdSetViewport p_CmdSetViewport = NULL;
static PFN_vkCmdSetScissor p_CmdSetScissor = NULL;
static PFN_vkCmdPushConstants p_CmdPushConstants = NULL;
static PFN_vkCmdDraw p_CmdDraw = NULL;

/* Overlay Vulkan pipeline */
static VkPipelineLayout g_pipe_layout = VK_NULL_HANDLE;
static VkPipeline g_pipeline = VK_NULL_HANDLE;
static uint32_t g_pipe_format = 0;
/* The pipelines made for other formats (a swap chain made again in another
 * one, HDR on or off): kept, not destroyed, as frames still in flight may
 * use them; and the format whose pipeline could not be made (not retried). */
#define TP_PIPES_KEPT 4
static struct { uint32_t fmt; VkPipeline pipe; } g_pipes_kept[TP_PIPES_KEPT];
static uint32_t g_pipe_failed_fmt = 0;
static uint32_t g_last_sw = 0;
static uint32_t g_last_sh = 0;

/* --- Virtual Gamepad Controls --- */
enum {
    CTRL_L2 = 0,
    CTRL_L1,
    CTRL_L3,
    CTRL_R2,
    CTRL_R1,
    CTRL_R3,
    CTRL_SELECT,
    CTRL_START,
    CTRL_DPAD_UP,
    CTRL_DPAD_DOWN,
    CTRL_DPAD_LEFT,
    CTRL_DPAD_RIGHT,
    CTRL_TRIANGLE,
    CTRL_CIRCLE,
    CTRL_CROSS,
    CTRL_SQUARE,
    CTRL_LSTICK,
    CTRL_RSTICK,
    CTRL_COUNT
};

typedef struct {
    float nx, ny;     /* Normalized center (0..1) */
    float size;       /* Scale multiplier (default 1.0) */
    uint8_t visible;  /* 1 = shown, 0 = hidden */
    uint8_t shape;    /* 0=circle, 1=roundbox */
    uint8_t icon;     /* SDF icon id */
    uint16_t bit;     /* cellPad bitmask (0 for sticks/L2/R2) */
    float base_hw, base_hh; /* Reference half-size at 1200p height */
} ControlItem;

typedef struct {
    uint32_t magic;
    uint32_t version;
    float global_alpha;
    float global_scale;
    uint8_t show_overlay;
    uint8_t show_rstick;
    uint8_t touch_camera;
    uint8_t _pad;
    ControlItem items[CTRL_COUNT];
} TouchpadConfigV3;

typedef struct {
    uint32_t magic;
    uint32_t version;
    float global_alpha;
    float global_scale;
    float touch_cam_sens;
    uint8_t show_overlay;
    uint8_t show_rstick;
    uint8_t touch_camera;
    uint8_t _pad;
    ControlItem items[CTRL_COUNT];
} TouchpadConfig;

#define CFG_MAGIC 0x44335450 /* "D3TP" */
#define CFG_VER   4

static TouchpadConfig g_cfg;
static int g_cfg_loaded = 0;

/* Active touch state */
#define MAX_FINGERS 10
typedef struct {
    int active;
    uint64_t finger_id;
    int target_ctrl; /* -1 = none, -2 = UI, -3 = touch camera, >=0 = ControlItem */
    int slider_row;  /* -1 = none, slider row id when FINGER_DOWN started in slider */
    int slider_orig_res; /* g_res_idx at slider FINGER_DOWN, to apply RSX_SCALE on release only if changed */
    int slider_orig_fps; /* g_fps_idx at slider FINGER_DOWN, to apply DOD3_FPS on release only if changed */
    int slider_orig_hdr_white;
    int slider_orig_hdr_peak;
    float slider_orig_hdr_contrast;
    float slider_orig_hdr_sat;
    float start_x, start_y;
    float cur_x, cur_y;
    float drag_off_x, drag_off_y;
} FingerState;

static FingerState g_fingers[MAX_FINGERS];
static int g_drawer_open = 0;
static int g_drawer_page = 0;   /* 0 = main PORT MENU, 1 = HDR subpage */
static int g_edit_mode = 0;
static int g_selected_ctrl = -1;
static int g_is_paused = 0;

/* Synchronization for 120Hz SDL_AddEventWatch input thread */
static volatile int g_touch_lock = 0;
static volatile int g_act_lock = 0;

enum {
    ACT_SAVE_CFG = 1u << 0,
    ACT_SYNC_ENV = 1u << 1,
    ACT_ENTER_PAUSE = 1u << 2,
    ACT_EXIT_PAUSE = 1u << 3,
    ACT_APPLY_RES = 1u << 4,
    ACT_APPLY_FPS = 1u << 5,
    ACT_APPLY_VSYNC = 1u << 6,
    ACT_APPLY_UPSCALE = 1u << 7,
    ACT_APPLY_UPQ = 1u << 8,
    ACT_APPLY_DYNRES = 1u << 9,
    ACT_APPLY_SHARP = 1u << 10,
    ACT_QUIT_MENU = 1u << 11,   /* EXIT TO MENU: the app starts again at the launcher */
    ACT_APPLY_HDR = 1u << 12,
    ACT_APPLY_HDR_WHITE = 1u << 13,
    ACT_APPLY_HDR_PEAK = 1u << 14,
    ACT_APPLY_HDR_CONTRAST = 1u << 15,
    ACT_APPLY_HDR_SAT = 1u << 16,
    ACT_APPLY_HDR_GAMMA = 1u << 17,
    ACT_APPLY_HDR_HUE = 1u << 18,
    ACT_APPLY_HDR_HL = 1u << 19,
};
#define ACT_APPLY_ALL_ENV                                                                                            \
    (ACT_APPLY_RES | ACT_APPLY_FPS | ACT_APPLY_VSYNC | ACT_APPLY_UPSCALE | ACT_APPLY_UPQ | ACT_APPLY_DYNRES |        \
     ACT_APPLY_SHARP | ACT_APPLY_HDR | ACT_APPLY_HDR_WHITE | ACT_APPLY_HDR_PEAK | ACT_APPLY_HDR_CONTRAST |           \
     ACT_APPLY_HDR_SAT | ACT_APPLY_HDR_GAMMA | ACT_APPLY_HDR_HUE | ACT_APPLY_HDR_HL)
static volatile uint32_t g_pending_actions = 0;

static inline void tp_lock(volatile int* lk)
{
    while (__atomic_test_and_set(lk, __ATOMIC_ACQUIRE)) {}
}

static inline void tp_unlock(volatile int* lk) { __atomic_clear(lk, __ATOMIC_RELEASE); }

static inline float tp_fabsf(float x) { return x < 0.0f ? -x : x; }

/* Port settings cycles */
static int g_res_idx = 4;    /* RSX_SCALE: one of the nine below */
static int g_up_idx = 0;     /* RSX_UPSCALE: off, FSR 3 (if built), Built-in, FSR 1.0, SGSR2 (where the GPU has it) */
static int g_upq_pct = 65;   /* RSX_UPSCALE_QUALITY, a percent of the Resolution */
static int g_sharp_pct = 30; /* RSX_UPSCALE_SHARPNESS, 0 (off) to 100 (the most) */
static int g_dynres_on = 0;  /* RSX_DYNRES */
static uint64_t g_exit_armed_until = 0;   /* EXIT TO MENU's first tap: a second before this quits */
static int g_fps_idx = 1;    /* 0: Adaptive, 1: 30 (Original), 2..331: 31..360, 332: Unlimited */
static int g_vsync_on = 1;
static float g_res_scale = 1.0f;   /* RSX_SCALE as a number: the labels count from it */

/* HDR subpage state (synced from RSX_HDR* env vars) */
static int g_hdr_on = 0;
static int g_hdr_white = 200;        /* 100..1000 nits, step 50 */
static int g_hdr_peak = 1000;        /* 400..4000 nits, step 100 */
static float g_hdr_contrast = 1.00f; /* 0.70..1.50, step 0.05 */
static float g_hdr_sat = 1.00f;      /* 0.70..1.50, step 0.05 */
static int g_hdr_srgb = 0;           /* 0 = 2.2, 1 = sRGB */
static int g_hdr_hue_idx = 0;        /* 0 = Balanced, 1 = Full, 2 = As SDR */
static int g_hdr_hl_on = 1;          /* 1 = ON, 0 = OFF */
static const char* const HDR_HUE_ENV[3] = { NULL, "1", "0" };
static const char* const HDR_HUE_LABEL[3] = { "HUE: BALANCED", "HUE: FULL", "HUE: AS SDR" };

/* The Resolution row is the game's own size in pixels -- RSX_SCALE of the
 * title's 1280x720, the renderer's "internal resolution" -- not the factor it
 * is set by. The list is the launcher's Resolution row's (the game's own
 * choices included): 480x270 up to 5120x2880. */
#define RES_COUNT 9
static const char* const RES_ENV[RES_COUNT] = { "0.375", "0.5", "0.625", "0.75", "1.0",
                                                "1.5",   "2.0", "3.0",   "4.0" };
static const char* const RES_LABEL[RES_COUNT] = {
    "480x270",   "640x360",   "800x450",  "960x540",  "1280x720",
    "1920x1080", "2560x1440", "3840x2160", "5120x2880",
};
/* Match the launcher. SGSR2 stays last so up_count can omit it on other GPUs. */
static const struct {
    const char* env;
    const char* label;
} UPSCALERS[] = {
    { NULL, "UPSCALE: OFF" },
#ifdef PS3RECOMP_VK_FSR3
    { "fsr3", "UPSCALE: FSR 3" },
#endif
    { "taa", "UPSCALE: BUILT-IN" },
    { "fsr", "UPSCALE: FSR1" },
    { "sgsr2", "UPSCALE: SGSR2" },
};
enum { UP_MAX = sizeof(UPSCALERS) / sizeof(UPSCALERS[0]) };
/* DOD3_FPS: Adaptive, 30 (Original), 31..360, Unlimited (matching Launcher). */
#define FPS_LOW   30
#define FPS_HIGH  360
#define FPS_COUNT (2 + (FPS_HIGH - FPS_LOW) + 1)
static char g_fps_nums[FPS_HIGH - FPS_LOW + 1][4];
static const char* FPS_ENV[FPS_COUNT];
static const char* FPS_LABEL[FPS_COUNT];

/* How many upscalers the drawer cycles: SGSR2 is Qualcomm's and is left out
 * on a device whose GPU is not an Adreno. */
static int up_count(void) { return tp_bridge_sgsr2_supported() ? UP_MAX : UP_MAX - 1; }

/* Stick values (-1..1): instant for cellPad, smoothed for visual thumb ring */
static volatile float g_lx = 0.0f, g_ly = 0.0f;
static volatile float g_rx = 0.0f, g_ry = 0.0f;
static float g_vis_lx = 0.0f, g_vis_ly = 0.0f;
static float g_vis_rx = 0.0f, g_vis_ry = 0.0f;

/* Button tap latch (prevents missed quick taps between cellPad polls) */
static volatile uint16_t g_latched_buttons = 0;
static volatile uint8_t g_latched_l2 = 0;
static volatile uint8_t g_latched_r2 = 0;

/* --- String helpers (freestanding) --- */
static int tp_streq(const char* a, const char* b)
{
    if (!a || !b) return 0;
    while (*a && *b) {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return *a == *b;
}

static int tp_strlen(const char* s)
{
    int n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

/* "0.75" or "75%": the number it starts with, 1 for anything else. */
static float tp_atof(const char* s)
{
    float v = 0.0f;
    int neg = 0;
    if (!s) return 1.0f;
    while (*s == ' ') s++;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') { v = v * 10.0f + (float)(*s - '0'); s++; }
    if (*s == '.') {
        float f = 0.1f;
        s++;
        while (*s >= '0' && *s <= '9') { v += f * (float)(*s - '0'); f *= 0.1f; s++; }
    }
    return neg ? -v : v;
}

static int tp_put_uint(char* out, int at, unsigned v)
{
    char d[12];
    int n = 0;
    do { d[n++] = (char)('0' + (int)(v % 10u)); v /= 10u; } while (v);
    while (n) out[at++] = d[--n];
    out[at] = 0;
    return at;
}

/* The size the scene is drawn at with the amount below: the Resolution times
 * it, rounded as the renderer rounds it (sc_dim, rsx_vulkan_engine.c). */
static void fmt_upq(char* out /* 24 bytes */)
{
    int gw = (int)(1280.0f * g_res_scale + 0.5f), gh = (int)(720.0f * g_res_scale + 0.5f);
    int rw = (int)((float)gw * (float)g_upq_pct / 100.0f + 0.5f);
    int rh = (int)((float)gh * (float)g_upq_pct / 100.0f + 0.5f);
    if (rw < 1) rw = 1;
    if (rh < 1) rh = 1;
    int at = tp_put_uint(out, 0, (unsigned)g_upq_pct);
    out[at++] = '%';
    out[at++] = ' ';
    at = tp_put_uint(out, at, (unsigned)rw);
    out[at++] = 'x';
    tp_put_uint(out, at, (unsigned)rh);
}

/* The amount as the engine takes it: "0.75", "1" at the whole Resolution. */
static void fmt_frac(char* out /* 8 bytes */, int pct)
{
    if (pct >= 100) { out[0] = '1'; out[1] = 0; return; }
    int at = tp_put_uint(out, 0, (unsigned)(pct / 100));
    out[at++] = '.';
    if (pct < 10) out[at++] = '0';
    tp_put_uint(out, at, (unsigned)(pct % 100));
}

static void fmt_float_0_xx(char* out, float v)
{
    if (v < 0.0f) v = 0.0f;
    int centi = (int)(v * 100.0f + 0.5f);
    out[0] = (char)('0' + (centi / 100) % 10);
    out[1] = '.';
    out[2] = (char)('0' + (centi / 10) % 10);
    out[3] = (char)('0' + centi % 10);
    out[4] = '\0';
}

static void init_fps_tables(void)
{
    static int done = 0;
    if (done) return;
    FPS_ENV[0] = "adaptive";
    FPS_LABEL[0] = "Adaptive";
    for (int n = FPS_LOW; n <= FPS_HIGH; n++) {
        int i = n - FPS_LOW;
        tp_put_uint(g_fps_nums[i], 0, (unsigned)n);
        FPS_ENV[1 + i] = g_fps_nums[i];
        FPS_LABEL[1 + i] = (n == FPS_LOW) ? "30 (Original)" : g_fps_nums[i];
    }
    FPS_ENV[FPS_COUNT - 1] = "uncapped";
    FPS_LABEL[FPS_COUNT - 1] = "Unlimited";
    done = 1;
}

static void sync_env_settings(void)
{
    init_fps_tables();
    const char* scale = getenv("RSX_SCALE");
    g_res_idx = 4;   /* 1.0, the title's own 1280x720 */
    if (scale && scale[0]) {
        const float v = tp_atof(scale);
        float best = 1e30f;
        for (int i = 0; i < RES_COUNT; i++) {
            const float d = tp_fabsf(v - tp_atof(RES_ENV[i]));
            if (d < best) {
                best = d;
                g_res_idx = i;
            }
        }
    }

    const char* fps = getenv("DOD3_FPS");
    g_fps_idx = 1; /* 30 (Original), when unset */
    if (fps && fps[0]) {
        if (tp_streq(fps, "adaptive")) {
            g_fps_idx = 0;
        } else if (tp_streq(fps, "uncapped") || tp_streq(fps, "0")) {
            g_fps_idx = FPS_COUNT - 1;
        } else if (fps[0] >= '0' && fps[0] <= '9') {
            int n = (int)tp_atof(fps);
            if (n <= FPS_LOW) g_fps_idx = 1;
            else if (n >= FPS_HIGH) g_fps_idx = FPS_COUNT - 2;
            else g_fps_idx = 1 + (n - FPS_LOW);
        }
    }

    const char* vs = getenv("RSX_VSYNC");
    if (vs && vs[0]) {
        g_vsync_on = tp_streq(vs, "0") ? 0 : 1;
    } else {
        g_vsync_on = 1;
    }

    /* the Resolution as a number, for the labels the amount's size counts on */
    g_res_scale = scale && scale[0] ? tp_atof(scale) : 1.0f;
    if (!(g_res_scale >= 0.1f) || g_res_scale > 8.0f) g_res_scale = 1.0f;

    const char* up = getenv("RSX_UPSCALE");
    g_up_idx = 0;
    if (up && up[0]) {
        const char* want = up;
        if (tp_streq(up, "fsr") || tp_streq(up, "fsr1") || tp_streq(up, "FSR")) want = "fsr";
        else if (tp_streq(up, "fsr3") || tp_streq(up, "fsr2")) want = "fsr3";
        else if (tp_streq(up, "sgsr2") || tp_streq(up, "sgsr"))
            want = tp_bridge_sgsr2_supported() ? "sgsr2" : "fsr";
        const int n = up_count();
        for (int i = 1; i < n; i++) {
            if (tp_streq(UPSCALERS[i].env, want)) {
                g_up_idx = i;
                break;
            }
        }
    }

    {   /* unset, the engine draws at 67% with a temporal upscaler and at the
         * Resolution with FSR 1.0: the nearest is shown */
        const char* q = getenv("RSX_UPSCALE_QUALITY");
        int pct = -1;
        if (q && q[0]) {
            const float f = tp_atof(q);
            if (f >= 0.30f && f <= 1.0f) pct = (int)(f * 100.0f + 0.5f);
        }
        if (pct < 0) pct = tp_streq(UPSCALERS[g_up_idx].env, "fsr") ? 100 : 67;
        if (pct < 30) pct = 30;
        if (pct > 100) pct = 100;
        g_upq_pct = pct;
    }

    {   /* the sharpening after an upscaler: unset, 30% (rsx_draw_engine.c) */
        const char* q = getenv("RSX_UPSCALE_SHARPNESS");
        int pct = 30;
        if (q && q[0]) {
            const float f = tp_atof(q);
            if (f >= 0.0f && f <= 1.0f) pct = (int)(f * 100.0f + 0.5f);
        }
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        g_sharp_pct = pct;
    }

    { const char* d = getenv("RSX_DYNRES");
      g_dynres_on = d && (d[0] == '1' || d[0] == 'o' || d[0] == 'O' || d[0] == 't' || d[0] == 'T' || d[0] == 'y' ||
                          d[0] == 'Y') ? 1 : 0; }

    { const char* h = getenv("RSX_HDR");
      g_hdr_on = (h && h[0] && h[0] != '0') ? 1 : 0; }

    { const char* e = getenv("RSX_HDR_WHITE");
      int w = 200;
      if (e && e[0] >= '0' && e[0] <= '9') {
          w = (int)(tp_atof(e) + 0.5f);
          w = ((w + 25) / 50) * 50;
          if (w < 100) w = 100;
          if (w > 1000) w = 1000;
      }
      g_hdr_white = w; }

    { const char* e = getenv("RSX_HDR_PEAK");
      int p = 1000;
      if (e && e[0] >= '0' && e[0] <= '9') {
          p = (int)(tp_atof(e) + 0.5f);
          p = ((p + 50) / 100) * 100;
          if (p < 400) p = 400;
          if (p > 4000) p = 4000;
      }
      g_hdr_peak = p; }

    { const char* e = getenv("RSX_HDR_CONTRAST");
      int steps = 20;   /* 1.00 */
      if (e && ((e[0] >= '0' && e[0] <= '9') || e[0] == '.')) {
          steps = (int)(tp_atof(e) * 20.0f + 0.5f);
          if (steps < 14) steps = 14;
          if (steps > 30) steps = 30;
      }
      g_hdr_contrast = (float)steps * 0.05f; }

    { const char* e = getenv("RSX_HDR_SATURATION");
      int steps = 20;   /* 1.00 */
      if (e && ((e[0] >= '0' && e[0] <= '9') || e[0] == '.')) {
          steps = (int)(tp_atof(e) * 20.0f + 0.5f);
          if (steps < 14) steps = 14;
          if (steps > 30) steps = 30;
      }
      g_hdr_sat = (float)steps * 0.05f; }

    { const char* e = getenv("RSX_HDR_GAMMA");
      g_hdr_srgb = (e && (tp_streq(e, "srgb") || tp_streq(e, "sRGB") || tp_streq(e, "SRGB"))) ? 1 : 0; }

    { const char* e = getenv("RSX_HDR_HUE");
      g_hdr_hue_idx = 0;
      if (e && ((e[0] >= '0' && e[0] <= '9') || e[0] == '.')) {
          float v = tp_atof(e);
          if (v >= 0.75f) g_hdr_hue_idx = 1;
          else if (v <= 0.25f) g_hdr_hue_idx = 2;
      } }

    { const char* e = getenv("RSX_HDR_HIGHLIGHTS");
      g_hdr_hl_on = (e && e[0] == '0') ? 0 : 1; }
}

/* --- Config defaults & persistence --- */
static void reset_default_config(void)
{
    memset(&g_cfg, 0, sizeof(g_cfg));
    g_cfg.magic = CFG_MAGIC;
    g_cfg.version = CFG_VER;
    g_cfg.global_alpha = 0.85f;
    g_cfg.global_scale = 1.0f;
    g_cfg.touch_cam_sens = 1.0f;
    g_cfg.show_overlay = 1;
    g_cfg.show_rstick = 0;
    g_cfg.touch_camera = 1;

    /* Layout matching Winlator Ludashi screenshot (+30% base button size) */
    ControlItem* c = g_cfg.items;
    c[CTRL_L2] = (ControlItem){ 0.100f, 0.145f, 1.0f, 1, 1, 10, 0, 62.0f * 1.30f, 34.0f * 1.30f };
    c[CTRL_L1] = (ControlItem){ 0.100f, 0.295f, 1.0f, 1, 1, 9, 0x0400, 62.0f * 1.30f, 34.0f * 1.30f };
    c[CTRL_L3] = (ControlItem){ 0.095f, 0.460f, 1.0f, 1, 0, 11, 0x0002, 34.0f * 1.30f, 34.0f * 1.30f };

    c[CTRL_R2] = (ControlItem){ 0.900f, 0.145f, 1.0f, 1, 1, 13, 0, 62.0f * 1.30f, 34.0f * 1.30f };
    c[CTRL_R1] = (ControlItem){ 0.900f, 0.295f, 1.0f, 1, 1, 12, 0x0800, 62.0f * 1.30f, 34.0f * 1.30f };
    c[CTRL_R3] = (ControlItem){ 0.905f, 0.460f, 1.0f, 1, 0, 14, 0x0004, 34.0f * 1.30f, 34.0f * 1.30f };

    c[CTRL_SELECT] = (ControlItem){ 0.455f, 0.915f, 1.0f, 1, 1, 15, 0x0001, 44.0f * 1.30f, 24.0f * 1.30f };
    c[CTRL_START] = (ControlItem){ 0.545f, 0.915f, 1.0f, 1, 1, 16, 0x0008, 44.0f * 1.30f, 24.0f * 1.30f };

    /* D-Pad */
    c[CTRL_DPAD_UP] = (ControlItem){ 0.320f, 0.625f, 1.0f, 1, 1, 5, 0x0010, 32.0f * 1.30f, 32.0f * 1.30f };
    c[CTRL_DPAD_DOWN] = (ControlItem){ 0.320f, 0.855f, 1.0f, 1, 1, 6, 0x0040, 32.0f * 1.30f, 32.0f * 1.30f };
    c[CTRL_DPAD_LEFT] = (ControlItem){ 0.265f, 0.740f, 1.0f, 1, 1, 7, 0x0080, 32.0f * 1.30f, 32.0f * 1.30f };
    c[CTRL_DPAD_RIGHT] = (ControlItem){ 0.375f, 0.740f, 1.0f, 1, 1, 8, 0x0020, 32.0f * 1.30f, 32.0f * 1.30f };

    /* PlayStation Face Buttons (Triangle, Circle, Cross, Square) */
    c[CTRL_TRIANGLE] = (ControlItem){ 0.870f, 0.590f, 1.0f, 1, 0, 1, 0x1000, 48.0f * 1.30f, 48.0f * 1.30f };
    c[CTRL_CIRCLE] = (ControlItem){ 0.938f, 0.720f, 1.0f, 1, 0, 2, 0x2000, 48.0f * 1.30f, 48.0f * 1.30f };
    c[CTRL_CROSS] = (ControlItem){ 0.870f, 0.850f, 1.0f, 1, 0, 3, 0x4000, 48.0f * 1.30f, 48.0f * 1.30f };
    c[CTRL_SQUARE] = (ControlItem){ 0.802f, 0.720f, 1.0f, 1, 0, 4, 0x8000, 48.0f * 1.30f, 48.0f * 1.30f };

    /* Left & Right Sticks */
    c[CTRL_LSTICK] = (ControlItem){ 0.135f, 0.740f, 1.0f, 1, 0, 0, 0, 108.0f * 1.30f, 108.0f * 1.30f };
    c[CTRL_RSTICK] = (ControlItem){ 0.690f, 0.740f, 1.0f, 0, 0, 0, 0, 96.0f * 1.30f, 96.0f * 1.30f };
}

static void save_config(void);

static void load_config(void)
{
    reset_default_config();
    int migrated = 0;
    FILE* f = fopen(tp_bridge_cfg_path(), "rb");
    if (f) {
        union {
            TouchpadConfig v4;
            TouchpadConfigV3 v3;
            uint8_t raw[sizeof(TouchpadConfig) + 1];
        } buf;
        size_t n = fread(buf.raw, 1, sizeof(buf.raw), f);
        if (n == sizeof(TouchpadConfigV3) && buf.v3.magic == CFG_MAGIC) {
            if (buf.v3.version == 1 || buf.v3.version == 2) {
                /* Migrate v1/v2 cleanly: keep user toggles & opacity, use new
                 * +30% base geometry and adjusted positions with global_scale 1.0f. */
                g_cfg.show_overlay = buf.v3.show_overlay ? 1 : 0;
                g_cfg.touch_camera = buf.v3.touch_camera ? 1 : 0;
                g_cfg.show_rstick = buf.v3.show_rstick ? 1 : 0;
                g_cfg.global_alpha = buf.v3.global_alpha;
                g_cfg.global_scale = 1.0f;
                g_cfg.touch_cam_sens = 1.0f;
                g_cfg.version = CFG_VER;
                migrated = 1;
            } else if (buf.v3.version == 3) {
                /* Migrate v3 -> v4: preserve all v3 fields and initialize touch_cam_sens. */
                g_cfg.global_alpha = buf.v3.global_alpha;
                g_cfg.global_scale = buf.v3.global_scale;
                g_cfg.touch_cam_sens = 1.0f;
                g_cfg.show_overlay = buf.v3.show_overlay ? 1 : 0;
                g_cfg.show_rstick = buf.v3.show_rstick ? 1 : 0;
                g_cfg.touch_camera = buf.v3.touch_camera ? 1 : 0;
                memcpy(g_cfg.items, buf.v3.items, sizeof(g_cfg.items));
                g_cfg.version = CFG_VER;
                migrated = 1;
            }
        } else if (n == sizeof(TouchpadConfig) && buf.v4.magic == CFG_MAGIC && buf.v4.version == CFG_VER) {
            g_cfg = buf.v4;
        }
        fclose(f);
    }
    if (!(g_cfg.global_scale >= 0.60f)) g_cfg.global_scale = 0.60f;
    if (g_cfg.global_scale > 1.60f) g_cfg.global_scale = 1.60f;
    if (!(g_cfg.global_alpha >= 0.25f)) g_cfg.global_alpha = 0.25f;
    if (g_cfg.global_alpha > 1.00f) g_cfg.global_alpha = 1.00f;
    if (g_cfg.touch_cam_sens != g_cfg.touch_cam_sens) g_cfg.touch_cam_sens = 1.0f;
    if (g_cfg.touch_cam_sens < 0.30f) g_cfg.touch_cam_sens = 0.30f;
    if (g_cfg.touch_cam_sens > 2.50f) g_cfg.touch_cam_sens = 2.50f;
    g_cfg_loaded = 1;
    if (migrated) save_config();
}

static void save_config(void)
{
    FILE* f = fopen(tp_bridge_cfg_path(), "wb");
    if (f) {
        fwrite(&g_cfg, 1, sizeof(g_cfg), f);
        fclose(f);
    }
}

/* --- Pause control --- */
static void clear_game_touches_locked(void)
{
    for (int i = 0; i < MAX_FINGERS; i++) {
        if (g_fingers[i].active && g_fingers[i].target_ctrl != -2) {
            g_fingers[i].active = 0;
            g_fingers[i].slider_row = -1;
        }
    }
    g_lx = g_ly = g_rx = g_ry = 0.0f;
    g_latched_buttons = 0;
    g_latched_l2 = 0;
    g_latched_r2 = 0;
}

static void clear_drawer_sliders_locked(void)
{
    for (int i = 0; i < MAX_FINGERS; i++) { g_fingers[i].slider_row = -1; }
}

static void clear_game_touches(void)
{
    tp_lock(&g_touch_lock);
    clear_game_touches_locked();
    tp_unlock(&g_touch_lock);
}

static void enter_pause(void)
{
    if (__atomic_load_n(&g_is_paused, __ATOMIC_RELAXED)) return;
    __atomic_store_n(&g_is_paused, 1, __ATOMIC_RELEASE);
    clear_game_touches();
    tp_bridge_set_paused(1);
}

static void exit_pause(void)
{
    if (!__atomic_load_n(&g_is_paused, __ATOMIC_RELAXED)) return;
    __atomic_store_n(&g_is_paused, 0, __ATOMIC_RELEASE);
    clear_game_touches();
    tp_bridge_set_paused(0);
}

static void process_pending_actions(void)
{
    uint32_t acts = __atomic_exchange_n(&g_pending_actions, 0, __ATOMIC_ACQ_REL);
    /* The pause follows the state, the drawer or Edit Layout up, every frame
     * (ACT_ENTER_PAUSE / ACT_EXIT_PAUSE only say there is work): taken from
     * the edges, a close and an open between two frames left the drawer up
     * over a running game. */
    tp_lock(&g_touch_lock);
    const int want_pause = g_drawer_open || g_edit_mode;
    tp_unlock(&g_touch_lock);
    if (!acts && want_pause == __atomic_load_n(&g_is_paused, __ATOMIC_ACQUIRE)) return;

    tp_lock(&g_act_lock);
    /* the settings' values as the drawer opens -- not over a Res, FPS or
     * V-Sync tap in the same frame, which they would undo */
    if ((acts & ACT_SYNC_ENV) && !(acts & ACT_APPLY_ALL_ENV)) {
        sync_env_settings();
    }
    if (want_pause) enter_pause();
    else exit_pause();
    if (acts & ACT_APPLY_RES) {
        int ri = __atomic_load_n(&g_res_idx, __ATOMIC_RELAXED) % RES_COUNT;
        if (ri < 0) ri += RES_COUNT;
        tp_bridge_apply_res(RES_ENV[ri]);
    }
    if (acts & ACT_APPLY_FPS) {
        int fi = __atomic_load_n(&g_fps_idx, __ATOMIC_RELAXED);
        if (fi < 0) fi = 0;
        if (fi >= FPS_COUNT) fi = FPS_COUNT - 1;
        tp_bridge_apply_fps(FPS_ENV[fi]);
    }
    if (acts & ACT_APPLY_VSYNC) {
        int vs = __atomic_load_n(&g_vsync_on, __ATOMIC_RELAXED);
        tp_bridge_apply_vsync(vs ? "1" : "0");
    }
    if (acts & ACT_APPLY_UPSCALE) {
        int ui = __atomic_load_n(&g_up_idx, __ATOMIC_RELAXED);
        const int n = up_count();
        if (ui < 0 || ui >= n) ui = 0;
        tp_bridge_apply_upscale(UPSCALERS[ui].env);
    }
    if (acts & ACT_APPLY_UPQ) {
        char frac[8];
        fmt_frac(frac, __atomic_load_n(&g_upq_pct, __ATOMIC_RELAXED));
        tp_bridge_apply_upq(frac);
    }
    if (acts & ACT_APPLY_DYNRES) {
        tp_bridge_apply_dynres(__atomic_load_n(&g_dynres_on, __ATOMIC_RELAXED));
    }
    if (acts & ACT_APPLY_SHARP) {
        char frac[8];
        fmt_frac(frac, __atomic_load_n(&g_sharp_pct, __ATOMIC_RELAXED));
        tp_bridge_apply_sharpness(frac);
    }
    if (acts & ACT_APPLY_HDR) {
        tp_bridge_apply_hdr(__atomic_load_n(&g_hdr_on, __ATOMIC_RELAXED));
    }
    if (acts & ACT_APPLY_HDR_WHITE) {
        char buf[16];
        tp_put_uint(buf, 0, (unsigned)__atomic_load_n(&g_hdr_white, __ATOMIC_RELAXED));
        tp_bridge_apply_hdr_white(buf);
    }
    if (acts & ACT_APPLY_HDR_PEAK) {
        char buf[16];
        tp_put_uint(buf, 0, (unsigned)__atomic_load_n(&g_hdr_peak, __ATOMIC_RELAXED));
        tp_bridge_apply_hdr_peak(buf);
    }
    if (acts & ACT_APPLY_HDR_CONTRAST) {
        char buf[8];
        float v = g_hdr_contrast;
        int centi = (int)(v * 100.0f + 0.5f);
        fmt_float_0_xx(buf, v);
        tp_bridge_apply_hdr_contrast(centi == 100 ? NULL : buf);
    }
    if (acts & ACT_APPLY_HDR_SAT) {
        char buf[8];
        float v = g_hdr_sat;
        int centi = (int)(v * 100.0f + 0.5f);
        fmt_float_0_xx(buf, v);
        tp_bridge_apply_hdr_saturation(centi == 100 ? NULL : buf);
    }
    if (acts & ACT_APPLY_HDR_GAMMA) {
        tp_bridge_apply_hdr_gamma(__atomic_load_n(&g_hdr_srgb, __ATOMIC_RELAXED) ? "srgb" : NULL);
    }
    if (acts & ACT_APPLY_HDR_HUE) {
        int hi = __atomic_load_n(&g_hdr_hue_idx, __ATOMIC_RELAXED);
        if (hi < 0 || hi > 2) hi = 0;
        tp_bridge_apply_hdr_hue(HDR_HUE_ENV[hi]);
    }
    if (acts & ACT_APPLY_HDR_HL) {
        tp_bridge_apply_hdr_highlights(__atomic_load_n(&g_hdr_hl_on, __ATOMIC_RELAXED));
    }
    if (acts & ACT_QUIT_MENU) tp_bridge_quit_to_menu();
    if (acts & ACT_SAVE_CFG) {
        TouchpadConfig cfg_copy;
        tp_lock(&g_touch_lock);
        cfg_copy = g_cfg;
        tp_unlock(&g_touch_lock);
        FILE* f = fopen(tp_bridge_cfg_path(), "wb");
        if (f) {
            fwrite(&cfg_copy, 1, sizeof(cfg_copy), f);
            fclose(f);
        }
    }
    tp_unlock(&g_act_lock);
}

/* --- Vulkan proc resolution & overlay pipeline creation --- */
static int ensure_vk_procs(const rsx_overlay_frame* frame)
{
    VkDevice dev = (VkDevice)frame->device;
    VkInstance inst = (VkInstance)frame->instance;
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)frame->get_instance_proc_addr;
    if (!dev || !inst || !gipa) return 0;
    if (g_vk_procs_ok && g_vk_dev == dev) return 1;

    PFN_vkGetDeviceProcAddr gd = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    g_vk_dev = dev;
    /* a new device: the old one's objects went with it */
    g_pipeline = VK_NULL_HANDLE;
    g_pipe_layout = VK_NULL_HANDLE;
    g_pipe_format = 0;
    memset(g_pipes_kept, 0, sizeof g_pipes_kept);
    g_pipe_failed_fmt = 0;

#define LOAD_VK(fn) (gd ? gd(dev, fn) : gipa(inst, fn))
    p_CreateShaderModule = (PFN_vkCreateShaderModule)LOAD_VK("vkCreateShaderModule");
    p_DestroyShaderModule = (PFN_vkDestroyShaderModule)LOAD_VK("vkDestroyShaderModule");
    p_CreatePipelineLayout = (PFN_vkCreatePipelineLayout)LOAD_VK("vkCreatePipelineLayout");
    p_DestroyPipelineLayout = (PFN_vkDestroyPipelineLayout)LOAD_VK("vkDestroyPipelineLayout");
    p_CreateGraphicsPipelines = (PFN_vkCreateGraphicsPipelines)LOAD_VK("vkCreateGraphicsPipelines");
    p_DestroyPipeline = (PFN_vkDestroyPipeline)LOAD_VK("vkDestroyPipeline");
    p_DeviceWaitIdle = (PFN_vkDeviceWaitIdle)LOAD_VK("vkDeviceWaitIdle");
    p_CmdBeginRendering = (PFN_vkCmdBeginRendering)LOAD_VK("vkCmdBeginRendering");
    if (!p_CmdBeginRendering) p_CmdBeginRendering = (PFN_vkCmdBeginRendering)LOAD_VK("vkCmdBeginRenderingKHR");
    p_CmdEndRendering = (PFN_vkCmdEndRendering)LOAD_VK("vkCmdEndRendering");
    if (!p_CmdEndRendering) p_CmdEndRendering = (PFN_vkCmdEndRendering)LOAD_VK("vkCmdEndRenderingKHR");
    p_CmdBindPipeline = (PFN_vkCmdBindPipeline)LOAD_VK("vkCmdBindPipeline");
    p_CmdSetViewport = (PFN_vkCmdSetViewport)LOAD_VK("vkCmdSetViewport");
    p_CmdSetScissor = (PFN_vkCmdSetScissor)LOAD_VK("vkCmdSetScissor");
    p_CmdPushConstants = (PFN_vkCmdPushConstants)LOAD_VK("vkCmdPushConstants");
    p_CmdDraw = (PFN_vkCmdDraw)LOAD_VK("vkCmdDraw");
#undef LOAD_VK

    g_vk_procs_ok = (p_CreateShaderModule && p_DestroyShaderModule && p_CreatePipelineLayout &&
                     p_CreateGraphicsPipelines && p_DestroyPipeline && p_CmdBeginRendering && p_CmdEndRendering &&
                     p_CmdBindPipeline && p_CmdSetViewport && p_CmdSetScissor && p_CmdPushConstants && p_CmdDraw)
                        ? 1
                        : 0;
    return g_vk_procs_ok;
}

static void ensure_overlay_pipeline(uint32_t fmt)
{
    if (g_pipeline && g_pipe_format == fmt) return;
    if (!g_vk_dev || !p_CreateGraphicsPipelines || !p_CreatePipelineLayout || !p_CreateShaderModule) return;

    if (g_pipeline) {   /* another format's: kept (see g_pipes_kept) */
        int k = 0;
        while (k < TP_PIPES_KEPT && g_pipes_kept[k].pipe && g_pipes_kept[k].fmt != g_pipe_format) k++;
        if (k >= TP_PIPES_KEPT) {   /* more formats than kept: the oldest goes (a frame in flight may use it) */
            if (p_DeviceWaitIdle) p_DeviceWaitIdle(g_vk_dev);
            if (p_DestroyPipeline && g_pipes_kept[0].pipe) p_DestroyPipeline(g_vk_dev, g_pipes_kept[0].pipe, NULL);
            k = 0;
        }
        g_pipes_kept[k].fmt = g_pipe_format;
        g_pipes_kept[k].pipe = g_pipeline;
        g_pipeline = VK_NULL_HANDLE;
        g_pipe_format = 0;
    }
    for (int k = 0; k < TP_PIPES_KEPT; k++)
        if (g_pipes_kept[k].pipe && g_pipes_kept[k].fmt == fmt) {
            g_pipeline = g_pipes_kept[k].pipe;
            g_pipe_format = fmt;
            g_pipes_kept[k].pipe = VK_NULL_HANDLE;
            return;
        }
    if (fmt == g_pipe_failed_fmt) return;
    if (!g_pipe_layout) {
        VkPushConstantRange pcr = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PushConst) };
        VkPipelineLayoutCreateInfo plci;
        memset(&plci, 0, sizeof(plci));
        plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (p_CreatePipelineLayout(g_vk_dev, &plci, NULL, &g_pipe_layout) != VK_SUCCESS) return;
    }

    VkShaderModule vert_mod = VK_NULL_HANDLE, frag_mod = VK_NULL_HANDLE;
    VkShaderModuleCreateInfo smci;
    memset(&smci, 0, sizeof(smci));
    smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    smci.codeSize = sizeof(vert_spv);
    smci.pCode = vert_spv;
    if (p_CreateShaderModule(g_vk_dev, &smci, NULL, &vert_mod) != VK_SUCCESS) return;
    smci.codeSize = sizeof(frag_spv);
    smci.pCode = frag_spv;
    if (p_CreateShaderModule(g_vk_dev, &smci, NULL, &frag_mod) != VK_SUCCESS) {
        p_DestroyShaderModule(g_vk_dev, vert_mod, NULL);
        return;
    }

    VkPipelineShaderStageCreateInfo stages[2];
    memset(stages, 0, sizeof(stages));
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vert_mod;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = frag_mod;
    stages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo vi;
    memset(&vi, 0, sizeof(vi));
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

    VkPipelineInputAssemblyStateCreateInfo ia;
    memset(&ia, 0, sizeof(ia));
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo vp;
    memset(&vp, 0, sizeof(vp));
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1;
    vp.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rs;
    memset(&rs, 0, sizeof(rs));
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms;
    memset(&ms, 0, sizeof(ms));
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo ds;
    memset(&ds, 0, sizeof(ds));
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;

    VkPipelineColorBlendAttachmentState cba;
    memset(&cba, 0, sizeof(cba));
    cba.blendEnable = VK_TRUE;
    cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cba.colorBlendOp = VK_BLEND_OP_ADD;
    cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cba.alphaBlendOp = VK_BLEND_OP_ADD;
    cba.colorWriteMask = 0xF;

    VkPipelineColorBlendStateCreateInfo cb;
    memset(&cb, 0, sizeof(cb));
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &cba;

    VkDynamicState dyn_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dyn;
    memset(&dyn, 0, sizeof(dyn));
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dyn_states;

    VkFormat color_fmt = (VkFormat)fmt;
    VkPipelineRenderingCreateInfo rend;
    memset(&rend, 0, sizeof(rend));
    rend.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rend.colorAttachmentCount = 1;
    rend.pColorAttachmentFormats = &color_fmt;

    VkGraphicsPipelineCreateInfo gp;
    memset(&gp, 0, sizeof(gp));
    gp.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gp.pNext = &rend;
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pDepthStencilState = &ds;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dyn;
    gp.layout = g_pipe_layout;

    if (p_CreateGraphicsPipelines(g_vk_dev, VK_NULL_HANDLE, 1, &gp, NULL, &g_pipeline) == VK_SUCCESS) {
        g_pipe_format = fmt;
    } else {
        g_pipeline = VK_NULL_HANDLE;
        g_pipe_failed_fmt = fmt;
        fprintf(stderr, "[touchpad] its pipeline for format %u could not be made: the on-screen pad is not drawn\n",
                fmt);
    }

    p_DestroyShaderModule(g_vk_dev, vert_mod, NULL);
    p_DestroyShaderModule(g_vk_dev, frag_mod, NULL);
}

/* The pad's Vulkan objects, down before the game's device goes (main.cpp's
 * exit): the pipeline in use, the ones kept for other formats, the layout.
 * The GPU is waited for first, as frames in flight may use them. */
void tp_overlay_vk_release(void)
{
    if (!g_vk_dev || !p_DestroyPipeline) return;
    if (p_DeviceWaitIdle) p_DeviceWaitIdle(g_vk_dev);
    if (g_pipeline) { p_DestroyPipeline(g_vk_dev, g_pipeline, NULL); g_pipeline = VK_NULL_HANDLE; }
    for (int k = 0; k < TP_PIPES_KEPT; k++) {
        if (g_pipes_kept[k].pipe) {
            p_DestroyPipeline(g_vk_dev, g_pipes_kept[k].pipe, NULL);
            g_pipes_kept[k].pipe = VK_NULL_HANDLE;
        }
        g_pipes_kept[k].fmt = 0;
    }
    if (g_pipe_layout && p_DestroyPipelineLayout) {
        p_DestroyPipelineLayout(g_vk_dev, g_pipe_layout, NULL);
        g_pipe_layout = VK_NULL_HANDLE;
    }
    g_pipe_format = 0;
    g_pipe_failed_fmt = 0;
}

/* --- Geometry helpers --- */
static void get_screen_size(float* sw_out, float* sh_out)
{
    uint32_t w = __atomic_load_n(&g_last_sw, __ATOMIC_RELAXED);
    uint32_t h = __atomic_load_n(&g_last_sh, __ATOMIC_RELAXED);
    *sw_out = (float)w;
    *sh_out = (float)h;
}

static void get_ctrl_rect(int idx, float sw, float sh, float* cx, float* cy, float* hw, float* hh)
{
    float unit = sh / 1200.0f;
    ControlItem* it = &g_cfg.items[idx];
    *cx = it->nx * sw;
    *cy = it->ny * sh;
    float sc = it->size * g_cfg.global_scale * unit;
    *hw = it->base_hw * sc;
    *hh = it->base_hh * sc;
}

static int hit_test_rect(float px, float py, float cx, float cy, float hw, float hh, int shape)
{
    float dx = px - cx;
    float dy = py - cy;
    if (shape == 0) {
        float r = hw * 1.12f;
        return (dx * dx + dy * dy) <= (r * r);
    }
    return (dx >= -hw * 1.05f && dx <= hw * 1.05f && dy >= -hh * 1.05f && dy <= hh * 1.05f);
}

static int hit_test_ctrl_gameplay(float px, float py, float cx, float cy, float hw, float hh, int shape, float sh)
{
    float dx = px - cx;
    float dy = py - cy;
    float u = sh / 1200.0f;
    if (shape == 0) {
        float r = hw * 1.38f + 16.0f * u;
        return (dx * dx + dy * dy) <= (r * r);
    }
    float ehw = hw * 1.35f + 18.0f * u;
    float ehh = hh * 1.35f + 18.0f * u;
    return (dx >= -ehw && dx <= ehw && dy >= -ehh && dy <= ehh);
}

static void update_stick_from_touch(int ctrl, float px, float py, float sw, float sh)
{
    float cx, cy, hw, hh;
    get_ctrl_rect(ctrl, sw, sh, &cx, &cy, &hw, &hh);
    float dx = (px - cx) / hw;
    float dy = (py - cy) / hh;
    float len = sqrtf(dx * dx + dy * dy);
    if (len > 1.0f) {
        dx /= len;
        dy /= len;
    }
    if (len < 0.08f) {
        dx = 0.0f;
        dy = 0.0f;
    }
    if (ctrl == CTRL_LSTICK) {
        g_lx = dx;
        g_ly = dy;
    } else if (ctrl == CTRL_RSTICK) {
        g_rx = dx;
        g_ry = dy;
    }
}

/* Top-center menu toggle button */
static void get_menu_btn(float sw, float sh, float* cx, float* cy, float* hw, float* hh)
{
    float u = sh / 1200.0f;
    *cx = sw * 0.50f;
    *cy = 34.0f * u;
    *hw = 32.0f * u;
    *hh = 22.0f * u;
}

/* Left-side Drawer geometry (width = 0.28 * sw, full height) */
enum {
    ROW_RESUME = 0,
    ROW_CONTROLS,
    ROW_EDIT,
    ROW_SCALE,
    ROW_OPACITY,
    ROW_TOUCH_CAM,
    ROW_CAM_SENS,
    ROW_RSTICK,
    ROW_RES,
    ROW_FPS,
    ROW_VSYNC,
    ROW_HDR_MENU,
    ROW_UPSCALE,
    ROW_UPQ,
    ROW_SHARP,
    ROW_DYNRES,
    ROW_EXIT_MENU,
    DRAWER_ROW_COUNT
};

/* HDR subpage rows (page 1). Slider helpers map HDR sliders using HROW_ID_BASE + HROW_*. */
enum {
    HROW_BACK = 0,
    HROW_HDR,
    HROW_WHITE,
    HROW_PEAK,
    HROW_CONTRAST,
    HROW_SATURATION,
    HROW_GAMMA,
    HROW_HUE,
    HROW_HIGHLIGHTS,
    HROW_COUNT
};
#define HROW_ID_BASE 100

/* The rows with a slider: its ends, in the units the row's value is in */
static void slider_range(int row, float* lo, float* hi)
{
    if (row == ROW_SCALE) { *lo = 0.60f; *hi = 1.60f; }
    else if (row == ROW_OPACITY) { *lo = 0.25f; *hi = 1.00f; }
    else if (row == ROW_CAM_SENS) { *lo = 0.30f; *hi = 2.50f; }
    else if (row == ROW_RES) { *lo = 0.0f; *hi = (float)(RES_COUNT - 1); }
    else if (row == ROW_FPS) { *lo = 0.0f; *hi = (float)(FPS_COUNT - 1); }
    else if (row == ROW_UPQ) { *lo = 30.0f; *hi = 100.0f; }
    else if (row == HROW_ID_BASE + HROW_WHITE) { *lo = 100.0f; *hi = 1000.0f; }
    else if (row == HROW_ID_BASE + HROW_PEAK) { *lo = 400.0f; *hi = 4000.0f; }
    else if (row == HROW_ID_BASE + HROW_CONTRAST) { *lo = 0.70f; *hi = 1.50f; }
    else if (row == HROW_ID_BASE + HROW_SATURATION) { *lo = 0.70f; *hi = 1.50f; }
    else { *lo = 0.0f; *hi = 100.0f; }    /* ROW_SHARP */
}

static float slider_get(int row)
{
    if (row == ROW_SCALE) return g_cfg.global_scale;
    if (row == ROW_OPACITY) return g_cfg.global_alpha;
    if (row == ROW_CAM_SENS) return g_cfg.touch_cam_sens;
    if (row == ROW_RES) return (float)g_res_idx;
    if (row == ROW_FPS) return (float)g_fps_idx;
    if (row == ROW_UPQ) return (float)g_upq_pct;
    if (row == HROW_ID_BASE + HROW_WHITE) return (float)g_hdr_white;
    if (row == HROW_ID_BASE + HROW_PEAK) return (float)g_hdr_peak;
    if (row == HROW_ID_BASE + HROW_CONTRAST) return g_hdr_contrast;
    if (row == HROW_ID_BASE + HROW_SATURATION) return g_hdr_sat;
    return (float)g_sharp_pct;
}

/* The amount stops on steps of five: the engine takes any fraction, but a
 * slider (and a label) of every percent is no use. */
static void slider_set(int row, float v)
{
    float lo, hi;
    slider_range(row, &lo, &hi);
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    if (row == ROW_SCALE) g_cfg.global_scale = v;
    else if (row == ROW_OPACITY) g_cfg.global_alpha = v;
    else if (row == ROW_CAM_SENS) g_cfg.touch_cam_sens = v;
    else if (row == ROW_RES) {
        int idx = (int)(v + 0.5f);
        if (idx < 0) idx = 0;
        if (idx >= RES_COUNT) idx = RES_COUNT - 1;
        g_res_idx = idx;
        g_res_scale = tp_atof(RES_ENV[idx]);
    } else if (row == ROW_FPS) {
        int idx = (int)(v + 0.5f);
        if (idx < 0) idx = 0;
        if (idx >= FPS_COUNT) idx = FPS_COUNT - 1;
        g_fps_idx = idx;
    } else if (row == ROW_SHARP) {
        int p = (int)(v + 0.5f);
        p = ((p + 2) / 5) * 5;
        if (p < 0) p = 0;
        if (p > 100) p = 100;
        g_sharp_pct = p;
    } else if (row == HROW_ID_BASE + HROW_WHITE) {
        int w = (int)(v + 0.5f);
        w = ((w + 25) / 50) * 50;
        if (w < 100) w = 100;
        if (w > 1000) w = 1000;
        g_hdr_white = w;
    } else if (row == HROW_ID_BASE + HROW_PEAK) {
        int p = (int)(v + 0.5f);
        p = ((p + 50) / 100) * 100;
        if (p < 400) p = 400;
        if (p > 4000) p = 4000;
        g_hdr_peak = p;
    } else if (row == HROW_ID_BASE + HROW_CONTRAST) {
        int steps = (int)(v * 20.0f + 0.5f);
        if (steps < 14) steps = 14;
        if (steps > 30) steps = 30;
        g_hdr_contrast = (float)steps * 0.05f;
    } else if (row == HROW_ID_BASE + HROW_SATURATION) {
        int steps = (int)(v * 20.0f + 0.5f);
        if (steps < 14) steps = 14;
        if (steps > 30) steps = 30;
        g_hdr_sat = (float)steps * 0.05f;
    } else {
        int p = (int)(v + 0.5f);
        p = ((p + 2) / 5) * 5;
        if (p < 30) p = 30;
        if (p > 100) p = 100;
        g_upq_pct = p;
    }
}

static float slider_step(int row)
{
    if (row == ROW_RES || row == ROW_FPS) return 1.0f;
    if (row == ROW_UPQ || row == ROW_SHARP) return 5.0f;
    if (row == ROW_CAM_SENS) return 0.15f;
    if (row == HROW_ID_BASE + HROW_WHITE) return 50.0f;
    if (row == HROW_ID_BASE + HROW_PEAK) return 100.0f;
    if (row == HROW_ID_BASE + HROW_CONTRAST || row == HROW_ID_BASE + HROW_SATURATION) return 0.05f;
    return 0.08f;
}

static int row_is_slider(int row)
{
    return row == ROW_SCALE || row == ROW_OPACITY || row == ROW_CAM_SENS || row == ROW_RES || row == ROW_FPS ||
           row == ROW_UPQ || row == ROW_SHARP || row == HROW_ID_BASE + HROW_WHITE ||
           row == HROW_ID_BASE + HROW_PEAK || row == HROW_ID_BASE + HROW_CONTRAST ||
           row == HROW_ID_BASE + HROW_SATURATION;
}

static int drawer_row_disabled(int row)
{
    if (row == ROW_CAM_SENS) return !g_cfg.touch_camera;
    if (row >= HROW_ID_BASE + HROW_WHITE && row <= HROW_ID_BASE + HROW_HIGHLIGHTS) return !g_hdr_on;
    return 0;
}

static void get_drawer_row_rect(int row, float sw, float sh, float* cx, float* cy, float* hw, float* hh)
{
    float dw = sw * 0.28f;
    float pad_x = dw * 0.06f;
    float top = sh * 0.090f;
    float bot = sh * 0.980f;
    int idx = row;
    float denom = (float)DRAWER_ROW_COUNT;
    if (row >= HROW_ID_BASE) {
        idx = row - HROW_ID_BASE;
        denom = 11.0f;
    }
    float step = (bot - top) / denom;
    *cx = dw * 0.50f;
    *cy = top + ((float)idx + 0.50f) * step;
    *hw = (dw - 2.0f * pad_x) * 0.50f;
    *hh = step * 0.43f;
}

static void get_drawer_step_btns(int row, float sw, float sh, float* mcx, float* mcy, float* pcx, float* pcy,
                                 float* bhw, float* bhh)
{
    float cx, cy, hw, hh;
    get_drawer_row_rect(row, sw, sh, &cx, &cy, &hw, &hh);
    float right = cx + hw;
    float bw = hh * 0.72f;
    float gap = bw * 0.35f;
    *bhh = hh * 0.72f;
    *bhw = bw;
    *pcx = right - bw - gap * 0.6f;
    *pcy = cy;
    *mcx = *pcx - 2.0f * bw - gap;
    *mcy = cy;
}

static void get_drawer_slider_rect(int row, float sw, float sh, float* x0, float* x1, float* y0, float* y1)
{
    float u = sh / 1200.0f;
    float rcx, rcy, rhw, rhh;
    get_drawer_row_rect(row, sw, sh, &rcx, &rcy, &rhw, &rhh);
    float bmcx, bmcy, bpcx, bpcy, bhw, bhh;
    get_drawer_step_btns(row, sw, sh, &bmcx, &bmcy, &bpcx, &bpcy, &bhw, &bhh);
    (void)bmcy;
    (void)bpcx;
    (void)bpcy;
    (void)bhh;
    *x0 = rcx - rhw + 14.0f * u;
    *x1 = bmcx - bhw - 12.0f * u;
    *y0 = rcy - rhh;
    *y1 = rcy + rhh;
}

static void update_drawer_slider_from_touch(int row, float px, float sw, float sh)
{
    float x0, x1, y0, y1;
    get_drawer_slider_rect(row, sw, sh, &x0, &x1, &y0, &y1);
    (void)y0;
    (void)y1;
    float bar_w = x1 - x0;
    if (bar_w <= 16.0f) return;
    float t = (px - x0) / bar_w;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    { float lo, hi;
      slider_range(row, &lo, &hi);
      slider_set(row, lo + t * (hi - lo)); }
}

/* Edit Mode compact top-center bar (5 buttons) */
enum {
    EDIT_BTN_SIZE_MINUS = 0,
    EDIT_BTN_SIZE_PLUS,
    EDIT_BTN_TOGGLE_VIS,
    EDIT_BTN_RESET,
    EDIT_BTN_DONE,
    EDIT_BTN_COUNT
};

static void get_edit_bar_rect(float sw, float sh, float* x0, float* y0, float* x1, float* y1)
{
    float bw = sw * 0.50f;
    if (bw > sw - 40.0f) bw = sw - 40.0f;
    *x0 = (sw - bw) * 0.50f;
    *x1 = *x0 + bw;
    *y0 = sh * 0.088f;
    *y1 = sh * 0.165f;
}

static void get_edit_bar_btn(int idx, float sw, float sh, float* cx, float* cy, float* hw, float* hh)
{
    float x0, y0, x1, y1;
    get_edit_bar_rect(sw, sh, &x0, &y0, &x1, &y1);
    float pad = 12.0f * (sh / 1200.0f);
    float inner_w = (x1 - x0) - 2.0f * pad;
    float step = inner_w / (float)EDIT_BTN_COUNT;
    *cx = x0 + pad + ((float)idx + 0.50f) * step;
    *cy = (y0 + y1) * 0.50f;
    *hw = step * 0.45f;
    *hh = (y1 - y0) * 0.39f;
}

/* A finger lifted (or lost): its slot freed, and a stick it held centred
 * unless another finger holds it. Under g_touch_lock. */
static void finger_release_locked(FingerState* fs, uint32_t* pending)
{
    int tc = fs->target_ctrl;
    if (g_edit_mode && tc >= 0) { *pending |= ACT_SAVE_CFG; }
    if (fs->slider_row >= 0) {   /* a drawer slider let go: its value saved */
        *pending |= ACT_SAVE_CFG;
        /* the resolution and upscale amounts are applied now, not as the finger
         * moved: each change of them remakes the frame's targets */
        if (fs->slider_row == ROW_RES) {
            if (g_res_idx != fs->slider_orig_res) *pending |= ACT_APPLY_RES;
        } else if (fs->slider_row == ROW_FPS) {
            if (g_fps_idx != fs->slider_orig_fps) *pending |= ACT_APPLY_FPS;
        } else if (fs->slider_row == ROW_UPQ) {
            *pending |= ACT_APPLY_UPQ;
        } else if (fs->slider_row == ROW_SHARP) {
            *pending |= ACT_APPLY_SHARP;
        } else if (fs->slider_row == HROW_ID_BASE + HROW_WHITE) {
            if (g_hdr_white != fs->slider_orig_hdr_white) *pending |= ACT_APPLY_HDR_WHITE;
        } else if (fs->slider_row == HROW_ID_BASE + HROW_PEAK) {
            if (g_hdr_peak != fs->slider_orig_hdr_peak) *pending |= ACT_APPLY_HDR_PEAK;
        } else if (fs->slider_row == HROW_ID_BASE + HROW_CONTRAST) {
            if (tp_fabsf(g_hdr_contrast - fs->slider_orig_hdr_contrast) > 0.001f) *pending |= ACT_APPLY_HDR_CONTRAST;
        } else if (fs->slider_row == HROW_ID_BASE + HROW_SATURATION) {
            if (tp_fabsf(g_hdr_sat - fs->slider_orig_hdr_sat) > 0.001f) *pending |= ACT_APPLY_HDR_SAT;
        }
        fs->slider_row = -1;
    }
    fs->active = 0;
    if (tc == -3 || tc == CTRL_RSTICK) {
        int still_held = 0;
        for (int j = 0; j < MAX_FINGERS; j++) {
            if (g_fingers[j].active && g_fingers[j].target_ctrl == CTRL_RSTICK) {
                still_held = 1;
                break;
            }
        }
        if (!still_held) {
            g_rx = 0.0f;
            g_ry = 0.0f;
        }
    } else if (tc == CTRL_LSTICK) {
        int still_held = 0;
        for (int j = 0; j < MAX_FINGERS; j++) {
            if (g_fingers[j].active && g_fingers[j].target_ctrl == CTRL_LSTICK) {
                still_held = 1;
                break;
            }
        }
        if (!still_held) {
            g_lx = 0.0f;
            g_ly = 0.0f;
        }
    }
}

/* Every finger let go: the app going to the background or the window losing
 * the focus, after which a finger's UP may never come. */
static void drop_all_fingers(void)
{
    tp_lock(&g_touch_lock);
    for (int i = 0; i < MAX_FINGERS; i++) g_fingers[i].active = 0;
    g_lx = g_ly = g_rx = g_ry = 0.0f;
    g_latched_buttons = 0;
    g_latched_l2 = 0;
    g_latched_r2 = 0;
    tp_unlock(&g_touch_lock);
}

/* --- SDL Touch Event Handler (called on 120Hz SDL_AddEventWatch thread) --- */
static void handle_touch_event(const SDL_Event* ev)
{
    if (!__atomic_load_n(&g_initialized, __ATOMIC_ACQUIRE) || !ev) return;
    uint32_t type = ev->type;
    if (type != SDL_EVENT_FINGER_DOWN && type != SDL_EVENT_FINGER_UP && type != SDL_EVENT_FINGER_MOTION &&
        type != SDL_EVENT_FINGER_CANCELED) {
        return;
    }

    uint64_t finger_id = (uint64_t)ev->tfinger.fingerID;
    float nx = ev->tfinger.x;
    float ny = ev->tfinger.y;
    float sw = 0.0f, sh = 0.0f;
    get_screen_size(&sw, &sh);
    if (sw < 100.0f || sh < 100.0f) return;
    float px = nx * sw;
    float py = ny * sh;

    uint32_t pending = 0;
    tp_lock(&g_touch_lock);

    if (type == SDL_EVENT_FINGER_DOWN) { /* FINGER_DOWN */
        /* an id still held is a finger whose UP was lost: let it go first */
        for (int i = 0; i < MAX_FINGERS; i++)
            if (g_fingers[i].active && g_fingers[i].finger_id == finger_id) finger_release_locked(&g_fingers[i], &pending);
        int slot = -1;
        for (int i = 0; i < MAX_FINGERS; i++) {
            if (!g_fingers[i].active) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            tp_unlock(&g_touch_lock);
            return;
        }

        FingerState* fs = &g_fingers[slot];
        fs->active = 1;
        fs->finger_id = finger_id;
        fs->start_x = px;
        fs->start_y = py;
        fs->cur_x = px;
        fs->cur_y = py;
        fs->target_ctrl = -1;
        fs->slider_row = -1;

        /* 1. Top-center menu button (hitbox reaches y = 0 and +24px left/right) */
        float mcx, mcy, mhw, mhh;
        get_menu_btn(sw, sh, &mcx, &mcy, &mhw, &mhh);
        if (px >= (mcx - mhw * 1.15f - 24.0f) && px <= (mcx + mhw * 1.15f + 24.0f) && py >= 0.0f &&
            py <= (mcy + mhh * 1.15f)) {
            if (g_edit_mode) {
                g_edit_mode = 0;
                g_selected_ctrl = -1;
                g_drawer_open = 1;
                g_drawer_page = 0;
                clear_drawer_sliders_locked();
                g_exit_armed_until = 0;
                pending |= ACT_SAVE_CFG;
            } else if (g_drawer_open) {
                g_drawer_open = 0;
                g_drawer_page = 0;
                clear_drawer_sliders_locked();
                g_exit_armed_until = 0;
                pending |= ACT_SAVE_CFG | ACT_EXIT_PAUSE;
            } else {
                g_drawer_open = 1;
                g_drawer_page = 0;
                clear_game_touches_locked();
                clear_drawer_sliders_locked();
                g_exit_armed_until = 0;
                pending |= ACT_SYNC_ENV | ACT_ENTER_PAUSE;
            }
            fs->target_ctrl = -2;
            tp_unlock(&g_touch_lock);
            if (pending) __atomic_fetch_or(&g_pending_actions, pending, __ATOMIC_RELEASE);
            return;
        }

        /* 2. Left-Side Port Settings Drawer */
        if (g_drawer_open) {
            float dw = sw * 0.28f;
            if (px > dw) {
                /* Tapping outside drawer resumes */
                g_drawer_open = 0;
                g_drawer_page = 0;
                clear_drawer_sliders_locked();
                g_exit_armed_until = 0;
                pending |= ACT_SAVE_CFG | ACT_EXIT_PAUSE;
                fs->target_ctrl = -2;
                tp_unlock(&g_touch_lock);
                __atomic_fetch_or(&g_pending_actions, pending, __ATOMIC_RELEASE);
                return;
            }
            if (g_drawer_page == 1) {
                for (int r = 0; r < HROW_COUNT; r++) {
                    int row_id = HROW_ID_BASE + r;
                    float rcx, rcy, rhw, rhh;
                    get_drawer_row_rect(row_id, sw, sh, &rcx, &rcy, &rhw, &rhh);
                    if (!hit_test_rect(px, py, rcx, rcy, rhw, rhh, 1)) continue;

                    if (r == HROW_BACK) {
                        g_drawer_page = 0;
                        clear_drawer_sliders_locked();
                    } else if (r == HROW_HDR) {
                        g_hdr_on = !g_hdr_on;
                        if (!g_hdr_on) clear_drawer_sliders_locked();
                        pending |= ACT_APPLY_HDR;
                    } else if (drawer_row_disabled(row_id)) {
                        /* Disabled while HDR is off */
                    } else if (row_is_slider(row_id)) {
                        float bmcx, bmcy, bpcx, bpcy, bhw, bhh;
                        get_drawer_step_btns(row_id, sw, sh, &bmcx, &bmcy, &bpcx, &bpcy, &bhw, &bhh);
                        int step_dir = 0;
                        if (hit_test_rect(px, py, bmcx, bmcy, bhw * 1.15f, bhh * 1.15f, 1)) step_dir = -1;
                        else if (hit_test_rect(px, py, bpcx, bpcy, bhw * 1.15f, bhh * 1.15f, 1)) step_dir = 1;

                        if (step_dir != 0) {
                            int prev_w = g_hdr_white, prev_p = g_hdr_peak;
                            float prev_c = g_hdr_contrast, prev_s = g_hdr_sat;
                            slider_set(row_id, slider_get(row_id) + (float)step_dir * slider_step(row_id));
                            if (r == HROW_WHITE && g_hdr_white != prev_w) pending |= ACT_APPLY_HDR_WHITE;
                            else if (r == HROW_PEAK && g_hdr_peak != prev_p) pending |= ACT_APPLY_HDR_PEAK;
                            else if (r == HROW_CONTRAST && tp_fabsf(g_hdr_contrast - prev_c) > 0.001f)
                                pending |= ACT_APPLY_HDR_CONTRAST;
                            else if (r == HROW_SATURATION && tp_fabsf(g_hdr_sat - prev_s) > 0.001f)
                                pending |= ACT_APPLY_HDR_SAT;
                        } else {
                            float sx0, sx1, sy0, sy1;
                            get_drawer_slider_rect(row_id, sw, sh, &sx0, &sx1, &sy0, &sy1);
                            if ((sx1 - sx0) > 16.0f && px >= sx0 && px <= sx1 && py >= sy0 && py <= sy1) {
                                fs->slider_row = row_id;
                                fs->slider_orig_hdr_white = g_hdr_white;
                                fs->slider_orig_hdr_peak = g_hdr_peak;
                                fs->slider_orig_hdr_contrast = g_hdr_contrast;
                                fs->slider_orig_hdr_sat = g_hdr_sat;
                                update_drawer_slider_from_touch(row_id, px, sw, sh);
                            }
                        }
                    } else if (r == HROW_GAMMA) {
                        g_hdr_srgb = !g_hdr_srgb;
                        pending |= ACT_APPLY_HDR_GAMMA;
                    } else if (r == HROW_HUE) {
                        g_hdr_hue_idx = (g_hdr_hue_idx + 1) % 3;
                        pending |= ACT_APPLY_HDR_HUE;
                    } else if (r == HROW_HIGHLIGHTS) {
                        g_hdr_hl_on = !g_hdr_hl_on;
                        pending |= ACT_APPLY_HDR_HL;
                    }
                    break;
                }
                fs->target_ctrl = -2;
                tp_unlock(&g_touch_lock);
                if (pending) __atomic_fetch_or(&g_pending_actions, pending, __ATOMIC_RELEASE);
                return;
            }
            for (int r = 0; r < DRAWER_ROW_COUNT; r++) {
                float rcx, rcy, rhw, rhh;
                get_drawer_row_rect(r, sw, sh, &rcx, &rcy, &rhw, &rhh);
                if (!hit_test_rect(px, py, rcx, rcy, rhw, rhh, 1)) continue;

                if (r == ROW_RESUME) {
                    g_drawer_open = 0;
                    g_drawer_page = 0;
                    clear_drawer_sliders_locked();
                    g_exit_armed_until = 0;
                    pending |= ACT_SAVE_CFG | ACT_EXIT_PAUSE;
                } else if (r == ROW_CONTROLS) {
                    g_cfg.show_overlay = !g_cfg.show_overlay;
                    pending |= ACT_SAVE_CFG;
                } else if (r == ROW_EDIT) {
                    g_drawer_open = 0;
                    g_drawer_page = 0;
                    clear_drawer_sliders_locked();
                    g_exit_armed_until = 0;
                    g_edit_mode = 1;
                    g_selected_ctrl = -1;
                } else if (r == ROW_TOUCH_CAM) {
                    g_cfg.touch_camera = !g_cfg.touch_camera;
                    if (!g_cfg.touch_camera) clear_drawer_sliders_locked();
                    pending |= ACT_SAVE_CFG;
                } else if (row_is_slider(r)) {
                    if (r == ROW_CAM_SENS && !g_cfg.touch_camera) {
                        /* Disabled while Touch Camera is off */
                    } else {
                        float bmcx, bmcy, bpcx, bpcy, bhw, bhh;
                        get_drawer_step_btns(r, sw, sh, &bmcx, &bmcy, &bpcx, &bpcy, &bhw, &bhh);
                        if (hit_test_rect(px, py, bmcx, bmcy, bhw * 1.15f, bhh * 1.15f, 1)) {
                            int prev_res = g_res_idx;
                            int prev_fps = g_fps_idx;
                            slider_set(r, slider_get(r) - slider_step(r));
                            pending |= (r == ROW_RES)   ? (g_res_idx != prev_res ? ACT_APPLY_RES : 0u)
                                     : (r == ROW_FPS)   ? (g_fps_idx != prev_fps ? ACT_APPLY_FPS : 0u)
                                     : (r == ROW_UPQ)   ? ACT_APPLY_UPQ
                                     : (r == ROW_SHARP) ? ACT_APPLY_SHARP
                                                        : ACT_SAVE_CFG;
                        } else if (hit_test_rect(px, py, bpcx, bpcy, bhw * 1.15f, bhh * 1.15f, 1)) {
                            int prev_res = g_res_idx;
                            int prev_fps = g_fps_idx;
                            slider_set(r, slider_get(r) + slider_step(r));
                            pending |= (r == ROW_RES)   ? (g_res_idx != prev_res ? ACT_APPLY_RES : 0u)
                                     : (r == ROW_FPS)   ? (g_fps_idx != prev_fps ? ACT_APPLY_FPS : 0u)
                                     : (r == ROW_UPQ)   ? ACT_APPLY_UPQ
                                     : (r == ROW_SHARP) ? ACT_APPLY_SHARP
                                                        : ACT_SAVE_CFG;
                        } else {
                            float sx0, sx1, sy0, sy1;
                            get_drawer_slider_rect(r, sw, sh, &sx0, &sx1, &sy0, &sy1);
                            if ((sx1 - sx0) > 16.0f && px >= sx0 && px <= sx1 && py >= sy0 && py <= sy1) {
                                fs->slider_row = r;
                                fs->slider_orig_res = g_res_idx;
                                fs->slider_orig_fps = g_fps_idx;
                                update_drawer_slider_from_touch(r, px, sw, sh);
                                pending |= (r == ROW_RES || r == ROW_FPS || r == ROW_UPQ || r == ROW_SHARP)
                                         ? 0u
                                         : ACT_SAVE_CFG;
                            }
                        }
                    }
                } else if (r == ROW_UPSCALE) {
                    const int n = up_count();
                    g_up_idx = (g_up_idx + 1) % n;
                    if (g_up_idx) g_dynres_on = 0;   /* the backend takes one or the other */
                    pending |= ACT_APPLY_UPSCALE | ACT_APPLY_DYNRES;
                } else if (r == ROW_DYNRES) {
                    g_dynres_on = !g_dynres_on;
                    if (g_dynres_on) g_up_idx = 0;
                    pending |= ACT_APPLY_DYNRES | ACT_APPLY_UPSCALE;
                } else if (r == ROW_RSTICK) {
                    g_cfg.show_rstick = !g_cfg.show_rstick;
                    pending |= ACT_SAVE_CFG;
                } else if (r == ROW_VSYNC) {
                    g_vsync_on = !g_vsync_on;
                    pending |= ACT_APPLY_VSYNC;
                } else if (r == ROW_HDR_MENU) {
                    g_drawer_page = 1;
                    clear_drawer_sliders_locked();
                    g_exit_armed_until = 0;
                } else if (r == ROW_EXIT_MENU) {
                    /* Two taps: the game may be far from its last save. */
                    const uint64_t now = SDL_GetTicks();
                    if (g_exit_armed_until && now < g_exit_armed_until) {
                        g_exit_armed_until = 0;
                        /* Close the drawer as the exit is taken: the game must
                         * run on (not stay paused) for the save in progress
                         * to finish before the process ends. */
                        g_drawer_open = 0;
                        g_drawer_page = 0;
                        pending |= ACT_QUIT_MENU;
                    } else {
                        g_exit_armed_until = now + 4000;
                    }
                }
                break;
            }
            fs->target_ctrl = -2;
            tp_unlock(&g_touch_lock);
            if (pending) __atomic_fetch_or(&g_pending_actions, pending, __ATOMIC_RELEASE);
            return;
        }

        /* 3. Edit Layout compact top-center bar */
        if (g_edit_mode) {
            float bx0, by0, bx1, by1;
            get_edit_bar_rect(sw, sh, &bx0, &by0, &bx1, &by1);
            if (px >= bx0 && px <= bx1 && py >= by0 && py <= by1) {
                for (int i = 0; i < EDIT_BTN_COUNT; i++) {
                    float bcx, bcy, bhw, bhh;
                    get_edit_bar_btn(i, sw, sh, &bcx, &bcy, &bhw, &bhh);
                    if (!hit_test_rect(px, py, bcx, bcy, bhw, bhh, 1)) continue;

                    if (i == EDIT_BTN_SIZE_MINUS && g_selected_ctrl >= 0) {
                        ControlItem* it = &g_cfg.items[g_selected_ctrl];
                        it->size -= 0.10f;
                        if (it->size < 0.50f) it->size = 0.50f;
                        pending |= ACT_SAVE_CFG;
                    } else if (i == EDIT_BTN_SIZE_PLUS && g_selected_ctrl >= 0) {
                        ControlItem* it = &g_cfg.items[g_selected_ctrl];
                        it->size += 0.10f;
                        if (it->size > 2.00f) it->size = 2.00f;
                        pending |= ACT_SAVE_CFG;
                    } else if (i == EDIT_BTN_TOGGLE_VIS && g_selected_ctrl >= 0) {
                        g_cfg.items[g_selected_ctrl].visible = !g_cfg.items[g_selected_ctrl].visible;
                        pending |= ACT_SAVE_CFG;
                    } else if (i == EDIT_BTN_RESET) {
                        reset_default_config();
                        g_selected_ctrl = -1;
                        pending |= ACT_SAVE_CFG;
                    } else if (i == EDIT_BTN_DONE) {
                        g_edit_mode = 0;
                        g_selected_ctrl = -1;
                        pending |= ACT_SAVE_CFG | ACT_EXIT_PAUSE;
                    }
                    break;
                }
                fs->target_ctrl = -2;
                tp_unlock(&g_touch_lock);
                if (pending) __atomic_fetch_or(&g_pending_actions, pending, __ATOMIC_RELEASE);
                return;
            }
        }

        /* 3b. The photo mode's panel: a touch that starts on it is the
         * panel's (the in-game layer's ImGui, through the window's touch
         * mouse), not the pad's drawn underneath it. */
        if (!g_edit_mode && !g_drawer_open) {
            float x0, y0, x1, y1;
            if (tp_bridge_photo_panel_rect(&x0, &y0, &x1, &y1) && px >= x0 && px <= x1 && py >= y0 && py <= y1) {
                fs->target_ctrl = -4;   /* the photo mode's panel */
                tp_unlock(&g_touch_lock);
                return;
            }
        }

        /* 4. Hit-test gamepad controls (pick closest center among overlapping hitboxes) */
        if (g_cfg.show_overlay || g_edit_mode) {
            int best_ctrl = -1;
            float best_d2 = 1e30f;
            float best_cx = 0.0f, best_cy = 0.0f;
            for (int i = 0; i < CTRL_COUNT; i++) {
                if (!g_edit_mode && !g_cfg.items[i].visible) continue;
                if (i == CTRL_RSTICK && !g_edit_mode && !g_cfg.show_rstick) continue;
                float cx, cy, hw, hh;
                get_ctrl_rect(i, sw, sh, &cx, &cy, &hw, &hh);
                int hit = g_edit_mode ? hit_test_rect(px, py, cx, cy, hw, hh, g_cfg.items[i].shape)
                                      : hit_test_ctrl_gameplay(px, py, cx, cy, hw, hh, g_cfg.items[i].shape, sh);
                if (hit) {
                    float ddx = px - cx;
                    float ddy = py - cy;
                    float d2 = ddx * ddx + ddy * ddy;
                    if (d2 < best_d2) {
                        best_d2 = d2;
                        best_ctrl = i;
                        best_cx = cx;
                        best_cy = cy;
                    }
                }
            }
            if (best_ctrl >= 0) {
                fs->target_ctrl = best_ctrl;
                fs->drag_off_x = px - best_cx;
                fs->drag_off_y = py - best_cy;
                if (g_edit_mode) {
                    g_selected_ctrl = best_ctrl;
                } else {
                    if (best_ctrl == CTRL_LSTICK || best_ctrl == CTRL_RSTICK) {
                        update_stick_from_touch(best_ctrl, px, py, sw, sh);
                    } else if (best_ctrl == CTRL_L2) {
                        g_latched_l2 = 255;
                    } else if (best_ctrl == CTRL_R2) {
                        g_latched_r2 = 255;
                    } else if (g_cfg.items[best_ctrl].bit) {
                        __atomic_fetch_or(&g_latched_buttons, g_cfg.items[best_ctrl].bit, __ATOMIC_RELAXED);
                    }
                }
                tp_unlock(&g_touch_lock);
                return;
            }
        }

        /* 5. Right half empty space -> camera touch if enabled */
        if (!g_edit_mode && g_cfg.touch_camera && nx >= 0.45f) { fs->target_ctrl = -3; }
    } else if (type == SDL_EVENT_FINGER_MOTION) { /* FINGER_MOTION */
        for (int i = 0; i < MAX_FINGERS; i++) {
            FingerState* fs = &g_fingers[i];
            if (fs->active && fs->finger_id == finger_id) {
                float dx = px - fs->cur_x;
                float dy = py - fs->cur_y;
                fs->cur_x = px;
                fs->cur_y = py;
                if (g_edit_mode && fs->target_ctrl >= 0) {
                    ControlItem* it = &g_cfg.items[fs->target_ctrl];
                    it->nx = (px - fs->drag_off_x) / sw;
                    it->ny = (py - fs->drag_off_y) / sh;
                    if (it->nx < 0.03f) it->nx = 0.03f;
                    if (it->nx > 0.97f) it->nx = 0.97f;
                    if (it->ny < 0.05f) it->ny = 0.05f;
                    if (it->ny > 0.95f) it->ny = 0.95f;
                } else if (!g_edit_mode && g_drawer_open) {
                    /* Only respond to a finger whose FINGER_DOWN started inside this slider while drawer_open == 1 */
                    if (fs->target_ctrl == -2 && row_is_slider(fs->slider_row) &&
                        !drawer_row_disabled(fs->slider_row)) {
                        update_drawer_slider_from_touch(fs->slider_row, px, sw, sh);
                    }
                } else if (!g_edit_mode && !g_drawer_open) {
                    if (fs->target_ctrl == CTRL_LSTICK || fs->target_ctrl == CTRL_RSTICK) {
                        update_stick_from_touch(fs->target_ctrl, px, py, sw, sh);
                    } else if (fs->target_ctrl >= CTRL_DPAD_UP && fs->target_ctrl <= CTRL_DPAD_RIGHT) {
                        int best_dpad = -1;
                        float best_d2 = 1e30f;
                        for (int d = CTRL_DPAD_UP; d <= CTRL_DPAD_RIGHT; d++) {
                            if (!g_cfg.items[d].visible) continue;
                            float cx, cy, hw, hh;
                            get_ctrl_rect(d, sw, sh, &cx, &cy, &hw, &hh);
                            if (hit_test_ctrl_gameplay(px, py, cx, cy, hw, hh, g_cfg.items[d].shape, sh)) {
                                float ddx = px - cx;
                                float ddy = py - cy;
                                float d2 = ddx * ddx + ddy * ddy;
                                if (d2 < best_d2) {
                                    best_d2 = d2;
                                    best_dpad = d;
                                }
                            }
                        }
                        if (best_dpad >= 0 && best_dpad != fs->target_ctrl) {
                            fs->target_ctrl = best_dpad;
                            __atomic_fetch_or(&g_latched_buttons, g_cfg.items[best_dpad].bit, __ATOMIC_RELAXED);
                        }
                    } else if (fs->target_ctrl == -3) {
                        float sens = 18.0f / (sh / 1200.0f);
                        float vx = (dx / sens) * g_cfg.touch_cam_sens;
                        float vy = (dy / sens) * g_cfg.touch_cam_sens;
                        if (vx > 1.0f) vx = 1.0f;
                        if (vx < -1.0f) vx = -1.0f;
                        if (vy > 1.0f) vy = 1.0f;
                        if (vy < -1.0f) vy = -1.0f;
                        g_rx = vx;
                        g_ry = vy;
                    }
                }
                break;
            }
        }
    } else if (type == SDL_EVENT_FINGER_UP || type == SDL_EVENT_FINGER_CANCELED) { /* FINGER_UP */
        for (int i = 0; i < MAX_FINGERS; i++) {
            FingerState* fs = &g_fingers[i];
            if (fs->active && fs->finger_id == finger_id) {
                finger_release_locked(fs, &pending);
                break;
            }
        }
    }

    tp_unlock(&g_touch_lock);
    if (pending) __atomic_fetch_or(&g_pending_actions, pending, __ATOMIC_RELEASE);
}

static bool SDLCALL tp_event_watch(void* ud, SDL_Event* sdl_event)
{
    (void)ud;
    if (sdl_event && (sdl_event->type == SDL_EVENT_WILL_ENTER_BACKGROUND ||
                      sdl_event->type == SDL_EVENT_WINDOW_FOCUS_LOST)) {
        if (__atomic_load_n(&g_initialized, __ATOMIC_ACQUIRE)) drop_all_fingers();
        return true;
    }
    handle_touch_event(sdl_event);
    return true;
}

/* --- cellPad Host Input Merge --- */
int tp_merge_host_input(CellPadHostInput* out)
{
    if (!out || !__atomic_load_n(&g_initialized, __ATOMIC_ACQUIRE)) return 0;

    tp_lock(&g_touch_lock);
    if (g_drawer_open || g_edit_mode || __atomic_load_n(&g_is_paused, __ATOMIC_ACQUIRE)) {
        tp_unlock(&g_touch_lock);
        return 0;
    }

    uint16_t held_buttons = 0;
    uint8_t held_l2 = 0, held_r2 = 0;
    int lstick_active = 0, rstick_active = 0;

    for (int i = 0; i < MAX_FINGERS; i++) {
        FingerState* fs = &g_fingers[i];
        if (!fs->active) continue;
        int c = fs->target_ctrl;
        if (c < 0) continue;

        if (c == CTRL_LSTICK) {
            lstick_active = 1;
        } else if (c == CTRL_RSTICK) {
            rstick_active = 1;
        } else if (c == CTRL_L2) {
            held_l2 = 255;
        } else if (c == CTRL_R2) {
            held_r2 = 255;
        } else {
            held_buttons |= g_cfg.items[c].bit;
        }
    }

    float lx = g_lx, ly = g_ly;
    float rx = g_rx, ry = g_ry;
    if (!rstick_active) {
        float nrx = rx * 0.65f;
        float nry = ry * 0.65f;
        if (nrx > -0.02f && nrx < 0.02f) nrx = 0.0f;
        if (nry > -0.02f && nry < 0.02f) nry = 0.0f;
        g_rx = nrx;
        g_ry = nry;
    }
    tp_unlock(&g_touch_lock);

    uint16_t latched_btn = __atomic_exchange_n(&g_latched_buttons, 0, __ATOMIC_ACQ_REL);
    uint8_t latched_l2 = __atomic_exchange_n(&g_latched_l2, 0, __ATOMIC_ACQ_REL);
    uint8_t latched_r2 = __atomic_exchange_n(&g_latched_r2, 0, __ATOMIC_ACQ_REL);

    uint16_t buttons = (uint16_t)(held_buttons | latched_btn);
    uint8_t l2 = held_l2 > latched_l2 ? held_l2 : latched_l2;
    uint8_t r2 = held_r2 > latched_r2 ? held_r2 : latched_r2;
    /* The triggers' digital bits too (CELL_PAD_CTRL_L2/R2), as the keyboard
     * and the pads give them: cellPad takes l2/r2 as pressure only. */
    if (l2 >= 128) buttons |= 1u << 8;
    if (r2 >= 128) buttons |= 1u << 9;

    out->buttons |= buttons;
    if (l2 > out->l2) out->l2 = l2;
    if (r2 > out->r2) out->r2 = r2;

    int active = (buttons != 0 || l2 != 0 || r2 != 0);

    if (lstick_active || lx != 0.0f || ly != 0.0f) {
        int ix = 128 + (int)(lx * 127.0f);
        int iy = 128 + (int)(ly * 127.0f);
        if (ix < 0) ix = 0;
        if (ix > 255) ix = 255;
        if (iy < 0) iy = 0;
        if (iy > 255) iy = 255;
        if (ix != 128 || iy != 128) {
            out->lx = (uint8_t)ix;
            out->ly = (uint8_t)iy;
        }
        active = 1;
    }
    if (rstick_active || rx != 0.0f || ry != 0.0f) {
        int ix = 128 + (int)(rx * 127.0f);
        int iy = 128 + (int)(ry * 127.0f);
        if (ix < 0) ix = 0;
        if (ix > 255) ix = 255;
        if (iy < 0) iy = 0;
        if (iy > 255) iy = 255;
        if (ix != 128 || iy != 128) {
            out->rx = (uint8_t)ix;
            out->ry = (uint8_t)iy;
        }
        active = 1;
    }

    return active;
}

/* --- Vulkan Overlay Rendering helpers --- */
static void draw_elem(VkCommandBuffer cmd, float cx, float cy, float hw, float hh, float shape, float icon, float alpha,
                      float pressed, float radius, float border_px, float sw, float sh, float r, float g, float b,
                      float ba)
{
    PushConst pc = { cx, cy, hw, hh, shape, icon, alpha, pressed, radius, border_px, sw, sh, r, g, b, ba };
    p_CmdPushConstants(cmd, g_pipe_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc),
                       &pc);
    p_CmdDraw(cmd, 6, 1, 0, 0);
}

/* The pad's own font is ASCII only. Where the in-game layer runs, its ImGui
 * draws the drawer's text instead (the port's Inter, Cyrillic and accents
 * included); the text is queued here and drawn over the pad's shapes. */
static uint32_t tp_text_rgba(float alpha, float r, float g, float b)
{
    int a = (int)(alpha * 255.0f + 0.5f), rr = (int)(r * 255.0f + 0.5f);
    int gg = (int)(g * 255.0f + 0.5f), bb = (int)(b * 255.0f + 0.5f);
    if (a < 0) a = 0; if (a > 255) a = 255;
    if (rr < 0) rr = 0; if (rr > 255) rr = 255;
    if (gg < 0) gg = 0; if (gg > 255) gg = 255;
    if (bb < 0) bb = 0; if (bb > 255) bb = 255;
    return ((uint32_t)a << 24) | ((uint32_t)bb << 16) | ((uint32_t)gg << 8) | (uint32_t)rr;
}

static void draw_text(VkCommandBuffer cmd, float x_left, float cy, float char_h, const char* str, float alpha, float sw,
                      float sh, float r, float g, float b)
{
    if (!str || !str[0]) return;
    if (tp_pad_text_layer_ready()) {
        tp_pad_text_add(x_left, cy, char_h, tp_text_rgba(alpha, r, g, b), 0, str);
        return;
    }
    float char_w = char_h * (6.0f / 7.0f);
    float cur_x = x_left;
    int pos = 0;
    while (str[pos]) {
        uint32_t c[8] = { 32, 32, 32, 32, 32, 32, 32, 32 };
        int n = 0;
        while (n < 8 && str[pos + n]) {
            uint8_t ch = (uint8_t)str[pos + n];
            if (ch >= 'a' && ch <= 'z') ch -= 32;
            if (ch >= 128) ch = ' ';
            c[n] = (uint32_t)ch;
            n++;
        }
        float chunk_w = (float)n * char_w;
        float hw = chunk_w * 0.5f;
        float hh = char_h * 0.5f;
        uint32_t p0 = c[0] | (c[1] << 7) | (c[2] << 14);
        uint32_t p1 = c[3] | (c[4] << 7) | (c[5] << 14);
        uint32_t p2 = c[6] | (c[7] << 7);

        PushConst pc = { cur_x + hw, cy,        hw, hh, 3.0f, (float)n, alpha, (float)p2,
                         (float)p0,  (float)p1, sw, sh, r,    g,        b,     1.0f };
        p_CmdPushConstants(cmd, g_pipe_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc),
                           &pc);
        p_CmdDraw(cmd, 6, 1, 0, 0);

        cur_x += chunk_w;
        pos += n;
    }
}

static void draw_text_centered(VkCommandBuffer cmd, float cx, float cy, float char_h, const char* str, float alpha,
                               float sw, float sh, float r, float g, float b)
{
    int n = tp_strlen(str);
    if (n <= 0) return;
    if (tp_pad_text_layer_ready()) {
        tp_pad_text_add(cx, cy, char_h, tp_text_rgba(alpha, r, g, b), 1, str);
        return;
    }
    float total_w = (float)n * char_h * (6.0f / 7.0f);
    draw_text(cmd, cx - total_w * 0.5f, cy, char_h, str, alpha, sw, sh, r, g, b);
}

/* `str` with its last letter ending at `x_right` */
static void draw_text_right(VkCommandBuffer cmd, float x_right, float cy, float char_h, const char* str, float alpha,
                            float sw, float sh, float r, float g, float b)
{
    int n = tp_strlen(str);
    if (n <= 0) return;
    if (tp_pad_text_layer_ready()) {
        tp_pad_text_add(x_right, cy, char_h, tp_text_rgba(alpha, r, g, b), 2, str);
        return;
    }
    draw_text(cmd, x_right - (float)n * char_h * (6.0f / 7.0f), cy, char_h, str, alpha, sw, sh, r, g, b);
}

/* --- Drawn by the in-game layer's frame (src/ui/overlay_vulkan.cpp) --- */
int tp_overlay_draw(const rsx_overlay_frame* frame, int over_layer)
{
    if (!__atomic_load_n(&g_initialized, __ATOMIC_ACQUIRE)) return 0;
    if (!frame || frame->api != RSX_OVERLAY_VULKAN || !frame->list || !frame->target) return 0;

    if (!over_layer) {
        process_pending_actions();   /* once a frame: the call under the layer comes first */
        tp_pad_text_clear();         /* the drawer's text, for the layer's ImGui */
    }
    {
        /* The pad goes under the layer: the game's dialogs, Settings and the
         * pop-ups stay readable over it, and the drawer's text is the layer's
         * ImGui (which has the port's fonts). The layer covers none of the
         * drawer's left-hand panel or the edit bar. */
        const int on_top = 0;
        if (on_top != (over_layer != 0)) return 0;
    }

    __atomic_store_n(&g_last_sw, frame->width, __ATOMIC_RELAXED);
    __atomic_store_n(&g_last_sh, frame->height, __ATOMIC_RELAXED);
    float sw = (float)frame->width;
    float sh = (float)frame->height;
    if (sw < 100.0f || sh < 100.0f) return 0;

    if (!ensure_vk_procs(frame)) return 0;
    ensure_overlay_pipeline(frame->format);
    if (!g_pipeline) return 0;

    /* Snapshot touch state safely under spinlock */
    tp_lock(&g_touch_lock);
    uint32_t pressed_mask = 0;
    for (int f = 0; f < MAX_FINGERS; f++) {
        if (g_fingers[f].active && g_fingers[f].target_ctrl >= 0 && g_fingers[f].target_ctrl < CTRL_COUNT) {
            pressed_mask |= (1u << g_fingers[f].target_ctrl);
        }
    }
    float lx = g_lx, ly = g_ly;
    float rx = g_rx, ry = g_ry;
    int drawer_open = g_drawer_open;
    int drawer_page = g_drawer_page;
    int edit_mode = g_edit_mode;
    int selected_ctrl = g_selected_ctrl;
    uint8_t show_overlay = g_cfg.show_overlay;
    uint8_t show_rstick = g_cfg.show_rstick;
    uint8_t touch_camera = g_cfg.touch_camera;
    float alpha = g_cfg.global_alpha;
    tp_unlock(&g_touch_lock);

    /* Smooth stick thumb ring visual (instant input stays in g_lx/ly/rx/ry) */
    g_vis_lx += (lx - g_vis_lx) * 0.42f;
    g_vis_ly += (ly - g_vis_ly) * 0.42f;
    if (tp_fabsf(lx - g_vis_lx) < 0.005f) g_vis_lx = lx;
    if (tp_fabsf(ly - g_vis_ly) < 0.005f) g_vis_ly = ly;

    g_vis_rx += (rx - g_vis_rx) * 0.42f;
    g_vis_ry += (ry - g_vis_ry) * 0.42f;
    if (tp_fabsf(rx - g_vis_rx) < 0.005f) g_vis_rx = rx;
    if (tp_fabsf(ry - g_vis_ry) < 0.005f) g_vis_ry = ry;

    VkRenderingAttachmentInfo att;
    memset(&att, 0, sizeof(att));
    att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    att.imageView = (VkImageView)(uintptr_t)frame->target;
    att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

    VkRenderingInfo ri;
    memset(&ri, 0, sizeof(ri));
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea = (VkRect2D){ { 0, 0 }, { frame->width, frame->height } };
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &att;

    VkCommandBuffer cmd = (VkCommandBuffer)frame->list;
    p_CmdBeginRendering(cmd, &ri);
    p_CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_pipeline);
    VkViewport vp = { 0.0f, 0.0f, sw, sh, 0.0f, 1.0f };
    VkRect2D sc = { { 0, 0 }, { frame->width, frame->height } };
    p_CmdSetViewport(cmd, 0, 1, &vp);
    p_CmdSetScissor(cmd, 0, 1, &sc);

    float u = sh / 1200.0f;

    /* 1. Draw virtual gamepad controls (hidden behind drawer unless edit mode or normal play) */
    if ((show_overlay && !drawer_open) || edit_mode) {
        for (int i = 0; i < CTRL_COUNT; i++) {
            ControlItem* it = &g_cfg.items[i];
            if (!edit_mode && !it->visible) continue;
            if (i == CTRL_RSTICK && !edit_mode && !show_rstick) continue;

            float cx, cy, hw, hh;
            get_ctrl_rect(i, sw, sh, &cx, &cy, &hw, &hh);

            float pressed = (pressed_mask & (1u << i)) ? 1.0f : 0.0f;
            float a = it->visible ? alpha : (alpha * 0.30f);
            float r = 0.0f, g = 0.0f, b = 0.0f;
            float ba = 0.45f;
            if (edit_mode && selected_ctrl == i) {
                /* Port theme crimson kAccentHi highlight */
                r = 0.871f;
                g = 0.196f;
                b = 0.251f;
                pressed = 1.0f;
                ba = 0.70f;
                if (a < 0.65f) a = 0.65f;
            }

            float rad = (it->shape == 1) ? (hh * 0.45f) : hw;
            if (i >= CTRL_DPAD_UP && i <= CTRL_DPAD_RIGHT) rad = hh * 0.28f;

            draw_elem(cmd, cx, cy, hw, hh, (float)it->shape, (float)it->icon, a, pressed, rad, 1.8f * u, sw, sh, r, g,
                      b, ba);

            if (i == CTRL_LSTICK || i == CTRL_RSTICK) {
                float sx = (i == CTRL_LSTICK) ? g_vis_lx : g_vis_rx;
                float sy = (i == CTRL_LSTICK) ? g_vis_ly : g_vis_ry;
                float tcx = cx + sx * hw * 0.52f;
                float tcy = cy + sy * hh * 0.52f;
                float thw = hw * 0.46f;
                draw_elem(cmd, tcx, tcy, thw, thw, 2.0f, 0.0f, a, pressed, thw, 3.0f * u, sw, sh, 0, 0, 0, 0.9f);
            }
        }
    }

    /* 2. Left-Side Port Settings Drawer (restyled to match native port UI theme).
     * Note on overlay.frag: for shape=1, fill alpha is 0.42 * alpha and RGB is
     * mixed 0.75 * tint + 0.25 * base; icon=0 skips icon blending, while +/-
     * icon pills keep alpha <= 1.0f so iAlpha stays in [0, 1]. */
    if (drawer_open) {
        float dw = sw * 0.28f;
        float pad_x = dw * 0.06f;
        float panel_m = 8.0f * u;
        /* Dark obsidian kPanel (0.051, 0.051, 0.067) backdrop, ~0.92 actual opacity */
        draw_elem(cmd, dw * 0.5f, sh * 0.5f, dw * 0.5f - panel_m, sh * 0.5f - panel_m, 1.0f, 0.0f, 2.19f, 0.0f,
                  14.0f * u, 1.2f * u, sw, sh, 0.051f, 0.051f, 0.067f, 0.07f);

        float max_ch_w = dw * 0.054f;
        float char_h = 20.0f * u;
        if (char_h > max_ch_w) char_h = max_ch_w;

        /* Header: crisp kText + subtle hairline divider + kAccentHi crimson accent bar */
        draw_text_centered(cmd, dw * 0.5f, sh * 0.045f, char_h * 1.18f,
                           drawer_page == 1 ? tp_tr("HDR") : tp_tr("PORT MENU"), 0.96f, sw, sh, 0.949f, 0.941f,
                           0.925f);
        draw_elem(cmd, dw * 0.5f, sh * 0.078f, (dw - 2.0f * pad_x) * 0.5f, 0.75f * u, 1.0f, 0.0f, 0.24f, 0.0f, 0.0f,
                  0.0f, sw, sh, 1.0f, 1.0f, 1.0f, 0.0f);
        draw_elem(cmd, dw * 0.5f, sh * 0.078f, 24.0f * u, 1.4f * u, 1.0f, 0.0f, 2.25f, 0.0f, 1.4f * u, 0.0f, sw, sh,
                  0.871f, 0.196f, 0.251f, 0.0f);

        if (drawer_page == 1) {
            for (int r = 0; r < HROW_COUNT; r++) {
                int row_id = HROW_ID_BASE + r;
                float rcx, rcy, rhw, rhh;
                get_drawer_row_rect(row_id, sw, sh, &rcx, &rcy, &rhw, &rhh);

                const int row_disabled = drawer_row_disabled(row_id);
                const int is_toggle = (r == HROW_HDR || r == HROW_HIGHLIGHTS);
                const int toggle_on = (r == HROW_HDR) ? (g_hdr_on != 0) : (r == HROW_HIGHLIGHTS) ? (g_hdr_hl_on != 0) : 0;

                float br = 0.090f, bg = 0.090f, bb = 0.115f;
                float row_alpha = row_disabled ? 1.05f : 1.80f;
                float brd_px = 1.0f * u;
                float brd_alpha = row_disabled ? 0.03f : 0.06f;
                if (is_toggle && toggle_on && !row_disabled) {
                    brd_alpha = 0.11f;
                }

                draw_elem(cmd, rcx, rcy, rhw, rhh, 1.0f, 0.0f, row_alpha, 0.0f, 10.0f * u, brd_px, sw, sh, br, bg, bb,
                          brd_alpha);

                if (is_toggle) {
                    float ind_x = rcx - rhw + 10.0f * u;
                    if (toggle_on && !row_disabled) {
                        draw_elem(cmd, ind_x, rcy, 2.5f * u, rhh * 0.46f, 1.0f, 0.0f, 2.25f, 0.0f, 2.5f * u, 0.0f, sw,
                                  sh, 0.871f, 0.196f, 0.251f, 0.0f);
                    } else {
                        draw_elem(cmd, ind_x, rcy, 2.0f * u, rhh * 0.36f, 1.0f, 0.0f, row_disabled ? 0.45f : 0.90f,
                                  0.0f, 2.0f * u, 0.0f, sw, sh, 0.20f, 0.20f, 0.24f, 0.0f);
                    }
                }

                if (r == HROW_BACK) {
                    draw_text_centered(cmd, rcx, rcy, char_h, tp_tr("< BACK"), 0.96f, sw, sh, 0.949f, 0.941f, 0.925f);
                } else if (r == HROW_HDR) {
                    float tc = toggle_on ? 0.949f : 0.667f;
                    float tg = toggle_on ? 0.941f : 0.651f;
                    float tb = toggle_on ? 0.925f : 0.675f;
                    draw_text_centered(cmd, rcx, rcy, char_h, g_hdr_on ? tp_tr("HDR: ON") : tp_tr("HDR: OFF"), 0.95f,
                                       sw, sh, tc, tg, tb);
                } else if (row_is_slider(row_id)) {
                    float bmcx, bmcy, bpcx, bpcy, bhw, bhh;
                    get_drawer_step_btns(row_id, sw, sh, &bmcx, &bmcy, &bpcx, &bpcy, &bhw, &bhh);

                    float left_edge, bar_right, sy0, sy1;
                    get_drawer_slider_rect(row_id, sw, sh, &left_edge, &bar_right, &sy0, &sy1);
                    (void)sy0;
                    (void)sy1;
                    float bar_w = bar_right - left_edge;
                    float lo, hi;
                    slider_range(row_id, &lo, &hi);
                    float norm = (slider_get(row_id) - lo) / (hi - lo);
                    if (norm < 0.0f) norm = 0.0f;
                    if (norm > 1.0f) norm = 1.0f;

                    char valbuf[24];
                    const char* lbl = "";
                    if (r == HROW_WHITE) {
                        lbl = tp_tr("PAPER WHITE");
                        int at = tp_put_uint(valbuf, 0, (unsigned)g_hdr_white);
                        memcpy(valbuf + at, " nits", 6);
                    } else if (r == HROW_PEAK) {
                        lbl = tp_tr("PEAK LEVEL");
                        int at = tp_put_uint(valbuf, 0, (unsigned)g_hdr_peak);
                        memcpy(valbuf + at, " nits", 6);
                    } else if (r == HROW_CONTRAST) {
                        lbl = tp_tr("CONTRAST");
                        fmt_float_0_xx(valbuf, g_hdr_contrast);
                    } else {
                        lbl = tp_tr("SATURATION");
                        fmt_float_0_xx(valbuf, g_hdr_sat);
                    }

                    if (row_disabled) {
                        draw_text(cmd, left_edge, rcy - rhh * 0.36f, char_h * 0.80f, lbl, 0.60f, sw, sh, 0.463f,
                                  0.455f, 0.486f);
                        draw_text_right(cmd, bar_right, rcy - rhh * 0.36f, char_h * 0.80f, valbuf, 0.50f, sw, sh,
                                        0.463f, 0.455f, 0.486f);
                    } else {
                        draw_text(cmd, left_edge, rcy - rhh * 0.36f, char_h * 0.80f, lbl, 0.95f, sw, sh, 0.949f,
                                  0.941f, 0.925f);
                        draw_text_right(cmd, bar_right, rcy - rhh * 0.36f, char_h * 0.80f, valbuf, 0.95f, sw, sh,
                                        0.667f, 0.651f, 0.675f);
                    }

                    if (bar_w > 16.0f) {
                        float bar_y = rcy + rhh * 0.40f;
                        float bar_hh = 4.5f * u;
                        draw_elem(cmd, left_edge + bar_w * 0.5f, bar_y, bar_w * 0.5f, bar_hh, 1.0f, 0.0f,
                                  row_disabled ? 0.80f : 1.65f, 0.0f, bar_hh, 0.0f, sw, sh, 0.03f, 0.03f, 0.04f,
                                  0.0f);
                        float fw = bar_w * norm;
                        if (fw > 4.0f) {
                            if (row_disabled) {
                                draw_elem(cmd, left_edge + fw * 0.5f, bar_y, fw * 0.5f, bar_hh, 1.0f, 0.0f, 0.85f,
                                          0.0f, bar_hh, 0.0f, sw, sh, 0.36f, 0.35f, 0.38f, 0.0f);
                            } else {
                                draw_elem(cmd, left_edge + fw * 0.5f, bar_y, fw * 0.5f, bar_hh, 1.0f, 0.0f, 2.25f,
                                          0.0f, bar_hh, 0.0f, sw, sh, 0.871f, 0.196f, 0.251f, 0.0f);
                            }
                        }
                    }

                    float pill_a = row_disabled ? 0.32f : 0.92f;
                    float pill_ba = row_disabled ? 0.05f : 0.18f;
                    float pill_rgb = row_disabled ? 0.09f : 0.11f;
                    float pill_b = row_disabled ? 0.11f : 0.14f;
                    draw_elem(cmd, bmcx, bmcy, bhw, bhh, 1.0f, 20.0f, pill_a, 0.0f, 9.0f * u, 1.0f * u, sw, sh,
                              pill_rgb, pill_rgb, pill_b, pill_ba);
                    draw_elem(cmd, bpcx, bpcy, bhw, bhh, 1.0f, 19.0f, pill_a, 0.0f, 9.0f * u, 1.0f * u, sw, sh,
                              pill_rgb, pill_rgb, pill_b, pill_ba);
                } else if (r == HROW_GAMMA) {
                    float tc = row_disabled ? 0.463f : 0.949f;
                    float tg = row_disabled ? 0.455f : 0.941f;
                    float tb = row_disabled ? 0.486f : 0.925f;
                    draw_text_centered(cmd, rcx, rcy, char_h,
                                       g_hdr_srgb ? tp_tr("GAMMA: sRGB") : tp_tr("GAMMA: 2.2"),
                                       row_disabled ? 0.55f : 0.95f, sw, sh, tc, tg, tb);
                } else if (r == HROW_HUE) {
                    int hi = g_hdr_hue_idx;
                    if (hi < 0 || hi > 2) hi = 0;
                    float tc = row_disabled ? 0.463f : 0.949f;
                    float tg = row_disabled ? 0.455f : 0.941f;
                    float tb = row_disabled ? 0.486f : 0.925f;
                    draw_text_centered(cmd, rcx, rcy, char_h, tp_tr(HDR_HUE_LABEL[hi]),
                                       row_disabled ? 0.55f : 0.95f, sw, sh, tc, tg, tb);
                } else if (r == HROW_HIGHLIGHTS) {
                    float tc = row_disabled ? 0.463f : (toggle_on ? 0.949f : 0.667f);
                    float tg = row_disabled ? 0.455f : (toggle_on ? 0.941f : 0.651f);
                    float tb = row_disabled ? 0.486f : (toggle_on ? 0.925f : 0.675f);
                    draw_text_centered(cmd, rcx, rcy, char_h,
                                       g_hdr_hl_on ? tp_tr("HIGHLIGHTS: ON") : tp_tr("HIGHLIGHTS: OFF"),
                                       row_disabled ? 0.55f : 0.95f, sw, sh, tc, tg, tb);
                }
            }
        } else {
            for (int r = 0; r < DRAWER_ROW_COUNT; r++) {
                float rcx, rcy, rhw, rhh;
                get_drawer_row_rect(r, sw, sh, &rcx, &rcy, &rhw, &rhh);

                const int exit_armed =
                    r == ROW_EXIT_MENU && g_exit_armed_until && SDL_GetTicks() < g_exit_armed_until;
                const int row_disabled = (r == ROW_CAM_SENS && !touch_camera);
                const int is_toggle = (r == ROW_CONTROLS || r == ROW_TOUCH_CAM || r == ROW_RSTICK ||
                                       r == ROW_VSYNC || r == ROW_DYNRES);
                const int toggle_on = (r == ROW_CONTROLS)  ? (show_overlay != 0)
                                    : (r == ROW_TOUCH_CAM) ? (touch_camera != 0)
                                    : (r == ROW_RSTICK)    ? (show_rstick != 0)
                                    : (r == ROW_VSYNC)     ? (g_vsync_on != 0)
                                    : (r == ROW_DYNRES)    ? (g_dynres_on != 0)
                                                           : 0;

                float br = 0.090f, bg = 0.090f, bb = 0.115f;
                float row_alpha = row_disabled ? 1.05f : 1.80f;
                float brd_px = 1.0f * u;
                float brd_alpha = row_disabled ? 0.03f : 0.06f;

                if (r == ROW_RESUME) {
                    /* Primary crimson Main button (kAccent / kAccentHi) */
                    br = 0.871f;
                    bg = 0.196f;
                    bb = 0.251f;
                    row_alpha = 2.20f;
                    brd_alpha = 0.16f;
                } else if (r == ROW_EXIT_MENU && exit_armed) {
                    /* Danger kErr highlight when armed */
                    br = 0.925f;
                    bg = 0.361f;
                    bb = 0.376f;
                    row_alpha = 1.35f;
                    brd_px = 1.4f * u;
                    brd_alpha = 0.62f;
                } else if (is_toggle && toggle_on) {
                    brd_alpha = 0.11f;
                }

                draw_elem(cmd, rcx, rcy, rhw, rhh, 1.0f, 0.0f, row_alpha, 0.0f, 10.0f * u, brd_px, sw, sh, br, bg, bb,
                          brd_alpha);

                if (is_toggle) {
                    float ind_x = rcx - rhw + 10.0f * u;
                    if (toggle_on) {
                        draw_elem(cmd, ind_x, rcy, 2.5f * u, rhh * 0.46f, 1.0f, 0.0f, 2.25f, 0.0f, 2.5f * u, 0.0f, sw,
                                  sh, 0.871f, 0.196f, 0.251f, 0.0f);
                    } else {
                        draw_elem(cmd, ind_x, rcy, 2.0f * u, rhh * 0.36f, 1.0f, 0.0f, 0.90f, 0.0f, 2.0f * u, 0.0f, sw,
                                  sh, 0.20f, 0.20f, 0.24f, 0.0f);
                    }
                }

                if (r == ROW_RESUME) {
                    draw_text_centered(cmd, rcx, rcy, char_h, tp_tr("RESUME"), 0.98f, sw, sh, 0.949f, 0.941f, 0.925f);
                } else if (r == ROW_CONTROLS) {
                    float tc = toggle_on ? 0.949f : 0.667f;
                    float tg = toggle_on ? 0.941f : 0.651f;
                    float tb = toggle_on ? 0.925f : 0.675f;
                    draw_text_centered(cmd, rcx, rcy, char_h,
                                       show_overlay ? tp_tr("ON-SCREEN CONTROLS: ON") : tp_tr("ON-SCREEN CONTROLS: OFF"),
                                       0.95f, sw, sh, tc, tg, tb);
                } else if (r == ROW_EDIT) {
                    draw_text_centered(cmd, rcx, rcy, char_h, tp_tr("EDIT LAYOUT"), 0.95f, sw, sh, 0.949f, 0.941f,
                                       0.925f);
                } else if (r == ROW_TOUCH_CAM) {
                    float tc = toggle_on ? 0.949f : 0.667f;
                    float tg = toggle_on ? 0.941f : 0.651f;
                    float tb = toggle_on ? 0.925f : 0.675f;
                    draw_text_centered(cmd, rcx, rcy, char_h,
                                       touch_camera ? tp_tr("TOUCH CAMERA: ON") : tp_tr("TOUCH CAMERA: OFF"), 0.95f,
                                       sw, sh, tc, tg, tb);
                } else if (row_is_slider(r)) {
                    float bmcx, bmcy, bpcx, bpcy, bhw, bhh;
                    get_drawer_step_btns(r, sw, sh, &bmcx, &bmcy, &bpcx, &bpcy, &bhw, &bhh);

                    float left_edge, bar_right, sy0, sy1;
                    get_drawer_slider_rect(r, sw, sh, &left_edge, &bar_right, &sy0, &sy1);
                    (void)sy0;
                    (void)sy1;
                    float bar_w = bar_right - left_edge;
                    float lo, hi;
                    slider_range(r, &lo, &hi);
                    float norm = (slider_get(r) - lo) / (hi - lo);
                    if (norm < 0.0f) norm = 0.0f;
                    if (norm > 1.0f) norm = 1.0f;

                    /* The amount's value is the percent and the size it means
                     * (the Resolution times it), not the fraction the file keeps. */
                    char valbuf[24];
                    const char* lbl = tp_tr("BUTTON SCALE");
                    const char* val_str = valbuf;
                    if (r == ROW_SCALE) {
                        fmt_float_0_xx(valbuf, g_cfg.global_scale);
                    } else if (r == ROW_OPACITY) {
                        lbl = tp_tr("BUTTON OPACITY");
                        fmt_float_0_xx(valbuf, g_cfg.global_alpha);
                    } else if (r == ROW_CAM_SENS) {
                        lbl = tp_tr("TOUCH CAM SENS");
                        fmt_float_0_xx(valbuf, g_cfg.touch_cam_sens);
                        valbuf[4] = 'x';
                        valbuf[5] = '\0';
                    } else if (r == ROW_RES) {
                        int ri = g_res_idx;
                        if (ri < 0 || ri >= RES_COUNT) ri = 4;
                        lbl = tp_tr("RESOLUTION");
                        val_str = RES_LABEL[ri];
                    } else if (r == ROW_FPS) {
                        int fi = g_fps_idx;
                        if (fi < 0 || fi >= FPS_COUNT) fi = 1;
                        lbl = tp_tr("FPS");
                        val_str = (fi == 0 || fi == 1 || fi == FPS_COUNT - 1) ? tp_tr(FPS_LABEL[fi]) : FPS_LABEL[fi];
                    } else if (r == ROW_UPQ) {
                        lbl = tp_tr("UPSCALE");
                        fmt_upq(valbuf);
                    } else {
                        lbl = tp_tr("SHARPNESS");
                        int at = tp_put_uint(valbuf, 0, (unsigned)g_sharp_pct);
                        valbuf[at++] = '%';
                        valbuf[at] = 0;
                    }
                    if (row_disabled) {
                        draw_text(cmd, left_edge, rcy - rhh * 0.36f, char_h * 0.80f, lbl, 0.60f, sw, sh, 0.463f,
                                  0.455f, 0.486f);
                        draw_text_right(cmd, bar_right, rcy - rhh * 0.36f, char_h * 0.80f, val_str, 0.50f, sw, sh,
                                        0.463f, 0.455f, 0.486f);
                    } else {
                        draw_text(cmd, left_edge, rcy - rhh * 0.36f, char_h * 0.80f, lbl, 0.95f, sw, sh, 0.949f,
                                  0.941f, 0.925f);
                        draw_text_right(cmd, bar_right, rcy - rhh * 0.36f, char_h * 0.80f, val_str, 0.95f, sw, sh,
                                        0.667f, 0.651f, 0.675f);
                    }

                    /* Progress bar track + crimson kAccentHi fill (dimmed when disabled) */
                    if (bar_w > 16.0f) {
                        float bar_y = rcy + rhh * 0.40f;
                        float bar_hh = 4.5f * u;
                        draw_elem(cmd, left_edge + bar_w * 0.5f, bar_y, bar_w * 0.5f, bar_hh, 1.0f, 0.0f,
                                  row_disabled ? 0.80f : 1.65f, 0.0f, bar_hh, 0.0f, sw, sh, 0.03f, 0.03f, 0.04f,
                                  0.0f);
                        float fw = bar_w * norm;
                        if (fw > 4.0f) {
                            if (row_disabled) {
                                draw_elem(cmd, left_edge + fw * 0.5f, bar_y, fw * 0.5f, bar_hh, 1.0f, 0.0f, 0.85f,
                                          0.0f, bar_hh, 0.0f, sw, sh, 0.36f, 0.35f, 0.38f, 0.0f);
                            } else {
                                draw_elem(cmd, left_edge + fw * 0.5f, bar_y, fw * 0.5f, bar_hh, 1.0f, 0.0f, 2.25f,
                                          0.0f, bar_hh, 0.0f, sw, sh, 0.871f, 0.196f, 0.251f, 0.0f);
                            }
                        }
                    }

                    /* - and + stepper pills */
                    float pill_a = row_disabled ? 0.32f : 0.92f;
                    float pill_ba = row_disabled ? 0.05f : 0.18f;
                    float pill_rgb = row_disabled ? 0.09f : 0.11f;
                    float pill_b = row_disabled ? 0.11f : 0.14f;
                    draw_elem(cmd, bmcx, bmcy, bhw, bhh, 1.0f, 20.0f, pill_a, 0.0f, 9.0f * u, 1.0f * u, sw, sh,
                              pill_rgb, pill_rgb, pill_b, pill_ba);
                    draw_elem(cmd, bpcx, bpcy, bhw, bhh, 1.0f, 19.0f, pill_a, 0.0f, 9.0f * u, 1.0f * u, sw, sh,
                              pill_rgb, pill_rgb, pill_b, pill_ba);
                } else if (r == ROW_RSTICK) {
                    float tc = toggle_on ? 0.949f : 0.667f;
                    float tg = toggle_on ? 0.941f : 0.651f;
                    float tb = toggle_on ? 0.925f : 0.675f;
                    draw_text_centered(cmd, rcx, rcy, char_h,
                                       show_rstick ? tp_tr("RIGHT STICK: ON") : tp_tr("RIGHT STICK: OFF"), 0.95f, sw,
                                       sh, tc, tg, tb);
                } else if (r == ROW_VSYNC) {
                    float tc = toggle_on ? 0.949f : 0.667f;
                    float tg = toggle_on ? 0.941f : 0.651f;
                    float tb = toggle_on ? 0.925f : 0.675f;
                    draw_text_centered(cmd, rcx, rcy, char_h, g_vsync_on ? tp_tr("VSYNC: ON") : tp_tr("VSYNC: OFF"),
                                       0.95f, sw, sh, tc, tg, tb);
                } else if (r == ROW_HDR_MENU) {
                    draw_text_centered(cmd, rcx, rcy, char_h,
                                       g_hdr_on ? tp_tr("HDR: ON >") : tp_tr("HDR: OFF >"), 0.95f, sw, sh, 0.949f,
                                       0.941f, 0.925f);
                } else if (r == ROW_UPSCALE) {
                    const int upn = up_count();
                    if (g_up_idx < 0 || g_up_idx >= upn) g_up_idx = 0;
                    draw_text_centered(cmd, rcx, rcy, char_h, tp_tr(UPSCALERS[g_up_idx].label), 0.95f, sw, sh, 0.949f,
                                       0.941f, 0.925f);
                } else if (r == ROW_DYNRES) {
                    float tc = toggle_on ? 0.949f : 0.667f;
                    float tg = toggle_on ? 0.941f : 0.651f;
                    float tb = toggle_on ? 0.925f : 0.675f;
                    draw_text_centered(cmd, rcx, rcy, char_h, g_dynres_on ? tp_tr("DYN RES: ON") : tp_tr("DYN RES: OFF"),
                                       0.95f, sw, sh, tc, tg, tb);
                } else if (r == ROW_EXIT_MENU) {
                    draw_text_centered(cmd, rcx, rcy, char_h,
                                       exit_armed ? tp_tr("CONFIRM EXIT") : tp_tr("EXIT TO MENU"), 0.96f, sw, sh,
                                       0.949f, 0.941f, 0.925f);
                }
            }
        }
    }

    /* 3. Edit Layout compact top-center bar (restyled to match native port UI theme) */
    if (edit_mode) {
        float x0, y0, x1, y1;
        get_edit_bar_rect(sw, sh, &x0, &y0, &x1, &y1);
        /* Dark obsidian kPanel (0.051, 0.051, 0.067) backdrop, ~0.92 actual opacity */
        draw_elem(cmd, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f, (x1 - x0) * 0.5f, (y1 - y0) * 0.5f, 1.0f, 0.0f, 2.19f, 0.0f,
                  14.0f * u, 1.2f * u, sw, sh, 0.051f, 0.051f, 0.067f, 0.07f);

        float dummy_cx, dummy_cy, bhw0, bhh0;
        get_edit_bar_btn(0, sw, sh, &dummy_cx, &dummy_cy, &bhw0, &bhh0);
        float char_h = 18.0f * u;
        float max_cw = bhw0 * 0.15f;
        if (char_h > max_cw) char_h = max_cw;

        const char* vis_lbl = tp_tr("HIDE/SHOW");
        if (selected_ctrl >= 0) { vis_lbl = g_cfg.items[selected_ctrl].visible ? tp_tr("HIDE") : tp_tr("SHOW"); }
        const char* labels[EDIT_BTN_COUNT] = { tp_tr("SIZE -"), tp_tr("SIZE +"), vis_lbl, tp_tr("RESET"),
                                               tp_tr("DONE") };

        for (int i = 0; i < EDIT_BTN_COUNT; i++) {
            float bcx, bcy, bhw, bhh;
            get_edit_bar_btn(i, sw, sh, &bcx, &bcy, &bhw, &bhh);
            const int is_done = (i == EDIT_BTN_DONE);
            const int vis_hidden = (i == EDIT_BTN_TOGGLE_VIS && selected_ctrl >= 0 && !g_cfg.items[selected_ctrl].visible);
            float br = is_done ? 0.871f : 0.090f;
            float bg = is_done ? 0.196f : 0.090f;
            float bb = is_done ? 0.251f : 0.115f;
            float ba_fill = is_done ? 2.20f : 1.80f;
            float ba_brd = is_done ? 0.16f : (vis_hidden ? 0.20f : 0.06f);
            draw_elem(cmd, bcx, bcy, bhw, bhh, 1.0f, 0.0f, ba_fill, 0.0f, 9.0f * u, 1.0f * u, sw, sh, br, bg, bb,
                      ba_brd);
            if (vis_hidden) {
                draw_elem(cmd, bcx - bhw + 8.0f * u, bcy, 2.2f * u, bhh * 0.44f, 1.0f, 0.0f, 2.25f, 0.0f, 2.2f * u,
                          0.0f, sw, sh, 0.871f, 0.196f, 0.251f, 0.0f);
            }
            draw_text_centered(cmd, bcx, bcy, char_h, labels[i], is_done ? 0.98f : 0.95f, sw, sh, 0.949f, 0.941f,
                               0.925f);
        }
    }

    /* 4. Single small semi-transparent menu button at top-center */
    float mcx, mcy, mhw, mhh;
    get_menu_btn(sw, sh, &mcx, &mcy, &mhw, &mhh);
    int menu_act = (drawer_open || edit_mode);
    draw_elem(cmd, mcx, mcy, mhw, mhh, 1.0f, 16.0f, menu_act ? 0.88f : 0.36f, menu_act ? 1.0f : 0.0f, 12.0f * u,
              1.5f * u, sw, sh, 0, 0, 0, 0.45f);

    p_CmdEndRendering(cmd);
    return 1;
}

/* --- Launcher Controls Tab (direct C++ bridge via touchpad_bridge.h) --- */
static void draw_native_toggle_row(void* kit, float s, const char* id, const char* title, const char* desc,
                                   uint8_t* val, int* changed)
{
    tp_ui_push_id(id);
    TpVec2 p0 = tp_ui_get_cursor_screen_pos();
    TpVec2 avail = tp_ui_get_content_region_avail();
    float row_h = 62.0f * s;

    float hit_w = avail.x - 64.0f * s;
    if (hit_w < 10.0f) hit_w = 10.0f;
    int row_click = tp_ui_invisible_button("##row", hit_w, row_h, 0);
    int row_hov = tp_ui_is_item_hovered(0);

    if (row_hov) { tp_ui_dl_rect_filled(p0.x, p0.y, p0.x + avail.x, p0.y + row_h, 0x0AFFFFFFu, 0.0f, 0); }

    float wrap_w = avail.x - 90.0f * s;
    if (wrap_w < 80.0f * s) wrap_w = 80.0f * s;

    tp_ui_dl_text(kit, TP_FONT_SEMIBOLD, 15.0f * s, p0.x + 14.0f * s, p0.y + 11.0f * s, 0xFFECF0F2u, title, 0.0f);
    tp_ui_dl_text(kit, TP_FONT_REGULAR, 13.0f * s, p0.x + 14.0f * s, p0.y + 33.0f * s, 0xFFACA6AAu, desc, wrap_w);

    tp_ui_set_cursor_screen_pos(p0.x + avail.x - 54.0f * s, p0.y + (row_h - 24.0f * s) * 0.5f);
    int tog_click = tp_ui_kit_toggle(kit, "##tog", *val ? 1 : 0, 1);

    if (row_click || tog_click) {
        *val = !(*val);
        *changed = 1;
    }

    tp_ui_set_cursor_screen_pos(p0.x, p0.y + row_h);
    tp_ui_dummy(0.0f, 0.0f);
    tp_ui_pop_id();
}

static void draw_native_stepper_row(void* kit, float s, const char* id, const char* title, const char* desc,
                                    const float* steps, const char* const* labels, int count, float* val, int* changed,
                                    int enabled)
{
    int active_idx = 0;
    float best_diff = tp_fabsf(*val - steps[0]);
    for (int k = 1; k < count; k++) {
        float d = tp_fabsf(*val - steps[k]);
        if (d < best_diff) {
            best_diff = d;
            active_idx = k;
        }
    }

    tp_ui_push_id(id);
    TpVec2 p0 = tp_ui_get_cursor_screen_pos();
    TpVec2 avail = tp_ui_get_content_region_avail();
    float row_h = 62.0f * s;

    float pill_w = 250.0f * s;
    float pill_h = 34.0f * s;
    float pill_x0 = p0.x + avail.x - 260.0f * s;
    float pill_x1 = pill_x0 + pill_w;
    float pill_cy = p0.y + row_h * 0.5f;
    float pill_y0 = pill_cy - 17.0f * s;
    float pill_y1 = pill_cy + 17.0f * s;

    tp_ui_begin_disabled(!enabled);

    float hit_w = avail.x - 270.0f * s;
    if (hit_w < 10.0f) hit_w = 10.0f;
    tp_ui_invisible_button("##row", hit_w, row_h, 0);
    int row_hov = enabled ? tp_ui_is_item_hovered(0) : 0;

    tp_ui_set_cursor_screen_pos(pill_x0, pill_y0);
    int prev_click = tp_ui_invisible_button("##prev", pill_w * 0.5f, pill_h, 0);
    int prev_hov = enabled ? tp_ui_is_item_hovered(0) : 0;

    tp_ui_set_cursor_screen_pos(pill_x0 + pill_w * 0.5f, pill_y0);
    int next_click = tp_ui_invisible_button("##next", pill_w * 0.5f, pill_h, 0);
    int next_hov = enabled ? tp_ui_is_item_hovered(0) : 0;

    tp_ui_end_disabled();

    int pill_hov = (enabled && (prev_hov || next_hov)) ? 1 : 0;

    if (enabled && (row_hov || pill_hov)) {
        tp_ui_dl_rect_filled(p0.x, p0.y, p0.x + avail.x, p0.y + row_h, 0x0AFFFFFFu, 0.0f, 0);
    }

    float wrap_w = avail.x - 294.0f * s;
    if (wrap_w < 60.0f * s) wrap_w = 60.0f * s;

    uint32_t title_col = enabled ? 0xFFECF0F2u : 0x66ECF0F2u;
    uint32_t desc_col = enabled ? 0xFFACA6AAu : 0x66ACA6AAu;
    uint32_t pill_bg = enabled ? (pill_hov ? 0x16FFFFFFu : 0x0CFFFFFFu) : 0x05FFFFFFu;
    uint32_t ch_col = enabled ? (pill_hov ? 0xF2ECF0F2u : 0x73ECF0F2u) : 0x2EECF0F2u;
    uint32_t dot_act = enabled ? 0xFF4032DEu : 0x667C7476u;
    uint32_t dot_dim = enabled ? 0x28FFFFFFu : 0x10FFFFFFu;

    tp_ui_dl_text(kit, TP_FONT_SEMIBOLD, 15.0f * s, p0.x + 14.0f * s, p0.y + 11.0f * s, title_col, title, 0.0f);
    tp_ui_dl_text(kit, TP_FONT_REGULAR, 13.0f * s, p0.x + 14.0f * s, p0.y + 33.0f * s, desc_col, desc, wrap_w);

    /* Pill background */
    tp_ui_dl_rect_filled(pill_x0, pill_y0, pill_x1, pill_y1, pill_bg, 9.0f * s, 0);

    /* Centered value label */
    const char* lbl = labels[active_idx];
    TpVec2 tsz = tp_ui_kit_text_size(kit, TP_FONT_MEDIUM, 15.0f, lbl, 0.0f);
    tp_ui_dl_text(kit, TP_FONT_MEDIUM, 15.0f * s, pill_x0 + (pill_w - tsz.x) * 0.5f, pill_cy - tsz.y * 0.5f,
                  title_col, lbl, 0.0f);

    /* Left & right chevrons */
    float ch_h = 4.5f * s;
    float ch_hw = ch_h * 0.5f;
    float lcx = pill_x0 + 20.0f * s;
    float rcx = pill_x1 - 20.0f * s;
    TpVec2 lpts[3] = { { lcx + ch_hw, pill_cy - ch_h }, { lcx - ch_hw, pill_cy }, { lcx + ch_hw, pill_cy + ch_h } };
    TpVec2 rpts[3] = { { rcx - ch_hw, pill_cy - ch_h }, { rcx + ch_hw, pill_cy }, { rcx - ch_hw, pill_cy + ch_h } };
    tp_ui_dl_polyline(lpts, 3, ch_col, 0, 1.8f * s);
    tp_ui_dl_polyline(rpts, 3, ch_col, 0, 1.8f * s);

    /* Option dots below pill */
    float dot_step = 7.0f * s;
    float total_w = (float)(count - 1) * dot_step;
    float start_x = pill_x0 + pill_w * 0.5f - total_w * 0.5f;
    float dot_y = pill_y1 + 6.0f * s;
    float dot_r = 1.6f * s;
    for (int k = 0; k < count; k++) {
        tp_ui_dl_circle_filled(start_x + (float)k * dot_step, dot_y, dot_r, (k == active_idx) ? dot_act : dot_dim, 0);
    }

    if (enabled) {
        if (prev_click) {
            active_idx = (active_idx + count - 1) % count;
            *val = steps[active_idx];
            *changed = 1;
        } else if (next_click) {
            active_idx = (active_idx + 1) % count;
            *val = steps[active_idx];
            *changed = 1;
        }
    }

    tp_ui_set_cursor_screen_pos(p0.x, p0.y + row_h);
    tp_ui_dummy(0.0f, 0.0f);
    tp_ui_pop_id();
}

void tp_draw_launcher_controls(void* kit_ptr)
{
    if (!g_cfg_loaded) load_config();
    if (!kit_ptr) return;

    float s = tp_ui_kit_scale(kit_ptr);
    if (s <= 0.0f) return;

    /* Section divider + TOUCH CONTROLS header */
    tp_ui_dummy(0.0f, 8.0f * s);
    TpVec2 div_p0 = tp_ui_get_cursor_screen_pos();
    TpVec2 div_av = tp_ui_get_content_region_avail();
    tp_ui_dl_line(div_p0.x, div_p0.y, div_p0.x + div_av.x, div_p0.y, 0x1AFFFFFFu, 1.0f * s);
    tp_ui_dummy(0.0f, 12.0f * s);

    tp_ui_kit_label(kit_ptr, TP_FONT_SEMIBOLD, 13.0f, 0xFF7C7476u, tp_tr("TOUCH CONTROLS"));
    tp_ui_dummy(0.0f, 6.0f * s);

    int changed = 0;
    draw_native_toggle_row(kit_ptr, s, "tp_show_overlay", tp_tr("On-Screen Controls"),
                           tp_tr("Show virtual gamepad overlay during gameplay."), &g_cfg.show_overlay, &changed);

    draw_native_toggle_row(kit_ptr, s, "tp_touch_camera", tp_tr("Touch Camera"),
                           tp_tr("Swipe the right half of the screen to move the camera."), &g_cfg.touch_camera,
                           &changed);

    draw_native_toggle_row(kit_ptr, s, "tp_show_rstick", tp_tr("Right Analog Stick"),
                           tp_tr("Show a dedicated right stick on screen."), &g_cfg.show_rstick, &changed);

    static const float SCALE_STEPS[7] = { 0.70f, 0.85f, 1.00f, 1.15f, 1.30f, 1.45f, 1.60f };
    static const char* const SCALE_LABELS[7] = { "0.70", "0.85", "1.00", "1.15", "1.30", "1.45", "1.60" };
    draw_native_stepper_row(kit_ptr, s, "tp_btn_scale", tp_tr("Button Scale"),
                            tp_tr("Size of on-screen buttons and sticks."), SCALE_STEPS, SCALE_LABELS, 7,
                            &g_cfg.global_scale, &changed, 1);

    static const float ALPHA_STEPS[6] = { 0.30f, 0.45f, 0.60f, 0.75f, 0.85f, 1.00f };
    static const char* const ALPHA_LABELS[6] = { "30%", "45%", "60%", "75%", "85%", "100%" };
    draw_native_stepper_row(kit_ptr, s, "tp_btn_alpha", tp_tr("Button Opacity"),
                            tp_tr("Transparency of the virtual gamepad."), ALPHA_STEPS, ALPHA_LABELS, 6,
                            &g_cfg.global_alpha, &changed, 1);

    static const float CAM_SENS_STEPS[8] = { 0.40f, 0.60f, 0.80f, 1.00f, 1.25f, 1.50f, 2.00f, 2.50f };
    static const char* const CAM_SENS_LABELS[8] = { "0.40x", "0.60x", "0.80x", "1.00x",
                                                    "1.25x", "1.50x", "2.00x", "2.50x" };
    draw_native_stepper_row(kit_ptr, s, "tp_cam_sens", tp_tr("Touch Camera Sensitivity"),
                            tp_tr("Speed of rotating the camera by swiping on the right half."),
                            CAM_SENS_STEPS, CAM_SENS_LABELS, 8, &g_cfg.touch_cam_sens, &changed,
                            g_cfg.touch_camera ? 1 : 0);

    tp_ui_dummy(0.0f, 8.0f * s);
    if (tp_ui_kit_button(kit_ptr, tp_tr("Edit Layout"), 0.0f, 0, 1, 40.0f)) tp_layout_editor_open();
    tp_ui_dummy(0.0f, 8.0f * s);
    if (tp_ui_kit_button(kit_ptr, tp_tr("Reset Touch Layout"), 0.0f, 0, 1, 40.0f)) {
        reset_default_config();
        changed = 1;
    }

    if (changed) save_config();
}

/* --- The pad's layout, for the launcher's editor (touchpad_bridge.cpp: a
 * full-screen page over the launcher). The file stays here: the editor moves
 * an item, and the next game start or Controls page write keeps it. --- */
static const char* const LAYOUT_NAME[CTRL_COUNT] = {
    "L2", "L1", "L3", "R2", "R1", "R3", "SELECT", "START", "D-PAD UP", "D-PAD DOWN", "D-PAD LEFT",
    "D-PAD RIGHT", "TRIANGLE", "CIRCLE", "CROSS", "SQUARE", "L-STICK", "R-STICK",
};

int tp_layout_count(void) { return CTRL_COUNT; }

const char* tp_layout_name(int i) { return i >= 0 && i < CTRL_COUNT ? LAYOUT_NAME[i] : ""; }

void tp_layout_item(int i, float* nx, float* ny, float* size, int* visible, int* shape, float* base_hw, float* base_hh)
{
    if (!g_cfg_loaded) load_config();
    if (i < 0 || i >= CTRL_COUNT) return;
    const ControlItem* it = &g_cfg.items[i];
    if (nx) *nx = it->nx;
    if (ny) *ny = it->ny;
    if (size) *size = it->size;
    if (visible) *visible = it->visible;
    if (shape) *shape = it->shape;
    if (base_hw) *base_hw = it->base_hw;
    if (base_hh) *base_hh = it->base_hh;
}

float tp_layout_global_scale(void)
{
    if (!g_cfg_loaded) load_config();
    return g_cfg.global_scale;
}

void tp_layout_move(int i, float nx, float ny)
{
    if (!g_cfg_loaded) load_config();
    if (i < 0 || i >= CTRL_COUNT) return;
    if (nx < 0.03f) nx = 0.03f;
    if (nx > 0.97f) nx = 0.97f;
    if (ny < 0.05f) ny = 0.05f;
    if (ny > 0.95f) ny = 0.95f;
    g_cfg.items[i].nx = nx;
    g_cfg.items[i].ny = ny;
}

void tp_layout_bump_size(int i, float delta)
{
    if (!g_cfg_loaded) load_config();
    if (i < 0 || i >= CTRL_COUNT) return;
    float v = g_cfg.items[i].size + delta;
    if (v < 0.50f) v = 0.50f;
    if (v > 2.00f) v = 2.00f;
    g_cfg.items[i].size = v;
}

void tp_layout_set_visible(int i, int visible)
{
    if (!g_cfg_loaded) load_config();
    if (i < 0 || i >= CTRL_COUNT) return;
    g_cfg.items[i].visible = visible ? 1 : 0;
}

void tp_layout_reset(void)
{
    reset_default_config();
    g_cfg_loaded = 1;
}

void tp_layout_save(void) { save_config(); }

/* The drawer's labels are picked from these arrays at run time, so their
 * text is marked here for tools/lang.py (the update needs every string a
 * tp_tr call names). */
static void tp_mark_labels(void)
{
    (void)tp_tr("Adaptive");
    (void)tp_tr("30 (Original)");
    (void)tp_tr("Unlimited");
    (void)tp_tr("UPSCALE: OFF");
    (void)tp_tr("UPSCALE: FSR 3");
    (void)tp_tr("UPSCALE: BUILT-IN");
    (void)tp_tr("UPSCALE: FSR1");
    (void)tp_tr("UPSCALE: SGSR2");
    (void)tp_tr("HUE: BALANCED");
    (void)tp_tr("HUE: FULL");
    (void)tp_tr("HUE: AS SDR");
}

/* --- Entry Point called from dod3_overlay_vulkan_install() on Android: the
 * layer's frame draws the pad (tp_overlay_draw); the engine has one overlay
 * function, and it is the layer's. --- */
void tp_init_android(void)
{
    if (__atomic_load_n(&g_initialized, __ATOMIC_ACQUIRE)) return;
    init_fps_tables();
    tp_mark_labels();

    if (!g_cfg_loaded) load_config();
    sync_env_settings();

    SDL_AddEventWatch(tp_event_watch, NULL);

    __atomic_store_n(&g_initialized, 1, __ATOMIC_RELEASE);
}

/* The Controls setting, for the button prompts: the pad is a DualShock 3 to
 * the player even though its input reaches the game as the host's keyboard
 * fallback (ps3recomp's cellPad_host_kind says NONE). Asked before the pad is
 * initialized too, so the first textures the game uploads are its own art. */
int tp_controls_shown(void)
{
    if (!g_cfg_loaded) load_config();
    return g_cfg.show_overlay != 0;
}
