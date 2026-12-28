// The engine's home and the arena's reset (src/game/engine_home.hpp,
// src/rollback/state_arena.hpp; docs/ROLLBACK_D1.md "Where the engine lives").
// Built with DW4_ROLLBACK on Windows only.
//
// Without game data: engines on empty resources, as tests/messenger_tests.cpp
// makes them. With it (argument 1 or DW4_TEST_DATA; read only): an online
// session's engine in stag0101 is committed, stepped on and restored.
#include "confirmed_outputs.hpp"
#include "engine_home.hpp"
#include "rollback_counts.hpp"

#include "arena_heap.hpp"
#include "state_arena.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/state_scope.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::MountedResources;
using dw4::PadSample;
using dw4::game::EngineHome;
using dw4::game::EnginePlace;
using dw4::game::HomeOptions;
using dw4::game::rollback_counts;
using dw4::rollback::ArenaHeap;
using dw4::rollback::ArenaScope;
using dw4::rollback::StateArena;

int g_checks = 0, g_failures = 0;
void check(bool ok, const std::string& what) {
    ++g_checks;
    if (ok) return;
    ++g_failures;
    std::cout << "  FAIL " << what << std::endl;
}
// (The rest of a part makes no sense without this one.)
void need(bool ok, const std::string& what) {
    check(ok, what);
    if (!ok) throw std::runtime_error("stopped after: " + what);
}
template <class Error, class Call> bool throws(const Call& call) {
    try {
        call();
    } catch (const Error&) {
        return true;
    }
    return false;
}

void set_env(const char* name, const char* value) { _putenv_s(name, value); } // ("" unsets it)

// The arena on, as small as the switch allows (its shadow takes the same again).
HomeOptions arena_on(std::size_t mb = 64) {
    HomeOptions options;
    options.enabled = true;
    options.arena_bytes = mb << 20;
    return options;
}

bool walks(const ArenaHeap& heap) {
    char why[256] = {};
    if (heap.validate(why, sizeof(why))) return true;
    std::cout << "  (heap: " << why << ")" << std::endl;
    return false;
}

// ---------------------------------------------------------------- without data

void environment() {
    const HomeOptions defaults;
    for (const char* name : {"DW4_ROLLBACK", "DW4_ROLLBACK_ARENA_MB", "DW4_ROLLBACK_KEEP_HOT", "DW4_ROLLBACK_GUARD"}) set_env(name, "");
    HomeOptions read = HomeOptions::from_environment();
    check(!read.enabled && read.keep_hot && read.arena_bytes == defaults.arena_bytes && !read.guard.any(), "environment: nothing set is the switch off and the defaults");
    set_env("DW4_ROLLBACK", "1");
    set_env("DW4_ROLLBACK_ARENA_MB", "128");
    set_env("DW4_ROLLBACK_KEEP_HOT", "0");
    set_env("DW4_ROLLBACK_GUARD", "frees,poison");
    read = HomeOptions::from_environment();
    check(read.enabled && !read.keep_hot && read.arena_bytes == std::size_t(128) << 20, "environment: the switch, the size, keep_hot off");
    check(read.guard.frees && read.guard.poison && !read.guard.writes, "environment: the guard's modes");
    for (const char* wrong : {"63", "2049", "abc", "128MB", "-1", "99999999999999999999999"}) {
        set_env("DW4_ROLLBACK_ARENA_MB", wrong);
        check(HomeOptions::from_environment().arena_bytes == defaults.arena_bytes, std::string("environment: the size ") + wrong + " is refused");
    }
    for (const auto [text, mb] : {std::pair<const char*, std::size_t>{"64", 64}, {"2048", 2048}}) {
        set_env("DW4_ROLLBACK_ARENA_MB", text);
        check(HomeOptions::from_environment().arena_bytes == mb << 20, std::string("environment: the size ") + text + " is taken");
    }
    set_env("DW4_ROLLBACK", "0");
    check(!HomeOptions::from_environment().enabled, "environment: DW4_ROLLBACK=0 is off");
    for (const char* name : {"DW4_ROLLBACK", "DW4_ROLLBACK_ARENA_MB", "DW4_ROLLBACK_KEEP_HOT", "DW4_ROLLBACK_GUARD"}) set_env(name, "");
}

// The arena alone: written pages, an external, a poisoned heap, then reset().
void arena_reset() {
    const auto arena = StateArena::create(std::size_t(16) << 20);
    ArenaHeap* const heap = arena->heap();
    std::uint64_t external = 5;
    arena->add_external(&external, sizeof(external));
    for (int round = 0; round < 3; ++round) {
        const std::string at = "reset, round " + std::to_string(round) + ": ";
        heap->set_poison(true);
        // Small and large blocks, some freed, pages of a commit and pages after it.
        std::vector<void*> blocks;
        const auto fill = [&](std::size_t n) {
            void* p = heap->allocate(n, 16);
            std::memset(p, 0x5A, n);
            blocks.push_back(p);
        };
        for (int i = 0; i < 200; ++i) fill(std::size_t(100 + 37 * i));
        fill(3000000);
        (void)arena->commit();
        check(arena->shadow_pages() > 700, at + "the shadow holds the committed pages");
        for (int i = 0; i < 100; ++i) fill(std::size_t(5000 + 11 * i));
        for (std::size_t i = 0; i < blocks.size(); i += 3) heap->deallocate(blocks[i]);
        // (A write past the heap's peak: nobody should, but the tracking sees it.)
        const std::size_t beyond = arena->page_size() * (arena->page_count() - 5);
        arena->base()[beyond] = std::byte{0x77};
        const std::uint64_t used = heap->peak_bytes();
        external = 7 + std::uint64_t(round);

        arena->reset();
        check(arena->heap() == heap && dw4::rollback::find_heap(blocks[0]) == heap, at + "the heap stays the same one, registered");
        const auto stats = heap->stats();
        check(stats.live_blocks == 0 && stats.live_bytes == 0 && stats.allocations == 0 && stats.frees == 0, at + "the heap is empty");
        check(heap->peak_bytes() == stats.top_bytes && heap->peak_bytes() < arena->page_size(), at + "its peak starts over");
        check(!heap->poison(), at + "poison is off");
        check(walks(*heap), at + "the heap walks");
        check(arena->shadow_pages() == 0, at + "the shadow is empty");
        // (Before the reads below, which Windows reports as writes.)
        check(arena->dirty_pages() == 1 && arena->dirty_list().front() == 0, at + "the new heap's own page counts as written, no other");
        const auto* begin = reinterpret_cast<const unsigned char*>(heap->first_address());
        const auto* end = reinterpret_cast<const unsigned char*>(arena->base()) + used;
        check(std::all_of(begin, end, [](unsigned char c) { return c == 0; }) && arena->base()[beyond] == std::byte{0}, at + "every page reads zero");

        // Works as a new one; the first commit takes the heap's page.
        void* first = heap->allocate(1000, 16);
        std::memset(first, 0x11, 1000);
        (void)arena->commit();
        check(arena->shadow_pages() > 0 && arena->differing_pages() == 0, at + "the first commit after it is complete");
        external = 100;
        std::memset(first, 0x22, 1000);
        void* second = heap->allocate(50000, 16);
        (void)second;
        (void)arena->restore();
        check(external == 7 + std::uint64_t(round) && *static_cast<unsigned char*>(first) == 0x11 && heap->stats().live_blocks == 1 && walks(*heap),
              at + "commit and restore work after it");
        arena->reset();
    }
    // The externals' saved copies take the current values with the reset itself.
    // (A restore before any commit also zeroes the heap: the next reset has to
    // bring it back.)
    external = 40;
    arena->reset();
    external = 41;
    (void)arena->restore();
    check(external == 40, "reset: the externals are saved with their values at the reset");
    arena->reset();
    check(walks(*heap) && heap->allocate(100, 16) != nullptr, "reset: a zeroed heap is made again");
    // An open scope is a mistake of the caller.
    arena->reset();
    const bool refused = throws<std::logic_error>([&] {
        const ArenaScope scope(heap);
        arena->reset();
    });
    check(refused, "reset: refused inside a scope of the arena");
}

void switch_off() {
    EngineHome home;
    check(!home.enabled() && !home.arena() && !home.guard() && !home.has_engine(), "off: no arena, no guard, no engine yet");
    Engine* const first = &home.replace(MountedResources{}, EnginePlace::session);
    check(home.has_engine() && !home.in_arena() && first->home_heap() == nullptr, "off: a session's engine is on the CRT heap");
    check(dw4::rollback::find_heap(first) == nullptr && dw4::rollback::home_of(first) == nullptr, "off: its object too");
    {
        DW4_ENGINE_WRITE(*first);
        check(dw4::rollback::current_heap() == nullptr && dw4::rollback::entry_depth() == 0, "off: an entry opens nothing");
    }
    check(home.commit() == 0 && home.restore() == 0 && home.confirmed(), "off: commit and restore do nothing");
    home.predict();
    check(home.confirmed() && home.summary().empty(), "off: always confirmed, no summary");
    check(&home.replace(MountedResources{}) == first, "off: the engine keeps its address");
    home.clear();
    check(!home.has_engine(), "off: clear");
}

void offline_engine() {
    EngineHome home(arena_on());
    need(home.enabled(), "offline: the arena is made");
    ArenaHeap* const heap = home.arena()->heap();
    Engine* first = nullptr;
    for (int i = 0; i < 5; ++i) {
        Engine& engine = home.replace(MountedResources{}, EnginePlace::offline);
        if (!first) first = &engine;
        check(&engine == first && heap->owns(&engine), "offline: the object is at the same place in the arena");
        check(!home.in_arena() && engine.home_heap() == nullptr && dw4::rollback::home_of(&engine) == nullptr, "offline: nothing opens the arena for it");
        const auto before = heap->stats();
        check(before.live_blocks == 1 && before.allocations == 1, "offline: the object is the arena's only block");
        check(!heap->owns(engine.get<SoundManager>()), "offline: the managers are on the CRT heap");
        {
            DW4_ENGINE_WRITE(engine);
            engine.log(std::string(300, 'o'));
        }
        engine.set_pad_input_enabled(true);
        check(!heap->owns(engine.log_lines().back().data()) && heap->stats().allocations == 1, "offline: what it allocates later too");
        check(home.commit() == 0 && home.restore() == 0 && home.confirmed(), "offline: commit and restore do nothing");
    }
}

void session_engine() {
    HomeOptions options = arena_on();
    options.guard.poison = true;
    EngineHome home(options);
    need(home.enabled() && home.guard(), "session: the arena and the guard are made");
    ArenaHeap* const heap = home.arena()->heap();
    Engine& engine = home.replace(MountedResources{}, EnginePlace::session);
    check(home.in_arena() && engine.home_heap() == heap && dw4::rollback::home_of(&engine) == heap, "session: the arena is the engine's home");
    check(heap->owns(&engine) && heap->owns(engine.get<SoundManager>()) && heap->owns(engine.get<GameSystem>()), "session: its managers live there");
    check(heap->poison(), "session: the guard's poison mode reaches the heap");
    check(dw4::rollback::current_heap() == nullptr && dw4::rollback::entry_depth() == 0, "session: no scope stays open");
    const auto before = heap->stats();
    {
        DW4_ENGINE_WRITE(engine);
        engine.log(std::string(300, 's'));
    }
    check(heap->owns(engine.log_lines().back().data()) && heap->stats().allocations > before.allocations, "session: an entry allocates from the arena");
    check(walks(*heap), "session: the heap walks");
    home.clear();
    check(!home.has_engine() && !home.in_arena() && heap->stats().live_blocks == 1, "session: its end frees every block but the object's");
    check(dw4::rollback::home_of(heap) == nullptr, "session: then nothing is at home in the arena");
}

void alternate() {
    EngineHome home(arena_on());
    need(home.enabled(), "alternate: the arena is made");
    ArenaHeap* const heap = home.arena()->heap();
    Engine* const first = &home.replace(MountedResources{});
    const std::uint64_t empty_peak = heap->peak_bytes();
    std::uint64_t session_peak = 0, session_blocks = 0;
    for (int i = 0; i < 10; ++i) {
        const std::string at = "alternate " + std::to_string(i) + ": ";
        Engine& session = home.replace(MountedResources{}, EnginePlace::session);
        check(&session == first && home.in_arena(), at + "the session's engine has the same address");
        check(home.commit() > 0 && home.arena()->shadow_pages() > 0 && home.arena()->differing_pages() == 0, at + "its commit is complete");
        check(heap->peak_bytes() > empty_peak, at + "it fills the arena");
        // (An emptied arena gives every session the same layout.)
        if (i == 0) {
            session_peak = heap->peak_bytes();
            session_blocks = heap->stats().live_blocks;
        }
        check(heap->peak_bytes() == session_peak && heap->stats().live_blocks == session_blocks, at + "as the first session did");
        Engine& offline = home.replace(MountedResources{}, EnginePlace::offline);
        check(&offline == first && !home.in_arena() && offline.home_heap() == nullptr, at + "the offline engine has the same address");
        check(heap->peak_bytes() == empty_peak && home.arena()->shadow_pages() == 0, at + "the arena is empty again");
        check(walks(*heap), at + "the heap walks");
    }
}

// A wrong guess may find an item, earn bits or write a card. It must not
// finish a session tick, drain events or touch the player's account.
void outputs() {
    EngineHome home(arena_on());
    auto& engine = home.replace(MountedResources{}, EnginePlace::session);
    engine.set_port_events(true);
    std::array<PadSample, 4> pads{};
    pads[1].buttons = 17;
    int finishes{}, deliveries{};
    const auto publish = [&] {
        dw4::game::confirmed_outputs(
            home, 23, 18, 8.5, pads,
            [&](const dw4::game::StepOutputs& step) {
                ++finishes;
                check(step.frame == 23 && step.tick == 18 && step.now == 8.5 && step.pads[1].buttons == 17, "outputs: tick and input");
                DW4_ENGINE_WRITE(engine);
                engine.record_bits_earned(1, 21);
            },
            [&](const dw4::game::StepOutputs& step) {
                ++deliveries;
                check(finishes == deliveries && step.events.size() == 1 && step.events.front().value == 21,
                      "outputs: the confirmed event and no predicted one");
            });
    };
    home.commit();
    home.predict();
    {
        DW4_ENGINE_WRITE(engine);
        engine.record_bits_earned(1, 900);
    }
    check(throws<std::logic_error>(publish) && !finishes && !deliveries, "outputs: no side effects on a predicted tick");
    home.restore();
    publish();
    check(finishes == 1 && deliveries == 1 && engine.take_port_events().empty(), "outputs: consumed once");
}

void commit_and_restore() {
    EngineHome home(arena_on());
    need(home.enabled(), "commit: the arena is made");
    int drops = 0;
    home.on_drop([&drops] { ++drops; });
    Engine& engine = home.replace(MountedResources{}, EnginePlace::session);
    check(drops == 0, "commit: nothing to drop before the first engine");
    check(throws<std::logic_error>([&] { (void)home.restore(); }), "commit: a restore before the first commit throws");
    engine.set_pad_input_enabled(true);
    check(home.commit() > 0 && home.confirmed(), "commit: takes the written pages");
    const auto counts = rollback_counts();
    const auto blocks = home.arena()->heap()->stats().live_blocks;
    const auto lines = engine.log_lines().size();

    home.predict();
    check(!home.confirmed(), "commit: a prediction is not confirmed");
    engine.set_pad_input_enabled(false);
    {
        DW4_ENGINE_WRITE(engine);
        // Preview logs are silent. Use an actual transition request for
        // the long-lived allocation that this restore must undo.
        engine.log(std::string(300, 'p'));
        engine.request_stage(std::string(300, 's'));
    }
    const auto pending = engine.pending_stage();
    check(!engine.pad_input_enabled() && pending && pending->size() == 300 && home.arena()->heap()->owns(pending->data()),
          "commit: the prediction changes the engine and allocates inside the arena");
    check(engine.log_lines().size() == lines, "commit: a guess adds no log line");
    check(home.restore() > 0 && home.confirmed(), "commit: the restore puts pages back");
    check(engine.pad_input_enabled() && !engine.pending_stage() && engine.log_lines().size() == lines, "commit: the old values are back");
    check(home.arena()->heap()->stats().live_blocks == blocks && walks(*home.arena()->heap()), "commit: and the allocator");
    check(home.arena()->differing_pages() == 0, "commit: the region equals its shadow");
    check(drops == 1, "commit: the drop listeners ran once");
    const auto after = rollback_counts();
    check(after.restores == counts.restores + 1 && after.loads == counts.loads && after.packages == counts.packages && after.movies == counts.movies,
          "commit: the restore is counted, nothing else was undone");
    check(home.restore() == 0 && rollback_counts().restores == counts.restores + 2, "commit: a second restore finds nothing to put back");

    // Inside an entry the home's calls are mistakes, and leave everything as it is.
    {
        DW4_ENGINE_WRITE(engine);
        check(throws<std::logic_error>([&] { (void)home.commit(); }), "commit: refused inside an entry");
        check(throws<std::logic_error>([&] { (void)home.restore(); }), "commit: a restore too");
        check(throws<std::logic_error>([&] { (void)home.replace(MountedResources{}); }), "commit: a new engine too");
    }
    check(home.has_engine() && home.in_arena() && engine.pad_input_enabled(), "commit: the engine still runs after the refusals");

    const std::string line = home.summary();
    check(line.find("commits 1 ") != std::string::npos && line.find("restores 2 ") != std::string::npos && line.find('\n') == std::string::npos, "commit: the summary: " + line);
    const int before = drops;
    (void)home.replace(MountedResources{}, EnginePlace::session);
    check(drops == before + 1, "commit: the listeners run before an engine is destroyed");
    check(throws<std::logic_error>([&] { (void)home.restore(); }), "commit: the new engine has no commit yet");
    home.clear();
    check(drops == before + 2, "commit: and at the end");
}

void failing_constructor() {
    const std::filesystem::path nowhere = std::filesystem::temp_directory_path() / "dw4_rollback_home_tests_no_such_folder";
    EngineHome home(arena_on());
    need(home.enabled(), "failing: the arena is made");
    Engine* const first = &home.replace(MountedResources{}, EnginePlace::session);
    for (const auto place : {EnginePlace::session, EnginePlace::offline}) {
        std::string text;
        bool caught = false;
        try {
            (void)home.replace(nowhere, place);
        } catch (const std::exception& e) {
            caught = true;
            check(dw4::rollback::current_heap() == nullptr, "failing: the scope is closed");
            check(!home.has_engine() && !home.in_arena(), "failing: no engine is left");
            check(dw4::rollback::home_of(first) == nullptr, "failing: and no home");
            // The caller goes on with another engine while it still holds the exception.
            check(&home.replace(MountedResources{}) == first && home.has_engine(), "failing: the next engine works");
            text = e.what();
        }
        check(caught && !text.empty(), "failing: the constructor's exception comes through: " + text);
        check(&home.replace(MountedResources{}, EnginePlace::session) == first && home.commit() > 0 && walks(*home.arena()->heap()), "failing: a session works after it");
    }
}

// ---------------------------------------------------------------- with data

PadSample pad_for(std::uint64_t frame, int slot, bool wrong) {
    PadSample p;
    p.connected = true;
    static const int dirs[8][2] = {{0, 60}, {42, 42}, {60, 0}, {42, -42}, {0, -60}, {-42, -42}, {-60, 0}, {-42, 42}};
    const auto& dir = dirs[(frame / std::uint64_t(150 + 40 * slot) + std::uint64_t(slot) + (wrong ? 3u : 0u)) % 8];
    p.left.x = float(dir[0]) / 74.0f;
    p.left.y = float(dir[1]) / 74.0f;
    if ((frame + std::uint64_t(slot) * 11) % 37 < 2 || wrong) p.buttons |= dw4::pad_button::a;
    return p;
}

void host_step(Engine& engine, bool wrong = false) {
    std::array<PadSample, 4> pads{};
    for (int s = 0; s < 4; ++s) pads[std::size_t(s)] = pad_for(engine.frame(), s, wrong);
    engine.step(pads);
    if (!engine.held()) {
        DW4_ENGINE_WRITE(engine);
        engine.traverse_scene();
    }
}

// (tests/tick_state_tests.cpp start(): a direct start into the stage, online.)
void start(Engine& engine) {
    DW4_ENGINE_WRITE(engine);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_rollback_home_tests_cards");
    if (auto* sound = engine.get<SoundManager>()) (void)sound->missing_cues(engine, {});
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    const char* const species[] = {"p_agumon", "p_dorumon"};
    for (std::size_t s = 0; s < 2; ++s) {
        sys->players[s].joined = true;
        sys->players[s].digimon = species[s];
    }
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 3;
    engine.set_online(rules);
    engine.set_split_identity(0);
    engine.request_stage("stag0101");
}

void with_data(const std::filesystem::path& data) {
    EngineHome home(arena_on(128));
    need(home.enabled(), "data: the arena is made");
    Engine& engine = home.replace(data, EnginePlace::session);
    start(engine);

    // A stage load that is undone and done again gets the same serial; the mark
    // tells the two apart.
    (void)home.commit();
    const auto before = rollback_counts();
    home.predict();
    int steps = 0;
    for (; steps < 2000 && !engine.stage_snapshot(); ++steps) host_step(engine);
    need(engine.stage_snapshot() != nullptr, "data: the stage load begins");
    const std::uint64_t serial = engine.stage_snapshot()->serial;
    const auto mark = dw4::game::stage_mark(engine);
    const std::uint64_t print = engine.net_fingerprint();
    (void)home.restore();
    check(engine.stage_snapshot() == nullptr && home.arena()->differing_pages() == 0, "data: the restore undoes the load");
    check(rollback_counts().loads == before.loads + 1 && rollback_counts().packages == before.packages, "data: it is counted as a load");
    for (int i = 0; i < steps; ++i) host_step(engine);
    need(engine.stage_snapshot() != nullptr, "data: the load begins again");
    check(engine.stage_snapshot()->serial == serial && engine.net_fingerprint() == print, "data: the same load again, with the same serial");
    check(!(dw4::game::stage_mark(engine) == mark), "data: the mark is another one");

    // Through the load (committed after every step, as the game does), then the trials.
    for (int i = 0; i < 6000 && !(engine.load_end_frame() && engine.frame() >= engine.load_end_frame() + 300); ++i) {
        host_step(engine);
        (void)home.commit();
    }
    need(engine.load_end_frame() != 0 && engine.stage_name() == "stag0101", "data: the stage runs");
    for (int trial = 0; trial < 5; ++trial) {
        const std::string at = "data, trial " + std::to_string(trial) + ": ";
        for (int i = 0; i < 20; ++i) host_step(engine);
        (void)home.commit();
        const std::uint64_t frame = engine.frame(), confirmed = engine.net_fingerprint();
        // The true pads, wrong ones, the true ones again.
        std::array<std::uint64_t, 2> ends{};
        for (int run = 0; run < 3; ++run) {
            home.predict();
            for (int i = 0; i < 8; ++i) host_step(engine, run == 1);
            if (run != 1) ends[run ? 1 : 0] = engine.net_fingerprint();
            (void)home.restore();
            check(home.arena()->differing_pages() == 0, at + "the region equals its shadow");
            check(engine.frame() == frame && engine.net_fingerprint() == confirmed, at + "the restore brings the tick back");
        }
        check(ends[0] == ends[1] && ends[0] != confirmed, at + "the same steps after a misprediction give the same state");
    }

    // A package a prediction loaded within the stage.
    (void)home.commit();
    const auto counts = rollback_counts();
    const std::size_t files = engine.loaded_files().size();
    home.predict();
    {
        DW4_ENGINE_WRITE(engine);
        for (const char* weapon : {"w_common02", "w_common03", "w_common05", "w_common07"})
            if (engine.loaded_files().size() == files) (void)engine.load_common_now("_common/" + std::string(weapon) + ".igb");
    }
    need(engine.loaded_files().size() > files, "data: a weapon package loads");
    (void)home.restore();
    check(engine.loaded_files().size() == files && rollback_counts().packages == counts.packages + 1 && rollback_counts().loads == counts.loads,
          "data: undoing it is counted as a package");
    check(walks(*home.arena()->heap()), "data: the heap walks at the end");
    std::cout << "  " << home.summary() << std::endl;

    // The session's end: the next one starts in an empty arena.
    (void)home.replace(MountedResources{}, EnginePlace::offline);
    check(home.arena()->shadow_pages() == 0 && home.arena()->heap()->stats().live_blocks == 1, "data: the arena is empty after the session");
}

void part(const char* name, void (*run)()) {
    std::cout << name << std::endl;
    try {
        run();
    } catch (const std::exception& e) {
        ++g_failures;
        std::cout << "  FAIL " << name << ": " << e.what() << std::endl;
    }
}
std::filesystem::path g_data;
} // namespace

int main(int argc, char** argv) {
    part("environment", environment);
    part("arena reset", arena_reset);
    part("switch off", switch_off);
    part("offline engine", offline_engine);
    part("session engine", session_engine);
    part("sessions and offline engines in turn", alternate);
    part("commit and restore", commit_and_restore);
    part("confirmed outputs", outputs);
    part("a constructor that throws", failing_constructor);
    if (argc > 1) g_data = argv[1];
    if (g_data.empty())
        if (const char* env = std::getenv("DW4_TEST_DATA")) g_data = env;
    if (!g_data.empty() && std::filesystem::exists(g_data)) part("with the game data", [] { with_data(g_data); });
    else std::cout << "(no game data: the session in stag0101 is skipped)" << std::endl;
    std::cout << g_checks << " checks, " << g_failures << " failures" << std::endl;
    return g_failures ? 1 : 0;
}
