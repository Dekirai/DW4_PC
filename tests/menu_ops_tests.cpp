// The F1 menu's one apply layer and its option tables (src/game/menu_ops,
// src/game/menu_choices; docs/CONSOLE_MENU.md): every op sets exactly its
// settings.ini field, the "changed" flag and its side effect (recorded by a
// fake), and Settings::store writes the same bytes as the direct field
// assignment the PC's F1 menu did before; the choice and stepper arithmetic
// with a value settings.ini holds that no list has.
#include "../src/game/menu_choices.hpp"
#include "../src/game/menu_ops.hpp"

#include <cmath>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::game;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

struct Recorder final : ops::Effects {
    std::vector<std::string> calls;
    void swap_interval(bool vsync) override { calls.push_back(vsync ? "swap 1" : "swap 0"); }
    void frame_rate(const Settings& settings) override { calls.push_back("rate " + std::to_string(settings.fps_limit)); }
    void graphics(const GraphicsOptions& options) override { calls.push_back("graphics " + std::to_string(options.texture_memory_mb)); }
    void thor_style() override { calls.push_back("thor"); }
};

// The settings.ini text of a Settings after store() (every key).
std::string stored(Settings settings) {
    settings.store();
    return settings.ini().text();
}

// One op against the same change made directly: the same fields, the flag
// set, the stored bytes equal, the side effect as expected.
void same(const char* name, const std::function<void(ops::Target)>& op, const std::function<void(Settings&)>& direct,
          const std::vector<std::string>& effects = {}) {
    Settings by_op, by_hand;
    bool changed = false;
    Recorder fx;
    op({by_op, changed, fx});
    direct(by_hand);
    check(changed, std::string(name) + ": settings_changed");
    check(stored(by_op) == stored(by_hand), std::string(name) + ": the stored settings differ from the direct assignment");
    check(fx.calls == effects, std::string(name) + ": side effects");
}

void ops_match_direct_assignment() {
    same("ui_scale", [](ops::Target t) { ops::set_ui_scale(t, 175); }, [](Settings& s) { s.ui_scale = 175; });
    same("widescreen", [](ops::Target t) { ops::set_widescreen(t, true); }, [](Settings& s) { s.widescreen = true; });
    same("vsync", [](ops::Target t) { ops::set_vsync(t, false); }, [](Settings& s) { s.vsync = false; }, {"swap 0"});
    same("frame limit", [](ops::Target t) { ops::set_frame_limit(t, 120); }, [](Settings& s) { s.fps_limit = 120; }, {"rate 120"});
    same("smooth motion", [](ops::Target t) { ops::set_smooth_motion(t, false); }, [](Settings& s) { s.smooth_motion = false; });
    same("msaa", [](ops::Target t) { ops::set_msaa(t, 2); }, [](Settings& s) { s.msaa = 2; });
    {
        GraphicsOptions g;
        g.texture_memory_mb = 2048;
        g.lod_bias = 9.0f; // (clamped)
        same("graphics", [g](ops::Target t) { ops::set_graphics(t, g); }, [g](Settings& s) { s.graphics = g.clamped(); }, {"graphics 2048"});
    }
    int reloads = 0;
    same("texture pack", [&](ops::Target t) { ops::set_texture_pack_folder(t, "packs/hd", [&] { ++reloads; }); },
         [](Settings& s) { s.texture_pack = "packs/hd"; });
    check(reloads == 1, "the pack folder reloads the pack");
    same("dump textures", [&](ops::Target t) { ops::set_dump_textures(t, true, [&] { ++reloads; }); }, [](Settings& s) { s.dump_textures = true; });
    check(reloads == 2, "dumping reloads the pack");
    same("volume", [](ops::Target t) { ops::set_volume(t, 35); }, [](Settings& s) { s.volume = 35; });
    same("music volume", [](ops::Target t) { ops::set_music_volume(t, 40); }, [](Settings& s) { s.music_volume = 40; });
    same("effects volume", [](ops::Target t) { ops::set_effects_volume(t, 85); }, [](Settings& s) { s.effects_volume = 85; });
    same("movie volume", [](ops::Target t) { ops::set_movie_volume(t, 0); }, [](Settings& s) { s.movie_volume = 0; });
    {
        // The groups' volumes: no key while a group stays at 100 (a file
        // stays as it was), what was written reads back, values out of
        // range are clamped.
        const std::string fresh = stored(Settings{});
        check(fresh.find("music") == std::string::npos && fresh.find("effects") == std::string::npos && fresh.find("movies") == std::string::npos,
              "no group volume keys at 100");
        Settings s;
        s.music_volume = 40;
        s.movie_volume = 0;
        s.store();
        const Settings back = Settings::parse(s.ini());
        check(back.music_volume == 40 && back.effects_volume == 100 && back.movie_volume == 0, "the group volumes read back");
        const Settings wild = Settings::parse(dw4::IniFile::parse("[audio]\nmusic = 250\neffects = -3\nmovies = 70\n"));
        check(wild.music_volume == 100 && wild.effects_volume == 0 && wild.movie_volume == 70, "the group volumes are clamped");
    }
    same("label mode", [](ops::Target t) { ops::set_label_mode(t, LabelMode::all); }, [](Settings& s) { s.overhead_labels = "all"; });
    same("label mode off", [](ops::Target t) { ops::set_label_mode(t, LabelMode::off); }, [](Settings& s) { s.overhead_labels = "off"; });
    same("own label", [](ops::Target t) { ops::set_own_label(t, false); }, [](Settings& s) { s.own_label = false; });
    same("label scale", [](ops::Target t) { ops::set_label_scale(t, 150); }, [](Settings& s) { s.label_scale = 150; });
    same("label numbers", [](ops::Target t) { ops::set_label_numbers(t, true); }, [](Settings& s) { s.label_numbers = true; });
    same("next level", [](ops::Target t) { ops::set_next_level(t, NextLevelMode::everywhere); }, [](Settings& s) { s.next_level = "everywhere"; });
    same("weapon preview", [](ops::Target t) { ops::set_weapon_preview(t, WeaponLook::held); }, [](Settings& s) { s.weapon_preview = "held"; });
    same("achievements", [](ops::Target t) { ops::set_achievements(t, false); }, [](Settings& s) { s.achievements = false; });
    same("popups", [](ops::Target t) { ops::set_achievement_popups(t, false); }, [](Settings& s) { s.achievement_popups = false; });
    same("net indicator", [](ops::Target t) { ops::set_net_indicator(t, false); }, [](Settings& s) { s.net_indicator = false; });
    same("follow popup", [](ops::Target t) { ops::set_follow_popup(t, false); }, [](Settings& s) { s.follow_popup = false; });
    same("chat box", [](ops::Target t) { ops::set_chat_box(t, "whispers"); }, [](Settings& s) { s.chat_box = "whispers"; });
    same("chat box unknown", [](ops::Target t) { ops::set_chat_box(t, "loud"); }, [](Settings& s) { s.chat_box = "on"; });
    same("chat box auto", [](ops::Target t) { ops::set_chat_box(t, "auto"); }, [](Settings& s) { s.chat_box = "auto"; });
    same("chat fade", [](ops::Target t) { ops::set_chat_fade(t, 2); }, [](Settings& s) { s.chat_fade = 5; });
    same("chat fade always", [](ops::Target t) { ops::set_chat_fade(t, 0); }, [](Settings& s) { s.chat_fade = 0; });
    same("chat timestamps", [](ops::Target t) { ops::set_chat_timestamps(t, true); }, [](Settings& s) { s.chat_timestamps = true; });
    same("chat name colours", [](ops::Target t) { ops::set_chat_name_colours(t, false); }, [](Settings& s) { s.chat_name_colours = false; });
    same("chat scenes", [](ops::Target t) { ops::set_chat_hide_in_scenes(t, false); }, [](Settings& s) { s.chat_hide_in_scenes = false; });
    same("chat system lines", [](ops::Target t) { ops::set_chat_system_lines(t, false); }, [](Settings& s) { s.chat_system_lines = false; });
    same("chat scale", [](ops::Target t) { ops::set_chat_scale(t, 400); }, [](Settings& s) { s.chat_scale = 200; });
    same("chat global", [](ops::Target t) { ops::set_chat_global(t, false); }, [](Settings& s) { s.chat_global = false; });
    same("chat key", [](ops::Target t) { ops::set_chat_key(t, SDL_SCANCODE_Y); }, [](Settings& s) { s.chat_key = SDL_SCANCODE_Y; });
    {
        Settings s;
        check(chat_key_clash(s) == nullptr, "the default chat key T is bound to no control");
        s.chat_key = SDL_SCANCODE_K;
        check(chat_key_clash(s) && std::string(chat_key_clash(s)) == "A", "K is A's key: the chat key's clash names it");
        s.chat_global = false;
        s.chat_scale = 150;
        s.store();
        const Settings back = Settings::parse(s.ini());
        check(!back.chat_global && back.chat_scale == 150 && back.chat_key == SDL_SCANCODE_K, "[chat] global, scale and key read back");
    }
    same("prompts", [](ops::Target t) { ops::set_prompts(t, PadFamily::thor); }, [](Settings& s) { s.prompts = family_id(PadFamily::thor); });
    same("prompts auto", [](ops::Target t) { ops::set_prompts(t, std::nullopt); }, [](Settings& s) { s.prompts = "auto"; });
    same("thor style", [](ops::Target t) { ops::set_thor_style(t, ThorStyle::xbox); }, [](Settings& s) { s.thor_style = ThorStyle::xbox; }, {"thor"});
    same("nintendo layout", [](ops::Target t) { ops::set_nintendo_layout(t, NintendoLayout::by_position); },
         [](Settings& s) { s.nintendo_layout = NintendoLayout::by_position; });
    same("menu buttons", [](ops::Target t) { ops::set_menu_buttons(t, MenuButtons::bindings); }, [](Settings& s) { s.menu_buttons = MenuButtons::bindings; });
    same("gamecube layout", [](ops::Target t) { ops::set_gamecube_layout(t, GameCubeLayout::bindings); },
         [](Settings& s) { s.gamecube_layout = GameCubeLayout::bindings; });
    same("clear binding", [](ops::Target t) { ops::clear_pad_binding(t, PadKey::a, 0); }, [](Settings& s) { s.pad[std::size_t(PadKey::a)][0] = {}; });
    same("reset bindings",
         [](ops::Target t) {
             t.settings.pad[0][0] = {};
             ops::reset_pad_bindings(t);
         },
         [](Settings& s) { s.reset_pad(); });
    same("screen2 mode", [](ops::Target t) { ops::set_screen2_mode(t, Screen2Mode::off); }, [](Settings& s) { s.screen2_mode = Screen2Mode::off; });
    same("screen2 overlay", [](ops::Target t) { ops::set_screen2_overlay(t, true); }, [](Settings& s) { s.screen2_overlay = true; });
    same("pause", [](ops::Target t) { ops::set_pause_in_menu(t, false); }, [](Settings& s) { s.pause_in_menu = false; });
    // (Away from this platform's default, so the key is written.)
    same("pause unfocused", [](ops::Target t) { ops::set_pause_unfocused(t, !kPauseUnfocusedDefault); },
         [](Settings& s) { s.pause_unfocused = !kPauseUnfocusedDefault; });
    same("skip intro", [](ops::Target t) { ops::set_skip_intro(t, true); }, [](Settings& s) { s.skip_intro = true; });
    same("mod off", [](ops::Target t) { ops::set_mod_enabled(t, "hd", false); }, [](Settings& s) { s.disabled_mods.insert("hd"); });
    same("mod on",
         [](ops::Target t) {
             t.settings.disabled_mods.insert("hd");
             ops::set_mod_enabled(t, "hd", true);
         },
         [](Settings&) {});
    // An out-of-range binding is left alone.
    {
        Settings s;
        bool changed = false;
        Recorder fx;
        ops::clear_pad_binding({s, changed, fx}, PadKey::count, 0);
        check(!changed, "an unknown key changes nothing");
    }
}

// [hud] own_label, and "others", the mode of 0.2.10 and earlier it replaces.
void own_label_setting() {
    const auto read = [](const std::string& text) { return Settings::parse(dw4::IniFile::parse(text)); };
    const auto shown = [](const Settings& s) { return s.overhead_labels + (s.own_label ? " +own" : " -own"); };
    check(shown(Settings{}) == "auto +own" && shown(read("")) == "auto +own", "the own tag is on by default");
    check(shown(read("[hud]\noverhead_labels = all\n")) == "all +own", "a file from before the switch keeps its mode");
    check(shown(read("[hud]\noverhead_labels = all\nown_label = false\n")) == "all -own", "the switch reads back");
    // Whoever chose "others" keeps what it showed, whatever own_label says
    // (this version never writes "others": the file comes from an older one).
    for (const char* text : {"[hud]\noverhead_labels = others\n", "[hud]\noverhead_labels = OTHERS\n",
                             "[hud]\noverhead_labels = others\nown_label = true\n"}) {
        Settings carried = read(text);
        check(shown(carried) == "auto -own", "others: auto without the own tag");
        carried.store();
        const std::string written = carried.ini().text();
        check(written.find("others") == std::string::npos, "others is written no more");
        Settings again = read(written);
        check(shown(again) == "auto -own", "carried over once: the new form reads back");
        // Turned on later, it stays on.
        again.own_label = true;
        again.store();
        check(shown(read(again.ini().text())) == "auto +own", "the switch turned on afterwards stays on");
    }
    // Every combination round trips. An earlier version reads overhead_labels
    // alone: always one of the words it knows.
    for (const auto mode : {LabelMode::automatic, LabelMode::all, LabelMode::off})
        for (const bool own : {true, false}) {
            Settings s;
            s.overhead_labels = label_mode_name(mode);
            s.own_label = own;
            s.store();
            const Settings back = read(s.ini().text());
            check(shown(back) == shown(s), "the name tags' settings round trip");
            const std::string word = s.ini().get_or("hud", "overhead_labels", "");
            check(word == "auto" || word == "all" || word == "off", "a word every version knows");
        }
}

void tables() {
    check(std::string(menu::kPresetNames[2]) == "Custom" && std::string(menu::kLoadingNames[1]) == "Fast", "preset and loading labels");
    check(std::size(menu::kMsaaValues) == std::size(menu::kMsaaNames), "MSAA values and names");
    check(std::size(menu::kNextLevelNames) == 3 && std::string(menu::kNextLevelNames[int(NextLevelMode::everywhere)]) == "Everywhere",
          "Next LV names in the mode's order");
    check(std::size(menu::kWeaponLookNames) == 3 && std::string(menu::kWeaponLookNames[int(WeaponLook::off)]) == "Off" &&
              std::string(menu::kWeaponLookNames[int(WeaponLook::alone)]) == "Weapon" &&
              std::string(menu::kWeaponLookNames[int(WeaponLook::held)]) == "In hand",
          "the weapon preview's names in the look's order");
    check(std::size(menu::kPromptNames) == std::size(menu::kPromptFamilies) + 1, "prompt names: Automatic and every family");
    check(std::size(menu::kTextureMemoryValues) == std::size(menu::kTextureMemoryNames), "texture memory values and names");
    // Register's e-mail note: only the server's admins see the address (0.2.6
    // security round), as on the website; no "staff" left in it.
    const std::string note = menu::kRegisterNote;
    check(note.find("only the server's admins can see it") != std::string::npos && note.find("staff") == std::string::npos,
          "register note: only the admins see the e-mail address");
    check(std::string(menu::kLabelModeNames[0]) == "Auto (two or more players)", "the PC's label");
    check(std::size(menu::kLabelModeNames) == 3 && std::string(menu::kLabelModeNames[int(LabelMode::all)]) == "All players" &&
              std::string(menu::kLabelModeNames[int(LabelMode::off)]) == "Off",
          "the name tags' choices in the mode's order, \"Other players\" gone");
    check(std::string(menu::kScreen2ModeNames[0]).rfind(menu::kScreen2ModeShort[0], 0) == 0, "the short screen2 name starts the long one");
}

void choice_arithmetic() {
    const std::vector<double> rates(std::begin(menu::kRateSteps), std::end(menu::kRateSteps));
    check(menu::step_value(rates, 100, 1) == 125 && menu::step_value(rates, 100, -1) == 75, "a step through the list");
    check(menu::step_value(rates, 1000, 1) == 1000 && menu::step_value(rates, 10, -1) == 10, "clamped at both ends");
    check(menu::step_value(rates, 110, 1) == 125 && menu::step_value(rates, 110, -1) == 100, "a foreign value snaps to its neighbours");
    check(menu::step_value(rates, 2000, 1) == 2000 && menu::step_value(rates, 2000, -1) == 1000, "a foreign value past the end");
    check(menu::step_value(rates, 5, -1) == 5 && menu::step_value(rates, 5, 1) == 10, "a foreign value before the start");
    check(menu::step_value(rates, 100, 5) == 500, "five steps");
    const auto placed = menu::with_foreign(rates, 110);
    check(placed.foreign && placed.index == 5 && placed.values.size() == rates.size() + 1 && placed.values[5] == 110, "the foreign value's place");
    const auto listed = menu::with_foreign(rates, 150);
    check(!listed.foreign && listed.index == 6 && listed.values.size() == rates.size(), "a listed value");
    // LOD bias: a float grid in 0.25 steps, exact.
    const auto lod = menu::grid(GraphicsOptions::kLodBiasMin, GraphicsOptions::kLodBiasMax, menu::kLodBiasStep);
    check(lod.size() == 17 && lod.front() == -2.0 && lod.back() == 2.0 && lod[8] == 0.0, "the LOD grid");
    check(menu::step_value(lod, 0.1, 1) == 0.25 && menu::step_value(lod, 0.1, -1) == 0.0, "a float off the grid snaps");
    check(std::abs(menu::step_value(lod, -0.25, 1)) < 1e-9, "0.25 steps stay exact");
    const auto volume = menu::grid(0, 100, 5);
    check(volume.size() == 21 && menu::step_value(volume, 33, 1) == 35, "volume steps of 5");
    check(menu::nearest_index(volume, 33) == 7 && menu::nearest_index(volume, 32.5) == 6, "the nearest grid value (ties: the lower)");
}
} // namespace

// settings.ini [hud] next_level (the HUD's Next LV line): online when the
// key is absent, every value through the op, store and parse again, any
// case, an unknown word falls back to the default.
void next_level_setting() {
    auto s = Settings::parse(dw4::IniFile::parse(""));
    check(s.next_level == "online", "next_level: online when absent");
    check(parse_next_level_mode(s.next_level) == NextLevelMode::online, "next_level: the default parses as online");
    for (const NextLevelMode mode : {NextLevelMode::off, NextLevelMode::everywhere, NextLevelMode::online}) {
        bool changed = false;
        Recorder fx;
        ops::set_next_level({s, changed, fx}, mode);
        check(changed && fx.calls.empty(), "next_level: the op flags the change, no side effect");
        s.store();
        const std::string text = s.ini().text();
        check(text.find(std::string("next_level=") + next_level_mode_name(mode)) != std::string::npos, "next_level: written by name");
        const auto again = Settings::parse(dw4::IniFile::parse(text));
        check(parse_next_level_mode(again.next_level) == mode && again.next_level == next_level_mode_name(mode), "next_level: round trip");
    }
    check(Settings::parse(dw4::IniFile::parse("[hud]\nnext_level=Everywhere\n")).next_level == "everywhere", "next_level: any case");
    check(Settings::parse(dw4::IniFile::parse("[hud]\nnext_level=sometimes\n")).next_level == "online", "next_level: an unknown word");
    check(Settings::parse(dw4::IniFile::parse("[hud]\nnext_level=off\n")).next_level == "off", "next_level: off");
    // Where it shows: off never, online only with the online rules, everywhere always.
    check(!next_level_shown(NextLevelMode::off, true) && !next_level_shown(NextLevelMode::online, false) &&
              next_level_shown(NextLevelMode::online, true) && next_level_shown(NextLevelMode::everywhere, false),
          "next_level: where it shows");
}

// settings.ini [hud] weapon_preview (the 3D weapon preview, one choice for the
// shops and the inventory): the weapon alone when the key is absent, every
// value through the op, store and parse again, any case, an unknown word falls
// back to the default; a test run listens to its variable only.
void weapon_preview_setting() {
    const auto read = [](const std::string& value) {
        return Settings::parse(dw4::IniFile::parse("[hud]\nweapon_preview=" + value + "\n")).weapon_preview;
    };
    auto s = Settings::parse(dw4::IniFile::parse(""));
    check(s.weapon_preview == "alone" && Settings{}.weapon_preview == "alone", "weapon_preview: the weapon alone when absent");
    check(parse_weapon_look(s.weapon_preview) == WeaponLook::alone, "weapon_preview: the default parses as alone");
    for (const WeaponLook look : {WeaponLook::off, WeaponLook::held, WeaponLook::alone}) {
        bool changed = false;
        Recorder fx;
        ops::set_weapon_preview({s, changed, fx}, look);
        check(changed && fx.calls.empty(), "weapon_preview: the op flags the change, no side effect");
        check(weapon_look_now(s.weapon_preview, false, nullptr) == look, "weapon_preview: the setting decides at once");
        s.store();
        const std::string text = s.ini().text();
        check(text.find(std::string("weapon_preview=") + weapon_look_name(look)) != std::string::npos, "weapon_preview: written by name");
        const auto again = Settings::parse(dw4::IniFile::parse(text));
        check(parse_weapon_look(again.weapon_preview) == look && again.weapon_preview == weapon_look_name(look), "weapon_preview: round trip");
    }
    check(read("Held") == "held" && read("OFF") == "off" && read("Alone") == "alone", "weapon_preview: any case");
    check(read("false") == "off" && read("0") == "off" && read("true") == "alone" && read("1") == "alone", "weapon_preview: a switch's words");
    for (const char* rubbish : {"", "sideways", "hold", "2", "-1", "off, held", "\xc3\xa4\xff"})
        check(read(rubbish) == "alone", "weapon_preview: rubbish is the default");
    // A test run: off whatever settings.ini holds, else what its variable
    // says; a player's own game never listens to the variable.
    for (const char* setting : {"off", "alone", "held"}) {
        check(weapon_look_now(setting, true, nullptr) == WeaponLook::off && weapon_look_now(setting, true, "") == WeaponLook::off,
              "weapon_preview: off in a test run");
        for (const WeaponLook look : {WeaponLook::off, WeaponLook::alone, WeaponLook::held}) {
            check(weapon_look_now(setting, true, weapon_look_name(look)) == look, "weapon_preview: a test run's variable");
            check(weapon_look_now(setting, false, weapon_look_name(look)) == parse_weapon_look(setting), "weapon_preview: a player's setting");
        }
    }
}

void minimap_and_updates() {
    auto s = Settings::parse(dw4::IniFile::parse(""));
    check(s.auto_update && s.minimap.enabled && !s.minimap.fit && !s.minimap.spawners, "old settings default to auto updates and follow");
    bool changed = false;
    Recorder fx;
    ops::Target target{s, changed, fx};
    ops::set_auto_update(target, false);
    ops::set_map_option(target, &MapOptions::enabled, false);
    ops::set_map_option(target, &MapOptions::fit, true);
    for (const auto& layer : kMapLayers) ops::set_map_option(target, layer.visible, !(s.minimap.*layer.visible));
    for (const auto& scale : kMapScales) ops::set_map_scale(target, scale, scale.high + 1);
    check(changed && fx.calls.empty(), "map and update prefs are local");
    s.store();
    auto again = Settings::parse(dw4::IniFile::parse(s.ini().text()));
    check(!again.auto_update && !again.minimap.enabled && again.minimap.fit, "update and map switches round trip");
    for (const auto& layer : kMapLayers)
        check(again.minimap.*layer.visible == s.minimap.*layer.visible, "disabled map retains each layer");
    for (const auto& scale : kMapScales)
        check(again.minimap.*scale.value == scale.high, "map slider bounds round trip");
    auto invalid = Settings::parse(dw4::IniFile::parse("[minimap]\nsize=1000\nzoom=-100\nopacity=0\n"));
    check(invalid.minimap.size == 160 && invalid.minimap.zoom == 50 && invalid.minimap.opacity == 25, "map file bounds");
}

// The comfort update's switches and the results' (0.3.2, 0.3.3; comfort_options.hpp): on by
// default (also for an old settings.ini), one op, one key each, off in a test
// run unless its variable says otherwise.
void comfort_switches() {
    const auto old = Settings::parse(dw4::IniFile::parse(""));
    check(std::size(kComfortSwitches) == sizeof(ComfortOptions) / sizeof(bool), "every comfort switch has its row");
    for (const auto& s : kComfortSwitches) {
        check(old.comfort.*s.on, std::string(s.key) + ": on by default");
        check(&comfort_switch(s.on) == &s, std::string(s.key) + ": found by its member, once");
        same(s.key, [&](ops::Target t) { ops::set_comfort(t, s.on, false); }, [&](Settings& by_hand) { by_hand.comfort.*s.on = false; });
        Settings off;
        off.comfort.*s.on = false;
        auto again = Settings::parse(dw4::IniFile::parse(stored(off)));
        for (const auto& other : kComfortSwitches)
            check(again.comfort.*other.on == (other.on != s.on), std::string(s.key) + ": round trip, no other switch moves");
        const auto written = Settings::parse(dw4::IniFile::parse("[" + std::string(s.section) + "]\n" + s.key + "=off\n"));
        check(!(written.comfort.*s.on), std::string(s.key) + ": read from its section");
        check(comfort_on(old.comfort, s.on, false) && !comfort_on(off.comfort, s.on, false), std::string(s.key) + ": the setting decides");
        check(!comfort_on(old.comfort, s.on, true), std::string(s.key) + ": off in a test run");
    }
    check(comfort_env("1") && comfort_env("on") && !comfort_env("0") && !comfort_env("off") && !comfort_env("") && !comfort_env(nullptr),
          "a test run's variable");
    check(!old.travel_hint_shown && stored(Settings{}).find("travel_hint_shown") == std::string::npos, "the travel hint: not shown yet, no key");
    Settings shown;
    shown.travel_hint_shown = true;
    check(Settings::parse(dw4::IniFile::parse(stored(shown))).travel_hint_shown, "the travel hint: once");
}

int main() {
    try {
        ops_match_direct_assignment();
        comfort_switches();
        next_level_setting();
        weapon_preview_setting();
        own_label_setting();
        minimap_and_updates();
        tables();
        choice_arithmetic();
    } catch (const std::exception& error) {
        std::cerr << "menu ops tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "menu ops tests passed (" << checks << " checks)\n";
    return 0;
}
