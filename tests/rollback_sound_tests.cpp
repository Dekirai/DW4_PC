// The sound under rollback (docs/ROLLBACK_D2.md): banks and stream files outside the arena, named by a state that goes
// back over their loads, over a stage's end and over the start of its music. Built with DW4_ROLLBACK on Windows only;
// needs the game data (argument 1 or DW4_TEST_DATA, read only).
#include "engine_home.hpp"

#include "arena_guard.hpp"
#include "arena_heap.hpp"
#include "state_arena.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/sound_store.hpp"
#include "dw4/state_scope.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
using dw4::game::EngineHome;
using dw4::game::EnginePlace;
using dw4::game::HomeOptions;

int g_checks = 0, g_failures = 0;
void check(bool ok, const std::string& what) {
    ++g_checks;
    if (ok) return;
    ++g_failures;
    std::cout << "FAIL " << what << std::endl;
}
void need(bool ok, const std::string& what) {
    check(ok, what);
    if (!ok) throw std::runtime_error("stopped after: " + what);
}

constexpr std::uint64_t kTicks = 1500;
constexpr std::uint64_t kSecond = 400, kThird = 800, kAgain = 1200; // the ticks of the stage changes

PadSample pad_for(std::uint64_t frame, int slot) {
    PadSample p;
    p.connected = true;
    static const int dirs[8][2] = {{0, 60}, {42, 42}, {60, 0}, {42, -42}, {0, -60}, {-42, -42}, {-60, 0}, {-42, 42}};
    const auto& dir = dirs[(frame / std::uint64_t(150 + 40 * slot) + std::uint64_t(slot)) % 8];
    p.left.x = float(dir[0]) / 74.0f;
    p.left.y = float(dir[1]) / 74.0f;
    if ((frame + std::uint64_t(slot) * 11) % 37 < 2) p.buttons |= dw4::pad_button::a;
    if ((frame + std::uint64_t(slot) * 7) % 211 < 2) p.buttons |= dw4::pad_button::x;
    return p;
}
void step(Engine& engine, bool wrong = false) {
    std::array<PadSample, 4> pads{};
    for (int s = 0; s < 2; ++s) pads[std::size_t(s)] = pad_for(engine.frame() + (wrong ? 83u : 0u), s);
    engine.step(pads);
    if (!engine.held()) engine.traverse_scene();
}
void begin(Engine& engine) {
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_rollback_sound_tests_cards");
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

struct Named {
    std::set<const dw4::sndf::BankData*> banks;
    std::set<const dw4::adx::File*> files;
    bool settled = true;
};
Named named(const Engine& engine) {
    StoreRoots roots;
    engine.get<SoundManager>()->store_roots(roots);
    return {{roots.banks.begin(), roots.banks.end()}, {roots.files.begin(), roots.files.end()}, roots.sound_settled};
}

std::uint64_t digest(const std::vector<std::int16_t>& samples) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (const auto x : samples) h = (h ^ std::uint16_t(x)) * 0x100000001b3ull;
    return h;
}

struct Heard {
    std::vector<std::uint64_t> prints, audio; // after every tick: the net fingerprint, the tick's sound
    std::uint64_t banks = 0, files = 0;       // made in the run
    std::uint64_t loud = 0;                   // ticks with sound
    std::uint64_t steps = 0;                  // predicted
    std::uint64_t outside = 0;                // ticks with a bank outside the list
    std::uint64_t twice = 0;                  // ticks that name two banks with the same bytes
};
bool two_equal(const Named& now) {
    for (auto p = now.banks.begin(); p != now.banks.end(); ++p)
        if (std::any_of(std::next(p), now.banks.end(), [&](const auto* q) { return std::ranges::equal((*p)->bank->bytes(), q->bank->bytes()); })) return true;
    return false;
}

// A town, a dungeon, the town again, and once more the town while a sound of its own bank rings on: that bank and the
// one the load brings are two. Each tick with up to `depth` predicted steps before it, every second time with other pads
// than the ones that come.
Heard play(EngineHome& home, const std::filesystem::path& data, int depth) {
    Heard heard;
    const auto banks = bank_store().counts().made, files = adx_store().counts().made;
    Engine& engine = home.replace(data, EnginePlace::session);
    begin(engine);
    (void)home.commit();
    std::vector<std::int16_t> out(2 * 801);
    for (std::uint64_t tick = 0; tick < kTicks; ++tick) {
        if (tick == kSecond) engine.request_stage("dng101b1");
        if (tick == kThird) engine.request_stage("stag0101");
        if (tick == kAgain - 4) {
            DW4_ENGINE_WRITE(engine);
            int type = 0;
            check(engine.get<SoundManager>()->play_model_sound(engine, "z01_lift01", type), "play: a sound to ring on"); // (1.7 s)
        }
        if (tick == kAgain) engine.request_stage("stag0101");
        if (depth) {
            (void)home.commit(); // (the request belongs to the confirmed state)
            home.predict();
            const int steps = 1 + int(tick * 7 % std::uint64_t(depth));
            for (int i = 0; i < steps; ++i) step(engine, tick % 2 != 0);
            heard.steps += std::uint64_t(steps);
            (void)home.restore();
        }
        step(engine);
        (void)home.commit();
        engine.get<SoundManager>()->render(out.data(), out.size() / 2);
        heard.prints.push_back(engine.net_fingerprint());
        heard.audio.push_back(digest(out));
        heard.loud += std::ranges::any_of(out, [](std::int16_t x) { return x != 0; });
        const Named now = named(engine);
        heard.outside += !now.settled;
        heard.twice += !now.settled && two_equal(now);
    }
    check(engine.stage_name() == "stag0101" && engine.load_end_frame() != 0, "play: the last stage stands");
    heard.banks = bank_store().counts().made - banks;
    heard.files = adx_store().counts().made - files;
    return heard;
}

std::size_t common(const std::vector<std::uint64_t>& a, const std::vector<std::uint64_t>& b) {
    std::size_t n = 0;
    while (n < a.size() && n < b.size() && a[n] == b[n]) ++n;
    return n;
}

void run(const std::filesystem::path& data) {
    HomeOptions options;
    options.enabled = true;
    options.guard = dw4::rollback::GuardModes::from_environment();
    if (!options.guard.any()) options.guard = dw4::rollback::GuardModes::parse("writes,frees,statics,shadow,poison,confirmed");
    EngineHome home(options);
    need(home.enabled(), "the arena is made");

    // Faults: a file or a bank goes with a restore or before its load comes again (it is made twice); one that a voice, a
    // track or the audio's copy still names is freed at the stage's end; what is undone is heard.
    const Heard straight = play(home, data, 0);
    const Heard rolled = play(home, data, 12);
    std::cout << "played " << kTicks << " ticks, " << rolled.steps << " predicted steps; banks made " << straight.banks << " / " << rolled.banks << ", files " << straight.files << " / "
              << rolled.files << "; " << straight.loud << " ticks with sound, " << straight.outside << " with a bank outside the list, " << straight.twice << " with two equal ones" << std::endl;
    check(straight.loud > kTicks / 2 && straight.files >= 2 && straight.banks >= 3, "play: music and banks of both stages");
    const std::size_t prints = common(straight.prints, rolled.prints), audio = common(straight.audio, rolled.audio);
    check(prints == kTicks, "restores: the same state after every tick (" + std::to_string(prints) + ")");
    check(audio == kTicks, "restores: the same sound in every tick (" + std::to_string(audio) + ")");
    check(rolled.banks == straight.banks && rolled.files == straight.files, "restores: nothing is made twice");
    check(straight.twice >= 10 && rolled.outside == straight.outside && rolled.twice == straight.twice, "restores: a bank that rings on over a load stays, beside the new one");

    // ---- a long time in one place. Faults: a count or a mark in the state, a store or an arena that grows.
    Engine& engine = home.engine();
    for (int i = 0; i < 40; ++i) {
        step(engine);
        (void)home.commit();
    }
    std::vector<std::int16_t> out(2 * 801);
    const auto* const heap = home.arena()->heap();
    const auto live = heap->stats().live_blocks;
    const auto banks = bank_store().counts(), files = adx_store().counts();
    const Named names = named(engine);
    check(banks.entries == names.banks.size() && files.entries == names.files.size(), "long: the stores hold what the state names");
    check(!names.files.empty(), "long: there is music");
    const std::uint64_t print = engine.net_fingerprint();
    std::size_t other = 0;
    for (int i = 0; i < 5000; ++i) {
        home.predict();
        step(engine, i % 2 != 0);
        (void)home.restore();
        if (i % 500 == 0) other += engine.net_fingerprint() != print;
    }
    check(other == 0 && heap->stats().live_blocks == live, "long: 5000 restores, the same state");
    check(bank_store().counts().made == banks.made && bank_store().counts().entries == banks.entries && adx_store().counts().made == files.made &&
              adx_store().counts().entries == files.entries,
          "long: and the same stores");
    engine.get<SoundManager>()->render(out.data(), out.size() / 2);
    (void)home.commit();
    if (auto* guard = home.guard()) check(guard->counts().findings() == 0, "the detectors: " + guard->summary());
    home.clear();
    check(bank_store().counts().entries == 0 && adx_store().counts().entries == 0, "end: the session's banks and files go with it");
}

} // namespace

int main(int argc, char** argv) {
    try {
        std::filesystem::path data;
        if (argc > 1) data = argv[1];
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (!data.empty() && std::filesystem::exists(data)) run(data);
        else std::cout << "rollback sound: no game data (DW4_TEST_DATA), nothing to do" << std::endl;
    } catch (const std::exception& e) {
        std::cout << "FAIL " << e.what() << std::endl;
        return 1;
    }
    std::cout << "rollback sound tests: " << g_checks << " checks, " << g_failures << " failures" << std::endl;
    return g_failures ? 1 : 0;
}
