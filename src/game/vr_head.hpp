#pragma once

#include "stream_geometry.hpp"

#include <bitset>

namespace dw4::engine { struct Skeleton; }

namespace dw4::game {

// Each igBlendMatrixSelect has its own palette order. Only compare the
// geometry node's address, never keep live skeletons or nodes across frames.
struct VrHeadSkin {
    using Mask = std::bitset<kPaletteRows>;
    std::vector<std::pair<AddressMark, Mask>> meshes;

    void add(const engine::Skeleton& skeleton, const engine::Node& actor);
    const Mask* find(const engine::DrawItem& item) const;
};

} // namespace dw4::game
