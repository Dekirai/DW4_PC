#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string_view>

namespace dw4::engine {

inline constexpr int kUltimate = 3;
inline constexpr int kMaxDifficulty = kUltimate;
constexpr bool is_ultimate(int difficulty) { return difficulty == kUltimate; }

// Retail scripts, generator lists and reward grades stop at Very Hard.
// Story storage uses the actual difficulty, including Ultimate.
constexpr int content_difficulty(int difficulty) { return is_ultimate(difficulty) ? 2 : difficulty; }
constexpr bool ultimate_available(bool cleared_very_hard) { return cleared_very_hard; }
// Only the five primary attributes. Level-limited guest builds and timed
// challenges keep the original limit, even with a stronger home build.
constexpr int attribute_limit(int difficulty, int level_cap = 0, bool timed = false) {
    return is_ultimate(difficulty) && level_cap == 0 && !timed ? 99'999 : 9'999;
}

// Integer percentages. The stage keys are the engine's lower-case names.
// These base HP rates are for bosses and scripted exceptions. For wave
// health use ultimate::encounter with the actual record and stage.
// Boss rooms belong to their land, including all three parts of Zone X.
struct EnemyFactors {
    int hp = 100, strength = 100, wisdom = 100, experience = 100;
    constexpr bool operator==(const EnemyFactors&) const = default;
};

constexpr EnemyFactors enemy_factors(int difficulty, std::string_view stage) {
    if (!is_ultimate(difficulty)) return {};
    if (stage.starts_with("stag01") || stage.starts_with("stag00") || stage.starts_with("staggf") ||
        stage.starts_with("dng1") || stage == "stagbs01") return {150, 200, 125, 250};
    if (stage.starts_with("stag02") || stage.starts_with("dng2") || stage == "stagbs02") return {175, 250, 140, 250};
    // Three consecutive health bars. Keep the land's damage and rewards.
    if (stage == "stagbs04" || stage == "stagbs05" || stage == "stagbs06") return {200, 350, 175, 350};
    if (stage.starts_with("stag04") || stage.starts_with("dng4")) return {250, 350, 175, 350};
    return {200, 300, 150, 300}; // Venom Jungle and all quest dungeons
}

constexpr int enemy_value(int base, int percent) {
    if (percent == 100) return base;
    return int(std::clamp<std::int64_t>(std::int64_t(base) * percent / 100, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
}

// Most scripted reappearances carry forward a model's remaining HP, which
// is already scaled. Only these two scripts supply a fixed Very Hard value.
constexpr int scripted_enemy_hp(EnemyFactors factors, std::string_view model, int record, int hp) {
    if ((model == "e_mummy" && record == 124 && hp == 2738) || (model == "f_devl1" && record == 362 && hp == 26620))
        return enemy_value(hp, factors.hp);
    return hp;
}

// Multiply the actual award once, after the party split. The train's
// fragile mecha and the two Numemon keep the ordinary event rate.
constexpr int enemy_exp_rate(EnemyFactors factors, int record, int event_percent) {
    const int rate = record == 54 || record == 636 || record == 637 ? 100 : factors.experience;
    return std::min(1000, enemy_value(event_percent, rate));
}

} // namespace dw4::engine
