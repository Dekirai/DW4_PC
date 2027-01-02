// The play rules' contract (release 0.4.0, dw4/engine/play_rule.hpp): one byte
// in the cheats that a stage load latches, that every save state carries from
// version 49 on, that is the same for everybody online and no cheat; and the
// aim help's bit in a pad, which the engine takes out before anything reads the
// buttons. What the rules do is tested by their own tests.
// Usage: dw4_play_rules_tests [DATA_ROOT]
#include "comfort_rig.hpp"

#include "dw4/engine/play_rule.hpp"
#include "dw4/engine/security_hole.hpp"
#include "dw4/engine/trip_bank.hpp"
#include "dw4/engine/online_membership.hpp"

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
    check(play_rule::kAll == 127 && play_rule::kOnline == 87, "online fights, quick menus, hole services, overflow and lobby Digivolve");
    for (int own = 0; own <= play_rule::kAll; ++own) {
        cheats.play_rules = std::uint8_t(own);
        check(online_cheats(cheats).play_rules == play_rule::kOnline, "online the same rules for everybody, the film's bit never");
    }
}

void states() {
    StageSnapshot snapshot;
    snapshot.stage = "dng101b1";
    auto system = std::make_shared<GameSystem>();
    auto& slot = system->players[2];
    slot.hp_rest = 97;
    slot.mp_rest = 15;
    slot.stowed_bits = 901;
    slot.form_sets_on = true;
    slot.form_sets[16][14] = {321u, 3};
    slot.stow_if_redirected = true;
    const auto no_sets = [](const auto& p) { return !p.form_sets_on && p.form_sets == gear::FormSets{}; };
    PlayerCarry transfer;
    transfer.slot = slot;
    const auto bytes = encode_carry(transfer);
    const auto joined = decode_carry(bytes);
    check(joined.slot.stow_if_redirected && joined.slot.stowed_bits == 901, "trip intent survives a late join");
    check(no_sets(joined.slot) && encode_carry(joined) == bytes, "JOIN always sends empty gear fields");
    BarrierResult barrier;
    barrier.co_arrivals.emplace_back(2, transfer);
    const auto co = decode_barrier(encode_barrier(barrier));
    check(co.co_arrivals.size() == 1 && no_sets(co.co_arrivals[0].second.slot), "no gear sets from co-arrivals");
    // Simulate an earlier sender. The gear switch and the first reference
    // immediately follow stow_if_redirected. Find that flag without baking
    // in the size of the variable-length player data.
    transfer.slot.stow_if_redirected = false;
    auto legacy = encode_carry(transfer);
    const auto flag = std::mismatch(legacy.begin(), legacy.end(), bytes.begin(), bytes.end()).first;
    if (check(legacy.end() - flag > 6, "locate the trip fields")) {
        flag[1] = 1;
        flag[2] = 42;
        check(no_sets(decode_carry(legacy).slot), "discard incoming gear even when a sender enabled it");
    }
    snapshot.system = system;
    snapshot.cheats.exp_rate = 150;
    snapshot.cheats.randomizer = dw4::engine::randomizer::legacy_run(77, false, 0, 2);
    for (int rules = 0; rules <= play_rule::kAll; ++rules) {
        snapshot.cheats.play_rules = std::uint8_t(rules);
        const auto back = decode_snapshot(encode_snapshot(snapshot));
        const auto& saved = static_cast<const GameSystem*>(back.system.get())->players[2];
        check(saved.form_sets == slot.form_sets && saved.form_sets_on && saved.hp_rest == 97 && saved.mp_rest == 15 &&
              saved.stowed_bits == 901, "the last form and trip state survive a snapshot");
        check(back.cheats.play_rules == rules && back.cheats.randomizer.zones() == 2 && back.cheats.exp_rate == 150, "a state keeps its rules");
    }
    snapshot.online.enabled = true;
    const auto legacy_run = snapshot.cheats.randomizer;
    snapshot.cheats.randomizer = {77, randomizer::kRulesPlaces, randomizer::world_options(randomizer::custom_options(63))};
    const auto online = decode_snapshot(encode_snapshot(snapshot));
    check(online.cheats.randomizer == snapshot.cheats.randomizer, "online snapshots keep every Custom world rule");
    const auto& remote = static_cast<const GameSystem*>(online.system.get())->players[2];
    check(no_sets(remote) && remote.stowed_bits == 901 && slot.form_sets_on && slot.form_sets[16][14].word == 321u,
          "online snapshots omit saved sets without changing the source");
    snapshot.online.enabled = false;
    snapshot.cheats.randomizer = legacy_run;
    for (std::uint32_t version = 43; version <= 48; ++version) {
        const auto back = decode_snapshot(encode_snapshot_as(snapshot, version));
        const auto& saved = static_cast<const GameSystem*>(back.system.get())->players[2];
        check(!saved.form_sets_on && !saved.hp_rest && !saved.mp_rest && !saved.stowed_bits &&
              saved.form_sets[16][14] == gear::Reference{}, "older snapshots get empty trip fields");
        check(back.cheats.play_rules == 0 && back.cheats.randomizer.zones() == 2 && back.cheats.exp_rate == 150,
              "a state of version " + std::to_string(version) + " plays the original rules");
    }
}

// The bit is out of the pads whatever the step is, offline and online.
void inventory() {
    Engine engine{dw4::MountedResources{}};
    engine.set_port_events(true);
    auto& sys = *engine.get<GameSystem>();
    auto& player = sys.players[1];
    player.bits = 9999989;
    sys.control_item("BIT", "ADD", 1, "", 12, 0, 0, &engine);
    sys.control_item("BIT", "ADD", 1, "", -5, 0, 0, &engine);
    sys.control_item("BIT", "SET", 1, "", 12, 0, 0, &engine);
    const auto credits = engine.take_port_events();
    check(credits.size() == 1 && credits.front().slot == 1 && credits.front().kind == PortEvent::Kind::bits_earned &&
          credits.front().value == 10, "report the actual gain after the cap, never SET or spending");
    player.joined = true;
    for (const int wallet : {0, 1, 237, 9999999})
        for (const int bank : {0, 1, 9999998, 9999999}) {
            player.bits = wallet;
            player.bank_bits = bank;
            trip_bank::depart(engine, player, 1);
            trip_bank::depart(engine, player, 1);
            const int stored = std::min(wallet, 9999999 - bank);
            check(player.bits == wallet - stored && player.bank_bits == bank + stored && player.stowed_bits == stored, "deposit once within cap");
            trip_bank::home(player);
            trip_bank::home(player);
            check(!player.stowed_bits && player.bits == wallet && player.bank_bits == bank, "no loss or duplication");
        }
    player.bank_bits = 500;
    player.bits = 80;
    trip_bank::depart(engine, player, 1);
    player.bits = 9999989;
    trip_bank::home(player);
    check(player.bank_bits == 570 && player.bits == 9999999 && !player.stowed_bits, "new earnings leave excess in bank");
    for (const auto& event : engine.take_port_events()) check(event.kind == PortEvent::Kind::bits_stowed, "a transfer earns nothing");
    player.devices.resize(35);
    player.bank_devices.resize(95);
    check(GameSystem::store_device(player, {}, true) == 1, "prefer the last bag place");
    check(GameSystem::store_device(player, {}, false) == 0, "bank disabled");
    check(GameSystem::store_device(player, {}, true) == 2, "last bank place");
    check(!GameSystem::store_device(player, {}, true) && player.devices.size() == 36 && player.bank_devices.size() == 96, "both full");
}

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
    engine.set_lobby_options(play_rule::kAll);
    check(!engine.lobby_rule(play_rule::kLobbyDigivolve) && !hole::lobby_available(engine), "no online lobby selector in the field");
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
    engine.set_lobby_options(play_rule::kAll);
    check(!engine.lobby_rule(play_rule::kLobbyDigivolve) && !hole::lobby_available(engine), "no online lobby selector in the field");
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
        inventory();
        the_bit();
        if (argc > 1 && *argv[1] && std::filesystem::exists(argv[1])) in_play(argv[1]);
        else std::cout << "play_rules: no game data, the rules in play skipped\n";
    } catch (const std::exception& error) {
        check(false, error.what());
    }
    return finish("play_rules");
}
