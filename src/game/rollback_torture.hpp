#pragma once

// The torture mode (docs/ROLLBACK_D1.md, docs/SEAMLESS.md "Tests"): an online
// game that keeps mispredicting on purpose. DW4_ROLLBACK_TORTURE=
// SEED[:EVERY[:DEPTH]] (a DW4_ROLLBACK build with the switch on): after every
// EVERY-th (default 7) online frame, in a state-safe tick or while a stage
// goes and the next one loads, the state is committed, 1..DEPTH (default 8, at
// most 20) steps run with made-up pads (sticks, buttons, the menus), pictures
// drawn between them now and then, and the commit is restored. The game then
// goes on as if nothing had happened, which the other members' desync check
// proves from outside; inside, the net fingerprint and every page must be what
// they were.
//
// Never: sound output, port events to the host, a message to the server or a
// write to a memory card (the trial ends as soon as a card request runs, long
// before the write). The made-up pads come from the seed and the frame alone,
// never from fight::generator().

#include "engine_home.hpp"

#include "dw4/pad.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace dw4::game {

struct TortureOptions {
    std::uint64_t seed = 0;
    std::uint32_t every = 7;
    std::uint32_t depth = 8;
    // nullopt: not a valid setting.
    static std::optional<TortureOptions> parse(std::string_view text);
};

struct TortureCounts {
    std::uint64_t trials = 0, steps = 0, pictures = 0;
    std::uint64_t over_loads = 0; // trials that ended a stage, loaded one or ran while one loaded
    std::uint64_t skipped = 0;    // due, but the tick was neither state-safe nor a load's (or a card request ran)
    std::uint64_t cut_short = 0;  // a step asked for the memory card: restored at once
    std::uint64_t mismatches = 0; // the net fingerprint or a page differed after the restore
};

#if defined(DW4_ROLLBACK)

class RollbackTorture {
public:
    explicit RollbackTorture(const TortureOptions& options);
    ~RollbackTorture();
    // From DW4_ROLLBACK_TORTURE; null when it is unset, not valid (a line on
    // stderr) or the home has no arena.
    static std::unique_ptr<RollbackTorture> from_environment(const EngineHome& home);

    // After a confirmed online step and everything the host did with it, before
    // the next one. Leaves the engine committed and confirmed. False: a
    // mismatch (reported on stderr; the state after the restore stays in use).
    bool after_step(EngineHome& home);
    const TortureCounts& counts() const;
    std::string summary() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

#else

class RollbackTorture {
public:
    static std::unique_ptr<RollbackTorture> from_environment(const EngineHome&) { return nullptr; }
    bool after_step(EngineHome&) { return true; }
    std::string summary() const { return {}; }
};

#endif

} // namespace dw4::game
