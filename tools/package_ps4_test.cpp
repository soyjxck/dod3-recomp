/*
 * Driver for tools/package_ps4_test.sh: src/install/package_ps4.cpp from a
 * command line, without the installer's front end.
 *
 *   package_ps4_test sfo    TITLE_ID NAME VERSION OUT.sfo
 *   package_ps4_test size   LIST
 *   package_ps4_test pkg    TITLE_ID NAME VERSION LIST OUT WORK_DIR
 *   package_ps4_test verify TITLE_ID NAME VERSION LIST OUT WORK_DIR
 *
 * LIST: a line a file, "path inside the title<TAB>file on disk". OUT: the
 * package's file (.pkg) or the folder for it. PkgTool: DOD3_PKGTOOL.
 * PACKAGE_PS4_TEST_CANCEL: stop at the tool's first word.
 * PACKAGE_PS4_TEST_MIN_FREE_GB: stop when OUT's drive has less left.
 */
#include "../src/install/package_ps4.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>

using namespace dod3setup;

static std::vector<PackageFile> read_list(const char* path)
{
    std::vector<PackageFile> files;
    std::ifstream list(path);
    for (std::string line; std::getline(list, line);) {
        while (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        PackageFile f;
        f.path = line.substr(0, tab);
        const std::string source = line.substr(tab + 1);   /* UTF-8 */
        f.source = std::filesystem::path(std::u8string(source.begin(), source.end()));
        std::error_code ec;
        f.size = std::filesystem::file_size(f.source, ec);
        files.push_back(f);
    }
    return files;
}

int main(int argc, char** argv)
{
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "size" && argc == 3) {
        std::cout << ps4_package_size(read_list(argv[2])) << std::endl;
        return 0;
    }
    if (argc < 6) { std::fprintf(stderr, "usage: see the head of tools/package_ps4_test.cpp\n"); return 2; }
    PackageTitle title;
    title.id = argv[2];
    title.name = argv[3];
    title.version = argv[4];
    if (mode == "sfo") {
        const std::vector<uint8_t> sfo = ps4_param_sfo(title);
        std::ofstream(argv[5], std::ios::binary).write((const char*)sfo.data(), (std::streamsize)sfo.size());
        return 0;
    }
    if ((mode != "pkg" && mode != "verify") || argc < 8) return 2;
    const std::vector<PackageFile> files = read_list(argv[5]);
    const std::filesystem::path out = argv[6];
    title.work = argv[7];
    const bool cancel = std::getenv("PACKAGE_PS4_TEST_CANCEL") != nullptr;
    const char* floor_text = std::getenv("PACKAGE_PS4_TEST_MIN_FREE_GB");
    const double floor_gb = floor_text ? std::atof(floor_text) : 0;
    const auto t0 = std::chrono::steady_clock::now();
    std::string error, last;
    int percent = -1;
    const PackageProgress progress = [&](uint64_t done, uint64_t total, const std::string& what) {
        const int p = total ? (int)(done * 100 / total) : 0;
        if (what != last || p >= percent + 10) {
            std::cout << p << "% " << what << " ("
                      << (int)std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() << " s)" << std::endl;
            last = what;
            percent = p;
        }
        if (floor_gb > 0) {
            std::error_code ec;
            const auto room = std::filesystem::space(out.has_extension() ? out.parent_path() : out, ec);
            if (!ec && (double)room.available / 1e9 < floor_gb) {
                std::cout << "stopping: " << (double)room.available / 1e9 << " GB left on the drive" << std::endl;
                return false;
            }
        }
        return !cancel;
    };
    const bool ok = mode == "pkg" ? package_write_ps4(files, title, out, progress, &error)
                                  : package_verify_ps4(files, title, out, progress, &error);
    if (!ok) { std::fprintf(stderr, "failed: %s\n", error.c_str()); return 1; }
    return 0;
}
