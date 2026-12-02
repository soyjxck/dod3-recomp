/* dod3_console_package: a console title with the game in it, as one file
 * (console_package.h; docs/CONSOLES.md). A program of its own, built from
 * the installer's console_package sources alone. */
#include "console_package.h"

#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

/* The arguments as UTF-8, whatever the console's code page is. */
int wmain(int argc, wchar_t** wide)
{
    std::vector<std::string> args((size_t)argc);
    std::vector<char*> argv((size_t)argc + 1, nullptr);
    for (int i = 0; i < argc; i++) {
        const int n = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
        args[(size_t)i].resize(n > 0 ? (size_t)n - 1 : 0);
        if (n > 1) WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, args[(size_t)i].data(), n, nullptr, nullptr);
        argv[(size_t)i] = args[(size_t)i].data();
    }
    return dod3setup::console_package_cli(argc, argv.data());
}
#else
int main(int argc, char** argv)
{
    return dod3setup::console_package_cli(argc, argv);
}
#endif
