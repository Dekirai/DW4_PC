#pragma once

// The words of an online event on the screen (docs/PLAYER_GUIDE.md, "Bonus
// events"): what the rates of this stage group change, one line per topic,
// only what is not normal. Read from the rates the simulation has adopted
// (Engine::online().bonus), never from a schedule. Port UI: English, a toast
// in the host font on every platform; a colour is always named in words.
#include "dw4/engine/online.hpp"

#include <array>
#include <cstddef>
#include <sstream>
#include <string>
#include <string_view>

namespace dw4::game {

// The toast wraps at the screen's edge; no line needs it below this length.
inline constexpr std::size_t kEventLineChars = 60;
inline constexpr std::string_view kNormalRatesText = "Normal rates apply here now.";

namespace detail {
// Basis points as a percentage: 2000 -> "20%", 1250 -> "12.5%", 1 -> "0.01%".
inline std::string basis_points(int value) {
    std::ostringstream text;
    text << value / 100.0 << '%';
    return text.str();
}

struct EventLines {
    std::string text;
    std::size_t start = 0; // of the last line
    void line(std::string_view words) {
        if (!text.empty()) text += '\n';
        start = text.size();
        text += words;
    }
    // One more part of the last line, or the next line where it is full.
    void part(std::string_view words, std::string_view gap) {
        if (text.size() == start) text += words;
        else if (text.size() - start + gap.size() + words.size() > kEventLineChars) line(words);
        else text.append(gap).append(words);
    }
};
} // namespace detail

inline std::string event_notice(const engine::BonusRates& rates) {
    if (rates == engine::BonusRates{}) return std::string(kNormalRatesText);
    detail::EventLines out;
    const std::array<std::pair<const char*, int>, 4> percent{
        {{"EXP ", rates.exp}, {"Bits ", rates.bits}, {"Drops ", rates.drop}, {"X-Data ", rates.xdata}}};
    for (const auto& [name, value] : percent)
        if (value != 100) out.part(name + std::to_string(value) + "%", "   ");
    if (rates.colors()) {
        const bool weapons = rates.flags & engine::BonusRates::weapons, armor = rates.flags & engine::BonusRates::armor;
        out.line(weapons && armor ? "Weapons and armour found:" : armor ? "Armour found:" : "Weapons found:");
        static constexpr std::array<const char*, 5> names{"Blue ", "Green ", "Yellow ", "Orange ", "Purple "};
        const char* gap = " ";
        for (std::size_t c = 0; c < names.size(); ++c)
            if (rates.color[c]) {
                out.part(names[c] + detail::basis_points(rates.color[c]), gap);
                gap = "  ";
            }
    }
    if (rates.flags & engine::BonusRates::level_bound) out.line("Colours are bound to the level player 1 plays at");
    if (rates.mods || rates.boss) {
        out.line("");
        if (rates.mods)
            out.part(detail::basis_points(rates.mods) + " chance of " + std::to_string(rates.mods_min) + (rates.mods_min < 5 ? " or more Mods" : " Mods"),
                     "   ");
        if (rates.boss) out.part("Bosses drop a coloured weapon", "   ");
    }
    // (The engine stops the two EXP rates together at 1000 %, GameSystem::experience_up.)
    if (rates.party)
        out.line("Party EXP +" + std::to_string(rates.party) + "% for each further player" +
                 (rates.exp * (100 + 3 * rates.party) / 100 > 1000 ? " (EXP 1000% at most)" : ""));
    return out.text;
}

// The own player's pickup under an X-Data rate (PortEvent::Kind::xdata_bonus):
// the picture on the ground always shows the original's amount.
inline std::string xdata_notice(int amount) { return "X-Data +" + std::to_string(amount); }

} // namespace dw4::game
