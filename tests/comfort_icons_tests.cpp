// The pictures in the game's own lines and the needs line (0.3.2,
// src/game/stat_icons.hpp and item_needs.hpp). Without game data: which
// texts get a picture, the room they need and the needs' words, on a font of
// this test's own. With it (argument 1 or DW4_TEST_DATA), headless:
//  - every weapon's name to the picture of its type;
//  - the disc's label widths against their fields;
//  - equipment_needs against the simulation's own rule
//    (meets_equipment_requirements) for every weapon, Core and Board, each
//    of the 16 forms and several levels, with and without the staff's
//    override.
#include "comfort_rig.hpp"
#include "item_needs.hpp"
#include "stat_icons.hpp"
#include "subwnd_windows.hpp"

#include "dw4/engine/equipment_needs.hpp"

#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

using namespace comfort;
using namespace dw4::game;
using namespace dw4::engine;

namespace {

bool near(float a, float c, float e = 1e-3f) { return std::fabs(a - c) <= e; }

// A font of equal cells: every letter 0.1 wide with 0.09 of ink.
FontImage test_font() {
    FontImage font;
    font.name = "TEST";
    font.line_height = 0.16f;
    const auto add = [&](char32_t c, float index) {
        Glyph g;
        g.advance = 0.1f;
        g.width = 0.09f;
        g.height = 0.12f;
        g.u0 = index * 0.01f, g.u1 = g.u0 + 0.008f, g.v0 = 0.1f, g.v1 = 0.2f;
        font.glyphs[std::uint32_t(c)] = g;
    };
    float index = 0;
    for (char32_t c = U' '; c <= U'z'; ++c) add(c, index++);
    add(kWeaponGlyph, index++);
    return font;
}
float ink(const GeometryData& g) {
    float right = 0;
    for (const auto& p : g.positions) right = std::max(right, p.x);
    return right;
}

void labels() {
    const std::pair<const char16_t*, StatIcon> with[] = {{u"Strength", StatIcon::strength}, {u"Defense", StatIcon::defense}, {u"Wisdom", StatIcon::wisdom}, {u"Spirit", StatIcon::spirit},
                                                         {u"Speed", StatIcon::speed}, {u"BITS", StatIcon::bits}, {u"Next Level", StatIcon::next_level}};
    for (const auto& [text, icon] : with) check(stat_label_icon(text) == icon, "a label of the disc's English");
    for (const char16_t* text : {u"", u"Speed ", u"speed", u"Speed Core", u"Next LV", u"Fire", u"St\u00E4rke", u"Strength 5"}) check(!stat_label_icon(text), "every other text: none");

    const auto font = test_font();
    std::u16string text = u"Speed";
    const auto left = layout_text(font, text, 0, 0);
    TextCtlManager::LineView line;
    line.text = &text;
    line.max_width = 0.84f;
    const auto given = layout_stat_icons(left, line, std::nullopt);
    check(given.pictures.size() == 1 && given.pictures[0].icon == StatIcon::speed && near(given.shift, kStatIconAdvance) && !given.dropped, "a label moves by one cell and gets its picture");
    if (!given.pictures.empty()) {
        const auto& p = given.pictures[0];
        check(p.x0 >= 0 && p.x1 <= kStatIconAdvance + 1e-4f && p.x1 > p.x0 && near((p.y1 - p.y0) / (p.x1 - p.x0), 27.0f / 20.0f, 0.02f), "a glyph cell in front of the text");
    }
    line.max_width = ink(left) + kStatIconAdvance + 0.001f;
    check(!layout_stat_icons(left, line, std::nullopt).pictures.empty(), "just enough room");
    line.max_width = ink(left) + kStatIconAdvance - 0.001f;
    check(layout_stat_icons(left, line, std::nullopt).pictures.empty(), "too narrow: the line stays as it is, never squeezed or cut");
    // The label by its English source, the room by what is drawn: a longer translation loses its picture first.
    const auto translated = layout_text(font, u"Geschwindigkeit", 0, 0);
    line.max_width = 0.84f;
    check(layout_stat_icons(translated, line, std::nullopt).pictures.empty(), "a translation that fills the field: no picture");
    for (const int align : {1, 2}) {
        line.align = align;
        line.max_width = 5;
        check(layout_stat_icons(layout_text(font, text, align, 5), line, std::nullopt).pictures.empty(), "centred and right aligned lines are never touched");
    }

    // The sword before a weapon's name: another picture in the same cell.
    std::u16string weapon{kWeaponGlyph};
    weapon += u"Slash Sword";
    line.text = &weapon;
    for (const int align : {0, 2}) {
        line.align = align;
        line.max_width = align ? 3.0f : 0.5f; // (in the same cell there is always room)
        const auto g = layout_text(font, weapon, align, align ? 3.0f : 0.0f);
        const auto swap = layout_stat_icons(g, line, StatIcon::gun);
        check(swap.pictures.size() == 1 && swap.shift == 0 && swap.dropped == std::size_t(0) && swap.pictures[0].icon == StatIcon::gun, "the weapon's type in the sword's place");
        if (!swap.pictures.empty()) check(near(swap.pictures[0].x0, g.positions[3].x) && near(swap.pictures[0].x1, g.positions[1].x), "exactly its cell");
        check(layout_stat_icons(g, line, std::nullopt).pictures.empty(), "an unknown weapon keeps the disc's sword");
    }
    check(weapon_glyph_at(weapon) == std::size_t(0) && !weapon_glyph_at(u"Slash Sword") && !weapon_glyph_at(u""), "where the sword stands");
    std::u16string later = u"A ";
    later += kWeaponGlyph;
    check(!weapon_glyph_at(later), "not in the middle of a text");
    // The loot box's word of luck stands before the name, two spaces between them.
    for (const std::u16string luck : {u"Great!  ", u"Super!  "}) {
        std::u16string result = luck + weapon;
        check(weapon_glyph_at(result) == luck.size(), "the sword behind the loot box's word of luck");
        line.text = &result;
        line.align = 0;
        line.max_width = 0.5f;
        const auto g = layout_text(font, result, 0, 0);
        const auto swap = layout_stat_icons(g, line, StatIcon::hammer);
        check(swap.pictures.size() == 1 && swap.shift == 0 && swap.dropped == luck.size() && near(swap.pictures[0].x0, g.positions[luck.size() * 4 + 3].x), "its picture in the sword's cell there");
    }
    line.text = &weapon;
    const std::u16string sword{kWeaponGlyph};
    for (const std::u16string& other : {u"Slot for " + sword + u" Weapon Units.", u"Great! " + sword + u"Slash", std::u16string(u"Great!  "), std::u16string(u"Super!")})
        check(!weapon_glyph_at(other), "no other text of that kind");
    check(layout_stat_icons(GeometryData{}, line, StatIcon::gun).pictures.empty(), "no quads, no picture");
}

void weapon_names() {
    const auto sword = [](const char16_t* name) { return std::u16string{kWeaponGlyph} + name; };
    WeaponNames names;
    names.add(sword(u"Slash"), StatIcon::katana);
    names.add(sword(u"Slash Sword"), StatIcon::blade);
    names.add(sword(u"Twin"), StatIcon::gun);
    names.add(sword(u"Twin"), StatIcon::claw);
    names.add(u"Slash Core", StatIcon::axe);
    check(names.find(sword(u"Slash Sword")) == StatIcon::blade && names.find(sword(u"Slash")) == StatIcon::katana, "by the whole name");
    check(names.find(sword(u"Slash Sword x5")) == StatIcon::blade, "with a count behind it");
    check(names.find(u"Super!  " + sword(u"Slash Sword  +3")) == StatIcon::blade && names.find(u"Great!  " + sword(u"Slash")) == StatIcon::katana, "behind the loot box's word of luck");
    check(!names.find(sword(u"Slashed")) && !names.find(sword(u"Unknown")) && !names.find(u"Slash Sword"), "no other word, no text without the sword");
    check(!names.find(sword(u"Twin")), "a name two types share: the disc's sword stays");
    check(!names.find(u"Slash Core"), "nothing but weapons");
}

void needs_words() {
    EquipmentNeeds needs;
    needs.kind = EquipmentNeeds::Kind::skill;
    needs.skill = 0;
    needs.need = 1200;
    needs.have = 812;
    const auto one = needs_text(needs, 0, "Blunt", "Agumon");
    check(one && one->person && one->text == u"812" && one->missing, "too little: the number, orange");
    needs.have = 1200;
    needs.met = true;
    check(needs_text(needs, 0, "Blunt", "Agumon") == NeedsText{true, u"1200", false}, "enough: grey");
    needs.have = 5;
    needs.met = false;
    check(needs_text(needs, 3, "Blunt", "Agumon") == NeedsText{true, u"Blunt 5", true}, "the text names another skill: the right one's name too");
    needs.met = true; // (the staff's override)
    check(needs_text(needs, 0, "Blunt", "Agumon") == NeedsText{true, u"5", false}, "the simulation's answer decides the colour, not the numbers");
    needs.fits = needs.met = false;
    check(needs_text(needs, 0, "Blunt", "Agumon") == NeedsText{false, u"not for Agumon", true}, "a form that cannot use it at all");
    needs = {};
    needs.need = 61, needs.have = 12;
    check(needs_text(needs, -1, "", "Agumon") == NeedsText{true, u"12", true}, "a Core or Board: the level");

    check(described_skill(u"Equip. Skill Blunt Skill 1200\nAttack 5") == 0 && described_skill(u"Equip. Skill Bash Skill 10") == 3 && described_skill(u"Equip. Skill Crush Skill 1") == 5,
          "the skill a description names");
    check(described_skill(u"Equip. Level 61") == -1 && described_skill(u"") == -1 && described_skill(u"A text\nEquip. Skill Blunt Skill 9") == -1, "none, and only in the first line");

    const auto font = test_font();
    const auto text = layout_text(font, u"Equip Skill 1200\nA much longer second line\nMods 3", 0, 0);
    const float first = 16 * 0.1f, last = 6 * 0.1f;
    const auto behind = needs_place(text, font.line_height, 3, 0.5f), low = needs_place(text, font.line_height, first + 0.3f, 0.5f);
    check(behind && near(behind->y, 0) && near(behind->x, first, 0.011f), "behind the first line");
    check(low && near(low->y, -2 * font.line_height) && near(low->x, last, 0.011f), "no room there: behind the last one");
    check(!needs_place(text, font.line_height, 0.7f, 0.5f), "no room at all: left out, not cut");
    check(!needs_place(GeometryData{}, font.line_height, 3, 0.5f), "no text, no place");
}

// ---------------------------------------------------------------------------
// With the game's tables
// ---------------------------------------------------------------------------
void weapon_table(Rig& rig) {
    const auto* db = rig.engine->get<DatabaseManager>();
    const int rows = db->rows("weapon");
    check(rows == 277, "277 weapon rows (" + std::to_string(rows) + ")");
    WeaponNames names;
    check(names.read(*db) && !names.empty(), "the names are read");
    std::set<StatIcon> used;
    int unnamed = 0;
    for (int row = 0; row < rows; ++row) {
        const auto model = db->text("weapon", row, "MODEL");
        const auto name = decode_game_text(db->text("weapon", row, "NAME"));
        const int skill = db->number("weapon", row, "SKILL").value_or(-1);
        if (!model.starts_with("w_") || skill < 0) {
            ++unnamed;
            check(!names.find(name), "row " + std::to_string(row) + ": an unidentified weapon keeps the disc's picture");
            continue;
        }
        const auto icon = weapon_type_icon(model, skill);
        used.insert(icon);
        check(weapon_glyph_at(name) == std::size_t(0), "row " + std::to_string(row) + ": the disc puts its sword before the name");
        check(names.find(name) == icon, "row " + std::to_string(row) + " (" + model + "): its type's picture");
        check(names.find(name + u" x5") == icon, "row " + std::to_string(row) + ": with a count too");
        check(names.find(u"Great!  " + name) == icon, "row " + std::to_string(row) + ": in the loot box's result too");
        check(model.starts_with("w_common") || weapon_type_icon(model, 99) == icon, "row " + std::to_string(row) + ": " + model + " is a known family");
    }
    check(unnamed <= 1 && used.size() == 8, "eight pictures for all weapons (" + std::to_string(used.size()) + ")");
}

// The labels in the disc's own font and fields (the status window's and the shops' stat names 0.84, BITS and Next Level
// 1.55, an X-Data note 0.64).
void label_room(Rig& rig) {
    const auto* texts = rig.engine->get<TextCtlManager>();
    const FontImage* small = nullptr;
    float strength = 0;
    std::string measured;
    for (const char* name : {"MINIMUM", "NORMAL"})
        if (const auto* font = texts->font(name)) {
            strength = ink(layout_text(*font, u"Strength", 0, 0));
            measured += std::string(name) + " " + std::to_string(strength) + " ";
            if (!small && near(strength, 0.66f, 0.03f)) small = font;
        }
    if (!check(small != nullptr, "the status window's font draws Strength 0.66 wide (" + measured + ")")) return;
    TextCtlManager::LineView line;
    const auto shows = [&](std::u16string text, float field) {
        line.text = &text;
        line.max_width = field;
        return !layout_stat_icons(layout_text(*small, text, 0, field), line, std::nullopt).pictures.empty();
    };
    for (const char16_t* text : {u"Strength", u"Defense", u"Wisdom", u"Spirit", u"Speed"}) check(shows(text, 0.84f), "a stat's label has room for its picture");
    check(shows(u"BITS", 1.55f) && shows(u"Next Level", 1.55f), "BITS and Next Level too");
    check(!shows(u"Strength", 0.64f), "an X-Data note is too narrow for Strength: as on the disc");
}

void needs_rule(Rig& rig) {
    auto& engine = *rig.engine;
    const auto* db = engine.get<DatabaseManager>();
    auto& player = rig.player();
    const auto stats = player.stats;
    int rows = 0, asked = 0, differs = 0, wrong = 0, unknown = 0, bash_named = 0;
    std::map<std::pair<int, std::u16string>, std::tuple<int, int, int>> by_text;
    const auto compare = [&](const ItemDevice& device, bool any) {
        const auto needs = equipment_needs(engine, 0, device);
        const bool rule = subwnd::meets_equipment_requirements(engine, player, device);
        ++asked;
        if (!needs) {
            differs += rule; // (what the picture says nothing of nobody can wear)
            return needs;
        }
        differs += needs->met != rule;
        if (!any) wrong += needs->met != (needs->fits && needs->have >= needs->need);
        return needs;
    };
    for (const bool any : {false, true}) {
        if (any) {
            OnlineRules rules;
            rules.enabled = true;
            rules.present = 1;
            rules.equip_any = 1;
            engine.set_online(rules);
        }
        for (int type = 0; type < 3; ++type) {
            ItemDevice device;
            device.type = type;
            const char* table = device_table(device);
            for (device.record = 0; device.record < db->rows(table); ++device.record) {
                const std::string what = std::string(table) + " " + std::to_string(device.record);
                std::optional<EquipmentNeeds> needs;
                for (int species = 0; species < extra_forms::count; ++species)
                    for (const int level : {1, 50, 999}) {
                        player.stats.species = species;
                        player.stats.level = level;
                        // (Each skill another value: reading the wrong one shows.)
                        for (std::size_t k = 0; k < player.stats.skill.size(); ++k) player.stats.skill[k] = level == 999 ? 9999 : level * 10 + int(k) * 37;
                        needs = compare(device, any);
                    }
                if (!needs) {
                    ++unknown;
                    continue;
                }
                // One point below the demand and exactly it, for a form it fits.
                for (int species = 0; species < extra_forms::count; ++species) {
                    player.stats.species = species;
                    for (const int have : {needs->need - 1, needs->need}) {
                        player.stats.level = type == 0 ? 1 : have;
                        for (std::size_t k = 0; k < player.stats.skill.size(); ++k) player.stats.skill[k] = type == 0 && int(k) == needs->skill ? have : 0;
                        const auto edge = compare(device, any);
                        if (edge && (any || edge->fits)) wrong += edge->met != (any || have >= needs->need) || edge->have != have;
                    }
                }
                check((needs->kind == EquipmentNeeds::Kind::skill) == (type == 0), what + ": a weapon asks for a skill, the others for a level");
                if (any) continue;
                ++rows;
                const auto text = decode_game_text(db->text(table, device.record, "TXT"));
                // The line is found by the description's text: rows that share one must ask for the same.
                const std::tuple<int, int, int> asks{type == 0 ? needs->skill : -1, needs->need, type == 0 ? db->number(table, device.record, "SOUBI").value_or(0) : 0};
                const auto [known, added] = by_text.try_emplace({type, text}, asks);
                check(added || known->second == asks, what + ": the same description, the same needs");
                if (type != 0) continue;
                const int named = described_skill(text);
                check(named >= 0, what + ": its description names a skill");
                if (device.record >= 100 && device.record < 125) bash_named += named == 3 && needs->skill == 0;
                else if (named != needs->skill) std::cout << "  " << what << ": the text names skill " << named << ", the rule asks for " << needs->skill << '\n';
            }
        }
    }
    player.stats = stats;
    check(differs == 0, "the picture's rule and the simulation's agree (" + std::to_string(differs) + " of " + std::to_string(asked) + " differ)");
    check(wrong == 0, "what is shown explains the answer (" + std::to_string(wrong) + ")");
    check(rows + unknown / 2 == 354, "every weapon, Core and Board (" + std::to_string(rows) + " with needs, " + std::to_string(unknown / 2) + " without)");
    check(unknown / 2 <= 3, "without needs: the placeholders alone");
    check(bash_named == 25, "the 25 mauls whose text says Bash and whose rule is Blunt (" + std::to_string(bash_named) + ")");
    ItemDevice chip;
    chip.type = 3;
    check(!equipment_needs(engine, 0, chip) && !equipment_needs(engine, -1, {}) && !equipment_needs(engine, 4, {}), "a chip and a slot that is none: nothing");
}

// A guest whom the level sync lowers: items ask for the own level and skill,
// so the own value stands there, never the one the fight is played at.
void needs_lowered(Rig& rig) {
    auto& engine = *rig.engine;
    const auto* db = engine.get<DatabaseManager>();
    auto& player = rig.player();
    const auto stats = player.stats;
    int asked = 0, differs = 0, other = 0, own = 0, above_cap = 0;
    for (int type = 0; type < 3; ++type) {
        ItemDevice device;
        device.type = type;
        const char* table = device_table(device);
        for (device.record = 0; device.record < db->rows(table); ++device.record)
            for (const int level : {33, 60, 300}) {
                player.stats = stats;
                player.stats.level = level;
                for (std::size_t k = 0; k < player.stats.skill.size(); ++k) player.stats.skill[k] = level * 10 + int(k) * 37;
                const auto before = equipment_needs(engine, 0, device);
                player.stats.level_cap = 33;
                player.stats.grade_cap = 2;
                const auto needs = equipment_needs(engine, 0, device);
                ++asked;
                differs += needs && needs->met != subwnd::meets_equipment_requirements(engine, player, device);
                other += before.has_value() != needs.has_value() || (needs && (needs->have != before->have || needs->need != before->need || needs->met != before->met));
                if (!needs || !player.stats.lowered()) continue;
                own += needs->have == (type == 0 ? player.stats.skill[std::size_t(needs->skill)] : level);
                if (type != 0) above_cap += needs->met && needs->need > player.stats.fight_level();
            }
    }
    player.stats = stats;
    check(differs == 0 && other == 0, "a lowered guest: the same needs as at home, and the simulation agrees (" + std::to_string(asked) + " asked)");
    check(own > 600 && above_cap > 0, "the own level and skill stand there, also over the level the fight is played at (" + std::to_string(own) + ", " + std::to_string(above_cap) + ")");
}

} // namespace

int main(int argc, char** argv) {
    labels();
    weapon_names();
    needs_words();
    const auto data = test_data(argc, argv);
    if (data.empty()) {
        std::cout << "comfort_icons: the tables skipped, no game data (argument 1 or DW4_TEST_DATA)\n";
        return finish("comfort_icons");
    }
    try {
        Rig rig(data, "comfort_icons");
        rig.engine->flags()[4] = 1;
        if (check(rig.enter("stagml12"), "the Central Area starts")) {
            weapon_table(rig);
            label_room(rig);
            needs_rule(rig);
            needs_lowered(rig);
        }
    } catch (const std::exception& e) {
        check(false, std::string("stopped: ") + e.what());
    }
    return finish("comfort_icons");
}
