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
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

struct ImDrawList;
struct ImFont;

namespace dw4::game {

// A mark leaves the edge only when its point is this share of the picture's
// width and height inside it.
inline constexpr float kEdgeBorder = 0.04f;
// A member inside the picture gets a mark from this distance on (the name
// tag's half fade, label_fade) and keeps it down to the second one.
inline constexpr float kFarMark = 525.0f, kFarMarkEnd = 500.0f;
// The longest way a mark at the edge slides to a free place, as a share of
// the way once around the picture; without a place by then it shrinks to
// the arrow, then goes.
inline constexpr float kMarkSlide = 0.25f;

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
//
// Inside and outside are the picture's (`view`), also where `area` is a part
// of it: a point inside the picture stands at its own place. The further a
// point lies behind the camera, the more its mark goes down: straight behind
// is the middle of the lower edge, so a member who walks round the camera
// takes his mark along the edge and it never leaps to the other side.
EdgeMarker edge_marker(const engine::Vec3f& world, const LabelView& view, const HudBox& area, bool was_outside);
// The part of the picture the marks' lines start from: `picture` without the
// boxes that take its whole width at the lower or upper edge (the players'
// panels).
HudBox mark_area(const HudBox& picture, std::span<const HudBox> taken);
// Whether a mark shows at all: at the edge always, inside the picture only
// far away (kFarMark; `was_shown`: kFarMarkEnd).
bool mark_shows(const EdgeMarker& at, bool was_shown);

// One member to mark.
struct TeamMark {
    std::uint64_t key{}; // the label's
    int slot = -1;       // GameSystem slot, -1 a figure in the lobby
    std::string name;
    std::array<float, 3> name_colour{1, 1, 1}; // label_name_colour
    int hp{}, max_hp{};
    bool defeated{};     // `at` is the capsule
    engine::Vec3f at{};  // the label's `head`: the point the name tag stands on
    float width{};       // the whole mark's width, 0: place_marks' `full`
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
//
// One answer per mark, in the marks' order (size `none` for one that goes).
// A mark's whole box stays inside `picture`, so its middle runs half a size
// inside the border; between it and every other box stay two units. A side
// of the picture that has no free place at all (the players' panels below)
// moves in to the first line that has one. Where the end of a box is far (a
// boss's bar) and it is flat, the mark stands before it, off the border. A
// mark inside the picture (`at` not outside) stands with its middle at its
// place, or beside the box it would cover, at most two heights away; it has
// no small form.
// `last`: the marks' middles in the last picture, in the marks' order (or
// empty). Between two free places about equally near, a mark keeps to the
// one it had.
std::vector<PlacedMark> place_marks(std::span<const TeamMark> marks, std::span<const EdgeMarker> at, const HudBox& picture,
                                    std::span<const HudBox> taken, std::array<float, 2> full, std::array<float, 2> arrow,
                                    std::span<const std::optional<std::array<float, 2>>> last = {});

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
    void reset() { shown_.clear(); }

    // A mark's sizes (ImGui units); the whole one is the text with room for
    // the arrow all round it, so it keeps its size wherever the arrow points.
    struct Sizes {
        std::function<float(const TeamMark&)> width; // the whole mark's
        float height = 0;                            // the whole mark's
        std::array<float, 2> arrow{};                // the arrow alone
        float lift = 0; // inside the picture: the mark's middle this far above the member's point
    };
    // What draw() shows, without drawing it: the marks of the input's labels
    // at their places, and this picture's memory for the next one.
    struct Placing {
        std::vector<TeamMark> marks;
        std::vector<PlacedMark> placed; // `mark` counts in `marks`
        std::vector<float> alpha;       // per placed mark: 0..1, a new one comes in over a few frames
    };
    Placing place(const Input& input, const Sizes& sizes);

    // The marks of the last picture (also those without room: size none).
    struct Shown {
        std::uint64_t key{};
        int slot = -1;
        bool defeated{};
        EdgeMarker at;
        MarkSize size = MarkSize::none;
        HudBox box;
        double since = 0; // Input::now of its first picture
    };
    const std::vector<Shown>& shown() const { return shown_; }
    // Whether a label's mark stood in the last picture. Its name tag then
    // stays away (the mark takes over: at the edge the two would stand on
    // each other).
    bool marks(std::uint64_t key) const;
    // The labels without those the marks took over (the name tags' drawing).
    std::vector<OverheadLabel> unmarked(std::span<const OverheadLabel> labels) const;
    // The last picture's marks as one line for test runs ("none" for none):
    // "slot=1 edge full (1720, 402)-(1912, 470) to (1.00, 0.02) distance 310; ...".
    std::string trace() const;

private:
    std::vector<Shown> shown_;
};

} // namespace dw4::game
