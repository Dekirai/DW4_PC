#include "team_arrows.hpp"

// Lane "arrows": the interface stands (0.3.1's first commit), no mark yet.

namespace dw4::game {

EdgeMarker edge_marker(const engine::Vec3f&, const LabelView&, const HudBox&, bool) { return {}; }
std::vector<TeamMark> team_marks(std::span<const OverheadLabel>, int, int, bool) { return {}; }
std::vector<PlacedMark> place_marks(std::span<const TeamMark>, std::span<const EdgeMarker>, const HudBox&, std::span<const HudBox>,
                                    std::array<float, 2>, std::array<float, 2>) {
    return {};
}

} // namespace dw4::game
