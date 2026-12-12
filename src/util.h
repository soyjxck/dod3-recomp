/*
 * Small helpers shared by the port's sources, C and C++:
 *   dod3_be16/32/64, dod3_put_be32   big-endian access to a byte buffer
 *   dod3_now_us                      a monotonic microsecond clock (the frame
 *                                    clock's, and the profiler's)
 *   dod3_setenv, dod3_unsetenv       POSIX setenv/unsetenv, also on Windows
 * and, from C++:
 *   dod3::utf8(path)                 a path as UTF-8
 *   dod3::open_file(path, mode)      fopen that takes any path on Windows too
 *                                    (path::string() throws there for names
 *                                    outside the ANSI code page)
 *   dod3::exe_path()                 the executable's own path (Windows;
 *                                    empty elsewhere). argv[0] is in the
 *                                    ANSI code page there: a name that page
 *                                    cannot hold comes as '?', and one it can
 *                                    hold is not UTF-8, which every path the
 *                                    port keeps as a string is.
 *   dod3::env_path(name)             an environment variable that names a
 *                                    file or folder, as a path; empty when
 *                                    unset or empty. On Windows the
 *                                    variable's own text, not getenv's
 *                                    (the ANSI code page's) spelling of it.
 *   dod3::error_text(ec)             an error code's message as UTF-8 (on
 *                                    Windows ec.message() is in the ANSI code
 *                                    page: unreadable in a window that draws
 *                                    UTF-8, on a system in another language)
 *   dod3::beside_exe(name)           whether a file is in the executable's
 *                                    folder (Windows; false elsewhere)
 *   dod3::nvidia_gpu()               whether the system has an NVIDIA
 *                                    graphics card (Windows; false elsewhere)
 */
#pragma once
#include <stdint.h>
#include <stdio.h>

static inline uint16_t dod3_be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
static inline uint32_t dod3_be32(const uint8_t* p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static inline uint64_t dod3_be64(const uint8_t* p) { return (uint64_t)dod3_be32(p) << 32 | dod3_be32(p + 4); }
static inline void dod3_put_be32(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

#ifdef __cplusplus
extern "C" {
#endif
uint64_t dod3_now_us(void);
int dod3_setenv(const char* name, const char* value, int overwrite);
int dod3_unsetenv(const char* name);
#ifdef __cplusplus
}

#include <filesystem>
#include <string>
#include <system_error>

namespace dod3 {

inline std::string utf8(const std::filesystem::path& p)
{
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

FILE* open_file(const std::filesystem::path& p, const char* mode);

std::filesystem::path exe_path();
std::filesystem::path env_path(const char* name);

std::string error_text(const std::error_code& ec);

bool beside_exe(const char* name);
bool nvidia_gpu();

/* The machine in a few "[system]" lines of the log (stderr): the system and
 * its version, the processor, the memory. `build` names the download (its
 * processor level), or is empty. */
void log_system(const char* build);

}  // namespace dod3
#endif
