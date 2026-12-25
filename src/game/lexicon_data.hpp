#pragma once

// The Digimon Lexicon's list: the 34 kinds of enemy a player would tell
// apart and the 43 places where one stands. The website shows the same list:
// data/online/lexicon.json is this table (lexicon_json(); ctest lexicon
// compares them, docs/DEVELOPMENT.md "The contract with the server").
//
// Numbers are for ever: a kind's id is in the keys of the profile and of the
// server's counters ("lex.kills.07"), a place's id is its bit in the masks.
// A later kind or place takes the next number.
//
// Names and numbers only, no sentence of the disc: a kind's introduction card
// is named by its keys in the stage's text pack.
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace dw4::game {

inline constexpr int kLexiconKinds = 34;  // ids 1..34
inline constexpr int kLexiconPlaces = 43; // ids 0..42

struct LexiconPlace {
    int id;
    const char* name;   // "Goblin Pass"
    const char* region; // as its loading card says: "Death Valley", "Fortress"
    const char* area;   // the area's key: "death_valley"
};

struct LexiconArea {
    const char* key;
    const char* name;
};

struct LexiconModel {
    const char* name; // as the engine names it: "e_nume"
    bool counts;      // the main body: its fall is a defeat of the kind (helpers and earlier forms only show it)
};

// The introduction card's four lines, as "mswk" keys of <stage>/separate/usa_pack.igb.
struct LexiconTextKeys {
    const char* stage = nullptr; // null: the disc has no card for this kind
    int name{}, type{}, attack{}, description{};
};

struct LexiconKind {
    int id;
    const char* name;
    const char* area; // of its first place; the kinds are in the story's order
    int card;         // the album's card (art/cards/card_NN.png of the web export), 0: none
    std::span<const LexiconModel> models;
    LexiconTextKeys text;
    std::uint64_t places;      // where it stands (bit: the place's id), all difficulties
    std::uint64_t boss_places; // where it is the boss (PortEvent boss_defeated wins it there)
    // A boss without a death script: no boss_defeated ever comes, its
    // enemy_defeated is the win, once a visit.
    bool win_at_defeat;
};

std::span<const LexiconKind> lexicon_kinds();   // kinds()[id - 1]
std::span<const LexiconPlace> lexicon_places(); // places()[id]
std::span<const LexiconArea> lexicon_areas();   // in the story's order

const LexiconKind* lexicon_kind(int id); // null: no such kind
// A model's kind (upper or lower case); `counts`: whether it is the main body.
const LexiconKind* lexicon_kind_of_model(std::string_view model, bool* counts = nullptr);
// The kind of a boss_defeated event ("blosso", "apocaly": PortEvent::text).
const LexiconKind* lexicon_kind_of_boss(std::string_view boss_key);
// The place a stage folder belongs to, -1: none of the list.
int lexicon_place_of_stage(std::string_view stage);
const char* lexicon_area_name(std::string_view area); // "" for an unknown key

// data/online/lexicon.json (LF line ends).
std::string lexicon_json();

} // namespace dw4::game
