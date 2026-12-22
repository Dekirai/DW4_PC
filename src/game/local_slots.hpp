#pragma once

// Which GameSystem slots play on this machine: offline every player (couch
// co-op), on LAN and online the own slot alone. The full-folder notice, the
// charge bar and the weapon window show only those; what the others do is
// never drawn, though this machine simulates it.
#include <algorithm>
#include <array>
#include <cstdint>

namespace dw4::game {

struct LocalSlots {
    enum class Mode : std::uint8_t { offline, lan, online };
    Mode mode = Mode::offline;
    int own = 0; // LAN and online: this machine's slot
    bool operator()(int slot) const { return slot >= 0 && slot < 4 && (mode == Mode::offline || slot == own); }
    bool online() const { return mode == Mode::online; }
    bool lan() const { return mode == Mode::lan; }
};

// `own_slot` as the story loop knows it (it may be -1 before a session gave one).
inline LocalSlots local_slots(bool online, bool lan, int own_slot) {
    return {online ? LocalSlots::Mode::online : lan ? LocalSlots::Mode::lan : LocalSlots::Mode::offline, std::clamp(own_slot, 0, 3)};
}

} // namespace dw4::game
