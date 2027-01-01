#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

namespace dw4::game {

struct TouchRect {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool contains(float x, float y) const { return x >= x0 && x <= x1 && y >= y0 && y <= y1; }
};

// With the on-screen pad expanded, keep the menu next to Pad instead
// of following the minimap down into the shoulder buttons.
inline TouchRect pad_menu_rect(float width, float height) {
    const float unit = std::min(height, width / 1.65f);
    const float center = width * .5f - .225f * unit;
    return {center - .043f * unit, .032f * unit, center + .043f * unit, .118f * unit};
}

// Finger coordinates are relative to the window. Only a touch that starts
// on the last visible button may hold it. No latch, including after a drag.
class RapidTouch {
public:
    using Id = std::uint64_t;
    bool held() const { return owner_.has_value(); }

    std::optional<TouchRect> position(float width, float height, TouchRect menu, bool pad = false) {
        const float unit = std::min(height, width / 1.65f);
        const float side = pad ? unit * .10f : (menu.x1 - menu.x0) * 1.35f;
        const float top = pad ? height - .138f * unit : std::max(height * 0.55f, menu.y1 + 0.2f * side);
        if (side <= 0 || width < side * 1.2f || (!pad && top + side > height * 0.85f)) {
            *this = {};
            return std::nullopt;
        }
        const float left = pad ? width - .42f * unit : std::clamp((menu.x0 + menu.x1 - side) * 0.5f, side * 0.1f, width - side * 1.1f);
        const TouchRect box{left, top, left + side, top + side};
        hit_ = TouchRect{box.x0 / width, box.y0 / height, box.x1 / width, box.y1 / height};
        return box;
    }

    bool down(Id device, Id finger, float x, float y) {
        if (!hit_ || !hit_->contains(x, y)) return false;
        if (!owner_) owner_ = Finger{device, finger};
        return true;
    }

    bool move(Id device, Id finger, float x, float y) {
        if (!owns(device, finger)) return false;
        if (!hit_ || !hit_->contains(x, y)) owner_.reset();
        return true;
    }

    bool up(Id device, Id finger) {
        if (!owns(device, finger)) return false;
        owner_.reset();
        return true;
    }

private:
    struct Finger { Id device, finger; };
    std::optional<Finger> owner_;
    std::optional<TouchRect> hit_;

    bool owns(Id device, Id finger) const {
        return owner_ && owner_->device == device && owner_->finger == finger;
    }
};

} // namespace dw4::game
