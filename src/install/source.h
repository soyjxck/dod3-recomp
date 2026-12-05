/*
 * Where the installer's files come from, read-only.
 *
 * Everything the player gives the setup -- a disc image, a package, a mod's
 * archive, the folder holding PS3_GAME, the DLC Undub's folder -- is a
 * *source*, named by an id. On a computer and on a console an id is a path
 * and this file adds nothing to it. On a device whose file picker hands out
 * something else (Android: a content:// URI and a display name, no path), the
 * platform registers a provider (source_register) that answers for its ids,
 * and the engine reads them as it reads paths: the scan (install/scan.h),
 * identify() and the readers (install/pkg.h, iso.h, zip.h, and the folders
 * and files install.cpp reads) go through the functions below and through
 * nothing else.
 *
 * An id is carried in an fs::path, so the engine's types are what they were
 * (Source::path, Pkg::path, Disc::source). A provider's id is whatever text
 * the provider made (fs::u8path of a URI); the engine never takes one apart:
 * not its file name, not its extension, not its parent, not `id / "child"`.
 * The name shown to the player and the extension a kind is told by come from
 * source_name(); a folder's children from source_list() and source_find().
 *
 * What a provider must give (SourceProvider):
 *   stat    the display name, file or folder, the size
 *   open    a handle read at any offset (SourceReader::read: pread). A source
 *           that can only be read from start to end is refused here, with a
 *           sentence for the player ("copy it to the device first"); the
 *           engine never asks for a stream
 *   list    a folder's children, each with its own id
 *   erase   optional: delete the source, where the player may be offered that
 * Readers are opened and used on the threads the setup works on (the scan's,
 * the install's), several at once; a reader is used by one thread.
 *
 * What still takes plain paths only (by design, not sources): everything the
 * install writes and everything under the install's own folder, and two
 * conveniences of a path: PS3_GAME itself chosen in place of the folder
 * holding it, and the install's own game/disc chosen as the disc.
 */
#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace dod3setup {

namespace fs = std::filesystem;

struct SourceEntry {
    fs::path id;
    std::string name;    /* for the player, and for an extension: "Drakengard 3.iso" */
    bool dir = false;
    uint64_t size = 0;   /* a file's */
};

/* A source file open for reading. */
class SourceReader {
public:
    virtual ~SourceReader() = default;
    virtual uint64_t size() const = 0;
    /* exactly `n` bytes from `off`; false if they cannot be had */
    virtual bool read(uint64_t off, void* dst, size_t n) = 0;
};

class SourceProvider {
public:
    virtual ~SourceProvider() = default;
    /* is `id` one of this provider's */
    virtual bool owns(const fs::path& id) const = 0;
    /* false if there is no such source */
    virtual bool stat(const fs::path& id, SourceEntry* e) = 0;
    /* null with `err` (one sentence, what to do) if it cannot be read at any
     * offset, or not at all */
    virtual std::unique_ptr<SourceReader> open(const fs::path& id, std::string* err) = 0;
    virtual bool list(const fs::path& dir, std::vector<SourceEntry>* out, std::string* err) = 0;
    /* One spelling for a source, to know it again when it comes under two
     * ids (a picked folder's child, and the same document picked by itself):
     * by default the id's own text. */
    virtual std::string key(const fs::path& id) const;
    /* delete it; false if that is not possible (the default) */
    virtual bool erase(const fs::path& id)
    {
        (void)id;
        return false;
    }
};

/* A platform's provider, asked before plain paths. It is kept, not owned:
 * register an object that lives as long as the process. */
void source_register(SourceProvider* p);

/* One spelling for a source, the same for every id it comes under: a path
 * as the file system has it (links followed, . and .. gone), a provider's
 * by its key(). */
std::string source_key(const fs::path& id);

/* Is `id` a plain path (no provider owns it). */
bool source_is_path(const fs::path& id);

bool source_stat(const fs::path& id, SourceEntry* e);
std::string source_name(const fs::path& id);    /* a path that is not there: its file name all the same */
bool source_is_dir(const fs::path& id);
bool source_is_file(const fs::path& id);
uint64_t source_size(const fs::path& id);       /* 0 if it is not a file */
/* The name's extension, upper case, with its dot: ".ISO"; "" if it has none. */
std::string source_ext(const fs::path& id);

std::unique_ptr<SourceReader> source_open(const fs::path& id, std::string* err);
bool source_list(const fs::path& dir, std::vector<SourceEntry>* out, std::string* err);

/* The entry at `rel` under the folder `dir`: names separated by '/', compared
 * without regard to case ("PS3_GAME/PARAM.SFO"). False if there is none. */
bool source_find(const fs::path& dir, const std::string& rel, SourceEntry* e);

/* Every file under the folder `dir`, each with its path relative to it ('/'
 * separated) in `name`. False with `err` if a folder could not be read. */
bool source_walk(const fs::path& dir, std::vector<SourceEntry>* files, std::string* err);

/* A whole file into memory; false if it cannot be read or is over `max` bytes. */
bool source_read_all(const fs::path& id, uint64_t max, std::vector<uint8_t>* out);

/* A file copied to the path `to` (replacing it). */
bool source_copy(const fs::path& id, const fs::path& to, std::string* err);

/* Delete a source file the player agreed to delete; false if it could not be. */
bool source_erase(const fs::path& id);

}  // namespace dod3setup
