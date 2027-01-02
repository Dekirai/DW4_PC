#pragma once

#include "vr_hand.hpp"

#include <array>

namespace dw4::game {

inline engine::Vec3f vr_reach(const VrHand& hand, const engine::Mat4& head) {
    return {hand.pose(3,0) - head(3,0), hand.pose(3,1) - head(3,1), hand.pose(3,2) - head(3,2)};
}

inline bool vr_speaking(const std::array<VrHand,2>& hands, const engine::Mat4& head) {
    const auto& left = hands[0];
    const auto offset = vr_reach(left, head);
    return left.connected && left.tracked && left.grip > .6f && offset.y <= .03f &&
           engine::length(offset) <= .32f;
}

inline bool vr_pointing(const std::array<VrHand,2>& hands, const engine::Mat4& head) {
    const auto& right = hands[1];
    const auto offset = vr_reach(right, head);
    const engine::Vec3f forward{-head(2,0), -head(2,1), -head(2,2)};
    return right.connected && right.tracked && right.grip > .6f &&
           engine::dot(offset, forward) >= .42f && engine::length(offset) >= .5f;
}

} // namespace dw4::game
