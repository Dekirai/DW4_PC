#include "game_updates.hpp"

#ifdef __ANDROID__
#include <SDL3/SDL.h>
#include <jni.h>
#endif

namespace dw4::game {
#ifdef __ANDROID__
namespace {
// The activity can be recreated while the native game stays alive. Resolve
// the class against the current activity and leave no attached local refs.
struct UpdateActivity {
    JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    jobject activity = env ? static_cast<jobject>(SDL_GetAndroidActivity()) : nullptr;
    jclass type = activity ? env->GetObjectClass(activity) : nullptr;
    ~UpdateActivity() {
        if (!env) return;
        if (env->ExceptionCheck()) env->ExceptionClear();
        if (type) env->DeleteLocalRef(type);
        if (activity) env->DeleteLocalRef(activity);
    }
    jmethodID method(const char* name, const char* signature) const {
        return type ? env->GetStaticMethodID(type, name, signature) : nullptr;
    }
};
} // namespace
#endif

void GameUpdates::enable(bool enabled) {
#ifdef DW4_LOCAL_TEST_ONLY
    enabled = false;
#endif
    if (enabled == enabled_) return;
    enabled_ = enabled;
    if (enabled) check();
}

void GameUpdates::check() {
    if (!enabled_) return;
#ifdef _WIN32
    windows_.start(DW4_RELEASE_VERSION, wants_figure ? &kKuzuhamonFile : nullptr);
#elif defined(__ANDROID__)
    UpdateActivity a;
    if (const auto method = a.method("startGameUpdate", "(Ljava/lang/String;)V")) {
        if (const auto version = a.env->NewStringUTF(DW4_RELEASE_VERSION)) {
            a.env->CallStaticVoidMethod(a.type, method, version);
            a.env->DeleteLocalRef(version);
        }
    }
#endif
}

std::string GameUpdates::status() const {
    if (!enabled_) return "Automatic updates are off.";
#ifdef _WIN32
    return windows_.status();
#elif defined(__ANDROID__)
    UpdateActivity a;
    if (const auto method = a.method("gameUpdateStatus", "()Ljava/lang/String;")) {
        auto text = static_cast<jstring>(a.env->CallStaticObjectMethod(a.type, method));
        if (text) {
            const char* bytes = a.env->GetStringUTFChars(text, nullptr);
            std::string result = bytes ? bytes : "";
            if (bytes) a.env->ReleaseStringUTFChars(text, bytes);
            a.env->DeleteLocalRef(text);
            return result;
        }
    }
#endif
    return "Updates are unavailable on this build.";
}

std::vector<std::uint8_t> GameUpdates::take_figure() {
#ifdef _WIN32
    return windows_.take_figure();
#else
    return {};
#endif
}

bool GameUpdates::ready() const {
    if (!enabled_) return false;
#ifdef _WIN32
    return windows_.ready();
#elif defined(__ANDROID__)
    UpdateActivity a;
    if (const auto method = a.method("gameUpdateReady", "()Z"))
        return a.env->CallStaticBooleanMethod(a.type, method) == JNI_TRUE;
#endif
    return false;
}

bool GameUpdates::notify() {
    if (!enabled_ || notified_) return false;
    const auto now = std::chrono::steady_clock::now();
    if (now < poll_) return false;
    poll_ = now + std::chrono::seconds(1);
    notified_ = ready();
    return notified_;
}

void GameUpdates::install() {
#ifdef __ANDROID__
    if (!at_title || !ready()) return;
    UpdateActivity a;
    if (const auto method = a.method("installGameUpdate", "()V"))
        a.env->CallStaticVoidMethod(a.type, method);
#endif
}

void GameUpdates::finish() {
#ifdef _WIN32
    windows_.finish(enabled_);
#endif
}

} // namespace dw4::game
