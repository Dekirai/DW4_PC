// The rollback arena's allocator (arena_heap.hpp).
#include "arena_heap.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

namespace dw4::rollback {

namespace {
constexpr std::uint64_t kHeapMagic = 0x5041454841425744ull; // "DWBAHEAP"
constexpr std::uint32_t kUsed = 0x44455355u;                 // "USED"
constexpr std::uint32_t kFree = 0x45455246u;                 // "FREE"
constexpr std::uint32_t kAligned = 0x444E4C41u;              // "ALND"
constexpr std::size_t kHeader = 16;
constexpr std::size_t kLargeGrain = 4096;
constexpr unsigned char kPoison = 0xDD;

std::size_t round_up(std::size_t value, std::size_t to) { return (value + to - 1) / to * to; }

int bit_width_minus_one(std::size_t v) {
    int k = 0;
    while (v >>= 1) ++k;
    return k;
}

std::atomic<ArenaHeap*> g_heaps[4]{};
} // namespace

struct ArenaHeap::Block {
    std::uint32_t tag;
    std::uint32_t cls;
    std::uint64_t size; // whole block, header included
    unsigned char* payload() { return reinterpret_cast<unsigned char*>(this) + kHeader; }
    Block*& next() { return *reinterpret_cast<Block**>(payload()); }
    std::uintptr_t end() const { return reinterpret_cast<std::uintptr_t>(this) + std::uintptr_t(size); }
};

int ArenaHeap::class_of(std::size_t total) noexcept {
    if (total <= 512) return int(total / 16) - 2; // 32 .. 512 -> 0 .. 30
    // (2^k, 2^(k+1)] in four steps of 2^(k-2), k = 9 .. 15
    const int k = bit_width_minus_one(total - 1);
    const std::size_t low = std::size_t(1) << k;
    const std::size_t step = low >> 2;
    const int sub = int((total - low + step - 1) / step); // 1 .. 4
    return 31 + (k - 9) * 4 + (sub - 1);
}

std::size_t ArenaHeap::class_size(int cls) noexcept {
    if (cls <= 30) return std::size_t(cls + 2) * 16;
    const int k = 9 + (cls - 31) / 4;
    const int sub = (cls - 31) % 4 + 1;
    const std::size_t low = std::size_t(1) << k;
    return low + std::size_t(sub) * (low >> 2);
}

ArenaHeap* ArenaHeap::create(void* base, std::size_t bytes) {
    auto* heap = new (base) ArenaHeap();
    heap->restart(bytes);
    // (The class table's ends.)
    if (class_of(32) != 0 || class_of(512) != 30 || class_of(513) != 31 || class_size(31) != 640 || class_of(kSmallLimit) != kSmallClasses - 1 ||
        class_size(kSmallClasses - 1) != kSmallLimit)
        heap->fault("class table", nullptr);
    return heap;
}

void ArenaHeap::restart(std::size_t bytes) noexcept {
    // (A reset keeps the region's first page in place, state_arena_win.cpp.)
    static_assert(sizeof(ArenaHeap) <= 4096);
    const auto start = reinterpret_cast<std::uintptr_t>(this);
    magic_ = kHeapMagic;
    base_ = start;
    first_ = round_up(start + sizeof(ArenaHeap), 64);
    limit_ = start + bytes;
    top_ = first_;
    peak_ = first_;
    for (Block*& list : small_) list = nullptr;
    large_ = nullptr;
    live_bytes_ = live_blocks_ = allocations_ = frees_ = 0;
    poison_ = false;
}

void ArenaHeap::fault(const char* what, const void* where) const noexcept {
    std::fprintf(stderr, "rollback arena heap fault: %s at %p (heap %p)\n", what, where, static_cast<const void*>(this));
    std::fflush(stderr);
    std::abort();
}

ArenaHeap::Block* ArenaHeap::take_top(std::size_t size) {
    if (top_ + size > limit_ || top_ + size < top_) return nullptr;
    auto* block = reinterpret_cast<Block*>(top_);
    top_ += size;
    if (top_ > peak_) peak_ = top_;
    return block;
}

void* ArenaHeap::allocate_plain(std::size_t bytes) {
    if (bytes > (std::size_t(1) << 40)) throw std::bad_alloc();
    const std::size_t total = round_up(bytes ? bytes : 1, 16) + kHeader;
    Block* block = nullptr;
    if (total <= kSmallLimit) {
        const int cls = class_of(total);
        if ((block = small_[cls]) != nullptr) {
            if (block->tag != kFree || block->cls != std::uint32_t(cls)) fault("small free list", block);
            small_[cls] = block->next();
        } else if ((block = take_top(class_size(cls))) != nullptr) {
            block->size = class_size(cls);
        } else {
            throw std::bad_alloc();
        }
        block->cls = std::uint32_t(cls);
    } else {
        const std::size_t size = round_up(total, kLargeGrain);
        Block** link = &large_;
        while (*link && (*link)->size < size) link = &(*link)->next();
        if ((block = *link) != nullptr) {
            if (block->tag != kFree || block->cls != kLargeClass) fault("large free list", block);
            if (block->size - size >= kLargeGrain) {
                auto* rest = reinterpret_cast<Block*>(reinterpret_cast<std::uintptr_t>(block) + size);
                rest->tag = kFree;
                rest->cls = kLargeClass;
                rest->size = block->size - size;
                rest->next() = block->next();
                *link = rest;
                block->size = size;
            } else {
                *link = block->next();
            }
        } else if ((block = take_top(size)) != nullptr) {
            block->size = size;
        } else {
            throw std::bad_alloc();
        }
        block->cls = kLargeClass;
    }
    block->tag = kUsed;
    live_bytes_ += block->size;
    ++live_blocks_;
    ++allocations_;
    return block->payload();
}

void* ArenaHeap::allocate(std::size_t bytes, std::size_t alignment) {
    if (alignment <= 16) return allocate_plain(bytes);
    if ((alignment & (alignment - 1)) != 0 || alignment > kLargeGrain) throw std::bad_alloc();
    auto* raw = static_cast<unsigned char*>(allocate_plain(bytes + alignment));
    const auto p = round_up(reinterpret_cast<std::uintptr_t>(raw) + kHeader, alignment);
    auto* redirect = reinterpret_cast<Block*>(p - kHeader);
    redirect->tag = kAligned;
    redirect->cls = 0;
    redirect->size = p - reinterpret_cast<std::uintptr_t>(raw);
    return reinterpret_cast<void*>(p);
}

void ArenaHeap::free_large(Block* block) noexcept {
    // Address order; merge with the neighbours; give the top back.
    Block* prev = nullptr;
    Block** link = &large_;
    while (*link && reinterpret_cast<std::uintptr_t>(*link) < reinterpret_cast<std::uintptr_t>(block)) {
        prev = *link;
        link = &(*link)->next();
    }
    Block* next = *link;
    block->next() = next;
    *link = block;
    if (next && block->end() == reinterpret_cast<std::uintptr_t>(next)) {
        block->size += next->size;
        block->next() = next->next();
        if (poison_) std::memset(next, kPoison, kHeader + sizeof(Block*));
    }
    if (prev && prev->end() == reinterpret_cast<std::uintptr_t>(block)) {
        prev->size += block->size;
        prev->next() = block->next();
        if (poison_) std::memset(block, kPoison, kHeader + sizeof(Block*));
        block = prev;
    }
    if (block->end() == top_) {
        // (Unlink it: it is the last entry of the address-ordered list.)
        Block** at = &large_;
        while (*at != block) at = &(*at)->next();
        *at = block->next();
        top_ = reinterpret_cast<std::uintptr_t>(block);
    }
}

void ArenaHeap::deallocate(void* pointer) noexcept {
    if (!pointer) return;
    auto* block = reinterpret_cast<Block*>(static_cast<unsigned char*>(pointer) - kHeader);
    if (block->tag == kAligned) {
        pointer = static_cast<unsigned char*>(pointer) - block->size;
        block = reinterpret_cast<Block*>(static_cast<unsigned char*>(pointer) - kHeader);
    }
    if (block->tag == kFree) fault("double free", pointer);
    if (block->tag != kUsed) fault("free of a pointer that is no block", pointer);
    if (reinterpret_cast<std::uintptr_t>(block) < first_ || block->end() > top_) fault("block outside the heap", pointer);
    live_bytes_ -= block->size;
    --live_blocks_;
    ++frees_;
    block->tag = kFree;
    if (poison_) std::memset(block->payload(), kPoison, std::size_t(block->size) - kHeader);
    if (block->cls == kLargeClass) {
        free_large(block);
    } else {
        if (block->cls >= std::uint32_t(kSmallClasses)) fault("block class", pointer);
        block->next() = small_[block->cls];
        small_[block->cls] = block;
    }
}

ArenaHeap::BlockInfo ArenaHeap::block_at(std::uintptr_t at) const noexcept {
    const auto* block = reinterpret_cast<const Block*>(at);
    return {block->end(), at + kHeader, block->tag == kUsed};
}

ArenaHeap::Stats ArenaHeap::stats() const noexcept {
    Stats s;
    s.top_bytes = top_ - base_;
    s.live_bytes = live_bytes_;
    s.live_blocks = live_blocks_;
    s.allocations = allocations_;
    s.frees = frees_;
    return s;
}

bool ArenaHeap::validate(char* why, std::size_t why_size) const noexcept {
    auto fail = [&](const char* what, std::uintptr_t at) {
        std::snprintf(why, why_size, "%s at +0x%llx", what, static_cast<unsigned long long>(at - first_));
        return false;
    };
    if (magic_ != kHeapMagic) return fail("heap magic", first_);
    std::uint64_t used = 0, used_bytes = 0, free_blocks = 0;
    for (std::uintptr_t at = first_; at < top_;) {
        const auto* block = reinterpret_cast<const Block*>(at);
        if (block->size < 32 || block->size % 16 != 0 || at + block->size > top_) return fail("block size", at);
        if (block->tag == kUsed) {
            ++used;
            used_bytes += block->size;
        } else if (block->tag == kFree) {
            ++free_blocks;
            if (poison_) {
                // The payload after the free list link; of a large block its first and last 4 KiB.
                const auto* bytes = reinterpret_cast<const unsigned char*>(at) + kHeader + sizeof(Block*);
                const std::size_t n = std::size_t(block->size) - kHeader - sizeof(Block*);
                const std::size_t head = n < 4096 ? n : 4096;
                for (std::size_t i = 0; i < head; ++i)
                    if (bytes[i] != kPoison) return fail("write into a freed block", at + kHeader + sizeof(Block*) + i);
                for (std::size_t i = n > 4096 ? n - 4096 : head; i < n; ++i)
                    if (bytes[i] != kPoison) return fail("write into a freed block", at + kHeader + sizeof(Block*) + i);
            }
        } else {
            return fail("block tag", at);
        }
        at += block->size;
    }
    if (used != live_blocks_ || used_bytes != live_bytes_) return fail("live counters", top_);
    std::uint64_t listed = 0;
    for (int c = 0; c < kSmallClasses; ++c)
        for (const Block* b = small_[c]; b; b = const_cast<Block*>(b)->next()) {
            if (b->tag != kFree || b->cls != std::uint32_t(c)) return fail("small free list entry", reinterpret_cast<std::uintptr_t>(b));
            if (++listed > free_blocks) return fail("free list longer than the free blocks", reinterpret_cast<std::uintptr_t>(b));
        }
    for (const Block* b = large_; b; b = const_cast<Block*>(b)->next()) {
        if (b->tag != kFree || b->cls != kLargeClass) return fail("large free list entry", reinterpret_cast<std::uintptr_t>(b));
        if (++listed > free_blocks) return fail("free list longer than the free blocks", reinterpret_cast<std::uintptr_t>(b));
    }
    if (listed != free_blocks) return fail("free blocks missing from the lists", top_);
    return true;
}

void register_heap(ArenaHeap* heap) noexcept {
    for (auto& slot : g_heaps) {
        ArenaHeap* expected = nullptr;
        if (slot.compare_exchange_strong(expected, heap)) return;
    }
    std::fprintf(stderr, "rollback arena: too many heaps\n");
    std::abort();
}

void unregister_heap(ArenaHeap* heap) noexcept {
    for (auto& slot : g_heaps) {
        ArenaHeap* expected = heap;
        if (slot.compare_exchange_strong(expected, nullptr)) return;
    }
}

ArenaHeap* find_heap(const void* pointer) noexcept {
    for (auto& slot : g_heaps)
        if (ArenaHeap* heap = slot.load(std::memory_order_acquire); heap && heap->owns(pointer)) return heap;
    return nullptr;
}

} // namespace dw4::rollback
