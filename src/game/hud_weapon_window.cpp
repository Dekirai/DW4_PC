#include "hud_weapon_window.hpp"

// Lane "weapons": the interface stands (0.3.1's first commit), no window
// opens yet.

namespace dw4::game {

std::array<int, 3> weapon_cell_order(const std::array<int, 3>&, const std::array<bool, 3>&) { return {0, 1, 2}; }
std::array<WeaponCell, 3> weapon_cells(const engine::Engine&, int) { return {}; }
void WeaponWindowHud::observe(const engine::PortEvent&, const LocalSlots&, double) {}
void WeaponWindowHud::update(const engine::Engine&, const LocalSlots&, double) {}
void WeaponWindowHud::collect(const HudContext&, std::vector<HudInsert>&) {}
bool WeaponWindowHud::open() const {
    for (const auto& window : windows_)
        if (window.open) return true;
    return false;
}
void WeaponWindowHud::reset() { windows_ = {}; }

} // namespace dw4::game
