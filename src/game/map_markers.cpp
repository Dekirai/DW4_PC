#include "map_markers.hpp"

#include "online/presence.hpp"
#include "presence_data.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/randomizer.hpp"
#include "dw4/engine/scene_graph.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>
#include <set>
#include <string_view>

namespace dw4::game {
namespace {

bool finite(float x, float z) { return std::isfinite(x) && std::isfinite(z); }

using Model = engine::ModelCtrlManager::ModelRam;

MapMarker place(MapKind kind, const Model& model, int slot = -1) {
    const auto& m = model.node->matrix;
    // Same forward row and angle as the online presence sender.
    const float yaw = finite(m(2, 0), m(2, 2)) ? std::atan2(m(2, 0), m(2, 2)) : 0.0f;
    return {kind, m(3, 0), m(3, 2), yaw, slot};
}

// Model classes follow the DW4 Live Map snapshot. Use the live drop table,
// HP and sequence each picture: a RAM can be recycled without a stage load.
std::optional<MapKind> model_kind(const Model& model, std::string_view stage,
                                  const std::map<std::string, MapKind, std::less<>>& scripted) {
    const std::string_view name = model.info_name;
    if (name.find('@') != name.npos || name.starts_with("i_") || name.starts_with("j_") || name.starts_with("x_") ||
        name.starts_with("p_") || model.category == "EFFECT" || model.category == "PBULLET" || model.category == "EBULLET" ||
        model.category == "PLAYER" || model.seq_name == "SQ_HIDE" || model.seq_name == "SQ_SILENT" ||
        model.seq_name == "SQ_ERAS" || model.seq_name == "SQ_ERAS2") return {};
    if (model.category == "ITEM") {
        if (model.item_table >= 0) return MapKind::Item;
        return {};
    }
    if (name == "g_000bcaps") return MapKind::Item;
    // The boss' attacks and scenery can share its f_ prefix, e.g. Daemon's
    // f_devl31 orbs are MODELCTRL. Only its ENEMY models are combatants.
    if (model.category == "ENEMY") {
        if (model.hp <= 0 || model.seq_name == "SQ_DEAD" || model.seq_name == "SQ_DDMG") return {};
        if (engine::randomizer::boss_family(name)) return MapKind::Boss;
        if (const auto it = scripted.find(name); it != scripted.end() && it->second == MapKind::Boss) return MapKind::Boss;
        return MapKind::Enemy;
    }
    if (name.starts_with("n_")) {
        if (name.ends_with("ic")) return {}; // the NPC's icon
        // The save Digi-Elf (campaign.cpp, kSaveErrand). A dungeon recorder
        // gives the original floor map, not a trip to the save room.
        if (stage == "stagml12" && name == "n_digilfm" && model.index == 0) return MapKind::Save;
        if (name.starts_with("n_recorder")) return MapKind::Interactive;
        return MapKind::Npc;
    }
    if (name.starts_with("g_box")) return MapKind::Box;
    if (const auto it = scripted.find(name); it != scripted.end() && it->second != MapKind::Boss) return it->second;
    return {};
}

} // namespace

bool map_scene(engine::Engine& engine) {
    // (The camera of the picture: a defeated member's is a partner's.)
    if (const auto* cameras = engine.get<engine::CameraManager>(); cameras && cameras->demo_picture(engine.picture_slot())) return true;
    const auto* layers = engine.get<engine::LayerManager>();
    if (!layers) return false;
    // Offline and in the instance's scenes the layer switch itself, in an own
    // talk or window online this member's own filter of the picture.
    std::vector<const engine::Node*> left_out;
    engine.picture_hidden_roots(left_out);
    for (const char* name : {"WN00", "WN01"}) {
        const auto* group = layers->group(name);
        if (group && (!layers->shown(name) || std::find(left_out.begin(), left_out.end(), group) != left_out.end())) return true;
    }
    return false;
}

std::optional<HudPart> boss_bar(const engine::Engine& engine) {
    const auto* models = engine.get<engine::ModelCtrlManager>();
    if (!models) return {};
    const auto* actions = engine.get<engine::ActionManager>();
    for (const auto& model : models->rams()) {
        // (SQ_CLOSE: the bar goes, whatever is still drawn of its fade.)
        if (!model->generated || !model->node || !model->info_name.starts_with("i_bosshp") || model->seq_name.starts_with("SQ_CLOSE") ||
            (actions && !actions->drawn(model->node))) continue;
        // Its scripts place the middle, X right and Y up from the picture's
        // centre (V<0,205,0>). The bar with its lines is 460 x 10 there.
        const float x = 320.0f + model->node->matrix(3, 0), y = 240.0f - model->node->matrix(3, 1);
        if (finite(x, y)) return HudPart{x - 231.0f, y - 6.0f, x + 231.0f, y + 6.0f};
    }
    return {};
}

// Like the Live Map exporter, recognize both floor triggers and hit scripts
// that change stage. This identifies the door, not whether a story flag
// currently lets the player through it. Never run a script to query a door.
void MapMarkers::read_stage(const engine::Engine& engine) {
    stage_ = engine.stage_name();
    serial_ = engine.stage_snapshot() ? engine.stage_snapshot()->serial : 0;
    scripted_.clear();
    exits_.clear();
    std::set<std::string, std::less<>> doors;
    engine.for_each_script([&](std::string_view file, std::string_view chunk) {
        if (!file.ends_with(".lua")) return;
        file.remove_suffix(4);
        const auto changes_stage = [&] {
            return chunk.find("funcStageChange") != chunk.npos || chunk.find("NEXTSTAGE") != chunk.npos;
        };
        if (file.starts_with("mat") && !file.starts_with("matf") && changes_stage()) doors.emplace(file);
        if (file.starts_with("hit_g_") || file.starts_with("hit_r_"))
            scripted_.try_emplace(std::string(file.substr(4)), changes_stage() ? MapKind::Exit : MapKind::Interactive);
        if (file.starts_with("ded_e_")) scripted_.try_emplace(std::string(file.substr(4)), MapKind::Boss);
    });
    if (const auto* mats = engine.get<engine::MatCtrlManager>()) {
        for (auto& mat : mats->mat_boxes()) {
            for (char& ch : mat.name) ch = char(std::tolower(static_cast<unsigned char>(ch)));
            if (!mat.name.starts_with("mat")) mat.name.insert(0, "mat");
            if (!doors.contains(mat.name)) continue;
            const float x = (mat.min.x + mat.max.x) * 0.5f, z = (mat.min.z + mat.max.z) * 0.5f;
            if (finite(x, z)) exits_.push_back({MapKind::Exit, x, z});
        }
    }
}

std::optional<MapPlace> MapMarkers::collect(const engine::Engine& engine, int own_slot, std::span<const online::RemoteSample> remote,
                                            std::vector<MapMarker>& out) {
    out.clear();
    const auto& stage = engine.stage_name();
    if (engine.loading() || !engine.presenting() || !engine.stage_active() || engine.rebooting() || stage.empty() ||
        is_menu_stage(stage)) return {};
    const auto* sys = engine.get<engine::GameSystem>();
    const auto* models = engine.get<engine::ModelCtrlManager>();
    if (!sys || !models) return {};
    const auto player = [&](int slot) -> std::optional<MapMarker> {
        if (slot < 0 || slot >= 4 || !sys->players[std::size_t(slot)].joined) return {};
        const auto* model = models->player(slot);
        if (!model || !model->node) return {};
        auto marker = place(slot == own_slot ? MapKind::Own : MapKind::Team, *model, slot);
        if (!finite(marker.x, marker.z)) return {};
        return marker;
    };
    const auto own = player(own_slot);
    auto followed = own;
    if (!followed) {
        // Defeated (the capsule is out): online the picture shows the nearest
        // partner's camera, on one screen the others play on. With nobody
        // left the stage's game over runs.
        if (own_slot < 0 || own_slot >= 4) return {};
        const auto& self = sys->players[std::size_t(own_slot)];
        if (!self.joined || self.hp > 0) return {};
        followed = player(engine.picture_slot());
        for (int slot = 0; slot < 4 && !followed; ++slot) followed = player(slot);
        if (!followed) return {};
    }
    const auto* snapshot = engine.stage_snapshot();
    if (stage_ != stage || serial_ != (snapshot ? snapshot->serial : 0)) read_stage(engine);

    if (const auto* generators = engine.get<engine::GeneraterManager>())
        for (const auto& radar : generators->radar_waiting())
            if (finite(radar.base.x, radar.base.z)) out.push_back({MapKind::Spawner, radar.base.x, radar.base.z});
    const auto* actions = engine.get<engine::ActionManager>();
    for (const auto& model : models->rams()) {
        if (!model->generated || !model->node) continue;
        if (const auto kind = model_kind(*model, stage, scripted_)) {
            if (*kind == MapKind::Boss && actions && !actions->drawn(model->node)) continue;
            const auto marker = place(*kind, *model);
            if (finite(marker.x, marker.z)) out.push_back(marker);
        }
    }
    out.insert(out.end(), exits_.begin(), exits_.end());
    for (const auto& sample : remote) {
        if (!std::equal(stage.begin(), stage.end(), sample.stage.begin(), sample.stage.end(),
                        [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); })) continue;
        if (!finite(sample.x, sample.z) || !std::isfinite(sample.y) || !std::isfinite(sample.yaw)) continue;
        out.push_back({MapKind::Remote, sample.x, sample.z, sample.yaw});
    }
    for (int slot = 0; slot < 4; ++slot)
        if (slot != own_slot)
            if (const auto other = player(slot)) out.push_back(*other);
    if (own) out.push_back(*own);
    return MapPlace{followed->x, followed->z};
}

} // namespace dw4::game
