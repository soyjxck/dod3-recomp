/*
 * The free camera (F5).
 *
 * Sqex03GameCamera.UpdateViewTarget computes each view's POV -- Location,
 * Rotation, FOV -- and the engine makes its view matrices, culling, LODs,
 * shadow cascades and post-processing from it. tools/menu_patch.py gives the
 * port that POV at the end of the function (bridge 20: whether the view is
 * the play camera's, the POV, the view's pawn), takes back whether the free
 * camera has it, and, when it has, writes the port's three location
 * components, three rotation components and FOV back into the view target
 * (bridge 21 to 23) before the engine fills its camera cache. So the free
 * camera is a camera the engine knows: what it looks at is culled, lit and
 * post-processed where it is, not a matrix laid over the play camera's view.
 *
 * Standalone Free Cam (F5 / L1+D-Pad Left) is a lightweight camera-only mode
 * with no UI panel and no auto-freeze. Photomode (F6 / L1+D-Pad Right, in
 * src/photomode/) acquires this same camera engine while adding its own UI
 * panel, auto-freeze, PostFX, Pose, Face, and Logo features.
 *
 * The controls, each a dod3.ini key and its environment variable:
 *
 *   DOD3_FREECAM_KEY=F5         flies, and F5 again puts the camera back
 *   DOD3_FREECAM_HUD_KEY=F7     hides the HUD
 *   DOD3_FREECAM_FREEZE_KEY=F8  freezes/unfreezes the world (AWorldInfo::bPlayersOnly)
 *   DOD3_FREECAM_RESET_KEY=R    resets camera position, angles, roll and FOV
 *   DOD3_FREECAM_FORWARD=W  DOD3_FREECAM_BACK=S  DOD3_FREECAM_LEFT=A  DOD3_FREECAM_RIGHT=D
 *   DOD3_FREECAM_UP=E Space  DOD3_FREECAM_DOWN=Q C  (along the view's own up,
 *                               unless DOD3_FREECAM_WORLD_UP=1)
 *   DOD3_FREECAM_ROLL_LEFT=Z  DOD3_FREECAM_ROLL_RIGHT=X
 *   DOD3_FREECAM_FAST=LShift (x4)  DOD3_FREECAM_SLOW=LCtrl (x0.2)
 *   DOD3_FREECAM_FOV_IN=Minus  DOD3_FREECAM_FOV_OUT=Equals (DOD3_FREECAM_FOV_STEP=2)
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include <mutex>
#include "cpu/eboot.h"
#include "cpu/ppu.h"
#include "input/freecam.h"
#include "input/kbm.h"
#include "photomode/photomode.h"
#include "ppu_vm_page.h"
#include "rsx_host_mouse.h"
#include "util.h"

extern "C" {
/* ps3recomp/libs/input/cellPad.c: the title's pad read, in guest memory and
 * big-endian (the pointer is a guest effective address). */
int cellPadGetData(uint32_t port, void* data);
void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
}

namespace {

/* The pad data's layout (cellPad.h): a length, then u16 entries -- the two
 * digital words, the right and left sticks' axes, the buttons' pressures --
 * so entry i is at 4 + 2i. */
constexpr uint32_t kPadLen = 0, kPadEntry = 4;
constexpr uint32_t kPadDigital1 = kPadEntry + 2 * 2, kPadDigital2 = kPadEntry + 3 * 2;
constexpr uint32_t kPadRightX = kPadEntry + 4 * 2, kPadRightY = kPadEntry + 5 * 2;
constexpr uint32_t kPadLeftX = kPadEntry + 6 * 2, kPadLeftY = kPadEntry + 7 * 2;
constexpr uint16_t kPadLeft = 1 << 7, kPadL1 = 1 << 10;
constexpr uint16_t kStickCentre = 128;

/* UE3's native world freeze (AWorldInfo::bPlayersOnly / bPlayersOnlyPending):
 * GWorld -> PersistentLevel (+0x50) -> Actors.Data (+0x3C) -> Actors[0]
 * (AWorldInfo*). Verified from UWorld::GetWorldInfo (func_005E54E8) and
 * UWorld::Tick (func_0041FB90) on 1.01. Setting bPlayersOnly freezes all
 * world actors, AI, animations, physics, and cutscenes while PlayerController
 * and Camera continue ticking at full speed with normal DeltaTime. */
constexpr uint32_t kWorldPersistentLevel = 0x50;
constexpr uint32_t kLevelActorsData = 0x3C;
constexpr uint32_t kWorldInfoFlags = 0x330;
constexpr uint32_t kWorldInfoPlayersOnly = 0x00400000u;        /* PPC bit 9 */
constexpr uint32_t kWorldInfoPlayersOnlyPending = 0x00200000u; /* PPC bit 10 */
constexpr uint32_t kPawnMesh = 0x384;                          /* APawn::Mesh (USkeletalMeshComponent*) */
constexpr uint32_t kPawnLocation = 0x54;                       /* AActor::Location (FVector) */
constexpr uint32_t kCompTickVtableSlot = 0x13C;                /* UActorComponent::Tick (func_002CDCD0) */

constexpr float kRadian = 3.14159265358979f / 180.0f;
constexpr float kUnitsPerDegree = 65536.0f / 360.0f;
constexpr float kDegreesPerCount = 0.08f;   /* at DOD3_FREECAM_SENS 1 */
constexpr float kPadLookRate = 220.0f;      /* degrees a second, full stick */
constexpr float kPadRollRate = 90.0f;
constexpr float kSpeedMin = 5.0f, kSpeedMax = 40000.0f;
constexpr float kFovMin = 20.0f, kFovMax = 140.0f;
constexpr float kPitchLimit = 89.0f;
constexpr float kPadDeadZone = 0.12f;

enum class Owner { None, FreeCam, Photomode };

enum Bind {
    kToggle,
    kFreeze,
    kHud,
    kReset,
    kForward,
    kBack,
    kLeft,
    kRight,
    kUp,
    kDown,
    kRollLeft,
    kRollRight,
    kFast,
    kSlow,
    kFovIn,
    kFovOut,
    kBinds
};

const char* const kBindName[kBinds] = {
    "DOD3_FREECAM_KEY",        "DOD3_FREECAM_FREEZE_KEY", "DOD3_FREECAM_HUD_KEY",    "DOD3_FREECAM_RESET_KEY",
    "DOD3_FREECAM_FORWARD",    "DOD3_FREECAM_BACK",       "DOD3_FREECAM_LEFT",       "DOD3_FREECAM_RIGHT",
    "DOD3_FREECAM_UP",         "DOD3_FREECAM_DOWN",       "DOD3_FREECAM_ROLL_LEFT",  "DOD3_FREECAM_ROLL_RIGHT",
    "DOD3_FREECAM_FAST",       "DOD3_FREECAM_SLOW",       "DOD3_FREECAM_FOV_IN",     "DOD3_FREECAM_FOV_OUT",
};
const char* const kBindDefaults[kBinds] = {
    "F5", "F8", "F7", "R", "W", "S", "A", "D", "E Space", "Q C", "Z", "X", "LShift", "LCtrl", "Minus", "Equals",
};

bool s_enabled = true;                  /* standalone Free Cam (F5) enabled */
Owner s_owner = Owner::None;
std::atomic<bool> s_active{ false };    /* flying: the POV is the port's */
std::atomic<bool> s_hud{ false };       /* the HUD hidden */
std::atomic<bool> s_frozen_atomic{ false };
std::atomic<bool> s_player_control{ false }; /* pass pad/keyboard through to the game */
std::atomic<bool> s_want_cursor_unlocked{ false };
bool s_cursor_unlocked = false;
bool s_wanted_freecam = false;          /* F5 pressed, waiting for a view target */
bool s_wanted_photomode = false;        /* F6 pressed, waiting for a view target */
bool s_have_pov = false;
bool s_frozen = false;
bool s_mouse_look = true;
bool s_cutscenes = true;
bool s_in_cutscene = false;
bool s_world_up = false;
bool s_log = false;

float s_speed = 600.0f;
float s_sens = 1.0f;
float s_smooth = 0.35f;
float s_accel = 14.0f;
float s_fov_step = 2.0f;

/* The view, once captured. */
float s_loc[3], s_loc_captured[3];
float s_pitch, s_yaw, s_roll;   /* degrees */
float s_pitch_captured, s_yaw_captured;
float s_target_pitch, s_target_yaw;
float s_fov, s_fov_captured;
float s_vel[3];
float s_pawn_dist;

std::mutex s_state_mu;
Dod3FreeCamState s_state{};

struct UiCmd {
    bool has_fov = false, has_roll = false, has_speed = false;
    float req_fov = 65.0f, req_roll = 0.0f, req_speed = 600.0f;
    bool has_freeze = false, req_freeze = false;
    bool has_player_control = false, req_player_control = false;
    bool has_hud = false, req_hud = false;
    bool req_reset_cam = false;
    float drag_dx = 0.0f, drag_dy = 0.0f;
};
std::mutex s_ui_cmd_mu;
UiCmd s_ui_cmd{};
std::atomic<int> s_ui_wheel{ 0 };

/* The pad, as the last read gave it. Written from the pad's thread, read here. */
std::atomic<uint16_t> s_pad_buttons{ 0 };
std::atomic<int> s_pad_lx{ kStickCentre }, s_pad_ly{ kStickCentre }, s_pad_rx{ kStickCentre },
    s_pad_ry{ kStickCentre };
bool s_combo_last = false;

/* The AWorldInfo* currently held frozen (bPlayersOnly). */
uint32_t s_world_info_ea = 0;
bool s_freeze_warned = false;

/* The keys, the edge each one is read as, and whether it was down last. */
int s_keys[kBinds][4];
int s_nkeys[kBinds];
bool s_held[kBinds];

uint64_t s_tick_time = 0;    /* dod3_now_us of the last tick */
uint64_t s_wanted_time = 0;
uint64_t s_next_log = 0;
std::atomic<uint32_t> s_pawn_atomic{ 0 };
uint32_t s_pawn = 0;         /* the view's pawn, as the last call had it */
std::atomic_flag s_in_tick = ATOMIC_FLAG_INIT;
bool s_warned_patch = false;
bool s_focused_now = true;

bool any_feature_enabled() { return s_enabled || dod3_photomode_enabled(); }

bool any_held(int b)
{
    if (!s_focused_now) return false;
    for (int i = 0; i < s_nkeys[b]; i++)
        if (dod3_kbm_key_held(s_keys[b][i])) return true;
    return false;
}

/* Edge: down now, up at the last tick. */
bool edge(int b)
{
    const bool now = any_held(b);
    const bool was = s_held[b];
    s_held[b] = now;
    return now && !was;
}

float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

float wrap_degrees(float d)
{
    while (d > 180.0f) d -= 360.0f;
    while (d < -180.0f) d += 360.0f;
    return d;
}

/* UE3's FRotationMatrix (UnMath): the view's forward, right and up, in
 * Unreal's units -- X forward, Y right, Z up -- with the roll. */
void basis(float pitch, float yaw, float roll, float f[3], float r[3], float u[3])
{
    const float sp = sinf(pitch * kRadian), cp = cosf(pitch * kRadian);
    const float sy = sinf(yaw * kRadian), cy = cosf(yaw * kRadian);
    const float sr = sinf(roll * kRadian), cr = cosf(roll * kRadian);
    f[0] = cp * cy;
    f[1] = cp * sy;
    f[2] = sp;
    r[0] = sr * sp * cy - cr * sy;
    r[1] = sr * sp * sy + cr * cy;
    r[2] = -sr * cp;
    u[0] = -(cr * sp * cy + sr * sy);
    u[1] = cy * sr - cr * sp * sy;
    u[2] = cr * cp;
}

bool readable(uint32_t a, uint32_t n)
{
    if (!a || a + n < a) return false;
    for (uint32_t p = a >> 16; p <= (a + n - 1) >> 16; p++)
        if (!(__atomic_load_n(&g_ppu_vm_page[p], __ATOMIC_RELAXED) & PPU_VM_PAGE_RD)) return false;
    return true;
}

float guest_float(uint32_t ea)
{
    const uint32_t w = vm_read32(ea);
    float f;
    memcpy(&f, &w, 4);
    return f;
}

int32_t angle_to_units(float degrees) { return (int32_t)lrintf(wrap_degrees(degrees) * kUnitsPerDegree); }

/* Resolve AWorldInfo* from GWorld (UWorld::GetWorldInfo). */
uint32_t find_world_info()
{
    if (!readable(DOD3_A_GWORLD, 4)) return 0;
    const uint32_t world = vm_read32(DOD3_A_GWORLD);
    if (!world || !readable(world + kWorldPersistentLevel, 4)) return 0;
    const uint32_t level = vm_read32(world + kWorldPersistentLevel);
    if (!level || !readable(level + kLevelActorsData, 4)) return 0;
    const uint32_t actors = vm_read32(level + kLevelActorsData);
    if (!actors || !readable(actors, 4)) return 0;
    const uint32_t wi = vm_read32(actors);
    if (!wi || !readable(wi + kWorldInfoFlags, 4)) return 0;
    return wi;
}

void publish_state()
{
    std::lock_guard<std::mutex> lk(s_state_mu);
    s_state.active = any_feature_enabled() && s_active.load(std::memory_order_relaxed);
    s_state.owned_by_photomode = s_state.active && (s_owner == Owner::Photomode);
    s_state.frozen = s_frozen;
    s_state.player_control = s_state.active && s_player_control.load(std::memory_order_relaxed);
    s_state.hud_hidden = s_hud.load(std::memory_order_relaxed);
    s_state.cutscene = s_in_cutscene;
    s_state.pawn_distance = s_pawn_dist;
    s_state.loc[0] = s_loc[0];
    s_state.loc[1] = s_loc[1];
    s_state.loc[2] = s_loc[2];
    s_state.pitch = s_pitch;
    s_state.yaw = s_yaw;
    s_state.roll = s_roll;
    s_state.fov = s_fov;
    s_state.speed = s_speed;
}

#ifdef DOD3_FN_PAWN_TICK
/* Intercept APawn::Tick (vtable +0x194) while frozen or posing: returning 0 makes
 * TickActors (func_01125130) skip both Tick() and TickComponents(), freezing
 * Zero/Mikhail mid-air without touching CustomTimeDilation and preventing AI/state
 * transitions from overriding a Photomode Pose when the world is unfrozen. */
void hook_pawn_tick(ppu_context* ctx)
{
    const uint32_t actor = (uint32_t)ctx->gpr[3];
    const bool hold_pawn = s_frozen || dod3_photomode_pose_holding_pawn();
    if (hold_pawn && actor && actor == s_pawn) {
        ctx->gpr[3] = 0;
        return;
    }
    DOD3_FN_PAWN_TICK(ctx);
    dod3_drain(ctx);
}
#endif

/* Dynamic USkeletalMeshComponent::Tick hook (vtable +0x13C): UE3 ticks
 * SkeletalMeshComponents in the global component tick list independently of
 * APawn::Tick, so skipping this while frozen holds attack/jump animations on
 * the exact sub-frame instead of letting the current clip finish playing.
 * When Photomode Pose is active (or restoring), the player's own mesh is driven
 * by Photomode while all other world skeletal meshes remain frozen. */
using PpuFn = void (*)(ppu_context*);
constexpr int kMaxSkelHooks = 4;
uint32_t s_skel_tick_addr[kMaxSkelHooks];
PpuFn s_skel_tick_orig[kMaxSkelHooks];
int s_skel_hook_count = 0;

template <int N>
void hook_skel_tick_n(ppu_context* ctx)
{
    const uint32_t mesh = (uint32_t)ctx->gpr[3];
    const bool is_player_mesh =
        mesh && s_pawn && readable(s_pawn + kPawnMesh, 4) && vm_read32(s_pawn + kPawnMesh) == mesh;
    if (is_player_mesh && dod3_photomode_pose_on_skel_tick(ctx, mesh, s_skel_tick_orig[N])) {
        return;
    }
    if (s_frozen) {
        if (is_player_mesh && dod3_photomode_face_consume_dirty()) {
            const double saved_dt = ctx->fpr[1];
            ctx->fpr[1] = 0.0;
            s_skel_tick_orig[N](ctx);
            dod3_drain(ctx);
            ctx->fpr[1] = saved_dt;
        }
        return;
    }
    s_skel_tick_orig[N](ctx);
    dod3_drain(ctx);
}
const PpuFn kSkelHooks[kMaxSkelHooks] = { hook_skel_tick_n<0>, hook_skel_tick_n<1>, hook_skel_tick_n<2>,
                                          hook_skel_tick_n<3> };

void ensure_skel_tick_hooked(uint32_t pawn)
{
    if (!pawn || s_skel_hook_count >= kMaxSkelHooks || !readable(pawn + kPawnMesh, 4)) return;
    const uint32_t mesh = vm_read32(pawn + kPawnMesh);
    if (!mesh || !readable(mesh, 4)) return;
    const uint32_t vt = vm_read32(mesh);
    if (!vt || !readable(vt + kCompTickVtableSlot, 4)) return;
    const uint32_t opd = vm_read32(vt + kCompTickVtableSlot);
    if (!opd || !readable(opd, 4)) return;
    const uint32_t fn_addr = vm_read32(opd);
    if (!fn_addr) return;
    for (int i = 0; i < s_skel_hook_count; i++)
        if (s_skel_tick_addr[i] == fn_addr) return;
    PpuFn orig = nullptr;
    for (uint64_t i = 0; i < function_table_count; i++) {
        if (function_table[i].addr == fn_addr) {
            orig = function_table[i].func;
            break;
        }
    }
    if (!orig) return;
    const int slot = s_skel_hook_count++;
    s_skel_tick_addr[slot] = fn_addr;
    s_skel_tick_orig[slot] = orig;
    ppu_register_function(fn_addr, kSkelHooks[slot]);
    fprintf(stderr, "[freecam] hooked SkeletalMeshComponent::Tick at 0x%08X (slot %d)\n", fn_addr, slot);
}

void freeze_world(bool on)
{
    if (on == s_frozen) return;
    if (on) {
        const uint32_t wi = find_world_info();
        if (!wi) {
            if (!s_freeze_warned) {
                s_freeze_warned = true;
                fprintf(stderr, "[freecam] world freeze unavailable: GWorld/WorldInfo not ready\n");
            }
            return;
        }
        s_world_info_ea = wi;
        const uint32_t flags = vm_read32(wi + kWorldInfoFlags);
        vm_write32(wi + kWorldInfoFlags, flags | kWorldInfoPlayersOnly);
        s_frozen = true;
        s_frozen_atomic.store(true, std::memory_order_relaxed);
        fprintf(stderr, "[freecam] world frozen (WorldInfo %08X bPlayersOnly=1, pawn %08X)\n", wi, s_pawn);
    } else {
        s_frozen = false;
        s_frozen_atomic.store(false, std::memory_order_relaxed);
        const uint32_t wi = find_world_info();
        const uint32_t target = wi ? wi : s_world_info_ea;
        if (target && readable(target + kWorldInfoFlags, 4)) {
            const uint32_t flags = vm_read32(target + kWorldInfoFlags);
            vm_write32(target + kWorldInfoFlags, flags & ~(kWorldInfoPlayersOnly | kWorldInfoPlayersOnlyPending));
            fprintf(stderr, "[freecam] world resumed (WorldInfo %08X bPlayersOnly=0)\n", target);
        }
        s_world_info_ea = 0;
    }
}

/* Keep bPlayersOnly set while frozen; release cleanly if the world goes away. */
void hold_world()
{
    if (!s_frozen) return;
    const uint32_t wi = find_world_info();
    if (!wi) {
        fprintf(stderr, "[freecam] world freeze released: WorldInfo is gone\n");
        s_frozen = false;
        s_frozen_atomic.store(false, std::memory_order_relaxed);
        s_world_info_ea = 0;
        return;
    }
    s_world_info_ea = wi;
    const uint32_t flags = vm_read32(wi + kWorldInfoFlags);
    if (!(flags & kWorldInfoPlayersOnly)) vm_write32(wi + kWorldInfoFlags, flags | kWorldInfoPlayersOnly);
}

bool capture(const Dod3FreeCamPov* in)
{
    for (int i = 0; i < 3; i++)
        if (!isfinite(in->location[i]) || fabsf(in->location[i]) > 1e7f) return false;
    for (int i = 0; i < 3; i++)
        if (in->rotation[i] > 0x100000 || in->rotation[i] < -0x100000) return false;
    for (int i = 0; i < 3; i++) {
        s_loc[i] = in->location[i];
        s_loc_captured[i] = s_loc[i];
        s_vel[i] = 0.0f;
    }
    s_pitch = clampf((float)in->rotation[0] / kUnitsPerDegree, -kPitchLimit, kPitchLimit);
    s_yaw = wrap_degrees((float)in->rotation[1] / kUnitsPerDegree);
    s_roll = wrap_degrees((float)in->rotation[2] / kUnitsPerDegree);
    s_pitch_captured = s_pitch;
    s_yaw_captured = s_yaw;
    s_target_pitch = s_pitch;
    s_target_yaw = s_yaw;
    s_fov = in->fov > 1.0f && in->fov < 170.0f ? in->fov : 65.0f;
    s_fov_captured = s_fov;
    /* Drain any mouse motion / wheel accumulated before toggling on. */
    int dx = 0, dy = 0;
    rsx_host_mouse_take_motion(&dx, &dy);
    rsx_host_mouse_take_wheel();
    s_have_pov = true;
    return true;
}

void reset_camera_pose()
{
    for (int i = 0; i < 3; i++) {
        s_loc[i] = s_loc_captured[i];
        s_vel[i] = 0.0f;
    }
    s_pitch = s_target_pitch = s_pitch_captured;
    s_yaw = s_target_yaw = s_yaw_captured;
    s_roll = 0.0f;
    s_fov = s_fov_captured;
}

void sync_mouse_capture()
{
    const bool want_cursor =
        any_feature_enabled() && s_active.load(std::memory_order_relaxed) &&
        s_want_cursor_unlocked.load(std::memory_order_relaxed);
    if (want_cursor == s_cursor_unlocked) return;
    s_cursor_unlocked = want_cursor;
    if (want_cursor) {
        rsx_host_mouse_capture(0);
    } else {
        rsx_host_mouse_capture(dod3_kbm_mouse_look() ? 1 : 0);
        int dx = 0, dy = 0;
        rsx_host_mouse_take_motion(&dx, &dy);
        rsx_host_mouse_take_wheel();
    }
}

bool compute_pawn_distance(float* out_dist)
{
    if (!s_pawn || !readable(s_pawn + kPawnLocation, 12)) return false;
    const float px = guest_float(s_pawn + kPawnLocation);
    const float py = guest_float(s_pawn + kPawnLocation + 4u);
    const float pz = guest_float(s_pawn + kPawnLocation + 8u) + 35.0f; /* torso/head offset */
    if (!isfinite(px) || !isfinite(py) || !isfinite(pz)) return false;
    const float dx = px - s_loc[0], dy = py - s_loc[1], dz = pz - s_loc[2];
    const float d = sqrtf(dx * dx + dy * dy + dz * dz);
    if (!isfinite(d)) return false;
    *out_dist = clampf(d, 10.0f, 15000.0f);
    return true;
}

void set_owner(Owner next)
{
    if (next == s_owner) return;
    if (next != Owner::None) {
        const bool was_inactive = (s_owner == Owner::None);
        s_owner = next;
        s_active.store(true);
        if (next == Owner::FreeCam) {
            s_want_cursor_unlocked.store(false, std::memory_order_relaxed);
            s_player_control.store(false, std::memory_order_relaxed);
        }
        sync_mouse_capture();
        publish_state();
        if (was_inactive) {
            fprintf(stderr, "[freecam] on (%s): (%.1f, %.1f, %.1f), %+.1f pitch %+.1f yaw %+.1f roll, %.1f FOV, "
                            "%.0f u/s\n",
                    next == Owner::Photomode ? "photomode" : "freecam",
                    (double)s_loc[0], (double)s_loc[1], (double)s_loc[2], (double)s_pitch, (double)s_yaw,
                    (double)s_roll, (double)s_fov, (double)s_speed);
        }
        if (next == Owner::Photomode) {
            dod3_photomode_on_camera_acquired();
        }
    } else {
        s_owner = Owner::None;
        s_ui_wheel.store(0, std::memory_order_relaxed);
        freeze_world(false);
        s_hud.store(false);
        s_want_cursor_unlocked.store(false, std::memory_order_relaxed);
        s_player_control.store(false);
        s_active.store(false);
        s_have_pov = false;
        s_wanted_freecam = false;
        s_wanted_photomode = false;
        s_pawn_dist = 0.0f;
        {
            std::lock_guard<std::mutex> lk(s_ui_cmd_mu);
            s_ui_cmd = UiCmd{};
        }
        sync_mouse_capture();
        publish_state();
        fprintf(stderr, "[freecam] off: the play camera's view again\n");
    }
}

void apply_ui_cmds(float* out_drag_dx, float* out_drag_dy)
{
    UiCmd cmd;
    {
        std::lock_guard<std::mutex> lk(s_ui_cmd_mu);
        cmd = s_ui_cmd;
        s_ui_cmd.has_fov = false;
        s_ui_cmd.has_roll = false;
        s_ui_cmd.has_speed = false;
        s_ui_cmd.has_freeze = false;
        s_ui_cmd.has_player_control = false;
        s_ui_cmd.has_hud = false;
        s_ui_cmd.req_reset_cam = false;
        s_ui_cmd.drag_dx = 0.0f;
        s_ui_cmd.drag_dy = 0.0f;
    }
    *out_drag_dx = cmd.drag_dx;
    *out_drag_dy = cmd.drag_dy;
    if (!s_active.load()) return;

    if (cmd.has_fov) s_fov = clampf(cmd.req_fov, kFovMin, kFovMax);
    if (cmd.has_roll) s_roll = wrap_degrees(cmd.req_roll);
    if (cmd.has_speed) s_speed = clampf(cmd.req_speed, kSpeedMin, kSpeedMax);
    if (cmd.has_freeze) freeze_world(cmd.req_freeze);
    if (cmd.has_player_control) {
        s_player_control.store(cmd.req_player_control, std::memory_order_relaxed);
        if (cmd.req_player_control) {
            if (s_frozen) freeze_world(false);
            dod3_photomode_on_player_control();
        }
        for (int i = 0; i < 3; i++) s_vel[i] = 0.0f;
        int dx = 0, dy = 0;
        rsx_host_mouse_take_motion(&dx, &dy);
        rsx_host_mouse_take_wheel();
    }
    if (cmd.has_hud) s_hud.store(cmd.req_hud);
    if (cmd.req_reset_cam) reset_camera_pose();
}

/* The controls that hold from frame to frame. */
void read_toggles(bool focused)
{
    const uint16_t buttons = s_pad_buttons.load(std::memory_order_relaxed);
    const bool combo = (buttons & (kPadL1 | kPadLeft)) == (kPadL1 | kPadLeft);
    const bool combo_edge = combo && !s_combo_last;
    s_combo_last = combo;

    if (s_enabled && ((focused && edge(kToggle)) || combo_edge)) {
        if (s_owner == Owner::FreeCam) {
            set_owner(Owner::None);
        } else if (s_owner == Owner::Photomode) {
            /* Cleanly close Photomode while keeping the free camera flying in place. */
            dod3_photomode_exit_to_freecam();
            set_owner(Owner::FreeCam);
        } else if (s_wanted_freecam) {
            s_wanted_freecam = false;
            fprintf(stderr, "[freecam] not on yet: no play camera's view has come by\n");
        } else {
            s_wanted_photomode = false;
            s_wanted_freecam = true;
            s_wanted_time = dod3_now_us();
        }
    } else if (!s_enabled) {
        edge(kToggle);
    }

    if (focused && edge(kHud)) {
        const bool on = !s_hud.load();
        s_hud.store(on);
        publish_state();
        fprintf(stderr, "[freecam] HUD %s\n", on ? "hidden" : "shown");
    }

    if (!s_active.load()) {
        edge(kFreeze);
        return;
    }

    if (focused && edge(kFreeze)) {
        freeze_world(!s_frozen);
        publish_state();
    }
}

/* The mouse, the pad and the keys this frame, while flying. */
void read_axes(float dt, bool focused, float drag_dx, float drag_dy)
{
    const bool cursor_ui = s_cursor_unlocked;
    if (!focused || cursor_ui) {
        /* Keep raw queue drained so nothing snaps when regaining focus or
         * closing the panel, while allowing RMB-drag orbiting when focused. */
        int dx = 0, dy = 0;
        rsx_host_mouse_take_motion(&dx, &dy);
        const int wheel = rsx_host_mouse_take_wheel();
        if (focused && cursor_ui && wheel != 0) s_ui_wheel.fetch_add(wheel, std::memory_order_relaxed);
        if (focused && (drag_dx != 0.0f || drag_dy != 0.0f)) {
            s_target_yaw = wrap_degrees(s_target_yaw + drag_dx * s_sens * kDegreesPerCount * 1.4f);
            s_target_pitch = clampf(s_target_pitch - drag_dy * s_sens * kDegreesPerCount * 1.4f, -kPitchLimit, kPitchLimit);
        }
    } else if (s_mouse_look) {
        int dx = 0, dy = 0;
        rsx_host_mouse_take_motion(&dx, &dy);
        s_target_yaw = wrap_degrees(s_target_yaw + (float)dx * s_sens * kDegreesPerCount);
        s_target_pitch = clampf(s_target_pitch - (float)dy * s_sens * kDegreesPerCount, -kPitchLimit, kPitchLimit);
    }
    const uint16_t buttons = focused ? s_pad_buttons.load(std::memory_order_relaxed) : 0;
    if (focused) {
        const float rx = (float)(s_pad_rx.load(std::memory_order_relaxed) - kStickCentre) / 127.0f;
        const float ry = (float)(s_pad_ry.load(std::memory_order_relaxed) - kStickCentre) / 127.0f;
        const float ax = fabsf(rx) > kPadDeadZone ? rx : 0.0f;
        const float ay = fabsf(ry) > kPadDeadZone ? ry : 0.0f;
        s_target_yaw = wrap_degrees(s_target_yaw + ax * kPadLookRate * dt * s_sens);
        s_target_pitch = clampf(s_target_pitch - ay * kPadLookRate * dt * s_sens, -kPitchLimit, kPitchLimit);
    }

    /* Frame-rate-independent exponential ease toward target yaw/pitch. */
    const float tau = s_smooth * 0.12f;
    const float k = tau > 0.0001f ? 1.0f - expf(-dt / tau) : 1.0f;
    s_yaw = wrap_degrees(s_yaw + wrap_degrees(s_target_yaw - s_yaw) * k);
    s_pitch = clampf(s_pitch + (s_target_pitch - s_pitch) * k, -kPitchLimit, kPitchLimit);

    const float roll = (float)(any_held(kRollRight) - any_held(kRollLeft));
    const float dpad = (float)(((buttons & (1 << 5)) ? 1 : 0) - ((buttons & (1 << 7)) ? 1 : 0));
    s_roll = wrap_degrees(s_roll + (roll + dpad) * kPadRollRate * dt);

    if (edge(kFovIn)) s_fov = clampf(s_fov - s_fov_step, kFovMin, kFovMax);
    if (edge(kFovOut)) s_fov = clampf(s_fov + s_fov_step, kFovMin, kFovMax);
    const float fov_pad = (float)(((buttons & (1 << 4)) ? 1 : 0) - ((buttons & (1 << 6)) ? 1 : 0));   /* d-pad up, down */
    if (fov_pad != 0.0f) s_fov = clampf(s_fov + fov_pad * 30.0f * dt, kFovMin, kFovMax);

    if (edge(kReset)) reset_camera_pose();
    if (focused && !cursor_ui) {
        const int wheel = rsx_host_mouse_take_wheel();
        if (wheel) s_speed = clampf(s_speed * powf(1.15f, (float)wheel), kSpeedMin, kSpeedMax);
    }

    s_pitch = clampf(s_pitch, -kPitchLimit, kPitchLimit);
    s_yaw = wrap_degrees(s_yaw);
}

void integrate(float dt, bool focused)
{
    float f[3], r[3], u[3];
    basis(s_pitch, s_yaw, s_roll, f, r, u);

    float fwd = (float)(any_held(kForward) - any_held(kBack));
    float side = (float)(any_held(kRight) - any_held(kLeft));
    float vert = (float)(any_held(kUp) - any_held(kDown));
    const uint16_t buttons = focused ? s_pad_buttons.load(std::memory_order_relaxed) : 0;
    if (focused) {
        const int lx = s_pad_lx.load(std::memory_order_relaxed), ly = s_pad_ly.load(std::memory_order_relaxed);
        const float px = (float)(lx - kStickCentre) / 127.0f, py = (float)(kStickCentre - ly) / 127.0f;
        fwd += fabsf(py) > kPadDeadZone ? py : 0.0f;
        side += fabsf(px) > kPadDeadZone ? px : 0.0f;
        vert += (float)(((buttons & (1 << 9)) ? 1 : 0) - ((buttons & (1 << 8)) ? 1 : 0));   /* R2 up, L2 down */
    }

    float move[3] = { 0.0f, 0.0f, 0.0f };
    const float up[3] = { s_world_up ? 0.0f : u[0], s_world_up ? 0.0f : u[1], s_world_up ? 1.0f : u[2] };
    for (int i = 0; i < 3; i++) move[i] = f[i] * fwd + r[i] * side + up[i] * vert;
    const float len = sqrtf(move[0] * move[0] + move[1] * move[1] + move[2] * move[2]);
    float speed = s_speed;
    if (any_held(kFast)) speed *= 4.0f;
    if (any_held(kSlow)) speed *= 0.2f;
    if (buttons & (1 << 11)) speed *= 2.0f;     /* R1 */
    if (buttons & (1 << 10)) speed *= 0.5f;     /* L1 */
    const float scale = len > 1.0f ? speed / len : speed;
    const float k = clampf(s_accel * dt, 0.0f, 1.0f);
    for (int i = 0; i < 3; i++) {
        const float want = move[i] * scale * (len < 0.001f ? 0.0f : 1.0f);
        s_vel[i] += (want - s_vel[i]) * k;
        s_loc[i] += s_vel[i] * dt;
    }
    if (!(fabsf(s_loc[0]) < 1e7f && fabsf(s_loc[1]) < 1e7f && fabsf(s_loc[2]) < 1e7f)) {   /* a stray time: home */
        s_loc[0] = s_loc[1] = s_loc[2] = 0.0f;
        s_vel[0] = s_vel[1] = s_vel[2] = 0.0f;
    }
}

void log_view(uint64_t now)
{
    if (!s_log || now < s_next_log) return;
    s_next_log = now + 500000;
    fprintf(stderr,
            "[freecam] %.1f %.1f %.1f  pitch %.1f yaw %.1f roll %.1f  fov %.1f  %.0f u/s  time %s  hud %s\n",
            (double)s_loc[0], (double)s_loc[1], (double)s_loc[2], (double)s_pitch, (double)s_yaw, (double)s_roll,
            (double)s_fov, (double)s_speed, s_frozen ? "held" : "running", s_hud.load() ? "hidden" : "shown");
}

/* Once a millisecond at most, from the pad's read and from the camera: the
 * controls are the same whichever of them comes first in the frame. */
void tick()
{
    if (s_in_tick.test_and_set(std::memory_order_acquire)) return;   /* the pad's read and the camera, together */
    struct Guard {
        ~Guard() { s_in_tick.clear(std::memory_order_release); }
    } guard;
    const uint64_t now = dod3_now_us();
    if (s_tick_time && now - s_tick_time < 1000) return;
    float dt = s_tick_time ? (float)(now - s_tick_time) / 1e6f : 0.0f;
    s_tick_time = now;
    if (dt > 0.1f) dt = 0.1f;   /* a stall is not a long fly */

    const bool focused = !dod3_kbm_present() || dod3_kbm_focused();
    s_focused_now = focused;
    float drag_dx = 0.0f, drag_dy = 0.0f;
    apply_ui_cmds(&drag_dx, &drag_dy);
    read_toggles(focused);
    dod3_photomode_tick(focused);
    /* Apply any freeze/camera UI cmds triggered during dod3_photomode_tick (e.g. auto-freeze). */
    float extra_dx = 0.0f, extra_dy = 0.0f;
    apply_ui_cmds(&extra_dx, &extra_dy);
    drag_dx += extra_dx;
    drag_dy += extra_dy;
    sync_mouse_capture();

    if (s_active.load()) {
        if (!s_player_control.load(std::memory_order_relaxed)) {
            read_axes(dt, focused, drag_dx, drag_dy);
            integrate(dt, focused);
        } else {
            int dx = 0, dy = 0;
            rsx_host_mouse_take_motion(&dx, &dy);
            const int wheel = rsx_host_mouse_take_wheel();
            if (focused && s_cursor_unlocked && wheel != 0) s_ui_wheel.fetch_add(wheel, std::memory_order_relaxed);
            if (focused && (drag_dx != 0.0f || drag_dy != 0.0f)) {
                s_target_yaw = wrap_degrees(s_target_yaw + drag_dx * s_sens * kDegreesPerCount * 1.4f);
                s_target_pitch = clampf(s_target_pitch - drag_dy * s_sens * kDegreesPerCount * 1.4f, -kPitchLimit, kPitchLimit);
                s_yaw = s_target_yaw;
                s_pitch = s_target_pitch;
            }
        }
        hold_world();
        float d = 0.0f;
        s_pawn_dist = compute_pawn_distance(&d) ? d : 0.0f;
        publish_state();
        log_view(now);
    } else if ((s_wanted_freecam || s_wanted_photomode) && now - s_wanted_time > 2000000 && !s_warned_patch) {
        s_warned_patch = true;
        fprintf(stderr, "[freecam] no view target was offered: this build's script patch has no free camera. Run "
                        "python tools/menu_patch.py --eboot=<100|101> --header=src/patches/menu_patch_data*.h with the "
                        "game beside it, and rebuild (docs/FREECAM.md). F7 still hides the HUD.\n");
    }
}

void read_config()
{
    if (const char* e = getenv("DOD3_FREECAM")) s_enabled = strcmp(e, "0") != 0;
    auto number = [](const char* name, float lo, float hi, float def) {
        const char* e = getenv(name);
        if (!e) return def;
        const double v = atof(e);
        return v >= lo && v <= hi ? (float)v : def;
    };
    s_speed = number("DOD3_FREECAM_SPEED", kSpeedMin, kSpeedMax, s_speed);
    s_sens = number("DOD3_FREECAM_SENS", 0.05f, 20.0f, s_sens);
    s_smooth = number("DOD3_FREECAM_SMOOTH", 0.0f, 0.9f, s_smooth);
    s_accel = number("DOD3_FREECAM_ACCEL", 1.0f, 60.0f, s_accel);
    s_fov_step = number("DOD3_FREECAM_FOV_STEP", 0.5f, 30.0f, s_fov_step);
    s_freeze_warned = false;
    if (const char* e = getenv("DOD3_FREECAM_MOUSE")) s_mouse_look = strcmp(e, "0") != 0;
    if (const char* e = getenv("DOD3_FREECAM_CUTSCENES")) s_cutscenes = strcmp(e, "0") != 0;
    if (const char* e = getenv("DOD3_FREECAM_WORLD_UP")) s_world_up = strcmp(e, "0") != 0;
    s_log = getenv("DOD3_FREECAM_LOG") != nullptr;
    for (int b = 0; b < kBinds; b++) {
        const char* e = getenv(kBindName[b]);
        s_nkeys[b] = dod3_kbm_keys(e && *e ? e : kBindDefaults[b], s_keys[b], 4);
    }
}

}  // namespace

void dod3_freecam_install()
{
    read_config();
    publish_state();
    if (!any_feature_enabled()) return;
#ifdef DOD3_FN_PAWN_TICK
    ppu_register_function(DOD3_A_PAWN_TICK, hook_pawn_tick);
#endif
    if (s_enabled) {
        auto bind_str = [](int b) {
            const char* e = getenv(kBindName[b]);
            return e && *e ? e : kBindDefaults[b];
        };
        fprintf(stderr, "[freecam] %s flies, %s hides the HUD, %s freezes the world (%s turns it off)\n",
                bind_str(kToggle), bind_str(kHud), bind_str(kFreeze), "DOD3_FREECAM=0");
    }
}

bool dod3_freecam_enabled() { return s_enabled; }

void dod3_freecam_pad_hle(ppu_context* ctx)
{
    const uint32_t port = (uint32_t)ctx->gpr[3], data = (uint32_t)ctx->gpr[4];
    const int rc = cellPadGetData(port, (void*)(uintptr_t)data);
    ctx->gpr[3] = (uint32_t)rc;
    if (rc < 0 || !data) return;
    const int len = (int)vm_read32(data + kPadLen);
    if (port != 0 || len < 8) return;
    const uint16_t d1 = vm_read16(data + kPadDigital1), d2 = vm_read16(data + kPadDigital2);
    s_pad_buttons.store((uint16_t)(d1 | (d2 << 8)), std::memory_order_relaxed);
    s_pad_rx.store(vm_read16(data + kPadRightX), std::memory_order_relaxed);
    s_pad_ry.store(vm_read16(data + kPadRightY), std::memory_order_relaxed);
    s_pad_lx.store(vm_read16(data + kPadLeftX), std::memory_order_relaxed);
    s_pad_ly.store(vm_read16(data + kPadLeftY), std::memory_order_relaxed);
    tick();
    if (!s_active.load() || s_player_control.load(std::memory_order_relaxed)) return;
    /* The title gets a pad with nothing held and both sticks centred: no
     * walk, no attack, no camera turn, from a pad or from the keys. */
    const int n = len < 24 ? len : 24;
    for (int i = 2; i < n; i++) {
        const uint16_t v = i >= 4 && i <= 7 ? kStickCentre : 0;
        vm_write16(data + kPadEntry + (uint32_t)i * 2, v);
    }
}

int dod3_freecam_pov(int gameplay, uint32_t pawn, const Dod3FreeCamPov* in)
{
    if (!any_feature_enabled() || !in) return 0;
    tick();
    if (pawn && pawn != s_pawn) {
        ensure_skel_tick_hooked(pawn);
        dod3_photomode_on_pawn_changed(pawn);
    }
    s_pawn = pawn;
    s_pawn_atomic.store(pawn, std::memory_order_relaxed);
    s_in_cutscene = !gameplay;
    if ((s_wanted_freecam || s_wanted_photomode) && !s_active.load()) {
        if (!gameplay && !s_cutscenes) return 0;   /* play camera only unless cutscenes are allowed */
        if (!capture(in)) {
            s_wanted_freecam = false;
            s_wanted_photomode = false;
            fprintf(stderr, "[freecam] no free camera: the view's POV is not a place (%.1f, %.1f, %.1f, FOV %.1f)\n",
                    (double)in->location[0], (double)in->location[1], (double)in->location[2], (double)in->fov);
            return 0;
        }
        const Owner next = s_wanted_photomode ? Owner::Photomode : Owner::FreeCam;
        s_wanted_freecam = false;
        s_wanted_photomode = false;
        set_owner(next);
    }
    if (!s_active.load()) return 0;
    return 1;
}

int dod3_freecam_loc(int axis)
{
    if (axis < 0 || axis > 2) return 0;
    uint32_t bits;
    memcpy(&bits, &s_loc[axis], 4);
    return (int)bits;
}

int dod3_freecam_rot(int axis)
{
    switch (axis) {
    case 0: return angle_to_units(s_pitch);
    case 1: return angle_to_units(s_yaw);
    case 2: return angle_to_units(s_roll);
    }
    return 0;
}

int dod3_freecam_fov_bits()
{
    uint32_t bits;
    memcpy(&bits, &s_fov, 4);
    return (int)bits;
}

bool dod3_freecam_active() { return any_feature_enabled() && s_active.load(); }
bool dod3_freecam_frozen() { return any_feature_enabled() && s_frozen_atomic.load(std::memory_order_relaxed); }
bool dod3_freecam_player_control()
{
    return any_feature_enabled() && s_active.load() && s_player_control.load(std::memory_order_relaxed);
}
bool dod3_freecam_hud_hidden() { return any_feature_enabled() && s_hud.load(); }

bool dod3_freecam_get_state(Dod3FreeCamState* out)
{
    if (!any_feature_enabled() || !out) return false;
    std::lock_guard<std::mutex> lk(s_state_mu);
    *out = s_state;
    return true;
}

uint32_t dod3_freecam_current_pawn() { return s_pawn_atomic.load(std::memory_order_relaxed); }
uint16_t dod3_freecam_pad_buttons() { return s_pad_buttons.load(std::memory_order_relaxed); }

void dod3_freecam_request_photomode(bool on)
{
    if (on) {
        if (s_owner == Owner::Photomode) return;
        if (s_owner == Owner::FreeCam) {
            /* Seamlessly transfer the already-flying camera to Photomode without snapping POV. */
            set_owner(Owner::Photomode);
        } else if (s_wanted_photomode) {
            s_wanted_photomode = false;
            fprintf(stderr, "[photomode] not on yet: no play camera's view has come by\n");
        } else {
            s_wanted_freecam = false;
            s_wanted_photomode = true;
            s_wanted_time = dod3_now_us();
        }
    } else {
        s_wanted_photomode = false;
        if (s_owner == Owner::Photomode) {
            set_owner(Owner::None);
        }
    }
}

void dod3_freecam_set_cursor_unlocked(bool unlocked)
{
    s_want_cursor_unlocked.store(unlocked, std::memory_order_relaxed);
}

void dod3_freecam_set_camera_params(float fov, float roll, float speed)
{
    std::lock_guard<std::mutex> lk(s_ui_cmd_mu);
    s_ui_cmd.has_fov = true;
    s_ui_cmd.req_fov = fov;
    s_ui_cmd.has_roll = true;
    s_ui_cmd.req_roll = roll;
    s_ui_cmd.has_speed = true;
    s_ui_cmd.req_speed = speed;
}

void dod3_freecam_set_frozen(bool frozen)
{
    std::lock_guard<std::mutex> lk(s_ui_cmd_mu);
    s_ui_cmd.has_freeze = true;
    s_ui_cmd.req_freeze = frozen;
}

void dod3_freecam_set_player_control(bool on)
{
    std::lock_guard<std::mutex> lk(s_ui_cmd_mu);
    s_ui_cmd.has_player_control = true;
    s_ui_cmd.req_player_control = on;
}

void dod3_freecam_set_hud_hidden(bool hidden)
{
    std::lock_guard<std::mutex> lk(s_ui_cmd_mu);
    s_ui_cmd.has_hud = true;
    s_ui_cmd.req_hud = hidden;
}

void dod3_freecam_reset_camera()
{
    std::lock_guard<std::mutex> lk(s_ui_cmd_mu);
    s_ui_cmd.req_reset_cam = true;
}

void dod3_freecam_add_drag_look(float dx_px, float dy_px)
{
    std::lock_guard<std::mutex> lk(s_ui_cmd_mu);
    s_ui_cmd.drag_dx += dx_px;
    s_ui_cmd.drag_dy += dy_px;
}

int dod3_freecam_take_ui_wheel() { return s_ui_wheel.exchange(0, std::memory_order_relaxed); }
