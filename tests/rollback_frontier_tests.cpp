// Real four-member field, no transport, renderer, or card data. Drive Frontier
// against the arena, then run its exact sealed tape on an ordinary Engine.
// Usage: dw4_rollback_frontier_tests <DW4_TEST_DATA> [ticks] (20000 for the long run).
#include "confirmed_outputs.hpp"
#include "engine_home.hpp"
#include "online/frontier.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/effect_lane.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/state_scope.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#ifdef __ANDROID__
#include <fstream>
#include <sys/prctl.h>
#endif

namespace {
using dw4::engine::Engine;
using dw4::engine::GameSystem;
using dw4::engine::OnlineRules;
using dw4::engine::PortEvent;
using dw4::engine::SoundManager;
using namespace dw4::game::online;
using dw4::game::EngineHome;
using dw4::game::EnginePlace;
using dw4::game::StepOutputs;
using Clock = std::chrono::steady_clock;
using Pads = std::array<dw4::PadSample, 4>;
constexpr auto kStage = "stag0102";
constexpr std::uint8_t kAll = 0x0f;
constexpr std::uint32_t kSeed = 0xD0400050u;
constexpr int kDelay = 5;

double millis(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }

void require(bool ok, const char* text, std::uint32_t tick) {
    if (!ok) throw std::runtime_error(std::string(text) + " at tick " + std::to_string(tick));
}

// Quantized on purpose: the host executes dequantize_pad on both paths.
Pads unpack(const TickPads& wire) {
    Pads pads{};
    for (std::size_t s = 0; s < pads.size(); ++s) pads[s] = dequantize_pad(wire.pads[s], (wire.present & (1u << s)) != 0);
    return pads;
}

void advance(Engine& engine, const Pads& pads) {
    engine.step(pads);
    if (!engine.held()) engine.traverse_scene();
}

std::uint8_t ready_mask(const Engine& e) {
    std::uint8_t ready = 0;
    for (int s = 0; s < 4; ++s)
        if (e.join_spawn_ready(s)) ready |= std::uint8_t(1u << s);
    return ready;
}

// As in tick_state_tests and rollback_probe. Leave the initial load and
// entry scene on the confirmed side, with the same four idle pads.
void enter(EngineHome& home, const std::filesystem::path& data, EnginePlace place) {
    Engine& e = home.replace(data, place);
    require(home.in_arena() == (place == EnginePlace::session), "wrong engine placement", 0);
    e.set_card_root(std::filesystem::temp_directory_path() / "dw4_rollback_frontier_tests_cards");
    {
        DW4_ENGINE_WRITE(e);
        if (auto* sound = e.get<SoundManager>()) (void)sound->missing_cues(e, {});
        auto* sys = e.get<GameSystem>();
        sys->direct_start = true;
        constexpr const char* forms[] = {"p_agumon", "p_dorumon", "p_vmon", "p_girumon"};
        for (std::size_t s = 0; s < 4; ++s) {
            sys->players[s].joined = true;
            sys->players[s].digimon = forms[s];
        }
    }
    OnlineRules rules;
    rules.enabled = true;
    rules.present = kAll;
    e.set_online(rules);
    e.set_split_identity(0);
    e.request_stage(kStage);
    const auto idle = unpack({kAll, {}});
    for (int i = 0; i < 6000; ++i) {
        advance(e, idle);
        if (e.load_end_frame() && e.frame() >= e.load_end_frame() + 120 && e.stage_name() == kStage && e.state_safe() &&
            ready_mask(e) == kAll) {
            e.set_port_events(true);
            (void)home.commit();
            return;
        }
    }
    throw std::runtime_error("four players did not become ready in " + e.stage_name() + ", mask " +
                             std::to_string(unsigned(ready_mask(e))) + ", " + e.state_unsafe_reason());
}

// A few steps out and the same number back. The two halves of each
// excursion are opposite even under the random partner input. A D-pad
// edge with no other buttons makes a real weapon_switched port event,
// also for a starter with no other weapon. No menu, exit or save commands.
WirePad input(std::uint32_t tick, unsigned slot, std::uint32_t direction, unsigned stride) {
    WirePad p;
    const auto at = (tick + 3u * slot) % 80u;
    if (at == 20 || at == 21) p.buttons = std::uint16_t((tick / 80 + slot) % 2 ? dw4::pad_button::left : dw4::pad_button::right);
    if (at < 40 || at >= 40 + 2 * stride) return p;
    const int axis = at < 40 + stride ? 52 : -52;
    const int sign = (direction & 2) ? -1 : 1;
    if (direction & 1) p.lx = std::int8_t(axis * sign);
    else p.ly = std::int8_t(axis * sign);
    return p;
}

struct Result {
    TickPads sealed{kAll, {}};
    std::optional<TickPads> last_guess;
    std::optional<std::uint64_t> guessed_print;
    std::uint64_t frame{}, print{};
    std::uint8_t ready{};
    std::vector<PortEvent> events;
};

std::vector<Result> tape(std::uint32_t count, unsigned stride) {
    std::vector<Result> rows(count);
    std::mt19937 random(kSeed);
    std::array<std::uint32_t, 4> directions{};
    for (std::uint32_t t = 0; t < count; ++t) {
        for (unsigned s = 1; s < 4; ++s) {
            if (t % 80 == 0) directions[s] = std::uint32_t(random());
            auto& p = rows[t].sealed.pads[s];
            p = input(t, s, directions[s], stride);
            // Stick motion, even while standing. Some changes cross the
            // dead zone and some do not. The seal is independent of the guess.
            const auto phase = (t + 3u * s) % 80u;
            if (phase >= 40 + stride && phase < 40 + 2 * stride) {
                const auto& back = rows[t - stride].sealed.pads[s];
                p.lx = std::int8_t(-back.lx);
                p.ly = std::int8_t(-back.ly);
            } else {
                p.lx = std::int8_t(int(p.lx) + int(random() % 9) - 4);
                p.ly = std::int8_t(int(p.ly) + int(random() % 9) - 4);
            }
        }
    }
    return rows;
}

bool same_event(const PortEvent& a, const PortEvent& b) {
    return a.kind == b.kind && a.slot == b.slot && a.value == b.value && a.extra == b.extra && a.text == b.text && a.last == b.last;
}

// A guess cannot leak a host log, replace a checkpoint or run through a
// movie. Throw after dirtying the state, then resume on the real tape.
void boundaries(EngineHome& home) {
    auto& e = home.engine();
    const auto at = e.net_fingerprint();
    require(e.preview_hold() == Engine::PreviewHold::none, "field cannot run a guess", 0);
    const auto before = e.log_lines().size();
    home.predict();
    e.log("not on the real tape");
    e.note("not an unimplemented feature");
    require(before == e.log_lines().size(), "preview escaped to the real log", 0);
    e.hold_update(2);
    require(e.preview_hold() == Engine::PreviewHold::movie, "movie started inside a prediction", 0);
    bool refused = false;
    try {
        home.commit();
    } catch (const std::logic_error&) {
        refused = true;
    }
    require(refused, "a guess replaced the checkpoint", 0);
    home.restore();
    require(e.preview_hold() == Engine::PreviewHold::none && e.net_fingerprint() == at, "failed to restore movie hold", 0);
    // A real host request is a confirmed write. Discard it by restoring
    // the same checkpoint to keep this synthetic case off the tape.
    e.request_stage("stag0101");
    require(e.preview_hold() == Engine::PreviewHold::gate, "exit missed its gate", 0);
    home.restore();
    require(e.preview_hold() == Engine::PreviewHold::none && e.net_fingerprint() == at, "failed to restore gate", 0);
}

void mix(Engine& engine, dw4::engine::EffectLane* lane) {
    auto* sound = engine.get<SoundManager>();
    require(sound != nullptr, "no sound manager", 0);
    std::array<std::int16_t, 2 * 801> pcm{};
    sound->render(pcm.data(), engine.frame() % 5 == 0 ? 800 : 801, lane);
}

struct Evidence {
    std::uint64_t initial{};
    std::uint32_t ticks{}, corrections{}, different{}, restores{}, guesses{}, events{}, together{};
    std::array<std::uint32_t, 4> switches{};
    bool refused{};
};

// The simulated relay seals once per field. No local input loss:
// only the remote pads can be wrong. The horizon is fixed for this test
// (no machine-specific cost fallback), but we time the real arena work.
Evidence predict(EngineHome& home, std::vector<Result>& rows, unsigned stride) {
    auto& e = home.engine();
    const auto count = std::uint32_t(rows.size());
    Frontier f(true);
    for (int k = 0; k < 10; ++k) {
        f.cost().step(0.3);
        f.cost().commit(0.1);
    }
    f.cost().pass(0.25, 16.6, 0);
    f.begin({0, kDelay, 0, true, {kAll, {}}});
    Evidence proof;
    dw4::engine::EffectLane lane;
    proof.initial = e.net_fingerprint();
    std::uint32_t sealed = 0, sent = 0;
    const auto send = [&](const std::vector<OwnPad>& batch) {
        for (const auto& own : batch) {
            require(own.tick == sent, "gap in local INPUT", sent);
            if (sent < count) rows[sent].sealed.pads[0] = own.pad;
            ++sent;
        }
    };
    send(f.fill({}));
    for (std::uint32_t pass = 0; f.confirmed() < count; ++pass) {
        require(pass < count + 500, "clock stopped", f.confirmed());
        home.before_events();
        // In the first route hold back one burst every 600 fields, then deliver
        // all of it together. Exercise a restore from the deepest live picture.
        const bool gap = stride == 2 && pass % 600 >= 200 && pass % 600 < 220;
        while (!gap && sealed < count && sealed <= pass) {
            require(sealed < sent, "a seal arrived before our pad was sent", sealed);
            f.sealed_pad(sealed, rows[sealed].sealed.pads[0]);
            ++sealed;
        }
        const auto plan = f.pass({kFieldSeconds, sealed});
        send(f.sample(input(f.input_next(), 0, f.input_next() / 80, stride)));
        double work = 0;
        if (plan.confirm > 0) {
            if (f.guessing()) {
                require(!home.confirmed(), "home lost the prediction", f.confirmed());
                const auto at = Clock::now();
                (void)home.restore();
                work += millis(at);
                f.restored();
                ++proof.restores;
                const auto previous = f.confirmed() ? rows[f.confirmed() - 1].print : proof.initial;
                require(e.net_fingerprint() == previous, "restore missed its sealed state", f.confirmed());
            }
            for (int k = 0; k < plan.confirm; ++k) {
                const auto t = f.confirmed();
                require(home.confirmed() && proof.ticks == t && t < sealed, "confirmed lane out of order", t);
                auto& row = rows.at(t);
                const auto pads = unpack(row.sealed);
                const auto before = Clock::now();
                advance(e, pads);
                work += millis(before);
                require(e.online().present == kAll && e.stage_name() == kStage && !e.pending_stage(), "left the four-player field", t);
                row.ready = ready_mask(e);
                proof.together += row.ready == kAll;
                dw4::game::confirmed_outputs(home, e.frame(), t, double(pass) * kFieldSeconds, pads,
                    [&](StepOutputs&) {
                        const bool wrong = row.last_guess && row.last_guess.value() != row.sealed;
                        require(f.confirm(row.sealed, false) == wrong, "wrong correction accounting", t);
                        if (wrong) ++proof.corrections;
                    },
                    [&](StepOutputs& out) {
                        require(out.tick == t && proof.ticks == t && home.confirmed(), "published the wrong step", t);
                        ++proof.ticks;
                        row.frame = out.frame;
                        row.events = std::move(out.events);
                        proof.events += std::uint32_t(row.events.size());
                        for (const auto& event : row.events)
                            if (event.kind == PortEvent::Kind::weapon_switched && event.slot >= 0 && event.slot < 4)
                                ++proof.switches[std::size_t(event.slot)];
                    });
                lane.confirm(e, t);
                mix(e, &lane);
                row.print = e.net_fingerprint();
                if (row.guessed_print && *row.guessed_print != row.print) ++proof.different;
            }
            const auto before = Clock::now();
            (void)home.commit();
            work += millis(before);
        }
        while (f.shown() < count) {
            if (e.preview_hold() != Engine::PreviewHold::none) {
                (void)f.next_guess(Hold::loading);
                break;
            }
            const auto guess = f.next_guess(Hold::none);
            if (!guess) break;
            if (home.confirmed()) {
                lane.begin_preview(e);
                home.predict();
            }
            const auto t = guess->tick;
            require(t < sent && guess->pads.present == kAll, "a guessed step has no sent input", t);
            auto& row = rows.at(t);
            require(row.sealed.pads[0] == guess->pads.pads[0], "the guess changed our sent pad", t);
            row.last_guess = guess->pads;
            const auto pads = unpack(guess->pads);
            const auto before = Clock::now();
            advance(e, pads);
            lane.predict(e, t);
            work += millis(before);
            ++proof.guesses;
            if (t == f.confirmed()) row.guessed_print = e.net_fingerprint();
            if (!proof.refused) {
                // Exercise the guard once. It must throw before either
                // callback or before taking any predicted port events.
                bool called = false;
                try {
                    const auto probe = [&](const StepOutputs&) { called = true; };
                    dw4::game::confirmed_outputs(home, e.frame(), t, 0, pads, probe, probe);
                } catch (const std::logic_error&) {
                    proof.refused = true;
                }
                require(proof.refused && !called, "prediction escaped to an output callback", t);
            }
        }
        f.end_pass(work);
    }
    const auto window = f.take_window();
    std::cout << rollback_line(window) << '\n' << home.summary() << '\n';
    std::cout << "field " << kStage << ", " << proof.together << " ticks with all four ready, " << proof.different
              << " changed predicted states, " << proof.events << " port events, weapon inputs by slot";
    for (const auto n : proof.switches) std::cout << ' ' << n;
    std::cout << std::endl;
    if (stride == 2 && proof.together <= count / 2) {
        const auto* sys = e.get<GameSystem>();
        const auto* models = e.get<dw4::engine::ModelCtrlManager>();
        for (int s = 0; s < 4; ++s) {
            const auto* p = models ? models->player(s) : nullptr;
            std::cerr << "slot " << s << " hp " << (sys ? sys->players[std::size_t(s)].hp : -1)
                      << " ground " << (p && p->on_ground) << " control " << (p && p->control_enabled) << " scene " << e.own_scene_running(s)
                      << " ready " << e.join_spawn_ready(s) << " action " << (p ? p->seq_name : "absent") << '\n';
        }
    }
    if (stride == 2) require(window.depth_max == kMaxDepth, "did not use the full prediction reserve", count);
    require(home.confirmed() && proof.refused && proof.ticks == count && window.ticks == count, "missing confirmed output", count);
    require(window.corrected == proof.corrections && window.own == 0 && window.restores == proof.restores &&
                window.rerun == proof.guesses, "frontier metrics differ from observed work", count);
    require(proof.corrections > count / 2 && proof.restores > count / 2 && proof.different > 0,
            "no substantive remote misprediction", count);
    if (stride == 2) require(proof.together > count / 2, "players not under control for most of the run", count);
    else require(proof.together > 0 && proof.together < count, "route never changed the players' readiness", count);
    for (const auto n : proof.switches) require(n > 0, "a slot never handled a weapon input", count);
    if (const auto* guard = home.guard()) require(guard->counts().findings() == 0, "arena guard findings", count);
    return proof;
}

void reference(EngineHome& home, const std::vector<Result>& rows, const Evidence& prediction) {
    auto& e = home.engine();
    require(e.net_fingerprint() == prediction.initial, "different starting engine states", 0);
    std::uint32_t published = 0, events = 0;
    for (std::uint32_t t = 0; t < rows.size(); ++t) {
        const auto& row = rows[t];
        const auto pads = unpack(row.sealed);
        advance(e, pads);
        dw4::game::confirmed_outputs(home, e.frame(), t, double(t) * kFieldSeconds, pads,
            [](StepOutputs&) {}, [&](const StepOutputs& out) {
                require(out.tick == t && out.frame == row.frame && published == t, "reference frame or tick differs", t);
                require(std::equal(row.events.begin(), row.events.end(), out.events.begin(), out.events.end(), same_event),
                        "confirmed port events differ in count, order or payload", t);
                events += std::uint32_t(out.events.size());
                ++published;
            });
        mix(e, nullptr);
        require(ready_mask(e) == row.ready, "a correction changed who was ready", t);
        require(e.net_fingerprint() == row.print, "NETFP differs from the ordinary engine", t);
    }
    require(published == prediction.ticks && events == prediction.events, "missing published tick or event", published);
    std::cout << "verified " << published << " confirmed NETFPs, " << events << " ordered events, " << prediction.corrections
              << " corrections from " << prediction.guesses << " guesses\n";
}

void run(const std::filesystem::path& data, std::uint32_t count, unsigned stride) {
    std::cout << "excursion " << stride << " ticks each way" << std::endl;
    auto rows = tape(count, stride);
    dw4::game::HomeOptions options;
    options.enabled = true;
    options.guard = dw4::rollback::GuardModes::from_environment();
    if (!options.guard.any()) options.guard = dw4::rollback::GuardModes::parse("confirmed");
    EngineHome home(options);
    require(home.enabled(), "cannot create rollback arena", 0);
    std::cout << "rollback frontier: " << count << " ticks, seed " << kSeed << ", input delay " << kDelay << std::endl;
    enter(home, data, EnginePlace::session);
    boundaries(home);
    const auto started = Clock::now();
    const auto proof = predict(home, rows, stride);
    std::cout << "prediction with checks: " << millis(started) / 1000 << " s" << std::endl;
    home.clear();
    // The generator is shared process-wide. Only one engine exists at a
    // time and each construction seeds it. Keep only copied pad/event data.
    enter(home, data, EnginePlace::offline);
    const auto straight = Clock::now();
    reference(home, rows, proof);
    std::cout << "ordinary engine with checks: " << millis(straight) / 1000 << " s" << std::endl;
    home.clear();
}

} // namespace

int main(int argc, char** argv) {
    try {
        std::filesystem::path data;
        if (argc > 1) data = argv[1];
        if (data.empty())
            if (const char* from_env = std::getenv("DW4_TEST_DATA")) data = from_env;
        int ticks = 1200;
        if (argc > 2) {
            std::size_t end = 0;
            ticks = std::stoi(argv[2], &end);
            if (argv[2][end] || ticks < 300 || ticks > 200000) throw std::invalid_argument("ticks must be 300..200000");
        }
        if (data.empty() || !std::filesystem::exists(data)) {
            std::cout << "SKIP rollback frontier: set DW4_TEST_DATA to the game data folder\n";
            return 77;
        }
        run(data, std::uint32_t(ticks), 2);
#ifdef __ANDROID__
        // This is a standalone test process. Exercise the restricted case
        // of a release APK on the second route. Never grant dump access.
        require(prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) == 0, "could not restrict dump access", 0);
        std::cout << "restricted process: pagemap " << (std::ifstream("/proc/self/pagemap") ? "readable" : "denied") << std::endl;
#endif
        // Keep the original route too. Longer excursions leave a player
        // temporarily unavailable. The exact mask must agree at every tick.
        run(data, 1200, 8);
#ifdef __ANDROID__
        require(prctl(PR_GET_DUMPABLE, 0, 0, 0, 0) == 0, "arena changed dump access", 0);
#endif
    } catch (const std::exception& e) {
        std::cerr << "FAIL rollback frontier: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
