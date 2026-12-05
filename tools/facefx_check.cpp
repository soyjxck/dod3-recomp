/*
 * facefx_check: tries src/photomode/facefx_reader.cpp on a player's game
 * files, without the game.
 *
 *   facefx_check <game/disc | PL_ALL_SF.XXX> [--table <header>] [--runs N] [--fuzz N] [--names]
 *
 * It says where the face poses are (package, export, offsets) and how long
 * reading them takes. With --table it compares them, value by value, with a
 * C++ header that lists poses as photo mode pull request #46 did (its
 * facefx_poses.h, read where it lies, never copied): the same bones, the same
 * poses in the same order, and every number printed as the header prints it
 * ("%+.5f", so to five decimals with the sign of a zero), then parsed back to
 * the same float. --fuzz damages the FaceFX data at random N times, and the
 * package file N/10 times, and checks that every read either succeeds or says
 * no (the damaged package is written to the system's temporary folder).
 * --names prints the bones' names.
 *
 * Build (Windows, vcpkg's zlib; zlib's DLL from vcpkg's bin beside it or on PATH):
 *   clang-cl /std:c++20 /EHsc /O2 /Isrc tools/facefx_check.cpp src/photomode/facefx_reader.cpp
 *            /I<vcpkg>/installed/x64-windows/include <vcpkg>/installed/x64-windows/lib/zlib.lib
 * elsewhere:
 *   c++ -std=c++20 -O2 -Isrc tools/facefx_check.cpp src/photomode/facefx_reader.cpp -lz
 */
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "photomode/facefx_reader.h"

namespace fs = std::filesystem;
using namespace dod3photo;

namespace {

/* The pose list of a facefx_poses.h, as text. */
struct Table {
    std::vector<std::string> bones;
    std::vector<std::string> pose_names;   /* "Name", or "__MIRROR__:Name" for a mirrored pose */
    std::vector<int> pose_counts;          /* the count in each pose's comment */
    std::vector<std::pair<int, int>> ranges;
    struct Entry {
        int bone;
        std::string v[6];   /* dp then rv, as written, without the 'f' */
    };
    std::vector<Entry> entries;
};

std::string block(const std::string& text, const std::string& start)
{
    const size_t a = text.find(start);
    if (a == std::string::npos) return {};
    const size_t open = text.find('{', a);
    const size_t close = text.find("\n};", open);
    return open == std::string::npos || close == std::string::npos ? std::string() : text.substr(open, close - open);
}

std::string trim_float(std::string s)
{
    s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return c == ' ' || c == '\t' || c == '\n'; }), s.end());
    if (!s.empty() && s.back() == 'f') s.pop_back();
    return s;
}

bool load_table(const fs::path& path, Table* t)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();

    const std::string names = block(text, "kFaceFxBoneNames[");
    const std::regex quoted("\"([^\"]*)\"");
    for (std::sregex_iterator it(names.begin(), names.end(), quoted), end; it != end; ++it)
        t->bones.push_back((*it)[1]);

    const std::string ids = block(text, "enum FaceFxPoseId");
    const std::regex pose(R"(FXPOSE_\w+\s*,\s*/\*\s*(\S+):\s*(\d+) bones)");
    for (std::sregex_iterator it(ids.begin(), ids.end(), pose), end; it != end; ++it) {
        t->pose_names.push_back((*it)[1]);
        t->pose_counts.push_back(std::stoi((*it)[2]));
    }

    const std::string ranges = block(text, "kFaceFxPoseRanges[");
    const std::regex range(R"(\{\s*(\d+)u\s*,\s*(\d+)u\s*\})");
    for (std::sregex_iterator it(ranges.begin(), ranges.end(), range), end; it != end; ++it)
        t->ranges.push_back({ std::stoi((*it)[1]), std::stoi((*it)[2]) });

    const std::string deltas = block(text, "kFaceFxBoneDeltas[");
    const std::regex entry(R"(\{\s*(\d+)u\s*,\s*\{([^}]*)\}\s*,\s*\{([^}]*)\}\s*\})");
    for (std::sregex_iterator it(deltas.begin(), deltas.end(), entry), end; it != end; ++it) {
        Table::Entry e;
        e.bone = std::stoi((*it)[1]);
        int k = 0;
        for (int part = 2; part <= 3; part++) {
            std::stringstream vs((*it)[part].str());
            std::string v;
            while (std::getline(vs, v, ',') && k < 6) e.v[k++] = trim_float(v);
        }
        if (k != 6) return false;
        t->entries.push_back(e);
    }
    return !t->bones.empty() && !t->pose_names.empty() && t->ranges.size() == t->pose_names.size() &&
           !t->entries.empty();
}

/* Reads the poses from a game folder or a package file. */
bool read(const fs::path& where, const std::vector<FaceFxPoseRequest>& req, FaceFxPoses* out, std::string* why)
{
    if (fs::is_directory(where)) return facefx_read_poses(where, req.data(), (int)req.size(), out, why);
    std::vector<uint8_t> archive;
    FaceFxSource src;
    if (!facefx_read_archive(where, &archive, &src, why)) return false;
    if (!facefx_parse_poses(archive.data(), archive.size(), req.data(), (int)req.size(), out, why)) return false;
    src.bones_offset = out->source.bones_offset;
    src.graph_offset = out->source.graph_offset;
    src.graph_nodes = out->source.graph_nodes;
    out->source = src;
    return true;
}

std::string printed(float v)
{
    char buf[32];
    snprintf(buf, sizeof buf, "%+.5f", (double)v);
    return buf;
}

uint32_t bits(float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

/* Every value of the reader against the table; the number of differences. */
int compare(const FaceFxPoses& p, const Table& t)
{
    int differences = 0;
    auto differ = [&](const std::string& what) {
        if (differences++ < 40) printf("  differs: %s\n", what.c_str());
    };
    if (p.bone_names != t.bones) differ("the bone list");
    for (size_t i = 0; i < t.pose_names.size() && i < p.ranges.size(); i++) {
        const int off = p.ranges[i].offset, count = p.ranges[i].count;
        if (off != t.ranges[i].first || count != t.ranges[i].second || count != t.pose_counts[i])
            differ(t.pose_names[i] + ": " + std::to_string(count) + " entries at " + std::to_string(off));
    }
    size_t values = 0, same_bits = 0;
    double largest = 0;
    for (size_t i = 0; i < t.entries.size(); i++) {
        if (i >= p.deltas.size()) {
            differ("entry " + std::to_string(i) + " missing");
            continue;
        }
        const FaceFxBoneDelta& d = p.deltas[i];
        const Table::Entry& e = t.entries[i];
        if (d.bone != e.bone) differ("entry " + std::to_string(i) + "'s bone");
        const float mine[6] = { d.dp[0], d.dp[1], d.dp[2], d.rv[0], d.rv[1], d.rv[2] };
        for (int k = 0; k < 6; k++) {
            values++;
            const std::string s = printed(mine[k]);
            const float theirs = strtof(e.v[k].c_str(), nullptr);
            largest = std::max(largest, std::fabs((double)mine[k] - (double)theirs));
            if (s == e.v[k] && bits(strtof(s.c_str(), nullptr)) == bits(theirs))
                same_bits++;
            else
                differ("entry " + std::to_string(i) + " value " + std::to_string(k) + ": " + s + ", the table " +
                       e.v[k]);
        }
    }
    if (p.deltas.size() != t.entries.size()) differ("the number of entries");
    printf("compared: %zu bones, %zu poses, %zu entries, %zu values\n", t.bones.size(), t.pose_names.size(),
           t.entries.size(), values);
    printf("  %zu of %zu values print as the table's and parse to the same float bits\n", same_bits, values);
    printf("  largest difference from the table's 5-decimal values: %.7f\n", largest);
    return differences;
}

int fuzz(const fs::path& package, const std::vector<FaceFxPoseRequest>& req, int runs)
{
    std::vector<uint8_t> archive;
    FaceFxSource src;
    std::string why;
    if (!facefx_read_archive(package, &archive, &src, &why)) {
        printf("fuzz: %s\n", why.c_str());
        return 1;
    }
    std::mt19937 rng(1234);
    int ok = 0, refused = 0;
    for (int i = 0; i < runs; i++) {
        std::vector<uint8_t> a = archive;
        if (i % 4 == 3) {
            a.resize(rng() % a.size());
        } else {
            const int flips = 1 + (int)(rng() % 8);
            for (int k = 0; k < flips; k++) a[rng() % a.size()] ^= (uint8_t)(1u << (rng() % 8));
        }
        FaceFxPoses p;
        (facefx_parse_poses(a.data(), a.size(), req.data(), (int)req.size(), &p, &why) ? ok : refused)++;
    }
    printf("fuzz, FaceFX data: %d runs, %d read, %d refused, none crashed\n", runs, ok, refused);

    std::ifstream f(package, std::ios::binary);
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const fs::path tmp = fs::temp_directory_path() / "facefx_check_fuzz.XXX";
    ok = refused = 0;
    const int file_runs = std::max(1, runs / 10);
    for (int i = 0; i < file_runs; i++) {
        std::vector<uint8_t> d = file;
        if (i % 4 == 3) {
            d.resize(rng() % d.size());
        } else {
            /* the summary, the tables and the first chunk are where it matters */
            const size_t span = std::min<size_t>(d.size(), 0x40000);
            const int flips = 1 + (int)(rng() % 8);
            for (int k = 0; k < flips; k++) d[rng() % span] ^= (uint8_t)(1u << (rng() % 8));
        }
        std::ofstream(tmp, std::ios::binary).write((const char*)d.data(), (std::streamsize)d.size());
        std::vector<uint8_t> a;
        FaceFxPoses p;
        const bool r = facefx_read_archive(tmp, &a, &src, &why) &&
                       facefx_parse_poses(a.data(), a.size(), req.data(), (int)req.size(), &p, &why);
        (r ? ok : refused)++;
    }
    std::error_code ec;
    fs::remove(tmp, ec);
    printf("fuzz, package file: %d runs, %d read, %d refused, none crashed\n", file_runs, ok, refused);
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: facefx_check <game/disc | PL_ALL_SF.XXX> [--table <header>] [--runs N] [--fuzz N] "
                        "[--names]\n");
        return 2;
    }
    const fs::path where = fs::path(argv[1]);
    fs::path table_path;
    int runs = 20, fuzz_runs = 0;
    bool names = false;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--table") && i + 1 < argc)
            table_path = fs::path(argv[++i]);
        else if (!strcmp(argv[i], "--runs") && i + 1 < argc)
            runs = std::max(1, atoi(argv[++i]));
        else if (!strcmp(argv[i], "--fuzz") && i + 1 < argc)
            fuzz_runs = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--names"))
            names = true;
    }

    Table table;
    if (!table_path.empty() && !load_table(table_path, &table)) {
        fprintf(stderr, "%s: not a pose table this tool can read\n", table_path.string().c_str());
        return 2;
    }
    const std::string mirror_mark = "__MIRROR__:";
    std::vector<FaceFxPoseRequest> req;
    for (const std::string& n : table.pose_names) {
        const bool m = n.compare(0, mirror_mark.size(), mirror_mark) == 0;
        req.push_back({ n.c_str() + (m ? mirror_mark.size() : 0), m });
    }

    FaceFxPoses poses;
    std::string why;
    std::vector<double> ms;
    bool ok = false;
    for (int i = 0; i < runs; i++) {
        const auto t0 = std::chrono::steady_clock::now();
        ok = read(where, req, &poses, &why);
        ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        if (!ok) break;
    }
    if (!ok) {
        printf("face poses unavailable: %s\n", why.c_str());
        return 1;
    }
    const FaceFxSource& s = poses.source;
    printf("package  %s\n", s.package.string().c_str());
    printf("export   %d at 0x%llX in the uncompressed package, %u bytes\n", s.export_index,
           (unsigned long long)s.export_offset, s.export_size);
    printf("FaceFX   %u bytes at export+0x%X; bone list at +0x%X (%zu bones), face graph at +0x%X (%u nodes)\n",
           s.archive_size, s.archive_offset, s.bones_offset, poses.bone_names.size(), s.graph_offset, s.graph_nodes);
    const double first = ms.front();
    std::sort(ms.begin(), ms.end());
    printf("read     %.2f ms the first time, %.2f ms the median of %zu\n", first, ms[ms.size() / 2], ms.size());
    if (names)
        for (size_t i = 0; i < poses.bone_names.size(); i++) printf("  bone %2zu %s\n", i, poses.bone_names[i].c_str());

    int status = 0;
    if (!table_path.empty()) status = compare(poses, table) ? 1 : 0;
    if (fuzz_runs > 0) {
        const fs::path pkg = s.package;
        status |= fuzz(pkg, req, fuzz_runs);
    }
    return status;
}
