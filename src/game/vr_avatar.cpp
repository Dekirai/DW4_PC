#include "vr_avatar.hpp"

#include "ghost_figures.hpp"
#include "hud_insert.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <cstdint>
#include <span>
#include <utility>

namespace dw4::game {
namespace {
using namespace engine;

// Small, self-contained gauntlets keep both hands visible with a single
// weapon or no weapon. Dimensions are in metres in the controller's aim
// frame. The cuff and fingers are separate bevelled plates.
GeometryData gauntlet(float inside) {
    GeometryData mesh;
    const auto plate = [&](Vec3f center, Vec3f radius, std::uint32_t color) {
        const auto start = std::uint32_t(mesh.positions.size());
        for (int ring = 0; ring < 4; ++ring) {
            const float size = ring == 0 || ring == 3 ? .78f : 1.f;
            const float z = std::array{-1.f, -.7f, .7f, 1.f}[ring];
            for (std::uint32_t i = 0; i < 8; ++i) {
                const float a = (float(i) + .5f) * std::numbers::pi_v<float> / 4.f;
                const float x = std::cos(a), y = std::sin(a);
                mesh.positions.push_back(center + Vec3f{x * size * radius.x, y * size * radius.y, z * radius.z});
                const float light = .74f + y * .21f + z * .05f;
                std::uint32_t shaded = 0xff000000u;
                for (int c : {0, 8, 16}) shaded |= std::uint32_t(float((color >> c) & 255) * light) << c;
                mesh.colors.push_back(shaded);
                if (ring == 3) continue;
                const auto p = start + std::uint32_t(ring * 8) + i, q = i == 7 ? p - 7 : p + 1;
                mesh.indices.insert(mesh.indices.end(), {p, q, p + 8, p + 8, q, q + 8});
            }
        }
        for (std::uint32_t i = 1; i < 7; ++i) {
            mesh.indices.insert(mesh.indices.end(), {start, start + i + 1, start + i,
                                                     start + 24, start + i + 24, start + i + 25});
        }
    };
    plate({0, 0, .012f}, {.055f, .064f, .056f}, 0x49332b);
    for (int i = 0; i < 4; ++i)
        plate({0, .039f - .026f * i, -.028f}, {.053f, .013f, .026f}, 0x835b40);
    plate({inside * .041f, .024f, -.009f}, {.020f, .023f, .042f}, 0x936a48);
    plate({0, -.006f, .082f}, {.057f, .056f, .045f}, 0x996c49);
    plate({0, -.006f, .076f}, {.059f, .058f, .005f}, 0xf6de46);
    mesh.bounds_min = {-.065f, -.065f, -.055f};
    mesh.bounds_max = {.065f, .065f, .128f};
    mesh.valid = true;
    return mesh;
}

void place_weapon(std::span<DrawItem> pieces, const Mat4& palm, float units, int skill) {
    // Measure the whole hand in its original joint space. Retain the
    // transforms between the moving parts of a multi-mesh weapon.
    float low = 0, high = 0, tip = 0;
    for (const auto& item : pieces) {
        if (!item.geometry) continue;
        const auto lo = item.geometry->bounds_min, hi = item.geometry->bounds_max;
        for (float x : {lo.x, hi.x})
            for (float y : {lo.y, hi.y})
                for (float z : {lo.z, hi.z}) {
                    const auto p = transform_point({x, y, z}, item.model);
                    low = std::min(low, p.x);
                    high = std::max(high, p.x);
                    tip = std::max(tip, p.z);
                }
    }
    const float reach = skill == 4 || skill == 5 ? std::max(high, -low) : tip;
    const auto pose = vr_weapon_pose(palm, units, skill, high > -low, reach);
    for (auto& item : pieces) item.model = item.model * pose;
}
} // namespace

void VrAvatar::prepare(engine::Engine& game, int slot, const engine::PictureOverrides& picture,
                       const std::array<VrHand, 2>& hands, float units) {
    clear();
    if (!picture.camera || slot < 0 || slot >= 4) return;
    const auto* sys = game.get<engine::GameSystem>();
    const auto* weapons = game.get<engine::WeaponManager>();
    if (!sys || !sys->players[slot].joined || (!hands[0].tracked && !hands[1].tracked)) return;
    const int skill = sys->players[slot].stats.weapon_skill_no;
    std::vector<const engine::Node*> parts;
    if (weapons) weapons->picture_parts(slot, parts);
    // The local body (and its bone selectors) are hidden in the eye pass.
    // Visit only the hand roots below those selectors, once per present.
    // Peek so no animation clocks or game transforms are written.
    engine::TraversalContext context;
    context.simulate = false;
    context.cache = &game.scenes();
    context.time = game.time();
    context.camera = *picture.camera;
    context.output = &held_;
    context.picture_hidden = &picture.hidden;
    static const std::array gloves{gauntlet(1), gauntlet(-1)};
    for (std::size_t hand = 0; hand < hands.size(); ++hand) {
        const bool left = hand == 0;
        const auto palm = vr_palm(hands[hand].pose, units, left);
        if (!vr_hand_visible(hands[hand], palm, context.camera.view, units)) continue;
        auto& glove = held_.emplace_back();
        glove.geometry = &gloves[hand];
        glove.model = engine::scaling(units, units, units) * palm;
        glove.state.lighting = glove.state.texture_enabled = false;
        const auto start = held_.size();
        for (const auto* part : parts) {
            if (part->name != (left ? "LArm04" : "RArm04") || part->hidden ||
                std::find(picture.hidden.begin(), picture.hidden.end(), part) != picture.hidden.end()) continue;
            for (auto* child : part->children) engine::traverse(child, context);
        }
        if (held_.size() > start) place_weapon(std::span(held_).subspan(start), palm, units, skill);
    }
}

void VrAvatar::collect(const std::vector<engine::DrawItem>& items, std::vector<HudInsert>& inserts) {
    if (held_.empty()) return;
    for (auto& draw : held_) draw.owner = glove_owner();
    // Same root lights and depth order as the other world models. Insert
    // after motion interpolation so the hands never lag the tracked head.
    for (const auto& item : items) {
        const auto& s = item.state;
        if (s.blend_enabled || s.projection || s.viewport || s.view || !s.lighting || s.lights.empty()) continue;
        for (auto& draw : held_)
            if (draw.state.lighting && draw.state.lights.empty()) draw.state.lights = s.lights;
        break;
    }
    // Share the HUD's one list copy. Absolute insert positions keep world
    // depth and lighting. If both go in the same gap, solid parts go first.
    const auto at = ghost_insert_points(items);
    if (at.opaque == at.blended)
        std::stable_partition(held_.begin(), held_.end(), [](const auto& item) { return !item.state.blend_enabled; });
    for (auto& draw : held_) {
        const auto index = draw.state.blend_enabled ? at.blended : at.opaque;
        inserts.push_back({nullptr, std::move(draw), std::ptrdiff_t(index)});
    }
    held_.clear();
}

} // namespace dw4::game
