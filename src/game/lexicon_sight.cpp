#include "lexicon_sight.hpp"

#include "lexicon_data.hpp"
#include "map_markers.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <cmath>

namespace dw4::game {
namespace {

constexpr int kLookSteps = 60; // a second

using Model = engine::ModelCtrlManager::ModelRam;

// As the minimap's dots: alive and shown (a RAM is used again and again
// without a stage load, so its HP and sequence say it, not its name).
bool stands(const Model& model, const engine::ActionManager* actions) {
    if (!model.generated || !model.node || model.category != "ENEMY" || model.staff_spawned ||
        model.battle.has(engine::battle::echo) || model.hp <= 0) return false;
    for (const char* gone : {"SQ_DEAD", "SQ_DDMG", "SQ_HIDE", "SQ_SILENT", "SQ_ERAS", "SQ_ERAS2"})
        if (model.seq_name == gone) return false;
    return !actions || actions->drawn(model.node);
}

// Whether the point lies in the picture, `widen` as the renderer stretches it (Engine::picture_widen).
bool in_picture(const engine::Mat4& view_projection, float widen, float x, float y, float z) {
    const auto row = [&](int j) {
        return x * view_projection(0, j) + y * view_projection(1, j) + z * view_projection(2, j) + view_projection(3, j);
    };
    const float w = row(3);
    return w > 1e-4f && std::abs(row(0) * widen) <= w && std::abs(row(1)) <= w && row(2) <= w;
}

// Its feet, or the middle of one of its body boxes (Apokarimon's hang 50
// above its feet; the root matrix moves a box as in ModelCtrlManager's hits).
bool shown_in(const Model& model, const engine::Mat4& view_projection, float widen) {
    const auto& m = model.node->matrix;
    if (in_picture(view_projection, widen, m(3, 0), m(3, 1), m(3, 2))) return true;
    if (!model.hit) return false;
    return std::any_of(model.hit->boxes.begin(), model.hit->boxes.end(), [&](const auto& box) {
        const auto& [lo, hi] = box;
        const float x = (lo.x + hi.x) * 0.5f, y = (lo.y + hi.y) * 0.5f, z = (lo.z + hi.z) * 0.5f;
        const auto world = [&](int j) { return x * m(0, j) + y * m(1, j) + z * m(2, j) + m(3, j); };
        return in_picture(view_projection, widen, world(0), world(1), world(2));
    });
}

} // namespace

std::vector<int> LexiconSight::look(engine::Engine& engine, const LocalSlots& slots, bool live, std::uint64_t visit) {
    std::vector<int> seen;
    if (visit != visit_) {
        visit_ = visit;
        steps_ = 0;
    }
    if (!live || ++steps_ < kLookSteps) return seen;
    steps_ = 0;
    const auto* sys = engine.get<engine::GameSystem>();
    const auto* models = engine.get<engine::ModelCtrlManager>();
    auto* cameras = engine.get<engine::CameraManager>();
    if (!sys || !models || !cameras || map_scene(engine)) return seen;
    bool here = false;
    for (int slot = 0; slot < 4; ++slot) here |= slots(slot) && sys->players[std::size_t(slot)].joined;
    if (!here) return seen;
    engine::FrameCamera camera;
    cameras->frame_camera(engine, camera, engine.picture_slot());
    const engine::Mat4 view_projection = camera.view * camera.projection;
    const auto* actions = engine.get<engine::ActionManager>();
    for (const auto& model : models->rams()) {
        if (!stands(*model, actions)) continue;
        const auto* kind = lexicon_kind_of_model(model->info_name);
        if (!kind || std::find(seen.begin(), seen.end(), kind->id) != seen.end()) continue;
        if (shown_in(*model, view_projection, engine.picture_widen())) seen.push_back(kind->id);
    }
    return seen;
}

} // namespace dw4::game
