#include "run_step.hpp"

#include "dw4/engine/engine.hpp"

namespace dw4::game {

// (Lane "count": the members' names and ids, `here`, `late`, `clean` and the
// first side quest's clock.)
RunStep run_step(const engine::Engine& engine, const AchievementStep& step, const online::Session*, bool state_loaded) {
    RunStep out;
    out.stage = step.stage;
    out.visit = step.stage_serial;
    out.tick = engine.frame();
    out.live = step.live;
    out.difficulty = step.difficulty;
    out.state_loaded = state_loaded;
    return out;
}

} // namespace dw4::game
