#include "hud_panel_items.hpp"

#include "dw4/engine/managers.hpp"

#include <array>

namespace dw4::game {
namespace {
// (Corners and winding as layout_text's glyph quads, ui.cpp.)
engine::GeometryData unit_square(const std::array<float, 4>* uv) {
    engine::GeometryData g;
    g.positions = {{0, 1, 0}, {1, 1, 0}, {1, 0, 0}, {0, 0, 0}};
    if (uv) g.texcoords = {(*uv)[0], (*uv)[1], (*uv)[2], (*uv)[1], (*uv)[2], (*uv)[3], (*uv)[0], (*uv)[3]};
    g.indices = {0, 2, 1, 0, 3, 2};
    g.bounds_max = {1, 1, 0};
    g.valid = true;
    return g;
}
const engine::GeometryData& square() {
    static const engine::GeometryData g = unit_square(nullptr);
    return g;
}
const engine::GeometryData& picture(StatIcon icon) {
    static const auto all = [] {
        std::array<engine::GeometryData, kStatIconCount> out;
        for (std::size_t i = 0; i < kStatIconCount; ++i) {
            const auto uv = stat_icon_uv(StatIcon(i));
            out[i] = unit_square(&uv);
        }
        return out;
    }();
    return all[icon < StatIcon::count ? std::size_t(icon) : 0];
}

// (What next_level_item does for its line, hud_next_level.cpp.)
engine::DrawItem on_panel(const engine::DrawItem& anchor, const engine::GeometryData& geometry, float width, float height, float x, float y,
                          const engine::Vec4f& colour, std::uint64_t instance) {
    engine::DrawItem item = anchor;
    item.geometry = &geometry;
    item.palette.reset();
    const float z = anchor.geometry && !anchor.geometry->positions.empty() ? anchor.geometry->positions.front().z : 0.0f;
    item.model = engine::scaling(width, height, 1.0f) * engine::translation(x, y, z) * anchor.model;
    auto& s = item.state;
    s.texture = nullptr;
    s.texture_enabled = false;
    s.texture_forced = false;
    s.texture_matrix.reset();
    s.texcoord_source = 0;
    s.lighting = false;
    s.cull_enabled = false;
    s.vertex_blend = false;
    s.color = colour;
    engine::Vec4f fade = anchor.state.modulate.value_or(engine::Vec4f{1, 1, 1, 1});
    fade.w *= anchor.state.color.w;
    s.modulate = fade;
    item.instance = anchor.instance ^ (0x4855445041524Dull + instance * 0x9e3779b97f4a7c15ull);
    return item;
}
} // namespace

engine::DrawItem panel_rect(const engine::DrawItem& anchor, const PanelBox& box, const engine::Vec4f& colour, std::uint64_t instance) {
    return on_panel(anchor, square(), box.right - box.left, box.top - box.bottom, box.left, box.bottom, colour, instance);
}

engine::DrawItem panel_picture(const engine::DrawItem& anchor, const PanelBox& box, StatIcon icon, const engine::Vec4f& colour,
                               std::uint64_t instance) {
    auto item = on_panel(anchor, picture(icon), box.right - box.left, box.top - box.bottom, box.left, box.bottom, colour, instance);
    item.state.texture = &stat_art_binding();
    item.state.texture_enabled = true;
    return item;
}

engine::DrawItem panel_text(const engine::DrawItem& anchor, const engine::GeometryData& line, const engine::FontImage& font, float x, float y,
                            float scale, const engine::Vec4f& colour, std::uint64_t instance) {
    auto item = on_panel(anchor, line, scale, scale, x, y, colour, instance);
    item.state.texture = font.binding.get();
    item.state.texture_enabled = true;
    return item;
}

} // namespace dw4::game
