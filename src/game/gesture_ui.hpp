#pragma once

// Gestures: what the wheel, the lower screen's tab and the menus' page show,
// and what they ask for. The host fills it once a pass (fill_gesture_ui) and
// carries `play` out (Gestures::request) before the next steps.
#include "gesture_table.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dw4::game {

struct Settings;
struct HostView;
enum class GesturePad : std::uint8_t;

inline constexpr const char* kGesturesTitle = "Gestures";
inline constexpr const char* kGestureWait = "Wait a moment";
inline constexpr const char* kGestureBooster = "Online boosters and staff only";
inline constexpr const char* kGestureStaff = "Online staff only";
inline const char* gesture_lock(const GestureRow& row) { return row.staff_only ? kGestureStaff : kGestureBooster; }
inline constexpr const char* kGestureLobbyOnly = "Only in the lobby";
inline constexpr const char* kGestureNotPlaying = "Only while you play"; // no stage runs (the title, a loading stage)
inline constexpr const char* kGestureStandStill = "Stand still to use a gesture.";
// Under *Wheel button* with View / Back chosen (host_view.cpp back_button_free). `toggles_menu`: without the wheel the button
// opens and closes the F1 menu. The AYN Thor's SELECT never does (console_menu.hpp back_toggles_menu), its Back key goes on.
inline constexpr const char* gesture_back_note(bool toggles_menu) {
    return toggles_menu ? "View / Back opens the wheel now. It closes this menu, but does not open it."
                        : "SELECT opens the wheel now. The Back key opens and closes this menu as before.";
}
// The menus' first line on the page.
inline constexpr const char* kGestureIntro =
    "Your Digimon moves for the picture only and is not protected meanwhile. Walking, fighting or talking ends a gesture.";

struct GestureButton {
    int id = 0;          // 0: an empty place (also an id this version does not know)
    std::string label;   // "Wave"; the form's own word for a pair
    std::string grey;    // why it does nothing now (empty: it can be chosen)
    bool playing = false; // also while it gets up
    bool stops = false;   // it plays and stays: choosing it again stops it. (Not while it gets up: that starts it anew.)
};
struct GestureUi {
    // ---- In
    bool active = false; // a game runs in a stage: the buttons may play (else only the settings make sense)
    std::array<GestureButton, kGesturePlaces> wheel; // [gestures] wheel
    std::vector<GestureButton> all;                  // every row of the table
    // ---- Out
    int play = 0;        // the gesture to start or, with `stops`, to stop
};
// `species`: the own form (-1 unknown); `wait`: Gestures::wait_left; `shown`: Gestures::shown.
// (`play` stays as it is: the host takes it out.)
void fill_gesture_ui(GestureUi& ui, const Settings& settings, int species, bool active, bool lobby, double wait, const GestureShown& shown,
                     GestureAccess access = GestureAccess::local);

// ---- The texts both menus' pages share
// How the wheel is opened, a line per device that has a button or key for it.
// `key`: the wheel key's name (empty: none, or a machine without a keyboard).
std::vector<std::string> gesture_how_to(GesturePad pad, const std::string& key);
// What gesture_pad_clash / gesture_key_clash found: "This button is also B.
// The game control wins." (`key`: "This key ...").
std::string gesture_clash_text(const char* control, bool key);

// ---- gesture_page.cpp (ImGui)
// F1 > Gestures (the PC's tab; the console menu has the same rows in
// console_pages.cpp): the gestures with Play, the wheel's places, the settings.
void draw_gesture_page(HostView& view, GestureUi& ui, bool paused);
// The buttons alone, large, for the lower screen's tab and its overlay form.
void draw_gesture_buttons(GestureUi& ui);

} // namespace dw4::game
