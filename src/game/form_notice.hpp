#pragma once

// "Kuzuhamon Maid Mode is yours": told once when a character of this machine
// has her for the first time, offline and on LAN (PortEvent
// extra_form_unlocked): a save that finished the story on Normal before she
// was there, at its load, or the running game after the end of that story.
// Both come where nobody can read a toast (the character select, the staff
// roll), so it waits until the player has control. Once she is in the save the
// event does not come again; a character loaded twice without a save between
// is told once a session. Who was called at the title can go back out again,
// and another character takes the slot: then nothing is told. Port UI
// (English), it only reads the engine's events.
#include "dw4/engine/extra_forms.hpp"
#include "dw4/engine/port_events.hpp"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace dw4::game {

class FormNotices {
public:
    static constexpr int kSeconds = 12; // how long it stands
    static constexpr const char* kTitle = "New Digimon";

    void observe(const engine::PortEvent& event, bool local) {
        if (event.kind != engine::PortEvent::Kind::extra_form_unlocked || !local) return;
        waiting_.push_back({event.slot, std::uint32_t(event.value)});
    }
    // `ready`: a stage, no window, talk or scene. `several`: more than one
    // player at this machine, so the notice says whose. `has_form`: the slot
    // is joined, plays the character with this UNIQUE and has the form.
    std::vector<std::string> take(bool ready, bool several, const std::function<bool(int slot, std::uint32_t unique)>& has_form) {
        std::vector<std::string> out;
        if (!ready) return out;
        for (const auto& [slot, unique] : waiting_)
            if (has_form(slot, unique) && told_.insert(unique).second)
                out.push_back((several ? "Player " + std::to_string(slot + 1) + " has finished the story on Normal: " : std::string("You have finished the story on Normal: ")) +
                              std::string(engine::extra_forms::name) + " waits at the Digi-Lab, under Digivolve on the last page.");
        waiting_.clear();
        return out;
    }

private:
    struct Waiting {
        int slot;
        std::uint32_t unique;
    };
    std::set<std::uint32_t> told_; // UNIQUEs
    std::vector<Waiting> waiting_;
};

} // namespace dw4::game
