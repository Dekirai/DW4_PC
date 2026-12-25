// The PC's F1 menu, inside its tab Achievements: the results after a boss
// since the program started; a line folds out into its table. (The console
// menu has the same as pages, console_results.cpp.)
#include "f1_lexicon.hpp"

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
} // namespace

void draw_results_list(HostView&, F1Actions& actions) {
    const auto& all = results_shown(actions.results);
    if (!ImGui::CollapsingHeader(("Results (" + std::to_string(all.size()) + ")###results").c_str(), f1_tree_flags())) return;
    if (all.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", kNoResults);
        ImGui::PopTextWrapPos();
        return;
    }
    ImGui::TextDisabled("Last results, since the program started.");
    for (const auto& result : all) {
        ImGui::PushID(int(result.serial));
        const bool open = ImGui::TreeNodeEx("##run", f1_tree_flags() | ImGuiTreeNodeFlags_SpanAvailWidth, "%s", result.title.c_str());
        ImGui::SameLine();
        // (The time keeps its place at the right edge; long names give way.)
        const std::string time = results_time_text(result), start = run_start_text(result.start), right = start.empty() ? time : start + "  " + time;
        const float room = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(right.c_str()).x - ImGui::GetStyle().ItemSpacing.x;
        ImGui::TextDisabled("%s", results_line_text(result, [&](const std::string& text) { return ImGui::CalcTextSize(text.c_str()).x <= room; }).c_str());
        ImGui::SameLine();
        at_right_edge(right);
        if (!start.empty()) {
            ImGui::TextDisabled("%s", start.c_str());
            ImGui::SameLine(0, ImGui::CalcTextSize("  ").x);
        }
        ImGui::TextUnformatted(time.c_str());
        if (open) {
            table(result);
            if (const auto why = results_dash_text(result); !why.empty()) {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextDisabled("%s", std::string(why).c_str());
                ImGui::PopTextWrapPos();
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    ImGui::Separator();
}

} // namespace dw4::game
