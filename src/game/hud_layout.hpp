#pragma once

// Each camera remembers its own layout, also when the lower display comes
// and goes. Only the host reads these percentages.
#include "camera_settings.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace dw4::game {

struct HudPlacement {
    // A percentage of the free space, not the screen. At 100 the far edge
    // meets the safe margin, including after a resolution or size change.
    static constexpr int automatic = -5;
    int x = automatic, y = automatic;
    int size = 100, opacity = 100;
    bool operator==(const HudPlacement&) const = default;
};

struct HudLayout {
    HudPlacement status, map, chat;
    bool operator==(const HudLayout&) const = default;
};

struct HudComponent {
    const char* key;
    const char* name;
    HudPlacement HudLayout::*part;
};
inline constexpr HudComponent kHudComponents[]{
    {"status", "HP and MP panels", &HudLayout::status},
    {"map", "Global minimap", &HudLayout::map},
    {"chat", "Chat box", &HudLayout::chat},
};
struct HudField {
    const char* key;
    const char* name;
    int HudPlacement::*value;
    int low, high;
};
inline constexpr HudField kHudFields[]{
    {"_x", "Horizontal", &HudPlacement::x, HudPlacement::automatic, 100},
    {"_y", "Vertical", &HudPlacement::y, HudPlacement::automatic, 100},
    {"_size", "Relative size", &HudPlacement::size, 60, 160},
    {"_opacity", "Opacity", &HudPlacement::opacity, 25, 100},
};
inline constexpr const char* kHudSections[]{"hud_original", "hud_follow", "hud_original_dual", "hud_follow_dual"};
inline constexpr const char* kHudProfiles[]{"Original", "Third person", "Original + lower display", "Third person + lower display"};
inline constexpr std::size_t layout_index(CameraView camera, bool lower) {
    return (camera == CameraView::follow ? 1u : 0u) + (lower ? 2u : 0u);
}
inline HudLayout clamp_layout(HudLayout layout) {
    for (const auto& c : kHudComponents) {
        for (const auto& f : kHudFields) {
            int& v = (layout.*c.part).*f.value;
            v = std::clamp(v, f.low, f.high);
            if (v < 0) v = HudPlacement::automatic;
        }
    }
    return layout;
}

struct Visibility {
    int own = 100, team = 100;
    bool reduce_flashes = false, warnings = false, combat_meter = false;
    bool operator==(const Visibility&) const = default;
};
inline int effect_level(int v) { return ((std::clamp(v, 25, 100) + 12) / 25) * 25; }

inline float hud_edge(int at, float extent, float size, float margin, float normal) {
    if (at < 0) return normal;
    const float space = std::max(0.0f, extent - size);
    const float inset = std::clamp(margin, 0.0f, space * 0.5f);
    return std::round(inset + (space - 2.0f * inset) * float(at) / 100.0f);
}

// Original 640 x 480 layer coordinates, origin in the upper left. Keep
// quick menus above the HP/MP indicators and all active columns together.
struct StatusLayout {
    float left, top, width, height, scale, dx, dy;
};
inline StatusLayout place_status(HudPlacement part, int first, int last, int side = 0) {
    // Keep the original frame of reference for Auto and for HUD zones.
    // With manual placement the side bands belong to the available space.
    const float extra = part.x < 0 ? 0.0f : float(std::max(side, 0));
    const float width = 640.0f + 2.0f * extra;
    const float x = 20.0f + 150.0f * float(first), y = 298.0f;
    const float w = float(last - first + 1) * 150.0f, h = 174.0f; // include the line below the level
    const float k = std::min(float(part.size) * 0.01f, (width - 24.0f) / w);
    const float left = hud_edge(part.x, width, w * k, 12, std::min(x, 628.0f - w * k)) - extra;
    const float top = hud_edge(part.y, 480, h * k, 12, y + h * (1 - k));
    return {left, top, w * k, h * k, k, left - x * k, top - y * k};
}

inline StatusLayout place_split_status(HudPlacement part, int slot, bool right, int side) {
    auto panel = place_status(part, slot, slot);
    const float half = 320.0f + float(std::max(side, 0));
    const float x = 320.0f + (right ? 0.0f : -half);
    // Auto keeps the centre of each camera unobstructed. A manual anchor
    // describes the same position in either player's own half.
    const float left = x + hud_edge(part.x, half, panel.width, 12, right ? half - panel.width - 12 : 12);
    panel.dx += left - panel.left;
    panel.left = left;
    return panel;
}

} // namespace dw4::game
