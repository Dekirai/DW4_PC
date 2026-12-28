// The replaced global operator new / delete of a rollback build (docs/SEAMLESS.md
// 6.13.6 rule 1). Linked into the programs that make an arena: the game of a
// DW4_ROLLBACK build (CMakeLists.txt; Android: libmain.so), the probe
// (tests/rollback_probe.cpp) and the rollback tests; never into a build without
// either option. Every allocation outside a scope still goes to malloc, as the
// CRT's own operator new does.
//
// new: from the arena of the calling thread's open scope (ArenaScope), else
// from the CRT heap. Other threads never open a scope, so they always use
// the CRT heap. delete: by address, from whichever heap owns the block, so an
// object may be freed outside the scope it was made in (a host write into the
// arena, which the detectors' write check reports). The other way round, a host
// block freed while a scope is open, cannot be undone by a restore (the
// restored state would point at freed memory): counted with its stack
// (escape_scan.hpp); the probe and the detectors allow none.
#include "dw4/host_alloc.hpp"
#include "arena_heap.hpp"
#include "escape_scan.hpp"

#include <cstdlib>
#include <cstring>
#include <new>
#ifdef _WIN32
#include <malloc.h>
#endif

namespace {
using dw4::rollback::ArenaHeap;

#ifdef _WIN32
void* system_aligned_malloc(std::size_t n, std::size_t alignment) { return _aligned_malloc(n, alignment); }
void system_aligned_free(void* p) { _aligned_free(p); }
void wipe(void* p) {
    dw4::rollback::escape::forget_host_block(p);
    std::memset(p, 0, _msize(p));
}
void wipe_aligned(void* p, std::size_t alignment) {
    dw4::rollback::escape::forget_host_block(p);
    std::memset(p, 0, _aligned_msize(p, alignment, 0));
}
#else
void* system_aligned_malloc(std::size_t n, std::size_t alignment) {
    void* p = nullptr;
    return posix_memalign(&p, alignment < sizeof(void*) ? sizeof(void*) : alignment, n) == 0 ? p : nullptr;
}
void system_aligned_free(void* p) { std::free(p); }
void wipe(void*) {} // (no root scan there)
void wipe_aligned(void*, std::size_t) {}
#endif

void* plain_new(std::size_t n) {
    if (ArenaHeap* heap = dw4::rollback::current_heap()) return heap->allocate(n, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
    if (void* p = std::malloc(n ? n : 1)) {
        if (dw4::rollback::escape::following()) dw4::rollback::escape::note_host_block(p);
        return p;
    }
    throw std::bad_alloc();
}

void* aligned_new(std::size_t n, std::size_t alignment) {
    if (ArenaHeap* heap = dw4::rollback::current_heap()) return heap->allocate(n, alignment);
    if (void* p = system_aligned_malloc(n ? n : 1, alignment)) {
        if (dw4::rollback::escape::following()) dw4::rollback::escape::note_host_block(p);
        return p;
    }
    throw std::bad_alloc();
}

void plain_delete(void* p) noexcept {
    if (!p) return;
    if (ArenaHeap* heap = dw4::rollback::find_heap(p)) heap->deallocate(p);
    else {
        if (dw4::rollback::current_heap()) dw4::rollback::escape::note_foreign_free(p);
        if (dw4::rollback::escape::following()) wipe(p);
        std::free(p);
    }
}

void aligned_delete(void* p, std::size_t alignment) noexcept {
    if (!p) return;
    if (ArenaHeap* heap = dw4::rollback::find_heap(p)) heap->deallocate(p);
    else {
        if (dw4::rollback::current_heap()) dw4::rollback::escape::note_foreign_free(p);
        if (dw4::rollback::escape::following()) wipe_aligned(p, alignment);
        system_aligned_free(p);
    }
}
} // namespace

void* operator new(std::size_t n) { return plain_new(n); }
void* operator new[](std::size_t n) { return plain_new(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
    try {
        return plain_new(n);
    } catch (...) {
        return nullptr;
    }
}
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept {
    try {
        return plain_new(n);
    } catch (...) {
        return nullptr;
    }
}
void* operator new(std::size_t n, std::align_val_t a) { return aligned_new(n, std::size_t(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return aligned_new(n, std::size_t(a)); }
void* operator new(std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept {
    try {
        return aligned_new(n, std::size_t(a));
    } catch (...) {
        return nullptr;
    }
}
void* operator new[](std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept {
    try {
        return aligned_new(n, std::size_t(a));
    } catch (...) {
        return nullptr;
    }
}

void operator delete(void* p) noexcept { plain_delete(p); }
void operator delete[](void* p) noexcept { plain_delete(p); }
void operator delete(void* p, std::size_t) noexcept { plain_delete(p); }
void operator delete[](void* p, std::size_t) noexcept { plain_delete(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { plain_delete(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { plain_delete(p); }
void operator delete(void* p, std::align_val_t a) noexcept { aligned_delete(p, std::size_t(a)); }
void operator delete[](void* p, std::align_val_t a) noexcept { aligned_delete(p, std::size_t(a)); }
void operator delete(void* p, std::size_t, std::align_val_t a) noexcept { aligned_delete(p, std::size_t(a)); }
void operator delete[](void* p, std::size_t, std::align_val_t a) noexcept { aligned_delete(p, std::size_t(a)); }
void operator delete(void* p, std::align_val_t a, const std::nothrow_t&) noexcept { aligned_delete(p, std::size_t(a)); }
void operator delete[](void* p, std::align_val_t a, const std::nothrow_t&) noexcept { aligned_delete(p, std::size_t(a)); }
