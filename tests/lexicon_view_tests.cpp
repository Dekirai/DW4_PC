// What both F1 menus show of the Digimon Lexicon (src/game/lexicon_view.hpp):
// the head, the rows in every order, what a kind nobody met keeps to itself,
// an entry with its places, the way to the previous and next one, and the
// notices at a first meeting.
#include "lexicon_view.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::game;
using dw4::engine::PortEvent;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
void equal(const std::string& got, const std::string& want, const std::string& what) {
    check(got == want, what + ": \"" + got + "\" instead of \"" + want + "\"");
}

constexpr std::int64_t kNoon = 1798113600; // 24 December 2026, 12:00 UTC: the same day in nearly every time zone

void put(AchievementProfile& book, LexiconStat stat, int kind, std::int64_t value) { book.stats[lexicon_key(stat, kind)] = value; }

// Six kinds met, as in the picture of the list.
AchievementProfile sample() {
    AchievementProfile book;
    for (const int kind : {1, 2, 3, 4, 6, 5}) put(book, LexiconStat::first, kind, kNoon);
    put(book, LexiconStat::kills, 1, 412);
    put(book, LexiconStat::crowned, 1, 3);
    put(book, LexiconStat::at_normal, 1, 1 << 1 | 1 << 2 | 1 << 4);
    put(book, LexiconStat::at_very_hard, 1, 1 << 1 | 1 << 9);
    put(book, LexiconStat::kills, 2, 268);
    put(book, LexiconStat::at_normal, 2, 1 << 5 | 1 << 6 | 1 << 1);
    put(book, LexiconStat::kills, 3, 1096);
    put(book, LexiconStat::at_hard, 3, 1 << 2 | 1 << 6);
    put(book, LexiconStat::kills, 4, 143);
    put(book, LexiconStat::at_normal, 4, 1 << 5);
    put(book, LexiconStat::kills, 6, 57);
    put(book, LexiconStat::kills, 5, 1);
    put(book, LexiconStat::wins, 5, 2);
    put(book, LexiconStat::at_normal, 5, 1 << 5);
    return book;
}

const LexiconRow& row_of(const LexiconList& list, int kind) {
    for (const auto& row : list.rows)
        if (row.kind == kind) return row;
    throw std::runtime_error("no row " + std::to_string(kind));
}

std::string fact(const LexiconPage& page, const std::string& label) {
    for (const auto& f : page.facts)
        if (f.label == label) return f.value;
    return "(none)";
}

void head_and_rows() {
    const auto empty = lexicon_list({}, LexiconOrder::story);
    equal(empty.found, "0 of 34 found", "an empty book");
    equal(empty.defeated, "0 defeated", "an empty book's defeats");
    check(empty.before.empty() && empty.rows.size() == std::size_t(kLexiconKinds), "every kind has its row, no line about earlier defeats");

    auto book = sample();
    const auto list = lexicon_list(book, LexiconOrder::story);
    equal(list.found, "6 of 34 found", "the head");
    equal(list.defeated, "1,977 defeated", "the head's defeats");
    const auto& goburimon = row_of(list, 1);
    check(goburimon.found && &goburimon == &list.rows.front(), "the story's order starts with Goburimon");
    equal(goburimon.name, "Goburimon", "a found kind's name");
    equal(goburimon.place, "Goblin Pass and 3 more places", "the places of every difficulty, each once");
    equal(goburimon.count + " " + goburimon.unit, "412 defeated", "its defeats");
    equal(goburimon.tile, "G", "its tile while the picture is on its way");
    equal(row_of(list, 3).place, "Abyss of Grief and 1 more place", "one more place");
    equal(row_of(list, 3).count, "1,096", "thousands are grouped");
    equal(row_of(list, 4).place, "Humid Cave", "one place alone");
    equal(row_of(list, 6).place, "Death Valley", "found without a place (a shuffled run): the area");
    equal(row_of(list, 5).count + " " + row_of(list, 5).unit, "2 won", "a boss is won, whoever hit last");

    book.stats[std::string(kLexiconBefore)] = 12300;
    equal(lexicon_list(book, LexiconOrder::story).before, "12,300 earlier defeats were not counted by kind.", "earlier defeats");
    book.stats[std::string(kLexiconBefore)] = 1;
    equal(lexicon_list(book, LexiconOrder::story).before, "1 earlier defeat was not counted by kind.", "one earlier defeat");
    book.stats[std::string(kLexiconBefore)] = 0;
    check(lexicon_list(book, LexiconOrder::story).before.empty(), "none: no line");
}

// Nothing on the page gives away a kind that was not met.
void unknown_kinds() {
    const auto book = sample();
    for (const auto order : {LexiconOrder::story, LexiconOrder::name, LexiconOrder::most_defeated, LexiconOrder::not_found})
        for (const auto& row : lexicon_list(book, order).rows) {
            const auto& kind = *lexicon_kind(row.kind);
            if (row.found) continue;
            const std::string what = std::string(kind.name) + ", not met";
            equal(row.name, "???", what);
            equal(row.place, std::string("Somewhere in ") + lexicon_area_name(kind.area), what);
            equal(row.count + row.unit, "Not found", what);
            equal(row.tile, "?", what);
            const auto page = lexicon_entry_page(book, row.kind, order);
            check(!page.found && page.name.empty() && page.facts.empty() && page.places.empty() && page.unknown.empty() && page.tile.empty(),
                  what + ": there is no page");
        }
    equal(row_of(lexicon_list(book, LexiconOrder::story), 10).place, "Somewhere in Dry Land", "the area is said");
    check(!lexicon_entry_page(book, 0, LexiconOrder::story).found && !lexicon_entry_page(book, 35, LexiconOrder::story).found, "no such kind");
}

void orders() {
    const auto book = sample();
    const auto first = [&](LexiconOrder order, std::size_t n) {
        std::string names;
        const auto list = lexicon_list(book, order);
        for (std::size_t i = 0; i < n; ++i) names += (i ? ", " : "") + list.rows[i].name;
        return names;
    };
    equal(first(LexiconOrder::story, 7), "Goburimon, Numemon, Ogremon, Sukamon, Blossomon, Kokatorimon, ???", "Story");
    equal(first(LexiconOrder::name, 7), "Blossomon, Goburimon, Kokatorimon, Numemon, Ogremon, Sukamon, ???", "Name");
    equal(first(LexiconOrder::most_defeated, 6), "Ogremon, Goburimon, Numemon, Sukamon, Kokatorimon, Blossomon", "Most defeated");
    equal(first(LexiconOrder::not_found, 2), "???, ???", "Not found yet");
    std::string round;
    auto order = LexiconOrder::story;
    for (int i = 0; i < 4; ++i, order = lexicon_next_order(order)) round += lexicon_order_text(order) + " | ";
    equal(round, "Order: Story | Order: Name | Order: Most defeated | Order: Not found yet | ", "the button's four orders");
    check(order == LexiconOrder::story, "and round again");
    check(lexicon_page_order() == LexiconOrder::story, "the story's order at the start");
    lexicon_page_order() = LexiconOrder::name;
    check(lexicon_page_order() == LexiconOrder::name, "both menus keep one order");
    lexicon_page_order() = LexiconOrder::story;
}

void entries() {
    auto book = sample();
    const auto page = lexicon_entry_page(book, 1, LexiconOrder::story);
    check(page.found, "Goburimon's page");
    equal(page.name, "Goburimon", "its name");
    equal(fact(page, "Defeated by you"), "412", "defeats");
    equal(fact(page, "With a crown"), "3", "crowned ones");
    equal(fact(page, "First met"), "24 Dec 2026", "the first meeting");
    equal(fact(page, "Won"), "(none)", "nothing to win");
    check(page.facts.back().label == "First met", "the date stands last");
    check(page.places.size() == 4, "four places met");
    equal(page.places[0].name + " / " + page.places[0].region + " / " + page.places[0].difficulties, "Goblin Pass / Death Valley / Normal, Very Hard",
          "a place with its difficulties");
    equal(page.places[3].name + " / " + page.places[3].region + " / " + page.places[3].difficulties, "Guard Room / Fortress / Very Hard",
          "the region as the loading card says it");
    equal(page.unknown, "3 more places unknown", "how many are missing, not which");
    equal(fact(lexicon_entry_page(book, 2, LexiconOrder::story), "With a crown"), "(none)", "no crowned one yet: no line");

    const auto boss = lexicon_entry_page(book, 5, LexiconOrder::story);
    equal(fact(boss, "Won"), "2", "a boss");
    equal(fact(boss, "Defeated by you"), "(none)", "a boss shows only its wins");
    equal(boss.unknown, "1 more place unknown", "one place missing");
    check(boss.places[0].locked.empty(), "a boss win reveals its loot");
    check(page.places[0].step(0, 1) == 2 && page.places[0].step(0, -1) == 2, "skip unseen lists in both directions");
    // A boss in one place, an ordinary enemy in the others: both numbers.
    put(book, LexiconStat::first, 24, kNoon);
    put(book, LexiconStat::kills, 24, 9);
    put(book, LexiconStat::at_ultimate, 24, (1LL << 11) | (1LL << 26));
    const auto before = lexicon_entry_page(book, 24, LexiconOrder::story);
    check(before.places.size() == 2 && before.places[0].locked.starts_with("1 more") && !before.places[1].locked.empty(),
          "a mixed kind has two separate requirements");
    equal(fact(lexicon_entry_page(book, 24, LexiconOrder::story), "Won"), "(none)", "Mecha Rogue 04, only met as an ordinary enemy");
    put(book, LexiconStat::wins, 24, 1);
    const auto both = lexicon_entry_page(book, 24, LexiconOrder::story);
    check(!both.places[0].locked.empty() && both.places[1].locked.empty(), "a boss win applies to the boss place only");
    put(book, LexiconStat::fell, 24, 10);
    check(lexicon_entry_page(book, 24, LexiconOrder::story).places[0].locked.empty(), "helpers unlock a normal list too");
    equal(fact(both, "Won") + ", " + fact(both, "Defeated by you"), "1, 9", "Mecha Rogue 04, won and defeated");
    equal(row_of(lexicon_list(book, LexiconOrder::story), 24).unit, "defeated", "its row counts the defeats");
    // Every place met: no line about others.
    put(book, LexiconStat::at_hard, 5, 1 << 2);
    check(lexicon_entry_page(book, 5, LexiconOrder::story).unknown.empty(), "nothing unknown any more");
}

void neighbours() {
    const auto book = sample();
    auto page = lexicon_entry_page(book, 1, LexiconOrder::story);
    check(page.next == 2 && page.previous == 6, "the next found one, round the ends");
    page = lexicon_entry_page(book, 1, LexiconOrder::name);
    check(page.previous == 5 && page.next == 6, "in the order the list has");
    AchievementProfile one;
    put(one, LexiconStat::first, 7, kNoon);
    page = lexicon_entry_page(one, 7, LexiconOrder::story);
    check(page.found && page.previous == 0 && page.next == 0, "the only one has none beside it");
}

void paragraph() {
    equal(one_paragraph("Digimon with horrendous\npower. Resurrected \nfrom ancient ice. "), "Digimon with horrendous power. Resurrected from ancient ice.",
          "the card's line breaks");
    equal(one_paragraph(" \r\n"), "", "nothing");
}

void notices() {
    LexiconNotices n;
    const std::vector<PortEvent> none;
    const auto step = [&](double now, bool bar = false, bool on = true) { return n.step(now, "stag0101", 1, none, bar, on); };
    check(step(0) == 0 && !n.waiting(), "nothing met");
    const std::vector<int> three{1, 2, 3};
    n.met(three, "stag0101", 1);
    check(n.waiting() && step(10) == 1, "the first at once");
    check(step(10.1) == 0 && step(13.9) == 0 && step(14.1) == 2 && step(18.2) == 3 && step(30) == 0, "one at a time");
    // A boss fight: what was met before it waits, the boss's own notice too.
    const std::vector<int> two{4, 5};
    n.met(two, "dng101b2", 2);
    const auto dungeon = [&](double now, std::span<const PortEvent> events, bool bar) { return n.step(now, "dng101b2", 2, events, bar, true); };
    check(dungeon(40, none, false) == 0 && dungeon(50, none, true) == 0, "not at its entrance, not while its bar shows");
    PortEvent fell;
    fell.kind = PortEvent::Kind::boss_defeated;
    fell.text = "blosso";
    check(dungeon(60, std::vector{fell}, true) == 0, "the bar is still there");
    check(dungeon(61, none, false) == 4 && dungeon(66, none, false) == 5, "after it, in their order");
    // Another stage ends the wait (the boss was left standing).
    n.met(std::vector{7}, "dng102b3", 3);
    check(n.step(70, "dng102b3", 3, none, false, true) == 0 && n.step(71, "stag0102", 4, none, false, true) == 7, "the player left");
    // Daemon's forms change the stage, not the fight.
    n.met(std::vector{34}, "stagbs04", 5);
    check(n.step(80, "stagbs04", 5, none, false, true) == 0 && n.step(81, "stagbs05", 6, none, false, true) == 0, "the second form");
    fell.text = "devl3";
    check(n.step(90, "stagbs06", 7, std::vector{fell}, false, true) == 34, "fallen");
    // Arukenimon has no boss_defeated of its own.
    n.met(std::vector{15}, "stag0202", 8);
    check(n.step(100, "stag0202", 8, none, false, true) == 0, "Arukenimon stands");
    PortEvent down;
    down.kind = PortEvent::Kind::enemy_defeated;
    down.text = "e_arachne";
    check(n.step(101, "stag0202", 8, std::vector{down}, false, true) == 15, "Arukenimon fell");
    // Switched off: nothing now, nothing later.
    n.met(three, "stag0101", 9);
    check(n.step(110, "stag0101", 9, none, false, false) == 0 && !n.waiting() && n.step(120, "stag0101", 9, none, false, true) == 0, "switched off");
}
} // namespace

int main() {
    try {
        head_and_rows();
        unknown_kinds();
        orders();
        entries();
        neighbours();
        paragraph();
        notices();
    } catch (const std::exception& error) {
        std::cerr << "lexicon view tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "lexicon view tests passed (" << checks << " checks)\n";
    return 0;
}
