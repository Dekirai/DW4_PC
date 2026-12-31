#pragma once

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <vector>

namespace dw4::game {

// Timed runs already draw the precise challenge time and the leave hint.
// Drop only the original quest clock from the host's picture. Its counters
// still run in the stage scripts, including the Shrine's return deadline.
inline void hide_quest_clock(const engine::Engine& game, std::vector<engine::DrawItem>& items) {
    if (!game.timed_run().active()) return;
    const auto* models = game.get<engine::ModelCtrlManager>();
    if (!models) return;
    for (const auto& ram : models->rams()) {
        if (!ram->generated || !ram->node || ram->info_name != "i_timenm0") continue;
        const auto* numbers = game.get<engine::NumberCtrlManager>();
        const auto* minutes = numbers ? numbers->geometry_node("timenm0", ram->index) : nullptr;
        const auto* seconds = numbers ? numbers->geometry_node("timenm1", ram->index) : nullptr;
        std::erase_if(items, [&](const engine::DrawItem& item) {
            return item.owner == ram->node || (item.node && (item.node == minutes || item.node == seconds));
        });
    }
}

} // namespace dw4::game
