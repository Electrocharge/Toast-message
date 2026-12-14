// ToastMessage - LeviLauncher Android native mod
//
// Shows a short "Hello World" toast once the game is up. The trigger is an
// exported JNI callback in libminecraftpe.so; its `jobject` is the Activity,
// which doubles as the Context the Toast needs.

#include <android/log.h>
#include <jni.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <dlfcn.h>
#include <link.h>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

// Optional Mod Menu integration. The preloader headers are not vendored, so a
// plain NDK build compiles the mod without the Testing module; CI and release
// builds point MODMENU_INCLUDE at the pinned preloader checkout.
#ifndef TOAST_HAS_MODMENU
#define TOAST_HAS_MODMENU 0
#endif
#if TOAST_HAS_MODMENU
#include <pl/ModMenu.hpp>
namespace pl::modmenu {
// Weak so a preloader without the bridge leaves the mod loadable.
bool registerModule(const ModuleInfo &info) __attribute__((weak));
}
#endif

// ABI mirror of preloader 0.2.2 (pl/Mod.hpp). ModContext begins with the
// JavaVM* passed by the loader, and ModRegistration is a five-pointer table.
// Declaring them locally keeps the build dependent only on the NDK; the
// registration symbol and calling convention are unchanged.
struct ToastModContext {
    void *javaVm;
};
using ToastLifecycle = bool (*)(void *, ToastModContext &);
struct ToastModRegistration {
    void *instance;
    ToastLifecycle load;
    ToastLifecycle enable;
    ToastLifecycle disable;
    ToastLifecycle unload;
};

// The SDK's hook lives in the preloader. Declaring it weak means the mod still
// loads (and simply does nothing) if the symbol is not resolvable, instead of
// failing relocation at dlopen time.
namespace pl::memory {
enum class HookPriority : int { Highest = 0, High = 100, Normal = 200, Low = 300, Lowest = 400 };
__attribute__((weak)) int hook(void *target, void *detour, void **original,
                              HookPriority priority = HookPriority::Normal);
} // namespace pl::memory

extern "C" void toast_detour_resize();   // src/detour.S
extern "C" void toast_detour_setup();
extern "C" __attribute__((visibility("hidden"))) void *toast_original_resize = nullptr;
extern "C" __attribute__((visibility("hidden"))) void *toast_original_setup = nullptr;

namespace {

constexpr const char *kTag = "ToastMessage";
constexpr const char *kText = "Hello World";
// Two instance callbacks, so the mod still captures the Activity if one of
// them is absent or not reached in a given game build.
struct Target {
    const char *symbol;
    void *detour;
    void **original;
    std::atomic<bool> installed{false};
};
Target g_targets[] = {
    {"Java_com_mojang_minecraftpe_MainActivity_nativeResize",
     reinterpret_cast<void *>(&toast_detour_resize), &toast_original_resize},
    {"Java_com_mojang_minecraftpe_MainActivity_nativeWaitCrashManagementSetupComplete",
     reinterpret_cast<void *>(&toast_detour_setup), &toast_original_setup},
};

std::mutex g_mutex;
jobject g_context = nullptr;      // global ref to the Activity
std::atomic<bool> g_captured{false};
JavaVM *g_vm = nullptr;

void logf(int prio, const char *msg) { __android_log_write(prio, kTag, msg); }

// Runs inside the hooked JNI call, on the game's thread. Reads the first two
// argument registers (JNIEnv*, jobject) that detour.S left untouched.
extern "C" void toast_capture(JNIEnv *env, jobject self) {
    static std::atomic<bool> in_progress{false};
    bool expected = false;
    if (!in_progress.compare_exchange_strong(expected, true)) return;

    auto release = [&] { in_progress.store(false); };

    if (g_captured.load(std::memory_order_acquire)) { release(); return; }
    if (!env || !self) { release(); return; }
    if (env->ExceptionCheck()) { env->ExceptionClear(); release(); return; }

    jclass ctxClass = env->FindClass("android/content/Context");
    if (!ctxClass) { env->ExceptionClear(); release(); return; }

    if (env->IsInstanceOf(self, ctxClass)) {
        jobject global = env->NewGlobalRef(self);
        if (global) {
            std::lock_guard lock(g_mutex);
            if (!g_context) {
                g_context = global;
                g_captured.store(true, std::memory_order_release);
                logf(ANDROID_LOG_INFO, "captured activity, queueing toast");
            } else {
                env->DeleteGlobalRef(global);
            }
        }
    }
    env->DeleteLocalRef(ctxClass);
    if (env->ExceptionCheck()) env->ExceptionClear();
    release();
}

void *find_game_handle() {
    struct Search { void *handle; };
    Search s{nullptr};
    dl_iterate_phdr(
        [](dl_phdr_info *info, size_t, void *data) -> int {
            const char *name = info->dlpi_name;
            if (!name || !*name) return 0;
            if (!std::strstr(name, "libminecraftpe.so")) return 0;
            auto *out = static_cast<Search *>(data);
            out->handle = dlopen(name, RTLD_NOW | RTLD_NOLOAD);
            return 1;
        },
        &s);
    return s.handle;
}

// Dedicated thread with its own Looper: Toast refuses to run on a thread that
// never called Looper.prepare(), and doing it here keeps the hook body tiny.
// The looper then has to keep running so the Toast's handler is serviced.
void show_toast_and_service(JNIEnv *env, jobject context) {
    jclass looper = env->FindClass("android/os/Looper");
    jclass toast = env->FindClass("android/widget/Toast");
    if (!looper || !toast) {
        env->ExceptionClear();
        logf(ANDROID_LOG_ERROR, "missing Looper/Toast class");
        return;
    }
    jmethodID prepare = env->GetStaticMethodID(looper, "prepare", "()V");
    if (prepare) env->CallStaticVoidMethod(looper, prepare);
    env->ExceptionClear();

    jmethodID makeText = env->GetStaticMethodID(
        toast, "makeText",
        "(Landroid/content/Context;Ljava/lang/CharSequence;I)Landroid/widget/Toast;");
    jstring text = env->NewStringUTF(kText);
    if (makeText && text) {
        jobject t = env->CallStaticObjectMethod(toast, makeText, context, text, 0 /*LENGTH_SHORT*/);
        if (!env->ExceptionCheck() && t) {
            jmethodID show = env->GetMethodID(toast, "show", "()V");
            if (show) env->CallVoidMethod(t, show);
            if (env->ExceptionCheck()) { env->ExceptionClear(); logf(ANDROID_LOG_ERROR, "show() threw"); }
            else logf(ANDROID_LOG_INFO, "toast shown");
            env->DeleteLocalRef(t);
        } else {
            env->ExceptionClear();
            logf(ANDROID_LOG_ERROR, "makeText failed");
        }
    }
    if (text) env->DeleteLocalRef(text);
    env->ExceptionClear();

    jmethodID loop = env->GetStaticMethodID(looper, "loop", "()V");
    if (loop) env->CallStaticVoidMethod(looper, loop);   // block, service the looper
}

void toast_worker(JavaVM *vm) {
    JNIEnv *env = nullptr;
    if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) {
        logf(ANDROID_LOG_ERROR, "AttachCurrentThread failed");
        return;
    }

    for (int i = 0; i < 1800 && !g_captured.load(std::memory_order_acquire); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));

    if (!g_captured.load(std::memory_order_acquire)) {
        logf(ANDROID_LOG_WARN, "no activity captured; no toast");
        return;
    }

    jobject context = nullptr;
    {
        std::lock_guard lock(g_mutex);
        context = g_context;
    }
    if (!context) { logf(ANDROID_LOG_WARN, "null context"); return; }

    show_toast_and_service(env, context);
    vm->DetachCurrentThread();
}

// Toast needs a Looper on the calling thread, so each test request gets its own
// short-lived-in-practice thread. Capped: the looper blocks forever afterwards.
void test_toast_worker(JavaVM *vm) {
    static std::atomic<int> active{0};
    if (active.fetch_add(1, std::memory_order_acq_rel) >= 4) {
        active.fetch_sub(1, std::memory_order_acq_rel);
        logf(ANDROID_LOG_WARN, "test toast ignored: too many loops active");
        return;
    }
    JNIEnv *env = nullptr;
    if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) {
        active.fetch_sub(1, std::memory_order_acq_rel);
        logf(ANDROID_LOG_ERROR, "test toast: attach failed");
        return;
    }
    if (!g_captured.load(std::memory_order_acquire)) {
        active.fetch_sub(1, std::memory_order_acq_rel);
        logf(ANDROID_LOG_WARN, "test toast: no activity captured");
        vm->DetachCurrentThread();
        return;
    }
    jobject context = nullptr;
    {
        std::lock_guard lock(g_mutex);
        context = g_context;
    }
    if (!context) {
        active.fetch_sub(1, std::memory_order_acq_rel);
        logf(ANDROID_LOG_WARN, "test toast: null context");
        vm->DetachCurrentThread();
        return;
    }
    logf(ANDROID_LOG_INFO, "test toast requested");
    show_toast_and_service(env, context);
}

#if TOAST_HAS_MODMENU
void spawn_test_toast() {
    if (!g_vm) { logf(ANDROID_LOG_WARN, "test toast: no JavaVM"); return; }
    std::thread(test_toast_worker, g_vm).detach();
}

// Registers a "Testing" module in the in-game Mod Menu: enabling the module or
// pressing its button fires the same toast the startup hook would.
void register_testing_module() {
    if (reinterpret_cast<void *>(&pl::modmenu::registerModule) == nullptr) {
        logf(ANDROID_LOG_WARN, "mod menu bridge unavailable");
        return;
    }
    pl::modmenu::ModuleInfo info;
    info.moduleId = "toastmessage.testing";
    info.displayName = "Testing";
    info.description = "Trigger a Hello World toast";
    info.modId = "toastmessage";
    info.defaultEnabled = false;
    info.hideInHudEditor = true;

    pl::modmenu::ConfigEntry button;
    button.key = "show_toast";
    button.displayName = "Show test toast";
    button.type = pl::modmenu::ConfigType::Button;
    info.configs.push_back(button);

    info.onToggle = [](std::string_view, bool enabled) {
        if (enabled) spawn_test_toast();
    };
    info.onConfigChanged = [](std::string_view, std::string_view key, std::string_view value) {
        if (key == "show_toast" && value != "0" && value != "false") spawn_test_toast();
    };

    bool ok = pl::modmenu::registerModule(info);
    logf(ok ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR,
         ok ? "testing module registered" : "testing module registration failed");
}
#else
void register_testing_module() {
    logf(ANDROID_LOG_INFO, "built without mod menu; testing module skipped");
}
#endif

// The mod can load before the game library is mapped, so installation retries
// instead of giving up on the first miss.
void install_worker() {
    if (reinterpret_cast<void *>(&pl::memory::hook) == nullptr) {
        logf(ANDROID_LOG_ERROR, "preloader hook symbol unavailable");
        return;
    }
    for (int attempt = 0; attempt < 600; ++attempt) {
        void *handle = find_game_handle();
        bool all = handle != nullptr;
        if (handle) {
            for (auto &t : g_targets) {
                if (t.installed.load(std::memory_order_acquire)) continue;
                void *target = dlsym(handle, t.symbol);
                if (!target) { all = false; continue; }
                if (pl::memory::hook(target, t.detour, t.original) == 0) {
                    t.installed.store(true, std::memory_order_release);
                    logf(ANDROID_LOG_INFO, "hook installed");
                } else {
                    all = false;
                }
            }
        }
        if (all) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    logf(ANDROID_LOG_WARN, "gave up installing hooks");
}

} // namespace

namespace toast_message {

class ToastMessageMod {
public:
    bool load(ToastModContext &context) {
        mJavaVm = static_cast<JavaVM *>(context.javaVm);
        g_vm = mJavaVm;
        std::thread(install_worker).detach();
        std::thread(toast_worker, mJavaVm).detach();
        return true;
    }
    bool enable() {
        static std::atomic<bool> registered{false};
        if (!registered.exchange(true, std::memory_order_acq_rel)) register_testing_module();
        return true;
    }
    bool disable() { return true; }
    bool unload() { return true; }

private:
    JavaVM *mJavaVm{};
};

ToastMessageMod &instance() {
    static ToastMessageMod mod;
    return mod;
}

} // namespace toast_message

namespace {

bool load_entry(void *instance, ToastModContext &context) {
    return static_cast<toast_message::ToastMessageMod *>(instance)->load(context);
}
bool enable_entry(void *instance, ToastModContext &) {
    return static_cast<toast_message::ToastMessageMod *>(instance)->enable();
}
bool disable_entry(void *, ToastModContext &) { return true; }
bool unload_entry(void *, ToastModContext &) { return true; }

} // namespace

extern "C" __attribute__((visibility("default")))
ToastModRegistration *PLGetModRegistration() {
    static ToastModRegistration registration{
        &toast_message::instance(),
        &load_entry,
        &enable_entry,
        &disable_entry,
        &unload_entry,
    };
    return &registration;
}
