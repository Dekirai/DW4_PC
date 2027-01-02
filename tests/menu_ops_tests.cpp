// The F1 menu's one apply layer and its option tables (src/game/menu_ops,
// src/game/menu_choices; docs/CONSOLE_MENU.md): every op sets exactly its
// settings.ini field, the "changed" flag and its side effect (recorded by a
// fake), and Settings::store writes the same bytes as the direct field
// assignment the PC's F1 menu did before; the choice and stepper arithmetic
// with a value settings.ini holds that no list has; the gestures' settings and
// what their buttons show (src/game/gesture_ui).
#include "dw4/engine/game_options.hpp"
#include "../src/game/gesture_table.hpp"
#include "../src/game/gesture_ui.hpp"
#include "../src/game/menu_choices.hpp"
#include "../src/game/menu_ops.hpp"
#include "../src/game/online_ui.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iostream>
#include <iterator>
#include <set>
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

void rollback_setting() {
    const auto fresh = Settings::parse(dw4::IniFile::parse("[online]\nfollow_popup=false\n"));
    check(!Settings{}.rollback && !fresh.rollback && !fresh.follow_popup, "new and existing profiles start without rollback");
    check(!dw4::IniFile::parse(stored(fresh)).get("online", "rollback"), "no new rollback key before opting in");
    check(!Settings::parse(dw4::IniFile::parse("[online]\nrollback=invalid\n")).rollback, "invalid rollback setting stays off");
    auto active = Settings::parse(dw4::IniFile::parse("[online]\nrollback=1\nnet_indicator=false\n"));
    check(active.rollback == rollback_available() && !active.net_indicator, "only a supported build accepts the opt-in");
    bool changed = false;
    Recorder fx;
    if (rollback_available()) {
        same("rollback", [](ops::Target t) { ops::set_rollback(t, true); }, [](Settings& s) { s.rollback = true; });
        Settings chosen;
        check(!chosen.direct_connection && !fresh.direct_connection, "peer discovery starts off");
        ops::set_direct({chosen, changed, fx}, true);
        const auto direct = Settings::parse(dw4::IniFile::parse(stored(chosen)));
        check(changed && direct.direct_connection && direct.rollback, "direct input opts into prediction after restart");
        ops::set_rollback({chosen, changed, fx}, false);
        check(!chosen.direct_connection && !Settings::parse(dw4::IniFile::parse(stored(chosen))).direct_connection,
              "turning rollback off revokes direct connections");
        ops::set_rollback({chosen, changed, fx}, true);
        check(changed && Settings::parse(dw4::IniFile::parse(stored(chosen))).rollback, "rollback survives a restart");
        changed = false;
        ops::set_rollback({active, changed, fx}, false);
        const auto saved = dw4::IniFile::parse(stored(active));
        check(changed && !saved.get_bool("online", "rollback", true) && !Settings::parse(saved).rollback,
              "turning rollback off replaces the saved opt-in");
    } else {
        ops::set_rollback({active, changed, fx}, true);
        check(!changed && !active.rollback, "unsupported builds cannot switch rollback on");
        check(dw4::IniFile::parse(stored(active)).get_or("online", "rollback", "") == "1", "preserve an opt-in from another build");
    }
    check(fx.calls.empty(), "changing rollback has no live side effects");
}

void camera_setting() {
    const auto fresh = Settings::parse(dw4::IniFile::parse("[online]\nrollback=true\n"));
    check(fresh.camera == CameraSettings{}, "old profiles keep the stage camera");
    const auto bad = Settings::parse(dw4::IniFile::parse("[camera]\nview=invalid\nfov=-999\ndistance=712\nheight=999\nstick=0\nmouse=999\n"));
    check(bad.camera.view == CameraView::original && bad.camera.fov == 40 && bad.camera.distance == 600 &&
          bad.camera.height == 125 && bad.camera.stick == 20 && bad.camera.mouse == 250, "clamp an edited camera section");
    for (auto mode : {CameraView::original, CameraView::follow}) {
        const CameraSettings wanted{mode, 81, 390, 95, 140, 80, true, true};
        same("camera", [wanted](ops::Target t) { ops::set_camera(t, wanted); }, [wanted](Settings& s) { s.camera = wanted; });
        Settings s;
        s.camera = wanted;
        check(Settings::parse(dw4::IniFile::parse(stored(s))).camera == wanted, "camera preferences survive a restart");
    }
}

void vr_setting() {
    for (const auto& toggle : kVrToggles)
        check(std::string(toggle.key) != "radial", "retired menu is absent from both VR option lists");
    const auto legacy = Settings::parse(dw4::IniFile::parse("[vr]\nradial=1\ndigivice=0\nturn=smooth\n"));
    check(!legacy.vr.digivice && legacy.vr.turn == VrTurn::smooth &&
          Settings::parse(dw4::IniFile::parse(stored(legacy))).vr == legacy.vr,
          "an old profile keeps the independent Digivice and turning preferences");
    const auto fresh = Settings::parse(dw4::IniFile::parse("[camera]\nheight=95\n"));
    check(fresh.vr == VrComfort{VrTurn::snap, 30, 90, true, 100, 0, true, true} && stored(fresh).find("[vr]") == std::string::npos,
          "old profiles get snap turns and both wrist displays without adding a VR section");
    const auto bad = Settings::parse(dw4::IniFile::parse(
        "[vr]\nturn=bad\nsnap_angle=-40\nturn_speed=2147483647\nswing_attacks=invalid\nhud_size=112\nhud_offset=-15\n"
        "wrist_map=invalid\nwrist_status=invalid\n"));
    check(bad.vr == VrComfort{VrTurn::snap, 15, 180, true, 110, -14, true, true}, "invalid VR preferences fall back or clamp to menu steps");
    for (bool map : {false, true}) {
        auto profile = Settings::parse(dw4::IniFile::parse("[minimap]\nenabled=0\n[vr]\nswing_attacks=0\n"));
        bool changed = false;
        Recorder fx;
        auto next = profile.vr;
        next.wrist_map = map;
        next.wrist_status = !map;
        ops::set_vr({profile, changed, fx}, next);
        const auto ini = dw4::IniFile::parse(stored(profile));
        const auto reopened = Settings::parse(ini);
        check(changed && fx.calls.empty() && ini.get_bool("vr", "wrist_map", true) == map &&
              ini.get_bool("vr", "wrist_status", true) == !map && reopened.vr == next && !reopened.minimap.enabled,
              "wrist preferences change independently and preserve a disabled global minimap");
    }
    for (auto mode : {VrTurn::snap, VrTurn::smooth, VrTurn::off}) {
        const VrComfort wanted{mode, 60, 105, false, 85, 16, false, false};
        same("VR comfort", [wanted](ops::Target t) { ops::set_vr(t, wanted); }, [wanted](Settings& s) { s.vr = wanted; });
        auto profile = fresh;
        profile.vr = wanted;
        auto reopened = Settings::parse(dw4::IniFile::parse(stored(profile)));
        check(reopened.vr == wanted && reopened.camera == fresh.camera, "VR settings survive a restart separately from camera height");
        bool changed = false;
        Recorder fx;
        ops::set_vr({reopened, changed, fx}, {});
        check(changed && Settings::parse(dw4::IniFile::parse(stored(reopened))).vr == VrComfort{}, "restore VR defaults over existing keys");
        for (const auto& slider : kVrSliders) {
            const bool shown = slider.value == &VrComfort::snap_angle ? mode == VrTurn::snap :
                               slider.value == &VrComfort::turn_speed ? mode == VrTurn::smooth : true;
            check(slider.visible(mode) == shown, "show only controls applicable to the chosen turn mode");
        }
    }
    Settings profile;
    bool changed = false;
    Recorder fx;
    ops::set_vr({profile, changed, fx}, {VrTurn(33), 91, 29, false, 50, 50});
    check(changed && profile.vr == VrComfort{VrTurn::snap, 90, 30, false, 75, 20} && fx.calls.empty(),
          "an invalid VR edit is bounded before live application");
}

void ops_match_direct_assignment() {
    same("HUD profile", [](ops::Target t) { ops::set_hud_layout(t, 3, {{15, 70, 120, 80}, {}, {}}); },
         [](Settings& s) { s.layouts[3].status = {15, 70, 120, 80}; });
    same("combat visibility", [](ops::Target t) { ops::set_visibility(t, {25, 50, true, true, true}); },
         [](Settings& s) { s.visibility = {25, 50, true, true, true}; });
    {
        auto s = Settings::parse(dw4::IniFile::parse("[hud]\nattack_warnings=1\n"));
        check(!s.visibility.combat_meter && s.visibility.warnings, "the local combat meter is opt-in on existing settings");
        s.visibility.combat_meter = true;
        check(Settings::parse(dw4::IniFile::parse(stored(s))).visibility == s.visibility, "the combat meter survives a restart");
    }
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
        // Visibility settings also contain the word "effects". Only audio keys set a group volume.
        const auto fresh = dw4::IniFile::parse(stored(Settings{}));
        check(!fresh.get("audio", "music") && !fresh.get("audio", "effects") && !fresh.get("audio", "movies"),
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
    same("enemy health", [](ops::Target t) { ops::set_enemy_health(t, false); }, [](Settings& s) { s.enemy_health = false; });
    same("drop slots", [](ops::Target t) { ops::set_drop_mod_slots(t, 3); }, [](Settings& s) { s.drop_mod_slots = 3; });
    check(Settings::parse(dw4::IniFile::parse("[hud]\n")).drop_mod_slots == 0, "existing profiles show every slot count");
    for (int minimum = -1; minimum <= 5; ++minimum) {
        Settings chosen;
        chosen.drop_mod_slots = minimum;
        check(Settings::parse(dw4::IniFile::parse(stored(chosen))).drop_mod_slots == minimum, "the drop display survives a restart");
    }
    check(Settings::parse(dw4::IniFile::parse("[hud]\ndrop_mod_slots=-10\n")).drop_mod_slots == -1 &&
              Settings::parse(dw4::IniFile::parse("[hud]\ndrop_mod_slots=10\n")).drop_mod_slots == 5,
          "out of range display settings stay within the menu");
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
    // ---- [gestures]: each op against the field itself.
    same("gesture key", [](ops::Target t) { ops::set_gesture_key(t, SDL_SCANCODE_G); }, [](Settings& s) { s.gesture_key = SDL_SCANCODE_G; });
    same("gesture key off", [](ops::Target t) { ops::set_gesture_key(t, SDL_SCANCODE_UNKNOWN); }, [](Settings& s) { s.gesture_key = SDL_SCANCODE_UNKNOWN; });
    for (const GesturePad pad : {GesturePad::off, GesturePad::dpad_up, GesturePad::left_stick, GesturePad::right_stick, GesturePad::back})
        same("gesture pad", [pad](ops::Target t) { ops::set_gesture_pad(t, pad); }, [pad](Settings& s) { s.gesture_pad = pad; });
    same("gestures of others", [](ops::Target t) { ops::set_gesture_show_others(t, false); }, [](Settings& s) { s.gesture_show_others = false; });
    same("gesture place", [](ops::Target t) { ops::set_gesture_place(t, 0, 9); }, [](Settings& s) { s.gesture_wheel[0] = 9; });
    same("gesture place swapped", [](ops::Target t) { ops::set_gesture_place(t, 0, 3); },
         [](Settings& s) { s.gesture_wheel = {3, 2, 1, 4, 5, 6, 7, 8}; });
    same("gesture place the same", [](ops::Target t) { ops::set_gesture_place(t, 4, 5); }, [](Settings&) {});
    same("gesture direct key", [](ops::Target t) { ops::set_gesture_direct_key(t, 7, SDL_SCANCODE_8); }, [](Settings& s) { s.gesture_keys[7] = SDL_SCANCODE_8; });
    same("gesture wheel reset",
         [](ops::Target t) {
             t.settings.gesture_wheel = {12, 11, 10, 9, 200, 1, 2, 3};
             t.settings.gesture_pad = GesturePad::back;
             ops::reset_gesture_wheel(t);
         },
         [](Settings& s) { s.gesture_pad = GesturePad::back; }); // (the places only)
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
        check(carried.ini().get("hud", "overhead_labels") == "auto", "others is written no more");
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
    check(std::size(menu::kDropModNames) == 7 && std::string(menu::kDropModNames[1]) == "All" &&
              std::string(menu::kDropModNames[4]) == "3+", "both HUD menus share the minimum count choices");
    for (bool online : {false, true}) {
        int rows = 0, drops = 0;
        for (const auto& page : dw4::engine::game_options::pages(online))
            for (const auto& row : page.rows) {
                if (row.key == dw4::engine::game_options::Key::enemy_health && std::string_view(page.title) == "Players") ++rows;
                if (row.key == dw4::engine::game_options::Key::drop_mod_slots && std::string_view(page.title) == "Screen") ++drops;
            }
        check(rows == 1, "Enemy HP is available once on the Players page online and offline");
        check(drops == 1, "the drop display is a local Screen option online and offline");
    }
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

// The gestures' ops beyond one field: the swap, a key that moves, what is
// refused; and settings.ini there and back.
void gesture_settings() {
    using Wheel = std::array<int, 8>;
    Settings s;
    bool changed = false;
    Recorder fx;
    const ops::Target t{s, changed, fx};
    check(s.gesture_wheel == Wheel{1, 2, 3, 4, 5, 6, 7, 8} && s.gesture_key == SDL_SCANCODE_B && s.gesture_pad == GesturePad::dpad_up &&
              s.gesture_show_others,
          "[gestures] defaults");
    ops::set_gesture_place(t, 1, 10);
    ops::set_gesture_place(t, 7, 10);
    check(s.gesture_wheel == Wheel{1, 8, 3, 4, 5, 6, 7, 10}, "a gesture of another place: the two swap");
    ops::set_gesture_place(t, 7, 8);
    check(s.gesture_wheel == Wheel{1, 10, 3, 4, 5, 6, 7, 8}, "and back");
    // An id this version does not know moves with the swap, so it stays in the file.
    s.gesture_wheel[2] = 200;
    ops::set_gesture_place(t, 2, 1);
    check(s.gesture_wheel == Wheel{200, 10, 1, 4, 5, 6, 7, 8}, "an unknown id swaps too");
    // Refused: no such place, no such gesture.
    changed = false;
    ops::set_gesture_place(t, 8, 1);
    ops::set_gesture_place(t, 0, 0);
    ops::set_gesture_place(t, 0, 99);
    ops::set_gesture_direct_key(t, 8, SDL_SCANCODE_G);
    check(!changed && s.gesture_wheel == Wheel{200, 10, 1, 4, 5, 6, 7, 8}, "an unknown place or gesture changes nothing");
    // A key stands for one place only, and the wheel's key for none.
    ops::set_gesture_direct_key(t, 0, SDL_SCANCODE_1);
    ops::set_gesture_direct_key(t, 3, SDL_SCANCODE_G);
    ops::set_gesture_direct_key(t, 5, SDL_SCANCODE_1);
    check(s.gesture_keys[0] == SDL_SCANCODE_UNKNOWN && s.gesture_keys[5] == SDL_SCANCODE_1 && s.gesture_keys[3] == SDL_SCANCODE_G,
          "a direct key moves to its new place");
    ops::set_gesture_key(t, SDL_SCANCODE_G);
    check(s.gesture_key == SDL_SCANCODE_G && s.gesture_keys[3] == SDL_SCANCODE_UNKNOWN && s.gesture_keys[5] == SDL_SCANCODE_1,
          "the wheel's key is no direct key any more");
    ops::set_gesture_direct_key(t, 5, SDL_SCANCODE_UNKNOWN);
    ops::set_gesture_key(t, SDL_SCANCODE_UNKNOWN);
    check(s.gesture_keys == std::array<SDL_Scancode, 8>{} && s.gesture_key == SDL_SCANCODE_UNKNOWN, "both off");
    check(changed && fx.calls.empty(), "gestures: no side effects");

    // settings.ini: nothing while all is as at first, then every value there and back.
    check(stored(Settings{}).find("[gestures]") == std::string::npos, "no [gestures] section with the defaults");
    ops::set_gesture_pad(t, GesturePad::left_stick);
    ops::set_gesture_show_others(t, false);
    ops::set_gesture_direct_key(t, 0, SDL_SCANCODE_1);
    ops::set_gesture_direct_key(t, 6, SDL_SCANCODE_X);
    auto back = Settings::parse(dw4::IniFile::parse(stored(s)));
    check(back.gesture_key == SDL_SCANCODE_UNKNOWN && back.gesture_pad == GesturePad::left_stick && !back.gesture_show_others, "key off, button and others read back");
    check(back.gesture_wheel == Wheel{200, 10, 1, 4, 5, 6, 7, 8}, "the places read back, the unknown id with them");
    check(back.gesture_keys == s.gesture_keys, "the direct keys read back");
    // ... and a file that had them goes back to the defaults.
    bool again = false;
    const ops::Target u{back, again, fx};
    ops::set_gesture_key(u, SDL_SCANCODE_B);
    ops::set_gesture_pad(u, GesturePad::dpad_up);
    ops::set_gesture_show_others(u, true);
    ops::set_gesture_direct_key(u, 0, SDL_SCANCODE_UNKNOWN);
    ops::set_gesture_direct_key(u, 6, SDL_SCANCODE_UNKNOWN);
    ops::reset_gesture_wheel(u);
    const auto fresh = Settings::parse(dw4::IniFile::parse(stored(back)));
    check(fresh.gesture_key == SDL_SCANCODE_B && fresh.gesture_pad == GesturePad::dpad_up && fresh.gesture_show_others &&
              fresh.gesture_wheel == Wheel{1, 2, 3, 4, 5, 6, 7, 8} && fresh.gesture_keys == std::array<SDL_Scancode, 8>{},
          "the defaults again");
}

// The lists the pages offer for the wheel's button and keys.
void gesture_choices() {
    check(std::size(menu::kGesturePadNames) == std::size_t(GesturePad::back) + 1, "a name per button");
    check(std::string(menu::kGesturePadNames[int(GesturePad::off)]) == "Off" && std::string(menu::kGesturePadNames[int(GesturePad::dpad_up)]) == "D-pad up" &&
              std::string(menu::kGesturePadNames[int(GesturePad::left_stick)]) == "Left stick press" &&
              std::string(menu::kGesturePadNames[int(GesturePad::right_stick)]) == "Right stick press" &&
              std::string(menu::kGesturePadNames[int(GesturePad::back)]) == "View / Back",
          "the buttons' names in the setting's order");
    check(std::string(menu::kGestureKeyNames[0]) == "B" && std::string(*std::rbegin(menu::kGestureKeyNames)) == menu::kGestureKeyOff, "B first, Off last");
    check(std::string(menu::kGestureDirectKeyNames[0]) == menu::kGestureKeyOff, "the direct keys: Off first");
    check(SDL_GetScancodeFromName(menu::kGestureKeyOff) == SDL_SCANCODE_UNKNOWN, "Off is no key's name");
    const Settings fresh;
    const auto offered = [&](const auto& names, const char* what) {
        std::set<SDL_Scancode> codes;
        for (const char* name : names) {
            if (std::string(name) == menu::kGestureKeyOff) continue;
            const SDL_Scancode code = SDL_GetScancodeFromName(name);
            check(code != SDL_SCANCODE_UNKNOWN && codes.insert(code).second, std::string(what) + ": a key once: " + name);
            check(std::string(SDL_GetScancodeName(code)) == name, std::string(what) + ": the key's own name: " + name);
            check(code != fresh.chat_key, std::string(what) + ": not the chat's key: " + name);
            for (const auto& control : fresh.keys)
                check(std::find(control.begin(), control.end(), code) == control.end(), std::string(what) + ": no default binding: " + name);
        }
    };
    offered(menu::kGestureKeyNames, "wheel key");
    offered(menu::kGestureDirectKeyNames, "direct key");
    // (The clashes themselves: settings.cpp's, named by the pages.)
    check(gesture_pad_clash(fresh) == nullptr && gesture_key_clash(fresh) == nullptr, "no clash with the default bindings, D-pad up included");
    check(gesture_clash_text("B", false) == "This button is also B. The game control wins.", "the button's clash");
    check(gesture_clash_text("Z", true) == "This key is also Z. The game control wins.", "the key's clash");
    check(gesture_clash_text("Chat key", true) == "This key is also the chat key. The chat wins.", "the chat key's clash");
    // The lines that say how the wheel opens.
    check(gesture_how_to(GesturePad::off, "").empty(), "no button and no key: no line");
    const auto lines = gesture_how_to(GesturePad::dpad_up, "B");
    check(lines.size() == 2 && lines[0].find("(D-pad up)") != std::string::npos && lines[1].find("(B)") != std::string::npos, "a line for the button and one for the key");
    check(gesture_how_to(GesturePad::right_stick, "").size() == 1 && gesture_how_to(GesturePad::off, "G").size() == 1, "one of the two");
}

// What the buttons show (fill_gesture_ui): the words of the own form, the
// reasons a gesture does nothing now, an unknown id, the one that plays.
void gesture_buttons() {
    const Settings s;
    GestureUi ui;
    ui.play = 7;
    const auto fill = [&](const Settings& settings, int species, bool active, bool lobby, double wait, int playing, bool up = false) {
        fill_gesture_ui(ui, settings, species, active, lobby, wait, {playing, up, 1});
        check(ui.play == 7, "play is the host's to take");
        check(ui.active == active, "active");
        std::size_t base = 0;
        for (const auto& row : gesture_table()) base += row.extra() ? 0 : 1;
        check(ui.all.size() == base && base == 12, "every gesture but the extras");
        for (std::size_t i = 0; i < ui.all.size(); ++i) check(ui.all[i].id == int(i) + 1, "in the table's order");
    };
    const auto button = [&](int id) -> const GestureButton& {
        return ui.all.at(std::size_t(id < kGestureFirstExtra ? id - 1 : 12 + id - kGestureFirstExtra));
    };
    // The words: the four rookies, the digivolutions, an unknown form.
    for (int species = -1; species < 16; ++species) {
        fill(s, species, true, true, 0, 0);
        check(button(6).label == (species >= 0 && species <= 3 ? "Breakdance" : "Somersault"), "place 6's word for form " + std::to_string(species));
        check(button(2).label == "Wave" && button(8).label == "Help!", "the others' words");
        for (std::size_t place = 0; place < ui.wheel.size(); ++place)
            check(ui.wheel[place].id == int(place) + 1 && ui.wheel[place].label == button(int(place) + 1).label && ui.wheel[place].grey.empty() &&
                      !ui.wheel[place].playing,
                  "the wheel's first filling");
    }
    // In the lobby all can be chosen, in a field the four lobby gestures cannot.
    for (const auto& b : ui.all) check(b.grey.empty() && !b.playing, "the lobby: " + b.label);
    fill(s, 0, true, false, 0, 0);
    for (const auto& b : ui.all) check(b.grey == (b.id >= 9 ? kGestureLobbyOnly : ""), "a field: " + b.label);
    for (const auto& b : ui.wheel) check(b.grey.empty(), "a field: the first wheel is never grey");
    // Too many in a short time: all of them, a lobby gesture in a field with its own reason.
    fill(s, 0, true, false, 1.5, 0);
    for (const auto& b : ui.all) check(b.grey == (b.id >= 9 ? kGestureLobbyOnly : kGestureWait), "too fast: " + b.label);
    // ... but one that plays and stays can always be stopped; one that ends by itself cannot be chosen again yet.
    fill(s, 0, true, true, 1.5, 3);
    check(button(3).playing && button(3).grey.empty() && button(3).stops && ui.wheel[2].stops && ui.wheel[2].grey.empty(), "Dance can be stopped");
    check(button(8).grey == kGestureWait && !button(8).playing && !button(8).stops, "the others wait");
    fill(s, 0, true, true, 1.5, 2);
    check(button(2).playing && button(2).grey == kGestureWait && !button(2).stops, "Wave ends by itself");
    // Getting up it was stopped already: choosing it starts it anew, so it waits its turn as every other.
    for (const double wait : {0.0, 1.5}) {
        fill(s, 0, true, true, wait, 11, true);
        check(button(11).playing && !button(11).stops && button(11).grey == (wait > 0 ? kGestureWait : ""), "Play Dead getting up cannot be stopped again");
    }
    fill(s, 0, true, false, 0, 11, true);
    check(button(11).grey == kGestureLobbyOnly, "... nor started outside the lobby");
    // (A lobby gesture still shown outside the lobby: it can be stopped too.)
    fill(s, 0, true, false, 0, 11);
    check(button(11).playing && button(11).grey.empty() && button(10).grey == kGestureLobbyOnly, "a lobby gesture that plays");
    // The extra form uses its own gesture takes.
    fill(s, 16, true, true, 0, 0);
    for (const auto& b : ui.all) check(b.grey.empty() && !b.label.empty(), "the extra form: " + b.label);
    // Without a running stage no button does anything, the labels stay for the settings.
    fill(s, 0, false, true, 0, 3);
    for (const auto& b : ui.all) check(b.grey == kGestureNotPlaying && !b.label.empty(), "not in a game: " + b.label);
    for (const auto& b : ui.wheel) check(b.grey == kGestureNotPlaying, "not in a game: the wheel");
    // An empty place: 0, an id this version does not know; it comes back filled.
    Settings odd;
    odd.gesture_wheel = {0, 200, -5, 12, 12, 99, 1, 13};
    fill(odd, 0, true, true, 0, 12);
    for (const std::size_t place : {0, 1, 2, 5, 7}) {
        const auto& b = ui.wheel[place];
        check(b.id == 0 && b.label.empty() && b.grey.empty() && !b.playing && !b.stops, "an empty place: " + std::to_string(place + 1));
    }
    check(ui.wheel[3].id == 12 && ui.wheel[4].id == 12 && ui.wheel[3].playing && ui.wheel[4].playing && ui.wheel[6].id == 1, "the known ones beside them");
    fill(s, 0, true, true, 0, 0);
    check(ui.wheel[0].id == 1 && ui.wheel[0].label == "Victory", "the place filled again");
    odd.gesture_wheel[0] = 128;
    fill_gesture_ui(ui, odd, 0, true, true, 0, {}, GestureAccess::online);
    check(ui.all.size() == 17 && ui.wheel[0].id == 128 && ui.wheel[0].grey == kGestureBooster, "locked but the choice remains");
    fill_gesture_ui(ui, odd, 0, true, false, 0, {}, GestureAccess::booster);
    check(ui.wheel[0].grey.empty() && button(130).grey.empty() && button(131).grey == kGestureStaff, "booster gestures in fields");
    fill_gesture_ui(ui, odd, 16, true, false, 0, {}, GestureAccess::staff);
    check(ui.wheel[0].grey.empty() && button(131).grey.empty() && button(132).grey.empty(), "staff rights include all five extras");
    fill_gesture_ui(ui, odd, 0, true, true, 0, {});
    check(ui.all.size() == 12 && ui.wheel[0].id == 128 && ui.wheel[0].grey == kGestureBooster, "offline or LAN does not lose a wheel assignment");
}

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

// The comfort update's switches and the results' (0.3.2; comfort_options.hpp): on by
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

// Both menus and the lower screen post to the same queue, consumed next frame.
void party_rule_answers() {
    RoomLive room;
    check(room.card_rules(0).empty() && room.card_rules(1).find("normal game") != std::string::npos, "a mixed character at a normal host");
    room.run_line = "Full rules.";
    check(room.card_rules(0) == "Normal Digimon. Full rules." && room.card_rules(1) == "Randomizer Digimon. Full rules.",
          "the host chooses the world without changing anyone's character");
    PartyFacts f;
    f.active = f.connected = f.rule_question = true;
    f.follow = 7;
    f.follow_shown_at = 10.0;
    f.follow_now = 10.499;
    PartyAsk ask;
    ask.answer_follow(f, true);
    check(f.asking_rules() && !f.can_answer() && !ask.follow, "run menu: no Join during the first half second");
    f.follow_now = 10.5;
    ask.answer_follow(f, false);
    ask.answer_follow(f, true);
    check(ask.follow == 2 && ask.answers(7, 10.0), "run menu: another screen cannot override Back");
    check(!ask.answers(8, 10.0) && !ask.answers(7, 11.0), "run menu: a new question, even about the same world, needs a new answer");
    ask = {};
    f.connected = false;
    ask.answer_follow(f, true);
    check(!f.asking_rules() && !ask.follow, "run menu: no Join on a lost link");
    f.connected = true;
    ask.answer_follow(f, true);
    check(ask.follow == 1 && ask.answers(7, 10.0), "run menu: Join names the question the player reviewed");
    f.rule_question = false;
    check(!f.asking_rules(), "run menu: an ordinary party offer never replaces the Online page");
    f.follow = 0;
    check(!f.can_answer(), "run menu: no buttons after closing");
}

// Texts that hold for one place only.
void notes() {
    const auto has = [](std::string_view text, std::string_view part) { return text.find(part) != text.npos; };
    check(!*randomizer_lock(false, false) && has(randomizer_lock(true, false), "the host's settings apply"), "the randomizer on LAN: the host's");
    check(has(kOnlineRandomizerNote, randomizer_lock(true, true)), "online, a character keeps its preset");
    check(has(gesture_back_note(true), "closes this menu, but does not open it"), "View / Back opens the wheel");
    check(has(gesture_back_note(false), "Back key opens and closes this menu") && !has(gesture_back_note(false), "View / Back"), "the Thor's SELECT");
}

// F1 > General > Play (0.4.0; play_options.hpp): one table for the file, both
// menus and the presets; the first start after the update; what a row shows and
// why it is locked online and on LAN.
void play_rows() {
    namespace rule = dw4::engine::play_rule;
    check(std::size(kPlayRows) == sizeof(PlayOptions) / sizeof(bool), "every choice has its row");
    std::set<std::string> keys, ids;
    std::uint8_t all = 0;
    for (const auto& row : kPlayRows) {
        check(keys.insert(row.key).second && ids.insert(row.row).second && (all & row.rule) == 0, std::string(row.key) + ": once");
        all |= row.rule;
        same(row.key, [&](ops::Target t) { ops::set_play(t, row.on, false); }, [&](Settings& by_hand) { by_hand.play.*row.on = false; });
        for (const bool on : {false, true}) {
            Settings s;
            for (const auto& other : kPlayRows) s.play.*other.on = !on;
            s.play.*row.on = on;
            check(Settings::parse(dw4::IniFile::parse(stored(s))).play == s.play, std::string(row.key) + ": round trip, no other row moves");
            const auto written = Settings::parse(dw4::IniFile::parse("[gameplay]\n" + std::string(row.key) + "=" + row.words[on ? 1 : 0] + "\n"));
            check(written.play.*row.on == on, std::string(row.key) + ": read by its word");
        }
        PlayOptions own;
        for (const bool on : {false, true}) {
            own.*row.on = on;
            check(play_shown(row, own, false, false, 0) == on && !play_lock(row, false, false), std::string(row.key) + ": offline the own choice");
            const bool shared = (row.rule & rule::kOnline) != 0;
            const bool local_gear = row.on == &PlayOptions::form_sets;
            check(play_visible(row, false) && play_visible(row, true) == !local_gear,
                  std::string(row.key) + ": both menus omit gear only in an online session");
            check(play_shown(row, own, false, true, 0) == (!local_gear && (shared || on)) &&
                      (play_lock(row, false, true) != nullptr) == (shared || local_gear),
                  std::string(row.key) + ": online the shared rules stay on and equipment sets stay off");
            if (row.on == &PlayOptions::fight_rules || row.on == &PlayOptions::hole_services || row.on == &PlayOptions::lobby_digivolve)
                check(shared && play_shown(row, own, false, true, 0) && play_lock(row, false, true),
                      std::string(row.key) + ": always enabled online even with the Original preset");
            for (const std::uint8_t host : {std::uint8_t(0), rule::kAll})
                check(play_shown(row, own, true, false, host) == (row.rule ? host != 0 : on) && (play_lock(row, true, false) != nullptr) == (row.rule != 0),
                      std::string(row.key) + ": on LAN the host's rules");
        }
    }
    check(all == rule::kAll, "every rule has a row");
    check(std::string(play_lock(kPlayRows[0], false, true)) == "Online everybody plays with the new rules.", "the lock's words");
    // A session preset only touches personal rows. Preserve the choices
    // for the next local game even when every locked row would flip.
    for (bool lan : {false, true}) {
        for (bool modern : {false, true}) {
            PlayOptions p;
            for (const auto& row : kPlayRows) p.*row.on = !modern;
            set_play_preset(p, modern, !lan, lan);
            for (const auto& row : kPlayRows) {
                if (play_lock(row, lan, !lan))
                    check(p.*row.on == !modern, std::string(row.key) + ": a preset keeps a locked preference");
            }
        }
    }
    // Hidden local settings survive preset changes made online.
    for (bool local : {false, true}) {
        PlayOptions online;
        online.form_sets = local;
        set_play_preset(online, false, true);
        check(online.form_sets == local && play_original(online, true), "online Original ignores the offline gear choice");
        set_play_preset(online, true, true);
        check(online.form_sets == local && !play_original(online, true), "online Modernized leaves local gear alone");
    }
    // The presets.
    PlayOptions play;
    check(play_rules_of(play) == rule::kAll && play.aim_help && !play.area_at_once, "a new game: the new rules, an exit still asks");
    set_play_preset(play, false);
    check(play_rules_of(play) == 0 && !play.aim_help && !play.area_at_once && play_original(play), "Original: all choices as on the console");
    set_play_preset(play, true);
    check(play_rules_of(play) == rule::kAll && play.aim_help && !play.area_at_once && !play_original(play), "Modernized: new defaults");
    play.area_at_once = true;
    set_play_preset(play, true);
    check(play.area_at_once, "Modernized leaves the area question as it is");
    for (const auto& row : kPlayRows) {
        PlayOptions one;
        set_play_preset(one, false);
        one.*row.on = true;
        check(play_original(one) == (row.on == &PlayOptions::aim_help), std::string(row.key) + ": the preset Original asks for it");
    }
    // The first start of 0.4.0: no key in the file.
    const std::string original = "[window]\nwidth=1280\nwidescreen=false\nsmooth_motion=false\nmsaa=0\n[preferences]\nskip_intro=false\n"
                                 "[gameplay]\nloading=original\n[graphics]\ntexture_quality=original\ntexture_filter=original\n";
    auto first = Settings::parse(dw4::IniFile::parse(original));
    first.graphics = preset_graphics(false, first.graphics);
    first.store();
    std::string text = first.ini().text();
    for (const auto& row : kPlayRows) { // (as 0.4.0 left it)
        const auto at = text.find(std::string("\n") + row.key);
        check(at != std::string::npos, std::string(row.key) + ": written");
        text.erase(at, text.find('\n', at + 1) - at);
    }
    const auto kept = Settings::parse(dw4::IniFile::parse(text));
    check(original_presentation(kept) && play_original(kept.play) && play_rules_of(kept.play) == 0 && !kept.play.area_at_once,
          "a player of the preset Original keeps the console's game");
    check(kept.play.aim_help, "and has the aim help on for online play");
    for (const char* other : {"msaa=4", "smooth_motion=true"}) {
        auto changed = text;
        const std::string key(other, std::string(other).find('='));
        const auto at = changed.find("\n" + key);
        changed.replace(at + 1, changed.find('\n', at + 1) - at - 1, other);
        const auto s = Settings::parse(dw4::IniFile::parse(changed));
        check(!original_presentation(s) && play_rules_of(s.play) == rule::kAll && s.play.aim_help && !s.play.area_at_once,
              std::string(other) + ": everybody else starts with the new rules");
    }
    check(play_rules_of(Settings::parse(dw4::IniFile::parse("")).play) == rule::kAll, "a new player starts with the new rules");
    auto chosen = Settings::parse(dw4::IniFile::parse(text + "\n[gameplay]\nfight_rules=new\n"));
    check(play_rules_of(chosen.play) == rule::kFightRules, "a key in the file decides for its row");
    // A test run's variable and the bit in the own pad.
    check(play_rules_env("0") == std::uint8_t(0) && play_rules_env("15") == std::uint8_t(15) && play_rules_env("127") == rule::kAll && !play_rules_env("128") && !play_rules_env("x") &&
              !play_rules_env("") && !play_rules_env(nullptr) && !play_rules_env("-1"),
          "DW4_PLAY_RULES: 0 to 127");
    dw4::PadSample pad;
    set_aim_help(pad, true);
    check(pad.buttons == 0, "no bit without a player");
    pad.connected = true;
    pad.buttons = dw4::pad_button::a;
    set_aim_help(pad, true);
    check(pad.buttons == (dw4::pad_button::a | dw4::pad_button::aim), "the bit beside the buttons");
    set_aim_help(pad, false);
    check(pad.buttons == dw4::pad_button::a, "and out again");
    // The hint at a Security Hole counts to three.
    Settings hints;
    check(stored(hints).find("hole_hints") == std::string::npos, "no hint yet, no key");
    hints.hole_hints = 2;
    check(Settings::parse(dw4::IniFile::parse(stored(hints))).hole_hints == 2 &&
              Settings::parse(dw4::IniFile::parse("[gameplay]\nhole_hints=99\n")).hole_hints == Settings::kHoleHints,
          "the hints are counted");
    // The third way of the menus' buttons.
    same("menu buttons everywhere", [](ops::Target t) { ops::set_menu_buttons(t, MenuButtons::everywhere); },
         [](Settings& s) { s.menu_buttons = MenuButtons::everywhere; });
    Settings buttons;
    buttons.menu_buttons = MenuButtons::everywhere;
    check(Settings::parse(dw4::IniFile::parse(stored(buttons))).menu_buttons == MenuButtons::everywhere, "round trip");
}

int main() {
    try {
        ops_match_direct_assignment();
        rollback_setting();
        camera_setting();
        vr_setting();
        party_rule_answers();
        notes();
        comfort_switches();
        play_rows();
        gesture_settings();
        gesture_choices();
        gesture_buttons();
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
