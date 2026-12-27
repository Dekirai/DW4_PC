#include "window_pads.hpp"

namespace dw4::game {

// (Empty until the picture's and pad's lane: the own confirm and back buttons as A and B.)
HostPadInput WindowPads::apply(std::size_t, const HostPadInput& in, const MenuKeys&) { return in; }

// (Empty with it.)
bool game_window_open(const engine::Engine&, int) { return false; }

} // namespace dw4::game
