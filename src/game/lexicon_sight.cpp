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
    if (!model.generated || !model.node || model.category != "ENEMY" || model.staff_spawned || model.hp <= 0) return false;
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
        // (Its feet or its body: 40 is about a player's height.)
        const auto& m = model->node->matrix;
        if (in_picture(view_projection, engine.picture_widen, m(3, 0), m(3, 1), m(3, 2)) ||
            in_picture(view_projection, engine.picture_widen, m(3, 0), m(3, 1) + 40.0f, m(3, 2)))
            seen.push_back(kind->id);
    }
    return seen;
}

} // namespace dw4::game
