#pragma once

// Changes to the original fights under play_rule::kFightRules.
#include "dw4/engine/managers.hpp"
#include "dw4/motion.hpp"

namespace dw4::engine::fight {

// The hit roll uses 0..9999. Negative distance means an unassisted attack.
int pistol_accuracy(int normal, float distance);

// Charged weapon hits only, applied before the usual variance.
int charged_damage(int damage, int kind, int enemy_record);

// The fractional share of an HP or MP drain belongs to the player. A zero
// remainder on each hit is the original rounding rule.
int drain_share(int damage, int percent, std::uint8_t& rest);

// Use the walking controls' view even while the sequence has no CTRL.
// True when the yaw rate and target are for this step alone.
float stick_heading(Engine& engine, int slot, const PadStick& stick);
bool steer(Engine& engine, ModelCtrlManager::ModelRam& ram, MotionStep& step, float frames);

// After placing a weapon shot, before its sequence samples the orientation.
bool aim(Mat4& shot, std::string_view model, std::string_view stage,
         const std::vector<std::unique_ptr<ModelCtrlManager::ModelRam>>& models,
         const ModelCtrlManager::ModelRam* shooter = nullptr);

// Status indices in ModelRam::Status or -1 for a technique other than a buff.
int buff_status(int row);
bool buff_due(const ModelCtrlManager::ModelRam& player, int status, std::int64_t now);

} // namespace dw4::engine::fight
