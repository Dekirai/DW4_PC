#pragma once

// The new fight rules of 0.4.0 (play_rule::kFightRules, Engine::play_rules):
// off, every fight is the original's.
#include "dw4/engine/managers.hpp"
#include "dw4/motion.hpp"

namespace dw4::engine::fight {

// Slow turning and walking of a player whose sequence has no control of its
// own (attack, guard, charge). ModelCtrlManager::advance_motion calls it with
// bit 1 on, once per update of a player: after the motion channels advanced
// (`step` is their local displacement, translation_updated lets walls and
// floors run) and before the model turns (ModelRam::desired, turn_rate_y).
void steer(Engine& engine, ModelCtrlManager::ModelRam& ram, dw4::MotionStep& step);

} // namespace dw4::engine::fight
