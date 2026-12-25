#include "item_needs.hpp"

#include "hud_panel_items.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/weapon_fusion.hpp"
#include "dw4/i18n/game_text.hpp"

#include <algorithm>
#include <cmath>

namespace dw4::game {
namespace {

constexpr int kRowsPerTable = 1000; // rows_: the device type times this plus the record

// In line heights: before the added text, and between the person and it.
constexpr float kGap = 0.5f, kPersonGap = 0.08f;

float ink_width(const engine::GeometryData& line) {
    float right = 0;
    for (const auto& p : line.positions) right = std::max(right, p.x);
    return right;
}

// A text in the display language, when it has one the font can draw.
std::u16string shown(const engine::Engine& engine, const engine::FontImage& font, std::u16string_view english) {
    if (const auto* catalog = engine.display_text())
        if (auto found = catalog->resolve(english); found && !missing_glyph(font, found->text)) return std::move(found->text);
    return std::u16string(english);
}

// The player of the open window: the shared one's cursor carries it as its
// index (a couch player's shop), an own window is the viewer's.
int window_player(const engine::Engine& engine, int known) {
    const auto* windows = engine.get<engine::SubWindowManager>();
    const auto* selects = engine.get<engine::SelectCtrlManager>();
    if (!windows || !selects || windows->own_window_open(engine.view_slot())) return engine.view_slot();
    bool found = false;
    for (const auto& select : selects->open_selects()) {
        if (select.name != "i_stcursor01" && select.name != "i_stcursor02" && select.name != "i_stmesscr") continue;
        if (select.index < 0 || select.index > 3 || (found && !select.taking_input)) continue;
        known = select.index;
        found = true;
    }
    return known;
}

} // namespace

std::optional<NeedsText> needs_text(const engine::EquipmentNeeds& needs, int named_skill, std::string_view skill_name, std::string_view form_name,
                                    std::u16string_view not_for) {
    const auto wide = [](std::string_view text) { return i18n::utf8_to_utf16(text).value_or(std::u16string{}); };
    NeedsText out;
    if (!needs.fits) {
        const auto form = wide(form_name);
        if (form.empty()) return std::nullopt;
        out.person = false;
        out.text = std::u16string(not_for) + u' ' + form;
        out.missing = true;
        return out;
    }
    if (needs.kind == engine::EquipmentNeeds::Kind::skill && named_skill >= 0 && named_skill != needs.skill && !skill_name.empty())
        out.text = wide(skill_name) + u' ';
    for (const char c : std::to_string(needs.have)) out.text.push_back(char16_t(c));
    out.missing = !needs.met;
    return out;
}

int described_skill(std::u16string_view description) {
    const auto line = description.substr(0, description.find_first_of(u"\r\n"));
    for (int skill = 0; skill < 9; ++skill) {
        std::u16string named = u"Skill ";
        for (const char* c = engine::weapon_skill_name(skill); *c; ++c) named.push_back(char16_t(*c));
        if (line.find(named + u" Skill") != std::u16string_view::npos) return skill;
    }
    return -1;
}

std::optional<NeedsPlace> needs_place(const engine::GeometryData& g, float line_height, float max_width, float width) {
    const std::size_t quads = g.positions.size() / 4;
    if (!quads || !(line_height > 0)) return std::nullopt;
    // (layout_text's corners: 0 and 1 the upper, 2 and 3 the lower ones; the
    // first glyph stands on the first row.)
    const float top = g.positions[3].y;
    const auto row_of = [&](std::size_t quad) { return int(std::lround((top - g.positions[quad * 4 + 3].y) / line_height)); };
    int last = 0;
    for (std::size_t q = 0; q < quads; ++q) last = std::max(last, row_of(q));
    for (const int row : {0, last}) {
        float right = 0;
        for (std::size_t q = 0; q < quads; ++q)
            if (row_of(q) == row) right = std::max(right, g.positions[q * 4 + 1].x);
        if (right + width <= max_width) return NeedsPlace{right, -float(row) * line_height};
    }
    return std::nullopt;
}

void ItemNeedsHud::read_rows(const engine::DatabaseManager& db) {
    for (int type = 0; type < 3; ++type) {
        engine::ItemDevice device;
        device.type = type;
        // (The whole column at once: text() goes through the table again for every cell.)
        const auto texts = db.texts(engine::device_table(device), "TXT");
        const int rows = std::min(int(texts.size()), kRowsPerTable);
        for (int row = 0; row < rows; ++row) {
            auto text = engine::decode_game_text(texts[std::size_t(row)]);
            // (Rows that share a text ask for the same: the first will do.)
            if (!text.empty()) rows_.try_emplace(std::move(text), type * kRowsPerTable + row);
        }
    }
}

const ItemNeedsHud::Described* ItemNeedsHud::described(const engine::Engine& engine, const engine::GeometryData& geometry) {
    if (const auto known = described_.find(geometry.serial.value); known != described_.end()) return &known->second;
    const auto* text = engine.get<engine::TextCtlManager>();
    const auto line = text ? text->line_of(&geometry) : std::nullopt;
    Described out;
    // The windows' description line: the equipment pages, the folder, the
    // shops, the bank and the Digi-Lab all set this one.
    if (line && line->text && line->layer == "STWINFONT29" && line->name == "font000") {
        if (rows_.empty()) {
            const auto* db = engine.get<engine::DatabaseManager>();
            if (db) read_rows(*db);
            if (rows_.empty()) return nullptr;
        }
        const std::u16string& shown_text = *line->text;
        auto row = rows_.find(shown_text);
        // Weapons and boards end in "Mods:" and their digit.
        if (row == rows_.end() && !shown_text.empty() && shown_text.back() >= u'0' && shown_text.back() <= u'9')
            row = rows_.find(shown_text.substr(0, shown_text.size() - 1));
        if (row != rows_.end()) out = {row->second, described_skill(shown_text), line->max_width};
    }
    // (Every text set makes a new geometry: a few hundred a minute of menu.)
    if (described_.size() > 4096) described_.clear();
    return &described_.emplace(geometry.serial.value, out).first->second;
}

void ItemNeedsHud::collect(const HudContext& hud, std::vector<HudInsert>& inserts) {
    const auto& engine = hud.engine;
    const auto* windows = engine.get<engine::SubWindowManager>();
    if (!windows || (!windows->shared_window_open() && !windows->own_window_open(engine.view_slot()))) {
        player_ = engine.view_slot();
        return;
    }
    const auto* text = engine.get<engine::TextCtlManager>();
    const auto* sys = engine.get<engine::GameSystem>();
    const auto* db = engine.get<engine::DatabaseManager>();
    if (!text || !sys || !db) return;
    player_ = window_player(engine, player_);
    const std::array<const engine::FontImage*, 2> fonts{text->font("MINIMUM"), text->font("NORMAL")};
    std::size_t used = 0;
    for (const auto& item : hud.items) {
        if (used == lines_.size()) break;
        if (!item.node || !item.geometry || !item.state.texture) continue;
        const engine::FontImage* font = nullptr;
        for (const auto* candidate : fonts)
            if (candidate && candidate->binding.get() == item.state.texture) font = candidate;
        if (!font) continue;
        const auto* description = described(engine, *item.geometry);
        if (!description || description->row < 0) continue;
        engine::ItemDevice device;
        device.type = description->row / kRowsPerTable;
        device.record = description->row % kRowsPerTable;
        const auto needs = engine::equipment_needs(engine, player_, device);
        if (!needs) continue;

        const auto name = [&](std::u16string_view english) { return i18n::utf16_to_utf8(shown(engine, *font, english)); };
        std::string skill, form;
        if (needs->kind == engine::EquipmentNeeds::Kind::skill && description->named_skill != needs->skill) {
            const std::string_view english = engine::weapon_skill_name(needs->skill);
            skill = name(std::u16string(english.begin(), english.end()));
        }
        if (!needs->fits) {
            // (The extra form has no row in the disc's table.)
            const int species = sys->players[std::size_t(player_)].stats.species;
            const auto extra = engine::extra_forms::short_name;
            form = name(species == engine::extra_forms::kuzuhamon ? std::u16string(extra.begin(), extra.end())
                                                                  : engine::decode_game_text(db->text("shinka", species, "NAME")));
        }
        const auto added = needs_text(*needs, description->named_skill, skill, form, shown(engine, *font, kNotFor));
        if (!added || missing_glyph(*font, added->text)) continue;

        const auto& line = lines_[used].get(*font, added->text);
        const float height = font->line_height > 0 ? font->line_height : 0.28f;
        // The person: the glyph cell's ink square, as in the atlas's cells.
        const auto digit = font->glyphs.find(u'0');
        const float cell = digit != font->glyphs.end() && digit->second.height > 0 ? digit->second.height : height;
        const float foot = digit != font->glyphs.end() ? digit->second.y_offset : 0.0f;
        const float unit = cell / float(StatAtlas::kCellHeight), square = unit * float(StatAtlas::kIconSize);
        const float person = added->person ? square + kPersonGap * height : 0.0f;
        const auto place = needs_place(*item.geometry, height, description->max_width, kGap * height + person + ink_width(line));
        if (!place) continue;

        engine::Vec4f colour{item.state.color.x, item.state.color.y, item.state.color.z, 1.0f}; // (the line's own grey and its alpha)
        if (added->missing) colour = {kNeedsMissing.x, kNeedsMissing.y, kNeedsMissing.z, 1.0f};
        // The game's text stands at alpha 0.8; the orange is full while the
        // line is, and fades with it.
        const auto finish = [&](engine::DrawItem out) {
            if (added->missing) {
                auto fade = item.state.modulate.value_or(engine::Vec4f{1, 1, 1, 1});
                fade.w *= std::min(1.0f, item.state.color.w / 0.8f);
                out.state.modulate = fade;
            }
            inserts.push_back({item.node, std::move(out)});
        };
        const std::uint64_t instance = 0x4E45454400 + used * 2; // ("NEED")
        const float x = place->x + kGap * height;
        if (added->person) {
            const float bottom = place->y + foot + unit * float(StatAtlas::kCellHeight - StatAtlas::kIconTop - StatAtlas::kIconSize);
            finish(panel_picture(item, {x, bottom, x + square, bottom + square}, StatIcon::person, colour, instance));
        }
        finish(panel_text(item, line, *font, x + person, place->y, 1.0f, colour, instance + 1));
        ++used;
    }
}

void ItemNeedsHud::reset() {
    rows_.clear();
    described_.clear();
    for (auto& line : lines_) line.clear();
    player_ = 0;
}

} // namespace dw4::game
