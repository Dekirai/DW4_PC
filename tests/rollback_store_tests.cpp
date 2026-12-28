// The host stores under a rollback session (docs/ROLLBACK_D2.md): an engine in the state arena whose documents lie
// outside it. A restore goes back over loads, unloads and whole stage changes, and only a commit lets a document go.
// Built with DW4_ROLLBACK on Windows only. Without game data: a session's end. With it (argument 1 or DW4_TEST_DATA;
// read only): an online session in stag0101 and the stages after it.
#include "engine_home.hpp"
#include "rollback_counts.hpp"

#include "arena_heap.hpp"
#include "state_arena.hpp"

#include "dw4/engine/document_store.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/tick_state.hpp"
#include "dw4/state_scope.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4;
using namespace dw4::engine;
using dw4::game::EngineHome;
using dw4::game::EnginePlace;
using dw4::game::HomeOptions;

int g_checks = 0, g_failures = 0;
void check(bool ok, const std::string& what) {
    ++g_checks;
    if (ok) return;
    ++g_failures;
    std::cout << "  FAIL " << what << std::endl;
}
void need(bool ok, const std::string& what) {
    check(ok, what);
    if (!ok) throw std::runtime_error("stopped after: " + what);
}
StoreCounts counts() { return document_store().counts(); }

HomeOptions options() {
    HomeOptions o;
    o.enabled = true;
    o.arena_bytes = std::size_t(128) << 20;
    o.guard = rollback::GuardModes::from_environment();
    return o;
}

PadSample pad_for(std::uint64_t frame, int slot, bool wrong) {
    PadSample p;
    p.connected = true;
    static const int dirs[8][2] = {{0, 60}, {42, 42}, {60, 0}, {42, -42}, {0, -60}, {-42, -42}, {-60, 0}, {-42, 42}};
    const auto& dir = dirs[(frame / std::uint64_t(150 + 40 * slot) + std::uint64_t(slot) + (wrong ? 3u : 0u)) % 8];
    p.left.x = float(dir[0]) / 74.0f;
    p.left.y = float(dir[1]) / 74.0f;
    if ((frame + std::uint64_t(slot) * 11) % 37 < 2 || wrong) p.buttons |= pad_button::a;
    return p;
}

void host_step(Engine& engine, bool wrong = false) {
    std::array<PadSample, 4> pads{};
    for (int s = 0; s < 4; ++s) pads[std::size_t(s)] = pad_for(engine.frame(), s, wrong);
    engine.step(pads);
    if (!engine.held()) engine.traverse_scene();
}

void start(Engine& engine) {
    DW4_ENGINE_WRITE(engine);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_rollback_store_tests_cards");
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

// Committed steps until the stage runs `after` steps.
void run_into(EngineHome& home, const std::string& stage, std::uint64_t after) {
    Engine& engine = home.engine();
    for (int i = 0; i < 6000; ++i) {
        if (engine.stage_name() == stage && !engine.pending_stage() && engine.load_end_frame() && engine.frame() >= engine.load_end_frame() + after) return;
        host_step(engine);
        (void)home.commit();
    }
    throw std::runtime_error("the stage does not run: " + stage);
}
bool ask_stage(Engine& engine, const char* stage) {
    engine.request_stage(stage);
    return engine.pending_stage().has_value();
}

// What the state names is in the store, and the store holds no more than that and `extra`.
bool whole(const Engine& engine, std::size_t extra = 0) {
    StoreRoots roots;
    engine.store_roots(roots);
    std::size_t in = 0;
    for (const auto* document : roots.documents) {
        const auto* source = document_source(document);
        if (!source || document_store().find(*source).get() != StoredDocument::of(document)) return false;
        ++in;
    }
    return counts().entries <= in + extra;
}

std::string package(int n) { return "_common/w_common0" + std::to_string(n) + ".igb"; }
// Loads the first (or a later) weapon package the stage has not got; its document.
DocumentRef load_new(Engine& engine, int skip = 0) {
    const std::size_t files = engine.loaded_files().size();
    for (int n = 1; n < 10; ++n) {
        const bool there = std::ranges::any_of(engine.loaded_files(), [&](const LoadedFile& f) { return f.logical_path == package(n); });
        if (there || !engine.resources().catalog().find(package(n)) || skip-- > 0) continue;
        (void)engine.load_common_now(package(n));
        break;
    }
    return engine.loaded_files().size() > files ? engine.loaded_files().back().document : DocumentRef();
}

// ---------------------------------------------------------------- without data
void session_end() {
    const std::size_t before = counts().entries;
    {
        EngineHome home(options());
        need(home.enabled(), "session end: the arena is made");
        for (int i = 0; i < 70; ++i) { // (more engines than there are clients at a time)
            Engine& engine = home.replace(MountedResources{}, EnginePlace::session);
            check(engine.home_heap() != nullptr, "session end: in the arena");
            (void)home.commit();
        }
    }
    check(counts().entries == before, "session end: nothing is left");
    StoreMembership next;
    check(next.client() < 2, "session end: every engine gave its number back");
}

// ---------------------------------------------------------------- with data
void session(const std::filesystem::path& data) {
    EngineHome home(options());
    need(home.enabled(), "session: the arena is made");
    int drops = 0;
    home.on_drop([&drops] { ++drops; });
    Engine& engine = home.replace(data, EnginePlace::session);
    start(engine);
    (void)home.commit();
    run_into(home, "stag0101", 120);
    // (The load's own wrong guesses and the last ones: 32 commits later only what the stage names is left.)
    for (int i = 0; i < 40; ++i) {
        host_step(engine);
        (void)home.commit();
    }
    need(whole(engine), "session: the store holds what the stage names, no more");
    const auto* const heap = home.arena()->heap();
    for (const auto& file : engine.loaded_files())
        check(!heap->owns(file.document.get()) && !heap->owns(file.document->objects.data()), "session: " + file.logical_path + " lies outside the arena");

    // ---- a load of a wrong prediction. Faults: the document goes with the restore or before the load comes again (it is
    // read a second time), it never goes, another package gets its place while the state still names it.
    const std::uint64_t confirmed = engine.net_fingerprint();
    const std::size_t files = engine.loaded_files().size();
    (void)home.commit();
    const auto first = counts();
    home.predict();
    const DocumentRef a = load_new(engine);
    need(bool(a), "load undone: a package loads");
    const auto serial = a->serial();
    const SourceKey key = *document_source(a.get());
    for (int i = 0; i < 5; ++i) host_step(engine);
    (void)home.restore();
    check(engine.loaded_files().size() == files && engine.net_fingerprint() == confirmed, "load undone: the restore takes it back");
    check(document_store().find(key).get() == StoredDocument::of(a.get()) && a->serial() == serial, "load undone: the document is still there");
    home.predict();
    const DocumentRef other = load_new(engine, 1);
    check(other && other != a && other->serial() != serial, "load undone: another package is another document");
    (void)home.restore();
    home.predict();
    check(load_new(engine) == a && counts().made == first.made + 2, "load undone: loaded again it is found, nothing is read twice");
    (void)home.restore();
    int commits = 0;
    drops = 0;
    for (; commits < 31; ++commits) (void)home.commit();
    check(document_store().find(key) && drops == 0, "load undone: 31 commits later it is still there");
    for (; commits < 34; ++commits) (void)home.commit();
    check(!document_store().find(key) && drops > 0 && whole(engine), "load undone: after 32 it is gone, and the host let go before it");

    // ---- a confirmed load stays.
    const DocumentRef kept = load_new(engine);
    need(bool(kept), "load confirmed: a package loads");
    for (int i = 0; i < 40; ++i) (void)home.commit();
    check(document_store().find(*document_source(kept.get())).get() == StoredDocument::of(kept.get()) && whole(engine), "load confirmed: it stays");

    // ---- a predicted stage change that is undone. Fault: the outgoing stage's documents go at a predicted state.
    for (int i = 0; i < 30 && !engine.state_safe(); ++i) host_step(engine);
    (void)home.commit();
    std::vector<std::uint64_t> straight;
    home.predict();
    for (int i = 0; i < 600; ++i) {
        host_step(engine);
        if (i % 50 == 49) straight.push_back(engine.net_fingerprint());
    }
    (void)home.restore();
    std::vector<std::uint64_t> before;
    for (const auto& file : engine.loaded_files()) before.push_back(file.document->serial());
    home.predict();
    need(ask_stage(engine, "stag0102"), "unload undone: a stage change is asked for");
    int steps = 0;
    for (; steps < 3000 && engine.stage_name() != "stag0102"; ++steps) host_step(engine);
    for (int i = 0; i < 30; ++i) host_step(engine);
    check(engine.stage_name() == "stag0102" && !engine.loaded_files().empty(), "unload undone: the next stage loads");
    (void)home.restore();
    std::vector<std::uint64_t> after;
    for (const auto& file : engine.loaded_files()) after.push_back(file.document->serial());
    check(engine.stage_name() == "stag0101" && before == after && whole(engine, 64), "unload undone: the stage's own documents are all there");
    std::vector<std::uint64_t> again;
    home.predict();
    for (int i = 0; i < 600; ++i) {
        host_step(engine);
        if (i % 50 == 49) again.push_back(engine.net_fingerprint());
    }
    (void)home.restore();
    check(straight == again, "unload undone: the stage goes on as if nothing had been");

    // ---- the confirmed change, into a stage that shares a package.
    std::map<std::string, std::uint64_t> shared;
    for (const auto& file : engine.loaded_files()) shared[file.logical_path] = file.document->serial();
    need(ask_stage(engine, "stag0102"), "change: a stage change is asked for");
    run_into(home, "stag0102", 60);
    int same = 0;
    for (const auto& file : engine.loaded_files())
        if (const auto found = shared.find(file.logical_path); found != shared.end()) ++same;
    std::cout << "  (" << same << " files of stag0102 are files of stag0101 too)" << std::endl;
    for (int i = 0; i < 40; ++i) (void)home.commit();
    check(whole(engine), "change: the old stage's documents are gone, the new one's are there");

    std::cout << "  " << home.summary() << std::endl;

    // ---- the end.
    (void)home.replace(MountedResources{}, EnginePlace::offline);
    check(counts().entries == 0, "end: the session's documents go with it");
}

// A load that fails inside an entry, and a mod's file that changes between two predictions. Faults: the error's text is
// freed on the other heap (the guard's `frees`), something is kept of the failure, the old bytes come back.
void broken_files(const std::filesystem::path& data) {
    const auto root = std::filesystem::temp_directory_path() / "dw4_rollback_store_tests_mod";
    std::filesystem::remove_all(root);
    const auto write = [&root](const std::vector<std::uint8_t>& bytes) {
        std::filesystem::create_directories((root / package(7)).parent_path());
        std::ofstream(root / package(7), std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    };
    {
        auto o = options();
        o.guard.frees = true;
        EngineHome home(o);
        need(home.enabled() && home.guard(), "broken file: the arena and its guard are made");
        Engine& engine = home.replace(data, EnginePlace::session);
        const auto one = engine.resources().read(package(5)), two = engine.resources().read(package(3));
        need(one != two, "broken file: two files to work with");
        engine.set_resource_overrides({root});
        (void)home.commit();
        const auto before = counts();

        write({'n', 'o', ' ', 'i', 'g', 'b'});
        home.predict();
        for (int i = 0; i < 3; ++i) check(!engine.load_common_now(package(7)), "broken file: it does not load");
        check(!engine.load_common_now("_common/no_such_file.igb"), "broken file: neither does one that is not there");
        check(engine.loaded_files().empty() && counts().made == before.made && counts().entries == before.entries, "broken file: nothing is kept of it");
        (void)home.restore();

        write(one);
        home.predict();
        check(engine.load_common_now(package(7)) && engine.loaded_files().size() == 1, "mod file: it loads");
        const DocumentRef a = engine.loaded_files().back().document;
        (void)home.restore();
        write(two);
        home.predict();
        check(engine.load_common_now(package(7)) && engine.loaded_files().size() == 1, "mod file: it loads again");
        const DocumentRef b = engine.loaded_files().back().document;
        check(b != a && std::ranges::equal(b->bytes(), two) && std::ranges::equal(a->bytes(), one), "mod file: changed between two predictions, it is read again");
        (void)home.restore();
        for (int i = 0; i < 34; ++i) (void)home.commit();
        check(counts().entries == before.entries, "mod file: both are gone after 32 commits");
        check(home.guard()->counts().foreign_frees == 0, "broken file: no text crosses the heaps");
    }
    std::filesystem::remove_all(root);
}

// The whole way twice: once straight, once with a wrong prediction before every confirmed step group, which runs into
// the loads and over them. Returns the fingerprints at the confirmed frames.
struct Way {
    std::map<std::uint64_t, std::uint64_t> prints; // by frame
    std::vector<std::vector<std::uint8_t>> states; // the canonical tick state before every change, empty where it is unsafe
    int trials = 0, over_loads = 0, over_changes = 0;
    std::uint64_t made = 0;
};
Way way(const std::filesystem::path& data, int depth) {
    EngineHome home(options());
    need(home.enabled(), "way: the arena is made");
    Engine& engine = home.replace(data, EnginePlace::session);
    start(engine);
    (void)home.commit();
    Way out;
    const auto made = counts().made;
    // (dng309b1 has water, whose mesh is state; the first ones come again.)
    const char* const stages[] = {"stag0102", "stag0101", "dng101b1", "dng101b2", "stag0201", "stag0202", "dng204b1", "dng205b1", "stag0301", "stag0302",
                                  "dng307b2", "dng309b1", "dng309b4", "stag0401", "stag0404", "dng411b1", "dng412b4", "stagBS02", "stagML11", "stag0101", "dng101b1"};
    std::size_t next = 0;
    std::uint64_t wait = 0;
    for (int group = 0; group < 8000; ++group) {
        // (The game's scripts ask for a stage themselves; here a program does, at the same confirmed frames both times.)
        if (engine.load_end_frame() && !engine.pending_stage() && !engine.loading() && engine.frame() >= engine.load_end_frame() + 300 && engine.frame() > wait) {
            out.states.push_back(engine.state_safe() ? engine.save_tick_state(TickForm::canonical) : std::vector<std::uint8_t>{});
            if (next == std::size(stages)) break;
            engine.request_stage(stages[next++]);
            wait = engine.frame() + 30;
            (void)home.commit();
        }
        if (depth) {
            home.predict();
            const std::string stage = engine.stage_name();
            const std::size_t files = engine.loaded_files().size();
            for (int i = 0; i < depth; ++i) host_step(engine, true);
            ++out.trials;
            if (engine.stage_name() != stage) ++out.over_changes;
            else if (engine.loaded_files().size() != files) ++out.over_loads;
            (void)home.restore();
        }
        for (int i = 0; i < 4; ++i) {
            host_step(engine);
            (void)home.commit();
            out.prints[engine.frame()] = engine.net_fingerprint();
        }
    }
    check(next == std::size(stages) && engine.stage_name() == "dng101b1", "way: through all the stages");
    out.made = counts().made - made;
    for (int i = 0; i < 40; ++i) (void)home.commit();
    check(whole(engine), "way: the store holds what the last stage names");
    std::cout << "  " << home.summary() << std::endl;
    return out;
}
void ways(const std::filesystem::path& data) {
    const Way straight = way(data, 0);
    const Way torn = way(data, 12);
    std::cout << "  " << torn.trials << " wrong predictions, " << torn.over_loads << " over a load, " << torn.over_changes << " over a stage change; documents read: "
              << straight.made << " straight, " << torn.made << " with them" << std::endl;
    check(torn.trials > 100 && torn.over_loads > 0 && torn.over_changes > 0, "ways: the predictions run into loads and stage changes");
    check(straight.prints == torn.prints, "ways: the confirmed way is the same (" + std::to_string(straight.prints.size()) + " frames)");
    std::size_t compared = 0;
    for (std::size_t i = 0; i < std::min(straight.states.size(), torn.states.size()); ++i) {
        const auto &a = straight.states[i], &b = torn.states[i];
        if (a != b) check(false, "ways: the tick state before change " + std::to_string(i) + ": " + (a.empty() || b.empty() ? "only one is safe" : first_differing_section(a, b)));
        compared += !a.empty() && a == b;
    }
    check(straight.states.size() == torn.states.size() && compared + 3 >= straight.states.size(),
          "ways: and so is the tick state before every stage change (" + std::to_string(compared) + " of " + std::to_string(straight.states.size()) + ")");
    std::cout << "  " << compared << " tick states of " << straight.states.size() << " compared" << std::endl;
    // (Fewer: what a prediction read ahead of a stage change is still there when the change is confirmed.)
    check(torn.made <= straight.made, "ways: no document is read once more because of a prediction");
}

void part(const char* name, const std::function<void()>& run) {
    std::cout << name << std::endl;
    try {
        run();
    } catch (const std::exception& e) {
        ++g_failures;
        std::cout << "  FAIL " << name << ": " << e.what() << std::endl;
    }
}
} // namespace

int main(int argc, char** argv) {
    _putenv_s("DW4_STORE_CHECK", "1"); // (what is found is read again and compared)
    std::filesystem::path data = argc > 1 ? argv[1] : "";
    if (data.empty())
        if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
    part("a session's end", session_end);
    if (data.empty() || !std::filesystem::exists(data)) {
        std::cout << "(no game data: the sessions are skipped)" << std::endl;
    } else {
        part("a session's loads", [&] { session(data); });
        part("files that are broken or change", [&] { broken_files(data); });
        part("predictions over loads and stage changes", [&] { ways(data); });
    }
    std::cout << g_checks << " checks, " << g_failures << " failures" << std::endl;
    return g_failures ? 1 : 0;
}
