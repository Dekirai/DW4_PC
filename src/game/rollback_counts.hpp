#pragma once

// The rollback's counts beside the state's own serials (docs/ROLLBACK_D1.md).
//
// StageSnapshot::serial, Movie::serial and MovieStill::serial live in the
// state: a restore takes them back, and the next load or movie is given a
// number that a host cache may already know for something else. So the host
// keys such a cache by a mark: the serial and how often a restore has undone
// one of its kind. EngineHome::restore counts; without rollback the counts stay
// 0 and a mark compares like the bare serial.
// (GeometrySerial, the models' generation and manager_type_id never roll
// back.) Main thread only.

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <cstdint>

namespace dw4::game {

struct RollbackCounts {
    std::uint64_t restores{}; // every restore
    std::uint64_t loads{};    // ... that undid a stage load (the snapshot serial or the stage name went back)
    std::uint64_t packages{}; // ... that undid the load of a package within a stage (Engine::loaded_files is another list;
                              // for the log: a host cache knows a document by its serial, docs/ROLLBACK_D2.md)
    std::uint64_t movies{};   // ... that undid the start or the end of a movie or of its still
};
inline RollbackCounts& rollback_counts() {
    static RollbackCounts counts;
    return counts;
}

struct SerialMark {
    std::uint64_t serial{};
    std::uint64_t undone{};
    bool operator==(const SerialMark&) const = default;
};
// The running stage's load (serial 0 before the first).
inline SerialMark stage_mark(const engine::Engine& engine) {
    const auto* snapshot = engine.stage_snapshot();
    return {snapshot ? snapshot->serial : 0, rollback_counts().loads};
}
// A movie by its serial (SoundManager::Movie, MovieStill); 0: none.
inline SerialMark movie_mark(std::uint64_t serial) { return {serial, rollback_counts().movies}; }

} // namespace dw4::game
