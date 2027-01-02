#pragma once

#include "hud_weapon_window.hpp"
#include "dw4/pad.hpp"

namespace dw4::game {

// Draw a particular weapon from the same stable row the quick-switch HUD
// shows. The hand is always socket zero. Socket one becomes the hand with
// Right and socket two with Left. A gap does not need an extra press.
inline std::uint32_t vr_holster_button(const std::array<WeaponCell, 3>& cells, std::span<const int> sockets,
                                       int index) {
    if (index < 0 || index >= 3 || sockets.size() != 3) return 0;
    const auto& cell = cells[std::size_t(index)];
    if (!cell.usable || cell.device < 0 || cell.device == sockets[0]) return 0;
    if (cell.device == sockets[1]) return pad_button::right;
    if (cell.device == sockets[2]) return pad_button::left;
    return 0;
}

inline std::uint32_t vr_holster_button(const engine::Engine& game, int slot, int index) {
    const auto* system = game.get<engine::GameSystem>();
    if (!system || slot < 0 || slot >= 4) return 0;
    const auto& player = system->players[std::size_t(slot)];
    return vr_holster_button(weapon_cells(game, slot), player.power_socket, index);
}

} // namespace dw4::game
