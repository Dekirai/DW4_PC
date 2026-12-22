#pragma once

// Draw items for the port's HUD parts (hud_insert.hpp): a plain rectangle,
// one of our own pictures (stat_art.hpp) and a laid-out line of the game's
// font, each in the space of a panel. The panel is the draw item of one of
// the game's own nodes there (its HP digits): the new item takes that node's
// placement, layer and fade, so it moves, dims and goes with the panel.
//
// The geometry is shared and never changes (a unit square, one more per
// picture); size, place and colour are the item's own, so a moving bar
// uploads nothing.
#include "stat_art.hpp"

#include "dw4/engine/scene_graph.hpp"

#include <cstdint>

namespace dw4::engine {
struct FontImage;
}

namespace dw4::game {

// In the panel's units: a pixel of the original 640 x 480 picture, y up, the
// origin the digits' own (for the status panels the portrait ring's middle).
struct PanelBox {
    float left{}, bottom{}, right{}, top{};
};

// `instance`: another value for every item of one picture (any constant;
// smooth motion tells the items apart by it).
engine::DrawItem panel_rect(const engine::DrawItem& anchor, const PanelBox& box, const engine::Vec4f& colour, std::uint64_t instance);
engine::DrawItem panel_picture(const engine::DrawItem& anchor, const PanelBox& box, StatIcon icon, const engine::Vec4f& colour,
                               std::uint64_t instance);
// `line`: a GameTextLine's geometry (it must outlive the picture), its
// baseline origin at x, y, `scale` panel units to a font unit.
engine::DrawItem panel_text(const engine::DrawItem& anchor, const engine::GeometryData& line, const engine::FontImage& font, float x, float y,
                            float scale, const engine::Vec4f& colour, std::uint64_t instance);

} // namespace dw4::game
