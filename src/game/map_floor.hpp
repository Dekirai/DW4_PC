#pragma once

#include "map_markers.hpp"
#include "hud_layout.hpp"
#include "dw4/engine/collision.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace dw4::game {

// Same X/Z plane as a dungeon floor and DW4 Live Map. The image is derived
// from this stage's own collision, including switches, without another scene
// traversal, disk files or a second set of game assets.
struct MapFloor {
    float x{}, z{}, density{};
    int width{}, height{};
    std::vector<std::uint32_t> pixels;
    float extent() const;
};

MapFloor build_map_floor(std::span<const engine::CollisionTriangle> triangles, const engine::CollisionWorld& world);

struct MapView {
    float left, top, side, scale, x, z;
    float screen_x(float world_x) const { return left + side * 0.5f + (world_x - x) * scale; }
    float screen_y(float world_z) const { return top + side * 0.5f + (world_z - z) * scale; }
};

// Coordinates in the game's drawable viewport, origin at its upper left.
// The map stands in the upper right corner, or right below keep_clear where
// it would cover that part of the HUD (then never into the players' panels).
MapView map_view(float width, float height, float player_x, float player_z, const MapFloor& floor, int size, int zoom, bool fit,
                 const std::optional<HudPart>& keep_clear = {}, HudPlacement placement = {});

} // namespace dw4::game
