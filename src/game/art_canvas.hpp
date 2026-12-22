#pragma once

// The drawing tools of our own pictures (the controller pictures of
// button_art.cpp, the stat icons of stat_art.cpp): signed distances and an
// anti-aliased canvas. Plain CPU code: the same input gives the same pixels.
#include "art_image.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dw4::game::art {

// ---------------------------------------------------------------------------
// Signed distances (pixels; negative inside) and an anti-aliased canvas.

struct Vec2 {
    float x = 0, y = 0;
};

inline float length(float x, float y) { return std::sqrt(x * x + y * y); }

inline float sd_circle(float px, float py, float cx, float cy, float r) { return length(px - cx, py - cy) - r; }

// A rectangle of half size hw x hh with corner radius rad.
inline float sd_box(float px, float py, float cx, float cy, float hw, float hh, float rad) {
    rad = std::min({rad, hw, hh});
    const float qx = std::fabs(px - cx) - (hw - rad), qy = std::fabs(py - cy) - (hh - rad);
    return length(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - rad;
}

inline float sd_segment(float px, float py, Vec2 a, Vec2 b) {
    const float bax = b.x - a.x, bay = b.y - a.y, pax = px - a.x, pay = py - a.y;
    const float den = bax * bax + bay * bay;
    const float h = den > 0 ? std::clamp((pax * bax + pay * bay) / den, 0.0f, 1.0f) : 0.0f;
    return length(pax - bax * h, pay - bay * h);
}

// Any simple polygon (the even-odd rule decides the sign).
inline float sd_polygon(float px, float py, const std::vector<Vec2>& v) {
    float d = 1e9f;
    bool inside = false;
    for (std::size_t i = 0, j = v.size() - 1; i < v.size(); j = i++) {
        d = std::min(d, sd_segment(px, py, v[j], v[i]));
        if (((v[i].y > py) != (v[j].y > py)) && (px < (v[j].x - v[i].x) * (py - v[i].y) / (v[j].y - v[i].y) + v[i].x)) inside = !inside;
    }
    return inside ? -d : d;
}

struct Color {
    float r = 0, g = 0, b = 0, a = 1;
};
constexpr Color hex(unsigned value, float alpha = 1.0f) {
    return {float((value >> 16) & 0xFF) / 255.0f, float((value >> 8) & 0xFF) / 255.0f, float(value & 0xFF) / 255.0f, alpha};
}

class Canvas {
public:
    Canvas(int width, int height) : width_(width), height_(height), px_(std::size_t(width) * std::size_t(height) * 4, 0.0f) {}
    int width() const { return width_; }
    int height() const { return height_; }

    // Fills where sdf(x, y) < 0 inside the box (pixel centres), the edge
    // anti-aliased over one pixel.
    template <class Sdf>
    void fill(float x0, float y0, float x1, float y1, Color color, Sdf sdf) {
        const int ix0 = std::max(0, int(std::floor(x0)) - 1), iy0 = std::max(0, int(std::floor(y0)) - 1);
        const int ix1 = std::min(width_ - 1, int(std::ceil(x1)) + 1), iy1 = std::min(height_ - 1, int(std::ceil(y1)) + 1);
        for (int y = iy0; y <= iy1; ++y)
            for (int x = ix0; x <= ix1; ++x) {
                const float d = sdf(float(x) + 0.5f, float(y) + 0.5f);
                const float coverage = std::clamp(0.5f - d, 0.0f, 1.0f);
                if (coverage > 0.0f) over(x, y, color, coverage);
            }
    }
    ArtImage image() const {
        ArtImage out(width_, height_);
        for (std::size_t i = 0; i < std::size_t(width_) * std::size_t(height_); ++i) {
            const float a = px_[i * 4 + 3];
            auto& o = out.rgba;
            if (a <= 0.0f) {
                // Transparent texels carry the outline's colour, so filtering
                // never pulls a light fringe in.
                o[i * 4] = 14, o[i * 4 + 1] = 14, o[i * 4 + 2] = 20, o[i * 4 + 3] = 0;
                continue;
            }
            for (int c = 0; c < 3; ++c) o[i * 4 + c] = std::uint8_t(std::lround(std::clamp(px_[i * 4 + c] / a, 0.0f, 1.0f) * 255.0f));
            o[i * 4 + 3] = std::uint8_t(std::lround(std::clamp(a, 0.0f, 1.0f) * 255.0f));
        }
        return out;
    }

private:
    void over(int x, int y, Color c, float coverage) {
        float* p = &px_[(std::size_t(y) * std::size_t(width_) + std::size_t(x)) * 4];
        const float a = c.a * coverage;
        p[0] = c.r * a + p[0] * (1 - a);
        p[1] = c.g * a + p[1] * (1 - a);
        p[2] = c.b * a + p[2] * (1 - a);
        p[3] = a + p[3] * (1 - a);
    }
    int width_, height_;
    std::vector<float> px_; // premultiplied RGBA
};

// ---------------------------------------------------------------------------
// Shapes.

inline void circle(Canvas& c, float cx, float cy, float r, Color color) {
    c.fill(cx - r, cy - r, cx + r, cy + r, color, [&](float x, float y) { return sd_circle(x, y, cx, cy, r); });
}
inline void ring(Canvas& c, float cx, float cy, float r, float half, Color color) {
    c.fill(cx - r - half, cy - r - half, cx + r + half, cy + r + half, color,
           [&](float x, float y) { return std::fabs(sd_circle(x, y, cx, cy, r)) - half; });
}
inline void box(Canvas& c, float cx, float cy, float hw, float hh, float rad, Color color) {
    c.fill(cx - hw, cy - hh, cx + hw, cy + hh, color, [&](float x, float y) { return sd_box(x, y, cx, cy, hw, hh, rad); });
}
inline void box_ring(Canvas& c, float cx, float cy, float hw, float hh, float rad, float half, Color color) {
    c.fill(cx - hw - half, cy - hh - half, cx + hw + half, cy + hh + half, color,
           [&](float x, float y) { return std::fabs(sd_box(x, y, cx, cy, hw, hh, rad)) - half; });
}
inline void line(Canvas& c, Vec2 a, Vec2 b, float radius, Color color) {
    c.fill(std::min(a.x, b.x) - radius, std::min(a.y, b.y) - radius, std::max(a.x, b.x) + radius, std::max(a.y, b.y) + radius, color,
           [&](float x, float y) { return sd_segment(x, y, a, b) - radius; });
}
inline void polygon(Canvas& c, const std::vector<Vec2>& points, Color color, float grow = 0.0f) {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const auto& p : points) x0 = std::min(x0, p.x), y0 = std::min(y0, p.y), x1 = std::max(x1, p.x), y1 = std::max(y1, p.y);
    c.fill(x0 - grow, y0 - grow, x1 + grow, y1 + grow, color, [&](float x, float y) { return sd_polygon(x, y, points) - grow; });
}
inline void polygon_ring(Canvas& c, const std::vector<Vec2>& points, float half, Color color) {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const auto& p : points) x0 = std::min(x0, p.x), y0 = std::min(y0, p.y), x1 = std::max(x1, p.x), y1 = std::max(y1, p.y);
    c.fill(x0 - half, y0 - half, x1 + half, y1 + half, color, [&](float x, float y) { return std::fabs(sd_polygon(x, y, points)) - half; });
}

} // namespace dw4::game::art
