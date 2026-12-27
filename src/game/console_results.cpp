// The console F1 menu's results after a boss (docs/CONSOLE_MENU.md 5): the
// list since the program started and one result's table. (The PC's F1 menu
// has the same inside its tab Achievements, f1_results.cpp.)
#include "console_builder.hpp"

#include "best_times.hpp"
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

// The columns of a table's row (each `unit` wide), over its right side. A
// narrow screen gives them less: then all are as small as `usual` needs it.
template <std::size_t Count> void columns(Row& row, std::array<InfoLine, Count> cells, float size, float unit = 92, const char* usual = "") {
    row.side_width = float(Count) * unit;
    row.side = [cells = std::move(cells), size, usual](const RowSide& s) {
        const float wide = (s.right - s.left) / float(Count), room = wide - 8 * s.scale, middle = (s.top + s.bottom) * 0.5f;
        const float needs = s.font->CalcTextSizeA(size * s.scale, FLT_MAX, 0.0f, usual).x;
        const float fits = needs > room ? size * room / needs : size;
        for (std::size_t i = 0; i < cells.size(); ++i) to_edge(s, cells[i].text, s.left + wide * float(i + 1), middle, fits, cells[i].tone, room);
    };
}

// The fastest whole runs, a row for each dungeon and difficulty.
void best_times_list(Builder& b) {
    const auto lines = best_times_shown(b.a.achievements, b.a.results);
    constexpr float unit = 80;
    b.section("Best times on this device");
    b.info(lines.empty() ? kNoBestTimes : kBestTimesAbout);
    if (lines.empty()) return;
    std::array<InfoLine, 4> cells;
    int group = 0;
    for (const auto& line : lines) {
        if (group != line.rules) {
            group = line.rules;
            b.section(best_times_group(group));
            for (int players = 1; players <= 4; ++players) cells[std::size_t(players - 1)] = {InfoTone::dim, best_times_column(players)};
            columns(b.page.rows.back(), cells, 15, unit, best_times_column(4));
        }
        for (int players = 1; players <= 4; ++players) {
            const auto place = std::size_t(players - 1);
            cells[place] = {line.fresh[place] ? InfoTone::ok : line.times[place] ? InfoTone::normal : InfoTone::dim, best_times_text(line, players)};
        }
        // (An entry: the cursor goes down the list, and the page with it.)
        const std::string prefix = group == kOriginalRunRules ? "best.v1." : "best.";
        Row& row = b.add(RowKind::entry, prefix + line.dungeon + '.' + std::to_string(line.difficulty) + (line.randomizer ? ".random" : ""), line.place);
        row.desc = best_times_line_text(line);
        row.no_ok = true;
        columns(row, cells, 19, unit, "12:34.5");
    }
}

void results_list(Builder& b) {
    b.section("Last results");
    const auto& all = results_shown(b.a.results);
    b.info(all.empty() ? kNoResults : "Since the program started.");
    places().clear();
    for (const auto& result : all) {
        const std::string page = "run." + std::to_string(result.serial);
        places()[page] = result.title;
        Row& row = b.link("results." + page, result.title, page, results_line_text(result));
        row.side_width = 150;
        const bool best = result.new_best > 0;
        row.side = [best, time = results_time_text(result), start = std::string(best ? "New best!" : run_start_text(result.start))](const RowSide& s) {
            const float middle = (s.top + s.bottom) * 0.5f, step = start.empty() ? 0 : 10 * s.scale;
            to_edge(s, time, s.right, middle - step, 19, InfoTone::normal);
            if (!start.empty()) to_edge(s, start, s.right, middle + step, 15, best ? InfoTone::ok : InfoTone::dim);
        };
    }
    best_times_list(b);
}

void results_table(Builder& b, const RunResult& result) {
    places()["run." + std::to_string(result.serial)] = result.title;
    const std::string start = run_start_text(result.start);
    // (The place first: a narrow header has no room for it.)
    b.info(result.title, InfoTone::normal);
    b.page.rows.back().side_width = 170;
    b.page.rows.back().side = [time = "Time " + results_time_text(result)](const RowSide& s) {
        to_edge(s, time, s.right, (s.top + s.bottom) * 0.5f, 19, InfoTone::normal);
    };
    b.info(std::string(difficulty_name(result.difficulty)) + (start.empty() ? "" : " - " + start));
    if (const auto note = best_time_note(result); !note.empty()) b.info(note, InfoTone::ok);
    b.section(result.rows.size() == 1 ? "Player" : "Players");
    columns<3>(b.page.rows.back(), {InfoLine{InfoTone::dim, "Damage"}, InfoLine{InfoTone::dim, "Defeated"}, InfoLine{InfoTone::dim, "Best hit"}}, 15);
    const auto best = run_best(result);
    for (std::size_t i = 0; i < result.rows.size(); ++i) {
        const auto& member = result.rows[i];
        const auto cell = [&](std::int64_t number, std::uint8_t gold) {
            return member.counted ? InfoLine{gold >> i & 1 ? InfoTone::ok : InfoTone::normal, run_number_text(number)} : InfoLine{InfoTone::dim, "-"};
        };
        Row& row = b.info(member.name + (joined_later(result, member) ? std::string(", ") + kResultsJoinedLater : ""), InfoTone::normal);
        columns<3>(row, {cell(member.damage, best.damage), cell(member.defeated, best.defeated), cell(member.best_hit, best.best_hit)}, 19);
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
