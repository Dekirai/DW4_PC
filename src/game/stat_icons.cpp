#include "stat_icons.hpp"

// Lane "icons": the interface stands (0.3.1's first commit), every line
// stays as it is.

namespace dw4::game {

std::optional<StatIcon> stat_label_icon(std::u16string_view) { return std::nullopt; }
StatIconLayout layout_stat_icons(const engine::GeometryData&, const engine::TextCtlManager::LineView&, std::optional<StatIcon>) { return {}; }

void StatIcons::update(const engine::Engine* engine, bool on) {
    if (engine != engine_ || on != on_) ++generation_;
    engine_ = engine;
    on_ = on;
}
void StatIcons::reset() { ++generation_; }
StatIconLayout StatIcons::layout(const engine::GeometryData&) const { return {}; }

} // namespace dw4::game
