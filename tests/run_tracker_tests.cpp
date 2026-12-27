// The results after a boss without an engine (src/game/run_tracker.hpp):
// the marks of the best numbers, the panel's texts, and the counting of a
// run from steps and events.
#include "run_tracker.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using namespace dw4::game;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

RunRow row(std::int64_t damage, std::int64_t defeated, std::int64_t best_hit, bool counted = true) {
    RunRow r;
    r.counted = counted;
    r.damage = damage;
    r.defeated = defeated;
    r.best_hit = best_hit;
    return r;
}

void marks() {
    RunResult result;
    result.rows = {row(4812, 31, 204), row(3697, 38, 180), row(3940, 22, 265), row(1702, 9, 112)};
    auto best = run_best(result);
    check(best.damage == 1 && best.defeated == 2 && best.best_hit == 4, "one mark in each column");
    result.rows[3].damage = 4812;
    best = run_best(result);
    check(best.damage == 9 && best.defeated == 2, "the same number twice: both");
    result.rows[1].counted = false;
    best = run_best(result);
    check(!best.damage && !best.defeated && !best.best_hit, "no comparison while a row has no numbers");
    result.rows = {row(4812, 31, 204)};
    check(!run_best(result).damage, "nothing to compare alone");
    result.rows = {row(0, 0, 0), row(0, 2, 0)};
    best = run_best(result);
    check(!best.damage && best.defeated == 2 && !best.best_hit, "nobody's nothing is the best");
}

void texts() {
    check(run_time_text(292'349) == "4:52.3" && run_time_text(0) == "0:00.0" && run_time_text(59'999) == "0:59.9" &&
              run_time_text(3'892'300) == "1:04:52.3" && run_time_text(-5) == "0:00.0",
          "a time");
    check(run_number_text(0) == "0" && run_number_text(999) == "999" && run_number_text(1000) == "1,000" && run_number_text(12'345'678) == "12,345,678" &&
              run_number_text(5'000'000'000) == "5,000,000,000",
          "a number");
    check(std::string(run_start_text(RunStart::from_start)).empty() && std::string(run_start_text(RunStart::since_joined)) == "Since you joined" &&
              std::string(run_start_text(RunStart::not_from_start)) == "Not from the start",
          "the head of a run that is not whole");
}

// ---- Counting

using Kind = dw4::engine::PortEvent::Kind;
using Event = dw4::engine::PortEvent;

Event hit(int slot, int took, int shown, const char* model = "e_goburi", bool last = false) { return {Kind::damage_dealt, slot, took, shown, model, last}; }
Event boss(const char* key, bool again = false) { return {Kind::boss_defeated, -1, 0, again ? 1 : 0, key}; }
Event quest(int number) { return {Kind::quest_done, -1, number, 0, {}}; }

RunMember member(std::uint64_t id, const char* name, bool own = false, bool here = true) {
    RunMember m;
    m.present = true;
    m.id = id;
    m.name = name;
    m.own = own;
    m.here = here;
    return m;
}

// The game as the tracker sees it: one player alone on Normal.
struct Game {
    RunTracker tracker;
    RunStep step;
    std::vector<RunResult> results;

    Game() {
        step.live = true;
        step.clean = true;
        step.members[0] = member(1, "Kim", true);
    }
    // A stage loads (some steps without a picture) and plays its first live step.
    void enter(const char* stage, bool clean = true) {
        step.stage = stage;
        ++step.visit;
        step.clean = clean;
        step.live = false;
        for (int i = 0; i < 40; ++i) one({});
        step.live = true;
        one({});
    }
    void one(std::vector<Event> events) {
        ++step.tick;
        step.now += 1.001 / 60.0;
        if (auto result = tracker.observe(step, events)) results.push_back(*result);
    }
    void play(int steps) {
        for (int i = 0; i < steps; ++i) one({});
    }
    // The only result until now; it is taken.
    RunResult take(const std::string& what) {
        check(results.size() == 1, what + ": one result, there are " + std::to_string(results.size()));
        auto result = results.front();
        results.clear();
        check(!result.rows.empty() && tracker.find(result.serial) && tracker.results().front().serial == result.serial, what + ": kept");
        return result;
    }
    void none(const std::string& what) { check(results.empty(), what + ": no result"); }
};
std::int64_t time_of(std::int64_t steps) { return steps * 1001 / 60; }

void one_dungeon() {
    RunTracker empty;
    check(!empty.observe(RunStep{}, {}) && empty.results().empty() && !empty.find(1), "nothing happened yet");

    Game game;
    game.enter("dng101b1");
    game.play(599);
    game.one({hit(0, 30, 30), hit(0, 12, 45, "e_goburi", true)});
    game.enter("dng101b2", false);
    game.one({hit(0, 80, 80, "e_blosso")});
    game.one({hit(0, 20, 99, "e_blosso", true), hit(0, 0, 99, "e_blosso")}); // (the second one meets a boss that falls)
    game.play(60);
    game.one({hit(0, 5, 5, "e_nume", true)}); // after the boss: no more part of the run
    game.play(60);
    game.none("before the death script");
    game.one({boss("blosso")});
    const auto result = game.take("Humid Cave");
    check(result.serial == 1 && result.dungeon == "dng101" && result.title == "Humid Cave" && result.difficulty == 0 && result.members == 1, "whose run");
    check(result.start == RunStart::from_start && result.moment == RunMoment::cheer, "a whole run, shown with the cheer");
    check(result.milliseconds == time_of(601 + 3), "live steps until the last blow, no loading: " + std::to_string(result.milliseconds));
    const auto& only = result.rows.at(0);
    check(result.rows.size() == 1 && only.name == "Kim" && only.slot == 0 && only.own && only.counted, "one row");
    check(only.damage == 142 && only.defeated == 2 && only.best_hit == 99, "damage is what was taken, the best hit what was shown");
    game.one({boss("blosso", true)});
    game.none("the flag set once more");
    game.play(600);
    game.enter("dng101b1", false);
    game.enter("dng101b2", false);
    game.play(100);
    game.none("walking back through a dungeon that is over");

    // Again: the way through the town with fresh flags is a new visit.
    game.enter("stagML11");
    game.play(300);
    game.step.difficulty = 2;
    game.enter("dng101b1");
    game.play(9);
    game.enter("dng101b2", false);
    game.one({hit(0, 100, 100, "e_blosso", true), boss("blosso")});
    const auto again = game.take("again");
    check(again.serial == 2 && again.start == RunStart::from_start && again.milliseconds == time_of(12) && again.difficulty == 2 &&
              again.rows.at(0).damage == 100,
          "a new run counts from nothing");
}

void starts() {
    const auto finish = [](Game& game) {
        game.one({hit(0, 1, 1, "e_mammos", true), boss("mammos")});
        return game.take("Cliff Dungeon");
    };
    { // Its flags stand: an old visit goes on.
        Game game;
        game.enter("dng102b1", false);
        check(finish(game).start == RunStart::not_from_start, "started in the middle");
    }
    { // A later floor first.
        Game game;
        game.enter("dng102b2");
        check(finish(game).start == RunStart::not_from_start, "a later floor is no start");
    }
    { // A joiner on the first floor of an old visit, and of a fresh one.
        for (const bool clean : {false, true}) {
            Game game;
            game.step.late = true;
            game.enter("dng102b1", clean);
            check(finish(game).start == RunStart::since_joined, "a joiner on the first floor");
        }
    }
    { // A save state: another visit; the run before it is gone.
        Game game;
        game.enter("dng102b1");
        game.one({hit(0, 500, 500)});
        game.step.state_loaded = true;
        game.enter("dng102b1");
        auto result = finish(game);
        check(result.start == RunStart::not_from_start && result.rows.at(0).damage == 1, "a loaded state is no start, and nothing of before counts");
        // Loaded in the field, the next dungeon is entered as ever.
        game.enter("stag0104");
        game.step.state_loaded = false;
        game.enter("dng102b1");
        check(finish(game).start == RunStart::from_start, "a dungeon entered after a state");
        // ... and a run the state leaves behind does not go on.
        game.enter("stag0104");
        game.enter("dng102b1");
        game.one({hit(0, 500, 500)});
        game.enter("stag0104");
        game.step.state_loaded = true;
        game.enter("stag0104");
        game.step.state_loaded = false;
        game.enter("dng102b1", false);
        result = finish(game);
        check(result.start == RunStart::not_from_start && result.rows.at(0).damage == 1, "a state loaded in the field ends the run");
    }
}

void visits() {
    Game game;
    // The town in between (disks bought, or everyone was down): the same visit, its time stands still.
    game.enter("dng205b1");
    game.one({hit(0, 40, 40)});
    game.play(98);
    game.enter("stagML11", false);
    game.play(5000);
    game.enter("stag0204", false);
    game.one({hit(0, 9999, 9999), boss("skulgrey")}); // (a boss of the field ends no dungeon)
    game.enter("dng205b1", false);
    game.play(99);
    game.enter("dng205b2", false);
    game.enter("dng205b3", false);
    game.one({hit(0, 60, 60, "e_anomalo", true), boss("anomalo")});
    auto result = game.take("Ancient Ruins");
    check(result.start == RunStart::from_start && result.milliseconds == time_of(203) && result.rows.at(0).damage == 100, "interrupted: one run");

    // Another dungeon ends it, the title too.
    game.enter("dng101b1");
    game.one({hit(0, 700, 700)});
    game.enter("dng102b1");
    game.enter("dng101b1", false);
    game.enter("dng101b2", false);
    game.one({hit(0, 7, 7, "e_blosso", true), boss("blosso")});
    result = game.take("Humid Cave");
    check(result.start == RunStart::not_from_start && result.rows.at(0).damage == 7, "another dungeon was entered");
    game.enter("dng101b1");
    game.one({hit(0, 700, 700)});
    game.enter("stagIS20");
    game.enter("dng101b1", false);
    game.one({hit(0, 7, 7, "e_blosso", true), boss("blosso")});
    check(game.take("after the title").rows.at(0).damage == 7, "the title ends a run");

    // A tower and its final are one run, and so are the three stages of Zone X.
    game.enter("dng103f1");
    game.one({hit(0, 10, 10)});
    game.enter("dng103f2", false);
    game.enter("stagBS01", false);
    game.one({hit(0, 90, 90, "f_apocaly", true), boss("apocaly")});
    result = game.take("Dome Base");
    check(result.dungeon == "dng103" && result.title == "Apokarimon Space" && result.start == RunStart::from_start && result.rows.at(0).damage == 100 &&
              result.moment == RunMoment::cheer,
          "a tower into its final");
    game.enter("stagBS04");
    game.one({hit(0, 10, 10, "f_devl1", true)});
    game.enter("stagBS05");
    game.one({hit(0, 10, 10, "f_devl22", true)});
    game.enter("stagBS06");
    game.play(9);
    game.one({hit(0, 10, 10, "f_devl3", true)});
    game.play(50);
    game.one({boss("devl3")});
    result = game.take("Zone X");
    check(result.dungeon == "zone_x" && result.start == RunStart::from_start && result.rows.at(0).damage == 30 && result.rows.at(0).defeated == 3 &&
              result.milliseconds == time_of(2 + 2 + 11),
          "Daemon in three stages");

    // Three bosses in one stage: the last one's last blow.
    game.enter("dng308b1");
    game.enter("dng308b3", false);
    for (int i = 0; i < 3; ++i) {
        game.play(9);
        game.one({hit(0, 50, 50, "e_mecha4", true)});
    }
    game.play(100);
    game.one({boss("mecha4")});
    result = game.take("Vine Tunnel");
    check(result.milliseconds == time_of(1 + 1 + 30) && result.rows.at(0).defeated == 3, "three Mecha Rogue 04");
    // No blow of a player's (a script, poison): it ends where the engine says so.
    game.enter("dng309b1");
    game.play(10);
    game.one({hit(0, 5, 5, "e_nume", true)});
    game.play(10);
    game.one({boss("diabolo")});
    check(game.take("Vein").milliseconds == time_of(23), "without a last blow");
    // Numbers above 32 bits.
    game.enter("dng411b1");
    for (int i = 0; i < 5; ++i) game.one({hit(0, 1'000'000'000, 1'000'000'000)});
    game.one({boss("mecha5")});
    check(game.take("Mecha Nest").rows.at(0).damage == 5'000'000'000, "large numbers");
    // A timed run of its own fills the panel itself.
    game.enter("dng412b1");
    game.step.silent = true;
    game.one({hit(0, 5, 5, "e_ldknight", true), boss("ldknight")});
    game.none("silent");
    game.step.silent = false;
}

void quests() {
    Game game;
    const struct {
        const char* first;
        const char* last;
        const char* key;
        int number;
        const char* title;
    } fights[] = {{"dngq4b1h", "dngq4b2h", "anomalo", 4, "Captive Dungeon"}, {"dngq7b1e", "dngq7b2e", "tonogeko", 7, "Item Road"},
                  {"dngq8b1e", "dngq8b3v", "ldknight", 8, "Cursed Dungeon"}};
    for (const auto& fight : fights) {
        game.enter("stagML11");
        game.enter(fight.first);
        game.enter(fight.last, false);
        game.one({hit(0, 5, 5, ("e_" + std::string(fight.key)).c_str(), true)});
        game.play(100);
        game.one({boss(fight.key), quest(fight.number)});
        const auto result = game.take(fight.title);
        check(result.title == fight.title && result.start == RunStart::from_start && result.moment == RunMoment::after_message, "after the message window");
    }
    // Quest 1 has the original's own clock, which stands a second after the event.
    game.enter("stagML11");
    game.enter("dngq1b1e");
    game.play(500);
    game.enter("dngq1b2e", false);
    game.step.quest_seconds = 290;
    game.one({hit(0, 5, 5, "e_mammos", true)});
    game.play(96);
    game.step.quest_seconds = 292;
    game.one({boss("mammos"), quest(1)});
    game.play(30);
    game.none("the clock runs on");
    game.step.quest_seconds = 293;
    game.play(120);
    auto result = game.take("Barbarian Cave");
    check(result.milliseconds == 293'000 && result.moment == RunMoment::after_message && result.rows.at(0).defeated == 1, "the clock on the screen");
    // ... also when the stage changes meanwhile.
    game.enter("stagML11");
    game.enter("dngq1b1e");
    game.step.quest_seconds = 7;
    game.one({boss("mammos")});
    game.enter("stagML11");
    check(game.take("Barbarian Cave, left").milliseconds == 7'000, "not lost");
    game.step.quest_seconds = -1;
    // Quests 3 and 6 end on the way out.
    for (const auto& [stage, number, title] : {std::tuple{"dngq3b1e", 3, "Forbidden Shrine"}, std::tuple{"dngq6b01", 6, "Dungeon of Doom"}}) {
        game.enter("stagML11");
        game.enter(stage);
        game.play(58);
        game.one({hit(0, 5, 5, "e_nume", true), quest(number)});
        game.enter("stagML11");
        result = game.take(title);
        check(result.title == title && result.moment == RunMoment::lobby && result.milliseconds == time_of(60) && result.start == RunStart::from_start, title);
    }
    // The town's quest dungeon again, its flags fresh: a new run, though the last one never ended.
    game.enter("dngq6b01");
    game.play(500);
    game.enter("stagML11");
    game.enter("dngq6b01");
    game.play(8);
    game.one({quest(6)});
    check(game.take("again").milliseconds == time_of(10), "taken again");
    // Quests 2 and 5 have no end that counts.
    for (const auto& [stage, number] : {std::pair{"dngq2b1e", 2}, std::pair{"dngq5b1v", 5}}) {
        game.enter(stage);
        game.one({hit(0, 5, 5, "e_nume", true)});
        game.one({quest(number)});
        game.enter("stagML11");
        game.none("a quest without an end");
    }
}

void whose_row() {
    const auto group = [](Game& game) {
        game.step.members = {member(11, "Kim", true), member(12, "Lee"), member(13, "Sam"), member(14, "Rin")};
    };
    { // Four from the first step to the last.
        Game game;
        group(game);
        game.enter("dng101b1");
        game.one({hit(0, 1, 1), hit(1, 20, 20), hit(2, 300, 300), hit(3, 4000, 4000)});
        game.enter("dng101b2", false);
        game.one({hit(2, 5, 7, "e_blosso", true), boss("blosso")});
        const auto result = game.take("four");
        check(result.rows.size() == 4 && result.members == 4 && result.rows[0].own && !result.rows[1].own, "four rows in the HUD's order");
        check(result.rows[1].name == "Lee" && result.rows[1].damage == 20 && result.rows[2].damage == 305 && result.rows[3].damage == 4000 &&
                  result.rows[2].defeated == 1,
              "each their own");
        check(run_best(result).damage == 8 && run_best(result).defeated == 4, "all counted, so the best are marked");
    }
    { // Split over two floors and together again: the own row, a dash for the others who were away.
        Game game;
        group(game);
        game.enter("dng101b1");
        game.one({hit(0, 1, 1), hit(1, 20, 20), hit(2, 300, 300)});
        game.step.members[1].here = false;
        game.play(5);
        game.step.members[1].here = true;
        game.enter("dng101b2", false);
        game.one({hit(1, 5, 5, "e_blosso", true), boss("blosso")});
        const auto result = game.take("split");
        check(result.rows.size() == 4 && result.rows[0].counted && result.rows[0].damage == 1 && !result.rows[1].counted && result.rows[1].damage == 0 &&
                  result.rows[1].defeated == 0 && result.rows[1].best_hit == 0 && result.rows[2].counted,
              "who was elsewhere has a dash, never half a number");
        check(!run_best(result).damage, "nothing is marked beside a dash");
    }
    { // Still on another floor when the boss falls: named, with a dash.
        Game game;
        group(game);
        game.step.members[2].here = false;
        game.enter("dng101b1");
        game.one({hit(2, 9, 9)}); // (another floor's hits are never seen; no slot of this stage)
        game.one({boss("blosso")});
        const auto result = game.take("elsewhere");
        check(result.rows.size() == 4 && !result.rows[2].counted && result.rows[2].name == "Sam" && result.members == 4, "whoever fights is named");
    }
    { // Who left has no row; who came later has a dash; the slot's next owner takes nothing over.
        Game game;
        group(game);
        game.enter("dng101b1");
        game.one({hit(1, 20, 20), hit(3, 40, 40)});
        game.step.members[1] = {};
        game.step.members[3] = {};
        game.play(5);
        game.step.members[3] = member(15, "Uma");
        game.play(5);
        game.one({hit(3, 4, 4)});
        game.one({hit(0, 5, 5, "e_blosso", true), boss("blosso")});
        const auto result = game.take("changes");
        check(result.rows.size() == 3 && result.rows[1].name == "Sam" && result.rows[1].counted && result.rows[2].name == "Uma" && result.rows[2].slot == 3 &&
                  !result.rows[2].counted && result.members == 4,
              "numbers belong to a member, the size is the most at once");
    }
    { // The same one back again: some of it was not seen.
        Game game;
        group(game);
        game.enter("dng101b1");
        const auto lee = game.step.members[1];
        game.step.members[1] = {};
        game.play(5);
        game.step.members[1] = lee;
        game.one({hit(0, 5, 5, "e_blosso", true), boss("blosso")});
        const auto result = game.take("back");
        check(result.rows.size() == 4 && !result.rows[1].counted && result.rows[1].name == "Lee", "back again: one row, a dash");
    }
    { // A joiner: all of them from the own first step on.
        Game game;
        group(game);
        game.step.late = true;
        game.enter("dng101b1", false);
        game.one({hit(1, 20, 20)});
        game.step.late = false;
        game.enter("dng101b2", false);
        game.one({hit(0, 5, 5, "e_blosso", true), boss("blosso")});
        const auto result = game.take("joined");
        check(result.start == RunStart::since_joined && result.rows[1].counted && result.rows[1].damage == 20, "since this machine joined, all were seen");
    }
    { // Late on the second floor: the others began there alone.
        Game game;
        group(game);
        game.enter("dng101b1");
        game.step.late = true;
        game.enter("dng101b2", false);
        game.one({hit(0, 5, 5, "e_blosso", true), boss("blosso")});
        const auto result = game.take("late floor");
        check(result.start == RunStart::from_start && result.rows[0].counted && !result.rows[1].counted, "late on a later floor");
    }
    { // The group fights on while a member is on its way to the next floor: that time is the run's, too, but never more than the floor is old.
        for (const auto& [away, old, more] : {std::tuple{25.0, 9000, 1538}, std::tuple{25.0, 600, 600}, std::tuple{0.0, 9000, 40}}) {
            Game game;
            group(game);
            game.enter("dng101b1");
            game.play(599);
            game.step.late = true;
            game.step.late_tick = old;
            game.step.now += away;
            game.enter("dng101b2", false);
            game.one({hit(0, 5, 5, "e_blosso", true), boss("blosso")});
            const auto result = game.take("late floor's time");
            check(result.ranked && std::abs(result.milliseconds - time_of(600 + more + 2)) <= 17,
                  "away " + std::to_string(away) + " s on a floor of " + std::to_string(old) + " steps: " + std::to_string(result.milliseconds));
        }
    }
    { // The first floor of a run that is not from the start counts from the own first step.
        Game game;
        group(game);
        game.enter("stagML11");
        game.step.late = true;
        game.step.late_tick = 9000;
        game.step.now += 25.0;
        game.enter("dng101b1", false);
        game.one({hit(0, 5, 5, "e_blosso", true), boss("blosso")});
        check(game.take("a joiner's time").milliseconds == time_of(2), "a joiner's own time");
    }
    { // A catch-up: ticks without events. The time is true, the own row too, the others' are not. (It stays in its visit: run_step_tests.cpp.)
        Game game;
        group(game);
        game.enter("dng101b1");
        game.one({hit(0, 10, 10), hit(1, 20, 20)});
        game.step.tick += 100;
        game.one({hit(0, 5, 5, "e_blosso", true), boss("blosso")});
        const auto result = game.take("catch-up");
        check(result.milliseconds == time_of(103) && result.rows[0].counted && result.rows[0].damage == 15 && !result.rows[1].counted, "a catch-up");
    }
    { // Names and ids that come a little later than the member, and the own new id after the server started again.
        Game game;
        group(game);
        game.step.members[1] = member(0, "Player 2");
        game.enter("dng101b1");
        game.one({hit(1, 20, 20)});
        game.step.members[1] = member(12, "Lee");
        game.step.members[0].id = 77;
        game.one({hit(1, 20, 20), hit(0, 3, 3)});
        game.step.members[1] = member(0, "");
        game.one({hit(1, 2, 2)});
        game.one({hit(0, 5, 5, "e_blosso", true), boss("blosso")});
        const auto result = game.take("names");
        check(result.rows.size() == 4 && result.rows[1].name == "Lee" && result.rows[1].counted && result.rows[1].damage == 42, "named later, one row");
        check(result.rows[0].own && result.rows[0].damage == 8, "the own row under a new id");
    }
    { // One screen: a second player joins in the middle; both are this machine's.
        Game game;
        game.enter("dng101b1");
        game.one({hit(0, 10, 10)});
        game.step.members[1] = member(2, "Lee", true);
        game.one({hit(1, 7, 7)});
        game.one({hit(1, 5, 5, "e_blosso", true), boss("blosso")});
        const auto result = game.take("couch");
        check(result.rows.size() == 2 && result.rows[1].counted && result.rows[1].damage == 12 && result.rows[1].own && result.members == 2, "a couch player");
    }
    { // Alone on the first floor, then a guest in a group's dungeon: the host has the slot this player had, and its name comes some steps later.
        for (const int nameless : {0, 5}) {
            Game game;
            game.step.members[0] = member(2, "Lee", true);
            game.enter("dng101b1");
            game.one({hit(0, 10, 10)});
            game.step.late = true;
            game.step.members[0] = nameless ? member(0, "SaveK") : member(1, "Kim");
            game.step.members[1] = member(2, "Lee", true);
            game.enter("dng101b2", false);
            game.play(nameless);
            game.one({hit(0, 300, 300), hit(1, 7, 7)});
            game.step.members[0] = member(1, "Kim");
            game.play(5);
            game.one({hit(1, 40, 40, "e_blosso", true), boss("blosso")});
            const auto result = game.take("a guest");
            const std::string what = "the host named after " + std::to_string(nameless) + " steps: ";
            check(result.rows.size() == 2 && result.members == 2, what + "two rows");
            check(result.rows[1].own && result.rows[1].name == "Lee" && result.rows[1].counted && result.rows[1].damage == 57 && result.rows[1].defeated == 1,
                  what + "the own row is right");
            check(!result.rows[0].own && result.rows[0].name == "Kim" && !result.rows[0].counted && result.rows[0].damage == 0, what + "the host's is a dash");
        }
    }
    { // The own dungeon's first floor, then along into a friend's dungeon that runs already: their run, seen since the join.
        Game game;
        game.step.story = 11;
        game.step.members[0] = member(2, "Lee", true);
        game.enter("dng101b1");
        game.play(98);
        game.one({hit(0, 700, 700)});
        game.step.story = 12;
        game.step.late = true;
        game.step.members[0] = member(0, "SaveK");
        game.step.members[1] = member(2, "Lee", true);
        game.enter("dng101b2", false);
        game.play(4);
        game.step.members[0] = member(1, "Kim");
        game.play(4);
        game.one({hit(0, 300, 300), hit(1, 40, 40, "e_blosso", true), boss("blosso")});
        const auto result = game.take("along");
        check(result.start == RunStart::since_joined && result.milliseconds == time_of(10), "the time counts from the join, and the panel says so");
        check(result.rows.size() == 2 && result.rows[1].own && result.rows[1].counted && result.rows[1].damage == 40, "the own row from the join on");
        check(result.rows[0].name == "Kim" && result.rows[0].counted && result.rows[0].damage == 300, "the host's too: nothing of it was missed");
    }
    { // The server started again and gives its ids anew: this player's is the one the other had.
        Game game;
        game.step.members = {member(2, "Kim", true), member(1, "Lee"), {}, {}};
        game.enter("dng101b1");
        game.one({hit(0, 10, 10), hit(1, 300, 300)});
        game.step.members = {member(1, "Kim", true), {}, {}, {}};
        game.one({hit(0, 7, 7)});
        game.step.members[1] = member(2, "Lee");
        game.one({hit(1, 5, 5)});
        game.one({hit(0, 5, 5, "e_blosso", true), boss("blosso")});
        const auto result = game.take("ids given anew");
        check(result.rows.size() == 2 && result.rows[0].own && result.rows[0].name == "Kim" && result.rows[0].counted && result.rows[0].damage == 22,
              "the own row never takes another's numbers");
        check(!result.rows[1].own && result.rows[1].name == "Lee" && !result.rows[1].counted, "nor the other way round");
    }
    { // The own old visit, then a friend's dungeon of the same name: another story, another run.
        Game game;
        game.step.story = 11;
        game.enter("dng101b1");
        game.one({hit(0, 700, 700)});
        game.enter("stagML11");
        group(game);
        game.step.story = 12;
        game.enter("dng101b1", false);
        game.one({hit(0, 5, 5, "e_blosso", true), boss("blosso")});
        auto result = game.take("a friend's");
        check(result.start == RunStart::not_from_start && result.rows[0].damage == 5, "nothing of the own visit");
        // The own instance falls apart between two floors: the run goes on.
        game.enter("stagML11");
        game.enter("dng101b1");
        game.one({hit(0, 100, 100)});
        game.step.story = 11;
        game.step.members[1] = game.step.members[2] = game.step.members[3] = {};
        game.enter("dng101b2", false);
        game.one({hit(0, 5, 5, "e_blosso", true), boss("blosso")});
        result = game.take("apart");
        check(result.start == RunStart::from_start && result.rows.size() == 1 && result.rows[0].damage == 105 && result.members == 4, "alone to the end");
    }
}

// Whose time may be a best one (RunResult::ranked), and with what it was played.
void ranked() {
    const auto finish = [](Game& game) {
        game.enter("dng101b2", false);
        game.one({hit(0, 5, 5, "e_blosso", true)});
        game.play(100);
        game.one({boss("blosso")});
        return game.take("Humid Cave");
    };
    {
        Game game;
        game.enter("dng101b1");
        const auto result = finish(game);
        check(result.ranked && !result.randomizer && !result.new_best, "a whole run");
        game.enter("stagML11");
        game.enter("dng101b1");
        check(finish(game).ranked, "the way there does not count, the next visit is a new run");
    }
    { // A change across floors prevents ranking, even when changed back.
        Game game;
        game.step.rules = kRunRules;
        game.enter("dng101b1");
        const auto modern = finish(game);
        check(modern.ranked && modern.rules == kRunRules && game.tracker.active_rules() == kRunRules, "the current fights");
        game.enter("stagML11");
        game.enter("dng101b1");
        game.step.rules = kOriginalRunRules;
        game.play(1);
        game.step.rules = kRunRules;
        const auto changed = finish(game);
        check(!changed.ranked && changed.rules == kRunRules, "a mixed run has a result, never a record");
        game.enter("stagML11");
        game.step.rules = kOriginalRunRules;
        game.enter("dng101b1");
        game.step.rules = kRunRules;
        const auto across = finish(game);
        check(!across.ranked && across.rules == kOriginalRunRules, "the starting rules stay on a mixed run");
    }
    { // Town or field in between: never, however it goes on.
        for (const char* outside : {"stagML11", "stag0104"}) {
            Game game;
            game.enter("dng101b1");
            game.enter(outside, false);
            game.enter("dng101b1", false);
            const auto result = finish(game);
            check(!result.ranked && result.start == RunStart::from_start, "a run that left the dungeon");
            game.enter("stagML11");
            game.enter("dng101b1");
            check(finish(game).ranked, "a new visit starts anew");
        }
    }
    { // The middle of an old visit, a joiner, a save state.
        Game old, late, state;
        old.enter("dng101b1", false);
        check(!finish(old).ranked, "an old visit");
        late.step.late = true;
        late.enter("dng101b1");
        check(!finish(late).ranked, "a joiner");
        state.step.state_loaded = true;
        state.enter("dng101b1");
        state.step.state_loaded = false;
        check(!finish(state).ranked, "a loaded save state");
    }
    { // One step with cheats on the first floor.
        Game game;
        game.enter("dng101b1");
        game.step.assisted = true;
        game.one({});
        game.step.assisted = false;
        game.play(50);
        check(!finish(game).ranked, "cheats count for the whole run");
    }
    { // After the last blow it is over.
        Game game;
        game.enter("dng101b1");
        game.enter("dng101b2", false);
        game.one({hit(0, 5, 5, "e_blosso", true)});
        game.step.assisted = true;
        game.play(10);
        game.one({boss("blosso")});
        check(game.take("over").ranked, "what comes after the last blow is no part of the run");
    }
    { // An administrator's help, to anybody of the group; what was done before the run is none.
        Game game;
        game.step.staff_ops = {7, 9};
        game.enter("dng101b1");
        check(finish(game).ranked, "help before the run");
        game.enter("stagML11");
        game.enter("dng101b1");
        game.step.staff_ops = {9, 12};
        game.one({});
        game.step.staff_ops = {};
        check(!finish(game).ranked, "help in the run");
        game.enter("stagML11");
        game.enter("dng101b1");
        check(finish(game).ranked, "the next one is without");
    }
    { // The randomizer, on for a while only.
        Game game;
        game.enter("dng101b1");
        game.step.randomizer = true;
        game.one({});
        game.step.randomizer = false;
        const auto result = finish(game);
        check(result.ranked && result.randomizer, "a randomizer run");
    }
}

// What the machines of a group tell each other.
void totals() {
    const auto play = [](std::uint64_t own, bool split) {
        Game game;
        game.step.members = {member(11, "Kim", own == 11), member(12, "Lee", own == 12), {}, {}};
        game.enter("dng101b1");
        if (split) game.step.members[own == 11 ? 1 : 0].here = false;
        game.one({hit(own == 11 ? 0 : 1, int(own) * 10, int(own))});
        game.play(own == 11 ? 0 : 7);
        game.step.members[0].here = game.step.members[1].here = true;
        game.enter("dng101b2", false);
        game.one({hit(0, 5, 5, "e_blosso", true), boss("blosso")});
        return game.take("a member's own game");
    };
    auto kim = play(11, true);
    const auto lee = play(12, true);
    const auto sent = own_totals(lee);
    check(sent && sent->member == 12 && sent->dungeon == "dng101" && sent->from_start && sent->members == 2 && sent->damage == 120 && sent->defeated == 0 &&
              sent->best_hit == 12 && time_of(sent->steps) == lee.milliseconds,
          "the own row and the own clock");
    check(!kim.rows[1].counted && kim.milliseconds < lee.milliseconds, "they were apart");
    check(take_totals(kim, *sent) && kim.rows[1].counted && kim.rows[1].damage == 120 && kim.rows[1].best_hit == 12 && kim.rows[0].damage == 115,
          "their own count wins, for their row alone");
    check(kim.milliseconds == lee.milliseconds && run_best(kim).damage == 2, "the longest clock, and the best are marked");
    const auto before = kim;
    auto wrong = *sent;
    wrong.dungeon = "dng102";
    check(!take_totals(kim, wrong), "another dungeon's");
    wrong = *sent;
    wrong.member = 99;
    check(!take_totals(kim, wrong), "nobody of the run");
    wrong.member = 11;
    check(!take_totals(kim, wrong) && kim.rows == before.rows && kim.milliseconds == before.milliseconds, "never the own row");
    for (const std::int64_t steps : {1, 2, 59, 60, 61, 17521, 1'000'003}) {
        RunResult result;
        result.rows = {{"Kim", 0, true, true, 1, 1, 1, 11}};
        result.milliseconds = time_of(steps);
        check(own_totals(result)->steps == steps, "the steps behind a time");
    }
    RunResult couch;
    couch.rows = {{"Kim", 0, true, true, 1, 1, 1, 1}, {"Lee", 1, true, true, 1, 1, 1, 2}};
    check(!own_totals(couch) && !own_totals(RunResult{}), "several players on one machine tell nobody");

    // Who joined later: the table is the whole run's as soon as somebody who
    // saw all of it tells, whoever tells first; a member who tells nothing
    // (an older game) has only been seen since then.
    for (const bool host_first : {true, false}) {
        RunResult late;
        late.dungeon = "dng101";
        late.start = RunStart::since_joined;
        late.milliseconds = time_of(600);
        late.rows = {{"Kim", 0, false, true, 50, 1, 9, 11}, {"Lee", 1, true, true, 40, 2, 8, 12, true}, {"Sam", 2, false, true, 30, 3, 7, 13}, {"Rin", 3, false, false, 0, 0, 0, 14}};
        const RunTotals host{11, "dng101", 3600, true, 4, 500, 10, 99}, other{14, "dng101", 300, false, 4, 5, 0, 5};
        check(take_totals(late, host_first ? host : other), "the first row");
        check(host_first || (late.start == RunStart::since_joined && !joined_later(late, late.rows[1]) && !joined_later(late, late.rows[3])), "nobody saw all of it yet");
        check(take_totals(late, host_first ? other : host), "the second row");
        check(late.start == RunStart::from_start && late.milliseconds == time_of(3600) && late.rows[0].damage == 500 && !joined_later(late, late.rows[0]),
              "the host's whole run and time");
        check(joined_later(late, late.rows[1]) && late.rows[1].damage == 40, "the own row stays, joined later");
        check(!late.rows[2].counted && late.rows[2].damage == 0 && !joined_later(late, late.rows[2]), "an older game's member: what was seen since is not the run");
        check(late.rows[3].counted && late.rows[3].damage == 5 && joined_later(late, late.rows[3]), "another who joined later");
        check(run_best(late).damage == 0, "no half comparison");
    }
    { // A host in an old visit, 45 minutes in, and a friend for the last three: "since you joined" stays what was counted since then.
        RunResult friends;
        friends.dungeon = "dng101";
        friends.start = RunStart::since_joined;
        friends.milliseconds = time_of(10800);
        friends.rows = {{"Kim", 0, false, true, 50, 1, 9, 11}, {"Lee", 1, true, true, 40, 2, 8, 12, true}};
        check(take_totals(friends, {11, "dng101", 161838, false, 2, 90000, 400, 999}), "the host's row");
        check(friends.start == RunStart::since_joined && friends.milliseconds == time_of(10800), "the time since the join: " + run_time_text(friends.milliseconds));
        check(friends.rows[0].counted && friends.rows[0].damage == 50 && run_best(friends).damage == 1 && !joined_later(friends, friends.rows[0]),
              "and the numbers since then");
        // The host's own table: the friend came later, one who was there all the time did not.
        RunResult hosts;
        hosts.dungeon = "dng101";
        hosts.start = RunStart::not_from_start;
        hosts.milliseconds = time_of(161838);
        hosts.rows = {{"Kim", 0, true, true, 90000, 400, 999, 11}, {"Lee", 1, false, false, 0, 0, 0, 12}, {"Sam", 2, false, true, 70, 1, 5, 13}};
        check(take_totals(hosts, {12, "dng101", 10800, false, 2, 40, 2, 8}) && take_totals(hosts, {13, "dng101", 161830, false, 2, 77, 1, 5}), "both rows");
        check(take_totals(hosts, {12, "dng101", 10800, false, 2, 40, 2, 8}), "told twice");
        check(hosts.rows[1].counted && hosts.rows[1].damage == 40 && joined_later(hosts, hosts.rows[1]) && !joined_later(hosts, hosts.rows[2]) &&
                  !joined_later(hosts, hosts.rows[0]),
              "who joined later is marked");
    }

    RunTracker tracker;
    check(!tracker.update(kim), "a result that is not kept");
    Game game;
    game.enter("dng101b1");
    game.one({boss("blosso")});
    auto result = game.take("kept");
    result.new_best = 5000;
    check(game.tracker.update(result) && game.tracker.find(result.serial)->new_best == 5000 && game.tracker.results().size() == 1, "a kept one takes more in");
}

void kept() {
    Game game;
    for (std::size_t i = 0; i < RunTracker::kKept + 5; ++i) {
        game.enter("stagML11");
        game.enter("dng101b1");
        game.one({hit(0, int(i) + 1, 1), boss("blosso")});
    }
    const auto& all = game.tracker.results();
    check(all.size() == RunTracker::kKept && game.results.size() == RunTracker::kKept + 5, "fifty are kept");
    check(all.front().serial == RunTracker::kKept + 5 && all.back().serial == 6 && !game.tracker.find(5) && game.tracker.find(6), "the newest first");
}

} // namespace

int main() {
    try {
        marks();
        texts();
        one_dungeon();
        starts();
        visits();
        quests();
        whose_row();
        ranked();
        totals();
        kept();
        std::cout << "run_tracker: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "run_tracker: " << error.what() << '\n';
        return 1;
    }
}
