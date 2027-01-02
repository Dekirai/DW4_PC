#include "carry_pose.hpp"

#include "dw4/engine/extra_forms.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace dw4::game::carry {
namespace {
using namespace engine;

int find(const Skeleton& s, std::string_view name) {
    const auto at = std::find(s.names.begin(), s.names.end(), name);
    return at == s.names.end() ? -1 : int(at - s.names.begin());
}

struct Arm {
    int shoulder{}, hand{};
    Mat4 change;
};

// The native clip already includes the weapon stance and the current arm
// swing. Rotate the whole arm about its shoulder in the plane of the grip
// and the shoulder line. The angle goes to zero when they are parallel.
bool fit_arm(const ActorPose& pose, Arm& arm, int other, float radians) {
    const auto position = [&](int i) { return transform_point({}, pose.bone_world[std::size_t(i)]); };
    const auto pivot = position(arm.shoulder);
    const auto aim = position(arm.hand) - pivot, out = pivot - position(other);
    if (!(length(aim) > 0.001f && length(out) > 0.001f)) return false;
    const auto axis = cross(normalize(aim), normalize(out));
    const auto half = radians * 0.5f * length(axis);
    if (!std::isfinite(half)) return false;
    const auto q = normalize(axis) * std::sin(half);
    arm.change = translation(-pivot.x, -pivot.y, -pivot.z) * quaternion_matrix(q.x, q.y, q.z, std::cos(half)) *
                 translation(pivot.x, pivot.y, pivot.z);
    return true;
}

struct Picture {
    std::array<Arm, 2> arms;
    ActorPose adjusted;
    std::vector<Mat4> original, modified;
    struct Edit {
        DrawItem* item{};
        std::shared_ptr<const std::vector<Mat4>> palette;
        Mat4 model;
    };
    std::vector<Edit> edits;

    bool prepare(const ActorPose& pose, Style style, float angle) {
        if (!pose.skeleton || pose.bind_pose) return false;
        const auto& s = *pose.skeleton;
        const auto n = s.names.size();
        if (!s.valid || n != s.parent.size() || n != pose.bone_world.size() || s.joint_bone.size() != s.inverse_joint.size()) return false;
        arms[0] = {find(s, "RArm01"), find(s, "RArm04"), {}};
        arms[1] = {find(s, "LArm01"), find(s, "LArm04"), {}};
        for (const auto& arm : arms)
            if (arm.shoulder < 0 || arm.hand < 0) return false;
        const float amount = style == Style::close ? -angle : angle;
        if (!fit_arm(pose, arms[0], arms[1].shoulder, amount) || !fit_arm(pose, arms[1], arms[0].shoulder, amount)) return false;
        adjusted = pose;
        std::vector<int> side(n, -1);
        for (std::size_t i = 0; i < n; ++i) {
            const int parent = s.parent[i];
            if (parent >= int(i)) return false;
            if (parent >= 0) side[i] = side[std::size_t(parent)];
            for (int j = 0; j < 2; ++j)
                if (int(i) == arms[j].shoulder) side[i] = j;
            if (side[i] >= 0) adjusted.bone_world[i] = pose.bone_world[i] * arms[side[i]].change;
        }
        if (side[arms[0].hand] != 0 || side[arms[1].hand] != 1) return false;
        for (std::size_t j = 0; j < s.joint_bone.size(); ++j) {
            const auto bone = std::size_t(s.joint_bone[j]);
            if (bone >= n) return false;
            original.push_back(s.inverse_joint[j] * pose.bone_world[bone]);
            // Some rigs share an identical skin matrix between wrist and
            // hand. Apply one rotation to the already composed matrix so
            // rounding cannot falsely turn that pair into an ambiguity.
            modified.push_back(side[bone] < 0 ? original.back() : original.back() * arms[side[bone]].change);
        }
        return true;
    }

    // A draw has its own subset and order of skin matrices. Match each one
    // to the current native traversal exactly. Another pose (e.g. a gesture)
    // or an ambiguous joint cancels the entire change, including weapons.
    bool skin(DrawItem& draw) {
        auto updated = std::make_shared<std::vector<Mat4>>(*draw.palette);
        for (auto& m : *updated) {
            const Mat4* replacement = nullptr;
            for (std::size_t j = 0; j < original.size(); ++j) {
                if (original[j].m != m.m) continue;
                if (replacement && replacement->m != modified[j].m) return false;
                replacement = &modified[j];
            }
            if (replacement) m = *replacement;
            else if (m.m != Mat4{}.m) return false;
        }
        edits.push_back({&draw, updated, draw.model});
        return true;
    }

    bool stage(std::span<DrawItem> draws, const Node* actor, bool shadow) {
        const auto own = [&](const DrawItem& d) {
            return d.owner == actor || (shadow && d.owner && d.owner->copy_source == actor);
        };
        const Mat4* model = nullptr;
        bool hand{};
        for (auto& draw : draws) {
            if (!own(draw)) continue;
            if (draw.attachment) { hand = true; continue; }
            if (!draw.palette) continue;
            if (model && model->m != draw.model.m) return false;
            model = &draw.model;
            if (!skin(draw)) return false;
        }
        if (!model) return shadow && !hand;
        if (!hand) return true;
        Mat4 inverse;
        if (!invert(*model, inverse)) return false;
        for (auto& draw : draws) {
            if (!own(draw) || !draw.attachment) continue;
            for (const auto& arm : arms) {
                if (draw.attachment->bone_index != arm.hand) continue;
                const auto moved = draw.model * inverse * arm.change * *model;
                edits.push_back({&draw, draw.palette, moved});
            }
        }
        return true;
    }
};

} // namespace

Style select(const Choice& choice, std::string_view sequence, std::string_view clip) {
    constexpr std::string_view weapons = "DAGS";
    const auto family = [&](std::size_t i) { return weapons.find(clip[i]) != std::string_view::npos; };
    if (sequence == "SQ_WAIT" && clip.size() == 5 && clip.starts_with("wait") && family(4)) return choice.idle;
    if (sequence == "SQ_WALK" && clip.size() == 4 && clip.starts_with("run") && family(3)) return choice.run;
    if (sequence == "SQ_ENJOY" && clip.size() == 7 && clip.starts_with("dcng") && family(4) &&
        (clip.ends_with("01") || clip.ends_with("02"))) return choice.victory;
    return Style::original;
}

bool visitor(const ActorPose& original, std::string_view clip, const Choice& choice, ActorPose& adjusted) {
    const bool run = clip.starts_with("run");
    const auto style = select(choice, run ? "SQ_WALK" : clip.starts_with("wait") ? "SQ_WAIT" : "SQ_ENJOY", clip);
    if (style != Style::close && style != Style::open) return false;
    Picture result;
    if (!result.prepare(original, style, run ? .12f : .17f)) return false;
    adjusted = std::move(result.adjusted);
    return true;
}

std::optional<int> form(engine::Engine& e, int slot) {
    if (slot < 0 || slot >= 4 || !e.stage_active() || e.loading() || e.lan_session() || e.replay()) return {};
    const auto* sys = e.get<engine::GameSystem>();
    if (!sys) return {};
    const auto& player = sys->players[std::size_t(slot)];
    const int species = player.stats.species;
    if (!player.joined || !player.stats.ready || species < 0 || species >= engine::extra_forms::first) return {};
    return species;
}

bool apply(engine::Engine& e, std::span<engine::DrawItem> draws, engine::ShadowFrame& shadow, int slot,
           const Choice& choice, engine::ActorPose* preview) {
    if (choice.idle == Style::original && choice.run == Style::original && choice.victory == Style::original) return false;
    if (!form(e, slot)) return false;
    const auto* models = e.get<engine::ModelCtrlManager>();
    const auto* actions = e.get<engine::ActionManager>();
    const auto* player = models ? models->player(slot) : nullptr;
    if (!actions || !player || !player->generated || !player->node || player->frozen) return false;
    if (player->seq_name != "SQ_ENJOY" && (!player->control_enabled || !player->on_ground || e.demo().running())) return false;
    const auto* action = actions->find(player->info_name, slot);
    if (!action || action->motion.has_previous()) return false;
    const auto style = select(choice, player->seq_name, action->motion.clip);
    if (style != Style::close && style != Style::open) return false;
    Picture result;
    const float angle = player->seq_name == "SQ_WALK" ? 0.12f : 0.17f;
    if (!result.prepare(action->traversed, style, angle) || !result.stage(draws, player->node, false) ||
        !result.stage(shadow.casters, player->node, true)) return false;
    for (auto& edit : result.edits) {
        edit.item->palette = std::move(edit.palette);
        edit.item->model = edit.model;
    }
    if (preview) *preview = std::move(result.adjusted);
    return true;
}

} // namespace dw4::game::carry
