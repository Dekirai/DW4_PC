#pragma once

#include "hud_layout.hpp"
#include "local_slots.hpp"
#include "dw4/engine/scene_graph.hpp"

#include <array>
#include <optional>
#include <vector>

namespace dw4::engine { class Engine; }

namespace dw4::game {

bool status_backdrop(const engine::DrawItem& item);

// Only the final draw-list copy may be passed here. The engine's picture
// and the interpolation and rollback snapshots must keep their coordinates.
std::optional<StatusLayout> adjust_picture(const engine::Engine& engine, LocalSlots slots, HudPlacement placement,
                                          Visibility visibility, std::vector<engine::DrawItem>& items, int side = 0, bool split = false);

enum class Danger { strike, area, poison, explosion, ring, cross };
struct AttackHint {
    Danger kind{};
    int ticks{};
    void consider(Danger candidate, int time) {
        if (time > 0 && (!ticks || time < ticks)) {
            kind = candidate;
            ticks = time;
        }
    }
};
std::array<AttackHint, 4> attack_hints(const engine::Engine& engine, LocalSlots slots);

} // namespace dw4::game
