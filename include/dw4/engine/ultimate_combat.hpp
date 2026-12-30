#pragma once

#include "difficulty.hpp"

namespace dw4::engine::ultimate {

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
