#include "vr_rig.hpp"

#include "vr_avatar.hpp"
#include "vr_head.hpp"

#include "dw4/engine/actor.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/extra_forms.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string_view>

namespace dw4::game {
namespace {
using namespace engine;

// Model space looks along +Z and its left is +X. The actor node already
// supplies world yaw, including for a figure walking through the lobby.
const Mat4 to_model = scaling(-1, 1, -1);

Vec3f position(const Mat4& m) { return {m(3, 0), m(3, 1), m(3, 2)}; }
Vec3f axis(const Mat4& m, int i) { return {m(i, 0), m(i, 1), m(i, 2)}; }
Mat4 shift(const Vec3f& p) { return translation(p.x, p.y, p.z); }
Mat4 about(Vec3f from, const Mat4& turn, Vec3f to) { return shift(from * -1.f) * turn * shift(to); }

bool valid(const VrPose& tracking) {
    if (!(tracking.mask & 1) || tracking.mask > 7) return false;
    for (unsigned i = 0; i < 3; ++i) {
        if (!(tracking.mask & (1u << i))) continue;
        const auto& m = tracking.pose[i];
        if (!std::all_of(m.m.begin(), m.m.end(), [](float v) { return std::isfinite(v); }) ||
            length(position(m)) > 3.2f || std::abs(dot(cross(axis(m, 0), axis(m, 1)), axis(m, 2)) - 1.f) > .01f)
            return false;
    }
    return true;
}

// Skin and socket matrices include scale, and a crossfade may temporarily
// shear one. Only the extracted rotation may affect another joint.
Mat4 frame(const Mat4& m) {
    const auto z = normalize(axis(m, 2));
    const auto y = normalize(cross(z, axis(m, 0)));
    const auto x = cross(y, z);
    if (dot(x, x) < .99f) return {};
    return {{x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, 0, 0, 0, 1}};
}

Mat4 align(const Mat4& from, const Mat4& to) {
    auto inv = frame(from);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < i; ++j) std::swap(inv(i, j), inv(j, i));
    return inv * frame(to);
}

Mat4 swing(Vec3f from, Vec3f to) {
    from = normalize(from);
    to = normalize(to);
    auto axis = cross(from, to);
    auto w = 1.f + dot(from, to);
    if (w < .00001f) {
        axis = cross(from, std::abs(from.x) < .8f ? Vec3f{1, 0, 0} : Vec3f{0, 1, 0});
        w = 0;
    }
    const float s = 1.f / std::sqrt(dot(axis, axis) + w*w);
    return quaternion_matrix(axis.x*s, axis.y*s, axis.z*s, w*s);
}

struct Torso {
    Mat4 lean, head;
    explicit Torso(const VrPose& tracking, Vec3f waist, Vec3f neck, const Mat4& current) {
        const auto hmd = to_model * tracking.pose[0] * to_model;
        // Keep the neck attached. Lean from the abdomen, with an upper
        // bound even if the wearer walks to the edge of their play area.
        auto d = position(hmd);
        // A duck bends forward instead of shortening the spine. Leave a
        // small dead zone for natural seated movement and breathing.
        d.z += std::clamp(-d.y - .04f, 0.f, .2f);
        d.y = 0;
        const auto tilt = d * (1.f / std::max(.65f, 3.f * length(d)));
        lean = about(waist, swing({0, 1, 0}, {tilt.x, 1, tilt.z}), waist);
        // Limit the relative look to 85 degrees without an Euler singularity.
        const auto q = vr_detail::rotation(hmd);
        const float w = std::max(q[3], .73727734f); // cos(85 / 2)
        const float k = w == q[3] ? 1.f : std::sqrt((1.f - w*w) / (1.f - q[3]*q[3]));
        const auto look = quaternion_matrix(q[0]*k, q[1]*k, q[2]*k, w);
        head = about(neck, align(current, look), transform_point(neck, lean));
    }
};

struct Arm {
    Mat4 upper, lower, hand;
};

// Two rigid links. Solve for the wrist with the oriented hand offset
// removed, so rotating a controller does not pull the fingers off a grip.
// Each model supplies both link lengths, including the short rookie arms.
Arm solve(const Torso& torso, const VrPose& tracking, bool left, int skill, bool positive_x,
          Vec3f shoulder, Vec3f elbow, Vec3f wrist, const Mat4& grip) {
    const auto& lean = torso.lean;
    const float a = length(elbow - shoulder), b = length(wrist - elbow);
    if (!(tracking.mask & (left ? 2 : 4)) || a < .001f || b < .001f) return {lean, lean, lean};
    const auto palm = vr_palm(tracking.pose[left ? 1 : 2], 1.f, left) * to_model;
    const auto turn = align(grip, vr_weapon_pose(palm, 1.f, skill, positive_x, 0.f));
    const auto offset = transform_point(position(grip) - wrist, turn);
    const float side = left ? 1.f : -1.f;
    // The packet measures from a neutral eye, not a shoulder. Transfer
    // human reach (about 65 cm to the grip) onto this arm's own proportions.
    // The short rookie forearms and the width of the grip already consume
    // much of the horizontal separation. Keep that separation when mapping
    // human arms onto them, or both claws converge in front of the eyes.
    const auto relative = position(palm) - position(tracking.pose[0] * to_model) - Vec3f{side*.02f, -.15f, -.09f};
    const auto target = relative * ((a + b + length(offset)) / .65f) - offset;
    const float distance = length(target);
    const auto direction = distance > .0001f ? normalize(target) : Vec3f{0, 0, 1};
    const float margin = std::min(a, b) * .015f;
    const float reach = std::clamp(distance, std::abs(a-b) + margin, a+b - margin);
    const float along = (a*a - b*b + reach*reach) / (2.f*reach);
    const float bend = std::sqrt(std::max(0.f, a*a - along*along));
    // Outward and down, with a backward bias when raising an arm.
    const Vec3f pole{side*.7f, -1.f, -.5f};
    auto normal = pole - direction * dot(direction, pole);
    if (length(normal) < .001f) normal = cross(direction, {0, 0, 1});
    const auto base = transform_point(shoulder, lean);
    const auto joint = base + direction*along + normalize(normal)*bend;
    const auto tip = base + direction*reach;
    return {about(shoulder, swing(elbow-shoulder, joint-base), base),
            about(elbow, swing(wrist-elbow, tip-joint), joint),
            about(wrist, turn, tip)};
}

int bone(const Skeleton& s, std::string_view name) {
    auto it = std::find(s.names.begin(), s.names.end(), name);
    return it == s.names.end() ? -1 : int(it - s.names.begin());
}

} // namespace

void VrHeadSkin::add(const engine::Skeleton& s, const engine::Node& actor) {
    using namespace engine;
    if (!s.valid || s.names.size() != s.parent.size()) return;
    int head = bone(s, "Head");
    if (head < 0) head = bone(s, "Head01");
    if (head < 0) return;
    // Match the inherited head motion in vr_rig_pose, including jaws,
    // ears and crests. A hand crossing the face is still a hand.
    const auto belongs_to_head = [&](int joint) {
        if (std::size_t(joint) >= s.joint_bone.size()) return false;
        int i = s.joint_bone[std::size_t(joint)];
        for (std::size_t depth = 0; std::size_t(i) < s.parent.size() && depth < s.parent.size(); ++depth) {
            if (i == head) return true;
            i = s.parent[std::size_t(i)];
        }
        return false;
    };
    const auto visit = [&](auto& self, const Node* n, const Mask* palette, int depth) -> void {
        if (!n || depth > 64 || n->kind == NodeKind::bone_select) return;
        Mask mask;
        if (n->kind == NodeKind::blend_matrix_select) {
            if (n->blend_indices.empty() || n->blend_indices.size() > mask.size()) return;
            for (std::size_t i = 0; i < n->blend_indices.size(); ++i)
                mask[i] = belongs_to_head(n->blend_indices[i]);
            palette = &mask;
        }
        if (palette && !n->geometries.empty()) meshes.emplace_back(n, *palette);
        for (auto* child : n->appearance_roots) self(self, child, palette, depth+1);
        for (auto* child : n->children) self(self, child, palette, depth+1);
    };
    visit(visit, &actor, nullptr, 0);
}

const VrHeadSkin::Mask* VrHeadSkin::find(const engine::DrawItem& item) const {
    if (!item.palette || item.palette->empty() || item.attachment) return nullptr;
    if (item.state.form_image) {
        // Same DW4FORM1 head and hair joints as vr_rig_extra.
        static const Mask extra = [] {
            Mask m;
            for (int i = 3; i <= 21; ++i) m.set(i);
            return m;
        }();
        return item.palette->size() >= 61 && item.palette->size() <= 63 ? &extra : nullptr;
    }
    for (const auto& [node, mask] : meshes)
        if (node == item.node) return &mask;
    return nullptr;
}

bool vr_rig_pose(engine::ActorPose& copy, const engine::Mat4& actor_matrix, const VrPose& tracking, int skill) {
    using namespace engine;
    if (!valid(tracking) || !copy.skeleton || !copy.skeleton->valid || copy.bind_pose) return false;
    const auto& s = *copy.skeleton;
    auto& pose = copy.bone_world;
    Mat4 inverse;
    if (pose.size() != s.names.size() || s.parent.size() != pose.size() || !invert(actor_matrix, inverse)) return false;
    int head = bone(s, "Head");
    if (head < 0) head = bone(s, "Head01");
    const int waist = bone(s, "Abdomen");
    if (head < 0 || waist < 0) return false;
    const auto model = [&](int i) { return pose[std::size_t(i)] * actor_matrix; };
    const auto at = [&](int i) { return position(model(i)); };
    const auto local = [&](const Mat4& delta) { return actor_matrix * delta * inverse; };
    const Torso torso(tracking, at(waist), at(head), model(head));
    // A branch inherits the nearest override. The weapon selectors live
    // below Arm03, so the mesh and the fingers receive the same transform.
    struct Branch { int root; Mat4 delta; };
    std::array<Branch, 8> branches{};
    int n = 0;
    branches[n++] = {waist, local(torso.lean)};
    branches[n++] = {head, local(torso.head)};
    for (const bool left : {true, false}) {
        if (!(tracking.mask & (left ? 2 : 4))) continue;
        const int shoulder = bone(s, left ? "LArm01" : "RArm01");
        const int elbow = bone(s, left ? "LArm02" : "RArm02");
        const int wrist = bone(s, left ? "LArm03" : "RArm03");
        const int grip = bone(s, left ? "LArm04" : "RArm04");
        if (shoulder < 0 || elbow < 0 || wrist < 0 || grip < 0) continue;
        const auto arm = solve(torso, tracking, left, skill, left, at(shoulder), at(elbow), at(wrist), model(grip));
        branches[n++] = {shoulder, local(arm.upper)};
        branches[n++] = {elbow, local(arm.lower)};
        branches[n++] = {wrist, local(arm.hand)};
    }
    for (std::size_t i = 0; i < pose.size(); ++i) {
        int parent = int(i);
        for (std::size_t depth = 0; std::size_t(parent) < pose.size() && depth < pose.size(); ++depth) {
            const auto found = std::find_if(branches.begin(), branches.begin()+n, [parent](const Branch& b) { return b.root == parent; });
            if (found != branches.begin()+n) {
                pose[i] = pose[i] * found->delta;
                break;
            }
            parent = s.parent[std::size_t(parent)];
        }
    }
    return true;
}

bool vr_rig_player(engine::Engine& game, int slot, const VrPose& tracking,
                   engine::PictureOverrides& picture, engine::ActorPose& storage) {
    using namespace engine;
    if (slot < 0 || slot >= 4 || picture.poses[slot] || !tracking.mask) return false;
    auto* sys = game.get<GameSystem>();
    auto* actions = game.get<ActionManager>();
    auto* models = game.get<ModelCtrlManager>();
    const auto* actor = models ? models->player(slot) : nullptr;
    if (!sys || !actions || !actor || !actor->node || actor->seq_name == "SQ_DEAD" ||
        actor->seq_name == "SQ_DDMG" || actor->seq_name == "SQ_LDMG" || actor->seq_name == "SQ_CMBK") return false;
    const auto& player = sys->players[slot];
    if (!player.joined || player.stats.species >= extra_forms::first) return false;
    const auto* action = actions->find(player.digimon, slot);
    if (!action || !action->database) return false;
    for (auto* node : action->actors) {
        if (!node) continue;
        const auto* locals = actions->peek_locals(*node, game.time(), game.picture_cache());
        if (!locals) continue;
        pose_from_locals(action->database->skeleton(), *locals, storage);
        if (!vr_rig_pose(storage, node->actor_matrix, tracking, player.stats.weapon_skill_no)) return false;
        picture.poses[slot] = &storage;
        return true;
    }
    return false;
}

void vr_rig_extra(const VrPose& tracking, const engine::Node* owner, int skill,
                  std::vector<engine::DrawItem>& items) {
    using namespace engine;
    if (!owner || !valid(tracking)) return;
    const auto body = std::find_if(items.begin(), items.end(), [&](const DrawItem& item) {
        return item.owner == owner && item.state.form_image && item.palette &&
               item.palette->size() >= 61 && item.palette->size() <= 63;
    });
    Mat4 inverse;
    if (body == items.end() || !invert(body->model, inverse)) return;
    const auto original = body->palette;
    auto result = std::make_shared<std::vector<Mat4>>(*original);
    const auto& base = *original;
    auto& out = *result;
    // DW4FORM1 stores inverse bind * animated joint rather than a hierarchy.
    // These are the bind pivots in mesh space, before the pack height scale.
    const Torso torso(tracking, transform_point({0, .135259f, .006134f}, base[1]),
                      transform_point({0, .167302f, .000059f}, base[3]), base[3]);
    for (int i = 1; i <= 50; ++i) out[i] = base[i] * (i >= 3 && i <= 21 ? torso.head : torso.lean);
    for (const bool left : {true, false}) {
        const int upper = left ? 23 : 37, lower = upper+1, hand = upper+2;
        const int sleeve = left ? 27 : 42;
        const unsigned socket = left ? 60 : 59, fingers = socket+2;
        const float side = left ? 1.f : -1.f;
        const auto shoulder = transform_point({side*.012221f, .154367f, -.001121f}, base[upper]);
        const auto elbow = transform_point({side*.036129f, .154367f, -.001121f}, base[lower]);
        const auto wrist = transform_point({side*.065177f, .154367f, -.001121f}, base[hand]);
        const auto weapon = [&](const DrawItem& item) {
            return item.owner == owner && item.geometry && !item.state.form_image && item.attachment &&
                   item.attachment->name == (left ? "LArm04" : "RArm04");
        };
        auto grip = base[hand];
        const auto center = transform_point({side*.07442f, .15199f, -.00125f}, grip);
        grip(3, 0) = center.x; grip(3, 1) = center.y; grip(3, 2) = center.z;
        bool positive_x = left;
        for (const auto& item : items) {
            if (!weapon(item)) continue;
            grip = item.model * inverse;
            if (skill == 4 || skill == 5)
                positive_x = item.geometry->bounds_max.x > -item.geometry->bounds_min.x;
            break;
        }
        const auto arm = solve(torso, tracking, left, skill, positive_x, shoulder, elbow, wrist, grip);
        out[upper] = base[upper] * arm.upper;
        out[lower] = base[lower] * arm.lower;
        out[hand] = base[hand] * arm.hand;
        if (!left) out[40] = base[40] * arm.hand; // original prop
        out[socket] = base[socket] * arm.hand;
        if (fingers < out.size()) out[fingers] = base[fingers] * arm.hand;
        for (const int i : {sleeve-1, sleeve+8}) out[i] = base[i] * arm.lower;
        // Match weapon_motion.py. Carry the sleeves by their two anchors
        // while preserving the original cloth sway and gravity direction.
        const auto dw = transform_point(wrist, arm.hand) - wrist;
        const auto de = transform_point(elbow, arm.lower) - elbow;
        for (int i = 0; i < 8; ++i) {
            const float weight = i < 5 ? .92f : .06f;
            out[sleeve+i] = base[sleeve+i] * shift(dw * weight + de * (1.f-weight));
        }
        const auto world = inverse * arm.hand * body->model;
        for (auto& item : items) if (weapon(item)) item.model = item.model * world;
    }
    for (auto& item : items)
        if (item.owner == owner && item.palette == original) item.palette = result;
}

} // namespace dw4::game
