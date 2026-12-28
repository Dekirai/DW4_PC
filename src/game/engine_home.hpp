#pragma once

// Where the program's engine lives (docs/ROLLBACK_D1.md). The game has one
// Engine object that is replaced in place, by a save state, a session's start
// and end, a console reboot; every reference to it stays good for the
// program's life, because the replacement stands at the same address.
//
// Without rollback (a build without DW4_ROLLBACK, or the switch off) the object
// lies in this class and its members on the CRT heap, as ever: nothing
// allocates differently.
//
// With the switch on, one state arena (src/rollback/state_arena.hpp) is made at
// the program's start and the Engine object is always its first block.
// Offline the engine's members still go to the CRT heap: no entry opens the
// arena (Engine::home_heap() is null). An engine made for a session is built
// inside the arena's scope, so its members, and through the entries everything
// it allocates later, belong to the state that commit() and restore() handle.
//
// The order of an epoch (docs/ROLLBACK_B2.md): restore() the last confirmed
// tick; host changes for the next one (events, setters); step it with the true
// pads; commit(); predict(); step with predicted pads; draw; restore before
// any host work can observe a guess (rollback_picture.hpp).
// Main thread only.

#include "dw4/engine/engine.hpp"

#if defined(DW4_ROLLBACK)
#include "../rollback/arena_guard.hpp"
#include "../rollback/state_arena.hpp"
#endif

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace dw4::game {

enum class EnginePlace : std::uint8_t {
    offline, // the CRT heap (every engine but an online session's)
    session, // the arena when the switch is on, else the CRT heap
};

struct HomeOptions {
    bool enabled = false;                                     // the switch; ignored by a build without DW4_ROLLBACK
    std::size_t arena_bytes = std::size_t(256) << 20;         // (a session used 47-55 MB in the probe)
    std::uintptr_t preferred_base = 0;                        // 0: StateArena::kUsualBase
    bool keep_hot = true;                                     // StateArena::keep_hot where the backend has it
#if defined(DW4_ROLLBACK)
    rollback::GuardModes guard;
#endif
    // DW4_ROLLBACK=1 (overrides the F1 switch on supported builds),
    // DW4_ROLLBACK_ARENA_MB, DW4_ROLLBACK_KEEP_HOT=0, DW4_ROLLBACK_GUARD.
    static HomeOptions from_environment();
};

#if defined(DW4_ROLLBACK)

class EngineHome {
public:
    // Makes the arena when the switch is on (and warms the CRT's own lazily
    // built objects up first, outside any scope). An arena that cannot be made
    // is no error: the reason goes to stderr and enabled() stays false.
    explicit EngineHome(const HomeOptions& options = {});
    ~EngineHome();
    EngineHome(const EngineHome&) = delete;
    EngineHome& operator=(const EngineHome&) = delete;

    // A new engine in the place of the running one (none at first). The old one
    // is destroyed first, as std::optional's reset and emplace did; the
    // reference is the same every time. Throws what Engine's constructor
    // throws (for a session as std::logic_error or std::runtime_error with the
    // same text: the original may hold arena memory, which the next call
    // empties); there is no engine then until the next call. std::logic_error
    // while an entry is open. The argument must not lie in the old engine.
    engine::Engine& replace(const std::filesystem::path& data, EnginePlace place = EnginePlace::offline);
    engine::Engine& replace(const MountedResources& resources, EnginePlace place = EnginePlace::offline);
    void clear(); // no engine (the program's end)
    engine::Engine& engine() const { return *engine_; }
    bool has_engine() const { return engine_ != nullptr; }

    bool enabled() const { return arena_ != nullptr; } // the switch is on and the arena stands
    bool in_arena() const { return in_arena_; }        // the running engine's state lives in it

    // ---- The confirmed state and the predicted ones after it. Without an
    // engine in the arena commit() and restore() do nothing and return 0, and
    // confirmed() is always true. Between entries only.
    // The live state is confirmed; the pages it took.
    std::size_t commit();
    // The steps from here on are predictions: a host write now is lost.
    void predict();
    // The last commit's state again: counts what it undid (rollback_counts.hpp),
    // then the drop listeners run. std::logic_error before the first commit.
    std::size_t restore();
    bool confirmed() const { return confirmed_; }

    // The host lets go of every pointer into the engine (draw lists, a kept
    // node): after a restore, before an engine is destroyed and before a root
    // scan. The listeners stay for the program's life and must not touch the
    // engine.
    void on_drop(std::function<void()> listener);

    // Before the event pump: the root scan's false finds (arena_guard.hpp).
    void before_events() {
        if (guard_ && in_arena_) guard_->clear_dead_stack();
    }

    rollback::StateArena* arena() const { return arena_.get(); }
    rollback::ArenaGuard* guard() const { return guard_.get(); }
    // Time in the optional whole-heap / shadow scans of the latest
    // checkpoint operation. These never run on a player's machine.
    double diagnostic_ms() const { return diagnostic_ms_; }
    // One line for the net log and the session's end: pages, bytes, times of
    // commits and restores, the guard's summary ("" without an arena).
    std::string summary() const;

private:
    struct Costs { // (steady clock, ns)
        std::uint64_t commits = 0, commit_ns = 0, commit_max_ns = 0, commit_pages = 0;
        std::uint64_t restores = 0, restore_ns = 0, restore_max_ns = 0, restore_pages = 0;
    };
    // `make(at)` constructs the engine at that address (engine_home.cpp).
    template <class Make> engine::Engine& construct(EnginePlace place, const Make& make);
    void make_arena();
    void destroy(); // the running engine, if any, in the scope it was made in
    void drop();

    HomeOptions options_;
    std::unique_ptr<rollback::StateArena> arena_;
    std::unique_ptr<rollback::ArenaGuard> guard_;
    engine::Engine* engine_ = nullptr;
    void* arena_at_ = nullptr; // the arena's first block (the same after every reset)
    bool in_arena_ = false, committed_ = false, confirmed_ = true;
    Costs costs_;
    double diagnostic_ms_{};
    std::vector<std::function<void()>> drops_;
    alignas(engine::Engine) std::byte storage_[sizeof(engine::Engine)];
};

#else

inline HomeOptions HomeOptions::from_environment() { return {}; }

class EngineHome {
public:
    explicit EngineHome(const HomeOptions& = {}) {}
    ~EngineHome() { clear(); }
    EngineHome(const EngineHome&) = delete;
    EngineHome& operator=(const EngineHome&) = delete;

    engine::Engine& replace(const std::filesystem::path& data, EnginePlace = EnginePlace::offline) {
        clear();
        return *(engine_ = ::new (static_cast<void*>(storage_)) engine::Engine(data));
    }
    engine::Engine& replace(const MountedResources& resources, EnginePlace = EnginePlace::offline) {
        clear();
        return *(engine_ = ::new (static_cast<void*>(storage_)) engine::Engine(resources));
    }
    void clear() {
        if (engine_) std::exchange(engine_, nullptr)->~Engine();
    }
    engine::Engine& engine() const { return *engine_; }
    bool has_engine() const { return engine_ != nullptr; }

    bool enabled() const { return false; }
    bool in_arena() const { return false; }
    double diagnostic_ms() const { return 0; }
    std::size_t commit() { return 0; }
    void predict() {}
    std::size_t restore() { return 0; }
    bool confirmed() const { return true; }
    void on_drop(std::function<void()>) {}
    void before_events() {}
    std::string summary() const { return {}; }

private:
    engine::Engine* engine_ = nullptr;
    alignas(engine::Engine) std::byte storage_[sizeof(engine::Engine)];
};

#endif

} // namespace dw4::game
