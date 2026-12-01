/* The free camera (photomode): src/input/freecam.cpp. */
#pragma once
#include <stdint.h>
#include <string>
#include <vector>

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
/* Player control is passed through to the game while Free Cam holds the view. */
bool dod3_freecam_player_control();
/* The HUD is hidden (F7; src/patches/hud_aspect.cpp). */
bool dod3_freecam_hud_hidden();

/* Thread-safe status snapshot for the D3D12 Photomode overlay (src/ui/overlay.cpp). */
struct Dod3FreeCamStatus {
    bool active;
    bool frozen;
    bool player_control;
    bool hud_hidden;
    bool cutscene;
    bool overlay_enabled;
    bool panel_open;
    bool postfx_supported;
    bool postfx_globally_disabled;
    float pawn_distance;
    float loc[3];
    float pitch, yaw, roll;
    float fov;
    float speed;
};
bool dod3_freecam_status(Dod3FreeCamStatus* out);

/* Photomode post-processing & framing settings (adjusted from src/ui/overlay.cpp,
 * applied per frame in src/patches/sysset.cpp / overlay.cpp). */
struct Dod3PhotoPostFx {
    /* Depth of Field */
    int dof_mode = 0;           /* 0 = Game, 1 = Off, 2 = Manual */
    bool dof_auto_focus = false;
    float dof_focus_dist = 350.0f;
    float dof_inner_radius = 150.0f;
    float dof_blur_kernel = 16.0f;
    float dof_near_blur = 0.75f;
    float dof_far_blur = 0.85f;
    float dof_falloff = 2.0f;

    /* Bloom */
    int bloom_mode = 0;         /* 0 = Game, 1 = Off, 2 = Manual */
    float bloom_scale = 1.0f;
    float bloom_threshold = 1.0f;
    float bloom_kernel = 16.0f;
    float bloom_tint[3] = { 1.0f, 1.0f, 1.0f };

    /* Color Grading / Tone & Game LUT */
    bool color_override = false;
    float lut_strength = 1.0f;  /* 0..1 */
    float exposure_ev = 0.0f;   /* -2..+2 */
    float contrast = 1.0f;      /* 0.4..2.2 */
    float shadow_lift = 0.0f;   /* -0.25..+0.25 */
    float saturation = 1.0f;    /* 0..2.0 */
    float temperature = 0.0f;   /* -1..+1 */
    float tint = 0.0f;          /* -1..+1 */

    /* Extras & Composition */
    int motion_blur_mode = 0;   /* 0 = Game, 1 = Off, 2 = On */
    bool hide_blood = false;
    int grid_mode = 0;          /* 0 = Off, 1 = Rule of Thirds, 2 = Golden Ratio, 3 = Crosshair */
    int letterbox_mode = 0;     /* 0 = Off, 1 = 2.35:1, 2 = 1.85:1, 3 = 1:1, 4 = 4:5 */
    int active_preset = 0;      /* 0..5 preset index, -1 = Custom */

    /* Logo overlay */
    bool logo_enabled = false;
    float logo_x = 0.84f;       /* normalized screen X (0..1) */
    float logo_y = 0.86f;       /* normalized screen Y (0..1) */
    float logo_scale = 0.52f;   /* scale multiplier (0.15..2.50) */
    float logo_rotation = 0.0f; /* degrees (-180..+180) */
    float logo_opacity = 1.0f;  /* 0..1 */
    int logo_preset = 5;        /* 0..8 logo preset index, -1 = Custom */
};

struct Dod3PhotoSceneSnapshot {
    bool valid = false;
    float dof_focus_dist = 350.0f;
    float dof_inner_radius = 150.0f;
    float dof_blur_kernel = 16.0f;
    float dof_near_blur = 0.0f;
    float dof_far_blur = 0.0f;
    float dof_falloff = 2.0f;
    float bloom_scale = 1.0f;
    float bloom_threshold = 1.0f;
    float bloom_kernel = 16.0f;
    float bloom_tint[3] = { 1.0f, 1.0f, 1.0f };
};

void dod3_freecam_get_postfx(Dod3PhotoPostFx* out);
void dod3_freecam_set_postfx(const Dod3PhotoPostFx& in);
void dod3_freecam_reset_postfx();
void dod3_freecam_apply_preset(int preset_id);
void dod3_freecam_apply_logo_preset(int preset_id);
bool dod3_freecam_scene_snapshot(Dod3PhotoSceneSnapshot* out);

void dod3_freecam_set_panel_open(bool open);
void dod3_freecam_set_camera_params(float fov, float roll, float speed);
void dod3_freecam_set_frozen(bool frozen);
void dod3_freecam_set_player_control(bool on);
void dod3_freecam_set_hud_hidden(bool hidden);
void dod3_freecam_reset_camera();
void dod3_freecam_add_drag_look(float dx_px, float dy_px);
int dod3_freecam_take_ui_wheel();
bool dod3_freecam_focus_character(float* out_dist);

/* Photomode Pose (player character animation switcher, EBOOT 1.01). */
struct Dod3PoseAnimEntry {
    uint32_t fname_index = 0;
    uint32_t fname_number = 0;
    float duration = 0.0f;
    int set_index = 0;
    char name[96] = {};
};

struct Dod3PoseCatalog {
    uint32_t generation = 0;
    bool available = false;
    std::vector<std::string> sets;
    std::vector<Dod3PoseAnimEntry> anims;
};

struct Dod3PoseState {
    bool supported = false;
    bool available = false;
    bool active = false;
    bool playing = true;
    bool looping = true;
    int selected_index = -1;
    float time = 0.0f;
    float duration = 0.0f;
    float speed = 1.0f;
    char current_name[96] = {};
    uint32_t catalog_generation = 0;
};

bool dod3_freecam_get_pose_state(Dod3PoseState* out);
bool dod3_freecam_get_pose_catalog(Dod3PoseCatalog* out, uint32_t known_generation);
void dod3_freecam_pose_select(int anim_index);
void dod3_freecam_pose_set_playing(bool playing);
void dod3_freecam_pose_set_looping(bool looping);
void dod3_freecam_pose_set_time(float seconds);
void dod3_freecam_pose_set_speed(float speed);
void dod3_freecam_pose_restore();
void dod3_freecam_pose_refresh();

/* Photomode Face / Expression (morph Wink + 34-bone facial rig, EBOOT 1.01). */
enum Dod3FacePreset {
    DOD3_FACE_NEUTRAL = 0,
    DOD3_FACE_SMILE,
    DOD3_FACE_SMIRK,
    DOD3_FACE_HAPPY,
    DOD3_FACE_ANGRY,
    DOD3_FACE_SAD,
    DOD3_FACE_SURPRISED,
    DOD3_FACE_DISGUSTED,
    DOD3_FACE_SHOUT,
    DOD3_FACE_SERENE,
    DOD3_FACE_PRESET_COUNT
};

struct Dod3FaceParams {
    int preset = DOD3_FACE_NEUTRAL;
    float intensity = 1.0f;     /* 0..1 preset strength */
    float wink = 0.0f;          /* 0..1 native Wink/Blink morph target */
    float mouth_open = 0.0f;    /* 0..1 jaw open */
    float smile = 0.0f;         /* -1 (frown) .. +1 (smile) */
    float brow = 0.0f;          /* -1 (angry) .. +1 (raised/surprised) */
    float eye_yaw = 0.0f;       /* -1..+1 horizontal eye gaze */
    float eye_pitch = 0.0f;     /* -1..+1 vertical eye gaze */
    float head_yaw = 0.0f;      /* degrees (-60..+60) */
    float head_pitch = 0.0f;    /* degrees (-40..+40) */
    float head_roll = 0.0f;     /* degrees (-35..+35) */
};

struct Dod3FaceState {
    bool supported = false;
    bool available = false;
    bool has_wink = false;
    bool has_bones = false;
    bool active = false;
    Dod3FaceParams params{};
};

bool dod3_freecam_get_face_state(Dod3FaceState* out);
void dod3_freecam_set_face_params(const Dod3FaceParams& in);
void dod3_freecam_face_apply_preset(int preset_id);
void dod3_freecam_face_restore();
void dod3_freecam_face_refresh();

/* Read by src/patches/sysset.cpp while Free Cam is active. */
bool dod3_freecam_hide_blood();
void dod3_freecam_apply_postfx(ppu_context* ctx, uint32_t proxy, bool is_uber);
