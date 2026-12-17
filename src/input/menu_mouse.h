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
 * (Enter, Esc) are Cross and Circle. Any thread. */
bool dod3_menu_mouse_in_menu();
/* The prompts may show the menu keys for Cross and Circle: a menu cursor
 * was drawn lately and it is not one that shows the buttons' uses in play,
 * or a transition has taken that cursor off screen for a moment (the next
 * menu's has not been drawn yet). Any thread. */
bool dod3_menu_mouse_menu_glyphs();

/* How long the menu keys' prompts survive after the cursor goes, waiting
 * for the next menu. A transition draws no cursor for longer than a menu
 * counts as up. */
constexpr uint64_t kMenuGlyphHoldUs = 2000000;

/* The prompt bar's menu keys. `cursor_menu`: a menu cursor was drawn lately.
 * `play_glyphs`: that menu shows the buttons' uses in play. `play`: the
 * pawn's control is the player's. `rest_page`: a pause page (or the rhythm
 * game's) is on screen at rest, with no menu cursor -- its prompts are the
 * play keys. `hold_until` is when a gap between menus stops counting,
 * updated here. */
inline bool dod3_menu_prompt_glyphs(bool cursor_menu, bool play_glyphs, bool play, bool rest_page, uint64_t now,
                                    uint64_t* hold_until)
{
    if (cursor_menu && !play_glyphs) {
        *hold_until = now + kMenuGlyphHoldUs;
        return true;
    }
    if (play || rest_page || (cursor_menu && play_glyphs)) {
        *hold_until = 0;
        return false;
    }
    return *hold_until > now;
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
