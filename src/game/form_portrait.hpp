#pragma once

#include "dw4/engine/scene_graph.hpp"

#include <span>

namespace dw4::game {

struct PortraitPart {
    const engine::GeometryData* mesh;
    const engine::FormImage* image;
};

// Bake the idle pose once, before the HUD needs a texture or a GL context.
engine::FormImage form_portrait(std::span<const PortraitPart> parts, std::span<const engine::Mat4> idle);

} // namespace dw4::game
