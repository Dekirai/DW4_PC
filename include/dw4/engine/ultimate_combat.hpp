#pragma once

#include "difficulty.hpp"

namespace dw4::engine::ultimate {

// Only ordinary encounters scale with regional EXP. Retain the original
// Ultimate ratios for bosses, the train and special scripted EXP rows.
bool ordinary(std::string_view stage, std::string_view model, int record);
EnemyFactors encounter(int difficulty, std::string_view stage, std::string_view model, int record);

// Add up to half of a mitigated magic hit. Taper the bonus between a
// sixth and a third of a full health bar. No floor and no extra damage
// on an already dangerous hit. More Spirit always helps before rounding.
constexpr int spell_damage(int damage, int max_hp) {
    if (damage <= 0 || max_hp <= 0) return damage;
    return damage + std::min(damage / 2, std::max(0, max_hp / 3 - damage) / 2);
}

// Extra natural growth after the first level that can equip gamma Boards.
// The curve is for a growth rate of 100. Apply each form's own rate and
// round only once per stat. No permanent boost counter is changed.
constexpr int growth_bonus(int level, int grow) {
    struct Point { int level, extra; };
    constexpr Point curve[]{{113, 0}, {200, 625}, {300, 2132}, {500, 4295}, {750, 6318}, {999, 8344}};
    if (level <= curve[0].level || grow <= 0) return 0;
    level = std::min(level, 999);
    auto left = curve[0];
    for (const auto right : curve) {
        if (level <= right.level) {
            const int width = right.level - left.level;
            const int scaled = left.extra * width + (right.extra - left.extra) * (level - left.level);
            return int((std::int64_t(scaled) * grow + 50 * width) / (100 * width));
        }
        left = right;
    }
    return 0;
}

// The regular curve, equipment, buffs and permanent purchases stay intact.
// Match the profile preview by retaining the odd point of a defensive bonus.
constexpr int stat_bonus(int level, int grow, bool defensive) {
    const int extra = growth_bonus(level, grow);
    return defensive ? extra - extra / 2 : extra;
}

constexpr int boss_spell(int damage, int hp) {
    if (damage <= 0 || hp <= 0) return damage;
    // One point of maximum health per hundred at most. Fade from 3% to
    // 5% so a point of extra Spirit never increases incoming damage.
    return damage + std::clamp((hp / 20 - damage) / 2, 0, hp / 100);
}

constexpr int specialist(int damage) {
    return std::min(99999, damage + (damage + 5) / 10);
}

// Only combat consumes these effective values. The saved boosts, equipment,
// status page, shop and synchronized guests keep the ordinary stat path.
constexpr bool active(int difficulty, int level_cap, bool timed) {
    return attribute_limit(difficulty, level_cap, timed) > 9999;
}

// x beyond the knee gives span * x / (span + x). This starts with slope
// one, never decreases and reaches half its extra range after one span.
// Round to nearest with integers so every machine makes the same decisions.
constexpr int effective(int value, int knee, int span) {
    if (value <= knee) return value;
    const auto x = std::int64_t(value) - knee;
    return knee + int((x * span + (span + x) / 2) / (span + x));
}
constexpr int offense(int value) { return effective(value, 9999, 36000); }
constexpr int defense(int value) { return effective(value, 6000, 7500); }
constexpr int dodge(int value) { return effective(value, 5000, 5000); }

// The original accuracy is in whole percent. Above the knee preserve
// hundredths, without a jump up in accuracy when crossing the threshold.
// An explicit block is resolved before this roll. Evade and zero-accuracy
// attacks retain their own effects.
constexpr int physical_chance(int speed, int evade, int accuracy, int enemy_speed) {
    const auto numerator = std::int64_t(accuracy) * enemy_speed;
    const auto divisor = std::int64_t(dodge(speed)) * (evade + 100LL) / 100;
    const auto at_knee = 5000LL * (evade + 100LL) / 100;
    if (divisor <= 0 || at_knee <= 0) return 10000;
    const auto bound = std::clamp<std::int64_t>(numerator / at_knee, 0, 100) * 100;
    return int(std::clamp<std::int64_t>(numerator * 100 / divisor, 0, bound));
}
} // namespace dw4::engine::ultimate
