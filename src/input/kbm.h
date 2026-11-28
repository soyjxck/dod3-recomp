/* The keyboard and mouse as the pad: src/input/kbm.cpp. */
#pragma once

/* What a key can be bound to: the pad's buttons, then the two sticks' four
 * directions each. */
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
/* Is the mouse the camera (so the right stick's prompt is the mouse)? */
bool dod3_kbm_mouse_look();

/* A list of key names from dod3.ini (the free camera's own bindings,
 * src/input/freecam.cpp) -> the platform's keys, as many as fit; the count.
 * A name this platform cannot read, or a pad button, is left out. */
int dod3_kbm_keys(const char* list, int* keys, int max);
/* Is a key `dod3_kbm_keys` returned held now? Its own read: the game's
 * bindings and the stale-key rule are not involved. */
bool dod3_kbm_key_held(int key);
/* The window was in front at the last pad poll. */
bool dod3_kbm_focused();
