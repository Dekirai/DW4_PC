// The Digimon Lexicon without an engine (src/game/lexicon*.hpp): the list
// against data/online/lexicon.json, its models, places and bosses, the
// profile's rules by key, the book's readers and orders, what goes to the
// server against data/online/lexicon_stats.json, and the counting.
// "dw4_lexicon_tests --export FILE" writes lexicon.json.
#include "lexicon.hpp"
#include "online/json.hpp"
#include "presence_data.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace {
using namespace dw4::game;
namespace json = dw4::game::online::json;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

std::string read_text(const std::filesystem::path& path) { // (a checkout with CRLF line ends reads the same)
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read " + path.string());
    std::string text((std::istreambuf_iterator<char>(in)), {});
    std::erase(text, '\r');
    return text;
}

std::int64_t number(const json::Value& value) {
    const auto n = value.i64();
    if (!n) throw std::runtime_error("no number");
    return *n;
}

std::map<std::string, std::int64_t> numbers(const json::Value& object) {
    std::map<std::string, std::int64_t> out;
    for (const auto& [key, value] : object.members) out[key] = number(value);
    return out;
}

void list(const std::string& file) {
    check(lexicon_json() == file, "data/online/lexicon.json is this table (dw4_lexicon_tests --export data/online/lexicon.json)");
    const auto parsed = json::parse(file);
    check(parsed && (*parsed)["kinds"].items.size() == std::size_t(kLexiconKinds) && (*parsed)["places"].items.size() == std::size_t(kLexiconPlaces),
          "lexicon.json is JSON with every kind and place");

    std::set<std::string> models, names;
    int texts = 0, cards = 0;
    std::string last_area;
    std::set<std::string> areas_done;
    for (std::size_t i = 0; i < lexicon_kinds().size(); ++i) {
        const auto& kind = lexicon_kinds()[i];
        const std::string name = kind.name;
        check(kind.id == int(i) + 1 && lexicon_kind(kind.id) == &kind, name + ": its number is its row");
        check(names.insert(name).second, name + ": named once");
        check(*lexicon_area_name(kind.area) != 0, name + ": an area of the list");
        if (last_area != kind.area) check(areas_done.insert(last_area = kind.area).second, name + ": the areas stand together, in the story's order");
        check(kind.places != 0 && kind.places >> kLexiconPlaces == 0, name + ": stands somewhere");
        check((kind.boss_places & ~kind.places) == 0, name + ": a boss only where it stands");
        check(!kind.win_at_defeat || kind.boss_places, name + ": only a boss is won");
        check(std::count_if(kind.models.begin(), kind.models.end(), [](const LexiconModel& m) { return m.counts; }) == 1, name + ": one main body");
        for (const auto& model : kind.models) {
            check(models.insert(model.name).second, std::string(model.name) + ": of one kind only");
            bool counts = !model.counts;
            std::string upper = model.name;
            for (auto& c : upper) c = char(std::toupper(static_cast<unsigned char>(c)));
            check(lexicon_kind_of_model(upper, &counts) == &kind && counts == model.counts, std::string(model.name) + ": found in any letter case");
        }
        if (kind.text.stage) {
            ++texts;
            check(kind.text.name && kind.text.type && kind.text.attack && kind.text.description && find_area(kind.text.stage), name + ": a whole card");
        }
        cards += kind.card ? 1 : 0;
    }
    check(models.size() == 41, "41 models in all, helpers and earlier forms among them");
    check(texts == 26 && cards == 28, "26 introduction cards, 28 cards of the album");
    check(!lexicon_kind(0) && !lexicon_kind(kLexiconKinds + 1) && !lexicon_kind_of_model("e_crate") && !lexicon_kind_of_model(""), "nothing else is a kind");

    for (std::size_t i = 0; i < lexicon_places().size(); ++i) check(lexicon_places()[i].id == int(i), "a place's number is its row");
    std::uint64_t used = 0, reached = 0;
    for (const auto& kind : lexicon_kinds()) used |= kind.places;
    for (const auto& area : area_table())
        if (const int place = lexicon_place_of_stage(area.folder); place >= 0) reached |= std::uint64_t(1) << place;
    const auto all = (std::uint64_t(1) << kLexiconPlaces) - 1;
    check(used == all && reached == all, "every place has a kind and a stage");
    check(lexicon_place_of_stage("stagis10") == -1 && lexicon_place_of_stage("nowhere") == -1, "a menu stage is none");
    check(lexicon_place_of_stage("dng101b2") == lexicon_place_of_stage("DNG101B1"), "the floors of a dungeon are one place");

    // What the engine names when a boss falls (PortEvent boss_defeated).
    for (const auto& [key, id] : std::initializer_list<std::pair<const char*, int>>{{"blosso", 5}, {"mammos", 7}, {"skulgrey", 14}, {"anomalo", 17},
                                                                                   {"tonogeko", 22}, {"mecha4", 24}, {"diabolo", 26}, {"mecha5", 31},
                                                                                   {"ldknight", 32}, {"apocaly", 9}, {"belvam", 18}, {"luce", 27},
                                                                                   {"devl3", 34}}) {
        const auto* kind = lexicon_kind_of_boss(key);
        check(kind && kind->id == id && !kind->win_at_defeat, std::string("the boss ") + key);
    }
    check(!lexicon_kind_of_boss("goburi") && !lexicon_kind_of_boss("devl1") && !lexicon_kind_of_boss(""), "no other is a boss");
}

void rules() {
    check(profile_rule("lex.kills.07") == ProfileRule::add && profile_rule("lex.at.07.n") == ProfileRule::join &&
              profile_rule("lex.first.07") == ProfileRule::earliest && profile_rule("run.dng101.0.1") == ProfileRule::lowest &&
              profile_rule("rush.1") == ProfileRule::lowest && profile_rule("lex.before") == ProfileRule::highest,
          "the rules by the key's beginning");
    check(profile_rule("kills") == ProfileRule::none && profile_rule("sent.lex.kills.07") == ProfileRule::none && profile_rule("lex.") == ProfileRule::none,
          "no rule for the rest");
    AchievementProfile book;
    check(book.record("lex.kills.07", 2) && book.record("lex.kills.07", 3) && book.stat("lex.kills.07") == 5, "add");
    check(!book.record("lex.kills.07", 0) && !book.record("lex.kills.07", -4) && book.stat("lex.kills.07") == 5, "nothing and less than nothing");
    check(book.record("lex.fell.07", 7) && book.record("lex.fell.07", 7) && book.stat("lex.fell.07") == kLexiconFell && !book.record("lex.fell.07", 1),
          "ten have fallen, no more are counted");
    check(book.record("lex.at.07.n", 5) && book.record("lex.at.07.n", 6) && book.stat("lex.at.07.n") == 7 && !book.record("lex.at.07.n", 3), "join");
    check(book.record("lex.first.07", 200) && book.record("lex.first.07", 100) && !book.record("lex.first.07", 150) && book.stat("lex.first.07") == 100,
          "earliest");
    check(book.record("run.a", 90) && !book.record("run.a", 95) && book.record("run.a", 80) && book.stat("run.a") == 80, "lowest");
    check(book.record("lex.before", 0) && !book.record("lex.before", 0) && book.stats.contains("lex.before"), "the start's mark stands with 0 too");
    check(!book.record("kills", 5) && !book.stats.contains("kills"), "a key without a rule is left alone");
    // An older game reads and writes them as they are.
    const auto again = AchievementProfile::parse(book.serialize());
    check(again && again->stats == book.stats, "the profile's file keeps them");

    AchievementTracker tracker;
    check(!tracker.dirty(), "a new tracker has nothing to save");
    tracker.touch();
    check(tracker.dirty(), "the lexicon's own reason to save");
}

void readers() {
    AchievementProfile book;
    check(lexicon_totals(book).found == 0 && !lexicon_entry(book, 7).found() && !lexicon_entry(book, 99).found(), "an empty book");
    const std::vector<LexiconChange> step{{"lex.first.02", 100}, {"lex.at.02.n", 2}, {"lex.kills.02", 1}, {"lex.first.05", 100}, {"lex.wins.05", 1}, {"kills", 9}};
    check(lexicon_apply(book, step) == std::vector<int>{2, 5}, "two kinds met");
    check(lexicon_apply(book, step).empty() && lexicon_entry(book, 2).kills == 2 && !book.stats.contains("kills"), "met once");
    const auto entry = lexicon_entry(book, 2);
    check(entry.found() && entry.first == 100 && entry.places == std::array<std::uint64_t, 4>{2, 0, 0, 0} && entry.met_places() == 2, "an entry");
    book.record("lex.first.01", 50);
    book.record("lex.kills.01", 1);
    book.record("lex.before", 12300);
    const auto totals = lexicon_totals(book);
    check(totals.found == 3 && totals.kills == 3 && totals.before == 12300, "the page's head");
    const auto first = [&](LexiconOrder order) {
        const auto ids = lexicon_order(book, order);
        check(ids.size() == std::size_t(kLexiconKinds) && std::set<int>(ids.begin(), ids.end()).size() == ids.size(), "every kind once in each order");
        return std::vector<int>(ids.begin(), ids.begin() + 5);
    };
    check(first(LexiconOrder::story) == std::vector<int>{1, 2, 3, 4, 5}, "the story's order");
    check(first(LexiconOrder::name) == std::vector<int>{5, 1, 2, 3, 4}, "by name, unknown ones after them in the story's order");
    check(first(LexiconOrder::most_defeated) == std::vector<int>{2, 5, 1, 3, 4}, "by defeats, a boss by its wins");
    check(first(LexiconOrder::not_found) == std::vector<int>{3, 4, 6, 7, 8}, "not found first");
}

// ---- Counting

using Kind = dw4::engine::PortEvent::Kind;
using Event = dw4::engine::PortEvent;
constexpr std::int64_t kNow = 1'766'530'000;

// One book and one counter, player 1 at this machine, on Normal.
struct Counting {
    LexiconCounter counter;
    AchievementProfile book;
    LexiconStep step;
    std::vector<int> met; // the last step's

    Counting() {
        step.stage = "stag0101";
        step.visit = 1;
        step.live = true;
        step.local = {true, false, false, false};
        step.now_unix = kNow;
    }
    void enter(const char* stage) {
        step.stage = stage;
        ++step.visit;
    }
    std::vector<LexiconChange> play(std::vector<Event> events, std::vector<int> seen = {}) {
        auto changes = counter.observe(step, events, seen);
        met = lexicon_apply(book, changes);
        ++step.now_unix;
        return changes;
    }
    LexiconEntry at(int kind) const { return lexicon_entry(book, kind); }
};
Event hit(int slot, const char* model, bool crowned = false) { return {Kind::enemy_defeated, slot, 3, crowned ? 1 : 0, model}; }
Event boss(const char* key, bool again = false) { return {Kind::boss_defeated, -1, 0, again ? 1 : 0, key}; }

void defeats() {
    Counting run;
    // Every model of the list: the main bodies count, helpers and earlier forms never.
    for (const auto& kind : lexicon_kinds())
        for (const auto& model : kind.models) {
            const auto before = run.at(kind.id);
            run.play({hit(0, model.name), hit(0, model.name, true)});
            const auto now = run.at(kind.id);
            check(now.kills == before.kills + (model.counts ? 2 : 0) && now.crowned == before.crowned + (model.counts ? 1 : 0),
                  std::string(model.name) + ": two defeats, one with a crown");
            check(now.found() && now.fell == now.kills, std::string(model.name) + ": found with the main body's fall");
        }
    check(lexicon_totals(run.book).found == kLexiconKinds, "every kind can be found");
    run.play({hit(0, "e_crate"), hit(0, ""), hit(0, "g_box01")});
    check(lexicon_totals(run.book).kills == 2 * kLexiconKinds, "nothing else counts");

    // Whose hit: a partner's opens the loot, never the own number.
    Counting group;
    group.play({hit(1, "e_nume"), hit(-1, "e_nume")});
    check(group.at(2).kills == 0 && group.at(2).fell == 2, "a partner's defeats and one by nobody");
    group.play({hit(0, "e_nume")});
    check(group.at(2).kills == 1 && group.at(2).fell == 3, "the own one");
    for (int i = 0; i < 20; ++i) group.play({hit(1, "e_nume")});
    check(group.at(2).fell == kLexiconFell && group.at(2).kills == 1, "ten open the loot, no more are noted");
    // Couch: both players' hits are this machine's.
    group.step.local = {true, true, false, false};
    group.play({hit(1, "e_nume"), hit(0, "e_nume")});
    check(group.at(2).kills == 3, "two players at one machine");
    // Online: a guest in another slot than 0 counts its own hits.
    group.step.local = {false, false, true, false};
    group.play({hit(0, "e_nume"), hit(2, "e_nume")});
    check(group.at(2).kills == 4, "an online guest");
    // Nobody of this machine plays (a member still outside): nothing.
    group.step.local = {};
    check(group.play({hit(0, "e_nume"), boss("blosso")}, {5}).empty(), "nobody here, nothing counts");
}

void places_met() {
    Counting run;
    run.enter("dng101b1"); // Humid Cave
    run.step.difficulty = 2;
    run.play({}, {4});
    auto entry = run.at(4);
    check(run.met == std::vector<int>{4} && entry.first == kNow && entry.kills == 0, "a look finds a kind");
    check(entry.places == std::array<std::uint64_t, 4>{0, 0, std::uint64_t(1) << 5, 0}, "its place on Very Hard");
    check(run.play({}, {4}).empty() && run.play({}, {4, 5}).size() == 2, "once a visit, not with every look");
    run.enter("dng101b2");
    check(!run.play({}, {4}).empty() && run.met.empty() && run.at(4).first == kNow, "met before: the first date stays");
    check(run.at(4).met_places() == std::uint64_t(1) << 5, "the floors of a dungeon are one place");
    run.enter("dng102b1");
    run.step.difficulty = 0;
    run.play({hit(0, "e_scum")});
    check(run.at(4).places[0] == std::uint64_t(1) << 6, "a defeat notes the place as well");
    run.enter("stagml11");
    run.play({}, {2});
    check(run.at(2).found() && run.at(2).met_places() == 0, "a stage outside the list has no place");
    // Mixed enemies: the body counts, no place.
    run.step.mixed_enemies = true;
    run.enter("dng204b1");
    run.play({hit(0, "e_goburi")}, {3});
    check(run.at(1).kills == 1 && run.at(1).met_places() == 0 && run.at(3).found() && run.at(3).met_places() == 0, "mixed enemies: no place");
    // (A difficulty the list does not know.)
    run.step.mixed_enemies = false;
    run.step.difficulty = 7;
    run.enter("dng204b1");
    run.play({}, {13});
    check(run.at(13).found() && run.at(13).met_places() == 0, "another difficulty: no place");
    run.step.difficulty = 3;
    run.enter("dng101b1");
    run.play({}, {4});
    check(run.at(4).places[3] == (std::uint64_t(1) << 5), "Ultimate remembers its own places");
}

void wins() {
    Counting run;
    // A dungeon's boss: the hit, then its death script; once a visit.
    run.enter("dng101b2");
    run.play({hit(0, "e_blosso")});
    check(run.at(5).kills == 1 && run.at(5).wins == 0, "the last hit alone is no win");
    run.play({boss("blosso")});
    run.play({boss("blosso", true)});
    check(run.at(5).wins == 1 && run.at(5).places[0] == std::uint64_t(1) << 5, "Blossomon is won once a visit");
    run.enter("dng101b2");
    run.play({hit(1, "e_blosso"), boss("blosso")});
    check(run.at(5).wins == 2 && run.at(5).kills == 1, "a partner's last hit wins too");
    // A boss stage: the flag is set again with every hit while it falls, and stood before in this story.
    run.enter("stagBS01");
    run.play({hit(0, "f_apocaly"), boss("apocaly", true), boss("apocaly", true)});
    run.play({hit(0, "f_apocaly"), boss("apocaly", true)});
    check(run.at(9).wins == 1, "Apokarimon falls once a visit");
    // Mecha Rogue 04 is a boss in Vine Tunnel only.
    run.enter("dng308b3");
    run.play({hit(0, "e_mecha4"), hit(0, "e_mecha4"), hit(0, "e_mecha4"), boss("mecha4")});
    check(run.at(24).kills == 3 && run.at(24).wins == 1, "three Mecha Rogue 04, one fight");
    run.enter("dng411b1");
    run.play({hit(0, "e_mecha4")});
    run.play({boss("mecha4")});
    check(run.at(24).kills == 4 && run.at(24).wins == 1, "elsewhere it is an enemy");
    // Daemon: the earlier forms are no win.
    run.enter("stagBS06");
    run.play({hit(0, "f_devl1"), hit(0, "f_devl22"), hit(0, "e_mecha4bs")});
    check(run.at(34).kills == 0 && run.at(34).wins == 0, "Daemon's helpers");
    run.play({hit(0, "f_devl3"), boss("devl3")});
    check(run.at(34).kills == 1 && run.at(34).wins == 1, "Daemon");
    // Arukenimon and Imperialdramon have no death script: their fall is the win, by anybody.
    for (const auto& [stage, model, id] : {std::tuple{"stag0202", "e_arachne", 15}, std::tuple{"stag0404", "e_impdra", 33}}) {
        run.enter(stage);
        run.play({hit(1, model)});
        run.play({hit(0, model)});
        check(run.at(id).wins == 1 && run.at(id).kills == 1, std::string(model) + ": one win a visit");
        run.enter(stage);
        run.play({hit(-1, model)});
        check(run.at(id).wins == 2, std::string(model) + ": the next visit's");
    }
    // Every boss of the list where it is one: the engine's key wins it there.
    for (const auto& kind : lexicon_kinds())
        for (const auto& area : area_table()) {
            const int place = lexicon_place_of_stage(area.folder);
            if (place < 0 || !(kind.boss_places >> place & 1)) continue;
            Counting one;
            one.enter(area.folder);
            const std::string model = kind.models.front().name;
            one.play({hit(0, model.c_str()), boss(model.substr(2).c_str())});
            check(one.at(kind.id).wins == 1 && lexicon_totals(one.book).found == 1, std::string(kind.name) + " in " + area.folder);
        }
    run.play({boss("nobody"), boss("")});
    check(lexicon_totals(run.book).found == 6, "an unknown boss is none");
}

void gates() {
    using Gate = AchievementGate;
    const auto all = [](Gate gate) {
        Counting run;
        run.enter("dng101b2");
        run.step.gate = gate;
        run.play({hit(0, "e_nume", true), hit(0, "e_blosso"), boss("blosso")}, {4});
        return run;
    };
    for (const auto gate : {Gate::open, Gate::disabled}) { // (the lexicon has a switch of its own: achievements off do not close it)
        const auto run = all(gate);
        check(run.at(2).kills == 1 && run.at(2).crowned == 1 && run.at(5).wins == 1 && lexicon_totals(run.book).found == 3, "the open gate counts all");
    }
    for (const auto gate : {Gate::cheats, Gate::rebalancing, Gate::save_state}) {
        const auto run = all(gate);
        check(run.at(2).kills == 0 && run.at(2).crowned == 0 && run.at(2).fell == 0 && run.at(5).wins == 0, "cheats and save states count no defeat");
        check(lexicon_totals(run.book).found == 3 && run.at(4).met_places() == std::uint64_t(1) << 5, "what is met is met");
    }
    for (const auto gate : {Gate::replay, Gate::test_run, Gate::bot}) check(all(gate).book.stats.empty(), "nothing of a replay, a test run, a bot");
    // The gate opens in the middle of a visit: what was only met counts from now on.
    Counting run;
    run.step.gate = Gate::bot;
    run.play({}, {1});
    run.step.gate = Gate::open;
    run.play({}, {1});
    check(run.at(1).found(), "met again after the bot");
    // A boss won with cheats is not won by the next hit without them.
    run.enter("dng101b2");
    run.step.gate = Gate::cheats;
    run.play({boss("blosso")});
    run.step.gate = Gate::open;
    run.play({boss("blosso", true)});
    check(run.at(5).wins == 0, "a cheated win is over for the visit");
}

void start_values() {
    AchievementProfile book;
    check(lexicon_start(book, kNow) && book.stats.contains("lex.before") && lexicon_totals(book).found == 0 && lexicon_totals(book).before == 0,
          "a new book starts with nothing");
    check(!lexicon_start(book, kNow) && book.stats.size() == 1, "once");
    // An old one: the bits in the order of the dungeons' bosses (achievements.cpp).
    const std::array<int, 9> bosses{5, 7, 14, 17, 22, 24, 26, 31, 32};
    for (std::size_t bit = 0; bit < bosses.size(); ++bit) {
        AchievementTracker tracker;
        AchievementStep step;
        step.live = true;
        step.stage = "dng101b2";
        step.players[0].joined = step.players[0].local = true;
        const auto* kind = lexicon_kind(bosses[bit]);
        const std::string key = std::string(kind->models.front().name).substr(2);
        (void)tracker.observe(step, std::vector<Event>{boss(key.c_str())}, AchievementGate::open, false, kNow);
        check(tracker.profile().stat("dungeon_boss_mask") == std::int64_t(1) << bit, std::string(kind->name) + " has bit " + std::to_string(bit));
        check(lexicon_start(tracker.profile(), kNow), "its start");
        const auto entry = lexicon_entry(tracker.profile(), kind->id);
        check(entry.found() && entry.wins == 1 && entry.kills == 0 && lexicon_totals(tracker.profile()).found == 1, std::string(kind->name) + " is met and won");
    }
    // The story's last four have no bit: their achievement tells, whichever list has it.
    for (const auto& [key, id] : {std::pair{"apocaly", 9}, {"belvam", 18}, {"luce", 27}, {"devl3", 34}})
        for (const bool randomizer : {false, true}) {
            AchievementTracker tracker;
            AchievementStep step;
            step.live = true;
            step.stage = "stagbs01";
            step.players[0].joined = step.players[0].local = true;
            (void)tracker.observe(step, std::vector<Event>{boss(key)}, AchievementGate::open, randomizer, kNow - 5000);
            check(lexicon_start(tracker.profile(), kNow), "its start");
            const auto entry = lexicon_entry(tracker.profile(), id);
            check(entry.found() && entry.wins == 1 && lexicon_totals(tracker.profile()).found == 1, std::string(key) + ", defeated before, is met and won");
            check(entry.first == kNow - 5000, std::string(key) + ": on the day its achievement has");
        }
    // The day of a dungeon's boss: the first of the two lists', today where none is known, never a day to come.
    book = {};
    book.stats = {{"dungeon_boss_mask", 0b111}};
    book.unlocked = {{"boss_blossomon", kNow - 100}, {"boss_mammothmon", kNow + 100}};
    book.unlocked_randomizer = {{"boss_blossomon", kNow - 300}};
    check(lexicon_start(book, kNow) && lexicon_entry(book, 5).first == kNow - 300 && lexicon_entry(book, 7).first == kNow && lexicon_entry(book, 14).first == kNow,
          "first met: the day of the first win");
    book = {};
    book.stats = {{"kills", 12'345}, {"numemon_kills", 45}, {"dungeon_boss_mask", 0b101}};
    check(lexicon_start(book, kNow), "an old profile");
    const auto totals = lexicon_totals(book);
    check(totals.found == 3 && totals.kills == 45 && totals.before == 12'300, "Numemon has a number of its own, the rest stays together");
    check(lexicon_entry(book, 2).first == kNow && lexicon_entry(book, 2).met_places() == 0, "where is not known");
    const auto stats = book.stats;
    check(!lexicon_start(book, kNow + 5) && book.stats == stats, "the second start changes nothing");
    // The file of an older game: read, started, written, read by the older game's rules (it keeps every stat line), read again.
    const auto old = AchievementProfile::parse("DW4PROFILE 1\nunlock boss_first 1700000000\nstat kills 20\nstat numemon_kills 30\nstat dungeon_boss_mask -1\nend\n");
    check(old.has_value(), "an old file");
    auto odd = *old;
    check(lexicon_start(odd, kNow) && lexicon_totals(odd).before == 0 && lexicon_totals(odd).found == 10, "odd numbers of an old file do no harm");
    const auto again = AchievementProfile::parse(odd.serialize());
    check(again && again->stats == odd.stats && again->unlocked == old->unlocked && again->stat("kills") == 20, "a round through the file");
}

void report(const std::string& file) {
    const auto example = json::parse(file);
    check(example && (*example)["format"].str() == "dw4-lexicon-stats/1", "lexicon_stats.json");
    AchievementProfile book;
    for (const auto& [key, value] : numbers((*example)["book"])) book.stats[key] = value;
    for (const auto& [key, value] : numbers((*example)["sent"])) book.stats["sent." + key] = value;
    const auto reports = lexicon_report(book);
    const auto sent = json::parse(lexicon_report_json(reports));
    const auto& want = (*example)["kinds"];
    check(sent && sent->members.size() == want.members.size(), "the kinds that changed");
    for (const auto& [kind, fields] : want.members) check(numbers(fields) == numbers((*sent)[kind]), "kind " + kind + " as the example has it");
    check(number((*example)["answer"]["kinds"]) == std::int64_t(reports.size()), "the answer counts them");
    // A step between the batch and its answer goes out with the next one.
    book.record("lex.kills.02", 4);
    lexicon_confirm(book, reports);
    const auto next = lexicon_report(book);
    check(next.size() == 1 && next.contains(2) && next.at(2).kills == 4 && next.at(2).places[0] == 0 && next.at(2).first == 0, "only what is new");
    lexicon_confirm(book, next);
    check(lexicon_report(book).empty() && lexicon_report_json(lexicon_report(book)).empty(), "nothing left to say");
    AchievementProfile ultimate;
    ultimate.record("lex.at.34.u", 34359738368LL);
    auto extra = lexicon_report(ultimate);
    check(lexicon_report_json(extra) == R"({"34":{"u":34359738368}})", "an Ultimate sighting alone is reportable");
    lexicon_confirm(ultimate, extra);
    check(lexicon_report(ultimate).empty() && ultimate.stat("sent.lex.at.34.u") == 34359738368LL, "confirmed Ultimate sighting");
    AchievementProfile helper;
    helper.record("lex.fell.02", 6);
    check(lexicon_report(helper).empty(), "no hint for an unseen enemy");
    helper.record("lex.first.02", 1766530000);
    auto first = lexicon_report(helper);
    check(first.at(2).fell == 6, "the first meeting includes prior falls");
    helper.record("lex.fell.02", 7);
    lexicon_confirm(helper, first);
    const auto rest = lexicon_report(helper);
    check(lexicon_report_json(rest) == R"({"02":{"fell":10}})", "falls are capped totals and never personal kills");
    lexicon_confirm(helper, rest);
    check(lexicon_report(helper).empty(), "confirmed the last fall");
    // The two that are won at their defeat: one win a batch, the rest with the next ones.
    for (const int kind : {15, 33}) {
        AchievementProfile met;
        met.record(lexicon_key(LexiconStat::wins, kind), 4);
        for (int batch = 1; batch <= 4; ++batch) {
            const auto one = lexicon_report(met);
            check(one.size() == 1 && one.at(kind).wins == 1, "one win a batch");
            lexicon_confirm(met, one);
            check(met.stat("sent." + lexicon_key(LexiconStat::wins, kind)) == batch, "only that one is confirmed");
        }
        check(lexicon_report(met).empty(), "four wins, four batches");
    }
    for (const auto& kind : lexicon_kinds()) { // the longest body a batch can have
        for (const auto stat : {LexiconStat::kills, LexiconStat::crowned, LexiconStat::wins, LexiconStat::fell, LexiconStat::first})
            book.record(lexicon_key(stat, kind.id), 1'999'999'999);
        for (const auto stat : {LexiconStat::at_normal, LexiconStat::at_hard, LexiconStat::at_very_hard, LexiconStat::at_ultimate})
            book.record(lexicon_key(stat, kind.id), kind.places);
    }
    check(lexicon_report_json(lexicon_report(book)).size() < 16 * 1024, "a whole book fits a request many times");
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 3 && std::string(argv[1]) == "--export") {
            std::ofstream out(argv[2], std::ios::binary);
            if (!(out << lexicon_json())) throw std::runtime_error("cannot write the list");
            return 0;
        }
        if (argc != 3) throw std::runtime_error("usage: dw4_lexicon_tests LEXICON.JSON LEXICON_STATS.JSON | --export FILE");
        list(read_text(argv[1]));
        rules();
        readers();
        defeats();
        places_met();
        wins();
        gates();
        start_values();
        report(read_text(argv[2]));
        std::cout << "lexicon: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "lexicon: " << error.what() << '\n';
        return 1;
    }
}
