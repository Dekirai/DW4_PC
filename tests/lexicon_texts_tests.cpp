// The Digimon Lexicon's introduction cards (src/game/lexicon_texts.hpp): the
// characters the menus can draw, the display language, and with the game data
// (DW4_TEST_DATA or the first argument; never in the repository) all 26 cards
// of the disc in English and in German. Without the data that part is skipped.
#include "lexicon_data.hpp"
#include "lexicon_loot.hpp"
#include "lexicon_texts.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/i18n/game_text.hpp"
#include "dw4/pad.hpp"
#include "dw4/resources.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>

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
    equal(LexiconDrop{"", "", "", false, 1, 10000, 0, 10000}.odds(), "0.01% / 0%", "minimum possible roll");
    equal(LexiconDrop{"", "", "", true, 0, 0, 10000, 10000}.odds(), "- / 100%", "last list without regular rolls");
    equal(LexiconDrop{"", "", "", false, 7, 30000, 200, 10000}.odds(), "0.0233% / 2%", "weighted rates");
    const LexiconElements values{{-125, 950, -125, 1000}, {-125, 950, -125, 1000}};
    equal(values.resistance(0), "-12.5%", "a negative resistance increases damage");
    equal(values.weakest(), "Fire / Thunder", "equal weaknesses");
    const LexiconElements other{{0, 250, 0, 0}, {0, 750, 0, 0}};
    equal(other.resistance(1), "25% to 75%", "the resistance range of variants");
    equal(other.weakest(), "Varies by enemy", "no single weakness for mixed records");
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
    check(goblin_pass.elements.contains(1), "Goburimon's four resistance columns");
    check(goblin_pass.variants(1, -1, 1).empty() && goblin_pass.for_kind(1, 4).empty(), "invalid difficulties stay blank");
    for (int party = 1; party <= 4; ++party) {
        check(goblin_pass.variants(1, 2, party) == goblin_pass.variants(1, 3, party), "Ultimate rates use the authored Very Hard lists");
        for (int d = 0; d < 4; ++d) {
            const auto& variants = goblin_pass.variants(1, d, party);
            check(!variants.empty(), "Goburimon has lists for all party sizes");
            for (const auto& wave : variants) {
                std::int64_t base = 0, last = 0;
                for (const auto& item : wave.items) {
                    base += item.regular_hits;
                    last += item.last_hits;
                    check(item.regular_hits <= item.regular_rolls && item.last_hits <= item.last_rolls &&
                          (item.regular_rolls == 0 || item.regular_rolls == 10000) &&
                          (item.last_rolls == 0 || item.last_rolls == 10000), "per-roll rates, never averages");
                }
                check(base <= 10000 && last <= 10000, "no double-counted outcome");
            }
        }
    }
    check(normal != goblin_pass.for_kind(1, 1), "difficulty changes the list");
    check(goblin_pass.for_kind(1, 3) == goblin_pass.for_kind(1, 2), "Ultimate's base list is Very Hard");
    check(has(source.read(resources, 5).for_kind(5, 0), "Blosso ID", "always"), "Blossomon's key");
    check(has(source.read(resources, 26).for_kind(24, 0), "MR", "always", true), "Vine Tunnel's last enemy key");
    check(source.read(resources, 35).for_kind(34, 0).empty(), "no invented drops for Daemon");
}

void enemy_stats(const dw4::MountedResources& resources) {
    using namespace std::chrono_literals;
    check(read_lexicon_enemies(resources, -1, 0).empty() && read_lexicon_enemies(resources, 1, 4).empty(),
          "invalid enemy queries are blank");
    auto game = std::make_unique<dw4::engine::Engine>(resources);
    game->set_card_root(std::filesystem::temp_directory_path() / "dw4_lexicon_tests_cards");
    auto& sys = *game->get<dw4::engine::GameSystem>();
    std::array<dw4::PadSample, 4> pads{};
    pads[0].connected = sys.players[0].joined = sys.direct_start = true;
    sys.difficulty = 3;
    game->cheats().fast_loading = true;
    game->request_stage("stag0101");
    for (int i = 0; i < 6000 && !game->load_end_frame(); ++i) {
        pads[0].buttons = i > 1500 && i % 40 < 3 ? dw4::pad_button::a : 0;
        game->step(pads);
        if (!game->held()) game->traverse_scene();
    }
    check(game->load_end_frame() && game->stage_name() == "stag0101", "loaded Goblin Pass for the inspector");
    LexiconTexts texts;
    LexiconEnemyChoice choice;
    const auto read = [&] {
        const auto limit = std::chrono::steady_clock::now() + 5s;
        auto page = texts.inspect(*game, choice);
        while (page.note == "Reading enemy stats..." && std::chrono::steady_clock::now() < limit) {
            std::this_thread::sleep_for(2ms);
            page = texts.inspect(*game, choice);
        }
        return page;
    };
    const auto stat = [](const LexiconEnemyPage& page, const char* name) {
        for (const auto& pair : page.values)
            if (pair.first == name) return pair.second;
        return std::string();
    };
    choice.choose_kind(1);
    choice.choose_place(1);
    auto page = read();
    check(choice.difficulty == 3 && page.title == "Goburimon - Ultimate", "start on the active difficulty");
    equal(stat(page, "Max HP"), "7200", "Ultimate Goburimon HP");
    equal(stat(page, "Base EXP"), "1500", "Ultimate Goburimon EXP");
    equal(stat(page, "Strength"), "42168", "Ultimate Strength");
    equal(stat(page, "Wisdom"), "18448", "Ultimate Wisdom");
    equal(stat(page, "Defense"), "180", "Ultimate Defense");
    equal(stat(page, "Spirit"), "220", "Ultimate Spirit");
    equal(stat(page, "Dexterity"), "610", "Ultimate Dexterity");
    constexpr std::array hp = {"50", "600", "2400", "7200"};
    for (int d = 0; d < 4; ++d) {
        choice.choose_difficulty(d);
        equal(stat(read(), "Max HP"), hp[std::size_t(d)], "Goblin Pass generator for difficulty " + std::to_string(d));
    }
    choice.choose_kind(34);
    page = read();
    const auto final = std::find(page.rows.begin(), page.rows.end(), "stagbs06 #368");
    check(final != page.rows.end(), "Zone X final body selectable separately from the other phases");
    choice.row = int(final - page.rows.begin());
    equal(stat(read(), "Max HP"), "54752", "Daemon uses the boss factor");
    check(sys.difficulty == 3 && game->stage_name() == "stag0101", "inspection never changes the loaded area or difficulty");

    auto* models = game->get<dw4::engine::ModelCtrlManager>();
    auto* enemy = models->find("e_goburi", 0);
    check(enemy && models->player(0), "model slots loaded");
    dw4::engine::Packet spawn;
    spawn.matrices.push_back(models->player(0)->node->matrix);
    spawn.strings.emplace_back("SQ_ENTR");
    spawn.ints = {8, 7200};
    game->messenger().send(*game, "MODELCTRL", "e_goburi", 0, "GENERATE", spawn);
    check(enemy->generated, "active Goburimon");
    enemy->staff_spawned = 1;
    enemy->hp = 321;
    auto& effect = enemy->status.emplace();
    effect.down[4] = 100;
    effect.down[5] = 50;
    const auto before = game->net_fingerprint();
    choice.choose_difficulty(0);
    choice.choose_kind(0);
    page = read();
    equal(page.title, "Goburimon - Ultimate", "live stats ignore the selected reference difficulty");
    equal(stat(page, "HP"), "321 / 7200", "read live HP once without reapplying difficulty");
    equal(stat(page, "Strength"), "41968", "debuff before Ultimate scaling");
    equal(stat(page, "Defense"), "130", "live defense down");
    check(before == game->net_fingerprint(), "inspection leaves simulation untouched");
    enemy->hp = 0;
    check(read().values.empty(), "never keep the last target's numbers");
}

void disc(const std::string& data, const std::string& german_file) {
    const auto resources = dw4::MountedResources::open(data);
    loot(resources);
    enemy_stats(resources);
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
