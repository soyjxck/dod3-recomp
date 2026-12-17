/* The mouse in the game's menus: src/input/menu_mouse.cpp. */
#pragma once
#include <stdint.h>

/* The script's calls (tools/menu_patch.py; the bridge in src/ui/settings_menu.cpp). */
/* 35: the menu whose cursor is drawn next -- its number, and how its cursor
 * moves: 1 up and down, 2 left and right; + 4 when the menu shows the
 * buttons' uses in play (its prompts stay the play keys) */
void dod3_menu_mouse_menu(int id, int axis);
/* 36: Sqex03GameHUDCommon.DrawCursor: the cursor's place in the HUD's
 * 1280x720 (the middle of the selected entry) and its length type (0-5);
 * nonzero: not to be drawn (the D-pad's steps towards the pointer are under
 * way) */
int dod3_menu_mouse_cursor(float x, float y, int type);
/* 39: a menu whose selection the port sets: its number, its index variable
 * and the entries' count, before it places the cursor -> the entry to set
 * the variable to (the same: none); 40: that entry, which the script then
 * sets (with the cursor's sound) */
int dod3_menu_mouse_want(int menu, int sel, int count);
int dod3_menu_mouse_wanted();
/* 41: the entry whose place the menu works out this frame (-1: none), 42: it
 * again, 43: its place (the cursor's arguments for it) */
int dod3_menu_mouse_survey(int menu, int count);
int dod3_menu_mouse_survey_k();
void dod3_menu_mouse_survey_at(float x, float y);
/* 44: is the cursor's sound held back now (PlayHUDSound); 45: play it once
 * now (the steps of a move are done) */
int dod3_menu_mouse_sound_muted();
int dod3_menu_mouse_sound_now();
/* 37: a Settings page's value arrow beside its selected row's value -- 0 the
 * left one, 1 the right one -- at x, y: a click on it steps the value */
void dod3_menu_mouse_arrow(int side, float x, float y);
/* 38: the pause screen shows something (the pause menu, a tutorial, an item's
 * window): a menu, with or without the game's cursor, so not play; `kind`,
 * what (1 the pause menu, 5 the rhythm game's) */
void dod3_menu_mouse_open(int kind);
/* 46: a page of the pause menu is drawn this frame -- 0 the first, 3 Zero's
 * combos, 12 the items -- slid by x, y from its place (0, 0: at rest) */
void dod3_menu_mouse_page(int page, float x, float y);
/* 17, phase 1: the HUD begins a frame. The cursor drawn last in the frame
 * before is the menu's: a window over a menu (a question) draws after it. */
void dod3_menu_mouse_hud_begin();

/* What the mouse does on the pad this poll. */
struct Dod3MenuMouse {
    uint16_t buttons;   /* CELL_PAD_CTRL_* bits it presses: the menus' Cross, Circle and the D-pad */
    bool play;          /* in play: the mouse is the camera's and its buttons are the bindings' */
    bool menu;          /* a menu with the game's cursor is on screen */
    bool used;          /* the mouse was moved or clicked: the player is on the keyboard and mouse */
};
/* Each pad poll (src/input/kbm.cpp): `focused`, one of the game's windows is
 * in front; `keys`, a key or pad button of the player's is down (a move of
 * the menu's cursor towards the pointer gives way to it). Also takes the
 * cursor or gives it back. Not while the free camera has the input. */
Dod3MenuMouse dod3_menu_mouse_poll(bool focused, bool keys);
/* A menu with the game's cursor was drawn lately: the keyboard's menu keys
 * (Enter, Esc) are Cross and Circle, and the prompts show them. Any thread. */
bool dod3_menu_mouse_in_menu();
/* ... and it is not one that shows the buttons' uses in play: the prompts
 * may show the menu keys for Cross and Circle. Any thread. A change of menu
 * draws no cursor for a moment; the keys stay through that (below). Play
 * ends them, and the pause screen keeps them while it is open. */
bool dod3_menu_mouse_menu_glyphs();

/* us. The mouse treats a cursor as gone after 200ms, and the prompt set is
 * sampled on its own 250ms poll, so a menu change was read as play (Space
 * and E) until the next menu drew. The menu keys stay this long after the
 * cursor stops. */
const uint64_t kDod3PromptGlyphHold = 1500000;

/* Between polls. `menu_at`: when a cursor that is not the controller
 * settings, or the pause screen, last kept the menu keys (`menu`: that
 * time was written). `depart_at`: when that settings page last refreshed
 * the hold, so leaving it is not an expired gap (`depart`: written).
 * `controller`: that page drew the last cursor. A written time may be 0.
 * The poll's thread. */
struct Dod3PromptGlyphHold {
    uint64_t menu_at = 0;
    uint64_t depart_at = 0;
    bool menu = false;
    bool depart = false;
    bool controller = false;
};

/* One poll of the prompt keys, the call dod3_menu_mouse_poll makes. True:
 * Enter and Esc. `menu`: a cursor was drawn within the mouse's window.
 * `play_glyphs`: that cursor is the controller settings page. `play`: the
 * camera has the mouse. `open`: the pause screen is showing something.
 * `now` is the poll's clock; `hold` is its memory, updated here.
 *
 * Play clears that memory. The camera also stops in a cutscene, on a
 * loading screen, and whenever SendOrder does not run for the mouse's
 * window, and the next poll must not put the menu atlas back. The
 * controller settings page shows the play keys while its cursor is up, and
 * through a gap that is still inside an earlier menu's hold: the 200ms
 * window was already too short, and a stale play-glyph flag must not leave
 * Enter and Esc on that page. The page refreshes the departure time, so
 * once that earlier hold has ended the next page is the menu keys instead
 * of a flash of Space and E. An open pause screen keeps the menu keys
 * however long the last cursor was, including its root and the combo and
 * item pages, which draw no cursor. */
inline bool dod3_menu_prompt_glyphs(bool menu, bool play_glyphs, bool play, bool open, uint64_t now,
                                    Dod3PromptGlyphHold* hold)
{
    const auto fresh = [&](uint64_t at, bool written) {
        return written && now >= at && now - at < kDod3PromptGlyphHold;
    };
    if (play) {
        hold->menu_at = 0;
        hold->depart_at = 0;
        hold->menu = false;
        hold->depart = false;
        hold->controller = false;
        return false;
    }
    if (menu && play_glyphs) {
        hold->depart_at = now;
        hold->depart = true;
        hold->controller = true;
        return false;
    }
    if (menu || open) {
        hold->menu_at = now;
        hold->menu = true;
        hold->controller = false;
        return true;
    }
    if (hold->controller && fresh(hold->menu_at, hold->menu)) return false;
    if (hold->controller && fresh(hold->depart_at, hold->depart)) return true;
    return fresh(hold->menu_at, hold->menu);
}
/* DOD3_MOUSE_FILE is set: a test's pointer counts while the window is not in
 * front (the keys' poll goes on for it). */
bool dod3_menu_mouse_testing();
/* The mouse was used in the menus since the last key or pad button: lists
 * keep no row beyond the selection as they scroll (the port's pages), so a
 * row pointed at stays where it is. Any thread. */
bool dod3_menu_mouse_pointing();

/* src/ui/settings_menu.cpp, for the mouse on the port's Graphics and System
 * pages: the first row shown, the rows shown at once and the page's rows;
 * the first row shown set (the wheel scrolls the page); a row on screen and
 * not one the keys' scrolling would move the page for. */
bool dod3_settings_page_view(int* top, int* shown, int* rows);
void dod3_settings_page_top(int top);
bool dod3_settings_row_keeps_page(int row);
/* Once, from dod3_kbm_install: the mouse is the camera's in play (DOD3_MOUSE
 * not 0). DOD3_MENU_MOUSE=0 leaves the menus to the keys. */
void dod3_menu_mouse_install(bool mouse_look);
