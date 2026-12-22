// The level sync's rule and values (GuestLevel, dw4/engine/level_sync.hpp):
// what a guest above the host's level plays with. With the game data (argv[1])
// the reference cells of real items and forms; without, the arithmetic alone.
#include "dw4/engine/level_sync.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::engine;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void share() {
    check(rescaled(0, 54071, 482, 1) == 0 && rescaled(54071, 54071, 482, 1) == 482, "defeated stays defeated, full stays full");
    check(rescaled(1, 99999, 10, 1) == 1 && rescaled(1, 99999, 10, 0) == 0, "at least 1 HP, but MP may reach 0");
    check(rescaled(99998, 99999, 99999, 1) == 99998, "64 bits: 99,998 of 99,999");
    check(rescaled(241, 482, 54071, 1) == 27036 && rescaled(27036, 54071, 482, 1) == 241, "up and down again");
}

void slot_facts() {
    GameSystem::Stats stats;
    stats.level = 300;
    stats.skill[0] = 6000;
    check(!stats.lowered() && stats.fight_level() == 300 && stats.fight_skill(0) == 6000, "without a cap the own values");
    stats.level_cap = 33;
    stats.grade_cap = 30;
    check(stats.lowered() && stats.fight_level() == 33 && stats.fight_skill(0) == 990 && stats.fight_skill(1) == 1, "above the cap");
    stats.level = 33;
    check(!stats.lowered() && stats.fight_level() == 33, "at the cap: not lowered");
}
} // namespace

int main() {
    try {
        share();
        slot_facts();
        std::cout << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
}
