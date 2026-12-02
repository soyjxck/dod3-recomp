/* The PlayStation 4 package of the installed game: see package_ps4.h. */
#include "package_ps4.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <map>
#include <set>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace dod3setup {

namespace fs = std::filesystem;

std::string ps4_content_id(const PackageTitle& title)
{
    std::string label;
    for (char c : title.name) {
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) label += c;
    }
    label.resize(16, '0');
    return "IV0000-" + title.id + "_00-" + label;
}

/* --- param.sfo ---------------------------------------------------------------
 * A table of named values: a 20-byte header, an index entry a value (the
 * name's offset, the format, the length used and the length reserved, the
 * data's offset), the names, then the values, each padded to its reserved
 * length. Names in alphabetical order, all numbers little-endian. */

namespace {

struct SfoEntry {
    const char* key;
    bool text;
    uint32_t reserved;     /* bytes kept for the value */
    std::string value;     /* text, or a number's four bytes */
};

void put16(std::vector<uint8_t>& out, uint16_t v) { out.push_back((uint8_t)v); out.push_back((uint8_t)(v >> 8)); }
void put32(std::vector<uint8_t>& out, uint32_t v) { for (int i = 0; i < 4; i++) out.push_back((uint8_t)(v >> (8 * i))); }
std::string number(uint32_t v) { std::string s(4, '\0'); for (int i = 0; i < 4; i++) s[i] = (char)(v >> (8 * i)); return s; }

}   // namespace

std::vector<uint8_t> ps4_param_sfo(const PackageTitle& title)
{
    /* ATTRIBUTE 0x2: system dialogs confirm with Cross, whatever the
     * console's region. Not 0x800000 ("supports NEO mode"): a PS4 Pro would
     * then give the title its own graphics unit, which the Vulkan driver
     * underneath does not describe; without it a Pro (and a PlayStation 5
     * running the title as a PS4's) shows it a PS4's. CATEGORY "gd": a game.
     * DOWNLOAD_DATA_SIZE, in MiB: with it the system mounts the title a
     * writable /download0, which the title falls back to when it cannot
     * write to /data (ps3recomp's runtime/platform/ps4/ps4_host.c). None by
     * default: a PlayStation 4 gives homebrew /data. DOD3_PS4_DOWNLOAD_MB
     * asks for one, for a console that turns out not to. */
    uint32_t download_mb = 0;
    if (const char* e = std::getenv("DOD3_PS4_DOWNLOAD_MB")) download_mb = (uint32_t)std::strtoul(e, nullptr, 10);
    const SfoEntry entries[] = {
        {"APP_TYPE", false, 4, number(1)},
        {"APP_VER", true, 8, title.version},
        {"ATTRIBUTE", false, 4, number(0x2)},
        {"CATEGORY", true, 4, "gd"},
        {"CONTENT_ID", true, 48, ps4_content_id(title)},
        {"DOWNLOAD_DATA_SIZE", false, 4, number(download_mb)},
        {"SYSTEM_VER", false, 4, number(0)},         /* any system software */
        {"TITLE", true, 128, title.name},
        {"TITLE_ID", true, 12, title.id},
        {"VERSION", true, 8, title.version},
    };
    const uint32_t count = (uint32_t)(sizeof entries / sizeof entries[0]);
    uint32_t keys_size = 0;
    for (const SfoEntry& e : entries) keys_size += (uint32_t)std::strlen(e.key) + 1;
    const uint32_t key_table = 20 + 16 * count;
    const uint32_t data_table = (key_table + keys_size + 3) & ~3u;

    std::vector<uint8_t> out;
    out.insert(out.end(), {0x00, 'P', 'S', 'F'});
    put32(out, 0x00000101);
    put32(out, key_table);
    put32(out, data_table);
    put32(out, count);
    uint32_t key_at = 0, data_at = 0;
    for (const SfoEntry& e : entries) {
        const uint32_t used = e.text ? (uint32_t)std::min<size_t>(e.value.size() + 1, e.reserved) : 4;
        put16(out, (uint16_t)key_at);
        put16(out, e.text ? 0x0204 : 0x0404);
        put32(out, used);
        put32(out, e.reserved);
        put32(out, data_at);
        key_at += (uint32_t)std::strlen(e.key) + 1;
        data_at += e.reserved;
    }
    for (const SfoEntry& e : entries) out.insert(out.end(), e.key, e.key + std::strlen(e.key) + 1);
    out.resize(data_table, 0);
    for (const SfoEntry& e : entries) {
        std::string v = e.value.substr(0, e.text ? e.reserved - 1 : 4);   /* a text keeps its closing zero */
        v.resize(e.reserved, '\0');
        out.insert(out.end(), v.begin(), v.end());
    }
    return out;
}

/* The identity a PlayStation 4 title folder carries in its sce_sys/param.sfo
 * (tools/package_ps4.sh writes one): TITLE_ID, TITLE and APP_VER. */
bool ps4_title_identity(const fs::path& title_dir, PackageTitle* title)
{
    std::ifstream in(title_dir / "sce_sys" / "param.sfo", std::ios::binary);
    if (!in) return false;
    const std::vector<uint8_t> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto u16 = [&](size_t at) { return (uint32_t)d[at] | (uint32_t)d[at + 1] << 8; };
    auto u32 = [&](size_t at) { return u16(at) | u16(at + 2) << 16; };
    if (d.size() < 20 || d[0] != 0 || d[1] != 'P' || d[2] != 'S' || d[3] != 'F') return false;
    const size_t keys = u32(8), data = u32(12), count = u32(16);
    if (keys > d.size() || data > d.size() || count > (d.size() - 20) / 16) return false;
    std::string id, name, version;
    for (size_t i = 0; i < count; i++) {
        const size_t e = 20 + 16 * i;
        const size_t key_at = keys + u16(e), used = u32(e + 4), at = data + u32(e + 12);
        if (key_at >= d.size() || at > d.size() || used > d.size() - at || u16(e + 2) != 0x0204) continue;
        const std::string key((const char*)&d[key_at], strnlen((const char*)&d[key_at], d.size() - key_at));
        const std::string value((const char*)d.data() + at, strnlen((const char*)d.data() + at, used));
        if (key == "TITLE_ID") id = value;
        else if (key == "TITLE") name = value;
        else if (key == "APP_VER") version = value;
    }
    if (id.empty() || name.empty() || version.empty()) return false;
    title->id = id;
    title->name = name;
    title->version = version;
    return true;
}

/* --- the project -------------------------------------------------------------
 * XML: the volume (an application package with the passcode of every fake
 * package, 32 zeros, and one chunk, as a title with nothing to stream has),
 * the files, and the tree of folders. Every folder of every path is named in
 * the tree: the tool looks a file's folder up there and stops on one that is
 * missing.
 *
 * Not everything listed becomes a file of the title's /app0: what the tool
 * knows by name in sce_sys (param.sfo, icon0.png, the other pictures) it
 * stores as entries of the package itself, where the console's shell reads
 * them, and it adds a sce_sys/keystone of its own. */

namespace {

const char kSfoPath[] = "sce_sys/param.sfo";

std::string xml(const std::string& s)
{
    std::string out;
    for (char c : s) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c;
        }
    }
    return out;
}

/* A path as UTF-8 with '/' between folders, whatever the code page. */
std::string utf8(const fs::path& p)
{
    const auto s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}

struct Folder { std::map<std::string, Folder> inside; };

void folders_text(const Folder& folder, int depth, std::string& out)
{
    for (const auto& [name, sub] : folder.inside) {
        out += std::string((size_t)depth, '\t') + "<dir targ_name=\"" + xml(name) + "\">\n";
        folders_text(sub, depth + 1, out);
        out += std::string((size_t)depth, '\t') + "</dir>\n";
    }
}

/* A path a package can hold: parts of printable ASCII between slashes, no
 * empty part, no "." or "..". (The console's file system would take more;
 * the game's own files need no more, and what cannot be checked is refused.) */
bool path_ok(const std::string& path)
{
    if (path.empty() || path.front() == '/' || path.back() == '/') return false;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t end = std::min(path.find('/', start), path.size());
        const std::string part = path.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") return false;
        for (unsigned char c : part)
            if (c < 0x20 || c > 0x7E || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '|') return false;
        start = end + 1;
    }
    return true;
}

}   // namespace

std::string ps4_project(const PackageTitle& title, const std::vector<PackageFile>& files, const fs::path& sfo,
                        std::string* error)
{
    std::vector<std::pair<std::string, fs::path>> all;
    all.reserve(files.size() + 1);
    for (const PackageFile& f : files)
        if (f.path != kSfoPath) all.emplace_back(f.path, f.source);
    all.emplace_back(kSfoPath, sfo);
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    Folder root;
    std::set<std::string> seen;
    bool has_eboot = false, has_icon = false;
    for (const auto& f : all) {
        if (!path_ok(f.first)) { if (error) *error = "a path that cannot go into a package: " + f.first; return {}; }
        if (!seen.insert(f.first).second) { if (error) *error = "listed twice: " + f.first; return {}; }
        has_eboot |= f.first == "eboot.bin";
        has_icon |= f.first == "sce_sys/icon0.png";
        Folder* at = &root;
        size_t start = 0;
        for (size_t slash; (slash = f.first.find('/', start)) != std::string::npos; start = slash + 1)
            at = &at->inside[f.first.substr(start, slash - start)];
    }
    if (!has_eboot || !has_icon) { if (error) *error = "eboot.bin and sce_sys/icon0.png must be among the files"; return {}; }

    char stamp[32];
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &utc);
    std::string out;
    out += "<?xml version=\"1.0\"?>\n";
    out += "<psproject xmlns:xsd=\"http://www.w3.org/2001/XMLSchema\" "
           "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" fmt=\"gp4\" version=\"1000\">\n";
    out += "\t<volume>\n\t\t<volume_type>pkg_ps4_app</volume_type>\n\t\t<volume_id>PS4VOLUME</volume_id>\n";
    out += std::string("\t\t<volume_ts>") + stamp + "</volume_ts>\n";
    out += "\t\t<package content_id=\"" + ps4_content_id(title) + "\" passcode=\"00000000000000000000000000000000\" "
           "storage_type=\"digital50\" app_type=\"full\" />\n";
    out += "\t\t<chunk_info chunk_count=\"1\" scenario_count=\"1\">\n\t\t\t<chunks>\n"
           "\t\t\t\t<chunk id=\"0\" layer_no=\"0\" label=\"Chunk #0\" />\n\t\t\t</chunks>\n"
           "\t\t\t<scenarios default_id=\"0\">\n"
           "\t\t\t\t<scenario id=\"0\" type=\"sp\" initial_chunk_count=\"1\" label=\"Scenario #0\">0</scenario>\n"
           "\t\t\t</scenarios>\n\t\t</chunk_info>\n\t</volume>\n";
    out += "\t<files img_no=\"0\">\n";
    for (const auto& f : all)
        out += "\t\t<file targ_path=\"" + xml(f.first) + "\" orig_path=\"" + xml(utf8(fs::absolute(f.second))) + "\" />\n";
    out += "\t</files>\n\t<rootdir>\n";
    folders_text(root, 2, out);
    out += "\t</rootdir>\n</psproject>\n";
    return out;
}

uint64_t ps4_package_size(const std::vector<PackageFile>& files)
{
    /* The inner image keeps every file and every folder in whole 64 KiB
     * blocks; around it go four bytes of chunk hash, 36 of block signature and
     * eight of block table for each block, and some thirty blocks of headers. */
    const uint64_t block = 0x10000;
    uint64_t blocks = 32;
    std::set<std::string> folders;
    for (const PackageFile& f : files) {
        blocks += (f.size + block - 1) / block;
        for (size_t slash = f.path.find('/'); slash != std::string::npos; slash = f.path.find('/', slash + 1))
            folders.insert(f.path.substr(0, slash));
    }
    blocks += folders.size() + 2;
    blocks += ((files.size() + folders.size()) * 0xA8 + block - 1) / block;   /* the file table */
    return blocks * block + blocks * 48 + (2u << 20);
}

/* --- the tool ----------------------------------------------------------------- */

namespace {

fs::path program_folder()
{
#ifdef _WIN32
    wchar_t buf[32768];
    const DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof buf / sizeof buf[0]));
    return n ? fs::path(std::wstring(buf, n)).parent_path() : fs::path();
#elif defined(__APPLE__)
    char buf[4096];
    uint32_t n = sizeof buf;
    return _NSGetExecutablePath(buf, &n) == 0 ? fs::path(buf).parent_path() : fs::path();
#else
    std::error_code ec;
    const fs::path self = fs::read_symlink("/proc/self/exe", ec);
    return ec ? fs::path() : self.parent_path();
#endif
}

bool write_file(const fs::path& path, const void* data, size_t size)
{
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write((const char*)data, (std::streamsize)size);
    return f.good();
}

/* The tool's output, read as it grows: every whole line to `line`. */
struct ToolLog {
    fs::path path;
    uint64_t at = 0;
    std::string last;   /* the last line, for an error */
    std::function<void(const std::string&)> line;

    void read(bool ended = false)
    {
        std::ifstream f(path, std::ios::binary);
        if (!f) return;
        f.seekg((std::streamoff)at);
        for (std::string s; std::getline(f, s);) {
            if (f.eof() && !ended) break;            /* no line end yet */
            at += s.size() + 1;
            while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) s.pop_back();
            if (s.empty()) continue;
            last = s;
            if (line) line(s);
        }
    }
};

#ifdef _WIN32
/* Suspends every thread of a process, or lets them go again. */
void hold_threads(DWORD pid, bool hold)
{
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 te{};
    te.dwSize = sizeof te;
    for (BOOL more = Thread32First(snap, &te); more; more = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid) continue;
        if (const HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID)) {
            if (hold) SuspendThread(thread);
            else ResumeThread(thread);
            CloseHandle(thread);
        }
    }
    CloseHandle(snap);
}
#endif

/* Runs the tool with `args`, its output into the log, and calls `poll` four
 * times a second with the bytes it has read from files so far (0 where the
 * system does not tell); false from `poll` stops it. Returns the exit code;
 * -1 when it could not be started, -2 when it was stopped.
 *
 * The tool maps the whole package into memory, to write it and to read it,
 * and Windows leaves all of it in the tool's working set until memory runs
 * out everywhere (measured: writing a 12 GiB package took the machine from
 * 9 GiB free to 35 MiB). A hard ceiling on the working set makes the pages go
 * back as they are written: with 1 GiB the same package took 60 s instead of
 * 51 and the machine kept 9 GiB free. Elsewhere the kernel writes a mapped
 * file's pages out and takes them back by itself, and the tool runs as it
 * is. (Not on a Windows drive seen through WSL: there it stops with "Cannot
 * allocate memory" past a few GiB.) */
int run_tool(const fs::path& tool, const std::vector<fs::path>& args, ToolLog& log, const std::function<bool(uint64_t)>& poll)
{
#ifdef _WIN32
    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE out = CreateFileW(log.path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE) return -1;
    std::wstring line = L"\"" + tool.wstring() + L"\"";
    for (const fs::path& a : args) {
        std::wstring w = a.wstring();
        if (!w.empty() && w.back() == L'\\') w += L'\\';   /* or it would take the closing quote with it */
        line += L" \"" + w + L"\"";
    }
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = out;
    si.hStdError = out;
    PROCESS_INFORMATION pi{};
    const BOOL started = CreateProcessW(tool.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW,
                                        nullptr, nullptr, &si, &pi);
    CloseHandle(out);
    if (!started) return -1;
    SetProcessWorkingSetSizeEx(pi.hProcess, (SIZE_T)64 << 20, (SIZE_T)1024 << 20,
                               QUOTA_LIMITS_HARDWS_MAX_ENABLE | QUOTA_LIMITS_HARDWS_MIN_DISABLE);
    ResumeThread(pi.hThread);
    /* The ceiling is not all. A page the tool has written and given back
     * still has to reach the drive, and when the tool writes faster than the
     * drive does those pages pile up all the same (the full-size run, 31.7 GB
     * on an SSD: 29 MiB of memory free at the lowest). So the tool is held
     * while memory is short -- its threads suspended -- and let go when the
     * system has written enough out, or after 20 s, for the case that it is
     * somebody else's memory. */
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof mem;
    GlobalMemoryStatusEx(&mem);
    const uint64_t low = std::min<uint64_t>(2ull << 30, mem.ullTotalPhys / 8), high = low + low / 2;
    bool held = false;
    ULONGLONG held_at = 0, free_until = 0;
    bool stopped = false;
    while (WaitForSingleObject(pi.hProcess, 250) == WAIT_TIMEOUT) {
        const ULONGLONG now = GetTickCount64();
        GlobalMemoryStatusEx(&mem);
        if (!held && now >= free_until && mem.ullAvailPhys < low) {
            hold_threads(pi.dwProcessId, true);
            held = true;
            held_at = now;
        } else if (held && (mem.ullAvailPhys > high || now - held_at > 20000)) {
            hold_threads(pi.dwProcessId, false);
            held = false;
            if (mem.ullAvailPhys <= high) free_until = now + 5000;
        }
        log.read();
        IO_COUNTERS io{};
        GetProcessIoCounters(pi.hProcess, &io);
        if (poll && !poll(io.ReadTransferCount)) {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, INFINITE);
            stopped = true;
            break;
        }
    }
    log.read(true);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return stopped ? -2 : (int)code;
#else
    const int fd = open(log.path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;
    std::vector<std::string> text{tool.string()};
    for (const fs::path& a : args) text.push_back(a.string());
    std::vector<char*> argv;
    for (std::string& s : text) argv.push_back(s.data());
    argv.push_back(nullptr);
    const pid_t pid = fork();
    if (pid < 0) { close(fd); return -1; }
    if (pid == 0) {
        dup2(fd, 1);
        dup2(fd, 2);
        close(fd);
        setenv("DOTNET_SYSTEM_GLOBALIZATION_INVARIANT", "1", 0);   /* a .NET program: no ICU is not a reason to stop */
        execv(argv[0], argv.data());
        _exit(127);
    }
    close(fd);
    int status = 0;
    bool stopped = false;
    while (waitpid(pid, &status, WNOHANG) == 0) {
        usleep(250 * 1000);
        log.read();
        if (!stopped && poll && !poll(0)) {
            kill(pid, SIGTERM);
            stopped = true;
        }
    }
    log.read(true);
    if (stopped) return -2;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

/* What the tool has got to while it writes a package, from the lines it
 * prints: the step's name and how much of the whole is done when it starts
 * (measured shares of a run: reading the files in takes the first two
 * fifths). */
struct Step { const char* line; const char* what; double at; };
const Step kSteps[] = {
    {"Preparing inner PFS", "Laying out the package", 0.00},
    {"Writing data", "Copying the files into the package", 0.02},
    {"Signing", "Signing the package", 0.40},
    {"Encrypting", "Encrypting the package", 0.60},
    {"Calculating PlayGo digests", "Checksums", 0.85},
    {"Calculating SHA256", "Checksums", 0.93},
};

bool id_ok(const std::string& id)
{
    bool ok = id.size() == 9;
    for (size_t i = 0; ok && i < 9; i++) ok = i < 4 ? (id[i] >= 'A' && id[i] <= 'Z') : (id[i] >= '0' && id[i] <= '9');
    return ok;
}

/* The identity as given, or -- from a caller that knows no PlayStation 4
 * identity -- the one the title folder's own param.sfo carries. */
PackageTitle ps4_title(const std::vector<PackageFile>& files, const PackageTitle& given)
{
    PackageTitle title = given;
    if (!id_ok(title.id))
        for (const PackageFile& f : files)
            if (f.path == kSfoPath) ps4_title_identity(f.source.parent_path().parent_path(), &title);
    return title;
}

/* `out` is the package's file, or the folder it is in under the name of its
 * content id (the name the tool gives it). */
struct Where {
    fs::path dir, built, package, work;
};
Where where(const PackageTitle& title, const fs::path& out)
{
    std::string ext = out.extension().string();
    for (char& c : ext) c = (char)tolower((unsigned char)c);
    const bool names_file = ext == ".pkg";
    Where w;
    w.dir = names_file ? (out.has_parent_path() ? out.parent_path() : fs::path(".")) : out;
    w.built = w.dir / (ps4_content_id(title) + ".pkg");
    w.package = names_file ? out : w.built;
    w.work = (title.work.empty() ? w.dir / (title.id + ".work") : title.work) / "ps4";
    return w;
}

const char kNoTool[] = "PkgTool was not found: put PkgTool.Core beside this program or name it in DOD3_PKGTOOL "
                       "(ps3recomp/tools/ps4/build-pkgtool.sh builds it)";

}   // namespace

fs::path ps4_pkgtool()
{
#ifdef _WIN32
    const char* name = "PkgTool.Core.exe";
#else
    const char* name = "PkgTool.Core";
#endif
    std::error_code ec;
    if (const char* named = std::getenv("DOD3_PKGTOOL"); named && *named)
        return fs::is_regular_file(named, ec) ? fs::path(named) : fs::path();
    const fs::path here = program_folder();
    for (const fs::path& p : {here / name, here / "pkgtool" / name})
        if (fs::is_regular_file(p, ec)) return p;
    return {};
}

/* --- the package -------------------------------------------------------------- */

bool package_write_ps4(const std::vector<PackageFile>& files, const PackageTitle& given, const fs::path& out,
                       const PackageProgress& progress, std::string* err)
{
    auto fail = [&](const std::string& why) { if (err) *err = why; return false; };
    const PackageTitle title = ps4_title(files, given);
    if (!id_ok(title.id)) return fail("a PlayStation 4 title id is four capitals and five digits: " + title.id);
    const std::string& v = title.version;
    if (v.size() != 5 || v[2] != '.' || !isdigit((unsigned char)v[0]) || !isdigit((unsigned char)v[1]) ||
        !isdigit((unsigned char)v[3]) || !isdigit((unsigned char)v[4]))
        return fail("a PlayStation 4 version is two digits, a point, two digits: " + v);
    const fs::path tool = ps4_pkgtool();
    if (tool.empty()) return fail(kNoTool);

    const Where w = where(title, out);
    std::error_code ec;
    fs::create_directories(w.work, ec);
    fs::create_directories(w.dir, ec);
    if (!fs::is_directory(w.work, ec) || !fs::is_directory(w.dir, ec)) return fail("cannot make the folders for the package");

    uint64_t total = 0;
    for (const PackageFile& f : files) {
        if (f.path == kSfoPath) continue;
        const uint64_t size = fs::file_size(f.source, ec);
        if (ec || size != f.size) return fail("not the file that was listed: " + utf8(f.source));
        total += f.size;
    }
    const uint64_t need = ps4_package_size(files);
    fs::remove(w.built, ec);
    fs::remove(w.package, ec);
    const fs::space_info room = fs::space(w.dir, ec);
    if (!ec && room.available < need + (64u << 20))
        return fail("the package takes " + std::to_string(need >> 20) + " MiB and its folder has " +
                    std::to_string(room.available >> 20) + " MiB free");

    const std::vector<uint8_t> sfo = ps4_param_sfo(title);
    const fs::path sfo_path = w.work / "param.sfo";
    if (!write_file(sfo_path, sfo.data(), sfo.size())) return fail("cannot write " + utf8(sfo_path));
    std::string why;
    const std::string project = ps4_project(title, files, sfo_path, &why);
    if (project.empty()) return fail(why);
    const fs::path project_path = w.work / "package.gp4";
    if (!write_file(project_path, project.data(), project.size())) return fail("cannot write " + utf8(project_path));

    ToolLog log;
    log.path = w.work / "pkgtool.log";
    int step = -1;
    log.line = [&](const std::string& s) {
        for (int i = step + 1; i < (int)(sizeof kSteps / sizeof kSteps[0]); i++)
            if (s.find(kSteps[i].line) != std::string::npos) step = i;
    };
    const int rc = run_tool(tool, {"pkg_build", project_path, w.dir}, log, [&](uint64_t copied) {
        if (!progress || step < 0) return true;
        double done = kSteps[step].at;
        if (step == 1 && total) done += (0.40 - 0.02) * std::min(1.0, (double)copied / (double)total);
        return progress((uint64_t)(done * (double)total), total, kSteps[step].what);
    });
    if (rc != 0 || !fs::is_regular_file(w.built, ec)) {
        fs::remove(w.built, ec);   /* what the tool left of one it could not finish */
        if (rc == -2) return fail("stopped");
        if (rc == -1) return fail("PkgTool could not be started: " + utf8(tool));
        return fail("PkgTool did not make the package: " + (log.last.empty() ? "no output" : log.last) + " (" +
                    utf8(log.path) + ")");
    }
    if (w.package != w.built) {
        fs::rename(w.built, w.package, ec);
        if (ec) { fs::remove(w.built, ec); return fail("cannot name the package " + utf8(w.package)); }
    }
    fs::remove_all(w.work, ec);   /* two small files and the tool's log */
    fs::remove(w.work.parent_path(), ec);   /* the work folder, if nothing else is in it */
    if (progress) progress(total, total, utf8(w.package.filename()));
    return true;
}

/* The package read back, by the tool that wrote it (there is no reader of
 * our own): every digest and signature of the package, the whole image's
 * among them; then every listed file out of the package against its source,
 * byte for byte, with nothing extracted to the disk. */
bool package_verify_ps4(const std::vector<PackageFile>& files, const PackageTitle& given, const fs::path& out,
                        const PackageProgress& progress, std::string* err)
{
    auto fail = [&](const std::string& why) { if (err) *err = why; return false; };
    const PackageTitle title = ps4_title(files, given);
    const fs::path tool = ps4_pkgtool();
    if (tool.empty()) return fail(kNoTool);
    const Where w = where(title, out);
    std::error_code ec;
    if (!fs::is_regular_file(w.package, ec)) return fail("no package to check: " + utf8(w.package));
    fs::create_directories(w.work, ec);

    uint64_t total = 0;
    std::string list;
    for (const PackageFile& f : files) {
        if (f.path == kSfoPath) continue;
        total += f.size;
        list += f.path + "\t" + utf8(fs::absolute(f.source)) + "\n";
    }
    const fs::path list_path = w.work / "compare.txt";
    if (!write_file(list_path, list.data(), list.size())) return fail("cannot write " + utf8(list_path));

    /* 1. the package's own digests and signatures */
    ToolLog log;
    log.path = w.work / "validate.log";
    int ok = 0, bad = 0;
    std::string first_bad;
    log.line = [&](const std::string& s) {
        if (s.rfind("[OK]", 0) == 0) ok++;
        else if (s.rfind("[ERROR]", 0) == 0 && !bad++) first_bad = s;
    };
    const uint64_t size = fs::file_size(w.package, ec);
    int rc = run_tool(tool, {"pkg_validate", w.package}, log, [&](uint64_t read) {
        /* it reads the package several times over; a quarter of the bar */
        return !progress || progress((uint64_t)(0.25 * (double)total * std::min(1.0, (double)read / (3.0 * (double)size + 1))),
                                     total, "Checking the package's checksums");
    });
    if (rc == -2) return fail("stopped");
    if (rc != 0 || bad || ok < 20)
        return fail("the package's checksums are not right: " + (bad ? first_bad : log.last) + " (" + utf8(log.path) + ")");

    /* 2. every file against its source */
    ToolLog compare;
    compare.path = w.work / "compare.log";
    std::string result, first_wrong;
    compare.line = [&](const std::string& s) {
        if (s.rfind("compared ", 0) == 0) result = s;
        else if (!first_wrong.empty()) return;
        else if (s.rfind("differs: ", 0) == 0 || s.rfind("missing: ", 0) == 0) first_wrong = s;
        /* the one file the tool adds of its own is no surprise; any other is */
        else if (s.rfind("not in the list: ", 0) == 0 && s != "not in the list: sce_sys/keystone") first_wrong = s;
    };
    rc = run_tool(tool, {"pkg_compare", w.package, list_path}, compare, [&](uint64_t read) {
        return !progress || progress((uint64_t)((0.25 + 0.75 * std::min(1.0, (double)read / ((double)total + 1))) * (double)total),
                                     total, "Comparing the package's files with the game's");
    });
    if (rc == -2) return fail("stopped");
    if (rc != 0 || result.empty() || !first_wrong.empty())
        return fail("the package does not hold the files it was made from: " +
                    (first_wrong.empty() ? (result.empty() ? compare.last : result) : first_wrong) + " (" + utf8(compare.path) + ")");
    fs::remove_all(w.work, ec);
    fs::remove(w.work.parent_path(), ec);
    if (progress) progress(total, total, result);
    return true;
}

}   // namespace dod3setup
