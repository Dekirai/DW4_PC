#pragma once

// The floor switches in front of a gate (floor_switches.hpp) say nothing when
// a player steps on one and nothing happens. A toast does, each once a visit:
//   - no power yet: in stag0104 and in front of the Dread Note (stag0304) they
//     get it when two waves of enemies are beaten. One that was lured away
//     stands still out of sight until somebody comes near (the original's);
//   - no power, and the last enemies cannot come: a stage has a fixed number
//     of models of each enemy, and those the player ran past further back use
//     them all (the original's rule too; ten Mecha Rogues below the Dread
//     Note's gate are enough). Only going back helps;
//   - several switches (red ones wait, green ones are on already): they have
//     to be on at the same time.
//
// Port UI (English, like story_notice.hpp); it only reads the engine.
#include "story_notice.hpp"

#include "dw4/engine/floor_switches.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace dw4::game {

// What a step shows of it.
struct SwitchStep {
    std::uint64_t visit{};  // changes with every arrival
    bool ready{};           // an own player has control, no window, talk or scene
    bool fight{};           // no power, and beaten enemies bring it
    bool beaten{};          // one of the two waves is over
    bool held_back{};       // the enemies still to come have no free model
    int needed{};           // switches with power that wait for a player
    bool near_dark{}, near_waiting{}; // an own player is at one
};

inline SwitchStep switch_step(engine::Engine& engine, std::uint64_t visit, bool ready, const std::function<bool(int slot)>& own) {
    SwitchStep step;
    step.visit = visit;
    step.ready = ready;
    const auto switches = engine::floor_switches(engine);
    if (!switches || !(switches->dark | switches->waiting)) return step;
    step.needed = switches->needed();
    auto* models = engine.get<engine::ModelCtrlManager>();
    for (int slot = 0; slot < 4; ++slot) {
        const auto* player = own(slot) ? models->player(slot) : nullptr;
        if (!player || !player->generated || !player->node) continue;
        for (int i = 0; i < 4; ++i) {
            const auto* at = models->find(engine::kFloorSwitch, i);
            if (!at || !at->node) continue;
            const auto& p = player->node->matrix;
            const auto& s = at->node->matrix;
            if (std::hypot(p(3, 0) - s(3, 0), p(3, 2) - s(3, 2)) > 10.0f || std::abs(p(3, 1) - s(3, 1)) > 10.0f) continue;
            step.near_dark = step.near_dark || (switches->dark >> i & 1);
            step.near_waiting = step.near_waiting || (switches->waiting >> i & 1);
        }
    }
    struct Fight {
        std::string_view stage;
        std::array<std::string_view, 2> waves; // the generators whose scripts give the power
    };
    static constexpr Fight kFights[] = {{"stag0104", {"GENE-07", "GENE-08"}}, {"stag0304", {"GENE-21", "GENE-31"}}};
    const auto* generators = engine.get<engine::GeneraterManager>();
    const auto fight = std::find_if(std::begin(kFights), std::end(kFights), [&](const Fight& f) { return f.stage == engine.stage_name(); });
    if (!generators || !switches->dark || fight == std::end(kFights)) return step;
    int over = 0, held = 0;
    for (const auto& status : generators->status())
        if (status.done && std::find(fight->waves.begin(), fight->waves.end(), status.name) != fight->waves.end()) ++over;
    for (const auto& wave : generators->waves()) {
        if (std::find(fight->waves.begin(), fight->waves.end(), wave.name) == fight->waves.end() || !wave.members.empty()) continue;
        held += std::none_of(models->rams().begin(), models->rams().end(), [&](const auto& ram) { return ram->info_name == wave.enemy && !ram->generated; }) ? 1 : 0;
    }
    step.fight = true;
    step.beaten = over > 0;
    step.held_back = held > 0 && over + held == 2;
    return step;
}

class SwitchNotices {
public:
    static constexpr int kSeconds = StoryNotices::kSeconds; // how long it stands
    static constexpr int kSteps = 60;                       // not for somebody who only runs across

    // Once a step, in stages only (not in the title or while one loads).
    std::optional<StoryNotice> observe(const SwitchStep& step) {
        if (step.visit != visit_) *this = SwitchNotices(step.visit);
        const auto due = [&](int& steps, bool& told, bool now) {
            steps = now && step.ready ? steps + 1 : 0;
            if (steps < kSteps || told) return false;
            return told = true;
        };
        if (due(held_steps_, held_, step.held_back && (step.near_dark || step.beaten))) {
            dark_ = true;
            return StoryNotice{"The switches have no power yet",
                               "The last enemies cannot come while the ones you ran past are still there. Go back and defeat those first."};
        }
        if (due(dark_steps_, dark_, step.fight && !step.held_back && step.near_dark))
            return StoryNotice{"The switches have no power yet", "Defeat every enemy here first. Some may wait further back, out of sight."};
        if (due(together_steps_, together_, step.needed > 1 && step.near_waiting)) {
            const auto count = std::to_string(step.needed);
            return StoryNotice{count + " switches, " + count + " players", "Stand on all the red ones at the same time, and the way opens."};
        }
        return std::nullopt;
    }

    SwitchNotices() = default;

private:
    explicit SwitchNotices(std::uint64_t visit) : visit_(visit) {}

    std::uint64_t visit_ = ~std::uint64_t{0};
    int held_steps_ = 0, dark_steps_ = 0, together_steps_ = 0;
    bool held_ = false, dark_ = false, together_ = false; // told in this visit
};

} // namespace dw4::game
