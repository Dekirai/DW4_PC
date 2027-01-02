#pragma once

#include "wire.hpp"

namespace dw4::game::online::wire {

// Optional, transient stage traffic, independent of the frame log and saves.
enum class SocialKind : std::uint8_t {
    Here = 1, Target, Exit, Wave, Cheer, Heart, HighFive, Handshake, FistBump, Victory,
    Listen = 16, ListenParty, Off, Talk, TalkParty
};

struct Social {
    std::uint32_t member, inst, visit;
    SocialKind kind;
    std::vector<std::uint8_t> body;
    double received;
};

inline constexpr int kVoiceSamples = 320; // 40 ms of unsigned mono PCM at 8 kHz

inline bool social_valid(SocialKind kind, std::span<const std::uint8_t> body) {
    using K = SocialKind;
    if (kind >= K::Here && kind <= K::Exit) {
        if (body.size() != 6) return false;
        for (int n = 0; n < 3; ++n) {
            const int v = std::int16_t(std::uint16_t(body[2*n]) | (std::uint16_t(body[2*n+1]) << 8));
            if (v < -2048 || v > 2048) return false;
        }
        return true;
    }
    if ((kind >= K::Wave && kind <= K::Victory) || (kind >= K::Listen && kind <= K::Off)) return body.empty();
    return (kind == K::Talk || kind == K::TalkParty) && body.size() == kVoiceSamples;
}

} // namespace dw4::game::online::wire
