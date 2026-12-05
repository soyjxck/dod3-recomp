/* The text work of the Linux side of src/os/device_desktop.cpp, apart from the
 * system calls so that it can be checked on any system (dod3 --scan
 * --selftest): where the user's downloads and desktop folders are
 * (~/.config/user-dirs.dirs), which device a mount point is of
 * (/proc/self/mounts), and what kind of storage that device is. */
#pragma once
#include <string>

namespace dod3setup {
namespace places {

/* One of the XDG user folders ("XDG_DOWNLOAD_DIR") from the text of
 * user-dirs.dirs: lines NAME="$HOME/..." or NAME="/...". "" if the file does
 * not name it, or names something that is not a whole path. */
inline std::string xdg_user_dir(const std::string& text, const std::string& key, const std::string& home)
{
    std::string found;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        size_t i = 0;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) i++;
        if (line.compare(i, key.size(), key) != 0 || i + key.size() >= line.size() || line[i + key.size()] != '=') continue;
        std::string v = line.substr(i + key.size() + 1);
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        std::string out;   /* \" \\ \$ as the shell reads them inside quotes */
        for (size_t k = 0; k < v.size(); k++) {
            if (v[k] == '\\' && k + 1 < v.size()) k++;
            out += v[k];
        }
        if (out.compare(0, 5, "$HOME") == 0)
            out = home + out.substr(5);
        else if (out.compare(0, 7, "${HOME}") == 0)
            out = home + out.substr(7);
        while (out.size() > 1 && out.back() == '/') out.pop_back();
        /* (a folder set to the home folder itself means "none": xdg-user-dirs writes that for a missing one) */
        found = !out.empty() && out[0] == '/' && out != home ? out : std::string();
    }
    return found;
}

/* A field of /proc/self/mounts as the path it stands for: a space is \040 there, and so on. */
inline std::string mounts_unescape(const std::string& s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 3 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '3' && s[i + 2] >= '0' && s[i + 2] <= '7' &&
            s[i + 3] >= '0' && s[i + 3] <= '7') {
            out += (char)((s[i + 1] - '0') * 64 + (s[i + 2] - '0') * 8 + (s[i + 3] - '0'));
            i += 3;
        } else
            out += s[i];
    }
    return out;
}

/* The device mounted at `mount_point` ("/dev/mmcblk0p1"), from the text of
 * /proc/self/mounts: the last line for it, which is the one on top. "" if
 * nothing is mounted exactly there. */
inline std::string mount_device(const std::string& mounts, const std::string& mount_point)
{
    std::string found;
    for (size_t at = 0; at < mounts.size();) {
        size_t end = mounts.find('\n', at);
        if (end == std::string::npos) end = mounts.size();
        const std::string line = mounts.substr(at, end - at);
        at = end + 1;
        const size_t a = line.find(' ');
        const size_t b = a == std::string::npos ? a : line.find(' ', a + 1);
        if (b == std::string::npos) continue;
        if (mounts_unescape(line.substr(a + 1, b - a - 1)) == mount_point) found = mounts_unescape(line.substr(0, a));
    }
    return found;
}

enum class Storage { SdCard, Usb, Other };

/* What a block device is: an SD card (/dev/mmcblk...), a disk on a USB bus
 * (/dev/sd... whose /sys/class/block entry leads through a usb device:
 * `sys_path` is where that link points), or something else. */
inline Storage storage_kind(const std::string& device, const std::string& sys_path)
{
    const size_t sl = device.rfind('/');
    const std::string name = sl == std::string::npos ? device : device.substr(sl + 1);
    if (name.compare(0, 6, "mmcblk") == 0) return Storage::SdCard;
    if (name.compare(0, 2, "sd") == 0 && sys_path.find("/usb") != std::string::npos) return Storage::Usb;
    return Storage::Other;
}

}  // namespace places
}  // namespace dod3setup
