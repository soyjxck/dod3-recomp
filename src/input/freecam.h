/* The free camera (F5): src/input/freecam.cpp. */
#pragma once
#include <stdint.h>

struct ppu_context;   /* cpu/ppu.h */

/* The view's POV, as the script hands it over: UE3's TPOV -- Location,
 * Rotation, FOV. Rotation is Unreal's: 65536 to a turn. */
struct Dod3FreeCamPov {
    float location[3];
    int32_t rotation[3];   /* pitch, yaw, roll */
    float fov;
};

/* Thread-safe camera & world state snapshot (shared with Photomode). */
struct Dod3FreeCamState {
    bool active;
    bool owned_by_photomode;
    bool frozen;
    bool player_control;
    bool hud_hidden;
    bool cutscene;
    float pawn_distance;
    float loc[3];
    float pitch, yaw, roll;
    float fov;
    float speed;
};

/* Once at boot, after dod3.ini has been read (src/main.cpp). */
void dod3_freecam_install();
/* Standalone Free Cam (F5) is on (DOD3_FREECAM=0 turns it off). */
bool dod3_freecam_enabled();

/* The pad, read by the port before the title sees it (src/kernel/hle.cpp
 * registers this in place of cellPadGetData): its buttons and sticks for the
 * free camera's own controls, and -- while the free camera has the view --
 * a neutral pad in place of whatever was held, so that nothing reaches the
 * game: no walk, no attack, no camera. */
void dod3_freecam_pad_hle(ppu_context* ctx);

/* The script's call once a view (src/ui/settings_menu.cpp, bridge 20): the
 * view's own POV, whether this is the play camera, and the view's pawn.
 * Returns 1 while the free camera has the view; then, and only then, the
 * script asks for the POV to use (bridge 21 to 23: the components). */
int dod3_freecam_pov(int gameplay, uint32_t pawn, const Dod3FreeCamPov* in);
/* The free camera's view: component axis 0-2 of the location (as float
 * bits), of the rotation (Unreal units), and the FOV (as float bits). */
int dod3_freecam_loc(int axis);
int dod3_freecam_rot(int axis);
int dod3_freecam_fov_bits();

/* Does the free camera (either standalone or Photomode) have the view?
 * The game's own mouse and sticks are held while it does (camera.cpp, kbm.cpp). */
bool dod3_freecam_active();
/* Is the world currently frozen (F8 or Photomode auto-freeze)? */
bool dod3_freecam_frozen();
/* Player control is passed through to the game while camera holds the view. */
bool dod3_freecam_player_control();
/* The HUD is hidden (F7; src/patches/hud_aspect.cpp). */
bool dod3_freecam_hud_hidden();

/* Camera state & control primitives shared with Photomode (src/photomode/). */
bool dod3_freecam_get_state(Dod3FreeCamState* out);
uint32_t dod3_freecam_current_pawn();
uint16_t dod3_freecam_pad_buttons();
void dod3_freecam_request_photomode(bool on);
void dod3_freecam_set_cursor_unlocked(bool unlocked);
void dod3_freecam_set_camera_params(float fov, float roll, float speed);
void dod3_freecam_set_frozen(bool frozen);
void dod3_freecam_set_player_control(bool on);
void dod3_freecam_set_hud_hidden(bool hidden);
void dod3_freecam_reset_camera();
void dod3_freecam_add_drag_look(float dx_px, float dy_px);
int dod3_freecam_take_ui_wheel();
