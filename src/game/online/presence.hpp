#pragma once

// Room members outside the own instance (docs/SEAMLESS.md 12): their PRESENCE
// packets become remote name tags, and in the hub stages their PRESENCE2
// packets also ghost figures. Both are drawn a little behind the newest
// packet, between the two packets around that time, so a member glides
// instead of jumping five or ten times a second:
//
//  - PRESENCE2 carries the sender's clock (the time of the step whose place
//    it carries): the packets keep its spacing and are drawn kDelay2 behind
//    the newest (one 100 ms interval and room for the network's jitter). The
//    offset to this machine's clock aims at the smallest arrival minus sent
//    of the last kLagWindow packets (the one the network held up least, so a
//    late packet does not shift the others) and moves there by at most
//    kOffsetSlew seconds a second: the drawn time never jumps, it runs at
//    most that much faster or slower. Past the newest packet (a late one)
//    the member goes on along its last movement for at most kExtrapolate,
//    then holds;
//  - PRESENCE has no clock: the packets are placed at their arrival and
//    drawn kInterval (its 200 ms interval) behind, holding the newest.
//
// A jump is never glided across: a new stage or instance starts the track
// over, and a change of the sender's warp counter or a move faster than any
// walk (kSnapSpeed, kSnapDistance) starts a new segment, shown at once. A
// member whose packets stop for kStale, or that is hidden (loading, a scene,
// a menu: an empty stage) or defeated (hp 0), has no sample. Presentation
// only: it never touches the engine.
//
// A PRESENCE2 whose clip is a gesture name (gesture_name.hpp) gives a gesture
// instead of a clip: its age is the drawn time on the sender's clock minus the
// start in the name, so everybody sees the same moment of it, a latecomer too.
#include "gesture_name.hpp"
#include "wire.hpp"

#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace dw4::game::online {

struct RemoteSample {
    std::uint32_t member{};
    std::string name, stage;
    float x{}, y{}, z{}, yaw{};
    int species{}, level{}, hp{}, max_hp{}, mp{}, max_mp{};
    // PRESENCE2 (`v2`; from a PRESENCE the clip stays empty): the motion
    // clip at the sample time and whether it loops, a window open (busy: the
    // figure stands, the tag hides) or no input for five minutes (away: the
    // "zzZ", also while busy), the weapon package. `speed` (units per
    // second at the sample time) lets a figure guess its motion without a
    // clip; `segment` changes at every jump (nothing glides across it).
    bool v2{};
    std::string clip, weapon;
    bool loop = true, busy = false, away = false;
    float speed{};
    std::uint32_t segment{};
    // A gesture (PRESENCE2's clip was a gesture name, gesture_name.hpp; `clip`
    // is empty then): its id, how many frames it is old at the sample time,
    // since how many it gets up (-1: it does not; `gesture_frame` is then the
    // age it had at the last packet that named its start, 0 when none did).
    int gesture{};
    double gesture_frame{};
    double gesture_up = -1;
};

class PresenceTracks {
public:
    static constexpr double kInterval = 0.2;       // the PRESENCE sender's period
    static constexpr double kDelay2 = 0.16;        // PRESENCE2: drawn this far behind the sender's newest packet
    static constexpr double kStale = 2.0;          // no packet for this long: no sample
    static constexpr double kExtrapolate = 0.06;   // PRESENCE2: at most this far past the newest packet
    static constexpr double kOffsetSlew = 0.02;    // the drawn clock offset moves at most this many seconds a second
    static constexpr std::size_t kLagWindow = 20;  // packets whose smallest arrival minus sent the offset aims at
    static constexpr float kSnapSpeed = 900.0f;    // units per second faster than any walk: a warp
    static constexpr float kSnapDistance = 120.0f; // a step this far between two packets never glides
    static constexpr std::size_t kPoints = 8;      // packets kept per member

    void add(const wire::Presence& presence, const std::string& name, double now);
    void forget(std::uint32_t member) { tracks_.erase(member); }
    void clear() { tracks_.clear(); }
    // The samples at `now` (any stage; the labels and the figures keep those
    // of the local stage).
    std::vector<RemoteSample> sample(double now) const;

private:
    struct Point {
        double arrived{}; // this machine's clock
        double sent{};    // the sender's clock, unwrapped (PRESENCE: the arrival)
        std::uint32_t segment{};
        wire::Presence presence;
        // The clip as a gesture name (none: a real clip, an unknown gesture, a
        // PRESENCE); of a get-up, the gesture's age in frames when it began.
        std::optional<GestureName> gesture;
        double gesture_age{};
    };
    struct Track {
        std::string name;
        std::deque<Point> points;
        bool v2{};
        // This machine's clock minus the sender's: `offset` drawn at
        // `offset_time`, moving towards `target` (the smallest of `lags`,
        // the last packets' arrival minus sent) at kOffsetSlew.
        double offset{}, offset_time{}, target{};
        std::deque<double> lags;
        std::uint32_t segment{};
    };
    // The offset drawn at `now` (continuous in `now`).
    static double offset_at(const Track& track, double now);
    // Reads the new packet's clip as a gesture name (`track` holds the packets
    // before it); a made-up name never stays in `clip`.
    static void read_gesture(const Track& track, Point& point);
    std::map<std::uint32_t, Track> tracks_;
};

} // namespace dw4::game::online
