#include "menu_ops.hpp"

#include "gesture_table.hpp"

#include <algorithm>

namespace dw4::game::ops {

Effects& no_effects() {
    static Effects none;
    return none;
}

void set_ui_scale(Target t, int percent) {
    t.settings.ui_scale = percent;
    t.changed = true;
}

void set_widescreen(Target t, bool on) {
    t.settings.widescreen = on;
    t.changed = true;
}

void set_vsync(Target t, bool on) {
    t.settings.vsync = on;
    t.effects.swap_interval(on);
    t.changed = true;
}

void set_frame_limit(Target t, int fps) {
    t.settings.fps_limit = fps;
    t.changed = true;
    t.effects.frame_rate(t.settings);
}

void set_smooth_motion(Target t, bool on) {
    t.settings.smooth_motion = on;
    t.changed = true;
}

void set_camera(Target t, CameraSettings camera) {
    t.settings.camera = clamp_camera(camera);
    t.changed = true;
}

void set_vr(Target t, VrComfort vr) {
    t.settings.vr = clamp_vr(vr);
    t.changed = true;
}

void set_hud_layout(Target t, std::size_t index, HudLayout layout) {
    if (index >= t.settings.layouts.size()) return;
    t.settings.layouts[index] = clamp_layout(layout);
    t.changed = true;
}

void set_visibility(Target t, Visibility options) {
    options.own = effect_level(options.own);
    options.team = effect_level(options.team);
    t.settings.visibility = options;
    t.changed = true;
}

void set_msaa(Target t, int samples) {
    t.settings.msaa = samples;
    t.changed = true;
}

void set_graphics(Target t, GraphicsOptions options) {
    t.settings.graphics = options.clamped();
    t.effects.graphics(t.settings.graphics);
    t.changed = true;
}

void set_texture_pack_folder(Target t, const std::filesystem::path& folder, const std::function<void()>& reload) {
    t.settings.texture_pack = folder;
    t.changed = true;
    if (reload) reload();
}

void set_dump_textures(Target t, bool on, const std::function<void()>& reload) {
    t.settings.dump_textures = on;
    t.changed = true;
    if (reload) reload();
}

void set_volume(Target t, int percent) {
    t.settings.volume = percent;
    t.changed = true;
}

void set_music_volume(Target t, int percent) {
    t.settings.music_volume = percent;
    t.changed = true;
}

void set_effects_volume(Target t, int percent) {
    t.settings.effects_volume = percent;
    t.changed = true;
}

void set_movie_volume(Target t, int percent) {
    t.settings.movie_volume = percent;
    t.changed = true;
}

void set_label_mode(Target t, LabelMode mode) {
    t.settings.overhead_labels = label_mode_name(mode);
    t.changed = true;
}

void set_own_label(Target t, bool on) {
    t.settings.own_label = on;
    t.changed = true;
}

void set_label_scale(Target t, int percent) {
    t.settings.label_scale = percent;
    t.changed = true;
}

void set_label_numbers(Target t, bool on) {
    t.settings.label_numbers = on;
    t.changed = true;
}

void set_enemy_health(Target t, bool on) {
    t.settings.enemy_health = on;
    t.changed = true;
}

void set_drop_mod_slots(Target t, int minimum) {
    t.settings.drop_mod_slots = std::clamp(minimum, -1, 5);
    t.changed = true;
}

void set_next_level(Target t, NextLevelMode mode) {
    t.settings.next_level = next_level_mode_name(mode);
    t.changed = true;
}

void set_weapon_preview(Target t, WeaponLook look) {
    t.settings.weapon_preview = weapon_look_name(look);
    t.changed = true;
}

void set_map_option(Target t, bool MapOptions::*field, bool on) {
    t.settings.minimap.*field = on;
    t.changed = true;
}

void set_comfort(Target t, bool ComfortOptions::*field, bool on) {
    t.settings.comfort.*field = on;
    t.changed = true;
}

void set_play(Target t, bool PlayOptions::*field, bool on) {
    t.settings.play.*field = on;
    t.changed = true;
}

void set_map_scale(Target t, MapScale scale, int value) {
    t.settings.minimap.*scale.value = std::clamp(value, scale.low, scale.high);
    t.changed = true;
}

void set_auto_update(Target t, bool on) {
    t.settings.auto_update = on;
    t.changed = true;
}

void set_achievements(Target t, bool on) {
    t.settings.achievements = on;
    t.changed = true;
}

void set_achievement_popups(Target t, bool on) {
    t.settings.achievement_popups = on;
    t.changed = true;
}

void set_net_indicator(Target t, bool on) {
    t.settings.net_indicator = on;
    t.changed = true;
}

void set_follow_popup(Target t, bool on) {
    t.settings.follow_popup = on;
    t.changed = true;
}

void set_rollback(Target t, bool on) {
    if (!rollback_available()) return;
    t.settings.rollback = on;
    if (!on) t.settings.direct_connection = false;
    t.changed = true;
}

void set_direct(Target t, bool on) {
    if (!rollback_available()) return;
    if (on) t.settings.rollback = true;
    t.settings.direct_connection = on;
    t.changed = true;
}

void set_chat_box(Target t, const std::string& word) {
    t.settings.chat_box = word == "off" || word == "whispers" || word == "auto" ? word : "on";
    t.changed = true;
}

void set_chat_fade(Target t, int seconds) {
    t.settings.chat_fade = seconds <= 0 ? 0 : std::clamp(seconds, 5, 30);
    t.changed = true;
}

void set_chat_timestamps(Target t, bool on) {
    t.settings.chat_timestamps = on;
    t.changed = true;
}

void set_other_looks(Target t, bool on) {
    t.settings.other_looks = on;
    t.changed = true;
}

void set_chat_name_colours(Target t, bool on) {
    t.settings.chat_name_colours = on;
    t.changed = true;
}

void set_chat_hide_in_scenes(Target t, bool on) {
    t.settings.chat_hide_in_scenes = on;
    t.changed = true;
}

void set_chat_system_lines(Target t, bool on) {
    t.settings.chat_system_lines = on;
    t.changed = true;
}

void set_chat_scale(Target t, int percent) {
    t.settings.chat_scale = std::clamp(percent, 100, 200);
    t.changed = true;
}

void set_chat_global(Target t, bool on) {
    t.settings.chat_global = on;
    t.changed = true;
}

void set_chat_key(Target t, SDL_Scancode key) {
    if (key == SDL_SCANCODE_UNKNOWN) return;
    t.settings.chat_key = key;
    t.changed = true;
}

void set_gesture_key(Target t, SDL_Scancode key) {
    auto& direct = t.settings.gesture_keys;
    if (key != SDL_SCANCODE_UNKNOWN) std::replace(direct.begin(), direct.end(), key, SDL_SCANCODE_UNKNOWN);
    t.settings.gesture_key = key;
    t.changed = true;
}

void set_gesture_pad(Target t, GesturePad pad) {
    t.settings.gesture_pad = pad;
    t.changed = true;
}

void set_gesture_show_others(Target t, bool on) {
    t.settings.gesture_show_others = on;
    t.changed = true;
}

void set_gesture_place(Target t, std::size_t place, int id) {
    auto& wheel = t.settings.gesture_wheel;
    if (place >= wheel.size() || !find_gesture(id)) return;
    // (Also an id this version does not know goes to the other place: it stays in the file.)
    if (const auto other = std::find(wheel.begin(), wheel.end(), id); other != wheel.end()) *other = wheel[place];
    wheel[place] = id;
    t.changed = true;
}

void set_gesture_direct_key(Target t, std::size_t place, SDL_Scancode key) {
    auto& keys = t.settings.gesture_keys;
    if (place >= keys.size()) return;
    if (key != SDL_SCANCODE_UNKNOWN) std::replace(keys.begin(), keys.end(), key, SDL_SCANCODE_UNKNOWN);
    keys[place] = key;
    t.changed = true;
}

void reset_gesture_wheel(Target t) {
    t.settings.gesture_wheel = Settings().gesture_wheel;
    t.changed = true;
}

void set_discord(Target t, bool on) {
    t.settings.discord = on;
    t.changed = true;
}

void set_prompts(Target t, std::optional<PadFamily> family) {
    t.settings.prompts = family ? family_id(*family) : "auto";
    t.changed = true;
}

void set_thor_style(Target t, ThorStyle style) {
    t.settings.thor_style = style;
    t.changed = true;
    t.effects.thor_style();
}

void set_nintendo_layout(Target t, NintendoLayout layout) {
    t.settings.nintendo_layout = layout;
    t.changed = true;
}

void set_menu_buttons(Target t, MenuButtons buttons) {
    t.settings.menu_buttons = buttons;
    t.changed = true;
}

void set_gamecube_layout(Target t, GameCubeLayout layout) {
    t.settings.gamecube_layout = layout;
    t.changed = true;
}

void set_wii_driver(Target t, WiiDriver driver) {
    t.settings.wii_driver = driver;
    t.changed = true;
}

void set_gc_adapter(Target t, bool on) {
    t.settings.gc_adapter = on;
    t.changed = true;
}

void clear_pad_binding(Target t, PadKey key, std::size_t slot) {
    if (std::size_t(key) >= t.settings.pad.size() || slot >= t.settings.pad[std::size_t(key)].size()) return;
    t.settings.pad[std::size_t(key)][slot] = {};
    t.changed = true;
}

void reset_pad_bindings(Target t) {
    t.settings.reset_pad();
    t.changed = true;
}

void set_screen2_mode(Target t, Screen2Mode mode) {
    t.settings.screen2_mode = mode;
    t.changed = true;
}

void set_screen2_overlay(Target t, bool on) {
    t.settings.screen2_overlay = on;
    t.changed = true;
}

void set_pause_in_menu(Target t, bool on) {
    t.settings.pause_in_menu = on;
    t.changed = true;
}

void set_pause_unfocused(Target t, bool on) {
    t.settings.pause_unfocused = on;
    t.changed = true;
}

void set_skip_intro(Target t, bool on) {
    t.settings.skip_intro = on;
    t.changed = true;
}

void set_mod_enabled(Target t, const std::string& id, bool on) {
    if (on) t.settings.disabled_mods.erase(id);
    else t.settings.disabled_mods.insert(id);
    t.changed = true;
}

} // namespace dw4::game::ops
