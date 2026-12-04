/* The free camera (F5): src/input/freecam.cpp. */
#pragma once
#include <stdint.h>

struct ppu_context;   /* cpu/ppu.h */

/* A view's point of view as the script hands it over: UE3's TPOV --
 * Location, Rotation, FOV. Rotation is Unreal's: 65536 to a turn. */
struct Dod3FreeCamPov {
    float location[3];
    int32_t rotation[3];   /* pitch, yaw, roll */
    float fov;
};

/* Once at boot, after dod3.ini has been read (src/main.cpp). */
void dod3_freecam_install();
/* The free camera is there to be switched on (DOD3_FREECAM=0 leaves it out). */
bool dod3_freecam_enabled();

/* The title's pad read (src/kernel/hle.cpp registers this in place of
 * cellPadGetData while the free camera is enabled): the toolkit's read, then
 * the pad's state for the free camera's own controls, and -- while the free
 * camera flies -- a pad with nothing held in place of the player's, so that
 * nothing reaches the game. Any thread. */
void dod3_freecam_pad_hle(ppu_context* ctx);

/* The script's call once a view, on the game thread (bridge 20,
 * src/ui/settings_menu.cpp): whether the view is the play camera's, the
 * view's POV, and the view's pawn. Returns 1 while the free camera has the
 * view; then the script asks for the POV to use (bridges 21 to 23). */
int dod3_freecam_pov(int gameplay, uint32_t pawn, const Dod3FreeCamPov* in);
/* The free camera's view: axis 0-2 of the location (as float bits), of the
 * rotation (Unreal units), and the FOV (as float bits). */
int dod3_freecam_loc(int axis);
int dod3_freecam_rot(int axis);
int dod3_freecam_fov_bits();

/* The free camera flies: the game's own camera gets no mouse and no stick
 * (src/input/camera.cpp). Any thread. */
bool dod3_freecam_active();
/* The free camera has the player's input now: it flies and the game is
 * showing its views. No key or button reaches the game while it has
 * (src/input/kbm.cpp). Any thread. */
bool dod3_freecam_has_input();
