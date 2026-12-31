#pragma once

#include "difficulty.hpp"

#include <array>
#include <bit>
#include <string>

namespace dw4::engine::battle {

// Model-local state. The original controller still owns every transition,
// animation, hit script and death. Keep this out of character / card records.
enum Trait : std::uint8_t {
    drain = 1, explosive = 2, armour = 4, summon = 8, berserk = 16, reflect = 32,
    boss = 64, echo = 128
};
inline constexpr int kTell = 72, kFuse = 48, kEchoLife = 720, kMaxBursts = 16;
struct State {
    std::uint8_t flags{}, pattern{}, counter{};
    std::uint16_t clock{};
    std::int32_t left{}, right{}, healing{};
    // Echoes borrow only free RAM from their own family. Owner index + 1.
    std::int32_t parent{};

    constexpr bool has(Trait trait) const { return (flags & trait) != 0; }
    constexpr bool elite() const { return flags && flags < boss; }
    constexpr int reward() const { return elite() ? 100 + 25 * std::popcount(flags) : 100; }
    constexpr bool valid() const {
        return clock <= kEchoLife && counter <= 60 && left >= 0 && right >= 0 && healing >= 0 &&
               (flags == echo ? parent > 0 && clock && !pattern :
                 parent == 0 && (flags == boss ? pattern < 3 : flags < boss && !pattern && std::popcount(flags) <= 2));
    }
};

struct Burst {
    float x{}, y{}, z{};
    std::uint8_t ticks = kFuse;
};

// The warning overlay and the combat code agree on the exact unsafe area.
// Delta from the boss in world axes. A cross leaves its diagonals open.
constexpr int danger(const State& state, float dx, float dy, float dz) {
    if (state.flags != boss || !state.clock || state.clock > kTell || dy < -20 || dy > 20) return 0;
    const float r2 = dx * dx + dz * dz;
    const bool inside = state.pattern == 0 ? r2 <= 28 * 28 :
                        state.pattern == 1 ? r2 >= 20 * 20 && r2 <= 64 * 64 :
                        (dx * dx <= 7 * 7 || dz * dz <= 7 * 7) && r2 <= 60 * 60;
    return inside ? state.clock : 0;
}

constexpr int danger(const Burst& burst, float x, float y, float z) {
    const float dx = x - burst.x, dy = y - burst.y, dz = z - burst.z;
    return dy * dy <= 10 * 10 && dx * dx + dz * dz <= 19 * 19 ? burst.ticks : 0;
}

constexpr int phase(int hp, int maximum) {
    return std::int64_t(hp) * 3 > 2LL * maximum ? 0 : std::int64_t(hp) * 3 > maximum ? 1 : 2;
}
constexpr bool enraged(const State& state, int hp, int maximum) {
    return state.has(berserk) && hp > 0 && std::int64_t(hp) * 3 <= maximum;
}

State elite_roll(std::uint64_t roll, int difficulty, int max_hp, bool can_summon);
State boss_state(int max_hp, int players, int arena);
int absorb(State& state, int hp, int maximum, int damage, bool right, int attribute);
int drain_hit(State& state, int hp, int maximum, int lost);
std::string label(const State& state, int hp, int maximum);

} // namespace dw4::engine::battle
