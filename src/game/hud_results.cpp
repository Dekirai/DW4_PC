#include "hud_results.hpp"

namespace dw4::game {

// (Lane "panel": everything here. Until then a result goes nowhere but into
// RunTracker::results.)
void HudResults::offer(const RunResult&, double) {}
void HudResults::update(const engine::Engine&, const LocalSlots&, double, bool) {}
void HudResults::collect(const HudContext&, std::vector<HudInsert>&) {}
std::optional<HudBox> HudResults::box(const HudFrame&) const { return std::nullopt; }
bool HudResults::tap(float, float, const HudFrame&) { return false; }
void HudResults::cancel(const engine::Engine&) {}
void HudResults::new_stage() {}

void HudResults::reset() {
    result_.reset();
    open_ = false;
}

} // namespace dw4::game
