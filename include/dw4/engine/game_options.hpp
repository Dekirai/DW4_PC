#pragma once

// The two original windows use stable text tokens for machine-local values.
// Only the font manager expands them, after the simulation set its text.
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace dw4::engine::game_options {

enum class Key {
    fight_rules, aim_help, easy_specials, heal_technique, charge_bar, weapon_window,
    quick_menus, area_at_once, skip_film, hole_services, bank_overflow, stow_bits, lobby_travel, lobby_digivolve, form_sets,
    widescreen, smooth_motion, stat_icons, item_needs, item_values, technique_values, status_time, status_time_others, results,
    label_mode, own_label, label_numbers, team_arrows,
    map_enabled, map_fit, map_size, map_zoom, map_opacity, map_team, map_online,
    map_enemies, map_bosses, map_npcs, map_saves, map_items, map_boxes, map_objects, map_exits, map_spawners,
    volume, music_volume, effects_volume, movie_volume,
    enemy_health, // append to preserve existing option tokens
    drop_mod_slots,
    count
};

struct Row {
    Key key;
    const char* label;
    const char* hint;
};
struct Page {
    const char* title;
    std::span<const Row> rows;
};

inline constexpr Row kCombat[] = {
    {Key::fight_rules, "Fight rules", "New improves charge attacks and turning."},
    {Key::aim_help, "Aim help", "Aim shots. Better pistol odds up close."},
    {Key::easy_specials, "Shield dash", "Hold guard and a direction, then attack."},
    {Key::heal_technique, "Heal first", "Choose a disk or a healing technique."},
    {Key::charge_bar, "Charge bar", "Show your charge during attacks."},
    {Key::weapon_window, "Weapon window", "Show your weapon when switching."},
};
inline constexpr Row kGameplay[] = {
    {Key::quick_menus, "Game menus", "Hold a direction to start scrolling."},
    {Key::area_at_once, "Area changes", "Ask before entering another area."},
    {Key::skip_film, "Change movie", "Skip the digivolution movie."},
    {Key::hole_services, "Hole services", "Sell or bank at Security Holes."},
    {Key::bank_overflow, "Full bag", "Send extra items to the bank."},
    {Key::stow_bits, "Bank Bits", "Bank Bits before leaving the lobby."},
    {Key::lobby_travel, "Fast travel", "Open the travel list in the lobby."},
    {Key::lobby_digivolve, "Lobby forms", "Digivolve while in the lobby."},
    {Key::form_sets, "Form gear", "Keep separate gear for each form."},
};
inline constexpr Row kScreen[] = {
    {Key::widescreen, "Widescreen", "Fit the screen to the wider picture."},
    {Key::smooth_motion, "Smooth motion", "Smooth motion above 60 frames a second."},
    {Key::stat_icons, "Stat icons", "Show icons in status and shops."},
    {Key::item_needs, "Item needs", "Compare your stats with item limits."},
    {Key::item_values, "Sell price", "Show the price in item descriptions."},
    {Key::technique_values, "Skill details", "Show values and chances for skills."},
    {Key::status_time, "Effect time", "Show seconds left on effects."},
    {Key::status_time_others, "Party time", "Show effect timers for others too."},
    {Key::results, "Boss results", "Show your results after a boss."},
    {Key::drop_mod_slots, "Mod slots", "Show Mod slots on drops from this count."},
};
inline constexpr Row kPlayers[] = {
    {Key::label_mode, "Name tags", "Choose whose names to show."},
    {Key::own_label, "My name", "Show your own name tag."},
    {Key::label_numbers, "HP and MP", "Show numbers on name tags."},
    {Key::team_arrows, "Team arrows", "Point to players outside the screen."},
    {Key::enemy_health, "Enemy HP", "Show enemy HP bars and numbers."},
};
inline constexpr Row kMinimap[] = {
    {Key::map_enabled, "Global map", "Off uses the dungeon map recorder."},
    {Key::map_fit, "Whole area", "Fit the whole area in the map."},
    {Key::map_size, "Size", "Map size in percent."},
    {Key::map_zoom, "Zoom", "Zoom when following your Digimon."},
    {Key::map_opacity, "Opacity", "Map opacity in percent."},
    {Key::map_team, "Party", "Show your party on the map."},
    {Key::map_online, "Others", "Show other players on the map."},
};
inline constexpr Row kMarkers[] = {
    {Key::map_enemies, "Enemies", "Mark enemies on the map."},
    {Key::map_bosses, "Bosses", "Mark bosses on the map."},
    {Key::map_npcs, "NPCs", "Mark people on the map."},
    {Key::map_saves, "Save points", "Mark save points on the map."},
    {Key::map_items, "Items", "Mark items on the map."},
    {Key::map_boxes, "Boxes", "Mark boxes on the map."},
    {Key::map_objects, "Objects", "Mark objects you can use."},
    {Key::map_exits, "Exits", "Mark exits on the map."},
    {Key::map_spawners, "Spawners", "Mark enemy spawners on the map."},
};
inline constexpr Row kSound[] = {
    {Key::volume, "Master volume", "Set the volume of all sounds."},
    {Key::music_volume, "Music", "Set the music volume."},
    {Key::effects_volume, "Effects", "Set the volume of effects and voices."},
    {Key::movie_volume, "Movies", "Set the movie volume."},
};

inline constexpr Page kPages[] = {
    {"Combat", kCombat},
    {"Gameplay", kGameplay},
    {"Screen", kScreen},
    {"Players", kPlayers},
    {"Minimap", kMinimap},
    {"Markers", kMarkers},
    {"Sound", kSound},
};

// Online characters have no local equipment sets. All machines in the
// session see the same rows, even when their other settings differ.
static_assert(kGameplay[std::size(kGameplay) - 1].key == Key::form_sets);
inline constexpr Page kOnlinePages[] = {
    kPages[0], {"Gameplay", std::span{kGameplay}.first(std::size(kGameplay) - 1)},
    kPages[2], kPages[3], kPages[4], kPages[5], kPages[6],
};

inline std::span<const Page> pages(bool online) { return online ? kOnlinePages : kPages; }

inline const Row* row(Key key) {
    for (const auto& page : kPages)
        for (const auto& entry : page.rows)
            if (entry.key == key) return &entry;
    return nullptr;
}

inline std::string token(Key key, bool value_only = false) {
    const auto index = static_cast<int>(key);
    std::string out = value_only ? "@VAL00" : "@OPT00";
    out[4] = char('0' + index / 10);
    out[5] = char('0' + index % 10);
    return out;
}

inline const Row* from_token(std::u16string_view text, bool& value_only) {
    if (text.size() != 6 || text[0] != u'@') return nullptr;
    value_only = text.starts_with(u"@VAL");
    if (!value_only && !text.starts_with(u"@OPT")) return nullptr;
    if (text[4] < u'0' || text[4] > u'9' || text[5] < u'0' || text[5] > u'9') return nullptr;
    return row(static_cast<Key>((text[4] - u'0') * 10 + text[5] - u'0'));
}

} // namespace dw4::engine::game_options
