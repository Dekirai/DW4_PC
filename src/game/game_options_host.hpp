#pragma once

// The title and Status windows keep their original controls and rendering.
// Resolve the local text on demand. Only a local change event writes through
// the same actions as F1, including its online and LAN restrictions.
#include "dw4/engine/game_options.hpp"

#include "f1_actions.hpp"
#include "host_view.hpp"
#include "menu_choices.hpp"
#include "menu_ops.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace dw4::game::game_options_host {

using Key = engine::game_options::Key;

namespace detail {

// F1 also permits values between the ten-point steps. Always reach the
// endpoint before wrapping, including the map's 25..100 opacity range.
constexpr int step(int current, int low, int high, int delta) {
    if (delta < 0) return current <= low ? high : std::clamp(current - 10, low, high);
    return current >= high ? low : std::clamp(current + 10, low, high);
}

static_assert(step(0, 0, 100, -1) == 100 && step(100, 0, 100, 1) == 0);
static_assert(step(95, 25, 100, 1) == 100 && step(30, 25, 100, -1) == 25);

struct Result {
    std::string text;
    bool changed = false;
};

// A zero delta reads. Keeping each key's accessor and setter together avoids
// parallel lists tied to the order of the rows in either menu.
inline Result option(HostView& view, F1Actions& f, Key key, int delta) {
    const auto& s = view.settings;
    const auto choice = [&](std::string text, auto set, bool locked = false) -> Result {
        if (delta) {
            if (locked) return {};
            set();
            return {{}, true};
        }
        if (locked) {
            if (text == "Original") text = "Orig";
            text += '!';
        }
        return {std::move(text)};
    };
    const auto toggle = [&](bool on, auto set, bool locked = false) {
        return choice(on ? "On" : "Off", [&] { set(!on); }, locked);
    };
    const auto play = [&](bool PlayOptions::*field, const char* off = nullptr, const char* on = nullptr) -> Result {
        for (const auto& row : kPlayRows) {
            if (row.on != field) continue;
            const bool online = f.online_room && f.online_room();
            if (!play_visible(row, online) || !f.play_shown || !f.play_lock) return {};
            const bool shown = f.play_shown(row);
            const bool locked = f.play_lock(row) || !f.set_play;
            const char* short_name = shown ? on : off;
            return choice(short_name ? short_name : row.names[shown], [&] { f.set_play(row, !shown); }, locked);
        }
        return {};
    };
    const auto comfort = [&](bool ComfortOptions::*field) {
        return toggle(s.comfort.*field, [&](bool on) { ops::set_comfort(host_ops(view), field, on); });
    };
    const auto map = [&](bool MapOptions::*field) {
        // Markers are preferences even with the global minimap switched off.
        return toggle(s.minimap.*field, [&](bool on) { ops::set_map_option(host_ops(view), field, on); });
    };
    const auto scale = [&](int MapOptions::*field) -> Result {
        for (const auto& range : kMapScales) {
            if (range.value != field) continue;
            const int current = s.minimap.*field;
            return choice(std::to_string(current), [&] {
                ops::set_map_scale(host_ops(view), range, step(current, range.low, range.high, delta));
            });
        }
        return {};
    };
    const auto volume = [&](int current, auto set) {
        return choice(std::to_string(current), [&] { set(host_ops(view), step(current, 0, 100, delta)); });
    };

    switch (key) {
    case Key::fight_rules: return play(&PlayOptions::fight_rules);
    case Key::aim_help: return play(&PlayOptions::aim_help);
    case Key::easy_specials: return play(&PlayOptions::easy_specials);
    case Key::heal_technique: return play(&PlayOptions::heal_technique, "Disk", "Tech");
    case Key::charge_bar: return comfort(&ComfortOptions::charge_bar);
    case Key::weapon_window: return comfort(&ComfortOptions::weapon_window);
    case Key::quick_menus: return play(&PlayOptions::quick_menus);
    case Key::area_at_once: return play(&PlayOptions::area_at_once, "Ask", "Go");
    case Key::skip_film: return play(&PlayOptions::skip_film);
    case Key::hole_services: return play(&PlayOptions::hole_services);
    case Key::bank_overflow: return play(&PlayOptions::bank_overflow, "Leave", "Bank");
    case Key::stow_bits: return play(&PlayOptions::stow_bits);
    case Key::lobby_travel: return comfort(&ComfortOptions::lobby_travel);
    case Key::lobby_digivolve: return play(&PlayOptions::lobby_digivolve);
    case Key::form_sets: return play(&PlayOptions::form_sets);
    case Key::widescreen: return toggle(s.widescreen, [&](bool on) { ops::set_widescreen(host_ops(view), on); });
    case Key::smooth_motion: return toggle(s.smooth_motion, [&](bool on) { ops::set_smooth_motion(host_ops(view), on); });
    case Key::stat_icons: return comfort(&ComfortOptions::stat_icons);
    case Key::item_needs: return comfort(&ComfortOptions::item_needs);
    case Key::item_values: return comfort(&ComfortOptions::item_values);
    case Key::drop_mod_slots: {
        constexpr int count = int(std::size(menu::kDropModNames));
        const int current = s.drop_mod_slots + 1;
        return choice(menu::kDropModNames[current], [&] {
            const int next = (current + (delta < 0 ? count - 1 : 1)) % count;
            ops::set_drop_mod_slots(host_ops(view), next - 1);
        });
    }
    case Key::technique_values: return comfort(&ComfortOptions::technique_values);
    case Key::status_time: return comfort(&ComfortOptions::status_time);
    case Key::status_time_others: return comfort(&ComfortOptions::status_time_others);
    case Key::results: return comfort(&ComfortOptions::results);
    case Key::label_mode: {
        constexpr const char* names[] = {"Auto", "All", "Off"};
        const int current = int(parse_label_mode(s.overhead_labels));
        return choice(names[current], [&] {
            ops::set_label_mode(host_ops(view), LabelMode((current + (delta < 0 ? 2 : 1)) % 3));
        });
    }
    case Key::own_label:
        return toggle(s.own_label, [&](bool on) { ops::set_own_label(host_ops(view), on); }, parse_label_mode(s.overhead_labels) == LabelMode::off);
    case Key::label_numbers: return toggle(s.label_numbers, [&](bool on) { ops::set_label_numbers(host_ops(view), on); });
    case Key::team_arrows: return comfort(&ComfortOptions::team_arrows);
    case Key::enemy_health: return toggle(s.enemy_health, [&](bool on) { ops::set_enemy_health(host_ops(view), on); });
    case Key::map_enabled: return map(&MapOptions::enabled);
    case Key::map_fit: return map(&MapOptions::fit);
    case Key::map_size: return scale(&MapOptions::size);
    case Key::map_zoom: return scale(&MapOptions::zoom);
    case Key::map_opacity: return scale(&MapOptions::opacity);
    case Key::map_team: return map(&MapOptions::team);
    case Key::map_online: return map(&MapOptions::online);
    case Key::map_enemies: return map(&MapOptions::enemies);
    case Key::map_bosses: return map(&MapOptions::bosses);
    case Key::map_npcs: return map(&MapOptions::npcs);
    case Key::map_saves: return map(&MapOptions::saves);
    case Key::map_items: return map(&MapOptions::items);
    case Key::map_boxes: return map(&MapOptions::boxes);
    case Key::map_objects: return map(&MapOptions::objects);
    case Key::map_exits: return map(&MapOptions::exits);
    case Key::map_spawners: return map(&MapOptions::spawners);
    case Key::volume: return volume(s.volume, ops::set_volume);
    case Key::music_volume: return volume(s.music_volume, ops::set_music_volume);
    case Key::effects_volume: return volume(s.effects_volume, ops::set_effects_volume);
    case Key::movie_volume: return volume(s.movie_volume, ops::set_movie_volume);
    case Key::count: break;
    }
    return {};
}

} // namespace detail

inline std::string value(HostView& view, F1Actions& f, Key key) {
    return detail::option(view, f, key, 0).text;
}

inline bool change(HostView& view, F1Actions& f, Key key, int delta) {
    return delta != 0 && detail::option(view, f, key, delta).changed;
}

} // namespace dw4::game::game_options_host
