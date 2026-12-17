/* The keyboard and mouse as the pad: src/input/kbm.cpp. */
#pragma once

/* What a key can be bound to: the pad's buttons, then the two sticks' four
 * directions each, then the actions of the keyboard's own: L3 and R3 at once
 * (Intoner Mode), and Cross and Circle in a menu with the game's cursor. */
enum Dod3Bind {
    kBindCross,
    kBindCircle,
    kBindSquare,
    kBindTriangle,
    kBindL1,
    kBindR1,
    kBindL2,
    kBindR2,
    kBindL3,
    kBindR3,
    kBindStart,
    kBindSelect,
    kBindUp,
    kBindDown,
    kBindLeft,
    kBindRight,
    kBindMoveUp,
    kBindMoveDown,
    kBindMoveLeft,
    kBindMoveRight,
    kBindLookUp,
    kBindLookDown,
    kBindLookLeft,
    kBindLookRight,
    kBindIntoner,
    kBindMenuConfirm,
    kBindMenuBack,
    kBinds
};

/* Once at boot. Nothing where the port has no keyboard and mouse of its own
 * (neither Windows nor macOS: the toolkit's built-in keys stay). */
void dod3_kbm_install();
/* Is the port's keyboard and mouse the one in use on this platform? */
bool dod3_kbm_present();
/* The first key bound to it, as the settings file names keys (the button
 * prompts draw it); NULL when nothing is. */
const char* dod3_kbm_key(Dod3Bind b);
/* Is that key, by its name in the settings file, one of those bound to it? */
bool dod3_kbm_bound(Dod3Bind b, const char* key);
/* Is the mouse the camera (so the right stick's prompt is the mouse)? */
bool dod3_kbm_mouse_look();
/* The first key bound to b that is not bound to `other` as well (L3's that is
 * not R3's: a key on both is Intoner Mode, not the one button), else the
 * first; NULL when nothing is. */
const char* dod3_kbm_solo_key(Dod3Bind b, Dod3Bind other);
/* The key that presses L3 and R3 at once: KEY_INTONER's first, else the
 * first bound to both; NULL when none is. */
const char* dod3_kbm_intoner_key();
/* A menu with the game's cursor is on screen, or was a moment ago while the
 * menus change: the prompts show the menu keys (KEY_MENU_CONFIRM,
 * KEY_MENU_BACK) for Cross and Circle, and those keys are Cross and Circle.
 * Not on the controller settings page, a pause page, a tutorial or an item
 * window: those keep the play keys. */
bool dod3_kbm_menu_keys();
/* The first key bound to b that is not the mouse's (in a menu the mouse's
 * buttons and wheel are the menus' own), else the first; NULL when none is. */
const char* dod3_kbm_key_not_mouse(Dod3Bind b);

/* For the free camera's own keys (src/input/freecam.cpp), whether or not the
 * port's keyboard is on: a list of key names as dod3.ini writes them -> this
 * platform's keys, as many as fit; the count. A wheel's notch or a key this
 * platform cannot read is left out. */
int dod3_kbm_keys(const char* list, int* keys, int max);
/* Is a key that dod3_kbm_keys returned held now? (On Windows: anywhere in the
 * system; ask dod3_kbm_window_focused too.) */
bool dod3_kbm_key_held(int key);
/* Is one of the game's windows in front? */
bool dod3_kbm_window_focused();

/* Escape for the "Preparing shaders" bar (ui/warmup_bar.h), from a layer
 * that draws it: each frame the bar is up. The pad's poll looks for it too,
 * but before its title the game reads no pad. Any thread. */
void dod3_kbm_bar_poll();
