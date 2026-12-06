/* The setup of a device: a games console, a handheld, a phone -- anything
 * with a pad or a touch screen and no file dialog worth the name. Shared by
 * every such port and by the desktop's own setup (its first page opens it;
 * DOD3_DEVICE_UI=1 makes it the setup), drawn with the launcher's look
 * (ui/look.h) in whatever window the platform's layer gives (ui/ui.h).
 *
 * The player types nothing and picks no file. They copy their own files to
 * one folder, the install folder beside the game, whose path every page
 * that asks for a file shows in full; the setup looks through it
 * (install/scan.h; install/device.h is the platform's side) and tells each
 * file by what it is. It looks nowhere else by itself, on any platform:
 *
 *   Game Files   a checklist: the game and update 1.01 (needed), the DLC and
 *                the mods found (each with a switch). A row says what was
 *                found and where, or what to copy and where to, or what is
 *                wrong with the file that was meant. Rescan; Look in Another
 *                Folder (the platform's picker, else a folder list drawn
 *                here); Pick Files where the platform can; Install, once what
 *                is needed is there and fits
 *   a pick list  when a row has several to choose from
 *   Installing   the engine's progress (install/install.h), on a thread of
 *                its own; Cancel leaves what was installed before as it was
 *   Done         what is installed; an offer to delete the files it was
 *                installed from, those in the install folder ticked; Play
 *
 * With a pad alone: the D-pad or the left stick moves through every row and
 * button (the list follows), Cross presses, Circle goes back; the focus is
 * always drawn. With a finger alone: a tap presses, a drag scrolls the list;
 * nothing needs hovering over, a second button, a double tap or a keyboard,
 * and nothing is smaller than 48 design units (and a design unit no smaller
 * than the screen's density: device_density).
 *
 * Tests, on any build:
 *   DOD3_DEVICE_INSTALL_DIR=<folder>   the install folder, in place of the platform's
 *   DOD3_DEVICE_ROOTS=<folder>|...     more folders to look in, as if the player had
 *                                      pointed at each with Look in Another Folder
 *   DOD3_DEVICE_NO_FOLDER=1            no install folder to point the player to, as on a
 *                                      platform that leads with its pickers
 *   DOD3_DEVICE_PICK_HINT=<sentence>   the platform's sentence about its picker
 *   DOD3_DEVICE_DENSITY=<k>            the screen's density, as a phone gives it
 *   DOD3_DEVICE_DELETE_ANY=1           (a desktop's) every source may be deleted on Done,
 *                                      as a phone's picked documents may
 *   DOD3_DEVICE_PAD=1                  the focus drawn from the first frame, as on a
 *                                      console (a desktop draws it once a pad is used)
 *   DOD3_DEVICE_SCRIPT=<steps>         input fed as a pad and a finger would give it,
 *                                      and pictures: steps apart by ';' --
 *       wait <frames>                   pad up|down|left|right|a|b
 *       page files|pick|browse|installing|done|failed   (wait for that page, the scan over)
 *       tap <x> <y>                     drag <x0> <y0> <x1> <y1>   (design units)
 *       retap                           (a tap where the last one was, sent without a position)
 *       grab <name>                     (<DOD3_SETUP_GRAB>_<name>.ppm)
 *       quit
 */
#include "ui/ui.h"
#include "ui/look.h"
#include "ui/setup_shared.h"
#include "install/device.h"
#include "install/install.h"
#include "install/scan.h"
#include "install/source.h"
#include "lang.h"
#include "util.h"
#include "app_version.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <map>
#include <set>

const char* dod3_settings_path_now();   /* main.cpp: the dod3.ini the game will read */

namespace dod3setup {

namespace {

using dod3::tr;
using dod3::trf;
using dod3::trnf;
using dod3::utf8;
using namespace look;

const char kMid[] = "  \xC2\xB7  ";   /* between the parts of a line */
const float kButtonH = 52, kRowH = 72, kSmallRowH = 60;
const size_t kMostFolders = 400;      /* of a folder list */

enum class Page { Files, Pick, Browse, Installing, Done, Failed };

/* A row of a list: a mark, a title, lines under it, and at its right a
 * word, a switch or an arrow. */
struct Row {
    Mark mark = kNoMark;
    ImU32 mark_col = kFaint;
    bool cross = false;          /* a cross in place of the mark: a wrong file */
    std::string title;
    struct Line {
        std::string text;
        ImU32 col;
        bool path = false;       /* a path: on one line, its middle giving way */
    };
    std::vector<Line> lines;
    std::string word;            /* at the right: "Found" */
    ImU32 word_col = kFaint;
    bool arrow = false;          /* it opens something */
    int toggle = -1;             /* a switch: 0 off, 1 on */
    bool radio = false, chosen = false;
    bool dim = false;            /* nothing to press here */
    float min_h = kRowH;
};

/* A folder and everything under it deleted, for a source that is a folder of
 * the port's own install folder (a disc copied there). A link met on the way
 * is unlinked, never followed. */
bool erase_tree(const fs::path& dir)
{
    std::error_code ec;
    bool ok = true;
    std::vector<fs::path> kids;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) kids.push_back(it->path());
    for (const fs::path& k : kids) {
        const fs::file_status st = fs::symlink_status(k, ec);
        if (st.type() == fs::file_type::directory)
            ok &= erase_tree(k);
        else
            ok &= fs::remove(k, ec) && !ec;
    }
    return fs::remove(dir, ec) && !ec && ok;
}

/* One entry of a source deleted: a folder that is a path with erase_tree, a
 * provider's (Android's documents) with its own delete. */
bool erase_entry(const fs::path& id)
{
    if (source_is_path(id) && source_is_dir(id)) return erase_tree(id);
    return source_erase(id);
}

/* What a disc's folder holds of the disc's own (install.cpp's disc_entry). */
bool disc_part(const std::string& name)
{
    std::string u = name;
    for (char& c : u) c = (char)toupper((unsigned char)c);
    return u == "PS3_GAME" || u == "PS3_DISC.SFB" || u == "PS3_UPDATE";
}

bool erase_source(const Found& f)
{
    if (f.src.kind != SourceKind::Disc || !source_is_dir(f.id)) return erase_entry(f.id);
    /* A disc's folder: what is the disc's in it, then the folder itself if
     * that left it empty. Whatever else the player keeps there stays: on
     * Android the folder picked is often the disc's own, with the update's
     * package beside PS3_GAME, which may be switched off to be kept. */
    std::vector<SourceEntry> kids;
    std::string err;
    if (!source_list(f.id, &kids, &err)) return false;
    bool ok = true;
    for (const SourceEntry& k : kids)
        if (disc_part(k.name)) ok &= erase_entry(k.id);
    if (!ok) return false;
    kids.clear();
    if (source_list(f.id, &kids, &err) && kids.empty()) erase_entry(f.id);
    return true;
}

struct Device : Kit {
    fs::path base;
    bool from_wizard = false;   /* opened from the desktop setup's first page: Back returns there */
    Page page = Page::Files;
    bool page_new = true;
    int page_frames = 0;
    Status have;
    LanguagePage ask;

    /* ---- what was found ---- */
    std::vector<ScanRoot> roots;        /* the platform's, then the folders the player added */
    std::vector<fs::path> picked;       /* files the player picked by hand */
    InstallFolder folder;
    ScanProgress progress;
    std::future<ScanResult> scan_job;
    bool scanning = false, scanned = false;
    ScanResult res;
    std::vector<Found> games, updates, dlcs, mods, unused;
    std::vector<Found> wrong_game, wrong_update;
    fs::path game_pick, update_pick;    /* the one to install; empty: none (what is installed stays) */
    std::map<std::string, bool> dlc_on, mod_on;
    std::map<std::string, std::string> mod_clash;   /* a mod that cannot go in beside an installed one: why */
    Keys keys;

    /* ---- the pick list ---- */
    SourceKind pick_kind = SourceKind::Disc;

    /* ---- the folder list ---- */
    struct Level {
        fs::path id;
        std::string name;
    };
    std::vector<Level> trail;           /* from a place down to the folder shown; empty: the places */
    std::vector<Place> places;
    std::vector<SourceEntry> folders;
    size_t files_here = 0;
    bool more_folders = false;
    bool picking = false;               /* the platform's picker is open */
    DevicePick picking_what = DevicePick::Folder;

    /* ---- the install ---- */
    InstallJob job;
    std::vector<Found> used;            /* what the running install installs from */
    std::map<std::string, bool> erase_on;
    bool erased = false;
    uint64_t erased_bytes = 0;
    size_t erase_failed = 0;

    /* ---- the key art ---- */
    ImTextureData* art = nullptr;
    bool own_art = false;
    double art_at = kLongAgo;
    struct Pixels {
        std::vector<uint8_t> rgba;
        int w = 0, h = 0;
        bool ok = false;
    };
    std::future<Pixels> art_job;
    bool art_loading = false;
    fs::path art_of;

    /* ---- the frame's measures ---- */
    float M = 56, CW = 900, top = 116, foot = 122;   /* design units */
    bool compact = false;
    bool nav_wanted = false;    /* a pad or a keyboard is what the player has in hand: a new page gives the focus */
    bool focus_first = false;   /* the next row drawn takes the focus */
    /* the next row drawn takes the focus, if this is the page's first frame */
    void focus_next() { focus_first = page_new && nav_wanted; }
    /* Right on a row of the list: the focus goes to the buttons under it (a
     * long list is many presses of Down away from them) */
    bool to_buttons = false;
    bool in_list = false;       /* the focus is on a row of the list (the frame before) */

    /* ---- tests ---- */
    struct Script {
        std::vector<std::string> steps;
        size_t at = 0;
        int wait = 0, phase = 0;
        std::string grab;
        ImGuiKey held = ImGuiKey_None;
        bool quit = false;
    } script;
    bool always_focus = false;

    void go(Page p)
    {
        page = p;
        page_new = true;
        page_frames = 0;
    }

    /* ================= the scan ================= */

    void set_roots()
    {
        roots = device_roots(base);
        folder = device_install_folder(base);
        if (const char* d = getenv("DOD3_DEVICE_INSTALL_DIR"); d && *d) {
            std::error_code ec;
            const fs::path p = fs::u8path(d);
            fs::create_directories(p, ec);
            folder = { p, shown(p) };
            if (!roots.empty() && roots[0].own)
                roots[0].id = p;
            else
                roots.insert(roots.begin(), { p, tr("Install folder"), true, 2 });
        }
        if (const char* e = getenv("DOD3_DEVICE_NO_FOLDER"); e && e[0] == '1') folder.shown.clear();
        for (const std::string& r : env_list("DOD3_DEVICE_ROOTS", '|'))   /* a test's: as if pointed at */
            roots.push_back({ fs::u8path(r), source_name(fs::u8path(r)), false, 2, 15000 });
    }

    void start_scan()
    {
        if (scanning) return;
        progress.cancel = false;
        progress.looked = 0;
        scanning = true;
        const std::vector<ScanRoot> rs = roots;
        const std::vector<fs::path> files = picked;
        const std::vector<fs::path> skip = { base / "game" };
        const std::string by_hand = tr("Picked by hand");
        ScanProgress* pr = &progress;
        scan_job = std::async(std::launch::async, [rs, files, skip, by_hand, pr] {
            ScanResult r = scan(rs, skip, pr);
            for (const fs::path& f : files) {
                Found one = scan_one(f, by_hand, false);
                (one.src.set() ? r.found : r.refused).push_back(std::move(one));
            }
            return r;
        });
    }

    void poll_scan()
    {
        if (!scanning || scan_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        res = scan_job.get();
        scanning = false;
        scanned = true;
        apply();
        if (page == Page::Files) relist = true;   /* what can be pressed has changed: the focus where a new page puts it */
    }

    static const Found* by_id(const std::vector<Found>& v, const fs::path& id)
    {
        for (const Found& f : v)
            if (f.id == id) return &f;
        return nullptr;
    }

    /* The scan's result as the rows show it, the choices made before kept
     * where what they chose is still there. */
    void apply()
    {
        have = installed(base);
        games.clear(), updates.clear(), dlcs.clear(), mods.clear(), unused.clear();
        wrong_game.clear(), wrong_update.clear();
        std::set<std::string> seen;
        for (const Found& f : res.found) {
            switch (f.src.kind) {
            case SourceKind::Disc: games.push_back(f); break;
            case SourceKind::Update: updates.push_back(f); break;
            case SourceKind::Dlc:
                if (seen.insert("d" + f.src.id).second) dlcs.push_back(f);
                break;
            case SourceKind::Mod:
                if (seen.insert("m" + f.src.id).second) mods.push_back(f);
                break;
            default: break;   /* an executable made already: the setup makes its own */
            }
        }
        for (const Found& f : res.refused) {
            if (f.meant == SourceKind::Disc && games.empty() && !have.disc)
                wrong_game.push_back(f);
            else if (f.meant == SourceKind::Update && updates.empty() && !have.update)
                wrong_update.push_back(f);
            else
                unused.push_back(f);
        }
        if (!by_id(games, game_pick)) game_pick = !have.disc && !games.empty() ? games[0].id : fs::path();
        if (!by_id(updates, update_pick))
            update_pick = update_required() && !have.update && !updates.empty() ? updates[0].id : fs::path();
        for (const Found& d : dlcs)
            if (!dlc_on.count(d.src.id)) dlc_on[d.src.id] = have.dlc.count(d.src.id) == 0;
        mod_clash.clear();
        for (const Found& m : mods) {
            const std::string clash = mod_conflict(base, m.src);
            if (!clash.empty()) mod_clash[m.src.id] = clash;
            if (!mod_on.count(m.src.id)) mod_on[m.src.id] = m.own && !has_mod(have, m.src.id) && clash.empty();
        }
    }

    /* ================= what would be installed ================= */

    bool make_elf_needed() const { return !have.eboot; }
    bool have_keys() const { return keys.complete(); }

    Plan plan(std::vector<Found>* from = nullptr) const
    {
        Plan p;
        p.keys = keys;
        auto add = [&](const Found& f) {
            plan_add(p, f.src);
            if (from) from->push_back(f);
        };
        if (const Found* g = by_id(games, game_pick)) add(*g);
        if (const Found* u = by_id(updates, update_pick)) add(*u);
        for (const Found& d : dlcs)
            if (dlc_on.at(d.src.id)) add(d);
        for (const Found& m : mods)
            if (mod_on.at(m.src.id) && !mod_clash.count(m.src.id) && !undub_blocked(m)) add(m);
        return p;
    }

    /* the DLC Undub goes with the Japanese Voice Pack: installed, or switched on here */
    bool undub_blocked(const Found& m) const
    {
        if (m.src.form != ModForm::Undub) return false;
        Plan p;
        p.mods.push_back(m.src);
        for (const Found& d : dlcs)
            if (dlc_on.at(d.src.id)) p.dlc.push_back(d.src);
        return needs_voice_pack(p, have);
    }

    bool need_game() const { return !have.disc && !by_id(games, game_pick); }
    bool need_update() const { return update_required() && !have.update && !by_id(updates, update_pick); }
    bool anything(const Plan& p) const
    {
        return p.disc.set() || p.update.set() || !p.dlc.empty() || !p.mods.empty() ||
               (make_elf_needed() && (have.eboot_bin || p.update.set() || p.disc.set()));
    }
    uint64_t need_bytes(const Plan& p) const { return p.bytes() + (make_elf_needed() ? made_eboot_bytes() : 0); }

    void start_install()
    {
        used.clear();
        const Plan p = plan(&used);
        erase_on.clear();
        erased = false;
        erased_bytes = 0;
        erase_failed = 0;
        device_keep_awake(true);
        job.start(base, p);
        go(Page::Installing);
    }

    /* ================= the key art ================= */

    void poll_art()
    {
        if (art_loading && art_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            Pixels p = art_job.get();
            art_loading = false;
            if (p.ok && !art) {
                art = art_texture(p.rgba, p.w, p.h);
                own_art = true;
                art_at = now;
            }
        }
        const Found* g = by_id(games, game_pick);
        if (art || art_loading || !g || g->id == art_of) return;
        art_of = g->id;
        art_loading = true;
        const Source game = g->src;
        art_job = std::async(std::launch::async, [game] {
            Pixels p;
            std::vector<uint8_t> png;
            p.ok = key_art(game, &png) && art_pixels(png, &p.rgba, &p.w, &p.h);
            return p;
        });
    }

    /* ================= pieces ================= */

    float left() const { return edge_l(M); }
    float right() const { return edge_l(M) + px(CW); }
    float bottom() const { return H - safe_b; }   /* the window's foot, clear of the safe area's edge */

    /* the page's heading and the line under it, and under that, where the
     * page asks for files, the install folder's whole path (on as many lines
     * as it needs); the list's panel behind what follows */
    void header(const char* heading, const std::string& sub, const std::string& path = std::string())
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float y0 = safe_t + px(compact ? 8 : 30);
        if (!compact) {
            tracked(dl, F.semibold, 12, ImVec2(left(), y0), kDim, "DRAKENGARD 3 RECOMPILED", 3.0f);
            const float w = tracked_width(F.semibold, 12, "DRAKENGARD 3 RECOMPILED", 3.0f);
            dl->AddText(F.regular, px(12), ImVec2(left() + w + px(14), y0), kFaint,
                        trf("Version {1}  \xC2\xB7  Setup", DOD3_VERSION_SHOWN).c_str());
        }
        const float hy = compact ? y0 : y0 + px(20);
        dl->AddText(F.display, px(compact ? 22 : 30), ImVec2(left(), hy), kText, heading);
        if (!sub.empty()) {
            const std::string line = fit_line(F.regular, px(14), sub, px(CW));
            dl->AddText(F.regular, px(14), ImVec2(left(), hy + px(compact ? 26 : 40)), kDim, line.c_str());
        }
        const float base_top = compact ? 58.0f : 116.0f;
        top = base_top;
        if (!path.empty()) {
            const float h = F.medium->CalcTextSizeA(px(15), FLT_MAX, px(CW), path.c_str()).y;
            dl->AddText(F.medium, px(15), ImVec2(left(), safe_t + px(base_top) - px(6)), kText, path.c_str(), nullptr,
                        px(CW));
            top = base_top + h / s + (compact ? -2.0f : 4.0f);
        }
    }

    /* The list, between the header and the foot; end_list() closes it. */
    void begin_list(const char* id)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p0(left() - px(16), safe_t + px(top)), p1(right() + px(16), bottom() - px(foot));
        dl->AddRectFilled(p0, p1, kPanel, px(18));
        dl->AddRect(p0, p1, kLine, px(18));
        const float in = px(compact ? 8 : 12);   /* the panel's own edge, above and under the list */
        ImGui::SetCursorScreenPos(ImVec2(left(), p0.y + in));
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, px(14));
        if (page_new) ImGui::SetNextWindowScroll(ImVec2(0, 0));
        ImGui::BeginChild(id, ImVec2(px(CW) + px(12), p1.y - p0.y - 2 * in), ImGuiChildFlags_NavFlattened,
                          ImGuiWindowFlags_NoBackground);
        drag_scroll();
    }
    void end_list()
    {
        ImGui::Dummy(ImVec2(0, px(4)));
        ImGui::EndChild();
        ImGui::PopStyleVar();
    }

    void section(const char* t)
    {
        ImGui::Dummy(ImVec2(0, px(6)));
        ImGui::Indent(px(6));
        label(F.semibold, 12, kDim, t);
        ImGui::Unindent(px(6));
        ImGui::Dummy(ImVec2(0, px(2)));
    }

    /* A row of the list, as wide as it; true when it is pressed. Every row
     * can be reached with a pad, so the list follows the focus down to its
     * end; one with nothing to press just does nothing. */
    bool row(const char* id, const Row& r)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImGuiIO& io = ImGui::GetIO();
        const float w = px(CW) - px(8);
        const float tx = px(54);                       /* where the text starts */
        float rw = px(18);                             /* the room the right side takes */
        const ImVec2 ws = r.word.empty() ? ImVec2(0, 0) : text_size(F.semibold, 12, r.word.c_str());
        if (r.toggle >= 0) rw += toggle_size().x + px(14);
        if (r.arrow) rw += px(22);
        if (!r.word.empty()) rw += ws.x + px(22) + px(12);
        const float tw = w - tx - rw;
        /* its height: the title and the lines, wrapped */
        const float title_h = text_size(F.semibold, 17, r.title.c_str()).y;
        float text_h = title_h;
        std::vector<std::string> shown;
        std::vector<float> heights;
        for (const Row::Line& l : r.lines) {
            const std::string t = l.path ? fit_path(l.text, tw) : l.text;
            const float h = F.regular->CalcTextSizeA(px(14), FLT_MAX, tw, t.c_str()).y;
            shown.push_back(t);
            heights.push_back(h);
            text_h += px(3) + h;
        }
        /* (a compact screen: lower rows, still a finger's height and more) */
        const float least = !compact ? r.min_h : r.min_h >= kRowH ? 56.0f : 52.0f;
        const float h = std::max(px(least), text_h + px(compact ? 18 : 26));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (focus_first) {
            ImGui::SetKeyboardFocusHere();
            focus_first = false;
        }
        const bool pressed = hit(id, ImVec2(w, h)) && cooldown == 0;
        const bool focused = ImGui::IsItemFocused() && io.NavVisible;
        if (focused) {
            row_focused = true;
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight, false) || ImGui::IsKeyPressed(ImGuiKey_RightArrow, false) ||
                ImGui::IsKeyPressed(ImGuiKey_GamepadLStickRight, false))
                to_buttons = true;
        }
        const bool hot = !r.dim && (ImGui::IsItemHovered() || focused);
        float& a = anim_of(ImGui::GetItemID());
        approach(a, hot ? 1.0f : 0.0f);
        dl->AddRectFilled(p, p + ImVec2(w, h), IM_COL32(255, 255, 255, (int)(9 + 12 * a)), px(14));
        if (focused)
            dl->AddRect(p, p + ImVec2(w, h), kAccentHi, px(14), 0, px(2));
        else
            dl->AddRect(p, p + ImVec2(w, h), IM_COL32(255, 255, 255, 14), px(14));
        /* the mark, level with the title */
        const float ty = p.y + (h - text_h) / 2;
        const ImVec2 mc(p.x + px(28), ty + title_h / 2);
        if (r.radio) {
            dl->AddCircle(mc, px(9), r.chosen ? kAccentHi : kFaint, 0, px(1.6f));
            if (r.chosen) dl->AddCircleFilled(mc, px(5), kAccentHi);
        } else if (r.cross) {
            const float k = px(5);
            dl->AddLine(mc - ImVec2(k, k), mc + ImVec2(k, k), r.mark_col, px(2));
            dl->AddLine(mc + ImVec2(-k, k), mc + ImVec2(k, -k), r.mark_col, px(2));
        } else if (r.mark == kTickMark) {
            dl->AddCircleFilled(mc, px(11), alpha(r.mark_col, 0.16f));
            tick(dl, mc, r.mark_col);
        } else if (r.mark == kRingMark) {
            dl->AddCircle(mc, px(8), r.mark_col, 0, px(1.6f));
        } else if (r.mark == kDotMark) {
            dot(dl, mc, r.mark_col);
        }
        dl->AddText(F.semibold, px(17), ImVec2(p.x + tx, ty), r.dim ? alpha(kText, 0.75f) : kText,
                    fit_line(F.semibold, px(17), r.title, tw).c_str());
        float y = ty + title_h;
        for (size_t i = 0; i < shown.size(); i++) {
            y += px(3);
            dl->AddText(F.regular, px(14), ImVec2(p.x + tx, y), r.lines[i].col, shown[i].c_str(), nullptr, tw);
            y += heights[i];
        }
        /* the right side, from the edge inward: an arrow, a switch, a word */
        float rx = p.x + w - px(18);
        const float cy = p.y + h / 2;
        if (r.arrow) {
            const ImVec2 pts[3] = { ImVec2(rx - px(8), cy - px(7)), ImVec2(rx - px(1), cy), ImVec2(rx - px(8), cy + px(7)) };
            dl->AddPolyline(pts, 3, alpha(kText, 0.5f + 0.5f * a), 0, px(2));
            rx -= px(22);
        }
        if (r.toggle >= 0) {
            const ImVec2 sz = toggle_size(), tp(rx - sz.x, cy - sz.y / 2);
            float& k = anim_of(ImGui::GetItemID() ^ 0x5A5A5A5Au);
            approach(k, r.toggle ? 1.0f : 0.0f, 18.0f);
            dl->AddRectFilled(tp, tp + sz, mix(IM_COL32(255, 255, 255, 34), kAccent, k), sz.y / 2);
            dl->AddCircleFilled(ImVec2(tp.x + sz.y / 2 + (sz.x - sz.y) * k, cy), px(9), IM_COL32(255, 255, 255, 255));
            rx -= sz.x + px(14);
        }
        if (!r.word.empty()) {
            const ImVec2 p0(rx - ws.x - px(22), cy - ws.y / 2 - px(4)), p1(rx, cy + ws.y / 2 + px(4));
            dl->AddRectFilled(p0, p1, alpha(r.word_col, 0.16f), px(20));
            dl->AddText(F.semibold, px(12), ImVec2(p0.x + px(11), p0.y + px(4)), r.word_col, r.word.c_str());
        }
        ImGui::Dummy(ImVec2(0, px(2)));
        return pressed && !r.dim;
    }

    /* a path on one line of `w` pixels, its middle giving way */
    std::string fit_path(const std::string& s8, float w) const
    {
        auto width = [&](const std::string& t) { return F.regular->CalcTextSizeA(px(14), FLT_MAX, 0, t.c_str()).x; };
        if (width(s8) <= w) return s8;
        auto lead = [&](size_t i) {
            while (i > 0 && i < s8.size() && ((unsigned char)s8[i] & 0xC0) == 0x80) i--;
            return i;
        };
        size_t head = s8.size() / 2, tail = s8.size() / 2;
        std::string out;
        for (;;) {
            out = s8.substr(0, lead(head)) + "..." + s8.substr(lead(tail));
            if (width(out) <= w || (head == 0 && tail == s8.size())) break;
            if (head > 0 && head >= s8.size() - tail)
                head--;
            else
                tail++;
        }
        return out;
    }

    /* the buttons of the foot: `lefts` from the left edge, `rights` ending at
     * the right one; where both do not fit on a line, the left ones go on a
     * line of their own above. The index pressed (lefts first), or -1. */
    struct Btn {
        const char* label;
        ButtonKind kind = ButtonKind::Quiet;
        bool enabled = true;
        bool focus = false;   /* takes the focus as the page opens */
    };
    int buttons(const std::vector<Btn>& lefts, const std::vector<Btn>& rights)
    {
        const float gap = px(10);
        auto span = [&](const std::vector<Btn>& v) {
            float w = 0;
            for (const Btn& b : v) w += std::max(px(120), button_width(b.label)) + gap;
            return v.empty() ? 0.0f : w - gap;
        };
        const float lw = span(lefts), rw = span(rights);
        const bool two = lw > 0 && lw + rw + px(24) > px(CW);
        const float y1 = bottom() - px(compact ? 10 : 28) - px(kButtonH), y0 = two ? y1 - px(kButtonH) - px(8) : y1;
        int pressed = -1, n = 0;
        /* the button the focus comes to from the list: the page's own choice, else its main one, else the first */
        const Btn* landing = nullptr;
        if (to_buttons) {
            for (const std::vector<Btn>* v : { &rights, &lefts })
                for (const Btn& b : *v)
                    if (b.enabled && b.focus && !landing) landing = &b;
            for (const std::vector<Btn>* v : { &rights, &lefts })
                for (const Btn& b : *v)
                    if (b.enabled && b.kind == ButtonKind::Main && !landing) landing = &b;
            for (const std::vector<Btn>* v : { &lefts, &rights })
                for (const Btn& b : *v)
                    if (b.enabled && !landing) landing = &b;
            to_buttons = false;
        }
        auto draw = [&](const std::vector<Btn>& v, float x, float y) {
            for (const Btn& b : v) {
                const float w = std::max(px(120), button_width(b.label));
                ImGui::SetCursorScreenPos(ImVec2(x, y));
                if ((b.focus && b.enabled && page_new && nav_wanted) || &b == landing) ImGui::SetKeyboardFocusHere();
                if (button(b.label, w / s, b.kind, b.enabled, kButtonH)) pressed = n;
                n++;
                x += w + gap;
            }
        };
        draw(lefts, left(), y0);
        draw(rights, right() - rw, y1);
        return pressed;
    }
    /* how much room the foot needs, in design units, for those buttons */
    float foot_for(const std::vector<Btn>& lefts, const std::vector<Btn>& rights, bool note) const
    {
        const float gap = 10;
        auto span = [&](const std::vector<Btn>& v) {
            float w = 0;
            for (const Btn& b : v) w += std::max(120.0f, button_width(b.label) / s) + gap;
            return v.empty() ? 0.0f : w - gap;
        };
        const bool two = span(lefts) > 0 && span(lefts) + span(rights) + 24 > CW;
        return (compact ? 10.0f : 28.0f) + kButtonH + (two ? kButtonH + 8 : 0) + (note ? (compact ? 24 : 30) : 0) +
               (compact ? 10 : 14);
    }
    /* Buttons inside the list, on a line of their own (more lines where one
     * is too short): where a compact screen has no room for them in the
     * foot. The index pressed, or -1. */
    int list_buttons(const std::vector<Btn>& bs)
    {
        /* (a little in from the list's edge: the focus is drawn around a button, and the list cuts what is outside it) */
        const float gap = px(10), x0 = ImGui::GetCursorScreenPos().x + px(4), wmax = px(CW) - px(16);
        float x = x0, y = ImGui::GetCursorScreenPos().y + px(4);
        int pressed = -1, n = 0;
        for (const Btn& b : bs) {
            const float w = std::max(px(120), button_width(b.label));
            if (x > x0 && x + w > x0 + wmax) {
                x = x0;
                y += px(kButtonH) + px(8);
            }
            ImGui::SetCursorScreenPos(ImVec2(x, y));
            if (button(b.label, w / s, b.kind, b.enabled, kButtonH)) pressed = n;
            n++;
            x += w + gap;
        }
        ImGui::SetCursorScreenPos(ImVec2(x0 - px(4), y + px(kButtonH)));
        ImGui::Dummy(ImVec2(0, px(8)));
        return pressed;
    }
    /* A line above the buttons; at its right, while the focus is in the
     * list, how a pad gets from there to the buttons. On a compact screen,
     * where the foot has only the buttons at its right (`beside`), the line
     * is at their left on their own level, and takes no height. */
    void foot_note(const std::string& t, ImU32 col, float foot_h, const std::vector<Btn>* beside = nullptr)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (compact && beside) {
            float used = 0;
            for (const Btn& b : *beside) used += std::max(px(120), button_width(b.label)) + px(10);
            const float room = px(CW) - used - px(10);
            const std::string line = fit_line(F.regular, px(14), t, room);
            const ImVec2 ts = text_size(F.regular, 14, line.c_str());
            const float y = bottom() - px(10) - px(kButtonH) / 2;
            dl->AddText(F.regular, px(14), ImVec2(left(), y - ts.y / 2), col, line.c_str());
            if (in_list) {   /* (the pad's way to the buttons, where the line leaves room for it) */
                const char* hint = tr("Right: to the buttons");
                const ImVec2 hs = text_size(F.regular, 13, hint);
                if (ts.x + px(24) + hs.x <= room)
                    dl->AddText(F.regular, px(13), ImVec2(left() + room - hs.x, y - hs.y / 2), kDim, hint);
            }
            return;
        }
        float room = px(CW);
        if (in_list) {
            const char* hint = tr("Right: to the buttons");
            const ImVec2 hs = text_size(F.regular, 13, hint);
            dl->AddText(F.regular, px(13), ImVec2(right() - hs.x, bottom() - px(foot_h) + px(compact ? 11 : 17)), kDim, hint);
            room -= hs.x + px(20);
        }
        const std::string line = fit_line(F.regular, px(14), t, room);
        dl->AddText(F.regular, px(14), ImVec2(left(), bottom() - px(foot_h) + px(compact ? 10 : 16)), col, line.c_str());
    }

    /* the engine's sentence for a refused file, written to follow "<file>: ", as a line of its own */
    static std::string sentence(std::string t)
    {
        if (!t.empty() && t[0] >= 'a' && t[0] <= 'z') t[0] = (char)(t[0] - 'a' + 'A');
        if (!t.empty() && t.back() != '.') t += '.';
        return t;
    }

    /* a source for the player to read: a path as the system writes it, anything else by its name */
    static std::string shown(const fs::path& id)
    {
        if (!source_is_path(id)) return source_name(id);
        fs::path p = id;
        return utf8(p.make_preferred());
    }

    static std::string found_line(const Found& f)
    { return f.name + kMid + size_text(f.src.bytes ? f.src.bytes : f.size) + kMid + f.where; }

    const char* game_kind(const Found& f) const
    {
        return f.src.psn ? tr("PSN package") : source_is_dir(f.id) ? tr("Disc folder") : tr("Disc image");
    }

    /* ================= Game Files ================= */

    /* What a row that asks for a file says of where to put it: the install
     * folder and its path, or, where the platform has no folder to point to,
     * that it goes on the device and is pointed at; then what the platform
     * has to say of its pickers. */
    void where_lines(Row& r, const char* to_folder, const char* no_folder, ImU32 col, ImU32 path_col)
    {
        if (folder.shown.empty()) {
            r.lines.push_back({ no_folder, col });
        } else if (compact) {
            /* the path is in the page's head, a few lines above: the sentence that led to it ends here */
            std::string t = to_folder;
            if (!t.empty() && t.back() == ':') {
                t.pop_back();
                while (!t.empty() && t.back() == ' ') t.pop_back();   /* (French's space before it) */
                t += '.';
            }
            r.lines.push_back({ t, col });
        } else {
            r.lines.push_back({ to_folder, col });
            r.lines.push_back({ folder.shown, path_col });   /* (whole: it wraps, where a path elsewhere gives way in its middle) */
        }
        /* what the platform has to say of its pickers: once, in the first row that asks for a file */
        if (hint_given) return;
        hint_given = true;
        for (DevicePick what : { DevicePick::Folder, DevicePick::Files }) {
            std::string hint = what == DevicePick::Files && !device_can_pick(what) ? std::string() : device_pick_hint(what);
            if (const char* e = getenv("DOD3_DEVICE_PICK_HINT"); e && what == DevicePick::Folder) hint = e;   /* a test's */
            if (!hint.empty()) r.lines.push_back({ hint, kDim });
        }
    }
    bool hint_given = false;   /* this frame: a row has the platform's sentence about its pickers */
    int list_pressed = -1;     /* this frame: the button of the list's own line that was pressed (a compact screen) */

    /* the game's row or the update's */
    void need_row(const char* id, const char* title, SourceKind kind, const std::vector<Found>& cands,
                  const fs::path& pick, bool installed, const std::vector<Found>& wrong, const char* missing,
                  const char* no_folder)
    {
        Row r;
        r.title = title;
        const Found* f = by_id(cands, pick);
        const bool choice = cands.size() > 1 || (installed && !cands.empty());
        if (f) {
            r.mark = kTickMark, r.mark_col = kOk;
            r.word = tr("Found"), r.word_col = kOk;
            r.lines.push_back({ found_line(*f), alpha(kText, 0.82f) });
            if (cands.size() > 1)
                r.lines.push_back({ tr("Several were found: press to choose which one to install."), kDim });
        } else if (installed) {
            r.mark = kTickMark, r.mark_col = kOk;
            r.word = tr("Installed"), r.word_col = kOk;
            if (!cands.empty())
                r.lines.push_back({ tr("A copy was found too: press to install it over the one that is installed."), kDim });
        } else if (scanning && !scanned) {
            r.mark = kRingMark, r.mark_col = kFaint;
            r.word = tr("Looking..."), r.word_col = kFaint;
        } else if (!wrong.empty()) {
            r.cross = true, r.mark_col = kErr;
            r.word = tr("Wrong file"), r.word_col = kErr;
            for (size_t i = 0; i < wrong.size() && i < 3; i++)
                r.lines.push_back({ wrong[i].name + ": " + wrong[i].err, kErr });
            where_lines(r, missing, no_folder, kDim, alpha(kText, 0.82f));
        } else {
            r.mark = kRingMark, r.mark_col = kWarn;
            r.word = tr("Missing"), r.word_col = kWarn;
            where_lines(r, missing, no_folder, alpha(kText, 0.82f), kText);
        }
        r.arrow = choice;
        r.dim = !choice;
        if (row(id, r)) {
            pick_kind = kind;
            go(Page::Pick);
        }
    }

    /* what the Game Files page can do with what is ticked */
    struct FilesState {
        bool ready = false, any = false, fits = true, can = false;
        uint64_t need = 0, space = 0;
        std::vector<Btn> lefts, rights;
    };
    FilesState files_state(const Plan& p)
    {
        FilesState f;
        f.ready = have.ready();
        f.any = anything(p);
        f.need = need_bytes(p);
        f.space = device_free_bytes(base);
        f.fits = !(f.space && f.need > f.space);
        f.can = !scanning && f.any && !need_game() && !need_update() && f.fits && (have_keys() || !make_elf_needed());
        f.lefts = { { .label = tr("Rescan"), .enabled = !scanning && !picking },
                    { .label = tr("Look in Another Folder..."), .enabled = !picking } };
        if (device_can_pick(DevicePick::Files)) f.lefts.push_back({ .label = tr("Pick Files..."), .enabled = !picking });
        f.rights.push_back({ .label = from_wizard ? tr("Back") : f.ready ? tr("Close") : tr("Quit") });
        if (f.ready)
            f.rights.push_back(
                { .label = tr("Play"), .kind = f.any ? ButtonKind::Quiet : ButtonKind::Main, .focus = !f.any });
        f.rights.push_back({ .label = tr("Install"),
                             .kind = f.any || !f.ready ? ButtonKind::Main : ButtonKind::Quiet,
                             .enabled = f.can,
                             .focus = f.any });
        return f;
    }

    void page_files(const FilesState& st)
    {
        /* A compact screen has no room for a second line of buttons, or for a
         * line of text above them: Rescan, Look in Another Folder and Pick
         * Files are a line of the list -- under the rows that ask for a file
         * while one is missing, at the list's end otherwise -- and the foot's
         * text is beside its buttons. */
        foot = compact ? foot_for({}, st.rights, false) : foot_for(st.lefts, st.rights, true);
        hint_given = false;
        list_pressed = -1;
        const bool asks = need_game() || need_update();
        begin_list("##files");
        /* the focus: Install or Play when one can be pressed, else the first row */
        if (!(st.can || (st.ready && !st.any))) focus_next();
        if (!have_keys() && make_elf_needed()) {
            Row r;
            r.cross = true, r.mark_col = kErr, r.dim = true;
            r.title = tr("This build cannot make the game's executable");
            r.lines.push_back({ tr("It has no keys built in, and they cannot be typed in here. Install the game with the "
                                   "setup on a computer instead."),
                                kErr });
            row("##nokeys", r);
        }
        need_row("##game", tr("Game"), SourceKind::Disc, games, game_pick, have.disc, wrong_game,
                 update_required() ? tr("Copy the disc (a decrypted .iso, or the folder holding PS3_GAME) or the US PSN "
                                        "package (.pkg) to the install folder:")
                                   : tr("Copy the disc (a decrypted .iso, or the folder holding PS3_GAME) to the "
                                        "install folder:"),
                 update_required() ? tr("Put the disc (a decrypted .iso, or the folder holding PS3_GAME) or the US PSN "
                                        "package (.pkg) on this device, then point at it with the buttons below.")
                                   : tr("Put the disc (a decrypted .iso, or the folder holding PS3_GAME) on this device, "
                                        "then point at it with the buttons below."));
        if (update_required())
            need_row("##update", tr("Update 1.01"), SourceKind::Update, updates, update_pick, have.update, wrong_update,
                     tr("Copy the update package, UP0082-BLUS31197_00-DOD3PATCH0000000-A0101-V0101-PE.pkg, to the "
                        "install folder:"),
                     tr("Put the update package, UP0082-BLUS31197_00-DOD3PATCH0000000-A0101-V0101-PE.pkg, on this "
                        "device, then point at it with the buttons below."));
        if (compact && asks) list_pressed = list_buttons(st.lefts);

        section(tr("DLC"));
        if (dlcs.empty()) {
            Row r;
            r.dim = true, r.min_h = kSmallRowH;
            r.mark = have.dlc.empty() ? kRingMark : kTickMark, r.mark_col = have.dlc.empty() ? kFaint : kOk;
            r.title = have.dlc.empty() ? tr("None found")
                                       : trf("{1} of {2} installed", have.dlc.size(), known_dlc().size());
            r.word = tr("Optional"), r.word_col = kFaint;
            r.lines.push_back({ folder.shown.empty()
                                    ? tr("The DLC packages (.pkg) you own can be added in the same way. No licence files "
                                         "are needed.")
                                    : tr("The DLC packages (.pkg) you own can be copied to the install folder too. No "
                                         "licence files are needed."),
                                kDim });
            row("##nodlc", r);
        }
        for (size_t i = 0; i < dlcs.size(); i++) {
            const Found& d = dlcs[i];
            const bool in = have.dlc.count(d.src.id) != 0, on = dlc_on[d.src.id];
            Row r;
            r.min_h = kSmallRowH;
            r.mark = on || in ? kTickMark : kRingMark, r.mark_col = on || in ? kOk : kFaint;
            r.title = d.src.name;
            r.lines.push_back({ size_text(d.src.bytes) + kMid + d.where, kDim });
            if (in) r.word = tr("Installed"), r.word_col = kFaint;
            r.toggle = on;
            ImGui::PushID((int)i);
            if (row("##dlc", r)) dlc_on[d.src.id] = !on;
            ImGui::PopID();
        }

        if (!mods.empty()) section(tr("MODS"));
        for (size_t i = 0; i < mods.size(); i++) {
            const Found& m = mods[i];
            const bool in = has_mod(have, m.src.id), blocked = undub_blocked(m);
            const auto clash = mod_clash.find(m.src.id);
            const bool can = clash == mod_clash.end() && !blocked;
            const bool on = mod_on[m.src.id] && can;
            Row r;
            r.min_h = kSmallRowH;
            r.mark = on || in ? kTickMark : kRingMark, r.mark_col = on || in ? kOk : kFaint;
            r.title = tr(m.src.name.c_str());
            r.lines.push_back({ size_text(m.src.bytes) + kMid + m.where, kDim });
            if (clash != mod_clash.end()) r.lines.push_back({ clash->second + ".", kWarn });
            if (blocked)
                r.lines.push_back({ tr("Needs the Japanese Voice Pack: copy its package to the install folder too."), kWarn });
            if (in) r.word = tr("Installed"), r.word_col = kFaint;
            r.toggle = on;
            ImGui::PushID((int)i);
            if (row("##mod", r) && can) mod_on[m.src.id] = !mod_on[m.src.id];
            ImGui::PopID();
        }

        if (!unused.empty()) section(tr("NOT USED"));
        for (size_t i = 0; i < unused.size(); i++) {
            const Found& u = unused[i];
            Row r;
            r.dim = true, r.min_h = kSmallRowH;
            r.cross = true, r.mark_col = kFaint;
            r.title = u.name;
            r.lines.push_back({ sentence(u.err), kDim });
            r.lines.push_back({ u.where, kFaint });
            ImGui::PushID((int)i);
            row("##unused", r);
            ImGui::PopID();
        }

        section(tr("LOOKED IN"));
        for (size_t i = 0; i < roots.size(); i++) {
            const ScanRoot& rt = roots[i];
            const bool gone = std::find(res.unreadable.begin(), res.unreadable.end(), (int)i) != res.unreadable.end();
            const bool cut = std::find(res.cut_short.begin(), res.cut_short.end(), (int)i) != res.cut_short.end();
            Row r;
            r.dim = true, r.min_h = kSmallRowH;
            r.mark = kDotMark, r.mark_col = gone ? kFaint : cut ? kWarn : kDim;
            r.title = rt.label;
            /* its path; a source that is not a path has nothing to show but its name, which is the title */
            if (rt.own ? !folder.shown.empty() : source_is_path(rt.id))
                r.lines.push_back({ rt.own ? folder.shown : shown(rt.id), kDim, true });
            if (gone && scanned) r.word = tr("Not there"), r.word_col = kFaint;
            if (cut && scanned) {
                r.word = tr("Cut short"), r.word_col = kWarn;
                r.lines.push_back({ tr("It took too long to look through all of it, so files there may have been missed. "
                                       "Copy them to the install folder, or point at their folder with Look in Another "
                                       "Folder."),
                                    kWarn });
            }
            ImGui::PushID((int)i);
            row("##root", r);
            ImGui::PopID();
        }
        if (compact && !asks) {
            ImGui::Dummy(ImVec2(0, px(6)));
            list_pressed = list_buttons(st.lefts);
        }
        end_list();
    }

    int foot_files(const FilesState& st)
    {
        const bool ready = st.ready, any = st.any, fits = st.fits;
        const uint64_t need = st.need, space = st.space;
        const std::vector<Btn>&lefts = st.lefts, &rights = st.rights;
        const std::vector<Btn>* beside = compact ? &rights : nullptr;
        /* what the foot says: the picker, the scan, or the space */
        if (picking)
            foot_note(tr("Choose in the window that has opened."), kDim, foot, beside);
        else if (scanning)
            foot_note(tr("Looking for your files...") + std::string("  ") +
                          trnf(progress.looked.load(), "{1} file looked at", "{1} files looked at", progress.looked.load()),
                      kDim, foot, beside);
        else if (!fits)
            foot_note(trf("Not enough space. Free {1}, or install fewer DLC packs.", size_text(need - space)), kErr,
                      foot, beside);
        else if (scanned && (need_game() || need_update()))
            foot_note(folder.shown.empty() ? tr("Point at the missing files with the buttons below.")
                                           : tr("Copy the missing files, then press Rescan."),
                      kDim, foot, beside);
        else if (any)
            foot_note(space ? trf("Needs {1}; {2} free.", size_text(need), size_text(space))
                            : trf("Needs {1}.", size_text(need)),
                      kDim, foot, beside);
        else if (ready)
            foot_note(tr("Everything found is installed already."), kDim, foot, beside);
        const int nl = (int)lefts.size();
        /* the buttons: on a compact screen the left ones were a line of the list */
        int b = compact ? buttons({}, rights) : buttons(lefts, rights);
        if (compact) b = list_pressed >= 0 ? list_pressed : b < 0 ? -1 : b + nl;
        int result = kGoOn;
        if (b == 0) start_scan();
        if (b == 1) open_browse();
        if (b == 2 && nl == 3) start_pick(DevicePick::Files);
        if (b == nl) result = kQuit;
        if (ready && b == nl + 1) result = kPlay;
        if (b == nl + (ready ? 2 : 1)) start_install();
        /* Circle, B or Esc: back to where the setup was opened from, if that is somewhere */
        if (b < 0 && (ready || from_wizard) && cooldown == 0 && back_pressed()) result = kQuit;
        return result;
    }

    /* ================= the pick list ================= */

    void page_pick()
    {
        const bool game = pick_kind == SourceKind::Disc;
        const std::vector<Found>& cands = game ? games : updates;
        fs::path& pick = game ? game_pick : update_pick;
        const bool installed = game ? have.disc : have.update;
        const std::vector<Btn> rights = { { .label = tr("Back"), .focus = false } };
        foot = foot_for({}, rights, false);
        begin_list("##pick");
        bool chose = false;
        if (installed) {
            Row r;
            r.radio = true, r.chosen = pick.empty();
            r.title = tr("Keep what is installed");
            if (r.chosen) focus_next();
            if (row("##keep", r)) {
                pick.clear();
                chose = true;
            }
        }
        for (size_t i = 0; i < cands.size(); i++) {
            const Found& f = cands[i];
            Row r;
            r.radio = true, r.chosen = f.id == pick;
            r.title = f.name;
            r.lines.push_back({ (game ? std::string(game_kind(f)) : std::string(tr("Package"))) + kMid +
                                    size_text(f.src.bytes) + kMid + f.where,
                                kDim });
            if (source_is_path(f.id)) r.lines.push_back({ shown(f.id), kFaint, true });   /* (else its name, again) */
            if (r.chosen || (i == 0 && !installed && !by_id(cands, pick))) focus_next();
            ImGui::PushID((int)i);
            if (row("##cand", r)) {
                pick = f.id;
                chose = true;
            }
            ImGui::PopID();
        }
        end_list();
        if (buttons({}, rights) == 0 || chose || (cooldown == 0 && back_pressed())) {
            cooldown = 4;
            go(Page::Files);
        }
    }

    /* ================= the folder list ================= */

    void open_browse()
    {
        if (device_can_pick(DevicePick::Folder)) {
            start_pick(DevicePick::Folder);
            return;
        }
        places = device_places(base);
        trail.clear();
        folders.clear();
        go(Page::Browse);
    }

    void start_pick(DevicePick what)
    {
        if (!device_pick_start(what)) {
            say(tr("The file picker could not be opened"));
            return;
        }
        picking = true;
        picking_what = what;
    }

    void poll_pick()
    {
        if (!picking) return;
        std::vector<fs::path> ids;
        const PickState st = device_pick_poll(&ids);
        if (st == PickState::Busy) return;
        picking = false;
        cooldown = 6;
        if (st != PickState::Done || ids.empty()) return;
        if (picking_what == DevicePick::Folder)
            add_root(ids[0]);
        else {
            for (const fs::path& f : ids)
                if (std::find(picked.begin(), picked.end(), f) == picked.end()) picked.push_back(f);
            rescan_soon = true;
        }
    }

    bool rescan_soon = false;   /* once the scan that is running has ended */

    void add_root(const fs::path& id)
    {
        bool known = false;
        for (const ScanRoot& r : roots) known |= r.id == id;
        if (!known) roots.push_back({ id, source_name(id), false, 2, 15000 });   /* the player's own choice: longer */
        rescan_soon = true;
    }

    void list_folder()
    {
        folders.clear();
        files_here = 0;
        more_folders = false;
        if (trail.empty()) return;
        std::vector<SourceEntry> all;
        std::string err;
        source_list(trail.back().id, &all, &err);
        for (SourceEntry& e : all) {
            if (!e.dir) {
                files_here++;
                continue;
            }
            if (e.name.empty() || e.name[0] == '.' || e.name[0] == '$') continue;
            folders.push_back(std::move(e));
        }
        std::sort(folders.begin(), folders.end(), [](const SourceEntry& a, const SourceEntry& b) {
            return std::lexicographical_compare(
                a.name.begin(), a.name.end(), b.name.begin(), b.name.end(),
                [](char x, char y) { return tolower((unsigned char)x) < tolower((unsigned char)y); });
        });
        if (folders.size() > kMostFolders) {
            folders.resize(kMostFolders);
            more_folders = true;
        }
    }

    bool relist = false;   /* the folder shown has changed: the next frame is a new page's first */

    void enter(const fs::path& id, const std::string& name)
    {
        trail.push_back({ id, name });
        list_folder();
        relist = true;   /* the list from its top, the focus on its first row */
    }
    void leave()
    {
        if (trail.empty()) return;
        trail.pop_back();
        list_folder();
        relist = true;
    }

    void page_browse()
    {
        const std::vector<Btn> rights = { { .label = tr("Cancel") },
                                          { .label = tr("Look Here"), .kind = ButtonKind::Main, .enabled = !trail.empty() } };
        foot = foot_for({}, rights, !compact);
        begin_list("##browse");
        focus_next();
        if (trail.empty()) {
            for (size_t i = 0; i < places.size(); i++) {
                Row r;
                r.min_h = kSmallRowH, r.arrow = true;
                r.mark = kDotMark, r.mark_col = kDim;
                r.title = places[i].label;
                if (source_is_path(places[i].id)) r.lines.push_back({ shown(places[i].id), kDim, true });
                ImGui::PushID((int)i);
                if (row("##place", r)) {
                    enter(places[i].id, places[i].label);
                    ImGui::PopID();
                    break;
                }
                ImGui::PopID();
            }
        } else {
            Row up;
            up.min_h = kSmallRowH, up.arrow = false;
            up.mark = kDotMark, up.mark_col = kFaint;
            up.title = tr("Up one level");
            bool moved = false;
            if (row("##up", up)) {
                leave();
                moved = true;
            }
            for (size_t i = 0; !moved && i < folders.size(); i++) {
                Row r;
                r.min_h = kSmallRowH, r.arrow = true;
                r.mark = kDotMark, r.mark_col = kDim;
                r.title = folders[i].name;
                ImGui::PushID((int)i);
                if (row("##folder", r)) {
                    enter(folders[i].id, folders[i].name);
                    moved = true;
                }
                ImGui::PopID();
            }
            if (!moved && folders.empty()) {
                ImGui::Dummy(ImVec2(0, px(8)));
                ImGui::Indent(px(8));
                para(F.regular, 14, kDim, tr("No folders in here."));
                ImGui::Unindent(px(8));
            }
            if (!moved && more_folders) {
                ImGui::Indent(px(8));
                para(F.regular, 13, kFaint, trf("Only the first {1} folders are shown.", kMostFolders).c_str());
                ImGui::Unindent(px(8));
            }
        }
        end_list();
        if (!trail.empty())
            foot_note(trnf(files_here, "{1} file in this folder; the folders inside it are looked through too.",
                           "{1} files in this folder; the folders inside it are looked through too.", files_here),
                      kDim, foot, compact ? &rights : nullptr);
        const int b = buttons({}, rights);
        if (b == 1) {
            add_root(trail.back().id);
            cooldown = 4;
            go(Page::Files);
        } else if (b == 0) {
            cooldown = 4;
            go(Page::Files);
        } else if (cooldown == 0 && back_pressed()) {   /* Circle: up a level, then out */
            cooldown = 4;
            if (trail.empty())
                go(Page::Files);
            else
                leave();
        }
    }

    std::string browse_sub() const
    {
        if (trail.empty()) return tr("Choose where your files are. The folders inside the one you choose are looked through too.");
        std::string t;
        for (const Level& l : trail) t += (t.empty() ? "" : "  \xE2\x80\xBA  ") + l.name;
        return t;
    }

    /* ================= Installing, Done, Failed ================= */

    void page_installing()
    {
        const std::vector<Btn> rights = { { .label = job.cancel ? tr("Cancelling...") : tr("Cancel"),
                                            .enabled = !job.cancel, .focus = true } };
        foot = foot_for({}, rights, false);
        begin_list("##installing");
        ImGui::Dummy(ImVec2(0, px(18)));
        ImGui::Indent(px(12));
        const uint64_t d = job.done, t = job.total;
        std::string rate;
        if (job.seconds() > 3 && d > 0 && d < t) {
            const double per_s = d / job.seconds(), left_s = (t - d) / per_s;
            char speed[32], sec[8];
            snprintf(speed, sizeof speed, "%.0f", per_s / 1048576.0);
            snprintf(sec, sizeof sec, "%02d", (int)left_s % 60);
            rate = trf("  \xC2\xB7  {1} MB/s  \xC2\xB7  about {2} min {3} s left", speed, (int)left_s / 60, sec);
        }
        const float wr = wrap_right;
        wrap_right = right() - px(20);
        ImGui::BeginChild("##bar", ImVec2(px(CW) - px(40), 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_NavFlattened,
                          ImGuiWindowFlags_NoBackground);
        install_progress(job.what(), d, t, rate);
        ImGui::EndChild();
        ImGui::Dummy(ImVec2(0, px(10)));
        para(F.regular, 14, kDim, tr("Leave the device on until it has finished. Cancel takes out the part that is being "
                                     "installed and keeps the parts before it."));
        if (const std::string note = device_note(DevicePage::Installing); !note.empty()) {
            ImGui::Dummy(ImVec2(0, px(4)));
            para(F.regular, 14, alpha(kText, 0.82f), note.c_str());
        }
        if (job.cancel) para(F.regular, 14, kWarn, tr("Cancelling..."));
        wrap_right = wr;
        ImGui::Unindent(px(12));
        end_list();
        if (buttons({}, rights) == 0) job.cancel = true;
    }

    /* the sources of what was just installed that may be deleted */
    std::vector<const Found*> erasable() const
    {
        std::vector<const Found*> v;
        for (const Found& f : used)
            if (device_may_delete(f.id, f.own)) v.push_back(&f);
        return v;
    }

    size_t erase_ticked = 0;   /* how many sources are switched on for deleting (the frame before) */

    int page_done()
    {
        std::vector<Btn> lefts;
        if (erase_ticked && !erased)
            lefts.push_back({ .label = tr("Delete the Files Switched On"), .kind = ButtonKind::Danger });
        const std::vector<Btn> rights = { { .label = tr("Add More") },
                                          { .label = tr("Play"), .kind = ButtonKind::Main, .focus = true } };
        /* (a compact screen: what would be deleted is said in the list, under the switches, not above the buttons) */
        foot = foot_for(lefts, rights, !lefts.empty() && !compact);
        begin_list("##done");
        {
            Row r;
            r.dim = true;
            r.mark = kTickMark, r.mark_col = kOk;
            r.title = tr("Drakengard 3 is ready to play.");
            std::string line = update_required() ? tr("The game and update 1.01") : tr("The game");
            line += kMid + trf("{1} of {2} DLC", have.dlc.size(), known_dlc().size());
            if (!have.mods.empty()) line += kMid + trnf(have.mods.size(), "{1} mod", "{1} mods", have.mods.size());
            r.lines.push_back({ line, kDim });
            row("##ready", r);
        }
        const std::vector<const Found*> can = erasable();
        uint64_t ticked = 0;
        size_t n = 0;
        if (!can.empty() && !erased) {
            section(tr("FREE UP SPACE"));
            ImGui::Indent(px(6));
            const float wr = wrap_right;
            wrap_right = right() - px(20);
            /* worded by how the switches start: on in the install folder only */
            size_t own = 0;
            for (const Found* f : can) own += f->own;
            para(F.regular, 14, alpha(kText, 0.82f),
                 own == can.size() ? tr("The game is installed, so the files it was installed from are not needed any "
                                        "more. Switch off any you want to keep.")
                 : own == 0        ? tr("The game is installed, so the files it was installed from are not needed any "
                                        "more. Switch on any you want deleted.")
                                   : tr("The game is installed, so the files it was installed from are not needed any "
                                        "more. Those in the install folder are switched on: switch off any you want "
                                        "to keep, and on any others you want deleted."));
            wrap_right = wr;
            ImGui::Unindent(px(6));
            ImGui::Dummy(ImVec2(0, px(4)));
            for (size_t i = 0; i < can.size(); i++) {
                const Found& f = *can[i];
                const std::string key = utf8(f.id);
                if (!erase_on.count(key)) erase_on[key] = f.own;   /* never ticked for the player elsewhere */
                Row r;
                r.min_h = kSmallRowH;
                r.mark = kDotMark, r.mark_col = kDim;
                r.title = f.name;
                r.lines.push_back({ size_text(f.size) + kMid + f.where, kDim });
                r.toggle = erase_on[key];
                ImGui::PushID((int)i);
                if (row("##erase", r)) erase_on[key] = !erase_on[key];
                ImGui::PopID();
                if (erase_on[key]) {
                    ticked += f.size;
                    n++;
                }
            }
            if (compact && n) {
                ImGui::Dummy(ImVec2(0, px(2)));
                ImGui::Indent(px(6));
                para(F.regular, 14, kDim,
                     trnf(n, "{1} file, {2}, would be deleted for good.", "{1} files, {2}, would be deleted for good.",
                          n, size_text(ticked))
                         .c_str());
                ImGui::Unindent(px(6));
            }
        } else if (erased) {
            Row r;
            r.dim = true, r.min_h = kSmallRowH;
            r.mark = erase_failed ? kRingMark : kTickMark, r.mark_col = erase_failed ? kWarn : kOk;
            r.title = trf("{1} freed", size_text(erased_bytes));
            if (erase_failed)
                r.lines.push_back({ trnf(erase_failed, "{1} file could not be deleted.", "{1} files could not be deleted.",
                                         erase_failed),
                                    kWarn });
            row("##erased", r);
        }
        const std::string note = device_note(DevicePage::Done);
        if (!note.empty()) {
            ImGui::Dummy(ImVec2(0, px(6)));
            ImGui::Indent(px(6));
            const float wr = wrap_right;
            wrap_right = right() - px(20);
            para(F.regular, 14, kDim, note.c_str());
            wrap_right = wr;
            ImGui::Unindent(px(6));
        }
        end_list();
        erase_ticked = n;
        if (n && !lefts.empty() && !compact)
            foot_note(trnf(n, "{1} file, {2}, would be deleted for good.", "{1} files, {2}, would be deleted for good.", n,
                           size_text(ticked)),
                      kDim, foot);
        const int b = buttons(lefts, rights);
        const int nl = (int)lefts.size();
        if (nl && b == 0) {
            /* a disc's folder last: what is beside the disc in it, gone
             * first, then leaves it empty to be deleted with the disc */
            for (const bool disc : { false, true })
                for (const Found* f : can) {
                    if ((f->src.kind == SourceKind::Disc) != disc || !erase_on[utf8(f->id)]) continue;
                    if (erase_source(*f))
                        erased_bytes += f->size;
                    else
                        erase_failed++;
                }
            erased = true;
            cooldown = 6;
            start_scan();   /* the list as it is now, for Add More */
        }
        if (b == nl) {
            start_scan();
            go(Page::Files);
        }
        return b == nl + 1 ? kPlay : kGoOn;
    }

    void page_failed()
    {
        const std::vector<Btn> rights = { { .label = tr("Back"), .kind = ButtonKind::Main, .focus = true } };
        foot = foot_for({}, rights, false);
        begin_list("##failed");
        ImGui::Dummy(ImVec2(0, px(12)));
        ImGui::Indent(px(12));
        const float wr = wrap_right;
        wrap_right = right() - px(20);
        if (!job.cancel) {
            para(F.medium, 15, kErr, job.error.c_str());
            ImGui::Dummy(ImVec2(0, px(8)));
        }
        para(F.regular, 14, kDim,
             tr("The part that was being installed has been taken out again; the parts before it stay."));
        wrap_right = wr;
        ImGui::Unindent(px(12));
        end_list();
        if (buttons({}, rights) == 0 || (cooldown == 0 && back_pressed())) {
            cooldown = 4;
            start_scan();
            go(Page::Files);
        }
    }

    /* ================= tests: a script of input and pictures ================= */

    const char* page_name() const
    {
        switch (page) {
        case Page::Files: return "files";
        case Page::Pick: return "pick";
        case Page::Browse: return "browse";
        case Page::Installing: return "installing";
        case Page::Done: return "done";
        case Page::Failed: return "failed";
        }
        return "";
    }

    void script_step()
    {
        Script& sc = script;
        ImGuiIO& io = ImGui::GetIO();
        if (sc.held != ImGuiKey_None) {   /* a press lasts two frames */
            io.AddKeyEvent(sc.held, false);
            sc.held = ImGuiKey_None;
            sc.wait = 8;
            return;
        }
        if (sc.wait > 0) {
            sc.wait--;
            return;
        }
        if (sc.at >= sc.steps.size()) return;
        char word[32] = "", arg[64] = "";
        float v[4] = {};
        const std::string& st = sc.steps[sc.at];
        sscanf(st.c_str(), "%31s %63s", word, arg);
        const int nv = sscanf(st.c_str(), "%*s %f %f %f %f", &v[0], &v[1], &v[2], &v[3]);
        auto next = [&](int wait) {
            sc.at++;
            sc.phase = 0;
            sc.wait = wait;
        };
        if (!strcmp(word, "wait")) {
            next(std::max(1, atoi(arg)));
        } else if (!strcmp(word, "page")) {
            if (!strcmp(arg, page_name()) && !scanning && !ask.open && page_frames > 20) next(10);
        } else if (!strcmp(word, "pad")) {
            static const struct {
                const char* name;
                ImGuiKey key;
            } keys[] = { { "up", ImGuiKey_GamepadDpadUp },     { "down", ImGuiKey_GamepadDpadDown },
                         { "left", ImGuiKey_GamepadDpadLeft }, { "right", ImGuiKey_GamepadDpadRight },
                         { "a", ImGuiKey_GamepadFaceDown },    { "b", ImGuiKey_GamepadFaceRight } };
            for (const auto& k : keys)
                if (!strcmp(arg, k.name)) {
                    io.AddKeyEvent(k.key, true);
                    sc.held = k.key;
                }
            next(0);
        } else if (!strcmp(word, "tap") && nv >= 2) {
            if (sc.phase == 0) {
                io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
                io.AddMousePosEvent(px(v[0]), px(v[1]));
                io.AddMouseButtonEvent(0, true);
                sc.phase = 1;
                sc.wait = 3;
            } else {
                io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
                io.AddMouseButtonEvent(0, false);
                next(10);
            }
        } else if (!strcmp(word, "retap")) {   /* as a touch screen reports a tap where the last one was: no position */
            io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
            if (sc.phase == 0) {
                io.AddMouseButtonEvent(0, true);
                sc.phase = 1;
                sc.wait = 3;
            } else {
                io.AddMouseButtonEvent(0, false);
                next(10);
            }
        } else if (!strcmp(word, "drag") && nv >= 4) {
            const int n = 14;
            io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
            if (sc.phase == 0) {
                io.AddMousePosEvent(px(v[0]), px(v[1]));
                io.AddMouseButtonEvent(0, true);
            } else if (sc.phase <= n) {
                const float k = (float)sc.phase / (float)n;
                io.AddMousePosEvent(px(v[0] + (v[2] - v[0]) * k), px(v[1] + (v[3] - v[1]) * k));
            } else {
                io.AddMouseButtonEvent(0, false);
                next(12);
                return;
            }
            sc.phase++;
        } else if (!strcmp(word, "grab")) {
            if (sc.grab.empty()) {
                next(0);
            } else if (sc.phase == 0) {
                remove((sc.grab + ".ppm").c_str());
                if (FILE* f = fopen((sc.grab + ".req").c_str(), "wb")) fclose(f);
                sc.phase = 1;
            } else if (FILE* f = fopen((sc.grab + ".ppm").c_str(), "rb")) {
                fclose(f);
                const std::string to = sc.grab + "_" + arg + ".ppm";
                remove(to.c_str());
                rename((sc.grab + ".ppm").c_str(), to.c_str());
                next(2);
            } else if (++sc.phase > 600) {
                next(0);   /* the platform gave no picture */
            }
        } else if (!strcmp(word, "quit")) {
            sc.quit = true;
            next(0);
        } else {
            fprintf(stderr, "[device setup] DOD3_DEVICE_SCRIPT: \"%s\" is not a step; left out\n", st.c_str());
            next(0);
        }
    }

    /* ================= the frame ================= */

    int frame()
    {
        const Page before = page;
        min_scale = device_density();
        if (const char* d = getenv("DOD3_DEVICE_DENSITY")) min_scale = (float)atof(d);
        touch_mouse = true;   /* a mouse stands in for a finger here: a tap presses, a drag scrolls */
        begin_frame();
        page_frames++;
        if (relist) {
            page_new = true;
            relist = false;
        }
        ImGuiIO& io = ImGui::GetIO();
        /* a pad and nothing to point with: the focus is drawn from the start,
         * and every page gives it to its first row or its main button */
        if (io.MouseSource == ImGuiMouseSource_TouchScreen && io.MouseDown[0]) finger_seen = true;
        const bool pad = (io.BackendFlags & ImGuiBackendFlags_HasGamepad) != 0;
        const bool no_pointer = always_focus || (pad && io.MousePos.x == -FLT_MAX && !finger_seen);
        if (no_pointer) ImGui::SetNavCursorVisible(true);
        nav_wanted = no_pointer || io.NavVisible;
        script_step();
        /* the measures: fewer design units on a small dense screen */
        const float Wd = W / s, Hd = (H - safe_t - safe_b) / s;
        compact = Hd < 560;
        M = Wd >= 1000 ? 56.0f : 28.0f;
        CW = std::min((edge_r(M) - edge_l(M)) / s, 900.0f);

        poll_scan();
        poll_pick();
        if (rescan_soon && !scanning) {
            rescan_soon = false;
            start_scan();
        }
        poll_art();
        if (job.collect()) {
            device_keep_awake(false);
            have = installed(base);
            if (job.ok) {
                /* what was chosen is installed: the next look at the list starts from what is installed now */
                game_pick.clear(), update_pick.clear();
                dlc_on.clear(), mod_on.clear();
                apply();
                if (!art) {   /* the installed game's own picture */
                    art = load_art(base);
                    own_art = art != nullptr;
                    art_at = now;
                }
                go(Page::Done);
            } else
                go(Page::Failed);
        }
        backdrop(art, art ? ease_out((float)(now - art_at) / 1.2f) : 0.0f, 1.0f);
        begin_window("##device");
        if (ask.open) {   /* the first start: the language */
            title();
            if (ask.draw(*this, false)) go(Page::Files);
            ImGui::End();
            toast_draw();
            return script.quit ? kQuit : kGoOn;
        }
        int result = kGoOn;
        switch (page) {
        case Page::Files: {
            /* where the files go: the one folder that is looked in, its path in full */
            header(tr("Game Files"),
                   folder.shown.empty()
                       ? (have.ready() ? tr("Drakengard 3 is installed. Add DLC here, or replace any of the game's files.")
                                       : tr("Put your own game files on this device, then point at them with the buttons "
                                            "below."))
                       : have.ready() ? tr("Drakengard 3 is installed. To add DLC, copy the packages to the install folder:")
                                      : tr("Copy your own game files to the install folder, then press Rescan:"),
                   folder.shown);
            const FilesState st = files_state(plan());
            page_files(st);
            result = foot_files(st);
            break;
        }
        case Page::Pick:
            header(pick_kind == SourceKind::Disc ? tr("Choose the Game") : tr("Choose the Update"),
                   tr("Several were found. Choose the one to install."));
            page_pick();
            break;
        case Page::Browse:
            header(tr("Look in Another Folder"), browse_sub());
            page_browse();
            break;
        case Page::Installing:
            header(tr("Installing"), tr("The game's files are copied beside the game; this takes a few minutes."));
            page_installing();
            break;
        case Page::Done:
            header(tr("Installed"), tr("From now on the game opens on its launcher: Play, and the mods, the DLC and the "
                                       "settings."));
            result = page_done();
            break;
        case Page::Failed:
            header(job.cancel ? tr("Cancelled") : tr("Installation Failed"),
                   job.cancel ? tr("Nothing more was installed.") : tr("Something went wrong while installing."));
            page_failed();
            break;
        }
        if (picking) cooldown = 2;   /* the platform's picker is in front: nothing here is pressed meanwhile */
        in_list = row_focused;
        row_focused = false;
        if (page == before) page_new = false;
        ImGui::End();
        toast_draw();
        if (script.quit) return kQuit;
        return result;
    }

    bool finger_seen = false;
    bool row_focused = false;   /* this frame: a row of the list has the focus */
};

}  // namespace

/* The pages on a window that is already open (the desktop setup's): made,
 * drawn a frame at a time, and let go of. */
struct DevicePages {
    Device d;
};

DevicePages* device_pages_open(const fs::path& base, const look::Fonts& fonts, ImTextureData* art)
{
    DevicePages* pg = new DevicePages;
    Device& d = pg->d;
    d.F = fonts;
    d.base = base;
    d.art = art;
    d.have = installed(base);
    d.keys = builtin_keys();
    if (!d.keys.complete()) {   /* the keys an install on this device was made with before */
        std::string err;
        std::error_code ec;
        if (fs::exists(keys_file(base), ec)) keys_load(keys_file(base), &d.keys, &err);
    }
    if (const char* e = getenv("DOD3_DEVICE_PAD")) d.always_focus = e[0] == '1';
    if (const char* g = getenv("DOD3_SETUP_GRAB")) d.script.grab = g;
    d.script.steps = env_list("DOD3_DEVICE_SCRIPT", ';');
    d.set_roots();
    d.start_scan();
    return pg;
}

int device_pages_frame(DevicePages* pg) { return pg->d.frame(); }

void device_pages_close(DevicePages* pg)
{
    Device& d = pg->d;
    d.progress.cancel = true;
    if (d.scanning) d.scan_job.wait();
    if (d.job.running()) {
        d.job.stop();   /* the window was closed mid-install: the install stops first */
        device_keep_awake(false);
    }
    if (d.art_loading) d.art_job.wait();
    look::Kit::touch_mouse = false;
    /* (a picture made here is the caller's to delete, after ui_shutdown: device_pages_art) */
}

ImTextureData* device_pages_art(DevicePages* pg) { return pg->d.own_art ? pg->d.art : nullptr; }

void device_pages_free(DevicePages* pg) { delete pg; }

void device_pages_from_wizard(DevicePages* pg) { pg->d.from_wizard = true; }

int run_device_setup(const fs::path& base)
{
    if (!ui_init("Drakengard 3 Recompiled Setup", 1280, 720, "", 17.0f)) return -1;
    look::style();
    look::Fonts fonts;
    look::load_fonts(fonts);
    ImTextureData* art = look::load_art(base);
    DevicePages* pg = device_pages_open(base, fonts, art);
    pg->d.ask.start(fs::path(dod3_settings_path_now()));
    int result = kQuit;
    while (ui_frame_begin()) {
        const int r = device_pages_frame(pg);
        ui_frame_end();
        if (r != kGoOn) {
            result = r;
            break;
        }
    }
    device_pages_close(pg);
    ImTextureData* made = device_pages_art(pg);
    ui_shutdown();   /* the backend lets go of the pictures' textures */
    delete art;
    if (made && made != art) delete made;
    device_pages_free(pg);
    return result == kPlay && installed(base).ready() ? kPlay : kQuit;
}

#ifdef PS3RECOMP_HOST_CONSOLE
/* A console has no other setup. */
int run_installer(const fs::path& base) { return run_device_setup(base); }
#endif

}  // namespace dod3setup
