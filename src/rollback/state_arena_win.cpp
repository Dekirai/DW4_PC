// The Windows backend of the rollback state arena (state_arena.hpp):
// VirtualAlloc with MEM_WRITE_WATCH for the live region, a second committed
// region of the same size as the full shadow, GetWriteWatch with reset to
// find the written pages. The kernel reports pages a ReadFile fills like user
// writes (docs/SEAMLESS.md 6.13.1, the `ww` probe), so file reads into engine
// buffers are tracked too.
#include "state_arena.hpp"
#include "arena_heap.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

namespace dw4::rollback {

namespace {

class WinStateArena final : public StateArena {
public:
    WinStateArena(std::size_t bytes, std::uintptr_t preferred) {
        const HostHeapScope host;
        SYSTEM_INFO info{};
        GetSystemInfo(&info);
        page_ = info.dwPageSize;
        size_ = (bytes + page_ - 1) / page_ * page_;
        void* live = nullptr;
        if (preferred)
            live = VirtualAlloc(reinterpret_cast<void*>(preferred), size_, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
        if (!live) live = VirtualAlloc(nullptr, size_, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
        if (!live) throw std::runtime_error("rollback arena: VirtualAlloc of the region failed (" + std::to_string(GetLastError()) + ")");
        shadow_ = static_cast<std::byte*>(VirtualAlloc(nullptr, size_, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!shadow_) {
            VirtualFree(live, 0, MEM_RELEASE);
            throw std::runtime_error("rollback arena: VirtualAlloc of the shadow failed");
        }
        base_ = static_cast<std::byte*>(live);
        written_.resize(page_count());
        first_reads_.resize(page_count());
        zeros_.resize(page_);
        dirty_bits_.assign((page_count() + 63) / 64, 0);
        dirty_.reserve(page_count());
        last_.reserve(page_count());
        shadow_seen_.assign(page_count(), 0);
        heap_ = ArenaHeap::create(base_, size_);
        register_heap(heap_);
    }
    ~WinStateArena() override {
        unregister_heap(heap_);
        VirtualFree(base_, 0, MEM_RELEASE);
        VirtualFree(shadow_, 0, MEM_RELEASE);
    }

    std::size_t collect() override {
        ULONG_PTR count = ULONG_PTR(written_.size());
        ULONG granularity = 0;
        if (GetWriteWatch(WRITE_WATCH_FLAG_RESET, base_, size_, written_.data(), &count, &granularity) != 0)
            throw std::runtime_error("rollback arena: GetWriteWatch failed");
        last_.clear();
        // The first read of a demand-zero page can show up in the write watch.
        // A sweep of unused memory would put the entire reservation into the
        // shadow and every subsequent guard comparison. Keep every page ever
        // used by the heap (even a peak since rolled back), every marked page
        // and the 256-page margin of differing_pages() under the usual rules.
        const std::size_t peak = (std::size_t(heap_->peak_bytes()) + page_ - 1) / page_;
        peak_pages_ = std::max(peak_pages_, peak);
        const std::size_t protected_pages = std::max(peak_pages_, highest_ + 1) + 256;
        for (ULONG_PTR i = 0; i < count; ++i) {
            const std::size_t page = std::size_t(static_cast<std::byte*>(written_[i]) - base_) / page_;
            // Beyond that, only the first report of a still entirely zero
            // page is ambiguous. Compare against a separate zero page: reading
            // the shadow here would itself bring its unused pages into memory.
            if (page >= protected_pages && !first_reads_[page] && std::memcmp(written_[i], zeros_.data(), page_) == 0) {
                first_reads_[page] = 1;
                read_end_ = std::max(read_end_, page + 1);
                continue;
            }
            last_.push_back(std::uint32_t(page));
            mark(page);
        }
        return last_.size();
    }

    void reset() override {
        check_no_scope();
        const HostHeapScope host;
        // Give back the pages first read beyond the heap as well.
        collect();
        const std::size_t used = std::min(page_count(), std::max({highest_ + 1, peak_pages_, read_end_}));
        // The first page holds the heap's own fields and is never taken away:
        // another thread's operator delete reads them (find_heap) at any time.
        // A throw leaves highest_ as it is, so that the next reset covers the
        // same pages again.
        highest_ = used - 1;
        if (used > 1) renew(base_ + page_, (used - 1) * page_);
        renew(shadow_, used * page_);
        ResetWriteWatch(base_, size_);
        // (Writes to the first page from here on: the first commit copies it.)
        heap_->restart(size_);
        std::memset(base_ + sizeof(ArenaHeap), 0, page_ - sizeof(ArenaHeap));
        std::fill(first_reads_.begin(), first_reads_.end(), std::uint8_t(0));
        peak_pages_ = read_end_ = 0;
        start_over();
    }

    std::pair<const void*, std::size_t> own_addresses() const override { return {written_.data(), written_.size() * sizeof(void*)}; }

    void begin_epoch() override { (void)commit(); }

    std::size_t restore() override {
        collect();
        for (const auto page : dirty_) std::memcpy(base_ + std::size_t(page) * page_, shadow_ + std::size_t(page) * page_, page_);
        // (The copies above are writes too.)
        ResetWriteWatch(base_, size_);
        const std::size_t n = dirty_.size();
        clear_dirty();
        restore_externals();
        return n;
    }

    std::size_t commit() override {
        collect();
        for (const auto page : dirty_) {
            std::memcpy(shadow_ + std::size_t(page) * page_, base_ + std::size_t(page) * page_, page_);
            if (!shadow_seen_[page]) {
                shadow_seen_[page] = 1;
                ++shadow_touched_;
            }
        }
        const std::size_t n = dirty_.size();
        clear_dirty();
        save_externals();
        return n;
    }

protected:
    void drop_writes() override { ResetWriteWatch(base_, size_); }

private:
    // Gives the pages' memory back and puts fresh ones in their place, which
    // read zero. (The reservation stays, and with it the write watch.)
    static void renew(std::byte* at, std::size_t bytes) {
        if (!VirtualFree(at, bytes, MEM_DECOMMIT)) throw std::runtime_error("rollback arena: giving memory back failed (" + std::to_string(GetLastError()) + ")");
        if (!VirtualAlloc(at, bytes, MEM_COMMIT, PAGE_READWRITE))
            throw std::runtime_error("rollback arena: VirtualAlloc of the emptied pages failed (" + std::to_string(GetLastError()) + ")");
    }

    std::vector<void*> written_; // (GetWriteWatch's page addresses)
    std::vector<std::uint8_t> first_reads_;
    std::vector<std::byte> zeros_;
    std::size_t peak_pages_ = 0, read_end_ = 0;
};

} // namespace

std::unique_ptr<StateArena> StateArena::create(std::size_t bytes, std::uintptr_t preferred_base) {
    const HostHeapScope host;
    return std::make_unique<WinStateArena>(bytes, preferred_base);
}

} // namespace dw4::rollback
