#pragma once

// The game's folders on each platform (docs/ANDROID.md, Storage): one place
// instead of SDL_GetBasePath at every caller (on Android it is "./").
#include <SDL3/SDL.h>

#include <cstdlib>
#include <filesystem>
#include <string>

namespace dw4::game {

namespace detail {
inline std::filesystem::path utf8_path(const char* text) {
    return text && *text ? std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(text))) : std::filesystem::path();
}
} // namespace detail

// What the menus call the machine the game runs on ("Offline achievements
// stay on this PC", the online screens' "This PC cannot play online"): a
// phone or handheld is no PC.
#ifdef SDL_PLATFORM_ANDROID
inline constexpr const char* kThisMachine = "this device";
inline constexpr const char* kThisMachineStart = "This device";
#else
inline constexpr const char* kThisMachine = "this PC";
inline constexpr const char* kThisMachineStart = "This PC";
#endif

// The game's own folder: settings.ini, saves/, mods/ and data/ (the disc
// image the first start copies or converts) live in it. The PC: the
// program's folder (SDL_GetBasePath). Android: the app's external files
// folder (/storage/emulated/0/Android/data/org.dw4pc.game/files), which a
// PC reaches over USB for imports and exports. Never the internal one
// instead: that would be a new first start without the player's settings,
// saves and disc copy (main stops with a message when the external folder
// cannot be written, app_root_problem). Empty when unknown.
inline std::filesystem::path app_root() {
#if defined(SDL_PLATFORM_ANDROID) && defined(DW4_ANDROID_DET)
    // The det executable (no app, no Java side): DW4_APP_ROOT or the
    // current folder.
    if (const char* root = std::getenv("DW4_APP_ROOT"); root && *root) return detail::utf8_path(root);
    return std::filesystem::current_path();
#elif defined(SDL_PLATFORM_ANDROID)
    return detail::utf8_path(SDL_GetAndroidExternalStoragePath());
#else
    return detail::utf8_path(SDL_GetBasePath());
#endif
}

#ifdef SDL_PLATFORM_ANDROID
// Why the game cannot use app_root() (external storage not mounted or not
// writable), or empty.
inline std::string app_root_problem() {
    if ((SDL_GetAndroidExternalStorageState() & SDL_ANDROID_EXTERNAL_STORAGE_WRITE) && !app_root().empty()) return {};
    return "The game's folder (Android/data/org.dw4pc.game/files) cannot be written: the device's shared storage is not "
           "available. The settings, saves and the disc copy live there; start the game again when the storage is back.";
}
#endif

// Files no other app or USB host should read: the remembered online login
// (saves/online), online.log and controllers.log. Android: the app's
// internal files folder (/data/data/org.dw4pc.game/files). The PC: the same
// as app_root().
inline std::filesystem::path private_root() {
#if defined(SDL_PLATFORM_ANDROID) && !defined(DW4_ANDROID_DET)
    return detail::utf8_path(SDL_GetAndroidInternalStoragePath());
#else
    return app_root();
#endif
}

#ifdef SDL_PLATFORM_ANDROID
// stdout and stderr line by line into logcat (tag "DW4"), from the start of
// main on (platform_android.cpp): the game's own lines, error texts before
// their message boxes, SDL's log.
void route_output_to_logcat();
// The language packs the APK carries (assets lang/<code>/: the repository's
// data/lang, language.ini, textures.tsv and the shipped fan translation's
// game.tsv) into lang_root (app_root()/lang, where the PC build puts them
// next to the program), each file written only when it differs. A game.tsv
// the player copied in that is not in the shipped form (their own full
// catalog) stays, and so do other files there (platform_android.cpp).
void install_bundled_language_packs(const std::filesystem::path& lang_root);
// A system property (getprop), empty when it is unset or the app may not
// read it: the AYN Thor's controller style, persist.sys.gamepad.type.
std::string android_property(const char* name);
// The rate the game presents at, asked of the display for the game's
// surface (DW4Activity.setFrameRate: Surface.setFrameRate, fixed source):
// the Thor's top screen runs 60 or 120 Hz.
void android_set_frame_rate(float hz);
// The system keyboard takes the kind of SDL's text input started last
// (DW4Activity.restartTextInput: InputMethodManager.restartInput).
void android_restart_text_input();
// The keyboard that is up takes another field's input type and place
// (DW4Activity.showTextInputAgain: SDL's show task again, then the restart).
void android_show_text_input(int input_type, int x, int y, int w, int h);
// The game's thread reached SDL's pause (true) or comes back (false): the
// end of the game's surface waits for it (DW4Activity.GameSurface
// .surfaceDestroyed asks nativeGamePaused), so a long pass (a stage load)
// never draws into a released surface.
void android_note_game_paused(bool paused);
// The online client's transport on Android (docs/ANDROID.md, "The online
// transport"): the HTTPS backend of online/http.hpp (OnlineHttps.java:
// HttpsURLConnection with the pins through JNI) and the remembered logins'
// protection of online/token_store.hpp (OnlineTokens.java: the Android
// Keystore). Called once at the start of main on SDL's thread; false (with a
// log line) when Java is not reachable, and the online client then stays
// without a transport (online/cpu_gate.hpp refuses with its texts).
bool android_register_online_transport();
// A secret (an account's recovery code) into the clipboard marked sensitive
// (DW4Activity.copySecretText: ClipDescription.EXTRA_IS_SENSITIVE, so the
// system's copy preview and the keyboards' clipboard history leave it out);
// false when Java is not reachable.
bool android_copy_secret(const std::string& text);
#endif

} // namespace dw4::game
