/* What the launcher (src/ui/launcher.cpp) and the setup (src/ui/wizard.cpp)
 * share besides their look (ui/look.h): the files the player adds,
 * recognised on threads of their own; the install, run on one; the mods the
 * setup knows by name, as the player sees them; and a list read from the
 * environment, for the tests. */
#pragma once
#include "install/install.h"
#include "lang.h"
#include "ui/look.h"

#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace dod3setup {

/* run_launcher's and run_installer's results (ui/ui.h); kGoOn: neither yet;
 * kDevice: the setup's own, its first page asking for the device pages. */
enum Result { kGoOn = -1, kPlay = 0, kQuit = 1, kGameFiles = 2, kDevice = 3 };

/* Files being recognised (identify), each on a thread of its own. */
struct FileChecks {
    struct Finished {
        Source src;         /* not set if the file was not recognised */
        std::string err;    /* why not */
        std::string name;   /* the file's name, for the player */
    };
    void add(const std::vector<fs::path>& paths);
    std::vector<Finished> take_finished();   /* those finished since the last call */
    size_t pending() const { return jobs.size(); }
    void wait();                             /* until every one has finished: at the end */

    struct Job {
        fs::path path;
        std::future<std::pair<Source, std::string>> fut;
    };
    std::vector<Job> jobs;
};

/* An install (install/install.h) on a thread of its own, and how far it is. */
struct InstallJob {
    std::atomic<bool> cancel{ false };      /* asks it to stop; it then fails, undone */
    std::atomic<uint64_t> done{ 0 }, total{ 1 };   /* bytes; total is never 0 */
    bool ok = false;                        /* once collected */
    std::string error;

    ~InstallJob() { stop(); }
    void start(const fs::path& base, const Plan& plan);
    bool collect();          /* true once, the frame it has finished (joined) */
    bool running() const { return thread.joinable(); }
    std::string what() const;   /* the step it is on; "" before the first */
    double seconds() const;     /* since it started */
    std::string rate() const;   /* "  ·  <speed>  ·  about <time> left", "" in its first seconds */
    void stop();                /* cancelled and waited for: the window closed mid-install */

    std::thread thread;
    std::atomic<bool> finished{ false };
    mutable std::mutex what_mu;
    std::string step;
    std::chrono::steady_clock::time_point started;
};

/* The mods the setup knows by name, as the player sees them: each a group of
 * the parts install/install.h installs by id. */
struct ModPart {
    const char* id;
    const char* name;
    const char* needs;   /* what it is for, if not the base game */
};
struct ModGroup {
    const char* title;
    const char* by;
    const char* about;
    std::vector<ModPart> parts;
};
extern const ModGroup kSpanish, kRussian, kTurkish, kPortuguese, kUkrainian, kUndub;

bool has_mod(const Status& have, std::string_view id);
std::vector<std::string> installed_parts(const ModGroup& g, const Status& have);   /* the ids */
bool known_mod(std::string_view id);   /* a part of a translation or kUndub */

/* Where a mod package came from, for the line under its name: its file and
 * its content ID, whichever were kept ("" if neither). */
std::string mod_source_line(const ModInfo& about);

/* The device setup's pages (src/ui/device_setup.cpp) in a window that is
 * open already, the desktop setup's: opened with its fonts and its picture,
 * drawn a frame at a time (kGoOn; kPlay; kQuit for its Back), closed (its
 * threads waited for), and freed. A picture the pages made themselves (the
 * game's, read from the file found) is the caller's to delete, after
 * ui_shutdown. */
struct DevicePages;
DevicePages* device_pages_open(const fs::path& base, const look::Fonts& fonts, ImTextureData* art);
void device_pages_from_wizard(DevicePages* pages);   /* its first button is Back */
int device_pages_frame(DevicePages* pages);
void device_pages_close(DevicePages* pages);
ImTextureData* device_pages_art(DevicePages* pages);
void device_pages_free(DevicePages* pages);

/* The environment variable `var` split at `sep`, empty parts left out. */
std::vector<std::string> env_list(const char* var, char sep);

/* The first start's question: which language (lang.h). Asked once, by the
 * window that opens first -- the setup on a new install, the launcher after
 * an update -- while there is a translation to choose and nothing has chosen
 * yet (no DOD3_UI_LANGUAGE in dod3.ini or the environment). The page speaks
 * the language pointed at; the answer is written to dod3.ini, and the
 * launcher's Settings change it later. */
struct LanguagePage {
    bool open = false;
    void start(const fs::path& ini_path);   /* is it to be asked */
    /* The page, in place of the window's own (after its backdrop and title).
     * `press` answers with what is selected (tests). True once answered. */
    bool draw(look::Kit& k, bool press = false);

    fs::path ini;
    std::vector<dod3::Language> list;   /* English, then the translations */
    int sel = 0;
    bool focus = true;                  /* the first frame: the selected row takes the focus */
    double at = -1;                     /* when it opened: the panel comes in */
};

}  // namespace dod3setup
