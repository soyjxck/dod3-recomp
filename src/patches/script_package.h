/* The script package, SQEX03GAME.XXX, in memory: inflated and compressed
 * again, and the functions tools/menu_patch.py rewrites put into it -- into
 * the game's own package, or into a mod's that replaces it. No files here
 * (src/patches/menu_patch.cpp has those); any bytes may come in, a damaged or
 * cut short package is turned down. */
#pragma once
#include <stdint.h>
#include <functional>
#include <string>
#include <vector>

namespace dod3script {

using Bytes = std::vector<uint8_t>;

/* The patch (menu_patch_data*.h, for this build's EBOOT). */
struct PatchInfo {
    const char* version;   /* of the functions */
    const char* mods;      /* of what is known of them for a mod's package */
    const char* eboot;     /* "1.01" */
    const char* orig;      /* the game's own package's SHA-1, inflated */
    const char* patched;   /* and what it is patched */
};
extern const PatchInfo kPatch;

std::string sha1_hex(const Bytes& d);

/* A fully compressed package, as the cooker stores the script packages; false
 * if `f` is none. `bs` is its block size. */
bool inflate_full(const Bytes& f, Bytes& u, uint32_t& bs);
Bytes deflate_full(const Bytes& u, uint32_t bs);

/* The game's own package (inflated), patched: every function. False if it
 * does not come out as it should. */
bool patch_original(Bytes& u);

/* A mod's package (inflated): what was done with it. */
struct ModPatch {
    unsigned placed = 0;              /* functions put in; none: the package is as it was */
    bool pages = false;               /* the Settings pages in it are this version's */
    std::vector<std::string> notes;   /* for the log, a line each: what went in and what did not, and why */
};

/* The port's functions put into a mod's package. Each new body is made from
 * the original one and goes in where the mod has the original's, or one an
 * earlier version of this patch made (a mod may be made on a patched
 * package); a function the mod changed itself stays the mod's. Functions that
 * are of use only together go in together or not at all
 * (k_menu_patch_groups). Nothing goes in unless the numbers in the bodies
 * mean the same in the mod's package: its names, imports and exports begin
 * with the original's, and its properties and structs are the original's.
 * The rest of the package stays byte for byte as it was: the new bodies are
 * appended, and their entries in the export table pointed at them.
 *
 * An original body the mod replaced by an earlier version of ours is usually
 * still in the package, unused, where it was; where it is not, it is read from
 * the game's own package: `original` gives that one, inflated, or null if
 * there is none (asked at most once). */
ModPatch patch_mod(Bytes& u, const std::function<const Bytes*()>& original);

}  // namespace dod3script
