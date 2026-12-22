#pragma once

// The arrows to team mates (online only): a member of the own group outside
// the picture gets a mark at its edge, an arrow with the name and a small HP
// bar; one inside it but so far away that the name tag has faded gets the
// same mark at his place, without an arrow. A defeated member's mark leads
// to his capsule and pulses.
//
// Presentation only, from the name tags' labels (overhead_labels.hpp) and
// the picture's camera; nothing is sent. Not offline and not on LAN: there
// one camera keeps everybody in the picture.
#include "hud_zones.hpp"
#include "overhead_labels.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

struct ImDrawList;
struct ImFont;

namespace dw4::game {

// Where a world point's mark stands in `area` (ImGui units).
struct EdgeMarker {
    float x{}, y{};       // the mark's middle
    float dx{}, dy{};     // the arrow's direction (unit, y down); 0, 0 inside the picture
    float distance{};     // from the camera eye, world units
    bool outside{};       // at the edge, with an arrow
};
// Never nothing, also behind the camera (project_label gives nullopt there):
// the direction turns round and the mark goes to the edge, on the line from
// the area's middle. `was_outside`: its last answer; a mark leaves the edge
// only when the point is 4 % inside the picture.
EdgeMarker edge_marker(const engine::Vec3f& world, const LabelView& view, const HudBox& area, bool was_outside);

// One member to mark.
struct TeamMark {
    std::uint64_t key{}; // the label's
    int slot = -1;       // GameSystem slot, -1 a figure in the lobby
    std::string name;
    std::array<float, 3> name_colour{1, 1, 1}; // label_name_colour
    int hp{}, max_hp{};
    bool defeated{};     // `at` is the capsule
    engine::Vec3f at{};
};
// The marks of a picture's labels: party members in this stage (in the lobby
// their figures, relation 2; in a field the members of the own instance),
// not the own player, not the member the picture follows (`picture_slot`).
// Of a defeated member the capsule's label, never the body's. At most three.
std::vector<TeamMark> team_marks(std::span<const OverheadLabel> labels, int own_slot, int picture_slot, bool lobby);

// What a mark may take: the whole of it, the arrow alone, nothing.
enum class MarkSize : std::uint8_t { full, arrow, none };
struct PlacedMark {
    std::size_t mark{};
    EdgeMarker at;
    MarkSize size = MarkSize::none;
    HudBox box; // what it covers
};
// The marks' places in `picture`: on its border minus the taken boxes; one
// that would cover a taken box slides along the border to the nearest free
// place, two at one place are stacked (the nearer first); without room a
// mark drops its name and bar, then goes. `full`, `arrow`: the sizes.
std::vector<PlacedMark> place_marks(std::span<const TeamMark> marks, std::span<const EdgeMarker> at, const HudBox& picture,
                                    std::span<const HudBox> taken, std::array<float, 2> full, std::array<float, 2> arrow);

class TeamArrows {
public:
    struct Input {
        std::span<const OverheadLabel> labels;
        const LabelView* view = nullptr;
        HudBox picture;                // the whole 3D picture
        std::vector<HudBox> taken;     // HudZones::boxes()
        int own_slot = 0, picture_slot = 0;
        bool lobby = false;
        float scale = 1.0f;            // the name tags' size factor
        bool numbers = false;          // [hud] label_numbers
        double now = 0;                // seconds (the pulse)
        ImFont* font = nullptr;        // the tags' font
    };
    void draw(ImDrawList* list, const Input& input); // (team_arrows_draw.cpp, ImGui)
    void reset() { outside_.clear(); }

private:
    std::vector<std::uint64_t> outside_; // the marks at the edge in the last picture (edge_marker's border)
};

} // namespace dw4::game
