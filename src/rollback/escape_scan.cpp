// The detectors for state that escapes the rollback arena (escape_scan.hpp).
#include "escape_scan.hpp"
#include "arena_heap.hpp"
#include "dw4/host_alloc.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <iomanip>
#include <iterator>
#include <sstream>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// (after windows.h)
#include <dbghelp.h>
#include <intrin.h>

// vcruntime's thread_safe_statics.cpp: bumped each time a guarded static has
// been built; the static's guard then holds the new value.
extern "C" int _Init_global_epoch;
extern "C" unsigned long _tls_index;
extern "C" const IMAGE_TLS_DIRECTORY64 _tls_used;
extern "C" IMAGE_DOS_HEADER __ImageBase;
#elif defined(__linux__)
#include <dlfcn.h>
#include <link.h>
#endif

namespace dw4::rollback::escape {

namespace {
constexpr std::size_t kStacks = 32;
ForeignFree g_stacks[kStacks]{};
std::size_t g_stack_count = 0;
std::uint64_t g_foreign = 0;
std::atomic<bool> g_follow{false};

#ifdef _WIN32
// Who made the host blocks: a table by the block's address, never given back (a
// thread may still be writing into it).
struct Made {
    static constexpr int kDepth = 14;
    std::atomic<std::uintptr_t> block{0}; // (0 while the frames are written)
    void* frames[kDepth]{};
    unsigned depth = 0;
};
constexpr unsigned kMadeBits = 18; // (32 MB, touched as it fills)
std::atomic<Made*> g_made{nullptr};
Made& made_at(Made* table, std::uintptr_t block) { return table[(block >> 4) * 0x9E3779B97F4A7C15ull >> (64 - kMadeBits)]; }
#endif

std::string hex(std::uint64_t v) {
    std::ostringstream o;
    o << "0x" << std::hex << v;
    return o.str();
}

#ifdef _WIN32
// The writable sections of the executable (.data with .bss; with a static CRT
// the CRT's own data too).
template <class F> void each_data_section(F&& f) {
    const auto base = reinterpret_cast<std::uintptr_t>(&__ImageBase);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + std::uintptr_t(__ImageBase.e_lfanew));
    const auto* section = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section)
        if (section->Characteristics & IMAGE_SCN_MEM_WRITE)
            f(base + section->VirtualAddress, base + section->VirtualAddress + section->Misc.VirtualSize);
}

std::pair<std::uintptr_t, std::uintptr_t> tls_block() {
    // (gs:[0x58] is the TEB's ThreadLocalStoragePointer.)
    const auto* blocks = reinterpret_cast<const std::uintptr_t*>(__readgsqword(0x58));
    const std::uintptr_t begin = blocks[_tls_index];
    return {begin, begin + std::uintptr_t(_tls_used.EndAddressOfRawData - _tls_used.StartAddressOfRawData) + _tls_used.SizeOfZeroFill};
}

// (One thread uses these.)
int g_symbols = 0; // 0: not loaded, 1: loaded, -1: failed
bool symbols() {
    if (!g_symbols) g_symbols = [] {
        // (Deferred: only the modules that are asked about, not the graphics driver's.)
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS);
        char folder[MAX_PATH] = {};
        const DWORD n = GetModuleFileNameA(nullptr, folder, MAX_PATH);
        for (DWORD i = n; i > 0; --i)
            if (folder[i - 1] == '\\') {
                folder[i - 1] = 0;
                break;
            }
        // (The program's folder only: no symbol server.)
        return SymInitialize(GetCurrentProcess(), folder, TRUE) != FALSE;
    }() ? 1 : -1;
    return g_symbols > 0;
}
#elif defined(__linux__)
// The writable segments of the library this code is linked into (Android:
// libmain.so with the engine and the static C++ library; .data, .bss and the
// relocated constants).
struct Segments {
    std::uintptr_t self{};
    std::size_t n{};
    std::pair<std::uintptr_t, std::uintptr_t> range[16];
};
const Segments& segments() {
    static const Segments found = [] {
        Segments s;
        s.self = reinterpret_cast<std::uintptr_t>(&g_foreign);
        dl_iterate_phdr(
            [](dl_phdr_info* info, std::size_t, void* data) {
                auto& out = *static_cast<Segments*>(data);
                bool mine = false;
                for (int i = 0; i < info->dlpi_phnum; ++i) {
                    const auto& h = info->dlpi_phdr[i];
                    const std::uintptr_t begin = info->dlpi_addr + h.p_vaddr;
                    mine |= h.p_type == PT_LOAD && out.self >= begin && out.self < begin + h.p_memsz;
                }
                if (!mine) return 0;
                for (int i = 0; i < info->dlpi_phnum; ++i) {
                    const auto& h = info->dlpi_phdr[i];
                    if (h.p_type != PT_LOAD || !(h.p_flags & PF_W) || !(h.p_flags & PF_R) || out.n == std::size(out.range)) continue;
                    const std::uintptr_t begin = info->dlpi_addr + h.p_vaddr;
                    out.range[out.n++] = {begin, begin + h.p_memsz};
                }
                return 1;
            },
            &s);
        return s;
    }();
    return found;
}
template <class F> void each_data_section(F&& f) {
    const auto& s = segments();
    for (std::size_t i = 0; i < s.n; ++i) f(s.range[i].first, s.range[i].second);
}
#endif
} // namespace

bool supported() noexcept {
#ifdef _WIN32
    return true;
#else
    return false;
#endif
}

bool data_supported() noexcept {
#if defined(_WIN32) || defined(__linux__)
    return true;
#else
    return false;
#endif
}

void note_foreign_free(const void*) noexcept {
    ++g_foreign;
#ifdef _WIN32
    ForeignFree now{};
    now.depth = CaptureStackBackTrace(1, ForeignFree::kDepth, now.frames, nullptr);
    for (std::size_t i = 0; i < g_stack_count; ++i)
        if (g_stacks[i].depth == now.depth && std::memcmp(g_stacks[i].frames, now.frames, sizeof(now.frames)) == 0) {
            ++g_stacks[i].count;
            return;
        }
    if (g_stack_count < kStacks) {
        now.count = 1;
        g_stacks[g_stack_count++] = now;
    }
#endif
}

std::uint64_t foreign_frees() noexcept { return g_foreign; }

std::vector<ForeignFree> foreign_free_stacks() { return {g_stacks, g_stacks + g_stack_count}; }

void follow_host_blocks(bool on) noexcept {
#ifdef _WIN32
    // (No block of the process heap: a root scan would read it.)
    if (on && !g_made.load(std::memory_order_acquire))
        g_made.store(static_cast<Made*>(VirtualAlloc(nullptr, sizeof(Made) << kMadeBits, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)), std::memory_order_release);
#endif
    g_follow.store(on, std::memory_order_release);
}
bool following() noexcept { return g_follow.load(std::memory_order_acquire); }

void note_host_block(const void* block) noexcept {
#ifdef _WIN32
    Made* const table = g_made.load(std::memory_order_acquire);
    if (!table) return;
    const auto at = reinterpret_cast<std::uintptr_t>(block);
    Made& made = made_at(table, at);
    made.block.store(0, std::memory_order_release);
    made.depth = CaptureStackBackTrace(2, Made::kDepth, made.frames, nullptr);
    made.block.store(at, std::memory_order_release);
#else
    (void)block;
#endif
}

void forget_host_block(const void* block) noexcept {
#ifdef _WIN32
    if (Made* const table = g_made.load(std::memory_order_acquire)) {
        auto at = reinterpret_cast<std::uintptr_t>(block);
        made_at(table, at).block.compare_exchange_strong(at, 0, std::memory_order_acq_rel);
    }
#else
    (void)block;
#endif
}

std::vector<const void*> host_block_stack(std::uintptr_t block) {
    std::vector<const void*> frames;
#ifdef _WIN32
    if (Made* const table = g_made.load(std::memory_order_acquire); table && block)
        if (const Made& made = made_at(table, block); made.block.load(std::memory_order_acquire) == block) frames.assign(made.frames, made.frames + made.depth);
#else
    (void)block;
#endif
    return frames;
}

#ifdef _WIN32
// (A leaf with next to no locals: the memory from the stack's committed end up
// to this small frame belongs to nobody.)
__declspec(noinline) void wipe_dead_stack() noexcept {
    constexpr std::uintptr_t kOwnFrame = 128;
    const auto low = reinterpret_cast<std::uintptr_t>(reinterpret_cast<const NT_TIB*>(NtCurrentTeb())->StackLimit);
    const auto high = (reinterpret_cast<std::uintptr_t>(_AddressOfReturnAddress()) - kOwnFrame) & ~std::uintptr_t(7);
    if (low < high) __stosq(reinterpret_cast<unsigned long long*>(low), 0, (high - low) / 8);
}
#else
void wipe_dead_stack() noexcept {}
#endif

int static_epoch() noexcept {
#ifdef _WIN32
    return _Init_global_epoch;
#else
    return 0;
#endif
}

std::vector<const void*> statics_built_since(int epoch) {
    std::vector<const void*> guards;
#ifdef _WIN32
    const int now = _Init_global_epoch;
    each_data_section([&](std::uintptr_t begin, std::uintptr_t end) {
        for (auto at = (begin + 3) & ~std::uintptr_t(3); at + 4 <= end; at += 4) {
            const auto* p = reinterpret_cast<const int*>(at);
            // (Epochs count up from INT_MIN; only guards hold such values, and the counter itself.)
            if (*p > epoch && *p <= now && p != &_Init_global_epoch) guards.push_back(p);
        }
    });
#else
    (void)epoch;
#endif
    return guards;
}

RootScan::RootScan(const ArenaHeap& heap) : heap_(heap) {}

void RootScan::skip(const void* begin, std::size_t bytes) {
    const auto b = reinterpret_cast<std::uintptr_t>(begin);
    skips_.push_back({b, b + bytes});
}

bool RootScan::skipped(std::uintptr_t begin, std::uintptr_t end) const {
    for (const auto& s : skips_)
        if (begin < s.end && end > s.begin) return true;
    return false;
}

void RootScan::words(std::uintptr_t begin, std::uintptr_t end, Root::From from, std::uintptr_t block, std::size_t block_size) {
    begin = (begin + 7) & ~std::uintptr_t(7);
    end &= ~std::uintptr_t(7);
    if (begin >= end) return;
    scanned_ += end - begin;
    const std::uintptr_t first = heap_.first_address(), span = heap_.limit_address() - first;
    for (auto at = begin; at < end; at += 8) {
        const std::uintptr_t value = *reinterpret_cast<const std::uintptr_t*>(at);
        if (value - first >= span) continue;
        if (skipped(at, at + 8)) continue;
        // (No growth: the process heap may be locked and walked right now.)
        if (found_.size() == found_.capacity()) {
            ++overflow_;
            continue;
        }
        Root r;
        r.from = from;
        r.at = at;
        r.offset = from == Root::From::data ? at : at - block;
        r.block = block;
        r.block_size = block_size;
        r.target = value; // (made an offset by run())
        found_.push_back(r);
    }
}

std::vector<Root> RootScan::run(bool with_heap) {
    found_.clear();
    found_.reserve(kMost);
    overflow_ = scanned_ = 0;
#ifdef _WIN32
    const auto own = reinterpret_cast<std::uintptr_t>(found_.data());
    skips_.push_back({own, own + found_.capacity() * sizeof(Root)});
    each_data_section([&](std::uintptr_t begin, std::uintptr_t end) { words(begin, end, Root::From::data, 0, 0); });
    const auto [tls_begin, tls_end] = tls_block();
    words(tls_begin, tls_end, Root::From::tls, tls_begin, 0);
    if (with_heap) {
        // (The static CRT's heap is the process heap.)
        const HANDLE heap = GetProcessHeap();
        HeapLock(heap);
        PROCESS_HEAP_ENTRY e{};
        while (HeapWalk(heap, &e)) {
            if (!(e.wFlags & PROCESS_HEAP_ENTRY_BUSY)) continue;
            const auto begin = reinterpret_cast<std::uintptr_t>(e.lpData);
            if (begin == own || host_scratch(e.lpData)) continue;
            words(begin, begin + e.cbData, Root::From::heap, begin, e.cbData);
        }
        HeapUnlock(heap);
    }
    skips_.pop_back();
#else
    (void)with_heap;
#ifdef __linux__
    each_data_section([&](std::uintptr_t begin, std::uintptr_t end) { words(begin, end, Root::From::data, 0, 0); });
#endif
#endif
    // Where the pointers lead: one walk over the arena's blocks for all of them.
    std::sort(found_.begin(), found_.end(), [](const Root& a, const Root& b) { return a.target < b.target; });
    std::size_t i = 0;
    const std::uintptr_t base = heap_.base_address();
    heap_.each_block([&](std::uintptr_t, std::uintptr_t end, bool used, std::uintptr_t payload) {
        // (A block's first bytes are its header, so a pointer exactly at `end` is this block's one-past-the-end.)
        for (; i < found_.size() && found_[i].target <= end; ++i) {
            found_[i].to = used ? Root::To::live : Root::To::free_block;
            found_[i].target_block = payload - base;
        }
        return i < found_.size();
    });
    for (; i < found_.size(); ++i) found_[i].to = Root::To::beyond_top;
    for (auto& r : found_) r.target -= base;
    std::sort(found_.begin(), found_.end(), [](const Root& a, const Root& b) { return a.at < b.at; });
    return std::vector<Root>(found_.begin(), found_.end());
}

void DataWatch::take() {
#if defined(_WIN32) || defined(__linux__)
    std::size_t bytes = 0;
    each_data_section([&](std::uintptr_t begin, std::uintptr_t end) { bytes += end - begin; });
    copy_.resize(bytes);
    std::size_t at = 0;
    each_data_section([&](std::uintptr_t begin, std::uintptr_t end) {
        std::memcpy(copy_.data() + at, reinterpret_cast<const void*>(begin), end - begin);
        at += end - begin;
    });
#endif
}

std::vector<const void*> DataWatch::changed() const {
    std::vector<const void*> words;
#if defined(_WIN32) || defined(__linux__)
    std::size_t at = 0;
    each_data_section([&](std::uintptr_t begin, std::uintptr_t end) {
        for (std::uintptr_t p = begin; p + 8 <= end; p += 8)
            if (std::memcmp(copy_.data() + at + (p - begin), reinterpret_cast<const void*>(p), 8) != 0) words.push_back(reinterpret_cast<const void*>(p));
        at += end - begin;
    });
#endif
    return words;
}

void names_done() {
#ifdef _WIN32
    if (g_symbols > 0) SymCleanup(GetCurrentProcess());
    g_symbols = 0;
#endif
}

std::string symbol(const void* address) {
    std::string text = describe(address);
    const auto open = text.find(" ("), plus = text.rfind("+0x");
    if (open == std::string::npos || plus == std::string::npos || plus < open) return text;
    std::string name = text.substr(open + 2, plus - open - 2);
    if (name.rfind("$TSS", 0) == 0) name += " at " + text.substr(0, open);
    return name;
}

std::string class_name(const void* object) {
#ifdef _WIN32
    const auto table = *static_cast<const std::uintptr_t*>(object), base = reinterpret_cast<std::uintptr_t>(&__ImageBase);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + std::uintptr_t(__ImageBase.e_lfanew));
    if (table - base >= nt->OptionalHeader.SizeOfImage) return {};
    // ("dw4::engine::SoundManager::`vftable'+0x0")
    const std::string text = describe(reinterpret_cast<const void*>(table));
    const auto open = text.find(" ("), end = text.find("::`vftable'");
    if (open == std::string::npos || end == std::string::npos || end < open || !text.ends_with("+0x0)")) return {};
    return text.substr(open + 2, end - open - 2);
#else
    (void)object;
    return {};
#endif
}

std::string describe(const void* address) {
#ifdef _WIN32
    const auto at = reinterpret_cast<std::uintptr_t>(address), base = reinterpret_cast<std::uintptr_t>(&__ImageBase);
    std::string text = "image+" + hex(at - base);
    if (symbols()) {
        alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 512] = {};
        auto* info = reinterpret_cast<SYMBOL_INFO*>(buffer);
        info->SizeOfStruct = sizeof(SYMBOL_INFO);
        info->MaxNameLen = 511;
        DWORD64 offset = 0;
        if (SymFromAddr(GetCurrentProcess(), at, &offset, info)) text += " (" + std::string(info->Name) + "+" + hex(offset) + ")";
    }
    return text;
#elif defined(__linux__)
    // (Offsets in the library, as llvm-symbolizer takes them; dladdr knows only exported names.)
    Dl_info info{};
    const auto at = reinterpret_cast<std::uintptr_t>(address);
    if (!dladdr(reinterpret_cast<const void*>(&g_foreign), &info) || at < reinterpret_cast<std::uintptr_t>(info.dli_fbase)) return hex(at);
    return "library+" + hex(at - reinterpret_cast<std::uintptr_t>(info.dli_fbase));
#else
    return hex(reinterpret_cast<std::uintptr_t>(address));
#endif
}

std::string describe(Root::From from, Root::To to, std::uintptr_t offset, std::size_t block_size) {
    std::string text;
    if (from == Root::From::data) text = "static data " + describe(reinterpret_cast<const void*>(offset));
    if (from == Root::From::tls) text = "thread_local +" + hex(offset);
    if (from == Root::From::heap) text = "host heap block of " + std::to_string(block_size) + " bytes +" + hex(offset);
    return text + (to == Root::To::live ? " -> live block" : to == Root::To::free_block ? " -> FREE block" : " -> BEYOND the top");
}

} // namespace dw4::rollback::escape
