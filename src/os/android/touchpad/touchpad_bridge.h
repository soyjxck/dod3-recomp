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
void tp_draw_launcher_controls(void* kit_ptr);
int tp_merge_host_input(struct CellPadHostInput* out);
int tp_is_paused(void);

/* The launcher's language (src/lang.h) for the touch page's text. */
const char* tp_tr(const char* en);

/* Host bridge helpers called from touchpad.c. */
const char* tp_bridge_cfg_path(void);
void tp_bridge_apply_res(const char* val);
void tp_bridge_apply_vsync(const char* val);
void tp_bridge_apply_fps(const char* val);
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
void tp_ui_dl_rect_filled(float x0, float y0, float x1, float y1, uint32_t col, float rounding, int flags);
void tp_ui_dl_text(const void* kit, int font_id, float font_size, float x, float y, uint32_t col, const char* text,
                   float wrap_width);
void tp_ui_dl_circle_filled(float cx, float cy, float radius, uint32_t col, int num_segments);
void tp_ui_dl_line(float x1, float y1, float x2, float y2, uint32_t col, float thickness);
void tp_ui_dl_polyline(const TpVec2* points, int num_points, uint32_t col, int flags, float thickness);

#ifdef __cplusplus
}
#endif
