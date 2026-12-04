/* A console title with the game in it, as one file.
 *
 * A console build of the port is a title folder (its executable, the
 * console's own descriptions of it, the settings and shader the port ships)
 * that reads the game from a content folder beside it
 * (src/os/console/setup_console.cpp). A computer's setup has the game
 * installed as a folder; this turns the two into the one file a console
 * takes: an image a loader mounts, or a package the console installs.
 *
 * It is a front end and one function a target:
 *
 *   console_title_files   what goes into the title, as a list: for each file
 *                         its path inside the title and the file on this
 *                         computer it is made from. Nothing is copied.
 *   package_stage         for a target whose tool takes a folder: the list
 *                         as a tree of links (whole folders of the game
 *                         linked, the title's few files copied).
 *   <t>_title_identity    what the title in a folder is called (each console
 *                         describes a title in a file of its own kind).
 *   package_write_<t>     writes the output from the list.
 *   package_verify_<t>    reads an output back against the list.
 *   package_targets       the table of those, by name.
 *   console_package_cli   the command line (src/install/console_package_main.cpp
 *                         is a program of it; docs/CONSOLES.md).
 *
 * The files here use the C++ library alone, so that the setup's pages can
 * call them and a program of their own can be built from them.
 *
 * Targets: "ps5" is an image of the title folder as a UFS2 file system
 * (.ffpkg), which a PlayStation 5's loader mounts as the title's /app0
 * (src/install/package_ps5.cpp says what writes it and how it is read back).
 * "ps5-folder" is the same files as a plain folder, PPSA93100, which is
 * copied to /data/homebrew/ on the console (package_write_folder, below).
 * "ps4" is a package of the title with the game packed in
 * (src/install/package_ps4.cpp); "ps4-folder" is the game alone as a folder,
 * dod3, copied once to /data/ on the console, beside a package of the port
 * alone (tools/package_ps4.sh), which then finds the game there. */
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace dod3setup {

namespace fs = std::filesystem;

/* One file of a title. */
struct PackageFile {
    std::string path;    /* inside the title: '/' between folders, none at the start ("game/disc/PS3_GAME/PARAM.SFO") */
    fs::path source;     /* the file on this computer; read when the output is written */
    uint64_t size = 0;   /* its size when it was listed */
};

/* What the title is, and somewhere to work. */
struct PackageTitle {
    std::string id;        /* "PPSA93100" */
    std::string name;      /* "Drakengard 3 Recompiled" */
    std::string version;   /* "01.000.000" */
    fs::path work;         /* a folder a target may fill and empties again (a staging tree); beside the output if empty */
};

/* Called as the output grows; false stops the work (the output is then removed). */
using PackageProgress = std::function<bool(uint64_t done, uint64_t total, const std::string& what)>;

/* The files of a console title with the game in it, sorted by path:
 *   - everything under `title_dir`, the folder a console build made
 *     (eboot.bin, sce_sys/, sce_module/, dod3.default.ini, shaders/);
 *   - the installed game under `game_base`, the folder a computer's setup
 *     fills (the one holding game/ and elf/): game/disc/PS3_GAME,
 *     game/disc/PS3_DISC.SFB, the update, the DLC if `dlc` and it is there,
 *     and elf/.
 * Left out: the game-data install (game/disc/game/BLES00000DATA, which a
 * console's file layer answers from the disc's folders), the game's cache,
 * mods, and whatever the computer's own runs wrote (saves, caches).
 * False with `err` when the title or the game is not there. */
bool console_title_files(const fs::path& title_dir, const fs::path& game_base, bool dlc,
                         std::vector<PackageFile>* files, std::string* err);

/* A folder target: the list as a plain folder, <parent>/<TITLE ID>, which is
 * copied to the console as it is (on a PlayStation 5, to /data/homebrew/). A
 * new version of the port is later copied over it, so the port's folder must
 * hold nothing the player keeps (tools/package_ps5.sh checks).
 *
 *   title_folder_out    where it goes when `parent` is chosen. False with
 *                       `err` when that would be the installed game itself,
 *                       inside its game or elf folder, or the port's folder.
 *   folder_links        whether the game's files can be hard links in `dir`
 *                       (the same NTFS, or other linking, drive). Tried with
 *                       one of them in the nearest folder of `dir` there is;
 *                       the link is removed again.
 *   package_write_folder
 *                       the list as files under `out`. The game's files are
 *                       hard links where the drive can make them (no more
 *                       room is taken, and removing the folder leaves the
 *                       install as it is), else copies (another drive, an
 *                       exFAT USB drive). The port's own files are always
 *                       copied, so that a port folder later updated in place
 *                       does not change this one. Each copy is written under
 *                       a temporary name and renamed when whole. A game file
 *                       there already is kept when it is the same file, or,
 *                       for a copy, a file of the same size (the read-back
 *                       checks its bytes); anything else in the folder is left
 *                       alone. On a failure or a stop what was written stays,
 *                       so the next run goes on from there.
 *   package_verify_folder
 *                       every file of the list is under `out` with its size; a
 *                       link must be the source file itself, a copy must have
 *                       its bytes. */
struct FolderCount {
    bool links = false;          /* (write) hard links were made */
    uint64_t linked = 0;         /* files that are links to their sources */
    uint64_t copied = 0;         /* files copied (write), or compared byte for byte (read-back) */
    uint64_t kept = 0;           /* (write) files there already */
    uint64_t bytes_copied = 0;   /* the bytes of those copied, or compared */
};
bool title_folder_out(const fs::path& game_base, const fs::path& title_dir, const fs::path& parent,
                      const std::string& id, fs::path* out, std::string* err);
bool folder_links(const std::vector<PackageFile>& files, const fs::path& dir);
bool package_write_folder(const std::vector<PackageFile>& files, const fs::path& out, const PackageProgress& progress,
                          FolderCount* count, std::string* err);
bool package_verify_folder(const std::vector<PackageFile>& files, const fs::path& out, const PackageProgress& progress,
                           FolderCount* count, std::string* err);

/* The list as a folder tree at `dir` (made new), for a tool that takes a
 * folder. A folder of the title whose files are all of one folder on this
 * computer, and all of that folder, becomes a link to it (a junction on
 * Windows, a symbolic link elsewhere); the files left over are copied. So the
 * game is not copied, only the title's own files are. `links` gets every link
 * made: package_unstage removes those first and then the tree, and nothing
 * else may remove the tree (a removal that followed a link would empty the
 * game's folder). */
bool package_stage(const std::vector<PackageFile>& files, const fs::path& dir, std::vector<fs::path>* links,
                   std::string* err);
bool package_unstage(const fs::path& dir, const std::vector<fs::path>& links, std::string* err);

/* One target: what it is called on the command line, the output's extension,
 * and its three functions.
 *   identity   the id, name and version of the title in `title_dir`, from the
 *              console's own description of it there; false if there is none.
 *   write      makes `out` from the list; on failure, or when `progress`
 *              stops it, it leaves no output.
 *   verify     reads `out` back: every file of the list is in it with the
 *              bytes of its source, and nothing else is but what the writer
 *              adds itself. Null for a target that has none. */
using PackageIdentity = bool (*)(const fs::path& title_dir, PackageTitle* title);
using PackageWriter = bool (*)(const std::vector<PackageFile>& files, const PackageTitle& title, const fs::path& out,
                               const PackageProgress& progress, std::string* err);
struct PackageTarget {
    const char* name;
    const char* extension;
    const char* what;
    PackageIdentity identity;
    PackageWriter write;
    PackageWriter verify;
};
const std::vector<PackageTarget>& package_targets();

/* PlayStation 5 (src/install/package_ps5.cpp): the title's identity from its
 * sce_sys/param.json; the title folder as a UFS2 image, <TITLE_ID>.ffpkg; and
 * that image read back by this code alone, not the tool that wrote it. */
bool ps5_title_identity(const fs::path& title_dir, PackageTitle* title);
bool package_write_ps5_image(const std::vector<PackageFile>& files, const PackageTitle& title, const fs::path& out,
                             const PackageProgress& progress, std::string* err);
bool package_verify_ps5_image(const std::vector<PackageFile>& files, const PackageTitle& title, const fs::path& image,
                              const PackageProgress& progress, std::string* err);

/* dod3_console_package <target> --title <folder> --game <folder> --out <file or folder>
 *                      [--no-dlc] [--work <folder>] [--no-verify] [--list]
 * Returns the process's exit status. */
int console_package_cli(int argc, char** argv);

/* (for the targets) Runs a program and waits: false if it could not be run
 * or did not return 0. Arguments are passed as they are, quoted as needed. */
bool package_run(const std::vector<std::string>& command, std::string* err);

}  // namespace dod3setup
