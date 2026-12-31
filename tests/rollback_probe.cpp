// The rollback arena probe (the design is docs/SEAMLESS.md 6.13 and
// 6.13.6). Built only with the CMake option
// DW4_ROLLBACK_PROBE; it links the replaced operator new
// (src/rollback/arena_new.cpp) and opens the arena's scope by itself around each
// call (the game does it through the engine's entries, src/game/engine_home.hpp;
// those nest in the probe's scopes and change nothing here). The detectors
// below are the probe's own, around its own calls, so that its figures stay
// comparable; the game's debug mode runs the same ones around every entry
// (src/rollback/arena_guard.hpp).
//
// `--unit` (the ctest): the arena allocator and the Windows state arena on
// synthetic data (allocation classes, restore and commit, externals, the
// poison check), and the escape detectors on planted escapes.
//
// With the game data (argument 1 or DW4_TEST_DATA; read only), per stage:
//  1. Reference pass: the engine on the CRT heap, N ticks of true pads, the
//     net fingerprint of every tick and the tick state hash at state-safe
//     ticks. It also builds every lazily made static of the stage outside any
//     arena (the warm-up of the contract).
//  2. Arena reference: the same ticks with the Engine object and every
//     allocation of the engine in the arena (one scope around every step),
//     one picture pass per tick; fingerprints and hashes must equal 1. Also
//     the lockstep cost (step + picture) and the pages a plain step writes.
//  3. Epoch pass, as the product would run it: the frontier is the confirmed
//     tick plus a depth (2, 4, 6, 8, 12) at 60 Hz (one picture per frame) or
//     144 Hz (2.4 pictures per tick). The configurations take turns in short
//     blocks in a shuffled order, so each one meets the whole visit and not
//     its own slice of the game. Timing blocks run without any extra look at
//     the write watch: the pages are harvested where the product would, inside
//     the timed restore and commit. Counting blocks count the pages of every
//     phase instead and are left out of the times. Per tick: restore to the
//     confirmed tick, one confirmed step with the true pads, commit, the
//     predicted steps to the frontier (the own slot's true pads; remote slots
//     repeat their last confirmed pad with about 2 % wrong presses, while
//     their true sticks change on every tick), the picture passes. Every
//     confirmed tick's fingerprint must equal the reference. Deep wrong-pad
//     trials replace the prediction now and then: 1-60 ticks of random pads
//     on every slot, START included (own window programs; in a menu trial
//     only the menu's member presses it), in every fourth trial a member that
//     cycles its equipped weapons with the D-pad, in stages with a
//     free slot sometimes a member's join (online_join_player: topology and
//     a package load), then the restore. In counting blocks and around the
//     trials the arena's write watch must report no page between the scopes
//     (host writes; only this probe's own host surface is exercised, not the
//     game's).
//     The fingerprint right after a restore reads arena memory only, so it is
//     no evidence against escaped state. That comes from
//      - the confirmed ticks after a trial (a mismatch names the last trial);
//      - the detectors of src/rollback/escape_scan.hpp: host memory freed in a
//        scope, statics built in a scope, and after every trial's restore the
//        pointers from outside into the arena: none may lead to a free block
//        or beyond the top, and none may be there that was not at the start;
//      - the byte comparison of the restored region with its shadow (the
//        write tracking itself).
//     The static data a trial changed is listed for review.
//  4. Poison pass: a fresh arena that fills freed blocks with 0xDD; after
//     every restore the arena heap is walked (headers, counters, poisoned
//     bytes), and the CRT heap is checked (_heapchk, HeapValidate,
//     _CrtCheckMemory, which only a debug CRT implements).
//  5. Serializer comparison (Round J's tick state on the CRT heap, the R0
//     fallback): per tick apply + confirmed step + save + predicted steps +
//     one picture, at state-safe ticks (lockstep otherwise); then the arena on
//     the same ticks, compared tick by tick.
// Output: tables on stdout and appended to --out FILE; a "digest" line per
// stage that two runs must print identically (it takes in the fingerprints of
// the predicted frontiers and of the trials' ends and the allocator's state).
//
// Android (the memfd backend, src/rollback/state_arena_android.cpp): the same
// code runs inside the debug APK's libmain.so as its --rollback-probe mode
// (src/rollback/android_probe_entry.cpp names the data, card and output
// paths). There is no CRT heap check (Bionic has none); --pageout-every N
// makes every N-th deep trial a swap trial: the arena's used range of both
// views is paged out (MADV_PAGEOUT) before the trial's restore, so the
// restore, the next commit and the confirmed ticks after it run on swapped
// pages (the tick after a swap trial is not counted in the tables). There the
// first write to a page after a restore or commit is a page fault inside the
// step that writes it, so "tracking" is reported twice: restore + commit, and
// with those faults (their number per tick times the cost of one, measured in
// the running stage on the pages it writes, page_fault_cost()). --keep-hot
// gives every second round of timing blocks the backend's mode that keeps the
// often written pages (StateArena::keep_hot) and prints both.
//
// Usage: dw4_rollback_probe [DATA] [--stage NAME PLAYERS]... [--ticks N]
//        [--out FILE] [--card-dir DIR] [--arena-mb N] [--trial-every N]
//        [--poison-ticks N] [--serial-ticks N] [--skip-serial] [--skip-poison]
//        [--depths D,D,...] [--rates HZ,HZ] [--pageout-every N] [--keep-hot]
//        [--cold] (only: the first stage without the warm-up, which statics
//        would keep arena memory)
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/online_membership.hpp"
#include "dw4/engine/tick_state.hpp"

#include "arena_heap.hpp"
#include "escape_scan.hpp"
#include "state_arena.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <crtdbg.h>
#include <malloc.h>
#endif
#ifdef __linux__
#include <sys/prctl.h>
#include <sys/resource.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <compare>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL > 0
// (Every debug container allocates a proxy when it is made, also the statics
// and scratch lists that take no memory in a release build.)
#error "The rollback probe needs a build without iterator debugging (Release or RelWithDebInfo)."
#endif

namespace {
using namespace dw4::engine;
using dw4::PadSample;
using dw4::rollback::ArenaHeap;
using dw4::rollback::ArenaScope;
using dw4::rollback::StateArena;
namespace escape = dw4::rollback::escape;
using Clock = std::chrono::steady_clock;

double ms(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); }

// The calling thread's minor page faults so far (Linux: the memfd backend's
// copy-on-write faults and the refaults after a drop land in the steps); 0
// elsewhere.
std::uint64_t minor_faults() {
#ifdef __linux__
    rusage u{};
    if (getrusage(RUSAGE_THREAD, &u) == 0) return std::uint64_t(u.ru_minflt);
#endif
    return 0;
}

int g_checks = 0, g_failures = 0;
void check(bool ok, const std::string& what) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::cout << "  FAIL " << what << std::endl;
    }
}

// ---------------------------------------------------------------- statistics

struct Series {
    std::vector<double> v;
    void add(double x) { v.push_back(x); }
    double pct(double p) const {
        if (v.empty()) return 0;
        std::vector<double> s = v;
        std::sort(s.begin(), s.end());
        std::size_t i = std::size_t(std::ceil(p * double(s.size())));
        if (i > 0) --i;
        return s[std::min(i, s.size() - 1)];
    }
    double max() const { return v.empty() ? 0 : *std::max_element(v.begin(), v.end()); }
    double mean() const {
        double t = 0;
        for (double x : v) t += x;
        return v.empty() ? 0 : t / double(v.size());
    }
    std::size_t n() const { return v.size(); }
};

std::string quad(const Series& s, int precision = 2) {
    std::ostringstream o;
    o << std::fixed << std::setprecision(precision) << s.pct(0.50) << '/' << s.pct(0.95) << '/' << s.pct(0.99) << '/' << s.max();
    return o.str();
}

// ---------------------------------------------------------------- output

std::ofstream g_out;
void emit(const std::string& line) {
    std::cout << line << std::endl;
    if (g_out) g_out << line << '\n' << std::flush;
}

// ---------------------------------------------------------------- unit checks

// The escape detectors on planted escapes.
std::vector<int>* g_planted_live = nullptr;
int* g_planted_free = nullptr;
char* g_planted_beyond = nullptr;
thread_local std::vector<int>* t_planted = nullptr;

// (A pointer that is never freed: the destructor of a static vector would run
// at exit, after the arena is gone.)
int planted_static(int n) {
    static const std::vector<int>* const planted = new std::vector<int>(std::size_t(n), 5);
    return (*planted)[0];
}

// (The same with the host allocator, as the engine's process-wide memos: a
// std::map's constructor already takes a node.)
void planted_host_static() {
    static std::map<int, int, std::less<int>, dw4::HostAlloc<std::pair<const int, int>>> planted;
    planted[int(planted.size())] = 1;
}

void unit_escapes() {
    auto arena = StateArena::create(std::size_t(16) << 20);
    ArenaHeap* heap = arena->heap();
    arena->begin_epoch();
    // Host memory freed in a scope: counted, unless the host allocator frees it.
    {
        const auto before = escape::foreign_frees();
        auto* foreign = new std::vector<int>(100, 1);
        auto* meant = new std::vector<int, dw4::HostAlloc<int>>(100, 1);
        {
            ArenaScope scope(heap);
            foreign->clear();
            foreign->shrink_to_fit();
            meant->clear();
            meant->shrink_to_fit();
        }
        check(escape::foreign_frees() == before + 1, "unit: a host block freed inside a scope is counted, the host allocator's own is not");
        delete foreign;
        delete meant;
        check(escape::foreign_frees() == before + 1, "unit: a free outside a scope is not counted");
    }
    if (escape::data_supported() && !escape::supported()) {
        // Static data only (Android): a static that keeps arena memory, pointers and a changed word.
        escape::RootScan scan(*heap);
        check(scan.run().empty(), "unit: no pointer into the arena in the library's static data at the start");
#if defined(DW4_ANDROID_STANDALONE_PROBE)
        // The standalone executable omits SDL, the menus and the renderer.
        // Its entire writable image can be smaller than libmain.so's check.
        // The four planted roots below verify which segments were visited.
        check(scan.scanned() > 0, "unit: the standalone probe scanned its writable image");
#else
        check(scan.scanned() > 100000, "unit: the complete application's writable segments were scanned");
#endif
        {
            ArenaScope scope(heap);
            check(planted_static(50) == 5, "unit: the planted static");
            void* pad = heap->allocate(100, 16);
            g_planted_free = static_cast<int*>(heap->allocate(100, 16));
            g_planted_live = new std::vector<int>();
            heap->deallocate(g_planted_free);
            (void)pad;
        }
        g_planted_beyond = reinterpret_cast<char*>(arena->base()) + heap->stats().top_bytes + 4096;
        const auto roots = scan.run();
        auto hits = [&](const void* at, escape::Root::To to) {
            return std::count_if(roots.begin(), roots.end(), [&](const auto& r) { return r.at == reinterpret_cast<std::uintptr_t>(at) && r.to == to; }) == 1;
        };
        check(roots.size() == 4 && hits(&g_planted_live, escape::Root::To::live) && hits(&g_planted_free, escape::Root::To::free_block) &&
                  hits(&g_planted_beyond, escape::Root::To::beyond_top),
              "unit: the planted static and three static pointers are found (" + std::to_string(roots.size()) + ")");
        g_planted_live = nullptr;
        g_planted_free = nullptr;
        g_planted_beyond = nullptr;
        static std::uint64_t word = 1;
        escape::DataWatch data;
        data.take();
        const_cast<volatile std::uint64_t&>(word) = 2;
        const auto changed = data.changed();
        check(std::count(changed.begin(), changed.end(), static_cast<const void*>(&word)) == 1, "unit: changed static data is found");
    }
    if (!escape::supported()) return;
    // A static built in a scope, and its pointer into the arena.
    escape::RootScan scan(*heap);
    const auto [own, own_bytes] = arena->own_addresses();
    scan.skip(own, own_bytes);
    check(scan.run().empty(), "unit: no pointer into the arena at the start");
    const int epoch = escape::static_epoch();
    {
        ArenaScope scope(heap);
        check(planted_static(50) == 5, "unit: the planted static");
    }
    check(escape::static_epoch() != epoch && escape::statics_built_since(epoch).size() == 1, "unit: a static built inside a scope is found");
    auto roots = scan.run(false);
    check(!roots.empty() && std::all_of(roots.begin(), roots.end(), [](const auto& r) { return r.from == escape::Root::From::data && r.to == escape::Root::To::live; }),
          "unit: the static's object is found in the arena");
    const auto with_static = roots.size();
    arena->restore();
    roots = scan.run(false);
    check(roots.size() == with_static && std::none_of(roots.begin(), roots.end(), [](const auto& r) { return r.to == escape::Root::To::live; }),
          "unit: after the restore it dangles");
    const int epoch2 = escape::static_epoch();
    {
        ArenaScope scope(heap);
        planted_host_static();
    }
    check(escape::static_epoch() != epoch2 && scan.run().size() == with_static, "unit: a static map with the host allocator, built inside a scope, holds no arena memory");
    // Pointers from static data, the thread's block and the host heap.
    auto** kept = new std::vector<int>*(nullptr);
    {
        ArenaScope scope(heap);
        void* pad = heap->allocate(100, 16);
        g_planted_free = static_cast<int*>(heap->allocate(100, 16));
        g_planted_live = t_planted = *kept = new std::vector<int>();
        heap->deallocate(g_planted_free);
        (void)pad;
    }
    g_planted_beyond = reinterpret_cast<char*>(arena->base()) + heap->stats().top_bytes + 4096;
    roots = scan.run();
    auto hits = [&](const void* at, escape::Root::From from, escape::Root::To to) {
        return std::count_if(roots.begin(), roots.end(), [&](const auto& r) { return r.at == reinterpret_cast<std::uintptr_t>(at) && r.from == from && r.to == to; }) == 1;
    };
    check(hits(&g_planted_live, escape::Root::From::data, escape::Root::To::live), "unit: a static pointer to a live block");
    check(hits(&g_planted_free, escape::Root::From::data, escape::Root::To::free_block), "unit: a static pointer to a freed block");
    check(hits(&g_planted_beyond, escape::Root::From::data, escape::Root::To::beyond_top), "unit: a static pointer beyond the top");
    check(hits(&t_planted, escape::Root::From::tls, escape::Root::To::live), "unit: a thread_local pointer");
    check(hits(kept, escape::Root::From::heap, escape::Root::To::live), "unit: a pointer in the host heap");
    g_planted_live = nullptr;
    g_planted_free = nullptr;
    g_planted_beyond = nullptr;
    t_planted = nullptr;
    delete kept;
    // Static data that changed.
    static std::uint64_t counter = 1;
    escape::DataWatch data;
    data.take();
    const_cast<volatile std::uint64_t&>(counter) = 2;
    const auto changed = data.changed();
    check(std::count(changed.begin(), changed.end(), static_cast<const void*>(&counter)) == 1, "unit: changed static data is found");
#ifdef _WIN32
    // A write the tracking missed (its mark taken back).
    arena->commit();
    check(arena->differing_pages() == 0, "unit: the shadow equals the region after a commit");
    std::byte* page = arena->base() + arena->page_size() * 8;
    page[5] = std::byte{0x77};
    ResetWriteWatch(page, arena->page_size());
    arena->restore();
    check(arena->differing_pages() == 1, "unit: a write the tracking missed is found");
    check(arena->collect() == 0, "unit: the comparison itself leaves no page marked");
    page[5] = std::byte{0};
#endif
}

void unit_checks() {
    // The class table and plain blocks.
    auto arena = StateArena::create(std::size_t(64) << 20);
    ArenaHeap* heap = arena->heap();
    char why[256] = {};
    std::vector<void*> blocks;
    std::mt19937 rng(7);
    for (int i = 0; i < 20000; ++i) {
        const std::size_t n = (i % 97 == 0) ? 70000 + rng() % 300000 : 1 + rng() % 3000;
        const std::size_t align = (i % 13 == 0) ? 64 : (i % 101 == 0) ? 4096 : 16;
        void* p = heap->allocate(n, align);
        check(reinterpret_cast<std::uintptr_t>(p) % align == 0, "unit: alignment " + std::to_string(align));
        std::memset(p, 0x5A, n);
        blocks.push_back(p);
        if (rng() % 3 == 0) {
            const std::size_t k = rng() % blocks.size();
            heap->deallocate(blocks[k]);
            blocks.erase(blocks.begin() + std::ptrdiff_t(k));
        }
    }
    check(heap->validate(why, sizeof(why)), std::string("unit: heap walk after mixed use: ") + why);
    for (void* p : blocks) heap->deallocate(p);
    check(heap->validate(why, sizeof(why)) && heap->stats().live_blocks == 0, "unit: every block freed");
    // Large blocks merge and give the top back.
    const auto top0 = heap->stats().top_bytes;
    void* a = heap->allocate(200000, 16);
    void* b = heap->allocate(300000, 16);
    heap->deallocate(a);
    heap->deallocate(b);
    check(heap->stats().top_bytes == top0, "unit: freed large blocks at the top give it back");

    // Epochs: commit, change, restore.
    arena->begin_epoch();
    check(arena->collect() == 0, "unit: no write between scopes");
    std::vector<int>* kept = nullptr;
    {
        ArenaScope scope(heap);
        kept = new std::vector<int>(5000, 1);
    }
    std::uint64_t external = 11;
    arena->add_external(&external, sizeof(external));
    const auto stats0 = heap->stats();
    const auto committed = arena->commit();
    check(committed > 0, "unit: the commit copies the written pages");
    std::vector<int>* predicted = nullptr;
    {
        ArenaScope scope(heap);
        (*kept)[10] = 99;
        kept->resize(9000, 3);
        predicted = new std::vector<int>(100000, 4);
    }
    external = 12;
    (void)predicted;
    const auto restored = arena->restore();
    check(restored > 0 && kept->size() == 5000 && (*kept)[10] == 1, "unit: the restore brings the vector back");
    check(external == 11, "unit: the restore brings the external back");
    const auto stats1 = heap->stats();
    check(stats1.live_blocks == stats0.live_blocks && stats1.top_bytes == stats0.top_bytes, "unit: the restore brings the allocator back");
    check(heap->validate(why, sizeof(why)), std::string("unit: heap walk after the restore: ") + why);
    check(arena->collect() == 0 && arena->dirty_pages() == 0, "unit: nothing dirty after the restore");
    {
        ArenaScope scope(heap);
        delete kept;
    }

    // Both 4 KiB and 16 KiB Android kernels are possible.
    constexpr std::size_t sample_count = 600000;
    const std::size_t min_pages = (sample_count * sizeof(std::uint32_t) + arena->page_size() - 1) / arena->page_size();
    // The swap test (a backend that can page the arena out, Android): written
    // pages that went to swap still count as written; a restore and a commit
    // on swapped pages give the right contents.
    {
        std::vector<std::uint32_t>* v = nullptr;
        {
            ArenaScope scope(heap);
            v = new std::vector<std::uint32_t>(sample_count, 7);
        }
        arena->commit();
        {
            ArenaScope scope(heap);
            for (auto& x : *v) x = 9;
        }
        const auto swapped0 = arena->swapped_seen();
        if (arena->page_out()) {
            const auto restored_pages = arena->restore();
            const auto swapped1 = arena->swapped_seen();
            check(restored_pages >= min_pages, "unit: the restore found every written page after the page-out (" + std::to_string(restored_pages) + ")");
            check(std::all_of(v->begin(), v->end(), [](std::uint32_t x) { return x == 7; }), "unit: the restore after the page-out brings the data back");
            {
                ArenaScope scope(heap);
                for (auto& x : *v) x = 11;
            }
            arena->page_out();
            const auto committed_pages = arena->commit();
            arena->page_out();
            {
                ArenaScope scope(heap);
                for (auto& x : *v) x = 13;
            }
            arena->page_out();
            arena->restore();
            check(committed_pages >= min_pages && std::all_of(v->begin(), v->end(), [](std::uint32_t x) { return x == 11; }),
                  "unit: a commit and a restore on paged-out pages");
            check(arena->collect() == 0 && arena->dirty_pages() == 0, "unit: nothing dirty after the swap test");
            emit("rollback probe swap test: " + std::to_string(swapped1 - swapped0) + " of " + std::to_string(restored_pages) +
                 " written pages were swapped out when the restore scanned them; " + std::to_string(arena->swapped_seen()) + " swapped pages seen in all");
        }
        {
            ArenaScope scope(heap);
            delete v;
        }
        arena->commit();
    }

    // The mode that keeps the often written pages (Android): the same contents, and an unchanged page is dropped again.
    if (arena->keep_hot(true)) {
        std::vector<std::uint32_t>* v = nullptr;
        {
            ArenaScope scope(heap);
            v = new std::vector<std::uint32_t>(sample_count, 7);
        }
        arena->commit();
        bool same = true;
        for (int round = 0; round < 6; ++round) {
            {
                ArenaScope scope(heap);
                for (auto& x : *v) x = 100;
                v->push_back(1);
            }
            if (round % 2) arena->page_out();
            arena->restore();
            same &= v->size() == sample_count && std::all_of(v->begin(), v->end(), [&](std::uint32_t x) { return x == std::uint32_t(7 + round); });
            same &= arena->differing_pages() == 0;
            {
                ArenaScope scope(heap);
                for (auto& x : *v) x = std::uint32_t(8 + round);
            }
            if (round % 2) arena->page_out();
            same &= arena->commit() >= min_pages && arena->differing_pages() == 0;
        }
        check(same, "unit: restore and commit with kept pages");
        check(arena->collect() == 0, "unit: kept pages do not count as host writes");
        for (int round = 0; round < 70; ++round) arena->commit();
        check(arena->commit() == 0, "unit: kept pages nobody writes are dropped again (" + std::to_string(arena->commit()) + " left)");
        {
            ArenaScope scope(heap);
            delete v;
        }
        arena->keep_hot(false);
        arena->commit();
        check(arena->dirty_pages() == 0, "unit: no kept page is left after the mode is off");
    }

#ifdef __ANDROID__
    // An app that is not debuggable (a release build) is not dumpable, and then /proc/self/pagemap belongs to root.
    {
        const int before = prctl(PR_GET_DUMPABLE, 0, 0, 0, 0);
        check(prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) == 0, "unit: prctl(PR_SET_DUMPABLE, 0)");
        const bool refused = !std::ifstream("/proc/self/pagemap", std::ios::binary).is_open();
        bool works = false;
        std::string error;
        try {
            auto plain = StateArena::create(std::size_t(8) << 20);
            const auto page = plain->page_size();
            auto* p = static_cast<volatile unsigned char*>(plain->heap()->allocate(3 * page, 16));
            plain->keep_hot(true);
            p[0] = 1;
            p[page] = 2;
            plain->commit();
            works = true;
            for (int round = 0; round < 10; ++round) {
                p[0] = 10;
                p[page] = 20;
                p[2 * page] = 30;
                plain->restore();
                works &= p[0] == 1 && p[page] == 2 + round && p[2 * page] == 0;
                p[page] = static_cast<unsigned char>(3 + round);
                plain->commit();
            }
            plain->reset();
        } catch (const std::exception& e) {
            error = e.what();
        }
        const int after = prctl(PR_GET_DUMPABLE, 0, 0, 0, 0);
        if (before == 1) prctl(PR_SET_DUMPABLE, 1, 0, 0, 0);
        check(works && after == 0, "unit: the arena works in a process that is not dumpable " + error);
        emit(std::string("rollback probe: this process was ") + (before == 1 ? "" : "not ") + "dumpable; not dumpable, as a release build's, it is " +
             (refused ? "refused" : "given") + " /proc/self/pagemap by a plain open, and the arena " + (works ? "works" : "FAILS"));
    }
#endif

    unit_escapes();

    // Poison: a write into a freed block is found.
    auto poisoned = StateArena::create(std::size_t(8) << 20);
    poisoned->heap()->set_poison(true);
    void* p = poisoned->heap()->allocate(100, 16);
    void* q = poisoned->heap()->allocate(100, 16);
    poisoned->heap()->deallocate(p);
    check(poisoned->heap()->validate(why, sizeof(why)), "unit: poisoned heap valid");
    static_cast<unsigned char*>(p)[40] = 1;
    check(!poisoned->heap()->validate(why, sizeof(why)), "unit: a write into a freed block is found");
    poisoned->heap()->deallocate(q);
#ifdef __ANDROID__
    // The memfd backend's page costs in this process (measured before in a test app): the copy-on-write fault
    // of a first write, the drop (restore), the refault of a read after it, and the commit (copy + drop).
    {
        auto bench = StateArena::create(std::size_t(64) << 20);
        const std::size_t page = bench->page_size(), pages = (std::size_t(16) << 20) / page;
        auto* b = static_cast<unsigned char*>(bench->heap()->allocate(pages * page, 4096));
        bench->commit();
        volatile unsigned sum = 0;
        for (std::size_t p = 0; p < pages; ++p) sum = sum + b[p * page];
        std::vector<double> cow, drop, refault, commit;
        for (int round = 0; round < 8; ++round) {
            const auto a = Clock::now();
            for (std::size_t p = 0; p < pages; ++p) b[p * page + std::size_t(round)] = 1;
            const auto c = Clock::now();
            bench->restore();
            const auto d = Clock::now();
            for (std::size_t p = 0; p < pages; ++p) sum = sum + b[p * page];
            const auto e = Clock::now();
            for (std::size_t p = 0; p < pages; ++p) b[p * page + std::size_t(round)] = 2;
            const auto f = Clock::now();
            bench->commit();
            const auto g = Clock::now();
            for (std::size_t p = 0; p < pages; ++p) sum = sum + b[p * page];
            cow.push_back(ms(a, c) * 1e6 / double(pages));
            drop.push_back(ms(c, d) * 1e6 / double(pages));
            refault.push_back(ms(d, e) * 1e6 / double(pages));
            commit.push_back(ms(f, g) * 1e6 / double(pages));
        }
        auto median = [](std::vector<double> v) {
            std::sort(v.begin(), v.end());
            return v[v.size() / 2];
        };
        std::ostringstream o;
        o << std::fixed << std::setprecision(0) << "rollback probe page costs (memfd, " << pages << " pages, median of 8): copy-on-write fault "
          << median(cow) << " ns, restore (scan + drop) " << median(drop) << " ns, read refault " << median(refault) << " ns, commit (scan + copy + drop) "
          << median(commit) << " ns per page";
        emit(o.str());
    }
#endif
    emit("rollback probe unit checks: " + std::to_string(g_checks) + " checks, " + std::to_string(g_failures) + " failures");
}

// ---------------------------------------------------------------- pads

PadSample pad_for(std::uint64_t frame, int slot) {
    // (tests/tick_state_tests.cpp: a walk in eight directions with pauses, A, X and B now and then.)
    PadSample p;
    p.connected = true;
    const std::uint64_t phase = (frame / std::uint64_t(150 + 40 * slot) + std::uint64_t(slot)) % 8;
    static const int dirs[8][2] = {{0, 60}, {42, 42}, {60, 0}, {42, -42}, {0, -60}, {-42, -42}, {-60, 0}, {-42, 42}};
    if ((frame / 90) % 5 != 4) {
        p.left.x = float(dirs[phase][0]) / 74.0f;
        p.left.y = float(dirs[phase][1]) / 74.0f;
    }
    if ((frame + std::uint64_t(slot) * 11) % 37 < 2) p.buttons |= dw4::pad_button::a;
    if ((frame + std::uint64_t(slot) * 7) % 211 < 2) p.buttons |= dw4::pad_button::x;
    if ((frame + std::uint64_t(slot) * 13) % 401 < 2) p.buttons |= dw4::pad_button::b;
    return p;
}

// A remote member with an analog stick (the bot driver's circle,
// engine_adapter.cpp calibrate_replay_rate, plus one unit of wobble): the
// stick changes on every tick, so "repeat the last pad" mispredicts every
// tick, the normal case with gamepad and Thor partners.
PadSample remote_pad(std::uint64_t frame, int slot) {
    PadSample p = pad_for(frame, slot);
    const int wobble_x = (frame & 1) ? 1 : -1, wobble_y = ((frame >> 1) & 1) ? 1 : -1;
    int x = wobble_x, y = wobble_y;
    if ((frame / 90) % 5 != 4) {
        const double angle = double(frame + 90u * std::uint64_t(slot)) * 0.013;
        x += int(std::lround(std::sin(angle) * 58.0));
        y += int(std::lround(std::cos(angle) * 58.0));
    }
    p.left.x = float(x) / 74.0f;
    p.left.y = float(y) / 74.0f;
    return p;
}

std::array<PadSample, 4> true_pads(std::uint64_t frame) {
    std::array<PadSample, 4> pads{};
    pads[0] = pad_for(frame, 0);
    for (int s = 1; s < 4; ++s) pads[std::size_t(s)] = remote_pad(frame, s);
    return pads;
}

const std::uint32_t kButtons[] = {dw4::pad_button::a, dw4::pad_button::b, dw4::pad_button::x, dw4::pad_button::y,
                                      dw4::pad_button::r, dw4::pad_button::l, dw4::pad_button::z};

// A weapon trial's member (0.2.8: the D-pad cycles the equipped weapons): the
// D-pad alone, every eight ticks, the stick at rest. Each change recalculates
// the player, makes a new weapon model and may load the weapon's package.
PadSample weapon_pad(int k, std::uint32_t walk) {
    PadSample p;
    p.connected = true;
    if (k % 8 < 2) p.buttons = ((std::uint32_t(k / 8) + walk) % 3) ? dw4::pad_button::right : dw4::pad_button::left;
    return p;
}

// The prediction of the frontier's ticks: the own slot's true pad (sampled
// locally), each remote slot's last confirmed pad, with a wrong press on
// about 2 % of its predicted ticks (a keyboard partner's press or release).
std::array<PadSample, 4> predicted_pads(std::uint64_t frame, const std::array<PadSample, 4>& last, std::mt19937& rng, std::uint64_t& wrong) {
    std::array<PadSample, 4> pads = last;
    pads[0] = pad_for(frame, 0);
    for (int s = 1; s < 4; ++s)
        if (rng() % 50 == 0) {
            pads[std::size_t(s)].buttons ^= kButtons[rng() % std::size(kButtons)];
            ++wrong;
        }
    return pads;
}

// A deep trial's wrong pads: every slot random, START included.
std::array<PadSample, 4> wild_pads(std::mt19937& rng) {
    std::array<PadSample, 4> pads{};
    for (auto& p : pads) {
        p.connected = true;
        p.left.x = float(int(rng() % 149) - 74) / 74.0f;
        p.left.y = float(int(rng() % 149) - 74) / 74.0f;
        for (const auto b : kButtons)
            if (rng() % 6 == 0) p.buttons |= b;
        if (rng() % 8 == 0) p.buttons |= dw4::pad_button::start;
        if (rng() % 12 == 0) p.buttons |= dw4::pad_button::down;
    }
    return pads;
}

// A menu trial's member: START every ten ticks until its own window program
// is open (round 63; a player in an attack or a hit does not take it), then a
// menu walk (A, B, DOWN, UP every ten ticks, two ticks held), the stick at
// rest: the window opens inside the mispredicted run.
PadSample menu_pad(int k, std::uint32_t walk, bool open) {
    PadSample p;
    p.connected = true;
    if (k % 10 >= 2) return p;
    if (!open) p.buttons = dw4::pad_button::start;
    else {
        static const std::uint32_t presses[] = {dw4::pad_button::a, dw4::pad_button::down, dw4::pad_button::a, dw4::pad_button::b,
                                                dw4::pad_button::up, dw4::pad_button::a, dw4::pad_button::b, dw4::pad_button::b};
        p.buttons = presses[(std::uint32_t(k / 10) + walk) % std::size(presses)];
    }
    return p;
}

// ---------------------------------------------------------------- the engine

struct Scenario {
    std::string stage;
    int players = 4;
};

const std::vector<std::string> kSpecies = {"p_agumon", "p_dorumon", "p_vmon", "p_girumon"};

PlayerCarry joiner_carry() {
    PlayerCarry c;
    c.slot = GameSystem::PlayerSlot{};
    c.slot.digimon = "p_girumon";
    c.slot.weapons = {"w_common02", "", ""};
    c.slot.stats.level = 5;
    c.personal.gate_stage_name = "GateOff";
    c.personal.gate_stage_no = -1;
    return c;
}

std::filesystem::path g_card_dir;

// (tests/tick_state_tests.cpp start(): a direct start into the stage, online.)
void start(std::unique_ptr<Engine>& holder, const std::filesystem::path& data, const Scenario& sc) {
    holder = std::make_unique<Engine>(data);
    Engine& engine = *holder;
    engine.set_card_root(g_card_dir);
    if (auto* sound = engine.get<SoundManager>()) (void)sound->missing_cues(engine, {});
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    for (int s = 0; s < sc.players; ++s) {
        sys->players[std::size_t(s)].joined = true;
        sys->players[std::size_t(s)].digimon = kSpecies[std::size_t(s)];
    }
    OnlineRules rules;
    rules.enabled = true;
    rules.present = std::uint8_t((1u << sc.players) - 1u);
    engine.set_online(rules);
    engine.set_split_identity(0);
    engine.request_stage(sc.stage);
}

void host_step(Engine& engine, const std::array<PadSample, 4>& pads) {
    engine.step(pads);
    if (!engine.held()) engine.traverse_scene();
}

// The picture pass the host makes per presented frame (no GL), into host
// lists reserved once, so that the root scan can leave their range out
// (ArenaRun::skip_picture). Whatever render() puts into them, the light lists
// and the skin palettes too, is host memory: draw() runs inside a scope, drop()
// outside it, where freeing that memory is no foreign free.
struct Picture {
    std::vector<DrawItem> items;
    ShadowFrame shadow;
    FrameCamera camera;
    Vec4f clear{};
    static constexpr std::size_t kReserve = 1u << 16;
    Picture() {
        items.reserve(kReserve);
        shadow.casters.reserve(kReserve / 4);
        shadow.receivers.reserve(kReserve / 4);
    }
    void draw(Engine& engine) {
        engine.render(items, camera, clear, &shadow);
        if (items.capacity() != kReserve || shadow.casters.capacity() != kReserve / 4 || shadow.receivers.capacity() != kReserve / 4) {
            std::cerr << "rollback probe: a picture list outgrew its host reserve" << std::endl;
            std::abort();
        }
    }
    void drop() {
        items.clear();
        shadow.casters.clear();
        shadow.receivers.clear();
    }
};

// ---------------------------------------------------------------- 1. reference

struct Reference {
    std::vector<std::uint64_t> fp, frames;
    std::map<std::size_t, std::uint64_t> hashes; // step index -> tick state hash
    std::uint64_t load_end{};
    std::size_t start{}; // first step index of the rollback passes (load end + 120)
    std::size_t n{};
    double seconds{};
};

constexpr std::uint64_t kHashEvery = 20;

Reference reference_pass(const std::filesystem::path& data, const Scenario& sc, std::size_t ticks) {
    Reference r;
    const auto t0 = Clock::now();
    std::unique_ptr<Engine> holder;
    start(holder, data, sc);
    Engine& engine = *holder;
    for (std::size_t i = 0; i < ticks; ++i) {
        host_step(engine, true_pads(engine.frame()));
        if (!r.load_end && engine.load_end_frame()) r.load_end = engine.load_end_frame();
        if (r.load_end && (engine.stage_name() != sc.stage || engine.pending_stage())) break; // the first visit only
        r.fp.push_back(engine.net_fingerprint());
        r.frames.push_back(engine.frame());
        if (r.load_end && !r.start && engine.frame() >= r.load_end + 120) r.start = i;
        if (r.start && engine.frame() % kHashEvery == 0 && engine.state_safe()) r.hashes[i] = engine.tick_state_hash();
    }
    r.n = r.fp.size();
    engine.set_online(OnlineRules{});
    holder.reset();
    r.seconds = ms(t0, Clock::now()) / 1000.0;
    return r;
}

// ---------------------------------------------------------------- the arena run

// A fixed address: the same layout in every run. (The base is a hint, a taken one only costs the equal layouts.)
constexpr std::uintptr_t g_arena_base = StateArena::kUsualBase;
std::size_t g_arena_mb = 512;

struct HostWrites {
    std::uint64_t pages{}, events{};
    std::map<std::string, std::uint64_t> where;
    void note(std::size_t n, const char* after) {
        if (!n) return;
        pages += n;
        ++events;
        where[after] += n;
    }
};

// What the escape detectors found in one pass. (Addresses, not names: the
// library that knows the names takes blocks in the scanned heap, so it is
// loaded only when a pass is over, report_escapes.)
struct Holder {
    escape::Root::From from{};
    escape::Root::To to{};
    std::uintptr_t where{};   // static data: the address; thread_local: the offset; heap: the offset in the block
    std::size_t block_size{}; // heap
    auto operator<=>(const Holder&) const = default;
};
struct Escapes {
    std::uint64_t foreign_frees{};                                             // host blocks freed in a scope
    std::map<std::pair<const void*, std::string>, std::uint64_t> statics;      // built in a scope: (the guard, which scope)
    std::map<Holder, std::uint64_t> held;                                      // pointers into the arena at the start of the epochs
    std::map<Holder, std::uint64_t> fresh;                                     // pointers to live blocks that were not there then
    std::map<Holder, std::uint64_t> dangling;                                  // pointers to free blocks or beyond the top
    std::map<const void*, std::uint64_t> changed;                              // words of static data changed by a trial (trials)
    std::uint64_t scans{}, scanned_bytes{}, overflow{}, compared_regions{}, differing_pages{};
    double scan_ms{};
    bool clean() const { return !foreign_frees && held.empty() && fresh.empty() && dangling.empty() && !differing_pages && !overflow; }
};

// One engine in one arena.
struct ArenaRun {
    std::unique_ptr<StateArena> arena;
    std::unique_ptr<Engine> holder;
    Engine* engine{};
    std::size_t confirmed = 0; // reference steps done (the confirmed tick's index + 1)
    HostWrites host;
    Escapes escapes;
    std::vector<std::string> mismatches;
    std::uint64_t hashes_compared = 0;
    // The write watch was read after the last scope: what it shows now is a
    // host write. (Timing blocks do not read it, their pages wait for the
    // timed restore or commit.)
    bool harvested = true;
    std::string last_trial = "no trial yet"; // (for a later mismatch)
    std::size_t last_trial_tick = 0;
    std::optional<escape::RootScan> scan;
    std::set<std::pair<std::uintptr_t, std::size_t>> known_roots; // (address, target) at the start
    bool roots_known = false;

    // An arena scope that notices escapes: statics built and host blocks freed while it was open.
    class Scope {
    public:
        Scope(ArenaRun& run, const char* what)
            : run_(run), what_(what), epoch_(escape::static_epoch()), frees_(escape::foreign_frees()),
              saved_(dw4::rollback::exchange_heap(run.arena->heap())) {}
        ~Scope() {
            dw4::rollback::exchange_heap(saved_);
            run_.harvested = false;
            if (escape::foreign_frees() != frees_) run_.escapes.foreign_frees += escape::foreign_frees() - frees_;
            if (escape::static_epoch() != epoch_) run_.note_statics(epoch_, what_);
        }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        ArenaRun& run_;
        const char* what_;
        int epoch_;
        std::uint64_t frees_;
        ArenaHeap* saved_;
    };
    void note_statics(int epoch, const char* what) {
        for (const void* guard : escape::statics_built_since(epoch)) ++escapes.statics[{guard, what}];
        // (A static that took arena memory shows here at once, while its block is still live; before the stock is
        // taken, the scan that takes it shows it.)
        if (roots_known) scan_roots(false);
    }
    // The pointers from outside into the arena; the first call takes stock.
    void scan_roots(bool with_heap) {
        if (!escape::data_supported()) return;
        const auto t0 = Clock::now();
        const auto roots = scan->run(with_heap);
        escapes.scan_ms += ms(t0, Clock::now());
        ++escapes.scans;
        escapes.scanned_bytes += scan->scanned();
        escapes.overflow += scan->overflow();
        for (const auto& r : roots) {
            const bool known = known_roots.count({r.at, r.target}) != 0;
            const Holder holder{r.from, r.to, r.offset, r.block_size};
            if (r.to != escape::Root::To::live) ++escapes.dangling[holder];
            else if (!roots_known) ++escapes.held[holder];
            else if (!known) ++escapes.fresh[holder];
            if (!roots_known) known_roots.insert({r.at, r.target});
        }
        roots_known = true;
    }
    // Right after a restore: the region equals its shadow.
    void compare_region() {
        ++escapes.compared_regions;
        escapes.differing_pages += arena->differing_pages();
    }

    ArenaRun(const std::filesystem::path& data, const Scenario& sc, bool poison) {
        escape::follow_host_blocks(true);
        arena = StateArena::create(g_arena_mb << 20, g_arena_base);
        arena->heap()->set_poison(poison);
        scan.emplace(*arena->heap());
        const auto [own, own_bytes] = arena->own_addresses();
        scan->skip(own, own_bytes);
        (void)document_store(); // (a static of the engine's: made before the arena's scope, as EngineHome does)
        {
            Scope scope(*this, "the engine's start");
            start(holder, data, sc);
        }
        engine = holder.get();
        // The system generator (fight::generator, a function-local static, 2.5 KB) is state outside the arena.
        arena->add_external(&fight::generator(), sizeof(SystemRandom));
        scope_done(); // (the engine's start: the first pages, not a host write)
    }
    ~ArenaRun() {
        {
            ArenaScope scope(arena->heap());
            engine->set_online(OnlineRules{});
            holder.reset();
        }
        arena.reset();
        escape::follow_host_blocks(false);
    }
    // (The cleared draw lists keep stale pointers in their reserve.)
    void skip_picture(const Picture& picture) {
        scan->skip(picture.items.data(), Picture::kReserve * sizeof(picture.items[0]));
        scan->skip(picture.shadow.casters.data(), Picture::kReserve / 4 * sizeof(picture.shadow.casters[0]));
        scan->skip(picture.shadow.receivers.data(), Picture::kReserve / 4 * sizeof(picture.shadow.receivers[0]));
    }
    // The pages a scope wrote go to the epoch's dirty set.
    void scope_done() {
        (void)arena->collect();
        harvested = true;
    }
    std::size_t restore() {
        const auto n = arena->restore();
        harvested = true;
        return n;
    }
    std::size_t commit() {
        const auto n = arena->commit();
        harvested = true;
        // (As the session's home does: what the confirmed state names no more leaves the host stores, docs/ROLLBACK_D2.md.)
        if (engine) engine->sweep_stores(dw4::SweepRule::confirmed, nullptr);
        return n;
    }
    // The host side between scopes: anything the arena saw since the last
    // collect is a host write. The first few are located (the Engine object,
    // the heap's own state, or another block).
    int located = 0;
    void host_check(const char* after) {
        if (!harvested) return;
        const auto n = arena->collect();
        host.note(n, after);
        if (!n || located >= 12) return;
        ++located;
        const auto base = reinterpret_cast<std::uintptr_t>(arena->base());
        const auto e0 = reinterpret_cast<std::uintptr_t>(engine), e1 = e0 + sizeof(Engine);
        std::ostringstream o;
        o << "  (host write after " << after << " at frame " << (engine ? engine->frame() : 0) << ":";
        for (const auto page : arena->last_collected()) {
            const auto a0 = base + std::uintptr_t(page) * arena->page_size(), a1 = a0 + arena->page_size();
            o << " page " << page;
            if (a0 < e1 && a1 > e0) o << " [Engine +" << (a0 > e0 ? a0 - e0 : 0) << ".." << std::min(a1, e1) - e0 << " of " << sizeof(Engine) << "]";
            if (page == 0) o << " [the heap's state]";
        }
        o << ")";
        std::cout << o.str() << std::endl;
    }

    // A confirmed step: the true pads, the fingerprint compared (outside the scope, as a host reads it).
    bool confirmed_step(const Reference& ref) {
        {
            Scope scope(*this, "a confirmed step");
            host_step(*engine, true_pads(engine->frame()));
        }
        scope_done();
        return compare(ref, confirmed++, "confirmed step");
    }
    bool compare(const Reference& ref, std::size_t index, const char* what) {
        if (index >= ref.n) return false;
        const auto fp = engine->net_fingerprint();
        host_check("net_fingerprint() outside the scope");
        if (engine->frame() != ref.frames[index] || fp != ref.fp[index]) {
            std::ostringstream o;
            o << what << ": frame " << engine->frame() << " (reference " << ref.frames[index] << ") fingerprint " << std::hex << fp << " vs "
              << ref.fp[index] << std::dec << "; " << since_trial();
            mismatches.push_back(o.str());
            return false;
        }
        return true;
    }
    std::string since_trial() const {
        return last_trial_tick ? std::to_string(confirmed - last_trial_tick) + " confirmed ticks after " + last_trial : last_trial;
    }
    bool compare_hash(const Reference& ref, std::size_t index) {
        const auto it = ref.hashes.find(index);
        if (it == ref.hashes.end()) return true;
        std::uint64_t h = 0;
        bool safe = false;
        {
            Scope scope(*this, "the state hash");
            safe = engine->state_safe();
            if (safe) h = engine->tick_state_hash();
        }
        scope_done();
        ++hashes_compared;
        if (!safe || h != it->second) {
            std::ostringstream o;
            o << "tick state hash at frame " << ref.frames[index] << (safe ? " differs" : " (not state-safe here)") << "; " << since_trial();
            mismatches.push_back(o.str());
            return false;
        }
        return true;
    }
};

// ---------------------------------------------------------------- 2. arena reference

struct ArenaReferenceResult {
    Series step_ms, render_ms, frame_ms, step_pages, render_pages;
    Series clean_step_ms, clean_render_ms; // (Android: the ticks right after a commit, which pay for the page faults)
    std::uint64_t arena_top{}, live_bytes{}, live_blocks{};
    std::size_t compared{};
    std::vector<std::string> mismatches;
    HostWrites host;
    Escapes escapes;
    std::uint64_t hashes{};
    bool fixed_base{};
};

ArenaReferenceResult arena_reference(const std::filesystem::path& data, const Scenario& sc, const Reference& ref) {
    ArenaReferenceResult out;
    ArenaRun run(data, sc, false);
    Picture picture;
    run.skip_picture(picture);
    Engine& engine = *run.engine;
    // Without a collect() that resets (Android), every second tick commits: all pages are clean then, the next step's
    // pages can be counted, and a host write into any page shows (compare()'s check right after the commit).
    const bool resets = run.arena->collect_resets();
    bool clean = false;
    while (run.confirmed < ref.n) {
        const auto pads = true_pads(engine.frame());
        const auto t0 = Clock::now();
        {
            ArenaRun::Scope scope(run, "a step of the arena reference");
            host_step(engine, pads);
        }
        const auto t1 = Clock::now();
        const auto step_pages = run.arena->collect();
        const auto t2 = Clock::now();
        {
            ArenaRun::Scope scope(run, "a picture");
            picture.draw(engine);
        }
        const auto t3 = Clock::now();
        const auto render_pages = run.arena->collect();
        run.harvested = true;
        const auto t4 = Clock::now();
        picture.drop();
        const double picture_ms = ms(t2, t3) + ms(t4, Clock::now());
        run.host_check("the picture's lists were cleared");
        const bool was_clean = clean;
        clean = !resets && !clean;
        if (clean) (void)run.commit();
        run.harvested = true;
        const std::size_t index = run.confirmed++;
        if (!run.compare(ref, index, "arena reference")) break;
        run.compare_hash(ref, index);
        if (index >= ref.start) {
            if (was_clean) {
                out.clean_step_ms.add(ms(t0, t1));
                out.clean_render_ms.add(picture_ms);
            } else {
                out.step_ms.add(ms(t0, t1));
                out.render_ms.add(picture_ms);
                out.frame_ms.add(ms(t0, t1) + picture_ms);
            }
            if (resets || was_clean) {
                out.step_pages.add(double(step_pages));
                out.render_pages.add(double(render_pages));
            }
        }
        if (!run.mismatches.empty()) break;
    }
    out.fixed_base = reinterpret_cast<std::uintptr_t>(run.arena->base()) == g_arena_base;
    run.scan_roots(true); // (nothing outside may point into the arena after a whole visit)
    out.escapes = run.escapes;
    const auto s = run.arena->heap()->stats();
    out.arena_top = s.top_bytes;
    out.live_bytes = s.live_bytes;
    out.live_blocks = s.live_blocks;
    out.compared = run.confirmed;
    out.mismatches = run.mismatches;
    out.host = run.host;
    out.hashes = run.hashes_compared;
    return out;
}

// ---------------------------------------------------------------- 3./4. epoch pass

struct DepthStats {
    Series total, restore, commit, track, step, resim, render, render_all, restore_pages, commit_pages;
    Series resim_pages, render_added, added_per_step; // (counting blocks; the last: added / one confirmed step's pages, per tick)
    Series step_faults, picture_faults; // (minor faults in the steps and in the first picture per tick; Linux)
    Series paid_copies;                 // (... of them copies of a page: the written pages found by restore and commit)
    std::uint64_t epochs{}, counted{};
};

struct TrialStats {
    std::uint64_t trials{}, with_start{}, window_opened{}, menus{}, menus_opened{}, topology_changed{}, joins{}, equal_after{}, ticks_after{};
    std::uint64_t weapons{}, weapons_cycled{};
    Series window, restore_ms, restore_pages;
    std::uint64_t swap_trials{};
    Series swapped_at_restore, swap_restore_ms;
};

struct EpochResult {
    std::map<std::pair<int, int>, DepthStats> depths; // (hz, depth)
    std::map<std::pair<int, int>, DepthStats> kept;   // (the timing blocks with keep_hot)
    Series fault_ns;                                  // (page_fault_cost())
    TrialStats trials;
    std::uint64_t wrong_predictions{}, stick_changes{}, stick_ticks{};
    std::uint64_t arena_top{}, shadow_pages{}, swapped_seen{};
    std::size_t confirmed{};
    std::vector<std::string> mismatches;
    HostWrites host;
    Escapes escapes;
    std::uint64_t hashes{};
    std::map<int, std::map<std::size_t, double>> tick_ms; // (the comparison pass: depth, step index -> total)
    // poison pass
    std::uint64_t heap_walks{}, heap_faults{}, crt_checks{}, crt_faults{};
    std::vector<std::string> heap_reasons;
    std::uint64_t digest = 0xcbf29ce484222325ull;
    std::uint64_t restored_pages{}, committed_pages{}; // (every epoch's, for the digest)
};

void mix(std::uint64_t& h, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        h ^= (v >> (8 * i)) & 0xFF;
        h *= 0x100000001b3ull;
    }
}

// A configuration for a run of ticks (epoch_pass).
// (No padding: its stale stack bytes in the list of blocks looked like pointers to the root scan.)
struct Block {
    int hz, depth;
    int counting; // count the pages of every phase (not timed); else timed as the product runs
    int keep;     // (a timing block with keep_hot)
    std::size_t ticks;
};
static_assert(std::has_unique_object_representations_v<Block>);

// product: every configuration in turns, with trials; poison: depth 4 in an
// arena that poisons freed blocks; compare: depth 4, then depth 8, on the
// serializer pass's ticks, timed, without trials.
enum class Pass { product, poison, compare };

int g_trial_every = 45;
std::vector<int> g_depths = {2, 4, 6, 8, 12}, g_rates = {60, 144};
int g_pageout_every = 0; // (every N-th deep trial a swap trial; 0: none)
bool g_keep_hot = false;

// What a first write to a page costs after a restore (Android: the page fault and the kernel's copy), in ns: on the
// pages the last tick wrote, in a random order, 200 times. (The pages are read first, untimed, so that each write is
// exactly one fault; the byte written is the one read: nothing changes.)
void page_fault_cost(ArenaRun& run, Series& ns) {
    if (run.arena->collect_resets()) return;
    (void)run.arena->collect();
    std::vector<std::uint32_t> pages = run.arena->dirty_list();
    if (pages.empty()) return;
    std::mt19937 rng(0xFA17);
    std::shuffle(pages.begin(), pages.end(), rng);
    for (int round = 0; round < 200; ++round) {
        (void)run.restore();
        for (const auto page : pages) {
            volatile std::byte* at = run.arena->base() + std::size_t(page) * run.arena->page_size();
            (void)*at;
        }
        const auto t0 = Clock::now();
        for (const auto page : pages) {
            volatile std::byte* at = run.arena->base() + std::size_t(page) * run.arena->page_size();
            *at = *at;
        }
        const auto t1 = Clock::now();
        for (const auto page : pages) {
            volatile std::byte* at = run.arena->base() + std::size_t(page) * run.arena->page_size() + 64;
            *at = *at;
        }
        const auto t2 = Clock::now();
        ns.add((ms(t0, t1) - ms(t1, t2)) * 1e6 / double(pages.size()));
    }
    (void)run.restore();
}

std::vector<int> int_list(const std::string& text) {
    std::vector<int> v;
    std::istringstream in(text);
    for (std::string item; std::getline(in, item, ',');)
        if (!item.empty()) v.push_back(std::stoi(item));
    if (v.empty()) throw std::runtime_error("an empty list: " + text);
    return v;
}

// The blocks of one round of the product pass, shuffled: for every
// configuration two timing blocks and one counting block.
constexpr std::size_t kBlocksPerConfig = 3;

EpochResult epoch_pass(const std::filesystem::path& data, const Scenario& sc, const Reference& ref, Pass pass, std::size_t ticks) {
    EpochResult out;
    const bool poison = pass == Pass::poison;
    ArenaRun run(data, sc, poison);
    Engine& engine = *run.engine;
    Picture picture;
    run.skip_picture(picture);
    std::mt19937 rng(0x5EED + unsigned(sc.players)), order(0xB10C);
    // The load, lockstep (the product holds the frontier through loads).
    while (run.confirmed < ref.start && run.confirmed < ref.n) {
        if (!run.confirmed_step(ref)) break;
        {
            ArenaRun::Scope scope(run, "a picture");
            picture.draw(engine);
        }
        picture.drop();
        run.scope_done();
    }
    const std::size_t remaining = ref.n > run.confirmed ? ref.n - run.confirmed : 0;
    const std::size_t configs = g_rates.size() * g_depths.size();
    // (Blocks of about 50 ticks; shorter ones in a short visit, so that the order goes round at least four times.)
    const std::size_t block_ticks = std::clamp<std::size_t>(remaining / (configs * kBlocksPerConfig * 4), 12, 50);
    std::vector<Block> blocks; // (taken from the back)
    auto next_round = [&] {
        for (const int hz : g_rates)
            for (const int d : g_depths)
                for (std::size_t k = 0; k < kBlocksPerConfig; ++k) blocks.push_back({hz, d, k == 0, g_keep_hot && k == 1, block_ticks});
        for (std::size_t i = blocks.size() - 1; i > 0; --i) std::swap(blocks[i], blocks[order() % (i + 1)]);
    };
    std::size_t end = ref.n;
    if (poison) {
        blocks.push_back({60, 4, true, false, ticks});
        end = std::min(ref.n, run.confirmed + ticks);
    } else if (pass == Pass::compare) {
        blocks.push_back({60, 8, false, false, ticks});
        blocks.push_back({60, 4, false, false, ticks});
        end = std::min(ref.n, run.confirmed + 2 * ticks);
    }
    run.arena->begin_epoch();
    run.harvested = true;
    if (pass != Pass::compare) run.scan_roots(true); // (takes stock: what points into the arena before any trial)
    std::array<PadSample, 4> last = true_pads(engine.frame() > 0 ? engine.frame() - 1 : 0);
    std::array<PadSample, 4> previous_true = last;
    double picture_debt = 0;
    // (A visit too short for 200 trials at the usual spacing, a boss stage, takes them closer together.)
    const int every = poison ? g_trial_every
                             : std::clamp(int((ref.n - std::min(ref.n, ref.start)) / 230), std::min(6, g_trial_every), g_trial_every);
    std::size_t next_trial = pass == Pass::compare ? ref.n : run.confirmed + std::size_t(every);
    char why[256] = {};
    int trial_no = 0;
    escape::DataWatch statics;
    statics.take();
    run.scan->skip(statics.copy(), statics.copy_bytes());
    // (Not a product tick: the tick after a trial, whose scans leave cold caches or swapped pages behind, and the
    // first tick of a block, whose restore undoes the previous block's depth.)
    bool skip_next = false;
    while (run.confirmed + 1 < end && run.mismatches.empty()) {
        if (blocks.empty()) next_round();
        const Block block = blocks.back();
        blocks.pop_back();
        const bool kept = block.keep && run.arena->keep_hot(true);
        if (!kept) (void)run.arena->keep_hot(false);
        DepthStats& st = (kept ? out.kept : out.depths)[{block.hz, block.depth}];
        const std::size_t block_end = std::min(end, run.confirmed + block.ticks);
        skip_next = true;
        while (run.confirmed + 1 < block_end && run.mismatches.empty()) {
            run.host_check("between scopes");
            const bool trial = run.confirmed >= next_trial;
            const bool hash = pass != Pass::compare && ref.hashes.count(run.confirmed) != 0;
            const bool instrumented = trial || skip_next || hash;
            const bool counting = block.counting != 0;
            skip_next = trial;
            // Restore to the confirmed tick.
            const auto t0 = Clock::now();
            const std::size_t restored = run.restore();
            const auto t1 = Clock::now();
            if (poison) {
                ++out.heap_walks;
                if (!run.arena->heap()->validate(why, sizeof(why))) {
                    ++out.heap_faults;
                    if (out.heap_reasons.size() < 8) out.heap_reasons.push_back(why);
                }
#ifdef _WIN32
                ++out.crt_checks;
                if (_heapchk() != _HEAPOK || !HeapValidate(GetProcessHeap(), 0, nullptr) || !_CrtCheckMemory()) ++out.crt_faults;
#endif
                if (run.confirmed % 4 == 0) run.compare_region();
            }
            // The restored state is the last confirmed tick.
            if (counting && run.confirmed > 0 && !run.compare(ref, run.confirmed - 1, "after the restore")) break;
            // The confirmed step.
            const auto pads = true_pads(engine.frame());
            for (int s = 1; s < 4; ++s) {
                ++out.stick_ticks;
                if (pads[std::size_t(s)].left.x != previous_true[std::size_t(s)].left.x ||
                    pads[std::size_t(s)].left.y != previous_true[std::size_t(s)].left.y)
                    ++out.stick_changes;
            }
            previous_true = pads;
            const auto f0 = minor_faults();
            const auto t2 = Clock::now();
            {
                ArenaRun::Scope scope(run, "a confirmed step");
                host_step(engine, pads);
            }
            const auto t3 = Clock::now();
            const auto f1 = minor_faults();
            if (counting) run.scope_done();
            const std::size_t index = run.confirmed++;
            if (!run.compare(ref, index, "confirmed step")) break;
            if (trial_no) ++out.trials.ticks_after;
            if (hash) run.compare_hash(ref, index);
            last = pads;
            const auto t4 = Clock::now();
            const std::size_t committed = run.commit();
            const auto t5 = Clock::now();
            out.restored_pages += restored;
            out.committed_pages += committed;
            if (trial) {
                // A deep wrong-pad trial: 1-60 ticks of random pads on every slot, then the restore.
                ++trial_no;
                // Every second trial a menu trial (one member opens its window program), every eighth in a stage
                // with a free slot a join.
                const bool menu = trial_no % 2 == 0;
                const int menu_slot = int(rng() % unsigned(sc.players));
                const std::uint32_t walk = rng();
                const int window = menu ? 20 + int(rng() % 41) : 1 + int(rng() % 60);
                const bool join = sc.players < 4 && trial_no % 8 == 1;
                const bool weapon = trial_no % 4 == 3;
                // (A hash, not a copy: a string made in the scope would be arena memory.)
                const auto hand = [&] {
                    return std::hash<std::string>{}(engine.get<GameSystem>()->players[std::size_t(menu_slot)].weapons[0]);
                };
                const std::size_t hand_before = hand();
                const auto topology = engine.topology_hash();
                run.host_check("topology_hash()");
                bool started = false, opened = false, own_opened = false, joined = false, cycled = false;
                statics.take();
                {
                    ArenaRun::Scope scope(run, "a trial");
                    const int join_at = join ? int(rng() % unsigned(window)) : -1;
                    for (int k = 0; k < window; ++k) {
                        if (k >= join_at && join && !joined && engine.joinable()) {
                            engine.online_join_player(sc.players, joiner_carry(), 0);
                            joined = true;
                        }
                        auto wp = wild_pads(rng);
                        if (menu) {
                            // (Only the menu's member presses START: another member's window would take the test over.)
                            for (auto& p : wp) p.buttons &= ~dw4::pad_button::start;
                            wp[std::size_t(menu_slot)] = menu_pad(k, walk, own_opened);
                        }
                        if (weapon) wp[std::size_t(menu_slot)] = weapon_pad(k, walk);
                        for (const auto& p : wp) started |= (p.buttons & dw4::pad_button::start) != 0;
                        host_step(engine, wp);
                        if (const auto* windows = engine.get<SubWindowManager>()) {
                            opened |= windows->window_open();
                            own_opened |= menu && windows->own_window_open(menu_slot);
                        }
                        cycled |= weapon && hand() != hand_before;
                    }
                }
                run.scope_done();
                const bool changed = engine.topology_hash() != topology;
                run.host_check("topology_hash()");
                // The trial's end state, for the digest (nothing else shows that a predicted run repeats).
                mix(out.digest, engine.net_fingerprint());
                const auto at_end = run.arena->heap()->stats();
                mix(out.digest, at_end.top_bytes);
                mix(out.digest, at_end.live_blocks);
                run.host_check("net_fingerprint() outside the scope");
                // A swap trial: the arena's pages go to swap before the restore.
                const bool swap = g_pageout_every > 0 && trial_no % g_pageout_every == 0 && run.arena->page_out() != 0;
                const auto swapped0 = run.arena->swapped_seen();
                const auto r0 = Clock::now();
                const std::size_t pages = run.restore();
                const auto r1 = Clock::now();
                auto& t = out.trials;
                if (swap) {
                    ++t.swap_trials;
                    t.swapped_at_restore.add(double(run.arena->swapped_seen() - swapped0));
                    t.swap_restore_ms.add(ms(r0, r1));
                }
                ++t.trials;
                t.with_start += started;
                t.window_opened += opened;
                t.menus += menu;
                t.menus_opened += own_opened;
                t.topology_changed += changed;
                t.joins += joined;
                t.weapons += weapon;
                t.weapons_cycled += cycled;
                t.window.add(window);
                t.restore_ms.add(ms(r0, r1));
                t.restore_pages.add(double(pages));
                run.last_trial = "trial " + std::to_string(trial_no) + " (" + std::to_string(window) + " ticks" + (joined ? ", a join" : "") +
                                 (opened ? ", a window" : "") + (changed ? ", the topology changed" : "") + ")";
                run.last_trial_tick = run.confirmed;
                // The detectors: what still points into the arena, the region against its shadow, the static data.
                run.compare_region();
                run.scan_roots(true);
                for (const void* word : statics.changed()) ++run.escapes.changed[word];
                if (run.compare(ref, run.confirmed - 1, "right after a trial")) ++t.equal_after;
                else break;
                run.host_check("the detectors");
                next_trial = run.confirmed + std::size_t(every / 2) + rng() % unsigned(every);
            }
            // The predicted steps to the frontier.
            const auto f2 = minor_faults();
            const auto t6 = Clock::now();
            {
                ArenaRun::Scope scope(run, "a predicted step");
                for (int k = 0; k < block.depth; ++k) host_step(engine, predicted_pads(engine.frame(), last, rng, out.wrong_predictions));
            }
            const auto t7 = Clock::now();
            const auto f3 = minor_faults();
            const std::size_t resim_pages = counting ? run.arena->dirty_pages() : 0;
            // The pictures of this tick: one at 60 Hz, 2.4 on average at 144 Hz.
            picture_debt += block.hz == 60 ? 1.0 : 144.0 / 60.0;
            int pictures = 0;
            double first_picture = 0, all_pictures = 0;
            auto f4 = f3;
            while (picture_debt >= 1.0) {
                picture_debt -= 1.0;
                const auto p0 = Clock::now();
                {
                    ArenaRun::Scope scope(run, "a picture");
                    picture.draw(engine);
                }
                picture.drop();
                const auto p1 = Clock::now();
                if (!pictures++) {
                    first_picture = ms(p0, p1);
                    f4 = minor_faults();
                }
                all_pictures += ms(p0, p1);
            }
            const std::size_t after_render = counting ? run.arena->dirty_pages() : 0;
            if (counting) {
                run.harvested = true;
                mix(out.digest, engine.net_fingerprint()); // (the predicted frontier)
                run.host_check("net_fingerprint() at the frontier");
            }
            if (instrumented) continue; // (a trial's, a hash's or a block's first tick is not a product tick)
            if (counting) {
                ++st.counted;
                st.resim_pages.add(double(resim_pages));
                st.render_added.add(double(after_render - resim_pages));
                st.added_per_step.add(committed ? double(after_render - resim_pages) / double(committed) : 0);
                continue;
            }
            ++st.epochs;
            st.step_faults.add(double((f1 - f0) + (f3 - f2)));
            st.picture_faults.add(double(f4 - f3));
            st.paid_copies.add(double(restored + committed));
            const double restore_ms = ms(t0, t1), step_ms = ms(t2, t3), commit_ms = ms(t4, t5), resim_ms = ms(t6, t7);
            const double total = restore_ms + step_ms + commit_ms + resim_ms + first_picture;
            st.restore.add(restore_ms);
            st.commit.add(commit_ms);
            st.track.add(restore_ms + commit_ms);
            st.step.add(step_ms);
            st.resim.add(step_ms + resim_ms);
            st.render.add(first_picture);
            st.render_all.add(all_pictures);
            st.total.add(total);
            st.restore_pages.add(double(restored));
            st.commit_pages.add(double(committed));
            if (pass == Pass::compare) out.tick_ms[block.depth][index] = total;
        }
    }
    if (pass == Pass::product && run.mismatches.empty()) {
        (void)run.arena->keep_hot(false);
        page_fault_cost(run, out.fault_ns);
    }
    const auto s = run.arena->heap()->stats();
    mix(out.digest, s.top_bytes);
    mix(out.digest, s.live_blocks);
    out.arena_top = s.top_bytes;
    out.shadow_pages = run.arena->shadow_pages();
    out.swapped_seen = run.arena->swapped_seen();
    out.confirmed = run.confirmed;
    out.mismatches = run.mismatches;
    out.host = run.host;
    out.escapes = run.escapes;
    out.hashes = run.hashes_compared;
    return out;
}

// ---------------------------------------------------------------- 5. serializer

struct SerialResult {
    std::map<int, Series> total, apply, save, resim;
    std::map<int, std::uint64_t> epochs, lockstep, refused;
    std::map<int, std::map<std::size_t, double>> tick_ms, lockstep_ms; // (depth, step index -> total)
    std::vector<std::string> mismatches;
    std::size_t bytes{};
};

SerialResult serializer_pass(const std::filesystem::path& data, const Scenario& sc, const Reference& ref, std::size_t ticks_per_depth) {
    SerialResult out;
    std::unique_ptr<Engine> holder;
    start(holder, data, sc);
    Engine& engine = *holder;
    Picture picture;
    std::mt19937 rng(0x5E71A1);
    std::size_t confirmed = 0;
    std::string frontier_reason; // (the predicted frontier's state before the last apply)
    auto compare = [&](std::size_t index) {
        if (engine.frame() != ref.frames[index] || engine.net_fingerprint() != ref.fp[index]) {
            out.mismatches.push_back("serializer: the confirmed step to frame " + std::to_string(engine.frame()) + " (reference " +
                                     std::to_string(ref.frames[index]) + ", the last reference tick " + std::to_string(ref.frames[ref.n - 1]) +
                                     ") differs; the frontier undone before it was " +
                                     (frontier_reason.empty() ? std::string("state-safe") : frontier_reason));
            return false;
        }
        return true;
    };
    while (confirmed < ref.start) {
        host_step(engine, true_pads(engine.frame()));
        if (!compare(confirmed++)) return out;
    }
    std::uint64_t wrong = 0;
    for (const int depth : {4, 8}) {
        std::vector<std::uint8_t> saved;
        int ahead = 0;
        const std::size_t end = std::min(ref.n, confirmed + ticks_per_depth);
        while (confirmed + 1 < end) {
            if (ahead) frontier_reason = engine.state_unsafe_reason() + (engine.pending_stage() ? " (a stage change pending)" : "");
            const std::size_t index = confirmed;
            const auto t0 = Clock::now();
            double apply_ms = 0, save_ms = 0;
            if (ahead) {
                try {
                    engine.apply_tick_state(saved);
                } catch (const std::exception& e) {
                    // A predicted topology operation (or an unsafe frontier): the product would resync.
                    ++out.refused[depth];
                    out.mismatches.push_back(std::string("serializer: apply refused (") + e.what() + "); pass ended");
                    engine.set_online(OnlineRules{});
                    return out;
                }
                apply_ms = ms(t0, Clock::now());
            }
            ahead = 0;
            const auto pads = true_pads(engine.frame());
            host_step(engine, pads);
            const auto t1 = Clock::now();
            if (!compare(confirmed++)) {
                engine.set_online(OnlineRules{});
                return out;
            }
            const auto t2 = Clock::now();
            if (!engine.state_safe()) {
                ++out.lockstep[depth];
                const auto t3 = Clock::now();
                picture.draw(engine);
                picture.drop();
                out.lockstep_ms[depth][index] = ms(t0, t1) + ms(t3, Clock::now());
                continue;
            }
            saved = engine.save_tick_state();
            out.bytes = std::max(out.bytes, saved.size());
            const auto t3 = Clock::now();
            save_ms = ms(t2, t3);
            for (int k = 0; k < depth; ++k) host_step(engine, predicted_pads(engine.frame(), pads, rng, wrong));
            ahead = depth;
            const auto t4 = Clock::now();
            picture.draw(engine);
            picture.drop();
            const auto t5 = Clock::now();
            ++out.epochs[depth];
            out.apply[depth].add(apply_ms);
            out.save[depth].add(save_ms);
            out.resim[depth].add(ms(t0, t1) - apply_ms + ms(t3, t4));
            out.total[depth].add(ms(t0, t1) + ms(t2, t5));
            out.tick_ms[depth][index] = ms(t0, t1) + ms(t2, t5);
        }
        if (ahead) {
            try {
                engine.apply_tick_state(saved);
            } catch (...) {
                engine.set_online(OnlineRules{});
                return out;
            }
        }
    }
    engine.set_online(OnlineRules{});
    return out;
}

// ---------------------------------------------------------------- the stage

struct Options {
    std::filesystem::path data;
    std::vector<Scenario> stages;
    std::size_t ticks = 20000;
    std::size_t poison_ticks = 3000;
    std::size_t serial_ticks = 1500;
    bool serial = true, poison = true;
    bool cold = false;
};

// The detectors' findings of one pass. Anything but a list of built statics
// or of changed static data fails.
void report_escapes(const Escapes& e, const std::string& pass, bool required = true) {
    std::ostringstream o;
    o << "  escapes: host blocks freed in a scope " << e.foreign_frees << ", statics built in a scope " << e.statics.size();
    if (escape::data_supported())
        o << "; " << e.scans << " root scans (" << std::fixed << std::setprecision(1) << (e.scans ? double(e.scanned_bytes) / double(e.scans) / 1048576.0 : 0)
          << " MB, " << (e.scans ? e.scan_ms / double(e.scans) : 0) << " ms each): pointers held at the start " << e.held.size() << ", new since "
          << e.fresh.size() << ", dangling " << e.dangling.size() << " holders";
    o << "; region against shadow " << e.compared_regions << " times, " << e.differing_pages << " pages differ";
    emit(o.str());
    using Named = std::map<std::string, std::uint64_t>;
    auto list = [](const char* what, const Named& m) {
        std::size_t n = 0;
        for (const auto& [name, count] : m) {
            if (++n > 40) {
                emit(std::string("    ") + what + ": " + std::to_string(m.size() - 40) + " more");
                break;
            }
            emit(std::string("    ") + what + " x" + std::to_string(count) + ": " + name);
        }
    };
    Named statics, changed;
    for (const auto& [key, n] : e.statics) statics[escape::symbol(key.first) + " in " + key.second] += n;
    for (const auto& [word, n] : e.changed) {
        auto& most = changed[escape::symbol(word)]; // (by variable: the trials that changed its busiest word)
        most = std::max(most, n);
    }
    auto holders = [](const std::map<Holder, std::uint64_t>& m) {
        Named named;
        for (const auto& [h, n] : m) named[escape::describe(h.from, h.to, h.where, h.block_size)] += n;
        return named;
    };
    list("STATIC BUILT", statics);
    list("HELD", holders(e.held));
    list("NEW POINTER", holders(e.fresh));
    list("DANGLING", holders(e.dangling));
    list("static data changed by a trial", changed);
    escape::names_done();
    if (required) check(e.clean(), pass + ": nothing escapes the arena");
}

void report_free_stacks() {
    for (const auto& f : escape::foreign_free_stacks()) {
        emit("  host block freed in a scope x" + std::to_string(f.count) + ":");
        for (unsigned i = 0; i < f.depth; ++i) emit("    " + escape::describe(f.frames[i]));
    }
    escape::names_done();
}

// Without the warm-up of a reference pass: every static of the visit is built
// inside a scope, and those that keep arena memory are listed. This is what a
// product build would have to warm up or give host memory. The statics it
// leaves behind point into an arena that is gone, so the program ends here
// without its exit handlers.
[[noreturn]] void cold_pass(const Options& opt, Scenario sc) {
    for (auto& c : sc.stage) c = char(std::tolower(static_cast<unsigned char>(c)));
    ArenaRun run(opt.data, sc, false);
    Picture picture;
    run.skip_picture(picture);
    while (run.engine->frame() < opt.ticks) {
        {
            ArenaRun::Scope scope(run, "a step");
            host_step(*run.engine, true_pads(run.engine->frame()));
        }
        {
            ArenaRun::Scope scope(run, "a picture");
            picture.draw(*run.engine);
        }
        picture.drop();
    }
    run.scan_roots(true);
    emit("== cold pass " + sc.stage + " x" + std::to_string(sc.players) + ": " + std::to_string(run.engine->frame()) + " ticks without a warm-up");
    report_escapes(run.escapes, "cold pass", false);
    if (g_out) g_out.close();
    std::cout << std::flush;
    std::_Exit(0);
}

void run_stage(const Options& opt, Scenario sc) {
    for (auto& c : sc.stage) c = char(std::tolower(static_cast<unsigned char>(c))); // (the engine's stage names)
    const auto t0 = Clock::now();
    std::ostringstream head;
    head << "== " << sc.stage << " x" << sc.players;
    emit(head.str());
    const Reference ref = reference_pass(opt.data, sc, opt.ticks);
    {
        std::ostringstream o;
        std::uint64_t chain = 0xcbf29ce484222325ull;
        for (const auto fp : ref.fp) mix(chain, fp);
        o << "reference (CRT heap): " << ref.n << " ticks, load end " << ref.load_end << ", rollback from step " << ref.start << ", "
          << ref.hashes.size() << " tick state hashes; fingerprint chain " << std::hex << chain << std::dec << "; " << std::fixed << std::setprecision(1) << ref.seconds << " s";
        emit(o.str());
    }
    if (!ref.start || ref.n < ref.start + 1000) {
        emit("  stage too short for the passes");
        ++g_failures;
        return;
    }
    const auto ar = arena_reference(opt.data, sc, ref);
    {
        std::ostringstream o;
        o << "arena reference: " << ar.compared << " ticks compared, " << ar.hashes << " hashes, " << ar.mismatches.size() << " mismatches, host writes "
          << ar.host.pages << " pages; arena top " << ar.arena_top / (1 << 20) << " MB (live " << ar.live_bytes / (1 << 20) << " MB in "
          << ar.live_blocks << " blocks)" << (ar.fixed_base ? "" : "; NOT at the fixed base: layouts differ between runs");
        emit(o.str());
        emit("  lockstep ms p50/p95/p99/max: step+traversal " + quad(ar.step_ms) + ", picture " + quad(ar.render_ms) + ", frame " + quad(ar.frame_ms));
        emit("  pages per plain step p50/p95/p99/max: " + quad(ar.step_pages, 0) + "; added by the picture " + quad(ar.render_pages, 0));
        if (ar.clean_step_ms.n())
            emit("  the same right after a commit (every second tick: the page faults of the write tracking): step+traversal " + quad(ar.clean_step_ms) +
                 ", picture " + quad(ar.clean_render_ms));
        for (const auto& m : ar.mismatches) emit("  MISMATCH " + m);
        for (const auto& [w, n] : ar.host.where) emit("  HOST WRITE " + std::to_string(n) + " pages after " + w);
        check(ar.mismatches.empty() && ar.compared == ref.n, sc.stage + ": arena reference equals the CRT reference");
        check(ar.host.pages == 0, sc.stage + ": no host write in the arena reference");
        report_escapes(ar.escapes, sc.stage + " arena reference");
    }
    const auto ep = epoch_pass(opt.data, sc, ref, Pass::product, 0);
    {
        std::ostringstream o;
        o << "epoch pass: " << ep.confirmed << " confirmed ticks compared, " << ep.hashes << " hashes, " << ep.mismatches.size()
          << " mismatches, host writes " << ep.host.pages << " pages; arena top " << ep.arena_top / (1 << 20) << " MB, shadow "
          << ep.shadow_pages * 4096 / (1 << 20) << " MB in use; remote sticks changed on " << std::fixed << std::setprecision(1)
          << (ep.stick_ticks ? 100.0 * double(ep.stick_changes) / double(ep.stick_ticks) : 0) << " % of ticks; " << ep.wrong_predictions
          << " wrong predicted presses";
        emit(o.str());
        emit("  timing blocks (the harvest inside restore and commit): hz depth ticks | total ms p50/p95/p99/max | track (restore+commit) | "
             "restore | commit | resim (confirmed + d) | picture (1) | pictures/tick | pages restore | commit");
        for (const auto& [key, st] : ep.depths) {
            std::ostringstream r;
            r << "  " << key.first << ' ' << key.second << ' ' << st.epochs << " | " << quad(st.total) << " | " << quad(st.track) << " | "
              << quad(st.restore) << " | " << quad(st.commit) << " | " << quad(st.resim) << " | " << quad(st.render) << " | "
              << quad(st.render_all) << " | " << quad(st.restore_pages, 0) << " | " << quad(st.commit_pages, 0);
            emit(r.str());
        }
        emit("  counting blocks: hz depth ticks | pages predicted steps p50/p95/p99/max | picture-added | added / one confirmed step, per tick | "
             "added p95 / predicted p95");
        for (const auto& [key, st] : ep.depths) {
            std::ostringstream r;
            r << "  " << key.first << ' ' << key.second << ' ' << st.counted << " | " << quad(st.resim_pages, 0) << " | " << quad(st.render_added, 0)
              << " | " << quad(st.added_per_step) << " | " << std::fixed << std::setprecision(2)
              << (st.resim_pages.pct(0.95) > 0 ? st.render_added.pct(0.95) / st.resim_pages.pct(0.95) : 0);
            emit(r.str());
        }
        if (ep.fault_ns.n()) {
            const double ns = ep.fault_ns.pct(0.5);
            emit("  a first write to a page this stage writes (fault + copy), ns, 200 rounds p50/p95/p99/max: " + quad(ep.fault_ns, 0));
            emit("  tracking with its page faults: mode hz depth ticks | faults per tick in the steps p50/p95/p99/max | in the picture | pages copied by a fault | "
                 "restore + commit + all faults at the median cost, ms | total ms");
            for (const auto* table : {&ep.depths, &ep.kept})
                for (const auto& [key, st] : *table) {
                    Series with;
                    for (std::size_t i = 0; i < st.track.n(); ++i) with.add(st.track.v[i] + (st.step_faults.v[i] + st.picture_faults.v[i]) * ns * 1e-6);
                    std::ostringstream r;
                    r << "  " << (table == &ep.kept ? "keep-hot " : "drop ") << key.first << ' ' << key.second << ' ' << st.track.n() << " | " << quad(st.step_faults, 0)
                      << " | " << quad(st.picture_faults, 0) << " | " << (table == &ep.kept ? std::string("-") : quad(st.paid_copies, 0)) << " | " << quad(with) << " | "
                      << quad(st.total);
                    emit(r.str());
                }
        }
        if (!ep.kept.empty()) emit("  timing blocks with the often written pages kept (keep-hot), columns as above:");
        for (const auto& [key, st] : ep.kept) {
            std::ostringstream r;
            r << "  " << key.first << ' ' << key.second << ' ' << st.epochs << " | " << quad(st.total) << " | " << quad(st.track) << " | "
              << quad(st.restore) << " | " << quad(st.commit) << " | " << quad(st.resim) << " | " << quad(st.render) << " | "
              << quad(st.render_all) << " | " << quad(st.restore_pages, 0) << " | " << quad(st.commit_pages, 0);
            emit(r.str());
        }
        const auto& t = ep.trials;
        std::ostringstream tr;
        tr << "  deep trials: " << t.trials << " (" << t.with_start << " with START, " << t.window_opened << " with a window program, "
           << t.menus_opened << " of " << t.menus << " menu trials opened the member's own, " << t.topology_changed << " changed the topology, "
           << t.weapons_cycled << " of " << t.weapons << " weapon trials changed the hand, "
           << t.joins << " with a join); window p50/max " << t.window.pct(0.5) << '/' << t.window.max() << " ticks; restore ms " << quad(t.restore_ms)
           << ", pages " << quad(t.restore_pages, 0) << "; " << t.ticks_after << " confirmed ticks after the first trial, "
           << ep.mismatches.size() << " mismatches (the evidence; " << t.equal_after << " equal right after the restore reads arena memory only)";
        emit(tr.str());
        if (t.swap_trials) {
            std::ostringstream sw;
            sw << "  swap trials (MADV_PAGEOUT of both views before the restore): " << t.swap_trials << "; written pages found swapped by the restore "
               << quad(t.swapped_at_restore, 0) << "; restore ms " << quad(t.swap_restore_ms) << "; swapped pages seen in all scans "
               << ep.swapped_seen;
            emit(sw.str());
            check(t.swapped_at_restore.max() > 0, sc.stage + ": the swap trials put written pages into swap");
        }
        for (const auto& m : ep.mismatches) emit("  MISMATCH " + m);
        for (const auto& [w, n] : ep.host.where) emit("  HOST WRITE " + std::to_string(n) + " pages after " + w);
        check(ep.mismatches.empty(), sc.stage + ": every confirmed tick of the epoch pass equals the reference");
        check(ep.host.pages == 0, sc.stage + ": no host write in the epoch pass (the probe's host surface)");
        report_escapes(ep.escapes, sc.stage + " epoch pass");
        check(t.trials >= 200, sc.stage + ": at least 200 deep trials");
        std::ostringstream d;
        d << "digest " << sc.stage << ' ' << std::hex << ep.digest << std::dec << " confirmed " << ep.confirmed << " trials " << t.trials
          << " starts " << t.with_start << " windows " << t.window_opened << " topology " << t.topology_changed << " weapons " << t.weapons_cycled
          << " joins " << t.joins
          << " mismatches " << ep.mismatches.size() << " host " << ep.host.pages << " wrong " << ep.wrong_predictions << " pages restored "
          << ep.restored_pages << " committed " << ep.committed_pages;
        emit(d.str());
    }
    if (opt.poison) {
        const auto pp = epoch_pass(opt.data, sc, ref, Pass::poison, opt.poison_ticks);
        std::ostringstream o;
        o << "poison pass (depth 4, 0xDD in freed arena blocks): " << pp.confirmed << " ticks, " << pp.trials.trials << " deep trials ("
          << pp.trials.window_opened << " with a window, " << pp.trials.joins << " joins), " << pp.mismatches.size() << " mismatches; "
          << pp.heap_walks << " arena heap walks, " << pp.heap_faults << " faults; " << pp.crt_checks << " CRT heap checks, " << pp.crt_faults
          << " faults; host writes " << pp.host.pages << " pages";
        emit(o.str());
        for (const auto& m : pp.mismatches) emit("  MISMATCH " + m);
        for (const auto& w : pp.heap_reasons) emit("  HEAP " + w);
        check(pp.mismatches.empty() && pp.heap_faults == 0 && pp.crt_faults == 0, sc.stage + ": poison pass clean");
        report_escapes(pp.escapes, sc.stage + " poison pass");
    }
    if (opt.serial) {
        const auto sr = serializer_pass(opt.data, sc, ref, opt.serial_ticks);
        emit("serializer (Round J tick state, CRT heap; per tick apply + confirmed step + save + d predicted + 1 picture; max state " +
             std::to_string(sr.bytes / 1024) + " KB):");
        for (const auto& [depth, s] : sr.total) {
            std::ostringstream o;
            o << "  depth " << depth << ": " << sr.epochs.at(depth) << " epochs (lockstep at unsafe ticks "
              << (sr.lockstep.count(depth) ? sr.lockstep.at(depth) : 0) << ") total " << quad(s) << " | apply " << quad(sr.apply.at(depth))
              << " | save " << quad(sr.save.at(depth)) << " | resim " << quad(sr.resim.at(depth));
            emit(o.str());
        }
        for (const auto& m : sr.mismatches) emit("  " + m);
        // The arena on the same ticks.
        const auto cp = epoch_pass(opt.data, sc, ref, Pass::compare, opt.serial_ticks);
        for (const auto& m : cp.mismatches) emit("  MISMATCH " + m);
        check(cp.mismatches.empty(), sc.stage + ": comparison pass equals the reference");
        for (const auto& [depth, ticks] : cp.tick_ms) {
            Series serial, arena, ratio, serial_all, arena_all;
            for (const auto& [index, arena_ms] : ticks) {
                const auto find = [&](const std::map<int, std::map<std::size_t, double>>& m) -> const double* {
                    const auto d = m.find(depth);
                    if (d == m.end()) return nullptr;
                    const auto i = d->second.find(index);
                    return i == d->second.end() ? nullptr : &i->second;
                };
                if (const double* v = find(sr.tick_ms)) {
                    serial.add(*v);
                    arena.add(arena_ms);
                    ratio.add(*v / arena_ms);
                    serial_all.add(*v);
                    arena_all.add(arena_ms);
                } else if (const double* l = find(sr.lockstep_ms)) {
                    serial_all.add(*l);
                    arena_all.add(arena_ms);
                }
            }
            std::ostringstream o;
            o << "  same ticks, depth " << depth << ": " << serial.n() << " ticks where the serializer predicts: serializer " << quad(serial) << ", arena "
              << quad(arena) << ", ratio per tick " << quad(ratio, 1) << "; all " << serial_all.n() << " ticks (the serializer's " << serial_all.n() - serial.n()
              << " in lockstep included): serializer " << quad(serial_all) << ", arena " << quad(arena_all);
            emit(o.str());
        }
    }
    std::ostringstream o;
    o << "stage time " << std::fixed << std::setprecision(1) << ms(t0, Clock::now()) / 1000.0 << " s";
    emit(o.str());
}

} // namespace

#if defined(__ANDROID__) && !defined(DW4_ANDROID_STANDALONE_PROBE)
// Called by the debug APK's --rollback-probe mode, src/rollback/android_probe_entry.cpp.
int dw4_rollback_probe_main(int argc, char** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        Options opt;
        bool unit = false;
        std::string out_path;
        std::vector<std::string> args(argv + 1, argv + argc);
        for (std::size_t i = 0; i < args.size(); ++i) {
            const auto& a = args[i];
            auto next = [&]() -> std::string {
                if (i + 1 >= args.size()) throw std::runtime_error("missing value after " + a);
                return args[++i];
            };
            if (a == "--unit") unit = true;
            else if (a == "--stage") {
                Scenario sc;
                sc.stage = next();
                sc.players = std::stoi(next());
                opt.stages.push_back(sc);
            } else if (a == "--ticks") opt.ticks = std::stoull(next());
            else if (a == "--out") out_path = next();
            else if (a == "--card-dir") g_card_dir = next();
            else if (a == "--arena-mb") g_arena_mb = std::stoull(next());
            else if (a == "--trial-every") g_trial_every = std::stoi(next());
            else if (a == "--poison-ticks") opt.poison_ticks = std::stoull(next());
            else if (a == "--serial-ticks") opt.serial_ticks = std::stoull(next());
            else if (a == "--skip-serial") opt.serial = false;
            else if (a == "--skip-poison") opt.poison = false;
            else if (a == "--cold") opt.cold = true;
            else if (a == "--depths") g_depths = int_list(next());
            else if (a == "--rates") g_rates = int_list(next());
            else if (a == "--pageout-every") g_pageout_every = std::stoi(next());
            else if (a == "--keep-hot") g_keep_hot = true;
            else if (!a.empty() && a[0] != '-') opt.data = a;
            else throw std::runtime_error("unknown argument " + a);
        }
        if (!out_path.empty()) g_out.open(out_path, std::ios::app);
        unit_checks();
        if (unit) return g_failures ? 1 : 0;
        if (opt.data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) opt.data = env;
        if (opt.data.empty() || !std::filesystem::exists(opt.data)) {
            std::cout << "rollback probe: no game data (DW4_TEST_DATA), measurement skipped" << std::endl;
            return g_failures ? 1 : 0;
        }
        if (g_card_dir.empty()) g_card_dir = std::filesystem::temp_directory_path() / "dw4_rollback_probe_cards";
        if (opt.stages.empty()) opt.stages = {{"stag0102", 4}, {"stag0101", 2}, {"dng101b1", 4}, {"stagBS02", 4}};
        {
            std::ostringstream o;
            o << "rollback probe: arena " << g_arena_mb << " MB at a fixed base, " << opt.ticks << " reference ticks per stage, a deep trial about every "
              << g_trial_every << " ticks";
            if (g_pageout_every) o << ", every " << g_pageout_every << ". trial a swap trial";
            emit(o.str());
        }
        if (opt.cold) cold_pass(opt, opt.stages.front());
        // (The unit checks' planted frees are listed too: they happened before this.)
        const auto planted = escape::foreign_frees();
        for (const auto& sc : opt.stages) run_stage(opt, sc);
        if (escape::foreign_frees() != planted) report_free_stacks();
        std::ostringstream o;
        o << "rollback probe: " << g_checks << " checks, " << g_failures << " failures";
        emit(o.str());
        return g_failures ? 1 : 0;
    } catch (const std::exception& e) {
        std::cerr << "rollback probe failure: " << e.what() << std::endl;
        std::cout << "rollback probe failure: " << e.what() << std::endl;
        return 1;
    }
}
