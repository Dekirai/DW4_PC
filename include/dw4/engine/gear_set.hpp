#pragma once

#include <array>
#include <cstdint>

namespace dw4::engine::gear {

// A reference only. The ordinal distinguishes matching pieces in the bag
// and bank. A missing piece cannot be created by restoring a set.
struct Reference {
    std::uint32_t word = 0xffffffffu;
    std::uint8_t ordinal = 0;
    bool operator==(const Reference&) const = default;
};
using Set = std::array<Reference, 15>;
using FormSets = std::array<Set, 17>;
} // namespace dw4::engine::gear
