#include "gesture_name.hpp"

#include <algorithm>
#include <cstdio>

namespace dw4::game::online {

std::string gesture_name(const GestureName& name) {
    if (name.id < 1 || name.id > 255) return {};
    char text[24];
    std::snprintf(text, sizeof text, "%s%03d_%08X", name.up ? "gsx" : "gst", name.id, unsigned(name.at_ms));
    return text;
}

std::optional<GestureName> parse_gesture_name(std::string_view clip) {
    if (clip.size() != 15 || clip[6] != '_') return std::nullopt;
    GestureName name;
    if (clip.substr(0, 3) == "gsx") name.up = true;
    else if (clip.substr(0, 3) != "gst") return std::nullopt;
    for (const char c : clip.substr(3, 3)) {
        if (c < '0' || c > '9') return std::nullopt;
        name.id = name.id * 10 + (c - '0');
    }
    if (name.id < 1 || name.id > 255) return std::nullopt;
    for (const char c : clip.substr(7)) {
        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0) return std::nullopt;
        name.at_ms = (name.at_ms << 4) | std::uint32_t(digit);
    }
    return name;
}

double gesture_name_frames(const GestureName& name, std::uint32_t at_ms) {
    const auto passed = std::int32_t(at_ms - name.at_ms);
    return double(std::max(passed, std::int32_t(0))) * 60.0 / 1001.0; // (a field of the game: 1001/60 ms)
}

} // namespace dw4::game::online
