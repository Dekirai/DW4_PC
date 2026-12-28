#pragma once

// The rollback arena's allocator (docs/SEAMLESS.md 6.13.6 rule 1). Every byte of its state (the free lists,
// the top, the counters) lives inside the region it manages, so restoring the
// region's pages restores the allocator together with the objects: a block
// that only a mispredicted tick allocated is free again after the restore,
// and one that tick freed is allocated again.
//
// A small size-class allocator written for this probe (no third-party code):
//  - every block has a 16-byte header (tag, class, size), payloads are
//    16-byte aligned;
//  - 59 classes up to 64 KiB (16-byte steps to 512, then four per power of
//    two), each a LIFO free list, never split or merged;
//  - larger blocks are page multiples on an address-ordered free list,
//    first fit, split and merged, given back to the top when they end there;
//  - alignments above 16 take a larger block and a redirect header.
// Single-threaded: only the thread whose arena scope is open allocates, and
// only engine code frees (rule: no other thread holds arena memory).
// Poison mode fills freed payloads with 0xDD; validate() walks every block
// and checks the headers, the counters and the poisoned bytes.

#include <cstddef>
#include <cstdint>

namespace dw4::rollback {

class ArenaHeap {
public:
    // Places the heap at the start of [base, base + bytes) (zeroed memory).
    static ArenaHeap* create(void* base, std::size_t bytes);
    // The heap over `bytes` as create() makes it, in place: no block, the
    // counters 0, poison off (StateArena::reset; the memory behind the heap's
    // own fields is the caller's to zero). The heap may stay registered: other
    // threads free their host blocks through find_heap() all the time, and the
    // range owns() goes by is only written again with the same values.
    void restart(std::size_t bytes) noexcept;

    void* allocate(std::size_t bytes, std::size_t alignment);
    void deallocate(void* pointer) noexcept;
    bool owns(const void* pointer) const noexcept {
        const auto p = reinterpret_cast<std::uintptr_t>(pointer);
        return p >= first_ && p < limit_;
    }

    void set_poison(bool on) noexcept { poison_ = on; }
    bool poison() const noexcept { return poison_; }

    struct Stats {
        std::uint64_t top_bytes{};   // bytes from the region start to the top
        std::uint64_t live_bytes{};  // in allocated blocks (headers included)
        std::uint64_t live_blocks{};
        std::uint64_t allocations{}, frees{};
    };
    Stats stats() const noexcept;
    // The highest the top has been (bytes from the region start): every page
    // the heap ever handed out lies below it, also blocks a step allocated at
    // the top and gave back within the step (a dirty-page scan's range,
    // state_arena_android.cpp).
    std::uint64_t peak_bytes() const noexcept { return peak_ - base_; }

    // The payload range [first, limit) as addresses; no block lies outside it.
    std::uintptr_t base_address() const noexcept { return base_; }
    std::uintptr_t first_address() const noexcept { return first_; }
    std::uintptr_t limit_address() const noexcept { return limit_; }
    // Calls f(begin, end, used, payload) for every block in address order (as
    // addresses) while it returns true.
    template <class F> void each_block(F&& f) const {
        for (std::uintptr_t at = first_; at < top_;) {
            const BlockInfo info = block_at(at);
            if (info.end <= at || !f(at, info.end, info.used, info.payload)) return;
            at = info.end;
        }
    }

    // Walks the blocks from the first to the top. Returns false and writes a
    // reason into `why` (a fixed buffer, no allocation) on the first fault.
    bool validate(char* why, std::size_t why_size) const noexcept;

private:
    ArenaHeap() = default;
    struct Block;
    struct BlockInfo {
        std::uintptr_t end, payload;
        bool used;
    };
    BlockInfo block_at(std::uintptr_t at) const noexcept;
    static constexpr int kSmallClasses = 59;
    static constexpr std::size_t kSmallLimit = 65536;
    static constexpr std::uint32_t kLargeClass = 0xFFFFu;
    static int class_of(std::size_t total) noexcept;
    static std::size_t class_size(int cls) noexcept;
    Block* take_top(std::size_t size);
    void* allocate_plain(std::size_t bytes);
    void free_large(Block* block) noexcept;
    [[noreturn]] void fault(const char* what, const void* where) const noexcept;

    std::uint64_t magic_{};
    std::uintptr_t base_{}, first_{}, top_{}, peak_{}, limit_{};
    Block* small_[kSmallClasses]{};
    Block* large_{}; // address order
    std::uint64_t live_bytes_{}, live_blocks_{}, allocations_{}, frees_{};
    bool poison_{};
};

// The heaps operator delete must route to (one per arena; a probe has one or
// two at a time). find_heap is safe to call from any thread.
void register_heap(ArenaHeap* heap) noexcept;
void unregister_heap(ArenaHeap* heap) noexcept;
ArenaHeap* find_heap(const void* pointer) noexcept;

} // namespace dw4::rollback
