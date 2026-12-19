/*
 * Custom GPU drivers on Android: see gpu_drivers.h.
 *
 * A package is a folder under files/drivers/<id>: meta.json (the AdrenoTools
 * driver package format), the driver's Vulkan .so and the .so files it needs,
 * flattened there by import_zip. driver.txt repeats meta.json's libraryName
 * for the renderer, which is C and only needs that one name.
 *
 * The network is Android's own java.net.HttpURLConnection, called through JNI:
 * the app already has INTERNET for the achievements, and its TLS and proxy
 * settings are the system's. Nothing here runs on the launcher's thread: Job's
 * thread does the request, and the panel reads its state.
 */
#include "os/android/gpu_drivers.h"

#include "install/device.h"
#include "install/zip.h"
#include "install/iso.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_system.h>
#include <android/log.h>
#include <jni.h>
#include <sys/system_properties.h>

#include <cJSON.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <system_error>
#include <thread>
#include <time.h>
#include <unistd.h>

namespace dod3drivers {

namespace fs = std::filesystem;

extern "C" const char* dod3_linux_data_dir(void);   /* src/os/linux/setup_linux.cpp */

namespace {

const char kTag[] = "dod3drivers";

void logi(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    __android_log_vprint(ANDROID_LOG_INFO, kTag, fmt, ap);
    va_end(ap);
}

void loge(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    __android_log_vprint(ANDROID_LOG_ERROR, kTag, fmt, ap);
    va_end(ap);
}

/* ---- files ------------------------------------------------------------------ */

fs::path drivers_root()
{
    const char* data = dod3_linux_data_dir();
    if (!data || !*data) return {};
    return fs::path(data) / "drivers";
}

std::string lower(std::string s)
{
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool ends_with_ci(const std::string& s, const char* tail)
{
    const size_t n = strlen(tail);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; i++)
        if (std::tolower((unsigned char)s[s.size() - n + i]) != std::tolower((unsigned char)tail[i])) return false;
    return true;
}

std::string read_file(const fs::path& p, size_t limit = 1u << 20)
{
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    std::string s;
    s.resize(limit);
    in.read(s.data(), (std::streamsize)s.size());
    s.resize((size_t)in.gcount());
    return s;
}

bool write_file(const fs::path& p, const std::string& s)
{
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(s.data(), (std::streamsize)s.size());
    return (bool)out;
}

/* A folder name from a driver's name: lower-case ASCII letters and digits, a
 * dash for everything else, at most 48 characters. */
std::string folder_name(const std::string& name)
{
    std::string out;
    bool dash = false;
    for (unsigned char c : name) {
        if (std::isalnum(c) && c < 0x80) {
            out += (char)std::tolower(c);
            dash = false;
        } else if (!out.empty() && !dash) {
            out += '-';
            dash = true;
        }
        if (out.size() >= 48) break;
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? "driver" : out;
}

fs::path unique_dir(const fs::path& root, const std::string& base)
{
    fs::path p = root / base;
    for (int n = 2; fs::exists(p); n++) p = root / (base + "-" + std::to_string(n));
    return p;
}

uint64_t dir_bytes(const fs::path& dir)
{
    uint64_t n = 0;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec)) n += it->file_size(ec);
    return n;
}

/* ---- meta.json --------------------------------------------------------------- */

const char* json_str(const cJSON* o, const char* key)
{
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : nullptr;
}

bool read_meta(const fs::path& dir, Driver* d)
{
    const std::string text = read_file(dir / "meta.json");
    if (text.empty()) return false;
    cJSON* root = cJSON_ParseWithLength(text.data(), text.size());
    if (!root) return false;
    if (const char* v = json_str(root, "name")) d->name = v;
    if (const char* v = json_str(root, "description")) d->description = v;
    if (const char* v = json_str(root, "author")) d->author = v;
    if (const char* v = json_str(root, "vendor")) d->vendor = v;
    if (const char* v = json_str(root, "driverVersion")) d->version = v;
    if (const char* v = json_str(root, "packageVersion")) d->package = v;
    if (const char* v = json_str(root, "libraryName")) d->library = v;
    if (const cJSON* v = cJSON_GetObjectItemCaseSensitive(root, "minApi"); cJSON_IsNumber(v)) d->min_api = v->valueint;
    cJSON_Delete(root);
    return true;
}

std::string library_from_dir(const fs::path& dir)
{
    std::error_code ec;
    std::string fallback;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string n = it->path().filename().string();
        if (!ends_with_ci(n, ".so")) continue;
        if (fallback.empty()) fallback = n;
        if (lower(n).find("vulkan") != std::string::npos) return n;
    }
    return fallback;
}

/* A folder under files/drivers as a Driver. */
Driver read_driver_dir(const fs::path& dir)
{
    Driver d;
    d.id = dir.filename().string();
    d.dir = dir.string();
    d.bytes = dir_bytes(dir);
    const bool meta = read_meta(dir, &d);
    if (d.name.empty()) d.name = d.id;
    if (d.library.empty()) {
        const std::string from_file = read_file(dir / "driver.txt", 512);
        if (!from_file.empty()) d.library = from_file.substr(0, from_file.find_first_of("\r\n"));
    }
    if (d.library.empty()) d.library = library_from_dir(dir);
    if (d.library.empty()) {
        d.error = "no Vulkan driver library";
        return d;
    }
    if (d.library.find('/') != std::string::npos || d.library.find('\\') != std::string::npos) {
        d.error = "the package's library name has a folder in it";
        return d;
    }
    std::error_code ec;
    if (!fs::is_regular_file(dir / d.library, ec)) {
        d.error = "the library named in " + std::string(meta ? "meta.json" : "driver.txt") + " is not there";
        return d;
    }
    d.valid = true;
    return d;
}

/* ---- JNI -------------------------------------------------------------------- */

JNIEnv* jni() { return (JNIEnv*)SDL_GetAndroidJNIEnv(); }

bool jni_clear(JNIEnv* env, std::string* err)
{
    if (!env->ExceptionCheck()) return false;
    std::string text = "the Java call failed";
    if (jthrowable t = env->ExceptionOccurred()) {
        env->ExceptionClear();
        jclass tc = env->FindClass("java/lang/Throwable");
        if (tc) {
            jmethodID ts = env->GetMethodID(tc, "toString", "()Ljava/lang/String;");
            if (ts) {
                if (jstring s = (jstring)env->CallObjectMethod(t, ts)) {
                    if (const char* c = env->GetStringUTFChars(s, nullptr)) {
                        text = c;
                        env->ReleaseStringUTFChars(s, c);
                    }
                    env->DeleteLocalRef(s);
                }
            }
            env->DeleteLocalRef(tc);
        }
        env->DeleteLocalRef(t);
    } else {
        env->ExceptionClear();
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (err) *err = text;
    return true;
}

std::string jstring_text(JNIEnv* env, jstring s)
{
    if (!s) return {};
    const char* c = env->GetStringUTFChars(s, nullptr);
    std::string out = c ? c : "";
    if (c) env->ReleaseStringUTFChars(s, c);
    return out;
}

/* Android's HttpURLConnection: a URL's bytes into `out`, or into `file`.
 * `progress(done, total)` returns false to stop. */
bool http_get(const std::string& url, std::string* out, FILE* file,
              const std::function<bool(uint64_t, uint64_t)>& progress, std::atomic<bool>* cancel,
              std::string* err, uint64_t expected = 0)
{
    JNIEnv* env = jni();
    if (!env) {
        *err = "no Android runtime";
        return false;
    }
    if (env->PushLocalFrame(64) != 0) {
        env->ExceptionClear();
        *err = "no local references";
        return false;
    }
    bool ok = false;
    jobject conn = nullptr;
    jobject stream = nullptr;
    auto done = [&] {
        if (stream) env->DeleteLocalRef(stream);
        if (conn) env->DeleteLocalRef(conn);
        env->PopLocalFrame(nullptr);
    };

    jclass url_class = env->FindClass("java/net/URL");
    if (!url_class || jni_clear(env, err)) {
        if (err->empty()) *err = "URL is not available";
        done();
        return false;
    }
    jmethodID url_ctor = env->GetMethodID(url_class, "<init>", "(Ljava/lang/String;)V");
    jmethodID open = env->GetMethodID(url_class, "openConnection", "()Ljava/net/URLConnection;");
    if (!url_ctor || !open || jni_clear(env, err)) {
        if (err->empty()) *err = "URL is not available";
        done();
        return false;
    }
    jstring jurl = env->NewStringUTF(url.c_str());
    jobject url_obj = env->NewObject(url_class, url_ctor, jurl);
    env->DeleteLocalRef(jurl);
    if (!url_obj || jni_clear(env, err)) {
        if (err->empty()) *err = "the address is not valid";
        done();
        return false;
    }
    conn = env->CallObjectMethod(url_obj, open);
    env->DeleteLocalRef(url_obj);
    if (!conn || jni_clear(env, err)) {
        if (err->empty()) *err = "no connection";
        done();
        return false;
    }

    jclass http = env->FindClass("java/net/HttpURLConnection");
    jclass uconn = env->FindClass("java/net/URLConnection");
    if (!http || !uconn || jni_clear(env, err)) {
        if (err->empty()) *err = "HttpURLConnection is not available";
        done();
        return false;
    }
    auto call_void = [&](const char* name, const char* sig, int v) {
        jmethodID m = env->GetMethodID(http, name, sig);
        if (m) env->CallVoidMethod(conn, m, v);
    };
    call_void("setConnectTimeout", "(I)V", 15000);
    call_void("setReadTimeout", "(I)V", 30000);
    call_void("setInstanceFollowRedirects", "(Z)V", 1);
    jmethodID set_prop = env->GetMethodID(uconn, "setRequestProperty", "(Ljava/lang/String;Ljava/lang/String;)V");
    if (set_prop) {
        jstring k = env->NewStringUTF("User-Agent");
        jstring v = env->NewStringUTF("dod3-recomp");
        env->CallVoidMethod(conn, set_prop, k, v);
        env->DeleteLocalRef(k);
        env->DeleteLocalRef(v);
        jstring ka = env->NewStringUTF("Accept");
        jstring va = env->NewStringUTF("application/vnd.github+json, application/octet-stream, */*");
        env->CallVoidMethod(conn, set_prop, ka, va);
        env->DeleteLocalRef(ka);
        env->DeleteLocalRef(va);
    }
    if (jni_clear(env, err)) {
        done();
        return false;
    }

    jmethodID get_code = env->GetMethodID(http, "getResponseCode", "()I");
    if (!get_code || jni_clear(env, err)) {
        if (err->empty()) *err = "the request failed";
        done();
        return false;
    }
    const jint code = env->CallIntMethod(conn, get_code);
    if (jni_clear(env, err)) {
        done();
        return false;
    }
    if (code < 200 || code >= 300) {
        /* GitHub's message, when the body has one */
        std::string body;
        jmethodID get_err = env->GetMethodID(http, "getErrorStream", "()Ljava/io/InputStream;");
        jni_clear(env, err);
        jmethodID read = nullptr;
        jclass is_class = env->FindClass("java/io/InputStream");
        if (is_class) read = env->GetMethodID(is_class, "read", "([B)I");
        if (!jni_clear(env, err) && get_err && read) {
            jobject es = env->CallObjectMethod(conn, get_err);
            if (!jni_clear(env, err) && es) {
                jbyteArray buf = env->NewByteArray(8192);
                while (!jni_clear(env, err) && buf && body.size() < 8192) {
                    const jint n = env->CallIntMethod(es, read, buf);
                    if (jni_clear(env, err) || n <= 0) break;
                    std::string part((size_t)n, '\0');
                    env->GetByteArrayRegion(buf, 0, n, (jbyte*)part.data());
                    if (jni_clear(env, err)) break;
                    body += part;
                }
                if (buf) env->DeleteLocalRef(buf);
                env->DeleteLocalRef(es);
            }
        }
        jni_clear(env, err);
        std::string message;
        if (cJSON* j = cJSON_ParseWithLength(body.data(), body.size())) {
            if (const char* m = json_str(j, "message")) message = m;
            cJSON_Delete(j);
        }
        *err = "HTTP " + std::to_string((int)code) + (message.empty() ? "" : ": " + message);
        done();
        return false;
    }

    jmethodID get_len = env->GetMethodID(http, "getContentLengthLong", "()J");
    uint64_t total = 0;
    if (get_len) {
        const jlong l = env->CallLongMethod(conn, get_len);
        if (l > 0) total = (uint64_t)l;
        env->ExceptionClear();
    }
    jmethodID get_in = env->GetMethodID(http, "getInputStream", "()Ljava/io/InputStream;");
    if (!get_in || jni_clear(env, err)) {
        if (err->empty()) *err = "no response";
        done();
        return false;
    }
    stream = env->CallObjectMethod(conn, get_in);
    if (!stream || jni_clear(env, err)) {
        if (err->empty()) *err = "no response";
        done();
        return false;
    }
    jclass is_class = env->FindClass("java/io/InputStream");
    jmethodID read = is_class ? env->GetMethodID(is_class, "read", "([B)I") : nullptr;
    jbyteArray buf = read ? env->NewByteArray(65536) : nullptr;
    if (jni_clear(env, err) || !buf) {
        *err = "no read buffer";
        done();
        return false;
    }

    uint64_t got = 0;
    for (;;) {
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            *err = "cancelled";
            break;
        }
        const jint n = env->CallIntMethod(stream, read, buf);
        if (jni_clear(env, err)) break;
        if (n < 0) {
            ok = true;
            break;
        }
        if (n == 0) continue;
        std::string part((size_t)n, '\0');
        env->GetByteArrayRegion(buf, 0, n, (jbyte*)part.data());
        if (jni_clear(env, err)) break;
        if (file) {
            if (part.size() > expected - got) {
                *err = "driver download exceeds advertised size";
                break;
            }
            if (fwrite(part.data(), 1, part.size(), file) != part.size()) {
                *err = "could not write the file";
                break;
            }
        } else if (out) {
            out->append(part);
        }
        got += (uint64_t)n;
        if (progress && !progress(got, total)) {
            *err = "cancelled";
            break;
        }
    }
    env->DeleteLocalRef(buf);
    if (ok && file && fflush(file) != 0) {
        *err = "could not write the file";
        ok = false;
    }
    jmethodID disconnect = env->GetMethodID(http, "disconnect", "()V");
    if (disconnect) env->CallVoidMethod(conn, disconnect);
    env->ExceptionClear();
    done();
    return ok;
}

/* ---- Android's folders ------------------------------------------------------ */

}  // namespace

/* The app's nativeLibraryDir, where the installer puts libmain_hook.so and
 * libhook_impl.so (libadrenotools creates its linker namespace there). */
extern "C" const char* dod3_android_native_lib_dir(void)
{
    static std::string dir;
    if (!dir.empty()) return dir.c_str();
    if (JNIEnv* env = jni()) {
        if (env->PushLocalFrame(16) == 0) {
            jobject act = (jobject)SDL_GetAndroidActivity();
            if (act) {
                jclass ac = env->GetObjectClass(act);
                jmethodID ai_m = ac ? env->GetMethodID(ac, "getApplicationInfo",
                                                       "()Landroid/content/pm/ApplicationInfo;") : nullptr;
                jobject ai = ai_m ? env->CallObjectMethod(act, ai_m) : nullptr;
                if (env->ExceptionCheck()) env->ExceptionClear();
                jclass aic = env->FindClass("android/content/pm/ApplicationInfo");
                jfieldID f = aic && ai ? env->GetFieldID(aic, "nativeLibraryDir", "Ljava/lang/String;") : nullptr;
                if (f) {
                    jstring s = (jstring)env->GetObjectField(ai, f);
                    dir = jstring_text(env, s);
                    if (s) env->DeleteLocalRef(s);
                }
                if (aic) env->DeleteLocalRef(aic);
                if (ai) env->DeleteLocalRef(ai);
                if (ac) env->DeleteLocalRef(ac);
                env->DeleteLocalRef(act);
            }
            env->PopLocalFrame(nullptr);
        }
    }
    if (dir.empty()) {
        /* The fallback: the folder of the libmain.so mapping. */
        if (FILE* f = fopen("/proc/self/maps", "rb")) {
            char line[4096];
            while (fgets(line, sizeof line, f)) {
                char* p = strstr(line, "libmain.so");
                if (!p) continue;
                char* slash = p;
                while (slash > line && slash[-1] != ' ' && slash[-1] != '\t') slash--;
                char* end = strrchr(slash, '/');
                if (end && end > slash) {
                    dir.assign(slash, (size_t)(end - slash));
                    break;
                }
            }
            fclose(f);
        }
    }
    return dir.c_str();
}

namespace {

/* ---- the repositories ------------------------------------------------------- */

std::string api_url(const std::string& slug)
{
    return "https://api.github.com/repos/" + slug + "/releases?per_page=10";
}

/* GitHub's releases, the .zip assets flattened into one list. */
bool fetch_releases(const std::string& slug, std::vector<Asset>* out, std::string* err,
                    std::atomic<bool>* cancel)
{
    std::string body;
    if (!http_get(api_url(slug), &body, nullptr, nullptr, cancel, err)) return false;
    cJSON* root = cJSON_ParseWithLength(body.data(), body.size());
    if (!root) {
        *err = "GitHub's answer could not be read";
        return false;
    }
    if (!cJSON_IsArray(root)) {
        cJSON_Delete(root);
        *err = "GitHub's answer was not a list of releases";
        return false;
    }
    int n = 0;
    const cJSON* rel = nullptr;
    cJSON_ArrayForEach(rel, root) {
        const char* tag = json_str(rel, "tag_name");
        const cJSON* assets = cJSON_GetObjectItemCaseSensitive(rel, "assets");
        const cJSON* a = nullptr;
        cJSON_ArrayForEach(a, assets) {
            const char* name = json_str(a, "name");
            const char* url = json_str(a, "browser_download_url");
            if (!name || !url || !ends_with_ci(name, ".zip")) continue;
            if (strstr(name, ".sha256") || strstr(name, ".tar.")) continue;
            Asset as;
            as.repo = slug;
            as.tag = tag ? tag : "";
            as.name = name;
            as.url = url;
            if (const cJSON* sz = cJSON_GetObjectItemCaseSensitive(a, "size"); cJSON_IsNumber(sz) &&
                sz->valuedouble > 0 && sz->valuedouble <= 9007199254740991.0)
                as.size = (uint64_t)sz->valuedouble;
            if (const char* digest = json_str(a, "digest")) as.digest = digest;
            out->push_back(std::move(as));
            if (++n >= 80) break;
        }
        if (n >= 80) break;
    }
    cJSON_Delete(root);
    return true;
}

/* ---- import ----------------------------------------------------------------- */

std::atomic<uint64_t> g_stage_seq{ 0 };

bool clean_relative(const std::string& in, std::string* out)
{
    std::string s = in;
    for (char& c : s)
        if (c == '\\') c = '/';
    while (s.rfind("./", 0) == 0) s.erase(0, 2);
    if (s.empty() || s[0] == '/' || s.find(':') != std::string::npos) return false;
    size_t at = 0;
    while (at <= s.size()) {
        const size_t e = s.find('/', at);
        const std::string part = s.substr(at, e == std::string::npos ? std::string::npos : e - at);
        if (part == "..") return false;
        if (e == std::string::npos) break;
        at = e + 1;
    }
    *out = s;
    return true;
}

bool is_elf(const fs::path& p)
{
    unsigned char m[4] = {};
    if (FILE* f = fopen(p.string().c_str(), "rb")) {
        const size_t n = fread(m, 1, sizeof m, f);
        fclose(f);
        return n == 4 && m[0] == 0x7f && m[1] == 'E' && m[2] == 'L' && m[3] == 'F';
    }
    return false;
}

}  // namespace

const std::vector<Repo>& repositories()
{
    static const std::vector<Repo> repos = {
        { "K11MCH1/AdrenoToolsDrivers", "AdrenoTools Drivers",
          "Qualcomm's Adreno drivers, packaged for AdrenoTools. The largest catalog." },
        { "StevenMXZ/Adreno-Tools-Drivers", "Adreno Tools Drivers",
          "Qualcomm and Turnip drivers from StevenMXZ." },
        { "MrPurple666/purple-turnip", "Purple Turnip",
          "Turnip builds by Mr_Purple_666, tuned for Adreno." },
        { "Droid-Deck/Drivers", "Droid Deck Drivers",
          "Turnip builds for handhelds and phones." },
        { "The412Banner/Banners-Turnip", "Banner's Turnip",
          "Turnip builds and tests by The412Banner." },
        { "nihui/mesa-turnip-android-driver", "nihui's Turnip",
          "Mesa Turnip for Android, built by nihui." },
        { "bmdhacks/armsx2-turnip", "ARM SX2 Turnip",
          "Turnip builds for ARM GPUs." },
        { "faux123/turnip-faux123-driver", "faux123's Turnip",
          "Turnip builds by faux123." },
        { "sherft2607/turnip-adreno722-duo", "Adreno 722 Duo Turnip",
          "Turnip for the Adreno 722." },
        { "AlexSanz0902/turnip-sd865-z", "SD865-Z Turnip",
          "Turnip builds for the Snapdragon 865." },
        { "JimVulkan/mali-panvk", "JimVulkan PanVK (Mali / Immortalis)",
          "Rootless Mesa PanVK over kbase (/dev/mali0) for ARM Mali & Immortalis GPUs." },
        { "FristOneRR/FristOneRR-Panvk-Driver", "FristOneRR PanVK (Mali / Dimensity)",
          "Mesa PanVK driver packages for ARM Mali & MediaTek Dimensity chipsets." },
        { "whitebelyash/AdrenoToolsDrivers", "Mainline Turnip & Gen8 (whitebelyash)",
          "Upstream Turnip and Adreno 8xx / Gen8 builds." },
    };
    return repos;
}

/* third_party/libadrenotools: the KGSL property behind Adreno Turbo (its
 * driver.h declares it in extern "C"). The library is linked into libmain,
 * so this call needs no custom driver loaded. */
extern "C" void adrenotools_set_turbo(bool turbo);

namespace {

std::string lower_prop(const char* name)
{
    char v[PROP_VALUE_MAX] = { 0 };
    __system_property_get(name, v);
    std::string s(v);
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

}  // namespace

bool adreno_gpu()
{
    static std::atomic<int> cached{ -1 };
    int v = cached.load(std::memory_order_relaxed);
    if (v < 0) {
        const std::string egl = lower_prop("ro.hardware.egl");
        const std::string soc = lower_prop("ro.soc.manufacturer");
        v = egl.find("adreno") != std::string::npos || soc == "qti" || soc.find("qualcomm") != std::string::npos;
        cached.store(v, std::memory_order_relaxed);
    }
    return v == 1;
}

bool sgsr2_supported()
{
    const char* v = getenv("DOD3_ALLOW_SGSR2");
    if (v && v[0] == '1') return true;
    return adreno_gpu();
}

/* The renderer (ps3recomp/libs/video/rsx_draw_engine.c) asks this from C. */
extern "C" int dod3_android_sgsr2_supported(void) { return sgsr2_supported() ? 1 : 0; }

namespace {

std::mutex g_turbo_mu;
std::atomic<bool> g_turbo_active{ false };
std::atomic<bool> g_turbo_wanted{ false };
std::atomic<bool> g_turbo_suspended{ false };
std::atomic<uint64_t> g_turbo_next_reapply_us{ 0 };
uint64_t g_turbo_burst_base_us = 0;
int g_turbo_burst_step = 0;

constexpr uint64_t kTurboBurstOffsetsUs[] = { 450000ULL, 1000000ULL, 1600000ULL };
constexpr int kTurboBurstSteps = (int)(sizeof(kTurboBurstOffsetsUs) / sizeof(kTurboBurstOffsetsUs[0]));
constexpr uint64_t kTurboKeepaliveIntervalUs = 2000000ULL;

uint64_t monotonic_us()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

void arm_turbo_schedule_locked(uint64_t now_us)
{
    g_turbo_burst_base_us = now_us;
    g_turbo_burst_step = 0;
    g_turbo_next_reapply_us.store(now_us + kTurboBurstOffsetsUs[0], std::memory_order_release);
}

bool adreno_turbo_enabled()
{
    const char* e = getenv("DOD3_ADRENO_TURBO");
    return e && *e && strcmp(e, "0") != 0 && strcasecmp(e, "off") != 0;
}

}  // namespace

bool adreno_turbo_supported() { return access("/dev/kgsl-3d0", F_OK) == 0; }

void apply_adreno_turbo()
{
    static std::atomic<bool> atexit_done{ false };
    static std::atomic<bool> unsupported_logged{ false };
    if (!adreno_turbo_enabled()) return;
    if (!adreno_turbo_supported()) {
        if (!unsupported_logged.exchange(true, std::memory_order_acq_rel)) {
            logi("Adreno Turbo is not available on this GPU");
            fprintf(stderr, "[drivers] Adreno Turbo is not available on this GPU\n");
        }
        return;
    }
    if (!atexit_done.exchange(true, std::memory_order_acq_rel)) {
        std::atexit(release_adreno_turbo);
    }
    std::lock_guard<std::mutex> lk(g_turbo_mu);
    g_turbo_suspended.store(false, std::memory_order_release);
    g_turbo_wanted.store(true, std::memory_order_release);
    adrenotools_set_turbo(true);
    arm_turbo_schedule_locked(monotonic_us());
    if (!g_turbo_active.exchange(true, std::memory_order_acq_rel)) {
        logi("Adreno Turbo Mode on (the GPU held at its highest clocks)");
        fprintf(stderr, "[drivers] Adreno Turbo Mode on (the GPU held at its highest clocks)\n");
    }
}

void boost_adreno_turbo_reapply(void)
{
    if (!adreno_turbo_enabled() || !adreno_turbo_supported()) return;
    std::lock_guard<std::mutex> lk(g_turbo_mu);
    if (!g_turbo_wanted.load(std::memory_order_acquire) || g_turbo_suspended.load(std::memory_order_acquire)) return;
    adrenotools_set_turbo(true);
    arm_turbo_schedule_locked(monotonic_us());
    if (!g_turbo_active.exchange(true, std::memory_order_acq_rel)) {
        logi("Adreno Turbo Mode on (the GPU held at its highest clocks)");
        fprintf(stderr, "[drivers] Adreno Turbo Mode on (the GPU held at its highest clocks)\n");
    }
}

void tick_adreno_turbo(uint64_t now_us)
{
    if (!g_turbo_wanted.load(std::memory_order_acquire) || g_turbo_suspended.load(std::memory_order_acquire)) return;
    const uint64_t due = g_turbo_next_reapply_us.load(std::memory_order_acquire);
    if (due == 0 || now_us < due) return;

    std::lock_guard<std::mutex> lk(g_turbo_mu);
    if (!g_turbo_wanted.load(std::memory_order_relaxed) || g_turbo_suspended.load(std::memory_order_relaxed)) return;
    const uint64_t locked_due = g_turbo_next_reapply_us.load(std::memory_order_relaxed);
    if (locked_due == 0 || now_us < locked_due) return;
    if (!adreno_turbo_enabled() || !adreno_turbo_supported()) return;

    adrenotools_set_turbo(true);

    g_turbo_burst_step++;
    while (g_turbo_burst_step < kTurboBurstSteps &&
           g_turbo_burst_base_us + kTurboBurstOffsetsUs[g_turbo_burst_step] <= now_us) {
        g_turbo_burst_step++;
    }
    const uint64_t next_us = (g_turbo_burst_step < kTurboBurstSteps)
                                 ? (g_turbo_burst_base_us + kTurboBurstOffsetsUs[g_turbo_burst_step])
                                 : (now_us + kTurboKeepaliveIntervalUs);
    g_turbo_next_reapply_us.store(next_us, std::memory_order_release);
}

void suspend_adreno_turbo()
{
    std::lock_guard<std::mutex> lk(g_turbo_mu);
    g_turbo_suspended.store(true, std::memory_order_release);
    g_turbo_next_reapply_us.store(0, std::memory_order_release);
    if (!adreno_turbo_enabled() || !adreno_turbo_supported()) return;
    adrenotools_set_turbo(false);
    if (g_turbo_active.exchange(false, std::memory_order_acq_rel)) {
        logi("Adreno Turbo Mode suspended");
        fprintf(stderr, "[drivers] Adreno Turbo Mode suspended\n");
    }
}

void release_adreno_turbo()
{
    static std::atomic<bool> released{ false };
    if (released.exchange(true, std::memory_order_acq_rel)) return;
    std::lock_guard<std::mutex> lk(g_turbo_mu);
    g_turbo_wanted.store(false, std::memory_order_release);
    g_turbo_suspended.store(false, std::memory_order_release);
    g_turbo_next_reapply_us.store(0, std::memory_order_release);
    if (!adreno_turbo_enabled() || !adreno_turbo_supported()) return;
    g_turbo_active.store(false, std::memory_order_release);
    adrenotools_set_turbo(false);
    logi("Adreno Turbo Mode off");
    fprintf(stderr, "[drivers] Adreno Turbo Mode off\n");
}

std::vector<Driver> installed()
{
    std::vector<Driver> out;
    const fs::path root = drivers_root();
    if (root.empty()) return out;
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_directory(ec)) continue;
        const std::string name = it->path().filename().string();
        if (name.empty() || name[0] == '.') continue;
        Driver d = read_driver_dir(it->path());
        if (d.name.empty()) d.name = name;
        out.push_back(std::move(d));
    }
    std::sort(out.begin(), out.end(), [](const Driver& a, const Driver& b) {
        if (a.valid != b.valid) return a.valid > b.valid;
        return lower(a.name) < lower(b.name);
    });
    return out;
}

bool import_zip(const fs::path& zip, Driver* out, std::string* err)
{
    std::string e;
    if (err) err->clear();
    /* The document picker's content:// URIs are read through the setup's
     * provider: registering it is what device_mode does. */
    dod3setup::device_mode();
    const fs::path root = drivers_root();
    if (root.empty()) {
        if (err) *err = "the app's files folder is not available";
        return false;
    }
    std::error_code ec;
    fs::create_directories(root, ec);
    const fs::path stage = root / (".import-" + std::to_string((long)getpid()) + "-" +
                                   std::to_string(g_stage_seq.fetch_add(1)));
    fs::remove_all(stage, ec);
    if (!fs::create_directories(stage, ec) || ec) {
        if (err) *err = "could not make a folder for the package";
        return false;
    }
    std::vector<dod3setup::ZipEntry> entries;
    if (!dod3setup::zip_list(zip, &entries, &e)) {
        fs::remove_all(stage, ec);
        if (err) *err = e;
        return false;
    }
    int so_count = 0;
    bool meta_seen = false;
    for (const dod3setup::ZipEntry& ent : entries) {
        if (ent.dir) continue;
        std::string rel;
        if (!clean_relative(ent.name, &rel)) {
            fs::remove_all(stage, ec);
            if (err) *err = "the package has a file outside its folder: " + ent.name;
            return false;
        }
        const std::string base = fs::path(rel).filename().string();
        const bool meta = base == "meta.json";
        const bool so = ends_with_ci(base, ".so");
        if (!meta && !so) continue;
        const fs::path dest = stage / base;
        if (base.size() > 255 || fs::exists(dest, ec) || ec) {
            fs::remove_all(stage, ec);
            if (err) *err = "invalid or duplicate driver filename: " + base;
            return false;
        }
        if (!dod3setup::zip_extract(zip, ent, dest, nullptr, &e)) {
            fs::remove_all(stage, ec);
            if (err) *err = e;
            return false;
        }
        if (meta) meta_seen = true;
        if (so) so_count++;
    }
    if (!so_count) {
        fs::remove_all(stage, ec);
        if (err) *err = "this .zip has no .so driver library in it";
        return false;
    }

    Driver d;
    d.id = stage.filename().string();
    d.dir = stage.string();
    d.bytes = dir_bytes(stage);
    const bool meta = read_meta(stage, &d);
    (void)meta_seen;
    if (d.name.empty()) d.name = "Custom driver";
    if (d.library.empty()) d.library = library_from_dir(stage);
    if (d.library.empty()) {
        fs::remove_all(stage, ec);
        if (err) *err = "the package has no Vulkan library (meta.json's libraryName, or a *.so)";
        return false;
    }
    if (d.library.find('/') != std::string::npos || d.library.find('\\') != std::string::npos) {
        fs::remove_all(stage, ec);
        if (err) *err = "the package's library name has a folder in it";
        return false;
    }
    const fs::path library = stage / d.library;
    if (!fs::is_regular_file(library, ec)) {
        fs::remove_all(stage, ec);
        if (err) *err = "meta.json names " + d.library + ", which is not in the package";
        return false;
    }
    if (!is_elf(library)) {
        fs::remove_all(stage, ec);
        if (err) *err = d.library + " is not an ELF shared library";
        return false;
    }

    const fs::path final = unique_dir(root, folder_name(d.name));
    fs::rename(stage, final, ec);
    if (ec) {
        fs::remove_all(stage, ec);
        if (err) *err = "could not keep the package: " + ec.message();
        return false;
    }
    if (!write_file(final / "driver.txt", d.library + "\n")) {
        /* not fatal: meta.json still names it */
        loge("could not write driver.txt in %s", final.string().c_str());
    }
    d = read_driver_dir(final);
    if (!d.valid) {
        if (err) *err = d.error;
        return false;
    }
    logi("driver imported: %s (%s) in %s", d.name.c_str(), d.library.c_str(), d.dir.c_str());
    if (out) *out = d;
    return true;
}

/* An asset's .zip into files/drivers and then imported: the panel's download
 * and DOD3_DRIVER_FETCH both come through here. */
static bool download_asset(const Asset& asset, const std::function<bool(uint64_t, uint64_t)>& progress,
                           std::atomic<bool>* cancel, Driver* out, std::string* err)
{
    const fs::path root = drivers_root();
    if (root.empty()) {
        if (err) *err = "the app's files folder is not available";
        return false;
    }
    std::error_code ec;
    fs::create_directories(root / ".download", ec);
    if (!asset.size || asset.digest.size() != 71 || asset.digest.compare(0, 7, "sha256:") != 0) {
        if (err) *err = "Missing driver size or SHA-256. Verify the package manually before importing.";
        return false;
    }
    const fs::path tmp = root / ".download" / (folder_name(asset.name) + ".zip");
    fs::remove(tmp, ec);
    FILE* f = fopen(tmp.string().c_str(), "wb");
    if (!f) {
        if (err) *err = "could not make a file for the download";
        return false;
    }
    std::string why;
    const bool got = http_get(asset.url, nullptr, f, progress, cancel, &why, asset.size);
    const bool closed = fclose(f) == 0;
    if (!got || !closed || fs::file_size(tmp, ec) != asset.size || ec ||
        dod3setup::sha256_file(tmp) != asset.digest.substr(7)) {
        if (got) why = "driver download failed size or SHA-256 verification";
        fs::remove(tmp, ec);
        if (err) *err = why.empty() ? "the download failed" : why;
        return false;
    }
    const bool ok = import_zip(tmp, out, err);
    fs::remove(tmp, ec);
    return ok;
}

bool download_from(const std::string& spec, Driver* out, std::string* err)
{
    const size_t colon = spec.find(':');
    const std::string slug = spec.substr(0, colon);
    const std::string name = colon == std::string::npos ? std::string() : spec.substr(colon + 1);
    std::vector<Asset> list;
    if (!fetch_releases(slug, &list, err, nullptr)) return false;
    for (const Asset& a : list) {
        if (!name.empty() && a.name.find(name) == std::string::npos) continue;
        return download_asset(a, {}, nullptr, out, err);
    }
    if (err) *err = "no .zip asset matches " + (name.empty() ? std::string("the first") : name);
    return false;
}

bool remove_driver(const Driver& d, std::string* err)
{
    const fs::path root = drivers_root();
    if (root.empty() || d.id.empty() || d.id[0] == '.' || d.id.find('/') != std::string::npos ||
        d.id.find('\\') != std::string::npos) {
        if (err) *err = "not a driver folder";
        return false;
    }
    std::error_code ec;
    fs::remove_all(root / d.id, ec);
    if (ec) {
        if (err) *err = ec.message();
        return false;
    }
    return true;
}

/* ---- the background job ----------------------------------------------------- */

struct Job::Impl {
    mutable std::mutex mu;
    State state = State::Idle;
    Kind kind = Kind::None;
    std::string error;
    std::string status;
    float progress = -1.0f;
    std::vector<Asset> assets;
    Driver driver;
    std::thread worker;
    std::atomic<bool> cancel{ false };
    std::atomic<bool> running{ false };

    ~Impl() { stop(); }

    void stop()
    {
        cancel.store(true, std::memory_order_relaxed);
        if (worker.joinable()) worker.join();
        running.store(false);
    }

    void finish(State s, const std::string& err = {})
    {
        std::lock_guard<std::mutex> l(mu);
        /* a cancel is the player's choice, not a failure to show */
        const bool cancelled = err == "cancelled";
        state = cancelled ? State::Idle : s;
        error = cancelled ? std::string() : err;
        running.store(false, std::memory_order_release);
    }

    void set_status(const std::string& s, float p = -1.0f)
    {
        std::lock_guard<std::mutex> l(mu);
        status = s;
        progress = p;
    }

    bool start(Kind k, std::function<void()> fn)
    {
        if (running.load(std::memory_order_acquire)) return false;
        if (worker.joinable()) worker.join();   /* the last one has finished */
        {
            std::lock_guard<std::mutex> l(mu);
            state = State::Running;
            kind = k;
            error.clear();
            status.clear();
            progress = -1.0f;
            assets.clear();
            driver = Driver();
        }
        cancel.store(false, std::memory_order_relaxed);
        running.store(true, std::memory_order_release);
        worker = std::thread([this, fn = std::move(fn)] {
            fn();
            running.store(false, std::memory_order_release);
        });
        return true;
    }
};

Job::Job() : impl_(std::make_unique<Impl>()) {}
Job::~Job() = default;

bool Job::start_releases(const std::string& slug)
{
    return impl_->start(Kind::Releases, [this, slug] {
        impl_->set_status("Asking GitHub for the releases...");
        std::vector<Asset> list;
        std::string err;
        if (fetch_releases(slug, &list, &err, &impl_->cancel)) {
            std::lock_guard<std::mutex> l(impl_->mu);
            impl_->assets = std::move(list);
            impl_->status = std::to_string(impl_->assets.size()) + " driver packages";
            impl_->progress = 1.0f;
            impl_->state = State::Done;
            impl_->running.store(false, std::memory_order_release);
        } else {
            impl_->finish(State::Failed, err);
        }
    });
}

bool Job::start_import(const std::filesystem::path& zip)
{
    return impl_->start(Kind::Import, [this, zip] {
        impl_->set_status("Reading the package...");
        Driver d;
        std::string err;
        if (import_zip(zip, &d, &err)) {
            std::lock_guard<std::mutex> l(impl_->mu);
            impl_->driver = d;
            impl_->status = d.name;
            impl_->progress = 1.0f;
            impl_->state = State::Done;
            impl_->running.store(false, std::memory_order_release);
        } else {
            impl_->finish(State::Failed, err);
        }
    });
}

bool Job::start_download(const Asset& asset)
{
    return impl_->start(Kind::Download, [this, asset] {
        impl_->set_status("Downloading " + asset.name, 0.0f);
        Driver d;
        std::string err;
        const bool ok = download_asset(asset, [this](uint64_t got, uint64_t total) {
            if (impl_->cancel.load(std::memory_order_relaxed)) return false;
            if (total) {
                const float p = (float)((double)got / (double)total);
                impl_->set_status("Downloading " + std::to_string((int)(p * 100.0f)) + "%", p);
            } else {
                impl_->set_status("Downloading " + std::to_string(got / (1024 * 1024)) + " MB");
            }
            return true;
        }, &impl_->cancel, &d, &err);
        if (!ok) {
            impl_->finish(State::Failed, err);
            return;
        }
        impl_->set_status(d.name);
        std::lock_guard<std::mutex> l(impl_->mu);
        impl_->driver = d;
        impl_->progress = 1.0f;
        impl_->state = State::Done;
        impl_->running.store(false, std::memory_order_release);
    });
}

bool Job::busy() const
{
    if (impl_->running.load(std::memory_order_acquire)) return true;
    if (impl_->worker.joinable()) impl_->worker.join();
    return false;
}

Job::State Job::state() const
{
    std::lock_guard<std::mutex> l(impl_->mu);
    return impl_->state;
}

Job::Kind Job::kind() const
{
    std::lock_guard<std::mutex> l(impl_->mu);
    return impl_->kind;
}

std::string Job::error() const
{
    std::lock_guard<std::mutex> l(impl_->mu);
    return impl_->error;
}

std::string Job::status() const
{
    std::lock_guard<std::mutex> l(impl_->mu);
    return impl_->status;
}

float Job::progress() const
{
    std::lock_guard<std::mutex> l(impl_->mu);
    return impl_->progress;
}

std::vector<Asset> Job::assets() const
{
    std::lock_guard<std::mutex> l(impl_->mu);
    return impl_->assets;
}

Driver Job::driver() const
{
    std::lock_guard<std::mutex> l(impl_->mu);
    return impl_->driver;
}

void Job::clear()
{
    impl_->stop();
    std::lock_guard<std::mutex> l(impl_->mu);
    impl_->state = State::Idle;
    impl_->kind = Kind::None;
    impl_->error.clear();
    impl_->status.clear();
    impl_->progress = -1.0f;
    impl_->assets.clear();
    impl_->driver = Driver();
}

void Job::cancel() { impl_->cancel.store(true, std::memory_order_relaxed); }

}  // namespace dod3drivers
