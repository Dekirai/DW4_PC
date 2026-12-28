#pragma once

// A style is supplied by the relay. Only the local member learns of its own
// gesture permission and first-choice hint. The R is a game mode, independent
// of the player's setting for decoration.
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace dw4::game::online::look {

inline constexpr std::array<std::string_view, 7> colours{"", "Sand", "Jade", "Mint", "Peach", "Steel", "Rose"};
inline constexpr std::array<std::uint32_t, 7> inks{0u, 0xC0A880FFu, 0x60C0A8FFu, 0xC0F0D8FFu, 0xF4C0B0FFu, 0x8CB8C0FFu, 0xCC99A8FFu};
inline constexpr std::uint32_t randomizer = 1u, extras = 256u, first_choice = 512u;
inline constexpr int colour(std::uint32_t style) { return int((style >> 3) & 7u); }
inline constexpr int symbol(std::uint32_t style) {
    const auto id = (style >> 1) & 3u;
    return id < 3 && colour(style) > 0 && colour(style) < 7 ? int(id) : 0;
}
inline constexpr int floor(std::uint32_t style) { return symbol(style) ? int((style >> 6) & 3u) : 0; }
inline constexpr std::uint32_t ink(std::uint32_t style) { return symbol(style) ? inks[std::size_t(colour(style))] : 0; }
inline constexpr std::uint32_t visible(std::uint32_t style, bool own, bool others) {
    if (!own && !others) return style & randomizer;
    return (style & randomizer) | (symbol(style) ? style & (floor(style) == 3 ? 0x3Eu : 0xFEu) : 0u);
}
// Only internal text cells, never part of stored chat or wire text.
inline constexpr char32_t glyph = 0xE140, mode_cell = glyph + 64;
inline constexpr bool cell(char32_t c) { return c >= glyph && c <= mode_cell; }
inline constexpr char32_t symbol_cell(std::uint32_t s) { return glyph + (s & 0x3Eu); }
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
    return (symbol(style) == 1 ? "Star, " : "Egg, ") + std::string(colours[std::size_t(colour(style))]);
}

} // namespace dw4::game::online::look
