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
    check(entry.found() && entry.first == 100 && entry.places == std::array<std::uint64_t, 3>{2, 0, 0} && entry.met_places() == 2, "an entry");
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
    for (const auto& kind : lexicon_kinds()) { // the longest body a batch can have
        for (const auto stat : {LexiconStat::kills, LexiconStat::crowned, LexiconStat::wins, LexiconStat::fell, LexiconStat::first})
            book.record(lexicon_key(stat, kind.id), 1'999'999'999);
        for (const auto stat : {LexiconStat::at_normal, LexiconStat::at_hard, LexiconStat::at_very_hard}) book.record(lexicon_key(stat, kind.id), kind.places);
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
        report(read_text(argv[2]));
        std::cout << "lexicon: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "lexicon: " << error.what() << '\n';
        return 1;
    }
}
