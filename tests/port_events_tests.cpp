// The engine's observe-only port events (engine/port_events.hpp): nothing is
// collected while the host asks for none, the hooks report boss defeats (a
// story boss again, never the title's restored flags), quests, cards, story
// flags, loot boxes and pickups refused by a full folder, and collecting
// changes neither the fingerprint nor any engine state the simulation reads.
// The host's full-folder notice (folder_notice.hpp).
#include "dw4/engine/engine.hpp"
#include "dw4/engine/online_story.hpp"
#include "dw4/engine/loot_box.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/lua4.hpp"
#include "event_notice.hpp"
#include "folder_notice.hpp"
#include "hud_combat_meter.hpp"

#include <array>
#include <cctype>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace dw4::engine;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

bool same_stage(const std::string& name, const std::string& stage) {
    if (name.size() != stage.size()) return false;
    for (std::size_t i = 0; i < name.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(name[i])) != std::tolower(static_cast<unsigned char>(stage[i]))) return false;
    return true;
}

void combat_meter() {
    using Kind = PortEvent::Kind;
    dw4::game::CombatMeter meter;
    dw4::game::CombatMeter::Owner owner{9, 0, 123, 2, 1};
    const auto wait = [&](int steps, bool running = true) {
        while (steps-- > 0) meter.step(owner, running, {});
    };
    wait(600);
    check(meter.readout().player == 2 && !meter.readout().seconds, "no timing before the local player's first credit");
    const std::vector<PortEvent> first{
        {Kind::damage_dealt, 0, 800, 900, {}}, {Kind::exp_earned, 0, 400, 0, {}},
        {Kind::damage_dealt, 1, 975, 44000, {}}, {Kind::practice_damage, 1, 26, 900, {}},
        {Kind::exp_earned, 1, 1001, 0, {}}, {Kind::bits_earned, 1, 5000, 0, {}}};
    meter.step(owner, true, first);
    wait(600, false);
    wait(58);
    check(!meter.readout().seconds, "no extrapolation during the first second, pauses do not advance time");
    wait(1);
    const auto now = meter.readout();
    check(now.seconds == 1 && now.dps == 1000 && now.exp_per_minute == 60000,
          "only local effective damage and actual EXP credit, no overkill, partner or wallet");
    wait(1740);
    const std::vector<PortEvent> share{{Kind::exp_earned, 1, 1500, 0, {}}};
    meter.step(owner, true, share);
    wait(1799);
    check(meter.readout().seconds == 60 && !meter.readout().dps && meter.readout().exp_per_minute == 1500,
          "the first award ages out while the later party share still counts");
    wait(1800);
    check(!meter.readout().seconds && !meter.readout().exp_per_minute, "a full idle minute starts a fresh encounter");
    const auto test_reset = [&](auto& key) {
        meter.step(owner, true, first);
        wait(59);
        check(meter.readout().dps == 1000, "fresh encounter");
        ++key;
        wait(60);
        check(!meter.readout().dps && !meter.readout().seconds, "no carry into another visit, character, form or slot");
    };
    test_reset(owner.visit);
    test_reset(owner.undone);
    test_reset(owner.character);
    test_reset(owner.form);
    test_reset(owner.slot);
    meter.reset();
    check(!meter.readout().player, "switching off hides the meter");
}

void off_by_default() {
    Engine engine{dw4::MountedResources{}};
    check(!engine.port_events_enabled(), "a new engine collects nothing");
    engine.port_event({PortEvent::Kind::level_up, 0, 5, 0, {}});
    port_flag_changed(engine, 67, 0, 1);
    check(!port_script_started(engine, "ded_e_blosso.lua"), "no boss script watched while off");
    check(engine.take_port_events().empty() && engine.port_boss_scripts().empty(), "no events while off");
}

void flags_and_scripts() {
    Engine engine{dw4::MountedResources{}};
    engine.set_port_events(true);
    port_flag_changed(engine, 67, 0, 1);
    auto events = engine.take_port_events();
    check(events.size() == 2, "a story flag and a boss");
    check(events[0].kind == PortEvent::Kind::story_flag && events[0].value == 67 && events[0].extra == 1, "the flag event");
    check(events[1].kind == PortEvent::Kind::boss_defeated && events[1].text == "apocaly", "flag 67 is Apocalymon");
    port_flag_changed(engine, 119, 1, 1);
    check(engine.take_port_events().empty(), "no change, no event");
    port_flag_changed(engine, 70, 1, 0);
    events = engine.take_port_events();
    check(events.size() == 1 && events[0].kind == PortEvent::Kind::story_flag && events[0].extra == 0, "a falling edge is only a flag");
    // The lobby's treasure scripts set the quest goals too: only quest dungeons count.
    port_flag_changed(engine, 384, 0, 1);
    events = engine.take_port_events();
    check(events.size() == 1 && events[0].kind == PortEvent::Kind::story_flag, "384 outside a quest dungeon");
    port_flag_changed(engine, 447, 0, 1);
    events = engine.take_port_events();
    check(events.size() == 2 && events[1].kind == PortEvent::Kind::quest_done && events[1].value == 7 && events[1].extra == 0,
          "447: quest 7 on Normal");
    port_flag_changed(engine, 452, 0, 1);
    events = engine.take_port_events();
    check(events.size() == 2 && events[1].value == 8 && events[1].extra == 2, "452: quest 8 on Very Hard");
    // Dungeon boss death scripts: the boss falls when the run sets a flag
    // (ded_e_blosso.lua: FLGset(119, 1) after the victory demo).
    check(port_script_started(engine, "ded_e_blosso.lua"), "ded_e_blosso is watched");
    check(engine.take_port_events().empty(), "nothing at the start");
    port_flag_changed(engine, 119, 0, 1);
    port_flag_changed(engine, 508, 1, 0);
    port_script_finished(engine);
    events = engine.take_port_events();
    check(events.size() == 3 && events[0].kind == PortEvent::Kind::boss_defeated && events[0].text == "blosso", "ded_e_blosso: " +
          std::to_string(events.size()));
    check(events[1].kind == PortEvent::Kind::story_flag && events[1].value == 119 && events[2].value == 508, "its flags");
    check(engine.port_boss_scripts().empty(), "closed");
    // A group boss's death script runs once per part; only the last sets flags.
    check(port_script_started(engine, "ded_e_mecha4.lua"), "mecha4");
    port_script_finished(engine);
    check(engine.take_port_events().empty(), "a part of the group: no defeat");
    // A flag already set still ends the boss (FLGset of an unchanged flag).
    port_script_started(engine, "ded_e_mecha4.lua");
    port_flag_changed(engine, 157, 1, 1);
    port_flag_changed(engine, 605, 0, 1);
    port_script_finished(engine);
    events = engine.take_port_events();
    check(events.size() == 2 && events[0].text == "mecha4" && events[1].kind == PortEvent::Kind::story_flag, "reported once per run");
    // Nested scripts: the inner one's flags belong to the boss script.
    port_script_started(engine, "ded_e_diabolo.lua");
    check(!port_script_started(engine, "hit_e_nume.lua"), "other scripts are not watched");
    port_flag_changed(engine, 1, 0, 1);
    port_script_finished(engine);
    events = engine.take_port_events();
    check(events.size() == 2 && events[0].text == "diabolo", "nested flag");
    check(!port_script_started(engine, "ded_g_d1bkwall.lua"), "wall death scripts are no boss");
    // Everyone down: the script returns before its flags.
    port_script_started(engine, "ded_e_mammos.lua");
    port_script_finished(engine);
    check(engine.take_port_events().empty(), "no flag, no defeat");
}

// The engine in `stage`, which needs no data until its descriptor is read.
void enter(Engine& engine, const std::string& stage) {
    std::array<dw4::PadSample, 4> pads{};
    engine.request_stage(stage);
    for (int i = 0; i < 200 && !same_stage(engine.stage_name(), stage); ++i) engine.step(pads);
    check(same_stage(engine.stage_name(), stage), "the engine is in " + stage);
    engine.take_port_events();
}

// The four story bosses: their flags stay set in the story, so a boss fought
// again sets a flag that is set. The title restores them without a fight.
void story_bosses() {
    Engine engine{dw4::MountedResources{}};
    engine.set_port_events(true);
    struct {
        const char* stage;
        int flag;
        const char* key;
    } const bosses[] = {{"stagBS01", 67, "apocaly"}, {"stagBS02", 68, "belvam"}, {"stagBS03", 69, "luce"}, {"stagBS06", 70, "devl3"}};
    for (const auto& boss : bosses) {
        enter(engine, boss.stage);
        engine.get<GameSystem>()->difficulty = 1;
        port_flag_changed(engine, boss.flag, 0, 1);
        auto events = engine.take_port_events();
        check(events.size() == 2 && events[0].kind == PortEvent::Kind::story_flag && events[1].kind == PortEvent::Kind::boss_defeated &&
                  events[1].text == boss.key && events[1].value == 1 && events[1].extra == 0,
              std::string("the first defeat of ") + boss.key);
        port_flag_changed(engine, boss.flag, 1, 1);
        events = engine.take_port_events();
        check(events.size() == 1 && events[0].kind == PortEvent::Kind::boss_defeated && events[0].text == boss.key && events[0].extra == 1,
              std::string("defeated again: ") + boss.key + ", no story flag");
        port_flag_changed(engine, boss.flag, 1, 0);
        port_flag_changed(engine, boss.flag, 0, 0);
        events = engine.take_port_events();
        check(events.size() == 1 && events[0].kind == PortEvent::Kind::story_flag, "a cleared flag is no defeat");
    }
    for (const char* stage : {"stagIS10", "stag0000"}) {
        enter(engine, stage);
        for (int flag = 67; flag <= 70; ++flag) {
            port_flag_changed(engine, flag, 0, 1);
            port_flag_changed(engine, flag, 1, 1);
            const auto events = engine.take_port_events();
            check(events.size() == 1 && events[0].kind == PortEvent::Kind::story_flag && events[0].value == flag,
                  std::string(stage) + " restores the story: no boss fell");
        }
    }
    check(!engine.flags().count(67) && !engine.flags().count(70), "the reports write no flag");
}

// The quests' goals. Quests 2 and 5 go on after their flag is set (the opening
// scene, every trade): they are done when the group leaves for the town.
void enemies() {
    for (const char* name : {"e_goburi", "e_mecha4bs", "f_apocaly", "f_devl22"}) check(port_enemy(name), std::string(name) + " is an enemy");
    for (const char* name : {"g_cannon01", "g_darktower", "x_bltnumemisz01", "f_bit", "p_agumon", "i_rareicon", ""})
        check(!port_enemy(name), std::string(name) + " is none");
}

void quest_goals() {
    Engine engine{dw4::MountedResources{}};
    engine.set_port_events(true);
    const auto set = [&](std::int32_t flag, int value) { // as FLGset
        auto& now = engine.flags()[flag];
        const int before = now;
        now = std::uint8_t(value);
        port_flag_changed(engine, flag, before, value);
    };
    const auto leave = [&](const char* stage) { // as the exits' NEXTSTAGE
        Ram ram;
        Packet packet;
        packet.strings.emplace_back(stage);
        check(engine.get<StageCtlManager>()->command(engine, ram, "NEXTSTAGE", packet), "NEXTSTAGE is taken");
    };
    const auto done = [&] { // the quests' numbers, and their difficulty
        std::vector<std::pair<int, int>> out;
        for (const auto& e : engine.take_port_events())
            if (e.kind == PortEvent::Kind::quest_done) out.emplace_back(e.value, e.extra);
        return out;
    };
    using Done = std::vector<std::pair<int, int>>;
    const auto start = [&](const char* stage, int difficulty) {
        enter(engine, "stag0101");
        enter(engine, stage);
        engine.step({}); // (the load step itself shows no picture yet)
        check(engine.presenting(), std::string(stage) + " has a picture");
        engine.get<GameSystem>()->difficulty = difficulty;
    };
    // The quests with a goal that ends them: at the goal, never at the way out.
    struct {
        const char* stage;
        int flag, quest;
    } const goals[] = {{"dngq1b2e", 384, 1}, {"dngq3b1e", 386, 3}, {"dngq4b2h", 387, 4}, {"dngq6b01", 389, 6}};
    for (const auto& goal : goals) {
        start(goal.stage, 1);
        set(goal.flag, 1);
        check(done() == Done{{goal.quest, 1}}, std::string(goal.stage) + ": done at its goal");
        set(goal.flag, 1);
        leave("stagML11");
        check(done().empty(), std::string(goal.stage) + ": once");
        set(goal.flag, 0);
    }
    for (const int q : {7, 8}) {
        start(q == 7 ? "dngq7b2e" : "dngq8b3v", 3);
        const auto flag = story::ultimate_script_flag(444 + q);
        engine.flags()[444 + q] = 1;
        set(flag, 1);
        check(done() == Done{{q, 3}} && engine.flag_on(444 + q), "Ultimate quest after the same quest on Very Hard");
        set(flag, 0);
    }
    // Quest 2: the flag is on from the opening scene.
    start("dngq2b1e", 2);
    set(385, 1);
    check(done().empty(), "quest 2 is not done in its opening scene");
    leave("dngq2b2e");
    check(done().empty(), "nor on the way to its second floor");
    start("dngq2b2e", 2);
    leave("stagML11");
    check(done() == Done{{2, 2}}, "quest 2 is done on the way back to the town");
    leave("stagML11");
    check(done().empty(), "a departure counts once");
    start("dngq2b1e", 0);
    set(385, 0); // (everyone down: end_g_000bcaps.lua takes the flag back)
    leave("stagML11");
    check(done().empty(), "quest 2 is lost when everyone is down");
    // Quest 5: the flag comes with every trade.
    start("dngq5b1v", 2);
    leave("stagML11");
    check(done().empty(), "quest 5 without a trade");
    start("dngq5b1v", 2);
    set(388, 1);
    set(388, 0);
    set(388, 1);
    check(done().empty(), "a trade does not end quest 5");
    leave("STAGml11");
    check(done() == Done{{5, 2}}, "quest 5 is done on the way back to the town");
    // The flags stand until the town's reward: other stages end nothing with them.
    set(385, 1);
    start("dng101b1", 0);
    leave("stagML11");
    check(done().empty(), "another dungeon's way back is no quest");
    start("dngq5b1e", 0);
    leave("stagIS20");
    check(done().empty(), "nor is the way to the title");
    // Not collecting: nothing waits for later.
    engine.set_port_events(false);
    enter(engine, "dngq5b1e");
    leave("stagML11");
    engine.set_port_events(true);
    check(done().empty(), "nothing while not collecting");
}

// A loot box tells its number and the word shown, only when it was opened.
void loot_boxes() {
    Engine engine{dw4::MountedResources{}};
    auto& p = engine.get<GameSystem>()->players[2];
    p.unique = 0x5EED0001u;
    p.name = u"Boxer";
    p.stats.level = 120;
    p.bits = kLootBoxPrice;
    check(loot_open(engine, 2, 0) && engine.take_port_events().empty(), "no event while not collecting");
    engine.set_port_events(true);
    p.bits = kLootBoxPrice - 1;
    check(!loot_open(engine, 2, 1) && engine.take_port_events().empty(), "refused for bits: no event");
    p.bits = kLootBoxPrice;
    check(!loot_open(engine, 2, 7) && engine.take_port_events().empty(), "another number: no event");
    std::array<int, 4> words{};
    for (std::uint32_t number = 1; number <= 3000; ++number) {
        p.bits = kLootBoxPrice;
        p.devices.clear();
        const auto content = loot_open(engine, 2, number);
        const auto events = engine.take_port_events();
        check(content && events.size() == 1 && events[0].kind == PortEvent::Kind::loot_opened && events[0].slot == 2 &&
                  events[0].value == int(number) && events[0].extra == int(content->shown),
              "loot_opened: slot, number, the word shown");
        ++words[std::size_t(events[0].extra)];
    }
    check(words[0] > words[2] && words[3] > 0 && words[3] < 150, "Super! is rare, and there: " + std::to_string(words[3]) + " of 3000");
    check(std::string(port_event_name(PortEvent::Kind::loot_opened)) == "loot_opened" &&
              std::string(port_event_name(PortEvent::Kind::weapon_fused)) == "weapon_fused",
          "their names");
}

void cards_and_cap() {
    Engine engine{dw4::MountedResources{}};
    auto* sys = engine.get<GameSystem>();
    sys->update(engine);
    engine.set_port_events(true);
    auto call = [&](const char* op, int card) {
        std::vector<dw4::Lua4Value> args{dw4::Lua4Value::string(op), dw4::Lua4Value::number(card)};
        std::vector<dw4::Lua4Value> out;
        check(sys->script_call(engine, "SYSctlCardFolder", args, out) && out.size() == 1, "SYSctlCardFolder answers");
        return int(out[0].as_number());
    };
    check(call("SET", 12) == 1, "a new card");
    auto events = engine.take_port_events();
    check(events.size() == 1 && events[0].kind == PortEvent::Kind::card && events[0].value == 12, "the card event");
    check(call("SET", 12) == 0 && engine.take_port_events().empty(), "an owned card is no new event");
    check(call("CLR", 12) == 1 && engine.take_port_events().empty(), "a cleared card is no event");
    for (std::size_t i = 0; i < Engine::kMaxPortEvents + 10; ++i) engine.port_event({PortEvent::Kind::critical_hit, 0, 0, 0, {}});
    check(engine.take_port_events().size() == Engine::kMaxPortEvents, "at most kMaxPortEvents wait");
    engine.port_event({PortEvent::Kind::critical_hit, 0, 0, 0, {}});
    engine.set_port_events(false);
    check(engine.take_port_events().empty(), "switching off drops what waits");
}

void observe_only() {
    // The same calls on two engines, one collecting: the same fingerprint
    // and the same game state.
    Engine quiet{dw4::MountedResources{}};
    Engine collecting{dw4::MountedResources{}};
    collecting.set_port_events(true);
    for (Engine* engine : {&quiet, &collecting}) {
        auto* sys = engine->get<GameSystem>();
        sys->update(*engine);
        std::vector<dw4::Lua4Value> args{dw4::Lua4Value::string("SET"), dw4::Lua4Value::number(3)};
        std::vector<dw4::Lua4Value> out;
        sys->script_call(*engine, "SYSctlCardFolder", args, out);
        port_flag_changed(*engine, 68, 0, 1);
        port_flag_changed(*engine, 68, 1, 1);
        sys->players[0].bits = kLootBoxPrice;
        check(loot_open(*engine, 0, 0).has_value(), "a loot box");
        const bool watched = port_script_started(*engine, "ded_e_skulgrey.lua");
        port_flag_changed(*engine, 120, 0, 1);
        if (watched) port_script_finished(*engine);
    }
    check(!collecting.take_port_events().empty(), "the collecting engine has events");
    check(quiet.fingerprint() == collecting.fingerprint(), "collecting leaves the fingerprint unchanged");
    check(quiet.get<GameSystem>()->players[0].cards == collecting.get<GameSystem>()->players[0].cards, "the same card list");
    check(quiet.flags() == collecting.flags(), "the same flags");
    const auto& a = quiet.get<GameSystem>()->players[0];
    const auto& b = collecting.get<GameSystem>()->players[0];
    check(a.bits == b.bits && a.boxes_opened == 1 && b.boxes_opened == 1 && a.xdata == b.xdata && a.devices.size() == b.devices.size(),
          "the same box");
    check(std::string(port_event_name(PortEvent::Kind::quest_done)) == "quest_done", "event names");
}

// The weapon window's trigger (0.3.2): a press told with its direction and
// whether the hand changed, and like every event nothing the simulation sees.
void weapon_switches() {
    check(std::string_view(port_event_name(PortEvent::Kind::weapon_switched)) == "weapon_switched", "the weapon switch has a name");
    check(std::string_view(port_event_name(PortEvent::Kind::damage_dealt)) == "damage_dealt" && !PortEvent{}.last, "a hit has one too");
    Engine quiet{dw4::MountedResources{}};
    Engine collecting{dw4::MountedResources{}};
    collecting.set_port_events(true);
    for (Engine* engine : {&quiet, &collecting}) {
        engine->port_event({PortEvent::Kind::weapon_switched, 2, 1, 1, {}});
        engine->port_event({PortEvent::Kind::weapon_switched, 0, -1, 0, {}});
    }
    const auto events = collecting.take_port_events();
    check(events.size() == 2 && events[0].slot == 2 && events[0].value == 1 && events[0].extra == 1 && events[1].slot == 0 && events[1].value == -1 && events[1].extra == 0,
          "slot, direction, changed or refused");
    check(quiet.take_port_events().empty() && quiet.fingerprint() == collecting.fingerprint(), "not collected, not in the fingerprint");
}

// One drop on the ground (an ITEM model RAM answering DROPITEM, as the item
// class registers, model_ctrl.cpp) and the A press of a player near it
// (DROPITEM ACTION1 <player>, pick_item). The row goes with the drop.
struct Drop {
    Engine& engine;
    ModelCtrlManager::ModelRam ram;
    explicit Drop(Engine& e) : engine(e) {
        ram.manager = engine.get<ModelCtrlManager>();
        ram.category = "ITEM";
        ram.info_name = "i_test";
        ram.active = true;
        engine.messenger().add_row("DROPITEM", ram.info_name, 0, &ram);
    }
    ~Drop() { engine.messenger().clear(); }
    Drop(const Drop&) = delete;
    Drop& operator=(const Drop&) = delete;
    // The drop of `table` / `record` with `owner`'s name label shown; true
    // when `player`'s A press picked it up.
    bool press(int table, int record, int owner, int player) {
        ram.generated = true;
        ram.item_table = table;
        ram.item_record = record;
        ram.item_label = owner;
        Packet packet;
        packet.ints.push_back(player);
        engine.messenger().send(engine, "DROPITEM", std::nullopt, -1, "ACTION1", packet);
        return !packet.bools.empty();
    }
};

void pickups() {
    Engine engine{dw4::MountedResources{}};
    auto* sys = engine.get<GameSystem>();
    check(sys && engine.get<ModelCtrlManager>(), "the managers");
    engine.set_port_events(true);
    Drop drop(engine);
    auto refusals = [&] {
        std::vector<PortEvent> found;
        for (auto& e : engine.take_port_events())
            if (e.kind == PortEvent::Kind::pickup_refused) found.push_back(std::move(e));
        return found;
    };
    // A disk below 9: picked up, no refusal.
    sys->players[0].disk_count(3) = 8;
    check(drop.press(0, 3, 0, 0), "the eighth HP disk is picked up");
    check(sys->players[0].disk_count(3) == 9 && drop.ram.item_table == -1, "nine now, the drop is taken");
    check(refusals().empty(), "a pickup is no refusal");
    // The tenth: the original leaves it lying; the event names the Disk Folder.
    check(!drop.press(0, 3, 0, 0), "a tenth disk of a kind is refused");
    check(sys->players[0].disk_count(3) == 9 && drop.ram.item_table == 0 && drop.ram.item_label == 0, "the drop stays, label shown");
    auto events = refusals();
    check(events.size() == 1 && events[0].slot == 0 && events[0].value == 0 && events[0].extra == 3 && events[0].text == "conItem",
          "pickup_refused: slot 0, the Disk Folder, record 3");
    // Another disk still fits.
    check(drop.press(0, 4, 0, 0) && sys->players[0].disk_count(4) == 1 && refusals().empty(), "another disk fits");
    // 36 devices: a weapon of player 2 stays.
    sys->players[1].devices.assign(36, ItemDevice{});
    check(!drop.press(3, 25, 1, 1), "a 37th device is refused");
    check(sys->players[1].devices.size() == 36 && drop.ram.item_table == 3, "the folder and the drop stay");
    events = refusals();
    check(events.size() == 1 && events[0].slot == 1 && events[0].value == 1 && events[0].extra == 25 && events[0].text == "weapon",
          "pickup_refused: slot 1, the Device Folder, weapon 25");
    check(!drop.press(5, 2, 1, 1) && refusals().size() == 1, "an accessory too (armor2)");
    // Only the label's owner picks up; another player's press is no refusal.
    check(!drop.press(3, 25, 1, 0) && refusals().empty(), "player 1 at player 2's drop: nothing");
    // Key items have no limit.
    check(drop.press(2, 5, 1, 1) && refusals().empty(), "a key item is always taken");
    // A device with room: taken.
    sys->players[1].devices.resize(35);
    check(drop.press(4, 7, 1, 1) && sys->players[1].devices.size() == 36 && refusals().empty(), "the 36th device is taken");
    // While the host collects nothing the refusal is the same, without an event.
    engine.set_port_events(false);
    check(!drop.press(0, 3, 0, 0) && sys->players[0].disk_count(3) == 9, "refused while not collecting");
    engine.set_port_events(true);
    check(refusals().empty(), "no event while not collecting");
    check(std::string(port_event_name(PortEvent::Kind::pickup_refused)) == "pickup_refused", "its name");
}

void pickups_observe_only() {
    // The same presses on two engines, one collecting: the same fingerprint,
    // folders and drop.
    Engine quiet{dw4::MountedResources{}};
    Engine collecting{dw4::MountedResources{}};
    collecting.set_port_events(true);
    std::size_t taken[2]{};
    int n = 0;
    for (Engine* engine : {&quiet, &collecting}) {
        auto* sys = engine->get<GameSystem>();
        sys->players[0].disk_count(6) = 9;
        sys->players[0].devices.assign(36, ItemDevice{});
        Drop drop(*engine);
        for (int i = 0; i < 3; ++i) {
            taken[n] += drop.press(0, 6, 0, 0) ? 1 : 0;
            taken[n] += drop.press(3, 40, 0, 0) ? 1 : 0;
        }
        ++n;
    }
    check(taken[0] == 0 && taken[1] == 0, "every press refused on both");
    check(collecting.take_port_events().size() == 6 && quiet.take_port_events().empty(), "six events on the collecting engine only");
    check(quiet.fingerprint() == collecting.fingerprint(), "collecting leaves the fingerprint unchanged");
    auto& a = quiet.get<GameSystem>()->players[0];
    auto& b = collecting.get<GameSystem>()->players[0];
    check(a.disk_count(6) == 9 && b.disk_count(6) == 9 && a.devices.size() == b.devices.size(), "the same folders");
}

// The host's toast (folder_notice.hpp): local players only, once per 30
// seconds per player, the folder's own words.
void folder_notices() {
    using dw4::game::FolderNotices;
    FolderNotices notices;
    const PortEvent banked{PortEvent::Kind::pickup_banked, 1, 96, 25, "Sword"};
    check(!notices.observe(banked, false, false, 1), "no notice for a partner's bank");
    const auto sent = notices.observe(banked, true, true, 1);
    check(sent && sent->text == "Sword sent to bank (96 of 96)", "name and remaining space");
    const PortEvent device{PortEvent::Kind::pickup_refused, 0, 1, 25, "weapon"};
    const PortEvent disk{PortEvent::Kind::pickup_refused, 1, 0, 3, "conItem"};
    check(!notices.observe(device, false, false, 100.0), "another machine's player: no toast");
    auto notice = notices.observe(device, true, false, 100.0);
    check(notice && notice->title == "Device Folder is full" && notice->text == "{START} > Folder > Device Folder > an item > Break",
          "the Device Folder's toast");
    check(!notices.observe(device, true, false, 110.0) && !notices.observe(device, true, false, 129.9), "quiet for 30 seconds");
    notice = notices.observe(disk, true, true, 120.0);
    check(notice && notice->title == "Player 2: Disk Folder: 9 of this disk" && notice->text == "{START} > Folder > Disk Folder > the disk > Break",
          "player 2's own quiet time; named with several players");
    check(!notices.observe(disk, true, true, 140.0), "player 2 quiet too");
    check(notices.observe(device, true, false, 130.0).has_value(), "player 1 again after 30 seconds");
    notice = notices.observe(disk, true, false, 150.0);
    check(notice && notice->title == "Disk Folder: 9 of this disk", "player 2 after 30 seconds, one player: no name");
    check(!notices.observe({PortEvent::Kind::level_up, 0, 5, 0, {}}, true, false, 1000.0), "other events: none");
    check(!notices.observe({PortEvent::Kind::pickup_refused, -1, 1, 0, {}}, true, false, 1000.0) &&
              !notices.observe({PortEvent::Kind::pickup_refused, 4, 1, 0, {}}, true, false, 1000.0),
          "no slot: none");
}

// The words of an online event (event_notice.hpp): one line per topic, only
// what is not normal, no line above the toast's length.
void event_notices() {
    using dw4::engine::BonusRates;
    using dw4::game::event_notice;
    constexpr std::uint8_t both = BonusRates::weapons | BonusRates::armor, bound = BonusRates::level_bound;
    const auto is = [](const BonusRates& rates, std::string_view text) {
        check(rates.valid(), "rates a relay can send");
        if (event_notice(rates) != text) throw std::runtime_error("event notice: " + event_notice(rates));
        ++checks;
    };
    is({}, "Normal rates apply here now.");
    is({.exp = 200}, "EXP 200%");
    is({.bits = 150, .xdata = 250}, "Bits 150%   X-Data 250%");
    is({.exp = 200, .bits = 150, .drop = 300, .xdata = 200, .color = {2000, 600, 100}, .mods = 2000, .mods_min = 2, .party = 50, .boss = 3,
        .flags = std::uint8_t(both | bound)},
       "EXP 200%   Bits 150%   Drops 300%   X-Data 200%\n"
       "Weapons and armour found: Blue 20%  Green 6%  Yellow 1%\n"
       "Colours are bound to the level player 1 plays at\n"
       "20% chance of 2 or more Mods   Bosses drop a coloured weapon\n"
       "Party EXP +50% for each further player");
    is({.color = {1250}, .flags = BonusRates::weapons}, "Weapons found: Blue 12.5%");
    is({.color = {0, 0, 0, 0, 10000}, .flags = BonusRates::armor}, "Armour found: Purple 100%");
    is({.mods = 1, .mods_min = 5}, "0.01% chance of 5 Mods");
    is({.boss = 5}, "Bosses drop a coloured weapon");
    is({.boss = 3, .flags = bound}, "Colours are bound to the level player 1 plays at\nBosses drop a coloured weapon");
    is({.party = 100}, "Party EXP +100% for each further player");
    // The engine's limit for both EXP rates together, only where a party of four passes it.
    is({.exp = 400, .party = 50}, "EXP 400%\nParty EXP +50% for each further player");
    is({.exp = 401, .party = 50}, "EXP 401%\nParty EXP +50% for each further player (EXP 1000% at most)");
    const BonusRates longest{.exp = 1000, .bits = 1000, .drop = 1000, .xdata = 1000, .color = {1111, 1111, 1111, 1111, 1111}, .mods = 1111,
                             .mods_min = 2, .party = 100, .boss = 5, .flags = std::uint8_t(both | bound)};
    const auto text = event_notice(longest);
    check(longest.valid() && text.find("Purple 11.11%") != std::string::npos && text.find("Mods\nBosses") != std::string::npos, "every part has its place");
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) check(!line.empty() && line.size() <= dw4::game::kEventLineChars, "no line runs over");
    check(dw4::game::xdata_notice(40) == "X-Data +40", "a pickup under an X-Data rate");
    check(std::string_view(port_event_name(PortEvent::Kind::xdata_bonus)) == "xdata_bonus", "the pickup's event has a name");
}

} // namespace

int main() {
    try {
        off_by_default();
        combat_meter();
        flags_and_scripts();
        story_bosses();
        enemies();
        quest_goals();
        loot_boxes();
        cards_and_cap();
        observe_only();
        weapon_switches();
        pickups();
        pickups_observe_only();
        folder_notices();
        event_notices();
        std::cout << checks << " port event checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Port event test failure: " << error.what() << '\n';
        return 1;
    }
}
