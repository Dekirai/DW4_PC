#pragma once

// A few right-aligned columns beside the game's own item or technique name.
// Work in the name's local units so a translated name, a split screen and
// the opening and closing animation all keep their placement.
#include "address_key.hpp"
#include "game_font.hpp"
#include "hud_insert.hpp"
#include "hud_panel_items.hpp"

#include "dw4/engine/engine.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <string>

namespace dw4::game::value_line {

using Columns = std::array<std::string, 3>;
inline constexpr float min_caption = 0.74f;
inline constexpr float min_value = 0.65f;

inline float ink_width(const engine::GeometryData& geometry) {
    float right = 0;
    for (const auto& p : geometry.positions) right = std::max(right, p.x);
    return right;
}

// The menu fonts can lack '/' and '%'. Reserve one digit for either:
// the font's upright stroke, tilted, and for '%' two little zeroes.
// Compose in the same mesh so the field stays a single measured column.
struct Column {
    AddressKey face, binding;
    std::u16string key;
    std::unique_ptr<engine::GeometryData> mesh;

    const engine::GeometryData* get(const engine::FontImage& font, std::u16string_view text) {
        if (mesh && face == AddressKey(&font) && binding == AddressKey(font.binding.get()) && key == text) return mesh.get();
        std::u16string plain(text);
        const auto pos = plain.find_first_of(u"/%");
        const bool compose = pos != plain.npos && !font.glyphs.contains(plain[pos]);
        if (compose) plain[pos] = u'0';
        if (missing_glyph(font, plain)) return nullptr;
        auto out = std::make_unique<engine::GeometryData>(engine::layout_text(font, plain, 0, 0.0f));
        if (compose) {
            // The suffix is all digits (rank) or empty (chance). Count
            // from the end since the prefix can have a zero-ink space.
            const auto stroke = overlay_text(font, font.glyphs.contains(u'|') ? u"|" : u"I");
            const auto count = text.size() - pos;
            if (stroke.quads.empty() || count > out->positions.size() / 4) return nullptr;
            const auto start = out->positions.size() - count * 4;
            const auto top = out->positions[start];
            const float w = out->positions[start + 1].x - top.x;
            const float h = top.y - out->positions[start + 3].y;
            if (text[pos] == u'%') {
                for (const float offset : {0.0f, 0.62f}) {
                    const auto base = std::uint32_t(out->positions.size());
                    for (std::size_t v = start; v < start + 4; ++v) {
                        auto point = out->positions[v];
                        point.x = top.x + w * offset + (point.x - top.x) * 0.38f;
                        point.y = top.y - h * offset + (point.y - top.y) * 0.38f;
                        out->positions.push_back(point);
                        out->texcoords.insert(out->texcoords.end(), {out->texcoords[2 * v], out->texcoords[2 * v + 1]});
                    }
                    out->indices.insert(out->indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
                }
            }
            constexpr float x[] = {0.74f, 1, 0.26f, 0};
            for (std::size_t j = 0; j < 4; ++j) {
                out->positions[start + j].x = top.x + x[j] * w;
                const auto& uv = stroke.quads.front().uv[j];
                out->texcoords[2 * (start + j)] = uv[0];
                out->texcoords[2 * (start + j) + 1] = uv[1];
            }
        }
        face = AddressKey(&font);
        binding = AddressKey(font.binding.get());
        key = text;
        mesh = std::move(out);
        return mesh.get();
    }
};

struct Cache {
    std::array<Column, 3> columns;
    std::uint64_t serial{};
    float space{};
    std::unique_ptr<engine::GeometryData> caption;

    // Keep the first glyphs and the end (often the distinguishing digit
    // or suffix). Work on the actual displayed quads, including translations,
    // instead of laying out the untranslated source text again.
    const engine::GeometryData* shortened(const engine::GeometryData& source, const engine::FontImage& font, float width) {
        if (serial == source.serial.value && space == width) return caption.get();
        serial = source.serial.value;
        space = width;
        caption.reset();
        const auto n = source.positions.size();
        if (n < 12 || n % 4 || source.texcoords.size() != n * 2) return nullptr;
        const auto dots = engine::layout_text(font, u"..", 0, 0.0f);
        if (dots.positions.empty()) return nullptr;
        const float gap = font.line_height * 0.08f;
        const float mark = ink_width(dots) + 2 * gap;
        std::size_t tail = n - 8;
        const float end = ink_width(source);
        while (tail < n && source.positions[1].x + mark + end - source.positions[tail].x > width) tail += 4;
        const float suffix = tail < n ? end - source.positions[tail].x : 0;
        std::size_t keep = 0;
        while (keep < tail && source.positions[keep + 1].x + mark + suffix <= width) keep += 4;
        if (!keep) return nullptr;
        auto out = std::make_unique<engine::GeometryData>();
        auto add = [&](const engine::GeometryData& run, std::size_t first, std::size_t last, float shift) {
            for (std::size_t i = first; i < last; i += 4) {
                const auto base = std::uint32_t(out->positions.size());
                for (std::size_t v = i; v < i + 4; ++v) {
                    auto point = run.positions[v];
                    point.x += shift;
                    out->positions.push_back(point);
                    out->texcoords.insert(out->texcoords.end(), {run.texcoords[2 * v], run.texcoords[2 * v + 1]});
                }
                out->indices.insert(out->indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
            }
        };
        add(source, 0, keep, 0);
        const float prefix = source.positions[keep - 3].x;
        add(dots, 0, dots.positions.size(), prefix + gap);
        if (tail < n) add(source, tail, n, prefix + mark - source.positions[tail].x);
        out->bounds_min = source.bounds_min;
        out->bounds_max = source.bounds_max;
        out->bounds_max.x = ink_width(*out);
        out->valid = true;
        caption = std::move(out);
        return caption.get();
    }
};

template<class Visit>
void names(const HudContext& hud, Visit visit) {
    const auto* text = hud.engine.get<engine::TextCtlManager>();
    if (!text) return;
    const auto* normal = text->font("NORMAL");
    const auto* small = text->font("MINIMUM");
    for (const auto& item : hud.items) {
        if (!item.node || !item.geometry || !item.state.texture) continue;
        const auto* font = normal && normal->binding.get() == item.state.texture ? normal : small;
        if (!font || font->binding.get() != item.state.texture) continue;
        const auto line = text->line_of(item.geometry);
        if (line && line->text && !line->text->empty()) visit(item, *font, *line);
    }
}

inline void append(const engine::DrawItem& name, const engine::FontImage& font, const Columns& columns,
                   const std::array<float, 3>& widths, float field, bool ground, Cache& cache,
                   std::uint64_t id, std::vector<HudInsert>& inserts) {
    const float h = font.line_height > 0 ? font.line_height : 0.28f;
    const float ink = ink_width(*name.geometry);
    constexpr float scale = 0.82f;
    const float gap = 0.14f * h;
    std::array<const engine::GeometryData*, 3> geometry{};
    std::array<float, 3> spans{}, minimum{}, ideal{};
    float narrow = 0, total = 0;
    for (std::size_t i = 0; i < columns.size(); ++i) {
        const auto& text = columns[i];
        if (text.empty()) continue;
        const std::u16string wide(text.begin(), text.end());
        geometry[i] = cache.columns[i].get(font, wide);
        if (!geometry[i]) continue;
        spans[i] = ink_width(*geometry[i]);
        if (spans[i] <= 0) continue;
        minimum[i] = spans[i] * min_value + gap;
        ideal[i] = ground ? spans[i] * scale + 2 * gap : std::max(minimum[i], widths[i] * h);
        narrow += minimum[i];
        total += ideal[i];
    }
    if (total <= 0) return;
    // STWINFONT14 is just 1.68 units wide. Give up column padding before
    // abbreviating a long name. Leave the game's separate price or F alone.
    const float end = ground ? ink + total : (field > 0 ? field : 16.0f * h) - gap;
    if (end <= narrow) return;
    const float room = end - ink * 0.90f;
    const float fit = ground || room >= total ? 1.0f : room <= narrow ? 0.0f : (room - narrow) / (total - narrow);
    float x = end - (narrow + (total - narrow) * fit);
    const auto first = inserts.size();
    float caption_scale = 1.0f;
    const engine::GeometryData* shortened = nullptr;
    if (!ground && ink > x) {
        if (ink * min_caption > x + 0.0001f) {
            shortened = cache.shortened(*name.geometry, font, x / min_caption);
            if (!shortened) return;
        }
        const float width = shortened ? ink_width(*shortened) : ink;
        caption_scale = std::clamp(x / width, min_caption, 1.0f);
    }
    for (std::size_t i = 0; i < geometry.size(); ++i) {
        if (!geometry[i] || spans[i] <= 0) continue;
        const float space = minimum[i] + (ideal[i] - minimum[i]) * fit;
        const float horizontal = std::min(scale, (space - gap) / spans[i]);
        x += space;
        const float left = x - spans[i] * horizontal;
        const auto colour = i == 2 ? engine::Vec4f{1, 0.88f, 0.55f, 1} : engine::Vec4f{0.78f, 0.95f, 1, 1};
        auto out = panel_text(name, *geometry[i], font, left, h * 0.06f, scale, colour, id + i);
        out.model = engine::scaling(horizontal / scale, 1, 1) * out.model;
        inserts.push_back({name.node, std::move(out)});
    }
    if (first < inserts.size()) {
        inserts[first].anchor_scale = caption_scale;
        inserts[first].short_caption = shortened;
    }
}
} // namespace dw4::game::value_line
