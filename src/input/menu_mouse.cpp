/*
 * The mouse in the game's menus.
 *
 * The game's menus are its own UnrealScript (Sqex03GameHUD* classes): each
 * reads the pad through Sqex03GameInput's natives (IsRepeat, IsToggle: the
 * D-pad, Cross, Circle) and draws its sprites from a layout. None reads a
 * mouse -- the engine's mouse axes and GetMousePosition are there, unused.
 * But nearly every menu draws its selection the same way: a call to
 * Sqex03GameHUDCommon.DrawCursor with the selected entry's place (its
 * middle, from the layout) and one of six lengths of the cursor's bar,
 * whose sprites (HUD_COMMON.menu.cursor) are a 432x53 bar centred there,
 * 0.75, 0.825, 1, 1.12, 1.5 or 2.32 times as long. tools/menu_patch.py has
 * that function hand the place and the length to the port (bridge 36), and
 * each of its callers say first which menu it is and whether its cursor
 * moves up and down or left and right (bridge 35).
 *
 * So the entry under the cursor is known, and the pointer is over it or not.
 * In most menus the port then sets the selection itself: the script hands
 * over the menu's own index variable and the entries' count each frame
 * before it places the cursor, and takes back the entry the pointer is on
 * (bridges 39 and 40), with the cursor's sound once; the other entries'
 * places come from the menu's layout, one asked a frame (41-43), or for the
 * port's own rows past the layout's from their spacing. The entry the
 * pointer is nearest is the one (between two, the nearer). The port's
 * Graphics and System pages are a list as on a PC: any row on screen is
 * pointed at (the keys' scrolling margin is off while the mouse is used),
 * and the wheel scrolls the page a row a notch, the selection then the row
 * under the pointer (or kept on screen). Where that is
 * not done -- lists that scroll by logic of their own, a selection a manager
 * keeps -- moving the mouse over another entry presses the D-pad towards it,
 * one press at a time, each followed by the cursor's new place, until the
 * bar is under the pointer: meanwhile the cursor is not drawn and the
 * cursor's sound is held back (bridge 36's answer, 44), and one sound is
 * played at the end (45). A press that does not move the cursor (the end of
 * a list) ends it; one that sends it the other way (a list that wraps
 * around) is undone. The mouse has to move for any of it: a pointer left
 * where it is never fights the keys, and a key pressed drops what the
 * mouse asked for.
 *
 * A left click on the cursor's entry is Cross; on another entry it is
 * Cross once the cursor gets there; outside the menu's entries it is
 * nothing. On a Settings page the selected row's value has an arrow each
 * side (their places come from the script too, bridge 37): a click on one
 * is the D-pad's left or right, a step of the value. A right click is
 * Circle (back), and the wheel presses up and down (lists, pages). Where no
 * menu draws the cursor -- a result screen, the Press Start of the title,
 * a cutscene -- a left click is Cross. The pause menu's pages
 * (bridge 46 says which is at rest) take clicks on what they show: the
 * first page's two ways (Zero's combos above, the items below), the arrows
 * back to it, the weapons' arrows on the combos' page, and on the items'
 * page the item either side (a step of the list, which slides) and the one
 * in the middle (used); a click elsewhere on them does nothing. There the
 * wheel goes through the list (items, weapons), and on the first page from
 * page to page. Pointing alone chooses nothing on them: the item list
 * slides under the pointer, so an item pointed at would keep it going. In play (the
 * script hands the camera's stick over: src/input/camera.cpp) the mouse is
 * the camera's again, captured and hidden, and its buttons the bindings';
 * but the pause screen says each frame what it shows (bridge 38), and while
 * it shows anything the mouse is the menus', though the script goes on
 * handing the camera's stick over behind it.
 *
 * The pointer itself is the system's, shown in a menu until a key or a pad
 * button is pressed (and again when the mouse moves), and elsewhere for a
 * moment after the mouse moves. Its place over the window is mapped into the
 * frame as the present lays it out (rsx_present_window_to_frame) and into
 * the HUD's 1280x720 as the Aspect Ratio setting fits it (hud_aspect.cpp).
 *
 *   DOD3_MENU_MOUSE=0      the menus are the keys' alone (the mouse stays
 *                          captured as before); DOD3_MOUSE=0 leaves the mouse
 *                          out altogether
 *   DOD3_MENU_MOUSE_LOG=1  each menu, cursor, move towards the pointer and
 *                          click, and the mode as it changes
 *   DOD3_MOUSE_FILE=<path> tests: the pointer through a file -- a line
 *                          "<x> <y> <buttons> [<wheel>]", x and y fractions
 *                          of the window, or "hud <x> <y> <buttons> [<wheel>]"
 *                          in the HUD's 1280x720; buttons 1 left, 2 right; the
 *                          wheel's notches count once each time the line
 *                          changes. It stands for the system's pointer whether
 *                          or not the window is in front.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include <mutex>
#include <string>
#include "input/camera.h"
#include "input/freecam.h"
#include "input/menu_mouse.h"
#include "cursor_data.h"   /* gen/: kCursorPng, from src/res/cursor.png (tools/make_cursor.py) */
#include "patches/hud_aspect.h"
#include "patches/prompts.h"   /* dod3_png_rgba */
#include "rsx_draw_engine.h"   /* rsx_present_window_to_frame */
#include "rsx_host_mouse.h"
#include "util.h"

namespace {

/* CELL_PAD_CTRL_* */
const uint16_t kUp = 1 << 4, kRight = 1 << 5, kDown = 1 << 6, kLeft = 1 << 7, kCircle = 1 << 13, kCross = 1 << 14;
enum { kAxisNone = 0, kAxisVertical = 1, kAxisHorizontal = 2, kPlayGlyphs = 4 };

const uint64_t kMenuRecent = 200000;   /* us: a cursor drawn this lately means a menu is up */
const uint64_t kPlayRecent = 200000;   /* us: the camera's stick handed over this lately means play */
/* us: the menu-key prompts stay this long after the last cursor that wanted
 * them. A change of menu (the Database, and the same elsewhere) draws no
 * cursor for longer than kMenuRecent, and the stick may still be handed over
 * through that gap. kMenuGlyphPlay: the stick handed over this long, with no
 * menu, is play and the play keys may show. A shorter run is still the gap. */
const uint64_t kMenuGlyphHold = 1500000;
const uint64_t kMenuGlyphPlay = 1000000;
const uint64_t kShownAfterMove = 2500000;   /* us: outside a menu, the pointer shows this long after a move */
const uint64_t kFresh = 80000;         /* us: a cursor drawn this lately is still the menu's */
const float kHalfHeight = 18.0f;       /* half an entry's height: the menus' rows are 36 apart */
const float kSideSlack = 48.0f;        /* how far beside the bar the pointer is still in line with the entries */
const int kMostSteps = 40;
const float kArrowReach = 22.0f;       /* how far from an arrow's place a click is on it */

/* The bar's half length for each length type (HUD_COMMON.menu.cursor's
 * sprites 2, 4 .. 12: 432 texels times their scale, centred). */
const float kHalfLength[6] = { 216.0f * 0.75f, 216.0f * 0.825f, 216.0f, 216.0f * 1.12f, 216.0f * 1.5f, 216.0f * 2.32f };

bool s_on, s_mouse_look, s_log, s_log_more;   /* DOD3_MENU_MOUSE_LOG=1, 2 */

/* ---- what the script said (its thread) ---- */

struct Cursor {
    int id = 0, axis = kAxisNone;
    bool play_glyphs = false;   /* the menu shows the buttons' uses in play (the controller settings) */
    int hint = 0, flags = 0;    /* bridge 35's: the entries' spacing where the port works it out, kFlagRows */
    int sel = -1;               /* the menu's index variable, where the port sets it (bridge 39) */
    int top = -1;               /* kFlagRows: the port's page's first row shown as the cursor was drawn */
    float x = 0, y = 0;
    int type = 0;
    bool arrow[2] = { false, false };   /* the selected row's value arrows, left and right: drawn, */
    float ax[2] = { 0, 0 }, ay[2] = { 0, 0 };   /* and where */
    uint64_t t = 0;        /* when it was drawn */
    unsigned count = 0;    /* cursors drawn so far */
};
std::mutex s_mu;
Cursor s_cur;                 /* the menu's: the last drawn in the last whole frame */
Cursor s_frame_cur;           /* the last drawn so far in this frame */
bool s_frame_has;             /* this frame has drawn one */
uint64_t s_hud_begin_at;      /* the HUD's last begin (a frame of the HUD: dod3_menu_mouse_hud_begin) */
std::atomic<uint64_t> s_open_at{ 0 };   /* the pause screen last showed something */
std::atomic<int> s_open_kind{ 0 };       /* what (bridge 38): 1 the pause menu, 5 the rhythm game's */
/* The pause menu's pages, as drawn (bridge 46): when, and how far slid */
struct PausePage {
    uint64_t t = 0;
    float x = 0, y = 0;
};
enum { kPageFirst = 0, kPageCombos = 3, kPageItems = 12 };
PausePage s_page[3];   /* the first, the combos, the items */
int page_slot(int page) { return page == kPageFirst ? 0 : page == kPageCombos ? 1 : page == kPageItems ? 2 : -1; }
const int kPageOf[3] = { kPageFirst, kPageCombos, kPageItems };
/* What a click on a page does, where (the HUD's 1280x720, the page at rest) */
struct PauseSpot {
    int page;
    float x0, y0, x1, y1;
    uint16_t bit;
    const char* what;
};
const PauseSpot kPauseSpots[] = {
    { kPageFirst, 495, 95, 785, 320, kUp, "Zero's combos" },
    { kPageFirst, 495, 395, 785, 625, kDown, "the items" },
    { kPageCombos, 595, 555, 685, 625, kDown, "back to the first page" },
    { kPageCombos, 388, 226, 440, 274, kLeft, "the weapon before" },
    { kPageCombos, 840, 226, 892, 274, kRight, "the next weapon" },
    { kPageItems, 595, 95, 685, 160, kUp, "back to the first page" },
    { kPageItems, 580, 170, 700, 310, kCross, "the item in the middle: used" },
    { kPageItems, 435, 180, 535, 300, kLeft, "the item before" },
    { kPageItems, 742, 180, 842, 300, kRight, "the next item" },
    { kPageItems, 450, 328, 500, 372, kLeft, "the item before (its arrow)" },
    { kPageItems, 778, 328, 828, 372, kRight, "the next item (its arrow)" },
};
int s_side_queue;          /* the wheel's notches on a page's list, not pressed yet: + the one before */
uint64_t s_side_next;      /* not before then (the list slides after each) */
int s_next_id, s_next_axis;   /* bridge 35's, for the next cursor */
std::atomic<bool> s_in_menu{ false };
std::atomic<bool> s_menu_glyphs{ false };   /* prompts may show the menu keys */
uint64_t s_glyphs_until;                    /* menu-key prompts until then; 0 once dropped */
uint64_t s_play_since;                      /* the stick handed over since then; 0 while it is not */

/* The menus whose selection the port sets itself (bridges 39 to 43), by
 * their numbers. */
const int kMenus = 64, kEntries = 48;
const int kFlagRows = 1;   /* the port's Graphics and System pages: only rows that keep the page where it is */
struct Direct {
    uint64_t t = 0;              /* the script last handed its index over */
    int sel = -1, count = 0;     /* the index (the cursor's entry) and the entries */
    bool known[kEntries] = {};   /* the entries' places: from the layout, asked one a frame, or seen */
    float ex[kEntries] = {}, ey[kEntries] = {};
    int survey = 0, asked = -1;  /* the next entry to ask the place of, the one asked this frame */
    bool slot_ok = false;        /* kFlagRows: where the first row shown is drawn */
    float slot0 = 0, slot_x = 0;
};
/* The wheel over the port's pages: rows to scroll (+ up), and the pointer then */
int s_rows_menu = -1, s_rows_wheel;
bool s_rows_have;
float s_rows_px, s_rows_py;
std::atomic<bool> s_pointing{ false };   /* the mouse was used in a menu since the last key */
Direct s_direct[kMenus];
int s_survey_menu;                     /* the menu whose entry's place was asked this frame */
int s_frame_hint;                      /* the port's pages' row spacing, as last seen */
int s_want_menu = -1, s_want_k = -1;   /* the entry the pointer is on, for the script to set (the poll writes) */
uint64_t s_want_at;
bool s_sound_now, s_unmute_once;       /* steps done: the cursor's sound once, not held back */
std::atomic<bool> s_hide{ false }, s_mute{ false };   /* the D-pad's steps under way */

/* ---- the poll's own (the pad's thread, under kbm.cpp's lock) ---- */

/* The test file's pointer */
struct TestPointer {
    std::string path, last;
    uint64_t read_at = 0;
    bool have = false, hud = false;
    float x = 0, y = 0;
    unsigned buttons = 0;
    int wheel = 0;   /* not taken yet */
} s_test;

float s_px, s_py;            /* the pointer, HUD units */
bool s_had;                  /* it was over the window at the last poll */
uint64_t s_moved_at;         /* when it last moved */
bool s_shown;                /* in a menu: shown from a move of the mouse until a key is pressed */
bool s_click;                /* a click waits for the cursor to reach the pointer */
int s_click_k = -1;          /* a click on an entry the port is setting: Cross once it is the selection */
uint64_t s_click_at;
bool s_hover_pending;        /* the pointer moved in a menu whose entries' places are not all known yet */
bool s_keys_was;
unsigned s_buttons_was;
bool s_cross_held, s_circle_held;   /* a click held down, for as long as it is */
int s_wheel_queue;           /* notches not pressed yet: + up, - down */
int s_mode = -1;             /* 0 play, 1 menu, 2 other */
int s_mode_was = -1;         /* at the poll before */
int s_id_was = -1;

/* One press of a D-pad direction or of Cross: down for two polls and 20 ms
 * at least (the game reads the pad once a frame), then up as long; a move's
 * press then waits for the menu to draw its cursor again. */
enum { kIdle, kDown_, kUp_, kSettle };
struct Pulse {
    uint16_t bit = 0;
    int phase = kIdle;
    int polls = 0;
    uint64_t since = 0;
    bool feedback = false;   /* wait for the cursor after it */
    unsigned cursors = 0;    /* s_cur.count as it was let go */
    unsigned seen = 0;       /* the last cursor looked at while settling, */
    float lx = 0, ly = 0;    /* where it was, */
    int still = 0;           /* and for how many cursors it has not moved */
} s_pulse;

/* A move of the cursor towards the pointer. */
struct Run {
    bool on = false;
    uint16_t dir = 0;
    float from_x = 0, from_y = 0;   /* the cursor before the last press */
    int steps = 0;
    bool back = false;   /* the last press went back (a wrap, or past the pointer): done after it */
    bool wrap = false;   /* that was a wrap undone */
} s_run;
/* The last move that went nowhere: not tried again from the same place the
 * same way until the cursor is somewhere else (a list's end; a list that
 * scrolls under a cursor that stays) */
struct {
    int id = -1;
    uint16_t dir = 0;
    float x = 0, y = 0;
} s_blocked;

const char* dir_name(uint16_t d)
{
    return d == kUp ? "up" : d == kDown ? "down" : d == kLeft ? "left" : d == kRight ? "right" : d == kCross ? "cross" : "?";
}

void read_test(uint64_t now)
{
    if (s_test.path.empty() || now - s_test.read_at < 20000) return;
    s_test.read_at = now;
    FILE* f = fopen(s_test.path.c_str(), "rb");
    if (!f) return;
    char line[160] = "";
    const bool got = fgets(line, sizeof line, f) != nullptr;
    fclose(f);
    if (!got || s_test.last == line) return;
    s_test.last = line;
    float x = 0, y = 0;
    unsigned b = 0;
    int w = 0;
    const bool hud = !strncmp(line, "hud", 3);
    const int n = sscanf(line + (hud ? 3 : 0), "%f %f %u %d", &x, &y, &b, &w);
    if (n < 2) {
        s_test.have = false;
        return;
    }
    s_test.have = true;
    s_test.hud = hud;
    s_test.x = x;
    s_test.y = y;
    s_test.buttons = n >= 3 ? b : 0;
    if (n >= 4) s_test.wheel += w;
    if (s_log)
        fprintf(stderr, "[menu mouse] DOD3_MOUSE_FILE: %s%.3f %.3f buttons %u wheel %d\n", hud ? "hud " : "", (double)x,
                (double)y, s_test.buttons, n >= 4 ? w : 0);
}

/* The pointer in the HUD's 1280x720, and its buttons; false when it is not
 * over the window (or the window is not in front). */
bool pointer(bool focused, float* hx, float* hy, unsigned* buttons)
{
    float wx = 0, wy = 0;
    unsigned b = 0;
    if (s_test.have) {
        b = s_test.buttons;
        if (s_test.hud) {
            *hx = s_test.x;
            *hy = s_test.y;
            *buttons = b;
            return true;
        }
        wx = s_test.x;
        wy = s_test.y;
    } else if (!focused || !rsx_host_mouse_pointer(&wx, &wy, &b)) {
        return false;
    }
    float fx = 0, fy = 0;
    if (!rsx_present_window_to_frame(wx, wy, &fx, &fy)) return false;
    dod3_hud_from_frame(fx * 1280.0f, fy * 720.0f, hx, hy);
    *buttons = b;
    return true;
}

/* The cursor's entry, HUD units: its bar. In a row of entries side by side
 * (a Yes/No window) the bar is longer than the room each has -- Yes and No
 * are 320 apart under a 324 bar -- so there an entry is half its bar wide. */
void bar(const Cursor& c, float r[4])
{
    float half = kHalfLength[c.type >= 0 && c.type < 6 ? c.type : 0];
    if (c.axis == kAxisHorizontal) half *= 0.5f;
    r[0] = c.x - half;
    r[1] = c.y - kHalfHeight;
    r[2] = c.x + half;
    r[3] = c.y + kHalfHeight;
}

bool inside(const float r[4], float x, float y) { return x >= r[0] && x <= r[2] && y >= r[1] && y <= r[3]; }

/* The direction from the cursor's bar to the pointer along the menu's axis;
 * 0 when the pointer is on the bar or not in line with the entries. */
uint16_t towards(const Cursor& c, float x, float y)
{
    float r[4];
    bar(c, r);
    if (c.axis == kAxisVertical) {
        if (x < r[0] - kSideSlack || x > r[2] + kSideSlack) return 0;
        return y < r[1] ? kUp : y > r[3] ? kDown : 0;
    }
    if (c.axis == kAxisHorizontal) {
        if (y < r[1] - 2 * kHalfHeight || y > r[3] + 2 * kHalfHeight) return 0;
        return x < r[0] ? kLeft : x > r[2] ? kRight : 0;
    }
    return 0;
}

uint16_t opposite(uint16_t d) { return d == kUp ? kDown : d == kDown ? kUp : d == kLeft ? kRight : kLeft; }

void pulse(uint16_t bit, bool feedback, uint64_t now)
{
    s_pulse.bit = bit;
    s_pulse.phase = kDown_;
    s_pulse.polls = 0;
    s_pulse.since = now;
    s_pulse.feedback = feedback;
}

/* The pulse's bit this poll (0 when up), and its phase moved on. */
uint16_t pulse_step(uint64_t now, const Cursor& c)
{
    const unsigned cursors = c.count;
    Pulse& p = s_pulse;
    switch (p.phase) {
    case kDown_:
        if (++p.polls >= 3 && now - p.since >= 20000) {
            p.phase = kUp_;
            p.polls = 0;
            p.since = now;
        }
        return p.bit;
    case kUp_:
        if (++p.polls >= 3 && now - p.since >= 20000) {
            p.phase = p.feedback ? kSettle : kIdle;
            p.cursors = p.seen = cursors;
            p.lx = c.x;
            p.ly = c.y;
            p.still = 0;
            p.since = now;
        }
        return 0;
    case kSettle:   /* the menu has taken the press in: two cursors drawn since, and it has come to rest
                     * (some glide it to its new place over a few frames) */
        if (cursors != p.seen) {
            p.still = fabsf(c.x - p.lx) < 0.5f && fabsf(c.y - p.ly) < 0.5f ? p.still + 1 : 0;
            p.seen = cursors;
            p.lx = c.x;
            p.ly = c.y;
        }
        if ((cursors - p.cursors >= 2 && p.still >= 2) || now - p.since > 300000) p.phase = kIdle;
        return 0;
    default: return 0;
    }
}

void end_run(const char* why)
{
    if (s_run.on && s_log) fprintf(stderr, "[menu mouse] move ends after %d step(s): %s\n", s_run.steps, why);
    s_run = Run();
    s_click = false;
}

/* The steps' own sounds were held back: one for the move, if the cursor moved. */
void moved_sound(int moves)
{
    if (moves <= 0) return;
    std::lock_guard<std::mutex> lk(s_mu);
    s_sound_now = true;
}

/* The move towards the pointer, once the last press has been taken in. */
void run_step(const Cursor& c, bool moved, uint64_t now)
{
    float r[4];
    bar(c, r);
    if (inside(r, s_px, s_py)) {
        if (s_click) {
            if (s_log) fprintf(stderr, "[menu mouse] at the pointer: the click's Cross\n");
            pulse(kCross, false, now);
        }
        if (s_run.on) moved_sound(s_run.steps);
        end_run("on the pointer");
        return;
    }
    uint16_t dir = towards(c, s_px, s_py);
    if (s_run.on) {
        const float dx = c.x - s_run.from_x, dy = c.y - s_run.from_y;
        const bool went = fabsf(dx) > 1.0f || fabsf(dy) > 1.0f;
        if (s_run.back) {
            if (s_run.wrap) {   /* the list's end, that way: not again from here (a wrap there and back each move) */
                s_blocked.id = c.id;
                s_blocked.dir = s_run.dir;   /* (the way the move went: its last press was the other) */
                s_blocked.x = c.x;
                s_blocked.y = c.y;
            }
            moved_sound(s_run.steps - 1);   /* (the last press and its undoing: no move) */
            end_run(s_run.wrap ? "a wrap undone" : "on the nearer entry");
            return;
        }
        if (!went) {
            s_blocked.id = c.id;
            s_blocked.dir = s_run.dir;
            s_blocked.x = c.x;
            s_blocked.y = c.y;
            moved_sound(s_run.steps - 1);   /* (the last press moved nothing) */
            end_run("the cursor did not move");
            return;
        }
        const bool wrapped = (s_run.dir == kDown && dy < 0) || (s_run.dir == kUp && dy > 0) ||
                             (s_run.dir == kRight && dx < 0) || (s_run.dir == kLeft && dx > 0);
        if (wrapped) {   /* round to the other end: back once */
            s_run.back = true;
            s_run.wrap = true;
            s_run.from_x = c.x;
            s_run.from_y = c.y;
            pulse(opposite(s_run.dir), true, now);
            if (s_log) fprintf(stderr, "[menu mouse] the list wrapped: %s once\n", dir_name(opposite(s_run.dir)));
            return;
        }
        if (dir && dir != s_run.dir) {   /* past the pointer, which is between two entries: the nearer */
            const bool across = c.axis == kAxisHorizontal;
            const float was = fabsf((across ? s_px : s_py) - (across ? s_run.from_x : s_run.from_y));
            const float now_at = fabsf((across ? s_px : s_py) - (across ? c.x : c.y));
            if (was < now_at) {
                s_run.back = true;
                s_run.from_x = c.x;
                s_run.from_y = c.y;
                pulse(opposite(s_run.dir), true, now);
                if (s_log) fprintf(stderr, "[menu mouse] past the pointer: back to the nearer entry\n");
                return;
            }
            moved_sound(s_run.steps);
            end_run("past the pointer");
            return;
        }
        if (!dir) {
            end_run("the pointer is out of line");
            return;
        }
        if (s_run.steps >= kMostSteps) {
            end_run("too many steps");
            return;
        }
    } else {
        if (!moved || !dir) {
            s_click = false;
            return;
        }
        if (s_blocked.id == c.id && s_blocked.dir == dir && fabsf(s_blocked.x - c.x) < 1.0f &&
            fabsf(s_blocked.y - c.y) < 1.0f) {
            s_click = false;
            return;
        }
        s_run.on = true;
        s_run.dir = dir;
        if (s_log)
            fprintf(stderr, "[menu mouse] menu %d: the pointer at %.0f,%.0f, the cursor at %.0f,%.0f: %s\n", c.id,
                    (double)s_px, (double)s_py, (double)c.x, (double)c.y, dir_name(dir));
    }
    s_run.from_x = c.x;
    s_run.from_y = c.y;
    s_run.steps++;
    pulse(dir, true, now);
}

/* The entry under the pointer in a menu the port sets the selection of: its
 * index; -1 off the entries; -2 the entries' places are not all known yet.
 * The nearest along the menu's axis, as far as half the way to its
 * neighbours, and beside it as far as the cursor's bar reaches. */
int direct_entry(const Cursor& c, const Direct& d, float px, float py)
{
    if ((c.flags & kFlagRows) && c.hint > 0) {   /* the port's pages: the rows on screen, from the first shown */
        int top = 0, shown = 0, rows = 0;
        if (!d.slot_ok || !dod3_settings_page_view(&top, &shown, &rows)) return -2;
        if (fabsf(px - d.slot_x) > kHalfLength[c.type >= 0 && c.type < 6 ? c.type : 0] + kSideSlack) return -1;
        const int j = (int)lroundf((py - d.slot0) / (float)c.hint);
        if (j < 0 || j >= shown || top + j >= rows) return -1;
        if (s_log_more) fprintf(stderr, "[menu mouse] menu %d: row %d on screen (the page from %d)\n", c.id, j, top);
        return dod3_settings_row_keeps_page(top + j) ? top + j : -1;
    }
    const int n = d.count < kEntries ? d.count : kEntries;
    if (n <= 0 || c.sel < 0 || c.sel >= n) {
        if (s_log_more) fprintf(stderr, "[menu mouse] menu %d: %d entries, the cursor's %d: no entry\n", c.id, n, c.sel);
        return -1;
    }
    float ex[kEntries], ey[kEntries];
    for (int k = 0; k < n; k++) {
        if (k == c.sel) {
            ex[k] = c.x;
            ey[k] = c.y;
        } else if (c.hint) {   /* the port's rows: evenly spaced from the cursor's */
            ex[k] = c.x + (c.axis == kAxisHorizontal ? (float)((k - c.sel) * c.hint) : 0.0f);
            ey[k] = c.y + (c.axis == kAxisHorizontal ? 0.0f : (float)((k - c.sel) * c.hint));
        } else if (d.known[k]) {
            ex[k] = d.ex[k];
            ey[k] = d.ey[k];
        } else {
            if (s_log_more) fprintf(stderr, "[menu mouse] menu %d: entry %d's place not known yet\n", c.id, k);
            return -2;
        }
    }
    const bool across = c.axis == kAxisHorizontal;
    const float* a = across ? ex : ey;   /* along the axis */
    const float* b = across ? ey : ex;   /* beside it */
    const float pa = across ? px : py, pb = across ? py : px;
    int best = -1;
    float bd = 1e9f;
    for (int k = 0; k < n; k++)
        if (fabsf(pa - a[k]) < bd) {
            bd = fabsf(pa - a[k]);
            best = k;
        }
    float half = kHalfHeight;
    if (n > 1) {
        half = 1e9f;
        for (int k = best - 1; k <= best + 1; k += 2)
            if (k >= 0 && k < n && fabsf(a[k] - a[best]) > 1.0f && fabsf(a[k] - a[best]) / 2 < half)
                half = fabsf(a[k] - a[best]) / 2;
        if (half > 1e8f) half = kHalfHeight;
    }
    const float reach = across ? 2 * kHalfHeight : kHalfLength[c.type >= 0 && c.type < 6 ? c.type : 0] + kSideSlack;
    if (s_log_more) {
        fprintf(stderr, "[menu mouse] menu %d, %d entries, the cursor's %d:", c.id, n, c.sel);
        for (int k = 0; k < n; k++) fprintf(stderr, " %d@%.0f,%.0f", k, (double)ex[k], (double)ey[k]);
        fprintf(stderr, "; the nearest %d (%.0f off, half the way %.0f)\n", best, (double)bd, (double)half);
    }
    if (bd > half || fabsf(pb - b[best]) > reach) return -1;
    if ((c.flags & kFlagRows) && !dod3_settings_row_keeps_page(best)) return -1;
    return best;
}

/* What the mouse asked of a menu the port sets is dropped (a key, another menu). */
void drop_want(const char* why)
{
    std::lock_guard<std::mutex> lk(s_mu);
    if (s_log && (s_want_k >= 0 || s_click_k >= 0))
        fprintf(stderr, "[menu mouse] the pointer's entry dropped: %s\n", why);
    s_want_k = -1;
    s_click_k = -1;
    s_hover_pending = false;
}

void set_mode(int m)
{
    if (m == s_mode) return;
    s_mode = m;
    if (s_log) fprintf(stderr, "[menu mouse] %s\n", m == 0 ? "play: the mouse is the camera's" : m == 1 ? "a menu" : "no menu");
}

}  // namespace

void dod3_menu_mouse_menu(int id, int axis)
{
    std::lock_guard<std::mutex> lk(s_mu);
    s_next_id = id;
    s_next_axis = axis;
}

int dod3_menu_mouse_want(int menu, int sel, int count)
{
    std::lock_guard<std::mutex> lk(s_mu);
    Direct& d = s_direct[menu & (kMenus - 1)];
    d.t = dod3_now_us();
    d.sel = sel;
    d.count = count < 0 ? 0 : count > kEntries ? kEntries : count;
    int top = 0, shown = 0, rows = 0;
    if (menu == s_rows_menu && s_rows_wheel && d.slot_ok && dod3_settings_page_view(&top, &shown, &rows)) {
        /* the wheel: the page a row a notch, then the row under the pointer, or the selection kept on screen */
        const int hint = s_frame_hint > 0 ? s_frame_hint : 40;
        int t = top - s_rows_wheel;
        if (t > rows - shown) t = rows - shown;
        if (t < 0) t = 0;
        dod3_settings_page_top(t);
        s_rows_wheel = 0;
        int k = sel;
        const int j = s_rows_have ? (int)lroundf((s_rows_py - d.slot0) / (float)hint) : -1;
        if (s_rows_have && j >= 0 && j < shown && fabsf(s_rows_px - d.slot_x) < 300.0f) k = t + j;
        if (k < t) k = t;
        if (k > t + shown - 1) k = t + shown - 1;
        if (s_log)
            fprintf(stderr, "[menu mouse] menu %d: the wheel: the page from row %d to %d, row %d\n", menu, top, t, k);
        if (k != sel) {
            s_want_menu = menu;
            s_want_k = k;
            s_want_at = d.t;
            return k;
        }
        return sel;
    }
    if (s_want_menu != menu || s_want_k < 0) return sel;
    if (s_want_k == sel || s_want_k >= d.count) {   /* there already, or gone from the list */
        s_want_k = -1;
        return sel;
    }
    return s_want_k;
}

int dod3_menu_mouse_wanted()
{
    std::lock_guard<std::mutex> lk(s_mu);
    const int k = s_want_k;
    if (k >= 0 && s_want_menu >= 0) {
        if (s_log) fprintf(stderr, "[menu mouse] menu %d: entry %d set\n", s_want_menu, k);
        s_direct[s_want_menu & (kMenus - 1)].sel = k;
    }
    s_want_k = -1;
    return k < 0 ? 0 : k;
}

int dod3_menu_mouse_survey(int menu, int count)
{
    std::lock_guard<std::mutex> lk(s_mu);
    Direct& d = s_direct[menu & (kMenus - 1)];
    s_survey_menu = menu & (kMenus - 1);
    if (count > kEntries) count = kEntries;
    if (count <= 1) {
        d.asked = -1;
        return -1;
    }
    int k = d.survey % count;
    if (k == d.sel) k = (k + 1) % count;   /* (the cursor's own place is seen anyway) */
    d.survey = k + 1;
    d.asked = k;
    return k;
}

int dod3_menu_mouse_survey_k()
{
    std::lock_guard<std::mutex> lk(s_mu);
    return s_direct[s_survey_menu].asked < 0 ? 0 : s_direct[s_survey_menu].asked;
}

void dod3_menu_mouse_survey_at(float x, float y)
{
    std::lock_guard<std::mutex> lk(s_mu);
    Direct& d = s_direct[s_survey_menu];
    if (d.asked < 0 || d.asked >= kEntries) return;
    d.known[d.asked] = true;
    d.ex[d.asked] = x;
    d.ey[d.asked] = y;
}

/* A sweep can cross one row every frame. Let the cursor cue play
 * before retriggering it. Never delay selection, clicks or key presses. */
static int hover_sound_locked()
{
    static uint64_t last;
    const uint64_t now = dod3_now_us();
    if (last && now - last < 85000) {
        if (s_log) fprintf(stderr, "[menu mouse] skipped rapid hover cue\n");
        return 0;
    }
    last = now;
    if (s_log) fprintf(stderr, "[menu mouse] hover cue at %llu us\n", (unsigned long long)now);
    return 1;
}

int dod3_menu_mouse_hover_sound()
{
    std::lock_guard<std::mutex> lk(s_mu);
    return hover_sound_locked();
}

int dod3_menu_mouse_sound_now()
{
    std::lock_guard<std::mutex> lk(s_mu);
    if (!s_sound_now) return 0;
    s_sound_now = false;
    if (!hover_sound_locked()) return 0;
    s_unmute_once = true;   /* the sound it asks for is not held back */
    if (s_log) fprintf(stderr, "[menu mouse] the cursor's sound, once for the steps\n");
    return 1;
}

int dod3_menu_mouse_sound_muted()
{
    std::lock_guard<std::mutex> lk(s_mu);
    if (s_unmute_once) {
        s_unmute_once = false;
        return 0;
    }
    const bool mute = s_mute.load(std::memory_order_relaxed);
    if (mute && s_log_more) fprintf(stderr, "[menu mouse] a HUD sound held back\n");
    return mute ? 1 : 0;
}

namespace {
/* The frame's last cursor becomes the menu's. Under s_mu. */
void commit(uint64_t now)
{
    const Cursor& f = s_frame_cur;
    if (s_log && (s_cur.id != f.id || fabsf(s_cur.x - f.x) > 0.5f || fabsf(s_cur.y - f.y) > 0.5f || s_cur.type != f.type))
        fprintf(stderr, "[menu mouse] cursor of menu %d at %.1f,%.1f (length %d)\n", f.id, (double)f.x, (double)f.y,
                f.type);
    if (s_log && (f.arrow[0] != s_cur.arrow[0] || f.arrow[1] != s_cur.arrow[1] ||
                  (f.arrow[0] && (fabsf(f.ax[0] - s_cur.ax[0]) > 0.5f || fabsf(f.ay[0] - s_cur.ay[0]) > 0.5f)) ||
                  (f.arrow[1] && (fabsf(f.ax[1] - s_cur.ax[1]) > 0.5f || fabsf(f.ay[1] - s_cur.ay[1]) > 0.5f))))
        fprintf(stderr, "[menu mouse] value arrows: left %d at %.1f,%.1f, right %d at %.1f,%.1f\n", f.arrow[0],
                (double)f.ax[0], (double)f.ay[0], f.arrow[1], (double)f.ax[1], (double)f.ay[1]);
    if (f.sel >= 0 && f.sel < kEntries) {   /* the cursor's entry's place, seen */
        Direct& d = s_direct[f.id & (kMenus - 1)];
        d.known[f.sel] = true;
        d.ex[f.sel] = f.x;
        d.ey[f.sel] = f.y;
        if ((f.flags & kFlagRows) && f.hint > 0 && f.top >= 0) {
            d.slot0 = f.y - (float)((f.sel - f.top) * f.hint);   /* where the first row shown is drawn */
            d.slot_x = f.x;
            d.slot_ok = true;
            s_frame_hint = f.hint;
        }
    }
    const unsigned count = s_cur.count + 1;
    s_cur = f;
    s_cur.t = now;
    s_cur.count = count;
    s_frame_has = false;
    s_frame_cur.arrow[0] = s_frame_cur.arrow[1] = false;
}
}  // namespace

int dod3_menu_mouse_cursor(float x, float y, int type)
{
    std::lock_guard<std::mutex> lk(s_mu);
    const uint64_t now = dod3_now_us();
    Cursor& f = s_frame_cur;
    f.id = s_next_id;
    f.axis = s_next_axis & 3;
    f.play_glyphs = (s_next_axis & kPlayGlyphs) != 0;
    f.hint = (s_next_axis >> 4) & 0xFFF;
    f.flags = (s_next_axis >> 16) & 0xF;
    {   /* the index handed over this frame (bridge 39 comes before the cursor), set or not */
        const Direct& d = s_direct[f.id & (kMenus - 1)];
        f.sel = d.t && d.t >= s_hud_begin_at && now - d.t < 100000 ? d.sel : -1;
    }
    f.x = x;
    f.y = y;
    f.type = type;
    int top = 0, shown = 0, rows = 0;
    f.top = (f.flags & kFlagRows) && dod3_settings_page_view(&top, &shown, &rows) ? top : -1;
    s_frame_has = true;
    s_next_id = 0;
    s_next_axis = kAxisNone;
    if (now - s_hud_begin_at > 100000) commit(now);   /* no frames of the HUD to wait for */
    return s_hide.load(std::memory_order_relaxed) ? 1 : 0;
}

void dod3_menu_mouse_arrow(int side, float x, float y)
{
    if (side < 0 || side > 1) return;
    std::lock_guard<std::mutex> lk(s_mu);
    s_frame_cur.arrow[side] = true;
    s_frame_cur.ax[side] = x;
    s_frame_cur.ay[side] = y;
}

void dod3_menu_mouse_open(int kind)
{
    s_open_kind.store(kind, std::memory_order_relaxed);
    s_open_at.store(dod3_now_us(), std::memory_order_relaxed);
}

void dod3_menu_mouse_page(int page, float x, float y)
{
    const int k = page_slot(page);
    if (k < 0) return;
    std::lock_guard<std::mutex> lk(s_mu);
    s_page[k].t = dod3_now_us();
    s_page[k].x = x;
    s_page[k].y = y;
}

void dod3_menu_mouse_hud_begin()
{
    std::lock_guard<std::mutex> lk(s_mu);
    const uint64_t now = dod3_now_us();
    s_hud_begin_at = now;
    if (s_frame_has) commit(now);
}

bool dod3_menu_mouse_in_menu() { return s_in_menu.load(std::memory_order_relaxed); }
bool dod3_menu_mouse_menu_glyphs() { return s_menu_glyphs.load(std::memory_order_relaxed); }
bool dod3_menu_mouse_testing() { return s_on && !s_test.path.empty(); }
bool dod3_menu_mouse_pointing() { return s_on && s_pointing.load(std::memory_order_relaxed); }

namespace {

/* The pointer over the menus: the port's own (tools/make_cursor.py's drawing,
 * at sizes from 24 to 128 pixels) in place of the system's arrow, the window
 * showing the size that suits its height. DOD3_MENU_CURSOR=0 keeps the
 * system's. */
void install_cursor()
{
    if (const char* e = getenv("DOD3_MENU_CURSOR"); e && strcmp(e, "0") == 0) return;
    std::vector<uint8_t> px;
    uint32_t w = 0, h = 0;
    std::string text;
    if (!dod3_png_rgba(kCursorPng, sizeof kCursorPng, px, w, h, &text)) {
        fprintf(stderr, "[menu mouse] the pointer's image did not load: the system's arrow\n");
        return;
    }
    std::vector<std::vector<uint8_t>> pixels;
    std::vector<RsxCursorImage> images;
    for (size_t p = 0; p < text.size();) {   /* a line a size: "size x y w h hot_x hot_y" */
        size_t e = text.find('\n', p);
        if (e == std::string::npos) e = text.size();
        int s, x, y, tw, th, hx, hy;
        if (sscanf(text.substr(p, e - p).c_str(), "%d %d %d %d %d %d %d", &s, &x, &y, &tw, &th, &hx, &hy) == 7 &&
            x >= 0 && y >= 0 && tw > 0 && th > 0 && (uint32_t)(x + tw) <= w && (uint32_t)(y + th) <= h) {
            std::vector<uint8_t> tile((size_t)tw * th * 4);
            for (int r = 0; r < th; r++)
                memcpy(&tile[(size_t)r * tw * 4], &px[((size_t)(y + r) * w + x) * 4], (size_t)tw * 4);
            pixels.push_back(std::move(tile));
            images.push_back(RsxCursorImage{ nullptr, tw, th, hx, hy });
        }
        p = e + 1;
    }
    for (size_t i = 0; i < images.size(); i++) images[i].rgba = pixels[i].data();
    rsx_host_mouse_cursor(images.data(), (int)images.size());   /* (copied) */
    if (s_log) fprintf(stderr, "[menu mouse] the pointer: the port's, %zu sizes\n", images.size());
}

}  // namespace

void dod3_menu_mouse_install(bool mouse_look)
{
    s_mouse_look = mouse_look;
    s_on = mouse_look;
    if (const char* e = getenv("DOD3_MENU_MOUSE")) s_on = s_on && strcmp(e, "0") != 0;
    if (const char* e = getenv("DOD3_MENU_MOUSE_LOG")) {
        s_log = true;
        s_log_more = atoi(e) >= 2;
    }
    if (const char* e = getenv("DOD3_MOUSE_FILE")) s_test.path = e;
    if (s_on) install_cursor();
}

Dod3MenuMouse dod3_menu_mouse_poll(bool focused, bool keys)
{
    Dod3MenuMouse out{};
    if (!s_on) {   /* the bindings as before, the cursor captured or not as kbm.cpp set it */
        out.play = true;
        return out;
    }
    const uint64_t now = dod3_now_us();
    Cursor c;
    {
        std::lock_guard<std::mutex> lk(s_mu);
        c = s_cur;
    }
    const bool menu = c.t && now - c.t < kMenuRecent;
    const uint64_t cam = dod3_camera_frame_time(), open_at = s_open_at.load(std::memory_order_relaxed);
    const bool open = open_at && now - open_at < kMenuRecent;   /* the pause screen shows something */
    const bool play = cam && now - cam < kPlayRecent && !menu && !open;
    /* the pause menu (or the rhythm game's) with no cursor of the game's: the page at rest, -1 none (sliding) */
    const int kind = s_open_kind.load(std::memory_order_relaxed);
    const bool pages = open && !menu && (kind == 1 || kind == 5);
    int page = -1;
    if (pages) {
        std::lock_guard<std::mutex> lk(s_mu);
        for (int k = 0; k < 3; k++) {
            const PausePage& p = s_page[k];
            if (p.t && now - p.t < kMenuRecent && fabsf(p.x) < 1.0f && fabsf(p.y) < 1.0f) page = kPageOf[k];
        }
    }
    s_in_menu.store(menu, std::memory_order_relaxed);
    /* Enter/Esc while a menu wants them, and across the gap before the next
     * menu's cursor. The stick handed over for a moment is still that gap
     * (the pause screen keeps handing it over, and a title menu can too).
     * A page that shows the buttons' uses in play drops them at once, and so
     * does the stick once it has been play for kMenuGlyphPlay. */
    if (play) {
        if (!s_play_since) s_play_since = now;
    } else {
        s_play_since = 0;
    }
    const uint64_t play_run = s_play_since ? now - s_play_since : 0;
    const bool menu_keys = menu && !c.play_glyphs;
    s_menu_glyphs.store(dod3_menu_prompt_menu_keys(menu_keys, menu && c.play_glyphs, play_run, now, kMenuGlyphHold,
                                                   kMenuGlyphPlay, &s_glyphs_until),
                        std::memory_order_relaxed);
    s_mode_was = s_mode;
    set_mode(play ? 0 : menu ? 1 : 2);
    out.play = play;
    out.menu = menu;

    read_test(now);
    float hx = 0, hy = 0;
    unsigned buttons = 0;
    const bool have = !play && pointer(focused, &hx, &hy, &buttons);
    /* (a pointer that has just come over the window, or back from play, has not moved) */
    const bool moved = have && s_had && (fabsf(hx - s_px) > 0.5f || fabsf(hy - s_py) > 0.5f);
    if (have) {
        s_px = hx;
        s_py = hy;
    }
    s_had = have;
    if (moved) {
        s_moved_at = now;
        s_shown = true;
        out.used = true;
        s_pointing.store(true, std::memory_order_relaxed);
    }
    if (keys && !s_keys_was) {   /* the keys (or a pad) take over: the pointer goes, a move gives way */
        s_shown = false;
        s_pointing.store(false, std::memory_order_relaxed);
        end_run("a key was pressed");
        drop_want("a key was pressed");
        s_wheel_queue = 0;
    }
    s_keys_was = keys;

    /* the cursor: captured in play, free elsewhere (the free camera keeps its own) */
    if (!dod3_freecam_active()) {
        rsx_host_mouse_capture(play && s_mouse_look ? 1 : 0);
        const bool show = menu || open ? s_shown : now - s_moved_at < kShownAfterMove;
        rsx_host_mouse_free(play ? RSX_MOUSE_FREE_DEFAULT : show ? RSX_MOUSE_FREE_SHOWN : RSX_MOUSE_FREE_HIDDEN);
    } else {
        rsx_host_mouse_free(dod3_freecam_cursor_free() ? RSX_MOUSE_FREE_SHOWN : RSX_MOUSE_FREE_DEFAULT);
    }
    if (play) {
        s_pulse = Pulse();
        end_run("play");
        drop_want("play");
        s_hide.store(false, std::memory_order_relaxed);
        s_mute.store(false, std::memory_order_relaxed);
        s_cross_held = s_circle_held = false;
        s_wheel_queue = 0;
        s_buttons_was = 0;
        s_test.wheel = 0;
        return out;
    }

    if (c.id != s_id_was) {
        if (s_log && menu) fprintf(stderr, "[menu mouse] menu %d (axis %d)\n", c.id, c.axis);
        s_id_was = c.id;
        end_run("another menu");
        drop_want("another menu");
        s_blocked = {};
    }
    Direct d;   /* the menu's, if the port sets its selection */
    {
        std::lock_guard<std::mutex> lk(s_mu);
        d = s_direct[c.id & (kMenus - 1)];
    }
    const bool direct = menu && c.sel >= 0 && c.axis != kAxisNone && d.t && now - d.t < kMenuRecent;
    int entry = -1;   /* the entry under the pointer there */
    if (direct && have && (moved || s_hover_pending || (buttons & ~s_buttons_was & 1u))) {
        entry = direct_entry(c, d, s_px, s_py);
        s_hover_pending = entry == -2;
        if (entry >= 0 && entry != c.sel && (moved || s_hover_pending == false)) {
            std::lock_guard<std::mutex> lk(s_mu);
            if (s_log && (s_want_menu != c.id || s_want_k != entry))
                fprintf(stderr, "[menu mouse] menu %d: the pointer at %.0f,%.0f is on entry %d (the cursor's %d)\n",
                        c.id, (double)s_px, (double)s_py, entry, c.sel);
            s_want_menu = c.id;
            s_want_k = entry;
            s_want_at = now;
        } else if (entry == c.sel) {
            std::lock_guard<std::mutex> lk(s_mu);
            s_want_k = -1;
        }
    }
    {   /* not taken up by the script for a while (the menu stopped asking): dropped */
        std::lock_guard<std::mutex> lk(s_mu);
        if (s_want_k >= 0 && now - s_want_at > 500000) s_want_k = -1;
    }
    if (s_click_k >= 0) {
        if (direct && c.sel == s_click_k) {   /* the clicked entry is the selection now: its Cross */
            if (s_log) fprintf(stderr, "[menu mouse] entry %d set: the click's Cross\n", s_click_k);
            s_click_k = -1;
            pulse(kCross, false, now);
        } else if (!direct || now - s_click_at > 500000) {
            s_click_k = -1;
        }
    }

    /* the wheel: a press up or down a notch */
    int wheel = (focused ? rsx_host_mouse_take_wheel() : 0) + s_test.wheel;
    s_test.wheel = 0;
    if (wheel) {
        out.used = true;
        s_pointing.store(true, std::memory_order_relaxed);
        end_run("the wheel");
        if (page == kPageItems || page == kPageCombos) {   /* the pause menu's list: the items, the weapons */
            s_side_queue += wheel;
            if (s_side_queue > 4) s_side_queue = 4;
            if (s_side_queue < -4) s_side_queue = -4;
        } else if (direct && (c.flags & kFlagRows)) {   /* the port's pages: the wheel scrolls the page (bridge 39) */
            std::lock_guard<std::mutex> lk(s_mu);
            s_rows_menu = c.id;
            s_rows_wheel += wheel;
            s_rows_have = have;
            s_rows_px = s_px;
            s_rows_py = s_py;
        } else {
            s_wheel_queue += wheel;
            if (s_wheel_queue > 8) s_wheel_queue = 8;
            if (s_wheel_queue < -8) s_wheel_queue = -8;
        }
    }

    /* the buttons */
    if (!have) buttons = 0;   /* not over the window: let go */
    if (s_mode_was == 0) s_buttons_was = buttons;   /* held as play ended: an attack's, not a click */
    const unsigned pressed = buttons & ~s_buttons_was;
    s_buttons_was = buttons;
    if (pressed) out.used = true;
    int on_arrow = -1;
    for (int k = 0; k < 2; k++)
        if (menu && c.arrow[k] && fabsf(s_px - c.ax[k]) <= kArrowReach && fabsf(s_py - c.ay[k]) <= kArrowReach)
            on_arrow = k;
    if ((pressed & 1u) && on_arrow >= 0) {   /* a value's arrow: a step of it */
        end_run("an arrow clicked");
        pulse(on_arrow ? kRight : kLeft, false, now);
        if (s_log) fprintf(stderr, "[menu mouse] click on the value's %s arrow\n", on_arrow ? "right" : "left");
    } else if ((pressed & 1u) && direct) {
        if (entry >= 0 && entry == c.sel) {
            s_cross_held = true;
            if (s_log) fprintf(stderr, "[menu mouse] click: Cross\n");
        } else if (entry >= 0) {   /* the port sets it this frame: Cross once it is */
            s_click_k = entry;
            s_click_at = now;
            if (s_log) fprintf(stderr, "[menu mouse] a click on entry %d: Cross once it is set\n", entry);
        } else if (s_log) {
            fprintf(stderr, "[menu mouse] a click outside the menu's entries: nothing\n");
        }
    } else if ((pressed & 1u) && pages) {   /* the pause menu's pages: what is clicked on, else nothing */
        const PauseSpot* hit = nullptr;
        for (const PauseSpot& p : kPauseSpots)
            if (p.page == page && s_px >= p.x0 && s_px <= p.x1 && s_py >= p.y0 && s_py <= p.y1) {
                hit = &p;
                break;
            }
        if (hit && hit->bit == kCross) {
            s_cross_held = true;
        } else if (hit) {
            pulse(hit->bit, false, now);
        }
        const char* what = hit ? hit->what : page < 0 ? "nothing (the pages slide)" : "nothing";
        if (s_log)
            fprintf(stderr, "[menu mouse] a click on the pause menu's page %d at %.0f,%.0f: %s\n", page, (double)s_px,
                    (double)s_py, what);
    } else if (pressed & 1u) {
        float r[4];
        bar(c, r);
        if (!menu) {
            s_cross_held = true;
        } else if (inside(r, s_px, s_py)) {
            s_cross_held = true;
            end_run("clicked");
        } else if (c.axis != kAxisNone && (s_run.on || towards(c, s_px, s_py))) {
            s_click = true;   /* the move below starts, if it has not */
            if (s_log) fprintf(stderr, "[menu mouse] a click away from the cursor: Cross once it gets there\n");
        } else if (s_log) {
            fprintf(stderr, "[menu mouse] a click outside the menu's entries: nothing\n");
        }
        if (s_log && s_cross_held) fprintf(stderr, "[menu mouse] click: Cross\n");
    }
    if (!(buttons & 1u)) s_cross_held = false;
    if (pressed & 2u) {
        s_circle_held = true;
        if (s_log) fprintf(stderr, "[menu mouse] right click: Circle\n");
    }
    if (!(buttons & 2u)) s_circle_held = false;

    uint16_t bits = (s_cross_held ? kCross : 0) | (s_circle_held ? kCircle : 0);
    if (!(page == kPageItems || page == kPageCombos)) s_side_queue = 0;
    if (s_pulse.phase == kIdle) {
        if (s_side_queue && now >= s_side_next) {   /* a step of the page's list, once it has stopped sliding */
            const uint16_t d = s_side_queue > 0 ? kLeft : kRight;
            s_side_queue += s_side_queue > 0 ? -1 : 1;
            s_side_next = now + 250000;
            pulse(d, false, now);
        } else if (s_wheel_queue) {
            const uint16_t d = s_wheel_queue > 0 ? kUp : kDown;
            s_wheel_queue += s_wheel_queue > 0 ? -1 : 1;
            pulse(d, false, now);
        } else if (menu && !direct && c.axis != kAxisNone && have && (s_run.on || moved || s_click)) {
            /* only from a cursor drawn just now: one left over from a menu that has
             * stopped drawing it (its next step, a window over it) is not to be moved */
            if (now - c.t < kFresh)
                run_step(c, moved || s_click, now);
            else
                end_run("the cursor is no longer drawn");
        }
    }
    bits |= pulse_step(now, c);
    /* while the D-pad steps towards the pointer: no cursor drawn, its sound held back */
    const bool stepping = s_run.on && !direct;
    if (s_log && stepping != s_hide.load(std::memory_order_relaxed))
        fprintf(stderr, "[menu mouse] %s\n", stepping ? "the D-pad steps: the cursor hidden, its sound held back"
                                                      : "the steps done: the cursor drawn again");
    s_hide.store(stepping, std::memory_order_relaxed);
    s_mute.store(stepping, std::memory_order_relaxed);
    out.buttons = bits;
    return out;
}
