// 0.2.6 travel: a joiner appears next to the host (the 0.2.6 join design, 1.6);
// and where the monsters of the staff command /spawn stand (spawn_spots).
// Which present member a travelling joiner may appear next to, and the spot
// next to it, from shared engine state only: every machine of a stage group,
// and a joiner replaying to the JOIN, takes the same decision at the same
// step. Plain float adds, multiplies and divides, one double square root
// (sim::hypot, correctly rounded everywhere) and the stage collision's own
// queries; no trigonometry, in the floating-point environment of the steps
// (6.12: callers between steps too, the GM's /tp). Nothing here changes
// engine state.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/sim_math.hpp"
#include "online_detail.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace dw4::engine {
namespace {
constexpr std::uint8_t bit(int slot) { return std::uint8_t(1u << slot); }

// A model's facing: its +Z axis in the ground plane, of length 1 (the yaw the
// controller reads, atan2(m20, m22)).
struct Facing {
    float x{}, z = 1.0f;
};
Facing facing_of(const Mat4& m) {
    const float x = m(2, 0), z = m(2, 2);
    const float length = sim::hypot(x, z);
    return length > 0.0f ? Facing{x / length, z / length} : Facing{};
}

// Upright at a point, facing that way (a pure turn about Y).
Mat4 standing(const Vec3f& at, const Facing& f) {
    Mat4 out;
    out(0, 0) = f.z;
    out(0, 2) = -f.x;
    out(2, 0) = f.x;
    out(2, 2) = f.z;
    out(3, 0) = at.x;
    out(3, 1) = at.y;
    out(3, 2) = at.z;
    return out;
}

// Inside a mat's box, grown by `grow`.
bool inside(const MatCtrlManager::MatBox& b, const Vec3f& p, float grow) {
    return p.x >= b.min.x - grow && p.x <= b.max.x + grow && p.y >= b.min.y - grow && p.y <= b.max.y + grow && p.z >= b.min.z - grow &&
           p.z <= b.max.z + grow;
}
} // namespace

bool Engine::join_spawn_ready(int slot) const {
    if (!online_.enabled || slot < 0 || slot > 3) return false;
    if (!(online_.present & bit(slot)) || (online_.leaving & bit(slot))) return false;
    const auto* sys = get<GameSystem>();
    const auto* models = get<ModelCtrlManager>();
    const auto* ram = models ? models->player(slot) : nullptr;
    // (A defeated player's model is gone: its capsule stays.)
    if (!sys || !ram || !ram->node || sys->players[std::size_t(slot)].hp <= 0) return false;
    // On the ground: not off a ledge (SQ_FALL), not rising or falling in a
    // jump (the vertical motion, channel 1: ModelCtrlManager::collide).
    // (Asked between two steps: no share is taken, which would write the state.)
    if (!ram->on_ground) return false;
    if (const auto* list = ram->channels.list(); list && list->size() > 1)
        if (const auto* vertical = list->entry(1);
            vertical && vertical->active &&
            (vertical->mode == dw4::MotionMode::impulse_positive || vertical->mode == dw4::MotionMode::accelerate_negative))
            return false;
    // Under its own control (no OFCTRL: warps, scripted moves) and in no
    // scene of its own (an NPC talk). Its own window is fine: it stands.
    if (!ram->control_enabled || own_scene_running(slot)) return false;
    return true;
}

int Engine::join_anchor(int spawn) const {
    if (spawn < 0 || spawn > 3) return -1; // (kJoinSpawnEntrance: the entrance point)
    if (join_spawn_ready(spawn)) return spawn;
    for (int s = 0; s < 4; ++s)
        if (join_spawn_ready(s)) return s;
    return -1;
}

bool Engine::join_spawn_waits(int spawn, std::uint32_t waited) const {
    return spawn >= 0 && spawn <= 3 && waited < kJoinSpawnWaitTicks && join_anchor(spawn) < 0;
}

float Engine::join_spacing() const {
    const detail::MxcsrGuard mxcsr;
    // The stage's own spacing of its four players: in entrance group 0, the
    // distance from the first point to its nearest other one. (Measured in
    // 25 stages: the dungeon floors line their players up 7 apart; the fields
    // place them on a diamond whose first two points are opposite corners,
    // 20 apart, with neighbours 10.6 to 17.5 apart; a boss arena 20.)
    float d = 0.0f;
    if (const auto* points = get<PlayerPointManager>())
        if (const auto first = points->point_matrix(0, 0))
            for (int k = 1; k < 4; ++k)
                if (const auto other = points->point_matrix(0, k)) {
                    const float dk = sim::hypot((*other)(3, 0) - (*first)(3, 0), (*other)(3, 2) - (*first)(3, 2));
                    if (dk > 0.0f && (d == 0.0f || dk < d)) d = dk;
                }
    if (!(d > 0.0f)) return kJoinSpacingFallback; // (no points, a null group: identities)
    return std::clamp(d, kJoinSpacingMin, kJoinSpacingMax);
}

std::optional<Mat4> Engine::place_next_to(int slot, int anchor, bool front_first) const {
    const detail::MxcsrGuard mxcsr;
    const auto* models = get<ModelCtrlManager>();
    const auto* ram = models ? models->player(anchor) : nullptr;
    if (!ram || !ram->node) return std::nullopt;
    const Mat4& m = ram->node->matrix;
    const Vec3f at{m(3, 0), m(3, 1), m(3, 2)};
    // The anchor's facing; the side axis a quarter turn of it.
    const Facing facing = facing_of(m);
    const float fx = facing.x, fz = facing.z;
    const float sx = fz, sz = -fx;
    // The joiner faces the way the anchor faces.
    Mat4 out = standing(at, facing);
    auto* hitland = get<HitLandManager>();
    if (!hitland) return out;
    const auto& world = hitland->world();
    // The anchor's own collision cylinder (HITLANDDELIVER): the walls it
    // meets, its half-width and its floor window (the step it climbs, the
    // drop it walks down without falling).
    HitLandManager::DeliveryShape shape{2.5f, 400.0f, 1.0f, 7u};
    if (const auto own = hitland->delivery_shape(ram->info_name, ram->index)) shape = *own;
    const float d = join_spacing();
    // Wall queries from the anchor out to the candidate: each covers 1.42
    // half-widths either way along the line (CHECKWALL's box); at most a
    // handful per candidate.
    const float reach = std::max(1.42f * shape.width, d * 0.125f);
    auto clear_way = [&](float dx, float dz) {
        const Vec3f direction{dx, 0.0f, dz};
        for (float t = reach;; t += reach + reach) {
            const float s = std::min(t, d);
            if (world.check_wall({at.x + dx * s, at.y, at.z + dz * s}, direction, shape.width, shape.down, shape.flags, false).hit)
                return false;
            if (s >= d) return true;
        }
    };
    // Another player standing there (a second traveller, the GM's /tp).
    auto taken = [&](float x, float z) {
        const float too_close = 0.25f * d * d; // (d / 2) squared
        for (int s = 0; s < 4; ++s) {
            if (s == anchor || s == slot) continue;
            const auto* other = models->player(s);
            if (!other || !other->node) continue;
            const float ox = other->node->matrix(3, 0) - x, oz = other->node->matrix(3, 2) - z;
            if (ox * ox + oz * oz < too_close) return true;
        }
        return false;
    };
    // A mat (MATCTRL's boxes: an exit or floor portal whose script calls
    // funcStageChange, a pit, quicksand, an event's trigger) the anchor does
    // not stand on. A joiner that appears inside one is on it in its first
    // update: the mat's script runs for it (the exit prompt itself waits for
    // a settled player, MatCtrlManager::running_mat; a pit or an event mat
    // does not). The box is grown by the joiner's half-width, so a slide on
    // landing does not reach it either; the anchor's test is the game's own
    // (its root point in the box).
    std::vector<MatCtrlManager::MatBox> mats;
    if (const auto* manager = get<MatCtrlManager>()) mats = manager->mat_boxes();
    auto on_mat = [&](float x, float y, float z) {
        for (const auto& b : mats)
            if (inside(b, {x, y, z}, shape.width) && !inside(b, at, 0.0f)) return true;
        return false;
    };
    // Behind the anchor, at its -X side, at its +X side, in front of it (a
    // staff drop: in front first, behind last).
    std::array<std::array<float, 2>, 4> ring{{{-fx, -fz}, {-sx, -sz}, {sx, sz}, {fx, fz}}};
    if (front_first) std::swap(ring[0], ring[3]);
    for (const auto& [dx, dz] : ring) {
        const float x = at.x + dx * d, z = at.z + dz * d;
        if (taken(x, z) || !clear_way(dx, dz)) continue;
        const auto land = world.check_land({x, at.y, z}, shape.width, shape.up, shape.down);
        if (!land.found || !land.in_range || !(std::abs(land.position.y - at.y) <= 0.5f * d)) continue;
        if (on_mat(x, land.position.y, z)) continue;
        out(3, 0) = x;
        out(3, 1) = land.position.y;
        out(3, 2) = z;
        return out;
    }
    // None: the anchor's exact spot.
    return out;
}

std::optional<float> Engine::standing_floor(int slot, const Vec3f& at, float step, bool travel) const {
    const detail::MxcsrGuard mxcsr;
    const auto* models = get<ModelCtrlManager>();
    const auto* ram = models ? models->player(slot) : nullptr;
    auto* hitland = get<HitLandManager>();
    const auto shape = ram && hitland ? hitland->delivery_shape(ram->info_name, slot) : std::nullopt;
    if (!shape) return std::nullopt;
    const auto& world = hitland->world();
    const auto floor = world.check_land(at, shape->width, shape->up, shape->down);
    if (!floor.found || !floor.in_range || std::abs(floor.position.y - at.y) > step) return std::nullopt;
    Vec3f stand = at;
    if (travel) stand.y = floor.position.y;
    constexpr std::uint32_t kRing = 4; // limit_Circle's kind
    const std::uint32_t walls = travel ? shape->flags & ~kRing : shape->flags;
    if (world.check_wall(stand, {1, 0, 0}, shape->width, shape->down, walls, false).hit ||
        world.check_wall(stand, {0, 0, 1}, shape->width, shape->down, walls, false).hit)
        return std::nullopt;
    if (const auto* mats = get<MatCtrlManager>())
        for (const auto& box : mats->mat_boxes()) {
            if (travel && box.name.starts_with("matf")) continue;
            if (stand.x >= box.min.x - shape->width && stand.x <= box.max.x + shape->width && stand.z >= box.min.z - shape->width &&
                stand.z <= box.max.z + shape->width && stand.y >= box.min.y - shape->width && stand.y <= box.max.y + shape->width)
                return std::nullopt;
        }
    return floor.position.y;
}

std::vector<Mat4> Engine::spawn_spots(int slot, std::string_view model, int index, int count) const {
    const detail::MxcsrGuard mxcsr;
    std::vector<Mat4> spots;
    const auto* models = get<ModelCtrlManager>();
    auto* hitland = get<HitLandManager>();
    const auto* ram = models ? models->player(slot) : nullptr;
    if (!ram || !ram->node || !hitland) return spots;
    const auto own = hitland->delivery_shape(ram->info_name, ram->index);
    const auto monster = hitland->delivery_shape(model, index);
    if (!own || !monster) return spots;
    const Mat4& m = ram->node->matrix;
    const Vec3f at{m(3, 0), m(3, 1), m(3, 2)};
    const Facing facing = facing_of(m);
    const float sx = facing.z, sz = -facing.x;
    const auto& world = hitland->world();
    auto wall = [&](const Vec3f& p, const Vec3f& direction, float width, const HitLandManager::DeliveryShape& shape) {
        return world.check_wall(p, direction, width, shape.down, shape.flags, false).hit;
    };
    // The floor height at the end of the way out from the player, none when
    // something is in between. The way follows the ground in steps, each
    // within the monster's floor window, so a slope is fine and a ledge, a
    // gap or a floor above is not. It is free of the walls that stop the
    // player and those that stop the monster, so neither is shut away from
    // the other, and a little slimmer than the player: a wall it touches
    // does not close the way along it.
    constexpr float kStep = 3.75f; // (an eighth of 30, a twelfth of 45)
    const float slim = std::max(0.9f * own->width, monster->width);
    auto way_out = [&](const Vec3f& direction, float distance) -> std::optional<float> {
        float y = at.y;
        const int steps = int(distance / kStep);
        for (int n = 1; n <= steps; ++n) {
            const float s = kStep * float(n);
            const float x = at.x + direction.x * s, z = at.z + direction.z * s;
            const auto land = world.check_land({x, y, z}, slim, monster->up, monster->down);
            if (!land.found || !land.in_range) return std::nullopt;
            y = land.position.y;
            if (wall({x, y, z}, direction, slim, *own)) return std::nullopt;
            if (monster->flags != own->flags && wall({x, y, z}, direction, slim, *monster)) return std::nullopt;
        }
        return y;
    };
    // Somebody there: a player, an enemy, a monster of this command. (The
    // stages' own groups stand a median of 40 units apart.)
    const float apart = std::max(2.0f * monster->width, 10.0f);
    auto near_to = [&](const Mat4& other, float x, float z) {
        const float ox = other(3, 0) - x, oz = other(3, 2) - z;
        return ox * ox + oz * oz < apart * apart;
    };
    auto taken = [&](float x, float z) {
        for (const auto& other : models->rams())
            if (other->generated && other->node && (other->is_player || other->category == "ENEMY") && near_to(other->node->matrix, x, z)) return true;
        return std::any_of(spots.begin(), spots.end(), [&](const Mat4& spot) { return near_to(spot, x, z); });
    };
    // A mat the player does not stand on (place_next_to): an exit, a pit.
    std::vector<MatCtrlManager::MatBox> mats;
    if (const auto* manager = get<MatCtrlManager>()) mats = manager->mat_boxes();
    auto on_mat = [&](const Vec3f& p) {
        return std::any_of(mats.begin(), mats.end(), [&](const auto& b) { return inside(b, p, monster->width) && !inside(b, at, 0.0f); });
    };
    // Straight ahead, 30 and 60 degrees to either side (their cosine and
    // sine), near, then farther; then at the player's sides.
    struct Candidate {
        float ahead, aside, distance;
    };
    constexpr float kHalf = 0.5f, kRoot = 0.8660254f, kNear = 30.0f, kFar = 45.0f;
    static constexpr std::array<Candidate, 12> candidates{{
        {1.0f, 0.0f, kNear}, {kRoot, kHalf, kNear}, {kRoot, -kHalf, kNear}, {kHalf, kRoot, kNear}, {kHalf, -kRoot, kNear},
        {1.0f, 0.0f, kFar},  {kRoot, kHalf, kFar},  {kRoot, -kHalf, kFar},  {kHalf, kRoot, kFar},  {kHalf, -kRoot, kFar},
        {0.0f, 1.0f, kNear}, {0.0f, -1.0f, kNear},
    }};
    for (const auto& c : candidates) {
        if (int(spots.size()) >= count) break;
        const Vec3f out{facing.x * c.ahead + sx * c.aside, 0.0f, facing.z * c.ahead + sz * c.aside};
        const float x = at.x + out.x * c.distance, z = at.z + out.z * c.distance;
        if (taken(x, z)) continue;
        const auto y = way_out(out, c.distance);
        if (!y) continue;
        // The monster's own room there: its floor, and no wall ahead of it or
        // at its sides (out along the way and across it).
        const auto land = world.check_land({x, *y, z}, monster->width, monster->up, monster->down);
        if (!land.found || !land.in_range || !(std::abs(land.position.y - at.y) <= 0.5f * c.distance)) continue;
        const Vec3f spot{x, land.position.y, z};
        if (wall(spot, out, monster->width, *monster) || wall(spot, {out.z, 0.0f, -out.x}, monster->width, *monster) || on_mat(spot)) continue;
        spots.push_back(standing(spot, {-out.x, -out.z}));
    }
    return spots;
}

} // namespace dw4::engine
