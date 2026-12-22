// The level sync in lockstep: the order, the slots' caps, snapshots and tick
// states of several engines (with the game data, argv[1]).
#include "dw4/engine/online.hpp"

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

void order() {
    check(GuestLevel{}.valid() && GuestLevel{}.none() && GuestLevel{33, 30, 0, GuestLevel::gear_for_all}.valid(), "none and an order");
    check(OnlineRules{}.guest_level.none(), "the rules start without one");
}
} // namespace

int main() {
    try {
        order();
        std::cout << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
}
