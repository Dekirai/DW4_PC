// The engine's entries and what crosses them (include/dw4/state_scope.hpp;
// docs/ROLLBACK_D1.md "Entries"). Built with DW4_ROLLBACK on Windows only.
//
// Without game data: engines on empty resources, as tests/messenger_tests.cpp
// makes them. With it (argument 1 or DW4_TEST_DATA; read only): stag0101 in a
// session's engine, joined again from its snapshot's bytes, and its pictures.
#include "engine_home.hpp"
#include "../src/engine/subwnd_travel.hpp"

#include "arena_heap.hpp"
#include "state_arena.hpp"

#include "dw4/card_store.hpp"
#include "dw4/engine/collision.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/online_membership.hpp"
#include "dw4/engine/port_events.hpp"
#include "dw4/engine/tick_state.hpp"
#include "dw4/i18n/game_text.hpp"
#include "dw4/igb_document.hpp"
#include "dw4/state_scope.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::MountedResources;
using dw4::PadSample;
using dw4::game::EngineHome;
using dw4::game::EnginePlace;
using dw4::game::HomeOptions;
using dw4::rollback::ArenaHeap;
using dw4::rollback::current_heap;
using dw4::rollback::entry_depth;
using dw4::rollback::EntryKind;
using dw4::rollback::home_of;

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

// Longer than any small-string buffer: its text is memory of its own.
const std::string kLong = "a text that is longer than the buffer inside a string object";

HomeOptions arena_on(std::size_t mb = 64) {
    HomeOptions options;
    options.enabled = true;
    options.arena_bytes = mb << 20;
    return options;
}

OnlineRules online(std::uint8_t present, std::uint8_t cameras = 0) {
    OnlineRules rules;
    rules.enabled = true;
    rules.present = present;
    rules.player_cameras = cameras;
    return rules;
}

std::array<PadSample, 4> pressing(std::uint32_t buttons) {
    std::array<PadSample, 4> pads{};
    for (auto& pad : pads) {
        pad.connected = true;
        pad.buttons = buttons;
    }
    return pads;
}

// ---------------------------------------------------------------- the listener

// What the hooks told since the last forget().
struct Told {
    int opened = 0, closed = 0;
    std::string_view what; // (a function's own name: static)
    EntryKind kind{};
    bool in_order = true; // each opened is followed by its closed, with that name and kind, and the host heap is open in both
};
Told g_told;

class Listener {
public:
    Listener() {
        g_told = {};
        hooks_.opened = [](void*, const char* what, EntryKind kind) noexcept {
            g_told.in_order = g_told.in_order && g_told.opened == g_told.closed && entry_depth() == 1 && !current_heap();
            ++g_told.opened;
            g_told.what = what;
            g_told.kind = kind;
        };
        hooks_.closed = [](void*, const char* what, EntryKind kind) noexcept {
            ++g_told.closed;
            g_told.in_order = g_told.in_order && g_told.opened == g_told.closed && entry_depth() == 0 && !current_heap() && g_told.what == what &&
                              g_told.kind == kind;
        };
        dw4::rollback::set_entry_hooks(&hooks_);
    }
    ~Listener() { dw4::rollback::set_entry_hooks(nullptr); }
    Listener(const Listener&) = delete;
    Listener& operator=(const Listener&) = delete;

private:
    dw4::rollback::EntryHooks hooks_;
};
void forget() { g_told = {}; }
bool outside() { return entry_depth() == 0 && current_heap() == nullptr; }
// One outermost entry of that function and kind, and it is closed again.
bool told_once(std::string_view what, EntryKind kind) {
    return g_told.opened == 1 && g_told.closed == 1 && g_told.in_order && g_told.what == what && g_told.kind == kind && outside();
}
bool told_nothing() { return g_told.opened == 0 && g_told.closed == 0 && outside(); }
std::string told() {
    return " (told " + std::to_string(g_told.opened) + " / " + std::to_string(g_told.closed) + ", last " + std::string(g_told.what) + ", kind " +
           std::to_string(int(g_told.kind)) + (g_told.in_order ? ")" : ", out of order)");
}

// ---------------------------------------------------------------- the entries

// A call from the host. `name`: the function whose entry it opens. `before`
// brings the engine to where the call has something to do.
struct Call {
    std::string_view name;
    EntryKind kind;
    std::function<void(Engine&)> run;
    std::function<void(Engine&)> before = nullptr;
};

std::vector<std::uint8_t> g_snapshot; // of a stage load on empty resources

std::vector<Call> calls() {
    constexpr auto write = EntryKind::write;
    constexpr auto step = EntryKind::step;
    constexpr auto picture = EntryKind::picture;
    const auto cards = std::filesystem::temp_directory_path() / "dw4_rollback_entry_tests_cards";
    const auto online_as = [](std::uint8_t present) { return [present](Engine& e) { e.set_online(online(present)); }; };
    return {
        {"set_card_root", write, [cards](Engine& e) { e.set_card_root(cards); }},
        {"set_card_store", write, [cards](Engine& e) { e.set_card_store(dw4::save::CardStore::folder(cards)); }},
        {"set_card_setting", write, [](Engine& e) { e.set_card_setting(1, CardSetting{}); }},
        {"set_resource_overrides", write, [](Engine& e) { e.set_resource_overrides({}); }},
        {"set_display_text", write, [](Engine& e) { e.set_display_text(dw4::i18n::GameTextCatalog::parse("").catalog); }},
        {"note", write, [](Engine& e) { e.note(kLong); }},
        {"note", write, [](Engine& e) { e.note(kLong); }}, // (counted: found)
        {"log", write, [](Engine& e) { e.log(kLong); }},
        {"set_soft_reset_allowed", write, [](Engine& e) { e.set_soft_reset_allowed(true); }},
        {"set_reset_enabled", write, [](Engine& e) { e.set_reset_enabled(true); }},
        {"set_pad_input_enabled", write, [](Engine& e) { e.set_pad_input_enabled(true); }},
        {"attach_scene_root", write, [](Engine& e) { e.attach_scene_root(nullptr); }},
        {"run_script", write, [](Engine& e) { (void)e.run_script("no_such_script.lua"); }},
        {"load_common_now", step, [](Engine& e) { (void)e.load_common_now("_common/no_such_package.igb"); }},
        {"set_title_online_entry", write, [](Engine& e) { e.set_title_online_entry(!e.title_online_entry()); }},
        {"take_title_online_request", write, [](Engine& e) { (void)e.take_title_online_request(); },
         [](Engine& e) {
             DW4_ENGINE_WRITE(e);
             e.request_title_online();
         }},
        {"clear_game_start", write, [](Engine& e) { e.clear_game_start(); },
         [](Engine& e) {
             DW4_ENGINE_WRITE(e);
             e.title_game_start = true;
         }},
        {"set_port_events", write, [](Engine& e) { e.set_port_events(true); }, [](Engine& e) { e.set_port_events(false); }},
        {"take_port_events", write, [](Engine& e) { (void)e.take_port_events(); },
         [](Engine& e) {
             DW4_ENGINE_WRITE(e);
             e.port_event({PortEvent::Kind::card, 0, 1, 0, kLong});
         }},
        {"set_port_events", write, [](Engine& e) { e.set_port_events(false); }},
        {"set_replay", write, [](Engine& e) { e.set_replay(true); }},
        {"set_replay", write, [](Engine& e) { e.set_replay(false); }},

        // Two members share the instance.
        {"set_online", write, online_as(0b0011)},
        {"set_equip_any", write, [](Engine& e) { e.set_equip_any(0, true); }},
        {"set_bonus_rates", write, [](Engine& e) { e.set_bonus_rates({200, 200, 200, 200}); }},
        {"set_guest_level", write, [](Engine& e) { e.set_guest_level({33, 30, 0, GuestLevel::gear_for_all}); }},
        {"set_kuzuhamon", write, [](Engine& e) { e.set_kuzuhamon(0, true); }},
        {"set_kuzuhamon", write, [](Engine& e) { e.set_kuzuhamon(0, false); }},
        {"set_creation_run", write, [](Engine& e) { (void)e.set_creation_run({}); }},
        {"set_own_skip_film", write, [](Engine& e) { e.set_own_skip_film(true); }},
        {"set_lobby_options", write, [](Engine& e) { e.set_lobby_options(play_rule::kStowBits); }},
        {"online_personal_flag_set", write, [](Engine& e) { e.online_personal_flag_set(63, 1); }},
        {"set_view_slot", write, [](Engine& e) { e.set_view_slot(1); }},
        {"set_split_identity", write, [](Engine& e) { e.set_split_identity(0); }},
        {"set_boss_lock", write, [](Engine& e) { e.set_boss_lock(false); }},
        {"set_fork_sides", write,
         [](Engine& e) {
             const ForkSide side{40, 1, false};
             e.set_fork_sides(std::span<const ForkSide>(&side, 1));
         }},
        {"online_gate_stage_set", write, [](Engine& e) { e.online_gate_stage_set(); }},
        {"online_forget_gate_stage", write, [](Engine& e) { e.online_forget_gate_stage(1); }},
        {"online_join_player", write, [](Engine& e) { e.online_join_player(1, e.carry_player(0), 1); }}, // (in already: refused)
        {"hold_own_input", write, [](Engine& e) { e.hold_own_input(1, true, true); }},
        {"end_own_scenes", write, [](Engine& e) { e.end_own_scenes(1); }},
        {"online_staff", write, [](Engine& e) { e.online_staff({71, 2, std::uint8_t(StaffOpKind::set_bits), 5}); }}, // (an empty slot: moved at once)
        {"take_staff_results", write, [](Engine& e) { (void)e.take_staff_results(); }},
        {"staff_hand_back", write, [](Engine& e) { (void)e.staff_hand_back(1); }},
        {"online_split", write, [](Engine& e) { (void)e.online_split(0b0010, ForkKind::exit); }}, // (nobody lives: everyone goes on)
        {"online_home", write, [](Engine& e) { (void)e.online_home(0); }},
        {"online_go", write, [](Engine& e) { (void)e.online_go(0, "", 0); }},
        {"online_depart_home", write, [](Engine& e) { (void)e.online_depart_home(); }},
        {"online_test_hook", write, [](Engine& e) { e.online_test_hook(0, 2, 0); }},
        {"redirect_pending_stage", write, [](Engine& e) { (void)e.redirect_pending_stage(kLong, 1); }}, // (no barrier: refused)
        {"online_mark_leaving", write, [](Engine& e) { e.online_mark_leaving(1); }},
        {"online_remove_player", write, [](Engine& e) { e.online_remove_player(1); }},
        {"online_intent", write, [](Engine& e) { e.online_intent(1, IntentKind::give_up, 0); }, online_as(0b0011)},
        {"take_split", write, [](Engine& e) { (void)e.take_split(); }},
        {"note_departure", write, [](Engine& e) { e.note_departure(kLong, 1, 60); }, online_as(0b0001)},
        {"take_heading", write, [](Engine& e) { (void)e.take_heading(); }},
        {"apply_room_story", write,
         [](Engine& e) {
             const auto story = std::make_unique<RoomStory>();
             story->flags[376] = 1;
             e.apply_room_story(*story);
         }},
        {"set_barrier", write, [](Engine& e) { e.set_barrier(BarrierResult{}); }},
        {"set_online", write, [](Engine& e) { e.set_online(OnlineRules{}); }},

        // The simulation, and a session's start.
        {"request_stage", write, [](Engine& e) { e.request_stage("stagxx01"); }},
        {"step", step, [](Engine& e) { e.step(pressing(0)); }},
        {"traverse_scene", step, [](Engine& e) { e.traverse_scene(); }},
        {"scene_report", picture, [](Engine& e) { (void)e.scene_report(); }},
        {"watch_items", picture,
         [](Engine& e) {
             std::vector<DrawItem> items;
             FrameCamera camera;
             e.watch_items(items, camera, false);
         }},
        {"render", picture,
         [](Engine& e) {
             std::vector<DrawItem> items;
             FrameCamera camera;
             Vec4f clear;
             ShadowFrame shadow;
             e.render(items, camera, clear, &shadow);
         }},
    };
}

// The bytes of a stage load that finds no data (the engine's state counts).
std::vector<std::uint8_t> load_bytes(Engine& engine) {
    engine.request_stage("stagxx01");
    for (int i = 0; i < 40 && !engine.stage_snapshot(); ++i) engine.step(pressing(0));
    need(engine.stage_snapshot() != nullptr, "a stage load without data begins");
    return engine.snapshot_bytes(SnapshotForm::raw);
}

void one_entry_each() {
    EngineHome home(arena_on());
    need(home.enabled(), "entries: the arena is made");
    g_snapshot = load_bytes(home.replace(MountedResources{}, EnginePlace::session));
    Engine& engine = home.replace(MountedResources{}, EnginePlace::session);
    need(home.in_arena(), "entries: the engine lives in the arena");
    const Listener listener;
    int number = 0;
    for (const Call& call : calls()) {
        const std::string at = "entries, " + std::to_string(++number) + " " + std::string(call.name);
        if (call.before) call.before(engine);
        forget();
        call.run(engine);
        check(told_once(call.name, call.kind), at + ": one entry of its kind" + told());
    }
    const ArenaHeap& heap = *home.arena()->heap();
    check(!engine.card_root().empty() && heap.owns(engine.card_root().native().data()), "entries: the card's folder is arena memory");

    // A restore, into a new engine as always (the same reference).
    (void)home.replace(MountedResources{}, EnginePlace::session);
    forget();
    engine.restore_bytes(g_snapshot);
    check(told_once("restore_bytes", EntryKind::step) && engine.stage_snapshot() && heap.owns(engine.stage_snapshot()->system.get()),
          "entries, restore_bytes: one entry, the snapshot in the arena" + told());
    const auto print = engine.net_fingerprint();
    // From a decoded snapshot: through its bytes, nothing shared with the host.
    (void)home.replace(MountedResources{}, EnginePlace::session);
    const StageSnapshot decoded = decode_snapshot(g_snapshot);
    forget();
    engine.restore(decoded);
    check(told_once("restore_bytes", EntryKind::step), "entries, restore: one entry" + told());
    check(decoded.system.use_count() == 1 && decoded.sound.use_count() <= 1, "entries, restore: the engine shares nothing of the host's snapshot");
    check(engine.stage_snapshot() && heap.owns(engine.stage_snapshot()->system.get()) && engine.net_fingerprint() == print, "entries, restore: the same state in the arena");
}

void no_entry_offline() {
    EngineHome home(arena_on());
    need(home.enabled(), "offline: the arena is made");
    g_snapshot = load_bytes(home.replace(MountedResources{}, EnginePlace::offline));
    Engine& engine = home.replace(MountedResources{}, EnginePlace::offline);
    const Listener listener;
    int number = 0;
    for (const Call& call : calls()) {
        const std::string at = "offline, " + std::to_string(++number) + " " + std::string(call.name);
        if (call.before) call.before(engine);
        call.run(engine);
        check(told_nothing(), at + ": no hook runs" + told());
    }
    for (const bool as_bytes : {true, false}) {
        (void)home.replace(MountedResources{}, EnginePlace::offline);
        if (as_bytes) engine.restore_bytes(g_snapshot);
        else engine.restore(decode_snapshot(g_snapshot));
        check(told_nothing() && engine.stage_snapshot(), "offline, a restore: no hook runs" + told());
    }
    check(home.arena()->heap()->stats().allocations == 1, "offline: the arena holds the engine object and nothing else");
}

// A module of the host's making.
class Quiet final : public Manager {
public:
    Quiet() : Manager("TestQuiet") {}
    bool accepts(const ObjectView&) const override { return false; }
    void add_info(Engine&, const ObjectView&) override {}
};

void nesting() {
    EngineHome home(arena_on());
    need(home.enabled(), "nesting: the arena is made");
    Engine& engine = home.replace(MountedResources{}, EnginePlace::session);
    const ArenaHeap* const heap = home.arena()->heap();
    const Listener listener;
    int inner = 0;
    {
        DW4_ENGINE_WRITE(engine);
        inner = entry_depth();
        engine.set_online(online(0b0001)); // (itself calls set_bonus_rates and more)
        engine.step(pressing(0));
        engine.traverse_scene();
        engine.log(kLong);
        check(entry_depth() == 1 && current_heap() == heap, "nesting: the inner entries close down to the outer one");
        engine.add_manager(std::make_unique<Quiet>());
    }
    check(inner == 1 && told_once("nesting", EntryKind::write), "nesting: nested entries are the outermost one's" + told());
    check(heap->owns(engine.manager("TestQuiet")), "nesting: a manager made inside lies in the arena");
    {
        forget();
        DW4_ENGINE_WRITE(engine);
        check(g_told.opened == 1 && g_told.closed == 0, "nesting: the hook runs when the entry opens");
    }

    // The host's scope around an entry, and inside one.
    bool host_before = false, arena_inside = false, host_after = false;
    {
        DW4_HOST_HEAP_SCOPE();
        host_before = current_heap() == nullptr;
        {
            DW4_ENGINE_WRITE(engine);
            const std::string made = kLong;
            arena_inside = current_heap() == heap && heap->owns(made.data());
        }
        host_after = current_heap() == nullptr && entry_depth() == 0;
    }
    check(host_before && arena_inside && host_after, "nesting: an entry inside a host scope opens the arena and gives the host heap back");
    bool host_inside = false, entry_inside = false, arena_after = false;
    {
        DW4_ENGINE_WRITE(engine);
        {
            DW4_HOST_HEAP_SCOPE();
            const std::string made = kLong;
            host_inside = !heap->owns(made.data()) && entry_depth() == 1;
            engine.log(kLong);
            entry_inside = heap->owns(engine.log_lines().back().data()) && current_heap() == nullptr;
        }
        arena_after = current_heap() == heap;
    }
    check(host_inside && entry_inside && arena_after, "nesting: a host scope inside an entry is the host's, an entry in it the arena's");

    // Whose is it?
    int host_object = 0;
    check(home_of(&engine) == heap && home_of(engine.get<GameSystem>()) == heap && home_of(engine.get<SoundManager>()) == heap, "nesting: a manager is at home in the arena");
    check(home_of(&host_object) == nullptr && home_of(&home) == nullptr && home_of(nullptr) == nullptr, "nesting: a host object is not");
    engine.set_online(OnlineRules{});
}

// ---------------------------------------------------------------- the crossings

// Whether every buffer of a value lies in the arena, or none does.
struct Memory {
    const ArenaHeap& heap;
    bool arena;
    bool at(const void* p) const { return heap.owns(p) == arena; }
    bool all(int) const { return true; }
    bool all(const std::string& s) const { return at(s.data()); }
    template <class T> bool all(const std::vector<T>& v) const {
        return at(v.data()) && std::all_of(v.begin(), v.end(), [this](const T& x) { return all(x); });
    }
    template <class K, class V> bool all(const std::map<K, V>& m) const {
        return std::all_of(m.begin(), m.end(), [this](const auto& x) { return at(&x) && all(x.first) && all(x.second); });
    }
    template <class T> bool all(const std::optional<T>& o) const { return o && all(*o); }
};

template <class T> void crosses(Engine& engine, const ArenaHeap& heap, const std::string& at, const T& value) {
    const Memory host{heap, false}, arena{heap, true};
    T given = value;
    bool in = false;
    {
        DW4_ENGINE_WRITE(engine);
        const T taken = dw4::cross_in(given);
        in = arena.all(taken) && taken == value;
    }
    check(in, at + ": cross_in copies into the arena");
    check(given == value && host.all(given), at + ": the parameter stays the host's");
    std::optional<T> out, copy;
    bool made = false, left = false, kept = false;
    {
        DW4_ENGINE_WRITE(engine);
        T field = value;
        made = arena.all(field);
        copy.emplace(dw4::host_copy(field));
        kept = field == value && arena.all(field);
        out.emplace(dw4::cross_out(field));
        left = field == T{};
    }
    check(made && out && *out == value && host.all(*out), at + ": cross_out gives host memory");
    check(left, at + ": and leaves the field empty");
    check(kept && copy && *copy == value && host.all(*copy), at + ": host_copy gives host memory and leaves the field");
    // Outside every entry they move, as in a build without the arena.
    const T moved = dw4::cross_in(given);
    T field = value;
    const T taken = dw4::cross_out(field);
    check(moved == value && taken == value && field == T{} && host.all(moved) && host.all(taken), at + ": outside an entry they hand it over");
}

void crossings() {
    EngineHome home(arena_on());
    need(home.enabled(), "crossings: the arena is made");
    Engine& engine = home.replace(MountedResources{}, EnginePlace::session);
    const ArenaHeap& heap = *home.arena()->heap();
    crosses(engine, heap, "crossings, string", kLong);
    crosses(engine, heap, "crossings, vector", std::vector<int>{3, 1, 4, 1, 5});
    crosses(engine, heap, "crossings, vector of strings", std::vector<std::string>{kLong, kLong + "!"});
    crosses(engine, heap, "crossings, map", std::map<int, std::string>{{1, kLong}, {7, kLong + "?"}});
    crosses(engine, heap, "crossings, optional", std::optional<std::string>(kLong));
    std::string own = kLong;
    const char* const text = own.data();
    const std::string moved = dw4::cross_in(own);
    check(moved.data() == text, "crossings: outside an entry cross_in moves the buffer itself");

    // By-value parameters end in the arena, and what the engine hands out is the host's.
    std::string given = kLong;
    engine.note(given);
    engine.log(std::move(given));
    check(heap.owns(engine.notes().back().text.data()) && heap.owns(engine.log_lines().back().data()), "crossings: note and log keep arena memory");
    engine.set_port_events(true);
    {
        DW4_ENGINE_WRITE(engine);
        engine.port_event({PortEvent::Kind::enemy_defeated, 1, 2, 3, kLong});
    }
    const auto events = engine.take_port_events();
    check(events.size() == 1 && events[0].text == kLong && events[0].value == 2 && !heap.owns(events.data()) && !heap.owns(events[0].text.data()),
          "crossings: take_port_events gives host memory");
    check(engine.take_port_events().empty(), "crossings: once");

    engine.set_online(online(0b0011, 0b0011));
    engine.set_split_identity(0);
    engine.online_intent(1, IntentKind::give_up, 0);
    const auto split = engine.take_split();
    check(split && split->leavers == 0b0010 && !split->local_leaves && !engine.take_split(), "crossings: take_split hands the fork out once");
    engine.online_staff({72, 3, std::uint8_t(StaffOpKind::set_bits), 5});
    const auto results = engine.take_staff_results();
    check(results.size() == 1 && results[0].first == 3 && results[0].second.id == 72 && !heap.owns(results.data()) && engine.take_staff_results().empty(),
          "crossings: take_staff_results gives host memory once");
    engine.note_departure(kLong, 4, 60); // (one member is left: its own departure)
    const auto heading = engine.take_heading();
    check(heading && heading->stage == kLong && heading->point == 4 && !heap.owns(heading->stage.data()) && !engine.take_heading(),
          "crossings: take_heading gives host memory once");

    // A barrier's parts are copies.
    BarrierResult barrier;
    barrier.decision = Decision::dissolve;
    barrier.co_arrivals.push_back({2, engine.carry_player(0)});
    barrier.dropped.flags = {1, 2, 3};
    engine.request_stage("stagxx01");
    engine.set_barrier(barrier);
    barrier = {};
    std::string stage = "stagxx02_" + kLong;
    check(engine.redirect_pending_stage(stage, 2) && engine.pending_stage() && stage == "stagxx02_" + kLong, "crossings: a pending stage is redirected");
    engine.set_online(OnlineRules{});

    // The text catalog stays the host's object.
    const auto catalog = dw4::i18n::GameTextCatalog::parse("").catalog;
    const long before = catalog.use_count();
    engine.set_display_text(catalog);
    check(engine.display_text() == catalog.get() && catalog.use_count() == before + 1, "crossings: the text catalog is shared");
    engine.set_display_text(nullptr);
    check(!engine.display_text() && catalog.use_count() == before, "crossings: and let go");
    engine.set_display_text(catalog);
    home.clear();
    check(catalog.use_count() == before, "crossings: also by the engine's end");
}

// ---------------------------------------------------------------- the memory card

// A made-up package (no game data; the layout of tests/igb_document_tests.cpp)
// with one beSaveUtilInfo whose list [6] holds one empty record: SAVEUTILITY's
// row. References: 0 the info, 1 the list's memory, 2 the list.
dw4::IgbDocument save_util_package() {
    using Bytes = std::vector<std::uint8_t>;
    constexpr std::uint32_t none = 0xffffffffu;
    const auto half = [](Bytes& to, std::uint32_t value) {
        for (int i = 0; i < 2; ++i) to.push_back(std::uint8_t(value >> (8 * i)));
    };
    const auto words = [](Bytes& to, std::initializer_list<std::uint32_t> values) {
        for (const auto value : values)
            for (int i = 0; i < 4; ++i) to.push_back(std::uint8_t(value >> (8 * i)));
    };
    const auto name = [](Bytes& to, std::string_view text) {
        to.insert(to.end(), text.begin(), text.end());
        to.push_back(0);
    };
    const auto join = [](Bytes& to, const Bytes& more) { to.insert(to.end(), more.begin(), more.end()); };
    const std::vector<std::string_view> field_types{"igStringMetaField", "igIntMetaField", "igObjectRefMetaField", "igMemoryRefMetaField", "igBoolMetaField"};
    struct Field {
        std::uint32_t type, slot, size;
    };
    struct Type {
        std::string_view name;
        std::uint32_t slots;
        std::vector<Field> fields;
    };
    const std::vector<Type> types{{"igObject", 2, {}},
                                  {"igObjectDirEntry", 13, {{0, 2, 4}, {1, 11, 4}, {1, 12, 4}}},
                                  {"igMemoryDirEntry", 14, {{0, 2, 4}, {1, 7, 4}, {1, 10, 4}, {4, 11, 1}, {1, 12, 4}, {1, 13, 4}}},
                                  {"igObjectList", 5, {{1, 2, 4}, {1, 3, 4}, {3, 4, 4}}},
                                  {"beSaveUtilInfo", 7, {{2, 6, 4}}}};
    Bytes field_block, type_block, entries, index, objects, memory;
    for (const auto text : field_types) words(field_block, {std::uint32_t(text.size() + 1), 1, 0});
    for (const auto text : field_types) name(field_block, text);
    for (const auto& type : types)
        words(type_block, {std::uint32_t(type.name.size() + 1), 1, 0, std::uint32_t(type.fields.size()), &type == &types.front() ? none : 0, type.slots});
    for (const auto& type : types) {
        name(type_block, type.name);
        for (const auto& field : type.fields)
            for (const auto value : {field.type, field.slot, field.size}) half(type_block, value);
    }
    words(entries, {1, 20, 0, 3, none});                // an object of type 3, the list
    words(entries, {1, 20, 0, 4, none});                // one of type 4, the info
    words(entries, {2, 32, 0, 4, none, 0, none, none}); // four bytes of memory
    words(index, {14, 3});
    for (const std::uint32_t entry : {1, 2, 0}) half(index, entry);
    words(objects, {4, 12, 2});          // the info: its list is reference 2
    words(objects, {3, 20, 1, 1, 1});    // the list: one element, in reference 1
    words(memory, {none});               // the element: no object
    Bytes file;
    words(file, {std::uint32_t(entries.size()), 3, std::uint32_t(type_block.size()), std::uint32_t(types.size()), std::uint32_t(objects.size()), 2,
                 std::uint32_t(memory.size()), 1, std::uint32_t(field_block.size()), std::uint32_t(field_types.size()), 0xfada, 0xa0000006u});
    join(file, field_block);
    words(file, {4}); // (the alignment block: its own length alone)
    join(file, type_block);
    join(file, entries);
    join(file, index);
    words(file, {2}); // (the info list)
    join(file, objects);
    join(file, memory);
    return dw4::read_igb_document(std::move(file));
}

// The save room writes the card, which is the host's and outlives the
// session's engine: what the card holds must be host memory (and what it held
// before must go back to the host, which the detector `frees` sees).
void saves() {
    namespace save = dw4::save;
    const dw4::IgbDocument package = save_util_package();
    const auto card = std::make_shared<save::MemoryCard>();
    auto store = save::CardStore::memory(card);
    const auto folder = std::filesystem::temp_directory_path() / "dw4_rollback_entry_tests_cards";
    EngineHome home(arena_on());
    need(home.enabled(), "saves: the arena is made");
    const ArenaHeap& heap = *home.arena()->heap();

    // One request, as the save menu sends it; its code (2: done).
    const auto request = [&](Engine& engine, std::string_view command, std::vector<std::uint8_t>& data) {
        auto* util = engine.get<SaveUtilManager>();
        const auto ask = [&](std::string_view what) {
            Packet packet;
            (void)engine.messenger().send(engine, "SAVEUTILITY", std::nullopt, -1, what, packet);
            return what == "GETRESULT" ? packet.integer(0, -1) : std::int32_t(packet.boolean(0));
        };
        {
            DW4_ENGINE_WRITE(engine);
            Packet packet;
            packet.ints.push_back(0);
            packet.objects.push_back(&data);
            (void)engine.messenger().send(engine, "SAVEUTILITY", std::nullopt, -1, command, packet);
        }
        for (int i = 0; i < 1200; ++i) {
            engine.step(pressing(0)); // (the clock; without a stage no manager's update runs)
            DW4_ENGINE_WRITE(engine);
            util->update(engine);
            if (!ask("ISBUSY")) return ask("GETRESULT");
        }
        return -1;
    };
    const auto session = [&]() -> Engine& {
        Engine& engine = home.replace(MountedResources{}, EnginePlace::session);
        engine.set_card_store(store);
        DW4_ENGINE_WRITE(engine);
        auto* util = engine.get<SaveUtilManager>();
        util->add_info(engine, ObjectView(&package, 0));
        Packet packet;
        packet.ints.push_back(4); // (the copies' version)
        (void)engine.messenger().send(engine, "SAVEUTILITY", std::nullopt, -1, "GENERATE", packet);
        util->update(engine);
        util->update(engine);
        return engine;
    };
    const auto held = [&] { return card->slots[0] && !heap.owns(card->slots[0]->data()); };

    std::vector<std::uint8_t> data(40952, 0x5A);
    Engine& engine = session();
    need(engine.messenger().count("SAVEUTILITY", std::nullopt, -1) == 1, "saves: the card's module has its row");
    check(request(engine, "REQUEST_FILEMAKE", data) == 2, "saves: the file is made");
    need(card->slots[0].has_value(), "saves: the card holds a save");
    check(held(), "saves: its bytes are the host's");
    data.assign(data.size(), 0xA5);
    check(request(engine, "REQUEST_WRITE_MEDIA", data) == 2 && held(), "saves: also written over the first");
    // (A guest's card gets his own story: another buffer is made on the way.)
    store.set_story_override(save::StoryBytes{});
    engine.set_card_store(store);
    check(request(engine, "REQUEST_WRITE_MEDIA", data) == 2 && held(), "saves: also with the account's own story");
    const auto saved = store.read(0);
    need(saved && save::valid_save_gci(*saved) && std::count(saved->begin(), saved->end(), std::uint8_t(0xA5)) > 2 * 20000, "saves: it is the save that was sent");

    // The mirror cannot be written (a folder has its name): the card keeps its
    // save, and the line about it is the engine's.
    std::filesystem::create_directories(folder / "a folder");
    card->mirror[0] = folder / "a folder";
    const std::size_t lines = engine.log_lines().size();
    check(request(engine, "REQUEST_WRITE_MEDIA", data) == 3 && held() && store.read(0) == saved, "saves: a write that fails leaves the card as it was");
    check(engine.log_lines().size() > lines && engine.log_lines().back().starts_with("memory card A: ") && heap.owns(engine.log_lines().back().data()),
          "saves: and is a line of the engine's log");
    card->mirror[0].clear();

    // A resync or a join: a new engine in the emptied arena.
    home.clear();
    check(heap.stats().live_blocks == 1, "saves: nothing outside holds a block of the ended session's engine");
    (void)session();
    check(held() && store.read(0) == saved, "saves: the next engine finds the card unharmed");
    check(request(engine, "REQUEST_WRITE_MEDIA", data) == 2 && held(), "saves: and writes it again");
    home.clear();
    check(store.read(0).has_value(), "saves: the card outlives the session");
    card->slots[0].reset(); // (a block that was the arena's would end the program here)
}

// ---------------------------------------------------------------- the collision's caches

// A route's Still scope keeps what the open heap of the engine may keep, and
// nothing for the host, also with the host heap open inside an entry.
void collision_caches() {
    EngineHome home(arena_on());
    need(home.enabled(), "collision: the arena is made");
    Engine& engine = home.replace(MountedResources{}, EnginePlace::session);
    CollisionWorld* world = nullptr;
    {
        DW4_ENGINE_WRITE(engine);
        world = new CollisionWorld;
        world->clear();
    }
    const auto ask = [&] {
        const CollisionWorld::Still still(*world);
        for (int i = 0; i < 3; ++i) (void)world->check_land({float(i), 0.0f, 0.0f}, 10.0f, 10.0f, 10.0f);
    };
    ask(); // (the queries' scratch lists of this thread)
    (void)home.commit();
    ask();
    check(home.arena()->collect() == 0, "collision: a question of the host's writes nothing");
    {
        DW4_ENGINE_WRITE(engine);
        DW4_HOST_HEAP_SCOPE();
        ask();
    }
    check(home.arena()->collect() == 0, "collision: nor one on the host heap inside an entry");
    {
        DW4_ENGINE_WRITE(engine);
        ask();
        const CollisionWorld::Still still(*world); // (stale again: the first question would fill the lists)
        DW4_HOST_HEAP_SCOPE();
        (void)home.arena()->collect();
        (void)world->check_land({9.0f, 0.0f, 0.0f}, 10.0f, 10.0f, 10.0f);
        check(home.arena()->collect() == 0, "collision: nor one in a scope the engine opened");
    }
    {
        DW4_ENGINE_WRITE(engine);
        delete world;
    }
}

// ---------------------------------------------------------------- exceptions

template <class Error, class Run> bool throws(const Run& run, std::string* what = nullptr) {
    try {
        run();
    } catch (const Error& e) {
        if (what) *what = e.what();
        return true;
    }
    return false;
}

void exceptions() {
    EngineHome home(arena_on());
    need(home.enabled(), "exceptions: the arena is made");
    Engine& engine = home.replace(MountedResources{}, EnginePlace::session);
    const ArenaHeap& heap = *home.arena()->heap();
    const auto bytes = load_bytes(engine);
    const auto print = engine.fingerprint(), net = engine.net_fingerprint();
    const auto same = [&] { return engine.fingerprint() == print && engine.net_fingerprint() == net && engine.snapshot_bytes(SnapshotForm::raw) == bytes; };
    const Listener listener;

    for (const std::size_t size : {std::size_t(0), std::size_t(3), bytes.size() / 2, bytes.size() - 1}) {
        const std::string at = "exceptions, a snapshot cut to " + std::to_string(size) + " bytes: ";
        forget();
        std::string text;
        check(throws<std::exception>([&] { engine.restore_bytes(std::span<const std::uint8_t>(bytes).first(size)); }, &text) && !text.empty(), at + "refused: " + text);
        check(told_once("restore_bytes", EntryKind::step), at + "the entry is closed" + told());
        check(same(), at + "the engine is unchanged");
    }
    auto longer = bytes;
    longer.push_back(0);
    check(throws<std::exception>([&] { engine.restore_bytes(longer); }) && outside() && same(), "exceptions: a snapshot with a byte left over");
    auto older = bytes;
    older[0] = 1;
    check(throws<std::exception>([&] { engine.restore_bytes(older); }) && outside() && same(), "exceptions: a snapshot of another version");

    // A damaged tick state: its error names the section in the host's memory.
    forget();
    bool named = false;
    try {
        const std::vector<std::uint8_t> damaged(64, 0xEE);
        engine.apply_tick_state(damaged);
    } catch (const TickStateError& e) {
        named = !e.section().empty() && !heap.owns(e.section().data()) && !heap.owns(e.what());
    } catch (const std::exception&) {
        named = true; // (the archive refused it first)
    }
    check(named && told_once("apply_tick_state", EntryKind::step), "exceptions: a damaged tick state" + told());
    check(same(), "exceptions: and leaves the engine as it was");
    forget();
    check(throws<std::logic_error>([&] { (void)engine.save_tick_state(); }) && told_once("save_tick_state", EntryKind::step),
          "exceptions: a tick state at an unsafe tick" + told());

    // A setter that throws inside another entry: both are closed.
    {
        Engine other{MountedResources{}};
        forget();
        check(throws<std::logic_error>([&] { engine.set_online(online(1)); }) && told_once("set_online", EntryKind::write),
              "exceptions: online while another engine lives" + told());
        forget();
        check(throws<std::logic_error>([&] {
                  DW4_ENGINE_WRITE(engine);
                  engine.log(kLong);
                  engine.set_online(online(1));
              }) && g_told.opened == 1 && g_told.closed == 1 && g_told.in_order && outside(),
              "exceptions: the same inside a host write" + told());
    }
    // The engine still works, and so does the next one.
    engine.step(pressing(0));
    (void)home.replace(MountedResources{}, EnginePlace::session);
    engine.restore_bytes(bytes);
    check(engine.stage_snapshot() != nullptr && outside(), "exceptions: good bytes after the bad ones");
}

// ---------------------------------------------------------------- questions

// Whatever the host may ask between two steps, and the calls that have
// nothing to change: no entry, and no byte of the arena is written.
void questions(EngineHome& home, Engine& engine, const std::string& at) {
    const Listener listener;
    struct Question {
        const char* name;
        std::function<void()> ask;
    };
    const Engine& read = engine;
    const std::vector<Question> list = {
        {"fingerprint", [&] { (void)engine.fingerprint(); }},
        {"net_fingerprint", [&] { (void)engine.net_fingerprint(); }},
        {"topology_hash", [&] { (void)read.topology_hash(); }},
        {"session_context_hash", [&] { (void)read.session_context_hash(); }},
        {"carry_player", [&] { (void)read.carry_player(0); }},
        {"carry_player of the second slot", [&] { (void)read.carry_player(1); }},
        {"personal_session", [&] { (void)read.personal_session(0); }},
        {"snapshot_bytes", [&] { (void)read.snapshot_bytes(SnapshotForm::raw); }},
        {"snapshot_bytes, canonical", [&] { (void)read.snapshot_bytes(SnapshotForm::canonical); }},
        {"state_unsafe_reason", [&] { (void)read.state_unsafe_reason(); }},
        {"membership_safe", [&] { (void)read.membership_safe(); }},
        {"joinable", [&] { (void)read.joinable(); }},
        {"leader", [&] { (void)read.leader(); }},
        {"pad_reader_slot", [&] { (void)read.pad_reader_slot(0, 1); }},
        {"loader_state", [&] { (void)read.loader_state(); }},
        {"has_script", [&] { (void)read.has_script("start.lua"); }},
        {"get", [&] { (void)read.get<GameSystem>(), (void)read.get<SoundManager>(), (void)read.get<CameraManager>(); }},
        {"manager", [&] { (void)read.manager("no such manager"); }},
        {"messenger count", [&] { (void)engine.messenger().count("PLAYER", std::nullopt, -1); }},
        {"messenger count by name", [&] { (void)engine.messenger().count("METERCTRL", "hpmt", 0); }},
        {"pads", [&] { (void)read.pads(); }},
        {"player_pad", [&] { (void)read.player_pad(0), (void)read.player_pad(1); }},
        {"set_port_events, as it is", [&] { engine.set_port_events(engine.port_events_enabled()); }},
        {"set_title_online_entry, as it is", [&] { engine.set_title_online_entry(engine.title_online_entry()); }},
        {"set_picture_widen (host memory)", [&] { engine.set_picture_widen(engine.picture_widen() + 0.5f); }},
        {"the takes with nothing waiting",
         [&] {
             (void)engine.take_split();
             (void)engine.take_heading();
             (void)engine.take_staff_results();
             (void)engine.take_port_events();
             (void)engine.take_title_online_request();
             engine.clear_game_start();
         }},
    };
    // (What waits is taken first, so that the last one finds nothing.)
    (void)engine.take_split();
    (void)engine.take_heading();
    (void)engine.take_staff_results();
    (void)engine.take_port_events();
    (void)engine.take_title_online_request();
    engine.clear_game_start();
    for (const Question& question : list) {
        (void)home.commit();
        forget();
        question.ask();
        const std::size_t pages = home.arena()->collect();
        check(pages == 0 && told_nothing(), at + question.name + ": no entry and nothing written (" + std::to_string(pages) + " pages)" + told());
    }
    check(home.arena()->differing_pages() == 0, at + "the region equals its shadow");
}

void questions_without_data() {
    EngineHome home(arena_on());
    need(home.enabled(), "questions: the arena is made");
    Engine& engine = home.replace(MountedResources{}, EnginePlace::session);
    questions(home, engine, "questions, a new engine, ");
    (void)load_bytes(engine);
    questions(home, engine, "questions, after a load, ");

    // The tracking itself: an entry's write is seen.
    (void)home.commit();
    engine.set_pad_input_enabled(true);
    check(home.arena()->collect() > 0, "questions: a write is seen");

    // A row the index does not know yet: answered from the rows, unwritten.
    Quiet module;
    Ram ram;
    ram.manager = &module;
    {
        DW4_ENGINE_WRITE(engine);
        engine.messenger().add_row("TEST", std::string("a"), 0, &ram);
        engine.messenger().add_row("TEST", std::nullopt, 1, &ram);
        engine.messenger().add_row("TEST", std::string("b"), 2, &ram);
        engine.messenger().add_row("OTHER", std::string("a"), 0, &ram);
    }
    const Messenger& messenger = engine.messenger();
    const auto answers = [&] {
        return std::array<std::size_t, 6>{messenger.count("TEST", std::nullopt, -1), messenger.count("TEST", "a", -1), messenger.count("TEST", "a", 0),
                                          messenger.count("TEST", "c", -1),          messenger.count("OTHER", "b", -1), messenger.count("NONE", std::nullopt, -1)};
    };
    (void)home.commit();
    const auto stale = answers();
    check(home.arena()->collect() == 0, "questions: a stale index is not rebuilt for the host");
    std::array<std::size_t, 6> inside{};
    {
        DW4_ENGINE_WRITE(engine);
        inside = answers(); // (rebuilt here)
    }
    (void)home.commit();
    const auto indexed = answers();
    check(home.arena()->collect() == 0, "questions: nor is a current one written");
    check(stale == inside && stale == indexed && stale[0] == 3 && stale[1] == 2 && stale[2] == 1 && stale[3] == 1 && stale[4] == 0 && stale[5] == 0,
          "questions: the same answers with and without the index");
    {
        DW4_ENGINE_WRITE(engine);
        engine.messenger().remove_rows(&module);
    }
}

// pads() while members' own scenes have switched their pads off.
void scoped_pads() {
    EngineHome home(arena_on());
    need(home.enabled(), "pads: the arena is made");
    Engine& engine = home.replace(MountedResources{}, EnginePlace::session);
    constexpr std::uint32_t a = dw4::pad_button::a;
    engine.set_pad_input_enabled(true);
    engine.set_online(online(0b0111));
    engine.step(pressing(a));
    {
        DW4_ENGINE_WRITE(engine);
        for (const int slot : {1, 2}) {
            const Engine::SceneScope scope(engine, slot);
            std::optional<std::string_view> name;
            std::int32_t index = -1;
            Packet packet;
            packet.strings.push_back(std::string("DISABLE"));
            std::string storage;
            (void)engine.scope_message("STAGECTL", name, index, "PADINPUT", packet, storage);
        }
    }
    need(engine.scoped_pads_off() == 0b0110, "pads: two members' pads are off");
    const auto held = [&](int slot) { return (engine.pads()[std::size_t(slot)].buttons.held & a) != 0; };
    // Read between two steps with the pads unchanged and changed.
    for (const std::uint32_t buttons : {a, std::uint32_t(0), a}) {
        engine.step(pressing(buttons));
        (void)home.commit();
        const bool own = held(0) == (buttons == a), off = !held(1) && !held(2) && !engine.pads()[1].connected;
        (void)engine.player_pad(2);
        check(home.arena()->collect() == 0, "pads: a read between two steps writes nothing");
        check(own && off, "pads: the first member plays, the others' pads are neutral");
    }
    // One of them leaves its scene between two steps.
    engine.end_own_scenes(1);
    need(engine.scoped_pads_off() == 0b0100, "pads: one is left");
    (void)home.commit();
    const bool back = held(1) && !held(2);
    check(home.arena()->collect() == 0 && back, "pads: the end of a scene brings them up to date");
    engine.set_pad_input_enabled(false);
    (void)home.commit();
    const bool none = !held(0) && !held(1) && !held(2);
    check(home.arena()->collect() == 0 && none, "pads: everyone's switch");
    engine.set_pad_input_enabled(true);
    (void)home.commit();
    const bool again = held(0) && held(1) && !held(2);
    check(home.arena()->collect() == 0 && again, "pads: and back");
    engine.set_online(OnlineRules{});
}

// A travel page writes into a host-owned list while a step's heap is
// open. A restore must neither resurrect a stale list nor lose the new one.
void lobby_links() {
    travel::PlayersLink old_list, current;
    current.rows.push_back({.member = 9, .name = kLong});
    EngineHome home(arena_on());
    Engine& engine = home.replace(MountedResources{}, EnginePlace::session);
    need(home.in_arena(), "lobby: engine in arena");
    const auto& heap = *home.arena()->heap();
    engine.set_online(online(1));
    const randomizer::Run run{4242, randomizer::kRulesPlaces, randomizer::option::loot_places};
    need(engine.set_creation_run(run), "lobby: valid character run");
    engine.set_travel_players(&old_list);
    (void)home.commit();
    engine.set_travel_players(&current);
    check(home.arena()->collect() == 0, "lobby: replacing the host list writes no state");
    {
        DW4_ENGINE_WRITE(engine);
        const auto lines = subwnd::travel_player_lines(engine);
        need(lines.size() == 1 && heap.owns(lines.front().text.data()), "lobby: displayed names are copies in the arena");
        // The list changed since the page opened. Refusing this line writes
        // a long answer that must stay on the host's heap.
        const auto picked = subwnd::travel_players_pick(engine, 0);
        check(picked.what == subwnd::TravelPick::Do::refuse, "lobby: unreachable player refused");
    }
    need(current.answer.starts_with(kLong) && !heap.owns(current.answer.data()), "lobby: answer belongs to the host");
    need(engine.set_creation_run({}), "lobby: change the creation choice");
    (void)home.restore();
    check(engine.creation_run() == run, "lobby: engine choice restored");
    check(engine.travel_players() == &current && current.answer.starts_with(kLong) && old_list.answer.empty(),
          "lobby: host's replacement and answer survive the restore");
    engine.set_travel_players(nullptr);
    check(!subwnd::travel_players_page(engine), "lobby: list released");
}

// ---------------------------------------------------------------- with data

PadSample pad_for(std::uint64_t frame, int slot) {
    PadSample p;
    p.connected = true;
    static const int dirs[8][2] = {{0, 60}, {42, 42}, {60, 0}, {42, -42}, {0, -60}, {-42, -42}, {-60, 0}, {-42, 42}};
    const auto& dir = dirs[(frame / std::uint64_t(150 + 40 * slot) + std::uint64_t(slot)) % 8];
    p.left.x = float(dir[0]) / 74.0f;
    p.left.y = float(dir[1]) / 74.0f;
    if ((frame + std::uint64_t(slot) * 11) % 37 < 2) p.buttons |= dw4::pad_button::a;
    return p;
}

void host_step(Engine& engine) {
    std::array<PadSample, 4> pads{};
    for (int s = 0; s < 4; ++s) pads[std::size_t(s)] = pad_for(engine.frame(), s);
    engine.step(pads);
    if (!engine.held()) engine.traverse_scene();
}

void set_cards(Engine& engine) { engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_rollback_entry_tests_cards"); }

// The steps after a stage load, and where they end.
struct Visit {
    std::vector<std::uint64_t> prints; // net fingerprints
    std::vector<std::uint8_t> state;   // the canonical tick state at the end, empty where it is unsafe
};
Visit visit(Engine& engine, std::size_t steps) {
    Visit v;
    v.prints.push_back(engine.net_fingerprint());
    for (std::size_t i = 0; i < steps; ++i) {
        host_step(engine);
        v.prints.push_back(engine.net_fingerprint());
    }
    if (engine.state_unsafe_reason().empty()) v.state = engine.save_tick_state(TickForm::canonical);
    return v;
}
void same_visit(const Visit& a, const Visit& b, const std::string& at) {
    std::size_t i = 0;
    while (i < std::min(a.prints.size(), b.prints.size()) && a.prints[i] == b.prints[i]) ++i;
    check(a.prints == b.prints, at + "the same net fingerprints (the first " + std::to_string(i) + " of " + std::to_string(a.prints.size()) + " are)");
    std::string where;
    if (a.state.empty() || b.state.empty()) where = a.state.empty() ? " (the first is unsafe)" : " (the second is unsafe)";
    else if (a.state != b.state) where = " (first " + first_differing_section(a.state, b.state) + ")";
    check(a.state == b.state && !a.state.empty(), at + "and the same tick state" + where);
}

// The host's list, its light lists and its palettes.
struct Seen {
    std::size_t items = 0, lights = 0, palettes = 0;
    bool host = true;
};
void look(const std::vector<DrawItem>& list, const ArenaHeap& heap, Seen& seen) {
    seen.host = seen.host && !heap.owns(list.data());
    for (const DrawItem& item : list) {
        ++seen.items;
        if (!item.state.lights.empty()) {
            ++seen.lights;
            seen.host = seen.host && !heap.owns(item.state.lights.data());
        }
        if (item.palette) {
            ++seen.palettes;
            seen.host = seen.host && !heap.owns(item.palette.get()) && !heap.owns(item.palette->data());
        }
    }
}

void pictures(EngineHome& home, Engine& engine) {
    const ArenaHeap& heap = *home.arena()->heap();
    std::vector<DrawItem> items;
    ShadowFrame shadow;
    FrameCamera camera;
    Vec4f clear{};
    const Listener listener;
    Seen seen, casters;
    for (int i = 0; i < 4; ++i) {
        host_step(engine);
        forget();
        engine.render(items, camera, clear, &shadow);
        check(told_once("render", EntryKind::picture), "pictures: one entry" + told());
        look(items, heap, seen);
        look(shadow.casters, heap, casters);
        look(shadow.receivers, heap, casters);
    }
    check(seen.items > 0 && seen.lights > 0 && seen.palettes > 0,
          "pictures: they hold items (" + std::to_string(seen.items) + "), lights (" + std::to_string(seen.lights) + ") and palettes (" + std::to_string(seen.palettes) + ")");
    check(seen.host && casters.host, "pictures: the lists, their light lists and palettes are the host's");
    // A step nobody has traversed yet: render() does it first, in an entry of the step's own.
    engine.step(pressing(0));
    forget();
    engine.render(items, camera, clear, &shadow);
    check(g_told.opened == 2 && g_told.closed == 2 && g_told.in_order && g_told.what == "render" && g_told.kind == EntryKind::picture && outside(),
          "pictures: the step's traversal, then the picture" + told());
    // They outlive a rollback, and letting them go writes nothing.
    (void)home.commit();
    const std::vector<DrawItem> kept = items;
    items = {};
    shadow = {};
    check(home.arena()->collect() == 0, "pictures: the host drops its lists without a write into the arena");
    home.predict();
    host_step(engine);
    engine.render(items, camera, clear, &shadow);
    (void)home.restore();
    Seen after;
    look(items, heap, after);
    look(kept, heap, after);
    check(after.host && after.items > 0, "pictures: a list stands after the restore");
    items = {};
    shadow = {};
    check(home.arena()->collect() == 0 && home.arena()->differing_pages() == 0, "pictures: also then");

    forget();
    const auto report = engine.scene_report();
    check(told_once("scene_report", EntryKind::picture) && !report.empty() && Memory{heap, false}.all(report), "pictures: the scene report is the host's" + told());
}

void with_data(const std::filesystem::path& data) {
    std::vector<std::uint8_t> bytes;
    Visit first;
    std::size_t steps = 0;
    EngineHome home(arena_on(128));
    need(home.enabled(), "data: the arena is made");
    const ArenaHeap& heap = *home.arena()->heap();
    {
        Engine& engine = home.replace(data, EnginePlace::session);
        set_cards(engine);
        {
            DW4_ENGINE_WRITE(engine);
            // (The common sound banks stand before the stage's, as a restored engine has them: tick_state_tests' start.)
            if (auto* sound = engine.get<SoundManager>()) (void)sound->missing_cues(engine, {});
            auto* sys = engine.get<GameSystem>();
            sys->direct_start = true;
            const char* const species[] = {"p_agumon", "p_dorumon"};
            for (std::size_t s = 0; s < 2; ++s) {
                sys->players[s].joined = true;
                sys->players[s].digimon = species[s];
            }
        }
        engine.set_online(online(0b0011, 0b0011));
        engine.set_split_identity(0);
        engine.request_stage("stag0101");
        for (int i = 0; i < 2000 && !engine.stage_snapshot(); ++i) host_step(engine);
        need(engine.stage_snapshot() != nullptr, "data: the stage load begins");
        bytes = engine.snapshot_bytes(SnapshotForm::raw);
        check(!heap.owns(bytes.data()), "data: the snapshot's bytes are the host's");
        first.prints.push_back(engine.net_fingerprint());
        for (; steps < 6000 && !(engine.load_end_frame() && engine.frame() >= engine.load_end_frame() + 200); ++steps) {
            host_step(engine);
            first.prints.push_back(engine.net_fingerprint());
        }
        need(engine.load_end_frame() != 0 && engine.stage_name() == "stag0101", "data: the stage runs");
        {
            auto* text = engine.get<TextCtlManager>();
            need(text != nullptr, "data: the options have a text manager");
            const auto blocks = heap.stats().live_blocks;
            (void)home.commit();
            const Listener listener;
            text->set_option_values(engine, {kLong, "On"});
            check(told_once("set_option_values", EntryKind::write) && heap.stats().live_blocks >= blocks + 2,
                  "options: both the vector and its long text moved into state" + told());
            forget();
            text->set_option_values(engine, {kLong, "On"});
            check(!g_told.opened, "options: unchanged values do not write");
            (void)home.restore();
            check(heap.stats().live_blocks == blocks, "options: a restore removes both allocations");
        }
        const std::string unsafe = engine.state_unsafe_reason();
        if (unsafe.empty()) first.state = engine.save_tick_state(TickForm::canonical);
        check(unsafe.empty(), "data: its last tick is safe: " + unsafe);

        {
            const Listener listener;
            const auto state = engine.save_tick_state();
            check(told_once("save_tick_state", EntryKind::step) && !heap.owns(state.data()), "data: a tick state is one entry, its bytes the host's" + told());
            forget();
            check(engine.tick_state_hash() == xxh64(first.state) && told_once("save_tick_state", EntryKind::step), "data: its hash too" + told());
        }
        questions(home, engine, "data, ");
        pictures(home, engine);
        // The travel's questions, which the session asks between two steps.
        (void)home.commit();
        (void)engine.join_spawn_ready(0);
        (void)engine.join_anchor(1);
        (void)engine.join_spawn_waits(1, 0);
        const std::size_t asked = home.arena()->collect();
        check(asked == 0, "data: the travel's questions write nothing (" + std::to_string(asked) + " pages)");
    }
    {
        // Joined again from the bytes, in the arena.
        Engine& engine = home.replace(data, EnginePlace::session);
        set_cards(engine);
        engine.restore_bytes(bytes);
        engine.set_split_identity(0);
        check(engine.online().enabled && engine.stage_snapshot() && heap.owns(engine.stage_snapshot()->system.get()) && heap.owns(engine.stage_snapshot()->sound.get()),
              "data: the second session's snapshot lies in the arena");
        if (!engine.held()) engine.traverse_scene();
        same_visit(first, visit(engine, steps), "data, a session from the bytes: ");
        check(home.commit() > 0 && home.arena()->differing_pages() == 0, "data: its commit is complete");
    }
    {
        // From the host's decoded snapshot: the same, and nothing of it is kept.
        Engine& engine = home.replace(data, EnginePlace::session);
        set_cards(engine);
        std::optional<StageSnapshot> decoded = decode_snapshot(bytes);
        engine.restore(*decoded);
        check(decoded->system.use_count() == 1 && decoded->sound.use_count() == 1, "data: the engine shares nothing of the host's snapshot");
        decoded.reset();
        if (!engine.held()) engine.traverse_scene();
        check(engine.net_fingerprint() == first.prints.front(), "data, a session from the host's snapshot: the same net fingerprint");
    }
    home.clear();
    {
        // The reference: an engine on the CRT heap.
        Engine engine(data);
        set_cards(engine);
        engine.restore(decode_snapshot(bytes));
        engine.set_split_identity(0);
        if (!engine.held()) engine.traverse_scene();
        same_visit(first, visit(engine, steps), "data, an engine on the CRT heap: ");
        engine.set_online(OnlineRules{});
    }
}

// The guest's staff event is already queued at the commit. The first
// pass uses the host's prefetch. The second runs that same event without
// a remaining future, as a member replaying the visit would.
void borrowed_enemy(const std::filesystem::path& data) {
    EngineHome home(arena_on(128));
    Engine& engine = home.replace(data, EnginePlace::session);
    need(home.in_arena(), "donor: engine in arena");
    const auto& heap = *home.arena()->heap();
    set_cards(engine);
    {
        DW4_ENGINE_WRITE(engine);
        if (auto* sound = engine.get<SoundManager>()) (void)sound->missing_cues(engine, {});
        auto* sys = engine.get<GameSystem>();
        sys->direct_start = true;
        sys->players[0].joined = sys->players[1].joined = true;
    }
    engine.set_online(online(3));
    engine.set_split_identity(1);
    // donor_checkpoint in online_spawn_tests: Goburimon comes from a different stage.
    constexpr int kind = 1;
    static_assert(kSpawnModels[kind] == "e_goburi");
    const auto step = [&](bool press) {
        auto pads = pressing(press ? dw4::pad_button::a : 0);
        pads[2] = pads[3] = {};
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    };
    engine.request_stage("dng101b1");
    const auto ready = [&] { return engine.stage_active() && !engine.loading() && engine.staff_safe(1, true) && engine.join_spawn_ready(1); };
    for (int i = 0; i < 6000 && !ready(); ++i) step(i > 300 && i % 40 < 3);
    need(ready() && !engine.spawn_donor(kSpawnModels[kind]), "donor: second player ready on first floor");

    const auto before = engine.net_fingerprint();
    const auto files = engine.loaded_files().size();
    (void)home.commit();
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    auto read = engine.prepare_spawn(kind);
    while (read == SpawnRead::pending && std::chrono::steady_clock::now() < limit) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        read = engine.prepare_spawn(kind);
    }
    need(read == SpawnRead::ready, "donor: guest package prefetched");
    check(home.arena()->collect() == 0 && engine.net_fingerprint() == before && engine.loaded_files().size() == files,
          "donor: prefetch touches no state or loaded files");

    engine.online_staff({.id = 501, .slot = 1, .op = std::uint8_t(StaffOpKind::spawn), .a = kind, .b = 1});
    const auto queued = engine.net_fingerprint();
    (void)home.commit();
    home.predict();
    step(false);
    need(engine.spawn_donor(kSpawnModels[kind]) && engine.loaded_files().size() > files, "donor: queued event installs new files");
    std::vector<std::uint64_t> serials;
    for (std::size_t i = files; i < engine.loaded_files().size(); ++i) {
        const auto& file = engine.loaded_files()[i];
        need(file.document && document_source(file.document.get()), "donor: installed document belongs to the store");
        check(heap.owns(file.logical_path.data()) && !heap.owns(file.document.get()) && !heap.owns(file.document->objects.data()),
              "donor: arena file name and host document for " + file.logical_path);
        serials.push_back(file.document->serial());
    }
    const auto guessed = engine.net_fingerprint();
    (void)home.restore();
    check(engine.net_fingerprint() == queued && engine.loaded_files().size() == files && !engine.spawn_donor(kSpawnModels[kind]),
          "donor: restore removes registration and brings back the queued event");
    step(false);
    need(engine.net_fingerprint() == guessed && engine.loaded_files().size() == files + serials.size(),
         "donor: replay without prefetch has the same state and file count");
    for (std::size_t i = 0; i < serials.size(); ++i)
        check(engine.loaded_files()[files + i].document->serial() == serials[i], "donor: replay adopts the original store entry");
    const auto answers = engine.take_staff_results();
    need(answers.size() == 1 && answers[0].first == 1 && answers[0].second.id == 501 && !heap.owns(answers.data()),
         "donor: one answer in host memory for the guest");
    const auto& done = answers[0].second;
    check(done.result == std::uint8_t(StaffResult::applied) && done.value == 1 && engine.spawned_monsters() == 1,
          "donor: one live guest monster after replay, result " + std::to_string(done.result) + " value " + std::to_string(done.value));
    (void)home.commit();
    check(engine.prepare_spawn(kind) == SpawnRead::present && engine.take_staff_results().empty(),
          "donor: confirmed install needs no second read and reports once");
}

void part(const char* name, const std::function<void()>& run) {
    std::cout << name << std::endl;
    try {
        run();
    } catch (const std::exception& e) {
        ++g_failures;
        std::cout << "  FAIL " << name << ": " << e.what() << std::endl;
    }
    check(outside(), std::string(name) + ": no scope stays open");
}
} // namespace

int main(int argc, char** argv) {
    part("one entry each", one_entry_each);
    part("no entry offline", no_entry_offline);
    part("nesting", nesting);
    part("crossings", crossings);
    part("saves", saves);
    part("the collision's caches", collision_caches);
    part("exceptions", exceptions);
    part("questions", questions_without_data);
    part("scoped pads", scoped_pads);
    part("lobby links", lobby_links);
    std::filesystem::path data = argc > 1 ? argv[1] : "";
    if (data.empty())
        if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
    if (!data.empty() && std::filesystem::exists(data)) {
        part("with the game data", [&data] { with_data(data); });
        part("borrowed enemy", [&data] { borrowed_enemy(data); });
    } else std::cout << "(no game data: the sessions in stag0101 and dng101b1 are skipped)" << std::endl;
    std::cout << g_checks << " checks, " << g_failures << " failures" << std::endl;
    return g_failures ? 1 : 0;
}
