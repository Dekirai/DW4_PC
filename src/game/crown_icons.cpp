#include "crown_icons.hpp"

#include "address_key.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <iterator>
#include <unordered_map>

namespace dw4::game {
namespace {
using engine::DrawItem;
using engine::Node;
using engine::NodeKind;

constexpr const char* kIcon = "i_rareicon";
// Its actions RARE01..RARE05: FADESET IN 20, JOINTSET <first> <last> OS, then
// the same JOINTSET LP. The frames hold the rarity's colour (a texture
// sequence) and one swell of the crown.
constexpr float kFadeFields = 20.0f;
struct Frames {
    float first, last;
};
constexpr Frames kColours[5] = {{10, 30}, {50, 70}, {90, 110}, {130, 150}, {160, 180}};

// The way the picture's traversal takes to a model, and what it has drawn by
// then.
struct SceneWalk {
    const Node* target{};
    // The subtrees this machine's picture leaves out (its own window, a
    // scene: Engine::picture_hidden_roots).
    const std::vector<const Node*>& hidden;
    // The picture's items by their node: how far the list is when the walk
    // leaves the node (the opaque items and the blended ones apart).
    const std::unordered_map<const Node*, std::size_t>& opaque;
    const std::unordered_map<const Node*, std::size_t>& blended;
    std::vector<Node*> path; // the nodes above the target, the root first
    std::size_t opaque_at{}, blended_at{};

    // Whether the target hangs below `node` where the picture is drawn. (Not
    // below a layer that is off. The switch right above the target does not
    // count: it holds the icon models and only says which of them the
    // simulation uses.)
    bool find(Node* node) {
        if (node->hidden || std::find(hidden.begin(), hidden.end(), node) != hidden.end()) return false;
        path.push_back(node);
        if (std::find(node->children.begin(), node->children.end(), target) != node->children.end()) return true;
        if (node->kind == NodeKind::geometry) {
            if (const auto it = opaque.find(node); it != opaque.end()) opaque_at = std::max(opaque_at, it->second);
            if (const auto it = blended.find(node); it != blended.end()) blended_at = std::max(blended_at, it->second);
        }
        for (std::size_t i = 0; i < node->children.size(); ++i)
            if (node->children[i] && node->child_enabled(i) && find(node->children[i])) return true;
        path.pop_back();
        return false;
    }
};
} // namespace

void CrownIcons::drop_picture() {
    release_list(made_);
    for (auto& copy : above_) *copy = {};
    for (auto& crown : crowns_)
        if (crown) *crown = {};
}

void CrownIcons::reset() {
    enemies_.clear();
    last_ = 0;
    shown_ = 0;
}

void CrownIcons::add(engine::Engine& engine, std::vector<DrawItem>& items, const engine::FrameCamera& camera) {
    shown_ = 0;
    auto* models = engine.get<engine::ModelCtrlManager>();
    const auto* database = engine.get<engine::DatabaseManager>();
    if (!models || !database) return;
    const std::int64_t now = engine.time();
    const auto& rams = models->rams();
    enemies_.resize(rams.size());
    // (The clock went back: a save state may have stood a fallen one up again.)
    if (now < last_)
        for (auto& enemy : enemies_) enemy.fallen = false;
    last_ = now;
    // Who stands there, and since when.
    std::vector<std::size_t> crowned;
    for (std::size_t i = 0; i < rams.size(); ++i) {
        const auto& ram = *rams[i];
        auto& enemy = enemies_[i];
        if (ram.category != "ENEMY" || !ram.generated || !ram.node || ram.record < 0) {
            enemy = {};
            continue;
        }
        // (A clock behind the first sight: before this life, or its start.)
        if (enemy.life != ram.life || enemy.record != ram.record || now < enemy.since) {
            enemy = {};
            enemy.life = ram.life;
            enemy.record = ram.record;
            enemy.since = now;
            enemy.rarity = std::clamp(database->number("enemy", ram.record, "RARITY").value_or(0), 0, int(std::size(kColours)));
        }
        if (ram.hp <= 0) enemy.fallen = true;
        if (enemy.rarity == 0 || enemy.fallen || now - enemy.since < engine::frames_to_time(float(kDelayFields))) continue;
        // (A script gave it the icon itself: the simulation's own is drawn.)
        if (ram.status && ram.status->icon[10] != -1) continue;
        crowned.push_back(i);
    }
    if (crowned.empty()) return;
    const auto* icon = models->find(kIcon, 0);
    if (!icon || !icon->node) return;
    // The place in the draw list: where the scene draws its icon models. The
    // list has the opaque items in the scene's order, then the blended ones in
    // the scene's order (Engine::render's sorter).
    std::unordered_map<const Node*, std::size_t> opaque, blended;
    std::size_t first_blended = 0;
    while (first_blended < items.size() && !items[first_blended].state.blend_enabled) ++first_blended;
    for (std::size_t i = 0; i < items.size(); ++i) (i < first_blended ? opaque : blended)[items[i].node] = i + 1;
    std::vector<const Node*> hidden;
    engine.picture_hidden_roots(hidden);
    SceneWalk walk{.target = icon->node, .hidden = hidden, .opaque = opaque, .blended = blended, .path = {}, .blended_at = first_blended};
    if (!walk.find(engine.global_root())) return;
    const auto& path = walk.path;
    while (above_.size() < path.size()) above_.push_back(std::make_unique<Node>());
    for (std::size_t i = 0; i < path.size(); ++i) {
        auto& copy = *above_[i];
        copy = *path[i];
        if (i + 1 == path.size()) copy.kind = NodeKind::group;
        copy.mask.assign(1, 1u); // (its one child)
        copy.children.assign(1, i + 1 < path.size() ? above_[i + 1].get() : nullptr);
    }
    made_.clear();
    for (const auto i : crowned) {
        const auto& enemy = enemies_[i];
        const auto& place = rams[i]->node->matrix;
        if (crowns_.size() <= i) crowns_.resize(i + 1);
        if (!crowns_[i]) crowns_[i] = std::make_unique<Node>();
        auto& crown = *crowns_[i];
        crown = *icon->node;
        crown.hidden = false;
        crown.runtime_matrix.reset();
        crown.matrix = engine::Mat4{};
        for (int axis = 0; axis < 3; ++axis) crown.matrix(3, axis) = place(3, axis);
        crown.has_matrix = true;
        // The node clock stands at the action's own frame: the way through its
        // frames, again and again.
        const std::int64_t age = now - enemy.since - engine::frames_to_time(float(kDelayFields));
        const auto& colour = kColours[enemy.rarity - 1];
        crown.time_scale = 0.0f;
        crown.time_bias = engine::frames_to_time(colour.first) + age % engine::frames_to_time(colour.last - colour.first);
        // FADESET IN: colour, blending on, lighting off until it is full.
        const float faded = float(double(age) / double(engine::frames_to_time(kFadeFields)));
        crown.color_override.reset();
        crown.blend_override.reset();
        crown.lighting_override.reset();
        crown.texture_override.reset();
        if (faded < 1.0f) {
            crown.color_override = engine::Vec4f{1, 1, 1, faded};
            crown.blend_override = true;
            crown.lighting_override = false;
        }
        above_[path.size() - 1]->children[0] = &crown;
        // A picture only: every node takes its peek path (Engine::render's
        // pass for a member's own camera).
        engine::TraversalContext context;
        context.cache = &engine.scenes();
        context.time = now;
        context.camera = camera;
        context.cull_camera = camera;
        context.simulate = false;
        context.output = &made_;
        engine::traverse(above_.front().get(), context);
        ++shown_;
    }
    if (made_.empty()) return;
    const auto middle = std::stable_partition(made_.begin(), made_.end(), [](const DrawItem& item) { return !item.state.blend_enabled; });
    items.insert(items.begin() + std::ptrdiff_t(walk.blended_at), std::make_move_iterator(middle), std::make_move_iterator(made_.end()));
    items.insert(items.begin() + std::ptrdiff_t(walk.opaque_at), std::make_move_iterator(made_.begin()), std::make_move_iterator(middle));
    made_.clear();
}

} // namespace dw4::game
