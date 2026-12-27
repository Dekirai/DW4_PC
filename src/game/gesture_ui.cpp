#include "gesture_ui.hpp"

#include "menu_choices.hpp"
#include "settings.hpp"

#include "dw4/engine/extra_forms.hpp"

#include <cstddef>
#include <string_view>

// What the buttons show (no ImGui and no SDL calls here: the tests build this
// file without a window).

namespace dw4::game {
namespace {

// Why a gesture does nothing now ("" when it can be chosen). One that this
// stops can always be chosen.
const char* grey_of(const GestureRow& row, int species, bool active, bool lobby, double wait, bool stops) {
    if (!active) return kGestureNotPlaying;
    if (species == engine::extra_forms::kuzuhamon) return kGestureExtraForm;
    if (stops) return "";
    if (row.lobby && !lobby) return kGestureLobbyOnly;
    if (wait > 0) return kGestureWait;
    return "";
}

} // namespace

void fill_gesture_ui(GestureUi& ui, const Settings& settings, int species, bool active, bool lobby, double wait, const GestureShown& shown,
                     bool online, bool extras) {
    ui.active = active;
    const auto fill = [&](GestureButton& button, const GestureRow* row) {
        if (!row) {
            button = {};
            return;
        }
        button.id = row->id;
        button.label = gesture_shape(*row, species, 'D').label; // (the same with every weapon)
        button.playing = shown.id == int(row->id);
        button.stops = button.playing && row->stays && !shown.up;
        button.grey = row->extra() && !(online && extras) ? kGestureBooster : grey_of(*row, species, active, lobby, wait, button.stops);
    };
    for (std::size_t place = 0; place < ui.wheel.size(); ++place) {
        const GestureRow* row = find_gesture(settings.gesture_wheel[place]);
        fill(ui.wheel[place], row);
    }
    // (The buttons are filled in place: this runs every pass.)
    std::size_t count = 0;
    for (const GestureRow& row : gesture_table()) {
        if (row.extra() && !online) continue;
        if (count == ui.all.size()) ui.all.emplace_back();
        fill(ui.all[count++], &row);
    }
    ui.all.resize(count);
}

std::vector<std::string> gesture_how_to(GesturePad pad, const std::string& key) {
    std::vector<std::string> lines;
    if (pad != GesturePad::off)
        lines.push_back(std::string("Wheel button (") + menu::kGesturePadNames[std::size_t(pad)] +
                        "): hold it, tilt the right stick and let go. Or tap it and choose.");
    if (!key.empty()) lines.push_back("Wheel key (" + key + "): hold it, move the mouse and let go. Or press it, then a number from 1 to 8.");
    return lines;
}

std::string gesture_clash_text(const char* control, bool key) {
    // (The chat's key is no control of the game's.)
    if (key && std::string_view(control) == "Chat key") return "This key is also the chat key. The chat wins.";
    return std::string(key ? "This key is also " : "This button is also ") + control + ". The game control wins.";
}

} // namespace dw4::game
