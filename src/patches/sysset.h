/* The engine's graphics switches (src/patches/sysset.cpp): their rows on the
 * Graphics page, the poll that applies them at start-up, and the hook
 * behind the tree detail row. */
#pragma once
#include <string>
#include <utility>
#include <vector>

/* The in-game Settings pages a row is on: the port's two (Graphics,
 * System Settings) and the title's own Visual Settings, whose rows are
 * followed by the port's there. */
enum { PAGE_GRAPHICS, PAGE_SYSTEM, PAGE_VISUAL };

struct Dod3RowSpec {
    const char* key;      /* the dod3.ini key */
    const char* label;
    const char* desc;     /* about 60 characters at most */
    std::vector<std::pair<const char*, const char*>> choices;   /* value, text; NULL value = key unset */
    int def = 0;          /* the default choice */
    bool live = false;    /* applied at once; otherwise at the next start */
    void (*apply)(const char* value) = nullptr;   /* a live row's own way of applying it */
    int page = PAGE_GRAPHICS;
    bool range = false;   /* a run of numbers (the frame rate's): stepped faster while held, stopping at
                             either end rather than going round; the launcher draws a slider */
};

/* A range row's next choice from `cur` (-1: the value `other`, not among
 * them), `dir` (+1 or -1) a step of `k` on: `num` is each choice's number
 * (its text's, "30 (Original)" 30), -1 for one that is none (Adaptive,
 * Unlimited). A step of more than 1 lands on a multiple of it; the row stops
 * at its two ends. */
int dod3_range_step(const std::vector<int>& num, int cur, int dir, int k, int other);

/* A choice text's number, or -1 if it does not start with one. */
int dod3_choice_number(const char* text);

/* The engine's switches' rows (Graphics; Blood on Screen on Visual Settings),
 * the Quality Preset row among them. */
void dod3_sysset_rows(std::vector<Dod3RowSpec>& rows);

/* The Quality Preset row: a name only, never in dod3.ini. Its choices are
 * the presets (Very Low, Low, Medium, Original, High, Very High, Max); it
 * shows the one the detail rows below it match, or Custom, and choosing one
 * sets those rows. Each menu (the in-game page, the launcher) works its
 * value out from its own rows' values. */
#define DOD3_QUALITY_KEY "DOD3_QUALITY"
enum { DOD3_PRESETS = 7, DOD3_PRESET_ORIGINAL = 3 };
struct Dod3PresetRow {
    const char* key;                     /* a detail row */
    const char* values[DOD3_PRESETS];    /* its value in each preset; NULL: unset (the row's Original) */
};
/* the detail rows the presets set, and each one's values */
const std::vector<Dod3PresetRow>& dod3_presets();

/* A row's value that is none of its choices: "Custom" (the Quality Preset's,
 * `other` empty) or "Custom (1600x900)", in the launcher's language, or with
 * `game` in the game's menus'. Worded per row where a player meets one,
 * since in some languages the word agrees with the setting's name (#58). */
std::string dod3_custom_text(const char* key, const std::string& other, bool game);

/* Every Settings page's rows, each page's in the order it shows them
 * (src/ui/settings_menu.cpp): the in-game pages' and the launcher's. Making
 * the list changes nothing. */
void dod3_setting_rows(std::vector<Dod3RowSpec>& rows);

/* From the vblank loop, often: once the title has read its INI (and before
 * the engine object makes its render targets from it), the dod3.ini keys
 * of the rows are written over it; also the DOD3_SYSSET* testing hooks. */
void dod3_sysset_poll();

/* Once at boot, after the lifted function table is registered. */
void dod3_sysset_install();
