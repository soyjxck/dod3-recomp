/*
 * Reading a .tar.gz for the updater on Linux (install/update.h): the Linux
 * release is one. gzip through zlib (gzread checks the stream's CRC-32 and
 * length at its end), then tar as GNU tar and bsdtar write it: ustar headers
 * (each checked against its checksum), GNU long names ('L') and the path of
 * a POSIX extended header ('x'). Only files and folders are kept: a link, a
 * device or the like is passed over.
 */
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace dod3setup {

struct TarEntry {
    std::string name;    /* as stored: '/' separated; a folder's may end in '/' */
    uint64_t size = 0;   /* a file's length */
    uint32_t mode = 0;   /* its permissions (0777 and the set-id bits) */
    bool file = false;   /* a file */
    bool dir = false;    /* a folder (neither: something else, passed over) */
};

/* The archive at `gz`, read once from its start to its end. Each entry goes
 * to `dest`, which says where a file is written: "" passes it over; its
 * folders are made. `progress` (may be empty) gets the bytes of the .tar.gz
 * read so far, and returns false to cancel. False, with `err`, for a damaged
 * or cut-short archive, a file that cannot be written, or a cancel. */
bool targz_read(const std::filesystem::path& gz, const std::function<std::filesystem::path(const TarEntry&)>& dest,
                const std::function<bool(uint64_t)>& progress, std::string* err);

}  // namespace dod3setup
