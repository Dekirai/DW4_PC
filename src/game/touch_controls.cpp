#include "touch_controls.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace dw4::game {

void TouchControls::configure(bool controller, bool online) {
    if (controller != controller_) {
        controller_ = controller;
        expanded_ = !controller;
        reset();
    }
    online_ = online;
    if (!online) chat_ = false;
}

void TouchControls::reset() {
    fingers_ = {};
    taps_ = 0;
    mouse_ = chat_ = false;
}

void TouchControls::resize(float width, float height) {
    if (width_ == width && height_ == height) return;
    reset();
    width_ = width;
    height_ = height;
    const float unit = std::min(height, width / 1.65f);
    const float mid = width * .5f;
    const float top = .075f * unit;
    const float y = height - .30f * unit;
    // Narrow displays put the HP panel directly under the left thumb.
    // Raise that stack as the side margin disappears.
    const float left_y = std::min(y, .745f * height - .137f * unit + std::max(0.f, (width - 1.53f * height) * .38f));
    const float dpad_y = left_y - .31f * unit;
    const float face_y = y + .021f * unit;
    const float x = width - .17f * unit;
    const float r = .057f * unit;
    const float d = .104f * unit;
    const float chip = .043f * unit;
    controls_ = {{
        {Key::toggle, mid - .085f * unit, top, .074f * unit, chip, "Pad"},
        {Key::chat, mid + .265f * unit, top, .082f * unit, chip, "Chat"},
        {Key::start, mid + .086f * unit, top, .084f * unit, chip, "Start"},
        {Key::l, .098f * unit, std::min(.17f * unit, dpad_y - .22f * unit), .070f * unit, chip, "L"},
        {Key::r, width - .10f * unit, height - .50f * unit, .070f * unit, chip, "R"},
        {Key::z, width - .26f * unit, height - .50f * unit, .070f * unit, chip, "Z"},
        {Key::move, .17f * unit, left_y, .137f * unit, .137f * unit},
        {Key::look, width - .48f * unit, y, .119f * unit, .119f * unit},
        {Key::dpad, .17f * unit, dpad_y, .14f * unit, .14f * unit},
        {Key::a, x + d, face_y, r, r, "A"},
        {Key::b, x, face_y + d, r, r, "B"},
        {Key::x, x, face_y - d, r, r, "X"},
        {Key::y, x - d, face_y, r, r, "Y"},
    }};
}

bool TouchControls::visible(Key key) const {
    if (key == Key::chat) return online_;
    return key == Key::toggle || expanded_;
}

const TouchControls::Control* TouchControls::hit(float x, float y) const {
    if (!(width_ > 0 && height_ > 0)) return nullptr;
    for (const auto& c : controls_) {
        if (!visible(c.key)) continue;
        const float u = (x - c.x) / c.rx, v = (y - c.y) / c.ry;
        if (c.rx != c.ry || c.key == Key::dpad) {
            if (std::abs(u) <= 1 && std::abs(v) <= 1) return &c;
        } else if (u * u + v * v <= 1.12f) return &c;
    }
    return nullptr;
}

void TouchControls::update(Finger& finger, const Control& c, float x, float y) {
    const float dx = (x - c.x) / c.rx, dy = (c.y - y) / c.ry;
    namespace b = pad_button;
    finger.buttons = 0;
    switch (c.key) {
    case Key::move:
    case Key::look: {
        const float length = std::hypot(dx, dy);
        const float strength = std::clamp((length - .13f) / .70f, 0.f, 1.f);
        finger.stick = length > 0 ? PadStick{dx * strength / length, dy * strength / length} : PadStick{};
        break;
    }
    case Key::dpad:
        if (std::abs(dx) > .25f && std::abs(dx) >= .5f * std::abs(dy)) finger.buttons |= dx > 0 ? b::right : b::left;
        if (std::abs(dy) > .25f && std::abs(dy) >= .5f * std::abs(dx)) finger.buttons |= dy > 0 ? b::up : b::down;
        break;
    case Key::a: finger.buttons = b::a; break;
    case Key::b: finger.buttons = b::b; break;
    case Key::x: finger.buttons = b::x; break;
    case Key::y: finger.buttons = b::y; break;
    case Key::l: finger.buttons = b::l; break;
    case Key::r: finger.buttons = b::r; break;
    case Key::z: finger.buttons = b::z; break;
    case Key::start: finger.buttons = b::start; break;
    default: break;
    }
    if (c.text && (std::abs(dx) > 1.35f || std::abs(dy) > 1.35f)) finger.buttons = 0;
}

bool TouchControls::event(const SDL_Event& e) {
    switch (e.type) {
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WILL_ENTER_BACKGROUND:
    case SDL_EVENT_RENDER_DEVICE_RESET:
    case SDL_EVENT_WINDOW_RESIZED:
        reset();
        return false;
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_CANCELED: break;
    default: return false;
    }
    const auto& f = e.tfinger;
    const float x = f.x * width_, y = f.y * height_;
    for (auto& owner : fingers_) {
        if (owner.key == Key::none || owner.device != f.touchID || owner.id != f.fingerID) continue;
        if (e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) {
            if (e.type == SDL_EVENT_FINGER_UP && !owner.sampled) taps_ |= owner.buttons;
            owner = {};
        } else if (std::isfinite(x) && std::isfinite(y)) {
            for (const auto& c : controls_)
                if (c.key == owner.key) update(owner, c, x, y);
        }
        return true;
    }
    if (e.type != SDL_EVENT_FINGER_DOWN) return false;
    const auto* c = hit(x, y);
    if (!c) return false;
    if (c->key == Key::toggle) {
        expanded_ = !expanded_;
        reset();
    }
    if (c->key == Key::chat) chat_ = true;
    for (const auto& owner : fingers_)
        if (owner.key == c->key && (c->key == Key::move || c->key == Key::look)) return true;
    for (auto& owner : fingers_) {
        if (owner.key != Key::none) continue;
        owner = {f.touchID, f.fingerID, c->key};
        update(owner, *c, x, y);
        break;
    }
    return true;
}

bool TouchControls::consume_mouse(const SDL_Event& e) {
    if (e.type == SDL_EVENT_MOUSE_MOTION && e.motion.which == SDL_TOUCH_MOUSEID)
        return mouse_ || hit(e.motion.x, e.motion.y);
    if ((e.type != SDL_EVENT_MOUSE_BUTTON_DOWN && e.type != SDL_EVENT_MOUSE_BUTTON_UP) || e.button.which != SDL_TOUCH_MOUSEID)
        return false;
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        mouse_ = hit(e.button.x, e.button.y) != nullptr;
        return mouse_;
    }
    return std::exchange(mouse_, false);
}

bool TouchControls::chat_pressed() { return std::exchange(chat_, false); }

void TouchControls::apply(HostPadInput& pad, bool /*third_person*/) {
    // Keep C-stick data intact. FollowCamera consumes it only while active.
    // A very short tap that began and ended between two samples still counts.
    HostPadInput touch;
    touch.buttons = std::exchange(taps_, 0u);
    for (auto& owner : fingers_) {
        if (owner.key == Key::move) touch.stick = owner.stick;
        if (owner.key == Key::look) touch.c_stick = owner.stick;
        touch.buttons |= owner.buttons;
        if (owner.buttons) owner.sampled = true;
    }
    merge(pad, touch);
}

} // namespace dw4::game
