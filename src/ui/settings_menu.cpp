/* The Graphics and System Settings pages in the title's own Settings menu,
 * and the port's rows on its Visual Settings page.
 *
 * tools/menu_patch.py rewrites a few script functions in SQEX03GAME.XXX (the
 * copy served through PS3_VFS_OVERLAY): the Settings root gets two more
 * entries, "Graphics" and "System Settings", above Restore Defaults.
 * Both open the page the title shipped unused (Sqex03GameHUDOptionDisplay,
 * with its layout HUD_Pause.menu.select_option_display), rewritten as a list
 * of rows whose count, text and values come from here; the root says which
 * page it opens. The layout places seven rows; a page shows up to kShown at
 * once, the ones past the seventh drawn with its sprites lower down, and
 * scrolls through the rest (s_top: the first one shown). The title's own
 * Visual Settings page (Sqex03GameHUDOptionBrightness) shows the port's
 * Visual rows after its Brightness, Gamma and Blood Splatter. The script
 * reaches this file through two natives:
 *
 *   Sqex03DataMessage.GetString(i)   i in [MAGIC, MAGIC + 1000): text from here
 *     MAGIC+0 / +1         Graphics: the root entry's label / description
 *     MAGIC+2 / +3         System Settings: the same
 *     MAGIC+20 / +29       the title menu's Quit Game entry / its description
 *     MAGIC+21 / +22       the Select menu's Quit Game entry / description
 *     MAGIC+23 / +24       their questions, in the title's Yes/No window
 *     MAGIC+25 / +26       the Select menu's Photo Mode entry / description
 *     MAGIC+100+k          the label of the row shown k-th (of the open page)
 *     MAGIC+200+k          its value (the one being edited)
 *     MAGIC+300+row        a row's description
 *     MAGIC+400+row        a Visual row's label; +500 its value, +600 its description
 *   Sqex03GameOption.UpdateDisplayParam(cmd, a, b) -> int
 *     the settings bridge; its only script caller was the unused page
 *     0 begin   1 change(row, dir)   2 is-default(the row shown a-th)
 *     3 reset   4 apply   5 changed?   6 skip the intro? (the title's
 *     version-check page then hands straight to "Press START": no company,
 *     middleware or UE3 logos, no opening movie; DOD3_SKIP_INTRO=0 keeps them)
 *     7 open(root entry): 3 Graphics, 4 System, 5 Restore Defaults (the
 *     reset and apply that follow cover every page, Visual's rows too)
 *     8 the page's rows
 *     9 the camera's FOV   10 is Graphics or Visual Settings on
 *     screen? (in play, the pause screen's dimming and frost are then left out)
 *     11 to 14: the camera's stick and the view's rotation, for
 *     src/input/camera.cpp
 *     15 to 17: the view's aspect ratio, its FOV and the HUD (DOD3_ASPECT)
 *     18 entering a DLC mission (1.01): keep the Japanese voices?
 *     19 quit the game
 *     20 to 23: the free camera (src/input/freecam.cpp): every view's POV,
 *     and the location, rotation and FOV to put in its place
 *     24 the selected row (the page scrolls to it) -> where it is shown
 *     25 the rows shown at once
 *     26 to 32: the Visual rows: their count, begin, reset, apply,
 *     changed?, change(row, dir), is-default(row)
 *     33 the Select menu's Photo Mode: (0) is it there? (1) it was chosen
 *     34 a speaker's name, a string variable: the English one written into
 *     it when a translation names the speaker otherwise (speaker_name)
 *     35 the menu whose cursor is drawn next (a: its number, b: 1 its
 *     cursor moves up and down, 2 left and right), 36 the cursor itself
 *     (Sqex03GameHUDCommon.DrawCursor: x, y, its length type), 37 a value
 *     arrow beside the selected row of a Settings page (0 left, 1 right; x,
 *     y), 38 the pause screen's kind (0 none: the pause menu, a tutorial,
 *     an item's window, the Select menu), every frame in play; 39 and 40 a
 *     menu's index variable (menu, index, count) -> the entry to set it to;
 *     41 to 43 an entry's place, asked one a frame; 44 is the cursor's sound
 *     held back, 45 play it now: for the mouse in the menus
 *     (src/input/menu_mouse.cpp)
 *   (tools/menu_patch.py has the same numbers, as CMD_*; Cmd below)
 *
 * A mod's script package that this version's functions could not be put
 * into may have an earlier version's pages (dod3_menu_pages() false): they
 * get the rows as 0.7.3 had them (Graphics, System, Advanced Graphics and
 * Picture Settings, seven rows at most, Quit Game's row on System) -- see
 * kOld below.
 *
 * Both natives' exec thunks are replaced in the function registry the
 * script VM calls them through. A thunk evaluates its own arguments from the
 * caller's FFrame (Object at +0x14, Code at +0x18) by running the native
 * for each opcode out of GNatives -- src/cpu/uscript.h does the same.
 *
 * The values are dod3.ini keys (build_rows lists them, and the launcher shows
 * the same list); Apply writes the open page's to dod3.ini and applies the
 * live rows at once -- the display rows too, on Direct3D 12, Vulkan and
 * Metal (LIVE_DISPLAY). The others wait for the next start, and a row whose
 * saved value differs from the running one says so.
 *
 * The pages speak the language of the game's text (dod3_menu_language,
 * src/kernel/mods.cpp): their strings are the catalogues' "in-game" entries
 * (src/lang.h, lang/<code>.po, docs/TRANSLATING.md) -- the Spanish ones in the
 * Spanish fan translation's words ("Ajustes ..."), the French in the game's.
 *
 * The field of view: Sqex03GameCamera.UpdateViewTarget passes every view's
 * final FOV here (bridge 9, with whether the gameplay camera made it) and
 * uses the one returned. DOD3_FOV=+N widens the gameplay camera as a zoom
 * factor -- the tangent of the half-angle times tan((65+N)/2) / tan(65/2) --
 * so its default 65 degrees (horizontal) becomes 65+N and the game's own
 * zooms keep their proportion. Cutscene cameras are left alone. */
#include "cpu/ppu.h"
#include "cpu/eboot.h"       /* the EBOOT version's addresses */
#include "cpu/uscript.h"     /* the script VM, for the two thunks */
#include "input/camera.h"    /* bridge 11 to 14: the camera's stick and the mouse */
#include "input/freecam.h"   /* bridge 20 to 23: the free camera's view */
#include "input/menu_mouse.h"   /* bridge 35, 36: the menus' cursor, for the mouse; the pages under it */
#include "kernel/mods.h"         /* dod3_dlc_jpvoice, dod3_russian_cp1251, dod3_menu_language */
#include "photomode/photomode.h" /* bridge 33: the Select menu's Photo Mode */
#include "patches/prompts.h"     /* DOD3_PROMPTS: the button prompts' glyphs */
#include "patches/sysset.h"      /* the Advanced Graphics page's rows */
#include "lang.h"                /* TR_NOOP: the rows' text, for the launcher's translations */
#include "ui/overlay.h"
#include "ui/ini.h"             /* dod3.ini, edited in place */
#include "util.h"
#ifdef __ANDROID__
#include "os/android/gpu_drivers.h"   /* SGSR2 is offered on an Adreno GPU only */
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include <chrono>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
const char* dod3_settings_path();   /* main.cpp: the dod3.ini read at boot, or the one to create (UTF-8) */
extern "C" void rsx_present_set_screen_aspect(float aspect);    /* rsx_draw_engine.h */
extern "C" float rsx_present_window_aspect(void);
void dod3_hud_aspect(int phase, uint32_t canvas, bool on);       /* src/patches/hud_aspect.cpp */
bool dod3_menu_pages();                                           /* src/patches/menu_patch.cpp */
void dod3_quit();                                                 /* src/main.cpp */
void dod3_fps_reload();             /* main.cpp: DOD3_FPS again */
void dod3_unfocused_reload();       /* main.cpp: DOD3_UNFOCUSED again */
extern "C" volatile int g_rsx_display_reload;   /* rsx_draw_engine.c: the renderer re-reads its display settings */
extern "C" void rsx_upscale_reload(void);       /* rsx_draw_engine.c: RSX_UPSCALE and its quality read again */
extern "C" void rsx_dynres_reload(void);        /* rsx_dynres.c: dynamic resolution's settings read again */
#if defined(_WIN32) || defined(__APPLE__) || defined(PS3RECOMP_VULKAN_ENGINE_SDL) || \
    defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)
extern "C" int g_rsx_aniso;         /* the live anisotropy level: rsx_d3d12_engine.c, rsx_metal_backend.m,
                                       rsx_vulkan_engine.c (Linux) */
#endif
extern "C" int g_rsx_aa;            /* rsx_draw_engine.c: 1 = FXAA at present */

namespace {

/* the EBOOT's (src/cpu/eboot.h) */
const uint32_t THUNK_GETSTRING = DOD3_A_EXEC_GETSTRING;  /* USqex03DataMessage::execGetString */
const uint32_t THUNK_BRIDGE = DOD3_A_EXEC_BRIDGE;     /* USqex03GameOption::execUpdateDisplayParam */
const uint32_t FRAME_CODE = uscript::kFrameCode;
using uscript::eval_int;

const int MAGIC = 900000;

/* The bridge's commands (the header): tools/menu_patch.py's CMD_*, in order. */
enum Cmd {
    CMD_BEGIN,
    CMD_CHANGE,
    CMD_ISDEF,
    CMD_RESET,
    CMD_APPLY,
    CMD_CHANGED,
    CMD_SKIPINTRO,
    CMD_OPEN,
    CMD_ROWS,
    CMD_FOV,
    CMD_GRAPHICS_SHOWN,
    CMD_CAM_DT,
    CMD_CAM_ACTIVE,
    CMD_CAM_AXIS,
    CMD_CAM_VIEW,
    CMD_ASPECT,
    CMD_ASPECT_FOV,
    CMD_HUD,
    CMD_DLC_JPVOICE,
    CMD_QUIT,
    CMD_FREECAM_POV,
    CMD_FREECAM_LOC,
    CMD_FREECAM_ROT,
    CMD_FREECAM_FOV,
    CMD_SCROLL,
    CMD_SHOWN,
    CMD_V_ROWS,
    CMD_V_BEGIN,
    CMD_V_RESET,
    CMD_V_APPLY,
    CMD_V_CHANGED,
    CMD_V_CHANGE,
    CMD_V_ISDEF,
    CMD_PHOTOMODE,
    CMD_SPEAKER,
    CMD_MENU_ID,
    CMD_MENU_CURSOR,
    CMD_MENU_ARROW,
    CMD_MENU_OPEN,
    CMD_MENU_WANT,
    CMD_MENU_WANTED,
    CMD_MENU_SURVEY,
    CMD_MENU_SURVEY_K,
    CMD_MENU_SURVEY_AT,
    CMD_SOUND_MUTED,
    CMD_SOUND_NOW,
    CMD_PAUSE_PAGE,
    CMD_HOVER_SOUND,
};

/* The script passes floats as their bits in an int. */
float as_float(int bits)
{
    float f;
    memcpy(&f, &bits, 4);
    return f;
}
int as_bits(float f)
{
    int b;
    memcpy(&b, &f, 4);
    return b;
}

const double kRadian = 3.14159265358979 / 180.0;   /* a degree, in radians */

uint32_t app_realloc(ppu_context* ctx, uint32_t p, uint32_t size)
{
    ctx->gpr[3] = p;
    ctx->gpr[4] = size;
    ctx->gpr[5] = 8;
    DOD3_FN_APP_REALLOC(ctx);
    dod3_drain(ctx);
    return (uint32_t)ctx->gpr[3];
}

/* UTF-8 to UTF-16 (the Basic Multilingual Plane: all the text here).
 * When a CP1251-in-Latin1 Russian mod is active, convert UTF-8 Cyrillic to
 * CP1251-in-Latin1 while preserving U+2014 (which Font_All supports). */
std::u16string utf16(const std::string& s)
{
    const bool cp1251 = dod3_russian_cp1251();
    std::u16string out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char)s[i];
        const int n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : 1;
        uint32_t u = n == 1 ? c : n == 2 ? (c & 0x1F) : (c & 0x0F);
        for (int k = 1; k < n && i + k < s.size(); k++) u = u << 6 | ((unsigned char)s[i + k] & 0x3F);
        if (cp1251) {
            if (u >= 0x0410 && u <= 0x044F)
                u = u - 0x0410 + 0x00C0;
            else if (u == 0x0401)
                u = 0x00A8;
            else if (u == 0x0451)
                u = 0x00B8;
            else if (u == 0x2116)
                u = 0x00B9;
        }
        out += (char16_t)u;
        i += n;
    }
    return out;
}

/* *fs = text, as the thunk assigns: Data reallocated to the exact size,
 * Num = Max = characters + the terminator, UTF-16. */
void set_fstring(ppu_context* ctx, uint32_t fs, const std::u16string& t)
{
    const uint32_t n = (uint32_t)t.size() + 1;
    const uint32_t data = app_realloc(ctx, vm_read32(fs), n * 2);
    for (uint32_t i = 0; i + 1 < n; i++) vm_write16(data + 2 * i, t[i]);
    vm_write16(data + 2 * (n - 1), 0);
    vm_write32(fs, data);
    vm_write32(fs + 4, n);
    vm_write32(fs + 8, n);
}
void set_fstring(ppu_context* ctx, uint32_t fs, const std::string& text) { set_fstring(ctx, fs, utf16(text)); }

/* ---- the pages' language ---------------------------------------------------- */

/* The text as the pages show it: the "in-game" line of the language the pages
 * use (src/lang.h trg), else the English. */
const char* page_text(const char* en) { return dod3::trg(en); }

/* The letters the game's font draws: those of its English and French text and
 * of the Spanish translation's, which brings no font of its own -- ASCII,
 * Latin-1, Œ and œ, and General Punctuation's dashes, quotes and ellipsis. */
bool font_has(uint32_t u)
{
    if (dod3_russian_cp1251() &&
        ((u >= 0x0410 && u <= 0x044F) || u == 0x0401 || u == 0x0451 || u == 0x2116 || u == 0x2014))
        return true;
    return (u >= 0x20 && u < 0x7F) || (u >= 0xA0 && u <= 0xFF) || u == 0x152 || u == 0x153 ||
           (u >= 0x2010 && u <= 0x2026);
}

/* The pages' language, once (dod3_menu_language, src/kernel/mods.cpp): the
 * game's text's. One the port picked by itself is used only if the game's font
 * has every letter of its lines; one the player or a mod named, as it is. */
void pages_language()
{
    static bool done = false;
    if (done) return;
    done = true;
    std::filesystem::path file;
    bool chosen = false;
    const char* why = "";
    const std::string want = dod3_menu_language(&file, &chosen, &why);
    std::string use = dod3::set_game_language(want, file);
    const char* left = use == want ? "" : ": no catalogue has it";
    if (use != "en" && !chosen && !dod3::game_lines_only(font_has)) {
        use = dod3::set_game_language("en");
        left = ": its lines have letters the game's font lacks";
    }
    fprintf(stderr, "[menu] the Settings pages in %s (%s, %s%s)\n", use.c_str(), why, want.c_str(), left);
}

const char* const kDoNotClose = TRC_NOOP("in-game", "Do not close the game.");

/* ---- the console's name in the title's notices -------------------------------- */

/* The title's save and data-check notices end "Do not turn off your
 * PlayStation(R)3 system." (title_menu 14, 18, 21, 23 and 24; intermission
 * 46 has "Please do not turn off the ..."; the French ones "N'éteignez pas le
 * système ..." and "Ne pas éteindre le système ..."). Here what must not be
 * done is closing the game: that line, and only it, says so instead, in the
 * language the line is in. A line worded another way is a translation mod's:
 * the pages' language's "Do not close the game." if it has one, else left as
 * it is. *fs is the string the title's GetString has just returned; a line
 * ends at character 5. */
void pc_wording(ppu_context* ctx, uint32_t fs)
{
    const uint32_t data = vm_read32(fs), num = vm_read32(fs + 4);
    if (!data || num < 16 || num > 512) return;
    std::u16string t(num - 1, u'\0');
    bool mark = false;
    for (uint32_t i = 0; i + 1 < num; i++) {
        t[i] = (char16_t)vm_read16(data + 2 * i);
        mark |= t[i] == 0x00AE;   /* the (R) */
    }
    if (!mark) return;
    const size_t at = t.find(u"PlayStation®" u"3");
    if (at == std::u16string::npos) return;
    const size_t brk = t.rfind(u'\x05', at), from = brk == std::u16string::npos ? 0 : brk + 1;
    size_t to = t.find(u'\x05', at);
    if (to == std::u16string::npos) to = t.size();
    pages_language();
    const char16_t* with = nullptr;
    const char* own = page_text(kDoNotClose);   /* the pages' language's */
    std::u16string own16;
    if (!t.compare(from, 6, u"Please"))
        with = u"Please do not close the game.";
    else if (!t.compare(from, 6, u"Do not"))
        with = u"Do not close the game.";
    else if (!t.compare(from, 2, u"N'") || !t.compare(from, 3, u"Ne "))
        with = u"Ne fermez pas le jeu.";
    else if (own != kDoNotClose)
        with = (own16 = utf16(own)).c_str();
    if (!with) return;
    t.replace(from, to - from, with);
    set_fstring(ctx, fs, t);
}

/* ---- the speakers' names (#57) ----------------------------------------------- */

/* A speaker's name, the string at `fs` (bridge 34, before the script tells
 * the speaker by it: tools/menu_patch.py speaker_names): when the pages'
 * language's catalogue -- a translation mod's -- has it as the translation of
 * a "speaker" line, the English of that line is written into it, the name the
 * game knows the speaker by. 1 if it was. What is shown is read apart. */
int speaker_name(ppu_context* ctx, uint32_t fs)
{
    static std::unordered_map<std::u16string, std::string>* names;   /* translation -> English, made once */
    if (!names) {
        pages_language();
        names = new std::unordered_map<std::u16string, std::string>;
        for (const auto& [en, t] : dod3::game_lines("speaker"))
            if (t != en) names->emplace(utf16(t), en);
        if (!names->empty()) {
            fprintf(stderr, "[menu] %zu speakers' names from the catalogue\n", names->size());
        } else if (dod3_russian_cp1251()) {
            static const struct {
                const char* ru;
                const char* en;
            } kRuSpeakers[] = {
                { "Нулевая", "Zero" },
                { "Михаил", "Mikhail" },
                { "Женщина-солдат", "Female Soldier" },
                { "Солдат", "Soldier" },
                { "Окта", "Octa" },
                { "Сент", "Cent" },
                { "Дито", "Dito" },
                { "Декад", "Decadus" },
                { "Первая", "One" },
                { "Вторая", "Two" },
                { "Третья", "Three" },
                { "Четвёртая", "Four" },
                { "Пятая", "Five" },
                { "Майкл", "Michael" },
                { "Фея", "Fairy" },
                { "Аккорд", "Accord" },
                { "Габриэль", "Gabriella" },
                { "Габриэлла", "Gabriella" },
                { "Брат Первой", "One's Brother" },
                { "Гомункул", "Homunculus" },
                { "Огромные гиганты", "Greater Gigas" },
                { "Солдат 3", "Soldier 3" },
                { "Солдат 4", "Soldier 4" },
                { "Солдат 5", "Soldier 5" },
                { "Солдат 6", "Soldier 6" },
                { "Солдат 7", "Soldier 7" },
                { "Солдат A", "Soldier A" },
                { "Солдат B", "Soldier B" },
                { "Солдаты 3/4", "Soldiers 3/4" },
                { "Солдаты C/D/G", "Soldiers C/D/G" },
                { "? ? ?\n(Аккорд)", "? ? ?\n(Accord)" },
            };
            for (const auto& s : kRuSpeakers) names->emplace(utf16(s.ru), s.en);
            fprintf(stderr, "[menu] %zu Russian speakers' names\n", names->size());
        }
    }
    if (!fs || names->empty()) return 0;
    const uint32_t data = vm_read32(fs), num = vm_read32(fs + 4);
    if (!data || num < 2 || num > 256) return 0;
    std::u16string t(num - 1, u'\0');
    for (uint32_t i = 0; i + 1 < num; i++) t[i] = (char16_t)vm_read16(data + 2 * i);
    const auto it = names->find(t);
    if (it == names->end()) return 0;
    set_fstring(ctx, fs, it->second);
    return 1;
}

/* ---- the settings ---------------------------------------------------------- */

struct Choice {
    const char* value;
    const char* text;
};
struct Row {
    const char* key;          /* dod3.ini / environment name */
    const char* label;
    const char* desc;
    std::vector<Choice> choices;   /* value NULL: the key unset */
    int def;                  /* index of the default */
    bool live;                /* applied at once (else on the next start) */
    int running, saved, pending;   /* choice indices; -1 = a value not in the list */
    std::string other;        /* that value */
    int page;                 /* PAGE_GRAPHICS, PAGE_SYSTEM, PAGE_VISUAL (an earlier version's pages: kOld) */
    void (*apply_fn)(const char* value);   /* a live row's own apply (src/patches/sysset.cpp) */
    bool range;               /* a run of numbers (Dod3RowSpec::range) */
    bool preset;              /* the Quality Preset row: its value is the detail rows' (sync_preset) */
};

/* An earlier version's pages in a mod's script package (dod3_menu_pages()
 * false: this version's could not be put into it). Theirs are 0.7.3's: the
 * root's entries 3 to 7 open Graphics, System, Advanced Graphics, Picture
 * Settings and Quit Game, each page shows seven rows at most and does not
 * scroll, and the Visual Settings page is the title's alone. They get the rows
 * as 0.7.3 had them, in the order rows are made (build_rows); Quit Game's one
 * row, Yes to quit, on System Settings as 0.7.3 put it with such a package. */
enum { OLD_GRAPHICS, OLD_SYSTEM, OLD_ADVANCED, OLD_PICTURE, OLD_QUIT, OLD_PAGES };
const struct {
    const char* key;
    int page;
} kOld[] = {
    { "DOD3_ASPECT", OLD_ADVANCED },   { "DOD3_SHADOWS", OLD_ADVANCED },       { "DOD3_MOTION_BLUR", OLD_ADVANCED },
    { "DOD3_POSTFX", OLD_ADVANCED },   { "DOD3_DOF", OLD_ADVANCED },           { "DOD3_DRAW_DISTANCE", OLD_ADVANCED },
    { "DOD3_TREE_LOD", OLD_ADVANCED }, { "RSX_BACKEND", OLD_SYSTEM },          { "DOD3_SCREEN_BLOOD", OLD_SYSTEM },
    { "RSX_HDR", OLD_PICTURE },            { "RSX_HDR_WHITE", OLD_PICTURE },      { "RSX_HDR_PEAK", OLD_PICTURE },
    { "RSX_HDR_CONTRAST", OLD_PICTURE },   { "RSX_HDR_SATURATION", OLD_PICTURE }, { "RSX_HDR_GAMMA", OLD_PICTURE },
    { "RSX_HDR_HUE", OLD_PICTURE },        { "RSX_HDR_HIGHLIGHTS", OLD_PICTURE }, { "DOD3_POSTFX_QUALITY", OLD_PICTURE },
};
const char* const kQuitKey = "DOD3_QUIT";   /* that Quit Game row: a name only, never in dod3.ini */
const size_t kOldRows = 7;                  /* their pages' rows, at most */

/* Graphics, most wanted first: the screen, the frame rate, the camera,
 * then how the picture is made and its effects; the renderer, which waits for
 * the next start, last. A row not listed goes after these. */
const char* const kGraphicsOrder[] = {
    "RSX_SCALE",       "RSX_DISPLAY",        "PS3_CONSOLE_MODE", "DOD3_ASPECT",         "DOD3_FPS",
    "RSX_VSYNC",       "DOD3_FOV",           "RSX_AA",           "RSX_ANISO",           "DOD3_PERF_OVERLAY",
    "RSX_UPSCALE", "RSX_UPSCALE_QUALITY", "RSX_UPSCALE_SHARPNESS", "RSX_DLSS_PRESET",
    "RSX_FRAMEGEN", "RSX_FRAMEGEN_MULT", "RSX_REFLEX",
    DOD3_QUALITY_KEY, "DOD3_TEXTURES",
    "DOD3_SHADOWS",    "DOD3_DRAW_DISTANCE", "DOD3_TREE_LOD",    "DOD3_CHARACTER_LOD",  "DOD3_EFFECTS",
    "DOD3_DECALS",     "DOD3_POSTFX_QUALITY", "DOD3_MOTION_BLUR", "DOD3_DOF",           "DOD3_POSTFX",
    "RSX_BACKEND",
};

std::vector<Row> s_rows;            /* every page's */
const int NPAGES = 2;               /* the root's entries: Graphics, System */
const int kShown = 10;              /* a page's rows on screen at once (tools/menu_patch.py draws as many as asked) */
std::vector<int> s_page_rows[OLD_PAGES];   /* each page's, in order (PAGE_VISUAL: the Visual rows) */
int s_page;                         /* the page open; -1: every page (Restore Defaults) */
int s_top;                          /* the open page's first row on screen */
bool s_old;                         /* an earlier version's pages (kOld) */
bool s_init;
float s_fov_k = 1.0f;               /* DOD3_FOV as a zoom factor on tan(FOV/2) */
float s_aspect;                     /* DOD3_ASPECT: the screen's width over its height; 0: the title's 16:9 */
bool s_aspect_auto;                 /* DOD3_ASPECT=auto: the window's */
float s_aspect_from;                /* the ratio the view had (bridge 15); 0: not constrained, left alone */
float s_aspect_now;                 /* the one it has (0: as it was) */

void set_fov(const char* v)
{
    const double add = v ? atof(v) : 0.0;
    s_fov_k = (float)(tan((65.0 + add) * kRadian / 2) / tan(65.0 * kRadian / 2));
}

/* A screen shape the view can take: 5:4 to 8:1, and not 16:9 (the title's). */
float aspect_ok(float a)
{
    a = a < 1.25f ? 1.25f : a > 8.0f ? 8.0f : a;
    return fabsf(a / (16.0f / 9.0f) - 1.0f) < 0.01f ? 0.0f : a;
}

/* DOD3_ASPECT: W:H or a ratio, or auto (the window's); 21:9 is the 2560x1080
 * and 5120x2160 screens' 64:27. Unset: the title's 16:9. The present is told
 * the screen's shape: the frame is shown in that shape, in the middle of the
 * window, and what is 16:9 in it (the title, movies) in the middle of that. */
void set_aspect(const char* v)
{
    float w = 0.0f, h = 0.0f;
    s_aspect = 0.0f;
    s_aspect_auto = v && !strcmp(v, "auto");
    if (v && *v && !s_aspect_auto) {
        if (sscanf(v, "%f:%f", &w, &h) == 2 && h > 0.0f)
            s_aspect = (w == 21.0f && h == 9.0f) ? 64.0f / 27.0f : w / h;
        else
            s_aspect = (float)atof(v);
        s_aspect = s_aspect > 0.0f ? aspect_ok(s_aspect) : 0.0f;
    }
    rsx_present_set_screen_aspect(s_aspect_auto ? 0.0f : s_aspect > 0.0f ? s_aspect : 16.0f / 9.0f);
}

/* The rows a command covers: a page's (the open one's), or every page's (-1). */
template <class F> void each_on(int page, F f)
{
    for (Row& r : s_rows)
        if (page < 0 || r.page == page) f(r);
}
template <class F> void each(F f) { each_on(s_page, f); }

const std::vector<int>& open_rows() { return s_page_rows[s_page > 0 ? s_page : 0]; }

Row* row_at(int k)
{
    const std::vector<int>& v = open_rows();
    return k >= 0 && k < (int)v.size() ? &s_rows[v[k]] : nullptr;
}

/* The Visual rows, after the title's own on its Visual Settings page. */
Row* visual_at(int k)
{
    if (s_old) return nullptr;
    const std::vector<int>& v = s_page_rows[PAGE_VISUAL];
    return k >= 0 && k < (int)v.size() ? &s_rows[v[k]] : nullptr;
}

/* The open page's rows on screen at once. */
int shown_rows()
{
    const int n = (int)open_rows().size();
    return n < kShown ? n : kShown;
}

/* The row kept beyond the selected one as the page scrolls with the keys,
 * when there is one: none while the mouse points (any row on screen is
 * pointed at as it is, and the wheel scrolls the page). */
int scroll_margin(int shown) { return shown >= 3 && !dod3_menu_mouse_pointing() ? 1 : 0; }

/* Would selecting `row` leave the open page's rows where they are (no
 * scroll)? For the mouse, which points only at such rows. */
bool row_keeps_page(int row)
{
    const int n = (int)open_rows().size(), shown = shown_rows();
    if (row < 0 || row >= n) return false;
    const int margin = scroll_margin(shown);
    if (row - margin < s_top && s_top > 0) return false;
    if (row + margin > s_top + shown - 1 && s_top < n - shown) return false;
    return row >= s_top && row < s_top + shown;
}

/* The selected row is `sel`: the first row on screen moves so that it is
 * shown, with the margin beyond it when the selection has just moved (a
 * value changed on the last row shown leaves the page as it is). Where it
 * is shown. */
int s_scroll_sel = -1;   /* the selection the page last scrolled to */
int scroll_to(int sel)
{
    const int n = (int)open_rows().size(), shown = shown_rows();
    if (sel < 0 || sel >= n) return 0;
    const int margin = sel != s_scroll_sel ? scroll_margin(shown) : 0;
    s_scroll_sel = sel;
    if (sel - margin < s_top) s_top = sel - margin;
    if (sel + margin > s_top + shown - 1) s_top = sel + margin - (shown - 1);
    if (s_top > n - shown) s_top = n - shown;
    if (s_top < 0) s_top = 0;
    return sel - s_top;
}

int find_choice(const Row& r, const char* v)
{
    for (size_t i = 0; i < r.choices.size(); i++) {
        const char* c = r.choices[i].value;
        if (!v || !*v) {
            if (!c) return (int)i;
            continue;
        }
        if (c && !strcmp(c, v)) return (int)i;
        if (c && r.key == std::string("RSX_SCALE") && atof(c) == atof(v)) return (int)i;
    }
    /* A switch whose unset state is its first choice reads the opposite of its
     * other one as that state, as the renderer and the engine's switches do:
     * RSX_HDR=0 is Off, DOD3_MOTION_BLUR=1 On -- not a Custom value. */
    if (v && *v && r.choices.size() == 2 && !r.choices[0].value && r.choices[1].value) {
        const char* other = r.choices[1].value;
        if ((!strcmp(other, "1") && v[0] == '0') || (!strcmp(other, "0") && !strcmp(v, "1"))) return 0;
    }
    return -1;
}

void read_current(Row& r, int& idx)
{
    const char* v = getenv(r.key);
    idx = find_choice(r, v);
    if (idx < 0) {
        if (!v || !*v)
            idx = r.def;
        else
            r.other = v;
    }
}

Row* row_named(const char* key)
{
    for (Row& r : s_rows)
        if (!strcmp(r.key, key)) return &r;
    return nullptr;
}

/* The Quality Preset row (src/patches/sysset.h) shows the preset the detail
 * rows' values being edited match, or Custom (-1); it is never written, so
 * its saved and running values are that too. */
void sync_preset()
{
    Row* q = row_named(DOD3_QUALITY_KEY);
    if (!q) return;
    int now = -1;
    for (int p = 0; p < DOD3_PRESETS && now < 0; p++) {
        bool all = true;
        for (const Dod3PresetRow& m : dod3_presets())
            if (const Row* r = row_named(m.key))
                if (r->pending != find_choice(*r, m.values[p])) all = false;
        if (all) now = p;
    }
    q->pending = q->saved = q->running = now;
}

/* The Quality Preset row a step on (round; from Custom, from Original): the
 * detail rows take that preset's values. */
void step_preset(Row* q, int dir)
{
    const int from = q->pending >= 0 ? q->pending : DOD3_PRESET_ORIGINAL;
    const int p = (from + (dir > 0 ? 1 : -1) + DOD3_PRESETS) % DOD3_PRESETS;
    for (const Dod3PresetRow& m : dod3_presets())
        if (Row* r = row_named(m.key)) {
            const int i = find_choice(*r, m.values[p]);
            if (i >= 0) r->pending = i;
        }
}

/* The renderer applies RSX_DISPLAY / RSX_VSYNC / RSX_SCALE changes at its
 * next window pump (g_rsx_display_reload); the Direct3D 12, Vulkan and
 * Metal engines do. */
#if defined(_WIN32) || defined(__APPLE__) || defined(PS3RECOMP_VULKAN_ENGINE_SDL) || \
    defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)
#define LIVE_DISPLAY true
#else
#define LIVE_DISPLAY false
#endif

/* The frame rate's choices: Adaptive, 30 (the title's own scheme: the key
 * unset), every rate from 31 to 360, then Unlimited past it -- a range row
 * (Dod3RowSpec::range): stepped faster while held, a slider in the launcher. */
const int kFpsLow = 30, kFpsHigh = 360;
std::vector<std::pair<const char*, const char*>> fps_choices()
{
    static char nums[kFpsHigh - kFpsLow][4];   /* "31" to "360" */
    static const bool made = [] {
        for (int n = kFpsLow + 1; n <= kFpsHigh; n++) snprintf(nums[n - kFpsLow - 1], sizeof nums[0], "%d", n);
        return true;
    }();
    (void)made;
    std::vector<std::pair<const char*, const char*>> c = { { "adaptive", TRG_NOOP("Adaptive") },
                                                           { NULL, TRG_NOOP("30 (Original)") } };
    for (const char* n : nums) c.push_back({ n, n });
    c.push_back({ "uncapped", TRG_NOOP("Unlimited") });
    return c;
}

/* The desktop renderers choose their upscaling pipelines and swap chain
 * at startup. Keep the same hardware checks for both settings screens. */
void display_rows(std::vector<Dod3RowSpec>& rows, bool in_game)
{
#ifdef _WIN32
    const char* backend = getenv("RSX_BACKEND");
    const bool vk = backend && !_stricmp(backend, "vulkan");
#ifdef PS3RECOMP_VK_FSR3
    const bool vk_temporal = vk;
#else
    const bool vk_temporal = false;
#endif
    /* The upscalers (docs/PLAYING.md): the vendors' where their library is
     * beside the executable (the renderer loads them from there), the
     * renderer's own two always. DLSS in a build made with NVIDIA's SDK, on
     * a system with an NVIDIA card (what its licence allows, and where it
     * runs). */
    {
        Dod3RowSpec r{ .key = "RSX_UPSCALE",
                       .label = TRG_NOOP("Upscaling"),
                       .desc = in_game ? TRC_NOOP("in-game", "Render at a lower resolution.")
                                       : TR_NOOP("Draws the scene smaller and rebuilds it at the Resolution. The interface stays sharp."),
                       .choices = { { nullptr, TRG_NOOP("Off") } } };
#ifdef DOD3_DLSS
        if ((!vk || vk_temporal) && dod3::beside_exe("nvngx_dlss.dll") && dod3::nvidia_gpu()) r.choices.push_back({ "dlss", "DLSS" });
#endif
        if (vk_temporal || (!vk && dod3::beside_exe("amd_fidelityfx_loader_dx12.dll") && dod3::beside_exe("amd_fidelityfx_upscaler_dx12.dll")))
            r.choices.push_back({ "fsr3", "FSR 3" });
        if (!vk && dod3::beside_exe("libxess.dll")) r.choices.push_back({ "xess", "XeSS" });
        r.choices.push_back({ "taa", TRG_NOOP("Built-in") });
        if (!vk) r.choices.push_back({ "fsr", "FSR 1.0" });
        rows.push_back(r);
    }
#elif defined(__APPLE__)
    /* The Mac's: Apple's MetalFX, temporal (rsx_metal_backend.m, "two sizes"). */
    rows.push_back({ .key = "RSX_UPSCALE",
                     .label = TRG_NOOP("Upscaling"),
                     .desc = in_game ? TRC_NOOP("in-game", "Render at a lower resolution.")
                                     : TR_NOOP("Draws the scene smaller and rebuilds it at the Resolution. The interface stays sharp."),
                     .choices = { { nullptr, TRG_NOOP("Off") }, { "metalfx", "MetalFX" } } });
#elif (defined(PS3RECOMP_VULKAN_ENGINE_SDL) || defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)) && !defined(__ANDROID__)
    /* The Vulkan renderer's (Linux, the consoles: the toolkit's
     * rsx_vulkan_upscale.inc): AMD's FSR 3.1 where the build has it compiled
     * in (PS3RECOMP_VK_FSR3) and the renderer's own. Android adds RSX_UPSCALE
     * (including FSR 1.0 and SGSR2) and RSX_UPSCALE_QUALITY in
     * dod3_setting_rows (src/ui/settings_menu.cpp) so the launcher and the
     * in-game settings share one set of rows. */
    {
        Dod3RowSpec r{ .key = "RSX_UPSCALE",
                       .label = TRG_NOOP("Upscaling"),
                       .desc = in_game ? TRC_NOOP("in-game", "Render at a lower resolution.")
                                       : TR_NOOP("Draws the scene smaller and rebuilds it at the Resolution. The interface stays sharp."),
                       .choices = { { nullptr, TRG_NOOP("Off") } } };
#ifdef PS3RECOMP_VK_FSR3
        r.choices.push_back({ "fsr3", "FSR 3" });
#endif
        r.choices.push_back({ "taa", TRG_NOOP("Built-in") });
        rows.push_back(r);
    }
#endif
#if (defined(_WIN32) || defined(__APPLE__) || defined(PS3RECOMP_VULKAN_ENGINE_SDL) || \
     defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)) && \
    !defined(__ANDROID__)
    rows.push_back({ .key = "RSX_UPSCALE_QUALITY",
                     .label = TRG_NOOP("Upscaling Quality"),
                     .desc = in_game ? TRC_NOOP("in-game", "Set the internal render scale.")
                                     : TR_NOOP("How much smaller the scene is drawn. Native keeps its size and only smooths edges."),
                     .choices = { { nullptr, TRG_NOOP("Auto") },
                                  { "native", TRG_NOOP("Native") },
                                  { "quality", TRG_NOOP("Quality") },
                                  { "balanced", TRG_NOOP("Balanced") },
                                  { "performance", TRG_NOOP("Performance") },
                                  { "ultra", TRG_NOOP("Ultra Performance") } } });
#endif
#ifdef _WIN32
    /* the sharpening after any upscaler (the Direct3D 12 engine's: FSR's own,
     * the others' by the engine's pass, the built-in one's too) */
    rows.push_back({ .key = "RSX_UPSCALE_SHARPNESS",
                     .label = TRG_NOOP("Upscaling Sharpness"),
                     .desc = in_game ? TRC_NOOP("in-game", "Sharpen the upscaled image.")
                                     : TR_NOOP("How much an upscaled picture is sharpened."),
                     .choices = { { nullptr, TRG_NOOP("Default") },
                                  { "0", TRG_NOOP("Off") },
                                  { "0.2", "20%" },
                                  { "0.4", "40%" },
                                  { "0.6", "60%" },
                                  { "0.8", "80%" },
                                  { "1", "100%" } } });
#endif
#ifdef _WIN32
    /* Frame generation: AMD's (any GPU) where its library is there; NVIDIA's
     * DLSS Frame Generation through Streamline (an RTX 40 or 50; the renderer
     * finds out which, and falls back to FSR's where it does not run) in a
     * build made with Streamline's headers, its files beside the executable,
     * on an NVIDIA card. Reflex with Streamline on any NVIDIA card. */
    {
        const bool fsr_fg = vk_temporal || (!vk && dod3::beside_exe("amd_fidelityfx_loader_dx12.dll") &&
                            dod3::beside_exe("amd_fidelityfx_framegeneration_dx12.dll"));
        bool sl = false, dlss_fg = false, reflex = false;
#ifdef DOD3_STREAMLINE
        sl = !vk && dod3::beside_exe("sl.interposer.dll") && dod3::beside_exe("sl.common.dll") && dod3::nvidia_gpu();
        dlss_fg = sl && dod3::beside_exe("sl.dlss_g.dll") && dod3::beside_exe("nvngx_dlssg.dll");
        reflex = sl && dod3::beside_exe("sl.reflex.dll") && dod3::beside_exe("sl.pcl.dll");
#endif
        if (fsr_fg || dlss_fg) {
            Dod3RowSpec r{ .key = "RSX_FRAMEGEN",
                           .label = TRG_NOOP("Frame Generation"),
                           .desc = in_game ? TRC_NOOP("in-game", "Generate intermediate frames.")
                                           : TR_NOOP("Shows generated frames between those the game draws. DLSS: RTX 40 and 50."),
                           .choices = { { nullptr, TRG_NOOP("Off") } } };
            if (fsr_fg) r.choices.push_back({ "fsr", "FSR" });
            if (dlss_fg) r.choices.push_back({ "dlss", "DLSS" });
            rows.push_back(r);
        }
        if (dlss_fg)
            rows.push_back({ .key = "RSX_FRAMEGEN_MULT",
                             .label = TRG_NOOP("Frame Generation Multiplier"),
                             .desc = in_game ? TRC_NOOP("in-game", "DLSS frames per rendered frame.")
                                             : TR_NOOP("DLSS: frames shown for each drawn. Auto follows the display's refresh rate."),
                             .choices = { { nullptr, "2x" }, { "3", "3x" }, { "4", "4x" }, { "6", "6x" },
                                          { "auto", TRG_NOOP("Auto") } } });
        if (reflex)
            rows.push_back({ .key = "RSX_REFLEX",
                             .label = TRG_NOOP("NVIDIA Reflex"),
                             .desc = in_game ? TRC_NOOP("in-game", "Reduce input latency.")
                                             : TR_NOOP("Lower input latency. Always on while DLSS generates frames."),
                             .choices = { { nullptr, TRG_NOOP("Off") }, { "on", TRG_NOOP("On") },
                                          { "boost", TRG_NOOP("On + Boost") } } });
    }
#endif
#if defined(_WIN32) && defined(DOD3_DLSS)
    /* the DLSS upscaler's model (rsx_upscalers_d3d12.cpp: RSX_DLSS_PRESET) */
    if ((!vk || vk_temporal) && dod3::beside_exe("nvngx_dlss.dll") && dod3::nvidia_gpu())
        rows.push_back({ .key = "RSX_DLSS_PRESET",
                         .label = TRG_NOOP("DLSS Model"),
                         .desc = in_game ? TRC_NOOP("in-game", "Choose a DLSS upscaling model.")
                                         : TR_NOOP("Transformer looks best; CNN is lighter on an RTX 20 or 30."),
                         .choices = { { nullptr, TRG_NOOP("NVIDIA Default") },
                                      { "k", TRG_NOOP("Transformer (K)") },
                                      { "m", TRG_NOOP("Transformer 2 (M)") },
                                      { "l", TRG_NOOP("Transformer 2 (L)") },
                                      { "e", TRG_NOOP("CNN (E)") } } });
#endif
    /* the in-game layer's (src/ui/overlay.h): every renderer draws it */
    rows.push_back({ .key = "DOD3_PERF_OVERLAY",
                     .label = TRG_NOOP("Performance Overlay"),
                     .desc = in_game ? TRC_NOOP("in-game", "Show FPS or a frame time graph.")
                                     : TR_NOOP("The frame rate at the top left of the game. Detailed adds the frame times."),
                     .choices = { { nullptr, TRG_NOOP("Off") },
                                  { "fps", TRG_NOOP("Frame Rate") },
                                  { "full", TRG_NOOP("Detailed") } },
                     .live = true,
                     .apply = dod3_overlay_performance });
}

/* Every page's rows: what each is, not what it is set to, in the order they
 * are made (0.7.3's, which an earlier version's pages show: kOld); by_priority
 * puts Graphics' in its order. The launcher (src/ui/launcher.cpp) shows the
 * same list. */
void build_rows(std::vector<Dod3RowSpec>& rows, bool in_game)
{
    rows.push_back({ "RSX_SCALE",
                     TRG_NOOP("Resolution"),
                     TRG_NOOP("The resolution the game is drawn at."),
                     { { "0.375", "480x270" },
                       { "0.5", "640x360" },   /* below the original: for a handheld's GPU (the Switch) */
                       { "0.625", "800x450" },
                       { "0.75", "960x540" },
                       { "1", TRG_NOOP("1280x720 (Original)") },
                       { "1.5", "1920x1080" },
                       { "2", "2560x1440" },
                       { "3", "3840x2160" },
                       { "4", "5120x2880" } },
                     4,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_GRAPHICS });
#if defined(__ANDROID__)
    /* The Vulkan backend's upscalers (docs/PLAYING.md): FSR 1.0, one frame;
     * SGSR2, several of them, which needs the title's depth and view. Both
     * draw the scene at a fraction of the Resolution and enlarge it at the
     * present, the whole frame with it. Dynamic resolution is the other way
     * to spend less on the scene, and the two are not combined: with it on,
     * no upscaler runs. */
    {
        Dod3RowSpec r{ "RSX_UPSCALE",
                       TRG_NOOP("Upscaling"),
                       TRG_NOOP("Draws the scene smaller and enlarges it at the Resolution."),
                       { { nullptr, TRG_NOOP("Off") } },
                       0,
                       LIVE_DISPLAY,
                       nullptr,
                       PAGE_GRAPHICS };
#ifdef PS3RECOMP_VK_FSR3
        r.choices.push_back({ "fsr3", "FSR 3" });         /* AMD FSR 3.1, as the launcher offers it */
#endif
        r.choices.push_back({ "taa", TRG_NOOP("Built-in") });
        r.choices.push_back({ "fsr", "FSR 1.0" });
        /* SGSR2 is Qualcomm's (Snapdragon Game Super Resolution): offered on
         * an Adreno GPU, where it is designed to run. */
        if (dod3drivers::sgsr2_supported()) r.choices.push_back({ "sgsr2", "SGSR2" });
        rows.push_back(r);
    }
    {
        /* 30% to 100% of the Resolution, in steps of five: a slider in the
         * launcher, a row the pad steps in the game's menu. The fraction the
         * engine takes (RSX_UPSCALE_QUALITY, 0.3 to 1); unset, it draws at
         * 67% for a temporal upscaler and at the whole Resolution for FSR 1.0,
         * so 65% is the nearest choice here. */
        Dod3RowSpec r{ "RSX_UPSCALE_QUALITY",
                       TRG_NOOP("Upscale Amount"),
                       TRG_NOOP("How much of the Resolution the scene is drawn at, with an upscaler on."),
                       {},
                       7,
                       LIVE_DISPLAY,
                       nullptr,
                       PAGE_GRAPHICS,
                       true };
        static char pct[16][5];   /* the row shows "30%" to "100%" ... */
        static char val[16][6];   /* ... and dod3.ini gets "0.30" to "1" */
        int i = 0;
        for (int v = 30; v <= 100; v += 5, i++) {
            snprintf(pct[i], sizeof pct[i], "%d%%", v);
            if (v == 100) snprintf(val[i], sizeof val[i], "1");
            else snprintf(val[i], sizeof val[i], "%.2f", v / 100.0);
            r.choices.push_back({ val[i], pct[i] });
        }
        rows.push_back(r);
    }
    {
        /* The sharpening after an upscaler, 0% (none) to 100% (the most):
         * FSR 1.0's own RCAS, and for SGSR2 the same pass over its result.
         * Unset, 30%. */
        Dod3RowSpec r{ "RSX_UPSCALE_SHARPNESS",
                       TRG_NOOP("Sharpness"),
                       TRG_NOOP("Sharpens an upscaled picture. 0% is off, 100% the most."),
                       {},
                       6,
                       LIVE_DISPLAY,
                       nullptr,
                       PAGE_GRAPHICS,
                       true };
        static char pct[21][5];
        static char val[21][5];
        int i = 0;
        for (int v = 0; v <= 100; v += 5, i++) {
            snprintf(pct[i], sizeof pct[i], "%d%%", v);
            if (v == 100) snprintf(val[i], sizeof val[i], "1");
            else snprintf(val[i], sizeof val[i], "0.%02d", v);
            r.choices.push_back({ v == 0 ? "0" : val[i], pct[i] });
        }
        rows.push_back(r);
    }
    rows.push_back({ "RSX_DYNRES",
                     TRG_NOOP("Dynamic Resolution"),
                     TRG_NOOP("Lowers the scene's size to hold the Frame Rate. No upscaler runs with it."),
                     { { nullptr, TRG_NOOP("Off") }, { "1", TRG_NOOP("On") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_GRAPHICS });
#endif
#if !defined(PS3RECOMP_HOST_CONSOLE) && !defined(__ANDROID__)   /* an Android app has the whole screen */
    rows.push_back({ "RSX_DISPLAY",
                     TRG_NOOP("Display Mode"),
                     TRG_NOOP("Window, borderless window or fullscreen."),
                     { { "windowed", TRG_NOOP("Windowed") },
                       { "borderless", TRG_NOOP("Borderless") },
                       { "fullscreen", TRG_NOOP("Fullscreen") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_GRAPHICS });
#elif defined(__PROSPERO__) || defined(PS3RECOMP_CONSOLE_HOSTTEST)
    /* A console has no window: the row is the display's mode instead (the
     * runtime's PS3_CONSOLE_MODE; a PlayStation 5's three, which the Linux
     * stand-in takes too), read when the renderer starts. */
    rows.push_back({ "PS3_CONSOLE_MODE",
                     TRG_NOOP("Display Mode"),
                     "The display's resolution.",
                     { { NULL, "1920x1080" }, { "2560x1440", "2560x1440" }, { "3840x2160", "3840x2160" } },
                     0,
                     false,
                     nullptr,
                     PAGE_GRAPHICS });
#endif
    rows.push_back({ "DOD3_FPS",
                     TRG_NOOP("Frame Rate"),
                     TRG_NOOP("The frame rate limit. 60 is recommended."),
                     fps_choices(),
                     1,
                     true,
                     nullptr,
                     PAGE_GRAPHICS,
                     true });
#if !defined(PS3RECOMP_HOST_CONSOLE) && !defined(__ANDROID__)   /* a console's display, and Android's, always waits for its refresh */
    rows.push_back({ "RSX_VSYNC",
                     TRG_NOOP("V-Sync"),
                     TRG_NOOP("Wait for the display's refresh."),
                     { { "1", TRG_NOOP("On") }, { "0", TRG_NOOP("Off") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_GRAPHICS });
#endif
    rows.push_back({ "RSX_AA",
                     TRG_NOOP("Anti-Aliasing"),
                     TRG_NOOP("Smooths jagged edges. FXAA softens the picture slightly."),
                     { { NULL, TRG_NOOP("Off") },
                       { "fxaa", "FXAA" },
                       { "msaa2", "MSAA 2x" },
                       { "msaa4", "MSAA 4x" },
                       { "msaa8", "MSAA 8x" } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_GRAPHICS });
    rows.push_back({ "RSX_ANISO",
                     TRG_NOOP("Texture Filtering"),
                     TRG_NOOP("Sharper ground and walls when seen at an angle."),
                     { { "1", TRG_NOOP("Original (Trilinear)") },
                       { "2", TRG_NOOP("2x Anisotropic") },
                       { "4", TRG_NOOP("4x Anisotropic") },
                       { "8", TRG_NOOP("8x Anisotropic") },
                       { "16", TRG_NOOP("16x Anisotropic") } },
#if defined(__SWITCH__)
                     1,   /* the renderer's own default there (16x costs the Switch's GPU dearly) */
#else
                     4,
#endif
                     true,
                     nullptr,
                     PAGE_GRAPHICS });
    rows.push_back({ "DOD3_FOV",
                     TRG_NOOP("Field of View"),
                     TRG_NOOP("Widens the gameplay camera. Cutscenes keep their framing."),
                     { { NULL, TRG_NOOP("Default") },
                       { "5", "+5" },
                       { "10", "+10" },
                       { "15", "+15" },
                       { "20", "+20" },
                       { "25", "+25" },
                       { "30", "+30" } },
                     0,
                     true,
                     [](const char* v) { set_fov(v); },
                     PAGE_GRAPHICS });
    rows.push_back({ "DOD3_ASPECT",
                     TRG_NOOP("Aspect Ratio"),
                     TRG_NOOP("Your screen's shape. Auto follows the window."),
                     { { NULL, "16:9" },
                       { "16:10", "16:10" },
                       { "21:9", "21:9" },
                       { "32:9", "32:9" },
                       { "auto", TRG_NOOP("Auto") } },
                     0,
                     true,
                     [](const char* v) { set_aspect(v); },
                     PAGE_GRAPHICS });
    /* System Settings */
    rows.push_back({ "DOD3_SKIP_INTRO",
                     TRG_NOOP("Skip Intro"),
                     TRG_NOOP("Skip the logos and the opening movie."),
                     { { "1", TRG_NOOP("On") }, { "0", TRG_NOOP("Off") } },
                     0,
                     false,
                     nullptr,
                     PAGE_SYSTEM });
#ifndef PS3RECOMP_HOST_CONSOLE   /* no window to be behind another */
    rows.push_back({ "DOD3_UNFOCUSED",
                     TRG_NOOP("When Unfocused"),
                     TRG_NOOP("What the game does while its window is in the background."),
                     { { NULL, TRG_NOOP("Keep Running") },
                       { "mute", TRG_NOOP("Mute") },
                       { "pause", TRG_NOOP("Pause") } },
                     0,
                     true,
                     nullptr,
                     PAGE_SYSTEM });
#endif
    rows.push_back({ "DOD3_PROMPTS",
                     TRG_NOOP("Button Prompts"),
                     TRG_NOOP("The buttons the game shows. Auto follows the pad you hold."),
                     { { NULL, TRG_NOOP("Auto") },
                       { "ps3", "PlayStation 3" },
                       { "ps4", "PlayStation 4" },
                       { "ps5", "PlayStation 5" },
                       { "xbox", "Xbox" },
                       { "switch", "Nintendo Switch" },
#if !defined(PS3RECOMP_HOST_CONSOLE) && !defined(__ANDROID__)
                       { "keyboard", TRG_NOOP("Keyboard") },
#endif
                     },
                     0,
                     true,
                     [](const char*) { dod3_prompts_poll(true); },
                     PAGE_SYSTEM });
#if !defined(PS3RECOMP_HOST_CONSOLE) && !defined(__ANDROID__)   /* no mouse (none tried on Android) */
    rows.push_back({ "DOD3_MOUSE_SENS",
                     TRG_NOOP("Mouse Sensitivity"),
                     TRG_NOOP("How far the mouse turns the camera."),
                     { { "0.25", "1" },
                       { "0.4", "2" },
                       { "0.55", "3" },
                       { "0.75", "4" },
                       { NULL, "5" },
                       { "1.3", "6" },
                       { "1.7", "7" },
                       { "2.2", "8" },
                       { "3", "9" },
                       { "4", "10" } },
                     4,
                     true,
                     [](const char*) { dod3_camera_reload(); },
                     PAGE_SYSTEM });
#endif
#ifndef PS3RECOMP_HOST_CONSOLE   /* one renderer */
    /* (on Graphics; made here, where it was on System Settings, for kOld) */
    rows.push_back({ "RSX_BACKEND",
                     TRG_NOOP("Renderer"),
                     TRG_NOOP("The graphics API the game is drawn with."),
#ifdef _WIN32
                     { { NULL, "Direct3D 12" }, { "vulkan", "Vulkan" } },
#elif defined(__APPLE__)
                     { { NULL, "Metal" } },
#else
                     { { NULL, "Vulkan" } },
#endif
                     0,
                     false,
                     nullptr,
                     PAGE_GRAPHICS });
#endif /* !PS3RECOMP_HOST_CONSOLE */
    /* the engine's own switches (src/patches/sysset.cpp): Graphics, and
     * Blood on Screen on Visual Settings */
    dod3_sysset_rows(rows);
    /* HDR: on Visual Settings. The Vulkan renderer (Linux, the consoles)
     * gives an HDR picture where the display's swap chain offers scRGB or
     * HDR10 (rsx_vulkan_engine.c); the log names what it offers when not. */
#if defined(_WIN32) || defined(__APPLE__) || defined(__linux__) || defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)
    rows.push_back({ "RSX_HDR",
                     TRG_NOOP("HDR"),
#ifdef __APPLE__
                     TRG_NOOP("On a display with HDR (EDR) headroom, such as a MacBook Pro's."),
#elif defined(_WIN32)
                     TRG_NOOP("On a display with HDR on in Windows. Direct3D 12."),
#else
                     TRG_NOOP("On a display with HDR on, where the system gives the game HDR output."),
#endif
                     { { NULL, TRG_NOOP("Off") }, { "1", TRG_NOOP("On") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_VISUAL });
    rows.push_back({ "RSX_HDR_WHITE",
                     TRG_NOOP("HDR Brightness"),
#ifdef __APPLE__
                     TRG_NOOP("How bright white is in HDR. Auto: as the system's SDR white."),
                     { { NULL, TRG_NOOP("Auto") },
#else
                     TRG_NOOP("How bright white is in HDR. Default: 203 nits, as in HDR games."),
                     { { NULL, TRG_NOOP("Default") },
#ifdef _WIN32
                       { "windows", TRG_NOOP("As Windows") },
#endif
#endif
                       { "100", TRG_NOOP("100 nits") },
                       { "150", TRG_NOOP("150 nits") },
                       { "200", TRG_NOOP("200 nits") },
                       { "250", TRG_NOOP("250 nits") },
                       { "300", TRG_NOOP("300 nits") },
                       { "350", TRG_NOOP("350 nits") },
                       { "400", TRG_NOOP("400 nits") },
                       { "450", TRG_NOOP("450 nits") },
                       { "500", TRG_NOOP("500 nits") },
                       { "550", TRG_NOOP("550 nits") },
                       { "600", TRG_NOOP("600 nits") },
                       { "650", TRG_NOOP("650 nits") },
                       { "700", TRG_NOOP("700 nits") },
                       { "750", TRG_NOOP("750 nits") },
                       { "800", TRG_NOOP("800 nits") },
                       { "850", TRG_NOOP("850 nits") },
                       { "900", TRG_NOOP("900 nits") },
                       { "950", TRG_NOOP("950 nits") },
                       { "1000", TRG_NOOP("1000 nits") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_VISUAL,
                     true });
#endif
#if defined(_WIN32) || defined(__APPLE__) || defined(__linux__) || defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)
    /* The peak the highlights roll off toward (Direct3D 12, Vulkan and Metal:
     * rsx_metal_backend.m's RSX_HDR_PEAK, in nits, the EDR headroom's when
     * Auto); then contrast, saturation, gamma, highlight colour and highlights. */
    rows.push_back({ "RSX_HDR_PEAK",
                     TRG_NOOP("HDR Peak Brightness"),
                     TRG_NOOP("The brightest the display shows. Auto: what the display reports."),
                     { { NULL, TRG_NOOP("Auto") },
                       { "400", TRG_NOOP("400 nits") },
                       { "600", TRG_NOOP("600 nits") },
                       { "800", TRG_NOOP("800 nits") },
                       { "1000", TRG_NOOP("1000 nits") },
                       { "1200", TRG_NOOP("1200 nits") },
                       { "1500", TRG_NOOP("1500 nits") },
                       { "2000", TRG_NOOP("2000 nits") },
                       { "2500", TRG_NOOP("2500 nits") },
                       { "3000", TRG_NOOP("3000 nits") },
                       { "3500", TRG_NOOP("3500 nits") },
                       { "4000", TRG_NOOP("4000 nits") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_VISUAL,
                     true });
    // Only the Vulkan HDR pass consumes these two controls.
#if !defined(__APPLE__)
#ifdef _WIN32
    if (const char* backend = getenv("RSX_BACKEND"); backend && !_stricmp(backend, "vulkan"))
#endif
    {
        rows.push_back({ "RSX_HDR_CONTRAST",
                         TRG_NOOP("HDR Contrast"),
                         TRG_NOOP("Adjusts mid-tone contrast in HDR. Default: 1.00."),
                         { { "0.70", "0.70" },
                           { "0.75", "0.75" },
                           { "0.80", "0.80" },
                           { "0.85", "0.85" },
                           { "0.90", "0.90" },
                           { "0.95", "0.95" },
                           { NULL, TRG_NOOP("Default") },
                           { "1.05", "1.05" },
                           { "1.10", "1.10" },
                           { "1.15", "1.15" },
                           { "1.20", "1.20" },
                           { "1.25", "1.25" },
                           { "1.30", "1.30" },
                           { "1.35", "1.35" },
                           { "1.40", "1.40" },
                           { "1.50", "1.50" } },
                         6,
                         LIVE_DISPLAY,
                         nullptr,
                         PAGE_VISUAL,
                         true });
        rows.push_back({ "RSX_HDR_SATURATION",
                         TRG_NOOP("HDR Saturation"),
                         TRG_NOOP("Adjusts colour richness in HDR. Default: 1.00."),
                         { { "0.70", "0.70" },
                           { "0.80", "0.80" },
                           { "0.90", "0.90" },
                           { NULL, TRG_NOOP("Default") },
                           { "1.05", "1.05" },
                           { "1.10", "1.10" },
                           { "1.15", "1.15" },
                           { "1.20", "1.20" },
                           { "1.25", "1.25" },
                           { "1.30", "1.30" },
                           { "1.40", "1.40" },
                           { "1.50", "1.50" } },
                         3,
                         LIVE_DISPLAY,
                         nullptr,
                         PAGE_VISUAL,
                         true });
    }
#endif
    rows.push_back({ "RSX_HDR_GAMMA",
                     TRG_NOOP("HDR Gamma"),
                     TRG_NOOP("Tone curve used to decode the frame: 2.2 power or sRGB."),
                     { { NULL, "2.2" }, { "srgb", "sRGB" } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_VISUAL });
    rows.push_back({ "RSX_HDR_HUE",
                     TRG_NOOP("HDR Highlight Colour"),
                     TRG_NOOP("How much colour the brightest light, such as fire, keeps."),
                     { { NULL, TRG_NOOP("Balanced") }, { "1", TRG_NOOP("Full") }, { "0", TRG_NOOP("As SDR") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_VISUAL });
    rows.push_back({ "RSX_HDR_HIGHLIGHTS",
                     TRG_NOOP("HDR Highlights"),
                     TRG_NOOP("Expands bright highlights above paper white in HDR."),
                     { { NULL, TRG_NOOP("On") }, { "0", TRG_NOOP("Off") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_VISUAL });
#endif
    rows.push_back({ "DOD3_POSTFX_QUALITY",
                     TRG_NOOP("Post-Processing Quality"),
                     TRG_NOOP("High: depth of field and bloom drawn smoothly above 720p."),
                     { { NULL, TRG_NOOP("Original") }, { "high", TRG_NOOP("High") } },
                     0,
                     false,
                     nullptr,
                     PAGE_GRAPHICS });
    display_rows(rows, in_game);
#if !defined(PS3RECOMP_HOST_CONSOLE) && !defined(__ANDROID__)
    rows.push_back({ .key = "DOD3_MOUSE",
                     .label = TRG_NOOP("Mouse Camera"),
                     .desc = in_game ? TRC_NOOP("in-game", "Turn the camera with the mouse.")
                                     : TR_NOOP("The mouse turns the camera while the game is in front."),
                     .choices = { { nullptr, TRG_NOOP("On") }, { "0", TRG_NOOP("Off") } },
                     .page = PAGE_SYSTEM });
#endif
    rows.push_back({ .key = "DOD3_CAMERA_SPEED",
                     .label = TRG_NOOP("Camera Speed"),
                     .desc = in_game ? TRC_NOOP("in-game", "Console keeps stick speed constant as FPS changes.")
                                     : TR_NOOP("Console keeps the stick's speed at any frame rate."),
                     .choices = { { nullptr, TRG_NOOP("Console") }, { "original", TRG_NOOP("Original") } },
                     .live = true,
                     .apply = [](const char*) { dod3_camera_reload(); },
                     .page = PAGE_SYSTEM });
}

/* Graphics' rows first, in kGraphicsOrder; the others after them, in the
 * order they were made. */
void by_priority(std::vector<Dod3RowSpec>& rows)
{
    auto rank = [](const Dod3RowSpec& r) {
        size_t i = 0;
        while (i < std::size(kGraphicsOrder) && strcmp(kGraphicsOrder[i], r.key)) i++;
        return r.page == PAGE_GRAPHICS ? (int)i : (int)std::size(kGraphicsOrder) + 1;
    };
    std::stable_sort(rows.begin(), rows.end(),
                     [&](const Dod3RowSpec& a, const Dod3RowSpec& b) { return rank(a) < rank(b); });
}

void init_rows()
{
    if (s_init) return;
    s_init = true;
    set_fov(getenv("DOD3_FOV"));   /* (the aspect ratio is set at boot: dod3_settings_menu_install) */
    pages_language();
    s_old = !dod3_menu_pages();
    std::vector<Dod3RowSpec> specs;
    build_rows(specs, true);
    if (s_old) {
        /* Quit Game's row, not a setting: Yes, confirmed, ends the game (apply) */
        specs.push_back({ kQuitKey,
                          TRC_NOOP("in-game", "Quit Game"),
                          TRC_NOOP("in-game", "Unsaved progress is lost. Choose Yes, then confirm."),
                          { { NULL, TRC_NOOP("in-game", "No") }, { "1", TRC_NOOP("in-game", "Yes") } },
                          0,
                          true,
                          nullptr,
                          OLD_QUIT });
    } else {
        by_priority(specs);
    }
    for (const Dod3RowSpec& a : specs) {
        Row r{ a.key, a.label, a.desc, {}, a.def, a.live };
        for (const auto& c : a.choices) r.choices.push_back({ c.first, c.second });
        r.page = a.page;
        r.apply_fn = a.apply;
        r.range = a.range;
        r.preset = !strcmp(a.key, DOD3_QUALITY_KEY);
        if (s_old && r.preset) continue;   /* (their Graphics page is full) */
        if (s_old) {
            if (r.page != OLD_QUIT) r.page = r.page == PAGE_SYSTEM ? OLD_SYSTEM : OLD_GRAPHICS;
            for (const auto& o : kOld)
                if (!strcmp(o.key, r.key)) r.page = o.page;
            if (r.page == OLD_QUIT && s_page_rows[OLD_SYSTEM].size() < kOldRows) r.page = OLD_SYSTEM;
            if (s_page_rows[r.page].size() >= kOldRows) continue;   /* (none has more) */
        }
        read_current(r, r.running);
        r.saved = r.pending = r.running;
        s_page_rows[r.page].push_back((int)s_rows.size());
        s_rows.push_back(r);
    }
    sync_preset();
}

std::string value_text(const Row& r, int idx)
{
    std::string t = idx >= 0 ? std::string(page_text(r.choices[idx].text)) : dod3_custom_text(r.key, r.other, true);
    if (!r.live && idx != r.running) t += page_text(TRC_NOOP("in-game", " (next start)"));
    return t;
}

/* a row's description, and that it waits for the next start if it does */
std::string desc_text(const Row& r)
{
    return std::string(page_text(r.desc)) +
           (r.live ? "" : page_text(TRC_NOOP("in-game", " Applies after a restart.")));
}

bool menu_text(int i, std::string& out)
{
    if (i < MAGIC || i >= MAGIC + 1000) return false;
    init_rows();
    const int k = i - MAGIC;
    /* the label and the value are asked for by the place the row is shown at;
     * the description of the selected row, by its number */
    const Row* r = k < 300 ? row_at(s_top + k % 100) : k < 400 ? row_at(k % 100) : visual_at(k % 100);
    static const char* const kRoot[] = {   /* the Settings root's entries: label, description */
        TRC_NOOP("in-game", "Graphics"),
        TRC_NOOP("in-game", "Adjust the resolution, frame rate, picture quality and effects."),
        TRC_NOOP("in-game", "System Settings"),
        TRC_NOOP("in-game", "Adjust the start-up, focus, prompt and mouse options."),
    };
    static const char* const kRootOld[] = {   /* an earlier version's (kOld) */
        TRC_NOOP("in-game", "Graphics Settings"),
        TRC_NOOP("in-game", "Adjust settings related to graphics and the display."),
        TRC_NOOP("in-game", "System Settings"),
        TRC_NOOP("in-game", "Adjust the start-up, focus, prompt, mouse and renderer options."),
        TRC_NOOP("in-game", "Advanced Graphics"),
        TRC_NOOP("in-game", "Adjust the engine's shadows, motion blur and post-processing."),
        TRC_NOOP("in-game", "Picture Settings"),
        TRC_NOOP("in-game", "Adjust the post-processing quality and HDR."),
        TRC_NOOP("in-game", "Quit Game"),
        TRC_NOOP("in-game", "Close the game."),
    };
    static const char* const kQuit[] = {   /* the title menu's and the Select menu's entries, and their questions */
        TRC_NOOP("in-game", "Quit Game"),
        TRC_NOOP("in-game", "Quit Game"),
        TRC_NOOP("in-game", "Close the game."),
        TRC_NOOP("in-game", "Quit the game?"),
        TRC_NOOP("in-game", "Quit the game? Unsaved progress is lost."),
    };
    static const char* const kPhoto[] = {   /* the Select menu's Photo Mode entry */
        TRC_NOOP("in-game", "Photo Mode"),
        TRC_NOOP("in-game", "Free the camera and set up a picture. The game is held still meanwhile."),
    };
    if (!s_old && k >= 0 && k < (int)std::size(kRoot))
        out = page_text(kRoot[k]);
    else if (s_old && k >= 0 && k < (int)std::size(kRootOld))
        out = page_text(kRootOld[k]);
    else if (k >= 20 && k < 25)
        out = page_text(kQuit[k - 20]);
    else if (k >= 25 && k < 27)
        out = page_text(kPhoto[k - 25]);
    else if (k == 27)
        out = page_text(TRC_NOOP("in-game", "Back"));
    else if (k == 28)
        out = page_text(TRC_NOOP("in-game", "No outfits, music or voices are available to change."));
    else if (k == 29)   /* the title menu looks for an entry's description nine on */
        out = page_text(kQuit[2]);
    else if (k >= 100 && k < 200 && r)
        out = page_text(r->label);
    else if (k >= 200 && k < 300 && r)
        out = value_text(*r, r->pending);
    else if (k >= 300 && k < 400 && r)
        out = desc_text(*r);
    else if (k >= 400 && k < 500 && r)
        out = page_text(r->label);
    else if (k >= 500 && k < 600 && r)
        out = value_text(*r, r->pending);
    else if (k >= 600 && k < 700 && r)
        out = desc_text(*r);
    else
        out = "";
    return true;
}

/* dod3.ini, edited in place (src/ui/ini.cpp) */
void write_ini(const std::vector<std::pair<std::string, const char*>>& kv)
{
    dod3::ini_write(std::filesystem::u8path(dod3_settings_path()), kv);   /* the file main.cpp found */
}

/* A page's rows (-1: every page's) as they are being edited: to dod3.ini, and
 * the live ones applied now. */
void apply(int page)
{
    std::vector<std::pair<std::string, const char*>> kv;
    bool display = false, fps = false, unfocused = false;
    each_on(page, [&](Row& r) {
        if (r.pending == r.saved) return;
        const char* v = r.pending >= 0 ? r.choices[r.pending].value : r.other.c_str();
        if (!strcmp(r.key, kQuitKey)) {   /* Quit Game's row (kOld): Yes, and nothing to keep */
            r.pending = r.saved;
            if (v) dod3_quit();
            return;
        }
        kv.push_back({ r.key, v });
        r.saved = r.pending;
        if (r.live) {
            if (v)
                dod3_setenv(r.key, v, 1);
            else
                dod3_unsetenv(r.key);
            r.running = r.pending;
#if defined(_WIN32) || defined(__APPLE__) || defined(PS3RECOMP_VULKAN_ENGINE_SDL) || \
    defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)
            if (!strcmp(r.key, "RSX_ANISO")) g_rsx_aniso = v ? atoi(v) : 16;
#endif
            if (!strcmp(r.key, "RSX_AA")) {
                g_rsx_aa = !v                    ? 0
                           : !strcmp(v, "fxaa")  ? 1
                           : !strcmp(v, "msaa2") ? 2
                           : !strcmp(v, "msaa4") ? 4
                           : !strcmp(v, "msaa8") ? 8
                                                 : 0;
                display = true;   /* the renderer makes or drops its MSAA targets at the reload */
            }
            if (!strcmp(r.key, "RSX_DISPLAY") || !strcmp(r.key, "RSX_VSYNC") || !strcmp(r.key, "RSX_SCALE") ||
                !strcmp(r.key, "RSX_HDR") || !strcmp(r.key, "RSX_HDR_WHITE") ||
                !strcmp(r.key, "RSX_HDR_PEAK") || !strcmp(r.key, "RSX_HDR_CONTRAST") ||
                !strcmp(r.key, "RSX_HDR_SATURATION") || !strcmp(r.key, "RSX_HDR_GAMMA") ||
                !strcmp(r.key, "RSX_HDR_HUE") || !strcmp(r.key, "RSX_HDR_HIGHLIGHTS"))
                display = true;
            if (!strcmp(r.key, "RSX_UPSCALE") || !strcmp(r.key, "RSX_UPSCALE_QUALITY") ||
                !strcmp(r.key, "RSX_UPSCALE_SHARPNESS")) {
                rsx_upscale_reload();   /* both are read once (rsx_draw_engine.c) */
                display = true;
            }
            if (!strcmp(r.key, "RSX_DYNRES")) {
                rsx_dynres_reload();    /* and its policy starts again (rsx_dynres.c) */
                display = true;
            }
            if (!strcmp(r.key, "RSX_SCALE")) dod3_prompts_poll(true);
            if (!strcmp(r.key, "DOD3_FPS")) fps = true;
            if (!strcmp(r.key, "DOD3_UNFOCUSED")) unfocused = true;
            if (r.apply_fn) r.apply_fn(v);
        }
    });
    if (display) g_rsx_display_reload = 1;
    if (fps) dod3_fps_reload();
    if (unfocused) dod3_unfocused_reload();
    if (!kv.empty()) write_ini(kv);
}

std::chrono::steady_clock::time_point s_page_drawn;     /* the page's last is-default query */
std::chrono::steady_clock::time_point s_visual_drawn;   /* Visual Settings' */

/* A row's value one step on in direction `dir`, round. A range row (the
 * frame rate's) stops at its ends instead, and its steps grow while they come
 * in quick succession -- the button held, or pressed again and again: 1, then
 * 5 after six, 10 after twenty, landing on their multiples. The Quality
 * Preset's sets the detail rows (step_preset). */
int step(Row* r, int dir)
{
    if (!r) return 0;
    const int m = (int)r->choices.size();
    if (r->preset) {
        step_preset(r, dir);
    } else if (r->range) {
        static const Row* last_row;
        static int last_dir, run;
        static std::chrono::steady_clock::time_point last;
        const auto now = std::chrono::steady_clock::now();
        run = (r == last_row && dir == last_dir && now - last < std::chrono::milliseconds(250)) ? run + 1 : 0;
        last_row = r;
        last_dir = dir;
        last = now;
        std::vector<int> num;
        for (const Choice& c : r->choices) num.push_back(dod3_choice_number(c.text));
        r->pending = dod3_range_step(num, r->pending, dir, run >= 20 ? 10 : run >= 6 ? 5 : 1, atoi(r->other.c_str()));
    } else {
        int i = r->pending < 0 ? (dir > 0 ? 0 : m - 1) : r->pending + (dir > 0 ? 1 : -1);
        if (i < 0) i = m - 1;
        if (i >= m) i = 0;
        r->pending = i;
    }
    sync_preset();
    return 1;
}

int changed_on(int page)
{
    int changed = 0;
    each_on(page, [&](Row& r) {
        if (r.pending != r.saved) changed = 1;
    });
    return changed;
}

bool drawn_lately(std::chrono::steady_clock::time_point t)
{ return std::chrono::steady_clock::now() - t < std::chrono::milliseconds(250); }

/* The object the script's bridge call is made on: the GameInfo's
 * m_xOption, a USqex03GameOption, which holds the title's own camera
 * settings as the pawn's native code reads them. */
uint32_t s_bridge_self;

/* The drawer (src/os/android/touchpad/) and the launcher write the same keys,
 * and the drawer's changes are live: take the environment's value for a live
 * row again so both pages say the same thing. A row the player has already
 * edited (pending differs from saved) keeps that edit. */
void refresh_live_row(Row& r)
{
    if (!r.live) return;
    int now;
    read_current(r, now);
    r.running = now;
    if (r.pending == r.saved) r.saved = r.pending = now;
}

void refresh_live_rows()
{
    for (Row& r : s_rows)
        if (!r.preset) refresh_live_row(r);
    sync_preset();
}

/* The title's up/down camera sensitivity, negative when up/down is inverted:
 * what the pawn's native code multiplies the camera stick's Y by
 * (func_0095DA10). 0 when it is not known. */
float camera_pitch_gain()
{
#ifdef DOD3_O_OPTION_CAMERA_SENS_Y
    if (!s_bridge_self) return 0.0f;
    const float sens = as_float((int)vm_read32(s_bridge_self + DOD3_O_OPTION_CAMERA_SENS_Y));
    if (!(sens > 0.05f && sens < 4.0f)) return 0.0f;
    return (vm_read32(s_bridge_self + DOD3_O_OPTION_CAMERA_FLAGS) & DOD3_OPTION_INVERT_Y) ? -sens : sens;
#else
    return 0.0f;
#endif
}

int bridge(int cmd, int a, int b)
{
    if ((cmd < CMD_CAM_DT || cmd > CMD_CAM_VIEW) && (cmd < CMD_FREECAM_POV || cmd > CMD_FREECAM_FOV) &&
        cmd < CMD_MENU_ID)
        init_rows();   /* the cameras' and the menus' cursor's come every frame and need no rows */
    switch (cmd) {
    case CMD_BEGIN: /* edit the saved values (as they are now, the drawer's too) */
        refresh_live_rows();
        each([](Row& r) { r.pending = r.saved; });
        sync_preset();
        return 0;
    case CMD_CHANGE: /* row a, a step in direction b */ return step(row_at(a), b);
    case CMD_ISDEF: { /* is the row shown a-th at its default? (asked for each every frame the page is drawn) */
        s_page_drawn = std::chrono::steady_clock::now();
        Row* r = row_at(s_top + a);
        /* the drawer's value, if it moved meanwhile; not the Quality Preset's,
         * which no setting holds (it is the detail rows', sync_preset) */
        if (r && !r->preset) refresh_live_row(*r);
        return (r && r->pending == r->def) ? 1 : 0;
    }
    case CMD_RESET:
        each([](Row& r) { r.pending = r.def; });
        sync_preset();
        return 0;
    case CMD_APPLY: apply(s_page); return 0;
    case CMD_CHANGED: return changed_on(s_page);
    case CMD_SKIPINTRO: { /* skip the boot logos and the opening movie? DOD3_SKIP_INTRO, on unless 0 */
        const char* e = getenv("DOD3_SKIP_INTRO");
        return (e && e[0] == '0') ? 0 : 1;
    }
    case CMD_OPEN: { /* the root opens entry a: 3 + page, then Restore Defaults (every page) */
        const int pages = s_old ? (int)OLD_PAGES : NPAGES;
        if (a >= 3 && a < 3 + pages)
            s_page = a - 3;
        else if (a == 3 + pages)
            s_page = -1;
        s_top = 0;
        s_scroll_sel = -1;
        return 0;
    }
    case CMD_ROWS: /* the open page's rows */ return (int)open_rows().size();
    case CMD_SCROLL: /* the selected row a -> where it is shown (the page scrolls to it) */ return scroll_to(a);
    case CMD_SHOWN: /* the open page's rows on screen at once */ return shown_rows();
    /* the Visual rows, after the title's own on its Visual Settings page */
    case CMD_V_ROWS: return s_old ? 0 : (int)s_page_rows[PAGE_VISUAL].size();
    case CMD_V_BEGIN:
        if (!s_old) {
            refresh_live_rows();
            each_on(PAGE_VISUAL, [](Row& r) { r.pending = r.saved; });
        }
        return 0;
    case CMD_V_RESET:
        if (!s_old) each_on(PAGE_VISUAL, [](Row& r) { r.pending = r.def; });
        return 0;
    case CMD_V_APPLY:
        if (!s_old) apply(PAGE_VISUAL);
        return 0;
    case CMD_V_CHANGED: return s_old ? 0 : changed_on(PAGE_VISUAL);
    case CMD_V_CHANGE: /* Visual row a, a step in direction b */ return step(visual_at(a), b);
    case CMD_V_ISDEF: { /* is Visual row a at its default? */
        s_visual_drawn = std::chrono::steady_clock::now();
        Row* r = visual_at(a);
        if (r && !r->preset) refresh_live_row(*r);
        return (r && r->pending == r->def) ? 1 : 0;
    }
    case CMD_FOV: { /* the camera's field of view (float bits); b: the gameplay camera's */
        float fov = as_float(a);
        if (!b || s_fov_k == 1.0f || !(fov > 0.0f && fov < 170.0f)) return a;
        fov = (float)(2.0 * atan(tan(fov * kRadian / 2) * s_fov_k) / kRadian);
        return as_bits(fov > 150.0f ? 150.0f : fov);
    }
    case CMD_GRAPHICS_SHOWN:   /* is Graphics or Visual Settings on screen? The pause screen's
                                * dimming and frost are left out while it is. They are kept now: the
                                * game is paused behind the menu and its picture is not drawn again,
                                * so a change shows only once it goes on (the player's call, 0.8.1).
                                * DOD3_MENU_SEE_THROUGH=1 leaves them out as before. */
    {
        static const bool see_through = [] {
            const char* e = getenv("DOD3_MENU_SEE_THROUGH");
            return e && e[0] == '1';
        }();
        if (!see_through) return 0;
    }
        if (s_old)
            return (s_page == OLD_GRAPHICS || s_page == OLD_ADVANCED || s_page == OLD_PICTURE) &&
                   drawn_lately(s_page_drawn);
        return (s_page == PAGE_GRAPHICS && drawn_lately(s_page_drawn)) || drawn_lately(s_visual_drawn);
    /* the camera's stick on its way to the pawn (src/input/camera.cpp) */
    case CMD_CAM_DT: /* the frame's fDelta (float bits); b: the pawn is the dragon */
        dod3_camera_frame(as_float(a), b, camera_pitch_gain());
        return 0;
    case CMD_CAM_ACTIVE: /* is the mouse turning the camera? */ return dod3_camera_active();
    case CMD_CAM_AXIS: /* the stick's value on axis a (float bits) -> the one to use */
        return as_bits(dod3_camera_axis(a, as_float(b)));
    /* (CMD_CAM_VIEW takes a Rotator: hook_bridge) */
    /* the view's aspect ratio: Sqex03GameCamera.DoUpdateCamera, before it
     * fills the camera cache. A constrained view -- in play; the title's is
     * not -- is letterboxed (or pillarboxed) by the engine to its ratio, with
     * the projection made for it: it gets DOD3_ASPECT. A wider view's FOV
     * (horizontal) is widened by the ratio's change so that the view keeps
     * its height; a narrower one keeps its FOV and is taller. The HUD is
     * fitted into the view, and the present told its shape, by CMD_HUD. */
    case CMD_ASPECT: { /* the camera's ConstrainedAspectRatio (float bits); b: is the view constrained to it */
        const float ar = as_float(a);
        s_aspect_from = (b && ar > 0.5f && ar < 8.0f) ? ar : 0.0f;
        if (getenv("DOD3_ASPECT_LOG")) {
            static float last_ar = -1.0f;
            static int last_b = -1;
            if (ar != last_ar || b != last_b) fprintf(stderr, "[aspect] camera %.4f constrained %d\n", ar, b);
            last_ar = ar;
            last_b = b;
        }
        float want = s_aspect;
        if (s_aspect_auto) {
            const float wa = rsx_present_window_aspect();
            want = wa > 0.0f ? aspect_ok(wa) : 0.0f;
        }
        s_aspect_now = s_aspect_from > 0.0f ? want : 0.0f;
        return s_aspect_now > 0.0f ? as_bits(s_aspect_now) : a;
    }
    case CMD_ASPECT_FOV: { /* the view's FOV (float bits) */
        float fov = as_float(a);
        if (s_aspect_now <= s_aspect_from || !(fov > 0.0f && fov < 170.0f)) return a;
        fov = (float)(2.0 * atan(tan(fov * kRadian / 2) * s_aspect_now / s_aspect_from) / kRadian);
        return as_bits(fov > 170.0f ? 170.0f : fov);
    }
    case CMD_HUD: /* the HUD's drawing: a phase, and for the begin its UCanvas */
        dod3_hud_aspect(a, (uint32_t)b, s_aspect_now > 0.0f);
        if (a == 1) dod3_menu_mouse_hud_begin();   /* a frame: the menus' cursor drawn last in the one before */
        return 0;
    case CMD_DLC_JPVOICE: /* entering a DLC mission (1.01): keep the Japanese voices? */
        return dod3_dlc_jpvoice() ? 1 : 0;
    case CMD_QUIT: /* Yes to the title menu's or the Select menu's question */
        dod3_quit();
        return 0;
    case CMD_PHOTOMODE: /* the Select menu's Photo Mode: 0, is it there (as the menu opens)? 1, chosen */
        if (a == 0) return dod3_photomode_available() ? 1 : 0;
        dod3_photomode_start_from_menu();
        return 0;
    /* the free camera (src/input/freecam.cpp; CMD_FREECAM_POV takes a TPOV: hook_bridge) */
    case CMD_FREECAM_LOC: return dod3_freecam_loc(a);
    case CMD_FREECAM_ROT: return dod3_freecam_rot(a);
    case CMD_FREECAM_FOV: return dod3_freecam_fov_bits();
    case CMD_MENU_ID: /* the menu whose cursor comes next, and its axis (1 up/down, 2 left/right) */
        dod3_menu_mouse_menu(a, b);
        return 0;
    case CMD_MENU_OPEN: /* the pause screen's kind, a byte (in the top of the int): 0 none */
        if (a) dod3_menu_mouse_open((int)((uint32_t)a >> 24));
        return 0;
    case CMD_MENU_WANTED: return dod3_menu_mouse_wanted();
    case CMD_MENU_SURVEY: /* menu a with b entries: the entry whose place is asked this frame, -1 none */
        return dod3_menu_mouse_survey(a, b);
    case CMD_MENU_SURVEY_K: return dod3_menu_mouse_survey_k();
    case CMD_MENU_SURVEY_AT: /* that entry's place (float bits) */
        dod3_menu_mouse_survey_at(as_float(a), as_float(b));
        return 0;
    case CMD_SOUND_MUTED: return dod3_menu_mouse_sound_muted();
    case CMD_HOVER_SOUND: return dod3_menu_mouse_hover_sound();
    case CMD_SOUND_NOW: return dod3_menu_mouse_sound_now();
    /* (CMD_MENU_CURSOR has three arguments: hook_bridge) */
    }
    return 0;
}

/* ---- the two thunks ---------------------------------------------------------- */

uint32_t s_scratch;   /* guest: "IntConst <i> EndFunctionParms" for the original GetString */

void hook_getstring(ppu_context* ctx)
{
    const uint64_t lr = ctx->lr, r2 = ctx->gpr[2];
    const uint32_t self = (uint32_t)ctx->gpr[3], stack = (uint32_t)ctx->gpr[4], result = (uint32_t)ctx->gpr[5];
    const int32_t idx = eval_int(ctx, stack);
    const uint32_t after = vm_read32(stack + FRAME_CODE);   /* at the 0x16 */
    std::string text;
    if (menu_text(idx, text)) {
        vm_write32(stack + FRAME_CODE, after + 1);
        set_fstring(ctx, result, text);
    } else {
        /* The title's own: the original thunk, fed the value already
         * evaluated (an argument is evaluated once, as it would be). */
        if (!s_scratch) s_scratch = app_realloc(ctx, 0, 16);
        vm_write8(s_scratch, uscript::kIntConst);
        vm_write32(s_scratch + 1, (uint32_t)idx);
        vm_write8(s_scratch + 5, uscript::kEndParms);
        vm_write32(stack + FRAME_CODE, s_scratch);
        ctx->gpr[2] = r2;
        ctx->gpr[3] = self;
        ctx->gpr[4] = stack;
        ctx->gpr[5] = result;
        ctx->lr = lr;
        DOD3_FN_EXEC_GETSTRING(ctx);
        dod3_drain(ctx);
        vm_write32(stack + FRAME_CODE, after + 1);
        if (result) pc_wording(ctx, result);
    }
    ctx->gpr[2] = r2;
    ctx->lr = lr;
}

/* An argument that is a string variable (EX_LocalVariable, EX_InstanceVariable):
 * where it is. Stepped with no result, the VM only says where the variable
 * is (GPropAddr), copying nothing. Any other expression is evaluated into a
 * string of our own, given back at once: 0. */
uint32_t string_variable(ppu_context* ctx, uint32_t stack)
{
    const uint64_t sp = ctx->gpr[1];
    const uint32_t nsp = ((uint32_t)sp - 0x90u) & ~0xFu;
    vm_write64(nsp, sp);
    ctx->gpr[1] = nsp;
    uint32_t at = 0;
#ifdef DOD3_A_GPROPADDR
    const uint8_t op = vm_read8(vm_read32(stack + FRAME_CODE));
    if (op == 0x00 || op == 0x01) {
        uscript::step(ctx, stack, 0);
        at = vm_read32(DOD3_A_GPROPADDR);
    } else
#endif
    {
        for (uint32_t i = 0; i < 12; i += 4) vm_write32(nsp + 0x80 + i, 0);
        uscript::step(ctx, stack, nsp + 0x80);
        if (const uint32_t data = vm_read32(nsp + 0x80)) app_realloc(ctx, data, 0);
    }
    ctx->gpr[1] = sp;
    return at;
}

void hook_bridge(ppu_context* ctx)
{
    const uint64_t lr = ctx->lr, r2 = ctx->gpr[2];
    const uint32_t stack = (uint32_t)ctx->gpr[4], result = (uint32_t)ctx->gpr[5];
    s_bridge_self = (uint32_t)ctx->gpr[3];
    if (uscript::at_end(stack)) {   /* no arguments: the title's call */
        DOD3_FN_EXEC_BRIDGE(ctx);
        dod3_drain(ctx);
        ctx->gpr[2] = r2;
        ctx->lr = lr;
        return;
    }
    int args[4] = { 0, 0, 0, 0 }, rot_yaw = 0;
    uint32_t speaker_at = 0;
    Dod3FreeCamPov pov{};
    bool have_pov = false;
    for (int k = 0; k < 4 && !uscript::at_end(stack); k++) {
        if (k == 1 && args[0] == CMD_CAM_VIEW) {   /* a Rotator -- Pitch, Yaw, Roll: the first two */
            const uint64_t sp = ctx->gpr[1];
            const uint32_t nsp = ((uint32_t)sp - 0xA0u) & ~0xFu;
            vm_write64(nsp, sp);
            ctx->gpr[1] = nsp;
            uscript::step(ctx, stack, nsp + 0x80);
            ctx->gpr[1] = sp;
            args[1] = (int)vm_read32(nsp + 0x80);
            rot_yaw = (int)vm_read32(nsp + 0x84);
            continue;
        }
        if (k == 1 && args[0] == CMD_SPEAKER) {   /* a string variable: where it is */
            speaker_at = string_variable(ctx, stack);
            continue;
        }
        if (k == 2 && args[0] == CMD_FREECAM_POV) {   /* a TPOV -- Location, Rotation, FOV: 28 bytes */
            const uint64_t sp = ctx->gpr[1];
            const uint32_t nsp = ((uint32_t)sp - 0xC0u) & ~0xFu;
            vm_write64(nsp, sp);
            ctx->gpr[1] = nsp;
            uscript::step(ctx, stack, nsp + 0x80);
            ctx->gpr[1] = sp;
            for (uint32_t i = 0; i < 3; i++) {
                pov.location[i] = as_float((int)vm_read32(nsp + 0x80 + i * 4));
                pov.rotation[i] = (int32_t)vm_read32(nsp + 0x8C + i * 4);
            }
            pov.fov = as_float((int)vm_read32(nsp + 0x98));
            have_pov = true;
            continue;
        }
        args[k] = eval_int(ctx, stack);
    }
    while (!uscript::at_end(stack))   /* extra arguments: evaluate, drop */
        eval_int(ctx, stack);
    vm_write32(stack + FRAME_CODE, vm_read32(stack + FRAME_CODE) + 1);
    int v = 0;
    if (args[0] == CMD_CAM_VIEW)
        dod3_camera_view(args[1], rot_yaw, args[2]);   /* the view's rotation; is it the gameplay camera's */
    else if (args[0] == CMD_FREECAM_POV)               /* is it the play camera's view; its POV; its pawn */
        v = have_pov ? dod3_freecam_pov(args[1], (uint32_t)args[3], &pov) : 0;
    else if (args[0] == CMD_SPEAKER)                   /* a speaker's name, the English written into it */
        v = speaker_name(ctx, speaker_at);
    else if (args[0] == CMD_MENU_CURSOR)               /* the menus' cursor: x, y (float bits), length type */
        v = dod3_menu_mouse_cursor(as_float(args[1]), as_float(args[2]), args[3]);
    else if (args[0] == CMD_MENU_WANT)                 /* a menu's index variable: menu, index, count */
        v = dod3_menu_mouse_want(args[1], args[2], args[3]);
    else if (args[0] == CMD_MENU_ARROW)                /* a value arrow: its side, x, y (float bits) */
        dod3_menu_mouse_arrow(args[1], as_float(args[2]), as_float(args[3]));
    else if (args[0] == CMD_PAUSE_PAGE)                /* a pause menu's page drawn: which, slid by x, y */
        dod3_menu_mouse_page(args[1], as_float(args[2]), as_float(args[3]));
    else
        v = bridge(args[0], args[1], args[2]);
    if (result) vm_write32(result, (uint32_t)v);
    ctx->gpr[2] = r2;
    ctx->lr = lr;
}

}  // namespace

/* Called once at boot, after the lifted function table is registered. */
void dod3_settings_menu_install()
{
    ppu_register_function(THUNK_GETSTRING, hook_getstring);
    ppu_register_function(THUNK_BRIDGE, hook_bridge);
    set_aspect(getenv("DOD3_ASPECT"));   /* the present's screen shape, before the first movie */
}

bool dod3_settings_row_keeps_page(int row) { return row_keeps_page(row); }

bool dod3_settings_page_view(int* top, int* shown, int* rows)
{
    *top = s_top;
    *shown = shown_rows();
    *rows = (int)open_rows().size();
    return *shown > 0;
}

void dod3_settings_page_top(int top)
{
    const int n = (int)open_rows().size(), shown = shown_rows();
    if (top > n - shown) top = n - shown;
    if (top < 0) top = 0;
    s_top = top;
}

void dod3_setting_rows(std::vector<Dod3RowSpec>& rows)
{
    build_rows(rows, false);
    by_priority(rows);
}
