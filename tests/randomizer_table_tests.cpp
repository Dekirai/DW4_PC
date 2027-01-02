// The randomizer's options as numbers (dw4/engine/randomizer_options.hpp) and
// the table of their names and texts (src/game/randomizer_table.hpp), without
// an engine: which runs are taken and which refused, bit by bit; that the
// table names every way of playing exactly once and in words the players
// know; and that data/online/randomizer_options.json (argument 1) is the table
// written out.
//   dw4_randomizer_table_tests --export FILE   writes the file anew
#include "randomizer_table.hpp"

#include "dw4/engine/randomizer_options.hpp"

#include <bit>
#include <cctype>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
namespace rules = dw4::engine::randomizer;
namespace option = dw4::engine::randomizer::option;
namespace table = dw4::game::randomizer_table;
using rules::OptionFault;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

// Every set of the twelve named bits and every single bit above them, against the
// rule written a second time field by field.
void sets() {
    int online = 0, offline = 0;
    for (std::uint32_t set = 0; set < 4096; ++set) {
        const auto at = "options " + std::to_string(set);
        const std::uint32_t loot = set & 3, enemies = set >> 2 & 3, entrances = set >> 4 & 3;
        const bool reserved = set >> 9 & 1;
        const bool known = loot != 3 && enemies != 3 && entrances <= 1 && !reserved;
        check((rules::check_options(set) == OptionFault::none) == known, at + ": known ways only");
        const auto fault = rules::check_run(rules::kRulesPlaces, 1, set);
        const auto expected = !known ? OptionFault::unknown : loot == 2 ? OptionFault::offline_only : set == 0 ? OptionFault::nothing : OptionFault::none;
        check(fault == expected, at + ": the run of an online Digimon");
        offline += known;
        online += fault == OptionFault::none;
        // A game's rules: the same without the Digimon's own options.
        const bool own = set >> 8 & 1;
        check((rules::check_world(rules::kRulesPlaces, 1, set) == OptionFault::none) == (expected == OptionFault::none && !own), at + ": the rules of a game");
        if (own) check(rules::check_world(rules::kRulesPlaces, 1, set) == OptionFault::not_world, at + ": a Digimon's option in a game's rules is named so");
        check((rules::world_options(set) & rules::kDigimonOptions) == 0, at + ": a game sends no option of a Digimon");
        if (expected == OptionFault::none && rules::world_options(set) != 0)
            check(rules::check_world(rules::kRulesPlaces, 1, rules::world_options(set)) == OptionFault::none, at + ": what a host's game sends is taken");
    }
    check(offline == 3 * 3 * 2 * 2 * 16, "every known way with every other, offline: " + std::to_string(offline));
    check(online == 2 * 3 * 2 * 2 * 16 - 1, "and online: " + std::to_string(online));
    for (int bit = 12; bit < 32; ++bit) {
        check(rules::check_options(1u << bit) == OptionFault::unknown, "bit " + std::to_string(bit) + " is unknown");
        check(rules::check_run(rules::kRulesPlaces, 1, rules::kPresetFull | 1u << bit) == OptionFault::unknown, "beside known ones too");
        check(rules::check_world(rules::kRulesPlaces, 1, option::loot_places | 1u << bit) == OptionFault::unknown, "and in a game's rules");
    }
    check((rules::kWorldOptions & rules::kDigimonOptions) == 0 && (rules::kWorldOptions | rules::kDigimonOptions) == 4095, "every bit belongs to the game or to the Digimon");
    for (unsigned flags = 0; flags < 64; ++flags) {
        const auto options = rules::custom_options(flags);
        check(rules::custom_flags(options) == flags && rules::custom_flags(rules::world_options(options)) == flags, "share code flags round-trip");
        check(rules::check_run(2, 1, options) == OptionFault::none, "every custom combination is legal online");
        const rules::Run run{41, 2, options};
        check(rules::online_run(run, true) && rules::online_run(run.world(), false), "personal and shared variants accepted");
        check(!rules::online_run(run, false) && !rules::online_run(run.world(), true), "personal and shared variants stay separate");
        const auto code = rules::parse_code(std::to_string(flags) + "-2147483647");
        check(code && code->flags == flags && code->seed == rules::kSeedLast, "read the full code");
    }
    for (const auto* code : {"", "-1", "3-", "3-0", "64-1", "3-2147483648", "3-2x", "3--34", "5-12-13"})
        check(!rules::parse_code(code), "invalid share code");
}

void runs() {
    const auto run = [](int number, std::uint32_t seed) { return rules::check_run(number, seed, rules::kPresetLight); };
    check(run(2, 1) == OptionFault::none && run(2, 2147483647u) == OptionFault::none, "seeds 1 to 2147483647");
    check(run(2, 0) == OptionFault::seed && run(2, 2147483648u) == OptionFault::seed && run(2, 4294967295u) == OptionFault::seed, "no other seed");
    for (const int number : {0, 1, 3, 255}) check(run(number, 1) == OptionFault::rules, "rules " + std::to_string(number) + " are not played online");
    check(rules::kRulesFree == 1 && rules::kRulesCurrent == 2, "the numbers of the rules");
    check(rules::check_world(0, 0, 0) == OptionFault::none, "the original game");
    check(rules::check_world(0, 5, 0) == OptionFault::rules && rules::check_world(2, 0, 0) == OptionFault::seed && rules::check_world(2, 5, 0) == OptionFault::nothing,
          "nothing between the original and a randomizer");
    // The two presets are numbers other programs keep.
    check(rules::kPresetLight == 265 && rules::kPresetFull == 281, "Light is 265, Full is 281");
}

void words() {
    std::set<std::string> ids;
    std::uint32_t online = 0;
    for (const auto& o : table::options()) {
        const std::string at = std::string("option ") + o.id;
        check(ids.insert(o.id).second, at + " stands once");
        const std::uint32_t field = o.mask >> std::countr_zero(o.mask);
        check(field == 1 || field == 3, at + ": a field of one or two bits");
        check(o.value != 0 && (o.value & ~o.mask) == 0, at + ": a value of its own field");
        check(rules::check_options(o.value) == OptionFault::none, at + " is known");
        check((rules::check_run(2, 1, o.value) == OptionFault::none) == o.online, at + ": online or not as the rules say");
        check(o.world == ((o.mask & rules::kWorldOptions) != 0) && o.world == ((o.mask & rules::kDigimonOptions) == 0), at + ": whose option it is");
        check(o.world == (*o.question != 0), at + ": the question lists the host's options and no other");
        check(*o.name && *o.create && *o.website && *o.stays, at + " has its texts");
        if (o.online) online |= o.value;
    }
    check(online == (rules::kPresetFull | rules::kPresetChaos | rules::kExtraRules), "all online options are described");
    std::uint32_t reserved = 0;
    for (const auto& r : table::reserved()) check(ids.insert(r.id).second && std::has_single_bit(r.mask) && !(reserved & r.mask), std::string("reserved: ") + r.id), reserved |= r.mask;
    check(reserved == rules::kReservedOptions, "every reserved bit has a name");
    ids.clear();
    for (const auto& p : table::presets()) {
        check(ids.insert(p.id).second && table::preset(p.id) == &p && table::preset_of(p.options) == &p, std::string("preset ") + p.id);
        if (p.options) check(rules::check_run(2, 1, p.options) == OptionFault::none, std::string("a run: ") + p.id);
    }
    check(table::presets().size() == 4 && table::presets()[0].options == 0, "the original game is the first choice");
    check(table::preset("light")->options == rules::kPresetLight && table::preset("full")->options == rules::kPresetFull, "Light and Full");
    check(table::preset("chaos")->options == 277 && !table::preset_of(1), "Chaos and unknown preset");
    ids.clear();
    for (const auto& s : table::sentences()) check(ids.insert(s.id).second && table::sentence(s.id) == s.text, std::string("sentence ") + s.id);
    check(*table::sentence("question.nothing") == 0, "an unknown sentence is empty");

    // Every text: the fonts of the game's menus have ASCII, no word the
    // players do not know, no person as he or she, and only the two places.
    const auto plain = [](const std::string& at, std::string_view text) {
        for (const char c : text) check(c >= ' ' && c <= '~', at + ": plain characters: " + std::string(text));
        std::string words = " ";
        for (const char c : text) words += std::isalpha(static_cast<unsigned char>(c)) ? char(std::tolower(static_cast<unsigned char>(c))) : ' ';
        words += ' ';
        for (const char* word : {" grade ", " grades ", " he ", " his ", " him ", " she ", " her ", " tier "})
            check(words.find(word) == std::string::npos, at + ": the word" + word + "in: " + std::string(text));
        std::string rest(text);
        for (const std::string_view place : {"{host}", "{box}"})
            for (auto found = rest.find(place); found != std::string::npos; found = rest.find(place)) rest.erase(found, place.size());
        check(rest.find_first_of("{}") == std::string::npos, at + ": an unknown place in: " + std::string(text));
        check(text.empty() || (text.front() != ' ' && text.back() != ' ' && text.find("  ") == std::string_view::npos), at + ": spaces in: " + std::string(text));
    };
    for (const auto& o : table::options())
        for (const char* text : {o.name, o.create, o.question, o.website, o.stays}) plain(o.id, text);
    for (const auto& p : table::presets())
        for (const char* text : {p.name, p.brief, p.text}) plain(p.id, text);
    for (const auto& s : table::sentences()) plain(s.id, s.text);
}

void lists() {
    check(table::list(rules::kPresetFull, true) == "Loot: each place has its own, as strong as before\nEnemies: another kind in every wave\n"
                                                  "Entrances: lead to other dungeons of the area",
          "the question before a game with Full:\n" + table::list(rules::kPresetFull, true));
    check(table::list(rules::kPresetLight, true) == "Loot: each place has its own, as strong as before\nEnemies: another kind in every wave", "and with Light");
    check(table::list(rules::world_options(rules::kPresetFull), true) == table::list(rules::kPresetFull, true), "a guest reads the same from the game's rules");
    const auto own = table::list(rules::kPresetFull, false);
    check(own.find("Start weapon: Specialty, pistol and a random weapon") != std::string::npos && own.find("The strength stays the same.") != std::string::npos, "the list of one's own Digimon:\n" + own);
    check(table::list(0, false).empty() && table::list(option::start_weapon, true).empty(), "nothing on, nothing listed");
    check(table::fill(table::sentence("question.title"), "kestrel") == "kestrel plays in the Randomizer", "the host's name");
    check(table::fill(table::sentence("status.host"), "{box}", 3) == "Randomizer ({box}'s rules)", "a name is never read as a place");
    check(table::fill(table::sentence("confirm.box"), "", 3) == "Box 3 becomes a Randomizer Digimon with these settings:", "the box");
}

void golden(const std::string& path) {
    std::ifstream in(path); // (text mode: a checkout with CR line ends reads the same)
    check(bool(in), "no file " + path);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    check(text == table::json(), "data/online/randomizer_options.json is the table (regenerate: dw4_randomizer_table_tests --export FILE)");
    check(text.find("\"options\": 281") != std::string::npos, "with the numbers of the presets");
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc >= 3 && std::string_view(argv[1]) == "--export") {
            std::ofstream out(argv[2], std::ios::binary);
            out << table::json();
            if (!out.flush()) throw std::runtime_error(std::string("cannot write ") + argv[2]);
            return 0;
        }
        sets();
        runs();
        words();
        lists();
        if (argc < 2) throw std::runtime_error("argument 1: data/online/randomizer_options.json");
        golden(argv[1]);
    } catch (const std::exception& error) {
        std::cerr << "randomizer table test failed after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
    std::cout << "randomizer table tests passed (" << checks << " checks)\n";
    return 0;
}
