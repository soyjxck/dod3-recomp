/* Photomode (F6): post-processing, pose, face, logo & framing (src/photomode/). */
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include "input/freecam.h"

struct ppu_context;   /* cpu/ppu.h */

/* Once at boot, after dod3.ini has been read (src/main.cpp). */
void dod3_photomode_install();
/* The feature is on (DOD3_PHOTOMODE=0 turns it off). */
bool dod3_photomode_enabled();
/* Is Photomode currently active? */
bool dod3_photomode_active();

/* Thread-safe status snapshot for the D3D12 Photomode overlay (src/ui/photomode_ui.cpp). */
struct Dod3PhotomodeStatus {
    bool active;
    bool overlay_enabled;
    bool panel_open;
    bool postfx_supported;
    bool postfx_globally_disabled;
    Dod3FreeCamState cam;
};
bool dod3_photomode_status(Dod3PhotomodeStatus* out);
void dod3_photomode_set_panel_open(bool open);

/* Photomode post-processing & framing settings (adjusted from src/ui/photomode_ui.cpp,
 * applied per frame in src/patches/sysset.cpp / photomode_ui.cpp). */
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

void dod3_photomode_get_postfx(Dod3PhotoPostFx* out);
void dod3_photomode_set_postfx(const Dod3PhotoPostFx& in);
void dod3_photomode_reset_postfx();
void dod3_photomode_apply_preset(int preset_id);
void dod3_photomode_apply_logo_preset(int preset_id);
bool dod3_photomode_scene_snapshot(Dod3PhotoSceneSnapshot* out);
bool dod3_photomode_focus_character(float* out_dist);

/* Read by src/patches/sysset.cpp while Photomode is active. */
bool dod3_photomode_hide_blood();
void dod3_photomode_apply_postfx(ppu_context* ctx, uint32_t proxy, bool is_uber);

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

bool dod3_photomode_get_pose_state(Dod3PoseState* out);
bool dod3_photomode_get_pose_catalog(Dod3PoseCatalog* out, uint32_t known_generation);
void dod3_photomode_pose_select(int anim_index);
void dod3_photomode_pose_set_playing(bool playing);
void dod3_photomode_pose_set_looping(bool looping);
void dod3_photomode_pose_set_time(float seconds);
void dod3_photomode_pose_set_speed(float speed);
void dod3_photomode_pose_restore();
void dod3_photomode_pose_refresh();

/* Photomode Face / Expression (morph Wink + Access Games FaceFX bone rig, EBOOT 1.01). */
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
    float wink = 0.0f;          /* 0..1 native Wink/Blink morph target */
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
    Dod3FaceParams params{};
};

bool dod3_photomode_get_face_state(Dod3FaceState* out);
void dod3_photomode_set_face_params(const Dod3FaceParams& in);
void dod3_photomode_face_apply_preset(int preset_id);
void dod3_photomode_face_restore();
void dod3_photomode_face_refresh();

/* Integration hooks called by src/input/freecam.cpp. */
void dod3_photomode_tick(bool focused);
void dod3_photomode_on_camera_acquired();
void dod3_photomode_on_pawn_changed(uint32_t new_pawn);
void dod3_photomode_on_player_control();
void dod3_photomode_exit_to_freecam();
bool dod3_photomode_pose_holding_pawn();
bool dod3_photomode_pose_on_skel_tick(ppu_context* ctx, uint32_t mesh, void (*orig_tick)(ppu_context*));
bool dod3_photomode_face_consume_dirty();
