#pragma once

// "Menu buttons: the controller's own, in the game's windows too" (0.4.0,
// MenuButtons::everywhere): while a player has a window of the game open, the
// controller's own confirm and back buttons are his A and B, whatever the
// bindings. Host input only: every machine sees the pad that comes out.
#include "pad_host.hpp"

#include <array>
#include <cstddef>

namespace dw4::engine {
class Engine;
}

namespace dw4::game {

class WindowPads {
public:
    // Whether the player of each controller has a window open (the host, once a pass).
    std::array<bool, 4> open{};
    // A controller's input for the game: `in` through the bindings, `own` the
    // controller's own buttons (menu_keys).
    HostPadInput apply(std::size_t controller, const HostPadInput& in, const MenuKeys& own);
};

// A window of the game that takes A and B is open for the player in `slot`.
bool game_window_open(const engine::Engine& engine, int slot);

} // namespace dw4::game
