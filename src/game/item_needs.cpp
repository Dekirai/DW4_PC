#include "item_needs.hpp"

// Lane "icons": the interface stands (0.3.1's first commit), no line yet.

namespace dw4::game {

std::optional<NeedsText> needs_text(const engine::EquipmentNeeds&, int, std::string_view, std::string_view) { return std::nullopt; }
void ItemNeedsHud::collect(const HudContext&, std::vector<HudInsert>&) {}
void ItemNeedsHud::reset() { rows_.clear(); }

} // namespace dw4::game
