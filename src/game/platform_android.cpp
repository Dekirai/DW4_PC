// Android only (docs/ANDROID.md): stdout and stderr into logcat, the
// language packs from the APK's assets, the online client's transport
// (OnlineHttps.java / OnlineTokens.java through JNI).
#include "app_paths.hpp"

#include "online/http.hpp"
#include "online/token_store.hpp"

#include "dw4/i18n/game_text.hpp"

#include <android/log.h>
#include <jni.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <optional>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace dw4::game {

namespace {
// stderr carries the engine's trace ("[frame] stage change -> ...") and
// SDL's echo of its own log next to the real problems, so a stderr line is a
// warning (or an error) only when its words say so: logcat's W/DW4 and E/DW4
// are the problems alone, everything else is I/DW4 like stdout.
int stderr_line_priority(const std::string& line) {
    // (main's catch: the reason the game stops, before its message box.)
    if (line.rfind("dw4_game: ", 0) == 0) return ANDROID_LOG_ERROR;
    std::string lower(line);
    for (char& c : lower)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    for (const char* word : {"fatal", "crash", "abort", "exception"})
        if (lower.find(word) != std::string::npos) return ANDROID_LOG_ERROR;
    for (const char* word : {"error", "fail", "cannot", "could not", "can't", "unable", "warning", "refused", "invalid", "missing",
                             "not found", "unsupported", "corrupt"})
        if (lower.find(word) != std::string::npos) return ANDROID_LOG_WARN;
    return ANDROID_LOG_INFO;
}

// One reader per stream: lines (without the newline) into logcat (stdout at
// INFO, stderr by stderr_line_priority); a line longer than logcat's limit
// goes in pieces.
void pump(int fd, bool from_stderr) {
    std::string line;
    char buffer[1024];
    auto write_line = [&] { __android_log_write(from_stderr ? stderr_line_priority(line) : ANDROID_LOG_INFO, "DW4", line.c_str()); };
    for (;;) {
        const ssize_t got = read(fd, buffer, sizeof buffer);
        if (got <= 0) break;
        for (ssize_t i = 0; i < got; ++i) {
            if (buffer[i] == '\n' || line.size() >= 3000) {
                write_line();
                line.clear();
                if (buffer[i] == '\n') continue;
            }
            line.push_back(buffer[i]);
        }
    }
    if (!line.empty()) write_line();
}

void route(FILE* stream, int fd, bool from_stderr) {
    int pipe_fds[2];
    if (pipe(pipe_fds) != 0) return;
    std::fflush(stream);
    setvbuf(stream, nullptr, _IOLBF, 0);
    if (dup2(pipe_fds[1], fd) < 0) {
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        return;
    }
    close(pipe_fds[1]);
    std::thread(pump, pipe_fds[0], from_stderr).detach();
}
} // namespace

void route_output_to_logcat() {
    static bool routed = false;
    if (routed) return;
    routed = true;
    route(stdout, STDOUT_FILENO, false);
    route(stderr, STDERR_FILENO, true);
}

namespace {
// SDL_EnumerateDirectory's names, collected (a relative path that is no
// folder of the internal storage is read from the APK's assets).
SDL_EnumerationResult SDLCALL collect_name(void* names, const char*, const char* name) {
    static_cast<std::vector<std::string>*>(names)->emplace_back(name);
    return SDL_ENUM_CONTINUE;
}

std::vector<std::string> asset_names(const std::string& folder) {
    std::vector<std::string> names;
    if (!SDL_EnumerateDirectory(folder.c_str(), collect_name, &names)) names.clear();
    return names;
}

bool same_contents(const std::filesystem::path& path, const void* data, std::size_t size) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    const std::string have{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    return have.size() == size && std::equal(have.begin(), have.end(), static_cast<const char*>(data));
}

// A game.tsv there that is not in the shipped form: the player's own
// catalog (a translator's full file), which the APK's never replaces.
bool own_catalog(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::string head(64 * 1024, '\0');
    in.read(head.data(), std::streamsize(head.size()));
    head.resize(std::size_t(in.gcount()));
    return !head.empty() && !dw4::i18n::GameTextCatalog::shipped_form(head);
}
} // namespace

std::string android_property(const char* name) {
    char value[PROP_VALUE_MAX] = {};
    if (__system_property_get(name, value) <= 0) return {};
    return value;
}

void android_set_frame_rate(float hz) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return;
    // (The activity's own class: FindClass on this thread would look in the
    // system class loader.)
    jclass type = env->GetObjectClass(activity);
    if (jmethodID method = type ? env->GetStaticMethodID(type, "setFrameRate", "(F)V") : nullptr)
        env->CallStaticVoidMethod(type, method, jfloat(hz));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        std::fprintf(stderr, "display: DW4Activity.setFrameRate(%.0f) failed\n", double(hz));
    }
    if (type) env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
}

void android_show_text_input(int input_type, int x, int y, int w, int h) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return;
    jclass type = env->GetObjectClass(activity);
    if (jmethodID method = type ? env->GetStaticMethodID(type, "showTextInputAgain", "(IIIII)V") : nullptr)
        env->CallStaticVoidMethod(type, method, jint(input_type), jint(x), jint(y), jint(w), jint(h));
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (type) env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
}

void android_restart_text_input() {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return;
    jclass type = env->GetObjectClass(activity);
    if (jmethodID method = type ? env->GetStaticMethodID(type, "restartTextInput", "()V") : nullptr) env->CallStaticVoidMethod(type, method);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (type) env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
}

bool android_copy_secret(const std::string& text) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return false;
    bool ok = false;
    jclass type = env->GetObjectClass(activity);
    jstring jtext = env->NewStringUTF(text.c_str());
    if (jmethodID method = type && jtext ? env->GetStaticMethodID(type, "copySecretText", "(Ljava/lang/String;)Z") : nullptr)
        ok = env->CallStaticBooleanMethod(type, method, jtext) == JNI_TRUE;
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        ok = false;
    }
    if (jtext) env->DeleteLocalRef(jtext);
    if (type) env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
    return ok;
}

void install_bundled_language_packs(const std::filesystem::path& lang_root) {
    if (lang_root.empty()) return;
    int written = 0;
    for (const auto& code : asset_names("lang")) {
        for (const auto& name : asset_names("lang/" + code)) {
            const std::string asset = "lang/" + code + "/" + name;
            const auto target = lang_root / detail::utf8_path(code.c_str()) / detail::utf8_path(name.c_str());
            // (The shipped fan translation's game.tsv, docs/L10N.md 2, never
            // replaces a player's own catalog in its full form.)
            if (name == "game.tsv" && own_catalog(target)) {
                std::printf("language: %s kept (the player's own catalog, not the shipped form)\n", target.c_str());
                continue;
            }
            std::size_t size = 0;
            void* data = SDL_LoadFile(asset.c_str(), &size);
            if (!data) continue;
            if (!same_contents(target, data, size)) {
                std::error_code error;
                std::filesystem::create_directories(target.parent_path(), error);
                std::ofstream out(target, std::ios::binary | std::ios::trunc);
                if (out.write(static_cast<const char*>(data), std::streamsize(size)) && out.flush())
                    ++written;
                else
                    std::fprintf(stderr, "language: %s could not be written to %s\n", asset.c_str(), target.c_str());
            }
            SDL_free(data);
        }
    }
    // The PAL import's map (lang/pal_map.tsv, docs/L10N_PS2.md 8).
    {
        std::size_t size = 0;
        if (void* data = SDL_LoadFile("lang/pal_map.tsv", &size)) {
            const auto target = lang_root / "pal_map.tsv";
            if (!same_contents(target, data, size)) {
                std::error_code error;
                std::filesystem::create_directories(lang_root, error);
                std::ofstream out(target, std::ios::binary | std::ios::trunc);
                if (out.write(static_cast<const char*>(data), std::streamsize(size)) && out.flush()) ++written;
                else std::fprintf(stderr, "language: lang/pal_map.tsv could not be written to %s\n", target.c_str());
            }
            SDL_free(data);
        }
    }
    if (written) std::printf("language: %d language pack files from the APK into %s\n", written, lang_root.c_str());
}

namespace {
std::atomic<bool> g_game_paused{false};
} // namespace

void android_note_game_paused(bool paused) { g_game_paused.store(paused); }

// ---------------------------------------------------------------------------
// The online transport (docs/ANDROID.md, "The online transport")
// ---------------------------------------------------------------------------
namespace {
// The Java side, looked up once on SDL's thread through the app's class
// loader (FindClass on another thread, the HTTP workers', would ask the
// system's loader) and kept as global references: classes, methods and the
// result's fields.
struct OnlineJava {
    jclass https = nullptr, tokens = nullptr, result = nullptr;
    jmethodID request = nullptr, protect = nullptr, unprotect = nullptr;
    jfieldID status = nullptr, body = nullptr, error = nullptr, pin_mismatch = nullptr, server_pin = nullptr;
};
OnlineJava g_online;

JNIEnv* jni() { return static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv()); }

bool clear_exception(JNIEnv* env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionClear();
    return true;
}

jclass app_class(JNIEnv* env, jobject loader, jmethodID load_class, const char* name) {
    jstring text = env->NewStringUTF(name);
    auto* found = static_cast<jclass>(env->CallObjectMethod(loader, load_class, text));
    env->DeleteLocalRef(text);
    if (clear_exception(env) || !found) return nullptr;
    auto* global = static_cast<jclass>(env->NewGlobalRef(found));
    env->DeleteLocalRef(found);
    return global;
}

jbyteArray byte_array(JNIEnv* env, const void* data, std::size_t size) {
    jbyteArray array = env->NewByteArray(jsize(size));
    if (!array) return nullptr;
    if (size) env->SetByteArrayRegion(array, 0, jsize(size), static_cast<const jbyte*>(data));
    return array;
}

std::string array_bytes(JNIEnv* env, jbyteArray array) {
    if (!array) return {};
    const jsize size = env->GetArrayLength(array);
    std::string out(std::size_t(size), '\0');
    if (size) env->GetByteArrayRegion(array, 0, size, reinterpret_cast<jbyte*>(out.data()));
    return out;
}

// Overwrites a Java array that held a secret (the fields with the token, a
// body with a password) before it goes to the garbage collector. (The
// Strings OnlineHttps makes of the fields, the token and its Authorization
// header, cannot be overwritten: they stay until the collector takes them.)
void wipe_array(JNIEnv* env, jbyteArray array) {
    if (!array) return;
    const jsize size = env->GetArrayLength(array);
    if (size <= 0) return;
    const std::vector<jbyte> zeros(std::size_t(size), 0);
    env->SetByteArrayRegion(array, 0, size, zeros.data());
}

void wipe(std::string& secret) {
    std::fill(secret.begin(), secret.end(), '\0');
    secret.clear();
}

// HttpWorker's backend (online/http.hpp): runs on the worker's thread, which
// SDL_GetAndroidJNIEnv attaches to the VM (SDL detaches it when it ends).
online::HttpResponse java_https(const online::HttpsExchange& exchange) {
    online::HttpResponse out;
    JNIEnv* env = jni();
    if (!env || !g_online.request) {
        out.error = "no HTTPS transport (Java is not reachable)";
        return out;
    }
    const auto& request = *exchange.request;
    const auto& endpoint = *exchange.endpoint;
    // The fields OnlineHttps.request takes, each NUL-terminated (a NUL inside
    // one would shift the rest; HTTP headers have none).
    std::vector<std::string> fields{request.method, exchange.url, exchange.user_agent, exchange.token, endpoint.pinned ? "1" : "0", ""};
    for (std::size_t i = 0; i < endpoint.pins.size(); ++i) fields[5] += (i ? "," : "") + endpoint.pins[i];
    for (const auto& [name, value] : request.headers) {
        fields.push_back(name);
        fields.push_back(value);
    }
    if (!request.content_type.empty()) {
        fields.emplace_back("Content-Type");
        fields.push_back(request.content_type);
    }
    std::string packed;
    bool nul = false;
    for (auto& field : fields) {
        nul = nul || field.find('\0') != std::string::npos;
        packed += field;
        packed.push_back('\0');
        wipe(field);
    }
    if (nul) {
        wipe(packed);
        out.error = "a request field holds a NUL byte";
        return out;
    }
    if (env->PushLocalFrame(16) != 0) {
        clear_exception(env);
        wipe(packed);
        out.error = "no memory for the request";
        return out;
    }
    jbyteArray jfields = byte_array(env, packed.data(), packed.size());
    wipe(packed);
    jbyteArray jbody = byte_array(env, request.body.data(), request.body.size());
    jobject result = nullptr;
    if (jfields && jbody) {
        const jint connect = request.best_effort ? online::kHttpNoticeTimeoutMs : online::kHttpConnectTimeoutMs;
        const jint transfer = request.best_effort ? online::kHttpNoticeTimeoutMs : online::kHttpTransferTimeoutMs;
        const jint limit = request.best_effort ? 0 : jint(online::kHttpBodyLimit);
        result = env->CallStaticObjectMethod(g_online.https, g_online.request, jfields, jbody, connect, transfer, limit);
    }
    if (clear_exception(env) || !result) {
        out.error = "the HTTPS request failed in Java";
    } else {
        out.status = int(env->GetIntField(result, g_online.status));
        out.body = array_bytes(env, static_cast<jbyteArray>(env->GetObjectField(result, g_online.body)));
        out.error = array_bytes(env, static_cast<jbyteArray>(env->GetObjectField(result, g_online.error)));
        out.pin_mismatch = env->GetBooleanField(result, g_online.pin_mismatch) == JNI_TRUE;
        out.server_pin = array_bytes(env, static_cast<jbyteArray>(env->GetObjectField(result, g_online.server_pin)));
        clear_exception(env);
    }
    wipe_array(env, jfields);
    wipe_array(env, jbody); // (a login's, a registration's or a password change's JSON holds the password)
    env->PopLocalFrame(nullptr);
    return out;
}

// The remembered logins' protection (online/token_store.hpp, format 2).
std::optional<std::vector<unsigned char>> java_protect(const std::string& secret, const std::string& entropy) {
    JNIEnv* env = jni();
    if (!env || !g_online.protect) return std::nullopt;
    if (env->PushLocalFrame(8) != 0) {
        clear_exception(env);
        return std::nullopt;
    }
    jbyteArray jsecret = byte_array(env, secret.data(), secret.size());
    jbyteArray jentropy = byte_array(env, entropy.data(), entropy.size());
    jobject sealed = jsecret && jentropy ? env->CallStaticObjectMethod(g_online.tokens, g_online.protect, jsecret, jentropy) : nullptr;
    std::optional<std::vector<unsigned char>> out;
    if (!clear_exception(env) && sealed) {
        const std::string bytes = array_bytes(env, static_cast<jbyteArray>(sealed));
        if (!bytes.empty()) out.emplace(bytes.begin(), bytes.end());
    }
    wipe_array(env, jsecret);
    env->PopLocalFrame(nullptr);
    return out;
}

std::optional<std::string> java_unprotect(const std::vector<unsigned char>& blob, const std::string& entropy) {
    JNIEnv* env = jni();
    if (!env || !g_online.unprotect) return std::nullopt;
    if (env->PushLocalFrame(8) != 0) {
        clear_exception(env);
        return std::nullopt;
    }
    jbyteArray jblob = byte_array(env, blob.data(), blob.size());
    jbyteArray jentropy = byte_array(env, entropy.data(), entropy.size());
    auto* opened = jblob && jentropy ? static_cast<jbyteArray>(env->CallStaticObjectMethod(g_online.tokens, g_online.unprotect, jblob, jentropy))
                                     : nullptr;
    std::optional<std::string> out;
    if (!clear_exception(env) && opened) {
        out = array_bytes(env, opened);
        wipe_array(env, opened);
    }
    env->PopLocalFrame(nullptr);
    return out;
}
} // namespace

bool android_register_online_transport() {
    JNIEnv* env = jni();
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) {
        std::fprintf(stderr, "online: no Java activity: the online client has no HTTPS transport\n");
        return false;
    }
    bool ok = false;
    if (env->PushLocalFrame(16) == 0) {
        jclass activity_class = env->GetObjectClass(activity);
        jclass class_class = env->FindClass("java/lang/Class");
        jclass loader_class = env->FindClass("java/lang/ClassLoader");
        jmethodID get_loader = class_class ? env->GetMethodID(class_class, "getClassLoader", "()Ljava/lang/ClassLoader;") : nullptr;
        jmethodID load_class = loader_class ? env->GetMethodID(loader_class, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;") : nullptr;
        jobject loader = get_loader && activity_class ? env->CallObjectMethod(activity_class, get_loader) : nullptr;
        if (!clear_exception(env) && loader && load_class) {
            g_online.https = app_class(env, loader, load_class, "org.dw4pc.game.OnlineHttps");
            g_online.result = app_class(env, loader, load_class, "org.dw4pc.game.OnlineHttps$Result");
            g_online.tokens = app_class(env, loader, load_class, "org.dw4pc.game.OnlineTokens");
        }
        if (g_online.https && g_online.result && g_online.tokens) {
            g_online.request = env->GetStaticMethodID(g_online.https, "request", "([B[BIII)Lorg/dw4pc/game/OnlineHttps$Result;");
            if (!clear_exception(env)) g_online.protect = env->GetStaticMethodID(g_online.tokens, "protect", "([B[B)[B");
            if (!clear_exception(env)) g_online.unprotect = env->GetStaticMethodID(g_online.tokens, "unprotect", "([B[B)[B");
            if (!clear_exception(env)) g_online.status = env->GetFieldID(g_online.result, "status", "I");
            if (!clear_exception(env)) g_online.body = env->GetFieldID(g_online.result, "body", "[B");
            if (!clear_exception(env)) g_online.error = env->GetFieldID(g_online.result, "error", "[B");
            if (!clear_exception(env)) g_online.pin_mismatch = env->GetFieldID(g_online.result, "pinMismatch", "Z");
            if (!clear_exception(env)) g_online.server_pin = env->GetFieldID(g_online.result, "serverPin", "[B");
            ok = !clear_exception(env) && g_online.request && g_online.protect && g_online.unprotect && g_online.status && g_online.body &&
                 g_online.error && g_online.pin_mismatch && g_online.server_pin;
        }
        clear_exception(env);
        env->PopLocalFrame(nullptr);
    } else {
        clear_exception(env);
    }
    env->DeleteLocalRef(activity);
    if (!ok) {
        for (jclass held : {g_online.https, g_online.result, g_online.tokens})
            if (held) env->DeleteGlobalRef(held);
        g_online = OnlineJava{};
        std::fprintf(stderr, "online: OnlineHttps / OnlineTokens not usable: the online client has no HTTPS transport\n");
        return false;
    }
    online::set_https_backend(java_https);
    online::TokenProtector protector;
    protector.format = online::kTokenFormatAndroidKeystore;
    protector.protect = java_protect;
    protector.unprotect = java_unprotect;
    online::set_token_protector(protector);
    std::printf("online: HTTPS transport: the platform's javax.net.ssl through JNI (TLS 1.2/1.3, pinned); logins kept with the Android "
                "Keystore\n");
    return true;
}

} // namespace dw4::game

// DW4Activity.nativeGamePaused: whether the game's thread has reached SDL's
// pause (DID_ENTER_BACKGROUND seen by the lifecycle watch; SDL lets go of the
// OpenGL context right after it), for the surface's end to wait for.
extern "C" JNIEXPORT jboolean JNICALL Java_org_dw4pc_game_DW4Activity_nativeGamePaused(JNIEnv*, jclass) {
    return dw4::game::g_game_paused.load() ? JNI_TRUE : JNI_FALSE;
}
