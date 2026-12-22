#include "dw4/engine/equipment_needs.hpp"

// Lane "icons": the interface stands (0.3.1's first commit), no answer yet.

namespace dw4::engine {

std::optional<EquipmentNeeds> equipment_needs(const Engine&, int, const ItemDevice&) { return std::nullopt; }

} // namespace dw4::engine
