#pragma once

// The rollback state arena (docs/SEAMLESS.md 6.13 and 6.13.6): one region of memory that holds the
// whole simulation state (the Engine object and every allocation made while
// an ArenaScope is open), its page-level write tracking, and a shadow copy of
// the region at the last confirmed tick.
//
// The epoch scheme: the live region runs ahead of the confirmed tick with
// predicted pads; when a tick is confirmed, restore() puts the live region
// back to the shadow (the last confirmed tick), the newly confirmed ticks are
// stepped with their true pads, commit() copies the pages they wrote into the
// shadow, and the predicted ticks are simulated again up to the frontier.
//
// The interface is platform-neutral; a backend only has to find the pages
// written since the last call and copy pages between the region and its
// shadow.
//  - Windows (state_arena_win.cpp): VirtualAlloc with MEM_WRITE_WATCH and a
//    full shadow region, GetWriteWatch with reset.
//  - Android (state_arena_android.cpp): a memfd shadow, a MAP_PRIVATE live
//    view, a /proc/self/pagemap scan, MADV_DONTNEED to restore.

#include "dw4/host_alloc.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace dw4::rollback {

class ArenaHeap;

class StateArena {
public:
    virtual ~StateArena() = default;

    // Where the game and the probe ask for the region: a fixed address, so that
    // every run has the same layout. The root scan takes any 8 bytes with a value
    // in the region for a pointer, so on Windows no part of the address looks like
    // the data that small numbers, letters or common floats make: at
    // 0x7E0000000000 four 16-bit fields of a glyph table were one. (Android's
    // arm64 kernels give a process 39 bits, 512 GB, and nothing scans the heap.)
#if defined(_WIN32)
    static constexpr std::uintptr_t kUsualBase = 0x00003B9D90000000ull;
#elif defined(__aarch64__)
    static constexpr std::uintptr_t kUsualBase = 0x0000002000000000ull;
#else
    static constexpr std::uintptr_t kUsualBase = 0x00007E0000000000ull;
#endif
    // The platform's backend over `bytes` (rounded up to whole pages), at
    // `preferred_base` if that address is free (same layout in every run).
    static std::unique_ptr<StateArena> create(std::size_t bytes, std::uintptr_t preferred_base = 0);

    std::byte* base() const { return base_; }
    std::size_t size() const { return size_; }
    std::size_t page_size() const { return page_; }
    std::size_t page_count() const { return size_ / page_; }
    // The allocator at the start of the region.
    ArenaHeap* heap() const { return heap_; }

    // Memory outside the region that belongs to the state (the system random
    // generator, fight::generator): copied with every commit and restore.
    void add_external(void* address, std::size_t bytes);

    // The region as create() left it: every page reads zero, a fresh heap at the
    // same address (heap() stays the same pointer, with its registration;
    // poison off), nothing dirty, the shadow empty and both views' memory
    // given back to the system. The externals stay listed (their saved copies
    // take the current values), keep_hot() stays as set, the counters of the
    // tracking start over. The caller has destroyed every object in the region
    // and has no scope open on it. (A session's end and the next one's start:
    // the arena itself is made once per program, so that its address and the
    // engine's stay the same.)
    virtual void reset() = 0;

    // Starts tracking from the current contents: the shadow takes every page
    // written so far (a whole-image copy, once per stage or join).
    virtual void begin_epoch() = 0;
    // Moves the pages written since the last call into the epoch's dirty set
    // and returns how many of them were written since that call (0 between
    // scopes, or a host wrote into the arena).
    virtual std::size_t collect() = 0;
    // The epoch's dirty pages (written since the last commit or restore).
    std::size_t dirty_pages() {
        collect();
        return dirty_.size();
    }
    // The region and the externals back to the shadow (the last commit);
    // returns the pages restored. The dirty set is empty afterwards.
    virtual std::size_t restore() = 0;
    // The shadow takes the dirty pages and the externals; returns the pages
    // copied. The dirty set is empty afterwards.
    virtual std::size_t commit() = 0;

    // Whether collect() also sees a second write to a page it has already
    // reported (Windows' write watch is reset by every read). Without that
    // (Android's pagemap) only a page that was clean, right after a restore or
    // a commit, shows a host write.
    virtual bool collect_resets() const { return true; }

    // An optional mode of a backend whose tracking costs a page fault per
    // written page (Android): the pages written in nearly every tick stay
    // writable. restore() and commit() copy them instead of dropping them, and
    // a page nobody changed for a while is dropped again. False: the backend
    // has no such mode. (collect() then leaves those pages out of its count.)
    virtual bool keep_hot(bool) { return false; }

    // The epoch's dirty pages by number (after a collect()).
    const std::vector<std::uint32_t>& dirty_list() const { return dirty_; }

    // The pages the last collect() found written (diagnosis).
    const std::vector<std::uint32_t>& last_collected() const { return last_; }

    // Pages the shadow holds (touched at least once): its memory in use.
    std::size_t shadow_pages() const { return shadow_touched_; }

    // The check of the write tracking itself: compares the live region with the
    // shadow byte by byte, up to the highest page ever seen written plus a
    // margin, and returns the pages that differ (the first ones in `which`).
    // Right after a restore or a commit the answer must be 0; a page the
    // tracking missed differs from then on. (It reads pages nobody touched yet,
    // which Windows reports as written: the writes so far are collected first,
    // and what the reads marked is dropped.)
    std::size_t differing_pages(std::vector<std::uint32_t>* which = nullptr);
    // The backend's own list of arena addresses (nullptr, 0: none): no
    // reference to the state, a root scan leaves it out.
    virtual std::pair<const void*, std::size_t> own_addresses() const { return {nullptr, 0}; }

    // The swap test (Android): asks the kernel to page the arena's used range
    // out now (MADV_PAGEOUT on the live and the shadow view), as zram would
    // under memory pressure; returns the pages asked for (0: the backend has
    // no such test).
    virtual std::size_t page_out() { return 0; }
    // Written pages a collect() found swapped out (pagemap bit 62), summed
    // over every collect (Android; 0 elsewhere).
    std::uint64_t swapped_seen() const { return swapped_seen_; }

protected:
    StateArena() = default;
    // Forgets the writes since the last collect().
    virtual void drop_writes() {}
    void mark(std::size_t page) {
        if (page > highest_) highest_ = page;
        std::uint64_t& word = dirty_bits_[page >> 6];
        const std::uint64_t bit = std::uint64_t(1) << (page & 63);
        if (!(word & bit)) {
            word |= bit;
            dirty_.push_back(std::uint32_t(page));
        }
    }
    void clear_dirty() {
        for (const auto page : dirty_) dirty_bits_[page >> 6] = 0;
        dirty_.clear();
    }
    void save_externals();
    void restore_externals();
    // reset()'s parts that every backend shares: the refusal of an open scope
    // (std::logic_error), and the tracking's own state as the constructor left
    // it, the externals saved with their current values.
    void check_no_scope() const;
    void start_over();

    std::byte* base_ = nullptr;
    std::byte* shadow_ = nullptr; // (the shadow, readable)
    std::size_t highest_ = 0;     // the highest page ever marked
    std::size_t size_ = 0;
    std::size_t page_ = 4096;
    ArenaHeap* heap_ = nullptr;
    // Host memory (made while no scope is open, never in the arena).
    std::vector<std::uint32_t> dirty_, last_;
    std::vector<std::uint64_t> dirty_bits_;
    std::vector<std::uint8_t> shadow_seen_;
    std::size_t shadow_touched_ = 0;
    std::uint64_t swapped_seen_ = 0;
    struct External {
        void* address;
        std::vector<std::byte> saved;
    };
    std::vector<External> externals_;
};

// Opens the arena for the calling thread's operator new (a replaced operator
// new must be linked in: src/rollback/arena_new.cpp). Nests; restores the
// previous scope on exit.
class ArenaScope {
public:
    explicit ArenaScope(ArenaHeap* heap) noexcept : saved_(exchange_heap(heap)) {}
    ~ArenaScope() { exchange_heap(saved_); }
    ArenaScope(const ArenaScope&) = delete;
    ArenaScope& operator=(const ArenaScope&) = delete;

private:
    ArenaHeap* saved_;
};

} // namespace dw4::rollback
