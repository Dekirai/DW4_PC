#include "dw4/engine/particles.hpp"
#include "dw4/sim_math.hpp"
#include "dw4/engine/gx_color.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace dw4::engine {
namespace {

float read_f32(std::span<const std::uint8_t> data, std::size_t at) {
    if (at + 4 > data.size()) return 0.0f;
    std::uint32_t bits = std::uint32_t(data[at]) | (std::uint32_t(data[at + 1]) << 8) | (std::uint32_t(data[at + 2]) << 16) |
                         (std::uint32_t(data[at + 3]) << 24);
    float value;
    std::memcpy(&value, &bits, 4);
    return std::isfinite(value) ? value : 0.0f;
}

// c0 + c1 t + c2 t^2 with the three terms `step` bytes apart.
float quadratic(std::span<const std::uint8_t> p, std::size_t at, std::size_t step, float t) {
    return read_f32(p, at) + read_f32(p, at + step) * t + read_f32(p, at + 2 * step) * t * t;
}

// A colour channel (terms at +0x24 / +0x34 / +0x44 + 4 * channel) packed
// into its vertex colour byte: (c0 + c1 t) + c2 t^2 with t^2 computed once
// (separate fmuls / fadds, 0x800E0AAC..0x800E0B40 and 0x800E0DB0..
// 0x800E0E44), then 8012E1D8 (rounded, gx_color.hpp).
std::uint8_t color_byte(std::span<const std::uint8_t> p, std::size_t at, float t) {
    const float t2 = t * t;
    const float linear = read_f32(p, at) + read_f32(p, at + 0x10) * t;
    return gx_round_byte(linear + read_f32(p, at + 0x20) * t2);
}

} // namespace

std::span<const std::uint8_t> particle_record(std::span<const std::uint8_t> data, std::uint32_t index, std::uint32_t stride) {
    // 800E09C8: record i is read at data(+0x24) + i * stride(+0x20) without
    // any record length check. The base update reads up to +0x8C, the Bec one
    // up to +0xB0, so with a stride below 0xB4 (139 arrays use 160: the menu
    // cursor ping y_messcr has its only record, y_dbreak02, y_d2torch,
    // y_atcksabtnz02 and y_031fldmg02a 4-15) the reads past the stride come
    // from the next record as in the original; fields past the end of the
    // data read as 0.
    const std::size_t base = std::size_t(index) * stride;
    if (base >= data.size()) return {};
    return data.subspan(base, std::min<std::size_t>(0xB4, data.size() - base));
}

bool build_particles(const ObjectView& particle_attr, float time, const Mat4& model, const Mat4& view, GeometryData& out) {
    const auto array = particle_attr.ref(5);
    if (!array) return false;
    const auto format = array.ref(2);
    const std::uint32_t first = particle_attr.u32(7);
    const std::uint32_t count = particle_attr.u32(6);
    const float start = array.f32(5), end = array.f32(6), extra = array.f32(22);
    const std::uint32_t stride = array.u32(8) ? array.u32(8) : 180u;
    const auto data = array.memory(9);
    const bool loop = array.boolean(26), continuous = array.boolean(27), textured = array.boolean(29);
    const float start_offset = array.f32(28);
    const float x_images = array.f32(24, 1.0f), y_images = array.f32(25, 1.0f);
    const bool bec = continuous || textured; // 8031A318: otherwise the base update runs
    const int rotation_terms = format ? format.i32(10) : 0;
    const bool one_size = format && format.i32(5) == 0;

    if (bec) {
        // 8031A340: the loop wraps start offset + lifetime; the particles
        // start after the offset.
        if (loop && start_offset + end > 0.0f) time = std::fmod(time, start_offset + end);
        if (time > start_offset + end || time < start_offset) return false;
        time -= start_offset;
    } else if (time > end + extra || time < start) {
        return false; // 800E0EC0
    }

    // Camera axes in world space (row-vector view: columns of the rotation).
    // 800E1C70 builds the corners in view space around the centre the saved
    // modelview (800E1A40) transforms; the sizes are view-space sizes the
    // model scale never enters (igPointSpriteExt stores 0.5 * w, h at
    // 800E3618 / 800E3650).
    // 800E1C70's other path, for the point sprite extension's mode (+0x24)
    // 1 (centre projected through the matrix 800E2044 builds, divided by w,
    // sizes in projection units), is IG_GFX_SPRITE_SIZE_SCREEN_COORDINATE:
    // the array's configure (800E0010, 0x800E0308) and draw (800E0EC0,
    // 0x800E1130) set the mode from igParticleFormat _spriteSpace (+0x24)
    // through the extension's vtable +0x88 (800C2E2C). All 2717 particle
    // formats in the data have _spriteType POINTS (+0x20 = 1) and
    // _spriteSpace WORLD_COORDINATE (0), so only this view-space path runs.
    const Vec3f right{view(0, 0), view(1, 0), view(2, 0)};
    const Vec3f up{view(0, 1), view(1, 1), view(2, 1)};

    // Particles first(+0x34) .. first + count(+0x38) (loop test 800E0C74).
    for (std::uint32_t i = first; i < first + count; ++i) {
        const auto p = particle_record(data, i, stride);
        if (p.empty()) break;
        float t = time;
        if (bec) {
            const float offset = read_f32(p, 0x90);
            if (offset != 0.0f && end > 0.0f) t = std::fmod(time + offset, end);
        }
        const Vec3f local{quadratic(p, 0x00, 0x0C, t), quadratic(p, 0x04, 0x0C, t), quadratic(p, 0x08, 0x0C, t)};
        const Vec3f center = transform_point(local, model);
        const float a = quadratic(p, 0x30, 0x10, t);
        const float w = quadratic(p, 0x54, 0x08, t), h = one_size ? w : quadratic(p, 0x58, 0x08, t);
        if (w <= 0.0f || h <= 0.0f || a <= 0.0f) continue;
        float u0 = read_f32(p, 0x6C), v0 = read_f32(p, 0x70), u1 = read_f32(p, 0x74), v1 = read_f32(p, 0x78);
        if (bec) {
            u0 += read_f32(p, 0x94) * t + read_f32(p, 0x9C) * t * t;
            v0 += read_f32(p, 0x98) * t + read_f32(p, 0xA0) * t * t;
            u1 += read_f32(p, 0xA4) * t + read_f32(p, 0xAC) * t * t;
            v1 += read_f32(p, 0xA8) * t + read_f32(p, 0xB0) * t * t;
            // The rectangle snaps down to the image grid of the texture.
            if (x_images > 1.0f) {
                u0 -= std::fmod(u0, 1.0f / x_images);
                u1 -= std::fmod(u1, 1.0f / x_images);
            }
            if (y_images > 1.0f) {
                v0 -= std::fmod(v0, 1.0f / y_images);
                v1 -= std::fmod(v1, 1.0f / y_images);
            }
        }
        Vec3f ax = right * (w * 0.5f), ay = up * (h * 0.5f);
        if (!bec && rotation_terms > 0) {
            // 800E0C44: the sprite turns in the view plane.
            const float angle = read_f32(p, 0x84) + read_f32(p, 0x80) * t + read_f32(p, 0x7C) * t * t;
            const float c = dw4::sim::cos(angle), s = dw4::sim::sin(angle);
            const Vec3f rx = ax * c + ay * s, ry = ay * c - ax * s;
            ax = rx;
            ay = ry;
        }
        const auto index = std::uint32_t(out.positions.size());
        out.positions.push_back(center - ax + ay);
        out.positions.push_back(center + ax + ay);
        out.positions.push_back(center + ax - ay);
        out.positions.push_back(center - ax - ay);
        const std::uint32_t color = std::uint32_t(color_byte(p, 0x24, t)) | (std::uint32_t(color_byte(p, 0x28, t)) << 8) |
                                    (std::uint32_t(color_byte(p, 0x2C, t)) << 16) | (std::uint32_t(color_byte(p, 0x30, t)) << 24);
        out.colors.insert(out.colors.end(), 4, color);
        out.texcoords.insert(out.texcoords.end(), {u0, v0, u1, v0, u1, v1, u0, v1});
        out.indices.insert(out.indices.end(), {index, index + 2, index + 1, index, index + 3, index + 2});
    }
    out.valid = !out.indices.empty();
    return out.valid;
}

} // namespace dw4::engine
