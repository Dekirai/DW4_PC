// The chat in the F1 menu and in the panels over the game (draw_chat_section,
// online_ui.cpp; draw_screen2_overlay, screen2.cpp), driven through ImGui as
// a player does, without a window, a server or game data: every way to open
// the Write field and the chat's own on-screen keyboard, every way to leave
// them, and who has the keyboard and the mouse afterwards.
#include "button_prompts.hpp"
#include "host_view.hpp"
#include "online_ui.hpp"
#include "screen2.hpp"
#include "timed_hud.hpp"
#include "settings.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>

// What the chat's drawing asks of the host's window.
// The second screen's Gestures tab (gesture_page.cpp) needs the whole host: this program opens the chat's alone.
namespace dw4::game {
struct GestureUi;
void draw_gesture_buttons(GestureUi&) {}
} // namespace dw4::game

namespace dw4::game {
ButtonPrompts* ButtonPrompts::active_prompts() { return nullptr; }
void prompt_text(std::string_view text, bool, std::uint32_t) { ImGui::TextUnformatted(text.data(), text.data() + text.size()); }
void prompt_text_disabled(std::string_view text, bool wrap) { prompt_text(text, wrap, 0); }
float prompt_text_width(std::string_view) { return 0; }
float prompt_text_height() { return ImGui::GetFontSize(); }
float ui_scale() { return 1; }
void start_text_input(SDL_Window*, bool, bool, bool) {}
void set_plain_text_field(unsigned) {}
void copy_secret(const std::string&) {}
} // namespace dw4::game

namespace {
using namespace dw4::game;

int checks{}, failures{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (condition) return;
    ++failures;
    std::cerr << "chat_window: " << message << '\n';
}

// The game's picture with its menus: the F1 window's Online tab and the
// panels' window, as game_main.cpp draws them.
struct Screen {
    OnlineUiState ui;
    Settings settings;
    HudZones zones;
    bool changed = false;
    bool menu = false; // F1 is open
    bool closing = false; // ... and closed since the last frame

    Screen() {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.DisplaySize = ImVec2(1280, 960);
        io.DeltaTime = 1.0f / 60.0f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_HasGamepad;
        namespace chat = online::chat;
        static const chat::Log sample = chat::sample_log(0, 0);
        auto& f = ui.chat;
        f.active = true;
        f.lines = chat::page_lines(sample, {});
        f.last_seq = sample.last_seq();
        f.label = "Goblin Pass";
        for (std::size_t i = 0; i < f.phrases.size(); ++i) f.phrases[i] = chat::phrase_or_default("", i);
        settings.screen2_overlay = false;
        settings.screen2_tab = Screen2Tab::chat;
        frames(3);
    }
    ~Screen() { ImGui::DestroyContext(); }

    void frame() {
        auto& io = ImGui::GetIO();
        // (host_view.cpp set_menu_navigation.)
        constexpr ImGuiConfigFlags nav = ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        if (menu) io.ConfigFlags |= nav;
        else io.ConfigFlags &= ~nav;
        ImGui::NewFrame();
        Screen2Online net;
        net.chat = &ui;
        if (closing) online_menu_closed(ui);
        closing = false;
        (void)draw_screen2_overlay(settings, changed, {}, net, zones);
        if (menu) {
            ImGui::SetNextWindowPos(ImVec2(20, 20));
            ImGui::SetNextWindowSize(ImVec2(700, 900));
            ImGui::Begin("DW4", nullptr, ImGuiWindowFlags_NoSavedSettings);
            draw_chat_section(ui);
            ImGui::End();
        }
        ImGui::Render();
    }
    // The panels' window, tall enough for all of its Chat tab.
    void panels(bool shown) {
        settings.screen2_overlay = shown;
        frames(2);
        if (!shown) return;
        settings.screen2_tab = Screen2Tab::chat;
        ImGui::SetWindowPos("Second screen##screen2", ImVec2(760, 20));
        ImGui::SetWindowSize("Second screen##screen2", ImVec2(500, 900));
        frames(4);
    }
    void frames(int n) {
        for (int i = 0; i < n; ++i) frame();
    }
    void press(ImGuiKey key) {
        ImGui::GetIO().AddKeyEvent(key, true);
        frames(2);
        ImGui::GetIO().AddKeyEvent(key, false);
        frames(2);
        frames(4); // (a focus request of this press has been answered by now)
    }
    void type(const char* text) {
        ImGui::GetIO().AddInputCharactersUTF8(text);
        frames(2);
    }
    void click(ImVec2 at) {
        auto& io = ImGui::GetIO();
        io.AddMousePosEvent(at.x, at.y);
        frame();
        io.AddMouseButtonEvent(0, true);
        frames(2);
        io.AddMouseButtonEvent(0, false);
        frames(6);
    }
    // F1 (or the View button, a loaded state, ...): open or closed, as game_main.cpp does it.
    void toggle() {
        menu = !menu;
        if (!menu) closing = true;
        frames(6);
    }

    bool keys_shown() const { return ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel); }
    bool typing() const { return ImGui::GetIO().WantTextInput; }
    std::string sent() {
        std::string all;
        for (const auto& line : ui.chat_ask.send) all += (all.empty() ? "" : "|") + line;
        ui.chat_ask = {};
        return all;
    }
    static ImGuiWindow* window(const char* part) {
        for (auto* w : GImGui->Windows)
            if (std::string_view(w->Name).find(part) != std::string_view::npos && w->WasActive) return w;
        return nullptr;
    }
};

// Where the item with this id lies: the mouse goes over the window until the
// item answers. {-1, -1}: it never does (a window over it holds the mouse).
ImVec2 item(Screen& s, const char* window, const std::function<ImGuiID(ImGuiWindow*)>& id) {
    auto* w = Screen::window(window);
    if (!w) throw std::runtime_error(std::string("no window ") + window);
    const ImGuiID wanted = id(w);
    auto& io = ImGui::GetIO();
    const ImRect area = w->Rect();
    for (float y = area.Min.y + 6; y < area.Max.y; y += 9)
        for (float x = area.Min.x + 10; x < area.Max.x; x += 24) {
            io.AddMousePosEvent(x, y);
            s.frames(2);
            if (GImGui->HoveredId == wanted || GImGui->HoveredIdPreviousFrame == wanted) return {x, y};
        }
    check(false, std::string("no item of ") + window + " answers the mouse");
    return {-1, -1};
}
ImVec2 write_field(Screen& s, const char* window) {
    return item(s, window, [](ImGuiWindow* w) { return ImHashStr("##chatwrite", 0, w->ID); });
}

// F1 with a controller: A on Write opens the chat's keyboard; how it closes.
void pad_opens(Screen& s) {
    if (!s.menu) s.toggle();
    // (The cursor on Write: a player moves there with the D-pad.)
    s.press(ImGuiKey_GamepadDpadDown); // (the controller is the device in use)
    auto* w = Screen::window("DW4");
    ImGui::FocusWindow(w);
    ImGui::SetNavID(ImHashStr("##chatwrite", 0, w->ID), ImGuiNavLayer_Main, w->NavRootFocusScopeId, ImRect());
    s.frames(2);
    s.press(ImGuiKey_GamepadFaceDown);
}

void controller() {
    for (const auto& [key, name, sends] : {std::tuple{ImGuiKey_GamepadFaceRight, "B", false}, std::tuple{ImGuiKey_Escape, "Esc", false},
                                           std::tuple{ImGuiKey_GamepadStart, "START", true}}) {
        Screen s;
        std::snprintf(s.ui.chat_write, sizeof s.ui.chat_write, "hello");
        pad_opens(s);
        check(s.ui.chat_keys_open && s.keys_shown(), std::string("A on Write opens the keyboard (before ") + name + ")");
        s.press(ImGuiKey_GamepadFaceDown); // ("q", the first key)
        s.press(key);
        check(!s.ui.chat_keys_open && !s.keys_shown(), std::string(name) + " closes the chat's keyboard");
        s.frames(30);
        check(!s.ui.chat_keys_open && !s.keys_shown(), std::string(name) + ": it stays closed");
        if (sends) check(s.sent() == "helloq" && !s.ui.chat_write[0], std::string(name) + " sends the line once");
        else check(s.sent().empty() && std::string(s.ui.chat_write) == "helloq", std::string(name) + " keeps the text");
        // Again: A opens it on the text that was kept.
        s.press(ImGuiKey_GamepadFaceDown);
        check(s.ui.chat_keys_open && s.keys_shown(), std::string("A opens it again after ") + name);
        check(s.ui.chat_keys.text() == (sends ? "" : "helloq"), std::string("... with the text ") + name + " left (\"" + s.ui.chat_keys.text() + "\")");
    }
}

// Another window in front and back again: the keyboard is still the player's to close.
void window_changes() {
    Screen s;
    pad_opens(s);
    ImGui::GetIO().AddFocusEvent(false);
    s.frames(10);
    ImGui::GetIO().AddFocusEvent(true);
    s.frames(4);
    s.press(ImGuiKey_GamepadFaceRight);
    s.frames(10);
    check(!s.ui.chat_keys_open && !s.keys_shown(), "after another window had the focus B still closes the chat's keyboard");
}

// The menu closes while the keyboard, the field or a card is open.
void menu_closes() {
    {
        Screen s;
        pad_opens(s);
        s.press(ImGuiKey_GamepadFaceDown);
        check(s.keys_shown(), "the keyboard is open");
        s.toggle();
        check(!s.keys_shown(), "F1 closed: no window of the chat is left open");
        check(!ImGui::GetIO().WantCaptureKeyboard && !ImGui::GetIO().WantTextInput, "F1 closed: the keyboard is the game's");
        ImGui::GetIO().AddMousePosEvent(1000, 700);
        s.frames(3);
        check(!ImGui::GetIO().WantCaptureMouse, "F1 closed: the mouse is the game's");
        s.panels(true);
        const auto at = write_field(s, "##panel");
        s.click(at);
        check(s.typing(), "... and the panels over the game take a click");
        s.press(ImGuiKey_Escape);
        s.panels(false);
        s.toggle();
        check(!s.ui.chat_keys_open && !s.keys_shown(), "F1 opened again: the chat's keyboard is not open by itself");
        check(std::string(s.ui.chat_write) == "q", "... and Write holds what was typed on it (\"" + std::string(s.ui.chat_write) + "\")");
    }
    {
        Screen s;
        s.toggle();
        s.click(write_field(s, "DW4"));
        check(s.typing() && !s.keys_shown(), "a click on Write types into it, without the chat's keyboard");
        s.type("hello");
        s.toggle();
        check(!s.typing() && !ImGui::GetIO().WantCaptureKeyboard, "F1 closed while Write had the keyboard: the game has it");
        s.toggle();
        check(!s.typing(), "... and Write does not take it by itself when F1 opens again");
        s.click(write_field(s, "DW4"));
        s.press(ImGuiKey_Enter);
        check(s.sent() == "hello", "the text was kept and Enter sends it");
        s.toggle();
        check(!s.typing(), "F1 closed right after Enter: the keyboard is the game's");
        s.toggle();
        check(!s.typing() && !s.keys_shown(), "... and F1 opens without a field that types");
    }
    {
        // Whisper on a card, F1 closed at once, before the focus went to Write.
        Screen s;
        s.toggle();
        s.ui.chat_write_focus = ChatPlace::menu;
        s.toggle();
        s.toggle();
        check(!s.typing() && !s.keys_shown(), "a focus nobody took is not left for the next opening");
    }
    {
        // The session ends with the keyboard open: nothing of it stays.
        Screen s;
        pad_opens(s);
        check(s.keys_shown(), "the keyboard is open (the line goes)");
        s.ui.chat.active = false;
        s.frames(4);
        check(!s.keys_shown() && !s.ui.chat_keys_open, "the session ended: the chat's keyboard is gone");
        check(!s.typing(), "... and nothing types");
        s.ui.chat.active = true;
        s.frames(6);
        check(!s.keys_shown(), "a new session: it does not come back");
    }
}

// The mouse and a keyboard on the chat's keyboard, after a controller opened it.
void mouse_on_keys() {
    Screen s;
    std::snprintf(s.ui.chat_write, sizeof s.ui.chat_write, "hello");
    pad_opens(s);
    auto* w = Screen::window("##chatkeys");
    check(w != nullptr, "the chat's keyboard is a window");
    if (!w) return;
    // Send is the last wide key: at the lower right of the grid.
    const auto send = item(s, "##chatkeys", [](ImGuiWindow* window) {
        const int id = 100 + online::chat::Keys::kWideKeys - 1;
        return ImHashStr("Send", 0, ImHashData(&id, sizeof id, window->ID));
    });
    s.click(send);
    check(s.sent() == "hello", "a click on Send sends");
    s.frames(30);
    check(!s.keys_shown() && !s.ui.chat_keys_open, "... and closes the chat's keyboard for good");
    std::snprintf(s.ui.chat_write, sizeof s.ui.chat_write, "draft");
    pad_opens(s);
    check(s.keys_shown(), "open again");
    s.click(ImVec2(30, 930));
    check(!s.keys_shown() && !s.ui.chat_keys_open && std::string(s.ui.chat_write) == "draft", "a click beside it closes it, the text stays");
}

// The panels over the running game (F1 > Settings > Second screen): the
// Chat tab's Write field.
void panels() {
    Screen s;
    s.panels(true);
    const auto at = write_field(s, "##panel");
    s.click(at);
    check(s.typing(), "a click on the panel's Write types into it");
    s.type("hi all");
    s.press(ImGuiKey_Escape);
    check(!s.typing(), "Esc gives the keyboard back to the game");
    s.click(at);
    s.type("x");
    s.click(ImVec2(200, 700));
    check(!s.typing(), "a click on the game gives the keyboard back");
    s.click(at);
    s.press(ImGuiKey_Enter);
    check(!s.sent().empty(), "Enter sends the panel's line");
    s.frames(10);
    check(!s.typing(), "Enter gives the keyboard back to the game, as the chat's own line does");
    // The panel's own cross with Write active.
    s.click(at);
    check(s.typing(), "Write again");
    s.panels(false);
    check(!s.typing() && !ImGui::GetIO().WantCaptureKeyboard, "the panels closed: the keyboard is the game's");
}

// Whisper on a line's card: the field types for the mouse, the chat's
// keyboard opens for a controller, whatever moved the menu before.
void whisper() {
    const auto card = [](Screen& s) {
        for (const auto& line : s.ui.chat.lines)
            if (line.card) {
                s.ui.chat_card_member = line.sender;
                s.ui.chat_card_name = line.sender_name;
                s.ui.chat_card_focus = true;
            }
        s.frames(6);
    };
    {
        Screen s;
        s.toggle();
        s.press(ImGuiKey_GamepadDpadDown); // (the controller was the device in use)
        card(s);
        s.press(ImGuiKey_GamepadFaceDown);
        check(!s.ui.chat_ask.whisper.empty(), "A on Whisper asks for the channel");
        check(s.ui.chat_keys_open && s.keys_shown(), "... and opens the chat's keyboard");
        s.press(ImGuiKey_GamepadFaceRight);
        s.frames(10);
        check(!s.ui.chat_keys_open && !s.keys_shown(), "... which B closes");
    }
    {
        Screen s;
        s.toggle();
        s.press(ImGuiKey_GamepadDpadDown);
        card(s);
        const auto at = item(s, "DW4", [](ImGuiWindow* w) { return ImHashStr("Whisper##chatcard", 0, w->ID); });
        s.click(at);
        check(!s.ui.chat_ask.whisper.empty() && s.typing() && !s.keys_shown(), "a click on Whisper: the field types, no keyboard opens over the menu");
    }
}

// F1 with the panels over the game: each Write field keeps its own keyboard.
void both() {
    Screen s;
    s.panels(true);
    s.toggle();
    s.click(write_field(s, "DW4"));
    s.type("hello");
    s.press(ImGuiKey_Enter);
    check(s.sent() == "hello" && s.typing(), "Enter in the F1 menu's Write: ready for the next line");
    const auto* w = Screen::window("DW4");
    check(GImGui->ActiveId == ImHashStr("##chatwrite", 0, w->ID), "... in the same field, not in the panels'");
    s.toggle();
    check(!s.typing() && !ImGui::GetIO().WantCaptureKeyboard, "F1 closed: the panels did not take the keyboard");
}
void lower_challenge() {
    Screen s;
    Screen2Menu menu;
    Screen2Status status;
    status.game = true;
    s.settings.screen2_tab = Screen2Tab::status;
    TimedDisplay run;
    run.title = "All Story Bosses";
    run.elapsed = 6000010;
    run.best = 6000000;
    run.rows = 13;
    run.done = 12;
    for (int i = 0; i < run.rows; ++i) run.splits[i] = {"MaloMyotismon", 58425, 60215, i < run.done};
    status.challenge = &run;
    for (float width : {320.0f, 960.0f}) {
        ImGui::GetIO().DisplaySize = ImVec2(width, 260); // force scrolling on both layouts
        for (int i = 0; i < 4; ++i) {
            ImGui::NewFrame();
            draw_screen2_screen(s.settings, s.changed, status, {}, menu);
            ImGui::Render();
        }
        const auto* panel = Screen::window("##panel");
        check(panel && panel->ScrollMax.x <= 1 && panel->ScrollMax.y > 0, "all splits fit horizontally and scroll vertically");
        check(s.settings.screen2_tab == Screen2Tab::status && menu.ask == Screen2Menu::Ask::none, "challenge panel is read only");
    }
}

// A visit can start at a gate while the lower screen shows Status.
// No detour through F1 or Chat, and no lost tab when the question goes away.
void lower_rules() {
    Screen s;
    Screen2Online net;
    net.chat = &s.ui;
    Screen2Menu menu;
    ImGui::GetIO().DisplaySize = ImVec2(360, 480);
    const auto draw = [&] {
        for (int i = 0; i < 3; ++i) {
            ImGui::NewFrame();
            draw_screen2_screen(s.settings, s.changed, {}, net, menu);
            ImGui::Render();
        }
    };
    for (auto tab : {Screen2Tab::status, Screen2Tab::online, Screen2Tab::chat}) {
        s.settings.screen2_tab = tab;
        draw();
        auto& f = s.ui.party;
        f.active = f.connected = f.rule_question = true;
        f.follow = 27;
        f.follow_text = "WWWWWWWWWWWWWWWWWWWW joins a Full game.\nThe host chooses the rules.";
        f.follow_now = 0.49;
        draw();
        const auto* panel = Screen::window("##run_rules");
        check(panel && panel->ScrollMax.x <= 1, "the visit question fits the lower panel");
        check(!screen2_chat_shown() && !f.can_answer(), "chat waits while the visit is being reviewed");
        f.follow_now = 0.5;
        draw();
        check(f.can_answer() && !s.ui.party_ask.follow, "waiting alone never joins");
        f.follow = 0;
        draw();
        check(!Screen::window("##run_rules") && s.settings.screen2_tab == tab, "previous tab restored");
        check(screen2_chat_shown() == (tab == Screen2Tab::chat), "chat visibility restored");
    }
}
} // namespace

int main() {
    try {
        controller();
        window_changes();
        menu_closes();
        mouse_on_keys();
        panels();
        whisper();
        both();
        lower_challenge();
        lower_rules();
    } catch (const std::exception& error) {
        std::cerr << "chat_window: " << error.what() << '\n';
        return 1;
    }
    std::cout << "chat_window: " << checks << " checks, " << failures << " failed\n";
    return failures ? 1 : 0;
}
