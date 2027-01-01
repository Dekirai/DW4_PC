#include "hud_display.hpp"

#include "dw4/engine/battle_variant.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <unordered_map>

namespace dw4::game {
namespace {
using engine::Node;
using engine::DrawItem;

void fade(DrawItem& item, int opacity) {
    if (opacity >= 100) return;
    auto& s = item.state;
    auto colour = s.modulate.value_or(engine::Vec4f{1, 1, 1, 1});
    const float k = float(opacity) * 0.01f;
    if (!s.blend_enabled) {
        s.blend_enabled = true;
        s.blend_src = 4;
        s.blend_dst = 5;
    }
    // A ONE source (additive glow) ignores source alpha.
    if (s.blend_src == 1) {
        colour.x *= k;
        colour.y *= k;
        colour.z *= k;
    } else {
        colour.w *= k;
        s.alpha_ref *= k;
    }
    s.modulate = colour;
}

bool panel_model(std::string_view name, int slot) {
    return slot >= 0 && slot < 4 && (name.starts_with("i_stpnl") || name == "i_wzslbase00" ||
                                     name == "i_wzslcursel" || name == "i_questnm0");
}

// The panel models have an owner, while the separately laid out quick
// menu rows originate in TextCtlManager (see online_cameras.cpp).
void line_nodes(std::unordered_map<const Node*, int>& nodes, int slot, const Node* root, int depth = 0) {
    if (!root || depth > 64 || !nodes.emplace(root, slot).second) return;
    for (const auto* n : root->children) line_nodes(nodes, slot, n, depth + 1);
}

bool white_overlay(const DrawItem& item) {
    const auto& s = item.state;
    if (!s.projection || (*s.projection)(2, 3) != 0 || !s.view || s.viewport || !s.blend_enabled ||
        s.texture_enabled || !item.geometry || item.geometry->positions.size() > 8) return false;
    const auto matrix = item.model * *s.view * *s.projection;
    float left = 1, right = -1, bottom = 1, top = -1;
    for (const auto& p : item.geometry->positions) {
        const auto v = engine::transform_point(p, matrix);
        left = std::min(v.x, left);
        right = std::max(v.x, right);
        top = std::max(v.y, top);
        bottom = std::min(v.y, bottom);
    }
    return left <= -0.99f && right >= 0.99f && bottom <= -0.99f && top >= 0.99f;
}
} // namespace

// The black gradient and the purple line are one common 744-unit panel.
// Other models (including equipped weapons) use this same node name.
bool status_backdrop(const DrawItem& item) {
    if (!item.node || item.node->name != "polySurfaceShape1" || !item.geometry ||
        !item.state.texture || !item.state.texture->image || item.state.texture->image.str(22) != "base.png") return false;
    const auto& points = item.geometry->positions;
    const auto [left, right] = std::minmax_element(points.begin(), points.end(),
        [](const auto& a, const auto& b) { return a.x < b.x; });
    return left != points.end() && right->x - left->x >= 640;
}

std::optional<StatusLayout> adjust_picture(const engine::Engine& engine, LocalSlots slots, HudPlacement placement,
                                          Visibility visibility, std::vector<DrawItem>& items, int side, bool split) {
    std::erase_if(items, status_backdrop);
    const auto* models = engine.get<engine::ModelCtrlManager>();
    if (!models) return {};
    const bool status = split || placement != HudPlacement{};
    const bool effects = visibility.own < 100 || visibility.team < 100;
    if (!status && !effects && !visibility.reduce_flashes) return {};
    std::unordered_map<const Node*, int> panels, lines;
    std::unordered_map<const Node*, int> levels;
    int first = 4, last = -1;
    for (const auto& ram : models->rams()) {
        if (!ram->generated || !ram->node) continue;
        if (status && panel_model(ram->info_name, ram->index)) {
            panels.emplace(ram->node, ram->index);
            // The common strip and the keeper signs can be generated even
            // for empty slots. Only count real HP panels towards the width.
            if (ram->info_name == "i_stpnl01") {
                first = std::min(first, int(ram->index));
                last = std::max(last, int(ram->index));
            }
        }
        if (!effects || (ram->category != "EFFECT" && ram->category != "PBULLET")) continue;
        // A chain of effects keeps the original shooter's name and slot.
        // Never dim enemy attacks, unclaimed effects or the stage itself.
        const bool owned = !ram->owner_name.empty();
        const auto& name = owned ? ram->owner_name : ram->attach_name;
        const int slot = owned ? ram->owner_index : ram->attach_index;
        if (slot < 0 || slot >= 4) continue;
        if (const auto* player = models->player(slot); player && player->info_name == name) {
            const int amount = slots(slot) ? visibility.own : visibility.team;
            if (amount < 100) levels[ram->node] = amount;
        }
    }
    std::optional<StatusLayout> layout;
    std::array<engine::Mat4, 2> change{};
    if (first <= last) {
        // Translate between top-left pixels and the centred, Y-up 2D layer.
        const auto transform = [](const StatusLayout& p) {
            return engine::scaling(p.scale, p.scale, 1) *
                   engine::translation(p.dx + 320 * (p.scale - 1), -p.dy - 240 * (p.scale - 1), 0);
        };
        layout = split ? place_split_status(placement, first, false, side) : place_status(placement, first, last, side);
        change[0] = transform(*layout);
        if (split) {
            const auto right = place_split_status(placement, last, true, side);
            change[1] = transform(right);
            layout->width = right.left + right.width - layout->left;
        }
        if (const auto* text = engine.get<engine::TextCtlManager>()) {
            static constexpr const char* names[]{"font00", "font01", "font02", "font03", "font04", "font05", "font06", "font07",
                                                 "font08", "font09", "font10", "font11", "font12", "font13", "font14", "font15"};
            for (int i = first; i <= last; ++i) {
                line_nodes(lines, i, text->line_node("WZMPFONT", names[i]));
                for (int j = 0; j < 4; ++j)
                    for (const auto* kind : {"WZSELFONT", "WZXFONT"}) line_nodes(lines, i, text->line_node(kind, names[i * 4 + j]));
            }
        }
        if (const auto* numbers = engine.get<engine::NumberCtrlManager>())
            for (int i = first; i <= last; ++i)
                for (const auto* key : {"hpnm", "mpnm", "lvnm", "questnm0"})
                    if (const auto* node = numbers->geometry_node(key, i)) lines.emplace(node, i);
    }
    for (auto& item : items) {
        int slot = -1;
        if (layout) {
            if (const auto line = lines.find(item.node); line != lines.end()) slot = line->second;
            else if (const auto panel = panels.find(item.owner); panel != panels.end()) slot = panel->second;
        }
        if (slot >= 0) {
            item.model = item.model * change[split && slot == last ? 1 : 0];
            // The renderer normally clips flat items to 4:3. Extend just
            // this layer's viewport, preserving its original pixel aspect.
            if ((split || placement.x >= 0) && side > 0 && !item.state.viewport && item.state.projection) {
                item.state.viewport = std::array<std::int32_t, 4>{-side, 0, 640 + 2 * side, 480};
                const float k = 320.0f / (320.0f + float(side));
                for (int r = 0; r < 4; ++r) (*item.state.projection)(r, 0) *= k;
            }
            fade(item, placement.opacity);
        }
        if (auto found = levels.find(item.owner); found != levels.end()) fade(item, found->second);
        if (visibility.reduce_flashes) {
            auto& s = item.state;
            // ACTION2 FLASHSET overrides texture and lighting for four
            // frames. Lower RGB, preserving silhouettes and fade timing.
            if ((s.texture_forced && !s.texture_enabled && s.lighting_forced && !s.lighting) || white_overlay(item)) {
                auto colour = s.modulate.value_or(engine::Vec4f{1, 1, 1, 1});
                colour.x *= 0.40f;
                colour.y *= 0.40f;
                colour.z *= 0.40f;
                s.modulate = colour;
            }
        }
    }
    return layout;
}

std::array<AttackHint, 4> attack_hints(const engine::Engine& engine, LocalSlots slots) {
    std::array<AttackHint, 4> out{};
    const auto* models = engine.get<engine::ModelCtrlManager>();
    const auto* db = engine.get<engine::DatabaseManager>();
    if (!models) return out;
    for (int i = 0; i < 4; ++i) {
        if (!slots(i)) continue;
        const auto* player = models->player(i);
        if (!player || !player->node || !player->generated || player->hp <= 0) continue;
        const auto p = engine::transform_point({}, player->node->matrix);
        auto& next = out[std::size_t(i)];
        for (const auto& burst : models->bursts()) next.consider(Danger::explosion, engine::battle::danger(burst, p.x, p.y, p.z));
        for (const auto& ram : models->rams()) {
            if (!ram->generated || !ram->node || ram->is_player || (ram->category == "ENEMY" && ram->hp <= 0)) continue;
            const auto& m = ram->node->matrix;
            const auto& state = ram->battle;
            const auto area = state.pattern == 1 ? Danger::ring : state.pattern == 2 ? Danger::cross : Danger::area;
            next.consider(area, engine::battle::danger(state, p.x - m(3, 0), p.y - m(3, 1), p.z - m(3, 2)));
            // The authored attack volumes already queued in the simulation.
            // No call to combat's status rolls or to the random generator.
            for (const auto& box : ram->hitboxes) {
                const int group = box.kind / 10000;
                const float due = box.delay - box.elapsed;
                if ((group != 7 && group != 8) || !(due > 0 && due <= 36) || box.elapsed >= box.end) continue;
                const auto centre = engine::transform_point(box.offset, m);
                if (std::abs(p.x - centre.x) > box.size.x * 0.5f + 4 || std::abs(p.z - centre.z) > box.size.z * 0.5f + 4 ||
                    p.y + 18 < centre.y - box.size.y * 0.5f || p.y - 1 > centre.y + box.size.y * 0.5f) continue;
                const bool poison = db && db->text("eneatk", box.kind % 10000, "KOUKA") == "doku";
                const bool large = std::max(box.size.x, box.size.z) >= 24;
                next.consider(poison ? Danger::poison : large ? Danger::area : Danger::strike, int(std::ceil(due)));
            }
        }
    }
    return out;
}

} // namespace dw4::game
