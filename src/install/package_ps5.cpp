/* PlayStation 5: a console title with the game in it as one file
 * (console_package.h).
 *
 * The file is an image of the title's folder as a UFS2 file system, named
 * <TITLE_ID>.ffpkg. The console's loader for homebrew titles
 * (ShadowMountPlus) mounts such a file from /data/homebrew, or from the
 * homebrew folder of a USB or extended drive, as the title's /app0, read-only;
 * the title then writes to /download0 (ps3recomp's docs/PS5.md).
 *
 * Writing it. The image is written by UFS2Tool (SvenGDK, BSD 2-Clause), a
 * program of its own that is not part of this tree: tools/fetch_package_tools.sh
 * fetches a pinned revision of it into an ignored folder and builds it with
 * the .NET SDK, and this file runs it on a staging tree of links
 * (package_stage: the game is not copied). Its makefs is given the options
 * the PS5_Vulkan project builds its own titles' images with, whose images
 * that project has mounted and started on consoles; only the share of free
 * blocks differs (theirs leaves 20% so that an image can be mounted writable,
 * this one is never written). DOD3_UFS2TOOL names the tool (UFS2Tool.dll, run
 * with dotnet, or a program); unset, it is looked for where the fetch script
 * puts it under the current folder.
 *
 * A setup that brings no outside program needs a writer of its own for the
 * format here: the superblock and its copies, the cylinder groups with their
 * inode and fragment maps and cluster sums, inodes, directories and the
 * indirect blocks of large files. The reader below, which exists to check the
 * tool's work, has the structures such a writer starts from.
 *
 * Reading it back. package_verify_ps5_image is a reader of UFS2 of this
 * file's own, sharing nothing with the tool: it walks the image from its root
 * directory, and holds every file against the file on this computer it was
 * made from, byte for byte, through the image's own block maps. Nothing is
 * extracted. What it cannot say is that a console's kernel mounts the image.
 *
 * UFS2 as read here (FreeBSD's sys/ufs/ffs/fs.h and sys/ufs/ufs/dinode.h,
 * dir.h describe it; little-endian as an x86 host and the console write it):
 * the superblock at byte 65536; cylinder group c starts at fragment
 * c * fs_fpg; its inodes start fs_iblkno fragments in, 256 bytes each; an
 * inode has 12 direct block addresses, then one single, one double and one
 * triple indirect block, addresses in fragments; a directory is a file of
 * 512-byte blocks of entries (inode, record length, type, name length, name);
 * the root directory is inode 2. */
#include "console_package.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <system_error>

namespace dod3setup {

namespace {

std::string utf8(const fs::path& p)
{
    const auto u = p.generic_u8string();
    return std::string(u.begin(), u.end());
}

fs::path from_utf8(const std::string& s)
{
    return fs::path(std::u8string(s.begin(), s.end()));
}

/* The file the writer adds at the image's root. The PlayStation 5 host knows
 * an image by it (ps3recomp, runtime/platform/ps5/ps5_host.c): the title then
 * keeps everything it writes out of its content, also where a loader has
 * mounted the image writable. */
const char kImageMark[] = "content.image";

/* The value of "key": "value" in a small JSON text; "" if it is not there. */
std::string json_string(const std::string& text, const char* key)
{
    const std::string k = std::string("\"") + key + "\"";
    size_t at = text.find(k);
    if (at == std::string::npos) return "";
    at = text.find(':', at + k.size());
    if (at == std::string::npos) return "";
    at = text.find('"', at);
    if (at == std::string::npos) return "";
    const size_t to = text.find('"', at + 1);
    return to == std::string::npos ? "" : text.substr(at + 1, to - at - 1);
}

/* ---- the tool ------------------------------------------------------------- */

/* The command that runs UFS2Tool, or empty with `err`. */
std::vector<std::string> ufs2tool(std::string* err)
{
    std::error_code ec;
    fs::path tool;
    if (const char* named = getenv("DOD3_UFS2TOOL")) tool = from_utf8(named);
    if (tool.empty())
        for (const char* at : { "build-tools/UFS2Tool/.build/UFS2Tool.dll", "build-tools/UFS2Tool/.build/UFS2Tool" })
            if (tool.empty() && fs::exists(at, ec)) tool = fs::absolute(at, ec);
    if (tool.empty() || !fs::exists(tool, ec)) {
        *err = "UFS2Tool was not found (tools/fetch_package_tools.sh fetches and builds it; DOD3_UFS2TOOL names it)";
        return {};
    }
    if (tool.extension() == ".dll") return { "dotnet", utf8(tool) };
    return { utf8(tool) };
}

/* ---- the image, read ------------------------------------------------------ */

uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
uint32_t le32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
uint64_t le64(const uint8_t* p) { return (uint64_t)le32(p) | (uint64_t)le32(p + 4) << 32; }

const uint64_t kSuperblockAt = 65536;
const uint32_t kMagic = 0x19540119;   /* FS_UFS2_MAGIC */
const uint32_t kRootInode = 2;
const unsigned kDirect = 12;          /* direct block addresses in an inode */

struct Inode {
    uint16_t mode = 0;
    uint64_t size = 0;
    uint64_t direct[kDirect] = {};
    uint64_t indirect[3] = {};
    bool directory() const { return (mode & 0xF000) == 0x4000; }
    bool regular() const { return (mode & 0xF000) == 0x8000; }
};

class Image {
public:
    bool open(const fs::path& path, std::string* err)
    {
        f_.open(path, std::ios::binary);
        if (!f_) {
            *err = "cannot open " + utf8(path);
            return false;
        }
        uint8_t sb[1376];
        if (!read(kSuperblockAt, sb, sizeof sb)) {
            *err = "the image is shorter than a superblock";
            return false;
        }
        if (le32(sb + 1372) != kMagic) {
            *err = "no UFS2 superblock in the image (its magic number is not there)";
            return false;
        }
        iblkno_ = le32(sb + 16);
        ncg_ = le32(sb + 44);
        bsize_ = le32(sb + 48);
        fsize_ = le32(sb + 52);
        nindir_ = le32(sb + 116);
        inopb_ = le32(sb + 120);
        ipg_ = le32(sb + 184);
        fpg_ = le32(sb + 188);
        frag_ = le32(sb + 56);
        fragments_ = le64(sb + 1080);
        if (bsize_ < 4096 || bsize_ > 65536 || (bsize_ & (bsize_ - 1)) || fsize_ < 512 || fsize_ > bsize_ ||
            (fsize_ & (fsize_ - 1)) || frag_ != bsize_ / fsize_ || nindir_ != bsize_ / 8 || inopb_ != bsize_ / 256 ||
            !ncg_ || !ipg_ || !fpg_) {
            *err = "the image's superblock does not hold together (block " + std::to_string(bsize_) + ", fragment " +
                   std::to_string(fsize_) + ", groups " + std::to_string(ncg_) + ")";
            return false;
        }
        return true;
    }

    uint32_t block_size() const { return bsize_; }
    uint64_t bytes() const { return fragments_ * fsize_; }
    std::string shape() const
    {
        return std::to_string(bsize_) + "-byte blocks, " + std::to_string(fsize_) + "-byte fragments, " +
               std::to_string(ncg_) + " cylinder groups, " + std::to_string(fragments_ * fsize_ >> 20) + " MiB";
    }

    bool read(uint64_t at, void* to, size_t n)
    {
        f_.clear();
        f_.seekg((std::streamoff)at);
        f_.read((char*)to, (std::streamsize)n);
        return (size_t)f_.gcount() == n;
    }

    bool inode(uint32_t number, Inode* in)
    {
        if (number < kRootInode || number / ipg_ >= ncg_) return false;
        const uint64_t group_at = (uint64_t)(number / ipg_) * fpg_;
        const uint32_t index = number % ipg_;
        const uint64_t at = (group_at + iblkno_ + (uint64_t)(index / inopb_) * frag_) * fsize_ + (uint64_t)(index % inopb_) * 256;
        uint8_t raw[256];
        if (!read(at, raw, sizeof raw)) return false;
        in->mode = le16(raw);
        in->size = le64(raw + 16);
        for (unsigned i = 0; i < kDirect; i++) in->direct[i] = le64(raw + 112 + 8 * i);
        for (unsigned i = 0; i < 3; i++) in->indirect[i] = le64(raw + 208 + 8 * i);
        return true;
    }

    /* The fragment address of block `n` of a file; 0 is a hole. */
    bool block(const Inode& in, uint64_t n, uint64_t* address)
    {
        if (n < kDirect) {
            *address = in.direct[n];
            return true;
        }
        n -= kDirect;
        uint64_t span = 1;   /* blocks under one entry at this level */
        for (unsigned level = 0; level < 3; level++) {
            const uint64_t under = span * nindir_;
            if (n < under) {
                uint64_t at = in.indirect[level];
                for (unsigned down = 0;; down++) {
                    if (!at) {
                        *address = 0;
                        return true;
                    }
                    const uint8_t* table = indirect(at, level - down);
                    if (!table) return false;
                    at = le64(table + 8 * (size_t)(n / span));
                    n %= span;
                    if (down == level) break;
                    span /= nindir_;
                }
                *address = at;
                return true;
            }
            n -= under;
            span = under;
        }
        return false;   /* past what three levels reach */
    }

    /* `n` bytes of a file from byte `at`, which is on a block boundary. */
    bool file_read(const Inode& in, uint64_t at, uint8_t* to, size_t n)
    {
        while (n) {
            uint64_t address = 0;
            if (!block(in, at / bsize_, &address)) return false;
            const size_t take = (size_t)std::min<uint64_t>(n, bsize_);
            if (!address) memset(to, 0, take);
            else if (address >= fragments_ || !read(address * fsize_, to, take)) return false;
            to += take;
            at += take;
            n -= take;
        }
        return true;
    }

private:
    /* An indirect block, kept: one a level is enough for a file read in order. */
    const uint8_t* indirect(uint64_t address, unsigned slot)
    {
        if (slot >= 3 || address >= fragments_) return nullptr;
        if (kept_at_[slot] != address || kept_[slot].empty()) {
            kept_[slot].resize(bsize_);
            if (!read(address * fsize_, kept_[slot].data(), bsize_)) return nullptr;
            kept_at_[slot] = address;
        }
        return kept_[slot].data();
    }

    std::ifstream f_;
    uint32_t iblkno_ = 0, ncg_ = 0, bsize_ = 0, fsize_ = 0, nindir_ = 0, inopb_ = 0, ipg_ = 0, fpg_ = 0, frag_ = 0;
    uint64_t fragments_ = 0;
    std::vector<uint8_t> kept_[3];
    uint64_t kept_at_[3] = { 0, 0, 0 };
};

/* Every regular file of the image under the directory `number`: its path and
 * its inode number. Empty directories are let through; anything that is
 * neither a file nor a directory is an error. */
bool walk(Image& image, uint32_t number, const std::string& at, std::map<std::string, uint32_t>* found, unsigned depth,
          std::string* err)
{
    Inode dir;
    if (depth > 64 || !image.inode(number, &dir) || !dir.directory() || dir.size > (64u << 20)) {
        *err = "the directory " + (at.empty() ? std::string("/") : at) + " of the image cannot be read";
        return false;
    }
    std::vector<uint8_t> data((size_t)((dir.size + image.block_size() - 1) / image.block_size()) * image.block_size());
    if (!image.file_read(dir, 0, data.data(), data.size())) {
        *err = "the directory " + (at.empty() ? std::string("/") : at) + " of the image cannot be read";
        return false;
    }
    for (size_t p = 0; p + 8 <= dir.size;) {
        const uint32_t ino = le32(&data[p]);
        const uint16_t reclen = le16(&data[p + 4]);
        const uint8_t type = data[p + 6], namlen = data[p + 7];
        if (reclen < 8 || (reclen & 3) || p + reclen > data.size() || 8u + namlen > reclen) {
            *err = "a directory entry in " + (at.empty() ? std::string("/") : at) + " of the image is not one";
            return false;
        }
        const std::string name((const char*)&data[p + 8], namlen);
        p += reclen;
        if (!ino || name == "." || name == "..") continue;
        const std::string path = at.empty() ? name : at + "/" + name;
        if (type == 4) {          /* DT_DIR */
            if (path == ".snap") continue;   /* the file system's own, empty */
            if (!walk(image, ino, path, found, depth + 1, err)) return false;
        } else if (type == 8) {   /* DT_REG */
            (*found)[path] = ino;
        } else {
            *err = path + " in the image is neither a file nor a folder";
            return false;
        }
    }
    return true;
}

}  // namespace

bool ps5_title_identity(const fs::path& title_dir, PackageTitle* title)
{
    std::ifstream in(title_dir / "sce_sys" / "param.json", std::ios::binary);
    if (!in) return false;
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    title->id = json_string(text, "titleId");
    title->name = json_string(text, "titleName");
    title->version = json_string(text, "contentVersion");
    return !title->id.empty();
}

bool package_write_ps5_image(const std::vector<PackageFile>& files, const PackageTitle& title, const fs::path& out,
                             const PackageProgress& progress, std::string* err)
{
    std::error_code ec;
    std::vector<std::string> command = ufs2tool(err);
    if (command.empty()) return false;
    uint64_t total = 0;
    for (const PackageFile& f : files) total += f.size;

    const fs::path stage = (title.work.empty() ? out.parent_path() / (title.id + ".work") : title.work) / "stage";
    std::vector<fs::path> links;
    if (progress && !progress(0, total, "staging the title's folder")) return false;
    if (!package_stage(files, stage, &links, err)) {
        std::string ignored;
        package_unstage(stage, links, &ignored);
        return false;
    }
    {
        std::ofstream mark(stage / kImageMark, std::ios::binary);
        mark << "A title's content as an image: the title writes nothing here.\n"
             << title.id << " " << title.version << ", " << files.size() << " files, " << total << " bytes\n";
    }
    const char* slack = getenv("DOD3_PS5_IMAGE_SLACK");   /* free blocks, percent */
    const std::string free_blocks = std::string(slack && *slack ? slack : "5") + "%";
#ifdef _WIN32
    _putenv_s("DOTNET_ROLL_FORWARD", "Major");   /* the tool is built for .NET 8; any later one runs it */
#else
    setenv("DOTNET_ROLL_FORWARD", "Major", 1);
#endif
    fs::remove(out, ec);
    for (const char* a : { "makefs", "-S", "4096", "-b" }) command.push_back(a);
    command.push_back(free_blocks);
    for (const char* a : { "-t", "ffs", "-o", "version=2,bsize=32768,fsize=4096,minfree=0,softupdates=0,optimization=space" })
        command.push_back(a);
    command.push_back(utf8(out));
    command.push_back(utf8(stage));
    if (progress) progress(0, total, "writing the image (UFS2Tool makefs)");
    const bool made = package_run(command, err);
    std::string unstage_err;
    const bool unstaged = package_unstage(stage, links, &unstage_err);
    if (unstaged) fs::remove(stage.parent_path(), ec);   /* the work folder too, if nothing else is in it */
    if (!made || !fs::is_regular_file(out, ec)) {
        if (made) *err = "UFS2Tool wrote no image";
        fs::remove(out, ec);
        return false;
    }
    if (!unstaged) {
        *err = unstage_err;   /* the image is whole; say what is left behind */
        return false;
    }
    if (progress && !progress(total, total, "the image is written")) {
        fs::remove(out, ec);
        return false;
    }
    return true;
}

bool package_verify_ps5_image(const std::vector<PackageFile>& files, const PackageTitle&, const fs::path& image_path,
                              const PackageProgress& progress, std::string* err)
{
    const char* const extra[] = { kImageMark };   /* what the writer adds itself */
    Image image;
    if (!image.open(image_path, err)) return false;
    std::error_code ec;
    if (image.bytes() > fs::file_size(image_path, ec)) {
        *err = "the image file is shorter than the file system in it";
        return false;
    }
    std::map<std::string, uint32_t> found;
    if (!walk(image, kRootInode, "", &found, 0, err)) return false;

    uint64_t total = 0, done = 0;
    for (const PackageFile& f : files) total += f.size;
    const std::set<std::string> added(std::begin(extra), std::end(extra));
    std::set<std::string> listed;
    const size_t chunk = (size_t)image.block_size() * 32;
    std::vector<uint8_t> have(chunk), want(chunk);
    for (const PackageFile& f : files) {
        listed.insert(f.path);
        const auto it = found.find(f.path);
        if (it == found.end()) {
            *err = f.path + " is not in the image";
            return false;
        }
        Inode in;
        if (!image.inode(it->second, &in) || !in.regular()) {
            *err = f.path + " in the image is not a file";
            return false;
        }
        std::ifstream source(f.source, std::ios::binary);
        if (!source) {
            *err = "cannot open " + utf8(f.source) + " to compare";
            return false;
        }
        const uint64_t size = (uint64_t)fs::file_size(f.source, ec);
        if (in.size != size) {
            *err = f.path + " has " + std::to_string(in.size) + " bytes in the image and " + std::to_string(size) + " on this computer";
            return false;
        }
        for (uint64_t at = 0; at < size; at += chunk) {
            const size_t n = (size_t)std::min<uint64_t>(chunk, size - at);
            source.read((char*)want.data(), (std::streamsize)n);
            if ((size_t)source.gcount() != n || !image.file_read(in, at, have.data(), n)) {
                *err = f.path + " could not be read back at byte " + std::to_string(at);
                return false;
            }
            if (memcmp(have.data(), want.data(), n) != 0) {
                size_t i = 0;
                while (have[i] == want[i]) i++;
                *err = f.path + " differs from its source at byte " + std::to_string(at + i);
                return false;
            }
            done += n;
            if (progress && !progress(done, total, "reading the image back")) {
                *err = "stopped";
                return false;
            }
        }
    }
    for (const auto& [path, number] : found)
        if (!listed.count(path) && !added.count(path)) {
            *err = path + " is in the image and was not asked for";
            return false;
        }
    for (const std::string& path : added)
        if (!found.count(path)) {
            *err = path + " is not in the image";
            return false;
        }
    if (progress) progress(total, total, "read back (" + image.shape() + ")");
    return true;
}

}  // namespace dod3setup
