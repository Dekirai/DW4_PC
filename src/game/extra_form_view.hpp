#pragma once

#include "address_key.hpp"
#include "gesture_pose.hpp"
#include "dw4/engine/scene_graph.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <span>

namespace dw4::engine {
class Engine;
class ModelCtrlManager;
}

namespace dw4::game {

// Kept for the life of the host. Geometry and image addresses are renderer
// cache keys, so a loaded view is immutable apart from the playback cursors.
// Those know a model by its address alone (AddressKey, docs/ROLLBACK_D1.md):
// the node itself is looked up again for every picture.
class ExtraFormView {
public:
    bool load(std::span<const std::uint8_t> data);
    bool loaded() const { return !parts_.empty(); }
    void replace(engine::Engine& engine, std::vector<engine::DrawItem>& items, engine::ShadowFrame& shadow,
                 std::span<const GestureSpot> gestures = {});
    // A game without the model plays the form as it is, only with its
    // actor's figure. The line that says so, once, when the first player here
    // is that form; empty otherwise.
    std::string missing_model(const engine::Engine& engine);
    // Each hub figure gets its own copy of this cursor, including while an
    // old segment fades out. The view and the host engine outlive the figures.
    using GhostPlayback = std::function<void(const engine::Node*, std::string_view clip, std::string_view weapon,
                                             std::uint64_t frame, const GestureSpot&, std::vector<engine::DrawItem>&)>;
    GhostPlayback ghost_playback(const engine::Engine& engine) const;

private:
    struct Part {
        engine::GeometryData mesh;
        std::unique_ptr<engine::GeometryData> single, paired;
        unsigned image{};
        bool prop{};
    };
    struct Clip {
        float duration{};
        std::vector<engine::Mat4> samples;
    };
    enum class Phase { normal, rising, falling, charging, full, release, getting_up };
    struct Attack {
        AddressKey node;
        std::uint32_t serial{};
        std::uint64_t last{};
        engine::Vec3f origin{};
        float lift{};
    };
    struct Player {
        std::uint64_t start{}, last{};
        AddressKey node;
        const Clip* clip{};
        bool use_sockets{}, paired{}, hide_weapon{};
        Phase phase{};
        std::uint64_t phase_start{};
        std::uint32_t serial{};
        std::shared_ptr<const std::vector<engine::Mat4>> previous, base, pose;
        std::vector<Attack> attacks;
    };
    std::array<Player, 4> players_;
    std::vector<Part> parts_;
    std::array<engine::FormImage, 2> images_;
    engine::FormImage portrait_;
    std::map<std::string, Clip, std::less<>> clips_;
    std::size_t bones_{};
    bool grip_mesh_{};
    bool missing_told_{};

    void decode(std::span<const std::uint8_t> bytes);
    void animate(Player& player, const engine::Node* node, std::string_view sequence,
                 std::uint32_t serial, std::uint64_t frame, int skill, bool dual, Phase phase, const GestureSpot& gesture) const;
    void gesture_pose(std::vector<engine::Mat4>& pose, const GestureSpot& gesture) const;
    void ground_pose(std::vector<engine::Mat4>& pose) const;
    void sample(const Clip& clip, double progress, std::vector<engine::Mat4>& pose) const;
    void substitute(const Player& player, const engine::Node* node, int skill, std::string_view weapon_name,
                    std::vector<engine::DrawItem>& items, float lift = 0) const;
    void align_attacks(const engine::ModelCtrlManager& models, std::vector<engine::DrawItem>& items,
                       std::uint64_t frame);
};

} // namespace dw4::game
