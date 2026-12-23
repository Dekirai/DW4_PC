#pragma once

// The words of the level sync that stand in two places: the arrival text
// (session.cpp) and the line under the START menu (../hud_next_level.cpp).
// Header only, so the session needs no engine for them.

#include <string>

namespace dw4::game {

// "You play at level 33 here": a lowered guest.
inline std::string plays_at_text(int level) { return "You play at level " + std::to_string(level) + " here"; }

// "Strong items and X-Data boosts count only up to about level 30 here.", or
// with a small first letter inside a sentence: a guest who is not lowered, but
// whose items are capped. The level is the one of the grades
// (GuestLevel::grade), the lowest of the limits: +values, weapons and boosts
// may reach a little higher, by the margin.
inline std::string items_cap_text(int grade, bool starts_sentence) {
    return std::string(starts_sentence ? "S" : "s") + "trong items and X-Data boosts count only up to about level " + std::to_string(grade) + " here.";
}

} // namespace dw4::game
