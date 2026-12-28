#pragma once

#include "dw4/engine/igb_view.hpp"
#include "dw4/host_alloc.hpp"
#include "dw4/engine/math.hpp"
#include "dw4/sim_math.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace dw4::engine {

struct Node;

// The queries' scratch lists (thread_local, grown inside steps): host memory
// in a rollback build (dw4/host_alloc.hpp), std::vector otherwise.
template <class T> using CollisionScratch = std::vector<T, HostScratchAlloc<T>>;

struct CollisionTriangle {
    Vec3f a, b, c;
    Vec3f normal;
    std::uint32_t kind{}; // beHitLandModelInfo _kind bits: 1 floor, 2 wall, 4 limit
    std::uint32_t group{}; // switchable child (HITLANDMODEL ONHIT / OFFHIT)
    std::uint16_t info = 0xFFFF; // owning beHitLandModelInfo (its name is the ride name)
    std::uint16_t child{};       // child index in the info's check switch
};

// A query segment (801251D0): origin, unit direction and length.
struct HitSegment {
    Vec3f origin, direction;
    float length{};
    static HitSegment between(const Vec3f& start, const Vec3f& end);
};
// A query result (beHitLandResultData): the hit point, the triangle's unit
// normal, the distance from the segment origin, and the info and child hit.
struct HitCandidate {
    Vec3f position, normal;
    float distance{};
    std::uint16_t info = 0xFFFF, child{};
};
// CHECKLAND (80300444): floor in the window, at or below it, any floor; the
// floor point (height -1 without one).
struct LandResult {
    bool in_range{}, adjusted{}, found{};
    Vec3f position;
    std::uint16_t info = 0xFFFF, child{};
};
// CHECKWALL (802FE7F0): the corrected position and the hits that moved it.
struct WallResult {
    Vec3f position;
    bool hit{};
    std::vector<HitCandidate> hits;
};

// Stage collision built from beHitLandModelInfo geometry graphs, queried like
// the original HITLANDMODEL traversal: segments against the triangles of the
// infos whose kind the query flags select.
class CollisionWorld {
public:
    void clear();
    void add_graph(const ObjectView& root, std::uint32_t kind);
    // Adds each child of the check switch as its own group; returns the
    // group ids in child order.
    // A check-switch child that is an igTransform keeps its triangles in its
    // own space and follows the scene node `resolve` gives for it (e.g. the
    // limit circle under a beChangePosTransform).
    std::vector<std::uint32_t> add_switch(const ObjectView& check_switch, std::uint32_t kind, std::uint16_t info = 0xFFFF,
                                          const std::function<const Node*(const ObjectView&)>& resolve = {});
    // Registers an info name; returns its index for add_switch / add_dynamic.
    std::uint16_t add_info(std::string name);
    const std::string& info_name(std::uint16_t info) const;
    void set_group_enabled(std::uint32_t group, bool enabled);
    bool group_enabled(std::uint32_t group) const { return group >= groups_.size() || groups_[group]; }
    // Kind 0x400 geometry (HITLAND_TRAVERSAL): a beCopyTransform child whose
    // matrix the candidate traversal 803009D0 copies from its source
    // transform [12] at query time (80128CF4 at 0x80300CE0). Its triangles
    // stay in the child's space; every query reads the source node set here,
    // the child's bit of the check-switch mask (0x80300CA0..0x80300CBC) and
    // the bound of the copy transform's first child moved by the source
    // translation, unrotated (0x80300CEC..0x80300D80).
    std::uint32_t add_dynamic(const ObjectView& copy_transform, std::uint32_t kind, std::uint16_t info = 0xFFFF,
                              std::uint16_t child = 0);
    // The followed source node and the switch node whose mask word holds the
    // child's enable bit `bit` (read in every query, never cached).
    void set_dynamic(std::uint32_t id, const Node* source, const Node* mask_switch, std::uint32_t bit);
    // The tick state (tick_state_managers.cpp): the groups' switches and the
    // dynamic children's followed nodes; the query memos are forgotten.
    void tick_state(class TickArchive& a);
    // The barriers `position` lies right behind, with no wall of the stage
    // between: its upright walls that stop players and nobody else (limit,
    // kind 4). A hit's `position` is the point of the barrier straight in
    // front of the place, its `distance` the way there.
    std::vector<HitCandidate> barriers_before(const Vec3f& position) const;
    // A wall or a barrier of the stage stops a player on this segment. The
    // ones that move do not count: doors, the players' ring (limit_Circle).
    bool stops_player(const HitSegment& segment) const;
    std::size_t triangle_count() const { return triangles_.size(); }
    const std::vector<CollisionTriangle>& triangles() const { return triangles_; }
    // HITLAND_TRAVERSAL: every segment against the triangles of the selected
    // infos within the X/Z bounds; all front-face hits (801238E8, side 0).
    void query(std::span<const HitSegment> segments, const Vec3f& minimum, const Vec3f& maximum, std::uint32_t flags,
               CollisionScratch<HitCandidate>& out) const;
    LandResult check_land(const Vec3f& position, float width, float up, float down) const;
    WallResult check_wall(const Vec3f& position, const Vec3f& direction, float width, float down, std::uint32_t flags,
                          bool skip_preflight) const;
    // CHECKWALLFULL (802FF748), the query of a riding model: eight rays round
    // the position, first against the ridden walls (kind 0x1000).
    WallResult check_wall_full(const Vec3f& position, float width, float down, std::uint32_t flags) const;
    // HITLAND_TRAVERSAL info selection: the low nine kind bits must meet the
    // query flags; 0x800 on both suppresses, query 0x1000 needs kind 0x1000.
    static bool selects(std::uint32_t kind, std::uint32_t query) {
        if ((kind & 0x800u) && (query & 0x800u)) return false;
        if ((query & 0x1000u) && !(kind & 0x1000u)) return false;
        return (kind & query & 0x1FFu) != 0;
    }
    // Route planning between two steps (the test bots' walking maps) runs
    // thousands of queries while nothing moves. While a Still scope lives,
    // the moving children's enable bits (group or switch mask) and
    // placement are read once, so each query looks only at the enabled
    // ones; the results are the same as without it. Nothing the world
    // follows (node matrices, switch masks) may change meanwhile; a group
    // switched inside the scope is picked up. The answers of check_land and
    // check_wall in such scopes are also kept with the collision state they
    // were found in (the group switches and the enabled moving children
    // with their matrices, compared word for word), so the next plan in the
    // same state reads them instead of querying again. (A world in the
    // rollback arena keeps nothing for the host: keeps().)
    class Still {
    public:
        explicit Still(const CollisionWorld& world) : world_(world), held_(world.keeps()) {
            if (held_ && world_.still_depth_++ == 0) world_.still_stale_ = true;
        }
        ~Still() {
            if (held_) --world_.still_depth_;
        }
        Still(const Still&) = delete;
        Still& operator=(const Still&) = delete;

    private:
        const CollisionWorld& world_;
        const bool held_;
    };

private:
    // Whether a query may fill the caches below (the children's spaces, what a
    // Still scope keeps). They lie beside the world: in a rollback build
    // whose engine lives in the arena a query of the host between two steps
    // (the test bots, the maps) must leave them alone
    // (docs/ROLLBACK_D1.md, "Entries"). It answers the same without them.
#if defined(DW4_ROLLBACK_ARENA)
    bool keeps() const;
#else
    static constexpr bool keeps() { return true; }
#endif
    void add_node(const ObjectView& node, const Mat4& parent, int depth, std::uint32_t kind, std::uint32_t group,
                  std::vector<CollisionTriangle>* into = nullptr);
    struct Dynamic {
        std::vector<CollisionTriangle> local;
        float reach{};        // largest local distance from the origin
        const Node* node{};   // the followed node, whose matrix every query reads
        bool grouped{};       // a check-switch transform: enabled by its group
        std::uint32_t group{};
        // A kind 0x400 child (set_dynamic): the switch node holding the
        // check-switch mask and the child's bit in it.
        const Node* mask_switch{};
        std::uint32_t bit{};
        // The bound (igAABox) of the copy transform's first child, in the
        // child's space; without one every query takes the child.
        bool bounded{};
        Vec3f bound_min, bound_max;
        // The child's space at the node matrix `space_matrix` (bit for bit):
        // the matrix stack's top (the copy / switch transform pushed onto the
        // identity, 8021B044 + 80128774) and its inverse (8012A92C), so the
        // queries between two moves of the node reuse them.
        mutable Mat4 space_matrix{}, top{}, inverse{};
        mutable bool space_valid{};
        bool space_current() const; // built for the node's matrix of now
    };
    // A dynamic child enabled at the start of a Still scope, with its
    // placement then: the origin (grouped children) or the translation
    // (bounded copy transforms).
    struct StillDynamic {
        std::uint32_t index{};
        Vec3f origin{};
        float tx{}, tz{};
    };
    mutable std::vector<StillDynamic> still_;
    mutable int still_depth_ = 0;
    mutable bool still_stale_ = true;
    void refresh_still() const;
    // Kept answers per collision state (Still): an open-addressing table of
    // (hash, entry) slots over the entries in insertion order, keyed by the
    // arguments' bits.
    template <std::size_t N, class Value> class Answers {
    public:
        using Key = std::array<std::uint32_t, N>;
        const Value* find(const Key& key) const {
            if (slots_.empty()) return nullptr;
            const std::uint64_t h = hash(key);
            const std::size_t mask = slots_.size() - 1;
            for (std::size_t i = std::size_t(h) & mask;; i = (i + 1) & mask) {
                const Slot& slot = slots_[i];
                if (!slot.entry) return nullptr;
                if (slot.hash == h && entries_[slot.entry - 1].first == key) return &entries_[slot.entry - 1].second;
            }
        }
        // `key` must not be in the table yet.
        const Value& insert(const Key& key, Value value) {
            if ((entries_.size() + 1) * 2 > slots_.size()) grow();
            entries_.emplace_back(key, std::move(value));
            place(hash(key), std::uint32_t(entries_.size()));
            return entries_.back().second;
        }
        std::size_t size() const { return entries_.size(); }
        void clear() {
            slots_.clear();
            entries_.clear();
        }

    private:
        struct Slot {
            std::uint64_t hash{};
            std::uint32_t entry{}; // entries_ index + 1, 0: empty
        };
        static std::uint64_t hash(const Key& key) {
            std::uint64_t h = 0x9E3779B97F4A7C15ull;
            for (const auto w : key) h = (h ^ w) * 0xFF51AFD7ED558CCDull;
            h ^= h >> 33; // (murmur finalizer: the low bits pick the slot)
            h *= 0xC4CEB9FE1A85EC53ull;
            return h ^ (h >> 33);
        }
        void place(std::uint64_t h, std::uint32_t entry) {
            const std::size_t mask = slots_.size() - 1;
            std::size_t i = std::size_t(h) & mask;
            while (slots_[i].entry) i = (i + 1) & mask;
            slots_[i] = Slot{h, entry};
        }
        void grow() {
            slots_.assign(slots_.empty() ? 4096 : slots_.size() * 2, Slot{});
            for (std::size_t e = 0; e < entries_.size(); ++e) place(hash(entries_[e].first), std::uint32_t(e + 1));
        }
        std::vector<Slot> slots_;
        std::vector<std::pair<Key, Value>> entries_;
    };
    struct StillMemo {
        std::vector<std::uint32_t> state;
        Answers<6, LandResult> land;
        Answers<10, WallResult> wall;
        std::uint64_t used{};
        int scopes{}; // Still scopes met in this state (answers are kept from the second on)
    };
    mutable std::vector<std::unique_ptr<StillMemo>> memos_;
    mutable StillMemo* memo_{};
    mutable std::uint64_t memo_clock_{};
    mutable std::vector<std::uint32_t> still_state_;
    void forget_answers() const;
    StillMemo* still_memo() const;
    LandResult land_query(const Vec3f& position, float width, float up, float down) const;
    WallResult wall_query(const Vec3f& position, const Vec3f& direction, float width, float down, std::uint32_t flags,
                          bool skip_preflight) const;
    // The enabled dynamic triangles of the query (X/Z box minimum..maximum,
    // centre p and half-size `reach` of it), in world space: one list per
    // dynamic child, in their order.
    void dynamic_near(const Vec3f& p, float reach, const Vec3f& minimum, const Vec3f& maximum,
                      CollisionScratch<const Dynamic*>& out) const;
    std::vector<Dynamic> dynamic_;
    void index_triangle(std::size_t index);
    bool enabled(const CollisionTriangle& t) const { return t.group >= groups_.size() || groups_[t.group]; }
    std::vector<CollisionTriangle> triangles_;
    std::vector<bool> groups_{true};
    std::vector<std::string> info_names_;
    float cell_ = 20.0f;
    std::unordered_map<std::int64_t, std::vector<std::uint32_t>> grid_;
    std::int64_t key(int x, int z) const { return (std::int64_t(x) << 32) ^ std::int64_t(std::uint32_t(z)); }

public:
    // The grid column (or row) of a coordinate: floor(coordinate / cell),
    // converted by fctiwz's rule (sim::to_i32: saturated, NaN INT_MIN).
    static std::int32_t grid_cell(float coordinate, float cell) { return sim::to_i32(std::floor(coordinate / cell)); }

private:
    void cells(const Vec3f& lo, const Vec3f& hi, CollisionScratch<std::int64_t>& out) const;
};

} // namespace dw4::engine
