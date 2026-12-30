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

// One merchant window owns the receipts, including across trips back to Buy.
// Only the pending item and its actual proceeds are reversible, never a copy
// of the player's entire folder or wallet.
enum class Service { sell, buyback, salvage };
class Merchant {
public:
    int count() const { return int(receipts_.size()); }
    bool full() const { return receipts_.size() >= GameSystem::kFolderDevices; }
    const ItemDevice* item(int at) const {
        return at >= 0 && at < count() ? &receipts_[std::size_t(at)].device : nullptr;
    }
    Sale offer(Engine& engine, int player, Service service, int at) const;
    bool confirm(Engine& engine, int player, Service service, int at, std::uint32_t shown, int amount);
    void finish(Engine& engine, int player);

private:
    struct Receipt {
        ItemDevice device;
        int paid;
    };
    std::vector<Receipt> receipts_;
};

// Folder and bank have different capacities but share the game's sort order.
void sort_folder(GameSystem::PlayerSlot& player, bool favorites_first);
void sort_bank(GameSystem::PlayerSlot& player);

} // namespace dw4::engine::quick_menus
