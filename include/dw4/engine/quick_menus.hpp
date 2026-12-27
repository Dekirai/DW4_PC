#pragma once

// The game's own windows. Shops and Security Holes share the same rules for
// what a player can sell, the price and the actual transfer.
#include "dw4/engine/managers.hpp"
#include "dw4/engine/play_rule.hpp"

namespace dw4::engine::quick_menus {

inline bool enabled(const Engine& engine) { return (engine.play_rules() & play_rule::kQuickMenus) != 0; }

// Only a menu or cursor advances its own action clock twice. No world actors,
// stage fades, input timers or shared HUD indicators.
bool window_model(std::string_view name);
void advance(Engine& engine, ActionManager::ActionRam& ram);

// Y toggles between everything that fits and zero. The editor supplies the
// limit for this direction (or the junk shop's donation).
inline int all_bits(int amount, int amount_max) { return amount_max > 0 && amount != amount_max ? amount_max : 0; }

struct Sale {
    int price{};
    bool allowed{};
};
Sale quote(Engine& engine, int player, int index);
bool sell(Engine& engine, int player, int index);

// Folder and bank have different capacities but share the game's sort order.
void sort_folder(GameSystem::PlayerSlot& player, bool favorites_first);
void sort_bank(GameSystem::PlayerSlot& player);

} // namespace dw4::engine::quick_menus
