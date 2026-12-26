#pragma once

// A gesture in the lobby's PRESENCE2: a made-up clip name, so no message and
// no server changes. 15 of the 16 characters a clip name may have:
//
//   gst002_0012D687   gesture 2, started at 0x0012D687 on the sender's clock (sent_ms)
//   gsx008_0012E9A1   gesture 8, getting up since then
//
// The start is taken once and kept, so the name stays the same for the whole
// gesture; the receiver works out how far it is from its sample's time on the
// sender's clock. A game that does not know the names finds no such clip and
// shows the idle (the sender sets the loop flag for that).
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace dw4::game::online {

struct GestureName {
    int id = 0;              // 1 to 255
    bool up = false;
    std::uint32_t at_ms = 0; // the sender's clock, wraps
    bool operator==(const GestureName&) const = default;
};
// Empty for an id outside 1 to 255.
std::string gesture_name(const GestureName& name);
// Only a name of exactly this form; every real clip name gives nothing.
std::optional<GestureName> parse_gesture_name(std::string_view clip);
// Frames (the game's steps) from the name's time to `at_ms`, never negative.
// The difference is a signed 32-bit one: the clock may have wrapped.
double gesture_name_frames(const GestureName& name, std::uint32_t at_ms);

} // namespace dw4::game::online
