// The disc's wrong English texts as they are shown (dw4/engine/text_fixes.hpp).
// Without game data: which texts are changed and which are not. With it
// (argument 1 or DW4_TEST_DATA), headless, through the game's own text lines:
//  - the disk shop's "folder is full" message in every hub with a disk shop;
//  - the "Your Device Folder is full" of a quest dungeon's trade;
//  - every weapon's description names the skill the weapon asks for, trains
//    and counts for the damage, in English and with the German catalog,
//    while the line keeps the disc's text;
//  - nothing else of the item tables is changed.
#include "comfort_rig.hpp"
#include "subwnd_windows.hpp"

#include "dw4/engine/text_fixes.hpp"
#include "dw4/engine/weapon_fusion.hpp"
#include "dw4/i18n/game_text.hpp"

#include <fstream>
#include <iterator>
#include <set>
#include <string>

using namespace comfort;
using namespace dw4::engine;

namespace {

void words() {
    const auto folder = [](std::u16string text) { return fix_full_folder(text) ? text : std::u16string(u"-"); };
    check(folder(u"My folder if full. ") == u"My folder is full. " && folder(u"A Folder if full.") == u"A Folder is full.", "the full folder's word");
    for (const char16_t* text : {u"", u"My folder is full.", u"See if full.", u"Ask if it is full.", u"folder if fully", u"The folder if"}) check(folder(text) == u"-", "no other text");

    const auto yours = [](std::u16string text) { return fix_your_folder(text) ? text : std::u16string(u"-"); };
    check(yours(u"Hey!\nYou're Device Folder is full.") == u"Hey!\nYour Device Folder is full.", "the trade's full folder");
    for (const char16_t* text : {u"", u"You're full.", u"Your Device Folder is full.", u"You're Device Folder", u"You're the best!"}) check(yours(text) == u"-", "no other text of the kind");

    const auto swap = [](std::u16string text, std::u16string_view named, std::u16string_view asked) { return swap_skill_word(text, named, asked) ? text : std::u16string(u"-"); };
    check(swap(u"Equip. Skill Bash Skill 9\nBash it\nMods:", u"Bash", u"Blunt") == u"Equip. Skill Blunt Skill 9\nBash it\nMods:", "the first line's word, and only there");
    check(swap(u"Ab Schlag-Skill 9\nHart", u"Schlag", u"Wucht") == u"Ab Wucht-Skill 9\nHart", "a translation's word");
    check(swap(u"Ab Schlagring 9", u"Schlag", u"Wucht") == u"-", "a part of a word is none");
    check(swap(u"Bash and Bash 9", u"Bash", u"Blunt") == u"-" && swap(u"Bash or Blunt 9", u"Bash", u"Blunt") == u"-", "two candidates: left alone");
    check(swap(u"No skill\nBash", u"Bash", u"Blunt") == u"-" && swap(u"", u"Bash", u"Blunt") == u"-" && swap(u"Bash", u"", u"Blunt") == u"-" && swap(u"Bash", u"Bash", u"") == u"-" &&
              swap(u"Bash", u"Bash", u"Bash") == u"-", "nothing to change");
}

// A window of the game: only its ways to set texts are used.
struct TextWindow : subwnd::Window {
    void update(Engine&) override {}
};

// The lines a player reads, by their nodes: the source and what is drawn.
struct Shown {
    std::u16string source;
    const GeometryData* geometry = nullptr;
    TextCtlManager::LineView view;
};
std::optional<Shown> shown(const Engine& engine, std::string_view layer, std::string_view name) {
    const auto* texts = engine.get<TextCtlManager>();
    const Node* node = texts->line_node(layer, name);
    for (int depth = 0; node && node->kind != NodeKind::geometry && depth < 8; ++depth) node = node->children.empty() ? nullptr : node->children.front();
    const auto view = node ? texts->line_of(node->runtime_geometry.get()) : std::nullopt;
    if (!view || !view->text) return std::nullopt;
    return Shown{*view->text, node->runtime_geometry.get(), *view};
}
bool same(const GeometryData& a, const GeometryData& b) {
    if (a.positions.size() != b.positions.size()) return false;
    for (std::size_t i = 0; i < a.positions.size(); ++i)
        if (a.positions[i].x != b.positions[i].x || a.positions[i].y != b.positions[i].y) return false;
    return a.texcoords == b.texcoords;
}
// Whether a line is drawn as `text` in the font it is laid out with.
bool drawn_as(const Engine& engine, const Shown& line, const std::u16string& text) {
    const auto* texts = engine.get<TextCtlManager>();
    for (const char* name : {"MINIMUM", "NORMAL"})
        if (const auto* font = texts->font(name); font && same(*line.geometry, layout_text(*font, text, line.view.align, line.view.max_width))) return true;
    return false;
}

const char16_t* const kFull = u"older if full.";

void full_folder(Rig& rig, const char* stage) {
    auto& engine = *rig.engine;
    TextWindow window;
    window.text_script(engine, "txt_shop.lua", 1571); // (the disk shop's call for a ninth disk)
    const auto line = shown(engine, "STWINFONT29", "font000");
    const std::string where = std::string(stage) + ": ";
    if (!check(line.has_value(), where + "the message is on its line")) return;
    check(line->source.find(kFull) != std::u16string::npos, where + "the disc's text has the slip, and the line keeps it");
    auto right = line->source;
    check(fix_full_folder(right) && drawn_as(engine, *line, right), where + "\"is full\" is drawn");
    check(!drawn_as(engine, *line, line->source), where + "\"if full\" is not");
}

// The same for the trade of quest 5's dungeon, whose words stand here as on the disc.
void trade_folder(Rig& rig) {
    auto& engine = *rig.engine;
    TextWindow window;
    const std::u16string source = u"Hey!\nYou're Device Folder is full.", right = u"Hey!\nYour Device Folder is full.";
    window.textset(engine, "STWINFONT29", "font000", source);
    const auto line = shown(engine, "STWINFONT29", "font000");
    if (!check(line.has_value(), "the trade's message is on its line")) return;
    check(line->source.find(u"You're Device") != std::u16string::npos, "the trade's line keeps the disc's text");
    check(drawn_as(engine, *line, right) && !drawn_as(engine, *line, source), "\"Your Device Folder\" is drawn");
}

std::u16string wide(const char* text) {
    std::u16string out;
    for (; *text; ++text) out.push_back(char16_t(*text));
    return out;
}

void weapons(Rig& rig, const char* language) {
    auto& engine = *rig.engine;
    const auto* db = engine.get<DatabaseManager>();
    TextWindow window;
    const auto* catalog = engine.display_text();
    const std::string in = std::string(" (") + language + ")";
    const auto skill_word = [&](int skill) {
        const auto name = wide(weapon_skill_name(skill));
        const auto found = catalog ? catalog->resolve(name) : std::nullopt;
        return found ? found->text : name;
    };
    const auto word_in = [](const std::u16string& text, const std::u16string& word) { return text.substr(0, text.find_first_of(u"\r\n")).find(word) != std::u16string::npos; };
    int wrong = 0, fixed = 0, named = 0;
    std::set<int> from, to;
    for (int row = 0; row < db->rows("weapon"); ++row) {
        const auto text = db->text("weapon", row, "TXT");
        const int skill = db->number("weapon", row, "SKILL").value_or(-1), says = described_skill(decode_game_text(text));
        if (says < 0) continue; // (the unidentified weapon)
        ++named;
        const std::string what = "weapon " + std::to_string(row) + in;
        window.textset(engine, "STWINFONT29", "font000", text + "3"); // (as the windows do: with the Mods' number)
        const auto line = shown(engine, "STWINFONT29", "font000");
        if (!check(line.has_value(), what + ": its description's line")) continue;
        check(line->source == decode_game_text(text + "3"), what + ": the line keeps the disc's text");
        // What the line would show without the correction.
        auto plain = line->source;
        if (catalog)
            if (const auto found = catalog->resolve(line->source)) plain = found->text;
        if (says == skill) {
            check(line->view.fixed_skill < 0, what + ": a right text stays as it is");
            if (!catalog) check(drawn_as(engine, *line, plain), what + ": drawn as on the disc");
            continue;
        }
        ++wrong;
        from.insert(says), to.insert(skill);
        auto right = plain;
        const bool possible = swap_skill_word(right, skill_word(says), skill_word(skill));
        check(possible && word_in(right, skill_word(skill)) && !word_in(right, skill_word(says)), what + ": its text can be put right");
        fixed += line->view.fixed_skill == skill;
        if (!catalog) check(drawn_as(engine, *line, right) && !drawn_as(engine, *line, plain), what + ": the asked skill is drawn");
    }
    std::cout << "weapons" << in << ": " << named << " descriptions, " << wrong << " name another skill than the weapon's, " << fixed << " shown right\n";
    check(named == 276 && wrong > 0 && fixed == wrong, "every wrong description is shown right" + in);
    // No other item text is touched.
    int touched = 0;
    for (const char* table : {"board", "accessory", "abChip", "conItem", "impItem", "pcTech"})
        for (int row = 0; row < db->rows(table); ++row) {
            const auto text = db->text(table, row, "TXT");
            if (text.empty()) continue;
            window.textset(engine, "STWINFONT29", "font000", text);
            const auto line = shown(engine, "STWINFONT29", "font000");
            touched += line && (line->view.fixed_skill >= 0 || (!catalog && !line->geometry->positions.empty() && !drawn_as(engine, *line, line->source)));
        }
    check(touched == 0, "boards, accessories, chips, disks, key items and techniques stay as on the disc" + in);
}

std::shared_ptr<const dw4::i18n::GameTextCatalog> german() {
#ifdef DW4_SOURCE_DIR
    std::ifstream in(std::filesystem::path(DW4_SOURCE_DIR) / "data" / "lang" / "de" / "game.tsv", std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    return dw4::i18n::GameTextCatalog::parse(text).catalog;
#else
    return nullptr;
#endif
}

} // namespace

int main(int argc, char** argv) {
    words();
    const auto data = test_data(argc, argv);
    if (data.empty()) {
        std::cout << "text_fixes: the disc's texts skipped, no game data (argument 1 or DW4_TEST_DATA)\n";
        return finish("text_fixes");
    }
    try {
        Rig rig(data, "text_fixes");
        rig.engine->flags()[4] = 1;
        if (check(rig.enter("stagml12"), "the Central Area starts")) {
            full_folder(rig, "stagml12");
            trade_folder(rig);
            weapons(rig, "English");
            const auto catalog = german();
            if (check(catalog != nullptr, "the German catalog")) {
                rig.engine->set_display_text(catalog);
                weapons(rig, "German");
                rig.engine->set_display_text(nullptr);
            }
        }
        for (const char* stage : {"stagml11", "stagml13"}) {
            // (A new player's first talk may run there: the texts are there all the same.)
            rig.engine->request_stage(stage);
            rig.idle(120);
            if (check(rig.engine->stage_active() && lower(rig.engine->stage_name()) == stage, std::string(stage) + " starts")) full_folder(rig, stage);
        }
    } catch (const std::exception& e) {
        check(false, std::string("stopped: ") + e.what());
    }
    return finish("text_fixes");
}
