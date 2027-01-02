#pragma once

// Local tracking, controls and display only. Profiles can also be opened
// by a build without SteamVR support.
#include <algorithm>

namespace dw4::game {

enum class VrTurn { snap, smooth, off };
inline constexpr const char* kVrTurnLabels[]{"Snap", "Smooth", "Off"};
inline constexpr const char* kVrTurnWords[]{"snap", "smooth", "off"};

struct VrComfort {
    VrTurn turn = VrTurn::snap;
    int snap_angle = 30; // degrees per deflection
    int turn_speed = 90; // degrees per second at full stick travel
    bool swing_attacks = true;
    int hud_size = 100;
    int hud_offset = 0; // positive raises the HUD
    bool wrist_map = true;
    bool wrist_status = true;
    int swing_distance = 20; // centimetres of grip travel
    int swing_speed = 200; // peak centimetres per second
    int reach = 60; // centimetres in front of the headset
    bool physical_guard = true;
    bool holsters = true;
    bool tech_gestures = true;
    bool environment_gestures = true;
    bool hand_movement = false;
    bool left_handed = false;
    bool gun_aim = false;
    bool laser_sight = true;
    bool dynamic_resolution = false;
    bool spectator = false;
    bool mirror = false;
    bool vignette = false;
    bool body = false;
    bool haptics = true;
    bool digivice = true;
    bool boss_intro = false;
    bool evolution_effects = true;
    bool voice_chat = false;
    bool voice_party = false;
    bool dual_triggers = false;

    bool operator==(const VrComfort&) const = default;
};

struct VrToggle {
    const char* key;
    const char* label;
    bool VrComfort::*value;
    const char* help;
};

inline constexpr VrToggle kVrToggles[]{
    {"swing_attacks", "Swing attacks", &VrComfort::swing_attacks, "You can always attack with A or your main trigger."},
    {"physical_guard", "Cross arms to guard", &VrComfort::physical_guard,
     "Cross your wrists in front of your chest to block. Separate them to release."},
    {"holsters", "Weapon holsters", &VrComfort::holsters,
     "Draw up from the left or right hip for weapon 1 or 2. Draw forward from either shoulder for weapon 3."},
    {"tech_gestures", "Cast with a gesture", &VrComfort::tech_gestures,
     "In the Tech panel, hold your main hand near your chest, then extend it to cast."},
    {"environment_gestures", "Reach to interact", &VrComfort::environment_gestures,
     "At a prompt, reach forward from your chest. For labelled loot you can also pause with your main hand low in front, then lift."},
    {"left_handed", "Left-handed combat", &VrComfort::left_handed,
     "Use the left trigger to attack, the right to guard and the left hand for aiming and reaching."},
    {"hand_movement", "Move relative to hand", &VrComfort::hand_movement,
     "Point your off hand in the direction you want the movement stick to take you."},
    {"gun_aim", "Aim guns by hand", &VrComfort::gun_aim,
     "Aim with the firing hand. Tilt up or down by up to 30 degrees. Otherwise, face the target."},
    {"laser_sight", "Gun aiming guide", &VrComfort::laser_sight,
     "Show a guide from the firing hand. Level shots can still use aim assistance."},
    {"dual_triggers", "Shoot with either hand", &VrComfort::dual_triggers,
     "Either trigger fires. Hold the other as you release to switch hands after cooldown. Cross your arms to guard."},
    {"wrist_map", "Map on right wrist", &VrComfort::wrist_map,
     "Turn your right wrist toward your face to see the map. Turn this off to keep the map in view."},
    {"wrist_status", "Status on left wrist", &VrComfort::wrist_status,
     "Turn your left wrist toward your face to check HP and MP. Turn this off to keep them in view."},
    {"digivice", "Wrist Digivice", &VrComfort::digivice, "Look at either wrist and press X. Use the right stick to browse, B to close."},
    {"haptics", "Controller vibration", &VrComfort::haptics, "Feel feedback in supported controllers."},
    {"body", "Show body", &VrComfort::body, "See your Digimon's body in first person."},
    {"mirror", "Mirror", &VrComfort::mirror, "See a reflection of your Digimon."},
    {"spectator", "Spectator view", &VrComfort::spectator, "Show a separate view for people watching on the monitor."},
    {"dynamic_resolution", "Dynamic resolution", &VrComfort::dynamic_resolution,
     "Adjust render resolution automatically to keep up with the headset."},
    {"vignette", "Comfort vignette", &VrComfort::vignette, "Darken the edges of your view during movement."},
    {"boss_intro", "Boss introductions", &VrComfort::boss_intro, "Show boss introductions in VR."},
    {"evolution_effects", "Digivolution effects", &VrComfort::evolution_effects, "Show effects when you digivolve."},
    {"voice_chat", "Voice chat", &VrComfort::voice_chat, "Hold the left grip near your mouth to speak."},
    {"voice_party", "Party voice", &VrComfort::voice_party, "Limit voice chat to your party."},
};

struct VrSlider {
    const char* key;
    const char* label;
    int VrComfort::*value;
    int low, high, step;

    constexpr bool visible(VrTurn turn) const {
        if (value == &VrComfort::snap_angle) return turn == VrTurn::snap;
        if (value == &VrComfort::turn_speed) return turn == VrTurn::smooth;
        return true;
    }

    constexpr const char* unit() const {
        if (value == &VrComfort::snap_angle) return " deg";
        if (value == &VrComfort::turn_speed) return " deg/s";
        if (value == &VrComfort::swing_speed) return " cm/s";
        if (value == &VrComfort::swing_distance || value == &VrComfort::reach) return " cm";
        return " %";
    }
};

inline constexpr VrSlider kVrSliders[]{
    {"snap_angle", "Snap angle", &VrComfort::snap_angle, 15, 90, 15},
    {"turn_speed", "Turn speed", &VrComfort::turn_speed, 30, 180, 15},
    {"hud_size", "HUD size", &VrComfort::hud_size, 75, 125, 5},
    {"hud_offset", "HUD vertical offset", &VrComfort::hud_offset, -20, 20, 2},
    {"swing_distance", "Minimum swing", &VrComfort::swing_distance, 14, 38, 2},
    {"swing_speed", "Minimum speed", &VrComfort::swing_speed, 120, 350, 10},
    {"reach", "Arm reach", &VrComfort::reach, 40, 85, 5},
};

inline constexpr VrComfort clamp_vr(VrComfort vr) {
    if (vr.turn < VrTurn::snap || vr.turn > VrTurn::off) vr.turn = VrTurn::snap;
    for (const auto& slider : kVrSliders) {
        // Clamp before rounding so even a hand-edited INT_MAX is safe.
        const int offset = std::clamp(vr.*slider.value, slider.low, slider.high) - slider.low;
        vr.*slider.value = slider.low + (offset + slider.step / 2) / slider.step * slider.step;
    }
    return vr;
}

} // namespace dw4::game
