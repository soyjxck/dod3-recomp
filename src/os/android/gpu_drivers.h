/*
 * Custom Vulkan drivers on Android: the packages under the app's
 * files/drivers/<name> (a meta.json, the driver's .so and the libraries it
 * needs), their import from a .zip, and the download of a release's asset
 * from the repositories that publish AdrenoTools packages.
 *
 * The renderer loads the selected one through libadrenotools
 * (ps3recomp/libs/video/rsx_vulkan_engine.c): RSX_VULKAN_DRIVER names the
 * folder. Only this platform's code touches JNI and the network; the
 * launcher's panel is the only caller.
 */
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace dod3drivers {

struct Driver {
    std::string id;          /* the folder under files/drivers */
    std::string dir;         /* its full path */
    std::string name;        /* meta.json's name, or the folder's */
    std::string description;
    std::string author;
    std::string vendor;
    std::string version;     /* meta.json's driverVersion */
    std::string package;     /* meta.json's packageVersion */
    std::string library;     /* the .so the renderer loads */
    int min_api = 0;
    uint64_t bytes = 0;
    bool valid = false;
    std::string error;       /* why it cannot be used, when valid is false */
};

struct Repo {
    const char* slug;        /* owner/repository on GitHub */
    const char* name;
    const char* about;
};

struct Asset {
    std::string repo;        /* owner/repository it came from */
    std::string tag;         /* its release's tag_name */
    std::string name;        /* the asset's file name */
    std::string url;         /* browser_download_url */
    uint64_t size = 0;
    std::string digest;
};

const std::vector<Repo>& repositories();

/* The device's GPU: Qualcomm's Adreno, which is what SGSR2 and Adreno Turbo
 * are for. Read from the system's own properties (/dev/kgsl-3d0 for the
 * turbo ioctl), once per run. */
bool adreno_gpu();
bool sgsr2_supported();       /* Adreno: SGSR2 is Qualcomm's upscaler */
bool adreno_turbo_supported(); /* /dev/kgsl-3d0: the kernel interface it sets */

/* DOD3_ADRENO_TURBO=1: hold the GPU at its highest clocks while in the
 * foreground, suspend when backgrounded, and let go when the process ends.
 * Nothing on a device without KGSL. */
void apply_adreno_turbo();
void boost_adreno_turbo_reapply(void);
void tick_adreno_turbo(uint64_t now_us);
void suspend_adreno_turbo();
void release_adreno_turbo();

/* What is under files/drivers, read now. */
std::vector<Driver> installed();

/* A package's .zip (a plain path or a document picker's content:// URI) into
 * files/drivers/<a new folder>. The archive's .so files and meta.json are
 * flattened into it; nothing outside the package's folder is written. */
bool import_zip(const std::filesystem::path& zip, Driver* out, std::string* err);

bool remove_driver(const Driver& d, std::string* err);

/* DOD3_DRIVER_FETCH=owner/repo[:part of an asset's name]: download that
 * repository's first matching .zip asset and install it, without the panel.
 * The launcher calls it at start, before its first frame. */
bool download_from(const std::string& spec, Driver* out, std::string* err);

/* One background operation at a time: a repository's releases, a package's
 * import, or an asset's download followed by its import. The UI starts it and
 * reads the state while it runs; the thread stops at the Job's destruction. */
class Job {
public:
    enum class State { Idle, Running, Done, Failed };
    enum class Kind { None, Releases, Import, Download };

    Job();
    ~Job();
    Job(const Job&) = delete;
    Job& operator=(const Job&) = delete;

    bool start_releases(const std::string& slug);
    bool start_import(const std::filesystem::path& zip);
    bool start_download(const Asset& asset);

    bool busy() const;
    State state() const;
    Kind kind() const;
    std::string error() const;
    std::string status() const;   /* a sentence for the panel */
    float progress() const;       /* 0..1, negative when unknown */

    std::vector<Asset> assets() const;   /* Releases: the .zip assets found */
    Driver driver() const;               /* Import / Download: what was installed */

    void clear();   /* back to Idle (joins a finished thread) */
    void cancel();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace dod3drivers
