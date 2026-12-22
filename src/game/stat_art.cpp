#include "stat_art.hpp"

#include "art_canvas.hpp"

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

namespace dw4::game {
namespace {
using namespace art;

constexpr Color kDark = hex(0x0c0c12, 0.92f);
constexpr Color kCoral = hex(0xF09080), kBlue = hex(0x8CB8F0), kLilac = hex(0xC0A8F0), kGold = hex(0xE8C878), kGreen = hex(0x8CD8A0),
                kWhite = hex(0xF4F4F6);

// A silhouette in a square of 96 x 96, y down: the union of its parts.
using Part = std::function<float(float, float)>;
struct Shape {
    std::vector<Part> parts;
    Color color;
    float distance(float x, float y) const {
        float d = 1e9f;
        for (const auto& part : parts) d = std::min(d, part(x, y));
        return d;
    }
};
Part disc(float cx, float cy, float r) {
    return [=](float x, float y) { return sd_circle(x, y, cx, cy, r); };
}
Part slab(float cx, float cy, float hw, float hh, float rad) {
    return [=](float x, float y) { return sd_box(x, y, cx, cy, hw, hh, rad); };
}
Part stroke(Vec2 a, Vec2 b, float r) {
    return [=](float x, float y) { return sd_segment(x, y, a, b) - r; };
}
Part area(std::vector<Vec2> points) {
    return [points = std::move(points)](float x, float y) { return sd_polygon(x, y, points); };
}
// `part` without `hole`.
Part without(Part part, Part hole) {
    return [part = std::move(part), hole = std::move(hole)](float x, float y) { return std::max(part(x, y), -hole(x, y)); };
}

Shape shape_of(StatIcon icon) {
    switch (icon) {
    case StatIcon::strength: // a dumbbell
        return {{stroke({26, 48}, {70, 48}, 6), slab(26, 48, 8, 27, 5), slab(70, 48, 8, 27, 5), slab(9, 48, 5, 17, 4), slab(87, 48, 5, 17, 4)}, kCoral};
    case StatIcon::defense: // a shield
        return {{area({{12, 14}, {48, 4}, {84, 14}, {84, 46}, {70, 72}, {48, 92}, {26, 72}, {12, 46}})}, kBlue};
    case StatIcon::wisdom: // an open book
        return {{area({{2, 18}, {42, 28}, {42, 84}, {2, 74}}), area({{94, 18}, {54, 28}, {54, 84}, {94, 74}})}, kLilac};
    case StatIcon::spirit: // a star with four points
        return {{area({{48, 2}, {59, 37}, {94, 48}, {59, 59}, {48, 94}, {37, 59}, {2, 48}, {37, 37}})}, kLilac};
    case StatIcon::speed: // two chevrons to the right
        return {{area({{6, 12}, {26, 12}, {48, 48}, {26, 84}, {6, 84}, {28, 48}}), area({{50, 12}, {70, 12}, {92, 48}, {70, 84}, {50, 84}, {72, 48}})}, kGold};
    case StatIcon::bits: // a coin
        return {{without(disc(48, 48, 44), slab(48, 48, 7, 20, 3))}, kGold};
    case StatIcon::next_level: // an arrow up on a bar
        return {{area({{48, 2}, {88, 42}, {62, 42}, {62, 68}, {34, 68}, {34, 42}, {8, 42}}), slab(48, 86, 40, 7, 3)}, kGold};
    case StatIcon::max_hp: // a heart
        return {{disc(27, 32, 24), disc(69, 32, 24), area({{8, 46}, {27, 32}, {48, 26}, {69, 32}, {88, 46}, {48, 92}})}, kGreen};
    case StatIcon::max_mp: // a drop
        return {{disc(48, 62, 31), area({{48, 2}, {76, 48}, {20, 48}})}, kLilac};
    case StatIcon::axe:
        return {{stroke({26, 7}, {26, 90}, 6),
                 area({{26, 20}, {52, 20}, {70, 3}, {84, 14}, {91, 28}, {92, 42}, {87, 58}, {76, 72}, {54, 48}, {26, 46}})},
                kWhite};
    case StatIcon::hammer:
        return {{stroke({48, 40}, {48, 90}, 7), slab(48, 24, 42, 19, 5)}, kWhite};
    case StatIcon::blade:
        return {{area({{92, 4}, {86, 30}, {44, 72}, {26, 54}, {66, 10}}), stroke({16, 50}, {46, 80}, 6), stroke({28, 68}, {10, 86}, 7)}, kWhite};
    case StatIcon::katana: // a thin curved blade, a round guard
        return {{stroke({30, 66}, {56, 44}, 5), stroke({56, 44}, {76, 22}, 5), stroke({76, 22}, {88, 5}, 4), disc(28, 68, 12), stroke({22, 74}, {8, 88}, 6)},
                kWhite};
    case StatIcon::pole: // a long shaft with a curved one-edged blade
        return {{stroke({6, 90}, {54, 42}, 5), stroke({38, 38}, {58, 58}, 5), area({{46, 40}, {62, 18}, {66, 2}, {82, 8}, {90, 22}, {86, 38}, {74, 48}, {56, 50}})},
                kWhite};
    case StatIcon::dagger:
        return {{area({{48, 2}, {63, 20}, {60, 54}, {36, 54}, {33, 20}}), slab(48, 60, 27, 6, 3), slab(48, 78, 8, 15, 4)}, kWhite};
    case StatIcon::gun:
        return {{slab(50, 30, 44, 14, 4), area({{12, 36}, {42, 36}, {34, 90}, {6, 90}}), stroke({40, 62}, {58, 58}, 4), stroke({58, 58}, {60, 42}, 4)}, kWhite};
    case StatIcon::claw: // three claws
        return {{area({{4, 6}, {28, 6}, {30, 46}, {14, 92}, {10, 46}}), area({{36, 4}, {60, 4}, {62, 46}, {46, 94}, {42, 46}}),
                 area({{68, 6}, {92, 6}, {94, 46}, {78, 92}, {74, 46}})},
                kWhite};
    case StatIcon::person:
        return {{disc(48, 25, 22), without(slab(48, 86, 40, 36, 30), slab(48, 108, 60, 14, 0))}, kWhite};
    case StatIcon::count: break;
    }
    return {{}, kWhite};
}

struct Cell {
    int x = 0, y = 0;
};
Cell cell_of(StatIcon icon) {
    const int i = int(icon);
    return {(i % StatAtlas::kColumns) * (StatAtlas::kCellWidth + StatAtlas::kGutter) + StatAtlas::kGutter / 2,
            (i / StatAtlas::kColumns) * (StatAtlas::kCellHeight + StatAtlas::kGutter) + StatAtlas::kGutter / 2};
}
std::array<float, 4> uv_of(int x, int y, int width, int height) {
    constexpr float w = float(StatAtlas::kWidth), h = float(StatAtlas::kHeight);
    return {float(x) / w, float(y) / h, float(x + width) / w, float(y + height) / h};
}

// The picture keeps this far from its square's edge, the outline reaches
// part of the way there.
constexpr float kMargin = 8.0f, kOutline = 6.0f;

StatAtlas build_atlas() {
    StatAtlas atlas;
    Canvas canvas(StatAtlas::kWidth, StatAtlas::kHeight);
    for (std::size_t i = 0; i < kStatIconCount; ++i) {
        const Cell cell = cell_of(StatIcon(i));
        const Shape shape = shape_of(StatIcon(i));
        const float x0 = float(cell.x), y0 = float(cell.y + StatAtlas::kIconTop), size = float(StatAtlas::kIconSize);
        const float k = (size - 2 * kMargin) / 96.0f;
        const auto at = [&](float x, float y) { return shape.distance((x - x0 - kMargin) / k, (y - y0 - kMargin) / k) * k; };
        canvas.fill(x0 + 1, y0 + 1, x0 + size - 1, y0 + size - 1, kDark, [&](float x, float y) { return at(x, y) - kOutline; });
        canvas.fill(x0 + 1, y0 + 1, x0 + size - 1, y0 + size - 1, shape.color, at);
    }
    atlas.image = canvas.image();
    return atlas;
}
} // namespace

const StatAtlas& stat_atlas() {
    static const StatAtlas atlas = build_atlas();
    return atlas;
}

std::array<float, 4> stat_cell_uv(StatIcon icon) {
    if (icon >= StatIcon::count) return {};
    const Cell cell = cell_of(icon);
    return uv_of(cell.x, cell.y, StatAtlas::kCellWidth, StatAtlas::kCellHeight);
}

std::array<float, 4> stat_icon_uv(StatIcon icon) {
    if (icon >= StatIcon::count) return {};
    const Cell cell = cell_of(icon);
    return uv_of(cell.x, cell.y + StatAtlas::kIconTop, StatAtlas::kIconSize, StatAtlas::kIconSize);
}

const engine::Attribute& stat_art_binding() {
    static const engine::Attribute binding = [] {
        engine::Attribute a;
        a.kind = engine::AttrKind::texture_bind;
        return a;
    }();
    return binding;
}

StatIcon weapon_type_icon(std::string_view model, int skill) {
    static constexpr std::pair<std::string_view, StatIcon> kFamilies[] = {
        {"w_axe", StatIcon::axe},       {"w_maul", StatIcon::hammer}, {"w_sword", StatIcon::blade},   {"w_cutlas", StatIcon::blade},
        {"w_katana", StatIcon::katana}, {"w_glave", StatIcon::pole},  {"w_dagger", StatIcon::dagger}, {"w_saber", StatIcon::dagger},
        {"w_gun", StatIcon::gun},       {"w_arm", StatIcon::claw},
    };
    for (const auto& [family, icon] : kFamilies)
        if (model.starts_with(family)) return icon;
    // (The start weapons: Blunt Axe, Slash Sword, Stab Dagger, Bash Katana,
    // Shot Pistol, Crush Arm; the "Edge" of each skill shares one model.)
    static constexpr StatIcon kBySkill[] = {StatIcon::axe, StatIcon::blade, StatIcon::dagger, StatIcon::katana, StatIcon::gun, StatIcon::claw};
    return skill >= 0 && skill < int(std::size(kBySkill)) ? kBySkill[std::size_t(skill)] : StatIcon::blade;
}

} // namespace dw4::game
