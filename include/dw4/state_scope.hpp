#pragma once

// The doors of the simulation state (docs/ROLLBACK_D1.md, docs/SEAMLESS.md
// 6.13.6 rules 1, 2 and 6).
//
// In a rollback build (dw4/host_alloc.hpp) an online engine lives in a state
// arena whose pages a restore puts back. Whoever changes that engine from
// outside, the game's loop, the session, the sound output, does it through an
// entry: a function of the engine that first opens the engine's own heap, so
// that everything it allocates belongs to the state, and that closes it again.
//  - DW4_ENGINE_ENTRY(kind): the first statement of a public member function
//    of Engine that changes the state (home_heap_ is in reach).
//  - DW4_OBJECT_ENTRY(kind): the same for an object the engine owns (a
//    manager), found by its address.
//  - DW4_ENGINE_WRITE(engine): in the host, before plain writes into the
//    engine or its managers (engine.cheats(), a field of GameSystem), until the
//    end of the block. For the odd write; anything that runs every frame gets
//    a function of the engine.
// Entries nest (a step calls setters): only the outermost one counts as an
// entry for the detectors (src/rollback/arena_guard.hpp).
//
// Values cross by a deep copy, never by a move or a swap: the buffer must
// come from the heap of the side that keeps it.
//  - cross_in(parameter): a by-value parameter into the state, inside an entry;
//  - cross_out(field): a field out of the state, which it leaves empty;
//  - host_copy(value): a copy on the host heap whatever scope is open.
// A shared_ptr's copy shares its object: only pointers to host objects that
// nobody changes may cross that way (the text catalog, the card).
//
// Outside a rollback build, and in one for an engine on the CRT heap (offline,
// the switch off), the scopes do nothing and the crossings move as before.

#include "dw4/host_alloc.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>

namespace dw4::rollback {

class ArenaHeap;

// What an entry does; the detectors treat the kinds differently.
enum class EntryKind : std::uint8_t {
    step,    // the simulation: a step, a restore from a snapshot, a tick state
    write,   // a change from outside: a setter, an event, a take_* (belongs to a confirmed tick)
    picture, // the draw lists and what they keep in the state (until D2 splits them)
    sound,   // the sound output and its settings (until D3 splits it)
};

} // namespace dw4::rollback

#if defined(DW4_ROLLBACK_ARENA)

namespace dw4::rollback {

// Told of every outermost entry of the calling thread, with the host heap
// open; `what` is the function's name. One listener per process (the
// detectors); nullptr: none. The hooks must outlive their registration.
struct EntryHooks {
    void* user = nullptr;
    void (*opened)(void* user, const char* what, EntryKind kind) noexcept = nullptr;
    void (*closed)(void* user, const char* what, EntryKind kind) noexcept = nullptr;
};
void set_entry_hooks(const EntryHooks* hooks) noexcept;
// The entries open on this thread (0: the host runs).
int entry_depth() noexcept;

// The arena the process' online engine lives in: a heap and its address
// range (EngineHome sets it; nullptr: none).
void set_home(ArenaHeap* heap, const void* base, std::size_t bytes) noexcept;
// The heap an object belongs to: the home when the object lies in its range,
// else nullptr. For an engine on the CRT heap whose object alone lies in the
// range, ask Engine::home_heap().
ArenaHeap* home_of(const void* object) noexcept;

class EntryScope {
public:
    EntryScope(ArenaHeap* home, const char* what, EntryKind kind) noexcept : home_(home) {
        if (home_) open(what, kind);
    }
    ~EntryScope() {
        if (home_) close();
    }
    EntryScope(const EntryScope&) = delete;
    EntryScope& operator=(const EntryScope&) = delete;

private:
    void open(const char* what, EntryKind kind) noexcept;
    void close() noexcept;

    ArenaHeap* home_;
    ArenaHeap* saved_ = nullptr;
    const char* what_ = nullptr;
    EntryKind kind_ = EntryKind::write;
};

} // namespace dw4::rollback

namespace dw4 {

template <class T> [[nodiscard]] T host_copy(const T& value) {
    const HostHeapScope host;
    return T(value);
}
template <class T> [[nodiscard]] T cross_in(T& value) {
    if (rollback::current_heap()) return T(std::as_const(value));
    return T(std::move(value));
}
template <class T> [[nodiscard]] T cross_out(T& field) {
    if (!rollback::current_heap()) return std::exchange(field, T{});
    T out = host_copy(std::as_const(field));
    field = T{};
    return out;
}

} // namespace dw4

#define DW4_ENGINE_ENTRY(kind)                                                                                                  \
    const ::dw4::rollback::EntryScope dw4_entry_scope_(home_heap_, __func__, ::dw4::rollback::EntryKind::kind)
#define DW4_OBJECT_ENTRY(kind)                                                                                                  \
    const ::dw4::rollback::EntryScope dw4_entry_scope_(::dw4::rollback::home_of(this), __func__, ::dw4::rollback::EntryKind::kind)
#define DW4_ENGINE_WRITE(engine)                                                                                                \
    const ::dw4::rollback::EntryScope dw4_engine_write_((engine).home_heap(), __func__, ::dw4::rollback::EntryKind::write)

#else

namespace dw4 {

template <class T> [[nodiscard]] T host_copy(const T& value) { return T(value); }
template <class T> [[nodiscard]] T cross_in(T& value) { return T(std::move(value)); }
template <class T> [[nodiscard]] T cross_out(T& field) { return std::exchange(field, T{}); }

} // namespace dw4

#define DW4_ENGINE_ENTRY(kind) static_assert(true)
#define DW4_OBJECT_ENTRY(kind) static_assert(true)
#define DW4_ENGINE_WRITE(engine) static_assert(true)

#endif
