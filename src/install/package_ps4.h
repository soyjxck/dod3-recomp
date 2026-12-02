/*
 * The PlayStation 4 package of the installed game: one fake package (.pkg)
 * that GoldHEN's package installer takes, holding the title (eboot.bin, its
 * modules and icon, the port's own files) and the game's files, made on the
 * player's computer from their own copy of the game: the "ps4" target of
 * console_package.h. tools/package_ps4_test.sh checks its parts one by one.
 *
 * What is written here: the package's param.sfo (the title's identity) and
 * its project (a GP4 file: every file of the package by its path inside it
 * and the file on disk it is read from). The package itself -- two nested
 * file-system images, signed and encrypted block by block, and a header of
 * digests over them -- is made by LibOrbisPkg's PkgTool (LGPL-3.0, a program
 * of its own beside this one), which reads each file from where it lies:
 * nothing is copied together first, and the only large thing written is the
 * package. docs/CONSOLES.md says what writing it without that tool would
 * take.
 */
#pragma once
#include "console_package.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace dod3setup {

/* The target's three functions (console_package.h's table).
 *
 * package_write_ps4 writes `out` (the package's file; or a folder, and the
 * package is named after its content id). The identity is `title`'s, or the
 * title folder's own when `title` carries none a PlayStation 4 takes. It
 * needs the package's size free where `out` is, and nothing else.
 *
 * package_verify_ps4 reads it back with the tool that wrote it: the
 * package's digests and signatures, then every listed file out of the
 * package against its source, byte for byte, with nothing extracted. What is
 * in the package beside the list: sce_sys/keystone, which the tool adds, and
 * param.sfo, which is made here. */
bool ps4_title_identity(const std::filesystem::path& title_dir, PackageTitle* title);
bool package_write_ps4(const std::vector<PackageFile>& files, const PackageTitle& title, const std::filesystem::path& out,
                       const PackageProgress& progress, std::string* err);
bool package_verify_ps4(const std::vector<PackageFile>& files, const PackageTitle& title, const std::filesystem::path& out,
                        const PackageProgress& progress, std::string* err);

/* "IV0000-<title id>_00-<label>": the form homebrew packages have. The label
 * is the name's letters and digits in capitals, sixteen of them, zeros where
 * the name is shorter. The package's file is named after it. */
std::string ps4_content_id(const PackageTitle& title);

/* The package's param.sfo: a game application (category "gd"), version and
 * identity as given, system dialogs confirming with Cross. */
std::vector<uint8_t> ps4_param_sfo(const PackageTitle& title);

/* (ps4_title_identity, above: the identity of the PlayStation 4 title in
 * `title_dir`, from its sce_sys/param.sfo -- id "DRAK30001", name, version
 * "00.01"; false if there is none to read. `work` is left as it is.) */

/* The project file's text. `files` must hold eboot.bin and
 * sce_sys/icon0.png; a param.sfo among them is left out and `sfo` (where
 * ours has been written) named in its place. An empty string, with `error`
 * set, when a path cannot go into a package. */
std::string ps4_project(const PackageTitle& title, const std::vector<PackageFile>& files,
                        const std::filesystem::path& sfo, std::string* error);

/* What the package will take on disk, to the nearest few MiB: every file
 * rounded up to the image's 64 KiB blocks, the tables, the header. */
uint64_t ps4_package_size(const std::vector<PackageFile>& files);

/* PkgTool (PkgTool.Core.exe on Windows, PkgTool.Core elsewhere; ps3recomp's
 * tools/ps4/build-pkgtool.sh builds it): the file DOD3_PKGTOOL names, or the
 * one beside this program, or in its pkgtool folder. Empty when there is
 * none. */
std::filesystem::path ps4_pkgtool();

}   // namespace dod3setup
