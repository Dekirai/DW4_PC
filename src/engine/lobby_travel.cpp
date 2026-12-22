#include "dw4/engine/lobby_travel.hpp"

#include "dw4/engine/engine.hpp"

#include <algorithm>
#include <cctype>

// Lane "travel": the interface stands (0.3.1's first commit). The table is
// empty, so no window opens and every arrival point is the disc's own.

namespace dw4::engine::travel {
namespace {
struct PartRow {
    const char* stage;
    const char* title;
    int entry; // the arrival point whose script lets the player stand there
};
constexpr std::array<PartRow, kParts> kPartRows{{
    {"stagML11", "Terminal Area", 1},
    {"stagML12", "Central Area", 0},
    {"stagML13", "Shop Area", 0},
}};
bool same_stage(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}
} // namespace

const char* part_stage(Part part) { return part < Part::count ? kPartRows[std::size_t(part)].stage : ""; }
const char* part_title(Part part) { return part < Part::count ? kPartRows[std::size_t(part)].title : ""; }

std::optional<Part> part_of(std::string_view stage) {
    for (std::size_t i = 0; i < kParts; ++i)
        if (same_stage(stage, kPartRows[i].stage)) return Part(i);
    return std::nullopt;
}

std::span<const Place> places() { return {}; }

const Place* place_of(int point) {
    if (!is_point(point)) return nullptr;
    for (const auto& place : places())
        if (kFirstPoint + place.id == point) return &place;
    return nullptr;
}

std::vector<const Place*> open_places(const Engine& engine, Part part) {
    std::vector<const Place*> out;
    for (const auto& place : places())
        if (place.part == part && (!place.open || place.open(engine))) out.push_back(&place);
    return out;
}

std::optional<Mat4> point_matrix(std::string_view, int, int) { return std::nullopt; }

int script_point(std::string_view stage, int point) {
    const auto part = part_of(stage);
    return part && is_point(point) ? kPartRows[std::size_t(*part)].entry : point;
}

bool press(Engine&, int) { return false; }
void leave(Engine&, int, int) {}

} // namespace dw4::engine::travel
