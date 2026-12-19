/*
 * The device setup's platform side (install/device.h) on Android.
 *
 * The game is installed into the app's internal storage (`base`: it needs
 * symbolic links). The player's files reach the setup through the system's
 * document picker, the app's activity (src/os/android/java/.../Dod3Activity.java)
 * driven through JNI:
 *
 *   Pick Files              one or more documents of any kind
 *   Look in Another Folder  a folder (a tree), whose grant is kept: the
 *                           folders picked in earlier runs are looked in
 *                           again (device_roots), with a time limit
 *   the app's own folder    Android/data/<the app>/files/install on the
 *                           shared storage, looked in as well, but not
 *                           named to the player (an empty `shown`): the Files
 *                           app cannot open Android/data from Android 13, the
 *                           picker cannot choose it from Android 11, and files
 *                           put there by `adb push` could not be read by the
 *                           app (emulator, Android 16). A computer's USB copy
 *                           (MTP) is untested.
 *
 * Every document is an id of its own: its content:// URI (fs::u8path), read
 * through SafProvider below -- a file descriptor from the ContentResolver,
 * read with pread at any offset. One that cannot seek (a cloud drive's
 * stream) is refused with a sentence.
 */
#include "install/device.h"
#include "install/source.h"
#include "lang.h"
#include "util.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_system.h>
#include <android/log.h>
#include <jni.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

namespace dod3setup {

namespace {

using dod3::tr;
using dod3::utf8;

/* ---- JNI ---------------------------------------------------------------------- */

/* The activity's class (Dod3Activity), from the activity object: a thread the
 * runtime did not start (the scan's, the install's) finds only the system's
 * classes by name. */
jclass activity_class(JNIEnv* env)
{
    static std::mutex mu;
    static jclass cls = nullptr;
    std::lock_guard<std::mutex> l(mu);
    if (cls) return cls;
    jobject act = (jobject)SDL_GetAndroidActivity();
    if (!act) return nullptr;
    jclass c = env->GetObjectClass(act);
    cls = (jclass)env->NewGlobalRef(c);
    env->DeleteLocalRef(c);
    env->DeleteLocalRef(act);
    return cls;
}

JNIEnv* jni() { return (JNIEnv*)SDL_GetAndroidJNIEnv(); }

bool cleared(JNIEnv* env)
{
    if (!env->ExceptionCheck()) return false;
    env->ExceptionDescribe();
    env->ExceptionClear();
    return true;
}

std::vector<std::string> strings(JNIEnv* env, jobjectArray a)
{
    std::vector<std::string> v;
    if (!a) return v;
    const jsize n = env->GetArrayLength(a);
    v.reserve((size_t)n);
    for (jsize i = 0; i < n; i++) {
        jstring s = (jstring)env->GetObjectArrayElement(a, i);
        const char* c = s ? env->GetStringUTFChars(s, nullptr) : nullptr;
        v.emplace_back(c ? c : "");
        if (c) env->ReleaseStringUTFChars(s, c);
        if (s) env->DeleteLocalRef(s);
    }
    return v;
}

/* A static method of the activity's class that takes one String. */
template <typename F>
auto call_str(const char* name, const char* sig, const std::string& arg, F call) -> decltype(call(nullptr, nullptr, nullptr, nullptr))
{
    using R = decltype(call(nullptr, nullptr, nullptr, nullptr));
    JNIEnv* env = jni();
    jclass c = env ? activity_class(env) : nullptr;
    if (!c) return R();
    jmethodID m = env->GetStaticMethodID(c, name, sig);
    if (!m || cleared(env)) return R();
    jstring s = env->NewStringUTF(arg.c_str());
    R r = call(env, c, m, s);
    env->DeleteLocalRef(s);
    return r;
}

std::vector<std::string> java_strings(const char* name, const std::string& uri)
{
    return call_str(name, "(Ljava/lang/String;)[Ljava/lang/String;", uri,
                    [](JNIEnv* env, jclass c, jmethodID m, jstring s) {
                        jobjectArray a = (jobjectArray)env->CallStaticObjectMethod(c, m, s);
                        if (cleared(env) || !a) return std::vector<std::string>();
                        std::vector<std::string> v = strings(env, a);
                        env->DeleteLocalRef(a);
                        return v;
                    });
}

int java_open(const std::string& uri)
{
    const int fd = call_str("open", "(Ljava/lang/String;)I", uri, [](JNIEnv* env, jclass c, jmethodID m, jstring s) {
        const jint r = env->CallStaticIntMethod(c, m, s);
        return cleared(env) ? -1 : (int)r;
    });
    return fd > 0 ? fd : -1;   /* (the call's default, 0, is not a descriptor it gave) */
}

bool java_delete(const std::string& uri)
{
    return call_str("delete", "(Ljava/lang/String;)Z", uri, [](JNIEnv* env, jclass c, jmethodID m, jstring s) {
        const jboolean r = env->CallStaticBooleanMethod(c, m, s);
        return !cleared(env) && r;
    });
}

std::vector<std::string> java_kept_folders()
{
    JNIEnv* env = jni();
    jclass c = env ? activity_class(env) : nullptr;
    if (!c) return {};
    jmethodID m = env->GetStaticMethodID(c, "keptFolders", "()[Ljava/lang/String;");
    if (!m || cleared(env)) return {};
    jobjectArray a = (jobjectArray)env->CallStaticObjectMethod(c, m);
    if (cleared(env) || !a) return {};
    std::vector<std::string> v = strings(env, a);
    env->DeleteLocalRef(a);
    return v;
}

bool java_pick(int kind)
{
    JNIEnv* env = jni();
    jclass c = env ? activity_class(env) : nullptr;
    if (!c) return false;
    jmethodID m = env->GetStaticMethodID(c, "pick", "(I)Z");
    if (!m || cleared(env)) return false;
    const jboolean r = env->CallStaticBooleanMethod(c, m, (jint)kind);
    return !cleared(env) && r;
}

/* ---- the documents ---------------------------------------------------------- */

bool is_uri(const std::string& s) { return s.compare(0, 10, "content://") == 0; }

/* A document's identity whichever URI it comes under: its provider and its
 * document id. A picked file (content://<a>/document/<id>) and the same file
 * met inside a picked folder (content://<a>/tree/<t>/document/<id>) are one. */
std::string doc_key(const std::string& uri)
{
    if (!is_uri(uri)) return uri;
    const size_t a = 10, slash = uri.find('/', a);
    const std::string auth = uri.substr(a, slash == std::string::npos ? std::string::npos : slash - a);
    const size_t d = uri.rfind("/document/");
    if (d == std::string::npos) return uri;
    return "saf:" + auth + "|" + uri.substr(d + 10);
}

class FdReader : public SourceReader {
public:
    FdReader(int fd, uint64_t size) : fd_(fd), size_(size) {}
    ~FdReader() override { close(fd_); }
    uint64_t size() const override { return size_; }
    bool read(uint64_t off, void* dst, size_t n) override
    {
        uint8_t* p = (uint8_t*)dst;
        while (n > 0) {
            const ssize_t r = pread(fd_, p, n, (off_t)off);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) return false;
            p += r, off += (uint64_t)r, n -= (size_t)r;
        }
        return true;
    }

private:
    int fd_;
    uint64_t size_;
};

struct Doc {
    SourceEntry e;
    bool deletable = false;
};

/* The documents the picker gave, and what is inside picked folders. What a
 * listing said of each is kept: the scan asks a document's name, kind and size
 * many times, and each answer from Android is a call to another process. */
class SafProvider : public SourceProvider {
public:
    bool owns(const fs::path& id) const override { return is_uri(utf8(id)); }

    bool stat(const fs::path& id, SourceEntry* e) override
    {
        Doc d;
        if (!doc(utf8(id), &d)) return false;
        *e = d.e;
        return true;
    }

    std::unique_ptr<SourceReader> open(const fs::path& id, std::string* err) override
    {
        const int fd = java_open(utf8(id));
        if (fd < 0) {
            *err = tr("it could not be opened: the app may no longer have the right to read it (pick it again)");
            return nullptr;
        }
        const off_t end = lseek(fd, 0, SEEK_END);
        if (end < 0) {
            close(fd);
            *err = tr("it can only be read from start to end, as a file on a cloud drive is: copy it onto the "
                      "phone first, then pick that copy");
            return nullptr;
        }
        return std::make_unique<FdReader>(fd, (uint64_t)end);
    }

    bool list(const fs::path& dir, std::vector<SourceEntry>* out, std::string* err) override
    {
        const std::vector<std::string> v = java_strings("list", utf8(dir));
        if (v.empty()) {
            /* an empty folder and one that cannot be read both come back empty:
             * the folder itself still being there tells them apart */
            Doc self;
            if (doc(utf8(dir), &self) && self.e.dir) return true;
            if (err) *err = tr("the folder could not be read");
            return false;
        }
        std::lock_guard<std::mutex> l(mu_);
        for (size_t i = 0; i + 5 <= v.size(); i += 5) {
            Doc d = make(v, i);
            out->push_back(d.e);
            docs_[v[i]] = std::move(d);
        }
        return true;
    }

    std::string key(const fs::path& id) const override { return doc_key(utf8(id)); }

    bool erase(const fs::path& id) override
    {
        const std::string u = utf8(id);
        if (!java_delete(u)) return false;
        std::lock_guard<std::mutex> l(mu_);
        docs_.erase(u);
        return true;
    }

    bool deletable(const std::string& uri)
    {
        Doc d;
        return doc(uri, &d) && d.deletable;
    }

private:
    static Doc make(const std::vector<std::string>& v, size_t i)
    {
        Doc d;
        d.e.id = fs::u8path(v[i]);
        d.e.name = v[i + 1];
        d.e.dir = v[i + 2] == "d";
        d.e.size = d.e.dir ? 0 : strtoull(v[i + 3].c_str(), nullptr, 10);
        d.deletable = v[i + 4] == "1";
        return d;
    }

    bool doc(const std::string& uri, Doc* d)
    {
        {
            std::lock_guard<std::mutex> l(mu_);
            if (auto it = docs_.find(uri); it != docs_.end()) {
                *d = it->second;
                return true;
            }
        }
        const std::vector<std::string> v = java_strings("stat", uri);
        if (v.size() < 5) return false;
        *d = make(v, 0);
        std::lock_guard<std::mutex> l(mu_);
        docs_[uri] = *d;
        return true;
    }

    std::mutex mu_;
    std::map<std::string, Doc> docs_;
};

SafProvider& provider()
{
    static SafProvider* p = [] {
        auto* s = new SafProvider;   /* kept for the process's life, as source_register asks */
        source_register(s);
        return s;
    }();
    return *p;
}

/* ---- the picks ------------------------------------------------------------------ */

std::mutex g_pick_mu;
enum class Pick { Idle, Busy, Done, Cancelled } g_pick = Pick::Idle;
std::vector<std::string> g_picked;

/* The app's own folder on the shared storage: Android/data/<the app>/files/install. */
fs::path own_folder()
{
    const char* p = SDL_GetAndroidExternalStoragePath();
    return p && *p ? fs::path(p) / "install" : fs::path();
}

}  // namespace

bool device_mode()
{
    provider();
    return true;
}

std::vector<ScanRoot> device_roots(const fs::path&)
{
    provider();
    std::vector<ScanRoot> roots;
    std::error_code ec;
    if (const fs::path own = own_folder(); !own.empty()) {
        fs::create_directories(own, ec);
        roots.push_back({ own, tr("The app's own folder"), true, 2 });
    }
    /* the folders picked before: the player's choice, kept; a time limit,
     * as a provider's folder is read through another process */
    for (const std::string& f : java_kept_folders()) {
        SourceEntry e;
        if (!source_stat(fs::u8path(f), &e) || !e.dir) continue;
        roots.push_back({ fs::u8path(f), e.name, false, 2, 20000 });
    }
    return roots;
}

InstallFolder device_install_folder(const fs::path&)
{
    /* looked in, but not a folder to send the player to (see the top) */
    return { own_folder(), std::string() };
}

uint64_t device_free_bytes(const fs::path& base) { return free_bytes(base); }

bool device_can_pick(DevicePick) { return true; }

bool device_pick_start(DevicePick what)
{
    provider();
    {
        std::lock_guard<std::mutex> l(g_pick_mu);
        if (g_pick == Pick::Busy) return true;
        g_pick = Pick::Busy;
        g_picked.clear();
    }
    if (java_pick(what == DevicePick::Folder ? 1 : 0)) return true;
    std::lock_guard<std::mutex> l(g_pick_mu);
    g_pick = Pick::Idle;
    return false;
}

PickState device_pick_poll(std::vector<fs::path>* ids)
{
    std::lock_guard<std::mutex> l(g_pick_mu);
    switch (g_pick) {
    case Pick::Busy:
        return PickState::Busy;
    case Pick::Done:
        ids->clear();
        for (const std::string& u : g_picked) ids->push_back(fs::u8path(u));
        g_pick = Pick::Idle;
        return ids->empty() ? PickState::Cancelled : PickState::Done;
    default:
        g_pick = Pick::Idle;
        return PickState::Cancelled;
    }
}

std::string device_pick_hint(DevicePick what)
{
    if (what != DevicePick::Folder) return std::string();
    return tr("Android does not let an app look through the whole storage, the Download folder itself or "
              "Android/data: put the files in a folder of their own (in Download, say), and choose that folder.");
}

/* (Look in Another Folder opens the picker: the pages' own folder list is not used) */
std::vector<Place> device_places(const fs::path&) { return {}; }

bool device_may_delete(const fs::path& id, bool own)
{
    if (own) return true;
    const std::string u = utf8(id);
    return is_uri(u) && provider().deletable(u);
}

std::string device_note(DevicePage page)
{
    if (page == DevicePage::Installing)
        return tr("Keep this app on the screen until the install is done: Android may stop an app that is not.");
    return tr("Uninstalling the app deletes the installed game, unless you choose to keep the app's data when "
              "Android asks.");
}

void device_keep_awake(bool on)
{
    if (on)
        SDL_DisableScreenSaver();
    else
        SDL_EnableScreenSaver();
}

float device_density()
{
    const float k = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    return k > 0 ? k : 0;
}

int device_selftest()
{
    int failed = 0;
    auto check = [&](bool ok, const char* what) {
        printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
        failed += ok ? 0 : 1;
    };
    const std::string file = "content://com.android.externalstorage.documents/document/primary%3ADOD3%2Fa.pkg";
    const std::string inside =
        "content://com.android.externalstorage.documents/tree/primary%3ADOD3/document/primary%3ADOD3%2Fa.pkg";
    check(doc_key(file) == doc_key(inside), "android: a picked file and the same file in a picked folder are one");
    check(doc_key(file) != doc_key("content://com.android.providers.downloads.documents/document/primary%3ADOD3%2Fa.pkg"),
          "android: the same document id under another provider is another file");
    check(doc_key("/data/user/0/x") == "/data/user/0/x", "android: a path is its own key");
    return failed;
}

}  // namespace dod3setup

/* The picker's answer (Dod3Activity.nativePicked, on the UI thread): kind 0
 * files, 1 a folder; null if it was closed. */
extern "C" JNIEXPORT void JNICALL Java_io_github_soyjxck_dod3recomp_Dod3Activity_nativePicked(JNIEnv* env, jclass,
                                                                                                jint kind,
                                                                                                jobjectArray uris)
{
    using namespace dod3setup;
    std::vector<std::string> v = uris ? strings(env, uris) : std::vector<std::string>();
    __android_log_print(ANDROID_LOG_INFO, "dod3", "picked (%s): %zu", kind == 1 ? "folder" : "files", v.size());
    std::lock_guard<std::mutex> l(g_pick_mu);
    if (g_pick != Pick::Busy) return;   /* not asked for (any more) */
    g_picked = std::move(v);
    g_pick = uris ? Pick::Done : Pick::Cancelled;
}

/* EXIT TO MENU on the drawer (src/os/android/touchpad/touchpad.c) and Play
 * in the launcher start the app's other activity. Each has a process of its
 * own (the manifest's android:process): the start is then an ordinary
 * activity start from the one in front, which Android allows, and the
 * process that made it can end. The guest cannot be unloaded, so the
 * launcher never runs in the game's process and the game never starts in the
 * launcher's (src/ui/launcher.cpp, src/os/linux/setup_linux.cpp):
 *
 *   :launcher   LauncherActivity, the launcher's
 *   the default Dod3Activity, the game's (from the app's icon it shows the
 *               launcher first, and Play then boots the game in place) */
namespace {

/* The intent extra Play sets and Dod3Activity reads (see the manifest's two
 * activities). */
constexpr const char* kBootGameExtra = "dod3_boot_game";

/* Start one of the app's activities by class, in a task of its own (the
 * manifest's singleInstance), and close this activity's. boot_game tells
 * Dod3Activity to skip the launcher (dod3_android_boot_requested); the
 * launcher ignores it. */
bool start_other_activity(const char* class_name, bool boot_game)
{
    using namespace dod3setup;
    JNIEnv* env = jni();
    if (!env) return false;
    jobject act = (jobject)SDL_GetAndroidActivity();
    if (!act) return false;
    jclass act_cls = env->GetObjectClass(act);
    jclass intent_cls = env->FindClass("android/content/Intent");
    if (cleared(env) || !act_cls || !intent_cls) return false;
    jmethodID get_pkg = env->GetMethodID(act_cls, "getPackageName", "()Ljava/lang/String;");
    jmethodID start = env->GetMethodID(act_cls, "startActivity", "(Landroid/content/Intent;)V");
    jmethodID finish = env->GetMethodID(act_cls, "finishAndRemoveTask", "()V");
    jmethodID init = env->GetMethodID(intent_cls, "<init>", "()V");
    jmethodID set_class = env->GetMethodID(intent_cls, "setClassName",
                                           "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;");
    jmethodID add_flags = env->GetMethodID(intent_cls, "addFlags", "(I)Landroid/content/Intent;");
    jmethodID put_extra = env->GetMethodID(intent_cls, "putExtra", "(Ljava/lang/String;Z)Landroid/content/Intent;");
    if (cleared(env) || !get_pkg || !start || !init || !set_class || !add_flags) return false;
    jstring pkg = (jstring)env->CallObjectMethod(act, get_pkg);
    jstring cls = env->NewStringUTF(class_name);
    jobject intent = env->NewObject(intent_cls, init);
    if (cleared(env) || !pkg || !cls || !intent) return false;
    env->CallObjectMethod(intent, set_class, pkg, cls);
    if (cleared(env)) return false;
    env->CallObjectMethod(intent, add_flags, 0x34000000);   /* NEW_TASK | CLEAR_TOP | SINGLE_TOP */
    if (cleared(env)) return false;
    if (boot_game && put_extra) {
        jstring key = env->NewStringUTF(kBootGameExtra);
        env->CallObjectMethod(intent, put_extra, key, JNI_TRUE);
        env->DeleteLocalRef(key);
        if (cleared(env)) return false;
    }
    env->CallVoidMethod(act, start, intent);
    const bool failed = cleared(env);
    if (!failed && finish) env->CallVoidMethod(act, finish);
    cleared(env);
    return !failed;
}

}  // namespace

extern "C" int dod3_android_restart_to_launcher(void)
{
    const bool ok = start_other_activity("io.github.soyjxck.dod3recomp.LauncherActivity", false);
    fprintf(stderr, "[menu] Exit to Menu: %s\n",
            ok ? "the launcher's process starts" : "the launcher could not be started");
    fflush(stderr);
    return ok ? 0 : -1;
}

/* Play in the launcher's process: the game runs in the app's default
 * process, and the launcher's ends. 0 if the game's start was made. */
extern "C" int dod3_android_start_game(void)
{
    const bool ok = start_other_activity("io.github.soyjxck.dod3recomp.Dod3Activity", true);
    fprintf(stderr, "[menu] Play: %s\n", ok ? "the game's process starts" : "the game could not be started");
    fflush(stderr);
    return ok ? 0 : -1;
}

/* Whether this process runs LauncherActivity (the launcher's own). */
extern "C" int dod3_android_is_launcher_process(void)
{
    using namespace dod3setup;
    JNIEnv* env = jni();
    jobject act = env ? (jobject)SDL_GetAndroidActivity() : nullptr;
    if (!act) return 0;
    jclass act_cls = env->GetObjectClass(act);
    jmethodID get_cn =
        act_cls ? env->GetMethodID(act_cls, "getComponentName", "()Landroid/content/ComponentName;") : nullptr;
    jobject cn = (get_cn && !cleared(env)) ? env->CallObjectMethod(act, get_cn) : nullptr;
    if (!cn) {
        cleared(env);
        return 0;
    }
    jclass cn_cls = env->GetObjectClass(cn);
    jmethodID get_name = cn_cls ? env->GetMethodID(cn_cls, "getClassName", "()Ljava/lang/String;") : nullptr;
    jstring name = (get_name && !cleared(env)) ? (jstring)env->CallObjectMethod(cn, get_name) : nullptr;
    if (!name) {
        cleared(env);
        return 0;
    }
    const char* s = env->GetStringUTFChars(name, nullptr);
    const bool same = s && strcmp(s, "io.github.soyjxck.dod3recomp.LauncherActivity") == 0;
    if (s) env->ReleaseStringUTFChars(name, s);
    if (cleared(env)) return 0;
    return same ? 1 : 0;
}

/* Whether this activity was started to boot the game straight away (the
 * launcher's Play): no launcher page first. */
extern "C" int dod3_android_boot_requested(void)
{
    using namespace dod3setup;
    JNIEnv* env = jni();
    jobject act = env ? (jobject)SDL_GetAndroidActivity() : nullptr;
    if (!act) return 0;
    jclass act_cls = env->GetObjectClass(act);
    jmethodID get_intent = act_cls ? env->GetMethodID(act_cls, "getIntent", "()Landroid/content/Intent;") : nullptr;
    jobject intent = (get_intent && !cleared(env)) ? env->CallObjectMethod(act, get_intent) : nullptr;
    if (!intent) {
        cleared(env);
        return 0;
    }
    jclass intent_cls = env->GetObjectClass(intent);
    jmethodID get_bool =
        intent_cls ? env->GetMethodID(intent_cls, "getBooleanExtra", "(Ljava/lang/String;Z)Z") : nullptr;
    if (cleared(env) || !get_bool) return 0;
    jstring key = env->NewStringUTF(kBootGameExtra);
    jboolean v = env->CallBooleanMethod(intent, get_bool, key, JNI_FALSE);
    env->DeleteLocalRef(key);
    if (cleared(env)) return 0;
    return v != JNI_FALSE ? 1 : 0;
}
