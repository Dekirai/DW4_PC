#pragma once

// Where the HUD's Next LV line shows (settings.ini [hud] next_level,
// hud_next_level.hpp). The owner's answer: online by default, "everywhere" as
// an F1 value; offline the HUD stays the original until a player picks it.
// Header only, so the settings and the menu's apply layer need no engine.

#include <cctype>
#include <string>
#include <string_view>

namespace dw4::game {

enum class NextLevelMode { off, online, everywhere };

// "off", "online", "everywhere" (any case; anything else: online, the default).
inline NextLevelMode parse_next_level_mode(std::string_view text) {
    std::string mode(text);
    for (auto& c : mode) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (mode == "off" || mode == "false" || mode == "0" || mode == "none") return NextLevelMode::off;
    if (mode == "everywhere" || mode == "all" || mode == "on" || mode == "true" || mode == "1") return NextLevelMode::everywhere;
    return NextLevelMode::online;
}

inline const char* next_level_mode_name(NextLevelMode mode) {
    switch (mode) {
    case NextLevelMode::off: return "off";
    case NextLevelMode::everywhere: return "everywhere";
    default: return "online";
    }
}

// `online`: the engine's online rules are on (a session, the solo instance).
inline bool next_level_shown(NextLevelMode mode, bool online) {
    return mode == NextLevelMode::everywhere || (mode == NextLevelMode::online && online);
}

// The online network indicator (the ping box, game_main) stands in the lower
// left corner, where the first panel's Next LV line stands in a 4:3 picture
// (NLT1's 1280x960 shot: the box over "Next LV: 597"); while the HUD shows
// the lines it moves to the upper left corner. `lowered`: the level sync lowers
// a player here, whose Own LV line stands there with every mode. `menu_open`:
// the status window or a shop fills the picture. The HUD's lines are not drawn
// then, and the upper left corner holds the window's own panels (the box
// covered the name of the Digimon's kind), so the box stays in the lower left.
inline bool net_indicator_on_top(NextLevelMode mode, bool online, bool lowered = false, bool menu_open = false) {
    return !menu_open && (next_level_shown(mode, online) || (online && lowered));
}

// The upper left corner of the 4:3 picture holds the quest stages' timer and
// quest name (dngq* first.lua: i_timenm0 at V<-290,217>, i_questnm1 at
// V<-290,182> in the 640 x 480 space, so from 30 of 640 on, down to about 96
// of 480 with the name's plate). The ping box on top keeps out of it: `wanted`
// (its top: under the state notice) while the box ends left of that column
// (in the bar beside the picture of a wide window), else below the column.
// Window units (ImGui's); the picture is the 4:3 one the host draws (the
// window's height on a wider window, its width on a narrower one, centred).
inline constexpr float kQuestPlatesLeft = 30.0f / 640.0f;
inline constexpr float kQuestPlatesBottom = 96.0f / 480.0f;
inline float net_indicator_top_y(float window_w, float window_h, float box_x, float box_w, float wanted) {
    float picture_x = 0.0f, picture_y = 0.0f, picture_w = window_w, picture_h = window_h;
    if (window_w * 3.0f > window_h * 4.0f) {
        picture_w = window_h * 4.0f / 3.0f;
        picture_x = (window_w - picture_w) * 0.5f;
    } else {
        picture_h = window_w * 3.0f / 4.0f;
        picture_y = (window_h - picture_h) * 0.5f;
    }
    if (box_x + box_w <= picture_x + picture_w * kQuestPlatesLeft) return wanted;
    const float below = picture_y + picture_h * kQuestPlatesBottom;
    return wanted > below ? wanted : below;
}

} // namespace dw4::game
