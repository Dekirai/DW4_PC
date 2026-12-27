#pragma once

// What the run tracker (run_tracker.hpp) needs of the engine and of the
// online session after a step. Read only.
#include "achievements.hpp"
#include "run_tracker.hpp"

namespace dw4::engine {
class Engine;
}

namespace dw4::game {
namespace online {
class Session;
}

// `step`: the achievements' step of the same pass (the stage, who has joined
// and plays here). `session`: null offline and on LAN. `state_loaded`: a save
// state was loaded in this stage. The caller adds what the engine does not
// tell: RunStep::assisted, randomizer and now.
RunStep run_step(const engine::Engine& engine, const AchievementStep& step, const online::Session* session, bool state_loaded);

} // namespace dw4::game
