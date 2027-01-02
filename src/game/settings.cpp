#include "settings.hpp"
#include "app_paths.hpp"
#include "next_level_mode.hpp"
#include "weapon_preview_look.hpp"

#include "dw4/pad.hpp"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_keyboard.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <string>
#include <vector>

namespace dw4::game {

const char* binding_name(KeyBinding binding) {
    switch (binding.mouse) {
    case SDL_BUTTON_LEFT: return "Mouse Left";
    case SDL_BUTTON_RIGHT: return "Mouse Right";
    case SDL_BUTTON_MIDDLE: return "Mouse Middle";
    case SDL_BUTTON_X1: return "Mouse X1";
    case SDL_BUTTON_X2: return "Mouse X2";
    }
    const char* name = SDL_GetScancodeName(binding.key);
    return name ? name : "";
}

namespace {

enum class Channel { button, stick, c_stick };

struct KeyInfo {
    const char* name;
    const char* ini;
    PadGroup group;
    Channel channel;
    std::uint32_t bit; // pad_button bit or pad_direction bit of the channel
    std::array<KeyBinding, Settings::kKeysPerButton> keys;
};

// Default keyboard: WASD walk (main stick), the arrow keys are the D-pad and
// the keypad's 8 / 2 / 4 / 6 the C-stick (both move the quick panels'
// cursor), the right hand's I / J / K / L the face buttons.
const std::array<KeyInfo, kPadKeyCount> kKeys{{
    {"A", "a", PadGroup::buttons, Channel::button, pad_button::a, {SDL_SCANCODE_RETURN, SDL_SCANCODE_K, KeyBinding::button(SDL_BUTTON_LEFT)}},
    {"B", "b", PadGroup::buttons, Channel::button, pad_button::b, {SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_L, KeyBinding::button(SDL_BUTTON_RIGHT)}},
    {"X", "x", PadGroup::buttons, Channel::button, pad_button::x, {SDL_SCANCODE_J, SDL_SCANCODE_SPACE}},
    {"Y", "y", PadGroup::buttons, Channel::button, pad_button::y, {SDL_SCANCODE_I}},
    {"Start", "start", PadGroup::buttons, Channel::button, pad_button::start, {SDL_SCANCODE_ESCAPE, SDL_SCANCODE_TAB}},
    {"L", "l", PadGroup::buttons, Channel::button, pad_button::l, {SDL_SCANCODE_Q}},
    {"R", "r", PadGroup::buttons, Channel::button, pad_button::r, {SDL_SCANCODE_E}},
    {"Z", "z", PadGroup::buttons, Channel::button, pad_button::z, {SDL_SCANCODE_Z}},
    {"Stick up", "stick_up", PadGroup::stick, Channel::stick, pad_direction::positive_y, {SDL_SCANCODE_W}},
    {"Stick down", "stick_down", PadGroup::stick, Channel::stick, pad_direction::negative_y, {SDL_SCANCODE_S}},
    {"Stick left", "stick_left", PadGroup::stick, Channel::stick, pad_direction::negative_x, {SDL_SCANCODE_A}},
    {"Stick right", "stick_right", PadGroup::stick, Channel::stick, pad_direction::positive_x, {SDL_SCANCODE_D}},
    {"D-pad up", "dpad_up", PadGroup::dpad, Channel::button, pad_button::up, {SDL_SCANCODE_UP}},
    {"D-pad down", "dpad_down", PadGroup::dpad, Channel::button, pad_button::down, {SDL_SCANCODE_DOWN}},
    {"D-pad left", "dpad_left", PadGroup::dpad, Channel::button, pad_button::left, {SDL_SCANCODE_LEFT}},
    {"D-pad right", "dpad_right", PadGroup::dpad, Channel::button, pad_button::right, {SDL_SCANCODE_RIGHT}},
    {"C-stick up", "cstick_up", PadGroup::c_stick, Channel::c_stick, pad_direction::positive_y, {SDL_SCANCODE_KP_8}},
    {"C-stick down", "cstick_down", PadGroup::c_stick, Channel::c_stick, pad_direction::negative_y, {SDL_SCANCODE_KP_2}},
    {"C-stick left", "cstick_left", PadGroup::c_stick, Channel::c_stick, pad_direction::negative_x, {SDL_SCANCODE_KP_4}},
    {"C-stick right", "cstick_right", PadGroup::c_stick, Channel::c_stick, pad_direction::positive_x, {SDL_SCANCODE_KP_6}},
    {"Cast buffs", "cast_buffs", PadGroup::buttons, Channel::button, pad_button::buffs, {}},
    {"Rapid attack (hold)", "rapid_attack", PadGroup::buttons, Channel::button, kRapidHeld, {}},
}};

// Before the separate D-pad and C-stick inputs, [keyboard] / [gamepad] "up",
// "down", "left" and "right" were one direction input that set the D-pad bit
// and pushed the main stick (keyboard default "W, Up", controller "dpup").
constexpr const char* kLegacyDirections[4] = {"up", "down", "left", "right"};
constexpr PadKey kLegacyStick[4] = {PadKey::stick_up, PadKey::stick_down, PadKey::stick_left, PadKey::stick_right};
constexpr PadKey kLegacyDpad[4] = {PadKey::dpad_up, PadKey::dpad_down, PadKey::dpad_left, PadKey::dpad_right};

std::string key_text(SDL_Scancode code) {
    if (code == SDL_SCANCODE_UNKNOWN) return {};
    const char* name = SDL_GetScancodeName(code);
    return name ? name : std::string();
}

SDL_Scancode key_code(const std::string& text) {
    if (text.empty()) return SDL_SCANCODE_UNKNOWN;
    return SDL_GetScancodeFromName(text.c_str());
}

KeyBinding parse_binding(const std::string& text) {
    for (std::uint8_t id = SDL_BUTTON_LEFT; id <= SDL_BUTTON_X2; ++id) {
        const auto button = KeyBinding::button(id);
        if (SDL_strcasecmp(text.c_str(), binding_name(button)) == 0) return button;
    }
    return key_code(text);
}

// The controls that do nothing while the Digimon stands or walks (they only
// move the cursors): the gesture wheel may share their buttons and keys. (The
// D-pad's left and right change the weapon.)
bool free_while_standing(PadKey key) {
    return key == PadKey::dpad_up || key == PadKey::dpad_down || kKeys[std::size_t(key)].group == PadGroup::c_stick;
}

// "1,2,3": the wheel's eight places. A missing or broken entry keeps its
// default; any number stays as it is (an id of a later version).
std::array<int, 8> parse_places(std::string_view list, std::array<int, 8> places) {
    for (std::size_t i = 0; i < places.size() && !list.empty(); ++i) {
        const auto comma = std::min(list.find(','), list.size());
        std::string_view entry = list.substr(0, comma);
        list.remove_prefix(std::min(comma + 1, list.size()));
        while (!entry.empty() && entry.front() == ' ') entry.remove_prefix(1);
        while (!entry.empty() && entry.back() == ' ') entry.remove_suffix(1);
        int id = 0;
        const char* const end = entry.data() + entry.size();
        if (const auto [last, error] = std::from_chars(entry.data(), end, id); error == std::errc() && last == end && id >= 0) places[i] = id;
    }
    return places;
}
constexpr std::array<int, 8> kGesturePlacesDefault{1, 2, 3, 4, 5, 6, 7, 8};

bool arrow_key(SDL_Scancode code) {
    return code == SDL_SCANCODE_UP || code == SDL_SCANCODE_DOWN || code == SDL_SCANCODE_LEFT || code == SDL_SCANCODE_RIGHT;
}

// "Return, Space, K": up to three names.
std::vector<std::string> split_names(const std::string& value) {
    std::vector<std::string> names;
    std::size_t start = 0;
    for (std::size_t k = 0; k < Settings::kKeysPerButton && start <= value.size(); ++k) {
        const auto comma = std::min(value.find(',', start), value.size());
        std::string name = value.substr(start, comma - start);
        while (!name.empty() && name.front() == ' ') name.erase(name.begin());
        while (!name.empty() && name.back() == ' ') name.pop_back();
        names.push_back(std::move(name));
        start = comma + 1;
    }
    return names;
}

template <class T, class Parse>
std::array<T, Settings::kKeysPerButton> parse_list(const std::string& value, Parse parse) {
    std::array<T, Settings::kKeysPerButton> result{};
    const auto names = split_names(value);
    for (std::size_t k = 0; k < names.size() && k < result.size(); ++k) result[k] = parse(names[k]);
    return result;
}

// A default binding gives way to the bindings the file sets (a key or
// controller input stands for one control only): a migrated layout that
// keeps the arrow keys on the main stick leaves the D-pad without them.
template <class T>
void drop_defaults_in_use(std::array<std::array<T, Settings::kKeysPerButton>, kPadKeyCount>& bindings,
                          const std::array<bool, kPadKeyCount>& from_file) {
    for (std::size_t i = 0; i < kPadKeyCount; ++i) {
        if (from_file[i]) continue;
        for (auto& input : bindings[i]) {
            if (input == T{}) continue;
            for (std::size_t j = 0; j < kPadKeyCount; ++j)
                if (from_file[j] && std::find(bindings[j].begin(), bindings[j].end(), input) != bindings[j].end()) input = T{};
        }
    }
}

// (On Android the app's external files folder, app_paths.hpp.)
std::filesystem::path program_folder() { return app_root(); }

} // namespace

// GameCube layout on a standard controller: A south, B east, X west, Y north,
// L the left trigger or shoulder, R the right trigger, Z the right shoulder,
// the D-pad the D-pad. The left stick is the main stick and the right stick
// the C-stick (game_main.cpp); stick directions take no button by default.
using B = PadInput::Kind;
const std::array<std::array<PadInput, Settings::kKeysPerButton>, kPadKeyCount> kPadDefaults{{
    {{{B::button, SDL_GAMEPAD_BUTTON_SOUTH}}},
    {{{B::button, SDL_GAMEPAD_BUTTON_EAST}}},
    {{{B::button, SDL_GAMEPAD_BUTTON_WEST}}},
    {{{B::button, SDL_GAMEPAD_BUTTON_NORTH}}},
    {{{B::button, SDL_GAMEPAD_BUTTON_START}}},
    {{{B::axis, SDL_GAMEPAD_AXIS_LEFT_TRIGGER}, {B::button, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER}}},
    {{{B::axis, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER}}},
    {{{B::button, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}}},
    {}, {}, {}, {},
    {{{B::button, SDL_GAMEPAD_BUTTON_DPAD_UP}}},
    {{{B::button, SDL_GAMEPAD_BUTTON_DPAD_DOWN}}},
    {{{B::button, SDL_GAMEPAD_BUTTON_DPAD_LEFT}}},
    {{{B::button, SDL_GAMEPAD_BUTTON_DPAD_RIGHT}}},
    {}, {}, {}, {},
    {}, {}, // Cast buffs and rapid attack have no default binding.
}};

const char* pad_key_name(PadKey key) { return kKeys[std::size_t(key)].name; }
const char* pad_key_ini_name(PadKey key) { return kKeys[std::size_t(key)].ini; }
PadGroup pad_key_group(PadKey key) { return kKeys[std::size_t(key)].group; }

const char* chat_key_clash(const Settings& settings) {
    for (std::size_t i = 0; i < kPadKeyCount; ++i)
        for (const auto key : settings.keys[i])
            if (key != SDL_SCANCODE_UNKNOWN && key == settings.chat_key) return kKeys[i].name;
    return nullptr;
}

const char* gesture_pad_id(GesturePad pad) {
    switch (pad) {
    case GesturePad::off: break;
    case GesturePad::dpad_up: return "dpad_up";
    case GesturePad::left_stick: return "left_stick";
    case GesturePad::right_stick: return "right_stick";
    case GesturePad::back: return "back";
    }
    return "";
}

PadInput gesture_pad_input(GesturePad pad) {
    switch (pad) {
    case GesturePad::off: break;
    case GesturePad::dpad_up: return {PadInput::Kind::button, SDL_GAMEPAD_BUTTON_DPAD_UP};
    case GesturePad::left_stick: return {PadInput::Kind::button, SDL_GAMEPAD_BUTTON_LEFT_STICK};
    case GesturePad::right_stick: return {PadInput::Kind::button, SDL_GAMEPAD_BUTTON_RIGHT_STICK};
    case GesturePad::back: return {PadInput::Kind::button, SDL_GAMEPAD_BUTTON_BACK};
    }
    return {};
}

const char* gesture_pad_clash(const Settings& settings) {
    const PadInput button = gesture_pad_input(settings.gesture_pad);
    if (button.kind == PadInput::Kind::none) return nullptr;
    for (std::size_t i = 0; i < kPadKeyCount; ++i)
        if (!free_while_standing(PadKey(i)) && std::find(settings.pad[i].begin(), settings.pad[i].end(), button) != settings.pad[i].end())
            return kKeys[i].name;
    return nullptr;
}

const char* gesture_key_clash(const Settings& settings) { return gesture_key_clash(settings, settings.gesture_key); }

const char* gesture_key_clash(const Settings& settings, SDL_Scancode key) {
    if (key == SDL_SCANCODE_UNKNOWN) return nullptr;
    for (std::size_t i = 0; i < kPadKeyCount; ++i)
        if (!free_while_standing(PadKey(i)) && std::find(settings.keys[i].begin(), settings.keys[i].end(), key) != settings.keys[i].end())
            return kKeys[i].name;
    return key == settings.chat_key ? "Chat key" : nullptr;
}

const char* pad_group_name(PadGroup group) {
    switch (group) {
    case PadGroup::buttons: return "Buttons";
    case PadGroup::stick: return "Main stick (walks)";
    case PadGroup::dpad: return "D-pad (menus, quick panel cursor)";
    case PadGroup::c_stick: return "C-stick (quick panel cursor)";
    }
    return "";
}

void press(PadKey key, HostPadInput& input) {
    const auto& info = kKeys[std::size_t(key)];
    switch (info.channel) {
    case Channel::button: input.buttons |= info.bit; break;
    case Channel::stick: input.stick_directions |= info.bit; break;
    case Channel::c_stick: input.c_stick_directions |= info.bit; break;
    }
}

std::string pad_input_name(const PadInput& input) {
    const char* name = nullptr;
    if (input.kind == PadInput::Kind::button) name = SDL_GetGamepadStringForButton(SDL_GamepadButton(input.code));
    else if (input.kind == PadInput::Kind::axis) name = SDL_GetGamepadStringForAxis(SDL_GamepadAxis(input.code));
    return name ? name : std::string();
}

PadInput pad_input_from_name(std::string_view text) {
    if (text.empty()) return {};
    const std::string name(text);
    if (const auto button = SDL_GetGamepadButtonFromString(name.c_str()); button != SDL_GAMEPAD_BUTTON_INVALID)
        return {PadInput::Kind::button, int(button)};
    if (const auto axis = SDL_GetGamepadAxisFromString(name.c_str());
        axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
        return {PadInput::Kind::axis, int(axis)};
    return {};
}

Settings::Settings() {
    reset_keys();
    reset_pad();
}

void Settings::reset_pad() { pad = kPadDefaults; }

void Settings::reset_keys() {
    for (std::size_t i = 0; i < kPadKeyCount; ++i) keys[i] = kKeys[i].keys;
}

Settings Settings::load() {
    IniFile ini;
    std::filesystem::path file;
    const std::filesystem::path candidates[] = {"local/settings.ini", "settings.ini", program_folder() / "settings.ini"};
    for (const auto& candidate : candidates) {
        if (auto found = IniFile::load(candidate)) {
            ini = std::move(*found);
            file = candidate;
            break;
        }
    }
    Settings settings = parse(std::move(ini));
    settings.file = file.empty() ? program_folder() / "settings.ini" : file;
    return settings;
}

Settings Settings::parse(IniFile document) {
    Settings settings;
    settings.ini_ = std::move(document);
    const auto& ini = settings.ini_;
    settings.width = std::clamp(ini.get_int("window", "width", settings.width), 320, 7680);
    settings.height = std::clamp(ini.get_int("window", "height", settings.height), 240, 4320);
    settings.fullscreen = ini.get_bool("window", "fullscreen", ini.get_bool("window", "borderless", settings.fullscreen));
    settings.vsync = ini.get_bool("window", "vsync", settings.vsync);
    settings.widescreen = ini.get_bool("window", "widescreen", ini.get_or("preferences", "aspect", "") == "16:9");
    settings.fps_limit = std::clamp(ini.get_int("window", "fps_limit", settings.fps_limit), 0, 1000);
    settings.smooth_motion = ini.get_bool("window", "smooth_motion", settings.smooth_motion);
    const auto camera_mode = ini.get_or("camera", "view", "original");
    for (std::size_t i = 0; i < std::size(kCameraWords); ++i)
        if (camera_mode == kCameraWords[i]) settings.camera.view = CameraView(i);
    for (const auto& slider : kCameraSliders)
        settings.camera.*slider.value = ini.get_int("camera", slider.key, settings.camera.*slider.value);
    settings.camera.invert_y = ini.get_bool("camera", "invert_y", settings.camera.invert_y);
    settings.camera.split_screen = ini.get_bool("camera", "split_screen", settings.camera.split_screen);
    settings.camera = clamp_camera(settings.camera);
    const auto turn = ini.get_or("vr", "turn", "snap");
    for (std::size_t i = 0; i < std::size(kVrTurnWords); ++i)
        if (turn == kVrTurnWords[i]) settings.vr.turn = VrTurn(i);
    for (const auto& slider : kVrSliders)
        settings.vr.*slider.value = ini.get_int("vr", slider.key, settings.vr.*slider.value);
    for (const auto& toggle : kVrToggles)
        settings.vr.*toggle.value = ini.get_bool("vr", toggle.key, settings.vr.*toggle.value);
    settings.vr = clamp_vr(settings.vr);
    settings.msaa = std::clamp(ini.get_int("window", "msaa", settings.msaa), 0, 16);
    if (const auto scale = ini.get("window", "ui_scale"); scale && *scale != "auto") {
        // (A percent; a value this build cannot read stays auto.)
        const int percent = ini.get_int("window", "ui_scale", 0);
        settings.ui_scale = percent > 0 ? std::clamp(percent, 100, 400) : 0;
    }
    settings.volume = std::clamp(ini.get_int("audio", "volume", settings.volume), 0, 100);
    settings.music_volume = std::clamp(ini.get_int("audio", "music", settings.music_volume), 0, 100);
    settings.effects_volume = std::clamp(ini.get_int("audio", "effects", settings.effects_volume), 0, 100);
    settings.movie_volume = std::clamp(ini.get_int("audio", "movies", settings.movie_volume), 0, 100);
    settings.pause_in_menu = ini.get_bool("menu", "pause", settings.pause_in_menu);
    settings.pause_unfocused = ini.get_bool("menu", "pause_unfocused", settings.pause_unfocused);
    settings.skip_intro = ini.get_bool("preferences", "skip_intro", settings.skip_intro);
    // (A code the language packs could name: lowercase letters, digits, '-'.)
    if (std::string language = ini.get_or("preferences", "language", settings.language);
        language.size() >= 2 && language.size() <= 8 &&
        std::all_of(language.begin(), language.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }))
        settings.language = std::move(language);
    settings.exp_rate = std::clamp(ini.get_int("gameplay", "exp_rate", settings.exp_rate), 10, 1000);
    settings.damage_dealt = std::clamp(ini.get_int("gameplay", "damage_dealt", settings.damage_dealt), 10, 1000);
    settings.damage_taken = std::clamp(ini.get_int("gameplay", "damage_taken", settings.damage_taken), 10, 1000);
    if (ini.get("randomizer", "seed")) {
        settings.rand_seed = std::uint32_t(std::max(0, ini.get_int("randomizer", "seed", 0)));
        settings.rand_drops = ini.get_bool("randomizer", "drops", false);
        settings.rand_start_weapon = ini.get_bool("randomizer", "start_weapon", false);
        settings.rand_extras = std::uint32_t(std::max(0, ini.get_int("randomizer", "extras", 0))) & engine::randomizer::kExtraRules;
        const std::string enemies = ini.get_or("randomizer", "enemies", "off");
        settings.rand_enemies = enemies == "wave" ? 2 : enemies == "each" ? 1 : 0;
        settings.rand_zones = ini.get_or("randomizer", "zones", "off") == "dungeons" ? 1 : 0;
    } else if (const int drop_seed = ini.get_int("gameplay", "drop_seed", 0); drop_seed > 0) {
        // The item drop seed of earlier versions: the same drops.
        settings.rand_seed = std::uint32_t(drop_seed);
        settings.rand_drops = true;
    }
    {
        std::string loading = ini.get_or("gameplay", "loading", "original");
        for (auto& c : loading) c = char(std::tolower(static_cast<unsigned char>(c)));
        settings.fast_loading = loading == "fast";
    }
    settings.hole_hints = std::clamp(ini.get_int("gameplay", "hole_hints", settings.hole_hints), 0, Settings::kHoleHints);
    // [keyboard]: the controls the file names, then the old direction
    // inputs: their keys go to the main stick, except the arrow keys, which
    // stay the D-pad's (the new default) unless a direction had only arrow
    // keys - then they keep walking and the D-pad keys stay unbound.
    std::array<bool, kPadKeyCount> keys_from_file{};
    for (std::size_t i = 0; i < kPadKeyCount; ++i)
        if (const auto value = ini.get("keyboard", kKeys[i].ini)) {
            settings.keys[i] = parse_list<KeyBinding>(*value, parse_binding);
            keys_from_file[i] = true;
        }
    // Earlier versions wrote all bindings, including the defaults. Migrate
    // only unchanged rows, once. A custom Space elsewhere takes precedence
    // in drop_defaults_in_use, as does a deliberately cleared slot on reload.
    if (!ini.get_int("keyboard", "mouse_bindings", 0)) {
        const auto migrate = [&](PadKey control, std::array<KeyBinding, kKeysPerButton> previous) {
            const auto i = std::size_t(control);
            if (keys_from_file[i] && settings.keys[i] == previous) {
                settings.keys[i] = kKeys[i].keys;
                keys_from_file[i] = false;
            }
        };
        migrate(PadKey::a, {SDL_SCANCODE_RETURN, SDL_SCANCODE_SPACE, SDL_SCANCODE_K});
        migrate(PadKey::b, {SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_L});
        migrate(PadKey::x, {SDL_SCANCODE_J});
    }
    for (int d = 0; d < 4; ++d) {
        const auto value = ini.get("keyboard", kLegacyDirections[d]);
        const auto stick = std::size_t(kLegacyStick[d]);
        if (!value || keys_from_file[stick]) continue;
        const auto old = parse_list<KeyBinding>(*value, key_code);
        std::array<KeyBinding, kKeysPerButton> walk{};
        std::size_t count = 0;
        for (const auto code : old)
            if (code != SDL_SCANCODE_UNKNOWN && !arrow_key(code.key)) walk[count++] = code;
        settings.keys[stick] = count ? walk : old;
        keys_from_file[stick] = true;
    }
    drop_defaults_in_use(settings.keys, keys_from_file);
    // [gamepad]: the old direction inputs were the D-pad buttons by default
    // and become the D-pad (which no longer walks, like on the GameCube).
    std::array<bool, kPadKeyCount> pad_from_file{};
    for (std::size_t i = 0; i < kPadKeyCount; ++i)
        if (const auto value = ini.get("gamepad", kKeys[i].ini)) {
            settings.pad[i] = parse_list<PadInput>(*value, [](const std::string& name) { return pad_input_from_name(name); });
            pad_from_file[i] = true;
        }
    for (int d = 0; d < 4; ++d) {
        const auto value = ini.get("gamepad", kLegacyDirections[d]);
        const auto dpad = std::size_t(kLegacyDpad[d]);
        if (!value || pad_from_file[dpad]) continue;
        settings.pad[dpad] = parse_list<PadInput>(*value, [](const std::string& name) { return pad_input_from_name(name); });
        pad_from_file[dpad] = true;
    }
    drop_defaults_in_use(settings.pad, pad_from_file);
    // The controller families (pad_family.hpp). A file from before the
    // Nintendo layout that binds the face buttons its own way keeps reading
    // every pad by position, as those bindings were made for (a Switch pad's
    // A that a player put on "b" stays where he put it); untouched face
    // buttons read Nintendo pads by their letters.
    if (const auto layout = ini.get("gamepad", "nintendo_layout")) {
        settings.nintendo_layout = *layout == "position" ? NintendoLayout::by_position : NintendoLayout::by_label;
    } else {
        bool custom_faces = false;
        for (const auto key : {PadKey::a, PadKey::b, PadKey::x, PadKey::y})
            if (pad_from_file[std::size_t(key)] && settings.pad[std::size_t(key)] != kPadDefaults[std::size_t(key)]) custom_faces = true;
        settings.nintendo_layout = custom_faces ? NintendoLayout::by_position : NintendoLayout::by_label;
    }
    settings.gamecube_layout =
        ini.get_or("gamepad", "gamecube_layout", "original") == "bindings" ? GameCubeLayout::bindings : GameCubeLayout::original;
    settings.prompts = ini.get_or("gamepad", "prompts", settings.prompts);
    {
        // ("true" / "false" from an earlier build of this round read as on / off.)
        std::string wii = ini.get_or("gamepad", "wii_driver", "auto");
        for (auto& c : wii) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (wii == "on" || wii == "1" || wii == "true" || wii == "yes") settings.wii_driver = WiiDriver::on;
        else if (wii == "off" || wii == "0" || wii == "false" || wii == "no") settings.wii_driver = WiiDriver::off;
        else settings.wii_driver = WiiDriver::automatic;
    }
    {
        const std::string buttons = ini.get_or("gamepad", "menu_buttons", "layout");
        settings.menu_buttons = buttons == "bindings" ? MenuButtons::bindings : buttons == "everywhere" ? MenuButtons::everywhere : MenuButtons::layout;
    }
    settings.gc_adapter = ini.get_bool("gamepad", "gc_adapter", settings.gc_adapter);
    {
        const std::string style = ini.get_or("gamepad", "thor_style", "auto");
        settings.thor_style = style == "standard" ? ThorStyle::standard : style == "xbox" ? ThorStyle::xbox : ThorStyle::automatic;
    }
    {
        // (A value this build does not read keeps the default.)
        auto& g = settings.graphics;
        if (const auto v = ini.get("graphics", "texture_quality"))
            if (const auto q = parse_texture_quality(*v)) g.texture_quality = *q;
        if (const auto v = ini.get("graphics", "texture_filter"))
            if (const auto f = parse_texture_filter(*v)) g.texture_filter = *f;
        if (const auto v = ini.get("graphics", "lod_bias"))
            if (const auto b = parse_lod_bias(*v)) g.lod_bias = *b;
        if (const auto v = ini.get("graphics", "sharpening"))
            if (const auto sh = parse_sharpening(*v)) g.sharpening = *sh;
        if (const auto v = ini.get("graphics", "shadow_quality"))
            if (const auto q = parse_shadow_quality(*v)) g.shadow_quality = *q;
        g.texture_memory_mb = ini.get_int("graphics", "texture_memory", g.texture_memory_mb);
        g = g.clamped();
        // A settings.ini written before the Graphics options (its [window]
        // stored, no [graphics] key): the F1 preset it was set to stays
        // what it shows. Original takes the game's own textures and
        // shadows, Modernized the pack's 4x level, 16x anisotropic
        // filtering and the 4x shadow map; any other choice keeps the
        // defaults (Custom either way).
        bool graphics_stored = false;
        for (const char* key : {"texture_quality", "texture_filter", "lod_bias", "sharpening", "shadow_quality", "texture_memory"})
            if (ini.get("graphics", key)) graphics_stored = true;
        if (!graphics_stored && ini.get("window", "width")) {
            const bool original = !settings.widescreen && !settings.smooth_motion && settings.msaa == 0 && !settings.skip_intro &&
                                  !settings.fast_loading && settings.exp_rate == 100 && settings.damage_dealt == 100 &&
                                  settings.damage_taken == 100 && settings.rand_seed == 0;
            const bool modernized = settings.widescreen && settings.smooth_motion && settings.msaa >= 4 && settings.skip_intro &&
                                    settings.fast_loading;
            if (original || modernized) g = preset_graphics(modernized, g);
            // Only applying Modernized again opts an old installation into Soft.
            if (modernized) g.shadow_quality = ShadowQuality::high;
        }
    }
    // F1 > General > Play: the first start of 0.4.0 finds no key and takes the
    // new rules, for a player of the preset Original the console's.
    settings.play = first_play_options(original_presentation(settings));
    for (const auto& row : kPlayRows)
        if (auto word = ini.get("gameplay", row.key)) {
            for (auto& c : *word) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (*word == row.words[0]) settings.play.*row.on = false;
            else if (*word == row.words[1]) settings.play.*row.on = true;
        }
    settings.texture_pack = ini.get_or("mods", "textures", "");
    settings.dump_textures = ini.get_bool("mods", "dump_textures", settings.dump_textures);
    {
        const std::string list = ini.get_or("mods", "disabled", "");
        std::size_t start = 0;
        while (start < list.size()) {
            const auto comma = std::min(list.find(',', start), list.size());
            std::string id = list.substr(start, comma - start);
            while (!id.empty() && id.front() == ' ') id.erase(id.begin());
            while (!id.empty() && id.back() == ' ') id.pop_back();
            if (!id.empty()) settings.disabled_mods.insert(id);
            start = comma + 1;
        }
    }
    settings.overhead_labels = ini.get_or("hud", "overhead_labels", settings.overhead_labels);
    settings.other_looks = ini.get_bool("hud", "other_looks", true);
    settings.own_label = ini.get_bool("hud", "own_label", settings.own_label);
    {
        // "others" (every tag but the own one) was a mode of its own until
        // 0.2.10: whoever chose it keeps what it showed, as auto without the
        // own tag (overhead_labels.hpp). The next store writes it that way;
        // an earlier version reads that as its own auto.
        std::string mode = settings.overhead_labels;
        for (auto& c : mode) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (mode == "others") {
            settings.overhead_labels = "auto";
            settings.own_label = false;
        }
    }
    settings.label_scale = std::clamp(ini.get_int("hud", "label_scale", settings.label_scale), 50, 200);
    settings.label_numbers = ini.get_bool("hud", "label_numbers", settings.label_numbers);
    settings.enemy_health = ini.get_bool("hud", "enemy_health", settings.enemy_health);
    settings.drop_mod_slots = std::clamp(ini.get_int("hud", "drop_mod_slots", settings.drop_mod_slots), -1, 5);
    for (std::size_t i = 0; i < settings.layouts.size(); ++i) {
        auto& layout = settings.layouts[i];
        for (const auto& c : kHudComponents) {
            for (const auto& f : kHudFields) {
                auto& v = (layout.*c.part).*f.value;
                v = ini.get_int(kHudSections[i], std::string(c.key) + f.key, v);
            }
        }
        layout = clamp_layout(layout);
    }
    settings.visibility.own = effect_level(ini.get_int("hud", "own_effects", 100));
    settings.visibility.team = effect_level(ini.get_int("hud", "team_effects", 100));
    settings.visibility.reduce_flashes = ini.get_bool("hud", "reduce_flashes", false);
    settings.visibility.warnings = ini.get_bool("hud", "attack_warnings", false);
    settings.visibility.combat_meter = ini.get_bool("hud", "combat_meter", false);
    settings.next_level = next_level_mode_name(parse_next_level_mode(ini.get_or("hud", "next_level", settings.next_level)));
    settings.weapon_preview = weapon_look_name(parse_weapon_look(ini.get_or("hud", "weapon_preview", settings.weapon_preview)));
    for (const auto& s : kComfortSwitches) settings.comfort.*s.on = ini.get_bool(s.section, s.key, settings.comfort.*s.on);
    settings.travel_hint_shown = ini.get_bool("gameplay", "travel_hint_shown", settings.travel_hint_shown);
    settings.auto_update = ini.get_bool("updates", "automatic", settings.auto_update);
    auto& map = settings.minimap;
    map.enabled = ini.get_bool("minimap", "enabled", map.enabled);
    map.fit = ini.get_bool("minimap", "fit", map.fit);
    for (const auto& layer : kMapLayers)
        map.*layer.visible = ini.get_bool("minimap", layer.key, map.*layer.visible);
    for (const auto& scale : kMapScales)
        map.*scale.value = std::clamp(ini.get_int("minimap", scale.key, map.*scale.value), scale.low, scale.high);
    settings.discord = ini.get_bool("discord", "enabled", settings.discord);
    settings.discord_client_id = ini.get_or("discord", "client_id", settings.discord_client_id);
    // (An id is digits only; anything else falls back to the default.)
    if (settings.discord_client_id.empty() || settings.discord_client_id.size() > 24 ||
        !std::all_of(settings.discord_client_id.begin(), settings.discord_client_id.end(), [](char c) { return c >= '0' && c <= '9'; }))
        settings.discord_client_id = kDiscordClientId;
    settings.achievements = ini.get_bool("achievements", "enabled", settings.achievements);
    settings.achievement_popups = ini.get_bool("achievements", "popups", settings.achievement_popups);
    settings.net_indicator = ini.get_bool("online", "net_indicator", settings.net_indicator);
    settings.follow_popup = ini.get_bool("online", "follow_popup", settings.follow_popup);
    if (rollback_available()) {
        settings.rollback = ini.get_bool("online", "rollback", false);
        settings.direct_connection = settings.rollback && ini.get_bool("online", "direct_connection", false);
    }
    {
        std::string box = ini.get_or("chat", "box", settings.chat_box);
        std::transform(box.begin(), box.end(), box.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        settings.chat_box = box == "off" || box == "whispers" || box == "auto" ? box : "on";
        const int fade = ini.get_int("chat", "fade", settings.chat_fade);
        settings.chat_fade = fade <= 0 ? 0 : std::clamp(fade, 5, 30);
        settings.chat_timestamps = ini.get_bool("chat", "timestamps", settings.chat_timestamps);
        settings.chat_name_colours = ini.get_bool("chat", "name_colours", settings.chat_name_colours);
        settings.chat_hide_in_scenes = ini.get_bool("chat", "hide_in_scenes", settings.chat_hide_in_scenes);
        settings.chat_system_lines = ini.get_bool("chat", "system_lines", settings.chat_system_lines);
        settings.chat_global = ini.get_bool("chat", "global", settings.chat_global);
        settings.chat_scale = std::clamp(ini.get_int("chat", "scale", settings.chat_scale), 100, 200);
        // (An unknown key name keeps T.)
        if (const SDL_Scancode key = key_code(ini.get_or("chat", "key", key_text(settings.chat_key))); key != SDL_SCANCODE_UNKNOWN)
            settings.chat_key = key;
        for (std::size_t i = 0; i < settings.chat_phrases.size(); ++i)
            settings.chat_phrases[i] = ini.get_or("chat", "phrase" + std::to_string(i + 1), "");
    }
    // [gestures]: an empty key or pad is off; a name this build does not know
    // keeps the default.
    if (const auto name = ini.get("gestures", "key"))
        if (const SDL_Scancode key = key_code(*name); key != SDL_SCANCODE_UNKNOWN || name->empty()) settings.gesture_key = key;
    if (auto name = ini.get("gestures", "pad")) {
        std::transform(name->begin(), name->end(), name->begin(), [](unsigned char c) { return char(std::tolower(c)); });
        for (const GesturePad pad : {GesturePad::off, GesturePad::dpad_up, GesturePad::left_stick, GesturePad::right_stick, GesturePad::back})
            if (*name == gesture_pad_id(pad)) settings.gesture_pad = pad;
    }
    settings.gesture_show_others = ini.get_bool("gestures", "show_others", settings.gesture_show_others);
    settings.gesture_wheel = parse_places(ini.get_or("gestures", "wheel", ""), kGesturePlacesDefault);
    for (std::size_t i = 0; i < settings.gesture_keys.size(); ++i)
        settings.gesture_keys[i] = key_code(ini.get_or("gestures", "key" + std::to_string(i + 1), ""));
    settings.gesture_hint_seen = ini.get_bool("gestures", "hint_seen", settings.gesture_hint_seen);
    if (const int port = ini.get_int("lan", "port", settings.lan_port); port >= 1024 && port <= 65535) settings.lan_port = port;
    if (const auto address = ini.get("lan", "address"); address && address->size() <= 255) settings.lan_address = *address;
    settings.screen2_mode = ini.get_or("screen2", "mode", "auto") == "off" ? Screen2Mode::off : Screen2Mode::automatic;
    {
        const std::string tab = ini.get_or("screen2", "tab", screen2_tab_id(settings.screen2_tab));
        for (const Screen2Tab t : {Screen2Tab::online, Screen2Tab::status, Screen2Tab::menu, Screen2Tab::chat, Screen2Tab::gestures})
            if (tab == screen2_tab_id(t)) settings.screen2_tab = t;
    }
    settings.screen2_overlay = ini.get_bool("screen2", "overlay", settings.screen2_overlay);
    settings.data = ini.get_or("data", "path", "");
    settings.save_file = ini.get_or("data", "save", settings.save_file.string());
    settings.save_file_b = ini.get_or("data", "save_b", settings.save_file_b.string());
    settings.save_migrated = ini.get_bool("data", "save_migrated", settings.save_migrated);
    settings.cards = ini.get_or("data", "cards", "");
    settings.card_a = ini.get_or("data", "card_a", "");
    settings.card_b = ini.get_or("data", "card_b", "");
    return settings;
}

void Settings::store() {
    ini_.set_int("window", "width", width);
    ini_.set_int("window", "height", height);
    ini_.set_bool("window", "fullscreen", fullscreen);
    ini_.set_bool("window", "vsync", vsync);
    ini_.set_bool("window", "widescreen", widescreen);
    ini_.set_int("window", "fps_limit", fps_limit);
    ini_.set_bool("window", "smooth_motion", smooth_motion);
    const auto saved_camera = clamp_camera(camera);
    ini_.set("camera", "view", kCameraWords[int(saved_camera.view)]);
    for (const auto& slider : kCameraSliders) ini_.set_int("camera", slider.key, saved_camera.*slider.value);
    ini_.set_bool("camera", "invert_y", saved_camera.invert_y);
    ini_.set_bool("camera", "split_screen", saved_camera.split_screen);
    const auto saved_vr = clamp_vr(vr);
    constexpr VrComfort defaults_vr{};
    if (saved_vr.turn != defaults_vr.turn || ini_.get("vr", "turn"))
        ini_.set("vr", "turn", kVrTurnWords[int(saved_vr.turn)]);
    for (const auto& slider : kVrSliders)
        if (saved_vr.*slider.value != defaults_vr.*slider.value || ini_.get("vr", slider.key))
            ini_.set_int("vr", slider.key, saved_vr.*slider.value);
    for (const auto& toggle : kVrToggles)
        if (saved_vr.*toggle.value != defaults_vr.*toggle.value || ini_.get("vr", toggle.key))
            ini_.set_bool("vr", toggle.key, saved_vr.*toggle.value);
    ini_.set_int("window", "msaa", msaa);
    if (ui_scale > 0) ini_.set_int("window", "ui_scale", ui_scale);
    else if (ini_.get("window", "ui_scale")) ini_.set("window", "ui_scale", "auto");
    ini_.set_int("audio", "volume", volume);
    if (music_volume != 100 || ini_.get("audio", "music")) ini_.set_int("audio", "music", music_volume);
    if (effects_volume != 100 || ini_.get("audio", "effects")) ini_.set_int("audio", "effects", effects_volume);
    if (movie_volume != 100 || ini_.get("audio", "movies")) ini_.set_int("audio", "movies", movie_volume);
    ini_.set_bool("menu", "pause", pause_in_menu);
    if (pause_unfocused != kPauseUnfocusedDefault || ini_.get("menu", "pause_unfocused"))
        ini_.set_bool("menu", "pause_unfocused", pause_unfocused);
    ini_.set_bool("preferences", "skip_intro", skip_intro);
    ini_.set("preferences", "language", language);
    ini_.set_int("gameplay", "exp_rate", exp_rate);
    ini_.set_int("gameplay", "damage_dealt", damage_dealt);
    ini_.set_int("gameplay", "damage_taken", damage_taken);
    ini_.remove("gameplay", "drop_seed");
    ini_.set_int("randomizer", "seed", int(rand_seed & 0x7FFFFFFF));
    ini_.set_bool("randomizer", "drops", rand_drops);
    ini_.set_bool("randomizer", "start_weapon", rand_start_weapon);
    ini_.set_int("randomizer", "extras", int(rand_extras));
    ini_.set("randomizer", "enemies", rand_enemies == 2 ? "wave" : rand_enemies == 1 ? "each" : "off");
    ini_.set("randomizer", "zones", rand_zones ? "dungeons" : "off");
    ini_.set("gameplay", "loading", fast_loading ? "fast" : "original");
    for (const auto& row : kPlayRows) ini_.set("gameplay", row.key, row.words[play.*row.on ? 1 : 0]);
    if (hole_hints > 0) ini_.set_int("gameplay", "hole_hints", hole_hints);
    // The old combined direction inputs are migrated (parse) and dropped.
    for (const char* legacy : kLegacyDirections) {
        ini_.remove("keyboard", legacy);
        ini_.remove("gamepad", legacy);
    }
    ini_.set_int("keyboard", "mouse_bindings", 1);
    for (std::size_t i = 0; i < kPadKeyCount; ++i) {
        std::string value;
        for (const auto code : keys[i]) {
            const char* name = binding_name(code);
            if (!*name) continue;
            if (!value.empty()) value += ", ";
            value += name;
        }
        ini_.set("keyboard", kKeys[i].ini, value);
    }
    for (std::size_t i = 0; i < kPadKeyCount; ++i) {
        std::string value;
        for (const auto& input : pad[i]) {
            const auto name = pad_input_name(input);
            if (name.empty()) continue;
            if (!value.empty()) value += ", ";
            value += name;
        }
        ini_.set("gamepad", kKeys[i].ini, value);
    }
    ini_.set("gamepad", "nintendo_layout", nintendo_layout == NintendoLayout::by_position ? "position" : "label");
    ini_.set("gamepad", "gamecube_layout", gamecube_layout == GameCubeLayout::bindings ? "bindings" : "original");
    ini_.set("gamepad", "prompts", prompts);
    ini_.set("gamepad", "wii_driver", wii_driver == WiiDriver::on ? "on" : wii_driver == WiiDriver::off ? "off" : "auto");
    ini_.set("gamepad", "menu_buttons", menu_buttons == MenuButtons::bindings     ? "bindings"
                                           : menu_buttons == MenuButtons::everywhere ? "everywhere"
                                                                                     : "layout");
    ini_.set_bool("gamepad", "gc_adapter", gc_adapter);
    // [screen2]: a key only while it is not its default, the section only
    // with a key in it (a PC's or a device's settings.ini without them stays
    // as it was, also after a setting went back to its default).
    {
        const auto keep = [this](const char* key, bool changed, std::string_view value) {
            if (changed) ini_.set("screen2", key, value);
            else ini_.remove("screen2", key);
        };
        keep("mode", screen2_mode != Screen2Mode::automatic, screen2_mode == Screen2Mode::off ? "off" : "auto");
        keep("tab", screen2_tab != Screen2Tab::status, screen2_tab_id(screen2_tab));
        keep("overlay", screen2_overlay, "true");
        ini_.remove_section_if_empty("screen2");
    }
    if (thor_style != ThorStyle::automatic || ini_.get("gamepad", "thor_style"))
        ini_.set("gamepad", "thor_style", thor_style == ThorStyle::standard ? "standard" : thor_style == ThorStyle::xbox ? "xbox" : "auto");
    {
        const auto g = graphics.clamped();
        ini_.set("graphics", "texture_quality", texture_quality_name(g.texture_quality));
        ini_.set("graphics", "texture_filter", texture_filter_name(g.texture_filter));
        char bias[16];
        std::snprintf(bias, sizeof bias, "%.2f", double(g.lod_bias));
        ini_.set("graphics", "lod_bias", bias);
        ini_.set("graphics", "sharpening", sharpening_name(g.sharpening));
        ini_.set("graphics", "shadow_quality", shadow_quality_name(g.shadow_quality));
        ini_.set_int("graphics", "texture_memory", g.texture_memory_mb);
    }
    // (Empty: the default folder; a cleared folder is written empty.)
    if (!texture_pack.empty() || ini_.get("mods", "textures")) ini_.set("mods", "textures", texture_pack.string());
    ini_.set_bool("mods", "dump_textures", dump_textures);
    {
        std::string list;
        for (const auto& id : disabled_mods) list += (list.empty() ? "" : ",") + id;
        ini_.set("mods", "disabled", list);
    }
    ini_.set("hud", "overhead_labels", overhead_labels);
    ini_.set_bool("hud", "own_label", own_label);
    ini_.set_bool("hud", "other_looks", other_looks);
    ini_.set_int("hud", "label_scale", label_scale);
    ini_.set_bool("hud", "label_numbers", label_numbers);
    ini_.set_bool("hud", "enemy_health", enemy_health);
    ini_.set_int("hud", "drop_mod_slots", drop_mod_slots);
    for (std::size_t i = 0; i < layouts.size(); ++i) {
        const auto layout = clamp_layout(layouts[i]);
        const char* section = kHudSections[i];
        for (const auto& c : kHudComponents) {
            for (const auto& f : kHudFields) {
                const int v = (layout.*c.part).*f.value;
                const auto key = std::string(c.key) + f.key;
                if (v == HudPlacement{}.*f.value) ini_.remove(section, key);
                else ini_.set_int(section, key, v);
            }
        }
        ini_.remove_section_if_empty(section);
    }
    ini_.set_int("hud", "own_effects", effect_level(visibility.own));
    ini_.set_int("hud", "team_effects", effect_level(visibility.team));
    ini_.set_bool("hud", "reduce_flashes", visibility.reduce_flashes);
    ini_.set_bool("hud", "attack_warnings", visibility.warnings);
    ini_.set_bool("hud", "combat_meter", visibility.combat_meter);
    ini_.set("hud", "next_level", next_level);
    ini_.set("hud", "weapon_preview", weapon_preview);
    for (const auto& s : kComfortSwitches) ini_.set_bool(s.section, s.key, comfort.*s.on);
    if (travel_hint_shown) ini_.set_bool("gameplay", "travel_hint_shown", true);
    ini_.set_bool("updates", "automatic", auto_update);
    ini_.set_bool("minimap", "enabled", minimap.enabled);
    ini_.set_bool("minimap", "fit", minimap.fit);
    for (const auto& layer : kMapLayers) ini_.set_bool("minimap", layer.key, minimap.*layer.visible);
    for (const auto& scale : kMapScales) ini_.set_int("minimap", scale.key, minimap.*scale.value);
    ini_.set_bool("discord", "enabled", discord);
    ini_.set("discord", "client_id", discord_client_id);
    ini_.set_bool("achievements", "enabled", achievements);
    ini_.set_bool("achievements", "popups", achievement_popups);
    ini_.set_bool("online", "net_indicator", net_indicator);
    ini_.set_bool("online", "follow_popup", follow_popup);
    if (rollback_available() && (direct_connection || ini_.get("online", "direct_connection")))
        ini_.set_bool("online", "direct_connection", rollback && direct_connection);
    if (rollback_available() && (rollback || ini_.get("online", "rollback"))) ini_.set_bool("online", "rollback", rollback);
    ini_.set("chat", "box", chat_box);
    ini_.set_int("chat", "fade", chat_fade);
    ini_.set_bool("chat", "timestamps", chat_timestamps);
    ini_.set_bool("chat", "name_colours", chat_name_colours);
    ini_.set_bool("chat", "hide_in_scenes", chat_hide_in_scenes);
    ini_.set_bool("chat", "system_lines", chat_system_lines);
    ini_.set_bool("chat", "global", chat_global);
    ini_.set_int("chat", "scale", chat_scale);
    ini_.set("chat", "key", key_text(chat_key));
    for (std::size_t i = 0; i < chat_phrases.size(); ++i)
        if (const std::string key = "phrase" + std::to_string(i + 1); !chat_phrases[i].empty() || ini_.get("chat", key))
            ini_.set("chat", key, chat_phrases[i]);
    // [gestures]: a key once it is not its default (or is in the file), the
    // seen hint only while it is true.
    {
        const auto keep = [this](const std::string& key, bool changed, const std::string& value) {
            if (changed || ini_.get("gestures", key)) ini_.set("gestures", key, value);
        };
        keep("key", gesture_key != SDL_SCANCODE_B, key_text(gesture_key));
        keep("pad", gesture_pad != GesturePad::dpad_up, gesture_pad_id(gesture_pad));
        keep("show_others", !gesture_show_others, gesture_show_others ? "true" : "false");
        std::string places;
        for (const int id : gesture_wheel) places += (places.empty() ? "" : ",") + std::to_string(id);
        keep("wheel", gesture_wheel != kGesturePlacesDefault, places);
        for (std::size_t i = 0; i < gesture_keys.size(); ++i)
            keep("key" + std::to_string(i + 1), gesture_keys[i] != SDL_SCANCODE_UNKNOWN, key_text(gesture_keys[i]));
        if (gesture_hint_seen) ini_.set_bool("gestures", "hint_seen", true);
        else if (ini_.remove("gestures", "hint_seen")) ini_.remove_section_if_empty("gestures");
    }
    if (lan_port != 52040 || ini_.get("lan", "port")) ini_.set_int("lan", "port", lan_port);
    if (!lan_address.empty() || ini_.get("lan", "address")) ini_.set("lan", "address", lan_address);
    if (!data.empty()) ini_.set("data", "path", data.string());
    // Where the saves live, so settings.ini shows it.
    ini_.set("data", "save", save_file.generic_string());
    ini_.set("data", "save_b", save_file_b.generic_string());
    ini_.set_bool("data", "save_migrated", save_migrated);
}

bool Settings::save() {
    store();
    return ini_.save(file);
}

bool original_presentation(const Settings& s, bool network) {
    const bool gameplay = !s.fast_loading && s.exp_rate == 100 && s.damage_dealt == 100 && s.damage_taken == 100 && s.rand_seed == 0;
    return !s.widescreen && !s.smooth_motion && s.msaa == 0 && !s.skip_intro && (network || gameplay) && is_original_graphics(s.graphics);
}

void use_safer_graphics(Settings& settings) {
    settings.fullscreen = false;
    settings.vsync = true;
    settings.fps_limit = 60;
    settings.msaa = 0;
    settings.smooth_motion = false;
    settings.graphics = preset_graphics(false, settings.graphics);
}

float ui_scale_factor(int setting_percent, float display_scale, bool follow_display) {
    if (setting_percent > 0) return std::clamp(float(setting_percent) / 100.0f, 1.0f, 4.0f);
    if (!follow_display || !(display_scale > 0.0f)) return 1.0f;
    return std::clamp(display_scale, 1.0f, 4.0f);
}

const char* screen2_tab_id(Screen2Tab tab) {
    switch (tab) {
    case Screen2Tab::online: return "online";
    case Screen2Tab::menu: return "menu";
    case Screen2Tab::chat: return "chat";
    case Screen2Tab::gestures: return "gestures";
    case Screen2Tab::status: break;
    }
    return "status";
}

} // namespace dw4::game
