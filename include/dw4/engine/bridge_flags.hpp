#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace dw4::engine {

// Bit order shared with DW4Online. Only permanent door, switch and clear flags
// of one Dread Bridge visit. Never transfer pickups, platform phases or counters.
inline constexpr std::array<int, 27> kBridgeFlags{
    100, 102, 103, 104, 106, 129, 130,
    133, 134, 136, 144, 145, 146, 147,
    151, 152, 155, 158, 159, 180, 181, 182, 183, 184, 185, 186, 187,
};
inline constexpr std::uint32_t kBridgeMask = (1u << kBridgeFlags.size()) - 1;
inline constexpr std::uint32_t kBridgeTag = 0xb8000000u;

constexpr std::uint32_t bridge_floor_mask(std::string_view stage) {
    return stage == "dng310f1" ? 0x7fu : stage == "dng310f2" ? 0x3f80u :
           stage == "dng310f3" ? 0x7ffc000u : 0u;
}

class Engine;
std::uint32_t bridge_progress(const Engine& game);
void apply_bridge_progress(Engine& game, std::uint32_t mask);

} // namespace dw4::engine
