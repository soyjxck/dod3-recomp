/* A console title with the game in it, as one file: the front end
 * (console_package.h). The C++ library alone. */
#include "console_package.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <system_error>

namespace dod3setup {

namespace {

std::string utf8(const fs::path& p)
{
    const auto u = p.generic_u8string();
    return std::string(u.begin(), u.end());
}

fs::path from_utf8(const std::string& s)
{
    return fs::path(std::u8string(s.begin(), s.end()));
}

std::string lower(std::string s)
{
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

/* Every regular file under `root`, as "<at>/<its path under root>". Links
 * are not followed. */
bool add_tree(const fs::path& root, const std::string& at, std::vector<PackageFile>* files, std::string* err)
{
    std::error_code ec;
    fs::recursive_directory_iterator it(root, fs::directory_options::none, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (!it->is_regular_file(e2) || it->is_symlink(e2)) continue;
        const std::string rel = utf8(it->path().lexically_relative(root));
        files->push_back({ at.empty() ? rel : at + "/" + rel, it->path(), (uint64_t)it->file_size(e2) });
    }
    if (ec) {
        *err = "cannot read the folder " + utf8(root) + ": " + ec.message();
        return false;
    }
    return true;
}

std::string quoted(const std::string& a)
{
#ifdef _WIN32
    if (!a.empty() && a.find_first_of(" \t\"&|<>^()%") == std::string::npos) return a;
    std::string q = "\"";
    for (const char c : a) {
        if (c == '"') q += '\\';
        q += c;
    }
    return q + "\"";
#else
    std::string q = "'";
    for (const char c : a) {
        if (c == '\'') q += "'\\''";
        else q += c;
    }
    return q + "'";
#endif
}

int shell(const std::string& line)
{
#ifdef _WIN32
    /* (the whole line in quotes of its own: cmd /c takes those off and leaves the rest as it is) */
    const fs::path wide = from_utf8("\"" + line + "\"");
    return _wsystem(wide.c_str());
#else
    return std::system(line.c_str());
#endif
}

/* How many regular files there are under `dir`, links not followed; stops
 * counting past `enough`. */
uint64_t files_under(const fs::path& dir, uint64_t enough)
{
    std::error_code ec;
    uint64_t n = 0;
    fs::recursive_directory_iterator it(dir, fs::directory_options::none, ec), end;
    for (; !ec && it != end && n <= enough; it.increment(ec)) {
        std::error_code e2;
        if (it->is_symlink(e2)) return enough + 1;   /* a folder with links in it is not linked whole */
        if (it->is_regular_file(e2)) n++;
        else if (!it->is_directory(e2)) return enough + 1;
    }
    return ec ? enough + 1 : n;
}

#ifdef _WIN32
std::string backslashed(const fs::path& p)
{
    std::string s = utf8(p.lexically_normal());
    for (char& c : s)
        if (c == '/') c = '\\';
    return s;
}
#endif

bool link_folder(const fs::path& target, const fs::path& link)
{
    std::error_code ec;
#ifdef _WIN32
    /* a junction: any user may make one, and tools read through it as a folder */
    const std::string line =
        "mklink /J " + quoted(backslashed(link)) + " " + quoted(backslashed(fs::absolute(target, ec))) + " >nul";
    return shell(line) == 0 && fs::is_directory(link, ec);
#else
    fs::create_directory_symlink(fs::absolute(target, ec), link, ec);
    return !ec && fs::is_directory(link, ec);
#endif
}

}  // namespace

bool console_title_files(const fs::path& title_dir, const fs::path& game_base, bool dlc, std::vector<PackageFile>* files,
                         std::string* err)
{
    std::error_code ec;
    files->clear();
    if (!fs::is_regular_file(title_dir / "eboot.bin", ec)) {
        *err = utf8(title_dir) + " is not a console title's folder (no eboot.bin in it)";
        return false;
    }
    const fs::path disc = game_base / "game" / "disc";
    if (!fs::is_regular_file(disc / "PS3_GAME" / "PARAM.SFO", ec) || !fs::is_directory(game_base / "elf", ec)) {
        *err = utf8(game_base) +
               " does not hold the installed game (game/disc/PS3_GAME and elf, as the setup on a computer makes them)";
        return false;
    }
    if (!add_tree(title_dir, "", files, err)) return false;
    if (!add_tree(disc / "PS3_GAME", "game/disc/PS3_GAME", files, err)) return false;
    if (fs::is_regular_file(disc / "PS3_DISC.SFB", ec))
        files->push_back({ "game/disc/PS3_DISC.SFB", disc / "PS3_DISC.SFB", (uint64_t)fs::file_size(disc / "PS3_DISC.SFB", ec) });
    if (fs::is_directory(disc / "game" / "BLES00000", ec) &&
        !add_tree(disc / "game" / "BLES00000", "game/disc/game/BLES00000", files, err))
        return false;
    if (dlc && fs::is_directory(disc / "game" / "NPUB31251", ec) &&
        !add_tree(disc / "game" / "NPUB31251", "game/disc/game/NPUB31251", files, err))
        return false;
    if (!add_tree(game_base / "elf", "elf", files, err)) return false;
    std::sort(files->begin(), files->end(), [](const PackageFile& a, const PackageFile& b) { return a.path < b.path; });
    for (size_t i = 1; i < files->size(); i++)
        if (lower((*files)[i].path) == lower((*files)[i - 1].path)) {
            *err = "two files would be " + (*files)[i].path + " in the title";
            return false;
        }
    return true;
}

bool package_stage(const std::vector<PackageFile>& files, const fs::path& dir, std::vector<fs::path>* links,
                   std::string* err)
{
    std::error_code ec;
    links->clear();
    if (fs::exists(dir, ec) && !fs::is_empty(dir, ec)) {
        *err = "the staging folder " + utf8(dir) + " is not empty: remove it (it may hold links: remove those, not what they lead to)";
        return false;
    }
    fs::create_directories(dir, ec);

    /* For every folder of the title: the folder on this computer its files
     * would be in if the folder were that one whole, and how many it has. */
    struct Folder {
        fs::path source;
        bool same = true;
        uint64_t count = 0;
    };
    std::map<std::string, Folder> folders;
    for (const PackageFile& f : files) {
        const std::string have = utf8(f.source);
        for (size_t slash = f.path.rfind('/'); slash != std::string::npos && slash > 0; slash = f.path.rfind('/', slash - 1)) {
            Folder& folder = folders[f.path.substr(0, slash)];
            /* the part of the path below this folder is the same on both sides */
            const std::string below = f.path.substr(slash + 1);
            if (have.size() <= below.size() + 1 || lower(have.substr(have.size() - below.size())) != lower(below) ||
                have[have.size() - below.size() - 1] != '/')
                folder.same = false;
            else {
                const fs::path here = from_utf8(have.substr(0, have.size() - below.size() - 1));
                if (folder.count == 0) folder.source = here;
                else if (lower(utf8(folder.source)) != lower(utf8(here))) folder.same = false;
            }
            folder.count++;
        }
    }
    /* True if a folder above `path` (a file's or a folder's) is a link. */
    std::set<std::string> linked;
    const auto under_a_link = [&linked](const std::string& path) {
        for (size_t slash = path.rfind('/'); slash != std::string::npos && slash > 0; slash = path.rfind('/', slash - 1))
            if (linked.count(path.substr(0, slash))) return true;
        return false;
    };
    /* The outermost folders that are one folder of this computer, whole: links. */
    for (const auto& [path, folder] : folders) {   /* sorted: a folder before what is in it */
        if (under_a_link(path) || !folder.same || folder.count == 0) continue;
        if (files_under(folder.source, folder.count) != folder.count) continue;
        const fs::path link = dir / from_utf8(path);
        fs::create_directories(link.parent_path(), ec);
        if (!link_folder(folder.source, link)) {
            *err = "could not link " + utf8(link) + " to " + utf8(folder.source);
            return false;
        }
        links->push_back(link);
        linked.insert(path);
    }
    /* What is left is copied. */
    for (const PackageFile& f : files) {
        if (under_a_link(f.path)) continue;
        const fs::path to = dir / from_utf8(f.path);
        fs::create_directories(to.parent_path(), ec);
        fs::copy_file(f.source, to, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            *err = "could not copy " + utf8(f.source) + " to the staging folder: " + ec.message();
            return false;
        }
    }
    return true;
}

bool package_unstage(const fs::path& dir, const std::vector<fs::path>& links, std::string* err)
{
    std::error_code ec;
    /* the links first, each by itself: a link is removed, never followed */
    for (const fs::path& link : links) {
        fs::remove(link, ec);
        if (fs::exists(fs::symlink_status(link, ec))) {
            *err = "the link " + utf8(link) + " could not be removed; the staging folder is left as it is";
            return false;
        }
    }
    /* nothing that leads elsewhere may be left before the tree goes */
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::none, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_symlink(e2) || (!it->is_regular_file(e2) && !it->is_directory(e2))) {
            *err = "the staging folder still holds a link (" + utf8(it->path()) + "); it is left as it is";
            return false;
        }
    }
    fs::remove_all(dir, ec);
    return true;
}

bool package_run(const std::vector<std::string>& command, std::string* err)
{
    std::string line;
    for (const std::string& a : command) line += (line.empty() ? "" : " ") + quoted(a);
    fflush(stdout);
    fflush(stderr);
    const int status = shell(line);
    if (status != 0) {
        *err = "the command failed (status " + std::to_string(status) + "): " + line;
        return false;
    }
    return true;
}

const std::vector<PackageTarget>& package_targets()
{
    static const std::vector<PackageTarget> targets = {
        { "ps5", ".ffpkg", "PlayStation 5: an image of the title's folder (UFS2), mounted by the console's loader",
          ps5_title_identity, package_write_ps5_image, package_verify_ps5_image },
    };
    return targets;
}

int console_package_cli(int argc, char** argv)
{
    const auto usage = [] {
        fprintf(stderr,
                "usage: dod3_console_package <target> --title <folder> --game <folder> --out <file or folder>\n"
                "                            [--no-dlc] [--work <folder>] [--no-verify] [--list] [--check <file>]\n"
                "  --title   the folder a console build of the port made (eboot.bin, sce_sys, ...)\n"
                "  --game    the folder the setup on a computer filled (the one holding game and elf)\n"
                "  --out     the file to write, or a folder to write <TITLE ID><extension> in\n"
                "  --no-dlc  leave the DLC out\n"
                "  --work    a folder for the staging tree (default: beside the output)\n"
                "  --list    say what would go in, and write nothing\n"
                "  --check   read an output written before back against the title and the game, and write nothing\n"
                "targets:\n");
        for (const PackageTarget& t : package_targets()) fprintf(stderr, "  %-6s %s (%s)\n", t.name, t.what, t.extension);
        return 2;
    };
    if (argc < 2) return usage();
    const PackageTarget* target = nullptr;
    for (const PackageTarget& t : package_targets())
        if (!strcmp(t.name, argv[1])) target = &t;
    if (!target) return usage();
    fs::path title_dir, game, out, work, check;
    bool dlc = true, verify = true, list = false;
    for (int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        const auto value = [&]() -> fs::path { return i + 1 < argc ? from_utf8(argv[++i]) : fs::path(); };
        if (a == "--title") title_dir = value();
        else if (a == "--game") game = value();
        else if (a == "--out") out = value();
        else if (a == "--work") work = value();
        else if (a == "--no-dlc") dlc = false;
        else if (a == "--no-verify") verify = false;
        else if (a == "--list") list = true;
        else if (a == "--check") check = value();
        else return usage();
    }
    if (title_dir.empty() || game.empty() || (out.empty() && !list && check.empty())) return usage();

    std::string err;
    std::vector<PackageFile> files;
    if (!console_title_files(title_dir, game, dlc, &files, &err)) {
        fprintf(stderr, "dod3_console_package: %s\n", err.c_str());
        return 1;
    }
    PackageTitle title;
    if (!target->identity(title_dir, &title)) {
        fprintf(stderr, "dod3_console_package: %s does not say what title it is (the console's description of it in sce_sys)\n",
                utf8(title_dir).c_str());
        return 1;
    }
    uint64_t total = 0, game_bytes = 0;
    for (const PackageFile& f : files) {
        total += f.size;
        if (f.path.rfind("game/", 0) == 0 || f.path.rfind("elf/", 0) == 0) game_bytes += f.size;
    }
    printf("%s \"%s\" %s: %zu files, %.2f GB (the game %.2f GB, the title %.0f MB)\n", title.id.c_str(), title.name.c_str(),
           title.version.c_str(), files.size(), total / 1e9, game_bytes / 1e9, (total - game_bytes) / 1e6);
    if (list) {
        std::map<std::string, std::pair<uint64_t, uint64_t>> top;   /* by the first four folders of the path */
        for (const PackageFile& f : files) {
            size_t cut = std::string::npos, at = 0;
            for (int depth = 0; depth < 4; depth++) {
                const size_t slash = f.path.find('/', at);
                if (slash == std::string::npos) break;
                cut = slash;
                at = slash + 1;
            }
            auto& t = top[cut == std::string::npos ? std::string("(the title's own folder)") : f.path.substr(0, cut)];
            t.first++;
            t.second += f.size;
        }
        for (const auto& [name, t] : top) printf("  %10.1f MB  %6llu files  %s\n", t.second / 1e6, (unsigned long long)t.first, name.c_str());
        return 0;
    }
    std::error_code ec;
    if (fs::is_directory(out, ec)) out /= title.id + target->extension;
    title.work = work.empty() ? out.parent_path() / (title.id + ".work") : work;

    using clock = std::chrono::steady_clock;
    const auto t0 = clock::now();
    auto last = t0;
    const PackageProgress progress = [&](uint64_t done, uint64_t all, const std::string& what) {
        const auto now = clock::now();
        if (now - last >= std::chrono::seconds(10) || done == all) {
            last = now;
            printf("  %s: %.1f of %.1f GB, %.0f s\n", what.c_str(), done / 1e9, all / 1e9,
                   std::chrono::duration<double>(now - t0).count());
            fflush(stdout);
        }
        return true;
    };
    if (!check.empty()) {
        out = check;
    } else {
        if (!target->write(files, title, out, progress, &err)) {
            fprintf(stderr, "dod3_console_package: %s\n", err.c_str());
            return 1;
        }
        const double wrote_s = std::chrono::duration<double>(clock::now() - t0).count();
        printf("%s: %.2f GB, written in %.0f s\n", utf8(out).c_str(), fs::file_size(out, ec) / 1e9, wrote_s);
    }
    if ((verify || !check.empty()) && target->verify) {
        const auto v0 = clock::now();
        if (!target->verify(files, title, out, progress, &err)) {
            fprintf(stderr, "dod3_console_package: %s does not read back as its sources: %s\n", utf8(out).c_str(), err.c_str());
            return 1;
        }
        printf("read back: every file is in it with the bytes of its source, and nothing else is (%.0f s)\n",
               std::chrono::duration<double>(clock::now() - v0).count());
    } else if (!check.empty()) {
        fprintf(stderr, "dod3_console_package: the target %s has no read-back\n", target->name);
        return 1;
    }
    return 0;
}

}  // namespace dod3setup
