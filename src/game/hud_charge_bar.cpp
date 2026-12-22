#include "hud_charge_bar.hpp"

// Lane "charge": the interface stands (0.3.1's first commit), nothing is
// drawn yet.

namespace dw4::game {

ChargeState charge_state(std::string_view, std::string_view, bool, double, double) { return {}; }
ChargeState player_charge(const engine::Engine&, int) { return {}; }
void ChargeBarHud::collect(const HudContext&, std::vector<HudInsert>&) {}
void ChargeBarHud::reset() { full_since_.fill(-1); }

} // namespace dw4::game
