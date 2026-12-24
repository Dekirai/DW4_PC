#pragma once

// What the 3D weapon preview (weapon_preview.hpp) and the Digimon Lexicon's
// pictures (lexicon_pictures.hpp) share: a figure or a thing of the game
// turning slowly in a room of its own, measured first so that no turn leaves
// the room, with its own camera and three lights of its own.
//
// Presentation only: it works on draw items of a scene cache the caller owns.
// A damaged package throws here (std::exception) and nowhere later.
#include "dw4/engine/actor.hpp"
#include "dw4/engine/igb_view.hpp"
#include "dw4/engine/scene_graph.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace dw4 {
class IgbDocument;
}

namespace dw4::game {

// ------------------------------------------------------------------ layout

// A turning body: its largest distance from its own upright axis and half its
// height; the circles that reach furthest in its turn (radius, height above
// its middle; none: a cylinder's two), which alone decide what the turn covers
// on the screen; and its largest distance slice by slice from its foot to its
// top, for two bodies that pass each other (all 0: taken from the circles).
struct TurningBody {
    float radius{}, half_height{};
    std::array<float, 16> slices{};
    std::vector<std::array<float, 2>> rim{};
    float radius_at(float height) const; // -half_height..half_height
};
// Where one or two bodies stand in a room so that no turn leaves it or meets
// the other one: a pair side by side, one a step higher (two hammers' heads
// pass each other's handles) or one above the other, whatever shows them
// larger. `at` are their middles in model units around the camera's middle,
// `scale` room units per model unit, `lean` the tilt of a single slender one
// (radians, only when it `may_lean`), `distance` the camera's (model units),
// `shift` what puts the picture of the whole turn into the room's middle and
// `width` x `height` that picture's size (room units).
struct PreviewLayout {
    float scale{}, lean{}, distance{};
    std::array<engine::Vec3f, 2> at{};
    float shift_x{}, shift_y{}, width{}, height{};
};
PreviewLayout layout_bodies(const std::vector<TurningBody>& bodies, float room_width, float room_height, bool may_lean = true);

// The window camera looks down on the model by this angle.
inline constexpr float kPreviewPitch = 0.16f;
inline constexpr float kPreviewTurn = 0.85f; // radians per second

// ---------------------------------------------------------------- measuring

engine::Mat4 turn_x(float angle);
engine::Mat4 turn_y(float angle);
engine::Mat4 turn_z(float angle);

// The points that reach furthest in any of 98 directions: the picture of a
// turn depends on the convex hull alone, and these are its corners.
std::vector<engine::Vec3f> outermost(const std::vector<engine::Vec3f>& points);
// Adds a point; one out of all bounds (or not a number) throws.
void add_point(std::vector<engine::Vec3f>& points, const engine::Vec3f& p);
// The turn of `points` (after `stand`) about its best upright axis, the
// middle of the smallest circle around them seen from above; `middle` lies on
// it at half their height.
TurningBody turning_body(const std::vector<engine::Vec3f>& points, const engine::Mat4& stand, engine::Vec3f& middle);
void widen(TurningBody& body, float by);

// Moments an idle motion is measured at, how many of them in one picture, and
// what is added for the way between two of them.
inline constexpr int kIdleMoments = 24, kIdlePart = 8;
inline constexpr float kBetweenMoments = 1.02f;

// ------------------------------------------------------------------ figures

// An info of the document's list by type and name; none: false.
engine::ObjectView find_info(const IgbDocument& document, std::string_view type, std::string_view name);
// The clip of a model's idle motion: the first ACTION of its SQ_WAIT, that
// action's last MOTIONSET ("" none).
std::string idle_clip(const engine::ObjectView& control, const engine::ObjectView& action);

// A damaged package's nodes may form a ring or place each other over and
// over: a traversal would not come back. Such a one throws here.
void check_nodes(const engine::Node* root);
// The renderer walks a texture's list of smaller pictures at its first draw,
// outside of any guard: one that leads nowhere throws here instead. (A picture
// that cannot be decoded is its own business: it leaves the texture out.)
void check_texture(const engine::DrawItem& item);

// The camera of a room `scale` units per model unit at `distance`.
engine::Mat4 preview_view(float distance);
// A figure in its idle motion at `time`, drawn into `out`; `actor` takes the
// place of the actor its bones stand on.
void draw_figure(engine::Node* root, engine::SceneCache& cache, engine::AnimationDatabase& motions, const std::string& clip, std::int64_t time,
                 engine::ActorPose& pose, engine::Mat4& actor, std::vector<engine::DrawItem>& out);
bool skinned(const engine::DrawItem& item);
int bone_of(const engine::Skeleton& skeleton, std::string_view joint);

// For every part of a figure's skin the points each bone moves: a corner that
// several bones move lies between the places each of them alone would take it
// to.
using FigureSkin = std::map<const engine::GeometryData*, std::vector<std::vector<engine::Vec3f>>>;
// What the drawn items of a figure reach, added to `points`.
void add_reach(FigureSkin& skin, const std::vector<engine::DrawItem>& items, std::vector<engine::Vec3f>& points);

// ------------------------------------------------------------------ drawing

// Three directional lights: from the upper left before the model, a weak one
// from the right, one from behind for the edges.
std::array<engine::Attribute, 3> preview_lights();

// A room's picture: its viewport (the 2D layers' 640 x 480 units), its size in
// the units `scale` counts in, and how far the model's middle stands beside
// the room's.
struct RoomView {
    std::array<std::int32_t, 4> viewport{0, 0, 640, 480};
    float width{}, height{};
    float off_x{}, off_y{};
    float scale{}, distance{};
};
// The model's items into the room: its camera, the lights, opaque first.
void place_in_room(std::vector<engine::DrawItem>& items, const RoomView& room, const std::array<engine::Attribute, 3>& lights);

} // namespace dw4::game
