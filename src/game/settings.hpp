#pragma once

// PC settings of the runtime (settings.ini): window and presentation, audio
// level, keyboard bindings and the extracted game data folder. The F1 menu
// edits them while playing and writes them back.
#include "camera_settings.hpp"
#include "hud_layout.hpp"
#include "comfort_options.hpp"
#include "graphics_options.hpp"
#include "map_options.hpp"
#include "play_options.hpp"
#include "vr_comfort.hpp"

#include "dw4/ini.hpp"
#include "dw4/engine/randomizer_options.hpp"
#include "dw4/pad.hpp"

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>

namespace dw4::game {

struct RandomizerExtra {
    const char* name;
    std::uint32_t mask;
};
inline constexpr RandomizerExtra kRandomizerExtras[] = {
    {"Shuffle elemental weaknesses", engine::randomizer::option::weak_points},
    {"Extra weapon shop offers", engine::randomizer::option::shop},
    {"Shuffle field links", engine::randomizer::option::field_links},
    {"Shuffle dungeon keys", engine::randomizer::option::keys},
};

// The probe alone does not provide an online session. Only offer the
// switch on platforms with an arena backend in the game.
constexpr bool rollback_available() {
#if defined(DW4_ROLLBACK) && defined(__ANDROID__) && (defined(__aarch64__) || defined(__x86_64__))
    return true;
#elif defined(DW4_ROLLBACK) && defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__)) && !defined(_M_ARM64EC) && \
    (!defined(_ITERATOR_DEBUG_LEVEL) || _ITERATOR_DEBUG_LEVEL == 0)
    return true;
#else
    return false;
#endif
}

// Mouse buttons share the same three slots as keyboard keys. Keep the two
// namespaces separate: a mouse button number is never a keyboard index.
struct KeyBinding {
    SDL_Scancode key;
    std::uint8_t mouse = 0;

    constexpr KeyBinding(SDL_Scancode code = SDL_SCANCODE_UNKNOWN) : key(code) {}
    static constexpr KeyBinding button(std::uint8_t id) {
        KeyBinding result;
        if (id >= SDL_BUTTON_LEFT && id <= SDL_BUTTON_X2) result.mouse = id;
        return result;
    }
    constexpr bool operator==(const KeyBinding&) const = default;
};

const char* binding_name(KeyBinding binding);

// The GameCube controls a key or controller input can stand for: the
// buttons, the D-pad and the digital directions of the main stick and the
// C-stick. Like on a GameCube pad the three direction groups are separate
// inputs: the main stick walks, the D-pad and the C-stick move the quick
// panels' cursor (the D-pad and the main stick move menu cursors).
enum class PadKey {
    a, b, x, y, start, l, r, z,
    stick_up, stick_down, stick_left, stick_right,
    dpad_up, dpad_down, dpad_left, dpad_right,
    cstick_up, cstick_down, cstick_left, cstick_right,
    cast_buffs, rapid_attack,
    count
};
// This local input is consumed before any pad is transmitted or recorded.
inline constexpr std::uint32_t kRapidHeld = 1u << 16;
constexpr std::size_t kPadKeyCount = std::size_t(PadKey::count);
enum class PadGroup { buttons, stick, dpad, c_stick };
const char* pad_key_name(PadKey key);      // "A", "Start", "Stick up", "D-pad up", "C-stick up", ...
const char* pad_key_ini_name(PadKey key);  // "a", "start", "stick_up", "dpad_up", "cstick_up", ...
PadGroup pad_key_group(PadKey key);
const char* pad_group_name(PadGroup group); // the F1 menu's section line
struct Settings;
// The control whose keyboard keys include the [chat] key (online that key
// opens the chat line, not the control), nullptr when none.
const char* chat_key_clash(const Settings& settings);
// The game control that has the gesture wheel's button or key, which wins over
// the wheel ("B"; nullptr: none). The D-pad's up and down and the C-stick do
// not count: they have no use while the Digimon stands or walks, and D-pad up
// is the wheel's default button. For the key also the chat's ("Chat key").
// (The button's is about the bindings: a controller that does not play through
// them has no clash, pad_family.hpp uses_bindings.)
const char* gesture_pad_clash(const Settings& settings);
const char* gesture_key_clash(const Settings& settings);
// The same for another key, a place's own ([gestures] key1 to key8).
const char* gesture_key_clash(const Settings& settings, SDL_Scancode key);
// Adds the control to a pad's host input (button bit or stick direction).
void press(PadKey key, HostPadInput& input);

// A controller input bound to a GameCube control: a gamepad button or a
// trigger axis pulled past half way. (A controller's left and right stick
// are always the main stick and the C-stick.)
struct PadInput {
    enum class Kind : std::uint8_t { none, button, axis } kind{};
    int code{}; // SDL_GamepadButton or SDL_GamepadAxis
    bool operator==(const PadInput&) const = default;
};
std::string pad_input_name(const PadInput& input); // "a", "leftshoulder", "righttrigger", ""
PadInput pad_input_from_name(std::string_view name);

// [gamepad] nintendo_layout: how the bindings read a Nintendo pad's face
// buttons (Switch Pro, Switch 2 Pro, Wii U Pro): by the letters printed on
// them (the binding "a" is the A button) or by position like an Xbox pad
// ("a" is the bottom button, B on these pads). pad_family.hpp.
enum class NintendoLayout : std::uint8_t { by_label, by_position };
// [gamepad] gamecube_layout: a GameCube controller plays 1:1 (original, its
// A is the game's A ...) or through the bindings (by its own labels).
enum class GameCubeLayout : std::uint8_t { original, bindings };
// [gamepad] wii_driver: SDL's Wii driver, which reads the Wii U Pro
// Controller. auto (the default): on only while a 057e:0330 device (a Wii U
// Pro Controller or a Wii Remote Plus) is connected, so a Wii remote bar
// such as the DolphinBar (057e:0306) never reaches it; on; off.
enum class WiiDriver : std::uint8_t { automatic, on, off };
// [gamepad] menu_buttons: which controller buttons the port's menus (F1, the
// online screens, the on-screen keyboard) take. layout (the default): the
// controller's own A / Cross confirms and B / Circle goes back, whatever the
// game's bindings (a Nintendo pad as its Nintendo layout reads it, a
// GameCube pad's A and B); bindings: the game's A binding confirms and its
// B binding goes back; everywhere: as layout, and also in the game's own
// windows, whatever the bindings (window_pads.hpp).
enum class MenuButtons : std::uint8_t { layout, bindings, everywhere };
// [gamepad] thor_style: the AYN Thor's own controller setting "Controller
// style" (Thor Settings, or its quick settings tile), which decides the key
// codes of its face buttons, printed in the Nintendo layout (A right, B
// bottom, X top, Y left): standard sends the printed letters' codes (SDL's
// SOUTH is the printed A), xbox sends positions like an Xbox pad (SOUTH is
// the bottom button, printed B). auto (the default): the device's setting as
// Android reports it (persist.sys.gamepad.type), read again while the game
// runs (pad_family.hpp).
enum class ThorStyle : std::uint8_t { automatic, standard, xbox };
// [screen2] mode: the second screen's panels (screen2.hpp: Online, Status,
// Menu) on a second display of the device (the AYN Thor's lower screen):
// auto (the default) uses one when Android reports it, off never does.
// Nothing on the PC, which shows the same panels as an overlay instead.
enum class Screen2Mode : std::uint8_t { automatic, off };
// [screen2] tab: the panel the second screen shows (the last one chosen).
// (chat: CH4, the chat's tab while a world session runs.)
// (gestures: the gestures' large buttons, gesture_ui.hpp; new tabs come last.)
enum class Screen2Tab : std::uint8_t { online, status, menu, chat, gestures };
// [gestures] pad: the controller button that opens the gesture wheel, by its
// place on the pad and not through the [gamepad] bindings. off: only the key.
enum class GesturePad : std::uint8_t { off, dpad_up, left_stick, right_stick, back };
const char* gesture_pad_id(GesturePad pad);           // "dpad_up", ..., "" for off
PadInput gesture_pad_input(GesturePad pad);           // the SDL button; none for off
// [menu] pause_unfocused's default (the owner's decision of 14.11.2026): on
// Android, where the notification shade or the quick settings take the
// controller while the game stays on the screen, the game pauses; on the PC
// (Alt+Tab, a minimized window) it plays on unless the player turns it on.
constexpr bool pause_unfocused_default(bool android) { return android; }
#ifdef __ANDROID__
inline constexpr bool kPauseUnfocusedDefault = pause_unfocused_default(true);
#else
inline constexpr bool kPauseUnfocusedDefault = pause_unfocused_default(false);
#endif

struct Settings {
    // [window]
    int width = 1280;
    int height = 960;
    bool fullscreen = false; // borderless desktop fullscreen
    bool vsync = true;
    bool widescreen = false; // 3D fills wide windows, 2D stays 4:3
    int fps_limit = 0;       // presented frames per second, 0 = no limit
    bool smooth_motion = true; // blend between the 60 Hz steps when presenting faster
    CameraSettings camera;
    VrComfort vr;
    std::array<HudLayout, 4> layouts;
    Visibility visibility;
    const HudLayout& hud_layout(bool lower) const { return layouts[layout_index(camera.view, lower)]; }
    int msaa = 4;            // samples, applied at start-up
    // [window] ui_scale: the size of the port's menus (the F1 menu, the
    // first start's screens, the controller pages, the notices) in percent;
    // 0 = auto: the display's scale on Android (ui_scale_factor), 100 on the
    // PC. Written only once it is not auto (a PC's file stays as it was).
    int ui_scale = 0;
    // [graphics]: texture quality, filtering, LOD bias, sharpening, shadow
    // quality and the texture memory budget (graphics_options.hpp).
    GraphicsOptions graphics;
    // [audio]
    int volume = 100;        // master volume in percent
    // [audio] music / effects / movies: the volume of each group under the
    // master volume in percent (SoundManager::set_mix_gains: the BGM; the
    // sound effects, voices and ambience; the movies' sound). 100 = the game's
    // own mix; written only once one is not 100 (a file stays as it was).
    int music_volume = 100;
    int effects_volume = 100;
    int movie_volume = 100;
    // [menu]
    bool pause_in_menu = true;
    // [menu] pause_unfocused: the game pauses while another window has the
    // focus (Android: the notification shade, the quick settings, while the
    // game stays on the screen; the PC: Alt+Tab, a minimized window), offline
    // only. Default on Android, off on the PC (kPauseUnfocusedDefault); not
    // written while it is the default.
    bool pause_unfocused = kPauseUnfocusedDefault;
    // [preferences]
    bool skip_intro = false;
    // [preferences] language: the game text's display language (docs/L10N.md):
    // "en" (the game's own English text) or a language pack's code (lang/<code>
    // next to the program). Presentation only, never part of the game state.
    std::string language = "en";
    // [gameplay]: optional rebalancing and randomizer (100 / 0 = original)
    int exp_rate = 100, damage_dealt = 100, damage_taken = 100;
    // [randomizer]: the seed new games bind to their save (0 off; the old
    // [gameplay] drop_seed migrates as seed + drops), item drops, enemies
    // (0 off, 1 every enemy on its own, 2 one family per wave) and loading
    // zones (0 off, 1 dungeon entrances within an area).
    std::uint32_t rand_seed = 0;
    bool rand_drops = false;
    bool rand_start_weapon = false;
    int rand_enemies = 0;
    int rand_zones = 0;
    std::uint32_t rand_extras = 0;
    bool import_randomizer(std::string_view text) {
        const auto code = engine::randomizer::parse_code(text);
        if (!code) return false;
        rand_seed = code->seed;
        randomizer_preset((code->flags & 2) != 0);
        rand_enemies = (code->flags & 1) ? 1 : 2;
        rand_extras = engine::randomizer::custom_options(code->flags) & engine::randomizer::kExtraRules;
        return true;
    }
    std::string randomizer_code() const {
        if (!rand_seed || !rand_drops || !rand_start_weapon || !rand_enemies) return {};
        const auto flags = engine::randomizer::custom_flags(rand_extras) | (rand_enemies == 1 ? 1u : 0u) | (rand_zones ? 2u : 0u);
        return std::to_string(flags) + "-" + std::to_string(rand_seed);
    }
    // Both F1 menus use the same presets. Keep a chosen seed, or roll one
    // in the host when activating a preset for the first time.
    void randomizer_preset(bool full) {
        rand_drops = rand_start_weapon = true;
        rand_enemies = 2;
        rand_zones = full ? 1 : 0;
        rand_extras = 0;
    }
    // [gameplay] loading = original / fast: stage loads with the GameCube's
    // disc and loading-thread time, or without it (engine::Cheats::fast_loading).
    bool fast_loading = false;
    // [gameplay] fight_rules and the other rows of F1 > General > Play
    // (play_options.hpp). A file without the keys (before 0.4.0): the new
    // rules, for a player of the preset Original the console's.
    PlayOptions play;
    // [keyboard]: up to three keys or mouse buttons per control (PadKey).
    static constexpr std::size_t kKeysPerButton = 3;
    std::array<std::array<KeyBinding, kKeysPerButton>, kPadKeyCount> keys{};
    // [gamepad]: up to three controller inputs per control, for every controller.
    std::array<std::array<PadInput, kKeysPerButton>, kPadKeyCount> pad{};
    // [gamepad] the controller families (pad_family.hpp): the Nintendo and
    // GameCube layouts, the button pictures ("auto": each player's device,
    // player 1's last used one; else a family id such as "dualsense" or
    // "keyboard" for every player), SDL's Wii driver for the Wii U Pro
    // Controller, the menus' buttons and the GameCube adapter in Wii U mode
    // (gc_adapter.hpp: WinUSB, released while the window is in the
    // background).
    NintendoLayout nintendo_layout = NintendoLayout::by_label;
    GameCubeLayout gamecube_layout = GameCubeLayout::original;
    std::string prompts = "auto";
    WiiDriver wii_driver = WiiDriver::automatic;
    MenuButtons menu_buttons = MenuButtons::layout;
    ThorStyle thor_style = ThorStyle::automatic; // (written only once it is not auto)
    bool gc_adapter = true;
    // [mods]
    std::filesystem::path texture_pack; // the texture pack folder (default mods/textures)
    bool dump_textures = false;         // write decoded textures to mods/dump/textures
    std::set<std::string> disabled_mods; // content mods (mods/<id>) switched off
    // [hud] overhead name tags (overhead_labels.hpp): auto (only with two
    // or more players), all, off; the tag over this machine's own player
    // (online also while alone, unless overhead_labels is off); their size
    // in percent and whether the bars show numbers. parse() reads "others",
    // a mode until 0.2.10, as auto without the own tag.
    std::string overhead_labels = "auto";
    bool own_label = true;
    bool other_looks = true;
    int label_scale = 100;
    bool label_numbers = false;
    bool enemy_health = true; // enemy HP bars and values, independent of player name tags
    int drop_mod_slots = 0; // -1 off, 0 all, 1..5 highlight drops with at least this many Mod slots
    // The HUD's Next LV line (hud_next_level.hpp, next_level_mode.hpp): off,
    // online (only while the engine's online rules are on) or everywhere.
    std::string next_level = "online";
    // The 3D weapon preview in the shops and the inventory (weapon_preview.hpp,
    // weapon_preview_look.hpp): off, alone (the weapon by itself) or held (in
    // the hands of the player's own Digimon).
    std::string weapon_preview = "alone";
    MapOptions minimap;
    // The comfort update's switches ([hud] and [gameplay] keys: the table in
    // comfort_options.hpp), and [gameplay] travel_hint_shown: the short
    // notice about fast travel came once and never again.
    ComfortOptions comfort;
    bool travel_hint_shown = false;
    // [gameplay] hole_hints: how often the hint about the services at a
    // Security Hole came (kHoleHints at most).
    static constexpr int kHoleHints = 3;
    int hole_hints = 0;
    bool auto_update = true;
    // [chat] (release 0.2.6, the chat design 5.6; online only, chat_overlay.hpp):
    // the box on / whispers (whispers, party, notices) / off, the seconds a
    // line shows (5-30, 0 = always), timestamps in the box, the senders'
    // names in relation colours, the box hidden in movies and story scenes,
    // the WORLD_NOTICE toasts as lines, the text size in percent (100-200),
    // the key that opens the input line.
#ifdef SDL_PLATFORM_ANDROID
    std::string chat_box = "auto";
#else
    std::string chat_box = "on";
#endif
    int chat_fade = 10;
    bool chat_timestamps = false;
    bool chat_name_colours = true;
    bool chat_hide_in_scenes = true;
    bool chat_system_lines = true;
    // [chat] global (Addendum G): off hides received Global lines on this
    // machine and refuses /g here (nothing on the wire changes).
    bool chat_global = true;
    int chat_scale = 100;
    SDL_Scancode chat_key = SDL_SCANCODE_T;
    // [chat] phrase1..16 (CH4, the chat design 5.3): the pad's quick phrases;
    // empty (or a line the chat cannot send) = the fixed English default
    // (online/chat_page.hpp). [chat] box also takes "auto" (the Thor's
    // default): with the lower screen's Chat tab showing, the box above shows
    // only new lines, briefly.
    std::array<std::string, 16> chat_phrases{};
    // [gestures] (gesture_wheel.hpp): the wheel's key and controller button
    // (either may be off), whether other players' gestures show, the wheel's
    // eight places (gesture ids clockwise from the top; an id this version
    // does not know leaves the place empty and stays in the file), a direct
    // key per place (none by default; one that is also a game control's key
    // stays the control's), and whether the hint was shown once.
    // The section is written only once something in it is not the default.
    SDL_Scancode gesture_key = SDL_SCANCODE_B;
    GesturePad gesture_pad = GesturePad::dpad_up;
    bool gesture_show_others = true;
    std::array<int, 8> gesture_wheel{1, 2, 3, 4, 5, 6, 7, 8};
    std::array<SDL_Scancode, 8> gesture_keys{};
    bool gesture_hint_seen = false;
    // [discord] Rich Presence (discord_presence.hpp) and the application id.
    static constexpr const char* kDiscordClientId = "1560921673354453093";
    bool discord = true;
    std::string discord_client_id = kDiscordClientId;
    // [achievements] local achievements (achievements.hpp) and their
    // unlock notices.
    bool achievements = true;
    bool achievement_popups = true;
    // [online] net_indicator: the small ping / input delay box in online
    // sessions (round 62).
    bool net_indicator = true;
    // [online] follow_popup: "Follow Kim to Dry Land?" when the party's leader
    // leaves the lobby. Off: every offer is answered Stay, with the chat line.
    bool follow_popup = true;
    // [online] rollback: local prediction for the next launch. Never
    // renegotiate a running session when the player changes this setting.
    bool rollback = false;
    bool direct_connection = false; // opt in to sharing the UDP endpoint with the host / guests
    // [lan] the F1 menus' LAN page (lan_page.hpp): the port it hosts on and
    // the address it joined last. Written only once they are not the
    // defaults (a file without a LAN game stays as it was).
    int lan_port = 52040;
    std::string lan_address;
    // [screen2] the second screen's panels (screen2.hpp): the lower screen's
    // use (Screen2Mode), its tab, and the same panels as an overlay window
    // over the game (the PC's form, and Android's without a second screen;
    // off by default). Each is written only once it is not its default (a
    // PC's file stays as it was).
    Screen2Mode screen2_mode = Screen2Mode::automatic;
    Screen2Tab screen2_tab = Screen2Tab::status;
    bool screen2_overlay = false;
    // [data]
    std::filesystem::path data;
    // The save files of memory card slots A and B (GCI bytes; relative paths
    // are next to the program). Slot B holds a card when its file exists.
    std::filesystem::path save_file = "saves/savedata.dat";
    std::filesystem::path save_file_b = "saves/savedata_b.dat";
    // [data] save_migrated: the old saves/GC/USA save was looked for (and
    // copied into save_file / save_file_b) once.
    bool save_migrated = false;
    // A GCI folder root (Card A / Card B, e.g. Dolphin's GC/USA) used instead
    // of the save files; empty: the save files.
    std::filesystem::path cards;
    // What the slots hold (engine::parse_card_setting: "none", "unformatted",
    // a block count ...), empty: a 2043-block card in A, B when its file (or
    // GCI folder) exists.
    std::string card_a, card_b;

    std::filesystem::path file; // where the settings are read from and saved to

    Settings();
    void reset_keys();
    void reset_pad();
    // local/settings.ini or settings.ini in the working directory, else
    // settings.ini next to the program.
    static Settings load();
    // The settings of a document (load() without the file search). Bindings
    // from before the separate D-pad and C-stick inputs (keyboard / gamepad
    // "up", "down", "left", "right") are migrated, see settings.cpp; so are
    // face button bindings from before the Nintendo layout (they keep
    // reading every pad by position).
    static Settings parse(IniFile ini);
    // Writes the values into the document (the next save() writes the file).
    void store();
    bool save();
    const IniFile& ini() const { return ini_; }

private:
    IniFile ini_;
};

// The settings before the Play rows are those of F1's preset Original.
bool original_presentation(const Settings& settings, bool network = false);

// What a start after trouble with the graphics driver offers (game_main.cpp):
// a window, vsync, 60 pictures per second, no anti-aliasing, no smooth motion
// and the Original graphics. Everything else stays as the player has it.
void use_safer_graphics(Settings& settings);

// The menus' scale (ImGui) for a ui_scale setting (percent, 0 = auto) and
// the display's scale (SDL_GetWindowDisplayScale: Android's density, the
// Thor's 369 dpi panel 2.31). Auto follows the display where the port asks
// for it (Android: follow_display) and is 1 elsewhere, so the PC looks as
// before; a set percent counts everywhere. Between 1 and 4.
float ui_scale_factor(int setting_percent, float display_scale, bool follow_display);
// The menu sizes the F1 menu offers (percent; 0 = auto).
inline constexpr int kUiScaleChoices[] = {0, 100, 125, 150, 175, 200, 225, 250, 300};
// The [screen2] tab's names in settings.ini ("online", "status", "menu").
const char* screen2_tab_id(Screen2Tab tab);

} // namespace dw4::game
