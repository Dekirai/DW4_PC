#pragma once

// The switches of 0.3.2 and 0.4.0, the comfort updates' and the one of the
// results after a boss: one table for settings.ini, both F1 menus (the classic one and
// the console menu, which is also the Thor's lower screen), the test runs'
// variables and the tests.
//
// Each is a choice of this device only: it never enters a character, a save
// state, a replay or a network frame, and two players of one group may
// differ. The picture's switches change nothing but the picture; Lobby fast
// travel decides whether the host lets the engine open the window in a step
// (Engine::step's `travel`, which the step log keeps).
#include <cstdlib>
#include <iterator>
#include <string_view>

namespace dw4::game {

// THE default of every switch, offline and online alike.
inline constexpr bool kComfortDefault = true;

struct ComfortOptions {
    bool charge_bar = kComfortDefault;    // hud_charge_bar.hpp
    bool weapon_window = kComfortDefault; // hud_weapon_window.hpp
    bool stat_icons = kComfortDefault;    // stat_icons.hpp
    bool item_needs = kComfortDefault;    // item_needs.hpp
    bool results = kComfortDefault;       // hud_results.hpp
    bool team_arrows = kComfortDefault;   // team_arrows.hpp
    bool lobby_travel = kComfortDefault;  // dw4/engine/lobby_travel.hpp
    bool item_values = kComfortDefault;        // hud_item_values.hpp (0.4.0)
    bool status_time = kComfortDefault;        // hud_status_time.hpp (0.4.0)
    bool status_time_others = kComfortDefault; // the same for the other players
    bool technique_values = kComfortDefault;   // hud_technique.hpp (0.4.0)
};

// Where a switch stands in the menus.
enum class ComfortPage {
    screen,    // Display > Game screen
    name_tags, // General > Name tags
    general,   // General
};

struct ComfortSwitch {
    bool ComfortOptions::*on;
    const char* section; // settings.ini
    const char* key;
    const char* env;   // a test run turns it on with this variable (any value but 0 and off)
    const char* row;   // the console menu's row
    const char* label;
    const char* note;  // the row's description, "" for none
    ComfortPage page;
};

inline constexpr ComfortSwitch kComfortSwitches[] = {
    {&ComfortOptions::charge_bar, "hud", "charge_bar", "DW4_CHARGE_BAR", "display.charge_bar", "Charge bar in the HUD",
     "Shows how far a held attack is charged.", ComfortPage::screen},
    {&ComfortOptions::weapon_window, "hud", "weapon_window", "DW4_WEAPON_WINDOW", "display.weapon_window", "Weapon window when switching", "",
     ComfortPage::screen},
    {&ComfortOptions::stat_icons, "hud", "stat_icons", "DW4_STAT_ICONS", "display.stat_icons", "Icons in status and shops", "",
     ComfortPage::screen},
    {&ComfortOptions::item_needs, "hud", "item_needs", "DW4_ITEM_NEEDS", "display.item_needs", "Show my value next to an item's needs", "",
     ComfortPage::screen},
    {&ComfortOptions::item_values, "hud", "item_values", "DW4_ITEM_VALUES", "display.item_values", "Mods, +N and prices in lists and on the ground",
     "", ComfortPage::screen},
    {&ComfortOptions::status_time, "hud", "status_time", "DW4_STATUS_TIME", "display.status_time", "Time left of buffs and status effects",
     "In seconds, at their icons.", ComfortPage::screen},
    {&ComfortOptions::status_time_others, "hud", "status_time_others", "DW4_STATUS_TIME_OTHERS", "display.status_time_others",
     "The other players' time left, too", "", ComfortPage::screen},
    {&ComfortOptions::technique_values, "hud", "technique_values", "DW4_TECHNIQUE_VALUES", "display.technique_values",
     "Skill values and chances on the Techniques page", "Also on the second screen under Status.", ComfortPage::screen},
    {&ComfortOptions::results, "hud", "results", "DW4_RESULTS", "display.results", "Results after a boss",
     "Also under Achievements > Results.", ComfortPage::screen},
    {&ComfortOptions::team_arrows, "hud", "team_arrows", "DW4_TEAM_ARROWS", "general.team_arrows", "Arrows to team mates",
     "Online: a party member outside the picture.", ComfortPage::name_tags},
    {&ComfortOptions::lobby_travel, "gameplay", "lobby_travel", "DW4_LOBBY_TRAVEL", "general.lobby_travel", "Lobby fast travel",
     "D-pad Down in the lobby. Not in LAN games.", ComfortPage::general},
};

constexpr const ComfortSwitch& comfort_switch(bool ComfortOptions::*on) {
    for (const auto& s : kComfortSwitches)
        if (s.on == on) return s;
    return kComfortSwitches[0]; // (every member has its row: menu_ops_tests)
}

// A test run's variable: set and neither "0" nor "off".
inline bool comfort_env(const char* text) { return text && *text && std::string_view(text) != "0" && std::string_view(text) != "off"; }

// Whether a switch is on now. Test runs leave all of them off unless its
// variable says otherwise, so existing picture and Dolphin comparisons and
// recorded runs stay valid whatever settings.ini holds.
inline bool comfort_on(const ComfortOptions& options, bool ComfortOptions::*on, bool test_run) {
    return test_run ? comfort_env(std::getenv(comfort_switch(on).env)) : options.*on;
}

// The button beside the switch (F1 > General): a keyboard without D-pad keys
// and a finger on the lower screen reach the window with it.
inline constexpr const char* kOpenTravel = "Open fast travel";

} // namespace dw4::game
