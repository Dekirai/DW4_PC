// The Android backend of the rollback state arena (state_arena.hpp): memfd
// copy-on-write with a /proc/self/pagemap scan (docs/SEAMLESS.md 6.13.6). No signals, no handler: it works beside
// ART's sigchain and the crash handler, and kernel writes (read(2) into an
// engine buffer) are tracked like user writes.
//  - The shadow S (the last confirmed tick) is a memfd. W is a MAP_SHARED,
//    writable view of it; only commit() writes through W.
//  - The live region L (base()) is a MAP_PRIVATE view of the same memfd. A
//    first write to a page makes the kernel copy it (a copy-on-write fault):
//    from then on L holds a private anonymous page there, while every page
//    never written since the last restore or commit still maps S's page.
//  - collect() reads L's pagemap entries: a page that is present (bit 63) or
//    swapped (bit 62) and not a file page (bit 61) is a private copy, i.e.
//    written. Swapped private pages count too: zram may swap them out
//    between two scans.
//  - restore() drops the written pages (MADV_DONTNEED): L shows S again.
//  - commit() copies the written pages from L into S through W and then
//    drops them.
// The scan covers the arena heap's peak (ArenaHeap::peak_bytes), not the
// whole region: no page above the highest top was ever handed out.
// Huge pages stay off (MADV_NOHUGEPAGE): one write would copy 2 MB.
//
// Unlike Windows' write watch, pagemap has no reset: collect() reports the
// pages that became written since the last call, so a host write into a page
// the epoch has already written goes unseen. Right after a restore or commit
// every page is clean, so the probe's checks there see every write
// (collect_resets()).
//
// The price of the scheme is one copy-on-write fault per page and restore or
// commit: the pages a tick writes are nearly the same ones every time. With
// keep_hot(true) they stay private instead of being dropped: restore() copies
// them from S, commit() copies them to S when they differ. A page is kept once
// kHits of the last restores and commits (at most kWindow commits back) found
// it written, so a single long misprediction does not swell the set, and is
// dropped when kIdle commits in a row found it equal to S; a page only the
// predictions write is learned anew then. A copy costs a fraction of a fault.
// Off by default.
#include "state_arena.hpp"
#include "arena_heap.hpp"

#include <fcntl.h>
#include <linux/falloc.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <string>

#ifndef MADV_PAGEOUT
#define MADV_PAGEOUT 21
#endif

namespace dw4::rollback {

namespace {

constexpr std::uint64_t kPresent = std::uint64_t(1) << 63;
constexpr std::uint64_t kSwapped = std::uint64_t(1) << 62;
constexpr std::uint64_t kFilePage = std::uint64_t(1) << 61;

[[noreturn]] void fail(const char* what) {
    throw std::runtime_error(std::string("rollback arena: ") + what + " (errno " + std::to_string(errno) + ", " + std::strerror(errno) + ")");
}

// /proc/self/pagemap is mode 0400, and the files of a process that is not
// "dumpable" belong to root: an app that is not debuggable (a release build)
// is refused. The owner is checked when the file is opened, not when it is
// read, so the process is made dumpable for the time of the open() only (any
// process may do that to itself).
int open_pagemap() {
    const auto open_it = [] { return open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC); };
    int fd = open_it();
    if (fd >= 0 || errno != EACCES) return fd;
    const int dumpable = prctl(PR_GET_DUMPABLE, 0, 0, 0, 0);
    if (dumpable == 1 || prctl(PR_SET_DUMPABLE, 1, 0, 0, 0) != 0) {
        errno = EACCES;
        return -1;
    }
    fd = open_it();
    const int error = errno;
    // (2, readable by root only, cannot be set by a process: it becomes 0.)
    (void)prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    errno = error;
    return fd;
}

class AndroidStateArena final : public StateArena {
public:
    AndroidStateArena(std::size_t bytes, std::uintptr_t preferred) {
        const HostHeapScope host;
        page_ = std::size_t(sysconf(_SC_PAGESIZE));
        size_ = (bytes + page_ - 1) / page_ * page_;
        memfd_ = memfd_create("dw4_rollback_arena", MFD_CLOEXEC);
        if (memfd_ < 0) fail("memfd_create failed");
        if (ftruncate(memfd_, off_t(size_)) != 0) fail("ftruncate of the memfd failed");
        void* shadow = mmap(nullptr, size_, PROT_READ | PROT_WRITE, MAP_SHARED, memfd_, 0);
        if (shadow == MAP_FAILED) fail("mmap of the shared view failed");
        shadow_ = static_cast<std::byte*>(shadow);
        // (A hint, not MAP_FIXED: the same layout in every run where the address is free.)
        void* live = mmap(reinterpret_cast<void*>(preferred), size_, PROT_READ | PROT_WRITE, MAP_PRIVATE, memfd_, 0);
        if (live == MAP_FAILED) fail("mmap of the private view failed");
        base_ = static_cast<std::byte*>(live);
        (void)madvise(base_, size_, MADV_NOHUGEPAGE);
        (void)madvise(shadow_, size_, MADV_NOHUGEPAGE);
        pagemap_ = open_pagemap();
        if (pagemap_ < 0) fail("opening /proc/self/pagemap failed");
        entries_.resize(page_count());
        sorted_.reserve(page_count());
        dirty_bits_.assign((page_count() + 63) / 64, 0);
        dirty_.reserve(page_count());
        last_.reserve(page_count());
        shadow_seen_.assign(page_count(), 0);
        idle_.assign(page_count(), 0);
        hits_.assign(page_count(), 0);
        heap_ = ArenaHeap::create(base_, size_);
        register_heap(heap_);
    }
    ~AndroidStateArena() override {
        unregister_heap(heap_);
        munmap(base_, size_);
        munmap(shadow_, size_);
        close(pagemap_);
        close(memfd_);
    }

    std::size_t collect() override {
        // (The heap's state is in L: reading it maps S's page, which is no write.)
        const std::size_t peak = std::min(page_count(), std::size_t((heap_->peak_bytes() + page_ - 1) / page_));
        scan_pages_ = std::max(scan_pages_, peak);
        const std::size_t want = scan_pages_ * sizeof(std::uint64_t);
        const off_t offset = off_t(reinterpret_cast<std::uintptr_t>(base_) / page_ * sizeof(std::uint64_t));
        std::size_t got = 0;
        auto* into = reinterpret_cast<char*>(entries_.data());
        while (got < want) {
            const ssize_t n = pread(pagemap_, into + got, want - got, offset + off_t(got));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) fail("reading /proc/self/pagemap failed");
            got += std::size_t(n);
        }
        last_.clear();
        for (std::size_t page = 0; page < scan_pages_; ++page) {
            const std::uint64_t e = entries_[page];
            if (!(e & (kPresent | kSwapped)) || (e & kFilePage)) continue;
            if (e & kSwapped) ++swapped_seen_;
            if (dirty_bits_[page >> 6] & (std::uint64_t(1) << (page & 63))) continue;
            // (A page kept private since the last restore or commit: it may
            // have been written, nothing here can tell.)
            if (!idle_[page]) last_.push_back(std::uint32_t(page));
            mark(page);
        }
        return last_.size();
    }

    void reset() override {
        check_no_scope();
        const HostHeapScope host;
        // The first page holds the heap's own fields and is never taken away:
        // another thread's operator delete reads them (find_heap) at any time.
        // Written first, it is a private copy in L (the first commit takes it),
        // so S's page can be emptied under it.
        heap_->restart(size_);
        std::memset(base_ + sizeof(ArenaHeap), 0, page_ - sizeof(ArenaHeap));
        if (size_ > page_) {
            // L's private copies (swapped ones too), then S's memory: a hole in
            // the memfd reads zero through both views.
            if (madvise(base_ + page_, size_ - page_, MADV_DONTNEED) != 0) fail("MADV_DONTNEED of the live view failed");
            if (fallocate(memfd_, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, off_t(page_), off_t(size_ - page_)) != 0) fail("emptying the memfd failed");
        }
        std::memset(shadow_, 0, page_);
        std::fill(idle_.begin(), idle_.end(), std::uint8_t(0));
        std::fill(hits_.begin(), hits_.end(), std::uint8_t(0));
        commits_ = 0;
        scan_pages_ = 0;
        start_over();
    }

    bool collect_resets() const override { return false; }

    bool keep_hot(bool on) override {
        // (Off: the next restore or commit drops the kept pages with the rest.)
        keep_ = on;
        return true;
    }

    void begin_epoch() override { (void)commit(); }

    std::size_t restore() override {
        collect();
        sort_dirty();
        if (keep_) {
            std::size_t dropped = 0;
            for (const auto page : sorted_) {
                if (!keeps(page)) {
                    sorted_[dropped++] = page;
                    continue;
                }
                const std::size_t at = std::size_t(page) * page_;
                std::memcpy(base_ + at, shadow_ + at, page_);
            }
            sorted_.resize(dropped);
        }
        drop_sorted();
        const std::size_t n = dirty_.size();
        clear_dirty();
        restore_externals();
        return n;
    }

    std::size_t commit() override {
        collect();
        sort_dirty();
        std::size_t dropped = 0; // (keep_: the pages to drop, moved to the front)
        if (keep_ && ++commits_ % kWindow == 0) std::fill(hits_.begin(), hits_.end(), std::uint8_t(0));
        for (const auto page : sorted_) {
            const std::size_t at = std::size_t(page) * page_;
            if (keep_ && idle_[page] && std::memcmp(shadow_ + at, base_ + at, page_) == 0) {
                if (++idle_[page] > kIdle) sorted_[dropped++] = page;
                continue;
            }
            std::memcpy(shadow_ + at, base_ + at, page_);
            if (keep_) {
                if (keeps(page)) idle_[page] = 1;
                else sorted_[dropped++] = page;
            }
            if (!shadow_seen_[page]) {
                shadow_seen_[page] = 1;
                ++shadow_touched_;
            }
        }
        if (keep_) sorted_.resize(dropped);
        drop_sorted();
        const std::size_t n = dirty_.size();
        clear_dirty();
        save_externals();
        return n;
    }

    std::size_t page_out() override {
        // Both views: L's private copies go to swap, S's shared pages too.
        const std::size_t bytes = scan_pages_ * page_;
        if (!bytes) return 0;
        if (madvise(base_, bytes, MADV_PAGEOUT) != 0) fail("MADV_PAGEOUT of the live view failed");
        if (madvise(shadow_, bytes, MADV_PAGEOUT) != 0) fail("MADV_PAGEOUT of the shared view failed");
        return scan_pages_;
    }

private:
    // Whether a written page stays private (keep_).
    bool keeps(std::uint32_t page) {
        if (idle_[page]) return true;
        if (++hits_[page] < kHits) return false;
        hits_[page] = 0;
        idle_[page] = 1;
        return true;
    }
    void sort_dirty() {
        sorted_.assign(dirty_.begin(), dirty_.end());
        std::sort(sorted_.begin(), sorted_.end());
    }
    // MADV_DONTNEED over runs of consecutive pages: L shows S there again.
    void drop_sorted() {
        for (std::size_t i = 0; i < sorted_.size();) {
            std::size_t j = i + 1;
            while (j < sorted_.size() && sorted_[j] == sorted_[j - 1] + 1) ++j;
            if (madvise(base_ + std::size_t(sorted_[i]) * page_, (j - i) * page_, MADV_DONTNEED) != 0) fail("MADV_DONTNEED failed");
            std::fill(idle_.begin() + std::ptrdiff_t(sorted_[i]), idle_.begin() + std::ptrdiff_t(sorted_[i] + (j - i)), std::uint8_t(0));
            i = j;
        }
    }

    static constexpr std::uint8_t kIdle = 16, kHits = 4;
    static constexpr std::uint32_t kWindow = 8;
    int memfd_ = -1, pagemap_ = -1;
    bool keep_ = false;
    // Per page: 0 not kept; else 1 + the commits since it last differed from S.
    std::vector<std::uint8_t> idle_;
    std::vector<std::uint8_t> hits_; // (not kept: times found written in this window)
    std::uint32_t commits_ = 0;
    std::size_t scan_pages_ = 0;
    std::vector<std::uint64_t> entries_;
    std::vector<std::uint32_t> sorted_;
};

} // namespace

std::unique_ptr<StateArena> StateArena::create(std::size_t bytes, std::uintptr_t preferred_base) {
    const HostHeapScope host;
    return std::make_unique<AndroidStateArena>(bytes, preferred_base);
}

} // namespace dw4::rollback
