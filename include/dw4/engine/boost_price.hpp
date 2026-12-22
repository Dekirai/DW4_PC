#pragma once

// The X-Data shop's prices (release 0.3.0): what the next point of a value
// costs follows only from the boosts the form already has in that value
// (PlayerSlot::upcnt, read before the purchase). One rule in every mode: solo,
// couch co-op, LAN and online. Level and equipment do not matter: nothing here
// takes a shown value or one used in a fight, and no caller may pass one. Pure
// functions on whole numbers, so every machine of a session gets the same
// price. The rules only; the windows are in subwnd_shop.cpp, which also keeps
// the prices of 0.2.10 and before for the save states of those releases
// (StageSnapshot::classic_xdata).

#include <cstdint>

namespace dw4::engine {

// The seven values the shop sells, each with its slot in PlayerSlot::upcnt
// (std::size_t(stat) is the index). That is not the order of the shop's list.
enum class BoostStat : std::uint8_t { hp_max = 0, mp_max = 1, strength = 2, defense = 3, wisdom = 4, spirit = 5, speed = 6 };

inline constexpr int kBoostStep = 5;        // so many boosts make a point of an attribute 1 X-Data dearer
inline constexpr int kBoostStepHpMp = 25;   // the same for HP Max and MP Max
inline constexpr int kBoostPriceMost = 400; // no point costs more
inline constexpr int kBoostsAtOnce = 100;   // the most points of one purchase

constexpr int boost_step(BoostStat stat) {
    return stat == BoostStat::hp_max || stat == BoostStat::mp_max ? kBoostStepHpMp : kBoostStep;
}

// The X-Data for the next point of `stat` with `boosts` boosts in it: 1 to
// kBoostPriceMost. A negative count is read as 0.
constexpr int boost_price(BoostStat stat, int boosts) {
    const int price = 1 + (boosts > 0 ? boosts : 0) / boost_step(stat);
    return price < kBoostPriceMost ? price : kBoostPriceMost;
}

// The X-Data for the next `points` points together: exactly what they cost
// one after another, so at most 40,000 for one purchase. 0 for no points.
constexpr int boost_total(BoostStat stat, int boosts, int points) {
    int total = 0;
    for (int i = 0; i < points; ++i) total += boost_price(stat, boosts + i);
    return total;
}

// How many points `xdata` pays for, at most `most` (the caller's bound:
// kBoostsAtOnce and the points left to the value's limit). 0 when not even
// one is affordable.
constexpr int boost_payable(BoostStat stat, int boosts, int xdata, int most) {
    int points = 0;
    for (int left = xdata; points < most; ++points) {
        const int price = boost_price(stat, boosts + points);
        if (price > left) break;
        left -= price;
    }
    return points;
}

} // namespace dw4::engine
