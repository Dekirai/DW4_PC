#pragma once

// Host memory for process-wide engine statics (docs/SEAMLESS.md 6.13.6, the
// rollback arena's contract).
//
// A rollback build (CMake option DW4_ROLLBACK, the game, or DW4_ROLLBACK_PROBE,
// the probe; both define DW4_ROLLBACK_ARENA) places an online engine's heap in
// a state arena whose pages are restored after a misprediction. Static or
// thread_local containers that the simulation grows (collision scratch, memos,
// trace sets) outlive every restore, so their buffers must not come from the
// arena: a restore would hand that memory to someone else while the static
// still points into it.
//  - HostAlloc<T>: an allocator that always takes the host (CRT) heap, also
//    while an arena scope is open on this thread. A static std::map or
//    std::set needs it as its allocator: its constructor already allocates (a
//    head node), at whatever moment the static is first reached.
//  - HostScratchAlloc<T>: the same for scratch lists that are cleared before
//    every use. Between uses they may still hold stale pointers into the arena;
//    the probe's root scan leaves them out (host_scratch).
//  - DW4_HOST_HEAP_SCOPE(): suspends the thread's arena scope until the end
//    of the enclosing block (for what the allocator does not reach: strings
//    inside a static container, a static std::string);
//    DW4_ON_HOST_HEAP(statement): the same for one statement.
// Without DW4_ROLLBACK_ARENA, both allocators are std::allocator<T>,
// DW4_HOST_HEAP_SCOPE() expands to nothing and DW4_ON_HOST_HEAP(s) to `s;`
// (no new block, so not even a local static's mangled name changes): no
// source compiles differently. (The scopes of the engine's entries and how
// values cross them: dw4/state_scope.hpp.)

#include <cstddef>
#include <memory>
#include <new>

#if defined(DW4_ROLLBACK_ARENA)

#include <cstring>

namespace dw4::rollback {

class ArenaHeap;

// The arena the calling thread's `operator new` allocates from (nullptr: the
// CRT heap). Only a program that links the arena's replaced `operator new`
// (src/rollback/arena_new.cpp: the probe, the game of a DW4_ROLLBACK build, the
// rollback tests) may set it; elsewhere it stays nullptr and everything below
// is plain `operator new`.
ArenaHeap* current_heap() noexcept;
ArenaHeap* exchange_heap(ArenaHeap* heap) noexcept;

// Host heap memory regardless of the thread's scope.
void* host_allocate(std::size_t bytes, std::size_t alignment);
void host_deallocate(void* pointer, std::size_t bytes, std::size_t alignment) noexcept;
// Marks a host block as scratch (HostScratchAlloc) or takes the mark back.
void mark_host_scratch(void* pointer, bool on) noexcept;
bool host_scratch(const void* pointer) noexcept;

} // namespace dw4::rollback

namespace dw4 {

template <class T> struct HostAlloc {
    using value_type = T;
    HostAlloc() noexcept = default;
    template <class U> HostAlloc(const HostAlloc<U>&) noexcept {}
    T* allocate(std::size_t n) {
        if (n > std::size_t(-1) / sizeof(T)) throw std::bad_array_new_length();
        return static_cast<T*>(rollback::host_allocate(n * sizeof(T), alignof(T)));
    }
    void deallocate(T* p, std::size_t n) noexcept { rollback::host_deallocate(p, n * sizeof(T), alignof(T)); }
    template <class U> bool operator==(const HostAlloc<U>&) const noexcept { return true; }
};

template <class T> struct HostScratchAlloc {
    using value_type = T;
    HostScratchAlloc() noexcept = default;
    template <class U> HostScratchAlloc(const HostScratchAlloc<U>&) noexcept {}
    T* allocate(std::size_t n) {
        T* p = HostAlloc<T>().allocate(n);
        rollback::mark_host_scratch(p, true);
        return p;
    }
    void deallocate(T* p, std::size_t n) noexcept {
        // (Wiped: the block's next owner may leave a part of it unwritten.)
        std::memset(static_cast<void*>(p), 0, n * sizeof(T));
        rollback::mark_host_scratch(p, false);
        HostAlloc<T>().deallocate(p, n);
    }
    template <class U> bool operator==(const HostScratchAlloc<U>&) const noexcept { return true; }
};

class HostHeapScope {
public:
    HostHeapScope() noexcept : saved_(rollback::exchange_heap(nullptr)) {}
    ~HostHeapScope() { rollback::exchange_heap(saved_); }
    HostHeapScope(const HostHeapScope&) = delete;
    HostHeapScope& operator=(const HostHeapScope&) = delete;

private:
    rollback::ArenaHeap* saved_;
};

} // namespace dw4

#define DW4_HOST_HEAP_SCOPE() const ::dw4::HostHeapScope dw4_host_heap_scope_
#define DW4_ON_HOST_HEAP(...)                                                                                                   \
    {                                                                                                                           \
        const ::dw4::HostHeapScope dw4_host_heap_scope_;                                                                       \
        __VA_ARGS__;                                                                                                            \
    }

#else

namespace dw4 {
template <class T> using HostAlloc = std::allocator<T>;
template <class T> using HostScratchAlloc = std::allocator<T>;
} // namespace dw4

#define DW4_HOST_HEAP_SCOPE() static_assert(true)
#define DW4_ON_HOST_HEAP(...) __VA_ARGS__;

#endif
