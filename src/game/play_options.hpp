#pragma once

// F1 > General > Play (0.4.0): how the game plays, one table for settings.ini,
// both F1 menus (the classic one and the console menu, which is also the
// Thor's lower screen), the presets and the tests.
//
// Seven rows are play rules (dw4::engine::play_rule, Cheats::play_rules): the
// simulation reads them, a stage load latches them. Online five of those are
// the same for everybody; in a LAN game the host's choice holds for all seven.
// The aim help is the player's own everywhere: a bit in the own pad
// (pad_button::aim). Area changes are this device's alone: the host presses the
// own A (exit_answer.hpp).
#include "dw4/engine/play_rule.hpp"
#include "dw4/pad.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <string_view>

namespace dw4::game {

struct PlayOptions {
    bool fight_rules = true;   // the new fights
    bool quick_menus = true;   // the game's windows at double speed
    bool hole_services = true; // the window at a Security Hole
    bool aim_help = true;      // shots turn a little to the nearest enemy (with the new fights only)
    bool skip_film = true;     // no digivolution film
    bool area_at_once = false; // no question at an exit
    bool form_sets = true;
    bool bank_overflow = true;
    bool stow_bits = true;
    bool lobby_digivolve = true;
    bool easy_specials = false;
    bool heal_technique = false;
    bool operator==(const PlayOptions&) const = default;
};

struct PlayRow {
    bool PlayOptions::*on;
    const char* key;      // settings.ini [gameplay]
    const char* words[2]; // the key's words: the original, the new
    const char* row;      // the console menu's row
    const char* label;
    const char* names[2]; // the choices: the original, the new
    const char* note;     // what the new choice does
    std::uint8_t rule;    // the play_rule bit, 0: no rule of the simulation
};

inline constexpr PlayRow kPlayRows[] = {
    {&PlayOptions::fight_rules, "fight_rules", {"original", "new"}, "general.fight_rules", "Fight rules", {"Original", "New"},
     "Charged hits deal 25% more damage. Turn slowly while swinging or guarding, move slowly while charging and act sooner after buffs.",
     engine::play_rule::kFightRules},
    {&PlayOptions::quick_menus, "quick_menus", {"original", "fast"}, "general.quick_menus", "Game menus", {"Original", "Fast"},
     "Fast opens menus sooner. Hold a direction for half a second to scroll. Release and press again to wrap.", engine::play_rule::kQuickMenus},
    {&PlayOptions::hole_services, "hole_services", {"off", "on"}, "general.hole_services", "Services at Security Holes", {"Off", "On"},
     "Press D-pad Down at an open Security Hole to sell equipment or use the item and Bits banks.", engine::play_rule::kHoleServices},
    {&PlayOptions::aim_help, "aim_help", {"off", "on"}, "general.aim_help", "Aim help for shots", {"Off", "On"},
     "Aim guns, cutters and bombs. Close pistol shots roll at least 90% on contact. New fight rules only, off in the Numenume River.", 0},
    {&PlayOptions::skip_film, "digivolution_film", {"play", "skip"}, "general.digivolution_film", "Digivolution film", {"Play", "Skip"},
     "Skip: no film after you digivolve in the Digi-Lab.", engine::play_rule::kSkipFilm},
    {&PlayOptions::area_at_once, "area_question", {"ask", "go"}, "general.area_question", "Area changes", {"Ask", "Go at once"},
     "Go at once: no question when you step on an exit.", 0},
    {&PlayOptions::form_sets, "form_sets", {"off", "on"}, "general.form_sets", "Gear per Digimon", {"Off", "On"},
     "Offline and LAN only. Restore gear from your bag and bank by form. Choose before character selection or LAN play.", 0},
    {&PlayOptions::bank_overflow, "bank_overflow", {"off", "on"}, "general.bank_overflow", "Full bag", {"Leave item", "Send to bank"},
     "When all 36 places are taken, send the next piece of equipment to the bank if it has room.", engine::play_rule::kBankOverflow},
    {&PlayOptions::stow_bits, "stow_bits", {"off", "on"}, "general.stow_bits", "Bank Bits on departure", {"Off", "On"},
     "Store your Bits before leaving the lobby. Take them back when you return.", engine::play_rule::kStowBits},
    {&PlayOptions::lobby_digivolve, "lobby_digivolve", {"off", "on"}, "general.lobby_digivolve", "Digivolve in the lobby", {"Off", "On"},
     "Choose Digivolve in the lobby travel window. Online with fast travel off, D-pad Down opens the form list directly.", engine::play_rule::kLobbyDigivolve},
    {&PlayOptions::easy_specials, "easy_specials", {"off", "on"}, "general.easy_specials", "Easy special attacks", {"Off", "On"},
     "With new fight rules, hold guard and a direction, then tap attack for a shield dash.", 0},
    {&PlayOptions::heal_technique, "emergency_heal", {"disk", "technique"}, "general.emergency_heal", "Emergency heal", {"Disk first", "Technique first"},
     "With new fight rules, Y can try a technique before a disk. A hit can interrupt the cast. Open the disk panel with L first to use a disk.", 0},
};
inline constexpr const char* kPlaySection = "Play"; // both menus' heading

inline constexpr const char* kPlayOnlineLock = "Online everybody plays with the new rules.";
inline constexpr const char* kPlayLanLock = "On LAN, the host chooses this setting.";

// The same help beside the controls in both menus.
inline constexpr const char* kWeaponBindHelp = "D-pad left or right changes weapons. Down opens lobby travel or services at an open Security Hole.";
inline constexpr const char* kBuffBindHelp = "With new fight rules, press Cast buffs or tap D-pad right in the technique panel (R) to cast missing or expiring buffs.";
inline constexpr const char* kRapidBindHelp = "With new fight rules, hold Rapid attack to repeat attacks. Bind it separately to keep charging with A.";

// Where a choice of the row is not the player's now: online the rules that are
// the same for everybody, in a LAN game every rule. Null: it can be changed.
inline bool play_visible(const PlayRow& row, bool online) {
    return !online || row.on != &PlayOptions::form_sets;
}

inline const char* play_lock(const PlayRow& row, bool lan, bool online) {
    if (!play_visible(row, online)) return "Available offline and on LAN.";
    if (lan && row.rule) return kPlayLanLock;
    if (online && (row.rule & engine::play_rule::kOnline)) return kPlayOnlineLock;
    return nullptr;
}
// What the row shows: the own choice, under a lock what holds (`session`: the
// LAN session's rules, the engine's Cheats::play_rules).
inline bool play_shown(const PlayRow& row, const PlayOptions& own, bool lan, bool online, std::uint8_t session) {
    if (!play_visible(row, online)) return false;
    if (lan && row.rule) return (session & row.rule) != 0;
    if (online && (row.rule & engine::play_rule::kOnline)) return true;
    return own.*row.on;
}

// The play rules' byte of a player's own choices.
inline std::uint8_t play_rules_of(const PlayOptions& options) {
    std::uint8_t rules = 0;
    for (const auto& row : kPlayRows)
        if (options.*row.on) rules |= row.rule;
    return rules;
}

// F1's presets. Original turns every row to the original; Modernized takes the
// new ones and leaves Area changes as they are (a matter of taste).
inline void set_play_preset(PlayOptions& options, bool modernized, bool online = false, bool lan = false) {
    const bool at_once = options.area_at_once;
    for (const auto& row : kPlayRows)
        if (!play_lock(row, lan, online)) options.*row.on = modernized;
    if (modernized) options.area_at_once = at_once;
    options.easy_specials = false;
    options.heal_technique = false;
}
// Whether the game plays as the console's with them. The aim help is not asked
// for: without the new fights it does nothing, and online it is on at the start
// for everybody, also for who plays the preset Original offline.
inline bool play_original(const PlayOptions& options, bool online = false, bool lan = false) {
    for (const auto& row : kPlayRows)
        if (!play_lock(row, lan, online) && row.on != &PlayOptions::aim_help && options.*row.on) return false;
    return true;
}
// What a settings.ini without these keys starts with (the first start of
// 0.4.0): the new rules, for the preset Original (`original`) the console's.
inline PlayOptions first_play_options(bool original) {
    PlayOptions options;
    if (original) {
        set_play_preset(options, false);
        options.aim_help = true; // (as above)
    }
    return options;
}

// DW4_PLAY_RULES of a test run: the byte, 0 to 127; nothing for another text.
inline std::optional<std::uint8_t> play_rules_env(const char* text) {
    if (!text || !*text) return std::nullopt;
    char* end = nullptr;
    const long value = std::strtol(text, &end, 0);
    if (*end || value < 0 || value > engine::play_rule::kAll) return std::nullopt;
    return std::uint8_t(value);
}

// The aim help's bit into the pad of a player of this machine, right before
// the pad goes to the session or into the step.
inline void set_aim_help(PadSample& pad, bool on) {
    if (on && pad.connected) pad.buttons |= pad_button::aim;
    else pad.buttons &= ~pad_button::aim;
}

} // namespace dw4::game
