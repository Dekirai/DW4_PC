// The play rules' contract (release 0.4.0, dw4/engine/play_rule.hpp): one byte
// in the cheats that a stage load latches, that every save state carries from
// version 49 on, that is the same for everybody online and no cheat; and the
// aim help's bit in a pad, which the engine takes out before anything reads the
// buttons. What the rules do is tested by their own tests.
// Usage: dw4_play_rules_tests [DATA_ROOT]
#include "comfort_rig.hpp"

#include "dw4/engine/play_rule.hpp"
#include "dw4/engine/security_hole.hpp"

#include <cstring>

namespace {
using namespace dw4::engine;
using namespace comfort;
using dw4::PadSample;

void the_byte() {
    Cheats cheats;
    check(cheats.play_rules == 0 && cheats.original(), "the original by default");
    cheats.play_rules = play_rule::kAll;
    check(cheats.original(), "the play rules are no cheat");
    check(play_rule::kAll == 15 && play_rule::kOnline == 7, "four bits, three of them for everybody online");
    for (const std::uint8_t own : {std::uint8_t(0), play_rule::kSkipFilm, play_rule::kAll}) {
        cheats.play_rules = own;
        check(online_cheats(cheats).play_rules == play_rule::kOnline, "online the same rules for everybody, the film's bit never");
    }
}

void states() {
    StageSnapshot snapshot;
    snapshot.stage = "dng101b1";
    snapshot.cheats.exp_rate = 150;
    snapshot.cheats.rand_zones = 2;
    for (int rules = 0; rules <= play_rule::kAll; ++rules) {
        snapshot.cheats.play_rules = std::uint8_t(rules);
        const auto back = decode_snapshot(encode_snapshot(snapshot));
        check(back.cheats.play_rules == rules && back.cheats.rand_zones == 2 && back.cheats.exp_rate == 150, "a state keeps its rules");
    }
    for (std::uint32_t version = 43; version <= 48; ++version) {
        const auto back = decode_snapshot(encode_snapshot_as(snapshot, version));
        check(back.cheats.play_rules == 0 && back.cheats.rand_zones == 2 && back.cheats.exp_rate == 150,
              "a state of version " + std::to_string(version) + " plays the original rules");
    }
}

// The bit is out of the pads whatever the step is, offline and online.
void the_bit() {
    Engine engine{dw4::MountedResources{}};
    engine.set_pad_input_enabled(true);
    std::array<PadSample, 4> pads{};
    for (auto& p : pads) {
        p.connected = true;
        p.buttons = b::aim | b::right;
    }
    engine.step(pads);
    for (const auto& pad : engine.pads()) check(pad.buttons.held == b::right && pad.buttons.trigger == b::right, "no pad shows the bit");
    for (int slot = 0; slot < 4; ++slot) check(!engine.aim_help(slot), "no aim help without the new fight rules");
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0111;
    rules.leaving = 0b0010;
    engine.set_online(rules);
    engine.step(pads);
    check(engine.pads()[0].buttons.held == b::right && engine.pads()[2].buttons.held == b::right, "online neither");
    check(engine.cheats().play_rules == play_rule::kOnline, "an online step holds everybody's rules");
    engine.cheats().play_rules = play_rule::kSkipFilm;
    engine.step(pads);
    check(engine.cheats().play_rules == play_rule::kOnline, "whatever was set meanwhile");
    // A load latches them; the flags then follow the pads, never an absent or leaving slot's.
    engine.request_stage("stagxx01");
    for (int i = 0; i < 40 && !engine.stage_snapshot(); ++i) engine.step(pads);
    check(engine.stage_snapshot() && engine.stage_snapshot()->cheats.play_rules == play_rule::kOnline && engine.play_rules() == play_rule::kOnline,
          "an online load latches them");
    engine.step(pads);
    check(engine.aim_help(0) && !engine.aim_help(1) && engine.aim_help(2) && !engine.aim_help(3), "each present player's own aim help");
    pads[0].buttons = b::right;
    engine.step(pads);
    check(!engine.aim_help(0) && engine.aim_help(2) && !engine.aim_help(-1) && !engine.aim_help(4), "a flag of this step alone");
    // The film: the device's own choice, and only while its player is alone.
    engine.set_own_skip_film(true);
    check(!engine.skip_film(), "no film skipped with others in the lobby");
    rules.present = 0b0001;
    rules.leaving = 0;
    engine.set_online(rules);
    check(engine.skip_film(), "alone the own choice holds");
    engine.set_own_skip_film(false);
    check(!engine.skip_film(), "both ways");
    engine.set_online(OnlineRules{});
}

// With the game: the latch, the chords, and that rules without their lanes and
// the bit alone change nothing.
void in_play(const std::filesystem::path& data) {
    Rig rig(data, "play_rules");
    rig.engine->cheats().play_rules = play_rule::kFightRules | play_rule::kSkipFilm;
    check(rig.enter("stag0101", 0), "a field");
    auto& engine = *rig.engine;
    check(engine.play_rules() == (play_rule::kFightRules | play_rule::kSkipFilm) && engine.skip_film(), "the load latched the choice");
    engine.cheats().play_rules = 0;
    rig.idle(3);
    check(engine.play_rules() == (play_rule::kFightRules | play_rule::kSkipFilm), "a change waits for the next stage");
    // A chord check asks for one button alone: the bit is no second one.
    const auto switched = [&](std::uint32_t extra) {
        bool seen = false;
        for (int i = 0; i < 3; ++i) {
            rig.step(b::right | extra);
            for (const auto& event : rig.events) seen = seen || event.kind == PortEvent::Kind::weapon_switched;
        }
        for (int i = 0; i < 40; ++i) rig.step(extra);
        return seen;
    };
    check(switched(0) && switched(b::aim), "the weapon change works with the aim help on");
    rig.step(b::aim);
    check(engine.aim_help(0) && !engine.aim_help(1), "the flag of the step");
    check(rig.enter("stag0102", 0) && engine.play_rules() == 0 && !engine.skip_film(), "the next stage plays the new choice");
    rig.step(b::aim);
    check(!engine.aim_help(0), "without the fight rules no aim help");
    // The same steps with the bit and without it: the same game.
    rig.keep_prints = true;
    check(rig.enter("stag0101", 0), "back");
    for (int i = 0; i < 90; ++i) rig.step(i % 30 < 3 ? b::a : 0u);
    auto steps = rig.log;
    const auto snapshot = *engine.stage_snapshot();
    const bool drawn = rig.load_drawn;
    for (auto& s : steps) s.pads[0].buttons |= b::aim;
    check(rig.replay_differences(snapshot, steps, drawn) == 0, "the bit alone changes no step");
}
} // namespace

int main(int argc, char** argv) {
    try {
        the_byte();
        states();
        the_bit();
        if (argc > 1 && *argv[1] && std::filesystem::exists(argv[1])) in_play(argv[1]);
        else std::cout << "play_rules: no game data, the rules in play skipped\n";
    } catch (const std::exception& error) {
        check(false, error.what());
    }
    return finish("play_rules");
}
