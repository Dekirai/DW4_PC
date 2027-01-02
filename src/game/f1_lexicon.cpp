#include "f1_lexicon.hpp"

#include "host_view.hpp"
#include "lexicon_loot.hpp"
#include "lexicon_texts.hpp"
#include "lexicon_view.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/randomizer_options.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <numbers>

namespace dw4::game {
namespace {

const ImVec4 kValue(0.55f, 0.80f, 1.0f, 1.0f);
const ImVec4 kCrown(0.96f, 0.80f, 0.36f, 1.0f);
const ImVec4 kWarn(1.0f, 0.75f, 0.4f, 1.0f);

ImU32 tint(int r, int g, int b, float alpha) { return IM_COL32(r, g, b, int(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f)); }

// A light in the middle of the tile that ends in a circle (vertex colours, no texture).
void glow(ImDrawList& draw, ImVec2 centre, float radius, int r, int g, int b, float alpha) {
    constexpr int n = 40;
    const ImVec2 uv = draw._Data->TexUvWhitePixel;
    const ImU32 inside = tint(r, g, b, alpha), outside = tint(r, g, b, 0);
    draw.PrimReserve(n * 3, n + 1);
    const auto base = ImDrawIdx(draw._VtxCurrentIdx);
    draw.PrimWriteVtx(centre, uv, inside);
    for (int i = 0; i < n; ++i) {
        const float a = 2.0f * std::numbers::pi_v<float> * float(i) / float(n);
        draw.PrimWriteVtx(ImVec2(centre.x + std::cos(a) * radius, centre.y + std::sin(a) * radius), uv, outside);
    }
    for (int i = 0; i < n; ++i) {
        draw.PrimWriteIdx(base);
        draw.PrimWriteIdx(ImDrawIdx(base + 1 + i));
        draw.PrimWriteIdx(ImDrawIdx(base + 1 + (i + 1) % n));
    }
}

// Words at the right edge of the tab's line at height `y` (window coordinates).
void right_text(ImDrawList& draw, float right, float y, float size, ImU32 col, const std::string& text) {
    ImFont* font = ImGui::GetFont();
    draw.AddText(font, size, ImVec2(right - font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x, y), col, text.c_str());
}

// The open entry of the tab, 0: the list; the row the list comes back to.
int g_open = 0;
int g_reveal = 0;
int g_place = -1, g_difficulty = 0;
bool g_opened = false; // just now: a controller's cursor goes to Back
bool g_inspecting = false;
LexiconEnemyChoice g_enemy;

bool can_inspect(const F1Actions& actions) {
    return actions.lexicon_inspect && actions.lexicon_inspect() && actions.engine && actions.lexicon_texts;
}

void inspect_button(const F1Actions& actions, int kind) {
    if (can_inspect(actions) && ImGui::Button("Enemy stats##lexicon")) {
        g_enemy = {};
        g_enemy.choose_kind(kind);
        g_inspecting = g_opened = true;
        ImGui::SetScrollY(0);
    }
}

void draw_list(F1Actions& actions, const AchievementProfile& book) {
    auto& order = lexicon_page_order();
    const auto list = lexicon_list(book, order);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(list.found.c_str());
    ImGui::SameLine(0, 0);
    ImGui::TextDisabled(" - %s", list.defeated.c_str());
    // The button takes the next order; its place does not depend on the word.
    float width = 0;
    for (const auto each : {LexiconOrder::story, LexiconOrder::name, LexiconOrder::most_defeated, LexiconOrder::not_found})
        width = std::max(width, ImGui::CalcTextSize(lexicon_order_text(each).c_str()).x);
    width += ImGui::GetStyle().FramePadding.x * 2.0f;
    ImGui::SameLine(std::max(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width, 0.0f));
    if (ImGui::Button((lexicon_order_text(order) + "###lexicon_order").c_str(), ImVec2(width, 0))) {
        order = lexicon_next_order(order);
        ImGui::SetScrollY(0.0f);
    }
    if (actions.lexicon_notes)
        for (const auto& note : actions.lexicon_notes()) {
            ImGui::PushStyleColor(ImGuiCol_Text, note.tone == InfoTone::warn ? kWarn : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s", note.text.c_str());
            ImGui::PopStyleColor();
        }
    inspect_button(actions, 0);
    ImGui::Spacing();
    ImFont* font = ImGui::GetFont();
    const float size = ImGui::GetFontSize(), small = size * 0.87f;
    const float picture = ui_px(50.0f), height = ui_px(56.0f), pad = ui_px(3.0f);
    for (const auto& row : list.rows) {
        if (g_reveal == row.kind && ImGui::GetIO().NavVisible) ImGui::SetKeyboardFocusHere();
        const bool clicked = ImGui::Selectable(("##lexicon" + std::to_string(row.kind)).c_str(), false, 0, ImVec2(0, height));
        if (g_reveal == row.kind) {
            ImGui::SetScrollHereY(0.5f);
            g_reveal = 0;
        }
        if (clicked && row.found) {
            g_open = row.kind;
            g_opened = true;
            ImGui::SetScrollY(0.0f);
        }
        if (!ImGui::IsItemVisible()) continue;
        const ImVec2 p0 = ImGui::GetItemRectMin(), p1 = ImGui::GetItemRectMax();
        ImDrawList& draw = *ImGui::GetWindowDrawList();
        LexiconFigure tile;
        tile.x0 = p0.x + pad, tile.y0 = (p0.y + p1.y - picture) * 0.5f;
        tile.x1 = tile.x0 + picture, tile.y1 = tile.y0 + picture;
        tile.rounding = ui_px(6.0f), tile.letter_size = size * 1.4f;
        tile.known = row.found, tile.letter = row.tile;
        if (row.found && actions.lexicon_pictures) tile.picture = actions.lexicon_pictures->small(row.kind);
        draw_lexicon_figure(draw, font, tile);
        const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text), dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
        const float x = tile.x1 + ui_px(10.0f), right = p1.x - ui_px(8.0f);
        const float gap = ui_px(4.0f), top = (p0.y + p1.y - size - gap - small) * 0.5f, below = top + size + gap;
        draw.AddText(font, size, ImVec2(x, top), row.found ? text : dim, row.name.c_str());
        draw.AddText(font, small, ImVec2(x, below), dim, row.place.c_str());
        if (row.unit.empty()) {
            right_text(draw, right, (p0.y + p1.y - small) * 0.5f, small, dim, row.count);
        } else {
            right_text(draw, right, top, size, ImGui::GetColorU32(kValue), row.count);
            right_text(draw, right, below, small, dim, row.unit);
        }
    }
    g_reveal = 0;
    if (!list.before.empty()) {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", list.before.c_str());
        ImGui::PopTextWrapPos();
    }
}

// Secondary labels are dim. Item names are the main text of a loot row.
void fact_line(const std::string& label, const std::string& value, const ImVec4& col, bool item = false) {
    if (item) ImGui::TextUnformatted(label.c_str());
    else ImGui::TextDisabled("%s", label.c_str());
    const float width = ImGui::CalcTextSize(value.c_str()).x;
    ImGui::SameLine();
    const float room = ImGui::GetContentRegionAvail().x;
    if (width > room) ImGui::NewLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(ImGui::GetContentRegionAvail().x - width, 0.0f));
    ImGui::TextColored(col, "%s", value.c_str());
}

void draw_enemy_stats(F1Actions& actions) {
    if (g_opened && ImGui::GetIO().NavVisible) ImGui::SetKeyboardFocusHere();
    g_opened = false;
    const bool keys = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsAnyItemActive();
    if (ImGui::Button("Back##lexicon") ||
        (keys && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)))) {
        g_inspecting = false;
        g_opened = true;
        return;
    }
    const auto page = actions.lexicon_texts().inspect(actions.engine(), g_enemy);
    const auto pick = [](const char* label, const auto& options, int index, auto choose) {
        if (std::size_t(index) >= options.size()) return;
        if (ImGui::BeginCombo(label, std::string(options[std::size_t(index)]).c_str())) {
            for (std::size_t i = 0; i < options.size(); ++i) {
                if (ImGui::Selectable(std::string(options[i]).c_str(), index == int(i))) choose(int(i));
                if (index == int(i)) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    };
    pick("Enemy", page.kinds, g_enemy.kind, [](int i) { g_enemy.choose_kind(i); });
    if (!page.places.empty()) {
        pick("Place", page.places, g_enemy.place, [](int i) { g_enemy.choose_place(i); });
        pick("Difficulty", kLexiconDifficulties, g_enemy.difficulty, [](int i) { g_enemy.choose_difficulty(i); });
        pick("Record", page.rows, g_enemy.row, [](int i) { g_enemy.row = i; });
    }
    if (!page.title.empty()) ImGui::SeparatorText(page.title.c_str());
    for (const auto& [label, value] : page.values) fact_line(label, value, kValue);
    ImGui::TextWrapped("%s", page.note.c_str());
}

void draw_loot(F1Actions& actions, const LexiconPage& page, const LexiconMetPlace& place, bool keys) {
    if (g_opened && ImGui::GetIO().NavVisible) ImGui::SetKeyboardFocusHere();
    g_opened = false;
    if (ImGui::Button("Back##loot") ||
        (keys && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)))) {
        g_place = -1;
        g_opened = true;
        ImGui::SetScrollY(0.0f);
        return;
    }
    ImGui::SameLine();
    ImGui::TextWrapped("%s - %s", page.name.c_str(), place.name.c_str());
    if (keys && ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) g_difficulty = place.step(g_difficulty, -1);
    if (keys && ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) g_difficulty = place.step(g_difficulty, 1);
    for (int i = 0; i < 4; ++i) {
        const auto d = std::size_t(i);
        const char* text = kLexiconDifficulties[d];
        const auto& style = ImGui::GetStyle();
        const float width = ImGui::CalcTextSize(text).x + style.FramePadding.x * 2;
        if (i && ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
            ImGui::SameLine();
        ImGui::BeginDisabled(!place.seen[d]);
        ImGui::PushStyleColor(ImGuiCol_Button, style.Colors[i == g_difficulty ? ImGuiCol_ButtonActive : ImGuiCol_Button]);
        if (ImGui::Button(text)) g_difficulty = i;
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
    }
    const auto* loot = actions.lexicon_texts && actions.engine ? actions.lexicon_texts().loot(actions.engine(), place.id) : nullptr;
    if (!loot || loot->failed) {
        ImGui::TextDisabled("%s", loot ? "Could not read the loot lists." : "Reading the loot lists...");
        return;
    }
    const auto& run = actions.engine().cheats().randomizer;
    if (const auto it = loot->elements.find(g_open); it != loot->elements.end()) {
        const auto& values = it->second;
        ImGui::SeparatorText("Elements");
        ImGui::TextWrapped("%s", (run.options & engine::randomizer::option::weak_points) ? kLexiconShuffled : kLexiconResists);
        for (std::size_t i = 0; i < values.names.size(); ++i) fact_line(values.names[i], values.resistance(i), kValue);
        fact_line("Least resistance", values.weakest(), kCrown);
    }
    const auto& summary = loot->for_kind(g_open, g_difficulty);
    if (summary.empty()) {
        ImGui::TextWrapped("%s", place.chests ? kLexiconChests : kLexiconNoDrops);
        return;
    }
    ImGui::SeparatorText("Loot");
    ImGui::TextWrapped("%s", run.drops() ? kLexiconMixedDrops : kLexiconBaseDrops);
    static int party = 0, table = 0;
    constexpr const char* choices[] = {"Overview", "1 player", "2 players", "3 players", "4 players"};
    if (ImGui::Combo("Drop rates", &party, choices, 5)) table = 0;
    const auto& variants = loot->variants(g_open, g_difficulty, party);
    if (party && variants.empty()) {
        ImGui::TextWrapped("%s", kLexiconNoDrops);
        return;
    }
    if (party) {
        table = std::clamp(table, 0, int(variants.size()) - 1);
        if (ImGui::BeginCombo("Wave", variants[std::size_t(table)].label(std::size_t(table)).c_str())) {
            for (std::size_t i = 0; i < variants.size(); ++i)
                if (ImGui::Selectable(variants[i].label(i).c_str(), int(i) == table)) table = int(i);
            ImGui::EndCombo();
        }
        ImGui::TextWrapped("%s", kLexiconRolls);
    }
    const auto& rows = party ? variants[std::size_t(table)].items : summary;
    if (rows.empty()) ImGui::TextWrapped("%s", kLexiconNoDrops);
    std::string group;
    for (const auto& item : rows) {
        if (item.group != group) {
            group = item.group;
            ImGui::SeparatorText(group.c_str());
        }
        fact_line(item.menu_name() + (!party && item.last ? " (last in wave)" : ""), party ? item.odds() : item.band,
                  item.band == "always" ? kCrown : kValue, true);
    }
}

void draw_entry(F1Actions& actions, const LexiconPage& page) {
    const int kind = g_open;
    const bool keys = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsAnyItemActive();
    if (g_place >= 0) {
        for (const auto& place : page.places)
            if (place.id == g_place && place.locked.empty() && place.seen[std::size_t(g_difficulty)])
                return draw_loot(actions, page, place, keys);
        g_place = -1; // the current book has no such list
    }
    if (g_opened && ImGui::GetIO().NavVisible) ImGui::SetKeyboardFocusHere();
    g_opened = false;
    bool back = ImGui::Button("Back##lexicon");
    back |= keys && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    if (page.next) {
        ImGui::SameLine();
        if (ImGui::Button("Previous##lexicon")) g_open = page.previous;
        ImGui::SameLine();
        if (ImGui::Button("Next##lexicon")) g_open = page.next;
    }
    if (back) {
        g_reveal = kind;
        g_open = 0;
    }
    ImGui::Spacing();
    // The figure, and what there is to say beside it.
    const float room = ImGui::GetContentRegionAvail().x;
    const float width = std::min(ui_px(195.0f), room * 0.42f), height = width * 217.0f / 195.0f;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    LexiconFigure figure;
    figure.x0 = at.x, figure.y0 = at.y, figure.x1 = at.x + width, figure.y1 = at.y + height;
    figure.rounding = ui_px(6.0f), figure.letter_size = ImGui::GetFontSize() * 4.0f;
    figure.frame = true;
    figure.letter = page.tile;
    if (actions.lexicon_pictures) figure.picture = actions.lexicon_pictures->large(kind, int(width), int(height));
    draw_lexicon_figure(*ImGui::GetWindowDrawList(), ImGui::GetFont(), figure);
    ImGui::Dummy(ImVec2(width, height));
    ImGui::SameLine(0, ui_px(14.0f));
    ImGui::BeginGroup();
    const LexiconText* text = actions.lexicon_texts && actions.engine ? actions.lexicon_texts().of(actions.engine(), kind) : nullptr;
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.3f);
    ImGui::TextUnformatted(page.name.c_str());
    ImGui::PopFont();
    if (text) {
        ImGui::PushTextWrapPos(0.0f);
        if (!text->type.empty()) ImGui::TextColored(kValue, "%s", one_paragraph(text->type).c_str());
        if (!text->description.empty()) ImGui::TextDisabled("%s", one_paragraph(text->description).c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Separator();
    if (text && !text->attack.empty()) fact_line("Attack", one_paragraph(text->attack), ImGui::GetStyleColorVec4(ImGuiCol_Text));
    for (const auto& fact : page.facts)
        fact_line(fact.label, fact.value,
                  fact.look == LexiconFact::Look::count   ? kValue
                  : fact.look == LexiconFact::Look::crown ? kCrown
                                                          : ImGui::GetStyleColorVec4(ImGuiCol_Text));
    ImGui::EndGroup();
    inspect_button(actions, kind);
    ImGui::SeparatorText("Places and loot");
    for (const auto& place : page.places) {
        ImGui::PushID(place.id);
        ImGui::BeginDisabled(!place.locked.empty());
        if (ImGui::Button(place.name.c_str())) {
            g_place = place.id;
            g_difficulty = place.step(-1, 1);
            g_opened = true;
            ImGui::SetScrollY(0.0f);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        fact_line(place.region, place.difficulties, kValue);
        if (!place.locked.empty()) ImGui::TextDisabled("%s", place.locked.c_str());
        ImGui::PopID();
    }
    if (!page.unknown.empty()) ImGui::TextDisabled("%s", page.unknown.c_str());
}

} // namespace

void draw_lexicon_figure(ImDrawList& draw, ImFont* font, const LexiconFigure& f) {
    const ImVec2 p0(f.x0, f.y0), p1(f.x1, f.y1);
    const float width = f.x1 - f.x0, height = f.y1 - f.y0;
    if (width <= 0 || height <= 0) return;
    draw.AddRectFilled(p0, p1, tint(17, 24, 38, f.alpha), f.rounding);
    // (The light is wider than the tile; its circle ends before the round corners.)
    draw.PushClipRect(p0, p1, true);
    const float radius = 0.62f * std::min(width, height);
    if (f.known) glow(draw, ImVec2(f.x0 + width * 0.5f, f.y0 + height * (f.frame ? 0.59f : 0.5f)), radius, 48, 79, 123, f.alpha);
    else glow(draw, ImVec2(f.x0 + width * 0.5f, f.y0 + height * 0.5f), radius, 30, 39, 55, f.alpha);
    draw.PopClipRect();
    if (f.picture && f.picture->texture && f.picture->width > 0 && f.picture->height > 0) {
        const auto& p = *f.picture;
        const float scale = std::min(width / float(p.width), height / float(p.height));
        const float w = float(p.width) * scale, h = float(p.height) * scale;
        const ImVec2 a(f.x0 + (width - w) * 0.5f, f.y0 + (height - h) * 0.5f), b(a.x + w, a.y + h);
        draw.AddImageRounded(ImTextureRef(ImTextureID(static_cast<std::uintptr_t>(p.texture))), a, b, ImVec2(p.u0, p.v0), ImVec2(p.u1, p.v1),
                             tint(255, 255, 255, f.alpha), f.rounding);
    } else if (!f.letter.empty()) {
        const ImVec2 size = font->CalcTextSizeA(f.letter_size, FLT_MAX, 0.0f, f.letter.c_str());
        draw.AddText(font, f.letter_size, ImVec2((f.x0 + f.x1 - size.x) * 0.5f, (f.y0 + f.y1 - size.y) * 0.5f),
                     f.known ? tint(140, 204, 255, 0.75f * f.alpha) : tint(110, 118, 132, f.alpha), f.letter.c_str());
    }
    if (f.frame) draw.AddRect(p0, p1, tint(255, 255, 255, 0.14f * f.alpha), f.rounding);
}

void draw_lexicon_tab(HostView& view, F1Actions& actions, int flags) {
    if (!actions.lexicon_book) return;
    if (!ImGui::BeginTabItem("Lexicon", nullptr, flags)) return;
    // (A test run's DW4_MENU_SECTION=kind.NN opens an entry.)
    if (view.menu_section.rfind("kind.", 0) == 0) {
        g_open = std::atoi(view.menu_section.c_str() + 5);
        g_place = -1;
        view.menu_section.clear();
    }
    const auto& book = actions.lexicon_book();
    const auto page = g_open ? lexicon_entry_page(book, g_open, lexicon_page_order()) : LexiconPage{};
    if (!can_inspect(actions)) g_inspecting = false;
    if (g_inspecting) {
        draw_enemy_stats(actions);
    } else if (page.found) {
        draw_entry(actions, page);
    } else {
        // (Another book: the online account's, with the entry not in it.)
        g_open = 0;
        g_place = -1;
        draw_list(actions, book);
    }
    ImGui::EndTabItem();
}

} // namespace dw4::game
