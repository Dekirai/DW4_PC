// Where the program's engine lives (engine_home.hpp).
//
// The arena's order of life: made once in the constructor, emptied before every
// engine (StateArena::reset), so that the Engine object is its first block each
// time. Only a session's engine is constructed and destroyed inside the arena's
// scope. An offline one has nothing but the object there: its members are blocks
// of the CRT heap, which must not be freed inside a scope either.
#include "dw4/engine/preview.hpp"
#include "engine_home.hpp"

#if defined(DW4_ROLLBACK)

#include "../rollback/arena_heap.hpp"
#include "rollback_counts.hpp"

#include "dw4/engine/document_store.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/random.hpp"
#include "dw4/engine/sound_store.hpp"
#include "dw4/state_scope.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <fstream>
#include <ios>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <system_error>

namespace dw4::game {

namespace {

constexpr std::size_t kArenaMbLeast = 64, kArenaMbMost = 2048;

using Clock = std::chrono::steady_clock;

std::uint64_t ns_since(Clock::time_point start) {
    return std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
}

std::string_view env(const char* name) {
    const char* value = std::getenv(name);
    return value ? std::string_view(value) : std::string_view();
}

// The home's calls stand between the entries: inside one, the arena's scope is
// open and a function of the engine is still running.
void between_entries(const char* what) {
    if (rollback::entry_depth() == 0 && rollback::current_heap() == nullptr) return;
    throw std::logic_error(std::string("rollback: ") + what + " inside an entry of the engine");
}

// The C++ runtime builds some objects at their first use and keeps them for the
// program's life: MSVC's facets of the classic locale (codecvt with the first
// file that is opened, num_put and num_get with the first number a stream
// writes or reads) and a list node for each, all with operator new. Built inside
// the arena's scope they would be gone after the next restore. So everything
// the engine's streams use is used once here (docs/ROLLBACK_B2.md, "What the
// next stage takes over", 3), with no game data.
void warm_up() {
    const std::locale locale;
    (void)std::use_facet<std::codecvt<char, char, std::mbstate_t>>(locale);
    (void)std::use_facet<std::ctype<char>>(locale);
    {
#if defined(_WIN32)
        const char* const nothing = "NUL";
#else
        const char* const nothing = "/dev/null";
#endif
        std::ofstream out(nothing, std::ios::binary);
        out.put(' ');
        std::ifstream in(nothing, std::ios::binary);
        (void)in.get();
    }
    // The generator's text form is what a stage snapshot and the net
    // fingerprint write; the read goes into a copy.
    std::ostringstream text;
    text << engine::fight::generator() << ' ' << -1 << ' ' << 2u << ' ' << std::uint64_t(3) << ' ' << 1.5 << ' ' << 2.5f << ' ' << true << ' ' << std::hex << 255;
    std::istringstream words(text.str());
    engine::SystemRandom random;
    int a = 0;
    unsigned b = 0;
    std::uint64_t c = 0;
    double d = 0;
    float e = 0;
    bool f = false;
    std::string rest;
    words >> random >> a >> b >> c >> d >> e >> f;
    std::getline(words, rest);
    // The host stores (docs/ROLLBACK_D2.md): statics of the engine's too.
    (void)engine::document_store();
    (void)engine::bank_store();
    (void)engine::adx_store();
}

// What a restore may take back that a host cache knows by a serial or an
// address (rollback_counts.hpp).
struct Marks {
    std::uint64_t load = 0; // StageSnapshot::serial (0: none yet)
    std::string stage;
    std::uint64_t files = 0; // a digest of the loaded packages
    bool movie = false, still = false;
    std::uint32_t movie_serial = 0, still_serial = 0;
};

// Outside every entry: nothing here writes the arena (get<T>() does not keep
// its answer then).
Marks marks_of(const engine::Engine& engine) {
    Marks m;
    if (const auto* snapshot = engine.stage_snapshot()) m.load = snapshot->serial;
    m.stage = engine.stage_name();
    std::uint64_t h = 0xCBF29CE484222325ull; // (FNV-1a)
    const auto bytes = [&h](const void* data, std::size_t n) {
        const auto* p = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
    };
    for (const auto& file : engine.loaded_files()) {
        const std::size_t length = file.logical_path.size();
        bytes(&length, sizeof(length));
        bytes(file.logical_path.data(), length);
    }
    m.files = h;
    if (const auto* sound = engine.get<engine::SoundManager>()) {
        if (const auto* movie = sound->movie()) {
            m.movie = true;
            m.movie_serial = movie->serial;
        }
        const auto& still = sound->movie_still();
        m.still = still.picture >= 0;
        m.still_serial = still.serial;
    }
    return m;
}

void count_restore(const Marks& before, const Marks& after) {
    RollbackCounts& counts = rollback_counts();
    ++counts.restores;
    if (before.load != after.load || before.stage != after.stage) ++counts.loads;
    else if (before.files != after.files) ++counts.packages;
    if (before.movie != after.movie || before.movie_serial != after.movie_serial || before.still != after.still || before.still_serial != after.still_serial)
        ++counts.movies;
}

} // namespace

HomeOptions HomeOptions::from_environment() {
    HomeOptions options;
    options.enabled = env("DW4_ROLLBACK") == "1";
    options.keep_hot = env("DW4_ROLLBACK_KEEP_HOT") != "0";
    if (const auto text = env("DW4_ROLLBACK_ARENA_MB"); !text.empty()) {
        std::size_t mb = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), mb);
        if (error == std::errc() && end == text.data() + text.size() && mb >= kArenaMbLeast && mb <= kArenaMbMost) options.arena_bytes = mb << 20;
        else
            std::fprintf(stderr, "rollback: DW4_ROLLBACK_ARENA_MB=%.*s is not a number from %zu to %zu; %zu is used\n", int(std::min<std::size_t>(text.size(), 40)), text.data(),
                         kArenaMbLeast, kArenaMbMost, options.arena_bytes >> 20);
    }
    options.guard = rollback::GuardModes::from_environment();
    return options;
}

EngineHome::EngineHome(const HomeOptions& options) : options_(options) {
    if (!options_.enabled) return;
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL > 0
    // (Every debug container allocates a proxy when it is made, also the
    // engine's process-wide lists: they would take it from the arena.)
    std::fputs("rollback: a build with iterator debugging cannot use the arena; the switch stays off\n", stderr);
    options_.enabled = false;
#else
    try {
        make_arena();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "rollback: no arena, the switch stays off: %s\n", e.what());
        guard_.reset();
        arena_.reset();
        options_.enabled = false;
    }
#endif
}

void EngineHome::make_arena() {
    between_entries("the home made");
    warm_up();
    arena_ = rollback::StateArena::create(options_.arena_bytes, options_.preferred_base ? options_.preferred_base : rollback::StateArena::kUsualBase);
    // Android: a page the backend keeps writable shows no second write, so the
    // guard's check for host writes and keep_hot exclude each other. A debug
    // build is there to find mistakes, any other one to be measured.
    bool keep_hot = options_.keep_hot;
    if (options_.guard.writes && !arena_->collect_resets()) {
#if defined(NDEBUG)
        std::fputs("rollback guard: the mode writes needs a debug build here; it is off\n", stderr);
        options_.guard.writes = false;
#else
        keep_hot = false;
#endif
    }
    (void)arena_->keep_hot(keep_hot);
    // The system generator is a static of the engine's, 2.5 KB of state outside
    // the region. (Every Engine constructor seeds it again.)
    arena_->add_external(&engine::fight::generator(), sizeof(engine::SystemRandom));
    if (options_.guard.any()) {
        guard_ = std::make_unique<rollback::ArenaGuard>(*arena_, options_.guard);
        guard_->set_drop([this] { drop(); });
    }
}

EngineHome::~EngineHome() {
    destroy();
    guard_.reset();
    arena_.reset();
}

void EngineHome::destroy() {
    if (!engine_) return;
    drop();
    engine::Engine* const old = std::exchange(engine_, nullptr);
    if (!in_arena_) {
        old->~Engine();
        return;
    }
    engine::previewing = false;
    if (guard_) guard_->stopping();
    {
        const rollback::ArenaScope scope(arena_->heap());
        old->~Engine();
    }
    rollback::set_home(nullptr, nullptr, 0);
    in_arena_ = committed_ = false;
    confirmed_ = true;
    // The object's own block is left. Anything else belongs to someone outside
    // the engine, who will free it into a heap that no longer knows it.
    if (const auto left = arena_->heap()->stats().live_blocks; left > 1)
        std::fprintf(stderr, "rollback: %llu blocks of the ended session's engine are still held from outside\n", static_cast<unsigned long long>(left - 1));
}

template <class Make> engine::Engine& EngineHome::construct(EnginePlace place, const Make& make) {
    between_entries("a new engine"); // (before the old one is gone)
    destroy();
    if (!arena_) return *(engine_ = make(static_cast<void*>(storage_)));

    arena_->reset();
    rollback::ArenaHeap* const heap = arena_->heap();
    heap->set_poison(options_.guard.poison);
    void* const at = heap->allocate(sizeof(engine::Engine), alignof(engine::Engine));
    if (!arena_at_) arena_at_ = at;
    if (at != arena_at_) {
        // (Every reference the program holds to its engine would be wrong.)
        std::fputs("rollback: the engine's place in the arena has moved\n", stderr);
        std::abort();
    }
    if (place == EnginePlace::offline) return *(engine_ = make(at));

    // The home is known only while a session's engine lives: an offline engine's
    // own members lie in the region too, and an entry that finds its object by
    // the address (DW4_OBJECT_ENTRY) must not open the arena for them.
    rollback::set_home(heap, arena_->base(), arena_->size());
    engine::Engine* made = nullptr;
    try {
        const rollback::ArenaScope scope(heap);
        made = make(at);
    } catch (const std::logic_error& e) {
        rollback::set_home(nullptr, nullptr, 0);
        throw std::logic_error(std::string(e.what()));
    } catch (const std::runtime_error& e) {
        rollback::set_home(nullptr, nullptr, 0);
        throw std::runtime_error(std::string(e.what()));
    } catch (...) {
        rollback::set_home(nullptr, nullptr, 0);
        throw;
    }
    engine_ = made;
    in_arena_ = true;
    committed_ = false;
    confirmed_ = true;
    costs_ = {};
    if (guard_) {
        guard_->name_range("Engine", at, sizeof(engine::Engine));
        guard_->set_confirmed(true);
        guard_->started();
    }
    return *engine_;
}

engine::Engine& EngineHome::replace(const std::filesystem::path& data, EnginePlace place) {
    return construct(place, [&data](void* at) { return ::new (at) engine::Engine(data); });
}

engine::Engine& EngineHome::replace(const MountedResources& resources, EnginePlace place) {
    // (The copy is made where the engine is: for a session inside the scope.)
    return construct(place, [&resources](void* at) { return ::new (at) engine::Engine(resources); });
}

void EngineHome::clear() {
    between_entries("the engine's end");
    destroy();
}

std::size_t EngineHome::commit() {
    if (!in_arena_) return 0;
    if (!confirmed_) throw std::logic_error("rollback: refusing to commit a guessed step");
    between_entries("commit");
    const auto checked = guard_ ? Clock::now() : Clock::time_point{};
    if (guard_) guard_->before_commit();
    const auto start = Clock::now();
    const std::size_t pages = arena_->commit();
    const std::uint64_t ns = ns_since(start);
    ++costs_.commits;
    costs_.commit_ns += ns;
    costs_.commit_max_ns = std::max(costs_.commit_max_ns, ns);
    costs_.commit_pages += pages;
    committed_ = confirmed_ = true;
    if (guard_) {
        guard_->set_confirmed(true);
        guard_->after_commit();
        diagnostic_ms_ = double(ns_since(checked) - ns) / 1e6;
    }
    // The live state is the confirmed one now, and no restore goes back behind it: what it does not name may go
    // (docs/ROLLBACK_D2.md). Nowhere else: a predicted state may have let go of what a restore names again.
    engine_->sweep_stores(SweepRule::confirmed, [this] { drop(); });
    return pages;
}

void EngineHome::predict() {
    if (!in_arena_) return;
    if (!committed_ || !confirmed_) throw std::logic_error("rollback: prediction requires a confirmed commit");
    engine::previewing = true;
    confirmed_ = false;
    if (guard_) guard_->set_confirmed(false);
}

std::size_t EngineHome::restore() {
    if (!in_arena_) return 0;
    between_entries("restore");
    if (!committed_) throw std::logic_error("rollback: restore before the first commit");
    const auto checked = guard_ ? Clock::now() : Clock::time_point{};
    if (guard_) guard_->before_restore();
    if (guard_) diagnostic_ms_ = double(ns_since(checked)) / 1e6;
    const Marks before = marks_of(*engine_);
    const auto start = Clock::now();
    const std::size_t pages = arena_->restore();
    engine::previewing = false;
    const std::uint64_t ns = ns_since(start);
    ++costs_.restores;
    costs_.restore_ns += ns;
    costs_.restore_max_ns = std::max(costs_.restore_max_ns, ns);
    costs_.restore_pages += pages;
    confirmed_ = true;
    if (guard_) {
        // (At once: the shadow is compared before anyone can write again.)
        const auto check_start = Clock::now();
        guard_->set_confirmed(true);
        guard_->after_restore();
        diagnostic_ms_ += double(ns_since(check_start)) / 1e6;
    }
    count_restore(before, marks_of(*engine_));
    drop();
    return pages;
}

void EngineHome::on_drop(std::function<void()> listener) {
    const HostHeapScope host;
    drops_.push_back(std::move(listener));
}

void EngineHome::drop() {
    for (const auto& listener : drops_) listener();
}

std::string EngineHome::summary() const {
    if (!arena_) return {};
    const auto mb = [this](std::uint64_t pages) { return double(pages) * double(arena_->page_size()) / double(1 << 20); };
    const auto average = [](std::uint64_t sum, std::uint64_t n) { return n ? double(sum) / double(n) : 0.0; };
    char line[400];
    std::snprintf(line, sizeof(line),
                  "arena %zu MB, %.1f used, shadow %.1f; commits %llu (%.0f pages, %.2f ms, at most %.2f ms); restores %llu (%.0f pages, %.2f ms, at most %.2f ms)",
                  arena_->size() >> 20, double(arena_->heap()->peak_bytes()) / double(1 << 20), mb(arena_->shadow_pages()), static_cast<unsigned long long>(costs_.commits),
                  average(costs_.commit_pages, costs_.commits), average(costs_.commit_ns, costs_.commits) / 1e6, double(costs_.commit_max_ns) / 1e6,
                  static_cast<unsigned long long>(costs_.restores), average(costs_.restore_pages, costs_.restores), average(costs_.restore_ns, costs_.restores) / 1e6,
                  double(costs_.restore_max_ns) / 1e6);
    std::string text = line;
    if (guard_) text += "; " + guard_->summary();
    return text;
}

} // namespace dw4::game

#endif
