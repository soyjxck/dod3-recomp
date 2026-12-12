/* The mouse in the game's menus: src/input/menu_mouse.cpp. */
#pragma once
#include <stdint.h>

/* The script's calls (tools/menu_patch.py; the bridge in src/ui/settings_menu.cpp). */
/* 35: the menu whose cursor is drawn next -- its number, and how its cursor
 * moves: 1 up and down, 2 left and right; + 4 when the menu shows the
 * buttons' uses in play (its prompts stay the play keys) */
void dod3_menu_mouse_menu(int id, int axis);
/* 36: Sqex03GameHUDCommon.DrawCursor: the cursor's place in the HUD's
 * 1280x720 (the middle of the selected entry) and its length type (0-5) */
void dod3_menu_mouse_cursor(float x, float y, int type);
/* 37: a Settings page's value arrow beside its selected row's value -- 0 the
 * left one, 1 the right one -- at x, y: a click on it steps the value */
void dod3_menu_mouse_arrow(int side, float x, float y);
/* 38: the pause screen shows something (the pause menu, a tutorial, an item's
 * window): a menu, with or without the game's cursor, so not play */
void dod3_menu_mouse_open();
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
 * may show the menu keys for Cross and Circle. Any thread. */
bool dod3_menu_mouse_menu_glyphs();
/* DOD3_MOUSE_FILE is set: a test's pointer counts while the window is not in
 * front (the keys' poll goes on for it). */
bool dod3_menu_mouse_testing();
/* Once, from dod3_kbm_install: the mouse is the camera's in play (DOD3_MOUSE
 * not 0). DOD3_MENU_MOUSE=0 leaves the menus to the keys. */
void dod3_menu_mouse_install(bool mouse_look);
