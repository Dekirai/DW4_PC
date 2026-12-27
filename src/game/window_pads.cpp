#include "window_pads.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

namespace dw4::game {

HostPadInput WindowPads::apply(std::size_t controller, const Settings& bindings, GamepadState layout) {
    if (controller >= open.size()) return gamepad_input(bindings, layout);
    auto& held = held_[controller];
    const bool window = open[controller];
    constexpr auto a = pad_button::a, b = pad_button::b;
    const auto faces = (layout.buttons[SDL_GAMEPAD_BUTTON_SOUTH] ? a : 0u) |
                       (layout.buttons[SDL_GAMEPAD_BUTTON_EAST] ? b : 0u);
    // A press that straddles the change belongs to its old context until
    // release. Do this before bindings, or Back bound to Guard would guard.
    if (held.window != window) {
        held.blocked |= held.faces;
        held.blocked_mapped |= held.mapped;
    }
    held.window = window;
    held.faces = faces;
    held.blocked &= faces;
    if (window || (held.blocked & a)) layout.buttons[SDL_GAMEPAD_BUTTON_SOUTH] = false;
    if (window || (held.blocked & b)) layout.buttons[SDL_GAMEPAD_BUTTON_EAST] = false;
    auto input = gamepad_input(bindings, layout);
    held.mapped = input.buttons & (a | b);
    held.blocked_mapped &= held.mapped;
    if (window) input.buttons = (input.buttons & ~(a | b)) | (faces & ~held.blocked);
    else input.buttons &= ~held.blocked_mapped;
    return input;
}

bool game_window_open(const engine::Engine& engine, int slot) {
    if (slot < 0 || slot > 3) return false;
    // The title reads pad 1 itself, without a SELECTCTRL cursor.
    if (slot == 0)
        if (const auto* title = engine.get<engine::Title2Manager>(); title && title->state() == 4) return true;
    if (const auto* windows = engine.get<engine::SubWindowManager>())
        if (windows->own_window_open(slot) || windows->shared_window_player() == slot) return true;
    if (const auto* selects = engine.get<engine::SelectCtrlManager>())
        for (const auto& menu : selects->open_selects())
            if (menu.taking_input && engine.pad_reader_slot(menu.index, menu.trigger) == slot) return true;
    return false;
}

} // namespace dw4::game
