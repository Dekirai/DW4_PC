// The thread's arena scope, the host heap (include/dw4/host_alloc.hpp) and the
// engine's entries (include/dw4/state_scope.hpp). Compiled only in a rollback
// build. Nothing here opens an arena by itself: an entry opens the heap its
// engine was made in, and only a program that links src/rollback/arena_new.cpp
// ever makes one there; everywhere else this is plain `operator new` /
// `operator delete`.
#include "dw4/host_alloc.hpp"
#include "dw4/state_scope.hpp"

#include <atomic>

namespace dw4::rollback {

namespace {
thread_local ArenaHeap* t_heap = nullptr;
// (About ten scratch lists per thread that runs queries. A list beyond the
// table is not marked: the root scan then reports it, it hides nothing.)
std::atomic<void*> g_scratch[128]{};
thread_local int t_depth = 0; // (entries open on this thread)
std::atomic<const EntryHooks*> g_hooks{nullptr};
// The home (set while no entry is open, by the thread that runs the engine;
// other threads never ask).
ArenaHeap* g_home = nullptr;
std::uintptr_t g_home_first = 0, g_home_end = 0;
}

ArenaHeap* current_heap() noexcept { return t_heap; }

ArenaHeap* exchange_heap(ArenaHeap* heap) noexcept {
    ArenaHeap* old = t_heap;
    t_heap = heap;
    return old;
}

void* host_allocate(std::size_t bytes, std::size_t alignment) {
    ArenaHeap* saved = exchange_heap(nullptr);
    void* p = nullptr;
    try {
        p = alignment > __STDCPP_DEFAULT_NEW_ALIGNMENT__ ? ::operator new(bytes, std::align_val_t(alignment)) : ::operator new(bytes);
    } catch (...) {
        exchange_heap(saved);
        throw;
    }
    exchange_heap(saved);
    return p;
}

void host_deallocate(void* pointer, std::size_t bytes, std::size_t alignment) noexcept {
    // (operator delete routes by address; the scope is closed because the
    // detectors count the host blocks an open scope frees, and this one is meant.)
    ArenaHeap* saved = exchange_heap(nullptr);
    if (alignment > __STDCPP_DEFAULT_NEW_ALIGNMENT__) ::operator delete(pointer, bytes, std::align_val_t(alignment));
    else ::operator delete(pointer, bytes);
    exchange_heap(saved);
}

void mark_host_scratch(void* pointer, bool on) noexcept {
    if (!pointer) return;
    for (auto& slot : g_scratch) {
        void* expected = on ? nullptr : pointer;
        if (slot.compare_exchange_strong(expected, on ? pointer : nullptr)) return;
    }
}

void set_entry_hooks(const EntryHooks* hooks) noexcept { g_hooks.store(hooks, std::memory_order_release); }

int entry_depth() noexcept { return t_depth; }

void set_home(ArenaHeap* heap, const void* base, std::size_t bytes) noexcept {
    g_home = heap;
    g_home_first = heap ? reinterpret_cast<std::uintptr_t>(base) : 0;
    g_home_end = heap ? g_home_first + bytes : 0;
}

ArenaHeap* home_of(const void* object) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(object);
    return at >= g_home_first && at < g_home_end ? g_home : nullptr;
}

void EntryScope::open(const char* what, EntryKind kind) noexcept {
    what_ = what;
    kind_ = kind;
    saved_ = exchange_heap(nullptr);
    if (t_depth++ == 0)
        if (const EntryHooks* hooks = g_hooks.load(std::memory_order_acquire); hooks && hooks->opened) hooks->opened(hooks->user, what_, kind_);
    exchange_heap(home_);
}

void EntryScope::close() noexcept {
    exchange_heap(nullptr);
    if (--t_depth == 0)
        if (const EntryHooks* hooks = g_hooks.load(std::memory_order_acquire); hooks && hooks->closed) hooks->closed(hooks->user, what_, kind_);
    exchange_heap(saved_);
}

bool host_scratch(const void* pointer) noexcept {
    if (!pointer) return false;
    for (const auto& slot : g_scratch)
        if (slot.load(std::memory_order_acquire) == pointer) return true;
    return false;
}

} // namespace dw4::rollback
