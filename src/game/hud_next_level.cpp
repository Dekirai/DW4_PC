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
    const AddressKey seen(&font), binding(font.binding.get());
    if (checked_ != seen || checked_binding_ != binding) {
        checked_ = seen;
        checked_binding_ = binding;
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
        for (auto& line : prefixes_) line.clear();
        for (auto& line : punctuation_) line.clear();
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

namespace {
// The LVShape mesh also contains the portrait frame. Only its rotated
// label cell belongs on the new line. UVs stay relative to the original
// 32x32 panel, including for higher resolution replacement textures.
const engine::GeometryData& level_label() {
    static const auto label = [] {
        engine::GeometryData g;
        g.positions = {{0, 11.5f, 0}, {18, 11.5f, 0}, {18, 0, 0}, {0, 0, 0}};
        g.texcoords = {29.f/32, 21.f/32, 29.f/32, 1.f/32, 15.f/32, 1.f/32, 15.f/32, 21.f/32};
        g.indices = {0, 2, 1, 0, 3, 2};
        g.bounds_max = {18, 11.5f, 0};
        g.valid = true;
        return g;
    }();
    return label;
}

// lvnm uses ten 24-texel cells of num02's 256-texel strip. Reuse its
// binding below, independent of the current level and its leading blanks.
const engine::FontImage& level_digits() {
    static const auto digits = [] {
        engine::FontImage font;
        constexpr float cell = 24.0f / 256.0f;
        for (int d = 0; d < 10; ++d)
            font.glyphs[u'0' + d] = {8, 0, 0, 8, 12, float(d) * cell, 0, float(d + 1) * cell, 1};
        return font;
    }();
    return digits;
}
} // namespace

void NextLevelHud::panel_line(const engine::DrawItem& anchor, const engine::Attribute* panel, const engine::FontImage& font,
                             int slot, bool own, std::string_view amount, std::vector<HudInsert>& inserts) {
    const bool cap = amount == "----";
    const auto& word = prefixes_[own].get(font, own ? u"Own" : u"Next", 1.28f, look_.top, look_.bottom);
    const auto& colon = punctuation_[cap].get(font, cap ? u": ----" : u":", 1.15f, look_.top, look_.bottom);
    const float k = look_.scale();
    const float z = anchor.geometry->positions.front().z;
    const float text_y = look_.cap_top - look_.font_cap_top * k;
    const float base = look_.cap_top - look_.cap_height - 1.5f;
    float lv = 0;
    for (const auto& p : word.positions) lv = std::max(lv, p.x * k);
    lv += 3.5f;
    const float needed = lv + 25 + float(amount.size()) * 8;
    const float fit = std::min(1.0f, look_.max_width / needed);
    auto part = next_level_item(anchor, word, font, look_);
    auto put = [&](const engine::GeometryData& glyphs, const engine::Attribute* atlas, float x, float y, float scale) {
        part.geometry = &glyphs;
        part.state.texture = atlas;
        part.model = engine::scaling(scale * fit, scale, 1) * engine::translation(look_.left + x * fit, y, z) * anchor.model;
        ++part.instance;
        inserts.push_back({anchor.node, part});
    };
    // The panel has no other letters. Thicken the text font slightly so
    // that the prefix stays readable over a bright floor without the strip.
    put(word, font.binding.get(), 0, text_y, k);
    put(word, font.binding.get(), 0.5f, text_y, k);
    put(level_label(), panel, lv, base, 1);
    put(colon, font.binding.get(), lv + 19, text_y, k);
    if (!cap) {
        const auto& digits = amounts_[std::size_t(slot)].get(level_digits(), std::u16string(amount.begin(), amount.end()));
        put(digits, anchor.state.texture, lv + 25, base, 1);
    }
}

std::size_t NextLevelHud::collect(const engine::Engine& engine, const std::vector<engine::DrawItem>& in, std::vector<HudInsert>& inserts,
                                  bool next_lines) {
    const auto* font = game_font(engine);
    if (!font || !prepare(*font)) return 0;
    const auto* sys = engine.get<engine::GameSystem>();
    const auto* numbers = engine.get<engine::NumberCtrlManager>();
    if (!sys || !numbers) return 0;
    std::size_t count = 0;
    const float k = look_.scale();
    const auto atlas = [](const engine::DrawItem& item, std::string_view name) {
        const auto* texture = item.state.texture;
        return texture && texture->image && texture->image.str(22) == name;
    };
    const auto panel = std::find_if(in.begin(), in.end(), [&](const auto& item) {
        return item.node && item.node->name == "LVShape" && atlas(item, "stpnlwn01.png");
    });
    for (int slot = 0; slot < 4; ++slot) {
        const auto& player = sys->players[std::size_t(slot)];
        if (!player.joined || !player.stats.ready) continue;
        const std::string text = hud_level_line(player.stats, next_lines);
        if (text.empty()) continue;
        const engine::Node* node = numbers->geometry_node("lvnm", slot);
        if (!node) continue;
        const auto anchor = std::find_if(in.begin(), in.end(), [&](const engine::DrawItem& item) { return item.node == node; });
        if (anchor == in.end()) continue; // the level is not drawn: no line either
        ++count;
        if (panel != in.end() && atlas(*anchor, "num02.png") && anchor->geometry && !anchor->geometry->positions.empty()) {
            panel_line(*anchor, panel->state.texture, *font, slot, player.stats.lowered(),
                       std::string_view(text).substr(text.rfind(' ') + 1), inserts);
            continue;
        }
        // A custom HUD may lack one of the original sheets.
        auto& [wide, x_scale] = squeeze_[std::size_t(slot)];
        if (wide.size() != text.size() || !std::equal(text.begin(), text.end(), wide.begin())) {
            wide.assign(text.begin(), text.end());
            // A line wider than the panel's room is squeezed (layout_text's x_scale).
            const float width = text_width(*font, wide) * k;
            x_scale = width > look_.max_width ? look_.max_width / width : 1.0f;
        }
        const auto& line = lines_[std::size_t(slot)].get(*font, wide, x_scale, look_.top, look_.bottom);
        inserts.push_back({node, next_level_item(*anchor, line, *font, look_)});
    }
    return count;
}

bool NextLevelHud::add(const engine::Engine& engine, const std::vector<engine::DrawItem>& in, std::vector<engine::DrawItem>& out,
                       bool next_lines) {
    inserts_.clear();
    const bool placed = collect(engine, in, inserts_, next_lines) > 0 && insert_after_anchors(in, inserts_, out) > 0;
    if (engine.home_heap()) release_list(inserts_);
    return placed;
}

} // namespace dw4::game
