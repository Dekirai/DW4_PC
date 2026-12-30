#pragma once

// Gestures: the table. Public and extra motions assembled from each form's
// own clips. A gesture is a picture only: in the simulation
// the Digimon stands (SQ_WAIT), so nothing of it is in a save, a snapshot, a
// state hash or an input.
//
// Data only: no engine, no SDL, no ImGui. The rhythm and the blends are tuned
// here and nowhere else. An id never changes and is never used again: 1-127
// are everybody's, 128-255 are kept for extras.
//
// Units: a clip has 30 keys a second and keeps that rate at speed 1; every
// length in frames counts the game's 60 steps a second (key k is frame 2k).
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace dw4::game {

inline constexpr int kGestureFirstExtra = 128;      // ids from here are extras
inline constexpr std::size_t kGesturePlaces = 8;    // the wheel's places, clockwise from the top
inline constexpr float kGestureClipEnd = -1.0f;     // a part's last key: the clip's own end
inline constexpr int kGestureEndBlend = 12;         // frames back to the idle after the last clip
inline constexpr int kGestureWalkBlend = 6;         // frames into the walk, a talk, a window ...
inline constexpr int kGestureLateBlend = 8;         // a gesture that is shown from its middle on blends in over these

// Which letter a part's clip name ends with. The names in the table carry the
// D ("dcngD01", "sleepD").
enum class GestureClip : std::uint8_t {
    as_named,   // the name as it stands, for every weapon
    fist_gun_a, // the A version for fist and gun weapons, as the game itself does (dcng, sleep, stun, dead)
    by_weapon,  // D, S, A or G: the weapon's own class (Fight Pose)
};

// One part of a gesture: keys `first` to `last` of a clip.
struct GesturePart {
    const char* clip = "";
    float first = 0;                // (kGestureClipEnd here: from the clip's end)
    float last = kGestureClipEnd;   // before `first`: played backwards
    float speed = 1;                // 0.35: a bit over a third of the clip's own speed; always above 0
    int times = 1;                  // played this often; 0: over and over until the gesture ends
    bool to_and_fro = false;        // first to last and back again (one time)
    int blend = 0;                  // the first frames fade in from the picture before the part
    int seam = 0;                   // ... and at each further time (a turn that does not close by itself)
    GestureClip letter = GestureClip::as_named;
};

// A gesture as one kind of form plays it (the rookies and the digivolutions
// have different motions under the same clip names).
struct GestureShape {
    const char* label = "";                   // "Wave"
    const char* code = "";                    // the chat's word: "wave"
    std::span<const GesturePart> parts;
    int rounds = 1;                           // all parts this often; 0: over and over until the gesture ends
    std::span<const GesturePart> get_up{};    // played when a staying gesture is stopped by its player; empty: a plain blend
    bool floor = false;                       // the body's lowest point stays on the floor
};

// (Kept for a later release: the game's own sounds at a frame, played by the
// host and never by the simulated sound manager. Always empty now.)
struct GestureCue {
    int frame = 0;
    const char* name = "";
};

enum class GestureAccess : std::uint8_t { local, online, booster, staff };

struct GestureRow {
    std::uint8_t id = 0;
    bool stays = false;         // until the player moves or stops it; else it ends by itself
    bool lobby = false;         // only in the hub stages (in a field it would look like a status or a defeat)
    bool weapon_hidden = false;
    bool hip_held = false;      // the hip stays over the feet's place (X and Z only)
    bool staff_only = false;
    GestureShape rookie, digivolution;
    // Played in their place by some forms with some weapon classes, whose clips
    // would show nothing (Fight Pose). By species: the letters ("AG").
    GestureShape other{};
    std::span<const std::string_view> other_classes{};
    std::span<const GestureCue> cues{};
    bool extra() const { return id >= kGestureFirstExtra; }
    bool available(GestureAccess access) const {
        return !extra() || access == GestureAccess::staff || (!staff_only && access == GestureAccess::booster);
    }
};

// What the members of an instance tell each other (the numbers are fixed: the
// wire's GESTURE and the LAN's message carry them).
enum class GestureOp : std::uint8_t { stop = 0, by_itself = 1, stays = 2 };
struct GestureMessage {
    int slot = 0;
    GestureOp op = GestureOp::stop;
    int id = 0;
    std::uint64_t tick = 0; // the step the gesture starts at (stop: gets up at)
    bool operator==(const GestureMessage&) const = default;
};
// While others are in the instance a start lies this many steps ahead (a tenth
// of a second), so that most of them have the message before its step comes.
inline constexpr int kGestureLead = 6;

std::span<const GestureRow> gesture_table(); // in id order
const GestureRow* find_gesture(int id);      // nullptr: unknown
// By its code in any letter case ("wave", "Breakdance", "somersault").
const GestureRow* find_gesture(std::string_view code);

// The gesture a player's figure shows now, for the lobby's presence: `serial`
// changes at every start, also of the same gesture.
struct GestureShown {
    int id = 0; // 0: none
    bool up = false; // it gets up (a staying gesture its player stopped)
    std::uint32_t serial = 0;
    bool operator==(const GestureShown&) const = default;
};

// The four rookies (species 0-3); any other species plays the digivolutions' shape.
bool gesture_rookie(int species);
// What a form plays with a weapon class (gesture_weapon_class). The label and
// the code are the same with every class.
const GestureShape& gesture_shape(const GestureRow& row, int species, char weapon_class);
// "Breakdance" on a rookie, "Somersault" on a digivolution; empty for an unknown id.
std::string gesture_label(int id, int species);
// "victory, wave, dance, ...": every code once, both words of a pair (the
// chat's list).
std::string gesture_codes();

// The weapon's class: the last letter of the simulated idle clip ("waitA"),
// 'D' for anything else.
char gesture_weapon_class(std::string_view idle_clip);
// The clip a part plays with a weapon class.
std::string gesture_clip(const GesturePart& part, char weapon_class);

} // namespace dw4::game
