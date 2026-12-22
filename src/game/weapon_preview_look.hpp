#pragma once

// What the weapon preview shows (settings.ini [hud] weapon_preview, both F1
// menus): one choice for the shops and the inventory. The owner's answer: the
// weapon alone by default, offline and online alike. A choice of this device
// only: it never enters a character, a save state, a replay or a network
// frame, and two players of one group may differ. It changes nothing but the
// picture (weapon_preview.hpp).
// Header only, so the settings and the menu's apply layer need no engine.

#include <cctype>
#include <string>
#include <string_view>

namespace dw4::game {

// off: no panel. alone: the weapon by itself, a pair as a pair. held: in the
// hands of the player's own Digimon (alone when its form cannot hold it).
// The menus list the names in this order (menu_choices.hpp kWeaponLookNames).
enum class WeaponLook { off, alone, held };

// "off", "alone", "held" (any case; anything else: alone, the default).
inline WeaponLook parse_weapon_look(std::string_view text) {
    std::string look(text);
    for (auto& c : look) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (look == "off" || look == "false" || look == "0" || look == "none") return WeaponLook::off;
    if (look == "held") return WeaponLook::held;
    return WeaponLook::alone;
}

inline const char* weapon_look_name(WeaponLook look) {
    switch (look) {
    case WeaponLook::off: return "off";
    case WeaponLook::held: return "held";
    default: return "alone";
    }
}

// What shows now. Test runs leave the preview off whatever settings.ini holds,
// so the reference pictures stay, unless `variable` (their DW4_WEAPON_PREVIEW,
// null when it is not set) names a look.
inline WeaponLook weapon_look_now(std::string_view setting, bool test_run, const char* variable) {
    if (!test_run) return parse_weapon_look(setting);
    return variable && *variable ? parse_weapon_look(variable) : WeaponLook::off;
}

} // namespace dw4::game
