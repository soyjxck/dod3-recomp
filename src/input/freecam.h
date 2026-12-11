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

/* Once at boot, after dod3.ini has been read and after
 * dod3_photomode_install (src/main.cpp). */
void dod3_freecam_install();
/* The camera runs: F5's free camera, or the photo mode's (DOD3_FREECAM=0
 * leaves out F5 only). */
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
/* The free camera has the player's input now: it flies, the game is
 * showing its views, and Player Control is off. No key or button reaches the
 * game while it has (src/input/kbm.cpp). Any thread. */
bool dod3_freecam_has_input();

/* ---- for the photo mode (src/photomode/), which is this camera with a panel ---- */

/* The camera as the photo mode's panel shows it (any thread). */
struct Dod3FreeCamState {
    bool active;           /* flying */
    bool photo;            /* in the photo mode's name */
    bool frozen;
    bool player_control;
    bool cutscene;         /* the view it took was a cutscene's */
    float pawn_distance;   /* from the camera to the player's pawn, 0 if not known */
    float loc[3];
    float pitch, yaw, roll, fov, speed;
};
bool dod3_freecam_get_state(Dod3FreeCamState* out);
uint32_t dod3_freecam_current_pawn();
bool dod3_freecam_frozen();
bool dod3_freecam_player_control();

/* Requests from the photo mode's tick (game thread) or its panel (any
 * thread); the camera carries them out at its next view. */
void dod3_freecam_request_photomode(bool on);   /* from its tick only */
void dod3_freecam_set_cursor_free(bool free);   /* the panel has the mouse */
void dod3_freecam_set_camera_params(float fov, float roll, float speed);
void dod3_freecam_set_frozen(bool frozen);
void dod3_freecam_set_player_control(bool on);
void dod3_freecam_reset_camera();
void dod3_freecam_add_drag_look(float dx_px, float dy_px);
/* The wheel's notches while the panel has the mouse (for its lists). */
int dod3_freecam_take_ui_wheel();

/* Is one of the photo mode's own keys down? Read the camera's way: only with
 * the game's window in front, or from the test file. Game thread. */
bool dod3_freecam_keys_down(const int* keys, int n);
/* The pad's photo mode shortcut (Select, then Triangle) was pressed. */
bool dod3_freecam_take_pad_photo_toggle();
/* The panel has the mouse: its clicks are not the game's (src/input/kbm.cpp). */
bool dod3_freecam_cursor_free();
/* The pad's buttons at its last fresh read, as the player holds them (the
 * PAD_FILE masks: DIGITAL1 low, DIGITAL2 high), for the panel. Any thread. */
uint16_t dod3_freecam_pad_buttons();
