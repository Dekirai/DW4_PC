// Keyboard and controller bindings -> GameCube pad input (src/game/controls,
// src/game/settings), without a window or device: SDL's key and controller
// names only. The main stick, the D-pad and the C-stick must stay separate
// inputs like on a GameCube pad - the original's quick panels move their
// cursor with the C-stick and the D-pad (8034A24C), the player walks with the
// main stick (8034C4D4) - and settings.ini files from before keep working.
#include "../src/game/controls.hpp"
#include "../src/game/touch_controls.hpp"
#include "../src/game/settings.hpp"

#include "dw4/pad.hpp"

#include <SDL3/SDL_scancode.h>

#include <array>
#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4;
using namespace dw4::game;
int checks{};
void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void touch_controls() {
    TouchControls touch;
    touch.resize(1800, 1000);
    touch.configure(false, true);
    const auto finger = [&](SDL_EventType type, int id, float x, float y, int device = 1) {
        SDL_Event e{};
        e.type = type;
        e.tfinger.touchID = device;
        e.tfinger.fingerID = id;
        e.tfinger.x = x / 1800;
        e.tfinger.y = y / 1000;
        return touch.event(e);
    };
    const auto sample = [&](bool follow = true) {
        HostPadInput pad;
        touch.apply(pad, follow);
        return pad;
    };
    check(touch.expanded() && !finger(SDL_EVENT_FINGER_DOWN, 0, 900, 500), "the middle remains free for game overlays");
    check(finger(SDL_EVENT_FINGER_DOWN, 1, 170, 700) && finger(SDL_EVENT_FINGER_DOWN, 1, 1320, 700, 2) &&
          finger(SDL_EVENT_FINGER_DOWN, 3, 1734, 700), "independent touch devices and a face button");
    finger(SDL_EVENT_FINGER_MOTION, 1, 170, 555);
    finger(SDL_EVENT_FINGER_MOTION, 1, 1450, 700, 2);
    auto held = sample();
    check(held.stick.y > .99f && held.c_stick.x > .99f && held.buttons == pad_button::a, "move, turn and attack together");
    finger(SDL_EVENT_FINGER_UP, 3, 1734, 700);
    finger(SDL_EVENT_FINGER_CANCELED, 1, 0, 0);
    held = sample(false);
    check(held.stick == PadStick{} && held.buttons == 0 && held.c_stick.x > .99f, "a release clears only its finger");
    finger(SDL_EVENT_FINGER_UP, 1, 1450, 700, 2);
    finger(SDL_EVENT_FINGER_DOWN, 1, 170, 485);
    check(sample().buttons == pad_button::down, "ride shortcut can hold just Down");
    finger(SDL_EVENT_FINGER_MOTION, 1, 250, 310);
    check(sample().buttons == (pad_button::up | pad_button::right), "the D-pad slides to a diagonal");
    SDL_Event e{};
    e.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    touch.event(e);
    check(sample().buttons == 0, "losing focus clears held input");
    finger(SDL_EVENT_FINGER_DOWN, 3, 1630, 804);
    finger(SDL_EVENT_FINGER_UP, 3, 1630, 804);
    check(sample().buttons == pad_button::b && !sample().buttons, "a tap between frames counts once");
    touch.configure(true, true);
    check(!touch.expanded() && !finger(SDL_EVENT_FINGER_DOWN, 4, 170, 700), "a physical controller hides the touch pad");
    check(finger(SDL_EVENT_FINGER_DOWN, 5, 1165, 75) && touch.chat_pressed() && !touch.chat_pressed(), "chat remains available once");
    finger(SDL_EVENT_FINGER_DOWN, 6, 815, 75);
    check(touch.expanded() && finger(SDL_EVENT_FINGER_DOWN, 7, 986, 75) && sample().buttons == pad_button::start,
          "the pad can be shown at the title with a controller connected");
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.which = SDL_TOUCH_MOUSEID;
    e.button.x = 986;
    e.button.y = 75;
    check(touch.consume_mouse(e), "the same touch does not click through");
    e.type = SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.x = 900;
    e.button.y = 500;
    check(touch.consume_mouse(e), "the synthetic up stays captured outside the button");
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    check(!touch.consume_mouse(e), "taps outside the pad can click");
    touch.resize(1400, 800);
    check(!sample().buttons, "a resize clears old finger positions");
    touch.resize(1800, 1000);
    finger(SDL_EVENT_FINGER_DOWN, 0, 98, 170);
    finger(SDL_EVENT_FINGER_DOWN, 1, 1700, 500);
    finger(SDL_EVENT_FINGER_DOWN, 2, 1540, 500);
    finger(SDL_EVENT_FINGER_DOWN, 3, 1630, 596);
    finger(SDL_EVENT_FINGER_DOWN, 4, 1526, 700);
    finger(SDL_EVENT_FINGER_DOWN, 5, 85, 390);
    check(sample().buttons == (pad_button::l | pad_button::r | pad_button::z | pad_button::x | pad_button::y | pad_button::left),
          "all shoulder, face and directional controls can be held concurrently");
}

// The bePadData state after one update with this host input.
PadState state_of(const HostPadInput& input) {
    OriginalPads pads;
    OriginalPads::Samples samples{};
    samples[0] = host_pad_sample(input);
    pads.update(samples);
    return pads.states()[0];
}

// The quick panel's cursor input, 8034A24C..8034A294: C-stick trigger/repeat
// or D-pad trigger/repeat.
bool panel_up(const PadState& pad) {
    return ((pad.right_directions.trigger | pad.right_directions.repeat) & pad_direction::positive_y) ||
           ((pad.buttons.trigger | pad.buttons.repeat) & pad_button::up);
}
bool panel_down(const PadState& pad) {
    return ((pad.right_directions.trigger | pad.right_directions.repeat) & pad_direction::negative_y) ||
           ((pad.buttons.trigger | pad.buttons.repeat) & pad_button::down);
}

HostPadInput keys_down(const Settings& settings, std::initializer_list<SDL_Scancode> codes) {
    std::array<bool, SDL_SCANCODE_COUNT> keys{};
    for (const auto code : codes) keys[code] = true;
    return keyboard_input(settings, keys.data());
}

void keyboard_defaults() {
    const Settings settings;
    // WASD walk: main stick only, no D-pad bits, the panel cursor stays.
    for (const auto code : {SDL_SCANCODE_W, SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D}) {
        const auto input = keys_down(settings, {code});
        check(input.buttons == 0 && input.c_stick_directions == 0 && input.stick_directions != 0, "A movement key left the main stick");
        const auto pad = state_of(input);
        check(pad.left_directions.held != 0 && !panel_up(pad) && !panel_down(pad), "Walking moved the panel cursor");
    }
    check(keys_down(settings, {SDL_SCANCODE_W}).stick_directions == pad_direction::positive_y, "W is not stick up");
    check(keys_down(settings, {SDL_SCANCODE_D}).stick_directions == pad_direction::positive_x, "D is not stick right");
    // The arrow keys are the D-pad: panel cursor and menus, no walking.
    auto pad = state_of(keys_down(settings, {SDL_SCANCODE_DOWN}));
    check(pad.buttons.held == pad_button::down && pad.left_directions.held == 0 && panel_down(pad), "Arrow down is not the D-pad");
    check(keys_down(settings, {SDL_SCANCODE_UP}).buttons == pad_button::up, "Arrow up is not D-pad up");
    check(keys_down(settings, {SDL_SCANCODE_LEFT}).buttons == pad_button::left, "Arrow left is not D-pad left");
    check(keys_down(settings, {SDL_SCANCODE_RIGHT}).buttons == pad_button::right, "Arrow right is not D-pad right");
    // The keypad's 8 / 2 / 4 / 6 are the C-stick.
    pad = state_of(keys_down(settings, {SDL_SCANCODE_KP_8}));
    check(pad.right_directions.held == pad_direction::positive_y && pad.buttons.held == 0 && pad.left_directions.held == 0 && panel_up(pad),
          "Keypad 8 is not C-stick up");
    check(keys_down(settings, {SDL_SCANCODE_KP_2}).c_stick_directions == pad_direction::negative_y, "Keypad 2 is not C-stick down");
    check(keys_down(settings, {SDL_SCANCODE_KP_4}).c_stick_directions == pad_direction::negative_x, "Keypad 4 is not C-stick left");
    check(keys_down(settings, {SDL_SCANCODE_KP_6}).c_stick_directions == pad_direction::positive_x, "Keypad 6 is not C-stick right");
    // Walking up while choosing down: both at once, each on its channel.
    pad = state_of(keys_down(settings, {SDL_SCANCODE_W, SDL_SCANCODE_DOWN}));
    check(pad.left_directions.held == pad_direction::positive_y && panel_down(pad) && !panel_up(pad), "Walk + D-pad mixed channels");
    // Buttons as before.
    check(keys_down(settings, {SDL_SCANCODE_RETURN}).buttons == pad_button::a && keys_down(settings, {SDL_SCANCODE_K}).buttons == pad_button::a,
          "Enter / K are not A");
    check(keys_down(settings, {SDL_SCANCODE_SPACE}).buttons == pad_button::x, "Space is not X");
    check(keys_down(settings, {SDL_SCANCODE_E}).buttons == pad_button::r && keys_down(settings, {SDL_SCANCODE_Q}).buttons == pad_button::l,
          "E / Q are not R / L");
    check(keys_down(settings, {SDL_SCANCODE_Z}).buttons == pad_button::z && keys_down(settings, {SDL_SCANCODE_J}).buttons == pad_button::x,
          "Z / J are not Z / X");
    // No default key stands for two controls.
    std::array<int, SDL_SCANCODE_COUNT> uses{};
    std::array<int, SDL_BUTTON_X2 + 1> clicks{};
    for (const auto& keys : settings.keys)
        for (const auto code : keys) {
            if (code.key != SDL_SCANCODE_UNKNOWN) check(++uses[code.key] == 1, "A default key is bound twice");
            if (code.mouse) check(++clicks[code.mouse] == 1, "A default mouse button is bound twice");
        }
}

void controller_defaults() {
    const Settings settings;
    GamepadState pad;
    // The D-pad is the D-pad only.
    pad.buttons[SDL_GAMEPAD_BUTTON_DPAD_UP] = true;
    auto input = gamepad_input(settings, pad);
    check(input.buttons == pad_button::up && input.stick_directions == 0 && input.stick.x == 0 && input.stick.y == 0,
          "The controller's D-pad moved the main stick");
    check(panel_up(state_of(input)) && state_of(input).left_directions.held == 0, "The controller's D-pad missed the panel or walked");
    // The left stick walks and leaves the panel alone.
    pad = {};
    pad.axes[SDL_GAMEPAD_AXIS_LEFTY] = -32767; // SDL: negative Y is up
    input = gamepad_input(settings, pad);
    check(input.buttons == 0 && input.stick.y == 1.0f && input.c_stick.y == 0, "The left stick is not the main stick");
    auto state = state_of(input);
    check(state.left_directions.held == pad_direction::positive_y && !panel_up(state) && !panel_down(state), "The left stick moved the panel cursor");
    // The right stick is the C-stick (59/74 at full deflection).
    pad = {};
    pad.axes[SDL_GAMEPAD_AXIS_RIGHTY] = 32767;
    input = gamepad_input(settings, pad);
    state = state_of(input);
    check(input.c_stick.y == -1.0f && state.right.y == -59.0f / 74.0f && panel_down(state) && state.left_directions.held == 0,
          "The right stick is not the C-stick");
    // 20 % deadzone per axis.
    pad = {};
    pad.axes[SDL_GAMEPAD_AXIS_LEFTX] = 6000;
    pad.axes[SDL_GAMEPAD_AXIS_RIGHTX] = -6000;
    input = gamepad_input(settings, pad);
    check(input.stick.x == 0 && input.c_stick.x == 0, "A resting stick counted as moved");
    // Triggers past half way, shoulders, face buttons.
    pad = {};
    pad.axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] = 20000;
    pad.axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = 10000;
    check(gamepad_input(settings, pad).buttons == pad_button::l, "Trigger thresholds changed");
    pad = {};
    pad.buttons[SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER] = true;
    pad.buttons[SDL_GAMEPAD_BUTTON_SOUTH] = true;
    pad.buttons[SDL_GAMEPAD_BUTTON_EAST] = true;
    check(gamepad_input(settings, pad).buttons == (pad_button::z | pad_button::a | pad_button::b), "Face buttons / Z changed");
    // A button bound to a stick direction walks (rebinding in the F1 menu).
    Settings walk_dpad;
    walk_dpad.pad[std::size_t(PadKey::stick_up)][0] = {PadInput::Kind::button, SDL_GAMEPAD_BUTTON_DPAD_UP};
    walk_dpad.pad[std::size_t(PadKey::dpad_up)] = {};
    pad = {};
    pad.buttons[SDL_GAMEPAD_BUTTON_DPAD_UP] = true;
    input = gamepad_input(walk_dpad, pad);
    check(input.stick_directions == pad_direction::positive_y && input.buttons == 0, "A D-pad bound to the stick did not walk");
    // Keyboard and first controller together (player 1).
    auto keyboard = keys_down(settings, {SDL_SCANCODE_W});
    pad = {};
    pad.axes[SDL_GAMEPAD_AXIS_RIGHTY] = -32767;
    merge(keyboard, gamepad_input(settings, pad));
    state = state_of(keyboard);
    check(state.left_directions.held == pad_direction::positive_y && panel_up(state) && state.buttons.held == 0, "Keyboard + controller mixed channels");
}

Settings parsed(const char* text) { return Settings::parse(IniFile::parse(text)); }

SDL_Scancode key(const Settings& s, PadKey k, std::size_t slot = 0) { return s.keys[std::size_t(k)][slot].key; }

void mouse_input() {
    Settings settings;
    std::array<bool, SDL_SCANCODE_COUNT> keys{};
    auto input = [&](SDL_MouseButtonFlags buttons) { return keyboard_input(settings, keys.data(), buttons); };
    check(input(SDL_BUTTON_LMASK).buttons == pad_button::a && input(SDL_BUTTON_RMASK).buttons == pad_button::b, "Mouse defaults");
    check(!mouse_bound(settings, SDL_BUTTON_MIDDLE) && !mouse_bound(settings, 0), "Unbound buttons");
    keys[SDL_SCANCODE_W] = true;
    const auto combined = input(SDL_BUTTON_LMASK | SDL_BUTTON_RMASK);
    check(combined.buttons == (pad_button::a | pad_button::b) && combined.stick_directions == pad_direction::positive_y,
          "Walking and both buttons together");
    keys.fill(false);
    bind_key(settings, std::size_t(PadKey::y), 1, KeyBinding::button(SDL_BUTTON_RIGHT));
    check(input(SDL_BUTTON_RMASK).buttons == pad_button::y, "Mouse rebind failed to clear the old slot");
    bind_key(settings, std::size_t(PadKey::x), 2, KeyBinding::button(SDL_BUTTON_MIDDLE));
    bind_key(settings, std::size_t(PadKey::l), 1, KeyBinding::button(SDL_BUTTON_X1));
    bind_key(settings, std::size_t(PadKey::r), 1, KeyBinding::button(SDL_BUTTON_X2));
    check(input(SDL_BUTTON_MMASK | SDL_BUTTON_X1MASK | SDL_BUTTON_X2MASK).buttons == (pad_button::x | pad_button::l | pad_button::r),
          "Middle and side buttons");
    settings.store();
    check(Settings::parse(IniFile::parse(settings.ini().text())).keys == settings.keys, "Mouse bindings did not round-trip");
    settings = parsed("[keyboard]\na=Space\nb=Backspace, L\nx=J\n");
    check(keys_down(settings, {SDL_SCANCODE_SPACE}).buttons == pad_button::a && !mouse_bound(settings, SDL_BUTTON_LEFT) &&
              mouse_bound(settings, SDL_BUTTON_RIGHT), "Mouse migration took a custom key");
    settings.reset_keys();
    bind_key(settings, std::size_t(PadKey::b), 2, {});
    bind_key(settings, std::size_t(PadKey::x), 1, {});
    settings.store();
    check(Settings::parse(IniFile::parse(settings.ini().text())).keys == settings.keys, "Cleared mouse or Space binding came back");

    SDL_MouseButtonEvent click{};
    click.windowID = 1;
    click.button = SDL_BUTTON_LEFT;
    check(mouse_button(click, 2) == KeyBinding{}, "Other window's click");
    click.which = SDL_TOUCH_MOUSEID;
    check(mouse_button(click, 1) == KeyBinding{}, "Touch click reached the game");
    click.which = SDL_PEN_MOUSEID;
    check(mouse_button(click, 1) == KeyBinding{}, "Pen click reached the game");
    click.which = 1;
    MousePad mouse;
    mouse.button(mouse_button(click, 1), true);
    mouse.button(mouse_button(click, 1), false);
    PadSample pad{true};
    mouse.sample(pad, false);
    check(mouse.buttons() == SDL_BUTTON_LMASK, "Display refresh lost a short click");
    mouse.sample(pad, true);
    check(!mouse.buttons(), "Released click stayed down");
    SDL_MouseWheelEvent wheel{};
    wheel.windowID = 1;
    wheel.y = 1;
    check(!mouse.scroll(wheel, 1), "Closed panel took a scroll");
    mouse.panel(2, 2);
    check(!mouse.scroll(wheel, 1), "Status panel took a scroll");
    mouse.panel(2, 1);
    check(!mouse.scroll(wheel, 2), "Other window's scroll");
    wheel.y = 0.5f;
    mouse.scroll(wheel, 1);
    mouse.sample(pad, true);
    check(pad.right.y == 0.f, "Fractional turn took a whole step");
    mouse.scroll(wheel, 1);
    mouse.sample(pad, false);
    check(pad.right.y == 1.f, "Speculative turn missing");
    OriginalPads pads;
    const auto step = [&]() {
        OriginalPads::Samples samples{};
        samples[0].connected = true;
        mouse.sample(samples[0], true);
        check(samples[0].left == PadStick{} && !samples[0].buttons, "Wheel walked or pressed a button");
        pads.update(samples);
        return pads.states()[0];
    };
    check(panel_up(step()), "Two half-steps did not move up");
    wheel.y = 2;
    wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
    mouse.scroll(wheel, 1);
    check(!panel_down(step()) && panel_down(step()) && !panel_down(step()) && panel_down(step()), "Two flipped wheel ticks");
    mouse.scroll(wheel, 1);
    mouse.panel(2, 0);
    check(!panel_down(step()), "Old wheel input crossed from disk to tech");
    mouse.scroll(wheel, 1);
    mouse.panel(0, 0);
    check(!panel_down(step()), "Old wheel input crossed to another slot");
    mouse.scroll(wheel, 1);
    mouse.panel(-1, -1);
    check(!panel_down(step()), "Old wheel input survived closing");
    pad = {true};
    pad.buttons = pad_button::r;
    mouse.sample(pad, true);
    mouse.panel(0, 0);
    mouse.scroll(wheel, 1);
    mouse.sample(pad, true);
    check(pad.right.y < 0.f, "Holding the opener blocked browsing");
    pad.right.y = 0.f;
    pad.buttons = pad_button::l;
    mouse.sample(pad, true);
    check(pad.right.y == 0.f, "Pending scroll masked a panel switch");
}

void migration() {
    // The old default layout (one direction input per arrow: "W, Up"):
    // WASD walks, the arrows become the D-pad (the new default).
    const char* old_default = "[keyboard]\na=Return, Space, K\nb=Backspace, L\nx=J\ny=I\nstart=Escape, Tab\n"
                              "up=W, Up\ndown=S, Down\nleft=A, Left\nright=D, Right\nl=Q\nr=E\nz=Z\n\n"
                              "[gamepad]\na=a\nb=b\nx=x\ny=y\nstart=start\nup=dpup\ndown=dpdown\nleft=dpleft\nright=dpright\n"
                              "l=lefttrigger, leftshoulder\nr=righttrigger\nz=rightshoulder\n";
    auto s = parsed(old_default);
    const Settings fresh;
    check(s.keys == fresh.keys, "The old default keyboard layout did not become the new default");
    check(s.pad == fresh.pad, "The old default controller layout did not become the new default");
    // Saving writes the new names and drops the old ones.
    s.store();
    const auto text = s.ini().text();
    check(text.find("\nup=") == std::string::npos && text.find("\nleft=") == std::string::npos, "Old direction names were kept");
    check(text.find("stick_up=W\n") != std::string::npos && text.find("dpad_up=Up\n") != std::string::npos &&
              text.find("cstick_up=Keypad 8\n") != std::string::npos,
          "New keyboard names missing");
    check(text.find("dpad_up=dpup\n") != std::string::npos && text.find("stick_up=\n") != std::string::npos, "New gamepad names missing");
    check(text.find("a=Return, K, Mouse Left\n") != std::string::npos &&
              text.find("b=Backspace, L, Mouse Right\n") != std::string::npos && text.find("x=J, Space\n") != std::string::npos,
          "New button defaults missing");
    const auto again = Settings::parse(IniFile::parse(text));
    check(again.keys == s.keys && again.pad == s.pad, "A migrated file does not read back");

    // Walking on the arrows only (the repository's local/settings.ini): the
    // arrows keep walking, the D-pad keeps no key (the keypad C-stick still
    // moves the panel cursor), the other bindings stay.
    s = parsed("[keyboard]\na=A, K\nb=S\nx=W\ny=Q\nstart=Return\nup=Up\ndown=Down\nleft=Left\nright=Right\nl=1\nr=2\nz=3\n");
    check(key(s, PadKey::stick_up) == SDL_SCANCODE_UP && key(s, PadKey::stick_left) == SDL_SCANCODE_LEFT, "Arrow walking was lost");
    check(key(s, PadKey::dpad_up) == SDL_SCANCODE_UNKNOWN && key(s, PadKey::dpad_right) == SDL_SCANCODE_UNKNOWN,
          "The D-pad took the walking arrows");
    check(key(s, PadKey::cstick_up) == SDL_SCANCODE_KP_8, "The C-stick default was lost");
    check(key(s, PadKey::a) == SDL_SCANCODE_A && key(s, PadKey::x) == SDL_SCANCODE_W && key(s, PadKey::l) == SDL_SCANCODE_1,
          "Buttons changed in migration");
    auto pad = state_of(keys_down(s, {SDL_SCANCODE_UP}));
    check(pad.left_directions.held == pad_direction::positive_y && !panel_up(pad), "Arrow walking moved the panel cursor");

    // Custom walking keys plus arrows: the custom keys walk, the arrows are the D-pad.
    s = parsed("[keyboard]\nup=I, Up\ndown=K, Down\nleft=J, Left\nright=L, Right\na=Space\nb=B\nx=N\ny=M\n");
    check(key(s, PadKey::stick_up) == SDL_SCANCODE_I && key(s, PadKey::stick_up, 1) == SDL_SCANCODE_UNKNOWN, "Custom walking keys lost");
    check(key(s, PadKey::dpad_up) == SDL_SCANCODE_UP && key(s, PadKey::dpad_left) == SDL_SCANCODE_LEFT, "The arrows did not become the D-pad");
    check(key(s, PadKey::stick_left) == SDL_SCANCODE_J, "Custom left lost");

    // New names win over old ones; a file without bindings keeps the defaults.
    s = parsed("[keyboard]\nstick_up=T\nup=W, Up\n");
    check(key(s, PadKey::stick_up) == SDL_SCANCODE_T && key(s, PadKey::dpad_up) == SDL_SCANCODE_UP, "New names did not win");
    s = parsed("");
    check(s.keys == fresh.keys && s.pad == fresh.pad, "An empty file changed the defaults");
    // A default key the file uses elsewhere is dropped from the default.
    s = parsed("[keyboard]\nz=Keypad 8\n");
    check(key(s, PadKey::cstick_up) == SDL_SCANCODE_UNKNOWN && key(s, PadKey::z) == SDL_SCANCODE_KP_8, "A file's key stayed on a default too");
    // Controller: an old custom direction binding becomes the D-pad.
    s = parsed("[gamepad]\nup=y\n");
    check(s.pad[std::size_t(PadKey::dpad_up)][0] == PadInput{PadInput::Kind::button, SDL_GAMEPAD_BUTTON_NORTH}, "Old gamepad up lost");
    check(s.pad[std::size_t(PadKey::y)][0] == PadInput{}, "A default controller input stayed on two controls");
}
// The menus' size (settings.ini [window] ui_scale): auto follows the display
// only where asked (Android), a percent counts everywhere, written only once
// it is not auto; the AYN Thor's controller style likewise.
void menu_size() {
    check(ui_scale_factor(0, 2.30625f, false) == 1.0f, "Auto on the PC is 1x whatever the display");
    check(std::fabs(ui_scale_factor(0, 2.30625f, true) - 2.30625f) < 1e-6f, "Auto on Android is the display's scale (369 dpi: 2.31)");
    check(ui_scale_factor(0, 0.75f, true) == 1.0f && ui_scale_factor(0, 9.0f, true) == 4.0f, "Auto between 1x and 4x");
    check(ui_scale_factor(150, 2.3f, true) == 1.5f && ui_scale_factor(200, 1.0f, false) == 2.0f, "A set percent counts everywhere");
    Settings s = parsed("");
    check(s.ui_scale == 0 && s.thor_style == ThorStyle::automatic, "defaults: auto");
    s.store();
    check(!s.ini().get("window", "ui_scale") && !s.ini().get("gamepad", "thor_style"), "auto is not written into a file without it");
    s = parsed("[window]\nui_scale=175\n[gamepad]\nthor_style=xbox\n");
    check(s.ui_scale == 175 && s.thor_style == ThorStyle::xbox, "read back");
    s.ui_scale = 0;
    s.store();
    check(s.ini().get_or("window", "ui_scale", "") == "auto", "auto again once it was set");
    s = parsed("[window]\nui_scale=auto\n");
    check(s.ui_scale == 0, "auto read");
    s = parsed("[window]\nui_scale=40\n");
    check(s.ui_scale == 100, "a too small percent is 100");
}
// The second screen's panels (settings.ini [screen2]): auto, the Status tab
// and no overlay by default, none of them written into a file without them,
// and gone again (with the section) once they are their defaults again.
void second_screen() {
    Settings s = parsed("");
    check(s.screen2_mode == Screen2Mode::automatic && s.screen2_tab == Screen2Tab::status && !s.screen2_overlay, "[screen2] defaults");
    s.store();
    check(!s.ini().get("screen2", "mode") && !s.ini().get("screen2", "tab") && !s.ini().get("screen2", "overlay"),
          "[screen2] defaults are not written into a file without them");
    s = parsed("[screen2]\nmode=off\ntab=menu\noverlay=true\n");
    check(s.screen2_mode == Screen2Mode::off && s.screen2_tab == Screen2Tab::menu && s.screen2_overlay, "[screen2] read back");
    s.screen2_mode = Screen2Mode::automatic;
    s.screen2_tab = Screen2Tab::online;
    s.screen2_overlay = false;
    s.store();
    check(!s.ini().get("screen2", "mode") && s.ini().get_or("screen2", "tab", "") == "online" && !s.ini().get("screen2", "overlay"),
          "[screen2] a key back at its default goes, the others stay");
    s.screen2_tab = Screen2Tab::status;
    s.store();
    check(s.ini().text().find("[screen2]") == std::string::npos, "[screen2] the section goes with its last key");
    {
        Settings fresh = parsed("[window]\nwidth=1280\n");
        const std::string before = (fresh.store(), fresh.ini().text());
        fresh.screen2_mode = Screen2Mode::off;
        fresh.store();
        check(fresh.ini().get_or("screen2", "mode", "") == "off", "[screen2] off is written");
        fresh.screen2_mode = Screen2Mode::automatic;
        fresh.store();
        check(fresh.ini().text() == before, "[screen2] off and on again: the file as before");
    }
    s = parsed("[screen2]\nmode=sideways\ntab=map\n");
    check(s.screen2_mode == Screen2Mode::automatic && s.screen2_tab == Screen2Tab::status, "[screen2] unknown values stay the defaults");
    // CH4: the Chat tab.
    s = parsed("[screen2]\ntab=chat\n");
    check(s.screen2_tab == Screen2Tab::chat && std::string(screen2_tab_id(Screen2Tab::chat)) == "chat", "[screen2] tab=chat read");
    s.store();
    check(s.ini().get_or("screen2", "tab", "") == "chat", "[screen2] tab=chat written");
    // The Gestures tab.
    s = parsed("[screen2]\ntab=gestures\n");
    check(s.screen2_tab == Screen2Tab::gestures && std::string(screen2_tab_id(Screen2Tab::gestures)) == "gestures", "[screen2] tab=gestures read");
    s.store();
    check(s.ini().get_or("screen2", "tab", "") == "gestures", "[screen2] tab=gestures written");
}
std::string text_of(const char* name) { return name ? name : ""; }
// The gesture wheel's button and key against the game's controls: which one
// has it wins, but the controls without a use while the Digimon stands (D-pad
// up and down, the C-stick) do not count. With the default bindings (D-pad up
// is bound to "D-pad up") nothing clashes, else the wheel would never open.
void gesture_clashes() {
    const Settings fresh;
    check(fresh.gesture_key == SDL_SCANCODE_B && fresh.gesture_pad == GesturePad::dpad_up, "gestures: B and D-pad up by default");
    check(fresh.pad[std::size_t(PadKey::dpad_up)][0] == gesture_pad_input(fresh.gesture_pad), "D-pad up is bound to the game's D-pad up");
    check(!gesture_pad_clash(fresh) && !gesture_key_clash(fresh), "gestures: no clash with the default bindings (the wheel opens)");
    for (const GesturePad pad : {GesturePad::off, GesturePad::dpad_up, GesturePad::left_stick, GesturePad::right_stick, GesturePad::back}) {
        Settings s;
        s.gesture_pad = pad;
        check(!gesture_pad_clash(s), std::string("gestures: every button is free by default: " + std::string(gesture_pad_id(pad))).c_str());
    }
    check(gesture_pad_input(GesturePad::off) == PadInput{}, "gestures: off has no button");
    check(gesture_pad_input(GesturePad::left_stick) == PadInput{PadInput::Kind::button, SDL_GAMEPAD_BUTTON_LEFT_STICK} &&
              gesture_pad_input(GesturePad::right_stick) == PadInput{PadInput::Kind::button, SDL_GAMEPAD_BUTTON_RIGHT_STICK} &&
              gesture_pad_input(GesturePad::back) == PadInput{PadInput::Kind::button, SDL_GAMEPAD_BUTTON_BACK},
          "gestures: the buttons");
    for (std::size_t i = 0; i < kPadKeyCount; ++i) {
        const auto control = PadKey(i);
        const bool shared = control == PadKey::dpad_up || control == PadKey::dpad_down || pad_key_group(control) == PadGroup::c_stick;
        const std::string expected = shared ? "" : pad_key_name(control);
        // The button on that control alone, in any of its slots.
        Settings s;
        s.gesture_pad = GesturePad::left_stick;
        s.pad[i][2] = gesture_pad_input(GesturePad::left_stick);
        check(text_of(gesture_pad_clash(s)) == expected, ("gestures: the wheel's button is also " + std::string(pad_key_name(control))).c_str());
        s.gesture_pad = GesturePad::off;
        check(!gesture_pad_clash(s), "gestures: no button, no clash");
        // ... and the key.
        s = Settings();
        s.keys[i][2] = SDL_SCANCODE_B;
        check(text_of(gesture_key_clash(s)) == expected, ("gestures: the wheel's key is also " + std::string(pad_key_name(control))).c_str());
        s.gesture_key = SDL_SCANCODE_UNKNOWN;
        check(!gesture_key_clash(s), "gestures: no key, no clash");
    }
    // D-pad up bound to something else is a clash.
    Settings s;
    s.pad[std::size_t(PadKey::stick_up)][0] = {PadInput::Kind::button, SDL_GAMEPAD_BUTTON_DPAD_UP};
    check(text_of(gesture_pad_clash(s)) == "Stick up", "gestures: a D-pad that walks keeps its button");
    // The keys' own names, and the chat's key.
    s.gesture_key = SDL_SCANCODE_J;
    check(text_of(gesture_key_clash(s)) == "X", "gestures: J is X");
    s.gesture_key = SDL_SCANCODE_UP;
    check(!gesture_key_clash(s), "gestures: the up arrow only moves cursors");
    s.gesture_key = SDL_SCANCODE_LEFT;
    check(text_of(gesture_key_clash(s)) == "D-pad left", "gestures: the left arrow changes the weapon");
    s.gesture_key = SDL_SCANCODE_KP_8;
    check(!gesture_key_clash(s), "gestures: the keypad's 8 only moves a cursor");
    // Any other key by the same rule (a place's own key).
    check(text_of(gesture_key_clash(s, SDL_SCANCODE_J)) == "X" && text_of(gesture_key_clash(s, s.chat_key)) == "Chat key" &&
              !gesture_key_clash(s, SDL_SCANCODE_G) && !gesture_key_clash(s, SDL_SCANCODE_UNKNOWN),
          "gestures: a direct key's clash");
    s.gesture_key = s.chat_key;
    check(text_of(gesture_key_clash(s)) == "Chat key", "gestures: the chat's key");
    // (Two keys that are off are not the same key.)
    s.chat_key = s.gesture_key = SDL_SCANCODE_UNKNOWN;
    check(!gesture_key_clash(s), "gestures: no key is no chat key");
}
// settings.ini [gestures]: nothing in a file without it, a change written and
// read back, off values, places this version does not know.
void gestures_section() {
    const auto has_section = [](const Settings& s) { return s.ini().text().find("[gestures]") != std::string::npos; };
    const std::array<int, 8> places{1, 2, 3, 4, 5, 6, 7, 8};
    Settings s = parsed("[window]\nwidth=1280\n");
    check(s.gesture_key == SDL_SCANCODE_B && s.gesture_pad == GesturePad::dpad_up && s.gesture_show_others && s.gesture_wheel == places &&
              s.gesture_keys == std::array<SDL_Scancode, 8>{} && !s.gesture_hint_seen,
          "[gestures] defaults");
    s.store();
    check(!has_section(s), "[gestures] the defaults are not written into a file without it");
    {
        // A file as an older version wrote it stays byte for byte.
        const std::string before = s.ini().text();
        Settings old = parsed(before.c_str());
        old.store();
        check(old.ini().text() == before, "[gestures] an old file stays as it was");
    }
    // Everything changed, there and back.
    s.gesture_key = SDL_SCANCODE_G;
    s.gesture_pad = GesturePad::right_stick;
    s.gesture_show_others = false;
    s.gesture_wheel = {8, 7, 6, 5, 4, 3, 2, 12};
    s.gesture_keys[0] = SDL_SCANCODE_F6;
    s.gesture_keys[7] = SDL_SCANCODE_KP_5;
    s.gesture_hint_seen = true;
    s.store();
    check(s.ini().get_or("gestures", "key", "") == "G" && s.ini().get_or("gestures", "pad", "") == "right_stick" &&
              s.ini().get_or("gestures", "show_others", "") == "false" && s.ini().get_or("gestures", "wheel", "") == "8,7,6,5,4,3,2,12" &&
              s.ini().get_or("gestures", "key1", "") == "F6" && s.ini().get_or("gestures", "key8", "") == "Keypad 5" &&
              s.ini().get_or("gestures", "hint_seen", "") == "true",
          "[gestures] changes are written");
    check(!s.ini().get("gestures", "key2") && !s.ini().get("gestures", "key7"), "[gestures] the direct keys without one are not");
    const Settings back = parsed(s.ini().text().c_str());
    check(back.gesture_key == s.gesture_key && back.gesture_pad == s.gesture_pad && !back.gesture_show_others && back.gesture_wheel == s.gesture_wheel &&
              back.gesture_keys == s.gesture_keys && back.gesture_hint_seen,
          "[gestures] read back");
    // One change alone writes one line.
    s = parsed("");
    s.gesture_hint_seen = true;
    s.store();
    check(has_section(s) && s.ini().get("gestures", "hint_seen") && !s.ini().get("gestures", "key") && !s.ini().get("gestures", "pad") &&
              !s.ini().get("gestures", "show_others") && !s.ini().get("gestures", "wheel"),
          "[gestures] only what is not the default");
    s.gesture_hint_seen = false;
    s.store();
    check(!has_section(s), "[gestures] a hint not seen is no line, and no section");
    // Off: an empty value. Once written the keys stay, also back at the default.
    s = parsed("[gestures]\nkey=\npad=\n");
    check(s.gesture_key == SDL_SCANCODE_UNKNOWN && s.gesture_pad == GesturePad::off, "[gestures] an empty key and pad are off");
    s.store();
    check(s.ini().get("gestures", "key") && s.ini().get_or("gestures", "key", "x").empty() && s.ini().get("gestures", "pad") &&
              s.ini().get_or("gestures", "pad", "x").empty(),
          "[gestures] off stays off");
    s.gesture_key = SDL_SCANCODE_B;
    s.gesture_pad = GesturePad::dpad_up;
    s.store();
    check(s.ini().get_or("gestures", "key", "") == "B" && s.ini().get_or("gestures", "pad", "") == "dpad_up", "[gestures] on again");
    s = parsed("");
    s.gesture_key = SDL_SCANCODE_UNKNOWN;
    s.gesture_pad = GesturePad::off;
    s.store();
    const Settings off = parsed(s.ini().text().c_str());
    check(off.gesture_key == SDL_SCANCODE_UNKNOWN && off.gesture_pad == GesturePad::off, "[gestures] off is written and read back");
    // Names nobody knows keep the defaults; letter case does not matter.
    s = parsed("[gestures]\nkey=Nonsense\npad=elbow\nshow_others=maybe\nkey3=Nonsense\n");
    check(s.gesture_key == SDL_SCANCODE_B && s.gesture_pad == GesturePad::dpad_up && s.gesture_show_others && s.gesture_keys[2] == SDL_SCANCODE_UNKNOWN,
          "[gestures] unknown values keep the defaults");
    check(parsed("[gestures]\npad=Left_Stick\n").gesture_pad == GesturePad::left_stick, "[gestures] pad in any letter case");
    for (const GesturePad pad : {GesturePad::off, GesturePad::dpad_up, GesturePad::left_stick, GesturePad::right_stick, GesturePad::back})
        check(parsed((std::string("[gestures]\npad=") + gesture_pad_id(pad) + "\n").c_str()).gesture_pad == pad, "[gestures] every pad name reads back");
    // The places: an unknown id stays in the file, a missing or broken entry
    // is that place's default.
    s = parsed("[gestures]\nwheel=1,2,200,0,5,9999,7,8\n");
    check(s.gesture_wheel == std::array<int, 8>{1, 2, 200, 0, 5, 9999, 7, 8}, "[gestures] unknown ids are kept as they are");
    s.store();
    check(s.ini().get_or("gestures", "wheel", "") == "1,2,200,0,5,9999,7,8", "[gestures] ... also in the file");
    check(parsed("[gestures]\nwheel= 3 , x ,,-1, 9b, 10\n").gesture_wheel == std::array<int, 8>{3, 2, 3, 4, 5, 10, 7, 8},
          "[gestures] broken and missing places are the defaults");
    check(parsed("[gestures]\nwheel=\n").gesture_wheel == places && parsed("[gestures]\nwheel=8,7,6,5,4,3,2,1,12,11\n").gesture_wheel == std::array<int, 8>{8, 7, 6, 5, 4, 3, 2, 1},
          "[gestures] an empty and a too long list");
}
// CH4: [chat] phrase1..16 (empty: the defaults, not written) and box=auto.
void chat_phrases() {
    Settings s = parsed("");
    bool empty = true;
    for (const auto& p : s.chat_phrases) empty = empty && p.empty();
    check(empty, "[chat] no phrase configured by default");
    s.store();
    check(!s.ini().get("chat", "phrase1") && !s.ini().get("chat", "phrase16"), "[chat] empty phrases are not written");
    s = parsed("[chat]\nphrase3=Over here!\nphrase16=See you\nbox=auto\n");
    check(s.chat_phrases[2] == "Over here!" && s.chat_phrases[15] == "See you" && s.chat_phrases[0].empty() && s.chat_box == "auto",
          "[chat] phrase3, phrase16 and box=auto read");
    s.chat_phrases[2].clear();
    s.store();
    check(s.ini().get_or("chat", "phrase3", "x").empty() && s.ini().get_or("chat", "phrase16", "") == "See you",
          "[chat] a cleared phrase stays as an empty key (its default again), the others stay");
    s = parsed("[chat]\nbox=loud\n");
    check(s.chat_box == "on", "[chat] an unknown box is on");
}
// The pause while another window has the focus ([menu] pause_unfocused, the
// owner's decision of 14.11.2026): on by default on Android, off on the PC,
// switchable on both; not written while it is this platform's default.
void focus_pause() {
    check(pause_unfocused_default(true) && !pause_unfocused_default(false), "pause_unfocused: on by default on Android, off on the PC");
#ifdef __ANDROID__
    check(kPauseUnfocusedDefault, "this platform (Android): on by default");
#else
    check(!kPauseUnfocusedDefault, "this platform (the PC): off by default");
#endif
    Settings s = parsed("[window]\nwidth=1280\n");
    check(s.pause_unfocused == kPauseUnfocusedDefault, "pause_unfocused: a file without it has the default");
    const std::string before = (s.store(), s.ini().text());
    check(!s.ini().get("menu", "pause_unfocused"), "pause_unfocused: the default is not written into a file without it");
    s.pause_unfocused = !kPauseUnfocusedDefault;
    s.store();
    check(s.ini().get_or("menu", "pause_unfocused", "") == (kPauseUnfocusedDefault ? "false" : "true"), "pause_unfocused: a change is written");
    s.pause_unfocused = kPauseUnfocusedDefault;
    s.store();
    check(s.ini().get_or("menu", "pause_unfocused", "") == (kPauseUnfocusedDefault ? "true" : "false"),
          "pause_unfocused: once written it stays (back at the default)");
    check(s.ini().text() != before, "pause_unfocused: the key stays in the file");
    check(parsed("[menu]\npause_unfocused=true\n").pause_unfocused && !parsed("[menu]\npause_unfocused=false\n").pause_unfocused,
          "pause_unfocused: read back on every platform");
}

// settings.ini [lan] (the LAN page's form, lan_page.hpp): nothing written
// until used, then the port and the address read back; values out of range
// keep the defaults.
void lan_section() {
    Settings s = parsed("[window]\nwidth=1280\n");
    check(s.lan_port == 52040 && s.lan_address.empty(), "[lan]: the defaults (--host's port, no address)");
    s.store();
    check(!s.ini().get("lan", "port") && !s.ini().get("lan", "address"), "[lan]: nothing written before the page is used");
    s.lan_port = 61046;
    s.lan_address = "192.168.1.20:52041";
    s.store();
    const auto back = Settings::parse(IniFile::parse(s.ini().text()));
    check(back.lan_port == 61046 && back.lan_address == "192.168.1.20:52041", "[lan]: the port and the address read back");
    s.lan_port = 52040;
    s.lan_address.clear();
    s.store();
    check(s.ini().get_or("lan", "port", "") == "52040" && s.ini().get("lan", "address") && s.ini().get_or("lan", "address", "x").empty(),
          "[lan]: once written the keys stay (back at the defaults)");
    const auto again = Settings::parse(IniFile::parse(s.ini().text()));
    check(again.lan_port == 52040 && again.lan_address.empty(), "[lan]: the defaults read back");
    for (const char* bad : {"80", "1023", "65536", "-5", "x"})
        check(parsed((std::string("[lan]\nport=") + bad + "\n").c_str()).lan_port == 52040, (std::string("[lan]: a port out of range keeps 52040: ") + bad).c_str());
    check(parsed(("[lan]\naddress=" + std::string(256, '1') + "\n").c_str()).lan_address.empty(), "[lan]: an address over 255 characters is not read");
}

// The offer after trouble with the graphics driver: six settings, no other.
void safer_graphics() {
    auto s = parsed("[window]\nfullscreen=1\nvsync=0\nfps_limit=0\nmsaa=8\nsmooth_motion=1\n"
                    "[graphics]\ntexture_quality=ultra\ntexture_filter=anisotropic16\nshadow_quality=ultra\nsharpening=high\ntexture_memory=2048\n");
    s.store();
    const auto before = IniFile::parse(s.ini().text());
    use_safer_graphics(s);
    check(!s.fullscreen && s.vsync && s.fps_limit == 60 && s.msaa == 0 && !s.smooth_motion, "safer graphics: a window, vsync, 60, no MSAA, no smooth motion");
    check(is_original_graphics(s.graphics) && s.graphics.texture_memory_mb == 2048, "safer graphics: the Original preset, the memory as it was");
    s.store();
    const auto again = Settings::parse(IniFile::parse(s.ini().text()));
    check(!again.fullscreen && again.vsync && again.fps_limit == 60 && again.msaa == 0 && !again.smooth_motion && is_original_graphics(again.graphics),
          "safer graphics: they read back");
    // The rest of the file line for line.
    std::istringstream was(before.text()), is(s.ini().text());
    std::string a, b;
    int different = 0;
    while (std::getline(was, a) && std::getline(is, b)) different += a != b;
    check(different == 9, "safer graphics: only their own lines change");
}
} // namespace

int main() {
    try {
        safer_graphics();
        auto hud = parsed("[hud]\noverhead_labels=off\n");
        check(hud.enemy_health, "Enemy health defaults on even without name tags");
        hud.enemy_health = false;
        hud.store();
        check(!Settings::parse(IniFile::parse(hud.ini().text())).enemy_health, "Enemy health off survives a restart");
        auto layout = parsed("[hud_follow_dual]\nstatus_x=95\nstatus_y=100\nmap_size=115\nchat_opacity=30\n"
                             "[hud_original]\nstatus_x=-1\nstatus_y=110\nstatus_size=9999\nstatus_opacity=-4\n"
                             "[hud]\nown_effects=17\nteam_effects=49\nreduce_flashes=true\nattack_warnings=true\n");
        check(layout.hud_layout(false).status == HudPlacement{-5, 100, 160, 25}, "hand-edited HUD percentages are bounded");
        check(layout.hud_layout(true) == HudLayout{}, "the lower display has its own layout");
        layout.camera.view = CameraView::follow;
        check(layout.hud_layout(false) == HudLayout{} && layout.hud_layout(true).status.x == 95 &&
                  layout.hud_layout(true).map.size == 115 && layout.hud_layout(true).chat.opacity == 30, "the camera selects a separate layout");
        check(layout.visibility == Visibility{25, 50, true, true}, "visibility options and legal effect levels");
        layout.store();
        const auto reopened = Settings::parse(IniFile::parse(layout.ini().text()));
        check(layout.layouts == reopened.layouts && reopened.visibility == layout.visibility, "all HUD profiles survive a restart");
        layout.layouts[3] = {};
        layout.store();
        check(!layout.ini().get("hud_follow_dual", "status_x"), "layout reset removes stored values");
        keyboard_defaults();
        touch_controls();
        mouse_input();
        controller_defaults();
        migration();
        menu_size();
        second_screen();
        gesture_clashes();
        gestures_section();
        chat_phrases();
        focus_pause();
        lan_section();
    } catch (const std::exception& error) {
        std::cerr << "controls tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "controls tests passed (" << checks << " checks)\n";
    return 0;
}
