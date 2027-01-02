#pragma once

// Presentation data shared by all clients, including builds without OpenVR.
// The seated eye is the origin. Right is +X, up +Y and forward -Z, in metres.
// No tracking universe ID, absolute room pose or original height leaves the PC.
#include "dw4/engine/math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace dw4::game {

struct VrPose {
    std::array<engine::Mat4, 3> pose{}; // head, left grip, right grip
    unsigned mask = 0;                  // 0 withdraws the entire pose
};
inline constexpr double kVrInterval = .05;
inline constexpr double kVrExpiry = .45;
inline constexpr std::size_t kVrBytes = 37;

inline engine::Mat4 vr_facing(const engine::Mat4& orbit, const engine::Mat4& body) {
    // Translation and orbit pitch have no place in a seated body pose.
    const float relative = std::atan2(orbit(2,0), orbit(2,2)) - std::atan2(-body(2,0), -body(2,2));
    return engine::quaternion_matrix(0, std::sin(.5f*relative), 0, std::cos(.5f*relative));
}

namespace vr_detail {
using Rotation = std::array<float, 4>;

inline Rotation unit(Rotation q) {
    float norm = 0;
    for (float v : q) norm += v * v;
    if (!std::isfinite(norm) || norm <= .00001f) return {0, 0, 0, 1};
    const float factor = (q[3] < 0.f ? -1.f : 1.f) / std::sqrt(norm);
    for (auto& v : q) v *= factor;
    return q;
}

// Use the largest component to avoid division by zero for half-turns.
inline Rotation rotation(const engine::Mat4& m) {
    const float trace = m(0,0) + m(1,1) + m(2,2);
    if (trace > 0) return unit({m(1,2)-m(2,1), m(2,0)-m(0,2), m(0,1)-m(1,0), 1+trace});
    int i = m(0,0) < m(1,1) ? 1 : 0;
    if (m(2,2) > m(i,i)) i = 2;
    const int j = (i+1)%3, k = (i+2)%3;
    Rotation q{};
    q[i] = 1 + m(i,i) - m(j,j) - m(k,k);
    q[j] = m(i,j) + m(j,i);
    q[k] = m(i,k) + m(k,i);
    q[3] = m(j,k) - m(k,j);
    return unit(q);
}

inline engine::Mat4 blend(const engine::Mat4& a, const engine::Mat4& b, float t) {
    auto u = rotation(a), v = rotation(b);
    float dot = 0;
    for (int i = 0; i < 4; ++i) dot += u[i]*v[i];
    for (int i = 0; i < 4; ++i) u[i] = u[i]*(1-t) + v[i]*(dot < 0 ? -t : t);
    auto q = unit(u);
    auto m = engine::quaternion_matrix(q[0], q[1], q[2], q[3]);
    for (int i = 0; i < 3; ++i) m(3,i) = a(3,i) + t*(b(3,i)-a(3,i));
    return m;
}
} // namespace vr_detail

// Fixed little-endian payload. One mask byte, then three blocks of signed
// millimetres and quaternion XYZ in 1/16384 units with non-negative W.
inline std::vector<std::uint8_t> encode_vr_pose(const VrPose& tracking) {
    std::vector<std::uint8_t> bytes(kVrBytes, 0);
    if (!(tracking.mask & 1) || tracking.mask > 7) return bytes;
    bytes[0] = std::uint8_t(tracking.mask);
    for (int i = 0; i < 3; ++i) {
        if (!(tracking.mask & (1u << i))) continue;
        const auto& m = tracking.pose[i];
        if (!std::all_of(m.m.begin(), m.m.end(), [](float v) { return std::isfinite(v); }))
            return std::vector<std::uint8_t>(kVrBytes);
        auto at = 1 + 12*i;
        const auto put = [&](float n) {
            const auto v = std::uint16_t(std::lround(n));
            bytes[at++] = std::uint8_t(v);
            bytes[at++] = std::uint8_t(v >> 8);
        };
        for (int j = 0; j < 3; ++j) put(1000.f * std::clamp(m(3,j), -1.8f, 1.8f));
        const auto q = vr_detail::rotation(m);
        for (int j = 0; j < 3; ++j) put(16384.f*q[j]);
    }
    return bytes;
}

inline std::optional<VrPose> decode_vr_pose(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != kVrBytes || bytes[0] > 7 || (bytes[0] && !(bytes[0] & 1))) return {};
    VrPose out;
    out.mask = bytes[0];
    for (int i = 0; i < 3; ++i) {
        const auto block = bytes.subspan(1 + 12*i, 12);
        if (!(out.mask & (1u << i))) {
            for (auto b : block) if (b) return {};
            continue;
        }
        const auto get = [&](int pos) {
            const int v = block[pos] | (int(block[pos+1]) << 8);
            return v >= 32768 ? v-65536 : v;
        };
        const int x = get(6), y = get(8), z = get(10);
        const auto sum = std::int64_t(x)*x + std::int64_t(y)*y + std::int64_t(z)*z;
        if (sum > 16386*16386) return {};
        const auto q = vr_detail::unit({float(x), float(y), float(z), std::sqrt(std::max(0.f, float(16384*16384-sum)))});
        auto& m = out.pose[i];
        m = engine::quaternion_matrix(q[0], q[1], q[2], q[3]);
        for (int j = 0; j < 3; ++j) {
            const int mm = get(2*j);
            if (std::abs(mm) > 1800) return {};
            m(3,j) = float(mm) / 1000.f;
        }
    }
    return out;
}

// A small delay smooths network jitter. A missing grip falls back to the
// native animation immediately. Never extrapolate through a tracking loss.
class VrPoseTrack {
    struct Frame { double at; VrPose pose; };
    std::array<Frame, 6> frames_{};
    std::size_t count_ = 0;

public:
    void push(const VrPose& pose, double now) {
        if (!pose.mask || !std::isfinite(now)) { count_ = 0; return; }
        if (count_ && (now < frames_[0].at || now - frames_[0].at > .2 || pose.mask != frames_[0].pose.mask))
            count_ = 0;
        if (!count_ || frames_[0].at != now) {
            count_ = std::min(frames_.size(), count_+1);
            for (auto i = count_-1; i > 0; --i) frames_[i] = frames_[i-1];
        }
        frames_[0] = {now, pose};
    }

    std::optional<VrPose> sample(double now, double delay = .065) const {
        if (!count_ || !std::isfinite(now) || now < frames_[0].at || now - frames_[0].at >= kVrExpiry) return {};
        const double at = now-delay;
        if (at >= frames_[0].at) return frames_[0].pose;
        for (std::size_t i = 1; i < count_; ++i) {
            const auto& a = frames_[i];
            const auto& b = frames_[i-1];
            if (at < a.at) continue;
            const auto t = float((at-a.at)/(b.at-a.at));
            auto result = b.pose;
            for (int j = 0; j < 3; ++j)
                if (result.mask & (1u << j)) result.pose[j] = vr_detail::blend(a.pose.pose[j], b.pose.pose[j], t);
            return result;
        }
        return frames_[count_-1].pose;
    }
};

} // namespace dw4::game
