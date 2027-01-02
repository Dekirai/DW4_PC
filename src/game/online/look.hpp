#pragma once

// A style is supplied by the relay. Only the local member learns of its own
// gesture permission and first-choice hint. The R is a game mode, independent
// of the player's setting for decoration.
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace dw4::game::online::look {

inline constexpr std::array<std::string_view, 6> symbols{"No look", "Star", "Egg", "Crown", "Wings", "Comet"};
inline constexpr std::array<std::string_view, 6> floors{"Nothing", "Ring", "Trail", "Solar Orbit", "Storm Wake", "Data Bloom"};
inline constexpr std::array<std::string_view, 4> arrivals{"Off", "Standard", "Sunburst", "Thunder Gate"};
inline constexpr std::array<std::string_view, 7> frames{"Plain", "Double", "Dotted", "Corners", "Sun Crest", "Volt Circuit", "Prism"};
inline constexpr std::array<std::string_view, 7> patterns{"Plain", "Stripes", "Stars", "Grid", "Aurora", "Starfall", "Circuit Sky"};
inline constexpr std::array<std::string_view, 9> colours{"", "Sand", "Jade", "Mint", "Peach", "Steel", "Rose", "Solar", "Arc"};
inline constexpr std::array<std::string_view, 19> favourites{
    "None", "Agumon", "Veemon", "Guilmon", "Dorumon", "WereGarurumon", "HerculesKabuterimon", "WarGreymon",
    "Cl-Angemon", "Beelzemon", "Alphamon", "BlackWarGreymon", "Imperialdramon FM", "Imperialdramon PM",
    "MetalGarurumon", "Gallantmon CM", "Susanoomon", "WereGarurumon - Solar Crest", "Kuzuhamon MM - Moon Wings"};

// Each pair of staff choices retains its original indices. Later booster
// choices can follow the pair, so the visible row index is not the saved ID.
struct Group {
    const char* title;
    std::span<const std::string_view> names;
    int staff_pair;
    bool allows(int id, bool staff) const {
        return id >= 0 && id < int(names.size()) && !names[std::size_t(id)].empty() &&
               (staff || id < staff_pair || id > staff_pair + 1);
    }
};
inline constexpr std::array<Group, 7> groups{{
    {"Symbol", symbols, 3}, {"Name colour", colours, 7}, {"Ground effect", floors, 3},
    {"Lobby entrance", arrivals, 2}, {"Profile frame", frames, 4}, {"Profile background", patterns, 4},
    {"Favourite Digimon", favourites, 17}
}};
struct Editor {
    bool staff = false;
    std::array<int, groups.size()> picks{0, 2, 1, 1, 0, 0, 0};
    bool valid() const {
        for (std::size_t i = 0; i < picks.size(); ++i)
            if (!groups[i].allows(picks[i], staff)) return false;
        return true;
    }
};
inline constexpr std::array<std::uint32_t, 9> inks{
    0u, 0xC0A880FFu, 0x60C0A8FFu, 0xC0F0D8FFu, 0xF4C0B0FFu, 0x8CB8C0FFu, 0xCC99A8FFu, 0xD7A424FFu, 0xA670FFFFu};

// Keep the low fields in place. Older clients discard everything above bit 9
// and draw neither an unknown symbol nor an unknown colour.
inline constexpr std::uint32_t randomizer = 1u, extras = 256u, first_choice = 512u, staff_extras = 1u << 15;
inline constexpr std::uint32_t self_flags = extras | first_choice | staff_extras;
inline constexpr std::uint32_t symbol_high = 1u << 10, colour_high = 1u << 11, floor_high = 1u << 12, entrance_mask = 3u << 13;

inline constexpr int colour(std::uint32_t style) {
    const int id = int((style >> 3) & 7u) + ((style & colour_high) ? 8 : 0);
    return id < int(colours.size()) ? id : 0;
}
inline constexpr int symbol(std::uint32_t style) {
    const int id = int((style >> 1) & 3u) + ((style & symbol_high) ? 4 : 0);
    return id < int(symbols.size()) && colour(style) ? id : 0;
}
inline constexpr int floor(std::uint32_t style) {
    const int id = int((style >> 6) & 3u) + ((style & floor_high) ? 4 : 0);
    return id < int(floors.size()) && symbol(style) ? id : 0;
}
// Only ENTRANCE_OF starts an arrival. A legacy event has no variant bits.
inline constexpr int entrance(std::uint32_t style) {
    return symbol(style) ? int((style & entrance_mask) >> 13) : 0;
}
inline constexpr std::uint32_t ink(std::uint32_t style) { return symbol(style) ? inks[std::size_t(colour(style))] : 0; }
inline constexpr std::uint32_t public_style(std::uint32_t style) {
    if (!symbol(style)) return style & randomizer;
    return style & (0x3Fu | symbol_high | colour_high | entrance_mask | (floor(style) ? 0xC0u | floor_high : 0u));
}
inline constexpr std::uint32_t visible(std::uint32_t style, bool own, bool others) {
    return own || others ? public_style(style) : style & randomizer;
}
// Only internal text cells, never part of stored chat or wire text. Each
// symbol has eight consecutive colours, independent of the wire layout.
inline constexpr char32_t glyph = 0xE140, mode_cell = glyph + 64;
inline constexpr bool cell(char32_t c) { return c >= glyph && c <= mode_cell; }
inline constexpr char32_t symbol_cell(std::uint32_t s) {
    return symbol(s) ? glyph + char32_t(8 * symbol(s) + colour(s) - 1) : glyph;
}
struct Badge { int symbol; std::uint32_t ink; };
inline constexpr Badge badge(char32_t c) {
    if (!cell(c)) return {};
    const auto id = (c - glyph) / 8;
    if (id == 0 || id >= symbols.size()) return {};
    return {int(id), inks[1 + (c - glyph) % 8]};
}
inline constexpr int marks(std::uint32_t s) { return int(symbol(s) != 0) + int(s & randomizer); }
// Only for member lists. Keep the existing relation colours ahead of a chosen colour.
inline constexpr std::uint32_t member_style(std::uint32_t s, bool own, bool others, std::uint8_t flags, bool connected = true) {
    // A disconnected party member may keep the same member id until the relay removes the row.
    if (!connected) s &= randomizer;
    return visible(s, own, others) | ((std::uint32_t(flags) & 7) << 16) | (own ? 1u << 19 : 0);
}
inline constexpr std::uint32_t name_ink(std::uint32_t s) {
    if (s & (1u << 19)) return 0xFFE88BFFu;
    if (s & (2u << 16)) return 0x7DE67DFFu;
    if (s & (1u << 16)) return 0x6EB4FFFFu;
    if (s & (4u << 16)) return 0xFFD24BFFu;
    return ink(s);
}
inline std::u32string marked(std::uint32_t s, std::string_view name, std::string_view suffix) {
    if (!marks(s)) return {};
    std::u32string text(name.begin(), name.end()); // account names are ASCII
    if (symbol(s)) text += symbol_cell(s);
    if (s & randomizer) text += mode_cell;
    text.append(suffix.begin(), suffix.end());
    return text;
}
inline std::string label(std::uint32_t style) {
    if (!symbol(style)) return "No look";
    return std::string(symbols[std::size_t(symbol(style))]) + ", " + std::string(colours[std::size_t(colour(style))]);
}

} // namespace dw4::game::online::look
