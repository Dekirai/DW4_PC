#include "form_portrait.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace dw4::game {
namespace {

using namespace engine;
constexpr int size = 96, side = 2 * size;

struct Vertex {
    Vec3f p;
    float u, v;
};

struct Sample {
    float depth = -std::numeric_limits<float>::infinity();
    const std::uint8_t* color{};
};

// The loader has already checked the mesh, texture and palette indices.
Vec3f skin(const GeometryData& g, std::size_t i, std::span<const Mat4> idle) {
    Vec3f p{};
    for (std::size_t k = i * g.weight_count; k < (i + 1) * g.weight_count; ++k)
        p = p + transform_point(g.positions[i], idle[g.blend_indices[k]]) * g.weights[k];
    return p;
}

bool triangle(const Vertex& a, const Vertex& b, const Vertex& c, const FormImage& image,
              std::vector<Sample>& samples, int& budget) {
    const Vec3f ab = b.p - a.p, ac = c.p - a.p;
    const float area = ab.x * ac.y - ab.y * ac.x;
    if (std::abs(area) < 1e-5f) return true;
    auto bound = [](float p) { return int(std::clamp(p, 0.f, float(side - 1))); };
    const int left = bound(std::min({a.p.x, b.p.x, c.p.x}));
    const int right = bound(std::max({a.p.x, b.p.x, c.p.x}));
    const int top = bound(std::min({a.p.y, b.p.y, c.p.y}));
    const int bottom = bound(std::max({a.p.y, b.p.y, c.p.y}));
    // Bound the work even for a malformed pack of overlapping full-screen triangles.
    budget -= (right - left + 1) * (bottom - top + 1);
    if (budget < 0) return false;
    for (int y = top; y <= bottom; ++y) {
        for (int x = left; x <= right; ++x) {
            const float dx = float(x) + 0.5f - a.p.x, dy = float(y) + 0.5f - a.p.y;
            const float u = (dx * ac.y - dy * ac.x) / area;
            const float v = (ab.x * dy - ab.y * dx) / area;
            if (u < 0 || v < 0 || u + v > 1) continue;
            auto& sample = samples[y * side + x];
            const float depth = a.p.z + u * ab.z + v * ac.z;
            if (depth <= sample.depth) continue;
            auto texel = [&](float p, float q, float r, int n) {
                const float t = std::clamp(p + u * (q - p) + v * (r - p), 0.f, 1.f);
                return std::min(int(t * float(n)), n - 1);
            };
            const int s = texel(a.u, b.u, c.u, image.width);
            const int t = texel(a.v, b.v, c.v, image.height);
            const auto* rgba = image.pixels.data() + 4 * (t * image.width + s);
            if (rgba[3] > 25) sample = {depth, rgba};
        }
    }
    return true;
}

FormImage resolve(const std::vector<Sample>& samples) {
    FormImage result{size, size, std::vector<std::uint8_t>(size * size * 4)};
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            // Average covered samples in premultiplied space, return straight RGBA.
            int alpha = 0;
            std::array<int, 3> rgb{};
            for (int j = 0; j < 4; ++j) {
                const int sx = 2 * x + j % 2, sy = 2 * y + j / 2;
                const float dx = float(sx - size) + 0.5f, dy = float(sy - size) + 0.5f;
                const auto* color = samples[sy * side + sx].color;
                if (!color || dx * dx + dy * dy > size * size) continue;
                alpha += color[3];
                for (int k = 0; k < 3; ++k) rgb[k] += color[k] * color[3];
            }
            if (alpha == 0) continue;
            auto* out = result.pixels.data() + 4 * (y * size + x);
            for (int k = 0; k < 3; ++k) out[k] = std::uint8_t((rgb[k] + alpha / 2) / alpha);
            out[3] = std::uint8_t((alpha + 2) / 4);
        }
    }
    return result;
}

} // namespace

engine::FormImage form_portrait(std::span<const PortraitPart> parts, std::span<const engine::Mat4> idle) {
    if (idle.empty()) return {};
    float height = 0;
    for (auto part : parts) {
        if (!part.mesh || !part.image) return {};
        for (std::size_t i = 0; i < part.mesh->positions.size(); ++i)
            height = std::max(height, skin(*part.mesh, i, idle).y);
    }
    if (height < 0.01f) return {};

    // The standing pose faces +Z. Look from 38 degrees to its left and frame
    // the head and collar relative to the crest so custom heights work too.
    const Vec3f right{0.788011f, 0, -0.615661f};
    const auto eye = normalize(Vec3f{-right.z, -0.1f, right.x});
    const auto up = cross(eye, right);
    const Vec3f focus{0, 0.914f * height, 0};
    const float zoom = side / (0.19f * height);
    std::vector<Sample> samples(side * side);
    std::vector<Vertex> vertices;
    int budget = 16'000'000;
    for (auto [mesh, image] : parts) {
        vertices.resize(mesh->positions.size());
        for (std::size_t i = 0; i < vertices.size(); ++i) {
            const Vec3f p = skin(*mesh, i, idle);
            const float x = dot(p, right) + 0.01f * height, y = dot(focus - p, up);
            vertices[i] = {{size + x * zoom, size + y * zoom, dot(p, eye)},
                           mesh->texcoords[2 * i], mesh->texcoords[2 * i + 1]};
        }
        const auto& indices = mesh->indices;
        for (std::size_t i = 0; i < indices.size(); i += 3)
            if (!triangle(vertices[indices[i]], vertices[indices[i + 1]], vertices[indices[i + 2]],
                          *image, samples, budget)) return {};
    }
    return resolve(samples);
}

} // namespace dw4::game
