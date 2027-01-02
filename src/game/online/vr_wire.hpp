#pragma once

#include "../vr_pose.hpp"
#include "wire.hpp"

#include <utility>

namespace dw4::game::online::wire {

// VR_POSE_OF adds only the relay-authenticated member. A zero visit is
// valid when a group forks into a new instance.
struct VrMessage {
    std::uint32_t member{}, inst{}, visit{};
    VrPose tracking;
};

inline std::vector<std::uint8_t> encode_vr(const VrMessage& m, bool from_server) {
    Writer w;
    if (from_server) w.u32(m.member);
    w.u32(m.inst);
    w.u32(m.visit);
    w.raw(encode_vr_pose(m.tracking));
    return std::move(w.out);
}

inline std::optional<VrMessage> decode_vr(std::span<const std::uint8_t> data, bool from_server) {
    if (data.size() != kVrBytes + (from_server ? 12 : 8)) return {};
    Reader r{data};
    VrMessage m;
    if (from_server && !(m.member = r.u32())) return {};
    m.inst = r.u32();
    m.visit = r.u32();
    const auto tracking = decode_vr_pose(data.subspan(r.at));
    if (!m.inst || !tracking) return {};
    m.tracking = *tracking;
    return m;
}
} // namespace dw4::game::online::wire
