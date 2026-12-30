#pragma once

// Gestures: from a table row and a moment to a figure's bones. One set of
// functions for the own player, the other members of an instance and the
// lobby's figures.
//
// Presentation only. The clips come from a private AnimationDatabase of the
// form's own p_ package (GestureForm): never from the engine's, whose loop
// flags are part of the tick state. A clip is evaluated completely in that
// database (its own rest pose and translation mask); the finished bone locals
// are then copied by bone name onto the skeleton the figure really has (the
// towns' m_ model, the q_ model of three and four players, p_ itself). A bone
// the clip's skeleton lacks keeps the figure's present pose.
#include "gesture_table.hpp"

#include "dw4/engine/actor.hpp"
#include "dw4/igb_document.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game {

// ---- The timeline (no engine, no game data: only the clips' key counts)
//
// At 60 pictures a second. A part played once shows its first and its last
// key; one played several times leaves the end key out each time (it is the
// next start). Its last picture is held until the fade before it is done and
// a full picture showed (blend + 2). Lengths are whole frames: a part's speed
// gives way by less than one frame. Between two whole frames everything goes
// on evenly, over the parts' borders too, so a display at any rate is smooth.
// An endless part over a whole clip without a seam takes the clip's own
// duration.

// A clip's last usable key (its keys are 0 to this one): the clip's own last,
// partial key is left out. 0: the form has no such clip.
using GestureClipKeys = std::function<int(std::string_view clip)>;

struct GestureKey {
    std::string clip;
    float key = 0;
};
// What shows at a frame of a gesture: `now`, or a mix of two pictures while a
// part fades in: `weight` of `now` over `from`, or over the figure's present
// pose without one (the gesture's first part). At a seam both are the same
// part: the time before runs on while the further one fades in.
struct GestureMoment {
    GestureKey now;
    std::optional<GestureKey> from;
    float weight = 1;
    bool over = false; // one that ends by itself (or a get-up) is past its last frame; `now` is its last picture
};
// `frame` counts from the gesture's start (60 a second, fractions allowed;
// below 0: frame 0). A staying gesture is never over: one without an endless
// part (Play Dead, known by its get-up) holds its last picture. A clip the
// form lacks counts as one still key.
GestureMoment gesture_moment(const GestureShape& shape, char weapon_class, double frame, const GestureClipKeys& keys);
// The get-up `up` frames after the player stopped a staying gesture that was
// `frame` frames old then: its first part fades in from that picture. A clip
// that runs backwards from its end begins at the key the gesture had reached
// in it, so one stopped while it falls is up sooner than gesture_up_frames
// (`over` tells). A shape without get_up is over at once.
GestureMoment gesture_up_moment(const GestureShape& shape, char weapon_class, double frame, double up, const GestureClipKeys& keys);
// The whole length in frames without the blend back; 0: it stays. (The
// get-up's: from the gesture's last picture.)
int gesture_frames(const GestureShape& shape, char weapon_class, const GestureClipKeys& keys);
int gesture_up_frames(const GestureShape& shape, char weapon_class, const GestureClipKeys& keys);

// ---- A form's clips

struct GestureSpot;
struct GesturePicture;

// Made, used and dropped on the main thread only (GeometryData takes its
// serial from a plain counter; the parsed document may come from a worker).
class GestureForm {
public:
    GestureForm(int species, std::shared_ptr<const IgbDocument> document);
    ~GestureForm();
    // Optional s_ document. Only requested for the two gestures made from scene clips.
    bool has_scene() const;
    void attach_scene(std::shared_ptr<const IgbDocument> document);
    GestureForm(const GestureForm&) = delete;
    GestureForm& operator=(const GestureForm&) = delete;

    bool valid() const; // the package has the player model and its clips
    int species() const;
    const engine::Skeleton& skeleton() const; // the p_ package's (valid() only)
    int keys(std::string_view clip) const;    // GestureClipKeys of this form
    // The clip's bone locals at a key (fractions between two keys as the game
    // blends them; past the clip's duration it begins again), in skeleton()'s
    // order; false: no such clip.
    bool locals(std::string_view clip, float key, std::vector<engine::Mat4>& out);

    // The floor curves of the rows with GestureShape::floor: how far the
    // body's lowest point stands off the floor at each key, from the skinned
    // mesh. At most `poses` poses a call; true once all are there. Until then
    // floor() has nothing and gesture_picture measures the mesh at every
    // picture of such a row, as it does for a mix of two pictures. (Two values
    // a key, and only the keys the rows show.)
    bool prepare_floor(int poses);
    std::optional<float> floor(std::string_view clip, float key) const;

private:
    friend bool gesture_picture(GestureForm& form, const GestureSpot& spot, const engine::Skeleton& own,
                                std::span<const engine::Mat4> present, GesturePicture& out);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// ---- A figure's pose

// Where a figure is in a gesture. All of it follows from the start, the stop
// and the end: nothing accumulates, so a latecomer sees the same picture.
struct GestureSpot {
    int id = 0;
    char weapon_class = 'D';
    double frame = 0; // since the start; while getting up: the frame at which that began
    double up = -1;   // 0 and more: frames since it gets up
    float weight = 1; // of the gesture over the figure's present pose (the end's and a late start's blend; the parts' own blends come on top)
};
// The imported form uses a private, already skinned animation set. Both the
// instance and the hub use these same key ranges and the same playback clock.
int maid_last_key(std::string_view clip);
int maid_gesture_frames(int id);
GestureMoment maid_gesture_moment(const GestureSpot& spot);
struct GesturePicture {
    std::vector<engine::Mat4> locals; // in the figure's skeleton
    engine::ActorPose pose;           // pose.skeleton is the figure's skeleton
    bool over = false;                // GestureMoment::over
};
// The picture of `spot` on a figure whose skeleton is `own` and whose present
// bone locals (the simulation's pose of this very tick, or a lobby figure's
// idle) are `present`. False (and `out` untouched): an unknown id, a form
// without the clip or locals of another size; the figure then keeps its
// present pose. `out.pose` points to `own`; do not write a picture the engine
// still reads.
bool gesture_picture(GestureForm& form, const GestureSpot& spot, const engine::Skeleton& own, std::span<const engine::Mat4> present,
                     GesturePicture& out);
// The bone locals between two pictures of one skeleton (`weight` of `to`), as
// the game's own cross-fade mixes two states; the quaternions' length goes
// back to 1, since a mix is mixed again. Locals of two sizes or unusable math:
// `to`.
std::vector<engine::Mat4> mix_locals(std::span<const engine::Mat4> from, std::span<const engine::Mat4> to, float weight);

} // namespace dw4::game
