// The minimap uses drawable viewport coordinates, not the 4:3 HUD's
// coordinates. These checks exercise projection and the collision raster
// without a graphics context or original assets.
#include "map_floor.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace dw4::engine;
using namespace dw4::game;

int checks{};
void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

bool close(float a, float b) { return std::abs(a - b) < 0.001f; }

void views() {
    // At two texels per world unit, this non-square map spans -300..100
    // and 20..220. Its centre differs from both the origin and the player.
    const MapFloor floor{-300, 20, 2, 800, 400, {}};
    struct Viewport { float width, height, margin, side; };
    for (const auto& v : std::array<Viewport, 4>{{
             {1024, 768, 17, 246}, {1920, 1080, 24, 346}, {2520, 1080, 24, 346}, {720, 1280, 16, 230}
         }}) {
        const auto follow = map_view(v.width, v.height, 40, 85, floor, 100, 100, false);
        const float cx = v.width - v.margin - v.side * 0.5f, cy = v.margin + v.side * 0.5f;
        check(follow.top == v.margin && follow.left + v.side == v.width - v.margin && follow.side == v.side,
              "top right of the drawable viewport, sized from the short axis");
        check(close(follow.screen_x(40), cx) && close(follow.screen_y(85), cy), "player centred in follow mode");
        check(close(follow.screen_x(260), cx + v.side * 0.5f) && close(follow.screen_y(-135), v.margin),
              "equal X and Z scales with north at the top");
        const auto zoomed = map_view(v.width, v.height, -100, 120, floor, 100, 200, false);
        check(close(zoomed.scale, follow.scale * 2) && zoomed.side == follow.side && close(zoomed.screen_x(-100), cx) &&
                  close(zoomed.screen_y(120), cy), "zoom changes the visible span while following a moving player");
        const auto fit = map_view(v.width, v.height, 40, 85, floor, 100, 50, true);
        check(fit.side == v.side && fit.top == v.margin && close(fit.screen_x(-100), cx) && close(fit.screen_y(120), cy),
              "fit centres the floor, not the player");
        check(close(fit.screen_x(-300), cx - 0.45f * v.side) && close(fit.screen_x(100), cx + 0.45f * v.side) &&
                  close(fit.screen_y(20), cy - 0.225f * v.side), "fit keeps a five percent inset without stretching");
        const auto fit_zoomed = map_view(v.width, v.height, -90, 160, floor, 100, 250, true);
        check(close(fit.scale, fit_zoomed.scale) && close(fit_zoomed.screen_x(40), fit.screen_x(40)),
              "fit ignores zoom and movement inside the map");
        const auto outside = map_view(v.width, v.height, -100, 520, floor, 100, 100, true);
        check(close(outside.screen_y(520), cy + 0.45f * v.side) && close(outside.screen_x(-100), cx) &&
                  close(outside.scale, fit.scale * 0.5f), "fit keeps an outlying player visible");
    }
    const auto low = map_view(1600, 1000, 0, 0, floor, -1, 0, false);
    const auto high = map_view(1600, 1000, 0, 0, floor, 999, 999, false);
    check(low.side == 192 && close(low.scale, 192.0f / 880) && high.side == 512 && close(high.scale, 512.0f / 176),
          "size and zoom are clamped even when loaded from an edited settings file");
    const auto tall = map_view(1600, 1000, 40, 100, MapFloor{-60, -300, 2, 400, 800, {}}, 100, 100, true);
    check(close(tall.screen_y(-300), tall.top + 16) && close(tall.screen_y(100), tall.top + 304) &&
              close(tall.screen_x(-60), tall.left + 88), "a tall stage fits by height");
    for (const auto& empty : {MapFloor{}, MapFloor{0, 0, -1, 100, 100, {}}}) {
        const auto fallback = map_view(1600, 1000, 45, -90, empty, 100, 100, true);
        check(empty.extent() == 0 && fallback.x == 45 && fallback.z == -90 && close(fallback.scale, 320.0f / 440),
              "no floor to fit falls back to following the player");
    }
}

// The boss HP bar crosses the top of the 4:3 picture (i_bosshp06 of the last
// stage: 640 x 480 coordinates). The map gives way only where they meet.
void boss_bar_clear() {
    const MapFloor floor{-300, 20, 2, 800, 400, {}};
    const HudPart bar{89, 29, 551, 41};
    const auto plain = map_view(1024, 768, 40, 85, floor, 100, 100, false);
    const auto custom = map_view(1024, 768, 40, 85, floor, 100, 100, false, bar, {0, 100, 75, 50});
    check(custom.left == 17 && custom.top == 768 - 17 - custom.side && custom.side == 184 &&
              close(custom.screen_x(40), custom.left + 92) && close(custom.screen_y(85), custom.top + 92),
          "the scale and position are local to the map while the player stays in its centre");
    const auto across = map_view(1024, 768, 40, 85, floor, 100, 100, false, bar, {50, 0, 100, 100});
    check(across.top == 83 && close(across.screen_x(40), 512), "a centred map still clears the boss bar");
    const auto moved = map_view(1024, 768, 40, 85, floor, 100, 100, false, bar);
    check(plain.top == 17 && moved.top == 83 && moved.left == plain.left && moved.side == plain.side && moved.scale == plain.scale,
          "below the bar in a 4:3 picture, otherwise the same map");
    check(close(moved.screen_x(40), plain.screen_x(40)) && close(moved.screen_y(85), 83 + 123), "the player stays centred below the bar");
    const auto fit = map_view(1024, 768, 40, 85, floor, 100, 100, true, bar);
    check(fit.top == 83 && close(fit.screen_y(120), 83 + 123), "a fitted map moves as well");
    const auto largest = map_view(1024, 768, 40, 85, floor, 160, 100, false, bar);
    check(largest.top == 83 && largest.top + largest.side < 768 * 0.75f, "the largest map still ends above the player panels");
    // Widescreen: the bar stays in the middle.
    const auto wide = map_view(1920, 1080, 40, 85, floor, 100, 100, false, bar);
    check(wide.top == 24 && wide.left == 1550, "beside the bar the map keeps its corner");
    const auto reaching = map_view(1920, 1080, 40, 85, floor, 160, 100, false, bar);
    check(reaching.left == 1343 && reaching.top == 117, "a large map that reaches the bar goes below it");
    const auto apart = map_view(720, 1280, 40, 85, floor, 100, 100, false, bar);
    check(apart.top == 16, "nothing to clear above the picture");
    const auto aside = map_view(1024, 768, 40, 85, floor, 100, 100, false, HudPart{10, 29, 300, 41});
    check(aside.top == plain.top, "a HUD part on the left moves nothing");
}

// The results after a boss stand where its bar was, wider and higher (453 wide, a row for each player).
void results_clear() {
    const MapFloor floor{-300, 20, 2, 800, 400, {}};
    const HudPart four{93.5f, 9, 546.5f, 107}, one{93.5f, 9, 546.5f, 59};
    const auto plain = map_view(960, 720, 40, 85, floor, 100, 100, false);
    check(plain.left < four.right * 1.5f && plain.top < four.bottom * 1.5f, "in a 4:3 picture they would meet");
    for (const auto& part : {four, one}) {
        const auto moved = map_view(960, 720, 40, 85, floor, 100, 100, false, part);
        check(moved.top >= part.bottom * 1.5f + 16 && moved.top < part.bottom * 1.5f + 18 && moved.left == plain.left && moved.side == plain.side &&
                  moved.scale == plain.scale,
              "the same map below the panel");
    }
    check(map_view(1920, 1080, 40, 85, floor, 100, 100, false, four).top == 24, "in 16:9 the map keeps its corner beside the panel");
    const auto wide = map_view(1920, 1080, 40, 85, floor, 160, 100, false, four);
    check(wide.top == 265, "a large map goes below it there as well");
    for (const bool fit : {false, true}) {
        const auto largest = map_view(1024, 768, 40, 85, floor, 160, 100, fit, four), alone = map_view(1024, 768, 40, 85, floor, 160, 100, fit);
        check(largest.top == 189 && largest.top + largest.side <= 768 * 0.72f && largest.side > 300, "the largest map ends above the players' panels");
        check(largest.left + largest.side == alone.left + alone.side && close(largest.scale / largest.side, alone.scale / alone.side), "smaller, the same part of the floor");
    }
}

void raster() {
    CollisionWorld world;
    // A flat rectangle in two opposite windings, plus one switchable
    // upright wall through the middle. Group 0 is the world's first group.
    const CollisionTriangle a{{-8, 0, 10}, {8, 0, 10}, {8, 0, 18}, {}, 1, 1};
    const CollisionTriangle b{{-8, 0, 10}, {-8, 0, 18}, {8, 0, 18}, {}, 1, 1};
    const CollisionTriangle wall{{0, 0, 12}, {0, 5, 12}, {0, 5, 16}, {}, 2, 0};
    const auto base = build_map_floor(std::array{a, b}, world);
    check(base.width == 44 && base.height == 28 && base.pixels.size() == 44 * 28 && base.density == 2 &&
              base.x == -11 && base.z == 7 && base.extent() == 22, "six pixels of padding, even at negative positions");
    auto at = [](const MapFloor& f, int x, int z) { return f.pixels.at(std::size_t(z * f.width + x)); };
    const auto edge = at(base, 6, 14), fill = at(base, 12, 14), halo = at(base, 5, 14);
    check(!at(base, 4, 14) && !at(base, 39, 14) && (halo >> 24) && (halo >> 24) < (fill >> 24) &&
              (edge >> 24) == 255 && edge != fill && at(base, 37, 14) == edge, "transparent padding, halo, rim and fill");
    check(std::count(base.pixels.begin(), base.pixels.end(), fill) == 30 * 14, "no seams along the diagonal");
    const auto closed = build_map_floor(std::array{wall, b, a}, world);
    check(at(closed, 22, 14) == edge && at(closed, 21, 14) != fill && at(closed, 20, 14) == fill,
          "wall and adjacent outline survive the floor drawn over them");
    world.set_group_enabled(0, false);
    check(build_map_floor(std::array{a, b, wall}, world).pixels == base.pixels, "disabled wall removed");
    auto floor_switch = a;
    floor_switch.group = 0;
    check(build_map_floor(std::array{floor_switch}, world).pixels.empty(), "disabled floors do not set bounds");
    world.set_group_enabled(0, true);
    check(build_map_floor(std::array{a, b, wall}, world).pixels == closed.pixels, "restored wall after switch");

    auto bad = a;
    bad.c.y = std::numeric_limits<float>::quiet_NaN();
    auto infinite = b;
    infinite.b.z = std::numeric_limits<float>::infinity();
    auto excessive = a;
    excessive.c.x = 1000000;
    auto limit = a;
    limit.kind = 4;
    const CollisionTriangle line{{-3000, 1, -3000}, {-2000, 2, -2000}, {-1000, 3, -1000}, {}, 1};
    const CollisionTriangle distant{{900000, 0, 10}, {999999, 0, 12}, {900000, 1, 10}, {}, 2};
    check(build_map_floor({}, world).pixels.empty() && build_map_floor(std::array{wall, limit}, world).pixels.empty(),
          "no stage or walls alone produce no image");
    check(build_map_floor(std::array{bad, infinite, excessive, line}, world).extent() == 0, "no usable floor");
    const auto mixed = build_map_floor(std::array{bad, infinite, excessive, line, distant, a, b}, world);
    check(mixed.pixels == base.pixels && mixed.x == base.x && mixed.z == base.z, "invalid geometry cannot stretch the map");
    const CollisionTriangle large{{-3500, 0, -130}, {4120, 0, -130}, {-3500, 0, 70}, {}, 1};
    const auto scaled = build_map_floor(std::array{large}, world);
    check(scaled.width == 1536 && scaled.height == 52 && close(scaled.density, 0.2f) &&
              close((large.a.x - scaled.x) * scaled.density, 6) && close((large.a.z - scaled.z) * scaled.density, 6) &&
              at(scaled, 10, 10) == fill, "large floors keep six texels of padding at reduced density");
    const auto stage = map_view(1280, 720, large.a.x, large.a.z, scaled, 100, 100, true);
    check(close(stage.screen_x(large.a.x) - stage.left, stage.left + stage.side - stage.screen_x(large.b.x)) &&
              close(stage.screen_y(large.a.z) - stage.top, stage.top + stage.side - stage.screen_y(large.c.z)),
          "the raster origin and fitted projection agree at opposing edges");
}
} // namespace

int main() {
    try {
        views();
        boss_bar_clear();
        results_clear();
        raster();
        std::cout << checks << " map floor checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Map floor test after " << checks << " checks: " << e.what() << '\n';
        return 1;
    }
}
