#include "dw4/engine/scene_graph.hpp"
#include "dw4/sim_math.hpp"
#include "dw4/engine/gekko_math.hpp"
#include "dw4/engine/particles.hpp"
#include "dw4/animation_math.hpp"
#include "dw4/motion.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <tuple>
#include <type_traits>
#include <cstdio>
#include <cstdlib>

namespace dw4::engine {
namespace {

constexpr std::uint32_t kNullRef = 0xffffffffu;

// 8012D3F4: t * (b - a) + a per component, one fused multiply/add (fmadds).
Vec3f lerp(const Vec3f& a, const Vec3f& b, float t) {
    return {sim::fma(t, b.x - a.x, a.x), sim::fma(t, b.y - a.y, a.y), sim::fma(t, b.z - a.z, a.z)};
}

// 8012D59C: cubic Bezier from p0 to p1 with control points c0, c1, built from
// six 8012D3F4 steps (de Casteljau).
Vec3f bezier(const Vec3f& p0, const Vec3f& c0, const Vec3f& c1, const Vec3f& p1, float t) {
    const Vec3f a = lerp(p0, c0, t), b = lerp(c0, c1, t), c = lerp(c1, p1, t);
    return lerp(lerp(a, b, t), lerp(b, c, t), t);
}

// 8012C15C (dw4::original_quaternion_nlerp): linear blend on the shorter arc
// (b negated when the dot product is below 0), then normalized; no
// spherical weights.
Vec4f nlerp(const Vec4f& a, const Vec4f& b, float t) {
    const auto r = original_quaternion_nlerp({a.x, a.y, a.z, a.w}, {b.x, b.y, b.z, b.w}, t);
    return {r[0], r[1], r[2], r[3]};
}

// 8012BE90 (dw4::original_interpolate_rotation): polynomial slerp, nothing
// normalized. Its native boundary rejects non-finite input; such keys keep
// the first quaternion instead of throwing out of the frame.
Vec4f alchemy_slerp(const Vec4f& a, const Vec4f& b, float t) {
    try {
        const auto r = original_interpolate_rotation({a.x, a.y, a.z, a.w}, {b.x, b.y, b.z, b.w}, std::clamp(t, 0.0f, 1.0f));
        return {r[0], r[1], r[2], r[3]};
    } catch (const std::exception&) {
        return a;
    }
}

// 8012BBF4: quaternion (x, y, z, w) to a rotation matrix with zero
// translation. Row vectors as everywhere in Alchemy; this is the transpose of
// quaternion_matrix (math.cpp), with the signs of 8012BCDC / skinning.cpp.
Mat4 alchemy_quaternion_matrix(const Vec4f& q) {
    const float x2 = 2.0f * q.x, y2 = 2.0f * q.y, z2 = 2.0f * q.z;
    Mat4 m;
    m(0, 0) = 1.0f - (y2 * q.y + z2 * q.z);
    m(0, 1) = y2 * q.x - z2 * q.w;
    m(0, 2) = z2 * q.x + y2 * q.w;
    m(1, 0) = y2 * q.x + z2 * q.w;
    m(1, 1) = 1.0f - (x2 * q.x + z2 * q.z);
    m(1, 2) = z2 * q.y - x2 * q.w;
    m(2, 0) = z2 * q.x - y2 * q.w;
    m(2, 1) = z2 * q.y + x2 * q.w;
    m(2, 2) = 1.0f - (x2 * q.x + y2 * q.y);
    return m;
}

// 801292D4 (dw4::original_model_turn_basis): Rx * Ry * Rz of radians.
Mat4 alchemy_euler_matrix(const Vec3f& radians) {
    Mat4 m;
    try {
        original_model_turn_basis(m.m, {radians.x, radians.y, radians.z});
    } catch (const std::exception&) {
        m = Mat4{};
    }
    return m;
}

// The original converts 64-bit nanosecond spans to float through bits
// 18..49 (rotlwi/insrwi, then the 0x43300000 double trick, 80566D08).
float coarse_time(std::int64_t ns) { return static_cast<float>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(ns) >> 18)); }

// Key blend factor: numerator / denominator, 0 below 1e-6 (80566D4C, 80566CA0).
float blend_ratio(std::int64_t numerator, std::int64_t denominator) {
    const float d = coarse_time(denominator);
    return d >= 1e-6f ? coarse_time(numerator) / d : 0.0f;
}

template <class T>
T key_at(const std::vector<T>& list, std::size_t i, const T& fallback) {
    return list.empty() ? fallback : list[std::min(i, list.size() - 1)];
}

// One vec3 channel from key a (index i) to key b: NONE = key a, LINEAR =
// 8012D3F4, otherwise BEZIER = 8012D59C with the control points 2i and 2i+1
// of the channel's _interpolationData list (802094B8 and the rotation /
// scale parts of 80209578).
Vec3f blend_vec3(std::uint8_t method, const Vec3f& a, const Vec3f& b, const std::vector<Vec3f>& tangents,
                 std::size_t i, float alpha) {
    if (method == TransformSequence::none) return a;
    if (method == TransformSequence::linear || 2 * i + 1 >= tangents.size()) return lerp(a, b, alpha);
    return bezier(a, tangents[2 * i], tangents[2 * i + 1], b, alpha);
}

Vec3f xyz(const Vec4f& v) { return {v.x, v.y, v.z}; }

std::vector<Vec3f> vec3_list(const ObjectView& list) {
    std::vector<Vec3f> out;
    if (!list) return out;
    const auto count = list.u32(2);
    const auto data = list.memory(4);
    if (data.size() < std::size_t(count) * 12) return out;
    out.resize(count);
    for (std::uint32_t i = 0; i < count; ++i)
        out[i] = {read_f32le(data, i * 12), read_f32le(data, i * 12 + 4), read_f32le(data, i * 12 + 8)};
    return out;
}

std::vector<Vec4f> vec4_list(const ObjectView& list) {
    std::vector<Vec4f> out;
    if (!list) return out;
    const auto count = list.u32(2);
    const auto data = list.memory(4);
    if (data.size() < std::size_t(count) * 16) return out;
    out.resize(count);
    for (std::uint32_t i = 0; i < count; ++i)
        out[i] = {read_f32le(data, i * 16), read_f32le(data, i * 16 + 4), read_f32le(data, i * 16 + 8), read_f32le(data, i * 16 + 12)};
    return out;
}

std::vector<std::int64_t> long_list(const ObjectView& list) {
    std::vector<std::int64_t> out;
    if (!list) return out;
    const auto count = list.u32(2);
    const auto data = list.memory(4);
    if (data.size() < std::size_t(count) * 8) return out;
    out.resize(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint64_t lo = read_u32le(data, i * 8), hi = read_u32le(data, i * 8 + 4);
        out[i] = static_cast<std::int64_t>((hi << 32) | lo);
    }
    return out;
}

std::vector<std::uint16_t> u16_list(const ObjectView& list) {
    std::vector<std::uint16_t> out;
    if (!list) return out;
    const auto count = list.u32(2);
    const auto data = list.memory(4);
    if (data.size() < std::size_t(count) * 2) return out;
    out.resize(count);
    for (std::uint32_t i = 0; i < count; ++i) out[i] = std::uint16_t(data[i * 2] | (data[i * 2 + 1] << 8));
    return out;
}

// igCompressedAnimationSequenceQS (fields 801C2E40): quantized keys, each
// component base + value * range (801E2F08 translation, 801E2E54 quaternion);
// a key time is (value & 0x7FFF) << 23 ns, bit 15 its sign (801E2F98).
std::shared_ptr<TransformSequence> compressed_sequence(const ObjectView& input) {
    auto seq = std::make_shared<TransformSequence>();
    const auto translations = u16_list(input.ref(2));
    const auto quaternions = u16_list(input.ref(3));
    const auto times = u16_list(input.ref(4));
    const float translation_base = input.f32(5), translation_range = input.f32(6);
    const float quaternion_base = input.f32(7), quaternion_range = input.f32(8);
    auto value = [](std::uint16_t v, float base, float range) { return base + float(v) * range; };
    for (std::size_t k = 0; k + 2 < translations.size(); k += 3)
        seq->translations.push_back({value(translations[k], translation_base, translation_range),
                                     value(translations[k + 1], translation_base, translation_range),
                                     value(translations[k + 2], translation_base, translation_range)});
    for (std::size_t k = 0; k + 3 < quaternions.size(); k += 4)
        seq->rotations.push_back({value(quaternions[k], quaternion_base, quaternion_range),
                                  value(quaternions[k + 1], quaternion_base, quaternion_range),
                                  value(quaternions[k + 2], quaternion_base, quaternion_range),
                                  value(quaternions[k + 3], quaternion_base, quaternion_range)});
    for (const auto t : times) {
        const std::int64_t magnitude = std::int64_t(t & 0x7FFFu) << 23;
        seq->times.push_back((t & 0x8000u) ? -magnitude : magnitude);
    }
    seq->duration = input.i64(9);
    seq->play_mode = input.i32(10);
    // _drivenChannels (+0x38, slot 12: 1 translation, 2 quaternion) and
    // _interpolationMethod (+0x39..+0x3B, slot 13).
    seq->compressed = true;
    const auto channels = input.raw(12);
    seq->driven_channels = channels.empty() ? std::uint8_t(TransformSequence::translation | TransformSequence::quaternion) : channels[0];
    const auto methods = input.raw(13);
    for (std::size_t k = 0; k < 3 && k < methods.size(); ++k) seq->methods[k] = methods[k];
    seq->valid = !seq->times.empty();
    return seq;
}

void add_strip(std::vector<std::uint32_t>& out, const std::vector<std::uint32_t>& source, std::size_t start, std::size_t length) {
    for (std::size_t i = 2; i < length; ++i) {
        std::uint32_t a = source[start + i - 2], b = source[start + i - 1], c = source[start + i];
        if (i & 1u) std::swap(a, b);
        if (a == b || b == c || a == c) continue;
        out.push_back(a);
        out.push_back(b);
        out.push_back(c);
    }
}

} // namespace

GeometryData decode_geometry(const ObjectView& attr) {
    GeometryData g;
    try {
        const auto vertices = attr.ref(4);
        if (!vertices) { g.diagnostic = "no vertex array"; return g; }
        const auto count = vertices.u32(3);
        const auto table = vertices.memory(2);
        if (!count || table.size() < 80) { g.diagnostic = "empty vertex array"; return g; }
        const auto* document = vertices.document();
        auto stream = [&](int index) -> std::span<const std::uint8_t> {
            const auto ref = read_u32le(table, std::size_t(index) * 4);
            if (ref == kNullRef) return {};
            return document->memory(ref);
        };
        const auto positions = stream(0);
        if (positions.size() < std::size_t(count) * 12) { g.diagnostic = "short position stream"; return g; }
        g.positions.resize(count);
        g.bounds_min = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
        g.bounds_max = {-g.bounds_min.x, -g.bounds_min.y, -g.bounds_min.z};
        for (std::uint32_t i = 0; i < count; ++i) {
            auto& p = g.positions[i];
            p = {read_f32le(positions, i * 12), read_f32le(positions, i * 12 + 4), read_f32le(positions, i * 12 + 8)};
            g.bounds_min = {std::min(g.bounds_min.x, p.x), std::min(g.bounds_min.y, p.y), std::min(g.bounds_min.z, p.z)};
            g.bounds_max = {std::max(g.bounds_max.x, p.x), std::max(g.bounds_max.y, p.y), std::max(g.bounds_max.z, p.z)};
        }
        if (const auto normals = stream(1); normals.size() >= std::size_t(count) * 12) {
            g.normals.resize(count);
            for (std::uint32_t i = 0; i < count; ++i)
                g.normals[i] = {read_f32le(normals, i * 12), read_f32le(normals, i * 12 + 4), read_f32le(normals, i * 12 + 8)};
        }
        if (const auto colors = stream(2); colors.size() >= std::size_t(count) * 4) {
            g.colors.resize(count);
            for (std::uint32_t i = 0; i < count; ++i) g.colors[i] = read_u32le(colors, i * 4);
        }
        if (const auto uvs = stream(11); uvs.size() >= std::size_t(count) * 8) {
            g.texcoords.resize(std::size_t(count) * 2);
            for (std::uint32_t i = 0; i < count * 2; ++i) g.texcoords[i] = read_f32le(uvs, i * 4);
        }
        const auto format = vertices.raw(6);
        if (format.size() >= 2) {
            const std::uint32_t weights = format[1] & 0x0fu;
            const auto weight_data = vertices.memory(7);
            const auto index_data = vertices.memory(8);
            if (weights && weight_data.size() >= std::size_t(count) * 4 * weights && index_data.size() >= std::size_t(count) * weights) {
                g.weight_count = weights;
                g.weights.resize(std::size_t(count) * weights);
                for (std::size_t i = 0; i < g.weights.size(); ++i) g.weights[i] = read_f32le(weight_data, i * 4);
                g.blend_indices.assign(index_data.begin(), index_data.begin() + std::ptrdiff_t(std::size_t(count) * weights));
            }
        }
        // Source index list.
        std::vector<std::uint32_t> source;
        if (const auto index_array = attr.ref(5)) {
            const auto index_count = index_array.u32(3);
            const auto data = index_array.memory(2);
            const auto index_format = index_array.u32(4);
            if (index_format == 0 && data.size() >= std::size_t(index_count) * 2) {
                source.resize(index_count);
                for (std::uint32_t i = 0; i < index_count; ++i) source[i] = read_u16le(data, i * 2);
            } else if (data.size() >= std::size_t(index_count) * 4) {
                source.resize(index_count);
                for (std::uint32_t i = 0; i < index_count; ++i) source[i] = read_u32le(data, i * 4);
            }
        } else {
            source.resize(count);
            for (std::uint32_t i = 0; i < count; ++i) source[i] = i;
        }
        for (auto& index : source) if (index >= count) index = 0;
        const auto primitive = attr.u32(6);
        const auto primitives = attr.u32(7);
        std::vector<std::size_t> lengths;
        if (const auto length_array = attr.ref(13)) {
            const auto groups = length_array.u32(3);
            const auto data = length_array.memory(2);
            for (std::uint32_t i = 0; i < groups && (i + 1) * 4 <= data.size(); ++i) lengths.push_back(read_u32le(data, i * 4));
        }
        if (primitive == 3) {
            const std::size_t n = std::min<std::size_t>(source.size() / 3 * 3, std::size_t(primitives) * 3);
            g.indices.assign(source.begin(), source.begin() + std::ptrdiff_t(n ? n : source.size() / 3 * 3));
        } else if (primitive == 4) {
            if (lengths.empty()) lengths.push_back(source.size());
            std::size_t start = 0;
            for (auto length : lengths) {
                if (start + length > source.size()) break;
                add_strip(g.indices, source, start, length);
                start += length;
            }
        } else if (primitive == 5) {
            if (lengths.empty()) lengths.push_back(source.size());
            std::size_t start = 0;
            for (auto length : lengths) {
                if (start + length > source.size()) break;
                for (std::size_t i = 2; i < length; ++i) {
                    g.indices.push_back(source[start]);
                    g.indices.push_back(source[start + i - 1]);
                    g.indices.push_back(source[start + i]);
                }
                start += length;
            }
        } else {
            g.diagnostic = "unsupported primitive " + std::to_string(primitive);
            return g;
        }
        g.valid = !g.indices.empty();
    } catch (const std::exception& error) {
        g.diagnostic = error.what();
        g.valid = false;
    }
    return g;
}

namespace {
// The original node clock: ((time >> 18) as float * scale) << 18.
std::int64_t scaled_time(std::int64_t now, float scale) {
    const auto coarse = static_cast<std::uint32_t>(static_cast<std::uint64_t>(now) >> 18);
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(sim::to_i64(static_cast<float>(coarse) * scale)) << 18);
}
} // namespace

std::int64_t NodeAnim::time(std::int64_t now) {
    // 803113E0: the first visit starts the clock at `start` (803111A0).
    if (first) {
        bias = start - scaled_time(now, scale);
        before = now;
        first = false;
    }
    if (fixed != 0) return fixed;
    // 80311230: the play time counts real time; a step longer than two
    // frames advances the clock by two frames only.
    const std::int64_t step = now - before;
    played += step;
    constexpr std::int64_t two_frames = 33333333;
    if (step > two_frames) bias -= step - two_frames;
    before = now;
    std::int64_t t = scaled_time(now, scale) + bias;
    if (t < loop_end || loop_end <= 0) return t;
    while (t > loop_end) t -= loop_end;
    t += loop_start;
    bias = t - scaled_time(now, scale);
    return t;
}

std::int64_t ParticleTimerState::visit(std::int64_t now) {
    // 8031A0A4 (0x8031A0D0..0x8031A150): 64-bit arithmetic that wraps.
    const auto u = [](std::int64_t v) { return static_cast<std::uint64_t>(v); };
    if (time == -1) bias = now;
    if (!running) bias = static_cast<std::int64_t>(u(bias) + (u(now) - u(time)));
    time = now;
    return static_cast<std::int64_t>(u(time) - u(bias));
}

std::int64_t ParticleTimerState::peek(std::int64_t now) const {
    ParticleTimerState copy = *this;
    return copy.visit(now);
}

namespace {

// pi / 180 as loaded by 80208084 / 80209578 (80566D3C).
constexpr float kDegreesToRadians = 0.0174532925f;
static_assert(std::bit_cast<std::uint32_t>(kDegreesToRadians) == 0x3C8EFA35u);

// The tail of 80208084 / 80209578. A rotated matrix turns about _center:
// translation = centre - centre * R (8012D434). The translation channel then
// adds its key, and the scale channel scales rows 0..2 (80128F88), so the
// scale applies before the rotation and does not scale the centre term.
void turn_about_center(Mat4& m, const Vec3f& center) {
    const Vec3f turned{center.x * m(0, 0) + center.y * m(1, 0) + center.z * m(2, 0),
                       center.x * m(0, 1) + center.y * m(1, 1) + center.z * m(2, 1),
                       center.x * m(0, 2) + center.y * m(1, 2) + center.z * m(2, 2)};
    m(3, 0) = center.x - turned.x;
    m(3, 1) = center.y - turned.y;
    m(3, 2) = center.z - turned.z;
}

void add_translation(Mat4& m, const Vec3f& t) {
    m(3, 0) += t.x;
    m(3, 1) += t.y;
    m(3, 2) += t.z;
}

void scale_rows(Mat4& m, const Vec3f& s) {
    for (int c = 0; c < 4; ++c) {
        m(0, c) *= s.x;
        m(1, c) *= s.y;
        m(2, c) *= s.z;
    }
}

} // namespace

Mat4 TransformSequence::key(std::size_t index) const {
    Mat4 m;
    if (compressed) {
        // 801E32B8 before the first / after the last key: 8012BBF4 of the
        // raw key, then 80128D90 sets the translation.
        if (driven_channels & quaternion) m = alchemy_quaternion_matrix(key_at(rotations, index, Vec4f{0, 0, 0, 1}));
        if (driven_channels & translation) {
            const Vec3f t = key_at(translations, index, Vec3f{});
            m(3, 0) = t.x;
            m(3, 1) = t.y;
            m(3, 2) = t.z;
        }
        return m;
    }
    // 80208084: the stored key (quaternions are not normalized).
    if (driven_channels & quaternion) {
        m = alchemy_quaternion_matrix(key_at(rotations, index, Vec4f{0, 0, 0, 1}));
        turn_about_center(m, center);
    } else if (driven_channels & euler) {
        m = alchemy_euler_matrix(xyz(key_at(rotations, index, Vec4f{})) * kDegreesToRadians);
        turn_about_center(m, center);
    }
    if (driven_channels & translation) add_translation(m, key_at(translations, index, Vec3f{}));
    if (driven_channels & scale) scale_rows(m, key_at(scales, index, Vec3f{1, 1, 1}));
    return m;
}

Mat4 TransformSequence::blend(std::size_t i, std::size_t j, float alpha) const {
    Mat4 m;
    if (driven_channels & quaternion) {
        // 80209858 / QS 801E36F0: NONE = key i, SLERP = 8012BE90, otherwise
        // (LINEAR, BEZIER) the normalized linear blend 8012C15C.
        const Vec4f a = key_at(rotations, i, Vec4f{0, 0, 0, 1});
        Vec4f q = a;
        if (methods[1] == slerp) q = alchemy_slerp(a, key_at(rotations, j, Vec4f{0, 0, 0, 1}), alpha);
        else if (methods[1] != none) q = nlerp(a, key_at(rotations, j, Vec4f{0, 0, 0, 1}), alpha);
        m = alchemy_quaternion_matrix(q);
        if (!compressed) turn_about_center(m, center);
    } else if ((driven_channels & euler) && !compressed) {
        // Euler degrees, interpolated like a vec3 channel (method +0x4A).
        const Vec3f e = blend_vec3(methods[1], xyz(key_at(rotations, i, Vec4f{})), xyz(key_at(rotations, j, Vec4f{})),
                                   rotation_tangents, i, alpha);
        m = alchemy_euler_matrix(e * kDegreesToRadians);
        turn_about_center(m, center);
    }
    if (driven_channels & translation) {
        // 802094B8 / QS 801E3C20. This QS version serializes no translation
        // control points (no +0x40 list), so its BEZIER falls back to LINEAR.
        const Vec3f t = blend_vec3(methods[0], key_at(translations, i, Vec3f{}), key_at(translations, j, Vec3f{}),
                                   translation_tangents, i, alpha);
        if (compressed) {
            m(3, 0) = t.x;
            m(3, 1) = t.y;
            m(3, 2) = t.z;
        } else {
            add_translation(m, t);
        }
    }
    if ((driven_channels & scale) && !compressed)
        scale_rows(m, blend_vec3(methods[2], key_at(scales, i, Vec3f{1, 1, 1}), key_at(scales, j, Vec3f{1, 1, 1}),
                                 scale_tangents, i, alpha));
    return m;
}

// 80209B74 (igTransformSequence1_5) and 801E2FF0 (QS): the sequence time is
// time - _keyframeTimeOffset (QS: no offset). Inside [first key, first key +
// _animationDuration] the time is used as is, so the end itself evaluates the
// last key; the play mode applies only beyond the end: REPEAT and LOOP wrap
// by the duration, BOUNCE runs back on odd passes, CLAMP holds the last key.
// Before the first key (or for an unknown play mode) key 0 applies. Between
// the last key and the end, LOOP blends the last key into key 0; the other
// modes hold the last key.
Mat4 TransformSequence::evaluate(std::int64_t time) const {
    if (!valid || times.empty()) return Mat4{};
    const std::size_t count = times.size();
    const std::int64_t t = compressed ? time : time - time_offset;
    std::int64_t first = times.front(), last = times.back(), end = first + duration;
    if (uniform && !compressed) {
        // _uniformTimeEnabled: keys every times[0] from 0; the last key time
        // counts the _quatList keys (80209BFC).
        first = 0;
        last = times.front() * (static_cast<std::int64_t>(rotations.size()) - 1);
        end = duration;
    }
    // 80209C58: no duration evaluates key 0. (QS has no such test; its
    // division by a zero duration is undefined, so it gets the same answer.)
    if (duration == 0) return key(0);
    std::int64_t at = t;
    if (t > end) {
        const std::int64_t passes = (t - first) / duration, rest = (t - first) % duration; // 802077D0
        switch (play_mode) {
        case bounce: at = (passes & 1) ? end - rest : first + rest; break;
        case repeat:
        case loop: at = first + rest; break;
        case clamp: return key(count - 1);
        default: return key(0);
        }
    } else if (t < first) {
        return key(0);
    }
    if (at > last) {
        if (play_mode != loop) return key(count - 1);
        if (uniform && !compressed) {
            const float step = coarse_time(times.front());
            const float alpha = step >= 1e-6f ? static_cast<float>(std::fmod(double(coarse_time(at)), double(step))) / step : 0.0f;
            return blend(count - 1, 0, alpha);
        }
        return blend(count - 1, 0, blend_ratio(at - last, end - last));
    }
    if (uniform && !compressed) {
        // 80209AC0: key index = truncated time / spacing, blend = the
        // remainder (800A2CB4 fmod) / spacing.
        const float step = coarse_time(times.front()), x = coarse_time(at);
        if (!(step > 0.0f)) return key(0);
        const auto i = static_cast<std::size_t>(sim::to_i64(std::max(0.0f, std::trunc(x / step))));
        return blend(i, i + 1, static_cast<float>(std::fmod(double(x), double(step))) / step);
    }
    if (count < 2) return key(0);
    // 80209900 / 801E34C8: the first key j >= 1 whose time is not before the
    // sequence time; the blend runs from key j - 1.
    std::size_t j = 1;
    while (j + 1 < count && times[j] < at) ++j;
    return blend(j - 1, j, blend_ratio(at - times[j - 1], times[j] - times[j - 1]));
}

bool TransformSequence::wrap_continuous() const {
    // LOOP blends the last key into key 0 between the last key and the end
    // (reaching key 0 at the end itself), except with uniform keys, whose
    // blend follows the key spacing instead of the end, and without time
    // after the last key; REPEAT holds the last key up to the end and goes
    // on at key 0. Otherwise the wrap is continuous when the two keys place
    // alike (a full turn, a path back to its start).
    if (times.empty()) return true;
    if (play_mode == loop && !(uniform && !compressed)) {
        const std::int64_t after_last = times.front() + duration - times.back();
        if (after_last > 0 && blend_ratio(after_last, after_last) == 1.0f) return true;
    }
    const Mat4 a = key(0), b = key(times.size() - 1);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            if (std::abs(a(i, j) - b(i, j)) > 1e-3f) return false;
    for (int j = 0; j < 3; ++j)
        if (std::abs(a(3, j) - b(3, j)) > 1e-2f) return false;
    return true;
}

std::uint32_t TransformSequence::phase(std::int64_t time) const {
    // The time arithmetic of evaluate() (which stays the only source of the
    // matrix). Before the first key key 0 is held and after a CLAMP end the
    // last key, both where the pass itself starts / ends: no jump there.
    if (!valid || times.empty() || duration == 0) return 0;
    const std::size_t count = times.size();
    const std::int64_t t = compressed ? time : time - time_offset;
    std::int64_t first = times.front(), last = times.back(), end = first + duration;
    if (uniform && !compressed) {
        first = 0;
        last = times.front() * (static_cast<std::int64_t>(rotations.size()) - 1);
        end = duration;
    }
    constexpr std::uint32_t kUnknownMode = 0xFFFFFFFFu;
    std::uint32_t passes = 0;
    std::int64_t at = t;
    if (t > end) {
        const std::int64_t whole = (t - first) / duration, rest = (t - first) % duration;
        switch (play_mode) {
        case bounce: at = (whole & 1) ? end - rest : first + rest; break; // runs back: continuous
        case repeat:
        case loop:
            at = first + rest;
            // (Only a wrap that jumps counts: LOOP's blend into key 0, a
            // REPEAT whose end key places as its first one.)
            if (!wrap_continuous()) passes = static_cast<std::uint32_t>(whole);
            break;
        case clamp: at = std::max(end, last + 1); break; // past the last key: it is held
        default: return kUnknownMode;                     // key 0
        }
    } else if (t < first) {
        at = first; // key 0, as the first key itself
    }
    const bool stepped = ((driven_channels & translation) && methods[0] == none) ||
                         (((driven_channels & quaternion) || ((driven_channels & euler) && !compressed)) && methods[1] == none) ||
                         ((driven_channels & scale) && !compressed && methods[2] == none);
    if (!stepped) return passes * 0x9E3779B1u;
    // The key a stepped channel holds (blend()'s first key).
    std::uint32_t held = 0;
    if (at > last) {
        held = static_cast<std::uint32_t>(count - 1);
    } else if (uniform && !compressed) {
        const float step = coarse_time(times.front()), x = coarse_time(at);
        if (step > 0.0f) held = static_cast<std::uint32_t>(sim::to_i64(std::max(0.0f, std::trunc(x / step))));
    } else if (count >= 2) {
        std::size_t j = 1;
        while (j + 1 < count && times[j] < at) ++j;
        held = static_cast<std::uint32_t>(j - 1);
    }
    return passes * 0x9E3779B1u + held + 1;
}

void Node::set_child_enabled(std::size_t index, bool enabled) {
    const std::size_t word = index / 32;
    if (word >= mask.size()) mask.resize(word + 1, 0);
    if (enabled) mask[word] |= 1u << (index % 32);
    else mask[word] &= ~(1u << (index % 32));
}

void Node::set_all_children(bool enabled) {
    for (std::size_t i = 0; i < children.size(); ++i) set_child_enabled(i, enabled);
}

Node* Node::select_lod(float d2) {
    const auto current = [this]() -> Node* {
        return lod_child >= 0 && std::size_t(lod_child) < children.size() ? children[std::size_t(lod_child)] : nullptr;
    };
    // 0x801F79B4..0x801F79D4: inside [_lastLower, _lastUpper) the cached
    // child stays (fcmpo: a NaN distance falls through to the search).
    if (d2 >= lod_lower && d2 < lod_upper) return current();
    const auto count = static_cast<std::int32_t>(lod_ranges.size());
    const auto range = [&](std::int32_t i) { return i >= 0 && i < count ? lod_ranges[std::size_t(i)] : 0.0f; };
    std::int32_t index{}, next{};
    if (d2 >= lod_lower) {
        // 0x801F7A34: upward from _lastIndex + 2 while the range is reached.
        next = lod_index + 2;
        while (next < count && d2 >= lod_ranges[std::size_t(next)]) ++next;
        index = next - 1;
    } else {
        // 0x801F7A04: downward from _lastIndex while the range is above.
        index = lod_index;
        while (index >= 0 && d2 < lod_ranges[std::size_t(index)]) --index;
        next = index + 1;
    }
    lod_index = index;
    if (index < 0) {
        lod_lower = 0.0f; // 0x801F7B10 (r2-0x7580 = 0.0)
        lod_child = -1;
    } else {
        lod_lower = range(index);
        lod_child = index < static_cast<std::int32_t>(children.size()) ? index : -1; // 0x801F7A84
    }
    // 0x801F7B48: FLT_MAX (0x8055DE2C) past the last range.
    lod_upper = next >= count ? std::numeric_limits<float>::max() : range(next);
    // 0x801F7B68..0x801F7C98: the hysteresis h widens the band to
    // ((sqrt(lower) - h)^2, (sqrt(upper) + h)^2).
    const auto hysteresis = static_cast<std::int32_t>(lod_hysteresis.size());
    if (hysteresis) {
        if (index >= 0 && index < hysteresis) {
            const float r = lod_lower > 0.0f ? std::sqrt(lod_lower) : lod_lower;
            const float h = lod_hysteresis[std::size_t(index)];
            lod_lower = lod_lower + (h * h - 2.0f * h * r);
        }
        if (next < hysteresis) {
            const float r = lod_upper > 0.0f ? std::sqrt(lod_upper) : lod_upper;
            const float h = lod_hysteresis[std::size_t(next)];
            lod_upper = lod_upper + (h * h + 2.0f * h * r);
        }
    }
    return current();
}

void Node::reset_lod() {
    lod_child = -1;
    lod_index = -1;
    lod_lower = lod_upper = 0.0f;
}

TextureSampler texture_sampler(const ObjectView& texture) {
    TextureSampler s;
    if (!texture) return s;
    // igTextureAttr::apply (0x800C3684..0x800C36B4) pushes _wrapS/_wrapT
    // (800FF6F4), _minFilter (800FF634) and _magFilter (800FF67C) into the
    // visual context's texture record; 800FE744 turns the IG wraps into GX
    // ones through 80490984 = {CLAMP, REPEAT, CLAMP, REPEAT}: GX never mirrors.
    const auto wrap = [](std::int32_t v) { return v >= 0 && v < 4 ? int(v & 1) : 1; };
    s.wrap_s = wrap(texture.i32(7, 1));
    s.wrap_t = wrap(texture.i32(8, 1));
    const auto image = texture.ref(12);
    // Palette images: the format table 804906A4 (+12) marks the IG formats
    // 1, 4 and 6 (GX C8 with the built-in TLUTs 804F887C) and the indexed
    // 0x10000 / 0x10001 / 0x10002 with their igClut (GX C8 / C4 / C14X2;
    // the game's indexed8 images are 0x10000). For them 800FE744 skips
    // GXInitTexObj (0x800FED84) and zeroes the TLUT stamp +152 (0x800FED94),
    // so the bind loop 800FCA9C rebuilds the object right after it with
    // GXInitTexObjCI (802563C4 at 0x800FCC34 / 0x800FCD4C; the stamp never
    // matches the generation, which starts at 1, 0x800FC6F8). That is
    // GXInitTexObj 80256178 with its defaults: mag
    // LINEAR (0x802561DC), min LINEAR (0x8025628C) or, mipmapped,
    // LIN_MIP_NEAR (0xA0, 0x80256204). The GXInitTexObjLOD of 800FE744
    // (0x800FEE50) ran before and is lost, so the attribute filters never
    // reach a palette texture; the wraps do.
    const auto format = image ? image.u32(11) : 0u;
    const bool palette = format == 1 || format == 4 || format == 6 || format == 0x10000 || format == 0x10001 || format == 0x10002;
    if (palette) {
        // Mipmapped: record +60 = _imageCount - 1 (0x800FE15C) or, with
        // _mipmapMode 1, the generated levels log2(min(w, h)) (0x800FE288).
        const auto w = image.u32(2), h = image.u32(3);
        const bool mipmapped = texture.i32(15, 1) > 1 || (texture.i32(10) == 1 && std::min(w, h) >= 2);
        s.mag_filter = 1;
        s.min_filter = mipmapped ? 4 : 1; // LINEAR_MIPMAP_NEAREST : LINEAR
    } else {
        // GXInitTexObjLOD (0x800FEE50) with the attribute filters, min
        // through 80414A40, mag through 80414A58.
        s.mag_filter = texture.i32(5, 1);
        s.min_filter = texture.i32(6, 1);
    }
    return s;
}

const Attribute* SceneCache::attribute(const ObjectView& view) {
    if (!view) return nullptr;
    const Key key{view.document(), view.reference()};
    if (auto found = attributes_.find(key); found != attributes_.end()) return found->second.get();
    auto owned = std::make_unique<Attribute>();
    fill_attribute(*owned, view);
    auto* raw = owned.get();
    attributes_.emplace(key, std::move(owned));
    return raw;
}

void SceneCache::reset_edited_attributes(const std::set<const Attribute*>& keep) {
    for (auto it = edited_.begin(); it != edited_.end();) {
        const auto found = attributes_.find({it->first, it->second});
        if (found == attributes_.end()) {
            it = edited_.erase(it);
            continue;
        }
        if (!keep.contains(found->second.get())) {
            *found->second = Attribute{};
            fill_attribute(*found->second, ObjectView(it->first, it->second));
            it = edited_.erase(it);
        } else {
            ++it;
        }
    }
}

void SceneCache::fill_attribute(Attribute& target, const ObjectView& view) {
    Attribute* a = &target;
    a->object = view;
    const auto& type = view.type();
    if (type == "igGeometryAttr1_5" || view.is_a("igGeometryAttr")) {
        a->kind = AttrKind::geometry;
    } else if (type == "igTextureBindAttr") {
        a->kind = AttrKind::texture_bind;
        a->unit = view.i32(5);
        a->texture = view.ref(4);
        if (a->texture) {
            a->image = a->texture.ref(12);
            a->sampler = texture_sampler(a->texture);
        }
    } else if (type == "igTextureStateAttr") {
        a->kind = AttrKind::texture_state;
        a->enabled = view.boolean(4);
        a->unit = view.i32(5);
    } else if (type == "igTextureMatrixStateAttr") {
        a->kind = AttrKind::texture_matrix_state;
        a->enabled = view.boolean(4);
        a->unit = view.i32(5);
    } else if (type == "igColorAttr") {
        a->kind = AttrKind::color;
        a->color = view.vec4(4).value_or(Vec4f{1, 1, 1, 1});
    } else if (type == "igMaterialAttr") {
        a->kind = AttrKind::material;
        a->f0 = view.f32(4);
        a->color = view.vec4(5).value_or(Vec4f{1, 1, 1, 1});
        a->ambient = view.vec4(6).value_or(Vec4f{0.2f, 0.2f, 0.2f, 1});
        a->emission = view.vec4(7).value_or(Vec4f{0, 0, 0, 1});
        a->specular = view.vec4(8).value_or(Vec4f{0, 0, 0, 1});
        a->e0 = view.i32(9);
    } else if (type == "igBlendFunctionAttr") {
        a->kind = AttrKind::blend_function;
        a->e0 = view.i32(4, 4);
        a->e1 = view.i32(5, 5);
        a->e2 = view.i32(6, 0);
    } else if (type == "igBlendStateAttr") {
        a->kind = AttrKind::blend_state;
        a->enabled = view.boolean(4);
    } else if (type == "igAlphaFunctionAttr") {
        a->kind = AttrKind::alpha_function;
        a->e0 = view.i32(4, 7);
        a->f0 = view.f32(5);
    } else if (type == "igAlphaStateAttr") {
        a->kind = AttrKind::alpha_state;
        a->enabled = view.boolean(4);
    } else if (type == "igDepthStateAttr") {
        a->kind = AttrKind::depth_state;
        a->enabled = view.boolean(4, true);
    } else if (type == "igDepthWriteStateAttr") {
        a->kind = AttrKind::depth_write_state;
        a->enabled = view.boolean(4, true);
    } else if (type == "igDepthFunctionAttr") {
        a->kind = AttrKind::depth_function;
        a->e0 = view.i32(4, 3);
    } else if (type == "igCullFaceAttr") {
        a->kind = AttrKind::cull_face;
        a->enabled = view.boolean(4);
        a->e0 = view.i32(5, 0); // 0 BACK, 1 FRONT (0x8048F570)
    } else if (type == "igLightingStateAttr") {
        a->kind = AttrKind::lighting_state;
        a->enabled = view.boolean(4);
    } else if (type == "igLightStateAttr") {
        a->kind = AttrKind::light_state;
        a->texture = view.ref(4); // the igLightAttr
        a->enabled = view.boolean(5);
        a->light = attribute(view.ref(4));
    } else if (type == "igLightAttr") {
        a->kind = AttrKind::light;
        a->e0 = view.i32(4);
        a->ambient = view.vec4(7).value_or(Vec4f{});
        a->color = view.vec4(8).value_or(Vec4f{1, 1, 1, 1});
        a->specular = view.vec4(9).value_or(Vec4f{});
        const auto direction = view.vec3(10).value_or(Vec3f{0, 0, -1});
        const auto position = view.vec3(6).value_or(Vec3f{});
        a->matrix(0, 0) = direction.x;
        a->matrix(0, 1) = direction.y;
        a->matrix(0, 2) = direction.z;
        a->matrix(1, 0) = position.x;
        a->matrix(1, 1) = position.y;
        a->matrix(1, 2) = position.z;
    } else if (type == "igFogAttr") {
        a->kind = AttrKind::fog;
        a->e0 = view.i32(4);
        a->f0 = view.f32(5);
        a->f1 = view.f32(6);
        a->emission = Vec4f{view.f32(7), 0, 0, 0};
        a->color = view.vec4(8).value_or(Vec4f{1, 1, 1, 1});
    } else if (type == "igFogStateAttr") {
        a->kind = AttrKind::fog_state;
        a->enabled = view.boolean(4);
    } else if (type == "igShadeModelAttr") {
        a->kind = AttrKind::shade_model;
        a->e0 = view.i32(4);
    } else if (type == "igModelViewMatrixAttr") {
        a->kind = AttrKind::model_view_matrix;
        a->matrix = view.mat4(4).value_or(Mat4{});
    } else if (type == "igProjectionMatrixAttr") {
        a->kind = AttrKind::projection_matrix;
        a->matrix = view.mat4(4).value_or(Mat4{});
    } else if (type == "igViewportAttr") {
        a->kind = AttrKind::viewport;
        a->viewport[0] = view.i32(4);
        a->viewport[1] = view.i32(5);
        a->viewport[2] = view.i32(6);
        a->viewport[3] = view.i32(7);
    } else if (type == "igColorMaskAttr") {
        a->kind = AttrKind::color_mask;
        for (int i = 0; i < 4; ++i) a->mask[i] = view.boolean(std::uint16_t(4 + i), true);
    } else if (type == "igVertexBlendStateAttr") {
        a->kind = AttrKind::vertex_blend_state;
        a->enabled = view.boolean(4);
    } else if (type == "igNormalizeNormalsStateAttr") {
        a->kind = AttrKind::normalize_normals;
        a->enabled = view.boolean(4);
    } else if (type == "igTextureCoordSourceAttr") {
        // Fields (registration 800AEFF4, size 0x18): [4] _source (+0xC),
        // [5] the texture coordinate set (+0x10), [6] _unit (+0x14). The
        // apply (800C3AA0 -> 800FF8F8 -> 800FF8D8) stores them per unit in
        // the visual context (+0x1FC / +0x23C) for the texgen setup 800FCEA8.
        a->kind = AttrKind::texcoord_source;
        a->e0 = view.i32(4);
        a->e1 = view.i32(5);
        a->unit = view.i32(6);
    }
}

Node* SceneCache::find(const IgbDocument* document, std::uint32_t reference) const {
    const auto found = nodes_.find(Key{document, reference});
    return found == nodes_.end() ? nullptr : found->second.get();
}

void SceneCache::release_document(const IgbDocument* document) {
    for (auto it = attributes_.begin(); it != attributes_.end();) {
        if (it->first.document == document) {
            geometry_.erase(it->second.get());
            it = attributes_.erase(it);
        } else ++it;
    }
    for (auto it = nodes_.begin(); it != nodes_.end();) {
        if (it->first.document == document) it = nodes_.erase(it);
        else ++it;
    }
    // The edited keys go too: a later document may take this one's address
    // (a stage loaded again), whose attributes nobody edited (round J: a stale
    // key named an attribute of the next stage as edited in the tick state, on
    // one member only; S2's visits after a fork).
    for (auto it = edited_.begin(); it != edited_.end();) {
        if (it->first == document) it = edited_.erase(it);
        else ++it;
    }
}

Node* SceneCache::node(const IgbDocument* document, std::uint32_t reference) {
    const Key key{document, reference};
    if (auto found = nodes_.find(key); found != nodes_.end()) return found->second.get();
    auto owned = std::make_unique<Node>();
    Node* n = owned.get();
    nodes_.emplace(key, std::move(owned));
    const ObjectView view(document, reference);
    n->object = view;
    n->name = std::string(view.str(2));
    const auto& type = view.type();
    // igNode [3] _bound: only igAABox volumes occur (an igAABox's [2] _min
    // and [3] _max).
    if (view.is_a("igNode"))
        if (const auto bound = view.ref(3); bound && bound.is_a("igAABox")) {
            n->has_bound = true;
            n->bound_min = bound.vec3(2).value_or(Vec3f{});
            n->bound_max = bound.vec3(3).value_or(Vec3f{});
        }
    auto children_from = [&](std::uint16_t slot) {
        for (const auto& child : view.list(slot))
            if (child && child.is_a("igNode")) n->children.push_back(node(child.document(), child.reference()));
    };
    auto attributes_from = [&](std::uint16_t slot, std::vector<const Attribute*>& out) {
        for (const auto& item : view.list(slot))
            if (item) if (const auto* a = attribute(item)) out.push_back(a);
    };
    if (type == "ParticleTimer") {
        // An igGeometry whose attributes are igParticleAttr draws; [11]
        // _timeRunning (the only stored timer field).
        n->kind = NodeKind::particle_timer;
        children_from(7);
        for (const auto& attr : view.list(8))
            if (attr && attr.type() == "igParticleAttr") n->particles.push_back(attr);
        n->timer.running = view.boolean(11, true);
    } else if (view.is_a("igGeometry")) {
        n->kind = NodeKind::geometry;
        std::vector<const Attribute*> attrs;
        attributes_from(8, attrs);
        for (const auto* a : attrs) {
            if (a->kind == AttrKind::geometry) n->geometries.push_back(a);
            else n->attributes.push_back(a);
        }
        children_from(7);
    } else if (type == "igLightSet") {
        n->kind = NodeKind::light_set;
        attributes_from(7, n->attributes);
    } else if (view.is_a("igSwitch")) {
        n->kind = NodeKind::switch_node;
        children_from(7);
        if (const auto mask = view.ref(8)) {
            const auto data = mask.memory(4);
            for (std::size_t i = 0; i + 4 <= data.size(); i += 4) n->mask.push_back(read_u32le(data, i));
        }
    } else if (type == "beCopyModelCtrl2") {
        n->kind = NodeKind::copy_model;
        children_from(7);
        if (auto m = view.mat4(8)) { n->matrix = *m; n->has_matrix = true; }
        if (const auto source = view.ref(12)) n->copy_source = node(source.document(), source.reference());
    } else if (view.is_a("beNodeAnim")) {
        n->kind = NodeKind::node_anim;
        children_from(7);
        NodeAnim anim;
        anim.start = view.i64(8);
        anim.loop_start = view.i64(9);
        anim.loop_end = view.i64(10);
        anim.fixed = view.i64(11);
        anim.first = view.boolean(12);
        anim.scale = view.f32(14, 1.0f);
        anim.bias = view.i64(15);
        anim.before = view.i64(16);
        anim.played = view.i64(17);
        if (view.is_a("beLoadingNode")) {
            anim.loading = true;
            anim.lock = view.i64(18);
            anim.play_limit = view.i64(19);
        }
        n->anim = anim;
    } else if (view.is_a("beModelCtrlNode2")) {
        n->kind = NodeKind::model_node;
        children_from(7);
        if (auto m = view.mat4(8)) { n->matrix = *m; n->has_matrix = true; }
        n->time_scale = view.f32(13, 1.0f);
        n->time_bias = view.i64(14);
    } else if (view.is_a("igTransform")) {
        n->kind = NodeKind::transform;
        children_from(7);
        if (auto m = view.mat4(8)) { n->matrix = *m; n->has_matrix = true; }
        n->texture_transform = (view.i32(9) & 8) != 0;
        if (const auto input = view.ref(11); input && input.is_a("igTransformSequence")) {
            auto seq = std::make_shared<TransformSequence>();
            seq->translations = vec3_list(input.ref(2));
            seq->rotations = vec4_list(input.ref(3));
            seq->scales = vec3_list(input.ref(4));
            seq->uniform = !input.raw(7).empty() && input.raw(7)[0] != 0;
            seq->play_mode = input.i32(8);
            seq->center = input.vec3(10).value_or(Vec3f{});
            seq->times = long_list(input.ref(11));
            seq->translation_tangents = vec3_list(input.ref(12));
            seq->rotation_tangents = vec3_list(input.ref(13));
            seq->scale_tangents = vec3_list(input.ref(14));
            seq->driven_channels = input.raw(15).empty() ? std::uint8_t(0) : input.raw(15)[0];
            const auto methods = input.raw(16);
            for (std::size_t k = 0; k < 3 && k < methods.size(); ++k) seq->methods[k] = methods[k];
            seq->time_offset = input.i64(17);
            seq->duration = input.i64(18);
            seq->valid = !seq->times.empty();
            n->sequence = std::move(seq);
        } else if (input && input.is_a("igCompressedAnimationSequenceQS")) {
            n->sequence = compressed_sequence(input);
        }
    } else if (view.is_a("igBillboard")) {
        n->kind = NodeKind::billboard;
        n->billboard_mode = view.i32(8);
        n->billboard_axis = view.vec3(9).value_or(Vec3f{0, 0, 1});
        n->billboard_center = view.vec3(10).value_or(Vec3f{});
        children_from(7);
    } else if (view.is_a("igBlendMatrixSelect")) {
        n->kind = NodeKind::blend_matrix_select;
        attributes_from(8, n->attributes);
        children_from(7);
        if (const auto list = view.ref(10)) {
            const auto data = list.memory(4);
            const auto count = list.u32(2);
            for (std::uint32_t i = 0; i < count && (i + 1) * 4 <= data.size(); ++i)
                n->blend_indices.push_back(static_cast<std::int32_t>(read_u32le(data, i * 4)));
        }
    } else if (view.is_a("igModelViewMatrixBoneSelect")) {
        n->kind = NodeKind::bone_select;
        n->bone_index = view.i32(8, -1);
        children_from(7);
    } else if (view.is_a("igActor")) {
        n->kind = NodeKind::actor;
        children_from(7);
        if (auto m = view.mat4(14)) n->actor_matrix = *m;
        if (const auto appearance = view.ref(11)) {
            if (const auto skin = appearance.ref(3))
                if (const auto graph = skin.ref(3)) n->appearance_roots.push_back(node(graph.document(), graph.reference()));
            for (const auto& skin : appearance.list(4))
                if (skin) if (const auto graph = skin.ref(3)) n->appearance_roots.push_back(node(graph.document(), graph.reference()));
            for (const auto& extra : appearance.list(7))
                if (extra && extra.is_a("igNode")) n->appearance_roots.push_back(node(extra.document(), extra.reference()));
        }
    } else if (view.is_a("igLod")) {
        n->kind = NodeKind::lod;
        children_from(7);
        const auto floats = [&](std::uint16_t slot, std::vector<float>& out) {
            if (const auto list = view.ref(slot)) {
                const auto data = list.memory(4);
                const auto count = list.u32(2);
                for (std::uint32_t i = 0; i < count && (i + 1) * 4 <= data.size(); ++i) out.push_back(read_f32le(data, i * 4));
            }
        };
        floats(8, n->lod_ranges);
        floats(14, n->lod_hysteresis); // no shipped igLod has one (players: [0, 0, 10000] / [0, 0])
        n->lod_center = view.vec3(13).value_or(Vec3f{});
    } else if (view.is_a("igAttrSet")) {
        n->kind = NodeKind::attr_set;
        attributes_from(8, n->attributes);
        children_from(7);
    } else if (view.is_a("igCamera")) {
        n->kind = NodeKind::camera;
    } else if (type == "igProjectiveShadowShader") {
        n->kind = NodeKind::shadow_shader;
        children_from(7);
    } else if (type == "igTransformRecorder") {
        n->kind = NodeKind::transform_recorder;
        children_from(7);
    } else if (type == "igLightStateSet") {
        // A group whose light states ([8]) switch lights on for its children.
        n->kind = NodeKind::light_state_set;
        children_from(7);
        attributes_from(8, n->attributes);
    } else if (type == "beResetNode") {
        // 802C0B64: an igGroup (parent meta 801BF938, 36 bytes) with the
        // flags _isResetTime ([8], +0x20) and _isResetRotAndScale ([9],
        // +0x21) of the field table 804CFFC4. Only stagBS04 has them
        // (f_devl1e, f_devl1f2, f_devl1f3; all [8] 0, [9] 1).
        n->kind = NodeKind::reset_node;
        children_from(7);
        n->reset_time = view.boolean(8);
        n->reset_rot_scale = view.boolean(9);
    } else if (view.is_a("igGroup")) {
        n->kind = NodeKind::group;
        children_from(7);
    }
    return n;
}

const GeometryData* SceneCache::geometry(const Attribute* attribute) {
    if (!attribute) return nullptr;
    if (auto found = geometry_.find(attribute); found != geometry_.end()) return found->second.get();
    auto data = std::make_unique<GeometryData>(decode_geometry(attribute->object));
    auto* raw = data.get();
    geometry_.emplace(attribute, std::move(data));
    return raw;
}

namespace {
void apply(const Attribute* a, RenderState& s, Mat4& model) {
    switch (a->kind) {
    case AttrKind::texture_bind:
        if (a->unit == 0) s.texture = a;
        break;
    case AttrKind::texture_state:
        if (a->unit == 0 && !s.texture_forced) s.texture_enabled = a->enabled;
        break;
    case AttrKind::color: s.color = a->color; break;
    case AttrKind::material:
        s.diffuse = a->color;
        s.ambient = a->ambient;
        s.emission = a->emission;
        break;
    case AttrKind::blend_function:
        // igBlendFunctionAttr apply 800BD510 hands only _src (+0xC) and _dst
        // (+0x10) to the visual context (800F8E90 stores them at +0x48C /
        // +0x490). _equation (+0x14; IG_GFX_BLEND_EQUATION ADD 0, SUBTRACT
        // 1, REVERSE_SUBTRACT 2, enum 0x8048A578) goes only to an
        // igBlendEquationExt (r13-0x241C, looked up by 800BD570), and the
        // GameCube context has none: the class is abstract (800D5A2C) and
        // no igGamecube* class derives from it. The blend flush 800F8EA8
        // passes GX_BM_BLEND or GX_BM_NONE to GXSetBlendMode (80257F50), so
        // GX_BM_SUBTRACT is never used. Every igBlendFunctionAttr in the
        // data has equation ADD anyway (2213 in all IGB files and package
        // members); a->e2 keeps the value.
        s.blend_src = a->e0;
        s.blend_dst = a->e1;
        break;
    case AttrKind::blend_state:
        if (!s.blend_forced) s.blend_enabled = a->enabled;
        break;
    case AttrKind::alpha_function:
        s.alpha_func = a->e0;
        s.alpha_ref = a->f0;
        break;
    case AttrKind::alpha_state: s.alpha_test = a->enabled; break;
    case AttrKind::depth_state: s.depth_test = a->enabled; break;
    case AttrKind::depth_write_state: s.depth_write = a->enabled; break;
    case AttrKind::depth_function: s.depth_func = a->e0; break;
    case AttrKind::cull_face:
        s.cull_enabled = a->enabled;
        s.cull_mode = a->e0;
        break;
    case AttrKind::lighting_state:
        if (!s.lighting_forced) s.lighting = a->enabled;
        break;
    case AttrKind::light_state:
        if (a->enabled && a->light) s.lights.push_back(a->light);
        break;
    case AttrKind::fog: s.fog_params = a; break;
    case AttrKind::fog_state: s.fog = a->enabled; break;
    case AttrKind::model_view_matrix:
        s.view = a->matrix;
        model = Mat4{};
        break;
    case AttrKind::projection_matrix: s.projection = a->matrix; break;
    case AttrKind::viewport:
        s.viewport = std::array<std::int32_t, 4>{a->viewport[0], a->viewport[1], a->viewport[2], a->viewport[3]};
        break;
    case AttrKind::color_mask: s.color_write = a->mask[0] || a->mask[1] || a->mask[2]; break;
    case AttrKind::vertex_blend_state: s.vertex_blend = a->enabled; break;
    case AttrKind::texcoord_source:
        if (a->unit == 0) s.texcoord_source = a->e0;
        break;
    default: break;
    }
}

// Runtime ACTION2 attributes. FADESET / FLASHSET append theirs to the
// beModelCtrlNode2 attribute list (+0x88), which the node's traversal
// (8030FAA4) pushes as overrides, so deeper igTextureStateAttr /
// igLightingStateAttr / igBlendStateAttr in the skin graphs cannot undo
// them: the 4-frame FLASH draws the model untextured and unlit, white.
// The override push 801D5190 sets the attribute stack's base index (+0x18)
// only at the first override (when it is still -1), and the effective
// attribute the flush reads is the one at that index (801D43C8, 801D456C,
// 801D4EB0; the top of the stack only while no override is pushed): the
// OUTERMOST override wins, for igColorAttr too. A model inside another
// model's faded node keeps the outer fade's colour, its own FADESET does not
// multiply into it (and the 8-bit rounding applies to that one colour).
// FADESET and FLASHSET share one igColorAttr per RAM (the action work's
// +0x50: 802EFF9C, 0x802F08A0), so one model never stacks two colour
// overrides; a nested one needs a model node inside another's subtree, which
// the story never builds (a traversal trace over the r25c segments found none).
// FADESET (802F0800) adds only igColorAttr, igBlendStateAttr (on) and
// igLightingStateAttr (off), no igBlendFunctionAttr: the function stays the
// model's own (the warp beam x_099etrns01a keeps its additive SRC_ALPHA/ONE)
// or the default SRC_ALPHA/ONE_MINUS_SRC_ALPHA.
void apply_overrides(const Node& n, RenderState& s) {
    if (n.color_override && !s.modulate) s.modulate = *n.color_override;
    if (n.blend_override && !s.blend_forced) {
        s.blend_enabled = *n.blend_override;
        s.blend_forced = true;
    }
    if (n.texture_override && !s.texture_forced) {
        s.texture_enabled = *n.texture_override;
        s.texture_forced = true;
    }
    if (n.lighting_override && !s.lighting_forced) {
        s.lighting = *n.lighting_override;
        s.lighting_forced = true;
    }
}
} // namespace

namespace {
// The billboard code normalizes as v * (1 / |v|): |v|^2 = z*z + (x*x + y*y),
// its square root from frsqrte plus three Newton steps (|v|^2 * rsqrt,
// constants 0.5 / 3.0 at r2-0x7530 / r2-0x7528), then one float division.
// A zero vector divides by its zero length there (NaN rows); it stays zero
// here.
Vec3f billboard_normalize(const Vec3f& v) {
    const float length_squared = v.z * v.z + (v.x * v.x + v.y * v.y);
    if (!(length_squared > 0.0f)) return v;
    const float inverse = 1.0f / std::sqrt(length_squared);
    return {v.x * inverse, v.y * inverse, v.z * inverse};
}

// 801D53EC: "the up and the eye direction are parallel" is
// fabs(fabs(dot) - 1) < 1e-6 (double at r2-0x7508).
bool billboard_parallel(const Vec3f& a, const Vec3f& b) {
    return double(std::fabs(std::fabs(a.z * b.z + (a.x * b.x + a.y * b.y)) - 1.0f)) < 1e-6;
}

// 801D53EC(out, up, look): the rows X, Y, Z of an orthonormal basis with
// Y = normalized up; X = up x look and Z = X x up, so Z is the eye direction
// with its part along Y removed (the raw up pointer goes into the second
// cross product, 801D597C). With up and look parallel the basis falls back
// to world X (Z = X x up, X = up x Z) or, when up is world X as well, to
// world Z (X = up x Z, Z = X x up). Translation 0, w 1.
Mat4 billboard_basis(const Vec3f& raw_up, const Vec3f& raw_look) {
    const Vec3f up = billboard_normalize(raw_up);
    const Vec3f look = billboard_normalize(raw_look);
    Vec3f x, z;
    if (!billboard_parallel(up, look)) {
        x = billboard_normalize(cross(up, look));
        z = billboard_normalize(cross(x, raw_up));
    } else if (const Vec3f world_x{1, 0, 0}; !billboard_parallel(up, world_x)) {
        z = billboard_normalize(cross(world_x, up));
        x = billboard_normalize(cross(up, z));
    } else {
        x = billboard_normalize(cross(up, Vec3f{0, 0, 1}));
        z = billboard_normalize(cross(x, up));
    }
    Mat4 r;
    r(0, 0) = x.x; r(0, 1) = x.y; r(0, 2) = x.z;
    r(1, 0) = up.x; r(1, 1) = up.y; r(1, 2) = up.z;
    r(2, 0) = z.x; r(2, 1) = z.y; r(2, 2) = z.z;
    return r;
}

// 8012D434: v * the upper 3x3 of m (no translation).
Vec3f rotate_vector(const Vec3f& v, const Mat4& m) {
    return {v.z * m(2, 0) + (v.x * m(0, 0) + v.y * m(1, 0)), v.z * m(2, 1) + (v.x * m(0, 1) + v.y * m(1, 1)),
            v.z * m(2, 2) + (v.x * m(0, 2) + v.y * m(1, 2))};
}
} // namespace

Mat4 billboard_matrix(std::int32_t mode, const Vec3f& axis, const Vec3f& center, const Mat4& world,
                      const Mat4& inverse_view) {
    // 801D5ADC(node, out, world, inverse view): the position is the world
    // translation (80128DAC) plus _center through the world rotation
    // (8012D434); look = the eye (inverse view row 3) - position.
    const Vec3f c = rotate_vector(center, world);
    const Vec3f position{world(3, 0) + c.x, world(3, 1) + c.y, world(3, 2) + c.z};
    const Vec3f look{inverse_view(3, 0) - position.x, inverse_view(3, 1) - position.y, inverse_view(3, 2) - position.z};
    const Vec3f world_y{0, 1, 0};
    Vec3f up = world_y; // modes 0 and < 0 / >= 4 (801D5D80): an upright billboard
    switch (mode) {
    case 1: // 801D5B9C: _axis through the world rotation
        up = rotate_vector(axis, world);
        break;
    case 2: // 801D5BB0: world Y made orthogonal to the eye direction,
            // look x (Y x look) with the cross product 8012CB74 (a x b)
        up = cross(look, cross(world_y, look));
        break;
    case 3: { // 801D5BE8 (skipped without an inverse view): camera Y (world Y
              // through the inverse view) made orthogonal to the eye direction
              // the same way, each cross product normalized
        const Vec3f side = billboard_normalize(cross(rotate_vector(world_y, inverse_view), look));
        up = billboard_normalize(cross(look, side));
        break;
    }
    default: break;
    }
    // 801D53EC builds the rotation, 80128D90 then sets only the translation.
    Mat4 r = billboard_basis(up, look);
    r(3, 0) = position.x;
    r(3, 1) = position.y;
    r(3, 2) = position.z;
    return r;
}

int frustum_cull_code(const Mat4& modelview, const Mat4& projection, const Vec3f& box_min, const Vec3f& box_max) {
    // 801E97C8 -> 801E8944: _compMat = modelview * projection (80128690:
    // per element a(i,0) * b(0,j), then three fused multiply-adds).
    Mat4 c;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            c(i, j) = sim::fma(modelview(i, 3), projection(3, j),
                               sim::fma(modelview(i, 2), projection(2, j),
                                        sim::fma(modelview(i, 1), projection(1, j), modelview(i, 0) * projection(0, j))));
    // 801E898C: the minimum corner p = M3 + (M2 z + (M0 x + M1 y)) and the
    // edges size.x M0, size.y M1, size.z M2 (size = max - min); a corner adds
    // the x edge, then the y edge, then the z edge to p.
    const float sx = box_max.x - box_min.x, sy = box_max.y - box_min.y, sz = box_max.z - box_min.z;
    float p[4], ex[4], ey[4], ez[4];
    for (int j = 0; j < 4; ++j) {
        p[j] = c(3, j) + sim::fma(c(2, j), box_min.z, sim::fma(c(0, j), box_min.x, c(1, j) * box_min.y));
        ex[j] = c(0, j) * sx;
        ey[j] = c(1, j) * sy;
        ez[j] = c(2, j) * sz;
    }
    float corners[8][4];
    for (int k = 0; k < 8; ++k)
        for (int j = 0; j < 4; ++j) {
            float v = p[j];
            if (k & 1) v = v + ex[j];
            if (k & 2) v = v + ey[j];
            if (k & 4) v = v + ez[j];
            corners[k][j] = v;
        }
    // 801E8BF0: behind the eye when every w has its sign bit set.
    bool all_behind = true;
    for (const auto& corner : corners) all_behind = all_behind && std::signbit(corner[3]);
    if (all_behind) return 2;
    // Per corner the sign bits of -w - x, x + -w, -w - y, y + -w, -w - z and
    // z + -w: bit set = inside that plane.
    auto inside = [](float x, float y, float z, float w) {
        const float n = -w;
        int bits = 0;
        if (std::signbit(n - x)) bits |= 1;
        if (std::signbit(x + n)) bits |= 2;
        if (std::signbit(n - y)) bits |= 4;
        if (std::signbit(y + n)) bits |= 8;
        if (std::signbit(n - z)) bits |= 16;
        if (std::signbit(z + n)) bits |= 32;
        return bits;
    };
    int all = 0x3F, any = 0;
    for (const auto& corner : corners) {
        const int bits = inside(corner[0], corner[1], corner[2], corner[3]);
        all &= bits;
        any |= bits;
    }
    if (any != 0x3F) return 2;
    if (all == 0x3F) return 1;
    // The second test (0x801E92B4): x, y and z scaled by the global
    // 1 / _outerFrustCullScale (r13-0x4460; 801E9BE0 stores 1.0f / 1.1f when
    // 8040B3EC makes the stage camera's traversal, the only one there is;
    // 1.1 is below the _outerScissorWindowScale default 2.0). Dolphin reads
    // 0x3F68BA2E there from the first frame on.
    constexpr float kOuterScale = 1.1f; // 80462E24
    constexpr float scale = 1.0f / kOuterScale;
    static_assert(std::bit_cast<std::uint32_t>(scale) == 0x3F68BA2Eu);
    all = 0x3F;
    for (const auto& corner : corners) all &= inside(corner[0] * scale, corner[1] * scale, corner[2] * scale, corner[3]);
    return all == 0x3F ? 5 : 3;
}

namespace {
struct ActorScope {
    const ActorPose* pose{};
    Mat4 actor_model{};
    Mat4 actor_modelview{}; // the modelview stack top at the actor (see visit)
    std::shared_ptr<const std::vector<Mat4>> palette;
    const Node* pose_actor{}; // beCopyModelCtrl2: actors take this actor's pose
    const Node* owner{};      // the nearest model instance above (DrawItem::owner)
    const Node* attachment{};
};

// What smooth motion reads from the traversal path (DrawItem::instance,
// phase and texture_phase; presentation only, nothing else reads it).
struct Trail {
    std::uint64_t path{};
    std::uint32_t phase{}, texture_phase{};
    std::int64_t sequence_time{}, texture_sequence_time{};
    // Below a beMeterCtrlNode (Node::fixed_time): the sequences run at the
    // meter's value, not on a clock, so their time going back is the meter
    // falling (continuously, MeterCtrlManager's steps) and adds nothing to
    // the sequence times.
    bool metered{};
    static std::uint64_t mix(std::uint64_t x) { // (splitmix64's finalizer)
        x ^= x >> 30;
        x *= 0xBF58476D1CE4E5B9ull;
        x ^= x >> 27;
        x *= 0x94D049BB133111EBull;
        return x ^ (x >> 31);
    }
    // A different value always gives a different result (odd multiplier).
    static std::uint32_t combine(std::uint32_t phase, std::uint32_t value) { return phase * 0x01000193u ^ value; }
    // The child in `slot` of the node this trail leads to.
    Trail child(const Node* node, std::uint64_t slot) const {
        Trail next = *this;
        next.path = mix(path + 0x9E3779B97F4A7C15ull +
                        mix(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(node)) ^ (slot << 40)));
        return next;
    }
};
constexpr std::uint64_t kAppearanceSlot = 0x10000, kLodSlot = 0x20000;

// The first actor below a model instance (through LOD and switches).
Node* first_actor(Node* n, int depth) {
    if (!n || depth > 32) return nullptr;
    if (n->kind == NodeKind::actor) return n;
    for (auto* child : n->children)
        if (auto* found = first_actor(child, depth + 1)) return found;
    return nullptr;
}

// What a traversal carries down besides the matrix, the time and the actor
// scope: the whole render state when it collects draw items, else only the
// view matrix a modelview attribute sets (billboards and LODs read it). The
// rest of the render state never changes what a traversal does to the
// nodes, poses and clocks, so both traversals visit the same nodes with the
// same matrices and times.
struct ViewOnly {
    std::optional<Mat4> view;
    std::optional<Mat4> projection; // the frustum cull reads it
};

// What the frustum cull lets a subtree do (Engine::render may draw a subtree
// the original skips, see TraversalContext::picture_cull).
struct CullScope {
    bool test{};          // the original still tests bounds here (its cull table is current)
    bool picture_test{};  // the picture's own cull still tests bounds here
    bool simulate = true; // the original traverses this subtree: clocks, combiners, caches and recorders advance
    bool draw = true;     // draw items (picture_in or previous_in)
    // Smooth motion (TraversalContext::picture_previous_view): the picture's
    // cull with the previous step's camera still tests here / the subtree
    // may lie inside that frustum; picture_in: inside this step's picture.
    bool previous_test{}, previous_in{};
    bool picture_in = true;
    // Per-slot cameras (TraversalContext::union_cull): bit 0 cull_camera,
    // bit k extra_cull[k - 1]. `live`: the cameras that may still have the
    // subtree in view (simulate = live != 0); `testing`: those still testing.
    std::uint8_t live{}, testing{};
};

// The running effect's particles as camera-facing quads at effect time
// `elapsed` (draw items only; `state` takes the node's overrides as before
// the quads).
void particle_items(Node* n, TraversalContext& ctx, const Mat4& model, RenderState& state, std::int64_t elapsed,
                    const Trail& trail) {
    if (!n->particle_live || !ctx.output) return;
    const float seconds = float(double(elapsed) * 1e-9);
    const Mat4 view = state.view.value_or(ctx.camera.view);
    if (n->particle_geometry.size() < n->particles.size()) n->particle_geometry.resize(n->particles.size());
    apply_overrides(*n, state);
    for (std::size_t i = 0; i < n->particles.size(); ++i) {
        auto& geometry = n->particle_geometry[i];
        if (!geometry) geometry = std::make_shared<GeometryData>();
        *geometry = GeometryData{}; // a new serial: the renderer uploads the new quads
        geometry->streamed = true;
        if (!build_particles(n->particles[i], seconds, model, view, *geometry)) continue;
        DrawItem item;
        item.geometry = geometry.get();
        item.node = n;
        item.model = Mat4{};
        item.state = state;
        item.layer = ctx.layer;
        item.order = ctx.order++;
        item.instance = trail.path;
        item.phase = trail.phase;
        item.texture_phase = trail.texture_phase;
        item.sequence_time = trail.sequence_time;
        item.texture_sequence_time = trail.texture_sequence_time;
        ctx.output->push_back(std::move(item));
    }
}

// A geometry node's draw items: its runtime geometry (text, numbers) or its
// decoded geometry attributes, skinned with the actor's palette.
void geometry_items(Node* n, TraversalContext& ctx, const Mat4& model, const RenderState& state, const ActorScope& scope,
                    const Trail& trail) {
    if (!ctx.output) return;
    if (n->runtime_geometry) {
        if (!n->runtime_geometry->valid) return;
        DrawItem item;
        item.geometry = n->runtime_geometry.get();
        item.node = n;
        item.model = model;
        item.state = state;
        if (n->runtime_texture) {
            item.state.texture = n->runtime_texture;
            item.state.texture_enabled = true;
        }
        item.layer = ctx.layer;
        item.order = ctx.order++;
        item.instance = trail.path;
        item.phase = trail.phase;
        item.texture_phase = trail.texture_phase;
        item.sequence_time = trail.sequence_time;
        item.texture_sequence_time = trail.texture_sequence_time;
        ctx.output->push_back(std::move(item));
        return;
    }
    for (const auto* g : n->geometries) {
        const auto* data = ctx.cache->geometry(g);
        if (!data || !data->valid) continue;
        DrawItem item;
        item.geometry = data;
        item.node = n;
        item.model = model;
        item.state = state;
        item.layer = ctx.layer;
        item.order = ctx.order++;
        if (data->weight_count && scope.palette) item.palette = scope.palette;
        item.owner = scope.owner;
        item.attachment = scope.attachment;
        item.instance = trail.path;
        item.phase = trail.phase;
        item.texture_phase = trail.texture_phase;
        item.sequence_time = trail.sequence_time;
        item.texture_sequence_time = trail.texture_sequence_time;
        ctx.output->push_back(std::move(item));
    }
}

template <class State> constexpr bool kPicture = std::is_same_v<State, RenderState>;

// An igModelViewMatrixAttr also replaces the modelview stack top (`modelview`,
// see visit) with its matrix.
template <class State>
void apply_all(const std::vector<const Attribute*>& attributes, State& state, Mat4& model, Mat4& modelview) {
    if constexpr (kPicture<State>) {
        for (const auto* a : attributes) {
            apply(a, state, model);
            if (a->kind == AttrKind::model_view_matrix) modelview = a->matrix;
        }
    } else {
        for (const auto* a : attributes)
            if (a->kind == AttrKind::model_view_matrix) {
                state.view = a->matrix;
                model = Mat4{};
                modelview = a->matrix;
            } else if (a->kind == AttrKind::projection_matrix) {
                state.projection = a->matrix;
            }
    }
}

// 801E9AB4 for a node with a bound, then 801E994C: code 2 (outside) skips
// the node with its subtree, 1 and 5 (inside) traverse it on the plain table
// r13+0x7E4 (nothing below is tested), 3 traverses it with the cull table
// still current. The original's test uses the game camera; the picture's own
// test the picture's camera with the renderer's widened perspective. Returns
// false when the traversal has nothing left to do below the node.
//
// The union of the member cameras' frusta (per-slot cameras, the simulation
// pass; TraversalContext::union_cull). Per camera the original test: outside
// drops that camera, and once one camera has the subtree completely inside
// (1 or 5) nothing below is tested for any camera, as the original stops
// after an inside. The subtree is simulated while any camera still has it.
// With one camera every decision is the original's.
template <class State>
bool frustum_cull_union(const Node& n, const TraversalContext& ctx, const Mat4& model, const State& state, CullScope& cull) {
    if (!n.has_bound || !cull.testing) return true;
    if (state.view || ctx.modelview_base) {
        // A modelview attribute or the shadow caster base: the same matrices
        // for every camera, so one test answers for all of them.
        const Mat4& view = state.view ? *state.view : *ctx.modelview_base;
        const Mat4& projection = state.projection ? *state.projection : ctx.projection_base ? *ctx.projection_base : ctx.cull_camera.projection;
        const int code = frustum_cull_code(model * view, projection, n.bound_min, n.bound_max);
        if (code == 2) {
            cull.live &= std::uint8_t(~cull.testing);
            cull.testing = 0;
        } else if (code == 1 || code == 5) cull.testing = 0;
    } else {
        const std::size_t count = 1 + ctx.extra_cull.size();
        for (std::size_t c = 0; c < count; ++c) {
            const auto bit = std::uint8_t(1u << c);
            if (!(cull.testing & bit)) continue;
            const FrameCamera& camera = c == 0 ? ctx.cull_camera : ctx.extra_cull[c - 1];
            const Mat4& projection = state.projection ? *state.projection : ctx.projection_base ? *ctx.projection_base : camera.projection;
            const int code = frustum_cull_code(model * camera.view, projection, n.bound_min, n.bound_max);
            if (code == 2) {
                cull.live &= std::uint8_t(~bit);
                cull.testing &= std::uint8_t(~bit);
            } else if (code == 1 || code == 5) {
                // Inside one camera: the whole subtree is simulated whatever
                // the others say, so no camera tests below.
                cull.testing = 0;
                break;
            }
        }
    }
    if (cull.live) return true;
    cull.simulate = false;
    cull.testing = 0;
    return false;
}

template <class State>
bool frustum_cull(const Node& n, const TraversalContext& ctx, const Mat4& model, const State& state, CullScope& cull) {
    if (ctx.union_cull) return frustum_cull_union(n, ctx, model, state, cull);
    if (!n.has_bound || (!cull.test && !cull.picture_test && !cull.previous_test)) return true;
    auto classify = [&](const Mat4& view, const Mat4& projection, bool& test) {
        const int code = frustum_cull_code(model * view, projection, n.bound_min, n.bound_max);
        if (code == 1 || code == 5) test = false;
        return code == 1 || code == 3 || code == 5;
    };
    const bool tested = cull.test;
    bool original = true;
    if (cull.test) {
        const Mat4& view = state.view ? *state.view : ctx.modelview_base ? *ctx.modelview_base : ctx.cull_camera.view;
        const Mat4& projection = state.projection ? *state.projection : ctx.projection_base ? *ctx.projection_base : ctx.cull_camera.projection;
        original = classify(view, projection, cull.test);
        if (!original) {
            cull.simulate = false;
            cull.test = false;
        }
    }
    if constexpr (kPicture<State>) {
        if (cull.picture_test || cull.previous_test) {
            Mat4 projection = state.projection ? *state.projection : ctx.projection_base ? *ctx.projection_base : ctx.camera.projection;
            // As GlRenderer::render: perspective projections without their
            // own viewport widen in x.
            const bool widened = ctx.picture_widen != 1.0f && projection(2, 3) != 0.0f && !state.viewport;
            if (widened)
                for (int r = 0; r < 4; ++r) projection(r, 0) *= ctx.picture_widen;
            if (cull.picture_test) {
                bool picture = original;
                if (!tested || widened) {
                    const Mat4& view = state.view ? *state.view : ctx.modelview_base ? *ctx.modelview_base : ctx.camera.view;
                    picture = classify(view, projection, cull.picture_test);
                } else {
                    // The picture's camera and projection are the original's.
                    cull.picture_test = cull.test;
                }
                if (!picture) {
                    cull.picture_in = false;
                    cull.picture_test = false;
                }
            }
            if (cull.picture_in && !cull.picture_test) {
                cull.previous_test = false; // inside this step's picture: drawn either way
            } else if (cull.previous_test) {
                // Smooth motion: the previous step's camera, wherever the
                // picture's view is the camera's (not a modelview attribute
                // or the shadow casters' light view).
                if (state.view || ctx.modelview_base || !ctx.picture_previous_view ||
                    !classify(*ctx.picture_previous_view, projection, cull.previous_test)) {
                    cull.previous_in = false;
                    cull.previous_test = false;
                }
            }
            cull.draw = cull.picture_in || cull.previous_in;
        }
    }
    return cull.simulate || (kPicture<State> && cull.draw);
}

template <class State> void overrides(const Node& n, State& state) {
    if constexpr (kPicture<State>) apply_overrides(n, state);
}

// A picture-only pass's offset of a node's placement in its parent's space
// (TraversalContext::picture_shifts); the simulation passes never take it.
static void picture_shift(const Node& n, const TraversalContext& ctx, Mat4& local) {
    if (ctx.simulate || !ctx.picture_shifts) return;
    for (const auto& [node, by] : *ctx.picture_shifts)
        if (node == &n) {
            local(3, 0) += by.x;
            local(3, 1) += by.y;
            local(3, 2) += by.z;
        }
}

// `parent_model` is the world matrix the port draws with, `parent_modelview`
// the original's modelview stack top (igCommonTraversal): the traversal's
// view at the root, then every transform pushes its local matrix times the
// top (80128690, 801DC85C at 0x801DC97C). Only the nodes that read the stack
// top back in the original's arithmetic use it (the transform recorders).
template <class State>
void visit(Node* n, TraversalContext& ctx, const Mat4& parent_model, const Mat4& parent_modelview, const State& parent_state,
           std::int64_t time, const ActorScope& parent_scope, CullScope cull, const Trail& parent_trail, int depth) {
    constexpr bool picture = kPicture<State>;
    if (!n || n->hidden || depth > 256) return;
    if (!ctx.simulate && ctx.picture_hidden && std::find(ctx.picture_hidden->begin(), ctx.picture_hidden->end(), n) != ctx.picture_hidden->end())
        return;
    // igFrustCullTraversal (801E9AB4): the bound in the parent's space, before
    // the node's own handler runs.
    if (!frustum_cull(*n, ctx, parent_model, parent_state, cull)) return;
    Mat4 model = parent_model;
    Mat4 modelview = parent_modelview;
    State state = parent_state;
    ActorScope scope = parent_scope;
    Trail trail = parent_trail;
    // (Only the picture reads the trail: the children's trails, from the
    // trail as the node's handler leaves it.)
    const auto below = [&trail](const Node* child, std::uint64_t slot) {
        if constexpr (picture) return trail.child(child, slot);
        else return trail;
    };
    // The camera the traversal's view-dependent choices follow (LOD,
    // billboards): the game's, so a debug camera changes no update below.
    const Mat4& camera_view = ctx.cull ? ctx.cull_camera.view : ctx.camera.view;
    switch (n->kind) {
    case NodeKind::attr_set:
        apply_all(n->attributes, state, model, modelview);
        break;
    case NodeKind::blend_matrix_select: {
        apply_all(n->attributes, state, model, modelview);
        if (picture && scope.pose && scope.pose->skeleton) {
            auto palette = std::make_shared<std::vector<Mat4>>();
            const auto& skel = *scope.pose->skeleton;
            for (const auto joint : n->blend_indices) {
                if (scope.pose->bind_pose || joint < 0 || std::size_t(joint) >= skel.inverse_joint.size()) {
                    palette->push_back(Mat4{});
                    continue;
                }
                const auto bone = std::size_t(skel.joint_bone[std::size_t(joint)]);
                palette->push_back(bone < scope.pose->bone_world.size()
                                       ? skel.inverse_joint[std::size_t(joint)] * scope.pose->bone_world[bone]
                                       : Mat4{});
            }
            scope.palette = std::move(palette);
        }
        break;
    }
    case NodeKind::bone_select:
        scope.attachment = n;
        if (scope.pose && n->bone_index >= 0 && std::size_t(n->bone_index) < scope.pose->bone_world.size() && !scope.pose->bind_pose) {
            model = scope.pose->bone_world[std::size_t(n->bone_index)] * scope.actor_model;
            modelview = gekko::multiply(scope.pose->bone_world[std::size_t(n->bone_index)], scope.actor_modelview);
        }
        break;
    case NodeKind::light_set:
        if constexpr (picture)
            for (const auto* a : n->attributes) if (a->kind == AttrKind::light) state.lights.push_back(a);
        return;
    case NodeKind::light_state_set:
        apply_all(n->attributes, state, model, modelview);
        break;
    case NodeKind::transform: {
        Mat4 local = n->sequence && n->sequence->valid ? n->sequence->evaluate(time) : n->matrix;
        if (n->runtime_matrix) local = *n->runtime_matrix * local;
        if (n->texture_transform) {
            // UV animation (icon atlases, scrolling surfaces).
            if constexpr (picture) {
                state.texture_matrix = state.texture_matrix ? local * *state.texture_matrix : local;
                if (n->sequence && n->sequence->valid) {
                    trail.texture_phase = Trail::combine(trail.texture_phase, n->sequence->phase(time));
                    if (!trail.metered) trail.texture_sequence_time += time;
                }
            }
            break;
        }
        if constexpr (picture)
            if (n->sequence && n->sequence->valid) {
                trail.phase = Trail::combine(trail.phase, n->sequence->phase(time));
                if (!trail.metered) trail.sequence_time += time;
            }
        picture_shift(*n, ctx, local);
        model = local * model;
        // 801DC85C: the new stack top = local * top (80128690, 0x801DC97C).
        modelview = gekko::multiply(local, modelview);
        break;
    }
    case NodeKind::particle_timer: {
        // 8031A0A4: the timer advances on the traversal's time (the time
        // stack's top) whenever the traversal reaches it, drawn or not. A
        // timer the original has not reached since its start (_time -1) has
        // no effect time yet, so the wider picture leaves it out.
        const bool started = n->timer.time != -1;
        const std::int64_t elapsed = cull.simulate ? n->timer.visit(time) : n->timer.peek(time);
        if constexpr (picture)
            if (cull.draw && (cull.simulate || started)) particle_items(n, ctx, model, state, elapsed, trail);
        break;
    }
    case NodeKind::transform_recorder:
        // igTransformRecorder traversal 801DE9C0 (table 0x80415194): _m
        // (+0x20, vtable +0x94) = modelview stack top * the traversal's
        // inverse view (+0xA4), i.e. the world matrix; _mvm (+0x60, vtable
        // +0x98) = the modelview matrix itself. One matrix each, no double
        // buffer: MOVERL JOINT (8030CD94) reads _m through the field meta
        // 805646FC (offset 0x20, registered by 801ABF70). The product
        // (80128690 at 0x801DEA50) of the stack top and the inverse view
        // carries the rounding of the modelview pushes: a MOVERL JOINT
        // follower (the stag0203 train) takes the original's bits.
        if (cull.simulate) {
            n->recorded = gekko::multiply(modelview, ctx.traversal_inverse_view);
            // DW4_TRACE_RECORDER: the stack top (Dolphin R, hook 0x801DEA4C)
            // and _m with the inverse view (V, hook 0x801DEA54) as float bits,
            // rows 0..3, columns 0..2.
            if (static const bool trace = std::getenv("DW4_TRACE_RECORDER") != nullptr; trace) {
                const auto words = [](const Mat4& m) {
                    for (int r = 0; r < 4; ++r)
                        for (int c = 0; c < 3; ++c) std::printf(" %08x", std::bit_cast<std::uint32_t>(m(r, c)));
                };
                std::printf("[%llu] R", static_cast<unsigned long long>(ctx.frame));
                words(modelview);
                std::printf("\n[%llu] V", static_cast<unsigned long long>(ctx.frame));
                words(*n->recorded);
                words(ctx.traversal_inverse_view);
                std::printf("\n");
            }
        }
        break;
    case NodeKind::reset_node:
        // beResetNode traversal 80312C28 (registered by 80313004 on the
        // traversal 805656E4). The matrix stack holds modelview matrices:
        // with _isResetRotAndScale it copies the traversal's view matrix
        // (+0x64; the recorders' _m uses its inverse at +0xA4, 801DE9C0),
        // puts the stack top's translation into it (80128DAC / 80128D90)
        // and pushes that for the children, popped after them (8020B274).
        // In world space: the parent's rotation and scale are dropped and
        // only its world position stays, so the subtree is aligned to the
        // world axes (Daemon's SQ_ATCKON1 spiral under f_devl1e stays fixed
        // while the pivot turns). _isResetTime pushes the base of the
        // traversal's time stack (+0xF0) as the children's time.
        if (n->reset_rot_scale) {
            Mat4 placed;
            placed(3, 0) = model(3, 0);
            placed(3, 1) = model(3, 1);
            placed(3, 2) = model(3, 2);
            model = placed;
            Mat4 view = ctx.traversal_view;
            view(3, 0) = modelview(3, 0);
            view(3, 1) = modelview(3, 1);
            view(3, 2) = modelview(3, 2);
            modelview = view;
        }
        if (n->reset_time) time = ctx.time;
        break;
    case NodeKind::copy_model: {
        // The source instance's placement and its actor's pose.
        if (Node* source = n->copy_source) {
            const Mat4& placement = source->runtime_matrix ? *source->runtime_matrix : source->matrix;
            model = placement * model;
            modelview = gekko::multiply(placement, modelview);
            if (!n->copy_resolved) {
                n->copy_actor = first_actor(source, 0);
                n->copy_resolved = true;
            }
            // Shadow geometry is a separate proxy tree. Keep the instance
            // identity as well as its pose so a form can replace both draws.
            scope.owner = source;
            scope.pose_actor = n->copy_actor;
        }
        break;
    }
    case NodeKind::node_anim:
        if (n->anim) {
            if (cull.simulate) {
                time = n->anim->time(time);
            } else {
                NodeAnim copy = *n->anim;
                time = copy.time(time);
            }
        }
        break;
    case NodeKind::model_node: {
        scope.owner = n;
        Mat4 local = n->matrix;
        if (n->runtime_matrix) local = *n->runtime_matrix;
        picture_shift(*n, ctx, local);
        model = local * model;
        // 8030FAA4: the node pushes its matrix times the top like a transform
        // (80128690 at 0x8030FB54).
        modelview = gekko::multiply(local, modelview);
        // Original node clock: ((time >> 18) as float * scale) << 18 + bias.
        const auto coarse = static_cast<std::uint32_t>(static_cast<std::uint64_t>(time) >> 18);
        const auto scaled = sim::to_i64(static_cast<float>(coarse) * n->time_scale);
        time = static_cast<std::int64_t>((static_cast<std::uint64_t>(scaled) << 18) + static_cast<std::uint64_t>(n->time_bias));
        break;
    }
    case NodeKind::billboard: {
        // igBillboard traversal 801DD62C (table 0x80415194 slot 27, registered
        // by 801DB310): the world matrix = modelview stack top * the
        // traversal's inverse view (+0xA4), 801D5ADC builds the billboard's
        // world matrix from it and the children get that * view (+0x64)
        // (80128690 at 801DD76C). Here `model` already is the world matrix.
        const Mat4 view = state.view.value_or(camera_view);
        Mat4 inverse_view;
        if (!invert(view, inverse_view)) break;
        Mat4 base_inverse;
        if (ctx.modelview_base && !state.view && invert(*ctx.modelview_base, base_inverse)) {
            // Shadow caster pass: the stack top is world * light view, so
            // the billboard starts from world * light view * inverse camera
            // view and its children get the result * camera view, which the
            // light view pass maps back with * inverse light view. The eye
            // (inverse view row 3) is still the camera's, so camera view
            // space stands in for light view space: the face turns towards
            // the light's eye (the light view's origin), and the mode's up
            // vector is taken in camera view coordinates (mode 0: world Y
            // through the camera's rotation) and read in light view ones.
            const Mat4 billboard = billboard_matrix(n->billboard_mode, n->billboard_axis, n->billboard_center,
                                                    model * *ctx.modelview_base * inverse_view, inverse_view);
            model = billboard * view * base_inverse;
            modelview = gekko::multiply(billboard, view);
            break;
        }
        model = billboard_matrix(n->billboard_mode, n->billboard_axis, n->billboard_center, model, inverse_view);
        // 801DD76C: the children's stack top = the billboard's world matrix * view.
        modelview = gekko::multiply(model, view);
        break;
    }
    case NodeKind::lod: {
        // igLod traversal 801DE598 (table 0x80415194, registered by
        // 801DB310): _center through the modelview matrix (8012D498), and
        // the SQUARED eye distance z*z + (x*x + y*y) picks the one child
        // (801F799C); the ranges are squared distances. The players'
        // [0, 0, 10000] show Kage (child 0) never, High (1) up to 100 units
        // and Low (2) beyond; the shadow proxies draw Kage directly. A
        // subtree the original skips keeps the selection cache as it was.
        overrides(*n, state);
        const Vec3f eye = transform_point(n->lod_center, model * state.view.value_or(camera_view));
        float distance_squared = eye.z * eye.z + (eye.x * eye.x + eye.y * eye.y);
        // Per-slot cameras: the union pass takes the nearest member camera
        // (cull_camera alone: the original distance).
        if (ctx.union_cull && !state.view && !ctx.extra_cull.empty())
            for (const auto& extra : ctx.extra_cull) {
                const Vec3f e = transform_point(n->lod_center, model * extra.view);
                distance_squared = std::min(distance_squared, e.z * e.z + (e.x * e.x + e.y * e.y));
            }
        Node* child = nullptr;
        if (cull.simulate) {
            child = n->select_lod(distance_squared);
        } else {
            const auto kept = std::make_tuple(n->lod_child, n->lod_index, n->lod_lower, n->lod_upper);
            child = n->select_lod(distance_squared);
            std::tie(n->lod_child, n->lod_index, n->lod_lower, n->lod_upper) = kept;
        }
        if (child) visit(child, ctx, model, modelview, state, time, scope, cull, below(child, kLodSlot), depth + 1);
        return;
    }
    case NodeKind::geometry:
        apply_all(n->attributes, state, model, modelview);
        overrides(*n, state);
        if constexpr (picture)
            if (cull.draw) geometry_items(n, ctx, model, state, scope, trail); // (no geometry decoding without)
        break;
    case NodeKind::actor: {
        if (ctx.actor_hook && cull.simulate) ctx.actor_hook(*n, model, ctx);
        overrides(*n, state);
        ActorScope actor;
        actor.owner = scope.owner;
        actor.actor_model = n->actor_matrix * model;
        actor.actor_modelview = gekko::multiply(n->actor_matrix, modelview);
        actor.pose = ctx.actor_pose ? ctx.actor_pose(scope.pose_actor ? *scope.pose_actor : *n, cull.simulate) : nullptr;
        for (std::size_t r = 0; r < n->appearance_roots.size(); ++r) {
            Node* root = n->appearance_roots[r];
            visit(root, ctx, actor.actor_model, actor.actor_modelview, state, time, actor, cull, below(root, kAppearanceSlot + r),
                  depth + 1);
        }
        scope = actor;
        break;
    }
    case NodeKind::camera:
        return;
    default: break;
    }
    overrides(*n, state);
    for (std::size_t i = 0; i < n->children.size(); ++i) {
        if (!n->child_enabled(i)) continue;
        Trail child_trail = below(n->children[i], i);
        if (n->fixed_time) child_trail.metered = true;
        visit(n->children[i], ctx, model, modelview, state, n->fixed_time ? *n->fixed_time : time, scope, cull, child_trail, depth + 1);
    }
}
} // namespace

void traverse(Node* n, TraversalContext& ctx, const Mat4& parent_model, const RenderState& parent_state, std::int64_t time) {
    // 801E87EC (vtable slot 9, at the traversal's start) makes the cull table
    // current: every bound is tested until a node lies inside.
    CullScope cull;
    cull.test = ctx.cull;
    cull.picture_test = ctx.cull && ctx.picture_cull && ctx.output;
    cull.previous_test = cull.picture_test && ctx.picture_previous_view && !ctx.modelview_base;
    cull.previous_in = cull.previous_test;
    // Per-slot cameras: the union pass tests every member camera; a
    // picture-only pass simulates nothing and keeps the picture's own tests.
    if (ctx.union_cull) {
        cull.test = false;
        cull.picture_test = false;
        cull.previous_test = cull.previous_in = false;
        cull.live = cull.testing = ctx.cull ? std::uint8_t((1u << (1 + ctx.extra_cull.size())) - 1u) : 0;
        if (!ctx.cull) cull.live = 1;
    }
    if (!ctx.simulate) {
        cull.simulate = false;
        cull.test = false;
    }
    // The traversal's view (+0x64) and its inverse (+0xA4, 8012A92C), which
    // 801DB8F0 sets from the game's camera in 8040B8C0; the modelview stack
    // starts with the view (the shadow caster pass: the light's, which
    // 801FDCCC pushes) or the parent's modelview attribute.
    ctx.traversal_view = ctx.cull ? ctx.cull_camera.view : ctx.camera.view;
    if (!gekko::invert(ctx.traversal_view, ctx.traversal_inverse_view)) ctx.traversal_inverse_view = Mat4{};
    Mat4 modelview = parent_state.view ? *parent_state.view : ctx.modelview_base ? *ctx.modelview_base : ctx.traversal_view;
    if (parent_model.m != Mat4{}.m) modelview = gekko::multiply(parent_model, modelview);
    // Without an output list nothing of the render state is needed but the
    // view and the projection.
    const Trail trail = ctx.output ? Trail{}.child(n, 0) : Trail{};
    if (ctx.output) visit(n, ctx, parent_model, modelview, parent_state, time, ActorScope{}, cull, trail, 0);
    else visit(n, ctx, parent_model, modelview, ViewOnly{parent_state.view, parent_state.projection}, time, ActorScope{}, cull, trail, 0);
}

void traverse(Node* root, TraversalContext& context) {
    traverse(root, context, Mat4{}, RenderState{}, context.time);
}

} // namespace dw4::engine
