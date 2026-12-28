#pragma once

// What one confirmed step leaves for the host (stage D4, docs/ROLLBACK_E.md): the achievements, the card events, the
// notices, the pad log and the traces take it. Only a tick that ran with its sealed pads has one (offline: every step).
// A guessed step has none: its port events lie in the state and go with the restore.
#include "dw4/engine/port_events.hpp"
#include "dw4/pad.hpp"
#include "engine_home.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <stdexcept>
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

// The single path from a live step to the outside world. Fail before even
// the first callback: it may send a gesture, change the room story or save
// a character. The session finishes the tick before we take its events, so
// its final changes belong to that same tick. A disabled event sink still
// has a pad log, sound and a frame.
template <class Finish, class Publish>
void confirmed_outputs(const EngineHome& home, std::uint64_t frame, std::optional<std::uint32_t> tick, double now,
                       const std::array<PadSample, 4>& pads, Finish&& finish, Publish&& publish) {
    if (!home.confirmed()) throw std::logic_error("attempted to publish a predicted step");
    StepOutputs out{frame, tick, now, pads, {}, false};
    finish(out);
    auto& engine = home.engine();
    if (engine.port_events_enabled()) out.events = engine.take_port_events();
    publish(out);
}

} // namespace dw4::game
