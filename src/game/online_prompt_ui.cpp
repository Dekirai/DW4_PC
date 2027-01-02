#include "online_prompt_ui.hpp"
#include "dw4/engine/difficulty.hpp"

#include "button_prompts.hpp"
#include "look_draw.hpp"
#include "online/live_look.hpp"

#include "dw4/pad.hpp"
#include "presence_data.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace dw4::game {
namespace w = online::wire;

namespace {

std::string place_of(std::string_view stage) {
    if (const auto* area = find_area(stage)) return area->place;
    return std::string(stage);
}

std::string header_of(std::string_view stage) {
    if (const auto* area = find_area(stage)) return area_display_name(*area);
    return std::string(stage);
}

const char* state_word(w::RowState s) {
    switch (s) {
    case w::RowState::joinable: return "";
    case w::RowState::boss_fight: return "Boss fight";
    case w::RowState::loading: return "";
    case w::RowState::host_away: return "Host reconnecting";
    case w::RowState::full: return "Full";
    case w::RowState::arriving: return "Arriving now";
    case w::RowState::other_quest: return "Plays apart (quest)"; // (a friend's; the story label names the quest, 19.8.8)
    case w::RowState::story_not_here: return "Story not here yet";
    case w::RowState::too_long: return "Too long to catch up";
    case w::RowState::ultimate_randomizer: return "Server blocked this Randomizer run.";
    case w::RowState::ultimate_level: return "Reach level 85 first.";
    }
    return "";
}

std::string visibility_word(w::Visibility v) {
    return v == w::Visibility::friends ? "Friends" : v == w::Visibility::private_ ? "Private" : "Public";
}

} // namespace

std::uint32_t prompt_buttons(std::uint32_t buttons, std::uint32_t stick_directions, float stick_x, float stick_y) {
    std::uint32_t out = buttons;
    if ((stick_directions & pad_direction::positive_y) || stick_y > 0.6f) out |= pad_button::up;
    if ((stick_directions & pad_direction::negative_y) || stick_y < -0.6f) out |= pad_button::down;
    if ((stick_directions & pad_direction::positive_x) || stick_x > 0.6f) out |= pad_button::right;
    if ((stick_directions & pad_direction::negative_x) || stick_x < -0.6f) out |= pad_button::left;
    return out;
}

std::string prompt_row_text(const w::OptionRow& row, std::string_view arrival_stage) {
    (void)arrival_stage;
    std::string text = row.host_name + "'s instance";
    if (engine::is_ultimate(row.difficulty)) text += " (Ultimate)";
    if (row.relation & w::OptionRow::party) text += " (party)";
    else if (row.relation & (w::OptionRow::friend_host | w::OptionRow::friends_in)) text += " (friend)";
    return text;
}

void draw_arrival_prompt(const online::Session& session, bool keyboard, bool other_looks) {
    if (!session.prompt()) return;
    const auto& p = *session.prompt();
    const auto style = [&](const w::OptionRow& row) { return online::look::host_style(session, row, other_looks); };
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    // The gate form stands where the gate's list was (the upper middle of the
    // picture); the loading-screen form in the middle of the loading screen.
    const float y = p.form == online::PromptForm::gate ? display.y * 0.22f : display.y * 0.35f;
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, y), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.88f);
    ImGui::Begin("##arrival_prompt", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    const ImVec4 grey(0.55f, 0.55f, 0.55f, 1.0f), gold(1.0f, 0.85f, 0.3f, 1.0f), green(0.45f, 0.9f, 0.45f, 1.0f);
    ImGui::TextUnformatted(header_of(p.stage).c_str());
    if (p.rtt_ms >= 0) {
        const std::string ping = "Your ping: " + std::to_string(p.rtt_ms) + " ms";
        const float right = display.x * 0.88f - ImGui::CalcTextSize(ping.c_str()).x;
        const float left = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + 24.0f;
        if (right >= left) ImGui::SameLine(std::clamp(560.0f, left, right));
        ImGui::TextUnformatted(ping.c_str());
    }
    if (!p.notice.empty()) ImGui::TextColored(gold, "%s", p.notice.c_str());
    ImGui::Separator();
    if (p.in_step()) {
        // Round 026's JT4 (join design 1.3): the row's second step in the same window; the session wrote its lines.
        const ImVec4 text = ImGui::GetStyleColorVec4(ImGuiCol_Text);
        // The second step names the host twice; allow a long name and the R
        // to use another line on small screens.
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + display.x * 0.88f);
        {
            online::look::Name name(std::size_t(p.step) < p.rows.size() ? style(p.rows[std::size_t(p.step)]) : 0u);
            ImGui::TextUnformatted(p.step_header.c_str());
        }
        ImGui::TextColored(p.go_to_choosable ? text : grey, "%s %s", p.step_cursor == 0 ? ">" : " ", p.go_to.c_str());
        if (!p.enter_at.empty()) ImGui::TextColored(text, "%s %s", p.step_cursor == 1 ? ">" : " ", p.enter_at.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Separator();
        prompt_text(keyboard ? "Enter: Choose   Backspace: Back" : "{A} Choose   {B} Back");
        ImGui::End();
        return;
    }
    if (ImGui::BeginTable("##rows", 6, ImGuiTableFlags_SizingFixedFit)) {
        for (std::size_t i = 0; i < p.rows.size(); ++i) {
            const auto& r = p.rows[i];
            const bool greyed = !online::row_openable(r); // (JT4: a *Story not here yet* row by its travel too)
            const ImVec4 colour = greyed ? grey : ImGui::GetStyleColorVec4(ImGuiCol_Text);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextColored(colour, "%s", i == p.cursor ? ">" : " ");
            ImGui::SameLine(0, ImGui::CalcTextSize(" ").x);
            {
                online::look::Name name(style(r));
                const auto text = prompt_row_text(r, p.stage);
                if (greyed) ImGui::TextColored(grey, "%s", text.c_str());
                else ImGui::TextUnformatted(text.c_str());
            }
            ImGui::TableNextColumn();
            ImGui::TextColored(colour, "%u/4", unsigned(r.players));
            ImGui::TableNextColumn();
            std::string where = place_of(r.host_stage);
            if (r.here > 0) where += ", Here (" + std::to_string(r.here) + ")";
            ImGui::TextColored(colour, "%s", where.c_str());
            ImGui::TableNextColumn();
            ImGui::TextColored(colour, "%s", r.story_label.c_str());
            ImGui::TableNextColumn();
            if (const char* word = state_word(r.state); *word) ImGui::TextColored(colour, "%s", word);
            else ImGui::TextColored(colour, "%u ms", unsigned(r.ping));
            ImGui::TableNextColumn();
            std::string badges;
            if (r.same_story_point) badges += "Same story point";
            if (r.settings & w::OptionRow::randomizer) badges += std::string(badges.empty() ? "" : "  ") + "Randomizer";
            if (r.settings & w::OptionRow::other_settings) badges += std::string(badges.empty() ? "" : "  ") + "Other settings";
            if (r.visibility <= 2) badges += std::string(badges.empty() ? "" : "  ") + visibility_word(w::Visibility(r.visibility));
            ImGui::TextColored(r.same_story_point ? green : colour, "%s", badges.c_str());
        }
        ImGui::EndTable();
    }
    ImGui::Text("%s New instance   < %s >", p.new_instance() ? ">" : " ", visibility_word(p.visibility).c_str());
    if (p.details && !p.new_instance()) {
        // X: the members with form and level, the instance's settings.
        const auto& r = p.rows[p.cursor];
        ImGui::Separator();
        for (const auto& m : r.members) {
            const auto* form = form_by_species(m.species);
            // Only the host has a member id in this list.
            {
                online::look::Name name(m.name == r.host_name ? style(r) : 0u);
                ImGui::Text("  %s", m.name.c_str());
            }
            ImGui::SameLine();
            ImGui::Text("Lv %u  %s", unsigned(m.level), form ? form->name : "");
        }
        ImGui::Text("  %s%s", difficulty_name(r.difficulty), (r.settings & w::OptionRow::randomizer) ? ", Randomizer" : "");
    }
    ImGui::Separator();
    const bool home_back = p.form == online::PromptForm::loading;
    // (19.5.7: the keyboard has arrows, Enter and Backspace in the prompt, named as keys; X: Details is the pad's only. The pad's
    // buttons are the controller's pictures of the game's A / X / B, the buttons the prompt reads: round I1b's integration.)
    const std::string hint = keyboard ? std::string("Enter: Choose   Left/Right: visibility   ") +
                                            (home_back ? "Backspace: Back to the lobby" : "Backspace: Back")
                                      : std::string("{A} Choose   Left/Right visibility   {X} Details   ") +
                                            (home_back ? "{B} Back to the lobby" : "{B} Back");
    prompt_text(hint);
    ImGui::End();
}

std::string follow_prompt_text(const online::Session::FollowPrompt& p) {
    if (!p.rules) return "Follow " + p.name + " to " + header_of(p.stage) + "?";
    std::string text = p.name + " plays in the Randomizer";
    if (p.options & engine::randomizer::option::loot_places) text += "\nLoot varies by place. Its strength stays the same.";
    if (p.options & engine::randomizer::option::enemies_wave) text += "\nEnemies change with each wave.";
    if (p.options & engine::randomizer::option::enemies_each) text += "\nEach enemy is drawn separately.";
    if (p.options & engine::randomizer::option::entrances_areas) text += "\nEntrances lead to other dungeons in this area.";
    if (p.options & engine::randomizer::option::weak_points) text += "\nEnemy elemental weaknesses change.";
    if (p.options & engine::randomizer::option::shop) text += "\nWeapon shops have extra offers.";
    if (p.options & engine::randomizer::option::field_links) text += "\nRoutes between fields move.";
    if (p.options & engine::randomizer::option::keys) text += "\nDungeon keys move within each area.";
    return text + "\n\nYou keep your loot. Your story stays where it is.\nTimes and achievements go to the Randomizer lists.";
}

int draw_follow_prompt(const online::Session::FollowPrompt& p, bool keyboard, double now) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y * 0.45f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowBgAlpha(0.88f);
    // (NoNav: the pad and the keys go through the session alone; the buttons are the pointer's.)
    ImGui::Begin("##follow_prompt", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    const std::string title = follow_prompt_text(p);
    const float width = std::min(display.x * 0.88f, std::max(ImGui::CalcTextSize(title.c_str()).x, ImGui::GetFontSize() * 14.0f));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    if (p.rules) {
        const auto start = title.find('\n');
        ImGui::TextColored(ImVec4(0.82f, 0.65f, 1.0f, 1.0f), "%s", title.substr(0, start).c_str());
        ImGui::Separator();
        ImGui::TextUnformatted(title.c_str() + start + 1);
    } else ImGui::TextUnformatted(title.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Separator();
    int pressed = 0;
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.0f, 0.5f));
    static constexpr const char* kRows[] = {"Follow", "Stay"};
    static constexpr const char* kRules[] = {"Join", "Back"};
    ImGui::BeginDisabled(p.rules && now - p.shown_at < 0.5);
    for (int row = 0; row < 2; ++row) {
        const int i = p.rules ? 1 - row : row;
        const bool here = p.cursor == i;
        ImGui::PushStyleColor(ImGuiCol_Button, here ? ImGui::GetStyleColorVec4(ImGuiCol_ButtonHovered) : ImVec4(0, 0, 0, 0));
        if (ImGui::Button((std::string(here ? "> " : "  ") + (p.rules ? kRules[i] : kRows[i]) + "##follow" + std::to_string(i)).c_str(), ImVec2(width, 0))) pressed = i + 1;
        ImGui::PopStyleColor();
    }
    ImGui::EndDisabled();
    ImGui::PopStyleVar();
    if (!p.rules) ImGui::ProgressBar(float(std::clamp((p.until - now) / std::max(1.0, p.seconds), 0.0, 1.0)), ImVec2(width, 3), "");
    if (p.rules) prompt_text(keyboard ? "Enter: Choose   Backspace: Back" : "{A} Choose   {B} Back");
    else prompt_text(keyboard ? "Enter: Choose   Backspace: Stay" : "{A} Choose   {B} Stay");
    ImGui::End();
    return pressed;
}

} // namespace dw4::game
