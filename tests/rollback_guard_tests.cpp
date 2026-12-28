// The detectors' debug mode and the torture mode (src/rollback/arena_guard.hpp,
// src/game/rollback_torture.hpp; docs/ROLLBACK_D1.md).
//
// Without game data: the settings' texts; every detector on a planted fault, and
// silent without one, around an engine on empty resources in an arena of its
// own; the engine's home driving the guard; the torture mode where it must do
// nothing.
// With game data (argument 1 or DW4_TEST_DATA): a visit of two online members
// in the arena under every detector, mispredicted again and again, whose every
// tick has the net fingerprint of the same visit on the CRT heap.
#include "engine_home.hpp"
#include "rollback_torture.hpp"

#include "arena_guard.hpp"
#include "arena_heap.hpp"
#include "escape_scan.hpp"
#include "state_arena.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/state_scope.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
using dw4::game::EngineHome;
using dw4::game::EnginePlace;
using dw4::game::HomeOptions;
using dw4::game::RollbackTorture;
using dw4::game::TortureOptions;
using dw4::rollback::ArenaGuard;
using dw4::rollback::ArenaHeap;
using dw4::rollback::ArenaScope;
using dw4::rollback::GuardModes;
using dw4::rollback::StateArena;

int g_checks = 0, g_failures = 0;
void check(bool ok, const std::string& what) {
    ++g_checks;
    if (ok) return;
    ++g_failures;
    std::cout << "FAIL " << what << std::endl;
}

// ---------------------------------------------------------------- the settings

void guard_modes() {
    std::string error = "left over";
    auto modes = GuardModes::parse("", &error);
    check(!modes.any() && !modes.stop && error.empty(), "guard modes: nothing");
    modes = GuardModes::parse("writes, frees,poison", &error);
    check(modes.writes && modes.frees && modes.poison && !modes.statics && !modes.roots && !modes.shadow && !modes.confirmed && !modes.stop && error.empty(),
          "guard modes: a list");
    modes = GuardModes::parse("all", &error);
    check(modes.writes && modes.frees && modes.statics && modes.roots && modes.shadow && modes.poison && modes.confirmed && modes.pictures && !modes.stop &&
              modes.roots_every == 600,
          "guard modes: all, without stop");
    modes = GuardModes::parse("all,roots:25,stop", &error);
    check(modes.shadow && modes.roots && modes.roots_every == 25 && modes.stop && error.empty(), "guard modes: all with a spacing and stop");
    modes = GuardModes::parse("pictures", &error);
    check(modes.pictures && modes.any() && !modes.writes && !modes.confirmed && error.empty(), "guard modes: pictures");
    modes = GuardModes::parse("stop");
    check(modes.stop && !modes.any(), "guard modes: stop alone looks for nothing");
    for (const char* bad : {"writes,nonsense", "1", "roots:", "roots:0", "roots:x", "roots:5x", "roots:-1", "Writes"}) {
        error.clear();
        modes = GuardModes::parse(bad, &error);
        check(!modes.any() && !modes.stop && !error.empty(), std::string("guard modes: refused as a whole: ") + bad);
    }
    check(GuardModes::parse("writes,nonsense", &error).any() == false && error.find("nonsense") != std::string::npos, "guard modes: the error names the word");
    _putenv_s("DW4_ROLLBACK_GUARD", "shadow,roots:7");
    modes = GuardModes::from_environment();
    check(modes.shadow && modes.roots && modes.roots_every == 7 && !modes.writes, "guard modes: from the environment");
    _putenv_s("DW4_ROLLBACK_GUARD", "shadow,rots");
    check(!GuardModes::from_environment().any(), "guard modes: a mistake in the environment turns all off");
    _putenv_s("DW4_ROLLBACK_GUARD", "");
    check(!GuardModes::from_environment().any(), "guard modes: unset");
}

void torture_options() {
    auto options = TortureOptions::parse("7");
    check(options && options->seed == 7 && options->every == 7 && options->depth == 8, "torture options: a seed");
    options = TortureOptions::parse("18446744073709551615:8");
    check(options && options->seed == ~std::uint64_t(0) && options->every == 8 && options->depth == 8, "torture options: a seed and a spacing");
    options = TortureOptions::parse("0:3600:20");
    check(options && options->seed == 0 && options->every == 3600 && options->depth == 20, "torture options: the largest values");
    options = TortureOptions::parse("1:1:1");
    check(options && options->every == 1 && options->depth == 1, "torture options: the smallest values");
    for (const char* bad : {"", "x", "7:", ":8", "7:0", "7:3601", "7:8:", "7:8:0", "7:8:21", "7:8:4:2", "-1", " 7", "7 ", "7:8x", "0x10", "18446744073709551616"})
        check(!TortureOptions::parse(bad), std::string("torture options: refused: \"") + bad + "\"");
}

// ---------------------------------------------------------------- the detectors

// An engine on empty resources in an arena, under a guard with these modes,
// without the engine's home.
struct Rig {
    std::unique_ptr<StateArena> arena = StateArena::create(std::size_t(64) << 20);
    std::unique_ptr<ArenaGuard> guard;
    Engine* engine = nullptr;
    std::vector<std::string> lines;

    explicit Rig(std::string_view modes, const std::function<void(Engine&)>& before_start = {}) {
        ArenaHeap* heap = arena->heap();
        guard = std::make_unique<ArenaGuard>(*arena, GuardModes::parse(modes));
        guard->set_sink([this](std::string_view line) { lines.emplace_back(line); });
        dw4::rollback::set_home(heap, arena->base(), arena->size());
        {
            const ArenaScope scope(heap);
            engine = new Engine(dw4::MountedResources{});
        }
        guard->name_range("Engine", engine, sizeof(Engine));
        if (before_start) before_start(*engine);
        guard->started();
        commit();
    }
    ~Rig() {
        if (engine->online().enabled) engine->set_online(OnlineRules{});
        guard->stopping();
        {
            const ArenaScope scope(arena->heap());
            delete engine;
        }
        dw4::rollback::set_home(nullptr, nullptr, 0);
    }
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    // (As EngineHome calls them.)
    void commit() {
        guard->before_commit();
        arena->commit();
        guard->after_commit();
    }
    void restore() {
        guard->before_restore();
        arena->restore();
        guard->after_restore();
    }
    const auto& counts() const { return guard->counts(); }
    // A line that holds all of these.
    bool said(std::initializer_list<std::string_view> parts) const {
        return std::any_of(lines.begin(), lines.end(), [&](const std::string& line) {
            return std::all_of(parts.begin(), parts.end(), [&](std::string_view part) { return line.find(part) != std::string::npos; });
        });
    }
    void show(const std::string& what) const {
        std::cout << what << ": " << guard->summary() << std::endl;
        for (const auto& line : lines) std::cout << "  " << line << std::endl;
    }
    template <class T> std::string offset(const T& field) const {
        return "Engine +" + std::to_string(reinterpret_cast<const char*>(&field) - reinterpret_cast<const char*>(engine)) + " of ";
    }
};

// The draw lists as the host keeps them; drop() gives their memory back.
struct Picture {
    std::vector<DrawItem> items;
    ShadowFrame shadow;
    FrameCamera camera;
    Vec4f clear{};
    void draw(Engine& engine) { engine.render(items, camera, clear, &shadow); }
    void drop() {
        std::vector<DrawItem>().swap(items);
        std::vector<DrawItem>().swap(shadow.casters);
        std::vector<DrawItem>().swap(shadow.receivers);
    }
};

void nothing_planted() {
    Rig rig("all,roots:1");
    Engine& engine = *rig.engine;
    Picture picture;
    rig.guard->set_drop([&picture] { picture.drop(); });
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 3;
    engine.set_online(rules);
    engine.set_split_identity(1);
    engine.set_view_slot(1);
    std::array<PadSample, 4> pads{};
    pads[0].connected = pads[1].connected = true;
    for (int tick = 0; tick < 8; ++tick) {
        pads[0].buttons = tick % 2 ? dw4::pad_button::a : 0u;
        engine.step(pads);
        picture.draw(engine);
        rig.commit();
        (void)engine.net_fingerprint();
        rig.guard->set_confirmed(false);
        for (int k = 0; k < 3; ++k) {
            engine.step(pads);
            engine.traverse_scene();
        }
        picture.drop();
        rig.restore();
    }
    const auto& counts = rig.counts();
    check(counts.findings() == 0 && rig.lines.empty(), "nothing planted: no finding");
    if (counts.findings()) rig.show("nothing planted");
    check(counts.entries >= 60 && counts.commits == 9 && counts.restores == 8 && counts.scans == 10, "nothing planted: what was looked at (" + rig.guard->summary() + ")");
}

void host_writes() {
    Rig rig("writes");
    Engine& engine = *rig.engine;
    // A field of the engine, on a page no entry of this epoch has written.
    engine.title_game_start = true;
    engine.set_split_identity(1);
    check(rig.counts().host_writes == 1 && rig.said({"host write", rig.offset(engine.title_game_start), "was 00, is 01", "before entry", "set_split_identity"}),
          "host write: a field of the engine by its offset and values, before the next entry");
    engine.set_split_identity(2);
    check(rig.counts().host_writes == 1, "host write: told once");
    // The same page after an entry wrote it.
    engine.callshop_refused = 7;
    rig.commit();
    check(rig.counts().host_writes == 2 && rig.said({rig.offset(engine.callshop_refused), "was 00, is 07", "after entry", "set_split_identity", "before the commit"}),
          "host write: the values on a page the epoch had written before");
    // A manager's block.
    auto* system = engine.get<GameSystem>();
    check(system != nullptr, "the engine has its managers");
    if (system) {
        system->direct_start = !system->direct_start;
        rig.restore();
        check(rig.counts().host_writes == 3 && rig.said({"of a block of ", "before the restore"}), "host write: in a manager's block, before a restore");
    }
    // Through the door it is none.
    {
        DW4_ENGINE_WRITE(engine);
        engine.callshop_refused = 8;
    }
    rig.commit();
    check(rig.counts().host_writes == 3, "host write: none inside an entry");
    // Undone: the copies follow the restore.
    engine.set_split_identity(3);
    rig.restore();
    engine.set_split_identity(3);
    rig.commit();
    check(rig.counts().host_writes == 3, "host write: a restore is none");
    if (rig.counts().host_writes != 3) rig.show("host writes");
}

// Windows can report the first read of a demand-zero page as a write.
// Touch the same zero with a volatile store too, so the watch reports the
// page even on a system where the read alone does not set the bit.
void unused_pages() {
    {
        Rig rig("writes,shadow");
        auto& arena = *rig.arena;
        const auto page = arena.page_size(), before = arena.shadow_pages();
        auto* const tail = arena.base() + arena.size() - 64 * page;
        auto* const probe = static_cast<volatile std::byte*>(tail);
        for (std::size_t i = 0; i < 64; ++i) {
            const auto value = probe[i * page];
            if (i % 2 == 0) probe[i * page] = value;
        }
        rig.commit();
        check(rig.counts().findings() == 0 && arena.shadow_pages() == before, "first reads of unused zero pages leave the shadow small");
        probe[0] = std::byte{0};
        rig.commit();
        check(rig.counts().host_writes == 1 && rig.said({"host write", "no byte changed"}), "a second touch counts even at the same value");
    }
    {
        Rig rig("writes");
        auto& arena = *rig.arena;
        const auto page = arena.page_size();
        auto* const end = arena.base() + arena.size();
        // One changed byte, at the end of a new page in the same batch
        // as a distant unchanged page. Then a write back to all zeros.
        *static_cast<volatile std::byte*>(end - 2 * page) = std::byte{0};
        end[-1] = std::byte{0x52};
        rig.commit();
        check(rig.counts().host_writes == 1 && rig.said({"host write", "was 00, is 52"}), "the first real change beyond the heap counts");
        end[-1] = std::byte{0};
        rig.restore();
        check(rig.counts().host_writes == 2 && end[-1] == std::byte{0x52}, "a page cleared back to zero restores the committed byte");
    }
    {
        auto arena = StateArena::create(std::size_t(16) << 20);
        for (int round = 0; round < 2; ++round) {
            arena->commit();
            auto* const probe = static_cast<volatile std::byte*>(arena->base());
            const auto page = arena->page_size();
            probe[arena->size() - 1] = std::byte{0};
            check(arena->collect() == 0 && arena->last_collected().empty() && arena->dirty_pages() == 0, "reset renews the unused tail");
            probe[8 * page] = std::byte{0};
            check(arena->collect() == 1, "an unchanged write in the comparison margin counts");
            arena->commit();
            // The allocator touches only the header. Its entire block must
            // be protected even if no page near its end was written before.
            void* block = arena->heap()->allocate(4 * 1024 * 1024, 16);
            arena->commit();
            probe[3 * 1024 * 1024] = std::byte{0};
            check(arena->collect() == 1, "an unchanged first write to an allocated page counts");
            arena->heap()->deallocate(block);
            arena->commit();
            // Restore takes the larger block and the heap's peak back.
            (void)arena->heap()->allocate(8 * 1024 * 1024, 16);
            arena->restore();
            probe[7 * 1024 * 1024] = std::byte{0};
            check(arena->collect() == 1, "a page in a rolled-back allocation is still protected");
            arena->reset();
        }
    }
}

void few_lines() {
    Rig rig("writes");
    for (int i = 0; i < 25; ++i) {
        rig.engine->callshop_refused = i + 1;
        rig.commit();
    }
    const auto printed = std::count_if(rig.lines.begin(), rig.lines.end(), [](const std::string& line) { return line.find("host write into page") != std::string::npos; });
    check(rig.counts().host_writes == 25 && printed == ArenaGuard::kReports, "at most kReports lines of a kind, the count goes on");
    check(rig.guard->summary().find("findings 25") != std::string::npos, "the summary: " + rig.guard->summary());
}

void foreign_frees() {
    Rig rig("frees");
    auto* foreign = new std::vector<int>(100, 1);
    auto* meant = new std::vector<int, dw4::HostAlloc<int>>(100, 1);
    {
        DW4_ENGINE_WRITE(*rig.engine);
        meant->clear();
        meant->shrink_to_fit();
    }
    check(rig.counts().foreign_frees == 0, "foreign free: the host allocator's own is none");
    {
        DW4_ENGINE_WRITE(*rig.engine);
        foreign->clear();
        foreign->shrink_to_fit();
    }
    check(rig.counts().foreign_frees == 1 && rig.said({"1 host block freed inside entry", "foreign_frees"}), "foreign free: found, with its entry");
    delete foreign;
    delete meant;
    rig.commit();
    check(rig.counts().foreign_frees == 1, "foreign free: none outside an entry");
}

// (A pointer that is never freed: a static vector's destructor would run at
// exit, after the arena is gone.)
int planted_static(int n) {
    static const std::vector<int>* const planted = new std::vector<int>(std::size_t(n), 5);
    return (*planted)[0];
}
void planted_host_static() {
    static std::map<int, int, std::less<int>, dw4::HostAlloc<std::pair<const int, int>>> planted;
    planted[int(planted.size())] = 1;
}

void statics() {
    Rig rig("statics");
    {
        DW4_ENGINE_WRITE(*rig.engine);
        planted_host_static();
    }
    check(rig.counts().statics == 0, "static: one on the host heap is none");
    if (rig.counts().statics) rig.show("statics");
    int value = 0;
    {
        DW4_ENGINE_WRITE(*rig.engine);
        value = planted_static(50);
    }
    check(value == 5 && rig.counts().statics == 1 && rig.said({"built inside entry", "statics"}), "static: one that keeps arena memory is found");
    if (rig.counts().statics != 1) rig.show("statics");
    {
        DW4_ENGINE_WRITE(*rig.engine);
        value = planted_static(50);
    }
    check(rig.counts().statics == 1, "static: told once");
}

void* volatile g_known = nullptr;
void* volatile g_kept = nullptr;
void* volatile g_dropped = nullptr;

void roots() {
    Rig rig("roots:1", [](Engine& engine) { g_known = engine.get<GameSystem>(); });
    int drops = 0;
    rig.guard->set_drop([&drops] {
        ++drops;
        g_dropped = nullptr;
    });
    rig.commit();
    check(rig.counts().roots == 0 && drops == 1, "root: what the start left is known, the host drops before a scan");
    if (rig.counts().roots) rig.show("roots");
    g_dropped = rig.engine->get<SoundManager>();
    g_kept = rig.engine; // (the object keeps its place)
    rig.commit();
    check(rig.counts().roots == 0, "root: neither a dropped pointer nor one to the engine itself is a finding");
    g_kept = rig.engine->get<SoundManager>();
    auto** held = new void*(rig.engine->get<ModelCtrlManager>());
    rig.commit();
    check(rig.counts().roots == 2 && rig.said({"static data"}) && rig.said({"host heap block of "}), "root: a static's and a host block's pointer are found");
    check(rig.said({"the block was made by:"}) && rig.said({"(main+"}), "root: the report names who made the host block");
    if (rig.counts().roots != 2) rig.show("roots");
    rig.commit();
    check(rig.counts().roots == 2, "root: told once");
    delete held;
    g_known = g_kept = nullptr;
}

// A host object with unwritten bytes, made where an engine's call has just run:
// it takes what lies about 4 KB below its maker.
struct Unwritten {
    void* at[64];
};
__declspec(noinline) void leave_on_the_stack(void* pointer) {
    void* volatile many[1024];
    for (auto& one : many) one = pointer;
}
__declspec(noinline) std::unique_ptr<Unwritten> copy_of_the_stack() {
    void* volatile junk[512]; // (never written: what lay there before)
    auto copy = std::make_unique<Unwritten>();
    for (std::size_t i = 0; i < std::size(copy->at); ++i) copy->at[i] = junk[i];
    return copy;
}
// How many of the copy's words are the engine's pointer.
std::size_t taken(Rig& rig) {
    void* const pointer = rig.engine->get<SoundManager>();
    {
        DW4_ENGINE_WRITE(*rig.engine);
        leave_on_the_stack(pointer);
    }
    const auto copy = copy_of_the_stack();
    const std::uint64_t before = rig.counts().roots;
    rig.commit();
    if (rig.counts().roots != before) rig.show("dead stack");
    return std::size_t(std::count(std::begin(copy->at), std::end(copy->at), pointer));
}

void dead_stack() {
    {
        Rig rig("frees"); // (a detector that leaves the stack alone: is there anything to take?)
        const std::size_t words = taken(rig);
        if (!words) std::cerr << "rollback guard: this compiler leaves nothing on the stack, the dead stack is not proven\n";
    }
    Rig rig("roots:1");
    rig.commit();
    const std::size_t words = taken(rig);
    check(words == 0 && rig.counts().roots == 0, "root: what a finished call left on the stack reaches no host object after an entry");
}

void shadow() {
    Rig rig("shadow");
    const std::size_t page = rig.arena->page_size();
    std::byte* const at = rig.arena->base() + (std::size_t(rig.arena->heap()->stats().top_bytes) / page + 8) * page;
    at[5] = std::byte{0x77};
    ResetWriteWatch(at, page); // (the tracking has not seen it)
    rig.commit();
    check(rig.counts().shadow_pages == 1 && rig.said({"1 page differs from the shadow after commit"}), "shadow: a write the tracking missed is found after a commit");
    rig.restore();
    check(rig.counts().shadow_pages == 2, "shadow: and after a restore");
    at[5] = std::byte{0};
    rig.commit();
    check(rig.counts().shadow_pages == 2, "shadow: nothing once it is gone");
    if (rig.counts().shadow_pages != 2) rig.show("shadow");
}

void poison() {
    Rig rig("poison");
    check(rig.counts().heap_faults == 0, "poison: the blocks freed before the mode began are no fault");
    if (rig.counts().heap_faults) rig.show("poison");
    volatile unsigned char* stale = nullptr;
    {
        DW4_ENGINE_WRITE(*rig.engine);
        auto* block = new unsigned char[100];
        block[0] = 1;
        stale = block;
        delete[] block;
    }
    rig.commit();
    check(rig.counts().heap_faults == 0, "poison: a freed block is no fault");
    stale[40] = 1;
    rig.commit();
    check(rig.counts().heap_faults == 1 && rig.said({"write into a freed block"}), "poison: a write into a freed block is found");
    stale[40] = 0xDD;
    rig.commit();
    check(rig.counts().heap_faults == 1, "poison: nothing once it is gone");
}

void unconfirmed() {
    Rig rig("confirmed");
    rig.engine->set_split_identity(1);
    check(rig.counts().unconfirmed == 0, "confirmed: a write at a confirmed state");
    rig.guard->set_confirmed(false);
    std::array<PadSample, 4> pads{};
    rig.engine->step(pads);
    check(rig.counts().unconfirmed == 0, "confirmed: a predicted step is none");
    rig.engine->set_split_identity(2);
    check(rig.counts().unconfirmed == 1 && rig.said({"predicted state", "set_split_identity"}), "confirmed: a write at a predicted state is found");
    rig.restore();
    rig.engine->set_split_identity(2);
    check(rig.counts().unconfirmed == 1, "confirmed: after the restore the state is confirmed again");
}

// An entry as Engine::render opens it, with a write in it.
void draw_and_write(Engine& engine, int value) {
    const dw4::rollback::EntryScope entry(engine.home_heap(), __func__, dw4::rollback::EntryKind::picture);
    engine.callshop_refused = value;
}

void picture_writes() {
    for (const char* modes : {"pictures", "pictures,writes"}) {
        const std::string at = std::string("picture (") + modes + "): ";
        Rig rig(modes);
        Engine& engine = *rig.engine;
        // What a step writes, its traversal included, is none, and neither is
        // what the host wrote before the picture.
        std::array<PadSample, 4> pads{};
        engine.step(pads);
        engine.traverse_scene();
        engine.callshop_refused = 1;
        const std::uint64_t host = rig.guard->modes().writes ? 1 : 0;
        Picture picture;
        for (int i = 0; i < 3; ++i) picture.draw(engine);
        check(rig.counts().picture_pages == 0 && rig.counts().findings() == host, at + "none in a picture that only draws");
        // (A step without a traversal: render() catches up first, in an entry of its own.)
        engine.step(pads);
        picture.draw(engine);
        check(rig.counts().picture_pages == 0, at + "the traversal it catches up with is the step's");
        if (rig.counts().picture_pages) rig.show("pictures");
        draw_and_write(engine, 7);
        check(rig.counts().picture_pages == 1 && rig.said({"a picture wrote page", rig.offset(engine.callshop_refused), "was 01, is 07", "draw_and_write"}),
              at + "a write is found, by its offset and values");
        // Equal bytes cost a restore the same.
        draw_and_write(engine, 7);
        check(rig.counts().picture_pages == 2 && rig.said({"a picture wrote page", "no byte changed"}), at + "equal bytes count");
        rig.commit();
        draw_and_write(engine, 8);
        rig.restore();
        picture.draw(engine);
        check(rig.counts().picture_pages == 3 && rig.counts().findings() == 3 + host, at + "a restore is none");
        if (rig.counts().picture_pages != 3) rig.show("pictures");
        picture.drop();
    }
}

void hooks_leave() {
    Rig rig("all");
    rig.engine->set_split_identity(1);
    const auto entries = rig.counts().entries;
    check(entries == 1, "the hooks count the entries");
    rig.guard->stopping();
    rig.engine->set_split_identity(2);
    rig.engine->callshop_refused = 1;
    rig.engine->set_split_identity(3);
    check(rig.counts().entries == entries && rig.counts().findings() == 0, "no hook is left after the engine's end");
}

// ---------------------------------------------------------------- the engine's home

HomeOptions home_options(std::string_view modes, std::size_t mb) {
    HomeOptions options;
    options.enabled = true;
    options.arena_bytes = mb << 20;
    options.guard = GuardModes::parse(modes);
    return options;
}

void home_drives_the_guard() {
    std::vector<std::string> lines;
    EngineHome home(home_options("writes,shadow,poison,confirmed", 64));
    check(home.enabled() && home.guard(), "home: an arena with a guard");
    if (!home.guard()) return;
    home.guard()->set_sink([&lines](std::string_view line) { lines.emplace_back(line); });
    Engine& engine = home.replace(dw4::MountedResources{}, EnginePlace::session);
    std::array<PadSample, 4> pads{};
    engine.set_split_identity(1);
    engine.step(pads);
    home.commit();
    home.predict();
    engine.step(pads);
    home.restore();
    const auto& counts = home.guard()->counts();
    check(counts.findings() == 0 && counts.commits == 1 && counts.restores == 1 && counts.entries >= 3, "home: commits, restores and entries reach the guard (" + home.guard()->summary() + ")");
    for (const auto& line : lines) std::cout << "  " << line << std::endl;
    engine.callshop_refused = 3;
    home.commit();
    check(counts.host_writes == 1 && std::any_of(lines.begin(), lines.end(), [](const std::string& line) { return line.find("Engine +") != std::string::npos; }),
          "home: a plain write is found and named");
    home.predict();
    engine.set_split_identity(2);
    check(counts.unconfirmed == 1, "home: a write after predict() is found");
    home.restore();
    check(home.summary().find("findings 2") != std::string::npos, "home: its summary holds the guard's: " + home.summary());
    // An offline engine is none of the guard's business.
    const auto entries = counts.entries;
    Engine& offline = home.replace(dw4::MountedResources{}, EnginePlace::offline);
    offline.callshop_refused = 5;
    offline.set_split_identity(1);
    check(counts.entries == entries && counts.findings() == 2, "home: an offline engine has no entries");
}

void torture_waits() {
    _putenv_s("DW4_ROLLBACK_TORTURE", "7:1");
    EngineHome none;
    check(!RollbackTorture::from_environment(none), "torture: none without an arena");
    EngineHome home(home_options("", 64));
    check(RollbackTorture::from_environment(home) != nullptr, "torture: from the environment");
    _putenv_s("DW4_ROLLBACK_TORTURE", "seven");
    check(!RollbackTorture::from_environment(home), "torture: none with a setting that is not valid");
    _putenv_s("DW4_ROLLBACK_TORTURE", "");
    check(!RollbackTorture::from_environment(home), "torture: none when unset");

    RollbackTorture torture(TortureOptions{7, 1, 8});
    check(torture.after_step(home), "torture: nothing without an engine");
    std::array<PadSample, 4> pads{};
    Engine* engine = &home.replace(dw4::MountedResources{}, EnginePlace::offline);
    engine->step(pads);
    check(torture.after_step(home) && torture.counts().skipped == 0, "torture: nothing with an offline engine");
    engine = &home.replace(dw4::MountedResources{}, EnginePlace::session);
    engine->step(pads);
    check(torture.after_step(home) && torture.counts().skipped == 0, "torture: nothing while the engine is not online");
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 1;
    engine->set_online(rules);
    for (int tick = 0; tick < 5; ++tick) {
        engine->step(pads);
        home.commit();
        const auto frame = engine->frame();
        check(torture.after_step(home) && engine->frame() == frame && home.confirmed(), "torture: a tick that is not state-safe stays as it is");
    }
    const auto& counts = torture.counts();
    check(counts.trials == 0 && counts.steps == 0 && counts.skipped == 5 && counts.mismatches == 0, "torture: only counted (" + torture.summary() + ")");
    engine->set_online(OnlineRules{});
}

// ---------------------------------------------------------------- with the game data

// What the detectors may report in the visit below: a part of the line, with the
// reason beside it. Whatever is not here fails.
const std::vector<std::string_view> kKnownFindings = {};

constexpr std::uint64_t kVisitTicks = 1200, kLoadLimit = 2400;

// (tests/tick_state_tests.cpp: a walk in eight directions with pauses, A, X and B now and then.)
PadSample pad_for(std::uint64_t frame, int slot) {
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

// (tests/tick_state_tests.cpp start(): a direct start into the stage, online, no server.)
void start(Engine& engine) {
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_rollback_guard_tests_cards");
    {
        DW4_ENGINE_WRITE(engine);
        if (auto* sound = engine.get<SoundManager>()) (void)sound->missing_cues(engine, {});
        auto* system = engine.get<GameSystem>();
        system->direct_start = true;
        const char* const species[] = {"p_agumon", "p_dorumon"};
        for (std::size_t s = 0; s < 2; ++s) {
            system->players[s].joined = true;
            system->players[s].digimon = species[s];
        }
    }
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 3;
    engine.set_online(rules);
    engine.set_split_identity(0);
    engine.request_stage("stag0101");
}

// The visit's net fingerprint after every tick, as the game's loop steps, draws
// and commits it: a town and after half of kVisitTicks a dungeon for the other half.
std::vector<std::uint64_t> visit(EngineHome& home, Picture& picture, const std::filesystem::path& data, EnginePlace place, RollbackTorture* torture) {
    std::vector<std::uint64_t> chain;
    Engine& engine = home.replace(data, place);
    start(engine);
    bool second = false;
    for (std::uint64_t limit = kLoadLimit; engine.frame() < limit;) {
        if (engine.load_end_frame() && !engine.pending_stage()) {
            limit = engine.frame() + kLoadLimit;
            if (engine.frame() >= engine.load_end_frame() + kVisitTicks / 2) {
                if (second) break;
                second = true;
                engine.request_stage("dng101b1");
            }
        }
        std::array<PadSample, 4> pads{};
        for (int s = 0; s < 4; ++s) pads[std::size_t(s)] = pad_for(engine.frame(), s);
        engine.step(pads);
        if (!engine.held()) {
            picture.items.clear();
            picture.draw(engine);
        }
        chain.push_back(engine.net_fingerprint());
        home.commit();
        if (torture && !torture->after_step(home)) break;
    }
    check(engine.load_end_frame() != 0 && engine.stage_name() == "dng101b1", "visit: the second stage stands");
    picture.drop();
    engine.set_online(OnlineRules{});
    home.clear();
    return chain;
}

void tortured_visit(const std::filesystem::path& data) {
    std::vector<std::string> lines;
    EngineHome home(home_options("all", 256));
    check(home.enabled() && home.guard(), "visit: an arena with a guard");
    if (!home.guard()) return;
    home.guard()->set_sink([&lines](std::string_view line) { lines.emplace_back(line); });
    Picture picture;
    home.on_drop([&picture] { picture.drop(); });
    // The arena first: the statics of the visit are built inside its entries, as in the game.
    RollbackTorture torture(TortureOptions{7, 2, 8});
    const auto tortured = visit(home, picture, data, EnginePlace::session, &torture);
    std::cout << "rollback guard: " << home.guard()->summary() << "\n" << torture.summary() << std::endl;
    std::size_t unknown = 0;
    for (const auto& line : lines) {
        const bool known = std::any_of(kKnownFindings.begin(), kKnownFindings.end(), [&](std::string_view part) { return line.find(part) != std::string::npos; });
        unknown += !known;
        std::cout << (known ? "  known: " : "  ") << line << std::endl;
    }
    check(unknown == 0 && (!kKnownFindings.empty() || home.guard()->counts().findings() == 0), "visit: no finding that is not on the list");
    const auto& counts = torture.counts();
    check(counts.mismatches == 0, "visit: every restore brought the state back");
    check(counts.trials >= 100 && counts.steps > counts.trials && counts.pictures > 0 && counts.over_loads >= 12, "visit: enough trials (" + torture.summary() + ")");

    const auto plain = visit(home, picture, data, EnginePlace::offline, nullptr);
    std::size_t same = 0;
    while (same < plain.size() && same < tortured.size() && plain[same] == tortured[same]) ++same;
    check(same == plain.size() && same == tortured.size() && same > kVisitTicks,
          "visit: every tick equals the one without torture on the CRT heap (" + std::to_string(same) + " of " + std::to_string(plain.size()) + ", tortured " +
              std::to_string(tortured.size()) + ")");
}

} // namespace

int main(int argc, char** argv) {
    try {
        guard_modes();
        torture_options();
        nothing_planted();
        host_writes();
        unused_pages();
        few_lines();
        foreign_frees();
        statics();
        roots();
        dead_stack();
        shadow();
        poison();
        unconfirmed();
        picture_writes();
        hooks_leave();
        home_drives_the_guard();
        torture_waits();
        std::filesystem::path data;
        if (argc > 1) data = argv[1];
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (!data.empty() && std::filesystem::exists(data)) tortured_visit(data);
        else std::cout << "rollback guard: no game data (DW4_TEST_DATA), the tortured visit is skipped" << std::endl;
    } catch (const std::exception& e) {
        std::cout << "FAIL " << e.what() << std::endl;
        return 1;
    }
    std::cout << "rollback guard tests: " << g_checks << " checks, " << g_failures << " failures" << std::endl;
    return g_failures ? 1 : 0;
}
