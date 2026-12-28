#pragma once

// The rollback contract's detectors as a debug mode of the game
// (docs/ROLLBACK_D1.md "Detectors", docs/SEAMLESS.md 6.13.6 rule 6): what the
// probe (tests/rollback_probe.cpp) checks around its own few host calls, around
// every entry of the running game.
//
// DW4_ROLLBACK_GUARD=<modes, separated by commas>, or "all":
//  - writes: a page of the arena written while no entry was open, i.e. the
//    host wrote into the state without a scope. Reported with the entries
//    before and after it, the offset in the Engine object or the allocation
//    the changed bytes lie in, both values. (The guard keeps a copy of every
//    page as the last entry left it, so the values also hold for a page this
//    epoch has written before: as much memory again as the arena uses.) A
//    page written with the bytes it already had counts too: a restore costs
//    the same for it, and the next value may differ.
//  - frees: a host block freed while an entry is open (a restore cannot take
//    that back), with its stack; every stack is printed once.
//  - statics: a function-local static built inside an entry whose memory came
//    from the arena.
//  - roots[:N]: every N commits (default 600) a scan of the program's data, the
//    host heap and the main thread's thread_local block for pointers into the
//    arena; what the engine's start left is known, anything new is reported
//    once. The host drops its picture first (`drop`). A pointer into a named
//    range (the Engine object, which keeps its place for the program's life)
//    is no finding. The scan reads whole blocks: a cleared list still holds
//    its old items, so `drop` has to give such a buffer back.
//  - shadow: after every restore and commit the region equals its shadow byte
//    for byte.
//  - poison: freed blocks filled, the heap walked at every commit.
//  - pictures: a page written by an entry of the kind `picture` (docs/
//    ROLLBACK_D2.md: a picture writes nothing; the step's own traversal, which
//    render() catches up with where it is missing, is an entry of the kind
//    `step`). Reported like a host write, with the page's owner; equal bytes
//    count too.
//  - confirmed: an entry of the kind `write` while a predicted state runs (the
//    next restore undoes it).
//  - stop: the first finding ends the program (std::abort after the report), for
//    a debugger or a crash dump. Not part of "all".
// Off (the default) nothing is installed. Findings go to stderr as lines that
// begin with "rollback guard:", at most kReports per kind; the counts go on.
//
// Android: the pagemap has no reset, so `writes` and `pictures` need keep_hot off
// (EngineHome turns it off in a debug build when the mode `writes` is on, and
// refuses that mode in a release build) and see only pages that were clean
// before; the
// scans (roots, statics) and the free stacks are Windows only
// (escape::supported()): elsewhere those two modes switch themselves off with
// a line, and frees only counts.

#include "state_arena.hpp"

#include "dw4/state_scope.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace dw4::rollback {

struct GuardModes {
    bool writes = false, frees = false, statics = false, roots = false, shadow = false, poison = false, confirmed = false, pictures = false, stop = false;
    std::uint32_t roots_every = 600;

    // (`stop` alone looks for nothing.)
    bool any() const { return writes || frees || statics || roots || shadow || poison || confirmed || pictures; }
    // "" is none. An unknown word: nullopt-like, `error` says which and the
    // modes come back all off.
    static GuardModes parse(std::string_view text, std::string* error = nullptr);
    static GuardModes from_environment(); // (DW4_ROLLBACK_GUARD; an error goes to stderr)
};

struct GuardCounts {
    std::uint64_t host_writes = 0;  // pages the host wrote outside an entry
    std::uint64_t foreign_frees = 0;
    std::uint64_t statics = 0;
    std::uint64_t roots = 0;        // new pointers into the arena
    std::uint64_t shadow_pages = 0; // differing pages after a restore or commit
    std::uint64_t heap_faults = 0;  // ArenaHeap::validate failed
    std::uint64_t unconfirmed = 0;  // writes at a predicted state
    std::uint64_t picture_pages = 0; // pages written by a picture
    std::uint64_t entries = 0, commits = 0, restores = 0, scans = 0; // (what was looked at)
    std::uint64_t findings() const {
        return host_writes + foreign_frees + statics + roots + shadow_pages + heap_faults + unconfirmed + picture_pages;
    }
};

// One per process at a time (it registers the entry hooks). Main thread only.
// All of its own memory is host memory.
class ArenaGuard {
public:
    static constexpr int kReports = 20;

    ArenaGuard(StateArena& arena, const GuardModes& modes);
    ~ArenaGuard();
    ArenaGuard(const ArenaGuard&) = delete;
    ArenaGuard& operator=(const ArenaGuard&) = delete;

    const GuardModes& modes() const; // (without the ones this platform cannot do)

    // A named range of the arena for the reports ("Engine"); one per name. What
    // it names stays where it is until stopping(), so pointers to it are allowed.
    void name_range(std::string_view name, const void* at, std::size_t bytes);
    // Called before a root scan: the host lets go of what it may keep between
    // restores only by drawing anew (the draw lists).
    void set_drop(std::function<void()> drop);
    // Takes the report's lines instead of stderr (the tests); empty: stderr.
    void set_sink(std::function<void(std::string_view line)> sink);

    // EngineHome's calls. started: an engine has been made in the arena
    // (the hooks go in, the baselines are taken); stopping: it is about to be
    // destroyed (the hooks go out, a last check of the writes). The counts go
    // on from one engine to the next.
    void started();
    void stopping();
    void before_commit();
    void after_commit();
    void before_restore();
    void after_restore();
    void set_confirmed(bool confirmed);
    // The host is about to call something that copies objects with unwritten
    // parts to the heap (SDL's event queue): escape::wipe_dead_stack, when the
    // roots or the statics are searched.
    void clear_dead_stack() noexcept;

    const GuardCounts& counts() const;
    // "entries 123456, commits ..., findings 0" for the session's end line.
    std::string summary() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace dw4::rollback
