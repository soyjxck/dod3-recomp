/*
 * The keyboard and mouse as the pad.
 *
 * The pad library asks this for port 0's state at every sweep
 * (cellPad_set_host_input), beside whatever real pad is there: keys and
 * mouse buttons held become the pad's buttons and the two sticks' directions
 * by a table of bindings, and the wheel a short press. The mouse's motion is
 * not here: it turns the camera directly (src/input/camera.cpp), with the
 * cursor hidden and kept in the window while the game has the focus.
 *
 * The bindings, each a list of keys (dod3.ini; "none" for no key):
 *
 *   KEY_CROSS      Space              KEY_CIRCLE    E, Backspace
 *   KEY_SQUARE     Mouse1, Z          KEY_TRIANGLE  Mouse2, T
 *                  (Z and T for the menus, where the mouse's buttons are
 *                  the menus' own: the book's Story Flow is Triangle)
 *   KEY_L1         Q, Mouse3          KEY_R1        Shift
 *   KEY_L2         R                  KEY_R2        F
 *   KEY_L3         C (the map's zoom) KEY_R3        X (the way to go)
 *   KEY_START      Esc, Enter         KEY_SELECT    Tab
 *   KEY_UP KEY_DOWN KEY_LEFT KEY_RIGHT              the arrows, and 1 3 4 2
 *   KEY_MOVE_UP _DOWN _LEFT _RIGHT                  W S A D (the left stick)
 *   KEY_LOOK_UP _DOWN _LEFT _RIGHT                  none none WheelUp WheelDown
 *                                                   (the right stick)
 *   KEY_INTONER    V                  L3 and R3 at once: Intoner Mode
 *   KEY_MENU_CONFIRM Enter            KEY_MENU_BACK Esc
 *                  Cross and Circle while the prompt bar shows the menu keys
 *                  (input/menu_mouse.cpp), including the moment a menu
 *                  changes and draws no cursor; there these keys are
 *                  nothing else (Enter and Esc are Start in play, and on
 *                  the controller settings, the pause pages, a tutorial
 *                  and an item window)
 *
 * Keys: A-Z, 0-9, F1-F12, Space, Enter, Tab, Esc, Backspace, Shift, Ctrl,
 * Alt, LShift RShift LCtrl RCtrl LAlt RAlt, Up Down Left Right, Insert
 * Delete Home End PageUp PageDown, CapsLock, Minus Equals LBracket RBracket
 * Semicolon Quote Comma Period Slash Backslash Grave, Num0-Num9, Mouse1
 * (left) Mouse2 (right) Mouse3 (middle) Mouse4 Mouse5, WheelUp WheelDown.
 *
 * V presses both sticks in (Intoner Mode); Escape is Start, so the window no
 * longer closes on it (Alt+F4 does; Cmd+Q on macOS) -- in a menu it goes
 * back, and Enter chooses. With a pad plugged in as well, either can be used
 * at any moment: the prompts follow the one touched last.
 *
 * The mouse in the menus (input/menu_mouse.cpp): there its buttons and wheel
 * are the menus' -- pointing, a click, back, scrolling -- and not the
 * bindings', which they are in play.
 *
 * Where the keys' state comes from is the one part that differs by platform
 * (a table of names and key_held, below). Windows asks the system for a
 * virtual key. Linux has the Vulkan window's record of the key and mouse
 * button events SDL sent it (ps3recomp/libs/video/rsx_vulkan_engine.c), by
 * SDL scancode -- a place on the keyboard, as on the Mac -- so a key is only
 * held while the game is in front. macOS has the Metal window's own record of the key and mouse
 * button events it was sent (ps3recomp/libs/video/rsx_metal_backend.m), by
 * virtual keycode -- a place on the keyboard, whatever the layout prints on
 * it -- so a key is only ever held while the game is in front; Alt is the
 * Option key, and CapsLock cannot be bound (it reports its lock, not the
 * key).
 *
 * While the "Preparing shaders" bar is on the screen (ui/warmup_bar.h),
 * Escape skips what it waits for, and that press is the bar's: not Start
 * until the key is let go. The bar's frames look for it as well
 * (dod3_kbm_bar_poll), since before its title the game reads no pad.
 *
 *   DOD3_KEYBOARD=0   the toolkit's built-in keys instead (no mouse)
 *   DOD3_KBM_LOG=1    a line whenever what the keys hold changes
 *   DOD3_KBM_FILE=<path>   tests: keys pressed through a file, as the pad's
 *                     PAD_FILE presses buttons. A line of key names as
 *                     dod3.ini writes them, and "#<polls>" for how long
 *                     (40 polls when not given: the pad's, and the bar's
 *                     frames while it is up): "Esc #10". The file is
 *                     emptied when its keys are taken; they count whether
 *                     or not the window is in front, so a test needs
 *                     neither the focus nor the system's keyboard.
 */
#include <algorithm>
#include <mutex>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include "input/camera.h"
#include "input/freecam.h"
#include "input/kbm.h"
#include "input/menu_mouse.h"
#include "photomode/photomode.h"
#include "rsx_host_mouse.h"
#include "ui/warmup_bar.h"
#include "util.h"
#ifdef __ANDROID__
#include "os/android/touchpad/touchpad_bridge.h"
#endif

#if defined(_WIN32) || defined(__APPLE__) || defined(PS3RECOMP_VULKAN_ENGINE_SDL)
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <strings.h>
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#endif

extern "C" {
int cellPad_host_kind(uint32_t port);   /* ps3recomp/libs/input/cellPad.h: 0 while the keyboard was touched last */
/* ps3recomp/libs/input/cellPad.h */
typedef struct CellPadHostInput {
    uint16_t buttons;
    uint8_t lx, ly, rx, ry;
    uint8_t l2, r2;
} CellPadHostInput;
typedef int (*cellPad_host_input_fn)(void* user, int focused, CellPadHostInput* out);
void cellPad_set_host_input(cellPad_host_input_fn fn, void* user);
#ifdef __APPLE__
/* ps3recomp/libs/video/rsx_metal_backend.h */
int rsx_metal_backend_key_down(unsigned keycode);
int rsx_metal_backend_mouse_button_down(unsigned button);
#elif !defined(_WIN32)
/* ps3recomp/libs/video/rsx_vulkan_engine.h */
int rsx_vulkan_engine_key_down(unsigned scancode);
int rsx_vulkan_engine_mouse_button_down(unsigned button);
#endif
}

namespace {

const int kWheelUp = -1, kWheelDown = -2;   /* not keys: notches, each a short press */

#ifdef __APPLE__
/* A key is its macOS virtual keycode (kVK_* in HIToolbox/Events.h). Above
 * those: the names that mean either of two keys, the mouse's buttons, and
 * the one key that cannot be read. */
const int kEitherShift = 0x100, kEitherCtrl = 0x101, kEitherAlt = 0x102, kEitherEnter = 0x103;
const int kMouseButton = 0x200;   /* + 0 left, 1 right, 2 middle, 3, 4 */
const int kNoSuchKey = 0x300;

const struct {
    const char* name;
    int vk;
} kKeys[] = {
    { "Space", 0x31 },         { "Enter", kEitherEnter },   { "Tab", 0x30 },
    { "Esc", 0x35 },           { "Backspace", 0x33 },       { "Shift", kEitherShift },
    { "Ctrl", kEitherCtrl },   { "Alt", kEitherAlt },       { "LShift", 0x38 },
    { "RShift", 0x3C },        { "LCtrl", 0x3B },           { "RCtrl", 0x3E },
    { "LAlt", 0x3A },          { "RAlt", 0x3D },            { "Up", 0x7E },
    { "Down", 0x7D },          { "Left", 0x7B },            { "Right", 0x7C },
    { "Insert", 0x72 },        { "Delete", 0x75 },          { "Home", 0x73 },
    { "End", 0x77 },           { "PageUp", 0x74 },          { "PageDown", 0x79 },
    { "CapsLock", kNoSuchKey }, { "Minus", 0x1B },          { "Equals", 0x18 },
    { "LBracket", 0x21 },      { "RBracket", 0x1E },        { "Semicolon", 0x29 },
    { "Quote", 0x27 },         { "Comma", 0x2B },           { "Period", 0x2F },
    { "Slash", 0x2C },         { "Backslash", 0x2A },       { "Grave", 0x32 },
    { "Mouse1", kMouseButton + 0 }, { "Mouse2", kMouseButton + 1 }, { "Mouse3", kMouseButton + 2 },
    { "Mouse4", kMouseButton + 3 }, { "Mouse5", kMouseButton + 4 }, { "WheelUp", kWheelUp },
    { "WheelDown", kWheelDown },
};

/* 'A'-'Z' and '0'-'9': the ANSI layout's places. */
int letter_key(char c)
{
    static const uint8_t az[26] = { 0x00, 0x0B, 0x08, 0x02, 0x0E, 0x03, 0x05, 0x04, 0x22, 0x26, 0x28, 0x25, 0x2E,
                                    0x2D, 0x1F, 0x23, 0x0C, 0x0F, 0x01, 0x11, 0x20, 0x09, 0x0D, 0x07, 0x10, 0x06 };
    static const uint8_t digit[10] = { 0x1D, 0x12, 0x13, 0x14, 0x15, 0x17, 0x16, 0x1A, 0x1C, 0x19 };
    return c >= 'A' ? az[c - 'A'] : digit[c - '0'];
}
int function_key(int n)   /* 1-12 */
{
    static const uint8_t f[12] = { 0x7A, 0x78, 0x63, 0x76, 0x60, 0x61, 0x62, 0x64, 0x65, 0x6D, 0x67, 0x6F };
    return f[n - 1];
}
int numpad_key(int n)   /* 0-9 */
{
    static const uint8_t num[10] = { 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5B, 0x5C };
    return num[n];
}
bool key_held(int k)
{
    const auto key = [](unsigned kc) { return rsx_metal_backend_key_down(kc) != 0; };
    switch (k) {
    case kEitherShift: return key(0x38) || key(0x3C);
    case kEitherCtrl: return key(0x3B) || key(0x3E);
    case kEitherAlt: return key(0x3A) || key(0x3D);
    case kEitherEnter: return key(0x24) || key(0x4C);   /* Return, and the keypad's Enter */
    case kNoSuchKey: return false;
    }
    if (k >= kMouseButton) return rsx_metal_backend_mouse_button_down((unsigned)(k - kMouseButton)) != 0;
    return key((unsigned)k);
}
#elif !defined(_WIN32)
/* Linux: a key is its SDL scancode (SDL_scancode.h: the USB HID usage).
 * Above those, as on the Mac: the names that mean either of two keys and
 * the mouse's buttons. */
const int kEitherShift = 0x200, kEitherCtrl = 0x201, kEitherAlt = 0x202, kEitherEnter = 0x203;
const int kMouseButton = 0x300;   /* + 0 left, 1 right, 2 middle, 3, 4 */
const int kNoSuchKey = 0x400;     /* every key here can be read */

const struct {
    const char* name;
    int vk;
} kKeys[] = {
    { "Space", 44 },          { "Enter", kEitherEnter },  { "Tab", 43 },
    { "Esc", 41 },            { "Backspace", 42 },        { "Shift", kEitherShift },
    { "Ctrl", kEitherCtrl },  { "Alt", kEitherAlt },      { "LShift", 225 },
    { "RShift", 229 },        { "LCtrl", 224 },           { "RCtrl", 228 },
    { "LAlt", 226 },          { "RAlt", 230 },            { "Up", 82 },
    { "Down", 81 },           { "Left", 80 },             { "Right", 79 },
    { "Insert", 73 },         { "Delete", 76 },           { "Home", 74 },
    { "End", 77 },            { "PageUp", 75 },           { "PageDown", 78 },
    { "CapsLock", 57 },       { "Minus", 45 },            { "Equals", 46 },
    { "LBracket", 47 },       { "RBracket", 48 },         { "Semicolon", 51 },
    { "Quote", 52 },          { "Comma", 54 },            { "Period", 55 },
    { "Slash", 56 },          { "Backslash", 49 },        { "Grave", 53 },
    { "Mouse1", kMouseButton + 0 }, { "Mouse2", kMouseButton + 1 }, { "Mouse3", kMouseButton + 2 },
    { "Mouse4", kMouseButton + 3 }, { "Mouse5", kMouseButton + 4 }, { "WheelUp", kWheelUp },
    { "WheelDown", kWheelDown },
};

/* SDL_SCANCODE_A = 4 .. Z = 29; 1 = 30 .. 9 = 38, 0 = 39 */
int letter_key(char c) { return c >= 'A' ? 4 + (c - 'A') : c == '0' ? 39 : 30 + (c - '1'); }
int function_key(int n) { return 58 + n - 1; }                 /* F1 = 58 .. F12 = 69 */
int numpad_key(int n) { return n == 0 ? 98 : 89 + (n - 1); }    /* KP_1 = 89 .. KP_9 = 97, KP_0 = 98 */
bool key_held(int k)
{
    const auto key = [](unsigned sc) { return rsx_vulkan_engine_key_down(sc) != 0; };
    switch (k) {
    case kEitherShift: return key(225) || key(229);
    case kEitherCtrl: return key(224) || key(228);
    case kEitherAlt: return key(226) || key(230);
    case kEitherEnter: return key(40) || key(88);   /* Return, and the keypad's Enter */
    case kNoSuchKey: return false;
    }
    if (k >= kMouseButton) return rsx_vulkan_engine_mouse_button_down((unsigned)(k - kMouseButton)) != 0;
    return key((unsigned)k);
}
#else
/* A key is its Windows virtual-key code. */
const int kNoSuchKey = -3;   /* every key here can be read */
int letter_key(char c) { return c; }   /* 'A'-'Z' and '0'-'9' are their own codes */
int function_key(int n) { return VK_F1 + n - 1; }
int numpad_key(int n) { return VK_NUMPAD0 + n; }
bool key_held(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

const struct {
    const char* name;
    int vk;
} kKeys[] = {
    { "Space", VK_SPACE },       { "Enter", VK_RETURN },    { "Tab", VK_TAB },
    { "Esc", VK_ESCAPE },        { "Backspace", VK_BACK },  { "Shift", VK_SHIFT },
    { "Ctrl", VK_CONTROL },      { "Alt", VK_MENU },        { "LShift", VK_LSHIFT },
    { "RShift", VK_RSHIFT },     { "LCtrl", VK_LCONTROL },  { "RCtrl", VK_RCONTROL },
    { "LAlt", VK_LMENU },        { "RAlt", VK_RMENU },      { "Up", VK_UP },
    { "Down", VK_DOWN },         { "Left", VK_LEFT },       { "Right", VK_RIGHT },
    { "Insert", VK_INSERT },     { "Delete", VK_DELETE },   { "Home", VK_HOME },
    { "End", VK_END },           { "PageUp", VK_PRIOR },    { "PageDown", VK_NEXT },
    { "CapsLock", VK_CAPITAL },  { "Minus", VK_OEM_MINUS }, { "Equals", VK_OEM_PLUS },
    { "LBracket", VK_OEM_4 },    { "RBracket", VK_OEM_6 },  { "Semicolon", VK_OEM_1 },
    { "Quote", VK_OEM_7 },       { "Comma", VK_OEM_COMMA }, { "Period", VK_OEM_PERIOD },
    { "Slash", VK_OEM_2 },       { "Backslash", VK_OEM_5 }, { "Grave", VK_OEM_3 },
    { "Mouse1", VK_LBUTTON },    { "Mouse2", VK_RBUTTON },  { "Mouse3", VK_MBUTTON },
    { "Mouse4", VK_XBUTTON1 },   { "Mouse5", VK_XBUTTON2 }, { "WheelUp", kWheelUp },
    { "WheelDown", kWheelDown },
};
#endif

const struct {
    const char* key;        /* dod3.ini */
    const char* defaults;
    uint16_t button;        /* CELL_PAD_CTRL_*, or 0 for a stick's direction */
} kBind[kBinds] = {
    { "KEY_CROSS", "Space", 1 << 14 },
    { "KEY_CIRCLE", "E Backspace", 1 << 13 },
    { "KEY_SQUARE", "Mouse1 Z", 1 << 15 },
    { "KEY_TRIANGLE", "Mouse2 T", 1 << 12 },
    { "KEY_L1", "Q Mouse3", 1 << 10 },
    { "KEY_R1", "Shift", 1 << 11 },
    { "KEY_L2", "R", 1 << 8 },
    { "KEY_R2", "F", 1 << 9 },
    { "KEY_L3", "C", 1 << 1 },
    { "KEY_R3", "X", 1 << 2 },
    { "KEY_START", "Esc Enter", 1 << 3 },
    { "KEY_SELECT", "Tab", 1 << 0 },
    { "KEY_UP", "Up 1", 1 << 4 },
    { "KEY_DOWN", "Down 3", 1 << 6 },
    { "KEY_LEFT", "Left 4", 1 << 7 },
    { "KEY_RIGHT", "Right 2", 1 << 5 },
    { "KEY_MOVE_UP", "W", 0 },
    { "KEY_MOVE_DOWN", "S", 0 },
    { "KEY_MOVE_LEFT", "A", 0 },
    { "KEY_MOVE_RIGHT", "D", 0 },
    { "KEY_LOOK_UP", "none", 0 },
    { "KEY_LOOK_DOWN", "none", 0 },
    { "KEY_LOOK_LEFT", "WheelUp", 0 },
    { "KEY_LOOK_RIGHT", "WheelDown", 0 },
    { "KEY_INTONER", "V", (1 << 1) | (1 << 2) },
    { "KEY_MENU_CONFIRM", "Enter", 0 },   /* Cross, in a menu (host_input) */
    { "KEY_MENU_BACK", "Esc", 0 },        /* Circle, in a menu */
};

struct Key {
    std::string name;   /* as the prompts name it */
    int vk;
};
std::vector<Key> s_keys[kBinds];
bool s_installed, s_mouse_look = true, s_log;
bool s_keys_held;   /* a binding was down at the last poll */
uint64_t s_wheel_until[2];   /* a notch's press, up and down, lasts until then */

bool lookup(const std::string& word, Key& out)
{
    if (word.size() == 1) {
        const char c = word[0];
        if (c >= 'a' && c <= 'z') {
            out = { std::string(1, (char)(c - 32)), letter_key((char)(c - 32)) };
            return true;
        }
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            out = { word, letter_key(c) };
            return true;
        }
    }
    if ((word[0] == 'F' || word[0] == 'f') && word.size() <= 3) {
        const int n = atoi(word.c_str() + 1);
        if (n >= 1 && n <= 12) {
            out = { "F" + std::to_string(n), function_key(n) };
            return true;
        }
    }
    if (word.size() == 4 && !_strnicmp(word.c_str(), "Num", 3) && word[3] >= '0' && word[3] <= '9') {
        out = { std::string("Num") + word[3], numpad_key(word[3] - '0') };
        return true;
    }
    for (const auto& k : kKeys)
        if (!_stricmp(word.c_str(), k.name)) {
            out = { k.name, k.vk };
            return true;
        }
    return false;
}

void parse(int b, const char* list)
{
    s_keys[b].clear();
    std::string word;
    for (const char* p = list;; p++) {
        if (*p && *p != ',' && *p != ' ' && *p != '\t') {
            word += *p;
            continue;
        }
        if (!word.empty()) {
            Key k;
            if (!_stricmp(word.c_str(), "none")) {
                /* no key */
            } else if (lookup(word, k) && k.vk == kNoSuchKey) {
                fprintf(stderr, "[keyboard] %s: %s cannot be bound on this system\n", kBind[b].key, k.name.c_str());
            } else if (lookup(word, k)) {
                s_keys[b].push_back(k);
            } else {
                fprintf(stderr, "[keyboard] %s: no key called \"%s\"\n", kBind[b].key, word.c_str());
            }
            word.clear();
        }
        if (!*p) break;
    }
}

/* Keys that were down when the window came to the front, until each is seen
 * up: the Enter that pressed Play in the launcher (Start, a second later), the
 * click that brought the window forward (an attack), and a key the system
 * goes on reporting as held after losing its release -- Left, say, and every
 * menu scrolls by itself, in every run until the key is pressed again. */
std::vector<int> s_stale;
bool s_front;   /* the window was in front at the last poll */
bool s_focused;   /* it is now: the system's keys are read */

/* DOD3_KBM_FILE's keys, held for so many more polls */
std::string s_file;
std::vector<int> s_file_keys;
int s_file_polls;
uint64_t s_file_read_at;

/* Escape, for the "Preparing shaders" bar: held at the last poll, and the
 * bar's (not Start) until it is let go */
int s_esc = kNoSuchKey;
bool s_esc_was, s_esc_bar;

/* The pad's poll and the bar's frames (dod3_kbm_bar_poll) come on threads of
 * their own: one at a time through the state above. */
std::mutex s_mu;

/* The file read for keys (at most every 30 ms), or a poll of those it gave
 * counted off. */
void file_poll(uint64_t now)
{
    if (s_file.empty()) return;
    if (s_file_polls > 0) {
        if (--s_file_polls == 0) s_file_keys.clear();
        return;
    }
    if (now - s_file_read_at < 30000) return;
    s_file_read_at = now;
    FILE* f = fopen(s_file.c_str(), "rb");
    if (!f) return;
    char line[256] = "";
    const bool got = fgets(line, sizeof line, f) != nullptr;
    fclose(f);
    if (!got) return;
    std::vector<int> keys;
    int polls = 40;
    std::string word, names;
    for (const char* p = line;; p++) {
        if (*p && *p != ',' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
            word += *p;
            continue;
        }
        if (word.size() > 1 && word[0] == '#') {
            polls = (std::max)(1, atoi(word.c_str() + 1));
        } else if (!word.empty()) {
            Key k;
            if (lookup(word, k) && k.vk != kNoSuchKey && k.vk != kWheelUp && k.vk != kWheelDown) {
                keys.push_back(k.vk);
                names += (names.empty() ? "" : " ") + k.name;
            } else {
                fprintf(stderr, "[keyboard] DOD3_KBM_FILE: \"%s\" is not a key that can be held\n", word.c_str());
            }
        }
        word.clear();
        if (!*p) break;
    }
    if (keys.empty()) return;
    s_file_keys = keys;
    s_file_polls = polls;
    if (FILE* w = fopen(s_file.c_str(), "wb")) fclose(w);
    fprintf(stderr, "[keyboard] DOD3_KBM_FILE: %s held for %d polls\n", names.c_str(), polls);
}

bool held_when(int vk, bool focused)
{
    if (std::find(s_file_keys.begin(), s_file_keys.end(), vk) != s_file_keys.end()) return true;
    if (!focused) return false;
    const bool is = key_held(vk);
    const auto it = std::find(s_stale.begin(), s_stale.end(), vk);
    if (it == s_stale.end()) return is;
    if (!is) s_stale.erase(it);
    return false;
}

bool held(int vk) { return held_when(vk, s_focused); }

/* Escape pressed while the shaders' bar is up: the bar's until let go. From
 * the pad's poll, and from the bar's frames (before the title the game reads
 * no pad); `focused`: one of the game's windows is in front. */
void escape_poll(bool focused)
{
    const bool esc = s_esc != kNoSuchKey && held_when(s_esc, focused);
    if (!esc)
        s_esc_bar = false;
    else if (!s_esc_was && dod3_warmup_bar_escape())
        s_esc_bar = true;
    s_esc_was = esc;
}

void note_stale()
{
    for (int b = 0; b < kBinds; b++)
        for (const Key& k : s_keys[b]) {
            if (k.vk == kWheelUp || k.vk == kWheelDown || !key_held(k.vk)) continue;
            if (std::find(s_stale.begin(), s_stale.end(), k.vk) != s_stale.end()) continue;
            s_stale.push_back(k.vk);
            fprintf(stderr, "[keyboard] %s is down as the window comes to the front: not read until it is released\n",
                    k.name.c_str());
        }
}

bool mouse_button(int vk);

/* The mode changed under keys that are down (a menu came up, or play
 * began): those that mean something else now -- the menu keys, the mouse's
 * buttons -- are not read until they are let go, or the Enter that passed
 * the title's Press Start would choose in the menu after it, and the click
 * that started a mission would attack. A test's key from DOD3_KBM_FILE is
 * let go then, as a player's would have to be. */
void hold_over(bool menu_keys, bool mouse)
{
    for (int b = 0; b < kBinds; b++)
        for (const Key& k : s_keys[b]) {
            const bool menu = b == kBindMenuConfirm || b == kBindMenuBack;
            if (!(menu_keys && menu) && !(mouse && mouse_button(k.vk))) continue;
            if (k.vk == kWheelUp || k.vk == kWheelDown) continue;
            const auto f = std::find(s_file_keys.begin(), s_file_keys.end(), k.vk);
            if (f != s_file_keys.end()) {
                s_file_keys.erase(f);
                if (s_file_keys.empty()) s_file_polls = 0;   /* the file's next line may come */
                if (s_log) fprintf(stderr, "[keyboard] %s held over a change of mode: let go\n", k.name.c_str());
            }
            if (!s_focused || !key_held(k.vk)) continue;
            if (std::find(s_stale.begin(), s_stale.end(), k.vk) != s_stale.end()) continue;
            s_stale.push_back(k.vk);
        }
}

bool mouse_button(int vk)
{
#ifdef _WIN32
    return vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON || vk == VK_XBUTTON1 || vk == VK_XBUTTON2;
#else
    return vk >= kMouseButton && vk < kMouseButton + 5;
#endif
}

/* This poll: the mouse's buttons and wheel are the menus' (not in play), and
 * the menu keys are Cross and Circle while the prompt bar shows them. */
bool s_menu_mouse, s_menu_keys;

bool menu_key(int vk)
{
    for (int b = kBindMenuConfirm; b <= kBindMenuBack; b++)
        for (const Key& k : s_keys[b])
            if (k.vk == vk) return true;
    return false;
}

/* The photo mode's own keys, and the mouse's buttons while its panel has the
 * mouse: not the game's, also with Player Control on. Nor is Escape while
 * the shaders' bar has it, nor the mouse's buttons and wheel while they are
 * the menus'. */
bool taken(int vk)
{
    return dod3_photomode_owns_key(vk) || (mouse_button(vk) && dod3_freecam_cursor_free()) ||
           (s_esc_bar && vk == s_esc) ||
           (s_menu_mouse && (mouse_button(vk) || vk == kWheelUp || vk == kWheelDown));
}

bool down(int b, uint64_t now)
{
    const bool menu_bind = b == kBindMenuConfirm || b == kBindMenuBack;
    if (menu_bind && !s_menu_keys) return false;
    for (const Key& k : s_keys[b]) {
        if (taken(k.vk)) continue;
        if (!menu_bind && s_menu_keys && menu_key(k.vk)) continue;   /* Enter is not Start in a menu */
        if (k.vk == kWheelUp) {
            if (now < s_wheel_until[0]) return true;
        } else if (k.vk == kWheelDown) {
            if (now < s_wheel_until[1]) return true;
        } else if (held(k.vk))
            return true;
    }
    return false;
}

/* A stick from its four directions: a full push, the diagonals on the circle. */
void stick(bool up, bool dn, bool lf, bool rt, uint8_t& x, uint8_t& y)
{
    const int h = (rt ? 1 : 0) - (lf ? 1 : 0), v = (dn ? 1 : 0) - (up ? 1 : 0);
    const int reach = (h && v) ? 90 : 127;
    x = (uint8_t)(128 + h * reach);
    y = (uint8_t)(128 + v * reach);
}

int host_input(void*, int focused, CellPadHostInput* out)
{
    std::lock_guard<std::mutex> lk(s_mu);
    const uint64_t now = dod3_now_us();
    file_poll(now);
    s_focused = focused != 0;
    if (!focused) {   /* keys held while another window is in front are not ours */
        s_front = false;
        rsx_host_mouse_take_wheel();   /* and neither are its notches */
        if (s_file_keys.empty() && !dod3_menu_mouse_testing()) return 0;   /* a test's keys and mouse from files still count */
    } else if (!s_front) {
        s_front = true;
        note_stale();
    }
    if (dod3_freecam_has_input()) {   /* the free camera's keys and wheel: none reach the game */
#ifdef __ANDROID__
        /* The on-screen pad is a pad, not keys: the photo mode's panel and the
         * free camera read it from the game's pad data (input/freecam.cpp,
         * which keeps it from the game meanwhile). Without it a player with
         * no controller could neither work the panel nor leave it. */
        return focused && tp_merge_host_input(out);
#else
        return 0;
#endif
    }
    /* the menus' mouse: its presses, and whether the mouse is the camera's and
     * its buttons the bindings' (play) */
    const Dod3MenuMouse mm = dod3_menu_mouse_poll(s_focused, s_keys_held || cellPad_host_kind(0) != 0);
    /* The same interval as the prompt bar. While it says Enter and Esc, those
     * keys are Cross and Circle; play and the controller settings clear both. */
    const bool menu_keys = dod3_menu_mouse_menu_glyphs();
    if (s_menu_keys != menu_keys || s_menu_mouse != !mm.play)
        hold_over(s_menu_keys != menu_keys, s_menu_mouse != !mm.play);
    s_menu_mouse = !mm.play;
    s_menu_keys = menu_keys;
    /* the wheel: the photo panel's while it has the cursor, the menus' out of
     * play, nobody's out of focus (taken above) */
    const int wheel = !focused || dod3_freecam_cursor_free() || !mm.play ? 0 : rsx_host_mouse_take_wheel();
    if (wheel > 0) s_wheel_until[0] = now + 70000;
    if (wheel < 0) s_wheel_until[1] = now + 70000;
    escape_poll(s_focused);

    bool on[kBinds];
    bool any = false;
    for (int b = 0; b < kBinds; b++) {
        on[b] = down(b, now);
        any = any || on[b];
        if (on[b]) out->buttons |= kBind[b].button;
    }
    if (on[kBindMenuConfirm]) out->buttons |= 1 << 14;   /* Cross */
    if (on[kBindMenuBack]) out->buttons |= 1 << 13;      /* Circle */
    s_keys_held = any;
    out->buttons |= mm.buttons;
    any = any || mm.used;
    stick(on[kBindMoveUp], on[kBindMoveDown], on[kBindMoveLeft], on[kBindMoveRight], out->lx, out->ly);
    stick(on[kBindLookUp], on[kBindLookDown], on[kBindLookLeft], on[kBindLookRight], out->rx, out->ry);
    if (on[kBindL2]) out->l2 = 255;
    if (on[kBindR2]) out->r2 = 255;
#ifdef __ANDROID__
    if (focused && tp_merge_host_input(out)) any = true;
#endif
    if (s_log) {
        static CellPadHostInput last;
        if (memcmp(&last, out, sizeof last)) {
            last = *out;
            fprintf(stderr, "[keyboard] buttons %04X left %u,%u right %u,%u\n", out->buttons, out->lx, out->ly, out->rx,
                    out->ry);
        }
    }
    return any || now - dod3_camera_mouse_time() < 150000;
}

#ifdef __ANDROID__
int tp_pad_host_input(void*, int focused, CellPadHostInput* out)
{
    if (!focused || !out) return 0;
    return tp_merge_host_input(out);
}
#endif

}  // namespace

#ifdef __linux__
/* A Steam Deck (its DMI board: Valve's Jupiter, or Galileo for the OLED). */
static bool on_steam_deck()
{
    auto read = [](const char* path) {
        std::string v;
        if (FILE* f = fopen(path, "r")) {
            char b[64] = {};
            if (fgets(b, sizeof b, f)) v = b;
            fclose(f);
        }
        while (!v.empty() && (v.back() == '\n' || v.back() == ' ')) v.pop_back();
        return v;
    };
    const std::string vendor = read("/sys/class/dmi/id/board_vendor"), product = read("/sys/class/dmi/id/product_name");
    return vendor == "Valve" && (product == "Jupiter" || product == "Galileo");
}
#endif

void dod3_kbm_install()
{
    if (const char* e = getenv("DOD3_KEYBOARD"))
        if (!strcmp(e, "0")) {
#ifdef __ANDROID__
            cellPad_set_host_input(tp_pad_host_input, nullptr);
#endif
            return;
        }
#ifdef __linux__
    /* A Steam Deck, started outside Steam (Desktop Mode, from a terminal or
     * the file manager): Steam's Desktop Configuration turns the Deck's own
     * buttons into keys and its trackpad into the mouse, so every press came
     * twice -- once from the pad, once as Esc or Enter, which is Start -- and
     * the pause menu kept opening. The pad alone, then, unless DOD3_KEYBOARD=1
     * asks for the keys (a real keyboard plugged in). Started from Steam (a
     * non-Steam shortcut too), Steam gives the game a pad layout instead and
     * the keys are the player's. */
    if (!getenv("DOD3_KEYBOARD") && !getenv("SteamGameId") && !getenv("SteamAppId") && on_steam_deck()) {
        fprintf(stderr, "[kbm] Steam Deck outside Steam: keyboard and mouse off, the pad alone "
                        "(DOD3_KEYBOARD=1 for a keyboard of your own)\n");
        return;
    }
#endif
    for (int b = 0; b < kBinds; b++) {
        const char* e = getenv(kBind[b].key);
        parse(b, e && *e ? e : kBind[b].defaults);
    }
    if (const char* e = getenv("DOD3_MOUSE")) s_mouse_look = strcmp(e, "0") != 0;
    s_log = getenv("DOD3_KBM_LOG") != nullptr;
    Key esc;
    if (lookup("Esc", esc)) s_esc = esc.vk;
    if (const char* e = getenv("DOD3_KBM_FILE")) s_file = e;
    s_installed = true;
    dod3_menu_mouse_install(s_mouse_look);
    cellPad_set_host_input(host_input, nullptr);
    rsx_host_window_escape_closes(0);
    rsx_host_mouse_capture(s_mouse_look ? 1 : 0);
}

bool dod3_kbm_present() { return s_installed; }
bool dod3_kbm_mouse_look() { return s_installed && s_mouse_look; }
const char* dod3_kbm_key(Dod3Bind b) { return s_installed && !s_keys[b].empty() ? s_keys[b][0].name.c_str() : nullptr; }
bool dod3_kbm_bound(Dod3Bind b, const char* key)
{
    if (!s_installed) return false;
    for (const Key& k : s_keys[b])
        if (k.name == key) return true;
    return false;
}

const char* dod3_kbm_solo_key(Dod3Bind b, Dod3Bind other)
{
    if (!s_installed || s_keys[b].empty()) return nullptr;
    for (const Key& k : s_keys[b])
        if (!dod3_kbm_bound(other, k.name.c_str())) return k.name.c_str();
    return s_keys[b][0].name.c_str();
}

const char* dod3_kbm_intoner_key()
{
    if (!s_installed) return nullptr;
    if (!s_keys[kBindIntoner].empty()) return s_keys[kBindIntoner][0].name.c_str();
    for (const Key& k : s_keys[kBindL3])
        if (dod3_kbm_bound(kBindR3, k.name.c_str())) return k.name.c_str();
    return nullptr;
}

bool dod3_kbm_menu_keys() { return s_installed && dod3_menu_mouse_menu_glyphs(); }

const char* dod3_kbm_key_not_mouse(Dod3Bind b)
{
    if (!s_installed) return nullptr;
    for (const Key& k : s_keys[b])
        if (!mouse_button(k.vk) && k.vk != kWheelUp && k.vk != kWheelDown) return k.name.c_str();
    return dod3_kbm_key(b);
}

int dod3_kbm_keys(const char* list, int* keys, int max)
{
    int n = 0;
    std::string word;
    for (const char* p = list;; p++) {
        if (*p && *p != ',' && *p != ' ' && *p != '\t') {
            word += *p;
            continue;
        }
        if (!word.empty()) {
            Key k;
            if (!_stricmp(word.c_str(), "none")) {
                /* no key */
            } else if (!lookup(word, k) || k.vk == kNoSuchKey || k.vk == kWheelUp || k.vk == kWheelDown) {
                fprintf(stderr, "[keyboard] \"%s\" is not a key that can be held here\n", word.c_str());
            } else if (n < max) {
                keys[n++] = k.vk;
            }
            word.clear();
        }
        if (!*p) break;
    }
    return n;
}

bool dod3_kbm_key_held(int key) { return key_held(key); }

void dod3_kbm_bar_poll()
{
    if (!s_installed) return;
    std::lock_guard<std::mutex> lk(s_mu);
    file_poll(dod3_now_us());
    escape_poll(dod3_kbm_window_focused());
}

#else /* no keyboard and mouse of the port's own on this platform yet */

void dod3_kbm_install() {}
bool dod3_kbm_present() { return false; }
bool dod3_kbm_mouse_look() { return false; }
const char* dod3_kbm_key(Dod3Bind) { return nullptr; }
bool dod3_kbm_bound(Dod3Bind, const char*) { return false; }
const char* dod3_kbm_solo_key(Dod3Bind, Dod3Bind) { return nullptr; }
const char* dod3_kbm_intoner_key() { return nullptr; }
bool dod3_kbm_menu_keys() { return false; }
const char* dod3_kbm_key_not_mouse(Dod3Bind) { return nullptr; }
int dod3_kbm_keys(const char*, int*, int) { return 0; }
bool dod3_kbm_key_held(int) { return false; }
void dod3_kbm_bar_poll() {}

#endif

bool dod3_kbm_window_focused()
{
#ifdef _WIN32
    /* GetAsyncKeyState answers for the whole system: the window in front must be one of ours */
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
#else
    return true;   /* the keys are the game window's own events: held only while it is in front */
#endif
}
