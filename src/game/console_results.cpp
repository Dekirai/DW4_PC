// The console F1 menu's results after a boss (docs/CONSOLE_MENU.md 5): the
// list since the program started and one result's table. (The PC's F1 menu
// has the same inside its tab Achievements, f1_results.cpp.)
#include "console_builder.hpp"

#include "hud_results.hpp"
#include "presence_data.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace dw4::game::console {
namespace {

// (The page's trail is asked by its id alone: the places of the pages listed.)
std::map<std::string, std::string>& places() {
    static std::map<std::string, std::string> all;
    return all;
}

ImU32 colour(InfoTone tone, float alpha) {
    const ImVec4 c = tone == InfoTone::normal ? ImVec4(0.93f, 0.94f, 0.96f, alpha) : tone == InfoTone::ok ? ImVec4(1.0f, 0.84f, 0.27f, alpha) // (the best: gold)
                                                                                                          : ImVec4(0.60f, 0.64f, 0.71f, alpha);
    return ImGui::ColorConvertFloat4ToU32(c);
}

// Text that ends at `right`, its line's middle at `middle`, `size` in the
// menu's units; smaller where it would be wider than `room` (pixels).
void to_edge(const RowSide& s, const std::string& text, float right, float middle, float size, InfoTone tone, float room = FLT_MAX) {
    ImVec2 wide = s.font->CalcTextSizeA(size * s.scale, FLT_MAX, 0.0f, text.c_str());
    if (wide.x > room) {
        size *= room / wide.x;
        wide = s.font->CalcTextSizeA(size * s.scale, FLT_MAX, 0.0f, text.c_str());
    }
    s.list->AddText(s.font, size * s.scale, ImVec2(right - wide.x, middle - wide.y * 0.5f), colour(tone, s.alpha), text.c_str());
}

// The three columns of a table's row, over its right side.
void columns(Row& row, std::array<InfoLine, 3> cells, float size) {
    row.side_width = 3 * 92;
    row.side = [cells = std::move(cells), size](const RowSide& s) {
        const float wide = (s.right - s.left) / 3.0f, middle = (s.top + s.bottom) * 0.5f;
        for (std::size_t i = 0; i < cells.size(); ++i) to_edge(s, cells[i].text, s.left + wide * float(i + 1), middle, size, cells[i].tone, wide - 8 * s.scale);
    };
}

void results_list(Builder& b) {
    b.section("Last results");
    b.page.rows.back().side = [](const RowSide& s) { to_edge(s, "since the program started", s.right, (s.top + s.bottom) * 0.5f, 15, InfoTone::dim); };
    const auto& all = results_shown(b.a.results);
    if (all.empty()) b.info(kNoResults);
    places().clear();
    for (const auto& result : all) {
        const std::string page = "run." + std::to_string(result.serial);
        places()[page] = result.title;
        Row& row = b.link("results." + page, result.title, page, results_line_text(result));
        row.side_width = 150;
        row.side = [time = results_time_text(result), start = std::string(run_start_text(result.start))](const RowSide& s) {
            const float middle = (s.top + s.bottom) * 0.5f, step = start.empty() ? 0 : 10 * s.scale;
            to_edge(s, time, s.right, middle - step, 19, InfoTone::normal);
            if (!start.empty()) to_edge(s, start, s.right, middle + step, 15, InfoTone::dim);
        };
    }
}

void results_table(Builder& b, const RunResult& result) {
    places()["run." + std::to_string(result.serial)] = result.title;
    const std::string start = run_start_text(result.start);
    b.info(std::string(difficulty_name(result.difficulty)) + (start.empty() ? "" : " - " + start), InfoTone::normal);
    b.page.rows.back().side_width = 170;
    b.page.rows.back().side = [time = "Time " + results_time_text(result)](const RowSide& s) {
        to_edge(s, time, s.right, (s.top + s.bottom) * 0.5f, 19, InfoTone::normal);
    };
    b.section(result.rows.size() == 1 ? "Player" : "Players");
    columns(b.page.rows.back(), {InfoLine{InfoTone::dim, "Damage"}, InfoLine{InfoTone::dim, "Defeated"}, InfoLine{InfoTone::dim, "Best hit"}}, 15);
    const auto best = run_best(result);
    for (std::size_t i = 0; i < result.rows.size(); ++i) {
        const auto& member = result.rows[i];
        const auto cell = [&](std::int64_t number, std::uint8_t gold) {
            return member.counted ? InfoLine{gold >> i & 1 ? InfoTone::ok : InfoTone::normal, run_number_text(number)} : InfoLine{InfoTone::dim, "-"};
        };
        Row& row = b.info(member.name, InfoTone::normal);
        columns(row, {cell(member.damage, best.damage), cell(member.defeated, best.defeated), cell(member.best_hit, best.best_hit)}, 19);
        // (The member's colour in the margin before the name.)
        row.side = [numbers = std::move(row.side), c = results_slot_colour(member.slot)](const RowSide& s) {
            numbers(s);
            const float middle = (s.top + s.bottom) * 0.5f, high = 9 * s.scale;
            s.list->AddRectFilled(ImVec2(s.label - 9 * s.scale, middle - high), ImVec2(s.label - 4 * s.scale, middle + high),
                                  ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], s.alpha)));
        };
    }
    if (const auto why = results_dash_text(result); !why.empty()) b.info(std::string(why));
}

} // namespace

void results_page(Builder& b, const std::string& sub) {
    if (sub.empty()) return results_list(b);
    const auto* result = is_results_page(sub) ? result_shown(b.a.results, std::uint32_t(std::strtoul(sub.c_str() + 4, nullptr, 10))) : nullptr;
    if (result) results_table(b, *result);
    else b.page.valid = false; // (the oldest one went when a new one came)
}

bool is_results_page(const std::string& id) { return id == "results" || id.rfind("run.", 0) == 0; }

std::string results_title(const std::string& id) {
    const auto place = places().find(id);
    return place == places().end() ? "Results" : place->second;
}

} // namespace dw4::game::console
