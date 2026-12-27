// The PC's F1 menu, inside its tab Achievements: the results after a boss
// since the program started; a line folds out into its table. (The console
// menu has the same as pages, console_results.cpp.)
#include "f1_lexicon.hpp"

#include "best_times.hpp"
#include "f1_actions.hpp"
#include "host_view.hpp"
#include "hud_results.hpp"
#include "presence_data.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

namespace dw4::game {
namespace {
const ImVec4 kBest(1.0f, 0.85f, 0.3f, 1.0f); // (the unlocked achievements' gold)

void at_right_edge(const std::string& text) {
    if (const float room = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(text.c_str()).x; room > 0) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + room);
}

void table(const RunResult& result) {
    if (!ImGui::BeginTable("rows", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) return;
    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 2.0f);
    for (const char* column : {"Damage", "Defeated", "Best hit"}) ImGui::TableSetupColumn(column, ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    for (const char* column : {"Damage", "Defeated", "Best hit"}) {
        ImGui::TableNextColumn();
        at_right_edge(column);
        ImGui::TextDisabled("%s", column);
    }
    const auto best = run_best(result);
    for (std::size_t i = 0; i < result.rows.size(); ++i) {
        const auto& row = result.rows[i];
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const auto colour = results_slot_colour(row.slot);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float high = ImGui::GetTextLineHeight(), wide = high * 0.28f;
        ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(at.x + wide, at.y + high), ImGui::GetColorU32(ImVec4(colour[0], colour[1], colour[2], 1.0f)));
        ImGui::Dummy(ImVec2(wide, high));
        ImGui::SameLine();
        ImGui::TextUnformatted(row.name.c_str());
        if (joined_later(result, row)) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", kResultsJoinedLater);
        }
        const std::array<std::int64_t, 3> numbers{row.damage, row.defeated, row.best_hit};
        const std::array<std::uint8_t, 3> gold{best.damage, best.defeated, best.best_hit};
        for (std::size_t c = 0; c < numbers.size(); ++c) {
            ImGui::TableNextColumn();
            const std::string text = row.counted ? run_number_text(numbers[c]) : "-";
            at_right_edge(text);
            if (gold[c] >> i & 1) ImGui::TextColored(kBest, "%s", text.c_str());
            else if (row.counted) ImGui::TextUnformatted(text.c_str());
            else ImGui::TextDisabled("%s", text.c_str());
        }
    }
    ImGui::EndTable();
}

void words(std::string_view text) {
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("%s", std::string(text).c_str());
    ImGui::PopTextWrapPos();
}

// The fastest whole runs, a line for each dungeon and difficulty.
void best_times_table(HostView& view, const F1Actions& actions) {
    ImGui::SeparatorText("Best times on this device");
    // (A test run's DW4_MENU_SECTION=best.)
    if (view.menu_section == "best") {
        ImGui::SetScrollHereY(0.0f);
        view.menu_section.clear();
    }
    const auto lines = best_times_shown(actions.achievements, actions.results);
    words(lines.empty() ? kNoBestTimes : kBestTimesAbout);
    if (lines.empty() || !ImGui::BeginTable("best times", 5, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) return;
    ImGui::TableSetupColumn("dungeon", ImGuiTableColumnFlags_WidthStretch, 3.2f);
    for (int players = 1; players <= 4; ++players) ImGui::TableSetupColumn(best_times_column(players), ImGuiTableColumnFlags_WidthStretch, 1.0f);
    int group = 0;
    for (const auto& line : lines) {
        if (group != line.rules) {
            group = line.rules;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(best_times_group(group));
            for (int players = 1; players <= 4; ++players) {
                ImGui::TableNextColumn();
                at_right_edge(best_times_column(players));
                ImGui::TextDisabled("%s", best_times_column(players));
            }
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(line.place.c_str());
        // (Beside the place, or below it where the column is too narrow.)
        const auto kind = best_times_line_text(line);
        ImGui::SameLine();
        if (ImGui::CalcTextSize(kind.c_str()).x > ImGui::GetContentRegionAvail().x) ImGui::NewLine();
        words(kind);
        for (int players = 1; players <= 4; ++players) {
            ImGui::TableNextColumn();
            const auto time = best_times_text(line, players);
            const auto place = std::size_t(players - 1);
            at_right_edge(time);
            if (line.fresh[place]) ImGui::TextColored(kBest, "%s", time.c_str());
            else if (line.times[place]) ImGui::TextUnformatted(time.c_str());
            else ImGui::TextDisabled("%s", time.c_str());
        }
    }
    ImGui::EndTable();
}

void results_table(const RunTracker* tracker) {
    const auto& all = results_shown(tracker);
    ImGui::SeparatorText("Last results");
    words(all.empty() ? kNoResults : "Since the program started.");
    for (const auto& result : all) {
        ImGui::PushID(int(result.serial));
        const bool open = ImGui::TreeNodeEx("##run", f1_tree_flags() | ImGuiTreeNodeFlags_SpanAvailWidth, "%s", result.title.c_str());
        ImGui::SameLine();
        // (The time keeps its place at the right edge; long names give way.)
        const bool best = result.new_best > 0;
        const std::string time = results_time_text(result), start = best ? "New best!" : run_start_text(result.start),
                          right = start.empty() ? time : start + "  " + time;
        const float room = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(right.c_str()).x - ImGui::GetStyle().ItemSpacing.x;
        ImGui::TextDisabled("%s", results_line_text(result, [&](const std::string& text) { return ImGui::CalcTextSize(text.c_str()).x <= room; }).c_str());
        ImGui::SameLine();
        at_right_edge(right);
        if (!start.empty()) {
            if (best) ImGui::TextColored(kBest, "%s", start.c_str());
            else ImGui::TextDisabled("%s", start.c_str());
            ImGui::SameLine(0, ImGui::CalcTextSize("  ").x);
        }
        ImGui::TextUnformatted(time.c_str());
        if (open) {
            table(result);
            if (const auto note = best_time_note(result); !note.empty()) {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(kBest, "%s", note.c_str());
                ImGui::PopTextWrapPos();
            }
            if (const auto why = results_dash_text(result); !why.empty()) words(why);
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
}
} // namespace

void draw_results_list(HostView& view, F1Actions& actions) {
    if (!ImGui::CollapsingHeader(("Results (" + std::to_string(results_shown(actions.results).size()) + ")###results").c_str(), f1_tree_flags())) return;
    results_table(actions.results);
    best_times_table(view, actions);
    ImGui::Separator();
}

} // namespace dw4::game
