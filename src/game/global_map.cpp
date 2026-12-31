#include "global_map.hpp"

#include "gl_renderer.hpp"
#include "map_placement.hpp"
#include "online/presence.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace dw4::game {
namespace {

bool shown(const MapOptions& o, MapKind kind) {
    if (kind == MapKind::Own) return true;
    for (const auto& layer : kMapLayers)
        if (layer.kind == kind) return o.*layer.visible;
    return false;
}

void symbol(ImDrawList& draw, const MapMarker& m, float x, float y, float s) {
    const ImVec2 p{x, y};
    const auto at = [&](float dx, float dy) { return ImVec2(x + dx * s, y + dy * s); };
    constexpr auto dark = IM_COL32(4, 17, 38, 250);
    constexpr auto aqua = IM_COL32(93, 242, 255, 255);
    constexpr auto gold = IM_COL32(255, 217, 115, 255);
    const auto diamond = [&](float r, ImU32 c) { draw.AddQuadFilled(at(0, -r), at(r, 0), at(0, r), at(-r, 0), c); };
    const auto line = [&](ImVec2 a, ImVec2 b, ImU32 c) { draw.AddLine(a, b, c, 1.5f * s); };
    switch (m.kind) {
    case MapKind::Own: {
        const float dx = std::sin(m.yaw), dy = std::cos(m.yaw);
        const auto tip = [&](float ahead, float across) { return at(ahead * dx - across * dy, ahead * dy + across * dx); };
        draw.AddCircleFilled(p, 12 * s, IM_COL32(23, 212, 255, 75), 28);
        draw.AddCircleFilled(p, 9.5f * s, IM_COL32(0, 30, 60, 215), 28);
        draw.AddCircle(p, 10 * s, aqua, 28, s);
        draw.AddTriangleFilled(tip(9, 0), tip(-6, 6), tip(-2.8f, 0), IM_COL32(155, 243, 255, 255));
        draw.AddTriangleFilled(tip(9, 0), tip(-2.8f, 0), tip(-6, -6), IM_COL32_WHITE);
        break;
    }
    case MapKind::Team:
    case MapKind::Remote: {
        const bool team = m.kind == MapKind::Team;
        draw.AddCircleFilled(p, 5.5f * s, dark, 16);
        draw.AddCircle(p, 4 * s, team ? IM_COL32(160, 185, 255, 255) : IM_COL32(90, 182, 255, 255), 16, 1.6f * s);
        if (team) draw.AddCircleFilled(p, 2.4f * s, IM_COL32(112, 145, 255, 255), 12);
        break;
    }
    case MapKind::Boss:
        draw.AddCircleFilled(p, 7 * s, IM_COL32(135, 21, 64, 255), 16);
        draw.AddCircle(p, 7 * s, gold, 16, 1.5f * s);
        draw.AddCircleFilled(at(0, -1), 3.8f * s, IM_COL32_WHITE, 12);
        for (float side : {-1.f, 1.f}) draw.AddCircleFilled(at(side * 1.6f, -1), s, dark, 8);
        line(at(-2, 3), at(2, 3), IM_COL32_WHITE);
        break;
    case MapKind::Box:
        draw.AddRectFilled(at(-4, -3.5f), at(4, 3.5f), dark);
        draw.AddRectFilled(at(-3, -2.5f), at(3, 2.5f), gold);
        line(at(-3, 0), at(3, 0), IM_COL32(135, 79, 16, 235));
        break;
    case MapKind::Npc:
    case MapKind::Exit:
    case MapKind::Save: {
        const auto ink = m.kind == MapKind::Save ? IM_COL32(104, 255, 176, 255) : aqua;
        draw.AddRectFilled(at(-6, -6), at(6, 6), dark, s);
        draw.AddRect(at(-5.3f, -5.3f), at(5.3f, 5.3f), ink, s, 0, 1.25f * s);
        if (m.kind == MapKind::Npc) {
            line(at(-2, 3), at(-2, -3), IM_COL32_WHITE);
            line(at(-2, -3), at(2, 3), IM_COL32_WHITE);
            line(at(2, 3), at(2, -3), IM_COL32_WHITE);
        } else if (m.kind == MapKind::Save) {
            draw.AddRectFilled(at(-3, -3), at(3, 3), ink);
            draw.AddRectFilled(at(-1, -3), at(1, -1), dark);
            draw.AddRectFilled(at(-2, 1), at(2, 3), dark);
        } else {
            line(at(-3, 3), at(3, -3), ink);
            line(at(-1, -3), at(3, -3), ink);
            line(at(3, -3), at(3, 1), ink);
        }
        break;
    }
    case MapKind::Spawner:
        draw.AddCircle(p, 3.5f * s, IM_COL32(255, 143, 98, 255), 12, 1.5f * s);
        break;
    case MapKind::Enemy:
    case MapKind::Item:
    case MapKind::Interactive:
        diamond(5, dark);
        diamond(3.75f, m.kind == MapKind::Enemy ? IM_COL32(255, 80, 63, 255) : m.kind == MapKind::Item ? aqua : gold);
        break;
    }
}

} // namespace

void GlobalMap::legend(const MapLayer& layer) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetFrameHeight();
    symbol(*ImGui::GetWindowDrawList(), {layer.kind, 0, 0}, p.x + h * 0.5f, p.y + h * 0.5f, h / 20.f);
    ImGui::Dummy({h, h});
    ImGui::SameLine();
}

GlobalMap::~GlobalMap() {
    if (texture_) glDeleteTextures(1, &texture_);
}

void GlobalMap::new_stage() {
    built_ = false;
    reader_ = {};
    nodes_.clear();
    filtered_.clear();
}

const std::vector<engine::DrawItem>& GlobalMap::replace_floor(engine::Engine& engine, const std::vector<engine::DrawItem>& items) {
    const auto* models = engine.get<engine::ModelCtrlManager>();
    if (!models) return items;
    // The cursor instances share geometry. Follow only the two recorder
    // classes and de-duplicate their subtrees as in the floor_map test.
    nodes_.clear();
    const auto add = [&](auto& visit, const engine::Node* n, int depth) -> void {
        if (!n || depth > 96 || !nodes_.insert(AddressKey(n)).second) return;
        for (auto* child : n->children) visit(visit, child, depth + 1);
    };
    for (const auto& model : models->rams()) {
        if (!model->generated || !model->node || !model->info_name.starts_with("j_map")) continue;
        const auto kind = model->info.str(7);
        if (kind == "KIND_MAPBASE" || kind == "KIND_MAPCURSOR") add(add, model->node, 0);
    }
    if (nodes_.empty()) return items;
    filtered_.clear();
    for (const auto& item : items)
        if (!nodes_.contains(AddressKey(item.node))) filtered_.push_back(item);
    return filtered_;
}

void GlobalMap::upload(engine::Engine& engine) {
    auto* manager = engine.get<engine::HitLandManager>();
    if (!manager) {
        built_ = false;
        return;
    }
    const auto& world = manager->world();
    // Another load has another floor. The host says so too (new_stage), but a
    // restore that undoes a load may lead to the same stage name and serial.
    if (const auto mark = stage_mark(engine); mark_ != mark) {
        mark_ = mark;
        built_ = false;
    }
    if (built_) {
        for (std::size_t i = 0; i < groups_.size(); ++i)
            if (world.group_enabled(groups_[i]) != states_[i]) built_ = false;
        if (built_ && texture_) return;
    }
    if (!built_) {
        groups_.clear();
        for (const auto& t : world.triangles())
            if (t.kind & 3u) groups_.push_back(t.group);
        std::sort(groups_.begin(), groups_.end());
        groups_.erase(std::unique(groups_.begin(), groups_.end()), groups_.end());
        states_.clear();
        for (auto group : groups_) states_.push_back(world.group_enabled(group));
        floor_ = build_map_floor(world.triangles(), world);
        built_ = true;
    }
    if (floor_.pixels.empty()) return;
    int bound = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    if (!texture_) glGenTextures(1, &texture_);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, floor_.width, floor_.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, floor_.pixels.data());
    // Keep the banks visible when the whole floor occupies a few hundred
    // pixels. Sample the smaller levels as the view zooms out.
    using GenerateMipmap = void(APIENTRY*)(GLenum);
    const auto generate = reinterpret_cast<GenerateMipmap>(SDL_GL_GetProcAddress("glGenerateMipmap"));
    if (generate) generate(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, generate ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, unsigned(bound));
}

void GlobalMap::draw(engine::Engine& engine, int own_slot, std::span<const online::RemoteSample> remote,
                     const MapOptions& options, const Viewport& viewport, int window_height, const std::optional<HudPart>& results,
                     HudPlacement placement) {
    hide();
    if (!options.enabled || viewport.width <= 0 || viewport.height <= 0 || !engine.presenting() || engine.loading()) return;
    // Viewport is bottom-up in framebuffer pixels. ImGui is top-down in
    // logical points. Use the actual 3D viewport, including letterboxing.
    const auto dpi = ImGui::GetIO().DisplayFramebufferScale;
    if (dpi.x <= 0 || dpi.y <= 0) return;
    const auto placed = map_placement(engine, own_slot, remote, options, float(viewport.width) / dpi.x, float(viewport.height) / dpi.y,
                                      reader_, markers_, [&]() -> const MapFloor* {
                                          upload(engine);
                                          return built_ && texture_ && !floor_.pixels.empty() ? &floor_ : nullptr;
                                      }, results, placement);
    if (!placed) return;
    auto v = *placed;
    v.left += float(viewport.x) / dpi.x;
    v.top += float(window_height - viewport.y - viewport.height) / dpi.y;
    if (v.side < 16) return;
    auto& draw = *ImGui::GetBackgroundDrawList();
    const float s = std::clamp(std::min(v.side / 200.f, float(viewport.height) / (720.f * dpi.y)), 0.65f, 3.0f);
    const ImVec2 tl{v.left, v.top}, br{v.left + v.side, v.top + v.side};
    below_ = br.y / ImGui::GetIO().DisplaySize.y;
    box_ = {tl.x - 2, tl.y - 2, br.x + 2, br.y + 2};
    const int first = draw.VtxBuffer.Size;
    const int alpha = 255 * options.opacity / 100;
    draw.AddRectFilled({tl.x - 2, tl.y - 2}, {br.x + 2, br.y + 2}, IM_COL32(1, 8, 19, alpha / 2), 3 * s);
    draw.AddRectFilledMultiColor(tl, br, IM_COL32(10, 23, 44, alpha), IM_COL32(16, 31, 57, alpha),
                                IM_COL32(6, 15, 33, alpha), IM_COL32(9, 21, 39, alpha));
    draw.PushClipRect(tl, br, true);
    const float left = v.screen_x(floor_.x), top = v.screen_y(floor_.z);
    const float ratio = v.scale / floor_.density;
    draw.AddImage(ImTextureID(std::uintptr_t(texture_)), {left, top}, {left + floor_.width * ratio, top + floor_.height * ratio},
                  {0, 0}, {1, 1}, IM_COL32(255, 255, 255, alpha));
    for (const auto& m : markers_) {
        if (!shown(options, m.kind)) continue;
        const float x = v.screen_x(m.x), y = v.screen_y(m.z);
        if (x >= tl.x && x <= br.x && y >= tl.y && y <= br.y) symbol(draw, m, x, y, s);
    }
    draw.PopClipRect();
    draw.AddRect(tl, br, IM_COL32(90, 167, 213, 190), 2 * s, 0, s);
    for (float dx : {-1.f, 1.f})
        for (float dy : {-1.f, 1.f}) {
            const ImVec2 corner{dx > 0 ? tl.x : br.x, dy > 0 ? tl.y : br.y};
            draw.AddLine(corner, {corner.x + dx * 11 * s, corner.y}, IM_COL32(112, 235, 255, 255), 2 * s);
            draw.AddLine(corner, {corner.x, corner.y + dy * 11 * s}, IM_COL32(112, 235, 255, 255), 2 * s);
        }
    // The normal map opacity affects only its floor. Layout opacity includes
    // the frame and markers, without changing their individual fades.
    if (placement.opacity < 100) {
        for (int i = first; i < draw.VtxBuffer.Size; ++i) {
            auto& colour = draw.VtxBuffer[i].col;
            const auto a = ((colour >> IM_COL32_A_SHIFT) & 255u) * unsigned(placement.opacity) / 100;
            colour = (colour & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
        }
    }
}

} // namespace dw4::game
