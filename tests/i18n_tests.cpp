// Translations (docs/L10N.md): the game.tsv catalog, its token form, the
// compound rules, language.ini, textures.tsv and the font additions, all on
// synthetic input (no game data); the test runs' language switches.
#include "../src/game/language_switches.hpp"

#include "dw4/engine/managers.hpp"
#include "dw4/i18n/game_text.hpp"
#include "dw4/i18n/language_pack.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

using dw4::i18n::GameTextCatalog;

void test_utf8() {
    using dw4::i18n::utf16_to_utf8;
    using dw4::i18n::utf8_to_utf16;
    const std::u16string text = u"Stärke „ok“ ≪ 亜";
    const auto round = utf8_to_utf16(utf16_to_utf8(text));
    check(round && *round == text, "UTF-16 survives the trip through UTF-8");
    check(!utf8_to_utf16("\xC0\xAF"), "An overlong form is invalid");
    check(!utf8_to_utf16("\xED\xA0\x80"), "A surrogate is invalid");
    check(!utf8_to_utf16("\xF0\x9F\x98\x80"), "Code points above U+FFFF are rejected");
    check(!utf8_to_utf16("ab\xE2\x82"), "A truncated sequence is invalid");
    check(!utf8_to_utf16("\x80"), "A stray continuation byte is invalid");
    check(!utf8_to_utf16("\xFF"), "0xFF is invalid");
    check(utf8_to_utf16("") && utf8_to_utf16("")->empty(), "The empty text is valid");
}

void test_tokens() {
    using dw4::i18n::decode_tokens;
    using dw4::i18n::encode_tokens;
    const std::u16string game = u"Press ≪ to talk.\r\nHPあMP andい ⊥ ∈Sword ⊆";
    const auto encoded = encode_tokens(game);
    check(encoded == "Press {A} to talk.{BR}HP/MP and; {START} {I_WEAPON}Sword {I_EQUIPPED}", "Game text encodes to the token form: " + encoded);
    const auto decoded = decode_tokens(encoded);
    check(decoded && *decoded == game, "The token form decodes back to the game's code points");
    check(decode_tokens("{CSTICK}{B2}{DPAD}") == std::u16string(u"娃∠≡"), "Tokens with digits and long names decode");
    check(decode_tokens("a{CR}b{LF}c{TAB}d") == std::u16string(u"a\rb\nc\td"), "Lone CR, LF and TAB have tokens");
    std::string error;
    check(!decode_tokens("{FOO}", &error) && error.find("unknown token") != std::string::npos, "An unknown token is rejected");
    check(!decode_tokens("{a}", &error), "A token in lowercase is rejected");
    check(!decode_tokens("open {A", &error), "A '{' without '}' is rejected");
    check(!decode_tokens("close }", &error), "A stray '}' is rejected");
    check(!decode_tokens("{THIS_NAME_IS_FAR_TOO_LONG}", &error), "An overlong token name is rejected");
    check(!decode_tokens("tab\there", &error), "A raw control character is rejected");
    check(!decode_tokens("line\nbreak", &error), "A raw line break is rejected ({BR} is the line break)");
    check(!decode_tokens("bad \xC3", &error) && error == "invalid UTF-8", "Bad UTF-8 is rejected");
    check(dw4::i18n::glyph_codes(u"a≪b\r\n∈c≫") == u"≪∈≫", "glyph_codes lists the button and icon glyphs in order");
    check(dw4::i18n::start_words(u"Press START.") == 1 && dw4::i18n::start_words(u"START-Taste, ＳＴＡＲＴ") == 2,
          "START counts as a word (also full width, also before a hyphen)");
    check(dw4::i18n::start_words(u"RESTART STARTS START1 xSTART") == 0, "START inside a word does not count");
    check(dw4::i18n::is_equip_marker(u'⊆') && dw4::i18n::is_equip_marker(u'赫') && !dw4::i18n::is_equip_marker(u'∈'),
          "The equip markers are U+2286 and U+8D6B");
}

void test_ids() {
    using dw4::i18n::id_kind;
    using dw4::i18n::IdKind;
    check(id_kind("") == IdKind::content && id_kind("*") == IdKind::content, "An empty id or '*' is a content entry");
    check(id_kind("dng101b1/mswk62009") == IdKind::pack, "<stage>/<name> is a pack id");
    check(id_kind("db:weapon:12:TXT") == IdKind::database, "db:<table>:<row>:<column> is a database id");
    for (const char* bad : {"dng101b1", "a/b/c", "/name", "stage/", "st age/x", "db:weapon:x:TXT", "db:weapon:1", "db::1:NAME", "../x/y"})
        check(id_kind(bad) == IdKind::invalid, std::string("An invalid id is rejected: ") + bad);
}

void test_parse() {
    const std::string tsv =
        "\xEF\xBB\xBF# revision=abc123\r\n"
        "id\tenglish\ttranslation\tflags\tnotes\r\n"
        "\tYes\tJa\r\n"
        "*\tPress {A}.\tDrücke {A}.\t\tdialog TALKFONT01\r\n"
        "dng101b1/mswk1\tHello.\tHallo (Dungeon).\r\n"
        "\tHello.\tHallo.\r\n"
        "db:weapon:3:TXT\tSword Mods:\tSchwert-Mods:\r\n"
        "\tWide text\tSehr breiter Text\tsqueeze=0.92\r\n"
        "\tNot yet\t\r\n"
        "\tFuzzy\tUnscharf\tfuzzy\r\n"
        "\tOdd flag\tKomisch\tsparkle\r\n"
        "# a comment\r\n"
        "\r\n"
        "only two\tcolumns\r\n"
        "bad id here\tX\tY\r\n"
        "\tPress {A}!\tDrücke {B}!\r\n"
        "\tPress START.\tDrücke Start.\r\n"
        "\tToo squeezed\tZu eng\tsqueeze=0.5\r\n"
        "\tBad token\t{NOPE}\r\n"
        "\tBad bytes\tKaputt \xC3\r\n"
        "\tYes\tJa\r\n"
        "\tYes\tJawohl\r\n"
        "dng101b1/mswk1\tHello.\tNochmal\r\n"
        "\t{BR}\t{BR}\r\n"
        "\t\tLeer\r\n"
        "\tSlash/Semi;\tSchräg/Semi;\r\n";
    const auto parsed = GameTextCatalog::parse(tsv);
    const auto& catalog = *parsed.catalog;
    check(parsed.revision == "abc123", "The revision comment is read");
    check(parsed.accepted == 9, "Nine entries are accepted: " + std::to_string(parsed.accepted));
    check(parsed.rejected == 10, "Ten entries are rejected: " + std::to_string(parsed.rejected));
    check(parsed.skipped == 3, "Untranslated, fuzzy and agreeing duplicates are skipped: " + std::to_string(parsed.skipped));
    check(parsed.rows == parsed.accepted + parsed.rejected + parsed.skipped, "Every row is counted once");
    auto issue_at = [&](std::size_t line, const char* text) {
        for (const auto& issue : parsed.issues)
            if (issue.line == line && issue.message.find(text) != std::string::npos) return true;
        return false;
    };
    check(issue_at(14, "fewer than three columns"), "A short row is reported with its line");
    check(issue_at(15, "an id that is neither"), "A bad id is reported");
    check(issue_at(16, "tokens differ"), "Other button tokens are reported");
    check(issue_at(17, "START"), "A lost START is reported");
    check(issue_at(18, "squeeze must lie between"), "A squeeze below 0.90 is reported");
    check(issue_at(19, "unknown token"), "An unknown token in a translation is reported");
    check(issue_at(20, "invalid UTF-8"), "Bad bytes in a translation are reported");
    check(issue_at(22, "another translation"), "A second, different translation of the same English text is reported");
    check(issue_at(23, "a second entry"), "A second entry for the same pack id is reported");
    check(issue_at(25, "empty English"), "An empty English text is reported");
    check(issue_at(11, "unknown flag") && catalog.find(u"Odd flag"), "An unknown flag is a warning, the entry stays");
    check(issue_at(10, "fuzzy") && !catalog.find(u"Fuzzy"), "A fuzzy entry keeps the English text");
    check(!catalog.find(u"Not yet"), "An empty translation keeps the English text");
    check(catalog.find(u"Yes") && catalog.find(u"Yes")->text == u"Ja", "The first of two different translations stays");
    check(catalog.find(u"Press ≪.") && catalog.find(u"Press ≪.")->text == u"Drücke ≪.", "'*' ids and tokens work");
    check(catalog.find(u"Sword Mods:") && catalog.find(u"Sword Mods:")->id == "db:weapon:3:TXT", "A database id is a content entry");
    check(catalog.find(u"Wide text") && std::fabs(catalog.find(u"Wide text")->squeeze - 0.92f) < 1e-6f, "The squeeze flag is read");
    check(catalog.find(u"\r\n") != nullptr, "A text of only a line break is an entry");
    const auto* slash = catalog.find(u"Slashあ" u"Semiい");
    check(slash && slash->text == u"Schrägあ" u"Semiい", "'/' and ';' become the US font's U+3042 / U+3044 on both sides");
    check(catalog.find_id("dng101b1/mswk1") && catalog.find_id("dng101b1/mswk1")->text == u"Hallo (Dungeon).", "Pack ids are kept apart");

    // Never throws, whatever the bytes.
    std::string noise;
    for (int i = 0; i < 4096; ++i) noise.push_back(char((i * 7919 + 13) & 0xFF));
    const auto junk = GameTextCatalog::parse(noise);
    check(junk.catalog != nullptr, "Random bytes give an (empty or partial) catalog");
    check(GameTextCatalog::parse("").catalog->size() == 0, "An empty file is an empty catalog");
}

void test_resolve() {
    const auto parsed = GameTextCatalog::parse(
        "\tHello.\tHallo.\n"
        "stag0001/mswk7\tHello.\tGuten Tag.\n"
        "\t∧Wisdom Chip α\t∧Weisheits-Chip α\n"
        "\tSword Mods:\tSchwert-Mods:\n"
        "\tLevel 2\tStufe 2\n"
        "\tShort\tKurz\tsqueeze=0.95\n"
        "\tOpen Box No. # for # BITS?\tBox Nr. # für # BITS öffnen?\n"
        "\tGrade # of #.\tStufe # von #.\tsqueeze=0.92\n"
        "\tPrice #\tPreis\n");
    const auto& catalog = *parsed.catalog;
    check(parsed.accepted == 9, "The resolve fixture loads");
    auto text = [&](std::u16string_view english, std::string_view id = {}) {
        const auto resolved = catalog.resolve(english, id);
        return resolved ? resolved->text : std::u16string(u"<none>");
    };
    check(text(u"Hello.") == u"Hallo.", "A content entry applies without an id");
    check(text(u"Hello.", "stag0001/mswk7") == u"Guten Tag." && catalog.resolve(u"Hello.", "stag0001/mswk7")->by_id,
          "The id override applies to its pack string");
    check(text(u"Hello.", "stag0002/mswk7") == u"Hallo.", "Another id falls back to the content entry");
    check(text(u"Goodbye.", "stag0001/mswk7") == u"<none>", "An id whose English text differs does not apply");
    check(text(u"⊆∧Wisdom Chip α") == u"⊆∧Weisheits-Chip α", "An equipped marker before a NAME is kept");
    check(text(u"赫∧Wisdom Chip α") == u"赫∧Weisheits-Chip α", "The other equip marker is kept too");
    check(text(u"Sword Mods:3") == u"Schwert-Mods:3", "The rank digit after a TXT is kept");
    check(text(u"Level 2") == u"Stufe 2", "A whole text with a digit is found as it is");
    check(text(u"Level 23") == u"<none>", "Only one trailing digit is a rank digit");
    check(text(u"⊆") == u"<none>" && text(u"7") == u"<none>", "A lone marker or digit is nothing to translate");
    check(text(u"") == u"<none>", "The empty text resolves to nothing");
    check(std::fabs(catalog.resolve(u"⊆Short")->squeeze - 0.95f) < 1e-6f, "A compound keeps its core's squeeze");
    check(text(u"Unknown") == u"<none>", "An unknown text stays English (nullopt)");
    // The port's texts with numbers: '#' in the row for each number.
    check(text(u"Open Box No. 42 for 10,000 BITS?") == u"Box Nr. 42 für 10,000 BITS öffnen?", "Numbers go back in their order");
    check(text(u"Grade 3 of 25.") == u"Stufe 3 von 25." && std::fabs(catalog.resolve(u"Grade 3 of 25.")->squeeze - 0.92f) < 1e-6f,
          "A pattern row keeps its squeeze; the full stop after a number stays text");
    check(text(u"Price 10,000") == u"<none>", "A row with another count of '#' does not apply");
    check(text(u"Level 23") == u"<none>" && text(u"Grade 3 of 25") == u"<none>", "Only the whole pattern applies");
    check(text(u"Grade #3 of 25.") == u"<none>", "A text with a '#' of its own is no pattern");
}

void test_language_ini() {
    using dw4::i18n::parse_language_ini;
    std::string error;
    const auto info = parse_language_ini(
        "[language]\ncode=de\nname=Deutsch (Fan-Übersetzung)\nrevision=0123abcd\ntoken_format=1\n[files]\ngame=game.tsv\ntextures=tex.tsv\n", "folder",
        &error);
    check(info && info->code == "de" && info->name == "Deutsch (Fan-Übersetzung)" && info->revision == "0123abcd" && info->textures_file == "tex.tsv",
          "A language.ini is read: " + error);
    const auto folder_code = parse_language_ini("[language]\nname=Test\n", "qps", &error);
    check(folder_code && folder_code->code == "qps", "Without a code the folder names the language");
    check(!parse_language_ini("[language]\ncode=EN-GB\n", "x", &error), "An uppercase code is rejected");
    check(!parse_language_ini("[language]\ncode=en\n", "en", &error), "English needs no pack");
    check(!parse_language_ini("[language]\ncode=de\ntoken_format=2\n", "de", &error), "An unknown token format is rejected");
    check(!parse_language_ini("[language]\ncode=de\n[files]\ngame=../../secret.tsv\n", "de", &error), "A game file outside the folder is rejected");
    check(!parse_language_ini("[language]\ncode=de\n[files]\ntextures=C:\\x.tsv\n", "de", &error), "An absolute path is rejected");
    check(!parse_language_ini("[language]\ncode=de\nname=\xFF\n", "de", &error), "A language.ini that is not UTF-8 is rejected");
    check(!parse_language_ini("", "x", &error), "A one-letter folder without a code is rejected");

    // Discovery below a lang/ folder.
    const auto root = std::filesystem::temp_directory_path() / "dw4_i18n_tests_lang";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root / "de");
    std::filesystem::create_directories(root / "zz");
    std::filesystem::create_directories(root / "fr");
    std::filesystem::create_directories(root / "de2");
    std::ofstream(root / "de" / "language.ini") << "[language]\ncode=de\nname=Deutsch\n";
    std::ofstream(root / "fr" / "language.ini") << "[language]\ncode=fr\nname=Français\n";
    std::ofstream(root / "de2" / "language.ini") << "[language]\ncode=de\nname=Doppelt\n";
    std::ofstream(root / "stray.txt") << "not a folder";
    std::vector<std::string> problems;
    const auto found = dw4::i18n::discover_languages(root, &problems);
    check(found.size() == 2 && found[0].code == "de" && found[1].code == "fr", "Two languages are found, sorted by code");
    check(found[0].folder.filename() == "de", "The folder is recorded");
    check(problems.size() == 2, "The folder without language.ini and the second 'de' are reported: " + std::to_string(problems.size()));
    check(dw4::i18n::discover_languages(root / "missing").empty(), "A missing lang/ folder lists nothing");
    std::filesystem::remove_all(root, ec);

    // Folder and file names outside the ANSI code page (MSVC's narrow path
    // conversions throw for them): a pack in such a folder still loads, one
    // without language.ini is reported by its UTF-8 name, neither stops the
    // others, and a game file name in UTF-8 resolves to the right file.
    using dw4::i18n::path_from_utf8;
    using dw4::i18n::path_to_utf8;
    const auto wide = std::filesystem::temp_directory_path() / "dw4_i18n_tests_lang_utf8";
    std::filesystem::remove_all(wide, ec);
    const auto ja = wide / path_from_utf8("日本語");
    std::filesystem::create_directories(ja);
    std::filesystem::create_directories(wide / path_from_utf8("中文"));
    std::filesystem::create_directories(wide / "de");
    std::ofstream(ja / "language.ini") << "[language]\ncode=ja\nname=日本語\n[files]\ngame=テキスト.tsv\n";
    std::ofstream(ja / path_from_utf8("テキスト.tsv")) << "id\tenglish\ttranslation\n";
    std::ofstream(wide / "de" / "language.ini") << "[language]\ncode=de\n";
    // A language.ini over 64 KB is refused before it is read.
    std::filesystem::create_directories(wide / "xl");
    std::ofstream(wide / "xl" / "language.ini") << "[language]\ncode=xl\n" << std::string(70 * 1024, ';') << "\n";
    problems.clear();
    std::vector<dw4::i18n::LanguageInfo> packs;
    bool threw = false;
    try {
        packs = dw4::i18n::discover_languages(wide, &problems);
    } catch (const std::exception&) {
        threw = true;
    }
    check(!threw, "Discovery never throws for a folder name outside the ANSI code page");
    check(packs.size() == 2 && packs[0].code == "de" && packs[1].code == "ja", "Both usable packs are found: " + std::to_string(packs.size()));
    check(packs.size() == 2 && path_to_utf8(packs[1].folder.filename()) == "日本語" && packs[1].name == "日本語", "The UTF-8 folder is recorded");
    check(packs.size() == 2 && std::filesystem::is_regular_file(packs[1].folder / path_from_utf8(packs[1].game_file)),
          "A UTF-8 game file name resolves to its file");
    const bool reported = std::any_of(problems.begin(), problems.end(), [](const std::string& p) { return p == "中文: no language.ini"; });
    const bool too_large =
        std::any_of(problems.begin(), problems.end(), [](const std::string& p) { return p.starts_with("xl: language.ini is larger"); });
    check(reported && too_large && problems.size() == 2, "The folder without language.ini (by its UTF-8 name) and the large ini are reported");
    check(path_to_utf8(path_from_utf8("Übersetzung/ß")) == "Übersetzung/ß", "UTF-8 survives the trip through a path");
    std::filesystem::remove_all(wide, ec);
}

void test_texture_rules() {
    using dw4::i18n::parse_texture_rules;
    const auto rules = parse_texture_rules(
        "# usa hash\timage\tsource\n"
        "dce3cec48abddbd1\tstmojipnl01.png\tdisc:ger_pack:a54ea4388dccd54a\n"
        "82504A8EC6521575\tstcngmoji.png\trender:travel_dialog\n"
        "8328a86358ddcecb\tbit.png\tdisc:ger_pack:8891780d65461abd\n"
        "1234\tshort.png\tdisc:ger_pack:8891780d65461abd\n"
        "dce3cec48abddbd1\tagain.png\tdisc:ger_pack:a54ea4388dccd54a\n"
        "0000000000000001\tx.png\turl:http://example\n"
        "0000000000000002\tx.png\tdisc:../pack:8891780d65461abd\n"
        "0000000000000003\tx.png\trender:Bad Recipe\n"
        "0000000000000004\tonly two columns\n"
        "0000000000000005\tx.png\tdisc:ger_pack:xyz\n");
    check(rules.rules.size() == 3, "Three rules are read: " + std::to_string(rules.rules.size()));
    check(rules.problems.size() == 7, "Seven lines are rejected: " + std::to_string(rules.problems.size()));
    const auto& first = rules.rules[0];
    check(first.usa_hash == 0xdce3cec48abddbd1ull && first.kind == dw4::i18n::TextureRule::Kind::disc && first.pack == "ger_pack" &&
              first.source_hash == 0xa54ea4388dccd54aull,
          "A disc rule names the pack and the source hash");
    check(rules.rules[1].usa_hash == 0x82504a8ec6521575ull && rules.rules[1].kind == dw4::i18n::TextureRule::Kind::render &&
              rules.rules[1].recipe == "travel_dialog",
          "A render rule names its recipe (hashes in any case)");
    check(rules.problems[0].starts_with("line 5:"), "Problems name their line");
    check(dw4::i18n::parse_hash16("ffffffffffffffff") == 0xffffffffffffffffull && !dw4::i18n::parse_hash16("fffffffffffffffg"),
          "parse_hash16 reads 16 hex digits only");
}

void test_sha256() {
    check(dw4::i18n::sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 of 'abc'");
    check(dw4::i18n::sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA-256 of the empty text");
    check(dw4::i18n::sha256_hex(std::string(64, 'a')) == "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb",
          "SHA-256 across a block boundary");
}

// A synthetic font: 'A'..'Z', 'a'..'z', ' ', ',', '-', ”, ’, ー, Ä, ä in a
// 64 x 64 atlas, every glyph 0.1 wide (advance 0.12), cells 4 x 8 texels.
dw4::engine::FontImage synthetic_font() {
    dw4::engine::FontImage font;
    font.name = "NORMAL";
    font.line_height = 0.28f;
    int cell = 0;
    auto add = [&](char32_t code) {
        dw4::engine::Glyph g;
        g.advance = 0.12f;
        g.width = 0.1f;
        g.height = 0.27f;
        const int x = (cell % 8) * 4, y = (cell / 8) * 8;
        g.u0 = float(x) / 64.0f, g.u1 = float(x + 4) / 64.0f;
        g.v0 = float(y) / 64.0f, g.v1 = float(y + 8) / 64.0f;
        font.glyphs[std::uint32_t(code)] = g;
        ++cell;
    };
    for (char32_t c : {U'A', U'B', U'C', U' ', U',', U'-', U'”', U'’', U'ー', U'Ä', U'ä'}) add(c);
    return font;
}

void test_fonts() {
    using namespace dw4::engine;
    const FontImage font = synthetic_font();
    const auto display = make_display_font(font);
    check(display->glyphs.contains(u'„') && display->glyphs.contains(u'“') && display->glyphs.contains(u'‘'), "The composed glyphs are added");
    check(display->glyphs.at(u'‚').u0 == font.glyphs.at(u',').u0 && display->glyphs.at(u'–').u0 == font.glyphs.at(u'-').u0 &&
              display->glyphs.at(u'—').u0 == font.glyphs.at(u'ー').u0,
          "‚ – — are aliases of their sources' cells");
    check(std::fabs(display->glyphs.at(u'„').u0 - 258.0f / 512.0f) < 1e-6f, "A composed cell lies in the free area");
    check(std::fabs(display->glyphs.at(u'Ä').y_offset - 0.01f) < 1e-6f && display->glyphs.at(u'A').y_offset == 0.0f,
          "Umlauts are raised by one texel, the base letters stay");
    check(!font.glyphs.contains(u'„'), "The original font keeps its glyphs");
    check(display->binding == nullptr, "The display font binds no texture of its own");

    // English text lays out the same with the display font.
    const auto a = layout_text(font, u"AB C,\r\nCBA", 2, 2.0f);
    const auto b = layout_text(*display, u"AB C,\r\nCBA", 2, 2.0f);
    check(a.positions.size() == b.positions.size() && a.texcoords == b.texcoords, "English quads are unchanged by the display font");
    bool same = true;
    for (std::size_t i = 0; i < a.positions.size(); ++i)
        same = same && a.positions[i].x == b.positions[i].x && a.positions[i].y == b.positions[i].y;
    check(same, "English positions are unchanged by the display font");

    // Measured widths and the squeeze.
    std::vector<float> widths;
    (void)layout_text(font, u"AAA\r\nA", 0, 2.0f, 1.0f, &widths);
    check(widths.size() == 2 && std::fabs(widths[0] - 0.34f) < 1e-5f && std::fabs(widths[1] - 0.1f) < 1e-5f,
          "line_widths measures each line's right edge");
    const auto squeezed = layout_text(font, u"AAA", 1, 2.0f, 0.9f, &widths);
    check(std::fabs(widths[0] - 0.306f) < 1e-5f, "A squeezed line is narrower");
    float right = 0;
    for (const auto& p : squeezed.positions) right = std::max(right, p.x);
    check(std::fabs(right - 2.0f) < 1e-5f, "A squeezed right-aligned line still ends at the box's right edge");
    const auto plain = layout_text(font, u"AAA", 1, 2.0f);
    const auto unit = layout_text(font, u"AAA", 1, 2.0f, 1.0f);
    bool unchanged = plain.positions.size() == unit.positions.size();
    for (std::size_t i = 0; unchanged && i < plain.positions.size(); ++i) unchanged = plain.positions[i].x == unit.positions[i].x;
    check(unchanged, "A squeeze of 1 leaves the original arithmetic");

    // Painting the composed cells into a 512 x 512 atlas (and a 4x one).
    for (const int size : {512, 2048}) {
        dw4::engine::FontImage big = synthetic_font();
        // Source cells of ” and ’ in the atlas's used part, ink in their top rows.
        auto& quote = big.glyphs.at(u'”');
        quote.u0 = 10.0f / 512, quote.u1 = 19.0f / 512, quote.v0 = 100.0f / 512, quote.v1 = 127.0f / 512;
        auto& apostrophe = big.glyphs.at(u'’');
        apostrophe.u0 = 30.0f / 512, apostrophe.u1 = 35.0f / 512, apostrophe.v0 = 100.0f / 512, apostrophe.v1 = 127.0f / 512;
        std::vector<std::uint8_t> atlas(std::size_t(size) * std::size_t(size) * 4, 0);
        const int scale = size / 512;
        auto texel = [&](int x, int y) { return atlas.data() + (std::size_t(y) * std::size_t(size) + std::size_t(x)) * 4; };
        // ”: ink in the cell's top 6 rows (v 121-126 in 512ths), leftmost column marked.
        for (int y = 121 * scale; y < 127 * scale; ++y)
            for (int x = 10 * scale; x < 19 * scale; ++x) texel(x, y)[3] = x < 12 * scale ? 255 : 128;
        paint_composed_glyphs(atlas, size, size, big);
        // „ (cell at 258/260): the ink moved 18 rows down: rows 260+3..260+8.
        auto alpha = [&](int x512, int y512) { return texel(x512 * scale, y512 * scale)[3]; };
        check(alpha(258, 263) == 255 && alpha(258, 268) == 255 && alpha(258, 281) == 0, "„ is ” moved 18 rows down (" + std::to_string(size) + ")");
        // “ (cell at 274/260): turned 180 degrees (rows 0..5 of the cell), moved up 18 rows: rows 278..283; the mark now on the right.
        check(alpha(274 + 8, 278) == 255 && alpha(274, 278) == 128 && alpha(274 + 8, 262) == 0, "“ is ” turned and moved back up (" + std::to_string(size) + ")");
        check(alpha(258, 300) == 0 && alpha(300, 300) == 0, "Nothing else is painted (" + std::to_string(size) + ")");
    }

    // Text drawn into a picture (the travel dialog's look).
    std::vector<std::uint8_t> atlas(64 * 64 * 4, 0);
    for (std::size_t i = 3; i < atlas.size(); i += 4) atlas[i] = 255;
    for (std::size_t i = 0; i < atlas.size(); i += 4) atlas[i] = atlas[i + 1] = atlas[i + 2] = 255;
    std::vector<std::uint8_t> picture(64 * 32 * 4, 0);
    // (Synthetic scale: 4 texels per 0.1 font units -> 40 texels per unit.)
    render_text_rgba(picture, 64, 32, atlas, 64, 64, font, u"AB", 32, 0, 32);
    int white = 0, black = 0, left = 64, right_x = -1;
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 64; ++x) {
            const auto* p = picture.data() + (std::size_t(y) * 64 + std::size_t(x)) * 4;
            if (p[3] == 255 && p[0] == 255) ++white;
            if (p[3] > 0 && p[0] == 0) ++black;
            if (p[3] == 255 && p[0] == 255) left = std::min(left, x), right_x = std::max(right_x, x);
        }
    check(white > 0 && black > 0, "Glyphs are drawn white with a black outline");
    check(std::abs((left + right_x) / 2 - 32) <= 1, "The text is centred on center_x");
}

// The test runs' language switches (DW4_L10N_SWITCH, DW4_L10N_SWITCH_EVERY):
// a frame's changes come once, also when the host asks again at that frame
// (online, a pass without a step waits for sealed ticks; before, S22b with
// DW4_L10N_SWITCH_EVERY switched two or three times at one frame).
void test_language_switches() {
    using dw4::game::LanguageSwitches;
    using Codes = std::vector<std::string>;
    LanguageSwitches s;
    std::string error;
    check(s.parse("5:de,9:en,5:fr", &error), "A switch list parses: " + error);
    s.every(4, "de");
    check(s.other() == "de", "The alternation's other language is kept");
    const auto at0 = s.due(0);
    check(at0.codes.empty() && !at0.alternate, "Frame 0 switches nothing");
    const auto at4 = s.due(4);
    check(at4.codes.empty() && at4.alternate, "Every 4 frames the alternation switches");
    for (int pass = 0; pass < 3; ++pass) {
        const auto again = s.due(4);
        check(again.codes.empty() && !again.alternate, "A pass without a step at the same frame switches nothing more");
    }
    const auto at5 = s.due(5);
    check(at5.codes == Codes{"de", "fr"} && !at5.alternate, "A frame's listed changes come in their order");
    check(s.due(5).codes.empty(), "A frame's listed changes come once");
    check(s.due(8).alternate, "The alternation goes on after a repeated frame");
    check(s.due(9).codes == Codes{"en"}, "Later listed changes come at their frame");
    check(s.due(10).codes.empty() && !s.due(11).alternate, "Frames without a change switch nothing");
    LanguageSwitches bad;
    check(!bad.parse("12de", &error) && error.find("FRAME:CODE") != std::string::npos, "An item without a colon is refused");
    check(!bad.parse("x2:de", &error) && error.find("a frame is a number") != std::string::npos, "A frame that is no number is refused");
    check(!bad.parse("7:", &error), "An item without a code is refused");
}
} // namespace

// The shipped form (docs/L10N.md 2): english_hash in place of the English
// text; rows apply where the shown English text hashes to them, and their
// buttons and START words are checked against it when used.
void test_shipped() {
    using dw4::i18n::english_hash;
    // (sha256sum of the token form, its first 16 digits.)
    check(english_hash(u"Stay here.") == "28186fe612051fb5", "english_hash is SHA-256's first 16 digits: " + english_hash(u"Stay here."));
    check(english_hash(u"Press ≪ to talk.") == "04444a56805eb7c8", "english_hash hashes the token form ({A} for the button)");
    const std::string shipped = "# DW4_PC test fan translation\n"
                                "# revision=0123abcd\n"
                                "id\tenglish_hash\ttranslation\tflags\n"
                                "\t28186fe612051fb5\tHierbleiben.\t\n"                    // 4: Stay here.
                                "\t04444a56805eb7c8\tDrücke {A} zum Reden.\tsqueeze=0.95\n" // 5: Press {A} to talk.
                                "stag0001/msg01\t28186fe612051fb5\tBleib hier!\t\n"       // 6: an id row
                                "\t5fba29495fa0be5c\tZum Ziel.\n"                         // 7: Go to the destination.
                                "\tf2478684fbc8ed73\tLos!\t\n"                            // 8: Press {A} to go. (the button lost)
                                "\t8fed63466993faf2\tDrück jetzt Start.\t\n"              // 9: Press START now. (START lost)
                                "\t28186FE612051FB5\tGroß geschrieben\t\n"                // 10: rejected (uppercase)
                                "\tStay here.\tHier\t\n"                                  // 11: rejected (no hash)
                                "\t5fba29495fa0be5c\tNach dort.\t\n"                      // 12: rejected (another translation)
                                "\t5fba29495fa0be5c\tZum Ziel.\t\n";                      // 13: a repeat that agrees
    const auto parsed = GameTextCatalog::parse(shipped);
    check(parsed.shipped && GameTextCatalog::shipped_form(shipped), "The english_hash header marks the shipped form");
    check(parsed.revision == "0123abcd", "The shipped form keeps the revision");
    check(parsed.accepted == 6 && parsed.rejected == 3 && parsed.skipped == 1, "Shipped rows: 6 accepted, 3 rejected, 1 repeat: " +
                                                                                    std::to_string(parsed.accepted) + "/" +
                                                                                    std::to_string(parsed.rejected) + "/" +
                                                                                    std::to_string(parsed.skipped));
    const auto& catalog = *parsed.catalog;
    const auto stay = catalog.resolve(u"Stay here.");
    check(stay && stay->text == u"Hierbleiben." && !stay->by_id, "A content row applies to the text its hash names");
    const auto talk = catalog.resolve(u"Press ≪ to talk.");
    check(talk && talk->text == u"Drücke ≪ zum Reden." && std::fabs(talk->squeeze - 0.95f) < 1e-6f, "Tokens and squeeze come through");
    const auto by_id = catalog.resolve(u"Stay here.", "stag0001/msg01");
    check(by_id && by_id->text == u"Bleib hier!" && by_id->by_id, "An id row applies while its English text hashes to it");
    check(!catalog.resolve(u"Stay there.", "stag0001/msg01"), "An id row whose English text changed does not apply (nor a content row)");
    check(!catalog.resolve(u"Stay here!"), "Another English text (another disc) stays English");
    check(!catalog.resolve(u"Press ≪ to go."), "A row that drops the English text's button is not used");
    check(!catalog.resolve(u"Press START now."), "A row that drops the word START is not used");
    const auto marked = catalog.resolve(u"⊆Stay here.");
    check(marked && marked->text == u"⊆Hierbleiben.", "The compound rules work on hashed rows");
    const auto* entry = catalog.find(u"Go to the destination.");
    check(entry && entry->english.empty() && entry->hash == 0x5fba29495fa0be5cull && entry->text == u"Zum Ziel.",
          "A shipped entry carries the hash, not the English text");
    check(!GameTextCatalog::shipped_form("# c\nid\tenglish\ttranslation\n\tA\tB\n"), "The full form is not the shipped form");
    check(!GameTextCatalog::shipped_form("\t28186fe612051fb5\tHier\n"), "Without its header row a file is not the shipped form");
    // Without the header the hash is literal English text: nothing applies.
    const auto headless = GameTextCatalog::parse("\t28186fe612051fb5\tHierbleiben.\n");
    check(!headless.shipped && !headless.catalog->resolve(u"Stay here."), "Rows without the shipped header are the full form");

    // The committed fan translation (data/lang/de/game.tsv) is in the shipped
    // form, names itself, and the engine accepts every row.
#ifdef DW4_SOURCE_DIR
    std::ifstream in(std::filesystem::path(DW4_SOURCE_DIR) / "data" / "lang" / "de" / "game.tsv", std::ios::binary);
    check(bool(in), "data/lang/de/game.tsv is committed");
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    check(text.starts_with("# DW4_PC German fan translation"), "The committed game.tsv names the DW4_PC fan translation");
    const auto fan = GameTextCatalog::parse(text);
    check(fan.shipped && fan.rejected == 0 && fan.skipped == 0 && fan.accepted > 4000,
          "The committed game.tsv is in the shipped form and every row is accepted: " + std::to_string(fan.accepted) + " accepted, " +
              std::to_string(fan.rejected) + " rejected");
    check(fan.catalog->resolve(u"Enemy HP").has_value() && fan.catalog->resolve(u"Show enemy HP bars and numbers.").has_value(),
          "The enemy health option and its hint are translated");
    check(fan.catalog->resolve(u"Mod slots").has_value() && fan.catalog->resolve(u"Show Mod slots on drops from this count.").has_value(),
          "The drop Mod count option and its hint are translated");
    const auto travel = fan.catalog->resolve(u"Go to the destination.");
    check(travel && !travel->text.empty(), "The fan translation has the travel dialog's line (its rendered picture)");
    // The panel after a boss is one picture in the game's font: a text without a row would stand in it in English.
    for (const std::string line : {"Time", "Damage", "Defeated", "Best hit", "Since you joined", "New best time", "joined later"})
        check(fan.catalog->resolve(std::u16string(line.begin(), line.end())).has_value(), "The fan translation has every text of the results panel: " + line);
    for (const std::string line : {"Challenges", "Accept invitation", "Decline", "Start now", "Boss Rush", "Boss Rush solo", "Boss Rush party",
                                   "Waiting for leader", "20 s left.", "2 ready. 18 s left.", "Normal Lv 26 max. 6h 42m left",
                                   "Hard Lv 55 max. 167h 59m left", "Very Hard Lv 99 max. 0h 1m left",
                                   "All bosses", "All bosses solo", "All bosses party", "Weekly solo", "Weekly party", "Ultimate",
                                   "Ultimate Lv 125 max. 167h 59m left", "Ultimate Lv 125 max", "Open this difficulty first.",
                                   "EXP only. Disks are spent.", "One life. No loot.", "Hold Down 2 s to leave.",
                                   "Hold Down 2 s to leave", "The Finals. Lv 26 max", "Normal Lv 20 max", "Hard Lv 50 max", "Very Hard Lv 99 max",
                                   "Level 8 at most.", "Device best", "1 player", "4 players", "Falls  1", "Leave  75%", "Finished", "Not finished",
                                   "Returning home", "Battle won"})
        check(fan.catalog->resolve(std::u16string(line.begin(), line.end())).has_value(), "The fan translation has the challenge line: " + line);
    const auto all = fan.catalog->resolve(u"13 bosses. Lv 37 max");
    check(all && all->text == u"13 Bosse. Max. Lv 37", "A custom cap keeps both numbers in their original order");
#endif
}

int main() {
    try {
        test_utf8();
        test_tokens();
        test_ids();
        test_parse();
        test_resolve();
        test_language_ini();
        test_texture_rules();
        test_sha256();
        test_fonts();
        test_language_switches();
        test_shipped();
    } catch (const std::exception& error) {
        std::cerr << "i18n test failed after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
    std::cout << "i18n tests passed (" << checks << " checks)\n";
    return 0;
}
