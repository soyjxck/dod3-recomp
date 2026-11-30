/*
 * The free camera (photomode).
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
 * The first frame the port has the view it keeps the POV it was handed
 * (Dod3FreeCamPov), so nothing snaps: the hand, the keys and the sticks fly
 * it from there. The pad is read in front of the title (src/kernel/hle.cpp
 * registers dod3_freecam_pad_hle in place of cellPadGetData): its buttons
 * and sticks are the free camera's controls, and while it has the view the
 * title is handed a neutral pad instead, so no walk, attack or camera turn
 * reaches the game -- and a real pad is held as surely as the keyboard is
 * (src/input/kbm.cpp keeps its own keys back, src/input/camera.cpp its
 * mouse). The mouse turns the view directly, raw input, as it does the play
 * camera's (src/input/camera.cpp has the measurement it is modelled on).
 *
 * The controls, each a dod3.ini key and its environment variable:
 *
 *   DOD3_FREECAM_KEY=F5         flies, and F5 again puts the camera back
 *   DOD3_FREECAM_FREEZE_KEY=F6  holds the world (DOD3_FREECAM_FREEZE, the
 *                               world's slow-motion value while it is held:
 *                               0.0001, near enough a stop for a picture)
 *   DOD3_FREECAM_HUD_KEY=F7     hides the HUD
 *   DOD3_FREECAM_RESET_KEY=R    the roll back to level, the FOV as captured
 *   DOD3_FREECAM_FORWARD=W  DOD3_FREECAM_BACK=S  DOD3_FREECAM_LEFT=A  DOD3_FREECAM_RIGHT=D
 *   DOD3_FREECAM_UP=E Space  DOD3_FREECAM_DOWN=Q C  (along the view's own up,
 *                               unless DOD3_FREECAM_WORLD_UP=1)
 *   DOD3_FREECAM_ROLL_LEFT=Z  DOD3_FREECAM_ROLL_RIGHT=X
 *   DOD3_FREECAM_FAST=LShift (x4)  DOD3_FREECAM_SLOW=LCtrl (x0.2)
 *   DOD3_FREECAM_FOV_IN=Minus  DOD3_FREECAM_FOV_OUT=Equals (DOD3_FREECAM_FOV_STEP=2)
 *
 * The wheel changes the fly speed (15% a notch; DOD3_FREECAM_SPEED=600 units
 * a second to start, 5 to 40000). A pad flies it too, whichever the last
 * frame had: left stick forward and across, right stick the view, L2 and R2
 * down and up, L1 and R1 slower and faster, the d-pad the roll (across) and
 * the FOV (up and down), and L3+R3 flies, or puts back.
 *
 *   DOD3_FREECAM=0             no free camera (its pad read is not taken)
 *   DOD3_FREECAM_SPEED=600     units a second (5 to 40000)
 *   DOD3_FREECAM_SENS=1        how far the mouse turns it (0.08 degrees a
 *                              count, as the play camera's 0.05 is)
 *   DOD3_FREECAM_SMOOTH=0.35   0 turns it as the hand moves, 0.9 trails it
 *   DOD3_FREECAM_ACCEL=14      how quickly the fly speed is reached, 1/s
 *   DOD3_FREECAM_FOV_STEP=2    degrees a press of the FOV keys
 *   DOD3_FREECAM_MOUSE=0       no mouse look
 *   DOD3_FREECAM_LOG=1         a line a half second with the view, and every
 *                              change of state
 *
 * Drakengard 3's own camera settings do not apply to it, and neither does
 * the title's pitch limit: the free camera looks straight up and down
 * (89 degrees) and rolls a full turn. The field of view is the one the play
 * camera had when it took over, until the FOV keys say otherwise.
 *
 * The world is held through USqex03GameSlomo::m_fWorldSlomoValue, which the
 * pawn's frame move divides by (src/patches/camera_push.cpp reads the same
 * field): a small value rather than 0, so nothing divides by it to an
 * infinity and the frame's own timing stays finite. The camera is not held
 * with it: the engine updates the view from the frame's real time.
 *
 * A build whose SQEX03GAME.XXX patch predates the free camera (the data in
 * src/patches/menu_patch_data*.h is generated, and tools/menu_patch.py must
 * be run with the game beside it to make it again) never calls the port with
 * the POV. The keys still work -- F7 hides the HUD, which needs nothing of
 * the script -- and F5 says so in the log rather than doing nothing.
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
const uint32_t kPadLen = 0, kPadEntry = 4;
const uint32_t kPadDigital1 = kPadEntry + 2 * 2, kPadDigital2 = kPadEntry + 3 * 2;
const uint32_t kPadRightX = kPadEntry + 4 * 2, kPadRightY = kPadEntry + 5 * 2;
const uint32_t kPadLeftX = kPadEntry + 6 * 2, kPadLeftY = kPadEntry + 7 * 2;
const uint16_t kPadLeft = 1 << 7, kPadL1 = 1 << 10, kPadTriangle = 1 << 12;
const uint16_t kStickCentre = 128;

/* UE3's native world freeze (AWorldInfo::bPlayersOnly / bPlayersOnlyPending):
 * GWorld -> PersistentLevel (+0x50) -> Actors.Data (+0x3C) -> Actors[0]
 * (AWorldInfo*). Verified from UWorld::GetWorldInfo (func_005E54E8) and
 * UWorld::Tick (func_0041FB90) on 1.01. Setting bPlayersOnly freezes all
 * world actors, AI, animations, physics, and cutscenes while PlayerController
 * and Camera continue ticking at full speed with normal DeltaTime. */
const uint32_t kWorldPersistentLevel = 0x50;
const uint32_t kLevelActorsData = 0x3C;
const uint32_t kWorldInfoFlags = 0x330;
const uint32_t kWorldInfoPlayersOnly = 0x00400000u;        /* PPC bit 9 */
const uint32_t kWorldInfoPlayersOnlyPending = 0x00200000u; /* PPC bit 10 */
const uint32_t kPawnMesh = 0x384;                          /* APawn::Mesh (USkeletalMeshComponent*) */
const uint32_t kPawnLocation = 0x54;                       /* AActor::Location (FVector) */
const uint32_t kCompTickVtableSlot = 0x13C;                /* UActorComponent::Tick (func_002CDCD0) */

const float kRadian = 3.14159265358979f / 180.0f;
const float kUnitsPerDegree = 65536.0f / 360.0f;
const float kDegreesPerCount = 0.08f;   /* at DOD3_FREECAM_SENS 1 */
const float kPadLookRate = 220.0f;      /* degrees a second, full stick */
const float kPadRollRate = 90.0f;
const float kSpeedMin = 5.0f, kSpeedMax = 40000.0f;
const float kFovMin = 20.0f, kFovMax = 140.0f;
const float kPitchLimit = 89.0f;
const float kPadDeadZone = 0.12f;

enum Bind {
    kToggle,
    kFreeze,
    kHud,
    kReset,
    kMenu,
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
    "DOD3_FREECAM_MENU_KEY",   "DOD3_FREECAM_FORWARD",    "DOD3_FREECAM_BACK",       "DOD3_FREECAM_LEFT",
    "DOD3_FREECAM_RIGHT",      "DOD3_FREECAM_UP",         "DOD3_FREECAM_DOWN",       "DOD3_FREECAM_ROLL_LEFT",
    "DOD3_FREECAM_ROLL_RIGHT", "DOD3_FREECAM_FAST",       "DOD3_FREECAM_SLOW",       "DOD3_FREECAM_FOV_IN",
    "DOD3_FREECAM_FOV_OUT",
};
const char* const kBindDefaults[kBinds] = {
    "F5", "F6", "F7", "R", "Tab", "W", "S", "A", "D", "E Space", "Q C", "Z", "X", "LShift", "LCtrl", "Minus",
    "Equals",
};

bool s_enabled = true;
std::atomic<bool> s_active{ false };    /* flying: the POV is the port's */
std::atomic<bool> s_hud{ false };       /* the HUD hidden */
std::atomic<bool> s_panel_open{ false };
std::atomic<bool> s_player_control{ false }; /* pass pad/keyboard through to the game */
bool s_cursor_unlocked = false;
bool s_wanted;                          /* F5 pressed, waiting for the play camera's view */
bool s_have_pov;
bool s_frozen;
bool s_mouse_look = true;
bool s_cutscenes = true;
bool s_overlay = true;
bool s_auto_freeze = true;
bool s_in_cutscene;
bool s_world_up;
bool s_log;

float s_speed = 600.0f;
float s_sens = 1.0f;
float s_smooth = 0.35f;
float s_accel = 14.0f;
float s_fov_step = 2.0f;
float s_freeze_value = 0.0001f;

/* The view, once captured. */
float s_loc[3], s_loc_captured[3];
float s_pitch, s_yaw, s_roll;   /* degrees */
float s_pitch_captured, s_yaw_captured;
float s_target_pitch, s_target_yaw;
float s_fov, s_fov_captured;
float s_vel[3];
float s_pawn_dist;

std::mutex s_status_mu;
Dod3FreeCamStatus s_status{};

std::mutex s_postfx_mu;
Dod3PhotoPostFx s_postfx{};
Dod3PhotoSceneSnapshot s_scene_snap{};
int s_lut_dirty_frames;

struct UiCmd {
    bool has_panel = false, req_panel = false;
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

bool readable(uint32_t a, uint32_t n);
float guest_float(uint32_t ea);

void publish_status()
{
    bool postfx_disabled = false;
#ifdef DOD3_FN_UBER_CREATE_PROXY
    if (readable(DOD3_A_SYSTEM_SETTINGS_DATA + 0x03Cu, 4))
        postfx_disabled = (vm_read32(DOD3_A_SYSTEM_SETTINGS_DATA + 0x03Cu) == 0);
#endif
    std::lock_guard<std::mutex> lk(s_status_mu);
    s_status.active = s_enabled && s_active.load(std::memory_order_relaxed);
    s_status.frozen = s_frozen;
    s_status.player_control = s_status.active && s_player_control.load(std::memory_order_relaxed);
    s_status.hud_hidden = s_hud.load(std::memory_order_relaxed);
    s_status.cutscene = s_in_cutscene;
    s_status.overlay_enabled = s_overlay;
    s_status.panel_open = s_status.active && s_panel_open.load(std::memory_order_relaxed);
#ifdef DOD3_FN_UBER_CREATE_PROXY
    s_status.postfx_supported = true;
#else
    s_status.postfx_supported = false;
#endif
    s_status.postfx_globally_disabled = postfx_disabled;
    s_status.pawn_distance = s_pawn_dist;
    s_status.loc[0] = s_loc[0];
    s_status.loc[1] = s_loc[1];
    s_status.loc[2] = s_loc[2];
    s_status.pitch = s_pitch;
    s_status.yaw = s_yaw;
    s_status.roll = s_roll;
    s_status.fov = s_fov;
    s_status.speed = s_speed;
}

/* The pad, as the last read gave it: the free camera's own controls while it
 * flies, and the toggle's L3+R3 whether it does or not. Written from the
 * pad's thread, read here. */
std::atomic<uint16_t> s_pad_buttons{ 0 };
std::atomic<int> s_pad_lx{ kStickCentre }, s_pad_ly{ kStickCentre }, s_pad_rx{ kStickCentre },
    s_pad_ry{ kStickCentre };
bool s_combo_last;
bool s_tri_last;

/* The AWorldInfo* currently held frozen (bPlayersOnly). */
uint32_t s_world_info_ea;
bool s_freeze_warned;

/* The keys, the edge each one is read as, and whether it was down last. */
int s_keys[kBinds][4];
int s_nkeys[kBinds];
bool s_held[kBinds];

uint64_t s_tick_time;    /* dod3_now_us of the last tick */
uint64_t s_wanted_time;
uint64_t s_next_log;
uint32_t s_pawn;         /* the view's pawn, as the last call had it */
std::atomic_flag s_in_tick = ATOMIC_FLAG_INIT;
bool s_warned_patch;
bool s_pawn_warned;
bool s_focused_now = true;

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
void set_guest_float(uint32_t ea, float f)
{
    uint32_t w;
    memcpy(&w, &f, 4);
    vm_write32(ea, w);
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

#ifdef DOD3_FN_PAWN_TICK
/* Intercept APawn::Tick (vtable +0x194) while frozen: returning 0 makes
 * TickActors (func_01125130) skip both Tick() and TickComponents(), freezing
 * Zero/Mikhail mid-air without touching CustomTimeDilation. */
void hook_pawn_tick(ppu_context* ctx)
{
    const uint32_t actor = (uint32_t)ctx->gpr[3];
    if (s_frozen && actor && actor == s_pawn) {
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
 * the exact sub-frame instead of letting the current clip finish playing. */
using PpuFn = void (*)(ppu_context*);
constexpr int kMaxSkelHooks = 4;
uint32_t s_skel_tick_addr[kMaxSkelHooks];
PpuFn s_skel_tick_orig[kMaxSkelHooks];
int s_skel_hook_count;

template <int N>
void hook_skel_tick_n(ppu_context* ctx)
{
    if (s_frozen) return;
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
        fprintf(stderr, "[freecam] world frozen (WorldInfo %08X bPlayersOnly=1, pawn %08X)\n", wi, s_pawn);
    } else {
        s_frozen = false;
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
        s_enabled && s_active.load(std::memory_order_relaxed) && s_panel_open.load(std::memory_order_relaxed);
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

void set_active(bool on)
{
    if (on == s_active.load()) return;
    if (on) {
        s_panel_open.store(s_overlay);
        s_active.store(true);
        if (s_auto_freeze) freeze_world(true);
        sync_mouse_capture();
        publish_status();
        fprintf(stderr, "[freecam] on: the view at (%.1f, %.1f, %.1f), %+.1f pitch %+.1f yaw %+.1f roll, %.1f FOV, "
                        "%.0f units a second\n",
                (double)s_loc[0], (double)s_loc[1], (double)s_loc[2], (double)s_pitch, (double)s_yaw, (double)s_roll,
                (double)s_fov, (double)s_speed);
    } else {
        freeze_world(false);
        s_hud.store(false);
        s_panel_open.store(false);
        s_player_control.store(false);
        s_active.store(false);
        s_have_pov = false;
        s_wanted = false;
        s_pawn_dist = 0.0f;
        {
            std::lock_guard<std::mutex> lk(s_postfx_mu);
            if (s_postfx.color_override) s_lut_dirty_frames = 4;
            s_postfx = Dod3PhotoPostFx{};
            s_scene_snap = Dod3PhotoSceneSnapshot{};
        }
        {
            std::lock_guard<std::mutex> lk(s_ui_cmd_mu);
            s_ui_cmd = UiCmd{};
        }
        sync_mouse_capture();
        publish_status();
        fprintf(stderr, "[freecam] off: the play camera's view again\n");
    }
}

void apply_ui_cmds(float* out_drag_dx, float* out_drag_dy)
{
    UiCmd cmd;
    {
        std::lock_guard<std::mutex> lk(s_ui_cmd_mu);
        cmd = s_ui_cmd;
        s_ui_cmd.has_panel = false;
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

    if (cmd.has_panel) s_panel_open.store(cmd.req_panel);
    if (cmd.has_fov) s_fov = clampf(cmd.req_fov, kFovMin, kFovMax);
    if (cmd.has_roll) s_roll = wrap_degrees(cmd.req_roll);
    if (cmd.has_speed) s_speed = clampf(cmd.req_speed, kSpeedMin, kSpeedMax);
    if (cmd.has_freeze) freeze_world(cmd.req_freeze);
    if (cmd.has_player_control) {
        s_player_control.store(cmd.req_player_control, std::memory_order_relaxed);
        if (cmd.req_player_control && s_frozen) freeze_world(false);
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

    const bool tri = (buttons & kPadTriangle) != 0;
    const bool tri_edge = tri && !s_tri_last;
    s_tri_last = tri;

    if ((focused && edge(kToggle)) || combo_edge) {
        if (s_active.load()) {
            set_active(false);
        } else if (s_wanted) {
            s_wanted = false;
            fprintf(stderr, "[freecam] not on yet: no play camera's view has come by\n");
        } else {
            s_wanted = true;
            s_wanted_time = dod3_now_us();
        }
    }
    if (!s_active.load()) {
        if (focused && edge(kHud)) {
            const bool on = !s_hud.load();
            s_hud.store(on);
            publish_status();
            fprintf(stderr, "[freecam] HUD %s\n", on ? "hidden" : "shown");
        }
        return;
    }
    if (focused && edge(kFreeze)) {
        freeze_world(!s_frozen);
        publish_status();
    }
    if (focused && edge(kHud)) {
        const bool on = !s_hud.load();
        s_hud.store(on);
        publish_status();
        fprintf(stderr, "[freecam] HUD %s\n", on ? "hidden" : "shown");
    }
    if ((focused && edge(kMenu)) || tri_edge) {
        const bool open = !s_panel_open.load();
        s_panel_open.store(open);
        sync_mouse_capture();
        publish_status();
        fprintf(stderr, "[freecam] photomode panel %s\n", open ? "open" : "closed");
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
        rsx_host_mouse_take_wheel();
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
    sync_mouse_capture();
    if (s_active.load()) {
        if (!s_player_control.load(std::memory_order_relaxed)) {
            read_axes(dt, focused, drag_dx, drag_dy);
            integrate(dt, focused);
        } else {
            int dx = 0, dy = 0;
            rsx_host_mouse_take_motion(&dx, &dy);
            rsx_host_mouse_take_wheel();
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
        if (s_pawn_dist > 0.0f) {
            std::lock_guard<std::mutex> lk(s_postfx_mu);
            if (s_postfx.dof_mode == 2 && s_postfx.dof_auto_focus)
                s_postfx.dof_focus_dist = s_pawn_dist;
        }
        publish_status();
        log_view(now);
    } else if (s_wanted && now - s_wanted_time > 2000000 && !s_warned_patch) {
        s_warned_patch = true;
        fprintf(stderr, "[freecam] no view target was offered: this build's script patch has no free camera. Run "
                        "python tools/menu_patch.py --eboot=<100|101> --header=src/patches/menu_patch_data*.h with the "
                        "game beside it, and rebuild (docs/FREECAM.md). F7 still hides the HUD.\n");
    }
}

void read_config()
{
    if (const char* e = getenv("DOD3_FREECAM")) s_enabled = strcmp(e, "0") != 0;
    if (!s_enabled) return;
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
    if (const char* e = getenv("DOD3_FREECAM_OVERLAY")) s_overlay = strcmp(e, "0") != 0;
    if (const char* e = getenv("DOD3_FREECAM_AUTO_FREEZE")) s_auto_freeze = strcmp(e, "0") != 0;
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
    publish_status();
    if (!s_enabled) return;
#ifdef DOD3_FN_PAWN_TICK
    ppu_register_function(DOD3_A_PAWN_TICK, hook_pawn_tick);
#endif
    auto bind_str = [](int b) {
        const char* e = getenv(kBindName[b]);
        return e && *e ? e : kBindDefaults[b];
    };
    fprintf(stderr, "[freecam] %s flies, %s holds the world, %s the HUD, %s Photomode (%s turns it off)\n",
            bind_str(kToggle), bind_str(kFreeze), bind_str(kHud), bind_str(kMenu), "DOD3_FREECAM=0");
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
    if (!s_enabled || !in) return 0;
    tick();
    if (pawn && pawn != s_pawn) ensure_skel_tick_hooked(pawn);
    s_pawn = pawn;
    s_in_cutscene = !gameplay;
    if (s_wanted && !s_active.load()) {
        if (!gameplay && !s_cutscenes) return 0;   /* play camera only unless cutscenes are allowed */
        if (!capture(in)) {
            s_wanted = false;
            fprintf(stderr, "[freecam] no free camera: the view's POV is not a place (%.1f, %.1f, %.1f, FOV %.1f)\n",
                    (double)in->location[0], (double)in->location[1], (double)in->location[2], (double)in->fov);
            return 0;
        }
        s_wanted = false;
        set_active(true);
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

bool dod3_freecam_active() { return s_enabled && s_active.load(); }
bool dod3_freecam_player_control() { return s_enabled && s_active.load() && s_player_control.load(std::memory_order_relaxed); }
bool dod3_freecam_hud_hidden() { return s_enabled && s_hud.load(); }

bool dod3_freecam_status(Dod3FreeCamStatus* out)
{
    if (!s_enabled || !out) return false;
    std::lock_guard<std::mutex> lk(s_status_mu);
    *out = s_status;
    return true;
}

void dod3_freecam_get_postfx(Dod3PhotoPostFx* out)
{
    if (!out) return;
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    *out = s_postfx;
}

void dod3_freecam_set_postfx(const Dod3PhotoPostFx& in)
{
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    if (s_postfx.color_override && !in.color_override) s_lut_dirty_frames = 4;
    s_postfx = in;
    if (s_postfx.color_override) s_lut_dirty_frames = 4;
}

void dod3_freecam_reset_postfx()
{
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    if (s_postfx.color_override) s_lut_dirty_frames = 4;
    s_postfx = Dod3PhotoPostFx{};
}

void dod3_freecam_apply_preset(int preset_id)
{
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    const bool was_color = s_postfx.color_override;
    const int keep_grid = s_postfx.grid_mode;
    const int keep_letterbox = s_postfx.letterbox_mode;
    const bool keep_blood = s_postfx.hide_blood;
    const bool keep_logo_enabled = s_postfx.logo_enabled;
    const float keep_logo_x = s_postfx.logo_x;
    const float keep_logo_y = s_postfx.logo_y;
    const float keep_logo_scale = s_postfx.logo_scale;
    const float keep_logo_rotation = s_postfx.logo_rotation;
    const float keep_logo_opacity = s_postfx.logo_opacity;
    const int keep_logo_preset = s_postfx.logo_preset;

    Dod3PhotoPostFx p{};
    p.grid_mode = keep_grid;
    p.letterbox_mode = keep_letterbox;
    p.hide_blood = keep_blood;
    p.logo_enabled = keep_logo_enabled;
    p.logo_x = keep_logo_x;
    p.logo_y = keep_logo_y;
    p.logo_scale = keep_logo_scale;
    p.logo_rotation = keep_logo_rotation;
    p.logo_opacity = keep_logo_opacity;
    p.logo_preset = keep_logo_preset;

    switch (preset_id) {
    case 0:   /* Game Default */
        p.active_preset = 0;
        break;
    case 1:   /* Clean */
        p.active_preset = 1;
        p.dof_mode = 1;
        p.bloom_mode = 0;
        p.motion_blur_mode = 1;
        p.color_override = true;
        p.lut_strength = 0.0f;
        p.exposure_ev = 0.05f;
        p.contrast = 1.05f;
        p.saturation = 1.05f;
        break;
    case 2:   /* Portrait */
        p.active_preset = 2;
        p.dof_mode = 2;
        p.dof_auto_focus = true;
        p.dof_focus_dist = 300.0f;
        p.dof_inner_radius = 90.0f;
        p.dof_blur_kernel = 18.0f;
        p.dof_near_blur = 0.65f;
        p.dof_far_blur = 0.90f;
        p.dof_falloff = 2.2f;
        p.bloom_mode = 2;
        p.bloom_scale = 1.15f;
        p.bloom_threshold = 1.0f;
        p.bloom_kernel = 18.0f;
        p.motion_blur_mode = 1;
        p.color_override = true;
        p.lut_strength = 0.65f;
        p.exposure_ev = 0.08f;
        p.contrast = 1.08f;
        p.shadow_lift = 0.01f;
        p.saturation = 1.08f;
        p.temperature = 0.10f;
        break;
    case 3:   /* Noir */
        p.active_preset = 3;
        p.dof_mode = 0;
        p.bloom_mode = 2;
        p.bloom_scale = 1.35f;
        p.bloom_threshold = 0.85f;
        p.bloom_kernel = 22.0f;
        p.motion_blur_mode = 1;
        p.color_override = true;
        p.lut_strength = 0.0f;
        p.exposure_ev = -0.05f;
        p.contrast = 1.32f;
        p.shadow_lift = -0.04f;
        p.saturation = 0.0f;
        break;
    case 4:   /* Dreamy */
        p.active_preset = 4;
        p.dof_mode = 2;
        p.dof_auto_focus = true;
        p.dof_focus_dist = 320.0f;
        p.dof_inner_radius = 120.0f;
        p.dof_blur_kernel = 22.0f;
        p.dof_near_blur = 0.70f;
        p.dof_far_blur = 0.85f;
        p.dof_falloff = 1.5f;
        p.bloom_mode = 2;
        p.bloom_scale = 2.20f;
        p.bloom_threshold = 0.65f;
        p.bloom_kernel = 32.0f;
        p.bloom_tint[0] = 1.0f;
        p.bloom_tint[1] = 0.94f;
        p.bloom_tint[2] = 0.96f;
        p.motion_blur_mode = 1;
        p.color_override = true;
        p.lut_strength = 0.50f;
        p.exposure_ev = 0.15f;
        p.contrast = 0.92f;
        p.shadow_lift = 0.04f;
        p.saturation = 0.92f;
        p.temperature = 0.18f;
        p.tint = 0.12f;
        break;
    case 5:   /* Vibrant */
        p.active_preset = 5;
        p.dof_mode = 0;
        p.bloom_mode = 2;
        p.bloom_scale = 1.25f;
        p.bloom_threshold = 0.95f;
        p.bloom_kernel = 20.0f;
        p.motion_blur_mode = 1;
        p.color_override = true;
        p.lut_strength = 0.25f;
        p.exposure_ev = 0.05f;
        p.contrast = 1.14f;
        p.shadow_lift = -0.015f;
        p.saturation = 1.45f;
        p.temperature = 0.08f;
        p.tint = -0.04f;
        break;
    default:
        p.active_preset = 0;
        break;
    }

    if (was_color && !p.color_override) s_lut_dirty_frames = 4;
    if (p.color_override) s_lut_dirty_frames = 4;
    s_postfx = p;
}

void dod3_freecam_apply_logo_preset(int preset_id)
{
    struct LogoPreset {
        float x, y, scale, rotation;
    };
    static constexpr LogoPreset kLogoPresets[9] = {
        { 0.16f, 0.14f, 0.52f,   0.0f }, /* 0: Top Left */
        { 0.50f, 0.17f, 0.78f,   0.0f }, /* 1: Top Center */
        { 0.84f, 0.14f, 0.52f,   0.0f }, /* 2: Top Right */
        { 0.16f, 0.86f, 0.52f,   0.0f }, /* 3: Bottom Left */
        { 0.50f, 0.83f, 0.78f,   0.0f }, /* 4: Bottom Center */
        { 0.84f, 0.86f, 0.52f,   0.0f }, /* 5: Bottom Right */
        { 0.50f, 0.50f, 1.15f,   0.0f }, /* 6: Center Hero */
        { 0.20f, 0.80f, 0.65f, -12.0f }, /* 7: Tilted Left */
        { 0.09f, 0.50f, 0.68f, -90.0f }, /* 8: Vertical Edge */
    };
    if (preset_id < 0 || preset_id >= 9) return;
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    const LogoPreset& lp = kLogoPresets[preset_id];
    s_postfx.logo_enabled = true;
    s_postfx.logo_x = lp.x;
    s_postfx.logo_y = lp.y;
    s_postfx.logo_scale = lp.scale;
    s_postfx.logo_rotation = lp.rotation;
    s_postfx.logo_preset = preset_id;
}

bool dod3_freecam_scene_snapshot(Dod3PhotoSceneSnapshot* out)
{
    if (!out) return false;
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    *out = s_scene_snap;
    return s_scene_snap.valid;
}

void dod3_freecam_set_panel_open(bool open)
{
    std::lock_guard<std::mutex> lk(s_ui_cmd_mu);
    s_ui_cmd.has_panel = true;
    s_ui_cmd.req_panel = open;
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

bool dod3_freecam_focus_character(float* out_dist)
{
    float d = 0.0f;
    {
        std::lock_guard<std::mutex> lk(s_status_mu);
        d = s_status.pawn_distance;
    }
    if (d <= 0.0f) return false;
    {
        std::lock_guard<std::mutex> lk(s_postfx_mu);
        s_postfx.dof_focus_dist = d;
    }
    if (out_dist) *out_dist = d;
    return true;
}

bool dod3_freecam_hide_blood()
{
    if (!s_enabled || !s_active.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lk(s_postfx_mu);
    return s_postfx.hide_blood;
}

void dod3_freecam_apply_postfx(ppu_context* ctx, uint32_t proxy, bool is_uber)
{
#ifdef DOD3_FN_UBER_CREATE_PROXY
    if (!proxy || !readable(proxy, is_uber ? 0x124u : 0x70u)) return;

    const bool active = s_enabled && s_active.load(std::memory_order_relaxed);
    if (!active) {
        (void)ctx;
        if (is_uber) {
            bool need_rebuild = false;
            {
                std::lock_guard<std::mutex> lk(s_postfx_mu);
                if (s_lut_dirty_frames > 0) {
                    s_lut_dirty_frames--;
                    need_rebuild = true;
                }
            }
            if (need_rebuild) {
                const uint32_t flags = vm_read32(proxy + DOD3_O_UBER_PROXY_LUT_CHANGED);
                vm_write32(proxy + DOD3_O_UBER_PROXY_LUT_CHANGED, flags | 0x80000000u);
            }
        }
        return;
    }

    /* Capture live game post-process defaults before overriding. */
    Dod3PhotoSceneSnapshot snap{};
    snap.valid = true;
    snap.dof_falloff = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_FALLOFF), 0.25f, 8.0f);
    snap.dof_blur_kernel = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLUR_KERNEL), 0.5f, 32.0f);
    snap.dof_near_blur = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLUR_NEAR), 0.0f, 1.0f);
    snap.dof_far_blur = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLUR_FAR), 0.0f, 1.0f);
    snap.dof_inner_radius = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_FOCUS_RADIUS), 0.0f, 4000.0f);
    const float raw_fd = guest_float(proxy + DOD3_O_DOF_PROXY_FOCUS_DIST);
    snap.dof_focus_dist = (isfinite(raw_fd) && raw_fd >= 10.0f && raw_fd <= 15000.0f) ? raw_fd : 350.0f;
    snap.bloom_scale = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_SCALE), 0.0f, 4.0f);
    snap.bloom_threshold = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_THRESH), 0.0f, 4.0f);
    snap.bloom_kernel = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_KERNEL), 1.0f, 64.0f);
    for (int i = 0; i < 3; i++)
        snap.bloom_tint[i] = clampf(guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_TINT + (uint32_t)i * 4u), 0.0f, 1.0f);

    Dod3PhotoPostFx cfg{};
    bool rebuild_lut_restoring = false;
    {
        std::lock_guard<std::mutex> lk(s_postfx_mu);
        s_scene_snap = snap;
        cfg = s_postfx;
        if (is_uber && !cfg.color_override && s_lut_dirty_frames > 0) {
            s_lut_dirty_frames--;
            rebuild_lut_restoring = true;
        }
    }

    /* Depth of Field */
    if (cfg.dof_mode == 1) {
        vm_write32(proxy + DOD3_O_DOF_PROXY_BLUR_NEAR, 0u);
        vm_write32(proxy + DOD3_O_DOF_PROXY_BLUR_MIN, 0u);
        vm_write32(proxy + DOD3_O_DOF_PROXY_BLUR_FAR, 0u);
    } else if (cfg.dof_mode == 2) {
        vm_write8(proxy + DOD3_O_DOF_PROXY_FOCUS_TYPE, 0); /* FOCUS_Distance */
        set_guest_float(proxy + DOD3_O_DOF_PROXY_FOCUS_DIST, clampf(cfg.dof_focus_dist, 1.0f, 50000.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_FOCUS_RADIUS, clampf(cfg.dof_inner_radius, 0.0f, 10000.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLUR_KERNEL, clampf(cfg.dof_blur_kernel, 0.5f, 32.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLUR_NEAR, clampf(cfg.dof_near_blur, 0.0f, 1.0f));
        vm_write32(proxy + DOD3_O_DOF_PROXY_BLUR_MIN, 0u);
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLUR_FAR, clampf(cfg.dof_far_blur, 0.0f, 1.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_FALLOFF, clampf(cfg.dof_falloff, 0.1f, 16.0f));
    }

    /* Bloom */
    if (cfg.bloom_mode == 1) {
        vm_write32(proxy + DOD3_O_DOF_PROXY_BLOOM_SCALE, 0u);
    } else if (cfg.bloom_mode == 2) {
        const float old_k = guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_KERNEL);
        const float new_k = clampf(cfg.bloom_kernel, 1.0f, 64.0f);
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_SCALE, clampf(cfg.bloom_scale, 0.0f, 4.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_THRESH, clampf(cfg.bloom_threshold, 0.0f, 4.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_KERNEL, new_k);
        for (int i = 0; i < 3; i++)
            set_guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_TINT + (uint32_t)i * 4u, clampf(cfg.bloom_tint[i], 0.0f, 1.0f));
        set_guest_float(proxy + DOD3_O_DOF_PROXY_BLOOM_TINT + 12u, 1.0f);
        if (is_uber) {
            if (isfinite(old_k) && old_k > 0.01f) {
                const float ratio = new_k / old_k;
                for (uint32_t i = 0; i < 3; i++) {
                    const float s = guest_float(proxy + DOD3_O_UBER_PROXY_BLOOM_SCALES + i * 4u);
                    if (isfinite(s)) set_guest_float(proxy + DOD3_O_UBER_PROXY_BLOOM_SCALES + i * 4u, s * ratio);
                }
            } else {
                set_guest_float(proxy + DOD3_O_UBER_PROXY_BLOOM_SCALES + 0u, 0.25f * new_k);
                set_guest_float(proxy + DOD3_O_UBER_PROXY_BLOOM_SCALES + 4u, 1.0f * new_k);
                set_guest_float(proxy + DOD3_O_UBER_PROXY_BLOOM_SCALES + 8u, 3.0f * new_k);
            }
        }
    }

    if (!is_uber) return;

    /* Motion Blur */
    if (cfg.motion_blur_mode == 1) vm_write32(proxy + DOD3_O_UBER_PROXY_MOTION_BLUR, 0u);
    else if (cfg.motion_blur_mode == 2) vm_write32(proxy + DOD3_O_UBER_PROXY_MOTION_BLUR, 1u);

    /* Color Grading & Area LUT Strength */
    if (cfg.color_override) {
        vm_write32(proxy + DOD3_O_UBER_PROXY_SCENE_EFFECT, 1u);

        const float grade_s = clampf(cfg.lut_strength, 0.0f, 1.0f);
        auto safe_f = [](uint32_t ea, float fallback, float lo) {
            const float v = guest_float(ea);
            if (!isfinite(v)) return fallback;
            return v < lo ? lo : v;
        };

        float g_sh[3], g_hl[3], g_mt[3], g_col[3];
        for (uint32_t i = 0; i < 3; i++) {
            const float raw_sh = guest_float(proxy + DOD3_O_UBER_PROXY_SHADOWS + i * 4u);
            g_sh[i] = isfinite(raw_sh) ? raw_sh : 0.0f;
            g_hl[i] = safe_f(proxy + DOD3_O_UBER_PROXY_HIGHLIGHTS + i * 4u, 1.0f, 0.05f);
            g_mt[i] = safe_f(proxy + DOD3_O_UBER_PROXY_MIDTONES + i * 4u, 1.0f, 0.05f);
            const float raw_col = guest_float(proxy + DOD3_O_UBER_PROXY_COLORIZE + i * 4u);
            g_col[i] = isfinite(raw_col) ? clampf(raw_col, 0.05f, 4.0f) : 1.0f;
        }
        const float raw_desat = guest_float(proxy + DOD3_O_UBER_PROXY_DESAT);
        const float g_desat = isfinite(raw_desat) ? clampf(raw_desat, -1.0f, 1.0f) : 0.0f;

        const float exp_mul = powf(2.0f, -cfg.exposure_ev);
        const float user_col[3] = {
            clampf(1.0f + cfg.temperature * 0.30f + cfg.tint * 0.15f, 0.2f, 2.0f),
            clampf(1.0f - cfg.tint * 0.25f, 0.2f, 2.0f),
            clampf(1.0f - cfg.temperature * 0.30f + cfg.tint * 0.15f, 0.2f, 2.0f),
        };

        for (uint32_t i = 0; i < 3; i++) {
            const float base_sh = g_sh[i] * grade_s;
            const float base_hl = 1.0f + (g_hl[i] - 1.0f) * grade_s;
            const float base_mt = 1.0f + (g_mt[i] - 1.0f) * grade_s;
            const float base_col = 1.0f + (g_col[i] - 1.0f) * grade_s;

            set_guest_float(proxy + DOD3_O_UBER_PROXY_SHADOWS + i * 4u,
                            clampf(base_sh - cfg.shadow_lift, -0.5f, 0.5f));
            set_guest_float(proxy + DOD3_O_UBER_PROXY_HIGHLIGHTS + i * 4u,
                            clampf(base_hl * exp_mul, 0.05f, 8.0f)); /* shader takes 1/HighLights: never 0 */
            set_guest_float(proxy + DOD3_O_UBER_PROXY_MIDTONES + i * 4u,
                            clampf(base_mt * cfg.contrast, 0.2f, 3.0f));
            set_guest_float(proxy + DOD3_O_UBER_PROXY_COLORIZE + i * 4u,
                            clampf(base_col * user_col[i], 0.2f, 2.0f));
        }
        const float base_desat = g_desat * grade_s;
        set_guest_float(proxy + DOD3_O_UBER_PROXY_DESAT,
                        clampf(1.0f - (1.0f - base_desat) * cfg.saturation, -1.0f, 1.0f));

        if (grade_s < 0.999f && ctx) {
            const float neutral_w = (grade_s <= 0.001f) ? 1.0f : (1.0f - grade_s);
            const uint64_t saved_r3 = ctx->gpr[3];
            const uint64_t saved_lr = ctx->lr;
            ctx->gpr[3] = proxy + DOD3_O_UBER_PROXY_LUT_TEX_DATA;
            ctx->gpr[4] = 0; /* NULL = neutral identity LUT */
            ctx->fpr[1] = (double)neutral_w;
            DOD3_FN_LUT_PUSH(ctx);
            dod3_drain(ctx);
            ctx->gpr[3] = saved_r3;
            ctx->lr = saved_lr;
        }

        const uint32_t flags = vm_read32(proxy + DOD3_O_UBER_PROXY_LUT_CHANGED);
        vm_write32(proxy + DOD3_O_UBER_PROXY_LUT_CHANGED, flags | 0x80000000u);
    } else if (rebuild_lut_restoring) {
        const uint32_t flags = vm_read32(proxy + DOD3_O_UBER_PROXY_LUT_CHANGED);
        vm_write32(proxy + DOD3_O_UBER_PROXY_LUT_CHANGED, flags | 0x80000000u);
    }
#else
    (void)ctx;
    (void)proxy;
    (void)is_uber;
#endif
}
