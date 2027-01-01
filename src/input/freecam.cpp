/*
 * The free camera (F5).
 *
 * Sqex03GameCamera.UpdateViewTarget computes each view's POV -- Location,
 * Rotation, FOV -- and the engine makes its view matrices, culling, LODs,
 * shadow cascades and post-processing from it. tools/menu_patch.py gives the
 * port that POV at the end of the function (bridge 20: whether the view is
 * the play camera's, the POV, the view's pawn), takes back whether the free
 * camera has it, and, when it has, writes the port's location, rotation and
 * FOV back into the view (bridges 21 to 23) before the engine fills its
 * camera cache. So the free camera is a camera the engine knows: what it
 * looks at is culled, lit and post-processed where it is, on every renderer.
 *
 * Threads. The pad's read (dod3_freecam_pad_hle) comes from any thread: it
 * only records the pad, notices the pad's shortcut, and while the free
 * camera has the input hands the game a pad with nothing held. Everything
 * else -- the keys, the motion, the world's freeze, the level check -- runs
 * in dod3_freecam_pov, on the game thread inside the script's
 * UpdateViewTarget, which is the only place that writes guest memory.
 *
 * The free camera lets go by itself when the level changes (GWorld or its
 * WorldInfo is another object) and when frames are shown without a view for
 * a second and 120 frames (a load, a movie, a menu that does not update the
 * camera); a freeze ends with it and is never put on another level's
 * WorldInfo. While it flies, the input is the free camera's only as long as
 * views keep coming (one within the last 3 frames shown): in a screen that
 * shows none, keys and buttons reach the game as usual.
 *
 * The keys, each a dod3.ini key (the keyboard's names, src/input/kbm.cpp):
 *
 *   DOD3_FREECAM_KEY=F5         flies; again puts the play camera back
 *   DOD3_FREECAM_FREEZE_KEY=F8  holds the world still and lets it go again
 *                               (AWorldInfo::bPlayersOnly), while flying
 *   DOD3_FREECAM_RESET_KEY=R    back to where the camera started
 *   DOD3_FREECAM_FORWARD=W  DOD3_FREECAM_BACK=S  DOD3_FREECAM_LEFT=A  DOD3_FREECAM_RIGHT=D
 *   DOD3_FREECAM_UP=E Space  DOD3_FREECAM_DOWN=Q C  (along the view's own up,
 *                               or the world's with DOD3_FREECAM_WORLD_UP=1)
 *   DOD3_FREECAM_ROLL_LEFT=Z  DOD3_FREECAM_ROLL_RIGHT=X
 *   DOD3_FREECAM_FAST=LShift (x4)  DOD3_FREECAM_SLOW=LCtrl (x0.2)
 *   DOD3_FREECAM_FOV_IN=Minus  DOD3_FREECAM_FOV_OUT=Equals (DOD3_FREECAM_FOV_STEP=2)
 *   the mouse looks (DOD3_FREECAM_MOUSE=0: not), its wheel sets the speed
 *
 * Keys are read only while the game's window is in front, whether or not
 * the port's keyboard is on (DOD3_KEYBOARD).
 *
 * The pad, while flying: the left stick moves, the right stick looks, R2 and
 * L2 go up and down, R1 and L1 go twice and half as fast, the D-pad's left
 * and right roll and its up and down narrow and widen the view, Square
 * freezes, Circle goes back to the start. With DOD3_FREECAM_PAD=1 the pad
 * also switches the free camera on and off: hold Select, then press Start.
 * Every button is the game's in play, so the shortcut is off unless asked
 * for (on by default on the consoles and Android, which have no F5), and
 * Select is held back from the game for a moment (200 ms) to see
 * whether Start follows; a Select let go sooner is handed to the game after
 * all, a held one as soon as the moment is over.
 *
 *   DOD3_FREECAM=0            no free camera (the pad's read is the toolkit's alone)
 *   DOD3_FREECAM_CUTSCENES=0  F5 starts in play only, not in a cutscene
 *   DOD3_FREECAM_SPEED=600    units a second (5-40000); SENS (look), SMOOTH
 *                             (0-0.9), ACCEL (1-60) as their names say
 *   DOD3_FREECAM_LOG=1        a line every half second while flying; the
 *                             window's focus as it changes; views of play or of
 *                             a cutscene, a new world, a gap in the views
 *   DOD3_FREECAM_TEST_FILE=<path>  key names in the file count as held, the
 *                             window's focus not needed (for scripted tests)
 *
 * The photo mode (F6, src/photomode/) is this camera with a panel. The camera
 * is then flown in the photo mode's name: the photo mode's tick runs inside
 * this one, its panel's requests (the field of view, the freeze, Player
 * Control, a look by dragging the mouse) are carried out here, and when the
 * camera lets go for any reason the photo mode ends first. With the panel
 * open the mouse is the panel's (no mouse look); with Player Control on the
 * world runs and the keys and the pad are the game's again, all but the
 * photo mode's own (F6, its panel's key, Select, Triangle, clicks on the panel).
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
#include "input/camera.h"
#include "input/freecam.h"
#include "input/kbm.h"
#include "input/pad_map.h"
#include "photomode/photomode.h"
#include "ppu_vm_page.h"
#include "rsx_host_mouse.h"
#include "util.h"

extern "C" {
/* ps3recomp/libs/input/cellPad.c: the title's pad read (a guest address, the
 * data big-endian). */
int cellPad_host_kind(uint32_t port);
int cellPadGetData(uint32_t port, void* data);
void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
extern uint32_t g_rsx_engine_frame;   /* rsx_draw_engine.c: the frames presented */
}

namespace {

/* CellPadData: a length, then u16 entries -- the two digital words, the right
 * and left sticks, the buttons' pressures (8 to 19), the motion sensors -- so
 * entry i is at 4 + 2i. */
constexpr uint32_t kPadEntry = 4;
constexpr uint32_t kPadDigital1 = kPadEntry + 2 * 2, kPadDigital2 = kPadEntry + 3 * 2;
constexpr uint32_t kPadRightX = kPadEntry + 4 * 2, kPadRightY = kPadEntry + 5 * 2;
constexpr uint32_t kPadLeftX = kPadEntry + 6 * 2, kPadLeftY = kPadEntry + 7 * 2;
constexpr int kPadLastNeutral = 19;   /* the sensors after it are left as they are */
/* The two digital words as one: DIGITAL1 low, DIGITAL2 high (the PAD_FILE masks). */
constexpr uint16_t kSelect = 0x0001, kStart = 0x0008, kUp = 0x0010, kRight = 0x0020, kDown = 0x0040, kLeft = 0x0080,
                   kL2 = 0x0100, kR2 = 0x0200, kL1 = 0x0400, kR1 = 0x0800, kTriangle = 0x1000, kCircle = 0x2000,
                   kCross = 0x4000, kSquare = 0x8000;
/* The photo mode's panel, while it shows: the D-pad moves, Cross chooses,
 * Circle goes back, L1 and R1 change the tab (src/ui/photomode_ui.cpp). The
 * camera and the game do without them. */
constexpr uint16_t kPanelPad = kUp | kDown | kLeft | kRight | kCross | kCircle | kL1 | kR1;
/* Where there is no keyboard to press F5 or F6 the pad's shortcut is on
 * unless DOD3_FREECAM_PAD=0 says otherwise. */
#if defined(PS3RECOMP_HOST_CONSOLE) || defined(__ANDROID__)
constexpr bool kPadShortcutDefault = true;
#else
constexpr bool kPadShortcutDefault = false;
#endif
constexpr int kStickCentre = 128;

/* GWorld -> PersistentLevel (+0x50) -> Actors.Data (+0x3C) -> Actors[0], the
 * AWorldInfo (UWorld::GetWorldInfo, func_005E54E8, and UWorld::Tick,
 * func_0041FB90, on 1.01). bPlayersOnly holds every actor still but the
 * players' controllers and their cameras, which tick on with the real time. */
constexpr uint32_t kWorldPersistentLevel = 0x50;
constexpr uint32_t kLevelActorsData = 0x3C;
constexpr uint32_t kWorldInfoFlags = 0x330;
constexpr uint32_t kPlayersOnly = 0x00400000u;        /* bit 9 of the word, big-endian numbering */
constexpr uint32_t kPlayersOnlyPending = 0x00200000u; /* bit 10 */
constexpr uint32_t kPawnMesh = 0x384;                 /* APawn::Mesh, a USkeletalMeshComponent* */
constexpr uint32_t kPawnLocation = 0x54;              /* AActor::Location, an FVector */
constexpr uint32_t kComponentTickSlot = 0x13C;        /* UActorComponent::Tick in the vtable */

constexpr float kRadian = 3.14159265358979f / 180.0f;
constexpr float kUnitsPerDegree = 65536.0f / 360.0f;
constexpr float kDegreesPerCount = 0.08f;   /* at DOD3_FREECAM_SENS 1 */
constexpr float kPadLookRate = 220.0f;      /* degrees a second, full stick */
constexpr float kRollRate = 90.0f;
constexpr float kPadFovRate = 30.0f;
constexpr float kSpeedMin = 5.0f, kSpeedMax = 40000.0f;
constexpr float kFovMin = 20.0f, kFovMax = 140.0f;
constexpr float kPitchLimit = 89.0f;
constexpr float kPadDeadZone = 0.12f;

constexpr uint32_t kInputFrames = 3;       /* a view within this many frames shown: the input is the free
                                              camera's (frames, not time: a slow frame rate keeps it too) */
constexpr uint64_t kViewGap = 1000000;     /* no view for this long and ... */
constexpr uint32_t kViewGapFrames = 120;   /* ... this many frames shown without one: let go (a game
                                              paused while its window is behind shows none) */
constexpr uint64_t kWantedFor = 1000000;   /* a switch-on waits this long for a view to take */
constexpr uint64_t kChordWait = 200000;    /* Select held back, waiting for Start */
constexpr uint64_t kChordReplay = 60000;   /* a Select tap held back, then shown to the game this long */

enum Bind {
    kToggle,
    kFreeze,
    kReset,
    kForward,
    kBack,
    kLeftKey,
    kRightKey,
    kUpKey,
    kDownKey,
    kRollLeft,
    kRollRight,
    kFast,
    kSlow,
    kFovIn,
    kFovOut,
    kKeyCount
};
const char* const kBindName[kKeyCount] = {
    "DOD3_FREECAM_KEY",  "DOD3_FREECAM_FREEZE_KEY", "DOD3_FREECAM_RESET_KEY",  "DOD3_FREECAM_FORWARD",
    "DOD3_FREECAM_BACK", "DOD3_FREECAM_LEFT",       "DOD3_FREECAM_RIGHT",      "DOD3_FREECAM_UP",
    "DOD3_FREECAM_DOWN", "DOD3_FREECAM_ROLL_LEFT",  "DOD3_FREECAM_ROLL_RIGHT", "DOD3_FREECAM_FAST",
    "DOD3_FREECAM_SLOW", "DOD3_FREECAM_FOV_IN",     "DOD3_FREECAM_FOV_OUT",
};
const char* const kBindDefault[kKeyCount] = {
    "F5", "F8", "R", "W", "S", "A", "D", "E Space", "Q C", "Z", "X", "LShift", "LCtrl", "Minus", "Equals",
};
constexpr int kMaxKeys = 4;

/* ---- settings (boot) ---- */
bool s_enabled = true;
bool s_pad_shortcut = false;
bool s_mouse_look = true;
bool s_cutscenes = true;
bool s_world_up = false;
bool s_log = false;
const char* s_test_file;
float s_speed = 600.0f, s_sens = 1.0f, s_smooth = 0.35f, s_accel = 14.0f, s_fov_step = 2.0f;
int s_keys[kKeyCount][kMaxKeys];
int s_nkeys[kKeyCount];

/* ---- shared with the pad's thread and the readers ---- */
std::atomic<bool> s_flying{ false };
std::atomic<uint64_t> s_view_time{ 0 };       /* the last view's dod3_now_us */
std::atomic<uint32_t> s_view_frame{ 0 };      /* g_rsx_engine_frame at the last view */
std::atomic<uint64_t> s_pad_toggle{ 0 };      /* when the pad's shortcut was last pressed; 0 none */
std::atomic<uint16_t> s_pad_buttons{ 0 };
std::atomic<int> s_pad_lx{ kStickCentre }, s_pad_ly{ kStickCentre }, s_pad_rx{ kStickCentre }, s_pad_ry{ kStickCentre };
std::atomic<bool> s_frozen{ false };           /* read by the tick hooks */
std::atomic<uint32_t> s_pawn{ 0 };             /* the view's pawn */

/* A level change or gap in views can end Photo Mode between the pad's
 * read and the next camera tick. An exit must never become a new entry. */
struct PhotoShortcut {
    uint64_t at = 0;
    bool exit = false;

    constexpr uint64_t take(bool active)
    {
        const uint64_t pressed = at;
        at = 0;
        return exit == active ? pressed : 0;
    }
};
static_assert(PhotoShortcut{ 1, false }.take(false));   /* enter */
static_assert(PhotoShortcut{ 1, true }.take(true));     /* exit */
static_assert(!PhotoShortcut{ 1, true }.take(false));   /* camera already stopped */
static_assert(!PhotoShortcut{ 1, false }.take(true));   /* already started with F6 */

/* The shortcut's state, at the pad's fresh reads (any thread: under the lock). */
struct Chord {
    uint16_t last = 0;          /* the buttons at the last fresh read */
    uint64_t held_back = 0;     /* Select kept from the game since then; 0 not */
    bool passed = false;        /* Select held past the wait: the game's */
    uint64_t replay_until = 0;  /* a held-back tap of Select, shown to the game until then */
    uint16_t swallow = 0;       /* kept from the game until let go */
    PhotoShortcut photo;        /* pending Select + Triangle */
};
std::mutex s_chord_mu;
Chord s_chord;

/* ---- the photo mode's (src/photomode/) ---- */
bool s_core = true;                            /* the camera runs: F5's, or the photo mode's */
std::atomic<bool> s_photo{ false };            /* flown in the photo mode's name */
std::atomic<bool> s_player_control{ false };   /* the world runs and the input is the game's */
std::atomic<bool> s_cursor_free{ false };      /* the panel has the mouse */
std::atomic<int> s_ui_wheel{ 0 };              /* the wheel's notches while the panel has the mouse */
bool s_cursor_applied = false;
bool s_cutscene = false;                       /* the view taken was a cutscene's */
float s_pawn_dist = 0.0f;

/* The panel's requests (its thread), carried out at the next view. */
struct UiCmd {
    bool has_params = false;
    float fov = 65.0f, roll = 0.0f, speed = 600.0f;
    bool has_freeze = false, freeze = false;
    bool has_player = false, player = false;
    bool reset = false;
    float drag_dx = 0.0f, drag_dy = 0.0f;
};
std::mutex s_ui_mu;
UiCmd s_ui;
int s_photo_req = 0;   /* +1 on, -1 off: the photo mode's tick, on the game thread */

/* What the panel shows, a copy under a lock. */
std::mutex s_state_mu;
Dod3FreeCamState s_state{};

/* ---- the game thread's ---- */
bool s_wanted = false;          /* switched on, waiting for a view to take */
bool s_wanted_photo = false;    /* ... in the photo mode's name */
uint64_t s_wanted_until = 0;
uint64_t s_tick_time = 0;
uint32_t s_tick_frame = 0;      /* g_rsx_engine_frame at the last tick */
uint64_t s_next_log = 0;
int s_focus_said = -1;
bool s_held[kKeyCount];
uint16_t s_pad_last = 0;        /* for the pad's edges while flying */
int s_test_keys[16];
int s_ntest_keys = 0;
uint64_t s_test_next = 0;

uint32_t s_world = 0, s_world_info = 0;   /* the level the free camera started in */
uint32_t s_frozen_bits = 0;               /* bPlayersOnly(Pending) as they were before the freeze */

float s_loc[3], s_start_loc[3], s_vel[3];
float s_pitch, s_yaw, s_roll, s_fov;         /* degrees */
float s_start_pitch, s_start_yaw, s_start_fov;
float s_target_pitch, s_target_yaw;

float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

float wrap_degrees(float d)
{
    while (d > 180.0f) d -= 360.0f;
    while (d < -180.0f) d += 360.0f;
    return d;
}

int32_t to_units(float degrees) { return (int32_t)lrintf(wrap_degrees(degrees) * kUnitsPerDegree); }

/* An environment switch: unset is `def`, "0" is off, anything else on. */
bool flag(const char* name, bool def)
{
    const char* e = getenv(name);
    if (!e || !*e) return def;
    return strcmp(e, "0") != 0;
}

bool readable(uint32_t a, uint32_t n)
{
    if (!a || a + n < a) return false;
    for (uint32_t p = a >> 16; p <= (a + n - 1) >> 16; p++)
        if (!(__atomic_load_n(&g_ppu_vm_page[p], __ATOMIC_RELAXED) & PPU_VM_PAGE_RD)) return false;
    return true;
}

/* UE3's FRotationMatrix: the view's forward, right and up in Unreal's axes
 * (X forward, Y right, Z up), with the roll. */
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

/* The world now: GWorld and its WorldInfo, 0 where there is none. */
void world_now(uint32_t* world, uint32_t* info)
{
    *world = *info = 0;
    if (!readable(DOD3_A_GWORLD, 4)) return;
    const uint32_t w = vm_read32(DOD3_A_GWORLD);
    if (!w || !readable(w + kWorldPersistentLevel, 4)) return;
    *world = w;
    const uint32_t level = vm_read32(w + kWorldPersistentLevel);
    if (!level || !readable(level + kLevelActorsData, 4)) return;
    const uint32_t actors = vm_read32(level + kLevelActorsData);
    if (!actors || !readable(actors, 4)) return;
    const uint32_t wi = vm_read32(actors);
    if (wi && readable(wi + kWorldInfoFlags, 4)) *info = wi;
}

/* ---- the freeze: the player's pawn and the skeletal meshes, while it lasts ----
 *
 * bPlayersOnly leaves the players' pawns ticking. APawn::Tick (vtable +0x194,
 * the same function for all 70 pawn classes) returns false for the view's
 * pawn instead, which makes TickActors (func_01125130) skip its Tick and its
 * components; and USkeletalMeshComponent::Tick, which the global component
 * list ticks apart from its actor, does nothing, so an attack or a jump stops
 * on the frame it was in. The photo mode's Pose plays its animation through
 * the same mesh Tick, and holds the pawn the same way while it shows one.
 * Both are in the function table only while the world is frozen or a pose
 * needs them: with the free camera off, or flying with time running, the
 * game calls the lifted functions as ever. A native replacement of
 * APawn::Tick goes in by DOD3_FN_PAWN_TICK, which is what is put back. */
#ifdef DOD3_FN_PAWN_TICK
void hook_pawn_tick(ppu_context* ctx)
{
    const uint32_t actor = (uint32_t)ctx->gpr[3];
    const bool hold = s_frozen.load(std::memory_order_relaxed) || dod3_photomode_pose_holding_pawn();
    if (hold && actor && actor == s_pawn.load(std::memory_order_relaxed)) {
        ctx->gpr[3] = 0;   /* false: neither its Tick nor its components */
        return;
    }
    DOD3_FN_PAWN_TICK(ctx);
    dod3_drain(ctx);
}
#endif

using PpuFn = void (*)(ppu_context*);
constexpr int kMaxMeshTicks = 4;
uint32_t s_mesh_tick_addr[kMaxMeshTicks];
PpuFn s_mesh_tick_lifted[kMaxMeshTicks];
int s_mesh_ticks = 0;

template <int N> void hook_mesh_tick(ppu_context* ctx)
{
    const uint32_t mesh = (uint32_t)ctx->gpr[3], pawn = s_pawn.load(std::memory_order_relaxed);
    const bool players = mesh && pawn && readable(pawn + kPawnMesh, 4) && vm_read32(pawn + kPawnMesh) == mesh;
    if (players && dod3_photomode_pose_on_skel_tick(ctx, mesh, s_mesh_tick_lifted[N])) return;
    if (s_frozen.load(std::memory_order_relaxed)) {
        if (players && dod3_photomode_face_consume_dirty()) {   /* a new face shows while frozen: a tick of no time */
            const double dt = ctx->fpr[1];
            ctx->fpr[1] = 0.0;
            s_mesh_tick_lifted[N](ctx);
            dod3_drain(ctx);
            ctx->fpr[1] = dt;
        }
        return;   /* void */
    }
    s_mesh_tick_lifted[N](ctx);
    dod3_drain(ctx);
}
const PpuFn kMeshTickHooks[kMaxMeshTicks] = { hook_mesh_tick<0>, hook_mesh_tick<1>, hook_mesh_tick<2>,
                                              hook_mesh_tick<3> };

/* The Tick of the pawn's mesh, from its vtable, learnt the first time. */
void learn_mesh_tick(uint32_t pawn)
{
    if (!pawn || s_mesh_ticks >= kMaxMeshTicks || !readable(pawn + kPawnMesh, 4)) return;
    const uint32_t mesh = vm_read32(pawn + kPawnMesh);
    if (!mesh || !readable(mesh, 4)) return;
    const uint32_t vt = vm_read32(mesh);
    if (!vt || !readable(vt + kComponentTickSlot, 4)) return;
    const uint32_t opd = vm_read32(vt + kComponentTickSlot);
    if (!opd || !readable(opd, 4)) return;
    const uint32_t code = vm_read32(opd);
    for (int i = 0; i < s_mesh_ticks; i++)
        if (s_mesh_tick_addr[i] == code) return;
    for (uint64_t i = 0; i < function_table_count; i++)
        if (function_table[i].addr == code) {
            s_mesh_tick_addr[s_mesh_ticks] = code;
            s_mesh_tick_lifted[s_mesh_ticks] = function_table[i].func;
            s_mesh_ticks++;
            return;
        }
}

bool s_hooks_on = false;

void tick_hooks(bool on)
{
    if (on) learn_mesh_tick(s_pawn.load());   /* a mesh class not seen before */
    if (on == s_hooks_on && !on) return;
#ifdef DOD3_FN_PAWN_TICK
    ppu_register_function(DOD3_A_PAWN_TICK, on ? hook_pawn_tick : DOD3_FN_PAWN_TICK);
#endif
    for (int i = 0; i < s_mesh_ticks; i++)
        ppu_register_function(s_mesh_tick_addr[i], on ? kMeshTickHooks[i] : s_mesh_tick_lifted[i]);
    s_hooks_on = on;
}

/* The hooks are wanted while the world is frozen or a pose needs them (one
 * that is being put back too); asked once a frame. */
void sync_hooks()
{
    const bool want = s_frozen.load() || dod3_photomode_pose_busy();
    if (want != s_hooks_on || (want && s_mesh_ticks == 0)) tick_hooks(want);
}

void freeze(bool on)
{
    if (on == s_frozen.load()) return;
    if (on) {
        uint32_t world, info;
        world_now(&world, &info);
        if (!info || world != s_world || info != s_world_info) {
            fprintf(stderr, "[freecam] no freeze: the level's WorldInfo is not there\n");
            return;
        }
        const uint32_t flags = vm_read32(info + kWorldInfoFlags);
        s_frozen_bits = flags & (kPlayersOnly | kPlayersOnlyPending);
        vm_write32(info + kWorldInfoFlags, flags | kPlayersOnly);
        s_frozen.store(true);
        sync_hooks();
        fprintf(stderr, "[freecam] world held still (WorldInfo %08X)\n", info);
    } else {
        s_frozen.store(false);
        sync_hooks();
        uint32_t world, info;
        world_now(&world, &info);
        /* only on the level it was put on: another level's is not ours to touch */
        if (info && world == s_world && info == s_world_info) {
            const uint32_t flags = vm_read32(info + kWorldInfoFlags);
            vm_write32(info + kWorldInfoFlags, (flags & ~(kPlayersOnly | kPlayersOnlyPending)) | s_frozen_bits);
            fprintf(stderr, "[freecam] world running again\n");
        } else {
            fprintf(stderr, "[freecam] freeze dropped with the level it was on\n");
        }
    }
}

/* The game may clear the flag (a script's own pause ending): put it back. */
void hold_world()
{
    if (!s_frozen.load()) return;
    const uint32_t flags = vm_read32(s_world_info + kWorldInfoFlags);
    if (!(flags & kPlayersOnly)) vm_write32(s_world_info + kWorldInfoFlags, flags | kPlayersOnly);
}

/* ---- the keys ---- */

void read_test_keys(uint64_t now)
{
    if (!s_test_file || now < s_test_next) return;
    s_test_next = now + 20000;
    static char last[256];
    char text[256] = {};
    if (FILE* f = fopen(s_test_file, "r")) {
        const size_t n = fread(text, 1, sizeof text - 1, f);
        text[n] = 0;
        fclose(f);
    }
    for (char* p = text; *p; p++)
        if (*p == '\n' || *p == '\r') *p = ' ';
    if (!strcmp(text, last)) return;
    memcpy(last, text, sizeof last);
    s_ntest_keys = dod3_kbm_keys(text, s_test_keys, 16);
}

bool test_held(int b)
{
    for (int i = 0; i < s_nkeys[b]; i++)
        for (int j = 0; j < s_ntest_keys; j++)
            if (s_test_keys[j] == s_keys[b][i]) return true;
    return false;
}

bool real_held(int b)
{
    for (int i = 0; i < s_nkeys[b]; i++)
        if (dod3_kbm_key_held(s_keys[b][i])) return true;
    return false;
}

/* A key of the binding is down: the keyboard's while the game's window is in
 * front (keys are read system-wide on Windows), and the test file's. */
bool any_held(int b, bool focused) { return (focused && real_held(b)) || test_held(b); }

/* Down now, up at the last look. */
bool edge(int b, bool focused)
{
    const bool now = any_held(b, focused);
    const bool was = s_held[b];
    s_held[b] = now;
    return now && !was;
}

/* ---- on and off ---- */

void drain_mouse()
{
    int dx = 0, dy = 0;
    dod3_camera_take_mouse(&dx, &dy);
    rsx_host_mouse_take_wheel();
}

bool take_view(const Dod3FreeCamPov* in)
{
    for (int i = 0; i < 3; i++)
        if (!isfinite(in->location[i]) || fabsf(in->location[i]) > 1e7f) return false;
    for (int i = 0; i < 3; i++)
        if (in->rotation[i] > 0x100000 || in->rotation[i] < -0x100000) return false;
    for (int i = 0; i < 3; i++) {
        s_loc[i] = s_start_loc[i] = in->location[i];
        s_vel[i] = 0.0f;
    }
    s_pitch = s_start_pitch = s_target_pitch =
        clampf((float)in->rotation[0] / kUnitsPerDegree, -kPitchLimit, kPitchLimit);
    s_yaw = s_start_yaw = s_target_yaw = wrap_degrees((float)in->rotation[1] / kUnitsPerDegree);
    s_roll = wrap_degrees((float)in->rotation[2] / kUnitsPerDegree);
    s_fov = s_start_fov = in->fov > 1.0f && in->fov < 170.0f ? in->fov : 65.0f;
    return true;
}

/* The mouse: held in the window for the look while flying, the panel's when
 * it has it, as the port's keyboard has it otherwise. */
constexpr bool capture_mouse(bool flying, bool panel, bool fly_look, bool play_look)
{
    return flying ? !panel && fly_look : play_look;
}

static_assert(!capture_mouse(true, true, true, true));    /* F6 with both mouse looks on */
static_assert(capture_mouse(true, false, true, false));   /* hide the panel */
static_assert(!capture_mouse(false, false, true, false)); /* back to play */

void apply_cursor(bool force = false)
{
    const bool flying = s_flying.load();
    const bool want = capture_mouse(flying, s_cursor_free.load(), s_mouse_look, dod3_kbm_mouse_look());
    if (!force && want == s_cursor_applied) return;
    s_cursor_applied = want;
    rsx_host_mouse_capture(want ? 1 : 0);
    drain_mouse();
}

void start(const char* how, bool focused, bool photo)
{
    world_now(&s_world, &s_world_info);
    s_wanted = false;
    for (int b = 0; b < kKeyCount; b++)
        if (b != kToggle) s_held[b] = any_held(b, focused);   /* a key already down is no press */
    s_pad_last = s_pad_buttons.load();
    drain_mouse();
    s_flying.store(true);
    s_photo.store(photo);
    apply_cursor(true);
    fprintf(stderr, "[freecam] on (%s): (%.0f, %.0f, %.0f), pitch %.1f yaw %.1f, FOV %.1f\n", how, (double)s_loc[0],
            (double)s_loc[1], (double)s_loc[2], (double)s_pitch, (double)s_yaw, (double)s_fov);
    if (photo) dod3_photomode_on_camera_acquired();
}

/* `level_gone`: the level the camera started in is gone (nothing of it is
 * touched). */
void stop(const char* why, bool level_gone = false)
{
    s_wanted = false;
    if (!s_flying.load()) return;
    if (s_photo.exchange(false)) dod3_photomode_exit(true, level_gone);
    s_player_control.store(false);
    s_cursor_free.store(false);
    freeze(false);
    s_flying.store(false);
    apply_cursor();
    sync_hooks();   /* a pose still being put back keeps them a little longer */
    fprintf(stderr, "[freecam] off (%s): the play camera's view again\n", why);
}

void reset_view()
{
    for (int i = 0; i < 3; i++) {
        s_loc[i] = s_start_loc[i];
        s_vel[i] = 0.0f;
    }
    s_pitch = s_target_pitch = s_start_pitch;
    s_yaw = s_target_yaw = s_start_yaw;
    s_roll = 0.0f;
    s_fov = s_start_fov;
}

/* ---- flying ---- */

float stick(int v) { return (float)(v - kStickCentre) / 127.0f; }
float dead(float v) { return fabsf(v) > kPadDeadZone ? v : 0.0f; }

void look(float dt, bool focused, uint16_t buttons, float drag_dx, float drag_dy)
{
    const bool panel = s_cursor_free.load();
    if (s_mouse_look && !panel) {
        int dx = 0, dy = 0;
        dod3_camera_take_mouse(&dx, &dy);   /* only counted while the window has the mouse */
        s_target_yaw = wrap_degrees(s_target_yaw + (float)dx * s_sens * kDegreesPerCount);
        s_target_pitch = clampf(s_target_pitch - (float)dy * s_sens * kDegreesPerCount, -kPitchLimit, kPitchLimit);
    }
    /* the panel's right-button drag, in its pixels */
    s_target_yaw = wrap_degrees(s_target_yaw + drag_dx * s_sens * kDegreesPerCount * 1.4f);
    s_target_pitch = clampf(s_target_pitch - drag_dy * s_sens * kDegreesPerCount * 1.4f, -kPitchLimit, kPitchLimit);
    const float rx = dead(stick(s_pad_rx.load(std::memory_order_relaxed)));
    const float ry = dead(stick(s_pad_ry.load(std::memory_order_relaxed)));
    s_target_yaw = wrap_degrees(s_target_yaw + rx * kPadLookRate * dt * s_sens);
    s_target_pitch = clampf(s_target_pitch - ry * kPadLookRate * dt * s_sens, -kPitchLimit, kPitchLimit);

    /* an ease towards the target, the same at any frame rate */
    const float tau = s_smooth * 0.12f;
    const float k = tau > 0.0001f ? 1.0f - expf(-dt / tau) : 1.0f;
    s_yaw = wrap_degrees(s_yaw + wrap_degrees(s_target_yaw - s_yaw) * k);
    s_pitch = clampf(s_pitch + (s_target_pitch - s_pitch) * k, -kPitchLimit, kPitchLimit);

    const int roll = (any_held(kRollRight, focused) ? 1 : 0) - (any_held(kRollLeft, focused) ? 1 : 0) +
                     ((buttons & kRight) ? 1 : 0) - ((buttons & kLeft) ? 1 : 0);
    s_roll = wrap_degrees(s_roll + (float)roll * kRollRate * dt);

    if (edge(kFovIn, focused)) s_fov = clampf(s_fov - s_fov_step, kFovMin, kFovMax);
    if (edge(kFovOut, focused)) s_fov = clampf(s_fov + s_fov_step, kFovMin, kFovMax);
    const int fov_pad = ((buttons & kDown) ? 1 : 0) - ((buttons & kUp) ? 1 : 0);
    if (fov_pad) s_fov = clampf(s_fov + (float)fov_pad * kPadFovRate * dt, kFovMin, kFovMax);

    const int wheel = rsx_host_mouse_take_wheel();
    if (focused && panel)
        s_ui_wheel.fetch_add(wheel);   /* the panel's, for its lists */
    else if (focused && wheel)
        s_speed = clampf(s_speed * powf(1.15f, (float)wheel), kSpeedMin, kSpeedMax);
    /* (not ours while another window is in front) */
}

void move(float dt, bool focused, uint16_t buttons)
{
    float f[3], r[3], u[3];
    basis(s_pitch, s_yaw, s_roll, f, r, u);
    float fwd = (float)((any_held(kForward, focused) ? 1 : 0) - (any_held(kBack, focused) ? 1 : 0));
    float side = (float)((any_held(kRightKey, focused) ? 1 : 0) - (any_held(kLeftKey, focused) ? 1 : 0));
    float vert = (float)((any_held(kUpKey, focused) ? 1 : 0) - (any_held(kDownKey, focused) ? 1 : 0));
    fwd += dead(-stick(s_pad_ly.load(std::memory_order_relaxed)));
    side += dead(stick(s_pad_lx.load(std::memory_order_relaxed)));
    vert += (float)(((buttons & kR2) ? 1 : 0) - ((buttons & kL2) ? 1 : 0));

    const float up[3] = { s_world_up ? 0.0f : u[0], s_world_up ? 0.0f : u[1], s_world_up ? 1.0f : u[2] };
    float want[3];
    for (int i = 0; i < 3; i++) want[i] = f[i] * fwd + r[i] * side + up[i] * vert;
    const float len = sqrtf(want[0] * want[0] + want[1] * want[1] + want[2] * want[2]);
    float speed = s_speed;
    if (any_held(kFast, focused)) speed *= 4.0f;
    if (any_held(kSlow, focused)) speed *= 0.2f;
    if (buttons & kR1) speed *= 2.0f;
    if (buttons & kL1) speed *= 0.5f;
    const float scale = len < 0.001f ? 0.0f : len > 1.0f ? speed / len : speed;
    const float k = clampf(s_accel * dt, 0.0f, 1.0f);
    for (int i = 0; i < 3; i++) {
        s_vel[i] += (want[i] * scale - s_vel[i]) * k;
        s_loc[i] += s_vel[i] * dt;
    }
    if (!(fabsf(s_loc[0]) < 1e7f && fabsf(s_loc[1]) < 1e7f && fabsf(s_loc[2]) < 1e7f)) reset_view();
}

void log_view(uint64_t now)
{
    if (!s_log || now < s_next_log) return;
    s_next_log = now + 500000;
    fprintf(stderr, "[freecam] %.1f %.1f %.1f  pitch %.1f yaw %.1f roll %.1f  FOV %.1f  %.0f u/s  %s\n",
            (double)s_loc[0], (double)s_loc[1], (double)s_loc[2], (double)s_pitch, (double)s_yaw, (double)s_roll,
            (double)s_fov, (double)s_speed, s_frozen.load() ? "frozen" : "running");
}

/* How far the camera is from the player's pawn (its chest), for the photo
 * mode's focus; 0 if not known. */
float pawn_distance()
{
    const uint32_t pawn = s_pawn.load();
    if (!pawn || !readable(pawn + kPawnLocation, 12)) return 0.0f;
    float p[3];
    for (uint32_t i = 0; i < 3; i++) {
        const uint32_t w = vm_read32(pawn + kPawnLocation + 4 * i);
        memcpy(&p[i], &w, 4);
    }
    p[2] += 35.0f;
    const float dx = p[0] - s_loc[0], dy = p[1] - s_loc[1], dz = p[2] - s_loc[2];
    const float d = sqrtf(dx * dx + dy * dy + dz * dz);
    return isfinite(d) ? clampf(d, 10.0f, 15000.0f) : 0.0f;
}

void publish_state()
{
    std::lock_guard<std::mutex> lk(s_state_mu);
    s_state.active = s_flying.load();
    s_state.photo = s_photo.load();
    s_state.frozen = s_frozen.load();
    s_state.player_control = s_player_control.load();
    s_state.cutscene = s_cutscene;
    s_state.pawn_distance = s_pawn_dist;
    for (int i = 0; i < 3; i++) s_state.loc[i] = s_loc[i];
    s_state.pitch = s_pitch;
    s_state.yaw = s_yaw;
    s_state.roll = s_roll;
    s_state.fov = s_fov;
    s_state.speed = s_speed;
}

/* The panel's requests, while flying; the drag's pixels for the look. */
void apply_ui(float* drag_dx, float* drag_dy)
{
    UiCmd c;
    {
        std::lock_guard<std::mutex> lk(s_ui_mu);
        c = s_ui;
        s_ui = UiCmd{};
    }
    *drag_dx = c.drag_dx;
    *drag_dy = c.drag_dy;
    if (c.has_params) {
        s_fov = clampf(c.fov, kFovMin, kFovMax);
        s_roll = wrap_degrees(c.roll);
        s_speed = clampf(c.speed, kSpeedMin, kSpeedMax);
    }
    if (c.reset) reset_view();
    if (c.has_player && c.player != s_player_control.load()) {
        s_player_control.store(c.player);
        if (c.player) {   /* the world runs and Zero is the player's again */
            freeze(false);
            dod3_photomode_on_player_control();
        }
        for (int i = 0; i < 3; i++) s_vel[i] = 0.0f;
        fprintf(stderr, "[freecam] Player Control %s\n", c.player ? "on" : "off");
    }
    if (c.has_freeze) freeze(c.freeze && !s_player_control.load());
}

/* Once a frame, from the first view of it. */
void tick(uint64_t now, uint64_t last_view, int gameplay, const Dod3FreeCamPov* in)
{
    float dt = s_tick_time ? (float)(now - s_tick_time) / 1e6f : 0.0f;
    s_tick_time = now;
    if (dt > 0.1f) dt = 0.1f;   /* a stall is not a long flight */
    const uint32_t frame = __atomic_load_n(&g_rsx_engine_frame, __ATOMIC_RELAXED);
    const uint32_t frames = frame - s_tick_frame;
    s_tick_frame = frame;

    read_test_keys(now);
    if (s_log) {   /* the views' comings and goings: what a load, a menu or a cutscene does to them */
        static int said_gameplay = -1;
        static uint32_t said_world;
        uint32_t world, info;
        world_now(&world, &info);
        if (last_view && now - last_view > 300000)
            fprintf(stderr, "[freecam] views again after %.2f s (%u frames shown meanwhile)\n",
                    (double)(now - last_view) / 1e6, frames);
        if (gameplay != said_gameplay || world != said_world)
            fprintf(stderr, "[freecam] view of %s, world %08X WorldInfo %08X\n", gameplay ? "play" : "a cutscene",
                    world, info);
        said_gameplay = gameplay;
        said_world = world;
    }
    if (s_flying.load()) {
        uint32_t world, info;
        world_now(&world, &info);
        if (world != s_world || info != s_world_info)
            stop("the level changed", true);
        else if (last_view && now - last_view > kViewGap && frames > kViewGapFrames)
            stop("frames came without a view: a load, a movie or a menu");
    }

    /* The window's focus is asked when it matters: while flying, or when
     * the switch's key is down (a frame of play costs one key's read). */
    bool focused;
    if (s_flying.load() || s_log) {
        focused = dod3_kbm_window_focused();
    } else {
        focused = real_held(kToggle) && dod3_kbm_window_focused();
    }
    if (s_log && (int)focused != s_focus_said) {
        s_focus_said = focused;
        fprintf(stderr, "[freecam] the game's window is %s: keys are %sread\n", focused ? "in front" : "behind another",
                focused ? "" : "not ");
    }

    /* F5 (or Select, then Start): the plain free camera on and off. From the
     * photo mode it leaves the panel and flies on. */
    int toggles = s_enabled && edge(kToggle, focused) ? 1 : 0;
    const uint64_t pad = s_pad_toggle.exchange(0);
    if (s_enabled && pad && now - pad < kWantedFor) toggles++;   /* an old one (pressed in a menu) is dropped */
    for (; toggles > 0; toggles--) {
        if (s_flying.load() && s_photo.load()) {
            s_photo.store(false);
            dod3_photomode_exit(false, false);
            s_player_control.store(false);
            s_cursor_free.store(false);
        } else if (s_flying.load()) {
            stop("switched off");
        } else if (s_wanted) {
            s_wanted = false;
        } else {
            s_wanted = true;
            s_wanted_photo = false;
            s_wanted_until = now + kWantedFor;
        }
    }

    /* The photo mode's tick (its F6 and its panel's key), then its requests. */
    const uint16_t buttons = s_pad_buttons.load(std::memory_order_relaxed);
    const uint16_t pressed = buttons & ~s_pad_last;
    s_pad_last = buttons;
    s_photo_req = 0;
    dod3_photomode_tick(focused, s_photo.load() ? pressed : 0);
    if (s_photo_req > 0 && !s_photo.load()) {
        if (s_flying.load()) {   /* from the plain free camera: where it is */
            s_photo.store(true);
            dod3_photomode_on_camera_acquired();
        } else {
            s_wanted = s_wanted_photo = true;
            s_wanted_until = now + kWantedFor;
        }
    } else if (s_photo_req < 0) {
        if (s_photo.load()) stop("the photo mode ended");
        s_wanted = false;
    }

    if (s_wanted && !s_flying.load()) {
        if ((gameplay || s_cutscenes) && take_view(in)) {
            s_cutscene = !gameplay;
            start(gameplay ? "play" : "cutscene", dod3_kbm_window_focused(), s_wanted_photo);
        } else if (now > s_wanted_until) {
            s_wanted = false;
            fprintf(stderr, "[freecam] not on: no view %s came\n", s_cutscenes ? "that could be taken" : "of play");
        }
    }
    if (!s_flying.load()) {
        sync_hooks();   /* a pose put back after the camera let go */
        return;
    }
    focused = dod3_kbm_window_focused();
    float drag_dx = 0.0f, drag_dy = 0.0f;
    apply_ui(&drag_dx, &drag_dy);
    apply_cursor();
    if (!s_player_control.load()) {   /* with Player Control the keys and the pad are the game's */
        /* the panel's buttons are the panel's while it shows */
        const uint16_t keep = s_photo.load() && dod3_photomode_panel_shown() ? (uint16_t)~kPanelPad : 0xFFFF;
        const uint16_t cam = buttons & keep, cam_pressed = pressed & keep;
        if (edge(kFreeze, focused) || (cam_pressed & kSquare)) freeze(!s_frozen.load());
        if (edge(kReset, focused) || (cam_pressed & kCircle)) reset_view();
        look(dt, focused, cam, drag_dx, drag_dy);
        move(dt, focused, cam);
    } else {   /* only the panel's drag turns the camera */
        int dx = 0, dy = 0;
        dod3_camera_take_mouse(&dx, &dy);   /* the mouse's own motion is nobody's: dropped */
        if (s_cursor_free.load()) s_ui_wheel.fetch_add(rsx_host_mouse_take_wheel());   /* else the game's */
        s_yaw = s_target_yaw = wrap_degrees(s_target_yaw + drag_dx * s_sens * kDegreesPerCount * 1.4f);
        s_pitch = s_target_pitch =
            clampf(s_target_pitch - drag_dy * s_sens * kDegreesPerCount * 1.4f, -kPitchLimit, kPitchLimit);
        for (int i = 0; i < 3; i++) s_vel[i] = 0.0f;
    }
    hold_world();
    sync_hooks();
    s_pawn_dist = s_photo.load() ? pawn_distance() : 0.0f;
    publish_state();
    log_view(now);
}

/* The shortcuts at a fresh read (under s_chord_mu): Select, then Start (the
 * free camera, 1) or Triangle (the photo mode, 2); 0 for neither. The
 * buttons to keep from the game and to show it come back in *hide, *show. */
int chord(uint16_t b, uint64_t now, bool flying, bool photo, uint16_t* hide, uint16_t* show)
{
    Chord& c = s_chord;
    const uint16_t pressed = b & ~c.last;
    c.last = b;
    c.swallow &= b;   /* let go: the game's again */
    /* The Select menu can open Photo Mode with gameplay shortcuts off.
     * Keep the exit chord available there and swallow it through release. */
    if (!s_pad_shortcut && !photo) {
        *hide |= c.swallow;
        return 0;
    }
    int hit = 0;
    const uint16_t second = (s_pad_shortcut && (b & kStart)) ? kStart : (b & kTriangle) ? kTriangle : 0;
    const bool both = (b & kSelect) && second;
    if (flying || photo) {
        /* everything is kept from the game; both down, in either order */
        c.held_back = 0;
        c.passed = false;
        c.replay_until = 0;
        if (both && (pressed & (kSelect | second)) && !(c.swallow & (kSelect | second))) hit = second == kStart ? 1 : 2;
    } else {
        if (c.replay_until) {
            if (now < c.replay_until)
                *show |= kSelect;
            else
                c.replay_until = 0;
        }
        if (c.held_back) {
            if (!(b & kSelect)) {                       /* a tap: the game's after all */
                c.held_back = 0;
                c.replay_until = now + kChordReplay;
                *show |= kSelect;
            } else if (pressed & (kStart | kTriangle)) {   /* Select, then Start or Triangle */
                c.held_back = 0;
                hit = (pressed & kStart) ? 1 : 2;
            } else if (now - c.held_back >= kChordWait) {
                c.held_back = 0;
                c.passed = true;                        /* a long Select: the game's */
            } else {
                *hide |= kSelect;
            }
        } else if (c.passed) {
            if (!(b & kSelect)) c.passed = false;
        } else if (pressed & kSelect) {
            if (both && (pressed & second)) {
                hit = second == kStart ? 1 : 2;         /* both at once */
            } else if (!second) {
                c.held_back = now;                      /* Start or Triangle held first: no shortcut */
                *hide |= kSelect;
            }
        }
    }
    if (hit) c.swallow |= kSelect | (hit == 1 ? kStart : kTriangle);
    *hide |= c.swallow;
    *show &= (uint16_t)~c.swallow;
    return hit;
}

}  // namespace

void dod3_freecam_install()
{
    s_enabled = flag("DOD3_FREECAM", true);
    s_core = s_enabled || dod3_photomode_enabled();   /* the photo mode flies this camera too */
    if (!s_core) return;
    s_pad_shortcut = flag("DOD3_FREECAM_PAD", kPadShortcutDefault);
    s_mouse_look = flag("DOD3_FREECAM_MOUSE", true);
    s_cutscenes = flag("DOD3_FREECAM_CUTSCENES", true);
    s_world_up = flag("DOD3_FREECAM_WORLD_UP", false);
    s_log = flag("DOD3_FREECAM_LOG", false);
    s_test_file = getenv("DOD3_FREECAM_TEST_FILE");
    if (s_test_file && !*s_test_file) s_test_file = nullptr;
    auto number = [](const char* name, float lo, float hi, float def) {
        const char* e = getenv(name);
        if (!e || !*e) return def;
        const double v = atof(e);
        return v >= lo && v <= hi ? (float)v : def;
    };
    s_speed = number("DOD3_FREECAM_SPEED", kSpeedMin, kSpeedMax, s_speed);
    s_sens = number("DOD3_FREECAM_SENS", 0.05f, 20.0f, s_sens);
    s_smooth = number("DOD3_FREECAM_SMOOTH", 0.0f, 0.9f, s_smooth);
    s_accel = number("DOD3_FREECAM_ACCEL", 1.0f, 60.0f, s_accel);
    s_fov_step = number("DOD3_FREECAM_FOV_STEP", 0.5f, 30.0f, s_fov_step);
    for (int b = 0; b < kKeyCount; b++) {
        const char* e = getenv(kBindName[b]);
        s_nkeys[b] = dod3_kbm_keys(e && *e ? e : kBindDefault[b], s_keys[b], kMaxKeys);
    }
    const char* key = getenv(kBindName[kToggle]);
    if (s_enabled)
        fprintf(stderr, "[freecam] %s flies (DOD3_FREECAM=0 leaves the free camera out)%s\n", key && *key ? key : "F5",
                s_pad_shortcut ? "; on the pad, hold Select and press Start" : "");
}

bool dod3_freecam_enabled() { return s_core; }

void dod3_freecam_pad_hle(ppu_context* ctx)
{
    const uint32_t port = (uint32_t)ctx->gpr[3], data = (uint32_t)ctx->gpr[4];
    const int rc = cellPadGetData(port, (void*)(uintptr_t)data);
    ctx->gpr[3] = (uint64_t)(int64_t)rc;
    if (rc < 0 || !data || port != 0) return;
    const int len = (int)vm_read32(data);
    if (len < 8) return;   /* nothing new since the last read */
    const uint16_t d1 = vm_read16(data + kPadDigital1), d2 = vm_read16(data + kPadDigital2);
    const uint16_t buttons = (uint16_t)((d1 & 0xFF) | (d2 & 0xFF) << 8);
    // The port's shortcuts and photo panel use the physical layout.
    const auto* map = dod3pad::profile(cellPad_host_kind(0));
    uint16_t physical = buttons;
    if (map) {
        physical = 0;
        for (int i = 0; i < 16; ++i)
            if (buttons & (1u << i)) physical |= 1u << map->physical[i];
    }
    s_pad_buttons.store(physical, std::memory_order_relaxed);
    s_pad_rx.store(vm_read16(data + kPadRightX), std::memory_order_relaxed);
    s_pad_ry.store(vm_read16(data + kPadRightY), std::memory_order_relaxed);
    s_pad_lx.store(vm_read16(data + kPadLeftX), std::memory_order_relaxed);
    s_pad_ly.store(vm_read16(data + kPadLeftY), std::memory_order_relaxed);

    const uint64_t now = dod3_now_us();
    const bool flying = s_flying.load();
    uint16_t hide = 0, show = 0;
    bool photo;
    {
        std::lock_guard<std::mutex> lk(s_chord_mu);
        photo = s_photo.load();
        const int hit = chord(physical, now, flying, photo, &hide, &show);
        if (hit == 1) s_pad_toggle.store(now);
        if (hit == 2) s_chord.photo = { now, photo };
    }
    if (photo) {
        hide |= kSelect | kTriangle;   /* exit and panel, even with Player Control */
        if (dod3_photomode_panel_shown()) hide |= kPanelPad;   /* the panel's, with Player Control too */
    }
    if (flying && dod3_freecam_has_input()) {
        /* nothing held and both sticks centred: no walk, no attack, no camera
         * turn, from a pad or from the keys */
        const int n = len - 1 < kPadLastNeutral ? len - 1 : kPadLastNeutral;
        for (int i = 2; i <= n; i++)
            vm_write16(data + kPadEntry + (uint32_t)i * 2, (uint16_t)(i >= 4 && i <= 7 ? kStickCentre : 0));
        return;
    }
    if (hide | show) {
        if (map) {
            hide = map->game(hide);
            show = map->game(show);
        }
        const uint16_t out = (uint16_t)((buttons & ~hide) | show);
        vm_write16(data + kPadDigital1, (uint16_t)(out & 0xFF));
        vm_write16(data + kPadDigital2, (uint16_t)(out >> 8));
        /* and their pressures, with the pressure-sensitive pad: entries 8 to
         * 19 are right, left, up, down, Triangle, Circle, Cross, Square, L1,
         * R1, L2, R2 */
        static constexpr uint16_t kPressure[12] = { kRight, kLeft, kUp, kDown, kTriangle, kCircle,
                                                    kCross, kSquare, kL1, kR1, kL2, kR2 };
        for (int i = 0; i < 12; i++)
            if ((hide & kPressure[i]) && len - 1 >= 8 + i) vm_write16(data + kPadEntry + (uint32_t)(8 + i) * 2, 0);
    }
}

int dod3_freecam_pov(int gameplay, uint32_t pawn, const Dod3FreeCamPov* in)
{
    if (!s_core || !in) return 0;
    const uint64_t now = dod3_now_us();
    const uint64_t last = s_view_time.exchange(now);
    s_view_frame.store(__atomic_load_n(&g_rsx_engine_frame, __ATOMIC_RELAXED), std::memory_order_relaxed);
    s_pawn.store(pawn, std::memory_order_relaxed);
    if (!s_tick_time || now - s_tick_time >= 1000)
        tick(now, last, gameplay, in);   /* a frame's other views: as they are */
    return s_flying.load() ? 1 : 0;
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
    case 0: return to_units(s_pitch);
    case 1: return to_units(s_yaw);
    case 2: return to_units(s_roll);
    }
    return 0;
}

int dod3_freecam_fov_bits()
{
    uint32_t bits;
    memcpy(&bits, &s_fov, 4);
    return (int)bits;
}

bool dod3_freecam_active() { return s_flying.load(std::memory_order_relaxed); }

bool dod3_freecam_has_input()
{
    if (!s_flying.load(std::memory_order_relaxed) || s_player_control.load(std::memory_order_relaxed)) return false;
    const uint32_t frame = __atomic_load_n(&g_rsx_engine_frame, __ATOMIC_RELAXED);
    return frame - s_view_frame.load(std::memory_order_relaxed) <= kInputFrames;
}

/* ---- for the photo mode ---- */

bool dod3_freecam_get_state(Dod3FreeCamState* out)
{
    if (!s_core || !out) return false;
    std::lock_guard<std::mutex> lk(s_state_mu);
    *out = s_state;
    return true;
}

uint32_t dod3_freecam_current_pawn() { return s_pawn.load(std::memory_order_relaxed); }
bool dod3_freecam_frozen() { return s_frozen.load(std::memory_order_relaxed); }
bool dod3_freecam_player_control() { return s_player_control.load(std::memory_order_relaxed); }
bool dod3_freecam_cursor_free() { return s_cursor_free.load(std::memory_order_relaxed); }

void dod3_freecam_request_photomode(bool on) { s_photo_req = on ? 1 : -1; }   /* from its tick, in ours */

void dod3_freecam_set_cursor_free(bool free) { s_cursor_free.store(free); }

void dod3_freecam_set_camera_params(float fov, float roll, float speed)
{
    std::lock_guard<std::mutex> lk(s_ui_mu);
    s_ui.has_params = true;
    s_ui.fov = fov;
    s_ui.roll = roll;
    s_ui.speed = speed;
}

void dod3_freecam_set_frozen(bool frozen)
{
    std::lock_guard<std::mutex> lk(s_ui_mu);
    s_ui.has_freeze = true;
    s_ui.freeze = frozen;
}

void dod3_freecam_set_player_control(bool on)
{
    std::lock_guard<std::mutex> lk(s_ui_mu);
    s_ui.has_player = true;
    s_ui.player = on;
}

void dod3_freecam_reset_camera()
{
    std::lock_guard<std::mutex> lk(s_ui_mu);
    s_ui.reset = true;
}

void dod3_freecam_add_drag_look(float dx_px, float dy_px)
{
    std::lock_guard<std::mutex> lk(s_ui_mu);
    s_ui.drag_dx += dx_px;
    s_ui.drag_dy += dy_px;
}

int dod3_freecam_take_ui_wheel() { return s_ui_wheel.exchange(0); }

bool dod3_freecam_keys_down(const int* keys, int n)
{
    for (int i = 0; i < n; i++) {
        /* the window's focus is asked only when the key is down: a frame of play costs the key's read */
        if (dod3_kbm_key_held(keys[i]) && dod3_kbm_window_focused()) return true;
        for (int j = 0; j < s_ntest_keys; j++)
            if (s_test_keys[j] == keys[i]) return true;
    }
    return false;
}

uint16_t dod3_freecam_pad_buttons() { return s_pad_buttons.load(std::memory_order_relaxed); }

bool dod3_freecam_take_pad_photo_toggle()
{
    std::lock_guard<std::mutex> lk(s_chord_mu);
    const uint64_t at = s_chord.photo.take(s_photo.load());
    return at && dod3_now_us() - at < kWantedFor;
}
