/*
 * The installer's and the launcher's window on Linux (src/ui/ui.h): an SDL3
 * window drawn with SDL_Renderer, Dear ImGui's SDL3 and SDL_Renderer3
 * backends, and the desktop's own file pickers. The pages (src/ui/wizard.cpp,
 * src/ui/launcher.cpp) draw; this file only gives them frames.
 *
 *   - The window is fixed-size and centred, as on Windows and the Mac: the
 *     size asked for, made smaller (its shape kept) on a screen without room
 *     for it -- the Steam Deck's 1280x800 among them. The pages lay
 *     themselves out from the window's height (ui/look.h), so the style
 *     needs no scaling here. DOD3_UI_SCALE=<k> makes it k times the size.
 *   - Pads reach ImGui through SDL's gamepads (the Deck's own controls, as
 *     Steam Input presents them, included); a touch screen through the mouse
 *     events SDL makes of a touch (its default), which ImGui takes as touch.
 *   - The pickers are kdialog or zenity, whichever the desktop has (KDE
 *     first on KDE, the Deck's desktop), run as a child while the window
 *     keeps answering its events. With neither, Add Files says so in the log
 *     and the command line installs instead (dod3 --install ...).
 *
 * DOD3_SETUP_GRAB=<prefix>: while <prefix>.req exists, the next frame is
 * written to <prefix>.ppm and the request removed (as on the Mac).
 */
#include "ui/ui.h"
#ifdef __ANDROID__
#include "install/device.h"
#endif

#include "imgui.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"

#include <SDL3/SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <algorithm>
#include <string>
#include <vector>

extern char** environ;

namespace dod3setup {
namespace {

struct Ui {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    bool live = false, closed = false;
};
Ui s_ui;

/* DOD3_SETUP_GRAB: the frame's pixels as a PPM, read back before the present. */
void grab_if_asked()
{
    static const char* prefix = getenv("DOD3_SETUP_GRAB");
    if (!prefix || !*prefix) return;
    const std::string req = std::string(prefix) + ".req", out = std::string(prefix) + ".ppm";
    struct stat st;
    if (stat(req.c_str(), &st) != 0) return;
    unlink(req.c_str());
    /* SDL 3 hands the pixels back as a surface, in the renderer's own format */
    SDL_Surface* shot = SDL_RenderReadPixels(s_ui.renderer, nullptr);
    if (!shot) return;
    SDL_Surface* rgb = SDL_ConvertSurface(shot, SDL_PIXELFORMAT_RGB24);
    SDL_DestroySurface(shot);
    if (!rgb) return;
    FILE* f = rgb->w > 0 && rgb->h > 0 ? fopen((out + ".tmp").c_str(), "wb") : nullptr;
    if (!f) {
        SDL_DestroySurface(rgb);
        return;
    }
    fprintf(f, "P6\n%d %d\n255\n", rgb->w, rgb->h);
    for (int y = 0; y < rgb->h; y++)   /* a row may be longer than its pixels */
        fwrite((const uint8_t*)rgb->pixels + (size_t)y * rgb->pitch, 1, (size_t)rgb->w * 3, f);
    fclose(f);
    SDL_DestroySurface(rgb);
    rename((out + ".tmp").c_str(), out.c_str());
}

/* After a picker: ImGui saw the button go down on the window, not up. */
void after_picker()
{
    ImGuiIO& io = ImGui::GetIO();
    for (int b = 0; b < ImGuiMouseButton_COUNT; b++) io.AddMouseButtonEvent(b, false);
    io.ClearInputKeys();
    if (s_ui.window) SDL_RaiseWindow(s_ui.window);
}

bool on_path(const char* exe)
{
    const char* path = getenv("PATH");
    if (!path || !*path) path = "/usr/local/bin:/usr/bin:/bin";
    std::string p(path);
    size_t i = 0;
    while (i <= p.size()) {
        size_t j = p.find(':', i);
        if (j == std::string::npos) j = p.size();
        const std::string dir = p.substr(i, j - i);
        i = j + 1;
        if (dir.empty()) continue;
        if (access((dir + "/" + exe).c_str(), X_OK) == 0) return true;
    }
    return false;
}

/* The picker the desktop has: kdialog on KDE, else zenity, else kdialog;
 * empty with neither. */
std::string picker()
{
    const char* de = getenv("XDG_CURRENT_DESKTOP");
    const bool kde = de && strstr(de, "KDE");
    const bool has_k = on_path("kdialog"), has_z = on_path("zenity");
    if (kde && has_k) return "kdialog";
    if (has_z) return "zenity";
    if (has_k) return "kdialog";
    return {};
}

/* Run `args` (args[0] on PATH) and return what it wrote to stdout, the
 * window's events answered meanwhile (the desktop would call a window that
 * stops answering frozen). False if it could not start or was cancelled. */
bool run_capture(const std::vector<std::string>& args, std::string* out)
{
    int fds[2];
    if (pipe(fds) != 0) return false;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fds[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&fa, fds[0]);
    posix_spawn_file_actions_addclose(&fa, fds[1]);
    std::vector<char*> argv;
    for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    pid_t pid = 0;
    const int rc = posix_spawnp(&pid, argv[0], &fa, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    close(fds[1]);
    if (rc != 0) {
        close(fds[0]);
        fprintf(stderr, "[setup] could not run %s: %s\n", argv[0], strerror(rc));
        return false;
    }
    out->clear();
    char buf[4096];
    for (;;) {
        struct pollfd p = { fds[0], POLLIN, 0 };
        const int r = poll(&p, 1, 30);
        if (r > 0) {
            const ssize_t n = read(fds[0], buf, sizeof buf);
            if (n > 0) {
                out->append(buf, (size_t)n);
                continue;
            }
            if (n == 0 || (n < 0 && errno != EINTR)) break;
        }
        /* keep the window answering; what it is sent meanwhile is not the pages' */
        SDL_PumpEvents();
        SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    }
    close(fds[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

std::vector<std::string> lines(const std::string& s)
{
    std::vector<std::string> v;
    size_t i = 0;
    while (i < s.size()) {
        size_t j = s.find('\n', i);
        if (j == std::string::npos) j = s.size();
        std::string l = s.substr(i, j - i);
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (!l.empty()) v.push_back(l);
        i = j + 1;
    }
    return v;
}

/* {description, "*.pkg;*.iso"} -> the patterns, space-separated */
std::string patterns(const std::string& win)
{
    std::string out;
    size_t i = 0;
    while (i <= win.size()) {
        size_t j = win.find(';', i);
        if (j == std::string::npos) j = win.size();
        std::string e = win.substr(i, j - i);
        i = j + 1;
        while (!e.empty() && e.front() == ' ') e.erase(0, 1);
        if (e.empty()) continue;
        if (e == "*.*") e = "*";
        if (!out.empty()) out += ' ';
        out += e;
        /* the desktop's pickers match case as written: the upper case too */
        std::string up = e;
        for (char& c : up) c = (char)toupper((unsigned char)c);
        if (up != e) out += ' ' + up;
    }
    return out;
}

std::string start_dir()
{
    const char* home = getenv("HOME");
    return home && *home ? std::string(home) : std::string("/");
}

}  // namespace

bool ui_init(const char* title, int width, int height, const std::string& font_path, float font_px)
{
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");   /* a setup page is no reason to keep the screen on */
    /* (true is success in SDL 3) */
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS)) {
        fprintf(stderr, "[setup] SDL: %s\n", SDL_GetError());
        return false;
    }
    /* the size asked for, made smaller (its shape kept) where the screen has
     * no room for it: at most 94% of the usable area's width and 90% of its
     * height, as on Windows and the Mac */
    float k = 1.0f;
    if (const char* e = getenv("DOD3_UI_SCALE"))
        if (atof(e) >= 0.5 && atof(e) <= 4.0) k = (float)atof(e);
    SDL_Rect usable;
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();   /* 0: none */
    if (display && SDL_GetDisplayUsableBounds(display, &usable) && usable.w > 0 && usable.h > 0) {
        const float room_w = usable.w * 0.94f, room_h = usable.h * 0.90f;
        if (width * k > room_w || height * k > room_h) k = std::min(room_w / width, room_h / height);
    }
    /* centred, in the display's own pixels where it has more than the
     * window's size says (SDL 3 leaves the place to the desktop unless told) */
    if (const SDL_PropertiesID props = SDL_CreateProperties()) {
        SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title ? title : "");
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED);
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED);
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, (int)(width * k));
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, (int)(height * k));
        Sint64 flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
#ifdef __ANDROID__
        flags |= SDL_WINDOW_FULLSCREEN;   /* the system's bars hidden, as the game's; the pages keep to the safe area */
#endif
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, flags);
        s_ui.window = SDL_CreateWindowWithProperties(props);
        SDL_DestroyProperties(props);
    }
    if (!s_ui.window) {
        fprintf(stderr, "[setup] SDL_CreateWindow: %s\n", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS);
        return false;
    }
    /* SDL's choice of renderer: a graphics API's first, its software one last */
    s_ui.renderer = SDL_CreateRenderer(s_ui.window, nullptr);
    if (!s_ui.renderer) {
        fprintf(stderr, "[setup] SDL_CreateRenderer: %s\n", SDL_GetError());
        SDL_DestroyWindow(s_ui.window);
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS);
        s_ui = Ui{};
        return false;
    }
    /* v-synced presents are the frame pacing (SDL keeps the pace itself for
     * a renderer that cannot wait for the display) */
    if (!SDL_SetRenderVSync(s_ui.renderer, 1)) fprintf(stderr, "[setup] no v-sync: %s\n", SDL_GetError());
    {
        const char* name = SDL_GetRendererName(s_ui.renderer);
        const int v = SDL_GetVersion();
        fprintf(stderr, "[setup] window %dx%d, renderer %s, SDL %d.%d.%d (%s)\n", (int)(width * k), (int)(height * k),
                name ? name : "?", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v),
                SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?");
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;   /* no imgui.ini in the data folder */
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    if (!ImGui_ImplSDL3_InitForSDLRenderer(s_ui.window, s_ui.renderer)) {
        ImGui::DestroyContext();
        SDL_DestroyRenderer(s_ui.renderer);
        SDL_DestroyWindow(s_ui.window);
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS);
        s_ui = Ui{};
        return false;
    }
    if (!ImGui_ImplSDLRenderer3_Init(s_ui.renderer)) {
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        SDL_DestroyRenderer(s_ui.renderer);
        SDL_DestroyWindow(s_ui.window);
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS);
        s_ui = Ui{};
        return false;
    }
    if (!font_path.empty() && !io.Fonts->AddFontFromFileTTF(font_path.c_str(), font_px))
        fprintf(stderr, "[setup] could not load the font %s\n", font_path.c_str());
    if (io.Fonts->Fonts.empty()) io.Fonts->AddFontDefault();
    ImGui::GetStyle().FontSizeBase = font_px;
    s_ui.live = true;
    s_ui.closed = false;
    return true;
}

/* Bind the same physical SDL positions that kbm.cpp polls. Keep layout
 * keycodes intact for text entry and normal ImGui shortcuts. */
static char captured_key[2];
const char* ui_physical_binding() { return captured_key[0] ? captured_key : nullptr; }

bool ui_frame_begin()
{
    captured_key[0] = 0;
    for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                const auto sc = e.key.scancode;
                if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z)
                    captured_key[0] = char('A' + (sc - SDL_SCANCODE_A));
                else if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_0)
                    captured_key[0] = sc == SDL_SCANCODE_0 ? '0' : char('1' + (sc - SDL_SCANCODE_1));
            }
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT) s_ui.closed = true;
            if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == SDL_GetWindowID(s_ui.window))
                s_ui.closed = true;
        }
        if (!s_ui.live || s_ui.closed) return false;
        /* minimised: wait rather than spin */
        if (SDL_GetWindowFlags(s_ui.window) & SDL_WINDOW_MINIMIZED) {
            SDL_WaitEventTimeout(nullptr, 50);
            continue;
        }
        break;
    }
    /* the window's safe area (ui/ui.h): on a phone, clear of the camera
     * cutout; on a desktop the whole window. In the window's own units,
     * which are ImGui's here. */
    {
        SDL_Rect safe;
        int w = 0, h = 0;
        if (SDL_GetWindowSafeArea(s_ui.window, &safe) && SDL_GetWindowSize(s_ui.window, &w, &h))
            ui_set_safe_insets((float)safe.x, (float)safe.y, (float)(w - safe.x - safe.w), (float)(h - safe.y - safe.h));
    }
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    return true;
}

void ui_frame_end()
{
    ImGui::Render();
    ImGuiIO& io = ImGui::GetIO();
    SDL_SetRenderScale(s_ui.renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
    SDL_SetRenderDrawColor(s_ui.renderer, 0, 0, 0, 255);
    SDL_RenderClear(s_ui.renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), s_ui.renderer);
    grab_if_asked();
    SDL_RenderPresent(s_ui.renderer);   /* v-synced (ui_init): the frame pacing */
}

void ui_shutdown()
{
    if (!s_ui.live) return;
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(s_ui.renderer);
    SDL_DestroyWindow(s_ui.window);
    SDL_PumpEvents();   /* the window goes now, not when the game's window is made */
    SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS);
    s_ui = Ui{};
}

std::vector<std::filesystem::path> ui_pick_files(const char* title,
                                                 const std::vector<std::pair<std::string, std::string>>& filters)
{
    std::vector<std::filesystem::path> out;
#ifdef __ANDROID__
    /* The system's document picker, which is Dod3Activity's: it opens as
     * another activity and answers on the Java UI thread. This one waits for
     * it, keeping Android's events moving; the launcher's frame is not drawn
     * while it is up. */
    (void)title;
    (void)filters;
    if (!dod3setup::device_pick_start(dod3setup::DevicePick::Files)) return out;
    for (;;) {
        SDL_PumpEvents();
        const dod3setup::PickState st = dod3setup::device_pick_poll(&out);
        if (st == dod3setup::PickState::Done) return out;
        if (st == dod3setup::PickState::Cancelled) return {};
        SDL_Delay(16);
    }
#else
    const std::string tool = picker();
    if (tool.empty()) {
        fprintf(stderr, "[setup] no file picker (kdialog or zenity) on this system; install from a terminal: "
                        "dod3 --install <files...>\n");
        return out;
    }
    std::vector<std::string> args;
    if (tool == "kdialog") {
        /* kdialog --getopenfilename <dir> "<patterns>|<name>\n..." */
        std::string f;
        for (const auto& [name, pats] : filters) {
            if (!f.empty()) f += '\n';
            f += patterns(pats) + "|" + name;
        }
        args = { "kdialog", "--title", title ? title : "", "--getopenfilename", start_dir(), f,
                 "--multiple", "--separate-output" };
    } else {
        args = { "zenity", "--file-selection", "--multiple", "--separator=\n", std::string("--title=") + (title ? title : "") };
        for (const auto& [name, pats] : filters) args.push_back("--file-filter=" + name + " | " + patterns(pats));
    }
    std::string text;
    if (run_capture(args, &text))
        for (const std::string& l : lines(text)) out.emplace_back(l);
    if (s_ui.live) after_picker();
    return out;
#endif
}

std::filesystem::path ui_pick_folder(const char* title)
{
    std::filesystem::path out;
    const std::string tool = picker();
    if (tool.empty()) {
        fprintf(stderr, "[setup] no folder picker (kdialog or zenity) on this system\n");
        return out;
    }
    std::vector<std::string> args;
    if (tool == "kdialog")
        args = { "kdialog", "--title", title ? title : "", "--getexistingdirectory", start_dir() };
    else
        args = { "zenity", "--file-selection", "--directory", std::string("--title=") + (title ? title : "") };
    std::string text;
    if (run_capture(args, &text)) {
        const std::vector<std::string> v = lines(text);
        if (!v.empty()) out = v.front();
    }
    if (s_ui.live) after_picker();
    return out;
}

}  // namespace dod3setup
