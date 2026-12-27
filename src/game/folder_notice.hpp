#pragma once

// The full-folder notice (docs/PLAYER_GUIDE.md, "The START menu: loadout and
// discards"): the original refuses a pickup without a word when the Device
// Folder holds 36 devices or the Disk Folder 9 of that disk, and the A press
// becomes an attack. The engine reports the refusal as an observe-only port
// event (PortEvent::Kind::pickup_refused, from pick_item); the host turns it
// into a toast on the screen of the machine that player plays on, at most
// once per kQuietSeconds per player, naming the way to the START menu's
// Break. Port UI: English, drawn by ImGui in the host font ({START} is the
// controller's picture, button_prompts.hpp). Nothing here touches the
// engine, and a replay reports no events (Engine::set_port_events).
#include "dw4/engine/port_events.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>

namespace dw4::game {

struct FolderNotice {
    std::string title, text;
};

class FolderNotices {
public:
    static constexpr double kQuietSeconds = 30.0;

    // One event of a step. `local`: its slot plays on this machine (offline
    // every player, LAN and online only the own slot); `named`: more than one
    // player plays on this machine, so the title names the player; `now`:
    // seconds of a steady clock. A notice for a refused pickup of a local
    // player whose last notice is at least kQuietSeconds old, else none.
    std::optional<FolderNotice> observe(const engine::PortEvent& event, bool local, bool named, double now) {
        if (!local || event.slot < 0 || event.slot > 3) return std::nullopt;
        using Kind = engine::PortEvent::Kind;
        const auto who = named ? "Player " + std::to_string(event.slot + 1) + ": " : std::string{};
        if (event.kind == Kind::gear_restored)
            return FolderNotice{who + "Equipment restored", event.value ? "Missing or unusable pieces: " + std::to_string(event.value)
                                                                          : "All saved pieces equipped."};
        if (event.kind == Kind::pickup_banked)
            return FolderNotice{who + "Bag full", (event.text.empty() ? "Item" : event.text) + " sent to bank (" + std::to_string(event.value) + " of 96)"};
        if (event.kind == Kind::bits_stowed)
            return FolderNotice{who + "Bank", std::to_string(event.value) + " Bits are safe in the bank."};
        if (event.kind != Kind::pickup_refused) return std::nullopt;
        auto& last = last_[std::size_t(event.slot)];
        if (last && now - *last < kQuietSeconds) return std::nullopt;
        last = now;
        FolderNotice notice = event.value == 0 ? FolderNotice{"Disk Folder: 9 of this disk", "{START} > Folder > Disk Folder > the disk > Break"}
                                               : FolderNotice{"Device Folder is full", "{START} > Folder > Device Folder > an item > Break"};
        if (named) notice.title = "Player " + std::to_string(event.slot + 1) + ": " + notice.title;
        return notice;
    }

private:
    std::array<std::optional<double>, 4> last_{};
};

} // namespace dw4::game
