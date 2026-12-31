// Local achievements: the rule list, the profile file, and the tracker's
// rules and gates (cheats, rebalancing, save states, tests and bots, the
// randomizer's own category) on synthetic steps and engine events; what it
// reads from the engine's player; the online catalogue against
// data/online/achievements.json (argument 1) and the rules of online rooms
// (own slot, owner, "was there").
// `dw4_achievements_tests --export FILE` writes the catalogue file.
#include "achievements.hpp"
#include "digifarm.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/timed_run.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace dw4::game;
using dw4::engine::PortEvent;
namespace extra_forms = dw4::engine::extra_forms;
using Kind = PortEvent::Kind;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

AchievementStep live_step(std::uint64_t serial = 1) {
    AchievementStep step;
    step.stage = "stag0101";
    step.live = true;
    step.stage_serial = serial;
    auto& p = step.players[0];
    p.joined = true;
    p.local = true;
    p.unique = 0x1234;
    p.level = 1;
    p.hp = p.max_hp = 100;
    p.forms[0] = true;
    return step;
}

bool has(const std::vector<AchievementUnlock>& unlocks, const char* id) {
    for (const auto& u : unlocks)
        if (u.def && std::string(u.def->id) == id) return true;
    return false;
}

PortEvent boss(const char* key, int difficulty = 0, int again = 0) { return {Kind::boss_defeated, -1, difficulty, again, key}; }

// One open step of the tracker with these events.
std::vector<AchievementUnlock> see(AchievementTracker& tracker, const AchievementStep& step, std::initializer_list<PortEvent> events = {},
                                   bool randomizer = false) {
    return tracker.observe(step, std::vector<PortEvent>(events), AchievementGate::open, randomizer, 1);
}

void rule_list() {
    const auto list = achievement_list();
    check(list.size() == 126, "126 achievements: " + std::to_string(list.size()));
    std::set<std::string> ids, titles, hidden;
    for (const auto& def : list) {
        check(ids.insert(def.id).second, std::string("unique id ") + def.id);
        check(titles.insert(def.title).second, std::string("unique title ") + def.title);
        check(*def.title && *def.description, "title and description");
        // The menus' and the website's room for them.
        check(std::string_view(def.id).size() <= 19 && std::string_view(def.title).size() <= 27 && std::string_view(def.description).size() <= 78,
              std::string("short enough: ") + def.id);
        if (def.hidden) hidden.insert(def.id);
        for (const char* c = def.id; *c; ++c) check((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_', "id characters");
        check((def.stat == nullptr) == (def.goal == 0), std::string("a counter has a goal: ") + def.id);
        check(find_achievement(def.id) == &def, "lookup");
    }
    check(!find_achievement("nope"), "unknown id");
    check(!find_achievement("lv_999"), "a retired id");
    check(hidden == std::set<std::string>{"defeats_100", "folder_full"}, "two hidden ones");
    // The groups stay together, in the menus' order.
    for (std::size_t i = 1; i < list.size(); ++i) check(list[i - 1].category <= list[i].category, std::string("in its group: ") + list[i].id);
    check(std::string(achievement_category_name(AchievementCategory::equipment)) == "Equipment" &&
              std::string(achievement_category_key(AchievementCategory::equipment)) == "equipment",
          "the group of weapons, fusions and loot boxes");
    check(std::string(achievement_category_name(AchievementCategory::multiplayer)) == "Together", "category names");
}

void profile_file() {
    AchievementProfile profile;
    profile.unlocked["boss_first"] = 1761700000;
    profile.unlocked_randomizer["kills_100"] = 1761700001;
    profile.stats["kills"] = 123;
    profile.characters[0xDEADBEEF] = {5000, 2, true, false, true, true};
    const auto text = profile.serialize();
    const auto back = AchievementProfile::parse(text);
    check(back.has_value(), "parses its own text");
    check(back->unlocked == profile.unlocked && back->unlocked_randomizer == profile.unlocked_randomizer && back->stats == profile.stats,
          "unlocks and stats round trip");
    const auto& c = back->characters.at(0xDEADBEEF);
    check(c.play_frames == 5000 && c.defeats == 2 && c.from_start && !c.assisted && c.coop_very_hard && c.beyond_rookie, "characters round trip");
    check(!AchievementProfile::parse("garbage\nunlock boss_first 1\n"), "a foreign file is refused");
    const auto lenient = AchievementProfile::parse("DW4PROFILE 1\nunlock no_such_id 5\nunlock boss_first 9\nwhatever\nstat x\nchar 1 2\n");
    check(lenient && lenient->unlocked.size() == 2 && lenient->unlocked.at("boss_first") == 9 && lenient->unlocked.at("no_such_id") == 5 &&
              lenient->characters.empty() && lenient->stats.empty(),
          "broken lines are skipped, an unlock of a newer game is kept");
    // An older game writes back what a newer one saved: the unlocks (some of
    // their events do not happen twice), the counters, whole lines.
    const std::string newer = "DW4PROFILE 1\nunlock a_later_one 7\nunlock boss_first 9\nunlock_randomizer a_later_one 8\nstat later_counter 3\n"
                              "later kind of line\nend\n";
    const auto kept = AchievementProfile::parse(newer);
    check(kept && kept->serialize() == newer, "a newer game's file comes back as it was");
    check(AchievementProfile::parse("DW4PROFILE 1\r\nlater kind\r\nend\r\n")->serialize() == "DW4PROFILE 1\nlater kind\nend\n", "CR LF");
    check(AchievementProfile::parse("DW4PROFILE 1\nunlock ../odd 5\nunlock Upper 5\nunlock boss_first\n")->unlocked.empty(), "no id, no unlock");
    const auto folder = std::filesystem::temp_directory_path() / ("dw4_profile_test_" + std::to_string(std::rand()));
    const auto file = folder / "saves" / "profile.dat";
    check(profile.save(file), "saved");
    auto loaded = AchievementProfile::load(file);
    check(loaded && loaded->stats.at("kills") == 123, "loaded");
    loaded->stats["kills"] = 124;
    check(loaded->save(file), "saved again");
    auto backup = file;
    backup += ".bak";
    check(std::filesystem::exists(backup) && AchievementProfile::load(backup)->stats.at("kills") == 123, "the previous file kept as .bak");
    check(AchievementProfile::load(file)->stats.at("kills") == 124, "the new values");
    // A profile cut short never replaces the last good .bak.
    {
        auto cut = loaded->serialize();
        cut.resize(cut.size() - 6);
        std::ofstream(file, std::ios::binary | std::ios::trunc) << cut;
    }
    loaded->stats["kills"] = 125;
    check(loaded->save(file), "saved over a cut file");
    check(AchievementProfile::load(backup)->stats.at("kills") == 123 && AchievementProfile::load(file)->stats.at("kills") == 125,
          "the good .bak stays");
    check(!AchievementProfile::load(folder / "missing.dat"), "a missing file");
    std::error_code error;
    std::filesystem::remove_all(folder, error);
}

void bosses_and_gates() {
    AchievementTracker tracker;
    auto step = live_step();
    auto unlocks = tracker.observe(step, {}, AchievementGate::open, false, 100);
    check(unlocks.empty(), "nothing yet");
    const PortEvent apocalymon[] = {boss("apocaly")};
    unlocks = tracker.observe(step, apocalymon, AchievementGate::cheats, false, 101);
    check(unlocks.empty() && !tracker.unlocked("story_apocalymon"), "cheats: no unlock");
    unlocks = tracker.observe(step, apocalymon, AchievementGate::open, true, 102);
    check(has(unlocks, "story_apocalymon") && unlocks.front().randomizer, "the randomizer's own category");
    check(tracker.unlocked("story_apocalymon", true) && !tracker.unlocked("story_apocalymon"), "kept apart");
    step.stage_serial = 2; // (a boss counts once per stage visit)
    unlocks = tracker.observe(step, apocalymon, AchievementGate::open, false, 103);
    check(has(unlocks, "story_apocalymon") && has(unlocks, "boss_first") && has(unlocks, "nodmg_boss") && has(unlocks, "lowlevel_apocalymon"),
          "the boss, the first boss, no damage, the low level");
    check(tracker.profile().unlocked.at("story_apocalymon") == 103, "the unlock time");
    step.stage_serial = 3;
    unlocks = tracker.observe(step, apocalymon, AchievementGate::open, false, 104);
    check(unlocks.empty(), "unlocks only once");
    for (const auto gate : {AchievementGate::disabled, AchievementGate::test_run, AchievementGate::bot, AchievementGate::replay,
                            AchievementGate::save_state, AchievementGate::rebalancing}) {
        AchievementTracker gated;
        const PortEvent kill[] = {{Kind::enemy_defeated, 0, 3, 0, "e_goburi"}};
        check(gated.observe(step, kill, gate, false, 1).empty() && gated.profile().stat("kills") == 0, "a closed gate counts nothing");
        check(*achievement_gate_text(gate), "gate text");
    }
}

void damage_and_stages() {
    AchievementTracker tracker;
    auto step = live_step(1);
    tracker.observe(step, {}, AchievementGate::open, false, 1);
    step.players[0].hp = 80; // hit in this stage
    tracker.observe(step, {}, AchievementGate::open, false, 2);
    const PortEvent blossomon[] = {boss("blosso")};
    auto unlocks = tracker.observe(step, blossomon, AchievementGate::open, false, 3);
    check(has(unlocks, "boss_blossomon") && !has(unlocks, "nodmg_boss"), "damage taken: no flawless boss");
    // A new stage: its record starts clean (healing is no damage).
    auto next = live_step(2);
    next.players[0].hp = 80;
    tracker.observe(next, {}, AchievementGate::open, false, 4);
    next.players[0].hp = 100;
    tracker.observe(next, {}, AchievementGate::open, false, 5);
    const PortEvent skull[] = {boss("skulgrey")};
    unlocks = tracker.observe(next, skull, AchievementGate::open, false, 6);
    check(has(unlocks, "boss_skullgreymon") && has(unlocks, "nodmg_boss"), "a clean stage");
    check(tracker.profile().stat("dungeon_bosses") == 2, "two dungeon bosses");
    for (const char* key : {"mammos", "anomalo", "tonogeko", "mecha4", "diabolo", "mecha5"}) {
        const PortEvent e[] = {boss(key)};
        tracker.observe(next, e, AchievementGate::open, false, 7);
    }
    check(!tracker.unlocked("boss_dungeon_all"), "eight of nine");
    next.stage = "dng412b4";
    const PortEvent knight[] = {boss("ldknight")};
    unlocks = tracker.observe(next, knight, AchievementGate::open, false, 8);
    check(has(unlocks, "boss_dungeon_all") && has(unlocks, "story_lordknightmon"), "all nine; LordKnightmon in the Electro Mine is story");
    // Together.
    auto couch = live_step(3);
    couch.players[1] = couch.players[0];
    couch.players[1].unique = 99;
    unlocks = tracker.observe(couch, blossomon, AchievementGate::open, false, 9);
    check(has(unlocks, "mp_couch") && !has(unlocks, "mp_fullhouse"), "two players");
}

// The level sync puts a guest's HP into another bar and lets him fall with the
// host's strength: neither is damage in the stage nor a fall of his own story.
void level_sync() {
    const PortEvent blossomon[] = {boss("blosso")};
    auto guest_step = [](int hp, int max_hp, int cap, int grade) {
        auto step = live_step(1);
        auto& p = step.players[0];
        p.level = 300;
        p.hp = hp;
        p.max_hp = max_hp;
        p.level_cap = cap;
        p.grade_cap = grade;
        return step;
    };
    // From home into the stage with his own HP, lowered at his entry, and the
    // host's level goes down and up in the fight.
    for (const bool hit : {false, true}) {
        AchievementTracker tracker;
        std::int64_t now = 1;
        for (const auto& step : {guest_step(54071, 54071, 0, 0), guest_step(482, 482, 11, 10), guest_step(400, 400, 10, 10), guest_step(400, 400, 10, 9),
                                 guest_step(482, 482, 11, 10)})
            tracker.observe(step, {}, AchievementGate::open, false, now++);
        if (hit) tracker.observe(guest_step(481, 482, 11, 10), {}, AchievementGate::open, false, now++);
        const auto unlocks = tracker.observe(guest_step(482, 482, 11, 10), blossomon, AchievementGate::open, false, now);
        check(has(unlocks, "boss_blossomon") && has(unlocks, "nodmg_boss") == !hit,
              hit ? "one HP of the small bar is damage" : "another cap is no damage");
    }
    AchievementTracker tracker;
    tracker.observe(live_step(1), {}, AchievementGate::open, false, 1); // (a new character)
    const PortEvent down[] = {{Kind::player_defeated, 0, 0, 0, {}}};
    auto step = guest_step(0, 482, 11, 10);
    const auto unlocks = tracker.observe(step, down, AchievementGate::open, false, 2);
    check(has(unlocks, "first_defeat") && tracker.profile().stat("defeats") == 1 && tracker.profile().characters.at(0x1234).defeats == 0,
          "a fall while lowered counts as a defeat, not against Never Fallen");
    step.players[0].level = 11; // (the item caps for every guest: a cap, but not lowered)
    tracker.observe(step, down, AchievementGate::open, false, 3);
    check(tracker.profile().stat("defeats") == 2 && tracker.profile().characters.at(0x1234).defeats == 1, "at the cap a fall is his own");
    // Underdog and the best level go by the own level, not by the cap.
    const PortEvent apocalymon[] = {boss("apocaly")};
    AchievementTracker strong;
    check(!has(strong.observe(guest_step(482, 482, 11, 10), apocalymon, AchievementGate::open, false, 1), "lowlevel_apocalymon") &&
              strong.profile().stat("best_level") == 300,
          "level 300 lowered to 11 is no underdog");
}

void story_runs() {
    for (int attempt = 0; attempt < 9; ++attempt) {
        AchievementTracker tracker;
        auto step = live_step();
        dw4::engine::timed::State run;
        run.phase = dw4::engine::timed::Phase::summary;
        run.rules.kind = dw4::engine::timed::Kind::finals;
        run.rules.course = attempt == 4 ? 2 : 1;
        run.rules.difficulty = attempt == 8 ? 3 : attempt == 1 ? 1 : 2;
        run.falls = attempt == 2 ? 1 : 0;
        run.cleared = attempt != 5;
        run.wait = 599;
        run.invalid = attempt == 3;
        // 35,964 ticks give 599,999 ms. The next tick crosses ten minutes.
        run.ticks[0] = attempt == 0 ? 0 : attempt == 1 ? 35965 : 35964;
        step.shared_story = attempt == 7;
        observe_finals(step, run, attempt == 6);
        const auto got = see(tracker, step);
        check(has(got, "rush_finals") == (attempt < 3 || attempt == 8), "unassisted local Finals only");
        check(has(got, "rush_veryhard") == (attempt == 0 || attempt == 2), "Finals on Very Hard");
        check(has(got, "rush_no_fall") == (attempt == 0 || attempt == 1 || attempt == 8), "Finals without falls");
        check(has(got, "rush_under_ten") == (attempt == 2 || attempt == 8), "positive Finals time strictly below ten minutes");
        check(!has(got, "weekly_first") && !has(got, "weekly_ten"), "weeks belong to the server");
    }
    // Daemon can already have fallen on Very Hard. The two Ultimate challenges
    // need the entire fight, even after healing or a guest leaving mid-fight.
    for (int run = 0; run < 10; ++run) {
        const int attempt = run % 5;
        const bool randomizer = run >= 5;
        AchievementTracker tracker;
        auto step = live_step();
        step.difficulty = 3;
        if (attempt != 3) {
            step.stage = "stagbs04";
            see(tracker, step, {}, randomizer);
            if (attempt == 1) --step.players[0].hp;
            if (attempt == 2) step.online_players = 2;
            see(tracker, step, {}, randomizer);
            step.players[0].hp = 100;
            step.online_players = 1;
            ++step.stage_serial;
            step.stage = "stagbs05";
            see(tracker, step, {}, attempt == 4 ? !randomizer : randomizer);
        }
        ++step.stage_serial;
        step.stage = "stagbs06";
        see(tracker, step, {}, randomizer);
        const auto got = see(tracker, step, {boss("devl3", 3), boss("devl3", 3, 1), {Kind::story_flag, -1, 408, 1, {}}}, randomizer);
        check(has(got, "ultimate_daemon") && tracker.unlocked("ultimate_daemon", randomizer) &&
                  !tracker.unlocked("ultimate_daemon", !randomizer), "Ultimate victory in its own list");
        check(!has(got, "clear_veryhard") && !has(got, "nodmg_daemon_vh") && !has(got, "solo_veryhard") &&
                  !tracker.profile().characters.at(0x1234).coop_very_hard, "Ultimate never affects the Very Hard challenges");
        check(has(got, "ultimate_no_damage") == (attempt == 0 || attempt == 2), "damage across all phases");
        check(has(got, "ultimate_solo") == (attempt == 0 || attempt == 1), "party across all phases");
        check(tracker.profile().stat("ultimate_bosses") == 1, "one final blow");
        ++step.stage_serial;
        step.stage = "stag0101";
        see(tracker, step, {boss("apocaly", 3, 1)}, randomizer);
        check(tracker.profile().stat("ultimate_bosses") == 1, "out-of-stage bosses excluded");
    }
    // A new character (level 1, no EXP) through a clean run.
    {
        AchievementTracker tracker;
        auto step = live_step();
        tracker.observe(step, {}, AchievementGate::open, false, 1);
        check(tracker.profile().characters.at(0x1234).from_start, "tracked from the start");
        step.players[0].level = 80;
        step.players[0].exp = 999999;
        step.stage = "stagBS06";
        const PortEvent daemon[] = {boss("devl3", 0), {Kind::story_flag, -1, 406, 1, {}}};
        const auto unlocks = tracker.observe(step, daemon, AchievementGate::open, false, 2);
        for (const char* id : {"story_daemon", "clear_normal", "deathless_clear", "rookie_clear", "speed_normal", "speed_fast"})
            check(has(unlocks, id), std::string("clean run: ") + id);
        check(!has(unlocks, "solo_veryhard") && !has(unlocks, "nodmg_daemon_vh"), "not Very Hard");
    }
    // Defeated once, a mega form, a cheat once: the run achievements stay locked.
    {
        AchievementTracker tracker;
        auto step = live_step();
        tracker.observe(step, {}, AchievementGate::open, false, 1);
        const PortEvent down[] = {{Kind::player_defeated, 0, 0, 0, {}}};
        auto unlocks = tracker.observe(step, down, AchievementGate::open, false, 2);
        check(has(unlocks, "first_defeat") && tracker.profile().characters.at(0x1234).defeats == 1, "a defeat counts");
        step.players[0].species = 6;
        tracker.observe(step, {}, AchievementGate::open, false, 3);
        const PortEvent clear[] = {boss("devl3", 0)};
        unlocks = tracker.observe(step, clear, AchievementGate::open, false, 4);
        check(has(unlocks, "clear_normal") && !has(unlocks, "deathless_clear") && !has(unlocks, "rookie_clear") && has(unlocks, "speed_fast"),
              "a defeat and a mega form");
    }
    {
        AchievementTracker tracker;
        auto step = live_step();
        tracker.observe(step, {}, AchievementGate::open, false, 1);
        tracker.observe(step, {}, AchievementGate::save_state, false, 2);
        check(tracker.profile().characters.at(0x1234).assisted, "a save state marks the character");
        step.difficulty = 2;
        step.stage_serial = 9;
        const PortEvent clear[] = {boss("devl3", 2)};
        const auto unlocks = tracker.observe(step, clear, AchievementGate::open, false, 3);
        check(has(unlocks, "clear_veryhard") && has(unlocks, "nodmg_daemon_vh") && !has(unlocks, "speed_fast") && !has(unlocks, "solo_veryhard"),
              "assisted: the clear, not the run achievements");
    }
    // A character first seen in the middle of the game is not a new run.
    {
        AchievementTracker tracker;
        auto step = live_step();
        step.players[0].level = 40;
        step.players[0].exp = 5000;
        tracker.observe(step, {}, AchievementGate::open, false, 1);
        const PortEvent clear[] = {{Kind::story_flag, -1, 407, 1, {}}};
        const auto unlocks = tracker.observe(step, clear, AchievementGate::open, false, 2);
        check(has(unlocks, "clear_hard") && !has(unlocks, "deathless_clear"), "mid-game character");
    }
}

// A story boss fought again in the same story counts as a boss, not as a
// second finish; hit again while it falls it is still the same one.
void repeated_bosses() {
    AchievementTracker tracker;
    auto step = live_step(1);
    step.stage = "stagbs06";
    step.difficulty = 1;
    auto unlocks = see(tracker, step, {boss("devl3", 1), {Kind::story_flag, -1, 407, 1, {}}});
    check(has(unlocks, "story_daemon") && has(unlocks, "clear_hard") && tracker.profile().stat("bosses") == 1, "the first defeat");
    see(tracker, step, {boss("devl3", 1, 1)});
    see(tracker, step, {boss("devl3", 1, 1), boss("devl3", 1, 1)});
    check(tracker.profile().stat("bosses") == 1, "hit again while it falls: one boss");
    step.stage_serial = 2;
    see(tracker, step, {boss("devl3", 1, 1)});
    check(tracker.profile().stat("bosses") == 2, "the next visit's boss counts");
    // A profile that never saw the first defeat: the boss, not the clear.
    AchievementTracker later;
    unlocks = see(later, step, {boss("devl3", 1, 1)});
    check(has(unlocks, "story_daemon") && has(unlocks, "boss_first") && has(unlocks, "nodmg_boss") && !has(unlocks, "clear_hard") &&
              !has(unlocks, "speed_fast") && later.profile().stat("bosses") == 1,
          "fallen before in this story: no finish");
    // Two bosses of one visit are two.
    see(later, step, {boss("apocaly", 1, 1)});
    check(later.profile().stat("bosses") == 2, "another boss in the same visit");
    // At a closed gate nothing counts.
    AchievementTracker gated;
    const PortEvent again[] = {boss("luce", 1, 1)};
    gated.observe(step, again, AchievementGate::cheats, false, 1);
    check(gated.profile().stat("bosses") == 0, "a cheat: no boss");
}

// "Full Circle": the 13 bosses on Hard or higher since the title.
void full_circle() {
    const char* const dungeons[] = {"blosso", "mammos", "skulgrey", "anomalo", "tonogeko", "mecha4", "diabolo", "mecha5", "ldknight"};
    std::uint64_t serial = 100;
    // Every boss of the cycle but `except`, each in a stage of its own.
    auto cycle = [&](AchievementTracker& t, int difficulty, const std::string& except = {}) {
        std::vector<AchievementUnlock> last;
        auto step = live_step();
        step.difficulty = difficulty;
        for (const char* key : dungeons) {
            step.stage = "dng101b2";
            step.stage_serial = ++serial;
            if (key != except) last = see(t, step, {boss(key, difficulty)});
        }
        for (const char* key : {"apocaly", "belvam", "luce", "devl3"}) {
            step.stage = "stagbs01";
            step.stage_serial = ++serial;
            if (key != except) last = see(t, step, {boss(key, difficulty, 1)});
        }
        return last;
    };
    auto fall = [&](AchievementTracker& t, const char* key, const char* stage, int difficulty = 1) {
        auto step = live_step(++serial);
        step.stage = stage;
        step.difficulty = difficulty;
        return has(see(t, step, {boss(key, difficulty)}), "boss_loop_hard");
    };
    for (const int difficulty : {1, 2}) {
        AchievementTracker t;
        check(has(cycle(t, difficulty), "boss_loop_hard"), "all 13, the story's repeated ones too");
    }
    {
        AchievementTracker t;
        cycle(t, 0);
        check(!t.unlocked("boss_loop_hard"), "Normal does not count");
        check(!has(cycle(t, 1, "mammos"), "boss_loop_hard"), "12 of 13");
        check(!fall(t, "mammos", "dngq1b2e"), "a quest dungeon's Mammothmon is not the dungeon's");
        check(!fall(t, "mammos", "dng102b3", 0), "nor is one on Normal");
        check(fall(t, "mammos", "dng102b3", 2), "the 13th, on Very Hard");
    }
    // The title, a new character or a called one start over; a partner's does not.
    auto event_step = [&](const char* stage, int own_slot, std::initializer_list<PortEvent> events, AchievementGate gate) {
        return [=, &serial, list = std::vector<PortEvent>(events)](AchievementTracker& t) {
            auto step = live_step(++serial);
            step.stage = stage;
            step.own_slot = own_slot;
            t.observe(step, list, gate, false, 1);
        };
    };
    const PortEvent made{Kind::new_character, 0, 5, 0, {}}, called{Kind::character_called, 0, 5, 1, {}}, partner{Kind::character_called, 1, 6, 1, {}};
    struct {
        std::function<void(AchievementTracker&)> between;
        bool kept;
        const char* what;
    } const cases[] = {
        {event_step("stag0201", 0, {}, AchievementGate::open), true, "a walk through a field"},
        {event_step("stagml11", 0, {}, AchievementGate::cheats), true, "a stage with a cheat"},
        {event_step("stagml11", 0, {partner}, AchievementGate::open), true, "player 2 called at the call shop"},
        {event_step("stagml11", 0, {called}, AchievementGate::open), false, "player 1 called"},
        {event_step("stagml11", 0, {made}, AchievementGate::cheats), false, "a new character, whatever the gate"},
        {event_step("stagIS10", 0, {}, AchievementGate::disabled), false, "the title, whatever the gate"},
    };
    for (const auto& c : cases) {
        AchievementTracker t;
        cycle(t, 1, "luce");
        c.between(t);
        check(fall(t, "luce", "stagbs03") == c.kept, std::string("Full Circle after ") + c.what);
    }
    // A boss that fell under a cheat is missing.
    {
        AchievementTracker t;
        cycle(t, 1, "luce");
        auto step = live_step(++serial);
        step.stage = "stagbs03";
        const PortEvent lucemon[] = {boss("luce", 1)};
        t.observe(step, lucemon, AchievementGate::cheats, false, 1);
        check(!t.unlocked("boss_loop_hard") && fall(t, "luce", "stagbs03"), "a cheat's boss does not close the circle");
    }
}

// The rules of release 0.3.0 that read a player's state: just below the goal
// and at it.
void state_goals() {
    using P = AchievementPlayer;
    auto unlocks_with = [](const std::function<void(P&)>& set, bool randomizer = false) {
        AchievementTracker tracker;
        auto step = live_step();
        set(step.players[0]);
        return see(tracker, step, {}, randomizer);
    };
    // `count` forms at `level`, one more at `last`; a form nobody reached has a high level and does not count.
    auto forms_at = [](P& p, int count, int level, int last) {
        for (int f = 0; f <= count; ++f) {
            p.forms[std::size_t(f)] = true;
            p.form_levels[std::size_t(f)] = f < count ? level : last;
        }
        p.form_levels[15] = 999;
    };
    struct {
        const char* id;
        std::function<void(P&)> below, at;
    } const goals[] = {
        {"sig_first", [](P& p) { p.signatures = 0; }, [](P& p) { p.signatures = 0x8000; }},
        {"sig_equipped", [](P& p) { p.signatures = 1; }, [](P& p) { p.signature_equipped = true; }},
        {"sig_rookies", [](P& p) { p.signatures = 0xFFF7; }, [](P& p) { p.signatures = 0x000F; }},
        {"sig_all", [](P& p) { p.signatures = 0xFEFF; }, [](P& p) { p.signatures = 0xFFFF; }},
        {"weapon_green", [](P& p) { p.best_weapon_value = 30; }, [](P& p) { p.best_weapon_value = 31; }},
        {"weapon_yellow", [](P& p) { p.best_weapon_value = 100; }, [](P& p) { p.best_weapon_value = 101; }},
        {"set_green", [](P& p) { p.gear_min_value = 30; }, [](P& p) { p.gear_min_value = 31; }},
        {"box_1", [](P& p) { p.boxes = 0; }, [](P& p) { p.boxes = 1; }},
        {"box_50", [](P& p) { p.boxes = 49; }, [](P& p) { p.boxes = 50; }},
        {"box_500", [](P& p) { p.boxes = 499; }, [](P& p) { p.boxes = 500; }},
        {"skill_500", [](P& p) { p.best_skill = 499; }, [](P& p) { p.best_skill = 500; }},
        {"skill_1000", [](P& p) { p.best_skill = 999; }, [](P& p) { p.best_skill = 1000; }},
        {"skill_2500", [](P& p) { p.best_skill = 2499; }, [](P& p) { p.best_skill = 2500; }},
        {"skill_3500", [](P& p) { p.best_skill = 3499; }, [](P& p) { p.best_skill = 3500; }},
        {"skill_all_1000", [](P& p) { p.skills_1000 = 8; }, [](P& p) { p.skills_1000 = 9; }},
        {"xdata_max", [](P& p) { p.xdata = 9998; }, [](P& p) { p.xdata = 9999; }},
        {"lv_500", [](P& p) { p.level = 299; }, [](P& p) { p.level = 300; }},
        {"form_four_100", [&](P& p) { forms_at(p, 3, 100, 99); }, [&](P& p) { forms_at(p, 3, 100, 100); }},
    };
    for (const auto& goal : goals) {
        check(!has(unlocks_with(goal.below), goal.id), std::string("just below: ") + goal.id);
        check(has(unlocks_with(goal.at), goal.id), std::string("at the goal: ") + goal.id);
    }
    // The extra form counts as one of eight and as one of four at 100, but is none of all sixteen: it neither stands in for one
    // of them nor is it needed (the goals at sixteen are met without it further down).
    const auto extra = std::size_t(extra_forms::kuzuhamon);
    const auto with_extra = [&](int regular, int level, int its_level) {
        return [=](P& p) {
            for (int f = 0; f < regular; ++f) p.forms[std::size_t(f)] = true, p.form_levels[std::size_t(f)] = level;
            p.forms[extra] = its_level > 0;
            p.form_levels[extra] = its_level;
        };
    };
    // A level counts in every reached form, not only in the one in use (here form 0 at level 1), as on the server.
    check(!has(unlocks_with(with_extra(0, 1, 49)), "lv_50") && has(unlocks_with(with_extra(0, 1, 50)), "lv_50"), "the extra form's level, not in use");
    check(has(unlocks_with([](P& p) { p.forms[9] = true, p.form_levels[9] = 50; }), "lv_50"), "another form's level, not in use");
    check(!has(unlocks_with([](P& p) { p.form_levels[9] = 50; }), "lv_10"), "the level of a form nobody reached does not count");
    check(!has(unlocks_with(with_extra(7, 1, 0)), "form_eight"), "seven forms are not eight");
    check(has(unlocks_with(with_extra(7, 1, 1)), "form_eight"), "seven forms and the extra form are eight");
    check(!has(unlocks_with(with_extra(3, 100, 99)), "form_four_100"), "the extra form at 99 is no fourth at 100");
    check(has(unlocks_with(with_extra(3, 100, 100)), "form_four_100"), "the extra form is the fourth at 100");
    {
        const auto unlocks = unlocks_with(with_extra(15, 99, 99));
        check(!has(unlocks, "form_all") && !has(unlocks, "form_master"), "the extra form stands in for none of the sixteen");
        const auto all = unlocks_with(with_extra(16, 99, 99));
        check(has(all, "form_all") && has(all, "form_master"), "all sixteen with the extra form beside them");
    }
    // What the page shows of it, and a profile from before it counted.
    {
        AchievementTracker tracker;
        auto step = live_step();
        with_extra(5, 1, 1)(step.players[0]);
        see(tracker, step, {}, false);
        const auto shown = [](const AchievementProfile& profile, const char* id) { return profile.stat(find_achievement(id)->stat); };
        check(shown(tracker.profile(), "form_eight") == 6 && shown(tracker.profile(), "form_all") == 5, "six of eight forms, five of sixteen");
        const auto old = AchievementProfile::parse("DW4PROFILE 1\nstat best_forms 7\nend\n");
        check(old && shown(*old, "form_eight") == 7 && shown(*old, "form_all") == 7, "an older profile keeps its progress");
        const auto newer = AchievementProfile::parse("DW4PROFILE 1\nstat best_forms 6\nstat best_any_forms 7\nend\n");
        check(newer && shown(*newer, "form_eight") == 7 && shown(*newer, "form_all") == 6, "both numbers come back");
    }
    // Another machine's player shows its state, too: not this account's.
    {
        AchievementTracker tracker;
        auto step = live_step();
        step.players[1] = step.players[0];
        step.players[1].unique = 9;
        step.players[1].local = false;
        step.players[1].signatures = 0xFFFF;
        step.players[1].best_skill = 9000;
        step.players[1].boxes = 900;
        check(see(tracker, step).empty() && tracker.profile().stat("best_boxes") == 0, "another machine's character");
    }
    // The bars.
    AchievementTracker tracker;
    auto step = live_step();
    step.players[0].signatures = 0x0105;
    step.players[0].best_skill = 700;
    step.players[0].skills_1000 = 2;
    step.players[0].boxes = 12;
    step.players[0].xdata = 345;
    see(tracker, step);
    const auto& profile = tracker.profile();
    check(profile.stat("best_signatures") == 3 && profile.stat("best_rookie_signatures") == 2 && profile.stat("best_skill") == 700 &&
              profile.stat("best_skills_1000") == 2 && profile.stat("best_boxes") == 12 && profile.stat("best_xdata") == 345,
          "the best values");
    step.players[0].signatures = 0;
    step.players[0].xdata = 0;
    see(tracker, step);
    check(profile.stat("best_signatures") == 3 && profile.stat("best_xdata") == 345 && tracker.unlocked("sig_first"), "a sold weapon takes nothing back");
    // A run with shuffled items: its finds are no signature weapons of the
    // game, neither in its own list nor in the counters.
    auto shuffled = [](P& p) {
        p.signatures = 0xFFFF;
        p.signature_equipped = true;
        p.best_weapon_value = 31;
    };
    const auto random = unlocks_with(shuffled, true);
    for (const char* id : {"sig_first", "sig_equipped", "sig_rookies", "sig_all"}) check(!has(random, id), std::string("shuffled items: no ") + id);
    check(has(random, "weapon_green") && random.front().randomizer, "the rest goes into the randomizer's list");
    AchievementTracker both;
    shuffled(step.players[0]);
    see(both, step, {}, true);
    check(both.profile().stat("best_signatures") == 0 && both.profile().stat("best_rookie_signatures") == 0, "no counter either");
    see(both, step);
    check(both.unlocked("sig_all") && both.unlocked("sig_equipped"), "in a normal run they count");
    see(both, step, {}, true);
    check(!both.unlocked("sig_first", true) && !both.unlocked("sig_all", true), "and stay out of the randomizer's list");
    AchievementTracker places;
    step.fixed_signatures = true;
    see(places, step, {}, true);
    check(places.unlocked("sig_first", true) && places.unlocked("sig_equipped", true) && places.unlocked("sig_all", true) &&
              !places.unlocked("sig_first") && places.profile().stat("best_signatures") == 16,
          "rules 2 signatures are genuine and count on the Randomizer list");
}

// Fusions, loot boxes, the full folder and the large counters.
void new_events_and_counters() {
    AchievementTracker tracker;
    const auto step = live_step();
    check(see(tracker, step, {{Kind::weapon_fused, 1, 24, 0, {}}, {Kind::loot_opened, 1, 0, 3, {}}, {Kind::pickup_refused, 1, 1, 25, "weapon"}}).empty() &&
              tracker.profile().stat("fusions") == 0,
          "another machine's player: nothing");
    auto unlocks = see(tracker, step, {{Kind::weapon_fused, 0, 23, 5, {}}});
    check(has(unlocks, "fusion_1") && !has(unlocks, "fusion_last") && tracker.profile().stat("fusions") == 1, "a fusion");
    check(has(see(tracker, step, {{Kind::weapon_fused, 0, 249, 0, {}}}), "fusion_last"), "the last weapon of a line");
    std::vector<PortEvent> fusions(22, PortEvent{Kind::weapon_fused, 0, 1, 0, {}});
    tracker.observe(step, fusions, AchievementGate::open, false, 1);
    check(!tracker.unlocked("fusion_25"), "24 fusions");
    check(has(see(tracker, step, {fusions[0]}), "fusion_25"), "25 fusions");
    tracker.profile().stats["fusions"] = 99;
    check(has(see(tracker, step, {fusions[0]}), "fusion_100"), "100 fusions");
    check(!has(see(tracker, step, {{Kind::loot_opened, 0, 0, 2, {}}}), "box_super"), "Great! is not Super!");
    check(has(see(tracker, step, {{Kind::loot_opened, 0, 1, 3, {}}}), "box_super"), "Super!");
    check(!has(see(tracker, step, {{Kind::pickup_refused, 0, 0, 3, "conItem"}}), "folder_full"), "a tenth disk is not the device folder");
    check(has(see(tracker, step, {{Kind::pickup_refused, 0, 1, 25, "weapon"}}), "folder_full"), "the full device folder");
    const PortEvent fused[] = {{Kind::weapon_fused, 0, 24, 0, {}}, {Kind::loot_opened, 0, 0, 3, {}}, {Kind::pickup_refused, 0, 1, 25, "weapon"}};
    AchievementTracker gated;
    check(gated.observe(step, fused, AchievementGate::cheats, false, 1).empty() && gated.profile().stat("fusions") == 0, "a cheat: nothing");

    // One short of each goal, then one more.
    struct {
        const char* id;
        const char* stat;
        std::int64_t goal;
        PortEvent event;
    } const counters[] = {
        {"boss_50", "bosses", 50, boss("blosso")},
        {"boss_250", "bosses", 250, boss("blosso")},
        {"boss_1000", "bosses", 1000, boss("blosso")},
        {"kills_250000", "kills", 250000, {Kind::enemy_defeated, 0, 1, 0, "e_goburi"}},
        {"crowned_10", "crowned_kills", 10, {Kind::enemy_defeated, 0, 1, 1, "e_goburi"}},
        {"crowned_100", "crowned_kills", 100, {Kind::enemy_defeated, 0, 1, 1, "e_goburi"}},
        {"crowned_1000", "crowned_kills", 1000, {Kind::enemy_defeated, 0, 1, 1, "e_goburi"}},
        {"crit_10000", "criticals", 10000, {Kind::critical_hit, 0, 0, 0, {}}},
        {"crit_100000", "criticals", 100000, {Kind::critical_hit, 0, 0, 0, {}}},
        {"defeats_100", "defeats", 100, {Kind::player_defeated, 0, 0, 0, {}}},
    };
    for (const auto& c : counters) {
        AchievementTracker t;
        t.profile().stats[c.stat] = c.goal - 1;
        see(t, step);
        check(!t.unlocked(c.id), std::string("one short: ") + c.id);
        check(has(see(t, step, {c.event}), c.id), std::string("the goal: ") + c.id);
    }
    AchievementTracker clock;
    clock.profile().stats["play_fields"] = std::int64_t(215784) * 500 - 2;
    see(clock, step);
    check(!clock.unlocked("time_500h"), "a field short of 500 hours");
    see(clock, step);
    check(clock.unlocked("time_500h") && clock.profile().stat("play_minutes") == 30000, "500 hours");
    // An old profile: what its counters already hold comes with the first step.
    AchievementTracker old(*AchievementProfile::parse("DW4PROFILE 1\nunlock boss_first 5\nstat bosses 300\nstat crowned_kills 12\nstat kills 90\nend\n"));
    unlocks = see(old, step);
    check(has(unlocks, "boss_50") && has(unlocks, "boss_250") && has(unlocks, "crowned_10") && !has(unlocks, "boss_first") &&
              !old.unlocked("boss_1000") && old.profile().unlocked.at("boss_first") == 5,
          "an old profile gets what it already reached");
    // Level 300 is enough for what asked for 500 before, once the profile
    // comes back; who holds it keeps the date. The retired one stays a line of
    // the file.
    AchievementTracker levels(*AchievementProfile::parse("DW4PROFILE 1\nunlock lv_999 6\nstat best_level 310\nend\n"));
    unlocks = see(levels, step);
    check(has(unlocks, "lv_500") && !has(unlocks, "lv_999") && levels.profile().unlocked.at("lv_999") == 6 &&
              levels.profile().serialize().find("unlock lv_999 6\n") != std::string::npos,
          "a profile with the retired level goal");
    AchievementTracker holder(*AchievementProfile::parse("DW4PROFILE 1\nunlock lv_500 5\nstat best_level 500\nend\n"));
    check(!has(see(holder, step), "lv_500") && holder.profile().unlocked.at("lv_500") == 5, "a holder keeps it");
}

// No play here ever unlocks what only the server counts.
void online_only_entries() {
    AchievementTracker tracker;
    auto step = live_step();
    step.online = step.hosting = true;
    step.online_players = 4;
    auto& p = step.players[0];
    p.level = 999;
    p.bits = p.bank_bits = 9999999;
    p.xdata = 9999;
    p.boxes = 1000;
    p.devices = 36;
    p.signatures = 0xFFFF;
    p.signature_equipped = true;
    p.best_rank = 5;
    p.best_value = p.best_weapon_value = p.gear_min_value = 1000;
    p.best_skill = 9000;
    p.skills_1000 = 9;
    p.techniques = 6;
    p.forms.fill(true);
    p.form_levels.fill(999);
    for (int slot = 1; slot < 4; ++slot) step.players[std::size_t(slot)] = p;
    for (const auto& c : achievement_online_counters()) tracker.profile().stats[c.profile_stat] = std::int64_t(1) << 40;
    see(tracker, step, {boss("blosso", 2)});
    int only = 0;
    for (const auto& o : achievement_online_list()) {
        if (!o.online_only) continue;
        ++only;
        check(!tracker.unlocked(o.id), std::string("only the server unlocks ") + o.id);
    }
    check(only == 18, "18 entries with server-owned counters");
    check(tracker.unlocked("boss_1000") && tracker.unlocked("sig_all") && tracker.unlocked("form_four_100"), "the others are there");
}

// What achievement_player reads from the engine's player.
void engine_player() {
    using dw4::engine::GameSystem;
    using dw4::engine::ItemDevice;
    GameSystem sys;
    auto& p = sys.players[1];
    p = GameSystem::PlayerSlot{};
    check(!achievement_player(sys, 1).joined && !achievement_player(sys, -1).joined && !achievement_player(sys, 4).joined, "no player");
    p.joined = true;
    check(!achievement_player(sys, 1).joined, "not ready yet");
    p.stats.ready = true;
    p.unique = 77;
    p.stats.level = 120;
    p.stats.exp = 5;
    p.stats.species = 4;
    p.hp = 40;
    p.max_hp = 90;
    p.bits = 11;
    p.bank_bits = 22;
    p.xdata = 33;
    p.boxes_opened = 44;
    p.wazalist = {1, 2, 3};
    p.base_isuse = {{0, std::uint8_t(1)}, {1, std::uint8_t(0)}, {4, std::uint8_t(1)}, {99, std::uint8_t(1)}};
    p.base_level[0] = 99;
    p.base_level[4] = 100; // (the form in use: its level now is in stats)
    auto seen = achievement_player(sys, 1);
    check(seen.joined && !seen.local && seen.unique == 77 && seen.level == 120 && seen.exp == 5 && seen.species == 4 && seen.hp == 40 &&
              seen.max_hp == 90 && seen.bits == 11 && seen.bank_bits == 22 && seen.xdata == 33 && seen.boxes == 44 && seen.techniques == 3,
          "the plain values");
    check(seen.forms[0] && !seen.forms[1] && seen.forms[4] && seen.form_levels[0] == 99 && seen.form_levels[4] == 120, "the forms, the current one's own level");
    check(!seen.lowered() && seen.level_cap == 0 && seen.grade_cap == 0, "the own scale");
    // The level sync: the scale comes along, the level stays the own one.
    p.stats.level_cap = 33;
    p.stats.grade_cap = 30;
    seen = achievement_player(sys, 1);
    check(seen.lowered() && seen.level_cap == 33 && seen.grade_cap == 30 && seen.level == 120 && seen.form_levels[4] == 120, "the level sync's scale");
    p.stats.level_cap = p.stats.grade_cap = 0;
    p.stats.level = 90;
    check(achievement_player(sys, 1).form_levels[4] == 100, "the higher of both levels");
    // Skills: each in its best reached form, the current form's own values too.
    p.base_skill[0] = {1000, 1000, 1000, 1000, 5, 5, 5, 5, 5};
    p.base_skill[1] = {9, 9, 9, 9, 9, 9, 9, 9, 9999}; // (not reached)
    p.base_skill[4] = {5, 5, 5, 5, 1000, 1000, 999, 5, 5};
    p.stats.skill = {1, 1, 1, 1, 1, 1, 1000, 2600, 1};
    seen = achievement_player(sys, 1);
    check(seen.best_skill == 2600 && seen.skills_1000 == 8, "the best skill, eight of nine at 1,000");
    // The extra form, not in use: its own row, once the account has it.
    const auto extra = std::size_t(extra_forms::kuzuhamon);
    p.base_level[extra] = 130;
    p.base_skill[extra] = {1, 1, 1, 1, 1, 1, 1, 1, 3500};
    seen = achievement_player(sys, 1);
    check(!seen.forms[extra] && seen.best_skill == 2600 && seen.skills_1000 == 8, "without the grant its row counts nowhere");
    p.base_isuse[extra_forms::kuzuhamon] = 1;
    seen = achievement_player(sys, 1);
    check(seen.forms[extra] && seen.form_levels[extra] == 130 && seen.best_skill == 3500 && seen.skills_1000 == 9, "the extra form's level and skills");
    // In use: its values are in stats, and the actor's own form (row 0) has none of them.
    {
        const auto before = p.stats;
        p.stats.species = extra_forms::kuzuhamon;
        p.stats.level = 140;
        p.stats.skill[7] = 3600;
        seen = achievement_player(sys, 1);
        check(seen.form_levels[extra] == 140 && seen.form_levels[0] == 99 && seen.best_skill == 3600 && seen.species == extra_forms::kuzuhamon,
              "the extra form in use, not its actor's row");
        p.stats = before;
        p.base_isuse.erase(extra_forms::kuzuhamon);
    }
    p.base_skill[0][8] = 1000;
    check(achievement_player(sys, 1).skills_1000 == 9, "all nine");
    // Weapons in the folder and the bank; unidentified ones show no value.
    const auto device = [](int type, int record, int value, int rank = 0) { return ItemDevice{type, record, false, rank, value}; };
    p.devices = {device(0, 276, 900), device(0, 250, 30), device(1, 3, 31), device(2, 5, 40), device(0, 266, 20, 2), device(0, 256, 0),
                 device(1, 31, 800), device(2, 44, 700), device(3, 250, 0)};
    p.bank_devices = {device(0, 100, 120), device(0, 265, 0), device(0, 250, 0), device(1, 7, 999, 5)};
    seen = achievement_player(sys, 1);
    check(seen.devices == 9 && seen.best_weapon_value == 120, "the best weapon lies in the bank");
    check(seen.best_rank == 2 && seen.best_value == 900, "rank and value of the older goals: the folder");
    check(seen.signatures == ((1 << 0) | (1 << 6) | (1 << 15)), "three signature weapons, one of them twice");
    check(!seen.signature_equipped && seen.gear_min_value == 0, "nothing equipped");
    // Equipped: the smallest +N of the three kinds, the best of three sockets.
    p.power_socket = {4, 1, -1};
    p.main_slot = {2};
    p.sub_slot = {3};
    seen = achievement_player(sys, 1);
    check(seen.gear_min_value == 30 && !seen.signature_equipped, "+30 of the second socket; another form's signature weapon");
    p.devices[1].value = 200;
    check(achievement_player(sys, 1).gear_min_value == 31, "the Core's +31 is the smallest now");
    p.power_socket = {4, 1, 5};
    check(achievement_player(sys, 1).signature_equipped, "record 256 is form 4's, in the third socket");
    p.stats.species = 0;
    check(achievement_player(sys, 1).signature_equipped, "record 250 is form 0's");
    p.stats.species = extra_forms::kuzuhamon;
    check(!achievement_player(sys, 1).signature_equipped, "the extra form fights with form 0's weapons, but has no signature weapon of its own");
    p.stats.species = 7;
    check(!achievement_player(sys, 1).signature_equipped, "neither is form 7's");
    p.power_socket = {0, -1, -1};
    check(achievement_player(sys, 1).gear_min_value == 0, "an unidentified weapon shows no +N");
    p.power_socket = {1, -1, -1};
    p.main_slot = {6};
    check(achievement_player(sys, 1).gear_min_value == 0, "nor an unidentified Core");
    p.main_slot = {2};
    p.sub_slot = {-1};
    check(achievement_player(sys, 1).gear_min_value == 0, "no Board, no set");
    // Each form has one signature weapon.
    std::set<int> forms;
    for (int record = 0; record <= 300; ++record)
        if (const int form = signature_form(record); form >= 0) forms.insert(form);
    check(forms.size() == 16 && *forms.begin() == 0 && *forms.rbegin() == 15, "16 forms, 16 weapons");
    check(signature_form(249) == -1 && signature_form(266) == -1 && signature_form(276) == -1 && signature_form(254) == 15, "records 250-265 only");
}

void counters_and_state() {
    AchievementTracker tracker;
    auto step = live_step();
    std::vector<PortEvent> kills(100, PortEvent{Kind::enemy_defeated, 0, 1, 0, "e_numemon"});
    kills.push_back({Kind::enemy_defeated, 2, 1, 0, "e_goburi"}); // slot 3 is not this machine's
    auto unlocks = tracker.observe(step, kills, AchievementGate::open, false, 1);
    check(has(unlocks, "kills_100") && tracker.profile().stat("kills") == 100 && tracker.profile().stat("numemon_kills") == 100, "kills");
    const PortEvent quests[] = {{Kind::quest_done, -1, 1, 0, {}}, {Kind::quest_done, -1, 2, 0, {}}};
    unlocks = tracker.observe(step, quests, AchievementGate::open, false, 2);
    check(has(unlocks, "quest_first") && tracker.profile().stat("quests") == 2, "quests");
    for (int q = 3; q <= 8; ++q) {
        const PortEvent e[] = {{Kind::quest_done, -1, q, 0, {}}};
        unlocks = tracker.observe(step, e, AchievementGate::open, false, 3);
    }
    check(tracker.unlocked("quest_all"), "all eight quests");
    step.stage = "dngq8b3v";
    const PortEvent vh[] = {{Kind::quest_done, -1, 8, 2, {}}};
    step.difficulty = 3;
    check(!has(tracker.observe(step, vh, AchievementGate::open, false, 4), "quest_veryhard"), "same dungeon in Ultimate");
    step.difficulty = 2;
    check(has(tracker.observe(step, vh, AchievementGate::open, false, 4), "quest_veryhard"), "a Very Hard quest dungeon");
    const PortEvent misc[] = {{Kind::technique, 0, 44, 4, {}}, {Kind::card, 0, 9, 2, {}}, {Kind::form_reached, 0, 15, 0, {}},
                              {Kind::critical_hit, 0, 0, 0, {}}};
    unlocks = tracker.observe(step, misc, AchievementGate::open, false, 5);
    for (const char* id : {"tech_first", "tech_rank5", "card_first", "card_rare", "form_evolve", "form_susanoomon"})
        check(has(unlocks, id), std::string("events: ") + id);
    check(tracker.profile().stat("criticals") == 1, "a critical hit");
    auto& p = step.players[0];
    p.level = 99;
    p.bits = 9999999;
    p.devices = 36;
    p.best_rank = 5;
    p.best_value = 1200;
    p.techniques = 6;
    for (int f = 0; f < 16; ++f) {
        p.forms[std::size_t(f)] = true;
        p.form_levels[std::size_t(f)] = 99;
    }
    step.cards = 50;
    step.numemon_freed = 10;
    unlocks = tracker.observe(step, {}, AchievementGate::open, false, 6);
    for (const char* id : {"lv_10", "lv_50", "lv_99", "bits_100k", "bits_1m", "bits_max", "hoarder", "item_rank5", "item_pink", "tech_full",
                           "form_rookies", "form_eight", "form_all", "form_master", "card_25", "card_50", "numemon_free"})
        check(has(unlocks, id), std::string("state: ") + id);
    check(!tracker.unlocked("lv_200"), "not level 200");
    // In-game time: only live steps count.
    AchievementTracker clock;
    auto idle = live_step();
    idle.live = false;
    clock.observe(idle, {}, AchievementGate::open, false, 1);
    check(clock.profile().stat("play_fields") == 0, "a load is no play time");
    clock.profile().stats["play_fields"] = 215784 - 1; // an hour less one field
    clock.observe(live_step(), {}, AchievementGate::open, false, 2);
    check(clock.unlocked("time_1h") && clock.profile().stat("play_minutes") == 60, "one hour");
    // Online.
    AchievementTracker online;
    auto session = live_step();
    session.online = true;
    session.hosting = true;
    session.online_players = 3;
    session.players[1] = session.players[0];
    session.players[1].local = false;
    session.players[1].unique = 77;
    unlocks = online.observe(session, {}, AchievementGate::open, false, 1);
    check(has(unlocks, "online_join") && has(unlocks, "online_host"), "online session");
    {
        // Round I1a (19.8.9): the world's client gives "Connected" only as a
        // guest in someone else's instance, never at home.
        AchievementTracker home;
        auto at_home = live_step();
        at_home.online = true;
        at_home.joined_other = false;
        check(!has(home.observe(at_home, {}, AchievementGate::open, false, 1), "online_join"), "at home: no online_join");
        at_home.joined_other = true;
        check(has(home.observe(at_home, {}, AchievementGate::open, false, 2), "online_join"), "a guest in another's instance: online_join");
    }
    const PortEvent remote_kill[] = {{Kind::enemy_defeated, 1, 1, 0, "e_goburi"}};
    online.observe(session, remote_kill, AchievementGate::open, false, 2);
    check(online.profile().stat("kills") == 0, "another machine's kill");
    check(!online.profile().characters.count(77), "another machine's character is not tracked here");
    // A partner back on their feet.
    AchievementTracker raise;
    auto pair = live_step();
    pair.players[1] = pair.players[0];
    pair.players[1].unique = 5;
    pair.players[1].hp = 0;
    raise.observe(pair, {}, AchievementGate::open, false, 1);
    pair.players[1].hp = 40;
    check(has(raise.observe(pair, {}, AchievementGate::open, false, 2), "raise_ally"), "raised");
    check(tracker.dirty(), "changes mark the profile for saving");
}

// The online catalogue (docs/SEAMLESS.md 11): one online form per
// achievement, its goals in the server's units agree with the local goals,
// and the checked-in JSON the server's tests read is this table.
void online_catalogue(const std::string& json_file) {
    const auto list = achievement_list();
    const auto online = achievement_online_list();
    check(online.size() == list.size() && list.size() == 126, "126 achievements, each with its online form");
    std::set<std::string> server_stats, written_by_server;
    for (const auto& c : achievement_online_counters()) server_stats.insert(c.server_stat);
    check(server_stats.count("weapons_fused") == 1, "the fusions go to the server");
    for (std::size_t i = 0; i < list.size(); ++i) {
        const auto& def = list[i];
        const auto& o = online[i];
        const std::string id = def.id;
        check(id == o.id, "the same order: " + id);
        check(find_achievement_online(id) == &o, "online lookup " + id);
        check((o.kind == AchievementOnlineKind::stat) == (o.server_stat != nullptr), "a server counter exactly for stats: " + id);
        if (o.online_only) {
            // The server writes the counter itself: the game has none, shows no bar and sends nothing.
            check(o.kind == AchievementOnlineKind::stat && o.goal > 0 && !server_stats.count(o.server_stat), "a counter of the server's own: " + id);
            check(!def.stat && !def.hidden && !o.owner_only, "nothing to count here: " + id);
            written_by_server.insert(o.server_stat);
        } else if (o.kind == AchievementOnlineKind::stat) {
            check(o.goal > 0 && server_stats.count(o.server_stat), "a stat's counter is batched: " + id);
            // The local goal in the server's units.
            const std::string local = def.stat ? def.stat : "";
            const std::int64_t expected = local == "play_minutes" ? def.goal * 60 : def.goal;
            check(o.goal == expected, "the server's goal is the local one: " + id);
        }
        if (o.kind == AchievementOnlineKind::state && def.stat)
            check(o.goal == def.goal, "a state's goal is the local one: " + id);
        if (o.owner_only) check(o.kind == AchievementOnlineKind::event && def.category == AchievementCategory::challenge, "owner only: story challenges " + id);
        check(*achievement_category_key(def.category), "a server category: " + id);
    }
    check(written_by_server == std::set<std::string>{"challenge_weeks", "event_seconds", "follows_done", "friends_made", "full_bosses", "guest_bosses", "quest_streak",
                                                     "quests_daily", "quests_weekly", "rush_finals", "rush_no_fall", "rush_under_ten", "rush_veryhard", "trades_done"},
          "the server's own counters");
    check(find_achievement_online("weapon_yellow")->goal == 101 && find_achievement_online("set_green")->goal == 31, "the colours' first values");
    check(find_achievement_online("speed_normal")->goal == 8 * 3600 && find_achievement_online("speed_fast")->goal == 4 * 3600,
          "the speed limits of the client: 8 h and 4 h");
    check(find_achievement_online("lowlevel_apocalymon")->goal == 12, "Underdog at level 12");
    const auto text = achievement_catalogue_json();
    check(text.find('\r') == std::string::npos && text.ends_with("]\n}\n"), "LF, complete");
    if (json_file.empty()) return;
    std::ifstream in(json_file, std::ios::binary);
    check(bool(in), "the checked-in catalogue " + json_file);
    std::ostringstream file;
    file << in.rdbuf();
    std::string checked_in = file.str();
    std::erase(checked_in, '\r'); // (a checkout with CRLF line ends)
    check(checked_in == text, "data/online/achievements.json is the client's catalogue (regenerate: dw4_achievements_tests --export FILE)");
}

// Online rooms: this machine's slot is the story character, the owner alone
// gets the story challenges, a story collection counts only when it rises here.
void online_rooms() {
    auto room_step = [](int own, bool owner) {
        AchievementStep step;
        step.stage = "stagBS06";
        step.live = true;
        step.stage_serial = 7;
        step.online = true;
        step.online_players = 2;
        step.shared_story = true;
        step.own_slot = own;
        step.story_owner = owner;
        for (int s = 0; s < 2; ++s) {
            auto& p = step.players[std::size_t(s)];
            p.joined = true;
            p.local = s == own;
            p.unique = 100 + std::uint32_t(s);
            p.level = 1;
            p.hp = p.max_hp = 100;
        }
        return step;
    };
    // The guest in slot 1 (slot 0 is the owner): the clear, not the challenges.
    {
        AchievementTracker guest;
        auto step = room_step(1, false);
        guest.observe(step, {}, AchievementGate::open, false, 1);
        check(guest.profile().characters.count(101) && !guest.profile().characters.count(100), "only the own slot's character");
        step.players[1].level = 10;
        step.players[0].level = 90;
        const PortEvent daemon[] = {boss("devl3", 0), {Kind::story_flag, -1, 406, 1, {}}};
        const auto unlocks = guest.observe(step, daemon, AchievementGate::open, false, 2);
        check(has(unlocks, "story_daemon") && has(unlocks, "clear_normal"), "was there");
        check(!has(unlocks, "speed_fast") && !has(unlocks, "deathless_clear") && !has(unlocks, "rookie_clear"), "a guest: no story challenges");
        const PortEvent apocalymon[] = {boss("apocaly")};
        check(has(guest.observe(step, apocalymon, AchievementGate::open, false, 3), "lowlevel_apocalymon"), "the own slot's level (10), not slot 0's (90)");
    }
    // The owner in slot 1: its own character's run.
    {
        AchievementTracker owner;
        auto step = room_step(1, true);
        owner.observe(step, {}, AchievementGate::open, false, 1);
        const PortEvent clear[] = {{Kind::story_flag, -1, 406, 1, {}}};
        const auto unlocks = owner.observe(step, clear, AchievementGate::open, false, 2);
        check(has(unlocks, "clear_normal") && has(unlocks, "speed_fast") && has(unlocks, "deathless_clear"), "the owner's challenges");
        const PortEvent card[] = {{Kind::card, 0, 9, 2, {}}};
        check(!has(owner.observe(step, card, AchievementGate::open, false, 3), "card_rare"), "slot 0's card is not this machine's");
    }
    // Numemon: online only the Numemon freed in this account's own live steps
    // count (round G-core, docs/SEAMLESS.md 8.8: a mask in the profile); the
    // room story's flags never do.
    {
        AchievementTracker member;
        auto step = room_step(0, false);
        step.numemon_freed = 10;
        check(!has(member.observe(step, {}, AchievementGate::open, false, 1), "numemon_free"), "flags from the room story");
        const PortEvent freed[] = {{Kind::story_flag, -1, 95, 1, {}}};
        check(!has(member.observe(step, freed, AchievementGate::open, false, 2), "numemon_free"),
              "the tenth freed here where the owner freed nine is one");
        check(member.profile().stat("numemon_freed") == 1 && member.profile().stat("numemon_mask") == (1 << 6), "one Numemon in the mask");
        // The same Numemon again (another room's story) adds nothing; the other nine freed here complete it.
        member.observe(step, freed, AchievementGate::open, false, 3);
        check(member.profile().stat("numemon_freed") == 1, "a Numemon counts once");
        std::vector<PortEvent> rest;
        for (int f = 89; f <= 98; ++f)
            if (f != 95) rest.push_back({Kind::story_flag, -1, f, 1, {}});
        check(has(member.observe(step, rest, AchievementGate::open, false, 4), "numemon_free"), "all ten freed in own live steps");
        AchievementTracker offline;
        auto local = live_step();
        local.numemon_freed = 10;
        check(has(offline.observe(local, {}, AchievementGate::open, false, 1), "numemon_free"), "offline: the flags count as they are");
    }
    // Bosses are counted for the online counters.
    {
        AchievementTracker t;
        const PortEvent e[] = {boss("blosso")};
        t.observe(live_step(), e, AchievementGate::open, false, 1);
        check(t.profile().stat("bosses") == 1, "a boss counted");
    }
}

} // namespace

static void farm_progress() {
    AchievementTracker local;
    local.profile().stats["kills"] = 299;
    farm::act(local, {"", "hatch", 3});
    check(!local.dirty(), "rare egg stays locked");
    local.profile().stats["kills"] = 300;
    farm::act(local, {"", "hatch", 3});
    farm::act(local, {"", "mine", 3});
    check(local.dirty(), "a trip needs saving");
    const auto copy = AchievementProfile::parse(local.profile().serialize());
    check(bool(copy), "offline profile round trip");
    auto board = farm::offline(*copy);
    check(board.pens[3].route == 2 && board.pens[3].energy == 1 && board.food == 4, "mine trip survives restart");
    board.now = board.pens[3].until - 1;
    check(!farm::apply(board, 3, "collect"), "cannot collect early");
    ++board.now;
    check(farm::apply(board, 3, "collect") && !farm::apply(board, 3, "collect"), "collect only once");
    check(board.crystals == 3 && board.pens[3].level == 2 && board.kills == 300, "crystals and level, no gameplay stats");
    check(farm::apply(board, 3, "feed") && board.food == 3 && board.pens[3].energy == 3, "food refills all energy");
    board.food = 0;
    board.pens[3].energy = 2;
    check(!farm::apply(board, 3, "mine") && farm::apply(board, 3, "grove"), "retain a path to more food");
    check(!farm::apply(board, -1, "hatch") && !farm::apply(board, 4, "hatch"), "reject unknown pens");
}

int main(int argc, char** argv) {
    try {
        // dw4_achievements_tests --export FILE: writes data/online/achievements.json.
        if (argc >= 3 && std::string(argv[1]) == "--export") {
            std::ofstream(argv[2], std::ios::binary | std::ios::trunc) << achievement_catalogue_json();
            std::cout << "wrote " << argv[2] << '\n';
            return 0;
        }
        farm_progress();
        rule_list();
        profile_file();
        bosses_and_gates();
        damage_and_stages();
        repeated_bosses();
        full_circle();
        level_sync();
        story_runs();
        engine_player();
        state_goals();
        new_events_and_counters();
        online_only_entries();
        counters_and_state();
        online_catalogue(argc >= 2 ? argv[1] : "");
        online_rooms();
        std::cout << checks << " achievement checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Achievement test failure: " << error.what() << '\n';
        return 1;
    }
}
