// F1 > Gestures on the PC and the large buttons of the second screen's tab
// (gesture_ui.hpp). The console menu shows the same rows in its own style
// (console_pages.cpp gestures_page). Everything is drawn from GestureUi and
// the settings in every pass; what a button asks for goes into GestureUi::play
// and the settings change through menu_ops.hpp.
#include "gesture_ui.hpp"

#include "console_menu.hpp"
#include "host_view.hpp"
#include "menu_choices.hpp"
#include "menu_ops.hpp"
#include "settings.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace dw4::game {
namespace {

// The lit button (as the chat's current channel).
constexpr ImVec4 kLit(0.16f, 0.42f, 0.78f, 1.0f);

#ifndef SDL_PLATFORM_ANDROID
// A key's combo over a list of names ("Off": none). A key set in settings.ini
// outside the list shows as itself; `skip` is left out (the wheel's own key).
// True: `key` is a new one.
template <std::size_t N> bool key_combo(const char* label, const char* const (&names)[N], SDL_Scancode& key, SDL_Scancode skip = SDL_SCANCODE_UNKNOWN) {
    const char* own = key == SDL_SCANCODE_UNKNOWN ? menu::kGestureKeyOff : SDL_GetScancodeName(key);
    bool changed = false;
    if (ImGui::BeginCombo(label, own && *own ? own : "?")) {
        for (const char* name : names) {
            const SDL_Scancode code = SDL_GetScancodeFromName(name);
            if (code != SDL_SCANCODE_UNKNOWN && code == skip) continue;
            if (ImGui::Selectable(name, code == key) && code != key) {
                key = code;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}
#endif

// Every gesture with its Play, and why one does nothing now beside it.
void gesture_list(GestureUi& ui) {
    if (!ImGui::BeginTable("gestures", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerH)) return;
    ImGui::PushTextWrapPos(-1.0f); // (a wrapped text would keep its column at the first pass's width)
    ImGui::TableSetupColumn("name");
    ImGui::TableSetupColumn("play");
    ImGui::TableSetupColumn("why", ImGuiTableColumnFlags_WidthStretch);
    // (One width for both words, so nothing moves when a gesture starts.)
    const float width = std::max(ImGui::CalcTextSize("Play").x, ImGui::CalcTextSize("Stop").x) + ImGui::GetStyle().FramePadding.x * 4;
    for (const GestureButton& button : ui.all) {
        ImGui::PushID(button.id);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(button.label.c_str());
        ImGui::TableNextColumn();
        const bool can = ui.active && button.grey.empty();
        ImGui::BeginDisabled(!can);
        if (ImGui::Button(button.stops ? "Stop###play" : "Play###play", ImVec2(width, 0)) && can) ui.play = button.id;
        ImGui::EndDisabled();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        // (Without a running stage the line above the list says it once.)
        if (ui.active && !button.grey.empty()) ImGui::TextDisabled("%s", button.grey.c_str());
        else if (button.playing) ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1.0f), "Playing");
        else ImGui::TextUnformatted("");
        ImGui::PopID();
    }
    ImGui::PopTextWrapPos();
    ImGui::EndTable();
}

} // namespace

void draw_gesture_page(HostView& view, GestureUi& ui) {
    Settings& settings = view.settings;
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(kGestureIntro);
#ifdef SDL_PLATFORM_ANDROID
    const char* key_name = nullptr; // (a keyboard is the PC's controller)
#else
    const char* key_name = settings.gesture_key == SDL_SCANCODE_UNKNOWN ? nullptr : SDL_GetScancodeName(settings.gesture_key);
#endif
    // (Not with a button or key that a game control has: the settings below say so.)
    for (const auto& line : gesture_how_to(gesture_button_clash(view) ? GesturePad::off : settings.gesture_pad,
                                           key_name && !gesture_key_clash(settings) ? key_name : ""))
        ImGui::TextDisabled("%s", line.c_str());

    // ---- The gestures
    ImGui::SeparatorText(kGesturesTitle);
    if (!ui.active) ImGui::TextDisabled("They can be played once you are in the game.");
    else if (settings.pause_in_menu) ImGui::TextDisabled("While this menu pauses the game, a gesture starts once you close it.");
    gesture_list(ui);

    // ---- The wheel's places
    ImGui::SeparatorText("The wheel");
    ImGui::TextDisabled("Clockwise from the top. A gesture that another place has swaps the two.");
    for (std::size_t place = 0; place < ui.wheel.size(); ++place) {
        const std::string name = "Place " + std::to_string(place + 1);
        const GestureButton& now = ui.wheel[place];
        if (!ImGui::BeginCombo(name.c_str(), now.id ? now.label.c_str() : "Empty")) continue;
        for (const GestureButton& button : ui.all) {
            ImGui::PushID(button.id);
            if (ImGui::Selectable(button.label.c_str(), button.id == now.id) && button.id != now.id)
                ops::set_gesture_place(host_ops(view), place, button.id);
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (ImGui::Button("Reset the wheel")) ops::reset_gesture_wheel(host_ops(view));

    // ---- The settings
    ImGui::SeparatorText("Settings");
    if (int pad = int(settings.gesture_pad); ImGui::Combo("Wheel button", &pad, menu::kGesturePadNames, int(std::size(menu::kGesturePadNames))))
        ops::set_gesture_pad(host_ops(view), GesturePad(pad));
    if (const char* clash = gesture_button_clash(view)) ImGui::TextDisabled("%s", gesture_clash_text(clash, false).c_str());
    else if (settings.gesture_pad == GesturePad::back) ImGui::TextDisabled("%s", gesture_back_note(back_button_toggles_menu(view)));
#ifndef SDL_PLATFORM_ANDROID
    if (SDL_Scancode key = settings.gesture_key; key_combo("Wheel key", menu::kGestureKeyNames, key)) ops::set_gesture_key(host_ops(view), key);
    if (const char* clash = gesture_key_clash(settings)) ImGui::TextDisabled("%s", gesture_clash_text(clash, true).c_str());
#endif
    if (bool on = settings.gesture_show_others; ImGui::Checkbox("Show other players' gestures", &on)) ops::set_gesture_show_others(host_ops(view), on);
    ImGui::TextDisabled("Off: other players' Digimon just stand there. Players on this machine always show theirs.");
#ifndef SDL_PLATFORM_ANDROID
    if (ImGui::TreeNodeEx("Direct keys", ImGuiTreeNodeFlags(f1_tree_flags()))) {
        ImGui::TextDisabled("A key plays the gesture of its place at once, without the wheel.");
        for (std::size_t place = 0; place < settings.gesture_keys.size(); ++place) {
            const std::string name = "Key for place " + std::to_string(place + 1);
            if (SDL_Scancode key = settings.gesture_keys[place]; key_combo(name.c_str(), menu::kGestureDirectKeyNames, key, settings.gesture_key))
                ops::set_gesture_direct_key(host_ops(view), place, key);
            if (const char* clash = gesture_key_clash(settings, settings.gesture_keys[place]))
                ImGui::TextDisabled("%s", gesture_clash_text(clash, true).c_str());
        }
        ImGui::TreePop();
    }
#endif
    ImGui::PopTextWrapPos();
}

void draw_gesture_buttons(GestureUi& ui) {
    const std::size_t count = std::size_t(std::count_if(ui.wheel.begin(), ui.wheel.end(), [](const GestureButton& b) { return b.id != 0; }));
    if (count == 0) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("The wheel is empty. The menu's Gestures page fills its places.");
        ImGui::PopTextWrapPos();
        return;
    }
    // Two columns that fill the panel, each button at least as high as its two
    // lines with room around them (a smaller panel scrolls).
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const float line = ImGui::GetTextLineHeight();
    const float rows = float((count + 1) / 2);
    const ImVec2 size(std::max((room.x - style.ItemSpacing.x) * 0.5f, 1.0f),
                      std::max((room.y - style.ItemSpacing.y * (rows - 1)) / rows, line * 2 + ui_px(18.0f)));
    std::size_t shown = 0;
    for (std::size_t place = 0; place < ui.wheel.size(); ++place) {
        const GestureButton& button = ui.wheel[place];
        if (button.id == 0) continue; // (an empty place)
        if (shown++ % 2) ImGui::SameLine();
        ImGui::PushID(int(place));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const bool can = ui.active && button.grey.empty();
        if (button.playing) ImGui::PushStyleColor(ImGuiCol_Button, kLit);
        ImGui::BeginDisabled(!can);
        if (ImGui::Button("##gesture", size) && can) ui.play = button.id;
        ImGui::EndDisabled();
        if (button.playing) ImGui::PopStyleColor();
        // The label in the middle, under it why it does nothing or what it does now.
        const char* under = !button.grey.empty() ? button.grey.c_str() : button.stops ? "Stop" : button.playing ? "Playing" : "";
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(at, ImVec2(at.x + size.x, at.y + size.y), true);
        const auto centred = [&](const char* text, float y, ImGuiCol colour) {
            const float width = ImGui::CalcTextSize(text).x;
            draw->AddText(ImVec2(at.x + (size.x - width) * 0.5f, y), ImGui::GetColorU32(colour), text);
        };
        const float gap = ui_px(4.0f);
        const float top = at.y + (size.y - (*under ? line * 2 + gap : line)) * 0.5f;
        centred(button.label.c_str(), top, can ? ImGuiCol_Text : ImGuiCol_TextDisabled);
        if (*under) centred(under, top + line + gap, button.playing && can ? ImGuiCol_Text : ImGuiCol_TextDisabled);
        draw->PopClipRect();
        ImGui::PopID();
    }
}

} // namespace dw4::game
