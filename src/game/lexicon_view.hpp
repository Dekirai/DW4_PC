#pragma once

// What the menus show of the Digimon Lexicon (lexicon.hpp): the list and an
// entry in words, for the PC's tab (f1_lexicon.cpp) and the console menu's
// pages (console_lexicon.cpp) alike, and the notice at a first meeting. Both
// menus draw the same lines, so they always agree on
//
//   kinds nobody met    "???" and the area alone: no name, no place, no text;
//   places              only those met; how many are missing, never which;
//   bosses              "Won", for everybody who was there. A kind that is a
//                       boss in one place and an ordinary enemy in another
//                       (Mecha Rogue 04 and 05) shows both numbers.
//
// No SDL / ImGui and no engine here (tests/lexicon_view_tests.cpp); the
// original's introduction card comes from lexicon_texts.hpp.
#include "lexicon.hpp"

#include <cstdint>
#include <deque>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dw4::game {

// ---- The list

struct LexiconRow {
    int kind{};       // its id
    bool found{};
    std::string name;  // "Goburimon", "???"
    std::string place; // "Goblin Pass and 3 more places", "Somewhere in Death Valley"
    std::string count; // "412", a boss's wins; not found: "Not found"
    std::string unit;  // "defeated", "won"; not found: empty
    std::string tile;  // what the tile says while there is no picture: "G", "?"
};

struct LexiconList {
    std::string found;    // "6 of 34 found"
    std::string defeated; // "1,064 defeated"
    std::string before;   // "12,300 earlier defeats were not counted by kind.", or empty
    std::vector<LexiconRow> rows; // every kind, in the order asked for
};
LexiconList lexicon_list(const AchievementProfile& book, LexiconOrder order);

// The order both menus show, kept while the program runs; X and the button
// take the next one.
LexiconOrder& lexicon_page_order();
LexiconOrder lexicon_next_order(LexiconOrder order);
std::string lexicon_order_text(LexiconOrder order); // "Order: Story"

// ---- An entry

struct LexiconFact {
    enum class Look : std::uint8_t { plain, count, crown };
    std::string label, value; // "Defeated by you", "412"
    Look look = Look::plain;
};

struct LexiconMetPlace {
    int id{};
    std::string name, region;  // "Goblin Pass", "Death Valley"
    std::string difficulties;  // "Normal, Very Hard"
    std::array<bool, 4> seen{};
    std::string locked;
    bool chests{};

    int step(int difficulty, int direction) const; // skip unseen difficulties
};
inline constexpr std::array kLexiconDifficulties = {"Normal", "Hard", "Very Hard", "Ultimate"};

struct LexiconPage {
    bool found{}; // false: nothing else is filled in, there is no page
    std::string name, tile;
    std::vector<LexiconFact> facts;
    std::vector<LexiconMetPlace> places;
    std::string unknown; // "3 more places unknown", or empty
    int previous{}, next{}; // the found kinds beside it in this order, round the ends; 0: it is the only one
};
LexiconPage lexicon_entry_page(const AchievementProfile& book, int kind, LexiconOrder order);

// "24 Dec 2026", by this machine's clock.
std::string lexicon_date(std::int64_t unix_seconds);
// The card's text as one paragraph: the game breaks its lines for a narrow box.
std::string one_paragraph(std::string_view text);

// ---- The notice at a first meeting ("Lexicon: Goburimon")

// One at a time, and none in a boss fight: what was met then waits. A boss is
// met before its bar shows, so its own meeting starts the wait; it ends when
// the boss falls or another stage loads (not between the forms of a boss that
// stands in this one place: Daemon's three stages are one fight).
class LexiconNotices {
public:
    static constexpr double kSeconds = 4.0; // how long one stands

    // The kinds the open book has found in this step, met in this stage.
    void met(std::span<const int> kinds, std::string_view stage, std::uint64_t visit);
    bool waiting() const { return !kinds_.empty(); }
    // Once a step: the kind whose notice comes up now, 0: none.
    // `boss_bar`: a boss's HP bar shows. `on`: the unlock notices are switched
    // on; off, nothing is kept for later.
    int step(double now, std::string_view stage, std::uint64_t visit, std::span<const engine::PortEvent> events, bool boss_bar, bool on);

private:
    std::deque<int> kinds_;
    int boss_{};            // the boss that was met and has not fallen, 0: none
    std::uint64_t fight_{}; // ... in this visit
    double until_{};        // the notice that shows now ends
};

} // namespace dw4::game
