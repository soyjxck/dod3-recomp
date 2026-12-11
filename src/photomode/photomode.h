/* The photo mode (F6): the free camera with a panel of post-processing, pose,
 * face, framing and logo controls (src/photomode/, the panel in
 * src/ui/photomode_ui.cpp). */
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include "input/freecam.h"

struct ppu_context;   /* cpu/ppu.h */

/* Once at boot, after dod3.ini has been read (src/main.cpp). */
void dod3_photomode_install();
/* The photo mode is there to be switched on (DOD3_PHOTOMODE=0 leaves it out).
 * Every platform has it; F6 says so if the in-game layer is not drawing. */
bool dod3_photomode_enabled();
/* Is the photo mode on now? Any thread. */
bool dod3_photomode_active();

/* What the panel shows, a copy taken under a lock (any thread). */
struct Dod3PhotomodeStatus {
    bool active;
    bool panel_open;
    bool postfx_supported;
    bool postfx_globally_disabled;
    Dod3FreeCamState cam;
};
bool dod3_photomode_status(Dod3PhotomodeStatus* out);
void dod3_photomode_set_panel_open(bool open);
/* The photo mode is on and its panel shows: the pad's D-pad, Cross, Circle,
 * L1 and R1 are the panel's (src/input/freecam.cpp). Any thread. */
bool dod3_photomode_panel_shown();
/* The Select menu's Photo Mode entry (src/ui/settings_menu.cpp, bridge 33):
 * can the photo mode start (it is on and not running, and the in-game layer
 * draws), and start it with the next frame of play, once the menu has
 * closed. */
bool dod3_photomode_available();
void dod3_photomode_start_from_menu();

/* The post-processing and framing settings (the panel's; applied as the
 * engine makes each frame's post-process proxies, src/patches/sysset.cpp). */
struct Dod3PhotoPostFx {
    /* Depth of field */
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

    /* Colour grading and tone, and the area's own LUT */
    bool color_override = false;
    float lut_strength = 1.0f;  /* 0..1 */
    float exposure_ev = 0.0f;   /* -2..+2 */
    float contrast = 1.0f;      /* 0.4..2.2 */
    float shadow_lift = 0.0f;   /* -0.25..+0.25 */
    float saturation = 1.0f;    /* 0..2.0 */
    float temperature = 0.0f;   /* -1..+1 */
    float tint = 0.0f;          /* -1..+1 */

    /* Extras and composition */
    int motion_blur_mode = 0;   /* 0 = Game, 1 = Off, 2 = On */
    bool hide_blood = false;
    int grid_mode = 0;          /* 0 = Off, 1 = Rule of Thirds, 2 = Golden Ratio, 3 = Crosshair */
    int letterbox_mode = 0;     /* 0 = Off, 1 = 2.35:1, 2 = 1.85:1, 3 = 1:1, 4 = 4:5 */
    int active_preset = 0;      /* 0..5, -1 = Custom */

    /* The player's own logo (DOD3_PHOTOMODE_LOGO) over the picture */
    bool logo_enabled = false;
    float logo_x = 0.84f;       /* normalized screen X (0..1) */
    float logo_y = 0.86f;       /* normalized screen Y (0..1) */
    float logo_scale = 0.52f;   /* 0.15..2.50 */
    float logo_rotation = 0.0f; /* degrees (-180..+180) */
    float logo_opacity = 1.0f;  /* 0..1 */
    int logo_preset = 5;        /* 0..8, -1 = Custom */
};

/* The scene's own post-processing values, as the last proxy had them. */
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

void dod3_photomode_get_postfx(Dod3PhotoPostFx* out);
void dod3_photomode_set_postfx(const Dod3PhotoPostFx& in);
void dod3_photomode_reset_postfx();
void dod3_photomode_apply_preset(int preset_id);
void dod3_photomode_apply_logo_preset(int preset_id);
bool dod3_photomode_scene_snapshot(Dod3PhotoSceneSnapshot* out);
bool dod3_photomode_focus_character(float* out_dist);
/* The logo's file as dod3.ini names it (DOD3_PHOTOMODE_LOGO), made absolute
 * beside dod3.ini; photomode_logo.png beside dod3.ini when it names none. */
const std::string& dod3_photomode_logo_path();

/* Read by src/patches/sysset.cpp. */
bool dod3_photomode_hide_blood();
void dod3_photomode_apply_postfx(ppu_context* ctx, uint32_t proxy, bool is_uber);

/* The Pose tab: the player character's animations (EBOOT 1.01). */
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

bool dod3_photomode_get_pose_state(Dod3PoseState* out);
bool dod3_photomode_get_pose_catalog(Dod3PoseCatalog* out, uint32_t known_generation);
void dod3_photomode_pose_select(int anim_index);
void dod3_photomode_pose_set_playing(bool playing);
void dod3_photomode_pose_set_looping(bool looping);
void dod3_photomode_pose_set_time(float seconds);
void dod3_photomode_pose_set_speed(float speed);
void dod3_photomode_pose_restore();
void dod3_photomode_pose_refresh();

/* The Face tab: the player character's expression (EBOOT 1.01), from the face
 * poses in the player's own game files (src/photomode/facefx_reader.cpp). */
enum Dod3FacePreset {
    DOD3_FACE_NEUTRAL = 0,
    DOD3_FACE_SMILE1,
    DOD3_FACE_SMILE2,
    DOD3_FACE_LAUGH,
    DOD3_FACE_ANGRY,
    DOD3_FACE_SAD,
    DOD3_FACE_SURPRISED,
    DOD3_FACE_DISGUSTED,
    DOD3_FACE_SHOUT,
    DOD3_FACE_SERENE,
    DOD3_FACE_PRESET_COUNT
};

enum Dod3FaceEyePose {
    DOD3_EYE_FROM_PRESET = 0,
    DOD3_EYE_ANGRY,
    DOD3_EYE_DISGUST,
    DOD3_EYE_SAD,
    DOD3_EYE_SURPRISE,
    DOD3_EYE_HAPPY,
    DOD3_EYE_BLINK_BOTH,
    DOD3_EYE_WINK_LEFT,
    DOD3_EYE_WINK_RIGHT,
    DOD3_EYE_POSE_COUNT
};

enum Dod3FaceMouthPose {
    DOD3_MOUTH_FROM_PRESET = 0,
    DOD3_MOUTH_SMILE1,
    DOD3_MOUTH_SMILE2,
    DOD3_MOUTH_SMILE3,
    DOD3_MOUTH_LAUGH1,
    DOD3_MOUTH_LAUGH2,
    DOD3_MOUTH_SHOUT,
    DOD3_MOUTH_CLENCH,
    DOD3_MOUTH_DISGUST,
    DOD3_MOUTH_POSE_COUNT
};

struct Dod3FaceParams {
    int preset = DOD3_FACE_NEUTRAL;
    int eye_pose = DOD3_EYE_FROM_PRESET;
    int mouth_pose = DOD3_MOUTH_FROM_PRESET;
    float intensity = 1.0f;     /* 0..1 preset / pose strength */
    float wink = 0.0f;          /* 0..1 the mesh's own Wink/Blink morph target */
    float mouth_open = 0.0f;    /* 0..1 AU26 jaw open */
    float smile = 0.0f;         /* -1 (AU15 frown) .. +1 (AU12 smile) */
    float brow = 0.0f;          /* -1 (furrow) .. +1 (raised) */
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
    char why[160] = {};         /* why there are no face poses, when there are none */
    Dod3FaceParams params{};
};

bool dod3_photomode_get_face_state(Dod3FaceState* out);
void dod3_photomode_set_face_params(const Dod3FaceParams& in);
void dod3_photomode_face_apply_preset(int preset_id);
void dod3_photomode_face_restore();
void dod3_photomode_face_refresh();

/* What src/input/freecam.cpp calls, on the game thread. */
void dod3_photomode_tick(bool focused, uint16_t pad_pressed);
void dod3_photomode_on_camera_acquired();
void dod3_photomode_on_pawn_changed(uint32_t new_pawn);
void dod3_photomode_on_player_control();
/* The photo mode ends: the camera goes back to the game (`release`) or stays
 * as the plain free camera's. With `level_gone` the level it was on is gone,
 * so nothing of it is touched (no pose or face put back on a freed pawn). */
void dod3_photomode_exit(bool release, bool level_gone);
/* The pose needs the mesh's Tick (freecam.cpp's hook) to come through it. */
bool dod3_photomode_pose_busy();
bool dod3_photomode_pose_holding_pawn();
bool dod3_photomode_pose_on_skel_tick(ppu_context* ctx, uint32_t mesh, void (*orig_tick)(ppu_context*));
bool dod3_photomode_face_consume_dirty();
/* A key the photo mode uses for itself (its switch, its panel's), which the
 * game is not given while the photo mode is on (src/input/kbm.cpp). */
bool dod3_photomode_owns_key(int key);
