#pragma once

// Online presentation only. The game effect x_099etrns01a runs in ACTION2.
// Replaying its controller would enter the simulation. These silent effects
// share the floor's one streamed, depth-tested host mesh.
#include "online/look.hpp"
#include "presence_data.hpp"
#include "dw4/engine/scene_graph.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace dw4::game::online::look {

inline bool town(std::string_view stage) {
    if (stage.size() != 8) return false;
    constexpr std::string_view prefix = "stagml";
    for (std::size_t i = 0; i < prefix.size(); ++i)
        if ((stage[i] | 32) != prefix[i]) return false;
    return stage.substr(6) == "02" || (stage[6] == '1' && stage[7] >= '1' && stage[7] <= '4');
}

inline bool adventure(std::string_view stage) {
    const auto* area = find_area(stage);
    if (!area) return false;
    const std::string_view kind = area->kind;
    return kind == "field" || kind == "dungeon";
}

class LobbyLooks {
    using Point = engine::Vec3f;
    using Id = std::uint32_t;
    struct Sample { Point p; double at; };
    struct Path { std::deque<Sample> samples; double seen{}; bool storm{}; };
    struct Arrival { double until; std::optional<Sample> start; int variant; };
    std::map<Id, Path> trails_;
    std::map<Id, Arrival> entrances_;
    engine::GeometryData mesh_;
    std::string stage_;
    Id self_{};

    static float squared(Point a, Point b) {
        const auto d = a - b;
        return d.x * d.x + d.y * d.y + d.z * d.z;
    }
    void quad(Point a, Point b, Point c, Point d, std::uint32_t rgb, float alpha) {
        const auto i = std::uint32_t(mesh_.positions.size());
        const auto packed = (rgb >> 24) | ((rgb >> 8) & 0xFF00u) | ((rgb << 8) & 0xFF0000u) |
                            (std::uint32_t(std::clamp(alpha, 0.0f, 1.0f) * 255) << 24);
        mesh_.positions.insert(mesh_.positions.end(), {a, b, c, d});
        mesh_.colors.insert(mesh_.colors.end(), 4, packed);
        mesh_.indices.insert(mesh_.indices.end(), {i, i + 1, i + 2, i, i + 2, i + 3});
    }
    void ring(Point p, std::uint32_t colour, double now) {
        // Constant angle step, just one sine and cosine per ring.
        const auto at = float(std::fmod(now * .36, 6.28318530718));
        float x = std::cos(at), z = std::sin(at);
        auto point = [&](float dx, float dz, float r) { return Point{p.x + dx * r, p.y + .16f, p.z + dz * r}; };
        for (int i = 0; i < 48; ++i) {
            const float dx = .99144486f * x - .13052619f * z, dz = .13052619f * x + .99144486f * z;
            if (i % 12 != 11) {
                const float r = i % 12 == 0 ? 5.2f : 4.65f;
                quad(point(x, z, 4.25f), point(x, z, r), point(dx, dz, r), point(dx, dz, 4.25f), colour, .74f);
            }
            x = dx;
            z = dz;
        }
    }
    static constexpr float tau = 6.28318530718f;
    static constexpr std::uint32_t sunlight = 0xFFF6BDFFu, ice = 0xC8FAFFFFu;
    static Point radial(float angle) { return {std::cos(angle), 0, std::sin(angle)}; }
    static Point tangent(Point v) { return {-v.z, 0, v.x}; }

    void shard(Point p, Point axis, Point width, std::uint32_t colour, float alpha) {
        quad(p - axis, p + width, p + axis, p - width, colour, alpha);
    }

    // Three tapering arcs with bright tips. At rest an inner set of rays
    // counter-rotates so the two layers are legible against a moving floor.
    void orbit(Point p, std::uint32_t colour, float angle, float radius, float alpha) {
        p.y += .20f;
        auto u = radial(angle);
        for (int i = 0; i < 36; ++i) {
            const auto v = u * .98480775f + tangent(u) * .17364818f; // ten degrees
            const int step = i % 12;
            if (step < 10) {
                const float f = float(step) / 10;
                const float w = .08f + .27f * f;
                quad(p + u * (radius - w), p + u * (radius + w), p + v * (radius + w + .027f), p + v * (radius - w - .027f),
                     colour, alpha * (.22f + .73f * f));
                if (step == 9) {
                    const auto tip = p + v * radius;
                    shard(tip, v * 1.24f, tangent(v) * .68f, colour, alpha);
                    shard(tip, v * .90f, tangent(v) * .29f, sunlight, alpha);
                    shard(tip, tangent(v) * .88f, v * .23f, sunlight, alpha);
                }
            }
            u = v;
        }
    }
    void solar(Point p, std::uint32_t colour, double now) {
        const auto angle = float(std::fmod(now * .8, tau));
        orbit(p, colour, angle, 5.2f, .97f);
        p.y += .21f;
        for (int i = 0; i < 12; ++i) {
            const auto ray = radial(tau * float(i) / 12 - angle);
            const bool long_ray = i % 3 == 0;
            shard(p + ray * 3.8f, ray * (long_ray ? .90f : .45f), tangent(ray) * .24f, long_ray ? sunlight : colour, .90f);
        }
    }

    // Two rings of crystalline petals. Cosmetic motion uses presentation time only.
    void bloom(Point p, std::uint32_t colour, double now) {
        p.y += .21f;
        const float phase = float(std::fmod(now * .6, tau));
        for (int i = 0; i < 8; ++i) {
            const float angle = tau * float(i) / 8;
            const auto outer = radial(angle + phase);
            const auto inner = radial(angle - phase);
            const float pulse = .5f + .5f * std::sin(phase * 4 + angle * 2);
            shard(p + outer * (4.0f + .5f * pulse), outer * (1.1f + .4f * pulse), tangent(outer) * .63f, colour, .88f);
            shard(p + outer * (4.6f + .5f * pulse), outer * .45f, tangent(outer) * .23f, ice, .9f);
            shard(p + inner * 2.5f, inner * .62f, tangent(inner) * .32f, ice, .53f);
        }
    }

    // A broad tinted stroke and a narrow, pale core in the same mesh.
    void bolt(Point a, Point b, Point width, std::uint32_t colour, float alpha) {
        quad(a - width, a + width, b + width, b - width, colour, .80f * alpha);
        width = width * .32f;
        quad(a - width, a + width, b + width, b - width, ice, alpha);
    }
    void wake(const std::deque<Sample>& samples, Point p, std::uint32_t colour, double now) {
        // Kinks stay fixed on the path as it fades. Include the unsampled
        // distance to the feet so a fast runner never outruns the stroke.
        const Point lift{0, .23f, 0};
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const auto& s = samples[i];
            const auto a = s.p + lift, b = (i + 1 == samples.size() ? p : samples[i + 1].p) + lift;
            const auto side = tangent(b - a);
            const float length = engine::length(side);
            if (length < .1f) continue;
            const auto unit = side * (1 / length);
            const float energy = 1 - float(now - s.at);
            const auto width = unit * (.12f + .32f * energy);
            const float kink = std::min(length * .50f, 1.4f) * float(std::sin(s.at * 31));
            const auto joint = (a + b) * .5f + unit * kink;
            bolt(a, joint, width, colour, energy);
            bolt(joint, b, width, colour, energy);
            if (std::abs(kink) > .65f)
                shard(joint + unit * kink, unit * kink, (b - a) * .09f, colour, energy);
        }
        // Two small bolts travel around the feet even when standing still.
        const auto angle = float(std::fmod(now * 1.8, tau));
        for (const float sign : {-1.0f, 1.0f}) {
            const auto u = radial(angle) * sign, v = tangent(u);
            const auto centre = p + lift + u * 3.95f;
            const auto a = centre + u * .51f + v * .31f, b = centre - u * .51f - v * .31f;
            bolt(centre - v * 2.4f, a, u * .28f, colour, .97f);
            bolt(a, b, v * .28f, colour, .97f);
            bolt(b, centre + v * 2.4f, u * .28f, colour, .97f);
        }
    }
    void trail(Id id, Point p, std::uint32_t colour, double now, bool storm) {
        auto& path = trails_[id];
        auto& samples = path.samples;
        if (path.storm != storm) samples.clear();
        path.storm = storm;
        path.seen = now;
        while (!samples.empty() && now - samples.front().at >= 1) samples.pop_front();
        if (!samples.empty() && squared(samples.back().p, p) > 24 * 24) samples.clear();
        if (samples.empty() || (now - samples.back().at >= .055 && squared(samples.back().p, p) > .6f)) samples.push_back({p, now});
        if (storm) return wake(samples, p, colour, now);
        for (const auto& s : samples) {
            const float age = float(now - s.at);
            const float w = .68f * (1 - age);
            const auto [x, h, z] = s.p;
            const float y = h + .17f;
            quad({x - w, y, z}, {x, y, z + w}, {x + w, y, z}, {x, y, z - w}, colour, (1 - age) * .75f);
        }
    }
    void sunburst(Point p, std::uint32_t colour, float t) {
        const float u = 1 - t, spread = 1 - u * u * u;
        const float alpha = std::min(1.0f, std::min(12 * t, 2 * u));
        orbit(p, colour, spread, 1.5f + 6.7f * spread, alpha);
        for (int i = 0; i < 16; ++i) {
            const auto v = radial(tau * float(i) / 16);
            const float size = (i % 2 ? .72f : 1.0f) * spread;
            const auto centre = p + Point{0, .24f, 0} + v * (5.4f * size);
            shard(centre, v * (4.1f * size), tangent(v) * (.79f * size), colour, alpha);
            shard(centre, v * (3.4f * size), tangent(v) * (.33f * size), sunlight, alpha);
            // Stagger the sparks into two waves rising from the rays.
            const float age = t * 1.30f - (i % 2 ? .30f : 0);
            if (age <= 0 || age >= 1) continue;
            const float pulse = 4 * age * (1 - age);
            const auto r = radial(tau * float(i) / 16 + age);
            const auto spark = p + r * (3 + 3 * pulse) + Point{0, age * (i % 2 ? 10.0f : 14.0f), 0};
            shard(spark, {0, 2.2f * pulse, 0}, tangent(r) * (.64f * pulse), colour, pulse);
            shard(spark, {0, 1.5f * pulse, 0}, tangent(r) * (.30f * pulse), sunlight, pulse);
        }
    }

    void thunder_gate(Point p, std::uint32_t colour, float t) {
        const float alpha = std::min(1.0f, std::min(10 * t, 3 * (1 - t)));
        const float rise = std::min(1.0f, 3 * t);
        // Two crossing arches read from either side of the lobby. The
        // branches drift continuously rather than flashing on and off.
        p.y += .21f;
        for (int i = 0; i < 4; ++i) {
            const float angle = tau * float(i) / 4 + t * .55f;
            const auto r = radial(angle), v = tangent(r);
            const float bend = .83f * std::sin(19 * t + float(i));
            const auto at = [&](float distance, float height, float offset) {
                return p + r * distance + v * offset + Point{0, rise * height, 0};
            };
            const Point arc[]{at(5.3f, 0, 0), at(4.0f, 4.7f, bend), at(6.2f, 4.1f, 0), at(4.4f, 10.4f, -bend),
                              at(5.1f, 10.1f, 0), at(2.4f, 13.1f, bend), at(0, 14.2f, 0)};
            for (int j = 0; j < 6; ++j) bolt(arc[j], arc[j + 1], v * (j < 4 ? .47f : .31f), colour, alpha);
            bolt(arc[1], at(7.5f, 6.8f, 1.1f), v * .20f, colour, alpha * .79f);
            shard(arc[0], r * 2.3f, v * .7f, colour, alpha);
            shard(arc[0], v * 1.5f, r * .26f, ice, alpha);
        }
    }

    void arrival(Id id, Point p, std::uint32_t colour, double now, int& playing) {
        const auto found = entrances_.find(id);
        if (found == entrances_.end()) return;
        auto& e = found->second;
        if (!e.start) {
            if (playing >= 3) {
                entrances_.erase(found);
                return;
            }
            e.start = Sample{p, now};
            e.until = now + 1.45;
            ++playing;
        }
        p = e.start->p;
        const float age = float(now - e.start->at);
        if (age <= 0) return;
        if (e.variant == 2) return sunburst(p, colour, age / 1.45f);
        if (e.variant == 3) return thunder_gate(p, colour, age / 1.45f);
        for (int k = 0; k < 18; ++k) {
            const float t = age - float(k % 6) * .08f;
            if (t <= 0 || t >= 1) continue;
            const float a = float(k) * 2.4f, w = .57f * (1 - t * .6f);
            const float x = p.x + 4 * std::cos(a), y = p.y + 13 * t, z = p.z + 4 * std::sin(a);
            const float dx = w * std::sin(a), dz = -w * std::cos(a);
            quad({x - dx, y, z - dz}, {x - dx, y + w * 2, z - dz}, {x + dx, y + w * 2, z + dz}, {x + dx, y, z + dz},
                 colour, 3.8f * t * (1 - t));
        }
    }

public:
    using Figure = std::pair<Id, Point>;
    void clear() {
        trails_.clear();
        entrances_.clear();
        stage_.clear();
        self_ = 0;
    }

    // Only figures actually rendered this pass, independent of name tags.
    template<class Style>
    std::optional<engine::DrawItem> draw(std::string_view stage, Id self, std::optional<Point> own, std::span<const Figure> figures,
                                        std::span<const Id> arrived, Style style, bool others, bool handheld, double now) {
        if (stage_ != stage || self_ != self) clear();
        if (!self || (!town(stage) && !adventure(stage))) return std::nullopt;
        self_ = self;
        stage_ = stage;
        mesh_.positions.clear();
        mesh_.colors.clear();
        mesh_.indices.clear();
        int playing = 0;
        std::erase_if(entrances_, [&](const auto& entry) {
            const auto s = style(entry.first);
            if (now >= entry.second.until || (!others && entry.first != self) || !symbol(s) || entry.second.variant != entrance(s)) return true;
            if (entry.second.start) ++playing;
            return false;
        });
        for (const auto id : arrived)
            if ((id == self || others) && symbol(style(id)) && entrances_.size() < 64)
                entrances_.try_emplace(id, Arrival{now + 3, std::nullopt, entrance(style(id))});
        auto show = [&](Id id, Point p) {
            const auto s = style(id);
            if (!symbol(s)) return;
            const auto colour = ink(s);
            switch (floor(s)) {
            case 1: ring(p, colour, now); break;
            case 2: trail(id, p, colour, now, false); break;
            case 3: solar(p, colour, now); break;
            case 4: trail(id, p, colour, now, true); break;
            case 5: bloom(p, colour, now); break;
            }
            arrival(id, p, colour, now, playing);
        };
        if (own) {
            show(self, *own);
            if (others) {
                constexpr std::size_t max = 30;
                const std::size_t cap = handheld ? 10 : max;
                std::array<Figure, max> nearest{};
                std::size_t count = 0;
                for (const auto& f : figures) {
                    if (f.first == self || !symbol(style(f.first))) continue;
                    const float distance = squared(f.second, *own);
                    std::size_t pos = count;
                    while (pos && squared(nearest[pos - 1].second, *own) > distance) {
                        if (pos < cap) nearest[pos] = nearest[pos - 1];
                        --pos;
                    }
                    if (pos < cap) nearest[pos] = f;
                    count = std::min(cap, count + 1);
                }
                for (std::size_t i = 0; i < count; ++i) show(nearest[i].first, nearest[i].second);
            }
        }
        std::erase_if(trails_, [now](const auto& entry) { return entry.second.seen != now; });
        if (mesh_.positions.empty()) return std::nullopt;
        // The streamed buffer cache keys each part by address and serial.
        // This mesh keeps its address while the figures and the effects move.
        mesh_.serial.value = engine::GeometrySerial::next();
        mesh_.valid = mesh_.streamed = true;
        engine::DrawItem item;
        item.geometry = &mesh_;
        item.state.lighting = item.state.cull_enabled = item.state.alpha_test = item.state.depth_write = false;
        item.state.blend_enabled = true;
        return item;
    }
};

} // namespace dw4::game::online::look
