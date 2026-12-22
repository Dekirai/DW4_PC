#pragma once

// Our own small pictures for the game's windows and HUD: the stats, the
// weapon types and a person. Each is one filled silhouette with a dark
// outline and no detail inside (they are about 13 pixels high in the
// original's 480 lines), drawn once into one atlas whose cells have the
// shape of the game font's glyph cells, like the controller pictures
// (button_art.hpp). Every stat has a shape of its own: no meaning hangs on
// the colour alone.
//
// Two users: a text line gets a picture at draw time (stat_icons.hpp, the
// renderer's split of a line), and a HUD draw item shows one with
// state.texture = &stat_art_binding() and stat_icon_uv() (the weapon
// window, the needs line). Plain CPU code without OpenGL.
#include "art_image.hpp"

#include "dw4/engine/scene_graph.hpp"

#include <array>
#include <cstdint>
#include <string_view>

namespace dw4::game {

enum class StatIcon : std::uint8_t {
    strength, defense, wisdom, spirit, speed, bits, next_level, max_hp, max_mp,
    // Weapon types: white, so they take the colour of the line or cell.
    axe, hammer, blade, katana, pole, dagger, gun, claw,
    person, // "you" in the needs line; white
    count
};
inline constexpr std::size_t kStatIconCount = std::size_t(StatIcon::count);

struct StatAtlas {
    // (The controller atlas's cell: 20 x 27 of the font, the picture in the
    // glyphs' ink rows.)
    static constexpr int kCellWidth = 96, kCellHeight = 130, kGutter = 8, kColumns = 5;
    static constexpr int kIconTop = 24, kIconSize = 96;
    static constexpr int kRows = (int(kStatIconCount) + kColumns - 1) / kColumns;
    static constexpr int kWidth = kColumns * (kCellWidth + kGutter), kHeight = kRows * (kCellHeight + kGutter);
    ArtImage image; // rows top first
};
// The atlas, drawn on the first call. Same input, same pixels.
const StatAtlas& stat_atlas();

// A picture in the atlas (u0, v top, u1, v bottom): its whole glyph cell
// (over a glyph quad), or the square picture alone.
std::array<float, 4> stat_cell_uv(StatIcon icon);
std::array<float, 4> stat_icon_uv(StatIcon icon);

// What a HUD draw item's state.texture points to for a picture of the atlas
// (texture_enabled, its geometry with texcoords): GlRenderer binds the atlas
// for this address. It has no image of the game's behind it.
const engine::Attribute& stat_art_binding();

// The picture of a weapon by its model package ("w_axe03") and the skill it
// needs (0..8 as the game counts them: Blunt, Slash, Stab, Bash, Shot, Crush,
// Blast, Heal, Force), which decides for the start weapons (w_common) and an
// unknown package.
StatIcon weapon_type_icon(std::string_view model, int skill);

} // namespace dw4::game
