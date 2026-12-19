/*
 * The camera's stick, and the mouse as one.
 *
 * Sqex03GamePlayerController.SendOrder hands the pawn's native code the
 * camera stick as two floats, GetCameraMoveX() and GetCameraMoveY() -- the
 * right stick's GetAxis -- and that code turns the view by
 *
 *     yaw   += 3440 x X x dt^2   degrees a frame
 *     pitch -=   64 x Y x dt     degrees a frame (by where the pitch is)
 *
 * (dt the frame's time in seconds; SendOrder's fDelta is that in sixtieths)
 * with no dead zone, the yaw with no limit on the value (16 turns sixteen
 * times as fast), the pitch in proportion to it up to 1.5 at least:
 * measured from the view's rotation frame by frame with constant values in
 * place of the stick's. The pitch's rate is 65 degrees a second a unit of
 * Y around the level and eases into both ends of -48.2..+17.1 (kPitch,
 * measured at 30 frames a second). The two laws differ because the native
 * code (func_0095DA10) makes each frame's step value x fDelta x the title's
 * own sensitivity, in whole units of Unreal's rotation, and then divides
 * the yaw's, not the pitch's, by max(n / fDelta, 1), a number that grows as
 * the frame time shrinks (func_009621A8; the call RPCS3's frame-rate patch
 * replaces).
 *
 * The frame rate. The yaw's square is the title's: a turn speed in degrees
 * a second that is proportional to the frame time, right at the 30 frames a
 * second it was made for (113 degrees a second at full stick) and a quarter
 * of that at 120. The stick's X is scaled by (1/30) / dt, so it turns the
 * view as it does on the console at any rate above 30 (below, it is left
 * alone). The pitch's rate does not depend on the frame time and its Y is
 * not scaled. (It was, by the same factor, until 0.7.3: up and down ran
 * twice the console's speed at 60 frames a second, eight times at 240.)
 *
 * The pitch's steps. The view's pitch only stands on whole multiples of 4
 * units (0.022 degrees; the camera is placed from a sine table that the
 * pitch over 4 indexes), and a frame's step is rounded to them, down and
 * up differently. At 30 frames a second a step is many of them and the
 * rounding is lost in it; at high rates a step is a few, and the title's
 * own pitch went wrong: measured with the stick a little up (a value of
 * 0.033), the view stood still at 120 frames a second, and a little down
 * (0.055) it ran at 1.6 to 1.9 times its speed at 240; at 490, half up
 * turned it at 0.6 of its speed. So above 30 frames a second the port keeps
 * the pitch on course: it knows the change the stick and the mouse ask for
 * in the frame -- the rate above, times the title's up/down sensitivity
 * over its default and -1 when inverted, which the bridge reads off the
 * title's option object -- reads what the last frame made of the pitch off
 * the view, and asks for what is owed besides, at most two steps of it. A
 * course that has not moved the view for 12 frames although asked for a
 * step (the pitch at its limit, a camera that does not take the stick's Y)
 * is let go until the input stops or turns. Values from DOD3_CAM_TEST_FILE
 * are the title's own: no course is kept while they are not zero.
 *
 * DOD3_CAMERA_SPEED=original turns off both the yaw's scale and the pitch's
 * course. On the dragon neither is done: its camera has not been measured.
 *
 * The mouse. Its motion since the last frame is a turn in degrees; divided
 * by the yaw's constant and dt^2, or by the pitch's rate and dt, it is the
 * value that makes exactly that turn, added to the stick's. No stick is
 * imitated, so nothing of a stick's range or dead zone comes between the
 * hand and the view. The pitch's rate falls away towards the ends of its
 * range (the camera eases into them); it is read off the view's own pitch,
 * which the script reports every frame, so the mouse moves the view evenly
 * until the limit itself. On the dragon the pitch's value is still divided
 * by the dt^2 constants the port took the pitch's law to have before it was
 * measured at more than one frame rate (kPitchDragon), the dragon's camera
 * not having been measured at all.
 *
 * On the dragon in the sky, while its shooting cursor is on screen, the
 * mouse moves that cursor instead, and only what goes past the screen's
 * edge turns the view (src/patches/dragon_cursor.cpp).
 *
 * While the free camera flies (src/input/freecam.cpp) none of this reaches
 * the game: the mouse's motion is the free camera's, the stick's value is
 * zero, and the view is not one the mouse is turning.
 *
 *   DOD3_MOUSE=0           no mouse look (and the cursor is left alone)
 *   DOD3_MOUSE_SENS=<x>     1 is 0.05 degrees a count (default)
 *   DOD3_CAM_LOG=1          a line a frame: the view's rotation, the mouse's
 *                           and the test file's values, the stick's, the
 *                           frame's time, the X's scale; the Y given, the
 *                           title's up/down sensitivity, what the pitch's
 *                           course owes, and whether it is kept or let go
 *   DOD3_CAM_TEST_FILE=<path>  "x y" in the file is added to the two values,
 *                           to measure the camera with
 *   DOD3_MOUSE_TEST_FILE=<path>  "dx dy" in the file is added to the mouse's
 *                           counts every frame, the window's focus not needed
 *
 * The title's own camera settings (Controller Settings: left/right and
 * up/down inverted, their sensitivities) are applied after this, to the
 * mouse's share as to the stick's; the pitch's course allows for them.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include "input/camera.h"
#include "input/freecam.h"
#include "rsx_host_mouse.h"
#include "util.h"

namespace {

const float kYaw = 3440.0f;           /* degrees per unit of X per second squared */
const float kDegreesPerCount = 0.05f; /* at DOD3_MOUSE_SENS 1 */
const float kReferenceFrame = 1.0f / 30.0f;
const float kPitchStep = 4.0f * 360.0f / 65536.0f;   /* the view's pitch moves by 4 units at a time */

struct PitchPoint {
    float pitch, k;
};

/* The pitch's speed in degrees a second per unit of Y by the view's pitch in
 * degrees (it eases into both ends of -48.2..+17.1), measured at 30 frames a
 * second with the title's own up/down sensitivity at its default: setting 3
 * of 0..15, which the title keeps as (3 + 1) / 8. */
const PitchPoint kPitch[] = { { -48.0f, 6.0f },  { -46.5f, 10.2f }, { -43.5f, 18.1f }, { -40.5f, 24.1f },
                              { -37.5f, 30.0f }, { -31.5f, 39.5f }, { -25.5f, 48.2f }, { -19.5f, 55.0f },
                              { -13.5f, 60.7f }, { -7.5f, 63.8f },  { -1.5f, 65.5f },  { 4.5f, 65.0f },
                              { 10.5f, 62.4f },  { 13.5f, 59.5f },  { 17.0f, 48.0f } };
const float kPitchFloor = 10.0f;      /* no more gain than this near the ends */
const float kPitchSensitivity = 0.5f; /* the title's up/down sensitivity kPitch was measured at */

/* What the mouse took the pitch's law to be before it was measured at other
 * frame rates -- 2000..3000 x Y x dt^2 degrees -- kept for the dragon, whose
 * camera has not been measured. */
const PitchPoint kPitchDragon[] = { { -48.0f, 320.0f },  { -42.0f, 620.0f },  { -36.0f, 1560.0f },
                                    { -30.0f, 2150.0f }, { -18.0f, 2500.0f }, { -6.0f, 3000.0f },
                                    { 6.0f, 2900.0f },   { 12.0f, 2760.0f },  { 17.0f, 2000.0f } };
const float kPitchDragonFloor = 700.0f;

template <int n> float by_pitch(const PitchPoint (&table)[n], float least, float pitch)
{
    float k = table[n - 1].k;
    if (pitch <= table[0].pitch) {
        k = table[0].k;
    } else {
        for (int i = 1; i < n; i++)
            if (pitch < table[i].pitch) {
                const float t = (pitch - table[i - 1].pitch) / (table[i].pitch - table[i - 1].pitch);
                k = table[i - 1].k + t * (table[i].k - table[i - 1].k);
                break;
            }
    }
    return k < least ? least : k;
}

float pitch_rate(float pitch) { return by_pitch(kPitch, kPitchFloor, pitch); }

bool s_init;
bool s_mouse = true, s_fps_fix = true, s_log;
float s_sens = 1.0f;
const char* s_test_file;
const char* s_mouse_test_file;

float s_dt = kReferenceFrame;   /* this frame's time, seconds */
float s_scale = 1.0f;           /* the stick's X, for the frame rate */
float s_mouse_x, s_mouse_y;     /* the mouse's share of the two values this frame */
float s_test_x, s_test_y;
float s_stick_x, s_stick_y;     /* the title's own values, as last asked */
float s_given_y;                /* the Y last given back */
float s_view_pitch;             /* the gameplay view's pitch, degrees */
unsigned s_views;               /* gameplay views reported so far */
uint64_t s_frame_time;
std::atomic<uint64_t> s_mouse_time{ 0 };
std::atomic<uint64_t> s_frame_seen{ 0 };   /* s_frame_time, for other threads */

/* The pitch kept on the course the stick and the mouse ask for, above 30
 * frames a second (see the top). Degrees, the pitch's own sign (up is +). */
struct PitchCourse {
    bool on;             /* this frame: the pawn is Zero, the title's sensitivity is known */
    float gain;          /* the title's up/down sensitivity, negative when inverted */
    float asked;         /* the change this frame's value asks for, owed included */
    float owed;          /* asked for in earlier frames and not made */
    float last_want;     /* the last frame's own change, for its direction */
    float from;          /* the view's pitch as the frame began */
    unsigned views;      /* s_views then */
    int stuck;           /* frames in a row asked for a step and not moved */
    bool held;           /* given up until the input stops or turns (the pitch's limit, a locked camera) */
} s_course;

const float kOwedMost = 2.0f * kPitchStep;
const int kStuckFrames = 12;

/* At the head of a frame: what the last frame's value made of the pitch,
 * and what of it is still owed; then whether this frame keeps the course. */
void course_frame(bool on, float gain)
{
    PitchCourse& c = s_course;
    if (c.asked != 0.0f && s_views != c.views) {
        const float made = s_view_pitch - c.from;
        c.owed = c.asked - made;
        if (c.owed > kOwedMost) c.owed = kOwedMost;
        if (c.owed < -kOwedMost) c.owed = -kOwedMost;
        c.stuck = made == 0.0f && fabsf(c.asked) >= kPitchStep ? c.stuck + 1 : 0;
        if (c.stuck >= kStuckFrames) {
            c.held = true;
            c.owed = 0.0f;
        }
    } else {
        c.owed = 0.0f;
        c.stuck = 0;
    }
    c.asked = 0.0f;
    c.from = s_view_pitch;
    c.views = s_views;
    c.on = on && gain != 0.0f;
    c.gain = gain;
    if (!c.on) {
        c.owed = 0.0f;
        c.held = false;
        c.last_want = 0.0f;
    }
}

/* The value that makes the pitch change by what `y` asks for (as the title
 * would at 30 frames a second) plus what is owed. */
float course_value(float y)
{
    PitchCourse& c = s_course;
    if (!c.on) return y;
    if (y == 0.0f) {
        c.owed = 0.0f;
        c.held = false;
        c.last_want = 0.0f;
        c.asked = 0.0f;
        return 0.0f;
    }
    const float k = pitch_rate(s_view_pitch) * (c.gain / kPitchSensitivity) * s_dt;   /* degrees a unit, down for + */
    const float want = -k * y;
    if (want * c.last_want < 0.0f) {   /* turned: what was owed was the other way's */
        c.owed = 0.0f;
        c.held = false;
    }
    c.last_want = want;
    if (c.held) {
        c.asked = 0.0f;
        return y;
    }
    c.asked = want + c.owed;
    return -c.asked / k;
}

/* The dragon's shooting cursor (src/patches/dragon_cursor.cpp): while it is on
 * screen, the mouse moves it and only what goes past the screen's edge turns
 * the view. A count moves it about as far across the screen as it turns the
 * view (0.05 degrees of a view some 70 degrees wide), the same distance up
 * as across. */
const float kCursorPerCount = 0.0007f;   /* of the screen's width, at DOD3_MOUSE_SENS 1 */
const float kScreenAspect = 16.0f / 9.0f;
uint64_t s_cursor_time;                  /* when the cursor last took the mouse */
float s_spill_x, s_spill_y;              /* counts past the screen's edge, for the view */

void read_camera_settings()
{
    const char* speed = getenv("DOD3_CAMERA_SPEED");
    s_fps_fix = !speed || strcmp(speed, "original") != 0;

    s_sens = 1.0f;
    if (const char* e = getenv("DOD3_MOUSE_SENS")) {
        const double v = atof(e);
        if (v > 0.01 && v < 100.0) s_sens = (float)v;
    }
}

void init()
{
    if (s_init) return;
    s_init = true;
    if (const char* e = getenv("DOD3_MOUSE")) s_mouse = strcmp(e, "0") != 0;
    read_camera_settings();
    s_log = getenv("DOD3_CAM_LOG") != nullptr;
    s_test_file = getenv("DOD3_CAM_TEST_FILE");
    s_mouse_test_file = getenv("DOD3_MOUSE_TEST_FILE");
}

/* The mouse's counts since the last call, and DOD3_MOUSE_TEST_FILE's. */
void take_mouse(int* dx, int* dy)
{
    rsx_host_mouse_take_motion(dx, dy);
    if (!s_mouse_test_file) return;
    int a[2] = { 0, 0 };
    if (FILE* f = fopen(s_mouse_test_file, "r")) {
        if (fscanf(f, "%d %d", &a[0], &a[1]) < 2) a[0] = a[1] = 0;
        fclose(f);
    }
    *dx += a[0];
    *dy += a[1];
}

}  // namespace

/* The frame's fDelta, at the head of the camera's part of SendOrder: the
 * mouse's motion since the last one becomes this frame's share. */
void dod3_camera_frame(float delta, int dragon, float pitch_gain)
{
    init();
    const uint64_t t = dod3_now_us();
    const bool stale = t - s_frame_time > 250000;   /* the camera was not ours for a while: a menu, a cutscene */
    s_frame_time = t;
    s_frame_seen.store(t, std::memory_order_relaxed);
    float dt = delta / 60.0f;   /* SendOrder's fDelta is in sixtieths of a second */
    if (!(dt > 0.0005f)) dt = 0.0005f;
    if (dt > 0.1f) dt = 0.1f;
    s_dt = dt;
    /* Zero's camera is the one measured; the dragon's stick is left as the title has it. */
    const bool fix = s_fps_fix && !dragon && dt < kReferenceFrame;
    s_scale = fix ? kReferenceFrame / dt : 1.0f;
    if (dod3_freecam_active()) {   /* the free camera has the mouse and the view */
        s_mouse_x = s_mouse_y = 0.0f;
        s_test_x = s_test_y = 0.0f;
        course_frame(false, 0.0f);
        return;   /* its motion since the last frame is the free camera's */
    }

    int dx = 0, dy = 0;
    if (s_mouse && t - s_cursor_time < 100000) {   /* the dragon's cursor has the mouse: what went past the edge */
        dx = (int)s_spill_x;
        dy = (int)s_spill_y;
        s_spill_x -= (float)dx;
        s_spill_y -= (float)dy;
    } else if (s_mouse) {
        take_mouse(&dx, &dy);
    }
    if (stale) dx = dy = 0;
    const float degrees = s_sens * kDegreesPerCount;
    s_mouse_x = (float)dx * degrees / (kYaw * dt * dt);
    s_mouse_y = dragon ? (float)dy * degrees / (by_pitch(kPitchDragon, kPitchDragonFloor, s_view_pitch) * dt * dt)
                       : (float)dy * degrees / (pitch_rate(s_view_pitch) * dt);
    if (dx || dy) s_mouse_time.store(t, std::memory_order_relaxed);

    if (s_test_file) {
        static uint64_t next;
        if (t >= next) {
            next = t + 20000;
            float a[2] = { 0, 0 };
            if (FILE* f = fopen(s_test_file, "r")) {
                if (fscanf(f, "%f %f", &a[0], &a[1]) < 1) a[0] = a[1] = 0;
                fclose(f);
            }
            s_test_x = a[0];
            s_test_y = a[1];
        }
    }
    /* the test file's values measure the title's own camera: no course kept meanwhile */
    course_frame(fix && !stale && s_test_x == 0.0f && s_test_y == 0.0f, pitch_gain);
}

bool dod3_camera_cursor_motion(float* dx, float* dy)
{
    init();
    *dx = *dy = 0.0f;
    if (!s_mouse || dod3_freecam_active()) return false;
    const uint64_t t = dod3_now_us();
    const bool fresh = t - s_cursor_time < 250000;   /* at the cursor's first frame, the motion before was the view's */
    s_cursor_time = t;
    int mx = 0, my = 0;
    take_mouse(&mx, &my);
    if (!fresh) {
        s_spill_x = s_spill_y = 0.0f;
        return false;
    }
    if (mx || my) s_mouse_time.store(t, std::memory_order_relaxed);
    *dx = (float)mx * s_sens * kCursorPerCount;
    *dy = (float)my * s_sens * kCursorPerCount * kScreenAspect;
    return mx || my;
}

void dod3_camera_cursor_spill(float dx, float dy)
{
    s_spill_x += dx / (s_sens * kCursorPerCount);
    s_spill_y += dy / (s_sens * kCursorPerCount * kScreenAspect);
}

int dod3_camera_active() { return s_mouse_x != 0.0f || s_mouse_y != 0.0f || s_test_x != 0.0f || s_test_y != 0.0f; }

float dod3_camera_axis(int axis, float stick)
{
    if (dod3_freecam_active()) return 0.0f;   /* the play camera is not the player's to turn meanwhile */
    if (axis == 0) {
        s_stick_x = stick;
        return stick * s_scale + s_mouse_x + s_test_x;
    }
    s_stick_y = stick;
    s_given_y = course_value(stick + s_mouse_y) + s_test_y;
    return s_given_y;
}

void dod3_camera_view(int pitch, int yaw, int gameplay)
{
    init();
    const float p = (float)(int16_t)pitch * (360.0f / 65536.0f);
    if (gameplay) {
        s_view_pitch = p;
        s_views++;
    }
    if (!s_log) return;
    static uint64_t t0;
    static int last, turns;
    const uint64_t t = dod3_now_us();
    if (!t0) t0 = t;
    yaw &= 0xFFFF;
    if (yaw - last > 32768) turns--;
    if (yaw - last < -32768) turns++;
    last = yaw;
    fprintf(stderr,
            "[cam] %.4f yaw %.3f pitch %.3f add %.3f %.3f base %.3f %.3f dt %.5f scale %.2f %s y %.3f gain %.3f "
            "owed %.4f%s\n",
            (double)(t - t0) / 1e6, (yaw + turns * 65536) * 360.0 / 65536.0, (double)p, (double)(s_mouse_x + s_test_x),
            (double)(s_mouse_y + s_test_y), (double)s_stick_x, (double)s_stick_y, (double)s_dt, (double)s_scale,
            gameplay ? "game" : "other", (double)s_given_y, (double)s_course.gain, (double)s_course.owed,
            s_course.on ? (s_course.held ? " held" : " kept") : "");
}

unsigned long long dod3_camera_mouse_time() { return s_mouse_time.load(std::memory_order_relaxed); }

unsigned long long dod3_camera_frame_time() { return s_frame_seen.load(std::memory_order_relaxed); }

void dod3_camera_take_mouse(int* dx, int* dy)
{
    init();
    take_mouse(dx, dy);
}

void dod3_camera_reload() { read_camera_settings(); }
