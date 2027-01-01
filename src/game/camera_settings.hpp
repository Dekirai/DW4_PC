#pragma once

// A local view preference. No part of it belongs to a room, a pad packet,
// the game's camera manager or a saved character.
#include <algorithm>
#include <array>
#include <string_view>

namespace dw4::game {

enum class CameraView { original, follow };
inline constexpr const char* kCameraViews[]{"Original", "Third person"};
inline constexpr const char* kCameraWords[]{"original", "follow"};

struct CameraSettings {
    CameraView view = CameraView::original;
    int fov = 60;         // vertical degrees, independent of widescreen
    int distance = 330;   // percent of standing height
    int height = 85;      // percent of standing height
    int mouse = 100;
    int stick = 100;
    bool invert_y = false;
    bool split_screen = false; // two local players only, independent of the solo view

    bool operator==(const CameraSettings&) const = default;
};

struct CameraSlider {
    const char* key;
    const char* label;
    int CameraSettings::*value;
    int low, high, step;
};
inline constexpr CameraSlider kCameraSliders[]{
    {"fov", "Vertical field of view", &CameraSettings::fov, 40, 100, 1},
    {"height", "Camera height", &CameraSettings::height, 55, 125, 5},
    {"distance", "Camera distance", &CameraSettings::distance, 120, 600, 10},
    {"stick", "Right stick sensitivity", &CameraSettings::stick, 20, 250, 5},
    {"mouse", "Mouse sensitivity", &CameraSettings::mouse, 20, 250, 5},
};
inline CameraSettings clamp_camera(CameraSettings camera) {
    if (camera.view < CameraView::original || camera.view > CameraView::follow) camera.view = CameraView::original;
    for (const auto& slider : kCameraSliders)
        camera.*slider.value = std::clamp(camera.*slider.value, slider.low, slider.high);
    return camera;
}

} // namespace dw4::game
