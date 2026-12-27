#pragma once

// The randomizer's options, presets and sentences for players: one table for
// the game's menus and the website. The numbers are those of
// dw4/engine/randomizer_options.hpp. data/online/randomizer_options.json is this table
// written out (dw4_randomizer_table_tests --export FILE); a ctest compares the
// two byte for byte.
//
// Words: the players know "loot", "kinds" and "strength", not "grade"; people
// are "they"; no text promises a number.
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace dw4::game::randomizer_table {

struct Option {
    const char* id;
    std::uint32_t mask;  // the option's bits
    std::uint32_t value; // the way of playing it this row is about
    bool world;          // the host's, for everybody in the game (else the Digimon's own)
    bool online;         // false: only an offline game plays it
    const char* name;
    const char* create;   // beside the name when the Digimon is created
    const char* question; // before a player enters such a game ("" for a Digimon's own option)
    const char* website;  // the website's first column, below the name
    const char* stays;    // the website: what does not change
};
// In the order of the menus.
std::span<const Option> options();

struct Preset {
    const char* id;
    std::uint32_t options; // 0: the original game
    const char* name;
    const char* brief; // where the word Randomizer stands already
    const char* text;
};
std::span<const Preset> presets();
const Preset* preset(std::string_view id);
// The preset with exactly these options, nullptr for any other set.
const Preset* preset_of(std::uint32_t options);

// Bits that have a name but no release that plays them.
struct Reserved {
    const char* id;
    std::uint32_t mask;
};
std::span<const Reserved> reserved();

// The sentences around the lists. {host} is the account name of the game's
// host, {box} the number of the box.
struct Sentence {
    const char* id;
    const char* text;
};
std::span<const Sentence> sentences();
// The text of a sentence, "" for an unknown id.
const char* sentence(std::string_view id);
// The same with the places filled in.
std::string fill(std::string_view text, std::string_view host, int box = 0);

// The rows of a list: the options that are on in `set`, in the menus' order;
// `world_only` for the question before a host's game.
std::string list(std::uint32_t set, bool world_only);

// data/online/randomizer_options.json.
std::string json();

} // namespace dw4::game::randomizer_table
