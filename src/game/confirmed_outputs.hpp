#pragma once

// What one confirmed step leaves for the host (stage D4, docs/ROLLBACK_E.md): the achievements, the card events, the
// notices, the pad log and the traces take it. Only a tick that ran with its sealed pads has one (offline: every step).
// A guessed step has none: its port events lie in the state and go with the restore.
#include "dw4/engine/port_events.hpp"
#include "dw4/pad.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace dw4::game {

struct StepOutputs {
    std::uint64_t frame{};              // the host's frame count with this step
    std::optional<std::uint32_t> tick;  // online: the sealed or solo tick that ran
    double now{};                       // steady seconds of the pass: one value for all its ticks
    std::array<PadSample, 4> pads{};    // as the step ran with them
    std::vector<engine::PortEvent> events; // Engine::take_port_events, taken once
    bool loaded{};                      // the step loaded a stage: the pad log starts again
};

} // namespace dw4::game
