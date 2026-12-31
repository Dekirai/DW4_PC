// The Digimon Lexicon's introduction cards (src/game/lexicon_texts.hpp): the
// characters the menus can draw, the display language, and with the game data
// (DW4_TEST_DATA or the first argument; never in the repository) all 26 cards
// of the disc in English and in German. Without the data that part is skipped.
#include "lexicon_data.hpp"
#include "lexicon_loot.hpp"
#include "lexicon_texts.hpp"

#include "dw4/i18n/game_text.hpp"
#include "dw4/resources.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::game;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
void equal(const std::string& got, const std::string& want, const std::string& what) {
    check(got == want, what + ": \"" + got + "\" instead of \"" + want + "\"");
}

void characters() {
    equal(LexiconDrop{"Weapons", "Example α", "common"}.menu_name(), "Example Alpha", "grades in the menu font");
    equal(LexiconDrop{"Key items", "MRδ04 ID", "always"}.menu_name(), "MR Delta 04 ID", "a grade inside a key's name");
    equal(lexicon_plain(u"Mutant Digimon "), "Mutant Digimon", "a space at the end");
    equal(lexicon_plain(u"One \r\ntwo\r\n"), "One\ntwo", "the game's line breaks");
    equal(lexicon_plain(u"1\u30422\u3044"), "1/2;", "the cells of '/' and ';'");
    equal(lexicon_plain(u"\u201eA\u201c \u2013 it\u2019s\u2026"), "\"A\" - it's...", "typographic signs the menus' fonts lack");
    equal(lexicon_plain(u"Gef\u00e4hrlich"), "Gef\xc3\xa4hrlich", "an umlaut stays, in UTF-8");
}

void language() {
    LexiconCard card;
    card.type = u"Ancient Animal Digimon ";
    card.attack = u"Tusk Crusher";
    card.description = u"One\r\ntwo";
    const auto english = lexicon_text(card, nullptr, 7);
    equal(english.type + "|" + english.attack + "|" + english.description, "Ancient Animal Digimon|Tusk Crusher|One\ntwo", "no language chosen");
    const auto parsed = dw4::i18n::GameTextCatalog::parse("id\tenglish\ttranslation\n"
                                                          "\tTusk Crusher\tElfenbein\n"
                                                          "\tOne{BR}two\tEins{BR}zwei\n"
                                                          "dng102b3/mswk63107\tOne{BR}two\tDrei{BR}vier\n");
    check(parsed.accepted == 3, "the made-up catalog loads");
    const auto text = lexicon_text(card, parsed.catalog.get(), 7);
    equal(text.type, "Ancient Animal Digimon", "not translated: English stays");
    equal(text.attack, "Elfenbein", "translated by its text");
    equal(text.description, "Drei\nvier", "translated by its place, as the story does");
}

std::string file_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

void loot(const dw4::MountedResources& resources) {
    const LexiconLootSource source(resources);
    const auto goblin_pass = source.read(resources, 1);
    const auto& normal = goblin_pass.for_kind(1, 0);
    const auto has = [](const auto& rows, std::string_view name, std::string_view band, bool last = false) {
        return std::any_of(rows.begin(), rows.end(), [&](const auto& item) {
            return item.name.starts_with(name) && item.band == band && item.last == last;
        });
    };
    check(has(normal, "Bits", "common") && has(normal, "HP Disk", "common"), "Goburimon's common finds");
    check(has(normal, "Battle Hawk α", "common"), "one weapon grade keeps its whole name");
    check(has(normal, "Raise Disk", "rare"), "Goburimon's rare find");
    check(normal != goblin_pass.for_kind(1, 1), "difficulty changes the list");
    check(goblin_pass.for_kind(1, 3) == goblin_pass.for_kind(1, 2), "Ultimate's base list is Very Hard");
    check(has(source.read(resources, 5).for_kind(5, 0), "Blosso ID", "always"), "Blossomon's key");
    check(has(source.read(resources, 26).for_kind(24, 0), "MR", "always", true), "Vine Tunnel's last enemy key");
    check(source.read(resources, 35).for_kind(34, 0).empty(), "no invented drops for Daemon");
}

void disc(const std::string& data, const std::string& german_file) {
    const auto resources = dw4::MountedResources::open(data);
    loot(resources);
    const auto german = dw4::i18n::GameTextCatalog::parse(file_text(german_file));
    check(german.accepted > 1000, "the German catalog loads: " + german_file);
    int cards = 0, none = 0, translated = 0;
    for (const auto& kind : lexicon_kinds()) {
        const auto card = read_lexicon_card(resources, kind.id);
        const std::string name = kind.name;
        if (!card) {
            ++none;
            check(!kind.text.stage, name + ": its card is missing on this disc");
            continue;
        }
        ++cards;
        const auto en = lexicon_text(*card, nullptr, kind.id), de = lexicon_text(*card, german.catalog.get(), kind.id);
        for (const auto* t : {&en, &de}) {
            check(!t->type.empty() && !t->attack.empty() && !t->description.empty(), name + ": type, attack and description");
            for (const auto* line : {&t->type, &t->attack, &t->description})
                for (std::size_t i = 0; i < line->size(); ++i) {
                    // (ASCII and Latin-1: U+0080 to U+00FF start with C2 or C3 in UTF-8.)
                    const auto c = static_cast<unsigned char>((*line)[i]);
                    check(c == '\n' || (c >= 0x20 && c < 0x7f) || c == 0xc2 || c == 0xc3 || (c >= 0x80 && c < 0xc0), name + ": a sign the fonts lack");
                }
        }
        check(en.type.find("Digimon") != std::string::npos || en.type == "Unidentified", name + ": \"" + en.type + "\" is no type");
        if (de.description != en.description && de.type != en.type) ++translated;
    }
    check(cards == 26 && none == 8, "26 kinds with a card, 8 without (" + std::to_string(cards) + ", " + std::to_string(none) + ")");
    check(translated == 26, "all of them in German (" + std::to_string(translated) + ")");
    std::cout << "lexicon texts: " << cards << " cards read, " << translated << " in German\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        characters();
        language();
        std::string data = argc > 1 ? argv[1] : "";
        if (const char* env = std::getenv("DW4_TEST_DATA"); data.empty() && env) data = env;
        if (!data.empty() && argc > 2) disc(data, argv[2]);
        else std::cout << "lexicon texts: no game data, the disc's cards are not checked\n";
    } catch (const std::exception& error) {
        std::cerr << "lexicon texts tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "lexicon texts tests passed (" << checks << " checks)\n";
    return 0;
}
