/* The free camera (photomode): src/input/freecam.cpp. */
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

/* Once at boot, after dod3.ini has been read (src/main.cpp). */
void dod3_freecam_install();
/* The feature is on (DOD3_FREECAM=0 turns it off). */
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

/* Does the free camera have the view? The game's own mouse and sticks are
 * held while it does (src/input/camera.cpp, src/input/kbm.cpp). */
bool dod3_freecam_active();
/* The HUD is hidden (F7; src/patches/hud_aspect.cpp). */
bool dod3_freecam_hud_hidden();

/* Thread-safe status snapshot for the D3D12 Photomode overlay (src/ui/overlay.cpp). */
struct Dod3FreeCamStatus {
    bool active;
    bool frozen;
    bool hud_hidden;
    bool cutscene;
    bool overlay_enabled;
    float loc[3];
    float pitch, yaw, roll;
    float fov;
    float speed;
};
bool dod3_freecam_status(Dod3FreeCamStatus* out);
