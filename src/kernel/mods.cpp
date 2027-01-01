/* Files served from beside the game's own, through the runtime's path hook
 * (ps3_vfs_title_hook: every host path the title's file calls resolve to
 * passes through it). Two kinds, both installed by the setup
 * (src/install/install.h):
 *
 *  - A mod's files in game/mods, each at the path under the game tree
 *    (game/disc) it stands in for -- a translation's title screen in the
 *    game-data install, its movies on the disc, its DLC text. The player's
 *    own files stay as they are; the mod is in game/mods alone.
 *
 *  - The DLC chapters' Japanese voices (DLC_JPV/UNDUB, src/kernel/dlc.cpp).
 *    The title finds a voice-pack file by its name alone, and a few of the
 *    undub's names are in more than one chapter, or in the main game too:
 *    each chapter's dragon (ANIM_DLC_DR00_SF), One's BS070. Those are listed
 *    as /DLC_JPV/UNDUB/CHAPTER/<name> and resolved here to the copy of the
 *    chapter being played -- the one whose map was read last since the book
 *    or the title -- or, outside the chapters, to the main game's own
 *    package (a name the main game lacks: the first chapter that has it).
 *    (The undub changed each chapter's dragon for that chapter's
 *    voices, where the title itself reads one chapter's in all of them.)
 *    The undub's movies sit in UNDUB/MOVIES and are served where the title
 *    looks for the voice pack's (DLC_JPV/SQEX03GAME/MOVIES). Where a mod in
 *    game/mods has its own copy of a DLC chapter's package the undub has
 *    too -- a translation's text -- the mod's is read in Japanese as well:
 *    the undub's is English text retimed for the Japanese voices.
 *
 * On a games console the same hook also places the game's own install of its
 * data (/dev_hdd0/game/BLES00000DATA): the title's content there may be
 * read-only and has no links, so the two folders a computer's setup links
 * onto the disc are answered with the disc's files, and the rest of that
 * tree is kept in the title's data folder (serve_install, dod3_vfs_data_root;
 * src/os/console/setup_console.cpp has the layout).
 *
 * A mod's file in the update's folder that the EBOOT's hash table names (a
 * start-up or script package, COALESCED_INT.BIN) gets its own hash there at
 * boot (dod3_table_hash_file, src/patches/menu_patch.cpp): the title checks
 * those files against the table and ends the game on one it does not know.
 *
 * Bridge 18 (src/ui/settings_menu.cpp) asks dod3_dlc_jpvoice(): with the
 * undub installed, the DLC chapters keep the Japanese voices instead of the
 * 1.01 update's switch to English there (tools/menu_patch.py). */
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "kernel/mods.h"
#include "lang.h"   /* the launcher's language: a translation mod's guess */
#include "util.h"

extern "C" void (*ps3_vfs_title_hook)(char* path, size_t cap);   /* runtime/syscalls/sys_fs.c */
extern "C" void cellGame_set_host_path_hook(void (*hook)(char* path, size_t cap));   /* libs/system/cellGame.c */
extern "C" int32_t ps3_sysutil_language(void);                   /* libs/system/cellSysutil.c */
bool dod3_table_hash_file(const std::filesystem::path& file);    /* src/patches/menu_patch.cpp */

namespace fs = std::filesystem;

namespace {

const int kChapters = 6;   /* ADDSCENARIO00000 (Zero's) to 00005 (Five's) */

std::string s_root;                         /* the game tree (PS3_VFS_ROOT): '/', upper case */
std::string s_data;                         /* a console's game tree for what the game writes, as the host spells it */
std::string s_mods;                         /* game/mods, as the host spells it */
std::unordered_map<std::string, std::string> s_tree;   /* upper "/GAME/..." -> host rel "/..." */
std::string s_undub;                        /* DLC_JPV/UNDUB */
std::unordered_set<std::string> s_movies;   /* the undub's movies' names */
std::unordered_set<std::string> s_chapter[kChapters];   /* each chapter's own copies' names */
std::unordered_set<std::string> s_in_main_game;         /* of those names, the ones the main game has too */
std::unordered_map<std::string, std::string> s_mod_dlc;  /* a DLC package's name -> its path in game/mods */
std::atomic<int> s_playing{ -1 };           /* the DLC chapter whose map was read last, else -1 */
bool s_jpvoice = false;
bool s_spanish_menus = false;   /* the Spanish translation's menus (ES-DATA) installed and on */
bool s_turkish_menus = false;
bool s_portuguese_menus = false;
bool s_ukrainian_menus = false;
bool s_russian_menus = false;   /* the Russian translation (RU-GAME / RU-DATA / RU-DLC / cp1251=1) installed and on */
bool s_russian_cp1251 = false;  /* active mod uses CP1251-in-Latin1 encoding */
bool s_text_mod = false;        /* another mod that is on brings the game's text (its message packages) */
fs::path s_menu_po;             /* a mod's catalogue for the port's in-game menus (dod3_menu_language) */
std::atomic<int> s_logged{ 0 };

std::string upper_slash(const std::string& s)
{
    std::string u = s;
    for (char& c : u) c = c == '\\' ? '/' : (char)toupper((unsigned char)c);
    return u;
}

std::string chapter_dir(int i) { return "ADDSCENARIO0000" + std::to_string(i); }

/* `path` made `to`; `asked` is what the title asked for, for the log.
 * DOD3_MODS_LOG=1: every path served, not only the first 48. */
void serve(char* path, size_t cap, const std::string& to, std::string_view asked)
{
    static const bool all = getenv("DOD3_MODS_LOG") != nullptr;
    if (all || s_logged.fetch_add(1) < 48)
        fprintf(stderr, "[mods] %.*s -> %s\n", (int)asked.size(), asked.data(), to.c_str());
    snprintf(path, cap, "%s", to.c_str());
}

/* The DLC chapters' Japanese voices: true if `rel` was served from them. */
bool serve_undub(char* path, size_t cap, std::string_view rel, size_t root_len)
{
    /* the chapter being played: the one whose map was read last since the
     * book or the title. Some chapters stream main-game maps too (Two's,
     * Three's), which leave it as it is. */
    static const char kScenario[] = "/USRDIR/DLC/ADDSCENARIO0000";
    if (rel.ends_with("_MAP.XXX")) {
        const size_t d = rel.find(kScenario);
        const size_t at = d == std::string_view::npos ? d : d + sizeof kScenario - 1;
        if (at < rel.size() && rel[at] >= '0' && rel[at] < '0' + kChapters) s_playing = rel[at] - '0';
    } else if (rel.ends_with("/COOKEDPS3/BOOK.XXX") || rel.ends_with("/COOKEDPS3/TITLE.XXX")) {
        s_playing = -1;
    }
    /* a mod's own copy of a chapter's package (a translation's text) wins over the undub's */
    static const std::string_view kCooked = "/GAME/NPUB31251/USRDIR/DLC_JPV/UNDUB/COOKEDPS3/";
    if (!s_mod_dlc.empty() && rel.starts_with(kCooked)) {
        const auto m = s_mod_dlc.find(std::string(rel.substr(kCooked.size())));
        if (m != s_mod_dlc.end()) {
            serve(path, cap, s_mods + m->second, rel);
            return true;
        }
    }
    /* a name in more than one chapter, or one the main game has too */
    static const std::string_view kChapter = "/GAME/NPUB31251/USRDIR/DLC_JPV/UNDUB/CHAPTER/";
    if (rel.starts_with(kChapter)) {
        const std::string name(rel.substr(kChapter.size()));
        const int c = s_playing;
        if (c >= 0 && s_chapter[c].count(name)) {
            serve(path, cap, s_undub + "/" + chapter_dir(c) + "/" + name, rel);
        } else if (s_in_main_game.count(name)) {
            const std::string root(path, root_len);
            serve(path, cap, root + "/PS3_GAME/USRDIR/SQEX03GAME/COOKEDPS3/" + name, rel);
        } else {   /* no chapter yet, and not the main game's: the first chapter that has it */
            for (int i = 0; i < kChapters; i++)
                if (s_chapter[i].count(name)) {
                    serve(path, cap, s_undub + "/" + chapter_dir(i) + "/" + name, rel);
                    break;
                }
        }
        return true;
    }
    /* the undub's movies, where the title looks for the voice pack's */
    static const std::string_view kMovies = "/GAME/NPUB31251/USRDIR/DLC_JPV/SQEX03GAME/MOVIES/";
    if (rel.starts_with(kMovies) && s_movies.count(std::string(rel.substr(kMovies.size())))) {
        serve(path, cap, s_undub + "/MOVIES/" + std::string(rel.substr(kMovies.size())), rel);
        return true;
    }
    return false;
}

/* A console (dod3_vfs_data_root): the game's own install of its data,
 * /dev_hdd0/game/BLES00000DATA. The two folders the game would fill from the
 * disc are answered with the disc's own, file for file, so nothing is copied
 * or linked; every other path of that tree -- what the game itself writes
 * there -- is the data folder's. True if `rel` is in the tree. */
bool serve_install(char* path, size_t cap, std::string_view rel, size_t root_len)
{
    static const std::string_view kInstall = "/GAME/BLES00000DATA";
    if (!rel.starts_with(kInstall) || (rel.size() > kInstall.size() && rel[kInstall.size()] != '/')) return false;
    const std::string asked(path + root_len);   /* "/game/BLES00000DATA/...", as the title spelled it */
    static const std::string_view kCooked = "/GAME/BLES00000DATA/USRDIR/FIOS-UNREALENGINE3/SQEX03GAME/";
    if (rel.starts_with(kCooked)) {
        const std::string_view in = rel.substr(kCooked.size());
        for (const std::string_view folder : { std::string_view("COOKEDSOUND"), std::string_view("COOKEDPS3") })
            if (in.starts_with(folder) && (in.size() == folder.size() || in[folder.size()] == '/')) {
                const std::string to =
                    std::string(path, root_len) + "/PS3_GAME/USRDIR/SQEX03GAME/" + asked.substr(kCooked.size());
                snprintf(path, cap, "%s", to.c_str());
                return true;
            }
    }
    snprintf(path, cap, "%s%s", s_data.c_str(), asked.c_str());
    return true;
}

/* ps3_vfs_title_hook: every host path the title's file calls resolve to */
void hook(char* path, size_t cap)
{
    char up[1024];   /* the path upper-cased, with '/' */
    const size_t n = strlen(path), rn = s_root.size();
    if (n <= rn || n >= sizeof up) return;
    for (size_t i = 0; i < n; i++) {
        const char c = path[i];
        up[i] = c == '\\' ? '/' : (char)toupper((unsigned char)c);
    }
    if (memcmp(up, s_root.data(), rn) != 0 || up[rn] != '/') return;
    const std::string_view rel(up + rn, n - rn);   /* "/GAME/..." */
    if (s_jpvoice && serve_undub(path, cap, rel, rn)) return;
    if (!s_tree.empty()) {
        if (const auto it = s_tree.find(std::string(rel)); it != s_tree.end()) {
            serve(path, cap, s_mods + it->second, rel);
            return;
        }
        static const std::string_view kPatchPrefix = "/GAME/BLES00000/USRDIR/PATCH/";
        if (rel.starts_with(kPatchPrefix)) {
            const std::string sub(rel.substr(kPatchPrefix.size() - 1));   /* "/SQEX03GAME/..." */
            for (const std::string_view prefix :
                 { std::string_view("/PS3_GAME/USRDIR"),
                   std::string_view("/GAME/BLES00000DATA/USRDIR/FIOS-UNREALENGINE3") }) {
                if (const auto it = s_tree.find(std::string(prefix) + sub); it != s_tree.end()) {
                    serve(path, cap, s_mods + it->second, rel);
                    return;
                }
            }
        }
    }
    if (!s_data.empty()) serve_install(path, cap, rel, rn);
}

/* A mod's list of its files (game/modfiles/<id>.txt: "patch/<path>" in the
 * update's folder, "tree/<path>" in game/mods, with a tab and mark after
 * some): each of those the EBOOT's hash table names (kNamed[]) gets its own
 * hash there; tree/ files are hashed when not already overridden by patch/. */
void table_hashes(const fs::path& list, const fs::path& patch, const fs::path& mods,
                  std::unordered_set<std::string>& patch_hashed, bool tree_pass)
{
    FILE* f = dod3::open_file(list, "rb");
    if (!f) return;
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\t\r\n")] = 0;
        if (strstr(line, "..")) continue;
        if (!tree_pass) {
            if (strncmp(line, "patch/", 6) != 0) continue;
            const fs::path file = patch / fs::u8path(line + 6);
            if (dod3_table_hash_file(file)) patch_hashed.insert(upper_slash(dod3::utf8(file.filename())));
        } else {
            if (strncmp(line, "tree/", 5) != 0) continue;
            const fs::path file = mods / fs::u8path(line + 5);
            const std::string name = upper_slash(dod3::utf8(file.filename()));
            if (!patch_hashed.count(name)) dod3_table_hash_file(file);
        }
    }
    fclose(f);
}

bool has_cp1251_info(const fs::path& info)
{
    FILE* f = dod3::open_file(info, "rb");
    if (!f) return false;
    char line[1024];
    bool cp1251 = false;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (strcmp(line, "cp1251=1") == 0) {
            cp1251 = true;
            break;
        }
    }
    fclose(f);
    return cp1251;
}

/* Does a mod's file list (game/modfiles/<id>.txt) have the game's text: a
 * message package (ALLMESSAGE*, MISSIONMESSAGE*, in any language)? */
bool brings_text(const fs::path& list)
{
    FILE* f = dod3::open_file(list, "rb");
    if (!f) return false;
    char line[1024];
    bool text = false;
    while (!text && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\t\r\n")] = 0;
        const std::string u = upper_slash(line);
        const size_t slash = u.rfind('/');
        const std::string name = slash == std::string::npos ? u : u.substr(slash + 1);
        text = name.starts_with("ALLMESSAGE") || name.starts_with("MISSIONMESSAGE");
    }
    fclose(f);
    return text;
}

}  // namespace

/* With the DLC chapters' Japanese voices installed (and the voice pack they
 * join), bridge 18 keeps the chapters in Japanese. */
bool dod3_dlc_jpvoice() { return s_jpvoice; }

/* A separately installed Russian DLC must not remap the Ukrainian base menus. */
bool dod3_russian_cp1251() { return s_russian_cp1251 && !s_ukrainian_menus; }

/* The language of the port's pages in the game's own menus
 * (src/ui/settings_menu.cpp): the language of the game's text, as far as it
 * is known, for they are drawn among it and in its font --
 *   1. DOD3_MENU_LANGUAGE=<code> (the environment or dod3.ini): the player's;
 *   2. a mod's catalogue: a mod that is on and has a file
 *      USRDIR/PATCH/DOD3RECOMP/<code>.po in its package (installed into the
 *      update's folder, set aside when the mod is off) says its text is in that
 *      language, and its font has the letters; the file's strings come first;
 *   3. the Ukrainian translation (UK-GAME): "uk", or
 *      the Brazilian Portuguese translation (PT-GAME): "pt-BR", or
 *      the Turkish translation (TR-GAME): "tr", or
 *      the Spanish translation's menus (ES-DATA) installed and on: "es", or
 *      the Russian translation (RU-GAME / RU-DATA / RU-DLC / cp1251=1) installed and on: "ru";
 *   4. the game in French (DOD3_LANGUAGE; the console's language): "fr";
 *   5. another mod that is on and brings the game's text (message packages,
 *      ALLMESSAGE* or MISSIONMESSAGE*) without saying its language: the
 *      launcher's language, the player's likely one;
 *   6. English.
 * Returns the code; *file is a mod's catalogue (or empty), *chosen true for
 * the first two and UK-GAME -- the port checks the others' letters against its font's
 * (settings_menu.cpp) -- and *why says which it was, for the log. The strings
 * are the catalogues' "in-game" entries (src/lang.h). */
std::string dod3_menu_language(fs::path* file, bool* chosen, const char** why)
{
    std::string mod_code = s_menu_po.empty() ? "" : dod3::utf8(s_menu_po.stem());
    for (char& c : mod_code) c = (char)tolower((unsigned char)c);   /* the setup writes a mod's names upper case */
    auto same = [](std::string a, std::string b) {
        for (std::string* x : { &a, &b })
            for (char& c : *x) c = c == '_' ? '-' : (char)tolower((unsigned char)c);
        return a == b;
    };
    file->clear();
    *chosen = false;
    if (const char* l = getenv("DOD3_MENU_LANGUAGE"); l && *l) {
        if (same(l, mod_code)) *file = s_menu_po;
        *chosen = true;
        *why = "DOD3_MENU_LANGUAGE";
        return l;
    }
    if (!mod_code.empty()) {
        *file = s_menu_po;
        *chosen = true;
        *why = "a mod's catalogue";
        return mod_code;
    }
    if (s_ukrainian_menus) {
        /* The base package replaces the menus. The stock font check would
         * reject Ukrainian, and the Russian mod's byte mapping doesn't apply. */
        *chosen = true;
        *why = "the Ukrainian translation";
        return "uk";
    }
    if (s_portuguese_menus) {
        *why = "the Brazilian Portuguese translation";
        return "pt-BR";
    }
    if (s_turkish_menus) {
        *why = "the Turkish translation";
        return "tr";
    }
    if (s_spanish_menus) {
        *why = "the Spanish translation";
        return "es";
    }
    if (s_russian_menus) {
        *why = "the Russian translation";
        return "ru";
    }
    if (ps3_sysutil_language() == 2 /* CELL_SYSUTIL_LANG_FRENCH */) {
        *why = "the game in French";
        return "fr";
    }
    if (s_text_mod) {
        *why = "a translation mod's text: the launcher's language";
        return dod3::language();
    }
    *why = "the game's text";
    return "en";
}

/* At boot: what game/mods and DLC_JPV/UNDUB hold, and the hook if either has
 * anything. */
void dod3_mods_prepare()
{
    const char* r = getenv("PS3_VFS_ROOT");
    if (!r || !*r) return;
    std::error_code ec;
    const fs::path root = dod3::env_path("PS3_VFS_ROOT");
    s_root = upper_slash(r);   /* as the runtime spells it (getenv's): the paths the hook is given start so */
    while (!s_root.empty() && s_root.back() == '/') s_root.pop_back();

    const fs::path mods = root.parent_path() / "mods";
    s_mods = dod3::utf8(mods);
    /* game/mods/installed.txt has a line a mod, "<id>\t..." (src/install/install.cpp);
     * a mod switched off has game/modfiles/<id>.off */
    const fs::path modfiles = root.parent_path() / "modfiles";
    std::vector<fs::path> active_lists;
    if (FILE* f = dod3::open_file(mods / "installed.txt", "rb")) {
        char line[1024];
        while (fgets(line, sizeof line, f)) {
            const char* tab = strchr(line, '\t');
            if (!tab) continue;
            const std::string id(line, (size_t)(tab - line));
            if (fs::exists(modfiles / fs::u8path(id + ".off"), ec)) continue;
            if (id == "UK-GAME") s_ukrainian_menus = true;
            if (id == "PT-GAME") s_portuguese_menus = true;
            if (id == "TR-GAME") s_turkish_menus = true;
            if (id == "ES-DATA") s_spanish_menus = true;
            if (id == "RU-GAME" || id == "RU-DATA" || id == "RU-DLC" ||
                has_cp1251_info(modfiles / fs::u8path(id + ".info"))) {
                s_russian_menus = true;
                s_russian_cp1251 = true;
            }
            const fs::path list = modfiles / fs::u8path(id + ".txt");
            active_lists.push_back(list);
            if (!s_text_mod && brings_text(list)) s_text_mod = true;
        }
        fclose(f);
    }
    const fs::path patch_dir = root / "game/BLES00000/USRDIR/PATCH";
    std::unordered_set<std::string> patch_hashed;
    for (const fs::path& list : active_lists) table_hashes(list, patch_dir, mods, patch_hashed, false);
    for (const fs::path& list : active_lists) table_hashes(list, patch_dir, mods, patch_hashed, true);
    /* a mod's catalogue for the port's in-game menus: the first, by name */
    std::vector<fs::path> pos;
    for (fs::directory_iterator it(root / "game/BLES00000/USRDIR/PATCH/DOD3RECOMP", ec), end; !ec && it != end;
         it.increment(ec))
        if (it->is_regular_file(ec) && upper_slash(dod3::utf8(it->path().extension())) == ".PO")
            pos.push_back(it->path());
    if (!pos.empty()) {
        std::sort(pos.begin(), pos.end());
        s_menu_po = pos[0];
        fprintf(stderr, "[mods] a mod's catalogue for the in-game menus: %s\n", dod3::utf8(s_menu_po).c_str());
    }
    for (fs::recursive_directory_iterator it(mods, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::string rel = dod3::utf8(fs::relative(it->path(), mods, ec));
        if (rel == "installed.txt") continue;
        const std::string key = "/" + upper_slash(rel);
        s_tree.emplace(key, "/" + rel);
        if (key.starts_with("/GAME/NPUB31251/USRDIR/DLC/"))
            s_mod_dlc[upper_slash(dod3::utf8(it->path().filename()))] = "/" + rel;
    }

    const fs::path jpv = root / "game/NPUB31251/USRDIR/DLC_JPV", undub = jpv / "UNDUB";
    if (fs::exists(undub / "UNDUB.TXT", ec) && fs::is_directory(jpv / "SQEX03GAME", ec)) {
        s_undub = dod3::utf8(undub);
        for (fs::directory_iterator it(undub / "MOVIES", ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec)) s_movies.insert(upper_slash(dod3::utf8(it->path().filename())));
        const fs::path cooked = root / "PS3_GAME/USRDIR/SQEX03GAME/COOKEDPS3";
        size_t by_chapter = 0;
        for (int i = 0; i < kChapters; i++) {
            for (fs::directory_iterator it(undub / chapter_dir(i), ec), end; !ec && it != end;
                 it.increment(ec)) {
                if (!it->is_regular_file(ec)) continue;
                const std::string name = upper_slash(dod3::utf8(it->path().filename()));
                s_chapter[i].insert(name);
                if (fs::exists(cooked / it->path().filename(), ec)) s_in_main_game.insert(name);
            }
            by_chapter += s_chapter[i].size();
        }
        s_jpvoice = true;
        fprintf(stderr, "[mods] the DLC chapters' Japanese voices: %zu movies, %zu packages served by chapter\n",
                s_movies.size(), by_chapter);
    }
    if (!s_tree.empty()) fprintf(stderr, "[mods] %zu files from %s\n", s_tree.size(), s_mods.c_str());
    if (s_jpvoice || !s_tree.empty() || !s_data.empty()) ps3_vfs_title_hook = hook;
    if (!s_data.empty()) {
        /* cellGame checks and makes the game-data folder by its host path: the same rules */
        cellGame_set_host_path_hook(hook);
        fprintf(stderr, "[files] the game-data install: its two disc folders are the disc's own, the rest is %s\n",
                s_data.c_str());
    }
}

/* A console, before dod3_mods_prepare (src/os/console/setup_console.cpp): the
 * game tree's counterpart in the title's data folder, where what the game
 * writes under its tree goes (serve_install). On a computer the game tree is
 * written in place and this is never called. */
void dod3_vfs_data_root(const char* dir)
{
    s_data = dir ? dir : "";
    for (char& c : s_data)
        if (c == '\\') c = '/';
    while (s_data.size() > 1 && s_data.back() == '/') s_data.pop_back();
}
