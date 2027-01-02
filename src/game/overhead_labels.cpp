#include "overhead_labels.hpp"
#include "online/look.hpp"

#include "presence_data.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace dw4::game {
namespace {

std::string lower_case(std::string_view text) {
    std::string out(text);
    for (auto& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// A label that moved further than this between two steps jumped (a warp, a
// stage entry): it is not blended.
constexpr float kJumpDistance = 40.0f;
// The actors' bounding boxes hold the bind pose (dng101b1: Agumon's box
// reaches 18.3 above its feet, the figure in its stance about 7.3): the
// label sits at this share of the box.
constexpr float kBoundShare = 0.45f;
// A model of no known form: above its highest joint, this share of the
// joint's height within these bounds (the joints sit inside the figure).
constexpr float kJointMargin = 0.25f, kJointMarginMin = 1.8f, kJointMarginMax = 6.0f;
// The bars' bottom this far above the head (world units; the remote
// players' head points in OverheadLabels::capture too).
constexpr float kHeadGap = 1.0f;
// The head point stands over the head joint, not over the model's origin
// (in a stance the head sits up to 2 units beside it, MetalGarurumon's 3.2
// to 3.4, in a run 4 to 7 ahead of it, which a camera that looks down turns
// into a height): the joint's horizontal offset from the origin, at most
// kHeadReach long, followed by this share per step (some 20 steps to settle
// after a turn; the lunge of an attack moves the tag a little and smoothly).
constexpr float kHeadReach = 3.5f, kHeadFollow = 0.05f;
// The head's rise (FormHead): followed up at once, so a jump, the leap of a
// charged attack or the bounce of a run never pushes the head through the
// bars; held this many steps, and again by every rise that comes back to
// this share of the held one (a run's stride takes some 20 steps and its
// tops differ a little, so a run keeps the tag steady at the stride's top),
// then eased back down by this share per step (half a second after a
// landing).
constexpr int kLiftHold = 30;
constexpr float kLiftRenew = 0.75f, kLiftEase = 0.1f;
// The pose a capture reads is the one traversed for the last picture, a step
// old: a head that rose faster than this per step (the leap of a charged
// attack, up to 2.1) is led by the excess, a jump's (0.3) or a run's (0.5)
// is not.
constexpr float kLiftLeadFree = 0.5f;
// The occlusion probes: this far above the head point (world units), and
// to either side by this share of the window height.
constexpr float kProbeRise = 1.5f, kProbeSpread = 0.012f;
// A label whose player the picture hides is drawn at this opacity.
constexpr float kOccludedAlpha = 0.35f;

engine::Vec3f lerp(const engine::Vec3f& a, const engine::Vec3f& b, float t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

// The highest point of a node's bounding box in world space (its matrix is
// the model's placement, its children's boxes are in the same frame).
void bound_top(const engine::Node& node, const engine::Mat4& world, int depth, float& top, bool& found) {
    if (node.has_bound) {
        for (int corner = 0; corner < 8; ++corner) {
            const engine::Vec3f p{corner & 1 ? node.bound_max.x : node.bound_min.x, corner & 2 ? node.bound_max.y : node.bound_min.y,
                                  corner & 4 ? node.bound_max.z : node.bound_min.z};
            const auto w = engine::transform_point(p, world);
            if (!found || w.y > top) top = w.y;
            found = true;
        }
        return;
    }
    if (depth >= 3) return;
    for (const auto* child : node.children)
        if (child) bound_top(*child, world, depth + 1, top, found);
}

} // namespace

std::optional<ScreenPoint> project_label(const engine::Vec3f& p, const LabelView& view, float margin) {
    const engine::Mat4 vp = view.camera.view * view.camera.projection;
    const float x = p.x * vp(0, 0) + p.y * vp(1, 0) + p.z * vp(2, 0) + vp(3, 0);
    const float y = p.x * vp(0, 1) + p.y * vp(1, 1) + p.z * vp(2, 1) + vp(3, 1);
    const float w = p.x * vp(0, 3) + p.y * vp(1, 3) + p.z * vp(2, 3) + vp(3, 3);
    if (!(w > 1e-4f)) return std::nullopt;
    // The renderer widens column 0 of perspective projections for the wide
    // viewport (GlRenderer::render): the same x scale here.
    const float ndc_x = x / w * view.widen, ndc_y = y / w;
    if (std::abs(ndc_x) > 1.0f + 2.0f * margin || std::abs(ndc_y) > 1.0f + 2.0f * margin) return std::nullopt;
    const float px = view.wide_x + (ndc_x * 0.5f + 0.5f) * view.wide_width;
    const float py = view.window_height - (view.wide_y + (ndc_y * 0.5f + 0.5f) * view.wide_height);
    const auto eye = camera_eye(view.camera.view);
    const engine::Vec3f d{p.x - eye.x, p.y - eye.y, p.z - eye.z};
    return ScreenPoint{px / std::max(view.scale_x, 1e-3f), py / std::max(view.scale_y, 1e-3f), engine::length(d)};
}

engine::Vec3f camera_eye(const engine::Mat4& view) {
    engine::Mat4 inverse;
    if (!engine::invert(view, inverse)) return {};
    return {inverse(3, 0), inverse(3, 1), inverse(3, 2)};
}

float label_fade(float distance, float near_distance, float far_distance) {
    if (distance <= near_distance) return 1.0f;
    if (distance >= far_distance || far_distance <= near_distance) return 0.0f;
    return 1.0f - (distance - near_distance) / (far_distance - near_distance);
}

const FormHead* form_head(int species) {
    // Round 54's measurement of the skinned figure (SQ_WAIT in dng101b1 and
    // in the lobby; tests/labels_tests.cpp keeps it all): `height` the
    // highest point within 2 units of the head joint, the higher of the two
    // stances; `reach` how far that point stands above the head joint, the
    // more of the two; `joint` the head joint's highest standing height.
    static constexpr FormHead kHeads[16] = {
        {8.3f, 2.3f, 6.0f},   // Agumon
        {9.2f, 3.1f, 6.1f},   // Veemon (its horn and ears)
        {9.6f, 3.6f, 6.0f},   // Guilmon
        {8.2f, 2.4f, 6.0f},   // Dorumon (3.1 in the field's stance would lift the lobby's)
        {11.9f, 2.7f, 11.2f}, // WereGarurumon (the field's crouch, its collar; reach: the head's top, both stances)
        {14.0f, 2.8f, 11.2f}, // H-Kabuterimon (the horn's tip reaches 16.4, further out ahead)
        {12.8f, 2.7f, 10.8f}, // WarGreymon
        {12.7f, 1.5f, 11.3f}, // Cl-Angemon (the wings beside the head reach 15.7)
        {13.8f, 2.6f, 11.2f}, // Beelzemon BM (the raised gun reaches 25.5 beside it)
        {13.2f, 1.9f, 11.3f}, // Alphamon
        {12.8f, 2.7f, 10.8f}, // BK WarGreymon
        {13.7f, 2.5f, 11.2f}, // IPDramon FM
        {14.0f, 2.8f, 11.2f}, // IPDramon PM
        {13.7f, 2.4f, 11.3f}, // MetalGarurumon
        {13.3f, 2.1f, 11.2f}, // Gallantmon CM
        {13.6f, 2.4f, 11.2f}, // Susanomon
    };
    // The imported rig stands 14 units high while its driver still
    // supplies Agumon's head joint. Follow the driver's rise above rest.
    static constexpr FormHead kuzu{14.f, 8.f, 6.f};
    if (species == engine::extra_forms::kuzuhamon) return &kuzu;
    return species >= 0 && species < int(std::size(kHeads)) ? &kHeads[species] : nullptr;
}

float form_label_height(int species) {
    const auto* head = form_head(species);
    return head ? std::max(head->height, head->joint + head->reach) : 30.0f;
}

float form_head_rise(int species, float joint_height) {
    const auto* head = form_head(species);
    return head ? std::max(0.0f, joint_height + head->reach - head->height) : 0.0f;
}

engine::Vec3f remote_head(const engine::Vec3f& feet, int species) {
    return {feet.x, feet.y + form_label_height(species) + kHeadGap, feet.z};
}

int label_species(std::string_view drawn_model, std::string_view player_model, int stats_species) {
    if (stats_species == engine::extra_forms::kuzuhamon) return stats_species;
    if (const auto* drawn = form_by_model(drawn_model)) return drawn->species;
    if (stats_species >= 0) return stats_species;
    if (const auto* form = form_by_model(player_model)) return form->species;
    return -1;
}

engine::Vec3f head_point(const engine::Node& node, int species, std::optional<float> pose_top, std::optional<engine::Vec3f> head) {
    const auto& m = node.matrix;
    const engine::Vec3f origin{m(3, 0), m(3, 1), m(3, 2)};
    // A form of the table: its head height plus the head's rise, never the
    // highest joint (a raised weapon or arm, which round 50 followed, made
    // the tag hop); without a pose to follow the higher stance's height.
    if (const auto* form = form_head(species)) {
        if (!head) return {origin.x, origin.y + form_label_height(species) + kHeadGap, origin.z};
        return {origin.x + head->x, origin.y + form->height + kHeadGap + std::max(0.0f, head->y), origin.z + head->z};
    }
    // Else the joints, which sit inside the figure: a margin above the highest.
    if (pose_top && *pose_top - origin.y > 2.0f && *pose_top - origin.y < 150.0f)
        return {origin.x, *pose_top + std::clamp((*pose_top - origin.y) * kJointMargin, kJointMarginMin, kJointMarginMax), origin.z};
    float top = 0;
    bool found = false;
    bound_top(node, m, 0, top, found);
    float height = found ? (top - origin.y) * kBoundShare : 0.0f;
    // A box that is no figure's height (a level-sized cull box, a flat one)
    // gives way to the table.
    if (!found || height < 4.0f || height > 80.0f) height = form_label_height(species);
    return {origin.x, origin.y + height + 1.0f, origin.z};
}

std::optional<float> player_pose_top(const engine::Engine& engine, std::string_view model, int index, const engine::Node& node) {
    const auto* actions = engine.get<engine::ActionManager>();
    const auto* ram = actions ? actions->find(model, index) : nullptr;
    if (!ram || ram->actors.empty() || !ram->actors.front()) return std::nullopt;
    const auto& pose = ram->traversed;
    if (!pose.skeleton || pose.bind_pose || pose.bone_world.empty()) return std::nullopt;
    // GETBONEMATRIX's joint in the model's space (bone * actor matrix), then
    // the model's placement.
    const engine::Mat4 to_world = ram->actors.front()->actor_matrix * node.matrix;
    std::optional<float> top;
    for (const auto& bone : pose.bone_world) {
        const auto p = engine::transform_point({0, 0, 0}, bone * to_world);
        if (std::isfinite(p.y) && (!top || p.y > *top)) top = p.y;
    }
    return top;
}

std::optional<engine::Vec3f> player_head_joint(const engine::Engine& engine, std::string_view model, int index, const engine::Node& node) {
    const auto* actions = engine.get<engine::ActionManager>();
    const auto* ram = actions ? actions->find(model, index) : nullptr;
    if (!ram || ram->actors.empty() || !ram->actors.front()) return std::nullopt;
    const auto& pose = ram->traversed;
    if (!pose.skeleton || pose.bind_pose) return std::nullopt;
    // The rookies' skeletons name it "Head", the other forms' "Head01".
    const auto& names = pose.skeleton->names;
    for (std::size_t bone = 0; bone < names.size() && bone < pose.bone_world.size(); ++bone) {
        std::string name = names[bone];
        for (auto& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (name != "head" && name != "head01") continue;
        const auto p = engine::transform_point({0, 0, 0}, pose.bone_world[bone] * ram->actors.front()->actor_matrix * node.matrix);
        if (std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z)) return p;
    }
    return std::nullopt;
}

HeadFollow advance_head_follow(std::optional<HeadFollow> current, engine::Vec3f offset, float rise, int steps) {
    offset.y = 0.0f;
    if (const float length = std::sqrt(offset.x * offset.x + offset.z * offset.z); length > kHeadReach)
        offset = offset * (kHeadReach / length);
    rise = std::max(0.0f, rise);
    if (!current) return {offset, rise, kLiftHold, rise};
    steps = std::clamp(steps, 1, 240);
    HeadFollow next = *current;
    const float target = rise + std::max(0.0f, (rise - current->rise) / float(steps) - kLiftLeadFree);
    next.rise = rise;
    // Each of the steps towards the same target (a catch-up update runs a
    // few; a long stall settles fully within some 200).
    for (int step = 0; step < steps; ++step) {
        next.offset = next.offset + (offset - next.offset) * kHeadFollow;
        if (target >= next.lift * kLiftRenew) {
            next.lift = std::max(next.lift, target);
            next.hold = kLiftHold;
        } else if (next.hold > 0) {
            --next.hold;
        } else {
            next.lift += (target - next.lift) * kLiftEase;
        }
    }
    next.offset.y = 0.0f;
    return next;
}

std::optional<engine::Vec3f> OverheadLabels::follow_head(std::uint64_t key, const engine::Node& node, int species, std::optional<engine::Vec3f> joint,
                                                         int steps) {
    auto it = std::find_if(head_follows_.begin(), head_follows_.end(), [&](const auto& entry) { return entry.first == key; });
    if (!joint) {
        if (it != head_follows_.end()) head_follows_.erase(it);
        return std::nullopt;
    }
    const auto& m = node.matrix;
    const engine::Vec3f offset{joint->x - m(3, 0), 0.0f, joint->z - m(3, 2)};
    const float rise = form_head_rise(species, joint->y - m(3, 1));
    if (it == head_follows_.end()) {
        head_follows_.emplace_back(key, advance_head_follow(std::nullopt, offset, rise, steps));
        it = std::prev(head_follows_.end());
    } else {
        it->second = advance_head_follow(it->second, offset, rise, steps);
    }
    return engine::Vec3f{it->second.offset.x, it->second.lift, it->second.offset.z};
}

LabelMode parse_label_mode(std::string_view text) {
    const std::string mode = lower_case(text);
    if (mode == "all" || mode == "on" || mode == "true" || mode == "1") return LabelMode::all;
    if (mode == "off" || mode == "false" || mode == "0" || mode == "none") return LabelMode::off;
    return LabelMode::automatic;
}

const char* label_mode_name(LabelMode mode) {
    switch (mode) {
    case LabelMode::all: return "all";
    case LabelMode::off: return "off";
    default: return "auto";
    }
}

LabelRule parse_label_rule(std::string_view mode, bool own) {
    return {parse_label_mode(mode), own && lower_case(mode) != "others", false};
}

bool label_visible(const LabelRule& rule, bool own, int players) {
    if (rule.mode == LabelMode::off || (own && !rule.own)) return false;
    return rule.online || !rule.own || rule.mode == LabelMode::all || players >= 2;
}

std::vector<OverheadLabel> enemy_labels(const engine::Engine& engine, const LabelView& view) {
    std::vector<OverheadLabel> result;
    const auto* models = engine.get<engine::ModelCtrlManager>();
    const auto* actions = engine.get<engine::ActionManager>();
    if (!models || !actions) return result;
    std::uint64_t id = 1ULL << 63;
    for (const auto& model : models->rams()) {
        ++id;
        if (!model->generated || model->category != "ENEMY" || !model->node || model->record < 0 ||
            model->hp <= 0 || model->max_hp <= 0 || model->seq_name == "SQ_HIDE" || model->seq_name == "SQ_SILENT" ||
            model->seq_name.starts_with("SQ_ERAS") || model->seq_name == "SQ_DEAD" || model->seq_name == "SQ_DDMG" ||
            !actions->drawn(model->node)) continue;
        const auto& node = *model->node;
        const auto& m = node.matrix;
        const engine::Vec3f feet{m(3, 0), m(3, 1), m(3, 2)};
        const auto point = project_label(feet, view, 0.25f);
        if (!point || label_fade(point->distance) <= 0.01f) continue;
        const auto top = player_pose_top(engine, model->info_name, model->index, node);
        auto head = head_point(node, -1, top);
        // Daemon's head can be entirely above the camera. Keep the
        // phase and weakness below the native boss gauge if its body is
        // in view. This changes only the projected label anchor.
        if (model->battle.has(engine::battle::boss)) {
            const float edge = (view.window_height - view.wide_y - view.wide_height * .83f) / std::max(view.scale_y, 1e-3f);
            const auto upper = project_label(head, view, 0.f);
            if ((!upper || upper->y < edge) && point->y >= edge && project_label(feet, view, 0.f)) {
                float high = head.y;
                head = feet;
                for (int step = 0; step < 8; ++step) {
                    auto probe = head;
                    probe.y = .5f * (head.y + high);
                    const auto pixel = project_label(probe, view, 0.f);
                    if (pixel && pixel->y >= edge) head = probe;
                    else high = probe.y;
                }
            }
        }
        if (!project_label(head, view, 0.0f)) continue;
        auto& tag = result.emplace_back();
        tag.key = id;
        tag.enemy = true;
        tag.feet = feet;
        tag.head = head;
        tag.hp = model->hp;
        tag.max_hp = model->max_hp;
        tag.name = std::to_string(tag.hp) + " / " + std::to_string(tag.max_hp);
        if (model->battle.flags) tag.note = engine::battle::label(model->battle, tag.hp, tag.max_hp);
    }
    return result;
}

std::vector<BattleMark> battle_marks(const engine::Engine& engine) {
    std::vector<BattleMark> marks;
    const auto* models = engine.get<engine::ModelCtrlManager>();
    const auto* sys = engine.get<engine::GameSystem>();
    if (!models || !sys) return marks;
    for (const auto& b : models->bursts())
        marks.push_back({BattleMark::blast, {b.x, b.y, b.z}, {}, 1.f - float(b.ticks) / engine::battle::kFuse});
    if (!engine::is_ultimate(sys->difficulty)) return marks;
    const auto* actions = engine.get<engine::ActionManager>();
    for (const auto& m : models->rams()) {
        const auto& s = m->battle;
        if (!s.has(engine::battle::boss) || !m->generated || !m->node || !m->control_enabled || m->frozen ||
            m->hp <= 0 || !actions || !actions->drawn(m->node)) continue;
        const auto& mat = m->node->matrix;
        const engine::Vec3f at{mat(3, 0), mat(3, 1), mat(3, 2)};
        if (s.clock && s.clock <= engine::battle::kTell && m->hp < m->max_hp) {
            const auto shape = s.pattern == 0 ? BattleMark::pulse : s.pattern == 1 ? BattleMark::ring : BattleMark::cross;
            marks.push_back({shape, at, {}, 1.f - float(s.clock) / engine::battle::kTell});
        }
        for (const int side : {-1, 1}) {
            if (!(side < 0 ? s.left : s.right)) continue;
            const float length = std::sqrt(mat(0, 0) * mat(0, 0) + mat(0, 2) * mat(0, 2));
            if (length < 0.001f) continue;
            marks.push_back({BattleMark::guard, at, {float(side) * mat(0, 0) / length, 0, float(side) * mat(0, 2) / length}});
        }
    }
    return marks;
}

bool tag_shown(const LabelRule& rule, const OverheadLabel& label, int players) {
    if (rule.window || label.mark_only || (label.hp <= 0 && !label.capsule)) return false;
    if (label.enemy) return label.max_hp > 0 && label.occlusion < 1.0f;
    return label_visible(rule, label.own, players);
}

bool mark_shown(const LabelRule& rule, const OverheadLabel& label) {
    if (!rule.online || rule.mode == LabelMode::off || !label.away || label.capsule || label.hp <= 0) return false;
    return label.own || !rule.window;
}

std::array<AwayLetter, 3> away_letters(double seconds) {
    // Where each letter begins (its centre), and when, as a share of the
    // period. From 0.41 to 0.75 (a second of the three) all three are
    // readable; the "Z" stays so until the next first "z" is.
    struct Path {
        char letter;
        float start, x, y, size;
    };
    static constexpr Path kPaths[3] = {{'z', 0.0f, -17.0f, -8.0f, 16.0f}, {'z', 0.18f, -4.5f, -13.0f, 20.0f}, {'Z', 0.36f, 10.5f, -18.5f, 25.0f}};
    // A letter's life, what of it fades in and out (shares of the period), and
    // how far it drifts to the right and up in it.
    constexpr float kLife = 0.85f, kFadeIn = 0.1f, kFadeOut = 0.2f, kDrift = 2.0f, kRise = 5.0f;
    double phase = std::fmod(seconds / kAwayPeriod, 1.0);
    if (phase < 0.0) phase += 1.0;
    std::array<AwayLetter, 3> letters;
    for (std::size_t i = 0; i < letters.size(); ++i) {
        const auto& path = kPaths[i];
        float age = float(phase) - path.start;
        if (age < 0.0f) age += 1.0f;
        const float along = std::min(1.0f, age / kLife);
        letters[i] = {path.letter, path.x + kDrift * along, path.y - kRise * along, path.size,
                      std::clamp(std::min(age / kFadeIn, (kLife - age) / kFadeOut), 0.0f, 1.0f)};
    }
    return letters;
}

std::string level_label(int level, int own_level) {
    std::string text = "Lv " + std::to_string(level);
    if (own_level > 0) text += " (" + std::to_string(own_level) + ")";
    return text;
}

void name_slot_label(OverheadLabel& label, int slot, std::string_view save_name, const std::array<SlotMember, 4>* members) {
    const SlotMember* member = members && slot >= 0 && slot < 4 ? &(*members)[std::size_t(slot)] : nullptr;
    label.name = online_member_name(slot, save_name, members);
    label.relation = member && !member->name.empty() ? member->relation : std::uint8_t(0);
    label.away = member && member->away;
    label.style = member ? member->style : 0;
    label.vr = member && member->vr;
}

float label_badge_width(const OverheadLabel& label, float text_size) {
    return (float(online::look::marks(label.style)) + (label.vr ? kVrTagWidth : 0.f)) * text_size;
}

void name_own_label(OverheadLabel& label, int slot, std::string_view save_name, std::string_view account) {
    name_slot_label(label, slot, save_name, nullptr);
    if (!account.empty()) label.name = account;
}

std::array<float, 3> label_name_colour(const OverheadLabel& label) {
    if (label.own) return {1.0f, 0.92f, 0.55f};
    if (label.relation & 2) return {0.45f, 0.95f, 0.45f};
    if (label.relation & 1) return {0.55f, 0.78f, 1.0f};
    if (label.relation & 4) return {1.0f, 0.80f, 0.20f};
    if (const auto ink = online::look::ink(label.style))
        return {float(ink >> 24) / 255, float((ink >> 16) & 255) / 255, float((ink >> 8) & 255) / 255};
    return {1.0f, 1.0f, 1.0f};
}

std::array<float, 3> label_slot_colour(int slot) {
    switch (slot) {
    case 0: return {1.0f, 0.38f, 0.33f};
    case 1: return {0.40f, 0.62f, 1.0f};
    case 2: return {1.0f, 0.86f, 0.30f};
    case 3: return {0.40f, 0.92f, 0.45f};
    default: return {1.0f, 1.0f, 1.0f};
    }
}

std::array<float, 3> label_hp_colour(float ratio) {
    if (ratio > 0.5f) return {0.30f, 0.90f, 0.35f};
    if (ratio > 0.25f) return {0.95f, 0.85f, 0.25f};
    return {0.95f, 0.30f, 0.25f};
}

std::string online_member_name(int slot, std::string_view save_name, const std::array<SlotMember, 4>* members) {
    if (members && slot >= 0 && slot < 4 && !(*members)[std::size_t(slot)].name.empty()) return (*members)[std::size_t(slot)].name;
    return save_name.empty() ? "Player " + std::to_string(slot + 1) : std::string(save_name);
}

std::string join_names(const std::vector<std::string>& names) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i) out += i + 1 == names.size() ? " and " : ", ";
        out += names[i];
    }
    return out;
}

bool online_member_defeated(const engine::Engine& engine, int slot) {
    if (slot < 0 || slot > 3 || !(engine.online().present & (1u << slot))) return false;
    const auto* sys = engine.get<engine::GameSystem>();
    const auto* models = engine.get<engine::ModelCtrlManager>();
    if (!sys || !models) return false;
    if (const auto* player = models->player(slot)) return player->hp <= 0; // generated: dying at 0 HP
    if (sys->players[std::size_t(slot)].joined && sys->players[std::size_t(slot)].hp <= 0) return true;
    for (const auto& ram : models->rams())
        if (ram->generated && ram->index == slot && ram->info_name == "g_000bcaps") return true; // the capsule is out
    return false;
}

std::vector<std::string> online_notices(engine::Engine& engine, int give_up_held, int give_up_frames, const std::array<SlotMember, 4>* members) {
    std::vector<std::string> lines;
    if (!engine.online_shared()) return lines;
    auto* sys = engine.get<engine::GameSystem>();
    auto* models = engine.get<engine::ModelCtrlManager>();
    if (!sys || !models) return lines;
    // (Release 0.2.6: online the account name, as the member's tag shows it; offline couch co-op and LAN the save's.)
    const auto name_of = [&](int slot) {
        return online_member_name(slot, ascii_player_name(sys->players[std::size_t(std::clamp(slot, 0, 3))].name), members);
    };
    const int local = engine.view_slot();
    if (online_member_defeated(engine, local)) {
        lines.push_back("Defeated - wait for a raise, or hold {START} to give up"); // ({START}: the controller's picture)
        if (give_up_held > 0 && give_up_frames > 0)
            lines.push_back("Giving up... " + std::to_string(std::min(100, give_up_held * 100 / give_up_frames)) + "%");
        if (const int watched = engine.picture_slot(); watched != local) lines.push_back("Watching " + name_of(watched));
    }
    const auto& prompt = engine.exit_prompt();
    if (prompt.active && prompt.owner == local) {
        if (prompt.asking == local) {
            std::vector<std::string> stays;
            for (int slot = 0; slot < 4; ++slot)
                if (prompt.stays & (1u << slot)) stays.push_back(name_of(slot));
            if (!stays.empty()) lines.push_back(join_names(stays) + (stays.size() == 1 ? " stays here" : " stay here") + " unless asked along");
            if (prompt.boss_destination) lines.push_back("Warning: this way leads to a boss");
        } else if (prompt.asking >= 0) {
            lines.push_back("Waiting for " + name_of(prompt.asking));
        }
    } else if (prompt.active && prompt.asking == local && prompt.owner >= 0) {
        lines.push_back(name_of(prompt.owner) + " is leaving this area - come along?");
    }
    return lines;
}

void OverheadLabels::capture(engine::Engine& engine, int own_slot, const std::array<engine::Vec3f, 4>* partner_offsets, bool replace) {
    std::vector<OverheadLabel> local;
    int joined = 0;
    auto* sys = engine.get<engine::GameSystem>();
    auto* models = engine.get<engine::ModelCtrlManager>();
    // The simulation steps since the last capture (a catch-up update runs
    // several; a frame counter that went back, a state load: one).
    const std::uint64_t frame = engine.frame();
    const int steps = follow_frame_ && frame > *follow_frame_ ? int(std::min<std::uint64_t>(frame - *follow_frame_, 240)) : 1;
    follow_frame_ = frame;
    // LAN can supply a headset flag without an account name.
    const std::array<SlotMember, 4>* members = slot_members_ ? &*slot_members_ : nullptr;
    for (int slot = 0; sys && models && slot < 4; ++slot) {
        const auto& player = sys->players[std::size_t(slot)];
        if (!player.joined) continue;
        ++joined;
        const auto* ram = models->player(slot);
        if (!ram || !ram->node) {
            // Seamless co-op: a defeated partner's capsule carries its name.
            if (!engine.online_shared() || slot == own_slot) continue;
            const auto* capsule = models->find("g_000bcaps", slot);
            if (!capsule || !capsule->generated || !capsule->node) continue;
            OverheadLabel label;
            label.key = 0x80 + std::uint64_t(slot);
            label.slot = slot;
            label.capsule = true;
            const auto& m = capsule->node->matrix;
            label.feet = {m(3, 0), m(3, 1), m(3, 2)};
            label.head = {m(3, 0), m(3, 1) + 18.0f, m(3, 2)};
            name_slot_label(label, slot, ascii_player_name(player.name), members);
            label.level = player.stats.fight_level();
            label.own_level = player.stats.lowered() ? player.stats.level : 0;
            label.max_hp = player.max_hp;
            label.max_mp = player.max_mp;
            local.push_back(std::move(label));
            continue;
        }
        OverheadLabel label;
        label.key = std::uint64_t(slot);
        label.slot = slot;
        label.own = slot == own_slot;
        const int species = label_species(ram->info_name, player.digimon, player.stats.ready ? player.stats.species : -1);
        label.head = head_point(*ram->node, species, player_pose_top(engine, ram->info_name, slot, *ram->node),
                                follow_head(label.key, *ram->node, species, player_head_joint(engine, ram->info_name, slot, *ram->node), steps));
        label.feet = {ram->node->matrix(3, 0), ram->node->matrix(3, 1), ram->node->matrix(3, 2)};
        if (partner_offsets && !label.own) {
            label.head = label.head + (*partner_offsets)[std::size_t(slot)];
            label.feet = label.feet + (*partner_offsets)[std::size_t(slot)];
        }
        // Online the account name (another member's with its relation
        // colour), else the save's name.
        if (label.own) {
            name_own_label(label, slot, ascii_player_name(player.name), own_name_);
            label.style = own_style_;
        }
        else name_slot_label(label, slot, ascii_player_name(player.name), members);
        // (The level the HUD shows; a lowered player's own behind it, the level sync.)
        label.level = player.stats.fight_level();
        label.own_level = player.stats.lowered() ? player.stats.level : 0;
        label.hp = player.hp;
        label.max_hp = player.max_hp;
        label.mp = player.mp;
        label.max_mp = player.max_mp;
        // Seamless co-op: another member in its own window or scene (5.3).
        if (!label.own && engine.online().enabled) {
            if (engine.own_window_open(slot)) label.note = label.name + " is in the menu";
            else if (engine.own_scene_running(slot)) label.note = label.name + " is talking";
        }
        local.push_back(std::move(label));
    }
    capture(std::move(local), joined, engine.stage_name(), replace);
}

void OverheadLabels::capture(std::vector<OverheadLabel> local, int local_players, std::string_view stage, bool replace) {
    if (!replace) previous_ = std::move(current_);
    current_ = std::move(local);
    players_ = local_players;
    for (auto& label : current_)
        if (label.own) {
            label.away = own_away_; // this machine's word, whatever the slots' members say
            label.vr = own_vr_;
        }
    for (const auto& remote : remote_) {
        if (remote.stage.empty() || remote.stage.size() != stage.size() ||
            !std::equal(stage.begin(), stage.end(), remote.stage.begin(),
                        [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); }))
            continue;
        ++players_;
        if (remote.busy && !remote.away) continue; // (a window open: the figure stands there, without its tag)
        OverheadLabel label;
        label.key = 0x100 + remote.id;
        label.head = remote_head(remote.position, remote.species);
        label.feet = remote.position;
        label.name = remote.name;
        label.level = remote.level;
        label.hp = remote.hp;
        label.max_hp = remote.max_hp;
        label.mp = remote.mp;
        label.max_mp = remote.max_mp;
        label.relation = remote.relation;
        label.style = remote.style;
        label.vr = remote.vr;
        label.away = remote.away;
        label.mark_only = remote.busy; // (many leave with the menu open: the mark alone)
        current_.push_back(std::move(label));
    }
}

void OverheadLabels::reset() {
    previous_.clear();
    current_.clear();
    occlusion_.clear();
    head_follows_.clear();
    follow_frame_.reset();
    stacking_ = {};
    players_ = 0;
}

float OverheadLabels::ease_occlusion(std::uint64_t key, bool hidden) {
    auto it = std::find_if(occlusion_.begin(), occlusion_.end(), [&](const Occlusion& entry) { return entry.key == key; });
    if (it == occlusion_.end()) {
        occlusion_.push_back({key, hidden ? 1.0f : 0.0f, hidden ? kHideAfterFrames : 0});
        return occlusion_.back().value;
    }
    // Only a hide that lasts counts: the probes above the head also catch the
    // player's own upright weapon, EXP and damage numbers and effect sprites
    // for a frame or a few (a hidden k2 run: 77 of 81 hides lasted 8 frames
    // or less), real cover (trees, walls) lasts much longer.
    it->hidden_frames = hidden ? std::min(it->hidden_frames + 1, kHideAfterFrames) : 0;
    constexpr float kStep = 0.125f;
    it->value = it->hidden_frames >= kHideAfterFrames ? std::min(1.0f, it->value + kStep) : std::max(0.0f, it->value - kStep);
    return it->value;
}

std::vector<OverheadLabel> OverheadLabels::blended(float alpha) const {
    alpha = std::clamp(alpha, 0.0f, 1.0f);
    std::vector<OverheadLabel> out = current_;
    for (auto& label : out) {
        const auto before = std::find_if(previous_.begin(), previous_.end(), [&](const OverheadLabel& p) { return p.key == label.key; });
        if (before == previous_.end()) continue;
        if (engine::length(label.head - before->head) > kJumpDistance) continue;
        label.head = lerp(before->head, label.head, alpha);
        label.feet = lerp(before->feet, label.feet, alpha);
    }
    return out;
}

std::vector<OcclusionProbe> occlusion_probes(const engine::Vec3f& head, const LabelView& view) {
    std::vector<OcclusionProbe> probes;
    // Above the head point (it sits just over the head): the picture there
    // is the scene behind the player unless something stands in front.
    const engine::Vec3f p{head.x, head.y + kProbeRise, head.z};
    const engine::Mat4 vp = view.camera.view * view.camera.projection;
    const float x = p.x * vp(0, 0) + p.y * vp(1, 0) + p.z * vp(2, 0) + vp(3, 0);
    const float y = p.x * vp(0, 1) + p.y * vp(1, 1) + p.z * vp(2, 1) + vp(3, 1);
    const float w = p.x * vp(0, 3) + p.y * vp(1, 3) + p.z * vp(2, 3) + vp(3, 3);
    if (!(w > 1e-4f)) return probes;
    const float px = view.wide_x + (x / w * view.widen * 0.5f + 0.5f) * view.wide_width;
    const float py = view.window_height - (view.wide_y + (y / w * 0.5f + 0.5f) * view.wide_height);
    const float spread = view.window_height * kProbeSpread;
    for (const float dx : {0.0f, -spread, spread}) probes.push_back({px + dx, py, w});
    return probes;
}

std::optional<float> view_distance(float window_depth, const engine::Mat4& projection) {
    if (!(window_depth < 1.0f) || window_depth < 0.0f || projection(2, 3) == 0.0f) return std::nullopt;
    // Row vectors: clip z = e.z * P22 + P32, clip w = e.z * P23 + P33.
    const float ndc = window_depth * 2.0f - 1.0f;
    const float divisor = ndc * projection(2, 3) - projection(2, 2);
    if (std::abs(divisor) < 1e-12f) return std::nullopt;
    const float eye_z = (projection(3, 2) - ndc * projection(3, 3)) / divisor;
    return eye_z * projection(2, 3) + projection(3, 3);
}

bool occluded_in_picture(const std::vector<OcclusionProbe>& probes, const std::function<std::optional<float>(float, float)>& depth_at,
                         const engine::Mat4& projection, float margin) {
    if (probes.empty()) return false;
    for (const auto& probe : probes) {
        const auto depth = depth_at(probe.x, probe.y);
        if (!depth) return false;
        const auto distance = view_distance(*depth, projection);
        // Nothing drawn there (the clear) or the scene lies behind: seen.
        if (!distance || *distance > probe.depth - margin) return false;
    }
    return true;
}

namespace {

// The placing order of the last picture, kept for two tags next to each other
// in `order` (lowest first) unless the one is now lower by more than
// kStackHold (every swap undoes one difference to the last order, so it ends).
void keep_order(std::vector<std::size_t>& order, const std::vector<OverheadLabel>& labels, const std::vector<LabelBox>& boxes,
                const std::vector<std::uint64_t>& last) {
    std::vector<std::ptrdiff_t> rank(labels.size(), -1); // in the last order; -1: not in it
    for (const std::size_t i : order)
        if (const auto at = std::find(last.begin(), last.end(), labels[i].key); at != last.end()) rank[i] = at - last.begin();
    for (bool swapped = true; swapped;) {
        swapped = false;
        for (std::size_t n = 1; n < order.size(); ++n) {
            const std::size_t a = order[n - 1], b = order[n];
            const float hold = kStackHold * std::min(boxes[a].height, boxes[b].height);
            if (rank[a] < 0 || rank[b] < 0 || rank[a] < rank[b] || boxes[a].anchor_y - boxes[b].anchor_y > hold) continue;
            std::swap(order[n - 1], order[n]);
            swapped = true;
        }
    }
}

} // namespace

std::vector<LabelBox> layout_overhead_labels(const std::vector<OverheadLabel>& labels, const LabelView& view, const LabelRule& rule, int players,
                                             const std::function<std::pair<float, float>(const OverheadLabel&)>& size,
                                             std::pair<float, float> mark, LabelStacking* stacking,
                                             const std::function<std::pair<float, float>(const OverheadLabel&)>& player_numbers) {
    std::vector<LabelBox> boxes(labels.size());
    std::vector<float> distance(labels.size());
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const auto& label = labels[i];
        const bool tag = tag_shown(rule, label, players);
        const bool marked = mark.first > 0.0f && mark.second > 0.0f && mark_shown(rule, label);
        if (!tag && !marked) continue;
        const auto point = project_label(label.head, view);
        if (!point) continue;
        const float alpha = label_fade(point->distance) * (1.0f - (1.0f - kOccludedAlpha) * std::clamp(label.occlusion, 0.0f, 1.0f));
        if (alpha <= 0.01f) continue;
        // The mark on top of the tag, or alone in the tag's place.
        auto [w, h] = tag ? size(label) : std::pair<float, float>{};
        auto& box = boxes[i];
        box.shown = true;
        box.tag = tag;
        if (marked) {
            box.mark_height = mark.second;
            w = std::max(w, mark.first);
            h += mark.second;
        }
        box.anchor_x = point->x;
        box.anchor_y = point->y;
        box.width = w;
        box.height = h;
        box.x = point->x - w * 0.5f;
        box.y = point->y - h; // its bottom (the bars, or the mark alone) right above the head
        box.alpha = alpha;
        distance[i] = point->distance;
        order.push_back(i);
    }
    // Lowest head first (of two level ones the nearer): a label that would
    // overlap one already placed moves up above it (again until it is clear),
    // so tags of players standing behind each other stack instead of covering
    // each other. (Nearest first would lift a tag over one whose head stands
    // higher, by up to two tag heights at once: a tall form's, a leaping one's.)
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return boxes[a].anchor_y != boxes[b].anchor_y ? boxes[a].anchor_y > boxes[b].anchor_y : distance[a] < distance[b];
    });
    if (stacking) keep_order(order, labels, boxes, stacking->order);
    // Keep the players' original stacking order and positions. Even a nearer
    // enemy must move above a team mate, never push their name off screen.
    std::vector<std::pair<float, float>> extra;
    if (std::ranges::any_of(order, [&](auto i) { return labels[i].enemy; })) {
        std::stable_partition(order.begin(), order.end(), [&](auto i) { return !labels[i].enemy; });
        if (player_numbers) {
            extra.resize(labels.size());
            for (const auto i : order)
                if (!labels[i].enemy && boxes[i].tag) extra[i] = player_numbers(labels[i]);
        }
    }
    const float top = (view.window_height - view.wide_y - view.wide_height) / std::max(view.scale_y, 1e-3f);
    const auto pair_of = [&](std::size_t a, std::size_t b) { return std::minmax({labels[a].key, labels[b].key}); };
    std::vector<std::pair<std::uint64_t, std::uint64_t>> pairs;
    std::vector<std::size_t> placed;
    for (const std::size_t i : order) {
        auto& box = boxes[i];
        for (int pass = 0; pass < 8; ++pass) {
            bool moved = false;
            for (const std::size_t j : placed) {
                const auto& other = boxes[j];
                const float gap = 2.0f;
                // (Two that stacked in the last picture stay so until they stand clear sideways.)
                const bool stacked = stacking && std::ranges::find(stacking->pairs, pair_of(i, j)) != stacking->pairs.end();
                const float side = stacked ? kStackHold * std::min(box.height, other.height) : 0.0f;
                float right = other.x + other.width, bottom = other.y + other.height;
                if (labels[i].enemy && !extra.empty()) {
                    right = std::max(right, other.anchor_x + extra[j].first);
                    bottom += extra[j].second;
                }
                const bool overlap = box.x < right + side && other.x < box.x + box.width + side &&
                                     box.y < bottom + gap && other.y < box.y + box.height + gap;
                if (overlap) {
                    box.y = other.y - box.height - gap;
                    moved = true;
                    if (const auto pair = pair_of(i, j); std::ranges::find(pairs, pair) == pairs.end()) pairs.push_back(pair);
                }
            }
            if (!moved) break;
        }
        if (labels[i].enemy && box.y < top) box.shown = false;
        else placed.push_back(i);
    }
    if (stacking) {
        stacking->order.clear();
        for (const std::size_t i : order) stacking->order.push_back(labels[i].key);
        stacking->pairs = std::move(pairs);
    }
    return boxes;
}

bool OverheadLabels::hidden(engine::Engine& engine, bool windows) {
    if (engine.loading() || !engine.presenting() || engine.rebooting()) return true;
    // (Offline every demo work and window is unscoped and counts.)
    if (engine.demo().running_for(engine.view_slot()) > 0) return true;
    if (is_menu_stage(engine.stage_name())) return true;
    return windows && window_open(engine);
}

bool OverheadLabels::window_open(engine::Engine& engine) {
    // (Pad input off: a talk, a scripted pause; the player stands where it is.)
    if (!engine.pad_input_enabled()) return true;
    const auto* windows = engine.get<engine::SubWindowManager>();
    return windows && (windows->shared_window_open() || windows->own_window_open(engine.view_slot()));
}

} // namespace dw4::game
