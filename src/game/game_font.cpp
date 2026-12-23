#include "game_font.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/i18n/game_text.hpp"

#include <algorithm>
#include <utility>

namespace dw4::game {

const engine::FontImage* game_font(const engine::Engine& engine) {
    const auto* text = engine.get<engine::TextCtlManager>();
    return text ? text->font("NORMAL") : nullptr;
}

std::optional<char16_t> missing_glyph(const engine::FontImage& font, std::u16string_view text) {
    for (const char16_t c : text)
        if (c != u'\n' && c != u'\r' && !font.glyphs.contains(std::uint32_t(c))) return c;
    return std::nullopt;
}

ShownName shown_weapon_name(const engine::Engine& engine, const engine::FontImage& font, std::u16string english) {
    ShownName name{std::move(english)};
    if (const auto* catalog = engine.display_text(); catalog && !name.text.empty())
        if (auto shown = catalog->resolve(name.text); shown && !missing_glyph(font, shown->text)) {
            name.text = std::move(shown->text);
            name.x_scale = shown->squeeze;
        }
    name.text.erase(0, std::min(name.text.find_first_not_of(u"\u2208 "), name.text.size()));
    return name;
}

float text_width(const engine::FontImage& font, std::u16string_view text) {
    std::vector<float> widths;
    (void)engine::layout_text(font, text, 0, 0.0f, 1.0f, &widths);
    return widths.empty() ? 0.0f : *std::max_element(widths.begin(), widths.end());
}

namespace {
constexpr float kMissingAdvance = 0.06f; // (layout_text's pen step for a character without a glyph)

const engine::Glyph* glyph_of(const engine::FontImage& font, char16_t c) {
    const auto found = font.glyphs.find(std::uint32_t(c));
    return found == font.glyphs.end() ? nullptr : &found->second;
}

TextQuad quad_of(const engine::Glyph& g, float x0, float y0, float x1, float y1, float v_cut = -1) {
    // (v_cut: the upper part only, from the top edge v1 down to v_cut.)
    TextQuad q;
    const float v_foot = v_cut >= 0 ? v_cut : g.v0;
    q.corner = {{{x0, y1}, {x1, y1}, {x1, y0}, {x0, y0}}};
    q.uv = {{{g.u0, g.v1}, {g.u1, g.v1}, {g.u1, v_foot}, {g.u0, v_foot}}};
    return q;
}

// The composed characters' advance and quads (the chat's '/' and ';').
float composed(const engine::FontImage& font, char16_t c, float pen, std::vector<TextQuad>* out) {
    if (c == u'/') {
        const auto* bar = glyph_of(font, u'|');
        if (!bar || bar->width <= 0 || bar->height <= 0) return -1;
        // The stroke leans by a third of its height over its whole height.
        const float lean = bar->height * 0.16f;
        const float x0 = pen + lean + bar->x_offset, x1 = x0 + bar->width;
        const float y0 = bar->y_offset, y1 = y0 + bar->height;
        if (out) {
            TextQuad q = quad_of(*bar, x0, y0, x1, y1);
            q.corner[0][0] += lean, q.corner[1][0] += lean; // top to the right
            q.corner[2][0] -= lean, q.corner[3][0] -= lean; // foot to the left
            out->push_back(q);
        }
        return bar->advance + 2 * lean;
    }
    if (c == u';') {
        const auto* colon = glyph_of(font, u':');
        const auto* comma = glyph_of(font, u',');
        if (!colon || !comma || colon->height <= 0 || comma->height <= 0) return -1;
        const float advance = std::max(colon->advance, comma->advance);
        if (out) {
            // The colon's upper half (its upper dot), the comma under it, both centred on the advance.
            const float cx = pen + advance * 0.5f;
            const float colon_x0 = cx - colon->width * 0.5f, comma_x0 = cx - comma->width * 0.5f;
            const float mid = colon->y_offset + colon->height * 0.5f;
            out->push_back(quad_of(*colon, colon_x0, mid, colon_x0 + colon->width, colon->y_offset + colon->height, (colon->v0 + colon->v1) * 0.5f));
            out->push_back(quad_of(*comma, comma_x0, comma->y_offset, comma_x0 + comma->width, comma->y_offset + comma->height));
        }
        return advance;
    }
    return -1;
}
} // namespace

TextRun overlay_text(const engine::FontImage& font, std::u16string_view text) {
    TextRun run;
    float pen = 0;
    for (const char16_t c : text) {
        run.first_quad.push_back(run.quads.size());
        if (const auto* g = glyph_of(font, c)) {
            if (g->width > 0 && g->height > 0) {
                const float x0 = pen + g->x_offset, y0 = g->y_offset;
                run.quads.push_back(quad_of(*g, x0, y0, x0 + g->width, y0 + g->height));
            }
            pen += g->advance;
            continue;
        }
        const float advance = composed(font, c, pen, &run.quads);
        pen += advance >= 0 ? advance : kMissingAdvance;
    }
    run.first_quad.push_back(run.quads.size());
    run.advance = pen;
    return run;
}

float overlay_advance(const engine::FontImage& font, std::u16string_view text) {
    float pen = 0;
    for (const char16_t c : text) {
        if (const auto* g = glyph_of(font, c)) {
            pen += g->advance;
            continue;
        }
        const float advance = composed(font, c, pen, nullptr);
        pen += advance >= 0 ? advance : kMissingAdvance;
    }
    return pen;
}

bool overlay_draws(const engine::FontImage& font, char16_t c) { return glyph_of(font, c) || composed(font, c, 0, nullptr) >= 0; }

const engine::GeometryData& GameTextLine::get(const engine::FontImage& font, std::u16string_view text, float x_scale) {
    if (geometry_ && !colored_ && font_ == &font && binding_ == font.binding.get() && text_ == text && x_scale_ == x_scale) return *geometry_;
    geometry_ = std::make_unique<engine::GeometryData>(engine::layout_text(font, text, 0, 0.0f, x_scale));
    geometry_->valid = true;
    font_ = &font;
    binding_ = font.binding.get();
    text_ = text;
    x_scale_ = x_scale;
    colored_ = false;
    return *geometry_;
}

const engine::GeometryData& GameTextLine::get(const engine::FontImage& font, std::u16string_view text, float x_scale, std::uint32_t top,
                                              std::uint32_t bottom) {
    if (geometry_ && colored_ && top_ == top && bottom_ == bottom && font_ == &font && binding_ == font.binding.get() && text_ == text &&
        x_scale_ == x_scale)
        return *geometry_;
    auto geometry = engine::layout_text(font, text, 0, 0.0f, x_scale);
    geometry.valid = true;
    // Quad k: (x0,y1) (x1,y1) (x1,y0) (x0,y0), y1 the upper edge.
    geometry.colors.resize(geometry.positions.size());
    for (std::size_t i = 0; i < geometry.colors.size(); ++i) geometry.colors[i] = i % 4 < 2 ? top : bottom;
    geometry_ = std::make_unique<engine::GeometryData>(std::move(geometry));
    font_ = &font;
    binding_ = font.binding.get();
    text_ = text;
    x_scale_ = x_scale;
    top_ = top;
    bottom_ = bottom;
    colored_ = true;
    return *geometry_;
}

} // namespace dw4::game
