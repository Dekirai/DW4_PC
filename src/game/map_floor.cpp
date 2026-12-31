#include "map_floor.hpp"

#include "hud_zones.hpp"

#include <algorithm>
#include <cmath>

namespace dw4::game {
namespace {

constexpr int kMaxSide = 1536;
constexpr int kPadding = 6;
constexpr float kLimit = 1000000.0f;

bool valid(const engine::Vec3f& v) {
    return std::abs(v.x) < kLimit && std::abs(v.y) < kLimit && std::abs(v.z) < kLimit;
}

bool use(const engine::CollisionTriangle& t, const engine::CollisionWorld& world) {
    return (t.kind & 3u) && world.group_enabled(t.group) && valid(t.a) && valid(t.b) && valid(t.c);
}

struct Point { float x, z; };

float edge(Point a, Point b, float x, float z) {
    return (b.x - a.x) * (z - a.z) - (b.z - a.z) * (x - a.x);
}

std::uint32_t rgba(unsigned r, unsigned g, unsigned b, unsigned a) {
    return r | (g << 8) | (b << 16) | (a << 24);
}

} // namespace

float MapFloor::extent() const { return density > 0 ? float(std::max(width, height)) / density : 0.0f; }

MapFloor build_map_floor(std::span<const engine::CollisionTriangle> triangles, const engine::CollisionWorld& world) {
    float x0 = kLimit, z0 = kLimit, x1 = -kLimit, z1 = -kLimit;
    for (const auto& t : triangles) {
        if (!use(t, world) || !(t.kind & 1u)) continue;
        if (std::abs(edge({t.a.x, t.a.z}, {t.b.x, t.b.z}, t.c.x, t.c.z)) < 1e-6f) continue;
        for (auto v : {t.a, t.b, t.c}) {
            x0 = std::min(x0, v.x);
            x1 = std::max(x1, v.x);
            z0 = std::min(z0, v.z);
            z1 = std::max(z1, v.z);
        }
    }
    if (x1 <= x0 || z1 <= z0) return {};
    MapFloor f;
    const float d = std::min(2.0f, float(kMaxSide - 2 * kPadding) / std::max(x1 - x0, z1 - z0));
    f.density = d;
    f.x = x0 - kPadding / d;
    f.z = z0 - kPadding / d;
    f.width = std::min(kMaxSide, int(std::ceil((x1 - x0) * d)) + 2 * kPadding);
    f.height = std::min(kMaxSide, int(std::ceil((z1 - z0) * d)) + 2 * kPadding);
    const int w = f.width, h = f.height;
    const auto project = [&](const engine::Vec3f& v) { return Point{(v.x - x0) * d + kPadding, (v.z - z0) * d + kPadding}; };
    const auto index = [w](int x, int z) { return std::size_t(z * w + x); };
    // 1 floor, 2 blocking wall. The two masks are combined only after all
    // triangles have been filled, so triangulation seams never become walls.
    std::vector<std::uint8_t> mask(std::size_t(w * h));
    const auto wall = [&](Point a, Point b) {
        // Walls past the walkable extent must not stretch the image or
        // produce unbounded line walks in a modded map.
        const float dx = b.x - a.x, dz = b.z - a.z;
        const int steps = std::clamp(int(std::ceil(std::max(std::abs(dx), std::abs(dz)))), 1, 2 * kMaxSide);
        for (int i = 0; i <= steps; ++i) {
            const float p = float(i) / float(steps);
            const int x = int(a.x + p * dx), z = int(a.z + p * dz);
            if (x > 0 && z > 0 && x < w - 1 && z < h - 1) mask[index(x, z)] |= 2;
        }
    };
    for (const auto& t : triangles) {
        if (!use(t, world)) continue;
        auto a = project(t.a), b = project(t.b), c = project(t.c);
        if (!(t.kind & 1u)) {
            wall(a, b);
            wall(b, c);
            wall(c, a);
            continue;
        }
        const float area = edge(a, b, c.x, c.z);
        if (std::abs(area) < 1e-5f) continue;
        if (area < 0) std::swap(b, c);
        const int left = std::max(1, int(std::min({a.x, b.x, c.x})));
        const int right = std::min(w - 2, int(std::max({a.x, b.x, c.x})));
        const int top = std::max(1, int(std::min({a.z, b.z, c.z})));
        const int bottom = std::min(h - 2, int(std::max({a.z, b.z, c.z})));
        for (int z = top; z <= bottom; ++z) {
            for (int x = left; x <= right; ++x) {
                const float px = float(x) + 0.5f, pz = float(z) + 0.5f;
                if (edge(a, b, px, pz) >= -0.001f && edge(b, c, px, pz) >= -0.001f && edge(c, a, px, pz) >= -0.001f)
                    mask[index(x, z)] |= 1;
            }
        }
    }
    // A thin cyan shoreline and a subdued blue halo on either side. Use
    // the same palette for the home server, fields and dungeon floors.
    f.pixels.resize(mask.size());
    for (int z = 1; z < h - 1; ++z) {
        for (int x = 1; x < w - 1; ++x) {
            const auto i = index(x, z);
            const auto near = mask[i - w] | mask[i + w] | mask[i - 1] | mask[i + 1];
            const auto all = mask[i - w] & mask[i + w] & mask[i - 1] & mask[i + 1];
            if (mask[i] & 2 || ((mask[i] & 1) && !(all & 1))) f.pixels[i] = rgba(123, 236, 255, 255);
            else if (near & 2) f.pixels[i] = rgba(66, 161, 210, 235);
            else if (mask[i] & 1) f.pixels[i] = rgba(51, 76, 151, 246);
            else if (near & 1) f.pixels[i] = rgba(55, 134, 200, 190);
        }
    }
    return f;
}

MapView map_view(float width, float height, float player_x, float player_z, const MapFloor& floor, int size, int zoom, bool fit,
                 const std::optional<HudPart>& keep_clear, HudPlacement placement) {
    const float unit = std::min(width, height);
    const float margin = std::round(unit * 0.022f);
    const int scaled = std::clamp(size, 60, 160) * std::clamp(placement.size, 60, 160) / 100;
    const float side = std::round(unit * 0.0032f * std::clamp(scaled, 40, 180));
    const float span = 44000.0f / std::clamp(zoom, 50, 250);
    MapView view{width - margin - side, margin, side, side / span, player_x, player_z};
    view.left = hud_edge(placement.x, width, side, margin, view.left);
    view.top = hud_edge(placement.y, height, side, margin, view.top);
    if (keep_clear) {
        // The HUD stays 4:3 in the middle of a wider viewport.
        const float pixel = std::min(width / 640.0f, height / 480.0f);
        const float x = (width - 640.0f * pixel) * 0.5f, y = (height - 480.0f * pixel) * 0.5f;
        const float bottom = y + keep_clear->bottom * pixel;
        if (view.left < x + keep_clear->right * pixel && view.left + side > x + keep_clear->left * pixel && view.top < bottom &&
            view.top + side > y + keep_clear->top * pixel) {
            view.top = std::ceil(bottom + margin);
            // (A large map below the results of four players would reach the
            // players' panels: as large as the room is.)
            const float foot = y + 480.0f * (1.0f - kPanelZone) * pixel;
            if (view.top + view.side > foot) {
                view.side = std::floor(foot - view.top);
                view.left = hud_edge(placement.x, width, view.side, margin, width - margin - view.side);
                view.scale = view.side / span;
            }
        }
    }
    if (fit && floor.extent() > 0) {
        view.x = floor.x + float(floor.width) * 0.5f / floor.density;
        view.z = floor.z + float(floor.height) * 0.5f / floor.density;
        const float reach = std::max({floor.extent() * 0.5f, std::abs(view.x - player_x), std::abs(view.z - player_z)});
        view.scale = view.side * 0.45f / reach;
    }
    return view;
}

} // namespace dw4::game
