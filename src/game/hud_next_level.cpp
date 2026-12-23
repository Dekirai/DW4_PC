#include "hud_next_level.hpp"

#include "online/level_sync_text.hpp"

#include "dw4/engine/level_sync.hpp"
#include "dw4/engine/math.hpp"

#include <algorithm>
#include <cstdio>

namespace dw4::game {

std::string next_level_amount(const engine::GameSystem::Stats& stats) {
    if (stats.level >= 999) return "----";
    const int next = stats.next_exp - stats.exp;
    return next >= 0 ? std::to_string(next) : "0";
}

std::string next_level_text(const engine::GameSystem::Stats& stats) { return "Next LV: " + next_level_amount(stats); }

std::string hud_level_line(const engine::GameSystem::Stats& stats, bool next_lines) {
    if (stats.lowered()) return "Own LV: " + std::to_string(stats.level);
    return next_lines ? next_level_text(stats) : std::string();
}

bool any_player_lowered(const engine::Engine& engine) {
    const auto* sys = engine.get<engine::GameSystem>();
    return sys && std::any_of(sys->players.begin(), sys->players.end(),
                              [](const auto& player) { return player.joined && player.stats.ready && player.stats.lowered(); });
}

std::string level_sync_line(const engine::DatabaseManager* db, const engine::GameSystem::PlayerSlot& player) {
    const auto& stats = player.stats;
    if (stats.lowered()) return plays_at_text(stats.level_cap) + " (own level " + std::to_string(stats.level) + ")";
    if (db && engine::items_count_less(*db, player)) return items_cap_text(stats.grade_cap, true);
    return {};
}

MenuFoot menu_foot(float window_w, float window_h) {
    const float picture_w = std::min(window_w, window_h * 4.0f / 3.0f), picture_h = picture_w * 3.0f / 4.0f;
    MenuFoot foot;
    foot.top = (window_h - picture_h) * 0.5f + picture_h * kHelpStripEnd;
    foot.height = window_h - foot.top;
    foot.width = picture_w;
    return foot;
}

MenuFootFit fit_menu_foot(const MenuFoot& foot, float pad, TextSize two, TextSize one) {
    const float least = pad * 0.25f;
    MenuFootFit fit;
    fit.two_lines = two.w > 0 && two.h + 2 * least <= foot.height && two.w + 2 * pad <= foot.width;
    TextSize text = fit.two_lines ? two : one;
    if (!fit.two_lines && one.w > 0 && one.h > 0)
        fit.font = std::clamp(std::min((foot.width - 2 * pad) / one.w, (foot.height - 2 * least) / one.h), 0.1f, 1.0f);
    text.h *= fit.font;
    fit.pad_y = std::clamp((foot.height - text.h) * 0.5f, least, pad);
    fit.top = foot.top + std::clamp((foot.height - text.h) * 0.5f - fit.pad_y, 0.0f, pad);
    return fit;
}

std::size_t insert_after_anchors(const std::vector<engine::DrawItem>& in, const std::vector<HudInsert>& inserts,
                                 std::vector<engine::DrawItem>& out) {
    out.clear();
    out.reserve(in.size() + inserts.size());
    std::vector<bool> placed(inserts.size(), false);
    std::size_t count = 0;
    for (const auto& item : in) {
        out.push_back(item);
        if (!item.node) continue;
        for (std::size_t i = 0; i < inserts.size(); ++i) {
            if (placed[i] || inserts[i].anchor != item.node) continue;
            out.push_back(inserts[i].item);
            placed[i] = true;
            ++count;
        }
    }
    return count;
}

float NextLevelLook::scale() const {
    const float height = font_cap_top - font_cap_bottom;
    return height > 0 ? cap_height / height : 0.0f;
}

engine::DrawItem next_level_item(const engine::DrawItem& anchor, const engine::GeometryData& line, const engine::FontImage& font,
                                 const NextLevelLook& look) {
    engine::DrawItem item = anchor;
    item.geometry = &line;
    item.palette.reset();
    // The digits' depth in the panel (their quads' z), the capitals' top at
    // look.cap_top, the line's start at look.left.
    const float z = anchor.geometry && !anchor.geometry->positions.empty() ? anchor.geometry->positions.front().z : 0.0f;
    const float k = look.scale();
    item.model = engine::scaling(k, k, 1.0f) * engine::translation(look.left, look.cap_top - look.font_cap_top * k, z) * anchor.model;
    auto& s = item.state;
    s.texture = font.binding.get();
    s.texture_enabled = true;
    s.texture_forced = false;
    s.texture_matrix.reset();
    s.texcoord_source = 0;
    s.lighting = false;
    s.cull_enabled = false; // (the game's own text lines draw both faces)
    s.vertex_blend = false;
    s.color = {1, 1, 1, 1};
    // The panel's fade: the digits' runtime colour and material alpha.
    engine::Vec4f fade = anchor.state.modulate.value_or(engine::Vec4f{1, 1, 1, 1});
    fade.w *= anchor.state.color.w;
    s.modulate = fade;
    item.instance = anchor.instance ^ 0x4E4C564C494E45ull; // its own placement for smooth motion ("NLVLINE")
    return item;
}

bool NextLevelHud::prepare(const engine::FontImage& font) {
    if (checked_ != &font || checked_binding_ != font.binding.get()) {
        checked_ = &font;
        checked_binding_ = font.binding.get();
        missing_ = missing_glyph(font, kNextLevelGlyphs);
        if (missing_) std::fprintf(stderr, "Next LV: the game font has no glyph for U+%04X, the line is not drawn\n", unsigned(*missing_));
        // The capitals' box from the 'L' cell (NL1: font00's ink in its
        // cells; a texture pack's larger font keeps the cells' proportions).
        if (const auto found = font.glyphs.find(u'L'); found != font.glyphs.end()) {
            const auto& g = found->second;
            look_.font_cap_top = g.y_offset + g.height * kCapTop;
            look_.font_cap_bottom = g.y_offset + g.height * kCapBottom;
        }
        for (auto& line : lines_) line.clear();
        for (auto& entry : squeeze_) entry = {};
    }
    return !missing_ && font.binding && look_.scale() > 0;
}

std::optional<char16_t> NextLevelHud::missing(const engine::Engine& engine) {
    const auto* font = game_font(engine);
    if (!font) return std::nullopt;
    (void)prepare(*font);
    return missing_;
}

bool NextLevelHud::add(const engine::Engine& engine, const std::vector<engine::DrawItem>& in, std::vector<engine::DrawItem>& out, bool next_lines) {
    const auto* font = game_font(engine);
    if (!font || !prepare(*font)) return false;
    const auto* sys = engine.get<engine::GameSystem>();
    const auto* numbers = engine.get<engine::NumberCtrlManager>();
    if (!sys || !numbers) return false;
    inserts_.clear();
    const float k = look_.scale();
    for (int slot = 0; slot < 4; ++slot) {
        const auto& player = sys->players[std::size_t(slot)];
        if (!player.joined || !player.stats.ready) continue;
        const std::string text = hud_level_line(player.stats, next_lines);
        if (text.empty()) continue;
        const engine::Node* node = numbers->geometry_node("lvnm", slot);
        if (!node) continue;
        const auto anchor = std::find_if(in.begin(), in.end(), [&](const engine::DrawItem& item) { return item.node == node; });
        if (anchor == in.end()) continue; // the level is not drawn: no line either
        auto& [wide, x_scale] = squeeze_[std::size_t(slot)];
        if (wide.size() != text.size() || !std::equal(text.begin(), text.end(), wide.begin())) {
            wide.assign(text.begin(), text.end());
            // A line wider than the panel's room is squeezed (layout_text's x_scale).
            const float width = text_width(*font, wide) * k;
            x_scale = width > look_.max_width ? look_.max_width / width : 1.0f;
        }
        const auto& line = lines_[std::size_t(slot)].get(*font, wide, x_scale, look_.top, look_.bottom);
        inserts_.push_back({node, next_level_item(*anchor, line, *font, look_)});
    }
    if (inserts_.empty()) return false;
    return insert_after_anchors(in, inserts_, out) > 0;
}

} // namespace dw4::game
