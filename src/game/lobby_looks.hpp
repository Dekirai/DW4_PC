#pragma once

// Lobby presentation only. The game effect x_099etrns01a runs in ACTION2.
// Replaying its controller would enter the simulation. These silent squares
// instead share the floor's one streamed, depth-tested host mesh.
#include "online/look.hpp"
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

class LobbyLooks {
    using Point = engine::Vec3f;
    using Id = std::uint32_t;
    struct Sample { Point p; double at; };
    struct Path { std::deque<Sample> samples; double seen; };
    struct Arrival { double until; std::optional<Sample> start; };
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
    void trail(Id id, Point p, std::uint32_t colour, double now) {
        auto& path = trails_[id];
        auto& samples = path.samples;
        path.seen = now;
        while (!samples.empty() && now - samples.front().at >= 1) samples.pop_front();
        if (!samples.empty() && squared(samples.back().p, p) > 24 * 24) samples.clear();
        if (samples.empty() || (now - samples.back().at >= .055 && squared(samples.back().p, p) > .6f)) samples.push_back({p, now});
        for (const auto& s : samples) {
            const float age = float(now - s.at);
            const float w = .68f * (1 - age);
            const auto [x, h, z] = s.p;
            const float y = h + .17f;
            quad({x - w, y, z}, {x, y, z + w}, {x + w, y, z}, {x, y, z - w}, colour, (1 - age) * .75f);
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
        for (int k = 0; k < 18; ++k) {
            const float t = float(now - e.start->at) - float(k % 6) * .08f;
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
        if (!town(stage) || !self) return std::nullopt;
        self_ = self;
        stage_ = stage;
        mesh_.positions.clear();
        mesh_.colors.clear();
        mesh_.indices.clear();
        int playing = 0;
        std::erase_if(entrances_, [&](const auto& entry) {
            if (now >= entry.second.until || (!others && entry.first != self) || !symbol(style(entry.first))) return true;
            if (entry.second.start) ++playing;
            return false;
        });
        for (const auto id : arrived)
            if ((id == self || others) && symbol(style(id)) && entrances_.size() < 64)
                entrances_.try_emplace(id, Arrival{now + 3, std::nullopt});
        auto show = [&](Id id, Point p) {
            const auto s = style(id);
            if (!symbol(s)) return;
            const auto colour = ink(s);
            if (floor(s) == 1) ring(p, colour, now);
            if (floor(s) == 2) trail(id, p, colour, now);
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
