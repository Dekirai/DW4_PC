#pragma once

#include "dw4/engine/managers.hpp"

#include <algorithm>

namespace dw4::engine::trip_bank {

// Keep one claim on the amount actually deposited. It is part of the trip,
// never part of a card save. A manual withdrawal reduces this claim.
inline void depart(Engine& engine, GameSystem::PlayerSlot& p, int slot) {
    p.stow_if_redirected = false;
    if (!p.joined || p.stowed_bits || p.bits <= 0 || p.bank_bits < 0 || p.bank_bits >= 9999999) return;
    const int amount = std::min(p.bits, 9999999 - p.bank_bits);
    p.bits -= amount;
    p.bank_bits += amount;
    p.stowed_bits = amount;
    engine.port_event({PortEvent::Kind::bits_stowed, slot, amount, 0, {}});
}

inline void home(GameSystem::PlayerSlot& p) {
    p.stow_if_redirected = false;
    if (!p.stowed_bits) return;
    const int amount = p.bits >= 0 ? std::max(0, std::min({p.stowed_bits, p.bank_bits, 9999999 - p.bits})) : 0;
    p.bits += amount;
    p.bank_bits -= amount;
    p.stowed_bits = 0;
}

} // namespace dw4::engine::trip_bank
