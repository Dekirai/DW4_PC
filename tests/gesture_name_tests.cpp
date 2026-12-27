// A gesture in the lobby's presence (docs/SEAMLESS.md 12.1): the made-up clip
// name there and back, what is no such name (every real clip's), the frames
// since its time over the clock's wrap, and what PresenceTracks makes of it:
// the age at the drawn time, the same for a latecomer, the get-up, the names
// this game does not know.
#include "gesture_table.hpp"
#include "online/gesture_name.hpp"
#include "online/presence.hpp"
#include "online/wire.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::game::online;
namespace w = dw4::game::online::wire;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
bool near(double a, double b, double tolerance = 0.1) { return std::abs(a - b) <= tolerance; }
constexpr double kFrameMs = 1001.0 / 60.0; // one of the game's steps

void names() {
    for (const int id : {1, 2, 12, 127, 128, 255})
        for (const std::uint32_t at : {0u, 1u, 0x0012D687u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu})
            for (const bool up : {false, true}) {
                const GestureName name{id, up, at};
                const auto text = gesture_name(name);
                check(text.size() == 15 && text.size() <= w::kMaxClip, "15 characters: " + text);
                const auto back = parse_gesture_name(text);
                check(back && *back == name, "there and back: " + text);
            }
    check(gesture_name({2, false, 0x0012D687}) == "gst002_0012D687", "a start as gesture_name.hpp writes it");
    check(gesture_name({8, true, 0x0012E9A1}) == "gsx008_0012E9A1", "a get-up as gesture_name.hpp writes it");
    check(gesture_name({0, false, 5}).empty() && gesture_name({256, false, 5}).empty() && gesture_name({-1, false, 5}).empty(),
          "an id outside 1 to 255 has no name");
}

void other_names() {
    for (const char* clip : {
             // the player forms' clips, one of each pattern
             "waitD", "waitS", "waitA", "waitG", "runD", "guardD", "itemD01", "spellD", "fireD", "dcngD01", "dcngA02", "sleepD", "stunA", "deadD",
             "sdmgD", "ldmgD05", "jumpG03", "vatcA1", "vatcS", "vatcR2", "katcS03", "hatcA02", "batcD01", "enjoy", "entr", "wait01", "talk01",
             // nearly a gesture
             "", "gst", "gst002", "gst002_", "gst002_0012D68", "gst002_0012D6870", "gst002_0012d687", "gst002_0012D68G", "gst002-0012D687",
             "Gst002_0012D687", "gsy002_0012D687", "gst000_0012D687", "gst256_0012D687", "gst999_0012D687", "gst02A_0012D687", "gst 02_0012D687",
             "gst+02_0012D687", "gst002_ 012D687", "gst002_-012D687", "xgst002_0012D68", "gst0020012D6877"})
        check(!parse_gesture_name(clip), std::string("no gesture: \"") + clip + "\"");
}

void frames_since() {
    const GestureName name{3, false, 10000};
    check(gesture_name_frames(name, 10000) == 0 && gesture_name_frames(name, 9000) == 0, "at the start and before it: frame 0");
    check(near(gesture_name_frames(name, 11001), 60, 1e-9), "1.001 seconds are 60 of the game's steps");
    // The clock's wrap between the start and now, and a start just ahead of it.
    const GestureName late{3, false, 0xFFFFFF00u};
    check(near(gesture_name_frames(late, 0x000000FFu), 511.0 / kFrameMs, 1e-9), "over the wrap");
    check(gesture_name_frames({3, false, 0x00000100u}, 0xFFFFFFF0u) == 0, "a start behind the wrap is still to come");
}

// The packet as the wire carries it: what a hub and the other game get.
w::Presence sent(const w::Presence& p) {
    auto back = w::decode_presence2(w::encode_presence2(p, true), true);
    check(back.clip == p.clip && back.flags == p.flags, "the name passes the wire's rule for clips");
    return back;
}

w::Presence standing(std::uint32_t sent_ms, const std::string& clip) {
    w::Presence p;
    p.member = 4;
    p.stage = "stagml11";
    p.inst = 1;
    p.hp = p.max_hp = 40;
    p.version = w::kPresenceVersion;
    p.flags = w::Presence::loop;
    p.sent_ms = sent_ms;
    p.clip = clip;
    return p;
}

// Packets every 200 ms, 50 ms on the way; the receiver's clock is the
// sender's plus `ahead` seconds. The drawn time is then kDelay2 behind.
constexpr double kAhead = 20.0, kWay = 0.05;
double arrives(std::uint32_t first_ms, std::uint32_t sent_ms) { return kAhead + double(std::int32_t(sent_ms - first_ms)) / 1000.0 + kWay; }
RemoteSample one(const PresenceTracks& tracks, double now) {
    const auto s = tracks.sample(now);
    check(s.size() == 1, "one sample");
    return s[0];
}
// `now` at which the sample shows the sender's time `ms`.
double shows(std::uint32_t first_ms, std::uint32_t ms) { return arrives(first_ms, ms) + PresenceTracks::kDelay2; }

void phase(std::uint32_t base) {
    const auto at = [base](int ms) { return base + std::uint32_t(ms); };
    const std::string about = " (clock from " + std::to_string(base) + ")";
    PresenceTracks tracks, latecomer;
    const auto name = gesture_name({3, false, at(330)});
    for (int k = 0; k <= 12; ++k) {
        const auto p = sent(standing(at(k * 200), k < 2 ? "waitG" : name));
        tracks.add(p, "kim", arrives(base, p.sent_ms));
        if (k >= 9) latecomer.add(p, "kim", arrives(base, p.sent_ms));
        if (k == 2) {
            const auto before = one(tracks, shows(base, at(390)));
            check(before.gesture == 0 && before.clip == "waitG" && before.gesture_up < 0, "before the packet that names it: the idle" + about);
            const auto s = one(tracks, shows(base, at(400)) + 0.0005);
            check(s.gesture == 3 && s.gesture_up < 0 && near(s.gesture_frame, 70 / kFrameMs), "its age at the drawn time, " +
                                                                                                   std::to_string(s.gesture_frame) + about);
            check(s.clip.empty() && s.loop && !s.busy, "no made-up clip name behind it, the idle below it loops" + about);
        }
    }
    for (const int ms : {2010, 2111, 2333, 2400, 2700}) {
        const auto s = one(tracks, shows(base, at(ms))), late = one(latecomer, shows(base, at(ms)));
        check(near(s.gesture_frame, (ms - 330) / kFrameMs), "the age goes on with the drawn time, between and past the packets" + about);
        check(late.gesture == 3 && near(late.gesture_frame, s.gesture_frame, 0.07), "a latecomer sees the same moment" + about);
    }
}

void equal_ones() {
    // Wave, and at once Wave again: the start tells them apart.
    PresenceTracks tracks;
    tracks.add(sent(standing(1000, gesture_name({2, false, 1000}))), "kim", arrives(1000, 1000));
    tracks.add(sent(standing(1100, gesture_name({2, false, 1000}))), "kim", arrives(1000, 1100));
    tracks.add(sent(standing(1200, gesture_name({2, false, 1190}))), "kim", arrives(1000, 1200));
    const auto first = one(tracks, shows(1000, 1190)), second = one(tracks, shows(1000, 1210));
    check(first.gesture == 2 && second.gesture == 2 && near(first.gesture_frame, 190 / kFrameMs) && near(second.gesture_frame, 20 / kFrameMs),
          "the second one begins again");
    // A step sideways between two packets does not stretch it: the age is the time's.
    auto pushed = standing(1300, gesture_name({2, false, 1190}));
    pushed.x = 8;
    tracks.add(sent(pushed), "kim", arrives(1000, 1300));
    const auto carried = one(tracks, shows(1000, 1250));
    check(near(carried.x, 4, 0.1) && carried.gesture == 2 && near(carried.gesture_frame, 60 / kFrameMs), "carried along, it goes on");
}

void getting_up() {
    PresenceTracks tracks;
    const auto start = gesture_name({8, false, 5000}), up = gesture_name({8, true, 6500});
    for (int ms = 5000; ms <= 6400; ms += 200) tracks.add(sent(standing(std::uint32_t(ms), start)), "kim", arrives(5000, std::uint32_t(ms)));
    // Many packets of the get-up: the one with the start has left the kept ones by the last.
    for (int k = 0; k < 14; ++k) {
        const std::uint32_t ms = 6500 + std::uint32_t(k) * 100;
        tracks.add(sent(standing(ms, up)), "kim", arrives(5000, ms));
        const auto s = one(tracks, shows(5000, ms) + 0.0005);
        check(s.gesture == 8 && near(s.gesture_up, k * 100 / kFrameMs), "since how long it gets up");
        check(near(s.gesture_frame, 1500 / kFrameMs, 1e-6), "how old it was when that began, at every packet");
    }
    // Up again, then down: a new start, no get-up left.
    tracks.add(sent(standing(8000, gesture_name({8, false, 7990}))), "kim", arrives(5000, 8000));
    const auto down = one(tracks, shows(5000, 8020));
    check(down.gesture == 8 && down.gesture_up < 0 && near(down.gesture_frame, 30 / kFrameMs), "down again");

    PresenceTracks alone;
    alone.add(sent(standing(6600, up)), "kim", arrives(5000, 6600));
    alone.add(sent(standing(6700, up)), "kim", arrives(5000, 6700));
    const auto s = one(alone, shows(5000, 6700));
    check(s.gesture == 8 && near(s.gesture_up, 200 / kFrameMs) && s.gesture_frame == 0, "a get-up whose start nobody named");
    // Another gesture's start is not this one's.
    PresenceTracks other;
    other.add(sent(standing(6400, gesture_name({11, false, 5000}))), "kim", arrives(5000, 6400));
    other.add(sent(standing(6600, up)), "kim", arrives(5000, 6600));
    check(one(other, shows(5000, 6610)).gesture_frame == 0, "another gesture's start does not count");
}

void unknown_ones() {
    for (const int id : {13, 127, 131, 255}) {
        check(!dw4::game::find_gesture(id), "not in the table");
        PresenceTracks tracks;
        auto p = standing(1000, gesture_name({id, false, 900}));
        p.flags = 0; // (a changed game's: this must not freeze the form's idle)
        tracks.add(sent(p), "kim", arrives(1000, 1000));
        const auto s = one(tracks, shows(1000, 1050));
        check(s.gesture == 0 && s.gesture_up < 0 && s.gesture_frame == 0 && s.clip.empty() && s.loop && s.v2, "an id this game does not know: the idle");
    }
    // A PRESENCE has no clip; whatever stands there is no gesture.
    PresenceTracks old;
    auto p = standing(0, gesture_name({2, false, 0}));
    p.version = 0;
    old.add(p, "kim", 5.0);
    old.add(p, "kim", 5.2);
    const auto s = one(old, 5.3);
    check(!s.v2 && s.gesture == 0 && s.clip.empty(), "PRESENCE: no gesture");
    // A real clip name stays a clip, its loop flag too; a window open as before.
    PresenceTracks real;
    auto q = standing(1000, "dcngD01");
    q.flags = w::Presence::busy;
    real.add(sent(q), "kim", arrives(1000, 1000));
    const auto r = one(real, shows(1000, 1010));
    check(r.gesture == 0 && r.clip == "dcngD01" && !r.loop && r.busy, "a real clip goes on as before");
}
} // namespace

int main() {
    try {
        names();
        other_names();
        frames_since();
        phase(5000);
        phase(0xFFFFFFFFu - 1234u); // (the sender's clock wraps between the packets)
        equal_ones();
        getting_up();
        unknown_ones();
        std::cout << checks << " gesture name checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Gesture name test failure: " << error.what() << '\n';
        return 1;
    }
}
