/* What the launcher and the setup share besides their look (ui/setup_shared.h). */
#include "ui/setup_shared.h"
#include "install/source.h"
#include "lang.h"   /* TR_NOOP: shown through tr() */
#include "ui/ini.h"
#include "util.h"

#include <algorithm>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dod3setup {

void FileChecks::add(const std::vector<fs::path>& paths)
{
    for (const fs::path& p : paths)
        jobs.push_back({ p, std::async(std::launch::async, [p] {
                             Source s;
                             std::string err;
                             if (!identify(p, &s, &err)) s = Source();
                             return std::make_pair(s, err);
                         }) });
}

std::vector<FileChecks::Finished> FileChecks::take_finished()
{
    std::vector<Finished> out;
    for (size_t i = 0; i < jobs.size();) {
        if (jobs[i].fut.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            i++;
            continue;
        }
        auto [src, err] = jobs[i].fut.get();
        const fs::path& p = jobs[i].path;
        out.push_back({ src, err, source_name(p) });
        jobs.erase(jobs.begin() + (long)i);
    }
    return out;
}

void FileChecks::wait()
{
    for (Job& j : jobs) j.fut.wait();
}

void InstallJob::start(const fs::path& base, const Plan& plan)
{
    cancel = false;
    finished = false;
    done = 0;
    total = 1;
    {
        std::lock_guard<std::mutex> g(what_mu);
        step.clear();
    }
    started = std::chrono::steady_clock::now();
    thread = std::thread([this, base, plan] {
        std::string err;
        const bool r = install(
            base, plan,
            [this](uint64_t d, uint64_t t, const std::string& w) {
                done = d;
                total = t ? t : 1;
                std::lock_guard<std::mutex> g(what_mu);
                step = w;
                return !cancel.load();
            },
            &err);
        ok = r;
        error = err;
        finished = true;
    });
}

bool InstallJob::collect()
{
    if (!thread.joinable() || !finished) return false;
    thread.join();
    return true;
}

std::string InstallJob::what() const
{
    std::lock_guard<std::mutex> g(what_mu);
    return step;
}

double InstallJob::seconds() const
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
}

std::string InstallJob::rate() const
{
    using dod3::trf;
    const uint64_t d = done, t = total;
    if (seconds() <= 3 || d == 0 || d >= t) return std::string();
    const double per_s = d / seconds();
    const int left = (int)((t - d) / per_s);
    char speed[32], sec[8];
    snprintf(speed, sizeof speed, "%.0f", per_s / 1048576.0);
    if (left < 60)   /* (no "0 min") */
        return trf("  \xC2\xB7  {1} MB/s  \xC2\xB7  about {2} s left", speed, left);
    snprintf(sec, sizeof sec, "%02d", left % 60);
    return trf("  \xC2\xB7  {1} MB/s  \xC2\xB7  about {2} min {3} s left", speed, left / 60, sec);
}

void InstallJob::stop()
{
    if (!thread.joinable()) return;
    cancel = true;
    thread.join();
}

/* (the text is shown through tr(): ui/launcher.cpp, ui/wizard.cpp) */
const ModGroup kSpanish = { TR_NOOP("Spanish Translation"),
                            "Traducciones Vacuno \xC2\xB7 TraduSquare v1.1",
                            TR_NOOP("The whole game in Spanish: text, menus, the title screen and subtitled movies. "
                                    "Add the US release's downloads as they are: the two .pkg files and MOVIES.zip, "
                                    "and the DLC and voice packages if you have those."),
                            { { "ES-GAME", TR_NOOP("Story and mission text"), nullptr },
                              { "ES-DATA", TR_NOOP("Title screen and menus"), nullptr },
                              { "ES-MOVIES", TR_NOOP("Movies"), nullptr },
                              { "ES-DLC", TR_NOOP("DLC chapters"), TR_NOOP("with the DLC") },
                              { "ES-JPV", TR_NOOP("Japanese voices' movies"),
                                TR_NOOP("with the Japanese Voice Pack") } } };
const ModGroup kRussian = { TR_NOOP("Russian Translation"),
                            "Alliance \xC2\xB7 The Miracle",
                            TR_NOOP("The whole game in Russian: text, menus, title screen and DLC chapters. "
                                    "Add the translation's game, menu and DLC packages (.pkg) or archives (.zip) "
                                    "with Add Files."),
                            { { "RU-GAME", TR_NOOP("Story and mission text"), nullptr },
                              { "RU-DATA", TR_NOOP("Title screen and menus"), nullptr },
                              { "RU-DLC", TR_NOOP("DLC chapters"), TR_NOOP("with the DLC") } } };
const ModGroup kTurkish = { TR_NOOP("Turkish Translation"),
                            "AshesBeneath",
                            TR_NOOP("Add the Turkish game and DLC packages (.pkg) or archives (.zip) with Add Files. "
                                    "Unpack the outer archive first."),
                            { { "TR-GAME", TR_NOOP("Story, mission text and menus"), nullptr },
                              { "TR-DLC", TR_NOOP("DLC chapters"), TR_NOOP("with the DLC") } } };
const ModGroup kPortuguese = {
    TR_NOOP("Brazilian Portuguese Translation"),
    "Arekushi · Yokoverso PT-BR",
    TR_NOOP("Use Add Files to install the Brazilian Portuguese translation archive (.zip)."),
    { { "PT-GAME", TR_NOOP("Story, mission text and menus"), nullptr },
      { "PT-DLC", TR_NOOP("DLC chapters"), TR_NOOP("with the DLC") } }
};
const ModGroup kUkrainian = {
    TR_NOOP("Ukrainian Translation"),
    "Marengen",
    TR_NOOP("Use Add Files to install the Ukrainian translation of the game, menus and title screen (.pkg). "
            "The DLC chapters have a separate package."),
    { { "UK-GAME", TR_NOOP("Story, mission text and menus"), nullptr },
      { "UK-DLC", TR_NOOP("DLC chapters"), TR_NOOP("with the DLC") } }
};
const ModGroup kUndub = { TR_NOOP("DLC Undub"),
                          TR_NOOP("Canzah and Slow \xC2\xB7 prototype 0.707"),
                          TR_NOOP("Japanese voices for the six DLC chapters, retimed to match. Follows the game's own "
                                  "Voice setting (Change Outfits/Music > Voice). Add its folder, the one holding GAME "
                                  "and ISO, with Add Folder."),
                          { { "UNDUB", TR_NOOP("Japanese voices for the DLC chapters"), nullptr } } };

bool has_mod(const Status& have, std::string_view id)
{
    for (const auto& m : have.mods)
        if (m.first == id) return true;
    return false;
}

std::vector<std::string> installed_parts(const ModGroup& g, const Status& have)
{
    std::vector<std::string> ids;
    for (const ModPart& p : g.parts)
        if (has_mod(have, p.id)) ids.push_back(p.id);
    return ids;
}

bool known_mod(std::string_view id)
{
    for (const ModGroup* g : { &kSpanish, &kRussian, &kTurkish, &kPortuguese, &kUkrainian, &kUndub })
        for (const ModPart& p : g->parts)
            if (id == p.id) return true;
    return false;
}

std::string mod_source_line(const ModInfo& about)
{
    if (about.file.empty() || about.content_id.empty()) return about.file + about.content_id;
    return about.file + " \xC2\xB7 " + about.content_id;
}

void LanguagePage::start(const fs::path& ini_path)
{
    ini = ini_path;
    list.clear();
    open = false;
    const std::vector<dod3::Language> langs = dod3::languages();
    if (langs.empty() || getenv("DOD3_UI_LANGUAGE")) return;
    if (dod3::ini_read(ini).count("DOD3_UI_LANGUAGE")) return;
    list.push_back({ "en", "English" });
    list.insert(list.end(), langs.begin(), langs.end());
    const std::string now = dod3::language();   /* the system's, where there is a translation for it */
    sel = 0;
    for (size_t i = 0; i < list.size(); i++)
        if (list[i].code == now) sel = (int)i;
    open = true;
    focus = true;
    at = -1;
}

bool LanguagePage::draw(look::Kit& k, bool press)
{
    using namespace look;
    using dod3::tr;
    if (at < 0) at = k.now;
    ImVec2 body, size;
    k.panel_frame(tr("Language"), tr("Choose the launcher's language. You can change it later in Settings."),
                  ease_out((float)(k.now - at) / 0.3f), false, &body, &size);
    /* A short screen (a phone held sideways) has no room for a foot under
     * the list: Continue is at the head's right, and the rows are lower. */
    const bool compact = (k.H - k.safe_t - k.safe_b) / k.s < 560;
    const ImGuiIO& io = ImGui::GetIO();
    bool done = press;
    int pick = sel;
    ImGui::SetCursorScreenPos(body);
    ImGui::BeginChild("##languages", ImVec2(size.x, size.y - (compact ? 0 : k.px(64))), ImGuiChildFlags_NavFlattened,
                      ImGuiWindowFlags_NoBackground);
    Kit::drag_scroll();
    ImDrawList* dl = ImGui::GetWindowDrawList();   /* the list's own: what scrolls out of it is cut off */
    for (int i = 0; i < (int)list.size(); i++) {
        const std::string& name = list[(size_t)i].name;   /* each under its own name */
        const float w = ImGui::GetContentRegionAvail().x - k.px(4), h = k.px(compact ? 48 : 54);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool on = i == sel;
        ImGui::PushID(i);
        if (focus && on && io.NavVisible) ImGui::SetKeyboardFocusHere();
        const bool pressed = Kit::hit("##language", ImVec2(w, h));
        if (on) ImGui::SetItemDefaultFocus();   /* the keyboard or a pad starts from it */
        const bool hot = Kit::hot_item();
        if (k.cooldown == 0) {
            /* clicked or tapped (not a finger's drag that began here), or
             * reached with the keyboard or a pad: selected */
            const bool by_pointer = pressed && ImGui::IsMouseReleased(0);
            /* (a press of the pointer gives the row the focus too: that is not the keyboard's or a pad's) */
            const bool by_nav = ImGui::IsItemFocused() && io.NavVisible && !io.MouseDown[0] && !io.MouseReleased[0];
            if (by_pointer || by_nav) pick = i;
            if (pressed && !by_pointer) done = true; /* Enter, Space, a pad's confirm */
        }
        float& a = k.anim_of(ImGui::GetItemID());
        k.approach(a, hot || on ? 1.0f : 0.0f);
        ImGui::PopID();
        dl->AddRectFilled(p, p + ImVec2(w, h), IM_COL32(255, 255, 255, (int)(on ? 22 : 6 + 10 * a)), k.px(12));
        if (on) dl->AddRect(p, p + ImVec2(w, h), alpha(kAccentHi, 0.9f), k.px(12), 0, k.px(1.5f));
        const ImVec2 c(p.x + k.px(26), p.y + h / 2);
        if (on)
            k.dot(dl, c, kAccentHi);
        else
            k.ring(dl, c, kFaint);
        const ImVec2 ts = k.text_size(k.F.medium, 17, name.c_str());
        dl->AddText(k.F.medium, k.px(17), ImVec2(p.x + k.px(48), p.y + (h - ts.y) / 2),
                    on ? kText : alpha(kText, 0.72f), name.c_str());
        ImGui::Dummy(ImVec2(0, k.px(4)));
    }
    ImGui::EndChild();
    focus = false;
    if (pick != sel) {   /* the page in that language at once */
        sel = pick;
        dod3::set_language(list[(size_t)sel].code);
    }
    /* the foot: the way on (on a short screen, at the head's right) */
    dl = ImGui::GetWindowDrawList();
    const float y = compact ? body.y - k.px(84) : body.y + size.y - k.px(44), right = body.x + size.x;
    if (!compact) dl->AddLine(ImVec2(body.x, y - k.px(16)), ImVec2(right, y - k.px(16)), kLine);
    const char* go = tr("Continue");
    const float bw = std::max(k.px(136), k.button_width(go));
    ImGui::SetCursorScreenPos(ImVec2(right - bw, y));
    if (k.button(go, bw / k.s, ButtonKind::Main)) done = true;
    if (!io.NavVisible && k.cooldown == 0 && Kit::confirm_pressed()) done = true;
    if (!done) return false;
    const std::string code = list[(size_t)sel].code;
    dod3::set_language(code);
    dod3::ini_write(ini, { { "DOD3_UI_LANGUAGE", code.c_str() } });
    open = false;
    k.cooldown = 6;   /* the key that answered does not also press what is shown next */
    return true;
}

std::vector<std::string> env_list(const char* var, char sep)
{
    std::vector<std::string> out;
    const char* v = getenv(var);
    for (const char* s = v; s && *s;) {
        const char* e = strchr(s, sep);
        const std::string one = e ? std::string(s, e) : std::string(s);
        if (!one.empty()) out.push_back(one);
        if (!e) break;
        s = e + 1;
    }
    return out;
}

}  // namespace dod3setup
