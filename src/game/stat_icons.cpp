#include "stat_icons.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/i18n/game_text.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace dw4::game {
namespace {

struct Box {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
};
Box quad_box(const engine::GeometryData& g, std::size_t quad) {
    Box box;
    for (std::size_t k = 0; k < 4; ++k) {
        const auto& p = g.positions[quad * 4 + k];
        box.x0 = std::min(box.x0, p.x), box.x1 = std::max(box.x1, p.x), box.y0 = std::min(box.y0, p.y), box.y1 = std::max(box.y1, p.y);
    }
    return box;
}

// layout_text's lines alone: four vertices and six indices per glyph, in
// text order (as layout_prompts asks).
std::size_t text_quads(const engine::GeometryData& g) {
    const std::size_t quads = g.positions.size() / 4;
    if (!quads || g.positions.size() % 4 != 0 || g.texcoords.size() != g.positions.size() * 2 || g.indices.size() != quads * 6) return 0;
    for (std::size_t q = 0; q < quads; ++q)
        if (g.indices[q * 6] != q * 4) return 0;
    return quads;
}

bool shows_glyph(const engine::GeometryData& g, std::size_t quad, const engine::Glyph& glyph) {
    float u0 = 1e9f, v0 = 1e9f, u1 = -1e9f, v1 = -1e9f;
    for (std::size_t k = 0; k < 4; ++k) {
        const float u = g.texcoords[(quad * 4 + k) * 2], v = g.texcoords[(quad * 4 + k) * 2 + 1];
        u0 = std::min(u0, u), u1 = std::max(u1, u), v0 = std::min(v0, v), v1 = std::max(v1, v);
    }
    constexpr float e = 1e-4f;
    return std::fabs(u0 - std::min(glyph.u0, glyph.u1)) < e && std::fabs(u1 - std::max(glyph.u0, glyph.u1)) < e &&
           std::fabs(v0 - std::min(glyph.v0, glyph.v1)) < e && std::fabs(v1 - std::max(glyph.v0, glyph.v1)) < e;
}

// The lines a player's own name stands in: a name is no label.
bool shows_player_name(std::string_view layer) { return layer == "STWINFONT02" || layer.starts_with("CHRSELFONT"); }

} // namespace

std::optional<StatIcon> stat_label_icon(std::u16string_view text) {
    // The whole text, letter for letter: "Speed " with a space is a help
    // topic and "Speed Core" a chip. HP and MP have both spellings on the
    // disc (the status window's and the Digi-Lab's).
    static constexpr std::pair<std::u16string_view, StatIcon> kLabels[] = {
        {u"Strength", StatIcon::strength},     {u"Defense", StatIcon::defense}, {u"Wisdom", StatIcon::wisdom},
        {u"Spirit", StatIcon::spirit},         {u"Speed", StatIcon::speed},     {u"BITS", StatIcon::bits},
        {u"Next Level", StatIcon::next_level}, {u"HP Max", StatIcon::max_hp},   {u"Max HP", StatIcon::max_hp},
        {u"MP Max", StatIcon::max_mp},         {u"Max MP", StatIcon::max_mp},
    };
    for (const auto& [label, icon] : kLabels)
        if (text == label) return icon;
    return std::nullopt;
}

std::optional<std::size_t> weapon_glyph_at(std::u16string_view text) {
    std::size_t at = !text.empty() && i18n::is_equip_marker(text.front()) ? 1 : 0;
    // (The loot box's result says how lucky the box was before the name.)
    for (const std::u16string_view luck : {u"Great!  ", u"Super!  "})
        if (text.starts_with(luck)) at = luck.size();
    if (text.size() <= at || text[at] != kWeaponGlyph) return std::nullopt;
    return at;
}

StatIconLayout layout_stat_icons(const engine::GeometryData& g, const engine::TextCtlManager::LineView& line, std::optional<StatIcon> weapon) {
    StatIconLayout out;
    const std::size_t quads = line.text ? text_quads(g) : 0;
    if (!quads) return out;
    const float z = g.positions.front().z;
    if (const auto at = weapon_glyph_at(*line.text)) {
        // The same cell, so nothing moves and every alignment holds.
        if (!weapon || *at >= quads) return out;
        const Box box = quad_box(g, *at);
        out.dropped = *at;
        out.pictures.push_back({box.x0, box.y0, box.x1, box.y1, z, *weapon});
        return out;
    }
    const auto icon = stat_label_icon(*line.text);
    if (!icon || line.align != 0) return out;
    float right = -1e9f, foot = 1e9f;
    for (std::size_t q = 0; q < quads; ++q) {
        const Box box = quad_box(g, q);
        right = std::max(right, box.x1), foot = std::min(foot, box.y0);
    }
    if (!(right + kStatIconAdvance <= line.max_width)) return out;
    // A glyph cell (20 of 22 texels of its advance, 27 high) as high as the
    // line, or as wide as its room; in the small font both are the same.
    const Box first = quad_box(g, 0);
    const float cell = first.y1 - first.y0;
    const float width = std::min(cell * 20.0f / 27.0f, kStatIconAdvance * 20.0f / 22.0f);
    const float height = width * 27.0f / 20.0f;
    const float y0 = foot + (cell - height) * 0.5f;
    out.shift = kStatIconAdvance;
    out.pictures.push_back({0, y0, width, y0 + height, z, *icon});
    return out;
}

bool WeaponNames::read(const engine::DatabaseManager& db) {
    icons_.clear();
    // (Whole columns: text() goes through the table again for every cell, and
    // this runs in the picture that shows the stage's first weapon name.)
    const auto models = db.texts("weapon", "MODEL"), names = db.texts("weapon", "NAME");
    for (std::size_t row = 0; row < std::min(models.size(), names.size()); ++row) {
        const int skill = db.number("weapon", int(row), "SKILL").value_or(-1);
        // (An unidentified weapon has no model and no skill: it keeps the disc's sword.)
        if (!models[row].starts_with("w_") || skill < 0) continue;
        add(engine::decode_game_text(names[row]), weapon_type_icon(models[row], skill));
    }
    return !icons_.empty();
}

void WeaponNames::add(std::u16string name, StatIcon icon) {
    if (!weapon_glyph_at(name)) return;
    const auto [entry, added] = icons_.try_emplace(std::move(name), icon);
    if (!added && entry->second != icon) entry->second.reset();
}

std::optional<StatIcon> WeaponNames::find(std::u16string_view text) const {
    const auto at = weapon_glyph_at(text);
    if (!at) return std::nullopt;
    text.remove_prefix(*at);
    // The longest name first: "Slash Sword" before "Slash".
    while (!text.empty()) {
        if (const auto found = icons_.find(text); found != icons_.end()) return found->second;
        const std::size_t space = text.rfind(u' ');
        if (space == std::u16string_view::npos) break;
        text = text.substr(0, space);
    }
    return std::nullopt;
}

void StatIcons::update(const engine::Engine* engine, bool on) {
    const void* catalog = engine ? static_cast<const void*>(engine->display_text()) : nullptr;
    if (engine != engine_) weapons_.clear();
    if (engine != engine_ || on != on_ || catalog != catalog_) ++generation_;
    engine_ = engine;
    catalog_ = catalog;
    on_ = on;
}

void StatIcons::reset() {
    weapons_.clear();
    ++generation_;
}

StatIconLayout StatIcons::layout(const engine::GeometryData& geometry) const {
    if (!active()) return {};
    const auto* text = engine_->get<engine::TextCtlManager>();
    const auto line = text ? text->line_of(&geometry) : std::nullopt;
    if (!line || !line->text || shows_player_name(line->layer)) return {};
    if (!weapon_glyph_at(*line->text)) return layout_stat_icons(geometry, *line, std::nullopt);
    if (weapons_.empty()) {
        const auto* db = engine_->get<engine::DatabaseManager>();
        if (!db || !weapons_.read(*db)) return {};
    }
    auto out = layout_stat_icons(geometry, *line, weapons_.find(*line->text));
    if (!out.dropped) return out;
    // The line may show a translation: the picture goes where the sword
    // stands in it, and nowhere when it has none.
    for (const char* name : {"MINIMUM", "NORMAL"}) {
        const auto* font = text->font(name);
        if (!font) continue;
        const auto glyph = font->glyphs.find(std::uint32_t(kWeaponGlyph));
        if (glyph == font->glyphs.end()) continue;
        if (shows_glyph(geometry, *out.dropped, glyph->second)) return out;
        for (std::size_t q = 0, quads = geometry.positions.size() / 4; q < quads; ++q) {
            if (!shows_glyph(geometry, q, glyph->second)) continue;
            const Box box = quad_box(geometry, q);
            auto& picture = out.pictures.front();
            picture.x0 = box.x0, picture.y0 = box.y0, picture.x1 = box.x1, picture.y1 = box.y1;
            out.dropped = q;
            return out;
        }
    }
    return {};
}

} // namespace dw4::game
