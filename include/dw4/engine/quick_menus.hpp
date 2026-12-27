#pragma once

// "Game menus: Fast" of 0.4.0 (play_rule::kQuickMenus, Engine::play_rules):
// off, every window and cursor runs as the original's.
#include "dw4/engine/managers.hpp"

namespace dw4::engine::quick_menus {

// The double speed of the game's windows. ActionManager::update calls it with
// bit 2 on, once per update of every running action before its clocks are
// read: a window's or cursor's model (never the world's or a fade) moves its
// clocks one more frame on.
void advance(Engine& engine, ActionManager::ActionRam& ram);

} // namespace dw4::engine::quick_menus
