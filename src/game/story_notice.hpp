#pragma once

// The one step of the story nothing in the game names: with the Shogun,
// MRd04 and Diaboro IDs in the Folder the way to the Dread Note is still
// closed. An invisible wall (stag0302's HITLANDMODEL "hitgekoaz03", on while
// flag 333 is off) stands before the Venom Swamp until somebody talks to
// Gekomon, who guards it in the upper left of the Mangrove Forest's map; his
// talk (n_gekoa_00.lua) sets flag 333. The condition is the same on every
// difficulty, and nobody in the lobby mentions him. A toast does: when the
// third ID comes into the Folder, and at each arrival in the lobby's Terminal
// Area, in Gekogeko Land and in the forest until he has let the player
// through.
//
// The values are the running game's: online a guest plays the host's story,
// so the notice speaks of the story in which the player stands. Port UI
// (English, like folder_notice.hpp); it only reads the engine.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace dw4::game {

struct StoryNotice {
    std::string title, text;
};

// What a step shows of it.
struct StoryStep {
    std::string stage;     // as Engine::stage_name()
    std::uint64_t visit{}; // changes with every arrival
    bool ids{};            // all three IDs are in the Folder
    bool passed{};         // Gekomon has let them through (333), or the story is past the Dread Note (phase 6)
    bool ready{};          // an own player has control, no window, talk or scene
    bool very_hard{}, ultimate{};
    std::uint32_t character{};
};

inline StoryStep story_step(engine::Engine& engine, std::uint64_t visit, bool ready, bool owner = true) {
    StoryStep step{std::string(engine.stage_name()), visit, false, false, ready};
    // (find, not operator[]: a read must not add entries.)
    const auto on = [](const auto& values, std::int32_t index) {
        const auto found = values.find(index);
        return found != values.end() && found->second != 0;
    };
    if (const auto* sys = engine.get<engine::GameSystem>()) {
        step.ids = on(sys->flag_folder, 6) && on(sys->flag_folder, 7) && on(sys->flag_folder, 8);
        if (owner && !engine.creation_run().active() && !engine.cheats().randomizer.active()) {
            step.character = sys->players[0].unique;
            step.very_hard = sys->difficulty == 2;
            step.ultimate = engine.flag_on(408) || engine.flag_on(81);
        }
    }
    const auto& flags = engine.flags();
    step.passed = on(flags, 333) || on(flags, 6);
    return step;
}

class StoryNotices {
public:
    static constexpr int kSeconds = 10; // how long it stands

    // Once a step, in stages only (not in the title or while one loads).
    std::optional<StoryNotice> observe(const StoryStep& step) {
        // Arm before the last blow and wait for control after the staff roll.
        // A guest's host, a different character and a repeat clear cannot
        // grant an unlock notice for this save.
        if (step.character != candidate_) candidate_ = 0;
        if (step.stage == "stagbs06" && step.very_hard && !step.ultimate) candidate_ = step.character;
        if (candidate_ && step.stage == "stagml11" && step.ready) {
            candidate_ = 0;
            if (step.ultimate) return StoryNotice{"Ultimate unlocked", "Choose Very Hard at Game Start, then Ultimate."};
        }
        const bool closed = step.ids && !step.passed;
        if (step.visit != visit_) {
            visit_ = step.visit;
            due_ = on_the_way(step.stage);
        } else if (closed && !closed_) {
            due_ = true; // (the third ID, here and now)
        }
        closed_ = closed;
        if (!closed || !due_ || !step.ready) return std::nullopt;
        due_ = false;
        return StoryNotice{"The way to the Dread Note",
                           "You have all three IDs. Talk to Gekomon in the Mangrove Forest (Venom Jungle), upper left on the map: he lets you through."};
    }

private:
    static bool on_the_way(std::string_view stage) { return stage == "stagml11" || stage == "stag0301" || stage == "stag0302"; }

    std::uint64_t visit_ = ~std::uint64_t{0};
    bool closed_ = false, due_ = false;
    std::uint32_t candidate_{};
};

} // namespace dw4::game
