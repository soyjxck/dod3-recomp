#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct CellPadHostInput;
struct rsx_overlay_frame;

/* Touchpad lifecycle and host integration (implemented in touchpad.c / touchpad_bridge.cpp). */
void tp_init_android(void);
/* The pad in a frame the in-game layer draws on (src/ui/overlay_vulkan.cpp),
 * called twice a frame: before the layer's pass (over_layer 0) and after it
 * (1). It draws in one of them: over the layer while its drawer or Edit
 * Layout is up, under it otherwise. 1 when it drew (a pass recorded). */
int tp_overlay_draw(const struct rsx_overlay_frame* frame, int over_layer);
/* The pad's Vulkan pipelines and pipeline layout, destroyed before the game's
 * device goes (the app's exit on Android). Safe when nothing was made. */
void tp_overlay_vk_release(void);
void tp_draw_launcher_controls(void* kit_ptr);
int tp_merge_host_input(struct CellPadHostInput* out);
int tp_is_paused(void);
/* The Controls setting: nonzero while the on-screen pad is drawn and can be
 * pressed. Its buttons are PlayStation ones, so the prompts follow it. */
int tp_controls_shown(void);

/* The launcher's language (src/lang.h) for the touch page's text. */
const char* tp_tr(const char* en);

/* Host bridge helpers called from touchpad.c. */
const char* tp_bridge_cfg_path(void);
/* SGSR2 is Qualcomm's: the settings and the drawer offer it on an Adreno GPU
 * only (src/os/android/gpu_drivers.cpp). */
int tp_bridge_sgsr2_supported(void);
/* The photo mode's panel, while it shows, in the frame's pixels: a touch
 * that starts on it works the panel (the in-game layer's ImGui), not the
 * on-screen pad underneath. 0 when the panel is not open. */
int tp_bridge_photo_panel_rect(float* x0, float* y0, float* x1, float* y1);

/* The launcher's on-screen layout editor (touchpad_bridge.cpp): a full-screen
 * page over the launcher, opened from Settings > Controls. */
void tp_layout_editor_open(void);
int tp_layout_editor_active(void);
void tp_layout_editor_draw(void* kit_ptr);

/* The drawer's and the edit bar's text, drawn by the in-game layer's ImGui
 * (which has the port's fonts, Cyrillic and accents included). The pad fills
 * the list while it draws; overlay.cpp draws it over the pad's shapes and
 * says when its layer is running (0 keeps the pad's own ASCII font). */
void tp_pad_text_clear(void);
void tp_pad_text_add(float x, float cy, float char_h, uint32_t rgba, int align, const char* text);
int tp_pad_text_count(void);
void tp_pad_text_draw(void* fonts_ptr, float w, float h);
void tp_pad_text_layer_set(int on);
int tp_pad_text_layer_ready(void);

/* The pad's layout, for the launcher's editor (touchpad.c owns the file). */
int tp_layout_count(void);
const char* tp_layout_name(int i);
void tp_layout_item(int i, float* nx, float* ny, float* size, int* visible, int* shape, float* base_hw,
                    float* base_hh);
float tp_layout_global_scale(void);
void tp_layout_move(int i, float nx, float ny);
void tp_layout_bump_size(int i, float delta);
void tp_layout_set_visible(int i, int visible);
void tp_layout_reset(void);
void tp_layout_save(void);
void tp_bridge_apply_res(const char* val);
void tp_bridge_apply_vsync(const char* val);
void tp_bridge_apply_fps(const char* val);
/* The drawer's upscaling: the mode (NULL: off), the amount as a fraction of
 * the Resolution ("0.75"), and dynamic resolution. Each is applied at once --
 * the renderer remakes the frame's targets at its next present -- and kept in
 * dod3.ini, as the in-game Settings page's Apply keeps its rows. */
void tp_bridge_apply_upscale(const char* val);
void tp_bridge_apply_upq(const char* frac);
void tp_bridge_apply_sharpness(const char* frac);
void tp_bridge_apply_dynres(int on);
/* Live HDR tuning (each updates env, sets g_rsx_display_reload, and writes dod3.ini). */
void tp_bridge_apply_hdr(int on);
void tp_bridge_apply_hdr_white(const char* val);
void tp_bridge_apply_hdr_peak(const char* val);
void tp_bridge_apply_hdr_contrast(const char* val);
void tp_bridge_apply_hdr_saturation(const char* val);
void tp_bridge_apply_hdr_gamma(const char* val);
void tp_bridge_apply_hdr_hue(const char* val);
void tp_bridge_apply_hdr_highlights(int on);
/* EXIT TO MENU: the game ends, and the app opens the port's launcher again
 * (main.cpp restarts the process: the guest cannot be unloaded). */
void tp_bridge_quit_to_menu(void);
void tp_bridge_set_paused(int paused);

/* ImGui / dod3setup::look::Kit UI bridge for launcher Controls tab. */
typedef struct TpVec2 {
    float x;
    float y;
} TpVec2;

enum { TP_FONT_REGULAR = 0, TP_FONT_MEDIUM = 1, TP_FONT_SEMIBOLD = 2 };

float tp_ui_kit_scale(const void* kit);
void tp_ui_kit_label(void* kit, int font_id, float sz, uint32_t col, const char* txt);
int tp_ui_kit_toggle(void* kit, const char* id, int val, int enabled);
int tp_ui_kit_button(void* kit, const char* label, float w_dp, int kind, int enabled, float h_dp);
TpVec2 tp_ui_kit_text_size(const void* kit, int font_id, float sz, const char* txt, float wrap_w);

void tp_ui_dummy(float w, float h);
TpVec2 tp_ui_get_cursor_screen_pos(void);
void tp_ui_set_cursor_screen_pos(float x, float y);
TpVec2 tp_ui_get_content_region_avail(void);
int tp_ui_invisible_button(const char* str_id, float w, float h, int flags);
int tp_ui_is_item_hovered(int flags);
void tp_ui_push_id(const char* str_id);
void tp_ui_pop_id(void);
void tp_ui_begin_disabled(int disabled);
void tp_ui_end_disabled(void);
void tp_ui_dl_rect_filled(float x0, float y0, float x1, float y1, uint32_t col, float rounding, int flags);
void tp_ui_dl_text(const void* kit, int font_id, float font_size, float x, float y, uint32_t col, const char* text,
                   float wrap_width);
void tp_ui_dl_circle_filled(float cx, float cy, float radius, uint32_t col, int num_segments);
void tp_ui_dl_line(float x1, float y1, float x2, float y2, uint32_t col, float thickness);
void tp_ui_dl_polyline(const TpVec2* points, int num_points, uint32_t col, int flags, float thickness);

#ifdef __cplusplus
}
#endif
