// The X-Data shop's prices (dw4/engine/boost_price.hpp): the rule's numbers,
// its bounds, and that a purchase of several points costs what the points cost
// one by one. No game data. The shop's windows have their own tests.

#include "dw4/engine/boost_price.hpp"

#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::engine;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
void equal(int value, int expected, const std::string& what) {
    check(value == expected, what + ": " + std::to_string(value) + ", expected " + std::to_string(expected));
}

struct Named {
    BoostStat stat;
    const char* name;
};
constexpr std::array<Named, 5> kAttributes{{{BoostStat::strength, "Strength"},
                                            {BoostStat::defense, "Defense"},
                                            {BoostStat::wisdom, "Wisdom"},
                                            {BoostStat::spirit, "Spirit"},
                                            {BoostStat::speed, "Speed"}}};
constexpr std::array<Named, 2> kHpMp{{{BoostStat::hp_max, "HP Max"}, {BoostStat::mp_max, "MP Max"}}};
constexpr int kWallet = 9999; // the most X-Data a shop leaves
constexpr int kNoBound = 1000000;

// The slots of PlayerSlot::upcnt (MHP, MMP, STR, DEF, WIS, SPI, SPD).
static_assert(int(BoostStat::hp_max) == 0 && int(BoostStat::mp_max) == 1 && int(BoostStat::strength) == 2 && int(BoostStat::defense) == 3 &&
              int(BoostStat::wisdom) == 4 && int(BoostStat::spirit) == 5 && int(BoostStat::speed) == 6);
// Usable at compile time: nothing but the arguments decides a price.
static_assert(boost_price(BoostStat::strength, 0) == 1 && boost_total(BoostStat::strength, 0, 100) == 1050 &&
              boost_payable(BoostStat::strength, 0, kWallet, kBoostsAtOnce) == 100);

void prices() {
    constexpr int lowest = std::numeric_limits<int>::min(), highest = std::numeric_limits<int>::max();
    struct Row {
        int boosts, attribute, hp_mp;
    };
    static constexpr Row rows[] = {{lowest, 1, 1},   {-26, 1, 1},     {-1, 1, 1},      {0, 1, 1},       {4, 1, 1},        {5, 2, 1},
                                   {24, 5, 1},       {25, 6, 2},      {49, 10, 2},     {50, 11, 3},     {100, 21, 5},     {500, 101, 21},
                                   {1000, 201, 41},  {1994, 399, 80}, {1995, 400, 80}, {2000, 400, 81}, {9974, 400, 399}, {9975, 400, 400},
                                   {99999, 400, 400}, {highest, 400, 400}};
    for (const auto& row : rows) {
        const std::string at = " with " + std::to_string(row.boosts) + " boosts";
        for (const auto& [stat, name] : kAttributes) equal(boost_price(stat, row.boosts), row.attribute, name + at);
        for (const auto& [stat, name] : kHpMp) equal(boost_price(stat, row.boosts), row.hp_mp, name + at);
    }
    // Every count the game can hold: a price from 1 to 400 that never falls and rises by at most 1.
    for (const auto stat : {BoostStat::strength, BoostStat::hp_max}) {
        int last = 1;
        bool sound = true;
        for (int boosts = -10; boosts <= 99999 && sound; ++boosts) {
            const int price = boost_price(stat, boosts);
            sound = price >= 1 && price <= 400 && price >= last && price <= last + 1;
            last = price;
        }
        check(sound && last == 400, std::string(stat == BoostStat::hp_max ? "HP Max" : "Strength") + ": from 1 to 400, never falling");
    }
}

void totals() {
    struct Row {
        int boosts, points, attribute, hp_mp;
    };
    static constexpr Row rows[] = {{0, 0, 0, 0},           {0, -5, 0, 0},      {0, 1, 1, 1},           {0, 10, 15, 10},       {0, 100, 1050, 250},
                                   {0, 500, 25250, 5250},  {0, 1000, 100500, 20500}, {24, 1, 5, 1},    {24, 10, 63, 19},      {24, 100, 1530, 346},
                                   {1995, 100, 40000, 8230}, {9975, 100, 40000, 40000}, {-3, 10, 12, 10}};
    for (const auto& row : rows) {
        const std::string at = " +" + std::to_string(row.points) + " with " + std::to_string(row.boosts) + " boosts";
        for (const auto& [stat, name] : kAttributes) equal(boost_total(stat, row.boosts, row.points), row.attribute, name + at);
        for (const auto& [stat, name] : kHpMp) equal(boost_total(stat, row.boosts, row.points), row.hp_mp, name + at);
    }
    // Several at once cost what they cost one by one, in any split.
    for (const auto stat : {BoostStat::speed, BoostStat::mp_max})
        for (const int boosts : {-7, 0, 3, 24, 777, 1990, 9970}) {
            int paid = 0;
            for (int i = 0; i < kBoostsAtOnce; ++i) paid += boost_price(stat, boosts + i);
            equal(boost_total(stat, boosts, kBoostsAtOnce), paid, "100 points against 100 purchases from " + std::to_string(boosts));
            for (const int first : {1, 10, 37, 99})
                equal(boost_total(stat, boosts, first) + boost_total(stat, boosts + first, kBoostsAtOnce - first), paid,
                      "split after " + std::to_string(first) + " from " + std::to_string(boosts));
        }
}

void payable() {
    // A full wallet from zero.
    for (const auto& [stat, name] : kAttributes) equal(boost_payable(stat, 0, kWallet, kNoBound), 313, std::string(name) + " for a full wallet");
    for (const auto& [stat, name] : kHpMp) equal(boost_payable(stat, 0, kWallet, kNoBound), 694, std::string(name) + " for a full wallet");
    // The caller's bound: one purchase, a value near its limit, nothing left to raise.
    equal(boost_payable(BoostStat::strength, 0, kWallet, kBoostsAtOnce), 100, "one purchase with a full wallet");
    equal(boost_payable(BoostStat::strength, 0, kWallet, 7), 7, "seven points to the limit");
    equal(boost_payable(BoostStat::strength, 0, kWallet, 0), 0, "at the limit");
    equal(boost_payable(BoostStat::strength, 0, kWallet, -1), 0, "above the limit");
    // The wallet's edges.
    equal(boost_payable(BoostStat::strength, 24, 2000, kBoostsAtOnce), 100, "24 boosts and 2,000 X-Data");
    equal(boost_payable(BoostStat::strength, 24, 5, kBoostsAtOnce), 1, "exactly the next point's price");
    equal(boost_payable(BoostStat::strength, 24, 4, kBoostsAtOnce), 0, "one X-Data short");
    equal(boost_payable(BoostStat::hp_max, 0, 0, kBoostsAtOnce), 0, "no X-Data");
    equal(boost_payable(BoostStat::hp_max, 0, -50, kBoostsAtOnce), 0, "less than none");
    // The answer is affordable and one point more is not, for every small wallet.
    for (const auto stat : {BoostStat::wisdom, BoostStat::hp_max})
        for (const int boosts : {-3, 0, 24, 1000, 1995})
            for (int xdata = 0; xdata <= 1200; ++xdata) {
                const int points = boost_payable(stat, boosts, xdata, kBoostsAtOnce);
                const bool most = points == kBoostsAtOnce || boost_total(stat, boosts, points + 1) > xdata;
                check(points >= 0 && points <= kBoostsAtOnce && boost_total(stat, boosts, points) <= xdata && most,
                      std::to_string(points) + " points for " + std::to_string(xdata) + " X-Data from " + std::to_string(boosts) + " boosts");
            }
}
} // namespace

int main() {
    try {
        prices();
        totals();
        payable();
        std::cout << checks << " X-Data price checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "X-Data price test failure: " << error.what() << '\n';
        return 1;
    }
}
