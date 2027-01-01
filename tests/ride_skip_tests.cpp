#include "comfort_rig.hpp"
#include "dw4/engine/online_membership.hpp"
#include "dw4/engine/online_story.hpp"
#include "dw4/engine/tick_state.hpp"
#include "dw4/save_data.hpp"

namespace {
using namespace comfort;
constexpr int kHold = eng::Engine::kRideHold;

bool start(Rig& rig, bool river, bool online = false) {
    auto& e = *rig.engine;
    if (online) {
        eng::OnlineRules rules;
        rules.enabled = true;
        rules.present = std::uint8_t((1 << rig.players) - 1);
        e.set_online(rules);
    }
    const std::string stage = river ? "stag0103" : "stag0203";
    e.request_stage(stage);
    for (int frame = 0; frame < 3600; ++frame) {
        rig.step(frame % 15 == 10 ? b::a : 0);
        if (e.stage_name() == stage && !e.loading() && e.stage_active() && !e.demo().running() &&
            e.pad_input_enabled() && rig.model() && rig.model()->control_enabled) {
            rig.step();
            return true;
        }
    }
    return check(false, stage + " never handed control to its riders");
}

void rescue(eng::Engine& e, int first, int n) {
    for (int i = 0; i < n; ++i) e.flags()[first + i] = 1;
}

void unlock(const std::filesystem::path& data, bool river) {
    Rig rig(data, "ride_unlock");
    auto& e = *rig.engine;
    if (!start(rig, river)) return;
    const std::string goal = river ? "stag0104" : "stag0205";
    const int marker = river ? 894 : 895;
    check(!e.ride_vote().riders, "no skip on a fresh game");
    if (river) {
        rescue(e, 89, 9);
        e.ride_arrival(goal, 0);
        check(!e.flag_on(marker), "nine elves do not qualify");
        for (const char* name : {"g_numeprisonz01", "n_digilfm"}) {
            eng::Packet spawn;
            e.messenger().send(e, "MODELCTRL", name, 9, "GENERATE", spawn);
        }
        auto* cage = e.get<eng::ModelCtrlManager>()->find("g_numeprisonz01", 9);
        if (!check(cage && cage->generated, "last cage spawned")) return;
        cage->hp = 20;
        eng::ModelScriptContext hit;
        hit.name = "g_numeprisonz01";
        hit.index = 9;
        hit.shooter = 0;
        hit.shooter_name = rig.player().digimon;
        hit.bullet_kind = 10000;
        e.push_model_context(std::move(hit));
        const bool ran = e.run_script("hit_g_numeprisonz01.lua");
        (void)e.pop_model_context();
        check(ran && e.flag_on(98), "the original hit script rescues the tenth elf");
        check(e.flag_on(896) && !e.flag_on(894), "the last cage alone never completes the ride");
        e.flags()[67] = e.flags()[708] = 1;
        rescue(e, 714, 10);
        check(!e.ride_vote().riders, "a previous boss clear cannot turn a new rescue into a finish");
    }
    for (int n = 0; n <= kHold; ++n) rig.step(b::down);
    check(!e.pending_stage() && !e.flag_on(marker), "Down before the first finish does not skip");
    e.ride_arrival(river ? "stag0102" : "stag0201", 0);
    e.ride_arrival(goal, 1);
    check(!e.flag_on(marker) && !e.ride_vote().riders, "failed ride or different entrance");
    rig.sys().difficulty = 1;
    e.ride_arrival(goal, 0);
    check(!e.flag_on(marker), "a Hard success is not a Normal clear");
    rig.sys().difficulty = 0;
    eng::Packet next;
    next.strings.push_back(goal);
    e.messenger().send(e, "STAGECTL", std::nullopt, -1, "NEXTSTAGE", next);
    check(e.flag_on(marker) && e.pending_stage() == goal, "successful Normal exit registers its marker");
    check(rig.sys().make_record(e, 0).flags[marker] == 1, "the story's own save keeps the marker");
    check(!e.flag_on(river ? 895 : 894), "each ride has a separate unlock");
}

void skip(const std::filesystem::path& data, bool river, int difficulty, int players, bool online) {
    Rig rig(data, "ride_skip", players);
    auto& e = *rig.engine;
    rig.sys().difficulty = difficulty;
    eng::RoomStory before;
    const int marker = river ? 894 : 895;
    e.flags()[marker] = before.flags[marker] = 1;
    if (river) {
        rescue(e, 714, 10);
        for (int i = 714; i < 724; ++i) before.flags[i] = 1;
        if (!difficulty) rescue(e, 89, 10);
    }
    if (!start(rig, river, online)) return;
    const std::string label = std::string(river ? "boat " : "train ") + std::to_string(difficulty) +
                              (online ? " online" : " offline");
    if (!check(e.ride_vote().riders == players, label + " offers a skip")) return;
    if (players > 1) {
        for (int n = 0; n <= kHold; ++n) rig.step(b::down);
        check(!e.pending_stage() && e.ride_vote().holding == 1 && !e.ride_vote().progress, label + " alone cannot force a vote");
    }
    auto pads = rig.pads();
    for (int i = 0; i < players; ++i) pads[i].buttons = b::down;
    for (int n = 0; n < 20; ++n) rig.step(pads);
    check(e.ride_vote().progress == 20, label + " counts the hold");
    rig.step();
    check(!e.ride_vote().progress && !e.pending_stage(), label + " release cancels");
    if (river && difficulty) check(!e.flag_on(98), "cancellation never rescues an elf");
    for (int n = 0; n < kHold - 1; ++n) rig.step(pads);
    if (!check(!e.pending_stage() && e.ride_vote().progress == kHold - 1, label + " needs a full hold")) return;
    if (online) {
        const auto state = e.save_tick_state();
        const auto hash = e.net_fingerprint();
        rig.step();
        e.apply_tick_state(state);
        check(e.net_fingerprint() == hash && e.ride_vote().progress == kHold - 1, label + " mid-vote checkpoint");
    }
    // The host updates the character and saves at the barrier, then takes
    // this same step's events for the offline profile and online IGT.
    e.step(pads, false, false);
    const int before_save = e.pending_ride_fields();
    rig.events = e.take_port_events();
    if (!e.held()) e.traverse_scene();
    const std::string goal = river ? "stag0104" : "stag0205";
    const auto duration = river ? 11107u : 11250u;
    const auto remaining = duration - (e.frame() - e.load_end_frame());
    check(before_save == int(remaining) && eng::skipped_ride_fields(rig.events) == before_save && !e.pending_ride_fields(),
          label + " only the missing time, visible before the save and drained once");
    if (!check(e.pending_stage() == goal && e.get<eng::PlayerPointManager>()->point_no() == 0,
               label + " takes the successful exit")) return;
    for (int i = 89; i <= 98; ++i) check(e.flag_on(i) == river, label + " exact elf flags");
    check(!e.flag_on(99) && !e.flag_on(49) && !e.flag_on(67), label + " no other progress");
    if (online) {
        eng::StoryValues values;
        values.flags = e.flags();
        eng::story::StoryLines lines;
        auto result = eng::story::merge(before, eng::story::pending(before, values), difficulty, lines);
        check(result.refused.empty(), label + " no story refusal");
        constexpr int bases[]{714, 744, 774, 834};
        for (int i = 0; i < 10; ++i)
            check(bool(result.story.flags[bases[difficulty] + i]) == river, label + " current difficulty saved");
        eng::BarrierResult door;
        door.rules = e.online();
        door.story = result.story;
        e.set_barrier(door);
    }
    for (int i = 0; i < 1400 && (e.stage_name() != goal || !e.stage_active() || e.loading()); ++i) rig.step();
    check(!eng::skipped_ride_fields(rig.events), label + " arrival adds no more time");
    check(e.stage_name() == goal && e.stage_active() && !e.loading() && !e.ride_vote().riders, label + " loads the destination");
    check(rig.settle(), label + " returns control after the arrival scene");
    if (river) check(e.flag_on(89) && e.flag_on(98), label + " keeps the rescues after loading");
}

void old_save(const std::filesystem::path& data) {
    Rig rig(data, "ride_old");
    rig.sys().difficulty = 3;
    auto& e = *rig.engine;
    rescue(e, 89, 10);
    rescue(e, 714, 9);
    e.flags()[67] = 1;
    if (!start(rig, true)) return;
    check(!e.ride_vote().riders, "Ultimate is not a Normal clear");
    e.flags()[708] = 1;
    check(!e.ride_vote().riders, "old Normal save with one cage missing");
    e.flags()[723] = 1;
    check(e.ride_vote().riders == 1, "old Normal boss clear and ten rescued elves");
    e.flags()[896] = 1;
    check(!e.ride_vote().riders, "last elf rescued but boat sank");
}

void river_clock(const std::filesystem::path& data) {
    Rig rig(data, "ride_clock");
    if (!start(rig, true)) return;
    auto& e = *rig.engine;
    // The automatic route after the factories were destroyed. No shortcut.
    e.cheats().god = true;
    for (int i = 0; i < 18000 && !e.pending_stage(); ++i) {
        e.flags()[489] = 1;
        if (i == 5800) {
            eng::Packet packet;
            e.messenger().send(e, "MODELCTRL", "g_annihilativebomz06", -1, "SQ_DEAD", packet);
            e.messenger().send(e, "MODELCTRL", "g_dumperz06", 0, "SQ_DDMG", packet);
        }
        rig.step(i % 2 == 0 ? b::b : 0);
    }
    std::cout << "River automatic route: " << e.frame() - e.load_end_frame() << " fields to "
              << e.pending_stage().value_or("none") << "\n";
    check(e.pending_stage() == "stag0104" && e.frame() - e.load_end_frame() == 11107 && !eng::skipped_ride_fields(rig.events),
          "the full successful river ride reaches the destination in 11107 fields with no extra charge");
}
void train_clock(const std::filesystem::path& data) {
    Rig rig(data, "ride_clock_train");
    auto& e = *rig.engine;
    e.request_stage("stag0203");
    e.cheats().god = true;
    // The survey's successful matz04 path (campaign.cpp kRideTargets).
    // Hit the signs as the train passes them. Their actual hit scripts and
    // the original junction mats decide which branch the train takes.
    struct Switch { const char* sequence; int offset; const char* model; int index; };
    static constexpr Switch route[]{
        {"SQ_RAIL00", 1008, "g_turnright", 0}, {"SQ_RAILDD", 1321, "g_turnright", 4},
        {"SQ_RAILEE", 585, "g_turnleft", 2}, {"SQ_RAILII", 2371, "g_gatesign", 0}, {"SQ_RAILJJ", 917, "g_gatesign", 1},
    };
    int begin = 0;
    std::string sequence;
    for (int i = 0; i < 18000 && (!i || !e.pending_stage()); ++i) {
        if (const auto* train = e.get<eng::ModelCtrlManager>()->find("r_trainz02", 0); train && train->generated) {
            if (sequence != train->seq_name) {
                sequence = train->seq_name;
                begin = i;
            }
            for (const auto& target : route) {
                if (sequence != target.sequence || i - begin != target.offset) continue;
                eng::ModelScriptContext hit;
                hit.name = target.model;
                hit.index = target.index;
                hit.shooter = 0;
                hit.shooter_name = rig.player().digimon;
                hit.bullet_kind = 10000;
                e.push_model_context(std::move(hit));
                const bool ran = e.run_script(std::string("hit_") + target.model + ".lua");
                (void)e.pop_model_context();
                check(ran, std::string("train switch ") + target.model);
            }
        }
        rig.step(i >= 80 && i < 637 && (i - 80) % 15 < 2 ? b::a : 0);
    }
    std::cout << "Train automatic route: " << e.frame() - e.load_end_frame() << " fields to "
              << e.pending_stage().value_or("none") << "\n";
    check(e.pending_stage() == "stag0205" && e.frame() - e.load_end_frame() == 11250 && !eng::skipped_ride_fields(rig.events),
          "the full successful train ride reaches the destination in 11250 fields with no extra charge");
}

void old_train(const std::filesystem::path& data) {
    Rig rig(data, "ride_old_train");
    rig.sys().difficulty = 2;
    auto& e = *rig.engine;
    e.flags()[894] = e.flags()[49] = 1;
    if (!start(rig, false)) return;
    check(!e.ride_vote().riders, "river and current Power Plant cannot unlock train");
    e.flags()[801] = 1;
    check(e.ride_vote().riders == 1, "old Normal Power Plant opens train");
    for (int n = 0; n <= kHold; ++n) {
        e.step(rig.pads(b::down), false, false, true, false);
        if (!e.held()) e.traverse_scene();
    }
    check(!e.pending_stage() && !e.ride_vote().progress, "pre-shortcut replay does not skip");
    rig.step();
    check(e.ride_vote().riders == 1, "live play after replay can vote");
}
} // namespace

int main(int argc, char** argv) {
    const auto data = comfort::test_data(argc, argv);
    if (data.empty()) return 77;
    try {
        unlock(data, true);
        unlock(data, false);
        old_save(data);
        old_train(data);
        river_clock(data);
        train_clock(data);
        for (int d = 0; d < 4; ++d) {
            skip(data, true, d, 1, false);
            skip(data, false, d, 1, false);
        }
        skip(data, true, 1, 2, false);
        skip(data, true, 3, 2, true);
        skip(data, true, 2, 4, true);
        skip(data, false, 2, 2, true);
        skip(data, false, 3, 4, true);
    } catch (const std::exception& e) {
        comfort::check(false, e.what());
    }
    return comfort::finish("ride_skip");
}
