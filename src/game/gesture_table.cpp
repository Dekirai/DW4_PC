#include "gesture_table.hpp"

#include <algorithm>
#include <array>

namespace dw4::game {
namespace {
constexpr float kEnd = kGestureClipEnd;
constexpr auto kFistGun = GestureClip::fist_gun_a;

// 1 Victory: crouch, a high leap, the arm up.
constexpr std::array kVictory{
    GesturePart{.clip = "dcngD01", .blend = 8, .letter = kFistGun},
    GesturePart{.clip = "dcngD02", .times = 6, .blend = 4, .letter = kFistGun},
};
// 2 Wave: the left hand to and fro, from the top on, where the clip ends (from
// key 2 on it would jump half a body height in one frame).
constexpr std::array kWave{
    GesturePart{.clip = "itemD01", .blend = 8},
    GesturePart{.clip = "itemD01", .first = 5, .last = 2, .speed = 0.35f, .times = 4, .to_and_fro = true},
};
// 3 Dance: poses on a beat, one turn, the arm up.
constexpr std::array kDance{
    GesturePart{.clip = "guardD", .first = 0, .last = 1, .blend = 8},
    GesturePart{.clip = "waitG", .first = 0, .last = 4, .blend = 8},
    GesturePart{.clip = "spellD", .first = 5, .last = 7, .blend = 8},
    GesturePart{.clip = "waitA", .first = 0, .last = 4, .blend = 8},
    GesturePart{.clip = "itemD01", .first = 5, .last = 6, .blend = 8},
    GesturePart{.clip = "waitS", .first = 0, .last = 4, .blend = 8},
    GesturePart{.clip = "hatcD02", .first = 3, .last = 12, .blend = 6},
    GesturePart{.clip = "dcngD02", .first = 0, .last = 6, .blend = 8, .letter = kFistGun},
};
// 4 Spin: three pirouettes (the turn 3-12 does not close by itself: the seam).
constexpr std::array kSpin{
    GesturePart{.clip = "hatcD02", .first = 0, .last = 3, .blend = 6},
    GesturePart{.clip = "hatcD02", .first = 3, .last = 12, .times = 3, .seam = 3},
    GesturePart{.clip = "hatcD02", .first = 12, .last = kEnd},
};
// 5 Shadow Box: guard, duck, upper cut.
constexpr std::array kShadowBox{
    GesturePart{.clip = "vatcA1", .blend = 6},
    GesturePart{.clip = "vatcA2", .blend = 2},
    GesturePart{.clip = "vatcA3", .blend = 3},
};
// 6 Breakdance: the rookies' whirl on one hand (keys 11-17 close exactly, on rookies only).
constexpr std::array kBreakdance{
    GesturePart{.clip = "hatcA02", .first = 9, .last = 11, .blend = 8},
    GesturePart{.clip = "hatcA02", .first = 11, .last = 17, .times = 12},
    GesturePart{.clip = "hatcA02", .first = 17, .last = 18},
    GesturePart{.clip = "jumpD03", .blend = 8},
};
// 6 Somersault: the digivolutions', in the air.
constexpr std::array kSomersault{
    GesturePart{.clip = "jumpD03", .blend = 6},
    GesturePart{.clip = "katcS03", .blend = 6},
    GesturePart{.clip = "jumpD03", .blend = 4},
};
// 7 Fist Up: the arm straight up, held.
constexpr std::array kFistUp{
    GesturePart{.clip = "spellD", .blend = 8},
    GesturePart{.clip = "spellD", .first = 2, .last = 5, .speed = 0.5f, .times = 3, .to_and_fro = true},
};
// 8 Help!: on the back, half up, reaching out. (The game plays ldmgD05 once;
// over and over it needs the seam, most of all for the rookies' heads.)
constexpr std::array kHelp{
    GesturePart{.clip = "ldmgD04", .blend = 10},
    GesturePart{.clip = "ldmgD05", .times = 0, .blend = 3, .seam = 6},
};
constexpr std::array kHelpUp{
    GesturePart{.clip = "ldmgD06", .blend = 3},
};
// 9 Rest, 10 Dizzy: the sleep and the stun picture.
constexpr std::array kRest{
    GesturePart{.clip = "sleepD", .times = 0, .blend = 15, .letter = kFistGun},
};
constexpr std::array kDizzy{
    GesturePart{.clip = "stunD", .times = 0, .blend = 10, .letter = kFistGun},
};
// 11 Play Dead: staggers, falls, lies; up again backwards.
constexpr std::array kPlayDead{
    GesturePart{.clip = "deadD", .blend = 8, .letter = kFistGun},
};
constexpr std::array kPlayDeadUp{
    GesturePart{.clip = "deadD", .first = kEnd, .last = 0, .speed = 1.6f, .blend = 4, .letter = kFistGun},
};
// 12 Fight Pose: the form's own battle stance ...
constexpr std::array kFightPose{
    GesturePart{.clip = "waitD", .times = 0, .blend = 8, .letter = GestureClip::by_weapon},
};
// ... and its guard, slowly up and down, for the forms that stand in the towns
// with a weapon class just as they do in a fight (the wait clips of their p_
// and m_ packages are the same): their battle stance would show nothing.
// (gesture_pose_tests compares the clips: every such pair, and no other.)
constexpr std::array kFightGuard{
    GesturePart{.clip = "guardD", .speed = 0.5f, .times = 0, .to_and_fro = true, .blend = 8, .letter = GestureClip::by_weapon},
};
constexpr std::array<std::string_view, 16> kFightGuardClasses{
    "AG", "AG", "AG", "AG", // the rookies
    "A",                    // WereGarurumon
    "S",                    // H-Kabuterimon
    "S",                    // WarGreymon
    "", "",                 // Cl-Angemon, Beelzemon BM
    "DS",                   // Alphamon
    "",                     // BK WarGreymon
    "SG",                   // IPDramonFM
    "",                     // IPDramonPM
    "DSG",                  // MetalGarurumon
    "S",                    // Gallantmon CM
    "",                     // Susanomon
};

constexpr GestureShape kVictoryShape{.label = "Victory", .code = "victory", .parts = kVictory};
constexpr GestureShape kWaveShape{.label = "Wave", .code = "wave", .parts = kWave};
constexpr GestureShape kDanceShape{.label = "Dance", .code = "dance", .parts = kDance, .rounds = 0};
constexpr GestureShape kSpinShape{.label = "Spin", .code = "spin", .parts = kSpin, .floor = true};
constexpr GestureShape kShadowBoxShape{.label = "Shadow Box", .code = "shadowbox", .parts = kShadowBox, .rounds = 2};
constexpr GestureShape kBreakdanceShape{.label = "Breakdance", .code = "breakdance", .parts = kBreakdance, .floor = true};
constexpr GestureShape kSomersaultShape{.label = "Somersault", .code = "somersault", .parts = kSomersault, .rounds = 2};
constexpr GestureShape kFistUpShape{.label = "Fist Up", .code = "fistup", .parts = kFistUp};
constexpr GestureShape kHelpShape{.label = "Help!", .code = "helpme", .parts = kHelp, .get_up = kHelpUp};
constexpr GestureShape kRestShape{.label = "Rest", .code = "rest", .parts = kRest};
constexpr GestureShape kDizzyShape{.label = "Dizzy", .code = "dizzy", .parts = kDizzy};
constexpr GestureShape kPlayDeadShape{.label = "Play Dead", .code = "playdead", .parts = kPlayDead, .get_up = kPlayDeadUp};
constexpr GestureShape kFightPoseShape{.label = "Fight Pose", .code = "fightpose", .parts = kFightPose};
constexpr GestureShape kFightGuardShape{.label = "Fight Pose", .code = "fightpose", .parts = kFightGuard};

// 128-129 use the digivolution scene clips, sampled without scene placement.
constexpr std::array kShowOff{GesturePart{.clip = "enjoy", .blend = 8}};
constexpr std::array kPowerUp{GesturePart{.clip = "entr", .first = 30, .blend = 8}};
constexpr std::array kFinish{kShadowBox[0], kShadowBox[1], kShadowBox[2], kSpin[0], kSpin[1], kSpin[2], kVictory[0], kVictory[1]};
constexpr GestureShape kShowOffShape{.label = "Show-off", .code = "showoff", .parts = kShowOff};
constexpr GestureShape kPowerUpShape{.label = "Power Up", .code = "powerup", .parts = kPowerUp};
constexpr GestureShape kFinishShape{.label = "Big Finish", .code = "bigfinish", .parts = kFinish};

// 131 Royal Salute: draw up into guard, raise the hand, hold high, lower it.
constexpr std::array kSalute{
    GesturePart{.clip = "guardD", .first = 0, .last = 1, .speed = 0.125f, .blend = 8},
    GesturePart{.clip = "itemD01", .first = 2, .last = 5, .speed = 0.4f, .blend = 8},
    GesturePart{.clip = "spellD", .first = 2, .last = 5, .speed = 0.4f, .blend = 10},
    GesturePart{.clip = "spellD", .first = 5, .last = 6, .speed = 0.1f, .to_and_fro = true},
    GesturePart{.clip = "itemD01", .first = 5, .last = 2, .speed = 0.5f, .blend = 8},
    GesturePart{.clip = "guardD", .first = 1, .last = 0, .speed = 0.125f, .blend = 8},
};
// 132 Thunder Strike: a long wind-up, one fast turn into a rising strike.
constexpr std::array kThunderStrike{
    GesturePart{.clip = "spellD", .first = 2, .last = 7, .speed = 0.25f, .blend = 8},
    GesturePart{.clip = "hatcD02", .first = 0, .last = 3, .speed = 0.75f, .blend = 6},
    GesturePart{.clip = "hatcD02", .first = 3, .last = 12, .speed = 1.5f},
    kShadowBox[1], kShadowBox[2], kSalute.back(),
};
constexpr GestureShape kSaluteShape{.label = "Royal Salute", .code = "salute", .parts = kSalute};
constexpr GestureShape kThunderStrikeShape{.label = "Thunder Strike", .code = "thunderstrike", .parts = kThunderStrike};

constexpr std::array kTable{
    GestureRow{.id = 1, .rookie = kVictoryShape, .digivolution = kVictoryShape},
    GestureRow{.id = 2, .weapon_hidden = true, .rookie = kWaveShape, .digivolution = kWaveShape},
    GestureRow{.id = 3, .stays = true, .weapon_hidden = true, .hip_held = true, .rookie = kDanceShape, .digivolution = kDanceShape},
    GestureRow{.id = 4, .hip_held = true, .rookie = kSpinShape, .digivolution = kSpinShape},
    GestureRow{.id = 5, .weapon_hidden = true, .hip_held = true, .rookie = kShadowBoxShape, .digivolution = kShadowBoxShape},
    GestureRow{.id = 6, .weapon_hidden = true, .hip_held = true, .rookie = kBreakdanceShape, .digivolution = kSomersaultShape},
    GestureRow{.id = 7, .rookie = kFistUpShape, .digivolution = kFistUpShape},
    GestureRow{.id = 8, .stays = true, .weapon_hidden = true, .rookie = kHelpShape, .digivolution = kHelpShape},
    GestureRow{.id = 9, .stays = true, .lobby = true, .weapon_hidden = true, .rookie = kRestShape, .digivolution = kRestShape},
    GestureRow{.id = 10, .stays = true, .lobby = true, .weapon_hidden = true, .rookie = kDizzyShape, .digivolution = kDizzyShape},
    GestureRow{.id = 11, .stays = true, .lobby = true, .weapon_hidden = true, .hip_held = true, .rookie = kPlayDeadShape, .digivolution = kPlayDeadShape},
    GestureRow{.id = 12, .stays = true, .lobby = true, .rookie = kFightPoseShape, .digivolution = kFightPoseShape,
               .other = kFightGuardShape, .other_classes = kFightGuardClasses},
    GestureRow{.id = 128, .weapon_hidden = true, .hip_held = true, .rookie = kShowOffShape, .digivolution = kShowOffShape},
    GestureRow{.id = 129, .weapon_hidden = true, .hip_held = true, .rookie = kPowerUpShape, .digivolution = kPowerUpShape},
    GestureRow{.id = 130, .weapon_hidden = true, .hip_held = true, .rookie = kFinishShape, .digivolution = kFinishShape},
    GestureRow{.id = 131, .weapon_hidden = true, .hip_held = true, .staff_only = true, .rookie = kSaluteShape, .digivolution = kSaluteShape},
    GestureRow{.id = 132, .weapon_hidden = true, .hip_held = true, .staff_only = true, .rookie = kThunderStrikeShape, .digivolution = kThunderStrikeShape},
};

char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }
bool same_word(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}
} // namespace

std::span<const GestureRow> gesture_table() { return kTable; }

const GestureRow* find_gesture(int id) {
    for (const auto& row : kTable)
        if (int(row.id) == id) return &row;
    return nullptr;
}

const GestureRow* find_gesture(std::string_view code) {
    for (const auto& row : kTable)
        if (same_word(code, row.rookie.code) || same_word(code, row.digivolution.code)) return &row;
    return nullptr;
}

bool gesture_rookie(int species) { return species >= 0 && species <= 3; }

const GestureShape& gesture_shape(const GestureRow& row, int species, char weapon_class) {
    if (species >= 0 && std::size_t(species) < row.other_classes.size() &&
        row.other_classes[std::size_t(species)].find(weapon_class) != std::string_view::npos)
        return row.other;
    return gesture_rookie(species) ? row.rookie : row.digivolution;
}

std::string gesture_label(int id, int species) {
    const auto* row = find_gesture(id);
    return row ? std::string(gesture_shape(*row, species, 'D').label) : std::string();
}

std::string gesture_codes() {
    std::string out;
    const auto add = [&out](std::string_view code) {
        if (!out.empty()) out += ", ";
        out += code;
    };
    for (const auto& row : kTable) {
        add(row.rookie.code);
        if (!same_word(row.rookie.code, row.digivolution.code)) add(row.digivolution.code);
    }
    return out;
}

char gesture_weapon_class(std::string_view idle_clip) {
    if (idle_clip.size() != 5 || idle_clip.substr(0, 4) != "wait") return 'D';
    const char c = idle_clip.back();
    return c == 'S' || c == 'A' || c == 'G' ? c : 'D';
}

std::string gesture_clip(const GesturePart& part, char weapon_class) {
    std::string clip = part.clip;
    char letter = 'D';
    if (part.letter == GestureClip::fist_gun_a && (weapon_class == 'A' || weapon_class == 'G')) letter = 'A';
    if (part.letter == GestureClip::by_weapon) letter = weapon_class;
    if (letter == 'D') return clip;
    // (The letter stands before the clip's number: "dcngD01"; a clip without one ends with it.)
    const auto at = clip.find_last_of('D');
    if (at != std::string::npos) clip[at] = letter;
    return clip;
}

} // namespace dw4::game
