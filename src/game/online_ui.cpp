#include "online_ui.hpp"
#include "dw4/engine/difficulty.hpp"

#include "app_paths.hpp"
#include "online/character_texts.hpp"
#include "online/token_store.hpp"
#include "online/website.hpp"

#include "button_prompts.hpp"
#include "chat_draw.hpp"
#include "look_draw.hpp"
#include "menu_choices.hpp"

#include "presence_data.hpp"


#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dw4::game {

namespace {
using online::Screen;

const ImVec4 kWarn(1.0f, 0.78f, 0.35f, 1.0f);
const ImVec4 kError(1.0f, 0.47f, 0.42f, 1.0f);
const ImVec4 kGood(0.55f, 0.9f, 0.55f, 1.0f);
const ImVec4 kAccent(1.0f, 0.85f, 0.3f, 1.0f);
constexpr float kLabelWidth = 150.0f;

constexpr const char* kDifficulties[] = {"Normal", "Hard", "Very Hard", "Ultimate"};

void copy(char* buffer, std::size_t size, const std::string& text) { std::snprintf(buffer, size, "%s", text.c_str()); }
template <std::size_t N> void copy(char (&buffer)[N], const std::string& text) { copy(buffer, N, text); }
template <std::size_t N> void wipe(char (&buffer)[N]) { std::memset(buffer, 0, N); }

void wrapped(const char* text) {
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
}
void wrapped_colored(const ImVec4& color, const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    wrapped(text.c_str());
    ImGui::PopStyleColor();
}
// Selectable clips a label to one line. Keep the whole name (including any
// leading marks) readable and make wrapped lines part of the same target.
bool member_button(const std::string& text, std::uint32_t id, bool selected) {
    const auto pos = ImGui::GetCursorScreenPos();
    const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const std::string key = "###card" + std::to_string(id);
    if (ImGui::CalcTextSize(text.c_str()).x <= width) return ImGui::Selectable((text + key).c_str(), selected);
    const auto size = ImGui::CalcTextSize(text.c_str(), nullptr, false, width);
    const bool pressed = ImGui::Selectable(key.c_str(), selected, 0, ImVec2(width, size.y));
    if (ImGui::IsItemVisible())
        ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), pos, ImGui::GetColorU32(ImGuiCol_Text),
                                           text.c_str(), nullptr, width);
    return pressed;
}

void wrapped_disabled(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    wrapped(text);
    ImGui::PopStyleColor();
}

// The on-screen keyboard of the screens being drawn (draw_online_screens).
OnlineUiState::Keyboard* g_keyboard = nullptr;

// The label column's width: wider with a larger font.
float label_width() { return kLabelWidth * ImGui::GetFontSize() / 13.0f; }

// A labelled text field across the line; true when Enter was pressed in it.
// The controller's A on it opens the on-screen keyboard (the keyboard's
// typing works in it as always).
bool field(const char* label, const char* id, char* buffer, std::size_t size, ImGuiInputTextFlags flags = 0) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(label_width());
    ImGui::SetNextItemWidth(-1);
    const bool entered = ImGui::InputText(id, buffer, size, flags | ImGuiInputTextFlags_EnterReturnsTrue);
    if (g_keyboard && ImGui::IsItemActivated() &&
        (GImGui->ActiveIdSource == ImGuiInputSource_Gamepad || ImGui::IsKeyDown(ImGuiKey_GamepadFaceDown) || ImGui::IsKeyDown(ImGuiKey_GamepadFaceUp))) {
        ImGui::ClearActiveID();
        g_keyboard->open = true;
        g_keyboard->target = buffer;
        g_keyboard->size = size;
        g_keyboard->label = label;
        g_keyboard->secret = (flags & ImGuiInputTextFlags_Password) != 0;
        g_keyboard->shift = g_keyboard->symbols = false;
        g_keyboard->focus = true;
    }
    return entered;
}
template <std::size_t N> bool field(const char* label, const char* id, char (&buffer)[N], ImGuiInputTextFlags flags = 0) {
    return field(label, id, buffer, N, flags);
}
bool secret(const char* label, const char* id, char* buffer, std::size_t size) {
    return field(label, id, buffer, size, ImGuiInputTextFlags_Password);
}
template <std::size_t N> bool secret(const char* label, const char* id, char (&buffer)[N]) { return secret(label, id, buffer, N); }

void label_cell(const char* label) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(label_width());
}

// A button that is greyed out (and does nothing) when not enabled.
bool button(const char* label, bool enabled = true, bool primary = false) {
    ImGui::BeginDisabled(!enabled);
    if (primary) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.42f, 0.78f, 1.0f));
    const bool pressed = ImGui::Button(label);
    if (primary) {
        ImGui::PopStyleColor();
        ImGui::SetItemDefaultFocus();
    }
    ImGui::EndDisabled();
    return pressed && enabled;
}

// The cursor on the item just drawn, once after its screen came (ImGui's own SetItemDefaultFocus counts only in a window's first
// frame; the screens change in an open one).
void main_item(OnlineUiState& s) {
    auto& g = *GImGui;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (!s.focus_main || ImGui::IsWindowAppearing() || window->RootWindowForNav != g.NavWindow) return;
    ImGui::SetFocusID(ImGui::GetItemID(), window);
    g.NavInitRequest = false;
    g.NavInitResult.Clear();
    s.focus_main = false;
}

std::string play_time(std::int64_t seconds) {
    return online::characters_api::time_played(seconds);
}

std::string clears_text(int clears) {
    std::string text;
    for (int i = 0; i < int(std::size(kDifficulties)); ++i)
        if (clears & (1 << i)) text += std::string(text.empty() ? "" : ", ") + kDifficulties[i];
    return text.empty() ? "none yet" : text;
}

std::string settings_line(const online::RoomSettings& s) {
    std::string text = std::string(online_difficulty_name(s.difficulty)) + ", camera " + camera_mode_name(s.camera_mode) + ", light " +
                       light_mode_name(s.light_mode);
    if (s.run.active()) text += ", code " + std::to_string(engine::randomizer::custom_flags(s.run.options)) + "-" + std::to_string(s.run.seed);
    else if (s.randomizer()) text += ", randomizer (seed " + std::to_string(s.rand_seed) + ")";
    return text;
}

std::string lower(std::string text) {
    for (auto& c : text)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return text;
}

// The banner over every screen: the gate, a newer version, this machine's
// refusal. (online_refusal_first: a build without a transport says its
// refusal before anything else, as the second screen's Online panel says it.)
void banner(online::OnlineLobby& lobby) {
    using online::Gate;
    if (online_refusal_first() && !lobby.refusal().empty()) {
        wrapped_colored(kWarn, lobby.refusal());
        ImGui::Spacing();
        return;
    }
    const auto gate = lobby.gate();
    if (gate != Gate::open && gate != Gate::unknown) {
        wrapped_colored(gate == Gate::checking ? ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled) : kWarn, lobby.gate_text());
        if (gate == Gate::unreachable || gate == Gate::maintenance) {
            if (button("Try again", !lobby.busy())) lobby.open();
        }
        ImGui::Spacing();
    }
    if (gate == Gate::open && lobby.newer_version())
        wrapped_colored(kAccent, "A newer version of the game is available. This one still works with the server.");
    if (!lobby.refusal().empty() && lobby.logged_in())
        wrapped_colored(kWarn, lobby.refusal()); // (it names the machine itself: online_refusal_for, env_refusal)
}

// The busy line and the message lines under the screen.
void footer(online::OnlineLobby& lobby) {
    if (lobby.busy()) {
        const int dots = int(std::fmod(ImGui::GetTime() * 3.0, 4.0));
        ImGui::TextDisabled("%s%.*s", lobby.busy_text().c_str(), dots, "...");
    }
    if (!lobby.error().empty()) wrapped_colored(kError, lobby.error());
    if (!lobby.info().empty()) wrapped_colored(kGood, lobby.info());
}

// "Remember me on this PC" (this device on Android), and
// what it keeps where (online/token_store.hpp: DPAPI, the Android Keystore).
std::string remember_label() { return std::string("Remember me on ") + kThisMachine; }
#ifdef SDL_PLATFORM_ANDROID
constexpr const char* kRememberNote =
    "Remember me keeps the login protected by this device's Android Keystore, for this app only; no password is stored.";
#else
constexpr const char* kRememberNote = "Remember me keeps the login protected for your Windows account in saves/online; no password is stored.";
#endif

void welcome(online::OnlineLobby& lobby) {
    wrapped((std::string("Play Digimon World 4 together over the DW4Online server: one online world, where up to four players share an "
                        "instance. Everyone plays an online character that starts from zero and is saved on the server; your own save on ") +
            (std::string(kThisMachine) + " is not used online.")).c_str());
    ImGui::Spacing();
    const bool open = lobby.gate() == online::Gate::open;
    if (button("Log in", open && !lobby.busy(), true)) lobby.go(Screen::login);
    ImGui::SameLine();
    if (button("Register", open && !lobby.busy() && lobby.status().registration_open)) lobby.go(Screen::register_account);
    ImGui::SameLine();
    if (button("Forgot the password?", open && !lobby.busy())) lobby.go(Screen::recover);
    if (open && !lobby.status().registration_open) wrapped_disabled("Registration is closed on this server.");
}

void login(online::OnlineLobby& lobby, OnlineUiState& s) {
    ImGui::SeparatorText("Log in");
    if (!lobby.recover_name().empty() && !s.login_name[0]) copy(s.login_name, lobby.recover_name());
    bool submit = field("User name", "##login_name", s.login_name);
    submit |= secret("Password", "##login_password", s.login_password);
    label_cell("");
    if (online::tokens_remembered()) ImGui::Checkbox(remember_label().c_str(), &s.login_remember);
    ImGui::Spacing();
    if (button("Log in", !lobby.busy(), true) || (submit && !lobby.busy())) {
        lobby.login(s.login_name, s.login_password, s.login_remember && online::tokens_remembered());
        wipe(s.login_password);
    }
    ImGui::SameLine();
    if (button("Back", !lobby.busy())) lobby.back();
    if (s.login_remember && online::tokens_remembered()) wrapped_disabled(kRememberNote);
}

void register_screen(online::OnlineLobby& lobby, OnlineUiState& s) {
    ImGui::SeparatorText("Register");
    bool submit = field("User name", "##reg_name", s.reg_name);
    submit |= secret("Password", "##reg_password", s.reg_password);
    submit |= secret("Password again", "##reg_again", s.reg_again);
    submit |= field("E-mail (optional)", "##reg_email", s.reg_email);
    label_cell("");
    if (online::tokens_remembered()) ImGui::Checkbox(remember_label().c_str(), &s.reg_remember);
    // (0.2.1: true with and without e-mail on the server; the server sends none by default.)
    wrapped_disabled(menu::kRegisterNote);
    ImGui::Spacing();
    if (button("Register", !lobby.busy(), true) || (submit && !lobby.busy())) {
        lobby.register_account(s.reg_name, s.reg_password, s.reg_again, s.reg_email, s.reg_remember && online::tokens_remembered());
        if (lobby.busy()) {
            wipe(s.reg_password);
            wipe(s.reg_again);
        }
    }
    ImGui::SameLine();
    if (button("Back", !lobby.busy())) lobby.back();
}

void recovery_code(online::OnlineLobby& lobby, bool registered) {
    ImGui::SeparatorText(registered ? "Account created" : "New password set");
    wrapped(registered ? "Your account is ready. This is its recovery code:" : "Your password is changed. This is your new recovery code "
                                                                                "(the old one no longer works):");
    ImGui::Spacing();
    static char code[96];
    copy(code, lobby.recovery_code());
    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::SetNextItemWidth(-1);
    ImGui::InputText("##recovery_code", code, sizeof code, ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_AutoSelectAll);
    ImGui::PopStyleColor();
    if (ImGui::Button("Copy")) copy_secret(lobby.recovery_code());
    ImGui::Spacing();
    wrapped_colored(kWarn, "Write it down or keep it somewhere safe. It is the only way back into the account if you forget the "
                           "password, and it is shown only now.");
    ImGui::Spacing();
    if (button("I saved it", true, true)) {
        // (Not left behind in this buffer or, after Copy, in the clipboard.)
        if (const char* clip = ImGui::GetClipboardText(); clip && !lobby.recovery_code().empty() && lobby.recovery_code() == clip)
            ImGui::SetClipboardText("");
        lobby.acknowledge_code();
        wipe(code);
    }
}

void recover(online::OnlineLobby& lobby, OnlineUiState& s) {
    ImGui::SeparatorText("Forgot the password");
    wrapped_disabled("With the recovery code you got at registration you set a new password (and get a new code).");
    bool submit = field("User name", "##rec_name", s.rec_name);
    submit |= field("Recovery code", "##rec_code", s.rec_code);
    submit |= secret("New password", "##rec_password", s.rec_password);
    submit |= secret("Password again", "##rec_again", s.rec_again);
    ImGui::Spacing();
    if (button("Set the new password", !lobby.busy(), true) || (submit && !lobby.busy())) {
        lobby.recover(s.rec_name, s.rec_code, s.rec_password, s.rec_again);
        if (lobby.busy()) {
            wipe(s.rec_password);
            wipe(s.rec_again);
            wipe(s.rec_code);
        }
    }
    ImGui::SameLine();
    if (button("Back", !lobby.busy())) lobby.back();
}

void account(online::OnlineLobby& lobby) {
    ImGui::SeparatorText("Account");
    label_cell("User name");
    ImGui::TextUnformatted(lobby.account().c_str());
    if (const auto& info = lobby.account_info()) {
        label_cell("E-mail");
        if (info->email.empty()) ImGui::TextDisabled("none");
        else ImGui::TextUnformatted(info->email.c_str());
        if (!info->created_at.empty()) {
            label_cell("Since");
            ImGui::TextUnformatted(info->created_at.substr(0, 10).c_str());
        }
    }
    label_cell(kThisMachineStart);
    ImGui::TextUnformatted(lobby.remembered() ? "remembers the login" : "forgets the login when the game ends");
    ImGui::SeparatorText("Online character");
    if (const auto& c = lobby.character()) {
        if (c->exists) {
            label_cell("Character");
            ImGui::Text("%s, %s, level %d%s", c->name.empty() ? "(no name)" : c->name.c_str(), c->digimon.c_str(), c->level,
                        lobby.shows_boxes() ? (", box " + std::to_string(lobby.chosen_box())).c_str() : "");
            label_cell("Played");
            ImGui::TextUnformatted(play_time(c->play_seconds).c_str());
            label_cell("Story clears");
            ImGui::TextUnformatted(clears_text(c->clears).c_str());
        } else {
            wrapped(lobby.no_character_text().c_str());
        }
        label_cell("Difficulty");
        ImGui::Text("up to %s (chosen at the Game Start)", kDifficulties[lobby.max_difficulty()]);
    } else {
        ImGui::TextDisabled("Loading...");
    }
    ImGui::Spacing();
    if (button("Change password", !lobby.busy())) lobby.go(Screen::change_password);
    ImGui::SameLine();
    if (lobby.shows_boxes()) {
        if (button("Your characters", !lobby.busy() && !lobby.in_world())) lobby.go(Screen::characters);
    } else if (button("Reset online character", !lobby.busy() && !lobby.in_world() && lobby.character() && lobby.character()->exists))
        lobby.go(Screen::reset_character);
    ImGui::SameLine();
    if (button("Log out", !lobby.busy() && !lobby.in_world())) lobby.logout();
    ImGui::SameLine();
    if (button("Log out everywhere", !lobby.busy() && !lobby.in_world())) lobby.logout_everywhere();
    ImGui::SameLine();
    if (button("Back", !lobby.busy(), true)) lobby.back();
    if (lobby.in_world()) wrapped_disabled("Go offline to log out.");
}

void change_password(online::OnlineLobby& lobby, OnlineUiState& s) {
    ImGui::SeparatorText("Change password");
    bool submit = secret("Current password", "##pw_current", s.pw_current);
    submit |= secret("New password", "##pw_next", s.pw_next);
    submit |= secret("Password again", "##pw_again", s.pw_again);
    wrapped_disabled("Your other devices are logged out; this one stays logged in.");
    ImGui::Spacing();
    if (button("Change", !lobby.busy(), true) || (submit && !lobby.busy())) {
        lobby.change_password(s.pw_current, s.pw_next, s.pw_again);
        if (lobby.busy()) {
            wipe(s.pw_current);
            wipe(s.pw_next);
            wipe(s.pw_again);
        }
    }
    ImGui::SameLine();
    if (button("Back", !lobby.busy())) lobby.back();
}

void reset_character(online::OnlineLobby& lobby, OnlineUiState& s) {
    ImGui::SeparatorText("Reset online character");
    if (const auto& c = lobby.character(); c && c->exists)
        wrapped(("Your online character " + (c->name.empty() ? std::string("(no name)") : c->name) + " (" + c->digimon + ", level " +
                 std::to_string(c->level) + ") ends, and so does its online story: your lobby and the instances you host start a new "
                 "story, and only Normal is open again. Your next online game starts a new character at level 1. An instance you host "
                 "ends.")
                    .c_str());
    wrapped_disabled("Your local save is not touched. The server keeps the old character for 30 days, so the staff can undo a reset made "
                     "by mistake.");
    const bool submit = secret("Password", "##reset_pw", s.reset_password);
    ImGui::Spacing();
    if (button("Reset", !lobby.busy(), true) || (submit && !lobby.busy())) {
        lobby.reset_character(s.reset_password);
        if (lobby.busy()) wipe(s.reset_password);
    }
    ImGui::SameLine();
    if (button("Back", !lobby.busy())) lobby.back();
}

// "Your characters" (release 0.4.0): the account's boxes, and what was erased and can still come back.
void characters_screen(online::OnlineLobby& lobby, OnlineUiState& s) {
    namespace chars = online::characters_api;
    ImGui::SeparatorText("Your characters");
    wrapped_disabled(chars::kPageNote);
    if (!lobby.characters_error().empty()) wrapped_colored(kWarn, lobby.characters_error());
    if (!lobby.characters()) {
        if (button("Back", !lobby.busy())) lobby.back();
        return;
    }
    // (A copy: a button may bring the page a new list or another screen.)
    const auto list = *lobby.characters();
    const int chosen = lobby.chosen_box();
    const auto now = chars::unix_now();
    const bool free = !lobby.busy();
    if (list.paused) wrapped_colored(kWarn, "The boxes above 1 are closed at the moment. What is in them stays.");
    for (const auto& box : list.boxes) {
        // (An empty box the server does not offer is not shown.)
        if (box.state == chars::BoxState::empty && box.box > list.max_boxes) continue;
        ImGui::PushID(box.box);
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("Box %d", box.box);
        ImGui::SameLine(label_width() * 0.5f);
        if (box.preset != chars::Preset::normal) {
            ImGui::TextColored(ImVec4(0.82f, 0.65f, 1.0f, 1.0f), "%s", chars::badge(box.preset));
            ImGui::SameLine();
        }
        if (box.state == chars::BoxState::living) {
            if (box.box == chosen) ImGui::TextColored(kAccent, "%s", chars::short_text(box).c_str());
            else ImGui::TextUnformatted(chars::short_text(box).c_str());
            ImGui::SameLine();
        }
        ImGui::TextDisabled("%s%s", chars::detail_text(box, now).c_str(), box.locked && !list.paused ? "   closed at the moment" : "");
        ImGui::Dummy(ImVec2(0, 0));
        ImGui::SameLine(label_width() * 0.5f);
        // (Its first button: the cursor starts on the chosen box's.)
        const auto play_button = [&](const char* label) {
            const bool pressed = button(label, free && !box.locked, box.box == chosen);
            if (box.box == chosen) main_item(s);
            if (pressed) lobby.play_box(box.box);
        };
        switch (box.state) {
        case chars::BoxState::empty: play_button("New character"); break;
        case chars::BoxState::taken:
            play_button("Start");
            ImGui::SameLine();
            if (button("Give back", free)) lobby.give_back(box.box);
            break;
        case chars::BoxState::living:
            play_button("Play");
            ImGui::SameLine();
            if (button("History (website)")) online::open_website(online::WebPage::character, lobby.account(), box.box);
            ImGui::SameLine();
            if (button("Erase", free && !box.playing)) lobby.open_erase(box.box);
            break;
        }
        ImGui::PopID();
    }
    if (!list.ended.empty()) {
        ImGui::Spacing();
        ImGui::SeparatorText("Erased");
        for (const auto& ended : list.ended) {
            ImGui::PushID(int(ended.character & 0x7FFFFFFF));
            const auto lock = lobby.bring_back_lock(ended);
            if (button("Bring back", free && lock.empty())) lobby.open_bring_back(ended.character);
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(chars::short_text(ended).c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("box %d, until %s", ended.box, chars::date_text(ended.until).c_str());
            if (!lock.empty()) wrapped_disabled(lock.c_str());
            ImGui::PopID();
        }
    }
    if (!online::website_note().empty()) wrapped_disabled(online::website_note().c_str());
    ImGui::Spacing();
    ImGui::Separator();
    if (button("Back", free)) lobby.back();
}

void erase_screen(online::OnlineLobby& lobby, OnlineUiState& s) {
    namespace chars = online::characters_api;
    const auto& box = lobby.to_erase();
    ImGui::SeparatorText(chars::erase_title(box).c_str());
    wrapped(chars::erase_text(box).c_str());
    ImGui::Spacing();
    secret("Password", "##erase_pw", s.erase_password);
    // (Enter in a field erases nothing: only the button does.)
    ImGui::TextUnformatted(chars::erase_field(box).c_str());
    field("Name", "##erase_name", s.erase_name);
    ImGui::Spacing();
    const bool keep = button("Keep it", !lobby.busy(), true);
    main_item(s);
    if (keep) {
        lobby.back();
        return;
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.16f, 0.14f, 1.0f));
    const bool erase = button("Erase", !lobby.busy());
    ImGui::PopStyleColor();
    if (erase) {
        lobby.erase_character(s.erase_password, s.erase_name);
        if (lobby.busy()) wipe(s.erase_password);
    }
}

void bring_back_screen(online::OnlineLobby& lobby, OnlineUiState& s) {
    namespace chars = online::characters_api;
    const auto& ended = lobby.to_bring_back();
    ImGui::SeparatorText(chars::bring_back_title(ended).c_str());
    wrapped(chars::bring_back_text(ended).c_str());
    ImGui::Spacing();
    const bool submit = secret("Password", "##bring_pw", s.bring_back_password);
    ImGui::Spacing();
    if (button("Bring back", !lobby.busy(), true) || (submit && !lobby.busy())) {
        lobby.bring_back(s.bring_back_password);
        if (lobby.busy()) wipe(s.bring_back_password);
    }
    ImGui::SameLine();
    if (button("Back", !lobby.busy())) lobby.back();
}

// The website's pages in the system browser (0.2.6 W9): the logged-in player's profile and the leaderboards; the line
// under them names the address (also when the browser could not be opened).
void website_buttons(const online::OnlineLobby& lobby) {
    if (button("Open my profile", !lobby.account().empty())) online::open_website(online::WebPage::profile, lobby.account());
    ImGui::SameLine();
    if (button("Leaderboards")) online::open_website(online::WebPage::leaderboards, lobby.account());
    if (!online::website_note().empty()) wrapped_disabled(online::website_note().c_str());
}

void home(online::OnlineLobby& lobby) {
    ImGui::AlignTextToFramePadding();
    ImGui::Text("Logged in as %s", lobby.account().c_str());
    ImGui::SeparatorText("Online");
    const bool can = lobby.can_play() && !lobby.busy();
    if (button(lobby.play_label().c_str(), can, true)) lobby.play();
    if (lobby.shows_boxes()) {
        ImGui::SameLine();
        if (button("Your characters", !lobby.busy())) lobby.go(Screen::characters);
    } else if (const auto why = lobby.characters_missing(); !why.empty()) {
        wrapped_colored(kWarn, why);
    }
    if (button("Settings", !lobby.busy())) lobby.go(Screen::settings);
    ImGui::SameLine();
    if (button("Account", !lobby.busy())) lobby.go(Screen::account);
    ImGui::SameLine();
    if (button("Log out", !lobby.busy())) lobby.logout();
    if (lobby.test_account()) {
        wrapped("Test account. All difficulties are open. Play solo or host an admin. Use /help in chat for test commands.");
        wrapped_disabled("Your runs stay off leaderboards. Trading and public profiles are disabled.");
        return;
    }
    if (button(lobby.friends_label().c_str(), !lobby.busy())) lobby.go(Screen::friends);
    if (button("Daily and weekly quests", !lobby.busy())) lobby.go(Screen::quests);
    if (button("Choose a look", !lobby.busy())) lobby.go(Screen::appearance);
    if (button("Player trade (website)")) online::open_website(online::WebPage::trade, lobby.account());
    website_buttons(lobby);
    ImGui::Spacing();
    if (const auto& counts = lobby.world_counts())
        ImGui::TextDisabled("Online now: %d %s, %d %s", counts->players, counts->players == 1 ? "player" : "players", counts->instances,
                            counts->instances == 1 ? "instance" : "instances");
    wrapped_disabled("Play takes you to your own lobby with your online character and your own story. Leaving home for a field puts "
                     "you into an instance of that area: a running one you may join, or a new one you host.");
}

void look_screen(online::OnlineLobby& lobby) {
    if (button("Back", !lobby.busy())) {
        lobby.back();
        return;
    }
    ImGui::SameLine();
    if (button("Look on website")) online::open_website(online::WebPage::look, lobby.account());
    ImGui::SeparatorText("Choose a look");
    const auto& editor = lobby.appearance();
    if (!editor) return;
    ImGui::BeginDisabled(lobby.busy());
    for (std::size_t i = 0; i < online::look::groups.size(); ++i) {
        const auto& group = online::look::groups[i];
        if (ImGui::BeginCombo(group.title, group.names[std::size_t(editor->picks[i])].data())) {
            for (int id = 0; id < int(group.names.size()); ++id) {
                if (!group.allows(id, editor->staff)) continue;
                const bool selected = editor->picks[i] == id;
                if (ImGui::Selectable(group.names[std::size_t(id)].data(), selected)) lobby.choose_look(i, id);
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    }
    if (editor->picks[0] == 0) wrapped_disabled("Choose a symbol to show name and ground effects.");
    if (button("Save look")) lobby.save_look();
    ImGui::EndDisabled();
}

void quest_screen(online::OnlineLobby& lobby) {
    if (button("Back")) {
        lobby.back();
        return;
    }
    ImGui::SameLine();
    if (button("Refresh quests", lobby.can_refresh_quests())) lobby.refresh_quests();
    if (!lobby.quest_error().empty()) wrapped_colored(kWarn, lobby.quest_error());
    else if (!lobby.quests()) wrapped_disabled("Loading quests...");
    else {
        const auto& board = *lobby.quests();
        for (const bool weekly : {false, true}) {
            ImGui::SeparatorText(weekly ? "Weekly quests" : "Daily quests");
            ImGui::TextDisabled("Resets %s", (weekly ? board.weekly_reset : board.daily_reset).c_str());
            for (const auto& q : board.quests) {
                if (q.weekly != weekly) continue;
                ImGui::TextUnformatted(q.progress_text().c_str());
                ImGui::ProgressBar(float(q.progress) / float(q.goal), ImVec2(-1, 5), "");
                ImGui::TextDisabled("%s", q.reward_text().c_str());
            }
        }
        wrapped_disabled("Online stats update about once a minute. Rewards arrive automatically.");
    }
}

void friends_screen(online::OnlineLobby& lobby, OnlineUiState& s) {
    using online::api::FriendAction;
    ImGui::SeparatorText(lobby.friends_label().c_str());
    if (button("Back")) {
        lobby.back();
        return;
    }
    ImGui::SameLine();
    if (button("Refresh", lobby.can_refresh_friends())) lobby.refresh_friends();
    if (button(lobby.mail_preview().empty() ? "Preview private mail" : "Hide private mail")) lobby.toggle_mail();
    if (button("Write mail and check deliveries (website)")) online::open_website(online::WebPage::mail, lobby.account());
    if (!lobby.mail_preview().empty()) {
        ImGui::SeparatorText("Latest incoming mail");
        for (const auto& line : lobby.mail_preview()) wrapped(line.c_str());
        ImGui::Separator();
    }
    const bool ready = !lobby.busy() && !lobby.friends_busy();
    if (!lobby.friends_error().empty()) wrapped_colored(kWarn, lobby.friends_error());
    const bool enter = field("User name", "##friend_name", s.friend_name);
    if ((button("Send friend request", ready && s.friend_name[0]) || enter) && ready &&
        lobby.friend_action(FriendAction::send, s.friend_name)) wipe(s.friend_name);
    footer(lobby); // Keep feedback near the input, even with a long list.
    if (!lobby.friends()) {
        if (lobby.friends_error().empty()) ImGui::TextDisabled("Updating friends...");
        return;
    }
    const auto& list = *lobby.friends();
    if (!list.incoming.empty()) ImGui::SeparatorText("Received requests");
    for (const auto& name : list.incoming) {
        ImGui::PushID(name.c_str());
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(name.c_str());
        ImGui::SameLine();
        if (button("Accept", ready)) lobby.friend_action(FriendAction::accept, name);
        ImGui::SameLine();
        if (button("Decline", ready)) lobby.friend_action(FriendAction::decline, name);
        ImGui::PopID();
    }
    if (!list.outgoing.empty()) ImGui::SeparatorText("Sent requests");
    for (const auto& name : list.outgoing) {
        ImGui::PushID(name.c_str());
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(name.c_str());
        ImGui::SameLine();
        if (button("Cancel request", ready)) lobby.friend_action(FriendAction::cancel, name);
        ImGui::PopID();
    }
    ImGui::SeparatorText("Your friends");
    if (list.players.empty()) wrapped_disabled("No friends yet. Enter a player's exact account name above.");
    for (const auto& player : list.players) {
        ImGui::PushID(player.name.c_str());
        ImGui::TextColored(player.online ? kGood : ImGui::GetStyleColorVec4(ImGuiCol_Text), "%s", player.name.c_str());
        ImGui::SameLine();
        wrapped_disabled(player.status.c_str());
        if (s.friend_remove == player.name) {
            wrapped(("Remove " + player.name + " from your friends?").c_str());
            if (button("Cancel")) s.friend_remove.clear();
            ImGui::SameLine();
            if (button("Remove friend", ready) && lobby.friend_action(FriendAction::remove, player.name))
                s.friend_remove.clear();
        } else {
            if (s.party.active && player.online) {
                const auto lock = friend_invite_lock(s.party, player);
                if (button("Invite to party", lock.empty())) s.party_ask.invite_name = player.name;
                if (!lock.empty()) ImGui::SetItemTooltip("%s", lock.c_str());
                ImGui::SameLine();
            }
            if (button("Remove...", ready)) s.friend_remove = player.name;
        }
        ImGui::PopID();
    }
}

const char* kVisibilities[] = {"Public", "Friends", "Private"};

void settings_screen(online::OnlineLobby& lobby, OnlineUiState& s) {
    ImGui::SeparatorText("Online settings");
    if (!s.settings_filled) {
        if (const auto& prefs = lobby.prefs()) {
            s.set_visibility = online::api::visibility_index(prefs->default_visibility);
            s.set_camera = prefs->settings.camera_mode;
            s.set_light = prefs->settings.light_mode;
            s.settings_filled = true;
        } else {
            ImGui::TextDisabled("Loading...");
        }
    }
    label_cell("Default visibility");
    ImGui::SetNextItemWidth(-1);
    ImGui::Combo("##set_visibility", &s.set_visibility, kVisibilities, 3);
    label_cell("Camera");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##set_camera", camera_mode_name(s.set_camera))) {
        for (int m = 0; m < 2; ++m)
            if (ImGui::Selectable(camera_mode_name(m), s.set_camera == m)) s.set_camera = m;
        ImGui::EndCombo();
    }
    label_cell("Light");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##set_light", light_mode_name(s.set_light))) {
        for (int m = 0; m < 2; ++m)
            if (ImGui::Selectable(light_mode_name(m), s.set_light == m)) s.set_light = m;
        ImGui::EndCombo();
    }
    wrapped_disabled(kOnlineRandomizerNote);
    wrapped_disabled("Your settings count at home and in every instance you host; as a guest you play with the host's. The difficulty "
                     "is your character's: you choose it at the Game Start. Online there are no cheats and no rebalancing, "
                     "and every stage loads fast.");
    ImGui::Spacing();
    if (button("Save", !lobby.busy() && s.settings_filled, true)) {
        online::api::OnlinePrefs prefs;
        prefs.default_visibility = online::api::visibility_key(s.set_visibility);
        prefs.settings.camera_mode = s.set_camera;
        prefs.settings.light_mode = s.set_light;
        lobby.save_settings(prefs);
        s.settings_filled = false;
    }
    ImGui::SameLine();
    if (button("Back", !lobby.busy())) {
        s.settings_filled = false;
        lobby.back();
    }
}

void confirm(online::OnlineLobby& lobby) {
    ImGui::SeparatorText("Start online?");
    wrapped("The game you are playing now ends: progress since your last save is lost.");
    ImGui::Spacing();
    wrapped_disabled("Online progress saves automatically during play, when you change areas and when you go offline. "
                     "Your local save stays as it is.");
    ImGui::Spacing();
    if (button("Start online", !lobby.busy(), true)) lobby.confirm_start();
    ImGui::SameLine();
    if (button("Cancel", !lobby.busy())) lobby.cancel_start();
}

void starting(online::OnlineLobby& lobby) {
    ImGui::SeparatorText("Starting");
    if (!lobby.busy()) ImGui::TextDisabled("Starting the online game...");
    if (button("Back", !lobby.busy())) lobby.back();
}

// The chat's Write field at `place` takes the keyboard next (its item is
// drawn later). Called where a button was pressed: with a controller the
// chat's own keyboard opens, with the mouse or the keyboard the field types.
void ask_write(OnlineUiState& s, ChatPlace place) {
    const bool mouse = ImGui::IsMouseReleased(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Left);
    s.chat_write_focus = place;
    s.chat_write_pad = !mouse && GImGui->NavInputSource == ImGuiInputSource_Gamepad;
}

// The player card (round I1b, 19.5.2 / 19.5.4 / 19.16) of the member chosen
// on the Instance page: *Whisper* and *Block* (CH4: the chat's line and
// "/block"), *Report* with the fixed list of reasons (no free text; CH4
// adds "Offensive chat") and, for the host and staff playing in the instance, *Remove* with
// its question (19.5.6; the bar's length is the server's, so the
// question names none). The host sends
// what was confirmed (INSTANCE_OP remove, REPORT); the relay's answers
// come as toasts.
void player_card(online::OnlineLobby& lobby, OnlineUiState& s, const RoomLive& live) {
    if (s.card_member == 0) return;
    const RoomLive::Member* who = nullptr;
    for (const auto& m : live.members)
        if (m.member == s.card_member && m.member != live.member) who = &m;
    if (!who) {
        // (The member left the instance: the card closes; a question with it.)
        s.card_member = 0;
        s.card_remove_asked = s.card_report_open = s.card_block_asked = false;
        return;
    }
    { online::look::Name name(who->style); ImGui::SeparatorText(who->name.c_str()); }
    if (who->level > 0) ImGui::TextDisabled("Lv %d   %s", who->level, area_line(who->stage).c_str());
    if (const auto rules = live.card_rules(who->style); !rules.empty()) wrapped_disabled(rules.c_str());
    const auto focus = [&] {
        if (s.card_focus && !ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
            // (A pad's A on the row had the cursor shown already, a click
            // hides it; a UI script's card opens it as the pad does.)
            if (s.card_cursor) ImGui::SetNavCursorVisible(true);
            s.card_focus = s.card_cursor = false;
        }
    };
    if (s.card_remove_asked) {
        wrapped(("Remove " + who->name + " from your instance? They can't rejoin it for a while.").c_str());
        focus();
        if (button("Remove##confirm", !lobby.busy(), true)) {
            s.remove_requested = who->member;
            s.card_member = 0;
            s.card_remove_asked = false;
        }
        ImGui::SameLine();
        if (button("Cancel##remove", !lobby.busy())) s.card_remove_asked = false;
        return;
    }
    if (s.card_block_asked) {
        wrapped(("Block " + who->name + "? Neither of you sees the other's chat lines.").c_str());
        focus();
        if (button("Block##confirm", !lobby.busy(), true)) {
            s.chat_ask.block = who->name;
            s.card_member = 0;
            s.card_block_asked = false;
        }
        ImGui::SameLine();
        if (button("Cancel##block", !lobby.busy())) s.card_block_asked = false;
        return;
    }
    if (s.card_report_open) {
        wrapped(("Report " + who->name + " for:").c_str());
        // (The instance card lists Offensive chat after the four older reasons.)
        static constexpr int kOrder[] = {1, 2, 3, 0, 4};
        for (int i = 0; i < 5; ++i) {
            const auto& reason = online::chat::kReportReasons[kOrder[i]];
            if (i > 0) ImGui::SameLine();
            if (i == 0) focus();
            if (button((std::string(reason.name) + "##reason").c_str(), !lobby.busy())) {
                s.report_requested = who->member;
                s.report_reason_requested = int(reason.reason);
                s.card_member = 0;
                s.card_report_open = false;
            }
        }
        if (button("Cancel##report", !lobby.busy())) s.card_report_open = false;
        return;
    }
    focus();
    if (button("Whisper", !lobby.busy())) {
        s.chat_ask.whisper = who->name;
        ask_write(s, ChatPlace::menu);
        s.card_member = 0;
    }
    // P2: Invite to party (greyed with the reason when the relay would refuse).
    const std::string* party_grey = nullptr;
    if (s.party.active) {
        ImGui::SameLine();
        party_grey = party_card_button(s, who->member);
    }
    ImGui::SameLine();
    if (button("Block", !lobby.busy())) {
        s.card_block_asked = true;
        s.card_focus = true;
    }
    ImGui::SameLine();
    if (button("Report", !lobby.busy())) {
        s.card_report_open = true;
        s.card_focus = true;
    }
    if (live.may_remove && !who->owner) {
        ImGui::SameLine();
        if (button("Remove", !lobby.busy())) {
            s.card_remove_asked = true;
            s.card_focus = true;
        }
    }
    ImGui::SameLine();
    if (button("Close##card", !lobby.busy())) s.card_member = 0;
    if (party_grey) ImGui::TextDisabled("%s", party_grey->c_str());
}

// The playing screen: the F1 Online tab's *Instance* page (19.5.4): the own
// instance's host, visibility (the host cycles it), members and *Leave
// instance*; at home the own lobby. Then the character and *Go offline*.
void playing(online::OnlineLobby& lobby, OnlineUiState& s, const RoomLive* live) {
    // Release 0.2.6 (the chat design 6): the party invite first: A accepts,
    // B on the row (or Decline) declines, and the menu closes.
    if (live && live->active && live->party_invite != 0) {
        ImGui::SeparatorText("Party invite");
        wrapped(live->party_invite_text.c_str());
        const std::uint32_t id = live->party_invite;
        if (s.focus_party && !ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
            ImGui::SetNavCursorVisible(true);
            s.focus_party = false;
            s.focus_pending = false;
        }
        if (button("Accept##party", true)) {
            s.party_answer = 1;
            s.party_answer_id = id;
            s.close_requested = true;
        }
        const bool focused = ImGui::IsItemFocused();
        ImGui::SameLine();
        if (button("Decline##party", true) ||
            (focused && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)))) {
            s.party_answer = 2;
            s.party_answer_id = id;
            s.close_requested = true;
        }
        ImGui::SameLine();
        prompt_text_disabled("{OK} Accept  {BACK} Decline");
    } else {
        s.focus_party = false;
    }
    // Protocol 58: the way to a party member, where the line's "{MENU} cancel" leads.
    if (live && live->active && !live->follow_line.empty()) {
        ImGui::SeparatorText("Party");
        wrapped(live->follow_line.c_str());
        if (live->follow_cancellable && button("Cancel##followline")) s.party_ask.join_cancel = true;
    }
    // Round I1b (19.30.6): the *Go along* box first: A goes along (on the own
    // waiting row A cancels), B closes the menu and that offer's notices.
    if (live && live->active && !live->go_rows.empty()) {
        ImGui::SeparatorText("Go along");
        bool first = true;
        for (const auto& row : live->go_rows) {
            const bool usable = !row.closing && (row.own ? row.cancellable : row.grey.empty());
            const std::string label = (row.own && !live->go_line.empty() ? live->go_line : row.text) + "##go" + std::to_string(row.id);
            if (s.focus_go && (s.focus_go_id == 0 ? first : row.id == s.focus_go_id) && !ImGui::IsWindowAppearing()) {
                ImGui::SetKeyboardFocusHere();
                // (The menu opened by a button, View or F1: the cursor shows
                // on the row, so the first A goes along or cancels. ImGui
                // activates only with a visible cursor, and the focus request
                // leaves it hidden: the first A only showed it; round I1b's
                // integration review.)
                ImGui::SetNavCursorVisible(true);
                s.focus_go = false;
                s.focus_pending = false;
            }
            if (button(label.c_str(), usable)) {
                if (row.own) s.go_cancel_requested = row.cancellable;
                else s.go_requested = row.id;
            }
            const bool focused = ImGui::IsItemFocused();
            ImGui::SameLine();
            if (row.closing) ImGui::TextDisabled(" ");
            // (The F1 menu's buttons as the controller's pictures, as the page's other hints: round I1b's integration.)
            else if (row.own) prompt_text_disabled(row.cancellable ? "{OK} Cancel" : " "); // (stamped or going: nothing to cancel)
            else if (!row.grey.empty()) ImGui::TextDisabled("%s", row.grey.c_str());
            else prompt_text_disabled("{OK} Go along");
            if (focused && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
                s.go_closed = row.id;
                s.close_requested = true;
            }
            first = false;
        }
        prompt_text_disabled("{BACK} Close");
        // (The row to focus is gone: the first row then.)
        if (s.focus_go && !ImGui::IsWindowAppearing()) s.focus_go_id = 0;
        // (A View press within a notice's first half second: the cursor goes
        // to the page's first item below the box, hidden, so a reflexive A
        // goes nowhere: it only shows the cursor.)
        if (s.focus_below_go && !ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
            s.focus_below_go = false;
            s.focus_pending = false;
        }
    } else {
        s.focus_go = false;
        // (Only the party invite's box above: the same first item below it.)
        if (live && live->active && live->party_invite != 0) {
            if (s.focus_below_go && !ImGui::IsWindowAppearing()) {
                ImGui::SetKeyboardFocusHere();
                s.focus_below_go = false;
                s.focus_pending = false;
            }
        } else {
            s.focus_below_go = false;
        }
    }
    ImGui::SeparatorText("Instance");
    if (!live || !live->active) {
        ImGui::TextDisabled("Entering the server...");
    } else if (live->wid == 0) {
        wrapped("You're at home: your own lobby, your own story.");
        wrapped_disabled("Leave your lobby for a field to join a running instance of that area, or to start one you host.");
    } else {
        label_cell("Host");
        if (live->is_host) ImGui::TextColored(kAccent, "you");
        else ImGui::TextUnformatted(live->host_name.c_str());
        if (!live->run_line.empty()) wrapped_disabled(live->run_line.c_str());
        label_cell("Visibility");
        const int vis = std::clamp(live->visibility, 0, 2);
        if (live->is_host) {
            // (Opened from the status window's "View: change": A cycles the
            // visibility at once. Not in the window's first frame, where the
            // request would find no item.)
            if (s.focus_visibility && !ImGui::IsWindowAppearing()) {
                ImGui::SetKeyboardFocusHere();
                ImGui::SetNavCursorVisible(true); // (the first A changes it, as on the Go along row)
                s.focus_visibility = false;
                s.focus_pending = false;
            }
            if (button((std::string(kVisibilities[vis]) + "##visibility").c_str(), !lobby.busy())) s.visibility_requested = (vis + 1) % 3;
            ImGui::SameLine();
            prompt_text_disabled("{OK} change");
        } else {
            ImGui::TextUnformatted(kVisibilities[vis]);
            s.focus_visibility = false;
        }
        if (ImGui::BeginTable("members", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Player", ImGuiTableColumnFlags_WidthStretch, 2.0f);
            ImGui::TableSetupColumn("Stage", ImGuiTableColumnFlags_WidthStretch, 3.0f);
            ImGui::TableSetupColumn("Lv", ImGuiTableColumnFlags_WidthStretch, 0.45f);
            ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthStretch, 1.1f);
            ImGui::TableHeadersRow();
            for (const auto& m : live->members) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                const bool you = m.member == live->member;
                const std::string tags = you && m.owner ? " (you, host)" : you ? " (you)" : m.owner ? " (host)" : "";
                {
                    online::look::Name member_name(m.style);
                    if (you) wrapped_colored(kAccent, m.name + tags);
                    else if (member_button(m.name + tags, m.member, s.card_member == m.member)) {
                        // (A on another member's row: its player card below the table, round I1b.)
                        s.card_member = s.card_member == m.member ? 0 : m.member;
                        s.card_remove_asked = s.card_report_open = s.card_block_asked = false;
                        s.card_focus = s.card_member != 0;
                    }
                }
                ImGui::TableNextColumn();
                wrapped(area_line(m.stage).c_str());
                ImGui::TableNextColumn();
                if (m.level > 0) ImGui::Text("%d", m.level);
                else ImGui::TextDisabled("-");
                ImGui::TableNextColumn();
                if (!m.connected) ImGui::TextColored(kWarn, "reconnecting");
                else if (m.lagging) ImGui::TextColored(kWarn, "lagging");
                else ImGui::TextColored(kGood, "online");
            }
            ImGui::EndTable();
        }
        player_card(lobby, s, *live);
        if (!s.leave_instance_asked) {
            if (button("Leave instance", !lobby.busy())) s.leave_instance_asked = true;
        } else {
            wrapped(live->is_host ? "End the instance for everyone?" : ("Leave " + live->host_name + "'s instance? You return to your lobby.").c_str());
            if (button("Yes", !lobby.busy(), true)) {
                s.leave_instance_requested = true;
                s.leave_instance_asked = false;
            }
            ImGui::SameLine();
            if (button("No", !lobby.busy())) s.leave_instance_asked = false;
        }
    }
    ImGui::SeparatorText("You");
    if (live && live->active) {
        if (live->own_style & online::look::extras) {
            { online::look::Name badge(live->own_style); ImGui::Text("Look: %s", online::look::label(live->own_style).c_str()); }
            if (button("Change look", !lobby.busy())) lobby.go(Screen::appearance);
        }
        if (live->in_game) {
            if (!live->character.empty()) wrapped_disabled(live->character.c_str());
            if (!live->story.empty()) wrapped_disabled(live->story.c_str());
        } else if (const auto& c = lobby.character(); c && c->exists)
            wrapped_disabled(("You play " + (c->name.empty() ? std::string("your online character") : c->name) + " (" + c->digimon + ", level " +
                              std::to_string(c->level) + (lobby.shows_boxes() ? ", box " + std::to_string(lobby.chosen_box()) : std::string()) + "): Play loads it into your lobby. A character made with Create Digimon is not "
                              "saved online.")
                                 .c_str());
        else
            wrapped_disabled((std::string("Your online character starts new: Play takes you to Create Digimon (your save on ") + kThisMachine +
                              " is not used).")
                                 .c_str());
    }
    if (const auto& counts = lobby.world_counts())
        ImGui::TextDisabled("Online now: %d %s, %d %s", counts->players, counts->players == 1 ? "player" : "players", counts->instances,
                            counts->instances == 1 ? "instance" : "instances");
    if (lobby.logged_in() && !lobby.test_account() && button(lobby.friends_label().c_str(), !lobby.busy())) lobby.go(Screen::friends);
    if (!lobby.test_account() && s.chat.active && ImGui::CollapsingHeader("Quest groups")) {
        wrapped("Accept the same quest in the lobby and match the difficulty. Listing shows your name, quest, mode and group size.");
        if (button("Find groups")) s.chat_ask.send.emplace_back("/lfg");
        if (button("List my quest for 5 minutes")) s.chat_ask.send.emplace_back("/lfg post");
        if (button("Check party quests")) s.chat_ask.send.emplace_back("/lfg check");
        if (button("Remove my listing")) s.chat_ask.send.emplace_back("/lfg close");
        int index = 0;
        for (const auto& row : s.chat.finder) {
            ImGui::PushID(++index);
            if (row.command.empty()) wrapped(row.label.c_str());
            else if (button(row.label.c_str())) s.chat_ask.send.push_back(row.command);
            ImGui::PopID();
        }
    }
    if (lobby.logged_in() && !lobby.test_account() && button("Daily and weekly quests", !lobby.busy())) lobby.go(Screen::quests);
    if (!lobby.test_account()) website_buttons(lobby);
    if (live && live->leave_prompt) prompt_text("Go offline? (you held {B} + {X} + {START})", false, ImGui::GetColorU32(kAccent));
    if (!s.leave_asked && !(live && live->leave_prompt)) {
        if (live && live->active) {
            if (button("Play", true, true)) s.close_requested = true;
            ImGui::SameLine();
        }
        if (button("Go offline", !lobby.busy())) s.leave_asked = true;
    } else {
        wrapped("Go offline? The online game ends and you return to the title; your online character is saved first.");
        // (When the question opens the controller's focus goes to its buttons, asked in its first two frames since a
        // window's first frame measures itself hidden: it stood in the members table's header, round 59 review.)
        s.leave_prompt_frames = s.leave_prompt_frame == ImGui::GetFrameCount() - 1 ? s.leave_prompt_frames + 1 : 0;
        s.leave_prompt_frame = ImGui::GetFrameCount();
        if (s.leave_prompt_frames < 2) ImGui::SetKeyboardFocusHere();
        if (button("Go offline", !lobby.busy(), true)) {
            lobby.request_leave();
            s.leave_asked = false;
        }
        ImGui::SameLine();
        if (button("Stay", !lobby.busy())) {
            s.leave_asked = false;
            // (The prompt of B + X + START is the host's: it closes there.)
            if (live && live->leave_prompt) s.stay_requested = true;
        }
    }
}

// The on-screen keyboard (a modal over the screens): the keys in a grid the
// D-pad moves through, A types the focused key; X deletes, Y switches the
// capitals, B, START or Done close it. The mouse clicks the keys too.
void keyboard_popup(OnlineUiState::Keyboard& k) {
    if (!k.open || !k.target) return;
    // (Once a frame: F1's Online tab draws the online screens and the LAN
    // page, each with this call; a second Begin of the same popup would take
    // every key twice: two characters per A, X deleting two.)
    if (k.drawn_frame == ImGui::GetFrameCount()) return;
    k.drawn_frame = ImGui::GetFrameCount();
    if (!ImGui::IsPopupOpen("##keyboard")) ImGui::OpenPopup("##keyboard");
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("##keyboard", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar |
                                    ImGuiWindowFlags_NoSavedSettings))
        return;
    const std::size_t length = std::strlen(k.target);
    auto type = [&](char c) {
        const std::size_t n = std::strlen(k.target);
        if (n + 1 < k.size) {
            k.target[n] = c;
            k.target[n + 1] = 0;
        }
    };
    auto erase = [&] {
        const std::size_t n = std::strlen(k.target);
        if (n) k.target[n - 1] = 0;
    };
    bool done = false;
    const float key = ImGui::GetFrameHeight() * 1.6f;
    const float row_width = key * 10 + ImGui::GetStyle().ItemSpacing.x * 9;
    ImGui::TextUnformatted(k.label.c_str());
    {
        // The text so far (a password as stars), with the cursor.
        std::string shown = k.secret ? std::string(length, '*') : std::string(k.target);
        shown += "_";
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
        ImGui::BeginChild("##typed", ImVec2(row_width, ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav);
        ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().FramePadding.x, ImGui::GetStyle().FramePadding.y));
        ImGui::TextColored(kAccent, "%s", shown.c_str());
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }
    static const char* const kLetters[4] = {"1234567890", "qwertyuiop", "asdfghjkl'", "zxcvbnm-_."};
    static const char* const kSymbols[4] = {"!@#$%&*()=", "+/\\:;,?\"~^", "[]{}<>|`.-", "_'@#!?.,-+"};
    for (int row = 0; row < 4; ++row) {
        const char* keys = k.symbols ? kSymbols[row] : kLetters[row];
        for (int col = 0; keys[col]; ++col) {
            char c = keys[col];
            if (k.shift && c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
            const char label[2] = {c, 0};
            ImGui::PushID(row * 16 + col);
            if (col) ImGui::SameLine();
            if (ImGui::Button(label, ImVec2(key, key))) type(c);
            if (row == 1 && col == 0) {
                ImGui::SetItemDefaultFocus();
                if (k.focus) {
                    ImGui::SetKeyboardFocusHere(-1);
                    k.focus = false;
                }
            }
            ImGui::PopID();
        }
    }
    const float wide = (row_width - ImGui::GetStyle().ItemSpacing.x * 4) / 5;
    if (ImGui::Button(k.shift ? "abc" : "ABC", ImVec2(wide, key))) k.shift = !k.shift;
    ImGui::SameLine();
    if (ImGui::Button(k.symbols ? "Letters" : "Symbols", ImVec2(wide, key))) k.symbols = !k.symbols;
    ImGui::SameLine();
    if (ImGui::Button("Space", ImVec2(wide, key))) type(' ');
    ImGui::SameLine();
    if (ImGui::Button("Delete", ImVec2(wide, key))) erase();
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.42f, 0.78f, 1.0f));
    if (ImGui::Button("Done", ImVec2(wide, key))) done = true;
    ImGui::PopStyleColor();
    // The controller's shortcuts (and the keyboard's Esc / Backspace).
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft) || ImGui::IsKeyPressed(ImGuiKey_Backspace)) erase();
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false)) k.shift = !k.shift;
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        done = true;
    // (The keyboard's own keys while it is the device in use: it has no
    // Capitals key, Shift types them.)
    const auto* prompts = ButtonPrompts::active_prompts();
    if (prompts && prompts->family() == PadFamily::keyboard) prompt_text_disabled("{OK} Type     {DEL} Delete     {BACK} Done");
    else prompt_text_disabled("{OK} Type     {DEL} Delete     {OPT} Capitals     {BACK} Done");
    if (done) {
        k.open = false;
        k.target = nullptr;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// ---- CH4: the chat section (the chat design 5.3)

ImVec4 chat_colour(std::uint32_t rgba) {
    return ImVec4(float((rgba >> 24) & 0xFF) / 255.0f, float((rgba >> 16) & 0xFF) / 255.0f, float((rgba >> 8) & 0xFF) / 255.0f,
                  float(rgba & 0xFF) / 255.0f);
}

// (The Write field takes only the chat's characters, chat_charset.txt.)
int chat_char_filter(ImGuiInputTextCallbackData* data) { return online::chat::drawable(char32_t(data->EventChar)) ? 0 : 1; }

void chat_send(OnlineUiState& s, const std::string& text) {
    if (online::chat::clean(text).empty()) return;
    s.chat_ask.send.push_back(text);
}

// The chat's own keyboard closes, its text back in the Write field.
void close_chat_keys(OnlineUiState& s) {
    if (!s.chat_keys_open) return;
    std::snprintf(s.chat_write, sizeof s.chat_write, "%s", s.chat_keys.text().c_str());
    s.chat_keys_open = s.chat_keys_focus = false;
    // (Its popup too, whichever window is drawn now.)
    const auto& open = GImGui->OpenPopupStack;
    for (int i = 0; i < open.Size; ++i)
        if (open[i].PopupId == s.chat_keys_popup) {
            ImGui::ClosePopupToLevel(i, true);
            break;
        }
    s.chat_keys_popup = 0;
}

// The chat's own on-screen keyboard (a modal): chat::Keys' grid, the
// controller's D-pad moves through it as ImGui's navigation does, A presses,
// X deletes, Y switches the capitals, START sends, B closes (the text goes
// back into the Write field, the cursor on it: it does not type by itself,
// or the controller's A that opened the keyboard would open it again). The
// mouse clicks the keys too, a click beside them closes it.
void chat_keys_popup(OnlineUiState& s) {
    if (!s.chat_keys_open) return;
    auto& k = s.chat_keys;
    s.chat_keys_popup = ImGui::GetID("##chatkeys");
    if (!ImGui::IsPopupOpen("##chatkeys")) ImGui::OpenPopup("##chatkeys");
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("##chatkeys", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar |
                                    ImGuiWindowFlags_NoSavedSettings))
        return;
    bool send = false, close = false;
    const float key = ImGui::GetFrameHeight() * 1.6f;
    const float row_width = key * 10 + ImGui::GetStyle().ItemSpacing.x * 9;
    ImGui::Text("%s  (%zu / %zu)", s.chat.label.c_str(), k.length(), k.max_chars());
    {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
        ImGui::BeginChild("##chattyped", ImVec2(row_width, ImGui::GetFrameHeightWithSpacing() * 2), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav);
        ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().FramePadding.x, ImGui::GetStyle().FramePadding.y));
        ImGui::PushTextWrapPos(row_width - ImGui::GetStyle().FramePadding.x);
        ImGui::TextColored(kAccent, "%s_", k.text().c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < online::chat::Keys::kColumns; ++col) {
            ImGui::PushID(row * 16 + col);
            if (col) ImGui::SameLine();
            const std::string label = k.label(row, col);
            ImGui::BeginDisabled(label.empty());
            if (ImGui::Button(label.empty() ? " " : label.c_str(), ImVec2(key, key))) k.press_at(row, col);
            ImGui::EndDisabled();
            if (row == 1 && col == 0) {
                ImGui::SetItemDefaultFocus();
                if (s.chat_keys_focus) {
                    ImGui::SetKeyboardFocusHere(-1);
                    s.chat_keys_focus = false;
                }
            }
            ImGui::PopID();
        }
    const float wide = (row_width - ImGui::GetStyle().ItemSpacing.x * 4) / 5;
    for (int i = 0; i < online::chat::Keys::kWideKeys; ++i) {
        ImGui::PushID(100 + i);
        if (i) ImGui::SameLine();
        const bool last = i == online::chat::Keys::kWideKeys - 1;
        if (last) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.42f, 0.78f, 1.0f));
        if (ImGui::Button(k.label(4, i * 2).c_str(), ImVec2(wide, key)) && k.press_at(4, i * 2)) send = true;
        if (last) ImGui::PopStyleColor();
        ImGui::PopID();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft) || ImGui::IsKeyPressed(ImGuiKey_Backspace)) k.erase();
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false)) k.toggle_shift();
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false)) send = true;
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) close = true;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsMousePosValid() &&
        !ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
        close = true;
    prompt_text_disabled("{OK} Type     {DEL} Delete     {OPT} Capitals     {START} Send     {BACK} Close");
    if (send || close) {
        if (send) {
            chat_send(s, k.text());
            k.clear();
        }
        close_chat_keys(s);
    }
    ImGui::EndPopup();
}

} // namespace

void online_menu_closed(OnlineUiState& s) {
    close_chat_keys(s);
    s.rules_focus_at = -1;
    s.keyboard.open = false;
    s.keyboard.target = nullptr;
    s.chat_write_focus = ChatPlace::none;
    s.chat_card_step = 0;
    s.chat_card_focus = false;
    if (ImGui::GetCurrentContext() && GImGui->OpenPopupStack.Size > 0) ImGui::ClosePopupToLevel(0, false);
}

void draw_chat_section(OnlineUiState& s, ChatPlace place) {
    namespace chat = online::chat;
    const bool touch = place != ChatPlace::menu;
    const ChatFacts& f = s.chat;
    if (!f.active) {
        s.chat_card_member = 0;
        s.chat_write_focus = ChatPlace::none;
        close_chat_keys(s);
        return;
    }
    if (!touch) ImGui::SeparatorText("Chat");
    // The log: every line with its time; another member's line opens its card.
    const ChatInk ink{ImGui::GetFont(), ImGui::GetFontSize()};
    const float line_h = ink.px + ImGui::GetStyle().ItemSpacing.y;
    float log_h = line_h * 9 + ImGui::GetStyle().WindowPadding.y * 2;
    if (touch) {
        // (The second screen: the log takes what the controls below leave.)
        const float controls = ImGui::GetFrameHeightWithSpacing() * (7.8f + (s.chat_card_member != 0 ? 2.5f : 0.0f));
        log_h = std::max(ImGui::GetContentRegionAvail().y - controls, line_h * 6);
    }
    ImGui::BeginChild("##chatlog", ImVec2(0, log_h), ImGuiChildFlags_Borders);
    // (It follows new lines while its end shows; scrolled up it stays.)
    bool& stick = s.chat_stick[touch ? 1 : 0];
    stick = ImGui::GetScrollMaxY() <= 0 || ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - line_h * 0.5f || (stick && ImGui::IsWindowAppearing());
    if (f.lines.empty()) ImGui::TextDisabled("No chat lines yet.");
    const float width = ImGui::GetContentRegionAvail().x;
    for (const auto& line : f.lines) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float height = line.rich.empty() ? ink.font->CalcTextSizeA(ink.px, FLT_MAX, width, line.text.c_str()).y
                                               : ink.block(line.rich, width);
        ImGui::PushID(int(line.seq & 0x7FFFFFFF));
        if (line.card) {
            if (ImGui::Selectable("##chatline", s.chat_card_member == line.sender, ImGuiSelectableFlags_None, ImVec2(width, height))) {
                const bool same = s.chat_card_member == line.sender;
                s.chat_card_member = same ? 0 : line.sender;
                s.chat_card_name = line.sender_name;
                s.chat_card_style = line.style;
                s.chat_card_step = 0;
                s.chat_card_focus = !same;
            }
        } else {
            ImGui::Dummy(ImVec2(width, height));
        }
        if (ImGui::IsItemVisible()) {
            const auto colour = ImGui::ColorConvertFloat4ToU32(chat_colour(line.colour));
            if (line.rich.empty()) ImGui::GetWindowDrawList()->AddText(ink.font, ink.px, at, colour, line.text.c_str(), nullptr, width);
            else ink.block(line.rich, width, ImGui::GetWindowDrawList(), at, colour, line.name_chars, line.sender_colour);
        }
        ImGui::PopID();
    }
    if (stick) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    // The card of a line's sender: Whisper, Block (a question), Report (the reasons, Offensive chat first).
    if (s.chat_card_member != 0) {
        const auto focus = [&] {
            if (s.chat_card_focus) {
                ImGui::SetKeyboardFocusHere();
                s.chat_card_focus = false;
            }
        };
        { online::look::Name badge(s.chat_card_style); ImGui::SeparatorText(s.chat_card_name.c_str()); }
        if (s.chat_card_step == 2) {
            wrapped(("Block " + s.chat_card_name + "? Neither of you sees the other's chat lines.").c_str());
            focus();
            if (button("Block##chatconfirm", true, true)) {
                s.chat_ask.block = s.chat_card_name;
                s.chat_card_member = 0;
            }
            ImGui::SameLine();
            if (button("Cancel##chatblock")) s.chat_card_step = 0;
        } else if (s.chat_card_step == 1) {
            wrapped(("Report " + s.chat_card_name + " for:").c_str());
            for (std::size_t i = 0; i < std::size(chat::kReportReasons); ++i) {
                const auto& reason = chat::kReportReasons[i];
                if (i > 0) ImGui::SameLine();
                if (i == 0) focus();
                if (button((std::string(reason.name) + "##chatreason").c_str())) {
                    s.report_requested = s.chat_card_member;
                    s.report_reason_requested = int(reason.reason);
                    s.chat_card_member = 0;
                }
            }
            if (button("Cancel##chatreport")) s.chat_card_step = 0;
        } else {
            focus();
            if (button("Whisper##chatcard")) {
                s.chat_ask.whisper = s.chat_card_name;
                s.chat_card_member = 0;
                ask_write(s, place);
            }
            const std::string* party_grey = nullptr;
            if (s.party.active) {
                ImGui::SameLine();
                party_grey = party_card_button(s, s.chat_card_member);
            }
            ImGui::SameLine();
            if (button("Block##chatcard")) {
                s.chat_card_step = 2;
                s.chat_card_focus = true;
            }
            ImGui::SameLine();
            if (button("Report##chatcard")) {
                s.chat_card_step = 1;
                s.chat_card_focus = true;
            }
            ImGui::SameLine();
            if (button("Close##chatcard")) s.chat_card_member = 0;
            if (party_grey) ImGui::TextDisabled("%s", party_grey->c_str());
        }
    }
    // The channel buttons (the place, Instance, the last whisper partner;
    // the second screen: a row of their own, wrapped as they fit).
    const auto wrap_same_line = [](std::size_t i, const char* text) {
        if (i == 0) return;
        ImGui::SameLine();
        const float w = ImGui::CalcTextSize(text, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2;
        if (w > ImGui::GetContentRegionAvail().x) ImGui::NewLine();
    };
    if (!touch) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Channel");
        ImGui::SameLine(label_width());
    }
    for (std::size_t i = 0; i < f.channels.size() && i < f.channel_labels.size(); ++i) {
        const std::string label = f.channel_labels[i] + "##chatchannel" + std::to_string(i);
        if (touch) wrap_same_line(i, label.c_str());
        else if (i > 0) ImGui::SameLine();
        if (touch) {
            // (Buttons for a finger; the line's channel lit.)
            const bool on = f.current == f.channels[i];
            if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.42f, 0.78f, 1.0f));
            if (ImGui::Button(label.c_str())) s.chat_ask.channel = f.channels[i];
            if (on) ImGui::PopStyleColor();
        } else if (ImGui::RadioButton(label.c_str(), f.current == f.channels[i])) {
            s.chat_ask.channel = f.channels[i];
        }
    }
    // Write: Enter or Send sends; a controller's A opens the chat's own keyboard.
    if (!touch) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Write");
        ImGui::SameLine(label_width());
    }
    const float send_w = ImGui::CalcTextSize("Send").x + ImGui::GetStyle().FramePadding.x * 2;
    ImGui::SetNextItemWidth(-(send_w + ImGui::GetStyle().ItemSpacing.x));
    if (s.chat_write_focus == place) {
        ImGui::SetKeyboardFocusHere();
        s.chat_write_focus = ChatPlace::none;
        s.chat_write_frame = ImGui::GetFrameCount();
    }
    const bool entered = ImGui::InputTextWithHint("##chatwrite", f.label.c_str(), s.chat_write, sizeof s.chat_write,
                                                  ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackCharFilter, chat_char_filter);
    // (A focus asked for: whoever asked. ImGui calls each of them the last
    // device that moved its cursor.)
    const bool asked = ImGui::GetFrameCount() - s.chat_write_frame <= 2;
    if (!touch && ImGui::IsItemActivated() &&
        (asked ? s.chat_write_pad
               : GImGui->ActiveIdSource == ImGuiInputSource_Gamepad || ImGui::IsKeyDown(ImGuiKey_GamepadFaceDown) || ImGui::IsKeyDown(ImGuiKey_GamepadFaceUp))) {
        ImGui::ClearActiveID();
        s.chat_keys.open(s.chat_write);
        s.chat_keys_open = s.chat_keys_focus = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Send##chat") || entered) {
        chat_send(s, s.chat_write);
        s.chat_write[0] = 0;
        // (The next line at once; not over the running game, whose keys the field holds.)
        if (entered && place != ChatPlace::overlay) {
            s.chat_write_focus = place;
            s.chat_write_pad = false;
        }
    }
    // Like quick phrases, each button sends once and leaves the draft alone.
    const float available = ImGui::GetContentRegionAvail().x;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float frame = ImGui::GetFrameHeight();
    const float label = ImGui::CalcTextSize("Send emote").x + gap;
    const auto columns = available + gap >= (frame + gap) * chat::kEmotes.size() ? chat::kEmotes.size() : chat::kEmotes.size() / 2;
    const bool inline_label = available + gap - label >= (frame + gap) * chat::kEmotes.size();
    const float space = (available + gap - (inline_label ? label : 0)) / float(columns) - gap;
    const float side = std::clamp(std::floor(space), frame, frame * 1.25f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Send emote");
    for (std::size_t i = 0; i < chat::kEmotes.size(); ++i) {
        const auto& emote = chat::kEmotes[i];
        if (inline_label || i % columns != 0) ImGui::SameLine();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::PushID(emote.name);
        if (ImGui::Button("##emote", ImVec2(side, side))) chat_send(s, std::string(emote.code));
        draw_chat_emote(ImGui::GetWindowDrawList(), emote.face, {at.x + side * 0.5f, at.y + side * 0.5f}, side * 0.8f, 1);
        if (ImGui::IsItemHovered() || ImGui::IsItemFocused()) ImGui::SetTooltip("Send %s  %s", emote.name, emote.code.data());
        ImGui::PopID();
    }
    // The quick phrases (16, [chat] phrase1..16): one press sends one into the channel.
    if (touch) {
        // (The second screen: always there, as many to a row as fit.)
        for (std::size_t i = 0; i < f.phrases.size(); ++i) {
            const std::string label = f.phrases[i] + "##chatphrase" + std::to_string(i);
            wrap_same_line(i, label.c_str());
            if (ImGui::Button(label.c_str())) chat_send(s, f.phrases[i]);
        }
        return;
    }
    if (button(s.chat_phrases_open ? "Hide quick phrases" : "Quick phrases")) s.chat_phrases_open = !s.chat_phrases_open;
    if (s.chat_phrases_open)
        for (std::size_t i = 0; i < f.phrases.size(); ++i) {
            if (i % 4 != 0) ImGui::SameLine();
            if (ImGui::Button((f.phrases[i] + "##chatphrase" + std::to_string(i)).c_str())) chat_send(s, f.phrases[i]);
        }
    chat_keys_popup(s);
}

// P2 (the chat design 6): the Party section. What it asks for goes through
// state.party_ask (game_main sends it through the session).
void draw_party_section(OnlineUiState& s, bool touch) {
    const PartyFacts& f = s.party;
    if (!f.active) {
        s.party_step = 0;
        s.party_row = 0;
        return;
    }
    if (f.asking_rules()) {
        // The F1 Online tab and the lower screen share the question, not
        // the cursor. A new question always starts on Back.
        ImGui::PushID(("rules." + std::to_string(f.follow)).c_str());
        ImGui::SeparatorText("Randomizer");
        const auto first = f.follow_text.find('\n');
        wrapped_colored(ImVec4(0.82f, 0.65f, 1.0f, 1.0f), f.follow_text.substr(0, first));
        if (first != std::string::npos) wrapped(f.follow_text.c_str() + first + 1);
        const bool ready = f.can_answer();
        if (!touch && ready && s.rules_focus_at != f.follow_shown_at) {
            s.rules_focus_at = f.follow_shown_at;
            ImGui::SetKeyboardFocusHere();
        }
        if (button("Back##rules", ready, true)) s.party_ask.answer_follow(f, false);
        ImGui::SameLine();
        if (button("Join##rules", ready)) s.party_ask.answer_follow(f, true);
        ImGui::PopID();
        return;
    }
    if (touch && f.follow != 0 && !f.rule_question) {
        // (Protocol 58: the popup's two buttons under the finger too.)
        wrapped_colored(ImVec4(0.55f, 0.9f, 0.55f, 1.0f), f.follow_text);
        if (button("Follow##followprompt", f.connected, true)) s.party_ask.answer_follow(f, true);
        ImGui::SameLine();
        if (button("Stay##followprompt", f.connected)) s.party_ask.answer_follow(f, false);
    }
    if (touch) {
        // (The lower screen: a header above the chat, its count or the open invite in the label.)
        const std::string label = (f.party != 0  ? "Party (" + std::to_string(f.rows.size()) + ")"
                                   : f.invite ? std::string("Party (invite)")
                                              : std::string("Party")) +
                                  "###party";
        if (f.invite != 0) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
        if (!ImGui::CollapsingHeader(label.c_str())) return;
    } else {
        ImGui::SeparatorText("Party");
    }
    const bool link = f.connected;
    // The open invite to this player: Accept or Decline (the notice's answer;
    // the PC's F1 Online tab has it in the Party invite box at its top).
    if (f.invite != 0 && touch) {
        wrapped_colored(ImVec4(0.55f, 0.9f, 0.55f, 1.0f), f.invite_text + " (" + std::to_string(f.invite_seconds) + " s)");
        if (button("Accept##partyinvite", link, true)) {
            s.party_ask.answer = 1;
            s.party_ask.answer_id = f.invite;
        }
        ImGui::SameLine();
        if (button("Decline##partyinvite", link)) {
            s.party_ask.answer = 2;
            s.party_ask.answer_id = f.invite;
        }
    }
    // A question first: Leave the party, or the leader's Remove of a member.
    const PartyFacts::Row* asked = nullptr;
    for (const auto& r : f.rows)
        if (r.member == s.party_row && !r.you) asked = &r;
    if (s.party_step == 1 && f.party != 0) {
        wrapped("Leave the party? The party ends when one member is left.");
        if (button("Leave##partyconfirm", link, true)) {
            s.party_ask.leave = true;
            s.party_step = 0;
        }
        ImGui::SameLine();
        if (button("Cancel##partyleave")) s.party_step = 0;
        return;
    }
    if (s.party_step == 2 && asked && f.leader) {
        wrapped(("Remove " + asked->name + " from the party?").c_str());
        if (button("Remove##partyconfirm", link, true)) {
            s.party_ask.remove = asked->member;
            s.party_step = 0;
            s.party_row = 0;
        }
        ImGui::SameLine();
        if (button("Cancel##partyremove")) s.party_step = 0;
        return;
    }
    s.party_step = 0;
    if (f.party == 0) {
        wrapped_disabled("You're not in a party. Invite a player from the player card, by name below or with /invite name in the chat; "
                         "up to four play together.");
    } else if (touch || ImGui::GetContentRegionAvail().x < 48.0f * ImGui::GetFontSize()) {
        // A long name, the marks and the leader's buttons cannot share a narrow row.
        for (const auto& r : f.rows) {
            ImGui::PushID(int(r.member & 0x7FFFFFFF));
            const std::string name = r.name + (r.leader && r.you ? " (leader, you)" : r.leader ? " (leader)" : r.you ? " (you)" : "");
            {
                online::look::Name badge(r.style);
                if (r.leader) wrapped_colored(ImVec4(0.55f, 0.9f, 0.55f, 1.0f), name);
                else wrapped(name.c_str());
            }
            std::string line = r.where;
            if (r.level > 0) line += "   Lv " + std::to_string(r.level);
            if (r.hp_max > 0) line += "   HP " + std::to_string(r.hp) + " / " + std::to_string(r.hp_max);
            wrapped_disabled(line.c_str());
            if (r.following) {
                if (r.cancellable && button("Cancel##follow", link)) s.party_ask.join_cancel = true;
                wrapped_disabled(r.line.c_str());
            } else if (r.out) {
                if (button("Join", link && r.join_grey.empty())) s.party_ask.join = r.member;
                if (!r.join_grey.empty()) wrapped_disabled(r.join_grey.c_str());
            }
            if (f.leader && !r.you) {
                if (button("Promote", link && r.connected)) s.party_ask.promote = r.member;
                ImGui::SameLine();
                if (button("Remove", link)) {
                    s.party_row = r.member;
                    s.party_step = 2;
                }
                if (!r.connected) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("(offline: no Promote)");
                }
            }
            ImGui::PopID();
        }
    } else {
        // The members: the leader marked, where they are (Offline without a link), level and HP.
        // (Protocol 58: *Join* for everybody, then the leader's buttons.)
        const int columns = 5;
        if (ImGui::BeginTable("##partyrows", columns, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("Member");
            ImGui::TableSetupColumn("Where", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Lv");
            ImGui::TableSetupColumn("HP");
            ImGui::TableSetupColumn("##partyactions");
            ImGui::TableHeadersRow();
            for (const auto& r : f.rows) {
                ImGui::PushID(int(r.member & 0x7FFFFFFF));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                const std::string name = r.name + (r.leader && r.you ? " (leader, you)" : r.leader ? " (leader)" : r.you ? " (you)" : "");
                {
                    online::look::Name badge(r.style);
                    if (r.leader) ImGui::TextColored(ImVec4(0.55f, 0.9f, 0.55f, 1.0f), "%s", name.c_str());
                    else ImGui::TextUnformatted(name.c_str());
                }
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                if (r.connected) ImGui::TextUnformatted(r.where.c_str());
                else ImGui::TextDisabled("%s", r.where.c_str());
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                if (r.level > 0) ImGui::Text("%d", r.level);
                else ImGui::TextDisabled("-");
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                if (r.hp_max > 0) ImGui::Text("%d / %d", r.hp, r.hp_max);
                else ImGui::TextDisabled("-");
                ImGui::TableNextColumn();
                if (r.following) {
                    if (button("Cancel##follow", link && r.cancellable)) s.party_ask.join_cancel = true;
                    ImGui::SetItemTooltip("%s", r.line.c_str());
                    if (f.leader) ImGui::SameLine();
                } else if (r.out) {
                    if (button("Join", link && r.join_grey.empty())) s.party_ask.join = r.member;
                    if (!r.join_grey.empty()) ImGui::SetItemTooltip("%s", r.join_grey.c_str());
                    if (f.leader) ImGui::SameLine();
                }
                if (f.leader) {
                    if (!r.you) {
                        // (Promote takes a connected member only: the relay answers an offline one "That player is offline.")
                        if (button("Promote", link && r.connected)) s.party_ask.promote = r.member;
                        if (!r.connected) ImGui::SetItemTooltip("That player is offline.");
                        ImGui::SameLine();
                        if (button("Remove", link)) {
                            s.party_row = r.member;
                            s.party_step = 2;
                        }
                    }
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    // The invites this player sent that are still open.
    if (!f.sent.empty()) {
        std::string line = "Invited: ";
        for (std::size_t i = 0; i < f.sent.size(); ++i)
            line += (i ? ", " : "") + f.sent[i].name + (f.sent[i].seconds > 0 ? " (" + std::to_string(f.sent[i].seconds) + " s)" : std::string(" (sending)"));
        wrapped_disabled(line.c_str());
    }
    // Invite by name (Enter or Invite), then Leave party.
    OnlineUiState::Keyboard* const before = g_keyboard;
    if (!touch) g_keyboard = &s.keyboard;
    bool go = false;
    if (touch) {
        const float invite_w = ImGui::CalcTextSize("Invite").x + ImGui::GetStyle().FramePadding.x * 2;
        ImGui::SetNextItemWidth(-(invite_w + ImGui::GetStyle().ItemSpacing.x));
        go = ImGui::InputTextWithHint("##partyname", "A player's name", s.party_name, sizeof s.party_name, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
    } else {
        go = field("Invite", "##partyname", s.party_name);
    }
    g_keyboard = before;
    if ((button("Invite##partyname", link && s.party_name[0] != 0) || (go && link)) && s.party_name[0]) {
        s.party_ask.invite_name = s.party_name;
        s.party_name[0] = 0;
    }
    if (f.party != 0) {
        if (!touch) ImGui::SameLine();
        if (button("Leave party", link)) s.party_step = 1;
    }
    if (!touch) keyboard_popup(s.keyboard);
}

std::string friend_invite_lock(const PartyFacts& party, const online::api::Friend& player) {
    if (!party.active || !party.connected) return "Not connected to the server.";
    if (!player.online) return "That player is offline.";
    const auto name = online::chat::lower(player.name);
    for (const auto& row : party.rows)
        if (online::chat::lower(row.name) == name) return "Already in your party.";
    for (const auto& sent : party.sent)
        if (online::chat::lower(sent.name) == name) return "Invite sent. Waiting for an answer.";
    if (std::max<std::size_t>(1, party.rows.size()) + party.sent.size() >= online::wire::kPartyMaxMembers)
        return "Your party is full.";
    return {};
}

const std::string* party_card_button(OnlineUiState& s, std::uint32_t member) {
    if (!s.party.active) return nullptr;
    const std::string* grey = s.party.grey_of(member);
    if (button("Invite to party", grey == nullptr)) s.party_ask.invite_member = member;
    return grey;
}

void wipe_character_forms(OnlineUiState& s) {
    wipe(s.erase_password);
    wipe(s.erase_name);
    wipe(s.creation_seed);
    wipe(s.bring_back_password);
}

std::string online_play_time(std::int64_t seconds) { return play_time(seconds); }
std::string online_clears_text(int clears) { return clears_text(clears); }
const char* online_difficulty_name(int difficulty) { return kDifficulties[std::clamp(difficulty, 0, engine::kMaxDifficulty)]; }
const char* online_visibility_name(int visibility) { return kVisibilities[std::clamp(visibility, 0, 2)]; }

bool set_ui_field(OnlineUiState& s, const std::string& f, const std::string& value) {
    const auto number = [&](int& out, int lo, int hi) {
        char* end = nullptr;
        const long v = std::strtol(value.c_str(), &end, 10);
        if (!end || *end || v < lo || v > hi) return false;
        out = int(v);
        return true;
    };
    const auto flag = [&](bool& out) {
        if (value != "0" && value != "1" && value != "on" && value != "off") return false;
        out = value == "1" || value == "on";
        return true;
    };
    if (f == "friends.name") copy(s.friend_name, value);
    else if (f == "login.name") copy(s.login_name, value);
    else if (f == "login.password") copy(s.login_password, value);
    else if (f == "login.remember") return flag(s.login_remember);
    else if (f == "register.name") copy(s.reg_name, value);
    else if (f == "register.password") copy(s.reg_password, value);
    else if (f == "register.again") copy(s.reg_again, value);
    else if (f == "register.email") copy(s.reg_email, value);
    else if (f == "recover.name") copy(s.rec_name, value);
    else if (f == "recover.code") copy(s.rec_code, value);
    else if (f == "recover.password") copy(s.rec_password, value);
    else if (f == "recover.again") copy(s.rec_again, value);
    else if (f == "password.current") copy(s.pw_current, value);
    else if (f == "password.next") copy(s.pw_next, value);
    else if (f == "password.again") copy(s.pw_again, value);
    else if (f == "erase.password") copy(s.erase_password, value);
    else if (f == "erase.name") copy(s.erase_name, value);
    else if (f == "bring_back.password") copy(s.bring_back_password, value);
    else if (f == "settings.visibility") return number(s.set_visibility, 0, 2) && (s.settings_filled = true);
    else if (f == "settings.camera") return number(s.set_camera, 0, 1) && (s.settings_filled = true);
    else if (f == "settings.light") return number(s.set_light, 0, 1) && (s.settings_filled = true);
    else if (f == "leave.asked") return flag(s.leave_asked);
    else if (f == "leave_instance.asked") return flag(s.leave_instance_asked);
    else return false;
    return true;
}

std::string area_line(const std::string& stage, bool hub) {
    if (stage.empty()) return hub ? "Title screen" : "Loading or in a scene";
    if (is_menu_stage(stage)) return "Menus";
    if (const auto* area = find_area(stage)) return area_display_name(*area);
    return stage;
}

// The title's Options switches (the server keeps 0 / 1): "Normal" is a new
// game's setting (camera 0 = the aaaCamera data, light 1), "Alternative"
// the other one (camera 1 = aaaCameraL, light 0).
const char* camera_mode_name(int mode) { return mode == 1 ? "Alternative" : "Normal"; }
const char* light_mode_name(int mode) { return mode == 1 ? "Normal" : "Alternative"; }

void draw_online_screens(online::OnlineLobby& lobby, OnlineUiState& state, const RoomLive* live) {
    g_keyboard = &state.keyboard;
    struct Reset {
        ~Reset() { g_keyboard = nullptr; }
    } reset;
    // A new screen: the controller's focus moves to its first (or primary) item.
    if (lobby.screen() != state.last_screen) {
        if (state.last_screen == Screen::friends) {
            wipe(state.friend_name);
            state.friend_remove.clear();
        }
        wipe_character_forms(state);
        state.last_screen = lobby.screen();
        state.focus_pending = true;
        state.focus_main = lobby.screen() == Screen::new_mode || lobby.screen() == Screen::create_character ||
                           lobby.screen() == Screen::characters || lobby.screen() == Screen::erase_character;
        if (lobby.screen() != Screen::playing) {
            state.leave_asked = false;
            state.leave_instance_asked = false;
        }
        state.keyboard.open = false;
        state.keyboard.target = nullptr;
    }
    // (Not in a window's first frame: an auto-sized window measures itself
    // hidden then, and the request would find no item. A screen that had no
    // button yet, the gate still connecting, gets the cursor once it has one.)
    if ((ImGui::GetIO().ConfigFlags & (ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard)) && !ImGui::IsWindowAppearing()) {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        const bool here = window && window == GImGui->NavWindow;
        if (here && (state.focus_pending || GImGui->NavId == 0)) ImGui::NavInitWindow(window, true);
        if (here) state.focus_pending = false;
    }
    banner(lobby);
    // A build without a transport (online_refusal_first): its refusal is the
    // whole screen, no form below it could ever reach the server
    // (online/http.hpp), and the server's state would only mislead.
    if (online_refusal_first() && !lobby.refusal().empty() && !lobby.in_world()) {
        wrapped_disabled("Offline play is not affected.");
        return;
    }
    using online::Gate;
    const Gate gate = lobby.gate();
    // A closed gate shows only its banner (and what to do), except while the
    // world session runs, whatever the REST side says.
    if (!lobby.in_world() && gate != Gate::open) {
        if (gate == Gate::unknown) ImGui::TextDisabled("Connecting to the server...");
        else if (gate == Gate::outdated)
            wrapped_disabled("Install the newest version of DW4_PC to play online (your saves and settings stay). Offline play is not "
                             "affected.");
        else if (gate == Gate::not_set_up)
            wrapped_disabled("Offline play and local co-op are not affected.");
        else if (gate == Gate::unreachable || gate == Gate::maintenance)
            wrapped_disabled("Online play needs the DW4Online server. Offline play is not affected.");
        return;
    }
    // (The playing screen also while the server cannot be reached: the session runs on.)
    const Screen screen = lobby.in_world() && !lobby.logged_in() ? Screen::playing : lobby.screen();
    switch (screen) {
    case Screen::welcome: welcome(lobby); break;
    case Screen::login: login(lobby, state); break;
    case Screen::register_account: register_screen(lobby, state); break;
    case Screen::registered: recovery_code(lobby, true); break;
    case Screen::recover: recover(lobby, state); break;
    case Screen::recovered: recovery_code(lobby, false); break;
    case Screen::account: account(lobby); break;
    case Screen::change_password: change_password(lobby, state); break;
    case Screen::reset_character: reset_character(lobby, state); break;
    case Screen::characters: characters_screen(lobby, state); break;
    case Screen::new_mode:
        ImGui::Text("New character in box %d", lobby.creation_box());
        for (const auto& mode : online::characters_api::kModes) {
            ImGui::Spacing();
            const bool first = mode.preset == online::characters_api::Preset::normal;
            if (button(mode.label, true, first)) {
                state.creation_seed[0] = 0;
                lobby.choose_mode(mode.preset);
            }
            if (first) main_item(state);
            wrapped_disabled(mode.description);
        }
        if (button("Back")) lobby.back();
        break;
    case Screen::create_character: {
        const auto& mode = lobby.creation_mode();
        ImGui::Text("Box %d   %s", lobby.creation_box(), mode.label);
        wrapped(mode.description);
        if (mode.preset != online::characters_api::Preset::normal) {
            const bool custom = mode.preset == online::characters_api::Preset::custom;
            field(custom ? "Seed or code" : "Seed", "##creation_seed", state.creation_seed, sizeof state.creation_seed, ImGuiInputTextFlags_CharsDecimal);
            lobby.creation_seed = state.creation_seed;
            if (custom) {
                unsigned mask = 1;
                for (const auto* label : online::characters_api::kCustomLabels) {
                    bool enabled = (lobby.creation_flags() & mask) != 0;
                    if (ImGui::Checkbox(label, &enabled)) {
                        lobby.set_creation_flag(mask, enabled);
                        std::snprintf(state.creation_seed, sizeof state.creation_seed, "%s", lobby.creation_seed.c_str());
                    }
                    mask <<= 1;
                }
            }
            if (lobby.selected_seed() < 0) wrapped_colored(kWarn, custom ? "Enter a valid seed or a shared code like 3-12345." : "Enter a whole number from 1 to 2147483647.");
            else if (lobby.selected_seed() > 0) ImGui::Text("Share code: %s", lobby.creation_code().c_str());
            else wrapped("Leave blank or enter 0 for a random seed.");
        }
        wrapped_colored(kWarn, "This cannot be changed later.");
        if (button("Back", true, true)) lobby.back();
        main_item(state);
        ImGui::SameLine();
        if (button("Create", lobby.selected_seed() >= 0)) lobby.create_character();
        break;
    }
    case Screen::erase_character: erase_screen(lobby, state); break;
    case Screen::bring_back: bring_back_screen(lobby, state); break;
    case Screen::home: home(lobby); break;
    case Screen::settings: settings_screen(lobby, state); break;
    case Screen::appearance: look_screen(lobby); break;
    case Screen::quests: quest_screen(lobby); break;
    case Screen::friends: friends_screen(lobby, state); break;
    case Screen::confirm: confirm(lobby); break;
    case Screen::starting: starting(lobby); break;
    case Screen::playing: playing(lobby, state, live); break;
    }
    ImGui::Spacing();
    if (screen != Screen::friends) footer(lobby);
    keyboard_popup(state.keyboard);
}

void draw_title_online(online::OnlineLobby& lobby, OnlineUiState& state, TitleOnline& screens, const RoomLive* live, ImFont* heading,
                       ImFont* body) {
    const ImGuiIO& io = ImGui::GetIO();
    // Sizes follow the window's height (22 px text at 1009 lines, the
    // round 50 / 54 screenshots' window), on the 4:3 picture.
    const float scale = std::max(0.6f, io.DisplaySize.y / 1009.0f);
    const float text = std::round(22.0f * scale), title = std::round(34.0f * scale);
    // (These screens size themselves by the window like the game's own text;
    // PushFont's sizes are taken before the menus' scale, update_ui_scale.)
    const float font_scale = ImGui::GetStyle().FontScaleDpi > 0 ? ImGui::GetStyle().FontScaleDpi : 1.0f;
    const float picture_width = std::min(io.DisplaySize.x, io.DisplaySize.y * 4.0f / 3.0f);
    const float width = std::min(picture_width * 0.86f, 1000.0f * scale);

    // B, Esc: back a screen; from the first one, back to the title menu.
    // (Not while a text field, a list or the on-screen keyboard takes it.)
    const bool back = !state.keyboard.open && !io.WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) &&
                      (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    const bool first = (lobby.gate() != online::Gate::open && !lobby.in_world()) || !lobby.can_back();
    if (back && !lobby.busy()) {
        const auto screen = lobby.screen();
        if (state.leave_asked) state.leave_asked = false;
        else if (state.leave_instance_asked) state.leave_instance_asked = false;
        else if (screen == Screen::registered || screen == Screen::recovered) {} // the code is confirmed with "I saved it"
        else if (screen == Screen::confirm) lobby.cancel_start();
        else if (!first) lobby.back();
        else screens.close = true;
    }

    // The game's colours: the title menu's dark band and its light lines,
    // white text, square corners.
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.04f, 0.04f, 0.06f, 0.92f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.06f, 0.06f, 0.09f, 0.97f));
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.45f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.78f, 0.80f, 0.90f, 0.85f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(1.0f, 1.0f, 1.0f, 0.08f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.14f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(1.0f, 1.0f, 1.0f, 0.2f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1.0f, 1.0f, 1.0f, 0.10f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.22f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1.0f, 1.0f, 1.0f, 0.32f));
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(1.0f, 1.0f, 1.0f, 0.14f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.22f));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(1.0f, 1.0f, 1.0f, 0.3f));
    ImGui::PushStyleColor(ImGuiCol_Separator, ImVec4(0.78f, 0.80f, 0.90f, 0.5f));
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, ImVec4(1.0f, 1.0f, 1.0f, 0.08f));
    ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, ImVec4(1.0f, 1.0f, 1.0f, 0.04f));
    constexpr int kColors = 17;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 2.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28.0f * scale, 24.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f * scale, 6.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f * scale, 8.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(6.0f * scale, 4.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    constexpr int kVars = 10;
    ImGui::PushFont(body, text / font_scale);

    // The title behind them steps back (as under the game's own windows).
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 120));
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0), ImVec2(width, io.DisplaySize.y * 0.9f));
    if (screens.focus) {
        // (Opened: the controller's cursor starts on the screen's first or main button.)
        ImGui::SetNextWindowFocus();
        screens.focus = false;
        state.focus_pending = true;
    }
    ImGui::Begin("Online##title", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
    // The band's light lines above and below, as on the title menu.
    {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        const float line = std::max(2.0f, 4.0f * scale), gap = std::max(2.0f, 5.0f * scale);
        const ImU32 color = ImGui::GetColorU32(ImVec4(0.80f, 0.82f, 0.92f, 0.9f));
        draw->AddRectFilled(ImVec2(at.x, at.y + gap), ImVec2(at.x + size.x, at.y + gap + line), color);
        draw->AddRectFilled(ImVec2(at.x, at.y + size.y - gap - line), ImVec2(at.x + size.x, at.y + size.y - gap), color);
    }
    // The heading in the title menu's manner.
    ImGui::PushFont(heading, title / font_scale);
    const char* name = "Online";
    ImGui::SetCursorPosX((ImGui::GetWindowSize().x - ImGui::CalcTextSize(name).x) * 0.5f);
    ImGui::TextUnformatted(name);
    ImGui::PopFont();
    ImGui::Spacing();
    draw_online_screens(lobby, state, live);
    ImGui::Spacing();
    ImGui::Separator();
    // What the buttons do (controller first).
    const bool code = lobby.screen() == Screen::registered || lobby.screen() == Screen::recovered;
    const char* back_text = code ? "" : first ? (lobby.in_world() ? "     {BACK} Close" : "     {BACK} Title menu") : "     {BACK} Back";
    const auto* prompts = ButtonPrompts::active_prompts();
    if (screens.vr_controls)
        ImGui::TextDisabled("%s", state.keyboard.open ? "Stick: move     A: type     X: delete     Y: shift     B: done" :
                            code ? "Stick: move     A: select" : "Stick: move     A: select or type     B: back");
    else if (prompts && prompts->family() == PadFamily::keyboard)
        prompt_text_disabled(std::string("{OK} Select") + back_text + "     (the arrows move; or the mouse)");
    else
        prompt_text_disabled(std::string("{OK} Select") + back_text + "     (keyboard: arrows, Enter, Esc; or the mouse)");
    ImGui::End();

    ImGui::PopFont();
    ImGui::PopStyleVar(kVars);
    ImGui::PopStyleColor(kColors);
}

const char* remember_note() { return kRememberNote; }

} // namespace dw4::game

namespace dw4::game {

void draw_lan_page(lan::LanPage& page, const lan::Facts& facts, OnlineUiState& state) {
    g_keyboard = &state.keyboard;
    struct Reset {
        ~Reset() { g_keyboard = nullptr; }
    } reset;
    if (!state.lan_filled) {
        copy(state.lan_address, page.address);
        state.lan_filled = true;
    }
    // A new phase moves the controller's focus to its button (Cancel, Leave;
    // back from a wait: Join after a join, else Host), as the console menu
    // does; only when the page was on screen the frame before (a session
    // that started with F1 closed leaves the focus where it was).
    const int frame = ImGui::GetFrameCount();
    if (state.lan_phase != int(facts.phase)) {
        const int before = state.lan_phase;
        state.lan_phase = int(facts.phase);
        if (before >= 0 && state.lan_drawn_frame == frame - 1) {
            state.lan_focus = facts.phase == lan::Phase::idle ? (before == int(lan::Phase::joining) ? "join" : "host")
                              : facts.phase == lan::Phase::playing ? "leave"
                                                                    : "cancel";
            state.lan_focus_frames = 0;
        }
    }
    state.lan_drawn_frame = frame;
    // (Asked in two frames: a window's first frame measures itself hidden.
    // The focus request leaves the cursor as it was: a pad's A showed it, a
    // click hid it; a UI script's lan-focus shows it, as a pad would.)
    const auto focus = [&state](const char* name) {
        if (state.lan_focus != name || ImGui::IsWindowAppearing()) return;
        ImGui::SetKeyboardFocusHere();
        if (state.lan_cursor) ImGui::SetNavCursorVisible(true);
        if (++state.lan_focus_frames >= 2) {
            state.lan_focus.clear();
            state.lan_focus_frames = 0;
            state.lan_cursor = false;
        }
    };
    // (Leave in red, as the console's destructive button.)
    const auto red_button = [](const char* label) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.18f, 0.16f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.24f, 0.2f, 1.0f));
        const bool pressed = ImGui::Button(label);
        ImGui::PopStyleColor(2);
        return pressed;
    };
    for (const auto& line : page.lines(facts)) {
        switch (line.tone) {
        case InfoTone::normal: wrapped(line.text.c_str()); break;
        case InfoTone::dim: wrapped_disabled(line.text.c_str()); break;
        case InfoTone::warn: wrapped_colored(kWarn, line.text); break;
        case InfoTone::error: wrapped_colored(kError, line.text); break;
        case InfoTone::ok: wrapped_colored(kGood, line.text); break;
        case InfoTone::violet: wrapped_colored(ImVec4(0.82f, 0.65f, 1.0f, 1.0f), line.text); break;
        }
    }
    if (facts.phase != lan::Phase::playing) state.lan_leave_asked = false;
    switch (facts.phase) {
    case lan::Phase::idle: {
        const bool free = page.lock(facts).empty();
        if (!free) state.lan_asked = 0;
        if (state.lan_asked) {
            // The question before a running game ends (the console menu asks the
            // same in its dialog): the focus on Cancel, as there, so a second A
            // ends nothing (the answer's own ids: the form's Host / Join had the
            // focus a frame ago).
            const bool host = state.lan_asked == 1;
            ImGui::SeparatorText(lan::question_title(host).c_str());
            wrapped_colored(kWarn, lan::question_text());
            if (button(host ? "Host##lan_answer" : "Join##lan_answer")) {
                state.lan_asked = 0;
                if (host) page.host(facts);
                else page.join(facts);
            }
            ImGui::SameLine();
            focus("question");
            if (button("Cancel##lan_answer")) state.lan_asked = 0;
            break;
        }
        ImGui::SeparatorText("Host");
        label_cell("Port");
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
        ImGui::InputInt("##lan_port", &page.port, 0, 0);
        label_cell("Players");
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
        ImGui::SliderInt("##lan_players", &page.players, lan::kMinPlayers, lan::kMaxPlayers);
        focus("host");
        if (button("Host", free, true)) {
            if (page.asks(facts)) {
                state.lan_asked = 1;
                state.lan_focus = "question";
                state.lan_focus_frames = 0;
            } else {
                page.host(facts);
            }
        }
        if (!page.error().empty() && !page.error_on_join()) wrapped_colored(kError, page.error());
        wrapped_disabled(lan::kRouterNote);
        ImGui::SeparatorText("Join");
        field("Address", "##lan_address", state.lan_address);
        page.address = state.lan_address;
        wrapped_disabled(lan::kJoinHint);
        focus("join");
        if (button("Join", free)) {
            if (page.asks(facts)) {
                state.lan_asked = 2;
                state.lan_focus = "question";
                state.lan_focus_frames = 0;
            } else {
                page.join(facts);
            }
        }
        if (!page.error().empty() && page.error_on_join()) wrapped_colored(kError, page.error());
        ImGui::Spacing();
        wrapped_disabled(lan::kSavesNote);
        break;
    }
    case lan::Phase::hosting:
    case lan::Phase::joining:
        focus("cancel");
        if (button("Cancel")) page.cancel();
        break;
    case lan::Phase::playing:
        if (!state.lan_leave_asked) {
            focus("leave");
            if (red_button("Leave the LAN game")) {
                state.lan_leave_asked = true;
                state.lan_focus = "stay";
                state.lan_focus_frames = 0;
            }
        } else {
            // (Its question as the console's: the focus on Stay, Leave in red.)
            ImGui::SeparatorText(lan::kLeaveTitle);
            wrapped(lan::kLeaveText);
            if (red_button("Leave##lan_answer")) {
                state.lan_leave_asked = false;
                page.leave();
            }
            ImGui::SameLine();
            focus("stay");
            if (button("Stay##lan_answer")) state.lan_leave_asked = false;
        }
        break;
    }
    keyboard_popup(state.keyboard);
}

} // namespace dw4::game
