#pragma once

// Detectors for state that escapes the rollback arena (docs/SEAMLESS.md
// 6.13.6, the contract). A restore only brings back what lives in the arena,
// so three things must never happen while an ArenaScope is open, and nothing
// in the restored state itself would show them:
//  - host (CRT) memory is freed: the restore brings the freed pointer back
//    (note_foreign_free, called by src/rollback/arena_new.cpp);
//  - a function-local static is built: the memory its constructor takes goes
//    back to the arena while the static keeps it (static_epoch,
//    statics_built_since);
//  - anything outside the arena keeps a pointer into it (RootScan: the
//    executable's writable data, the calling thread's thread_local block, the
//    process heap). After a restore such a pointer may lead to a free block or
//    beyond the heap's top.
// Used by the detectors of the game (arena_guard.cpp) and by the probe
// (tests/rollback_probe.cpp). The scans are conservative: any
// aligned 8-byte value inside the arena counts as a pointer. The stack and the
// registers are not scanned (between scopes only the caller itself runs).
// All of it on Windows (supported()). On Android the count of foreign frees,
// and of the scans the one of the library's own static data
// (data_supported()): no stacks, no static epoch, and neither the thread's
// block nor the heap is read.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dw4::rollback {

class ArenaHeap;

namespace escape {

bool supported() noexcept;
bool data_supported() noexcept;

// ---- host memory freed while an arena scope is open
struct ForeignFree {
    static constexpr int kDepth = 24;
    void* frames[kDepth];
    unsigned depth;
    std::uint64_t count;
};
// (Called by operator delete: no allocation.)
void note_foreign_free(const void* pointer) noexcept;
std::uint64_t foreign_frees() noexcept;
// The distinct stacks seen so far (at most 32 are kept).
std::vector<ForeignFree> foreign_free_stacks();

// ---- the host blocks, for the root scan
// While on, operator delete wipes the host blocks it frees: a new owner that
// leaves a part of its block unwritten (a vector's spare capacity) would
// otherwise show the pointers of the old one to the scan. And operator new
// notes who asked for a block, so that a report can name its owner.
void follow_host_blocks(bool on) noexcept;
bool following() noexcept;
// (Called by operator new and delete: no allocation. Windows only.)
void note_host_block(const void* block) noexcept;
void forget_host_block(const void* block) noexcept;
// Who made the block at this address: the innermost callers' frames; empty when
// it came from malloc itself, was made before, or its place was taken by another
// (a fixed table: the latest of two blocks with one place stays).
std::vector<const void*> host_block_stack(std::uintptr_t block);

// ---- what finished calls leave on the stack
// Zeroes the calling thread's stack below the caller. The engine's finished
// frames are full of its pointers, and a later host call that copies an object
// with unwritten parts (padding, the unused bytes of an optional, SDL's event
// entries) takes them into the heap, where the root scan would find them.
// (Windows only.)
void wipe_dead_stack() noexcept;

// ---- function-local statics
// Changes whenever a guarded function-local static has been built (vcruntime's
// _Init_global_epoch; statics without a guard, constant-initialised ones, do
// not count: the root scan covers those).
int static_epoch() noexcept;
// The guard variables of the statics built since `epoch`.
std::vector<const void*> statics_built_since(int epoch);

// ---- pointers from outside into the arena
struct Root {
    enum class From { data, tls, heap };
    enum class To { live, free_block, beyond_top };
    From from{};
    To to{};
    std::uintptr_t at{};        // the address that holds the pointer
    std::uintptr_t offset{};    // the same as one can name it: data: the address; tls: in the thread's block; heap: in the block
    std::uintptr_t block{};     // heap: the start of the block that holds it
    std::size_t block_size{};   // heap: its size
    std::size_t target{};       // offset in the arena
    std::size_t target_block{}; // live: the offset of the block's payload
};

class RootScan {
public:
    explicit RootScan(const ArenaHeap& heap);
    // A range whose content is stale by design (cleared draw lists).
    void skip(const void* begin, std::size_t bytes);
    // Every pointer into the arena, or only those in the executable's data
    // and the thread's block (quick). Allocates host memory: call it with no
    // scope open. More than kMost hits are counted, not listed.
    std::vector<Root> run(bool with_heap = true);
    std::uint64_t overflow() const { return overflow_; }
    // Bytes the last run read.
    std::uint64_t scanned() const { return scanned_; }

private:
    static constexpr std::size_t kMost = 65536;
    struct Range {
        std::uintptr_t begin, end;
    };
    void words(std::uintptr_t begin, std::uintptr_t end, Root::From from, std::uintptr_t block, std::size_t block_size);
    bool skipped(std::uintptr_t begin, std::uintptr_t end) const;
    const ArenaHeap& heap_;
    std::vector<Range> skips_;
    std::vector<Root> found_;
    std::uint64_t overflow_ = 0, scanned_ = 0;
};

// ---- static data a trial changed
// The restore does not bring the executable's own data back; what a
// mispredicted run changed there stays (a generator, a counter, a memo). A
// byte comparison of the writable sections shows it.
class DataWatch {
public:
    void take();
    // The 8-byte words that differ from take()'s copy.
    std::vector<const void*> changed() const;
    // The copy itself (after the first take() it stays where it is): it repeats
    // what the static data held, a root scan leaves it out.
    const void* copy() const { return copy_.data(); }
    std::size_t copy_bytes() const { return copy_.size(); }

private:
    std::vector<std::byte> copy_;
};

// Names. dbghelp keeps its tables in the process heap, where a root scan would
// read them: ask for names only after the scans, then call names_done().
void names_done();
// The name of the function or variable at `address` (without the offset), or
// its offset in the image; a static's guard, which has no name of its own
// ($TSS0), with both.
std::string symbol(const void* address);
// The class of an object with virtual functions, by the name of its vtable; ""
// when its first word leads to no vtable of the executable, or without names.
std::string class_name(const void* object);
// "function+0x12" or "variable+0x8" of the executable (names need the
// program's PDB), else its offset in the image.
std::string describe(const void* address);
std::string describe(Root::From from, Root::To to, std::uintptr_t offset, std::size_t block_size);

} // namespace escape
} // namespace dw4::rollback
