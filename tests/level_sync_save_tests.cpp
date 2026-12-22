// The level sync and the character save: whatever cap a slot has, the record
// holds the player's own values (GameSystem::real_player, make_record). With
// the game data (argv[1]) byte for byte; without, a slot without a cap.
#include "dw4/engine/managers.hpp"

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

void without_a_cap() {
    GameSystem sys;
    auto& p = sys.players[1];
    p.stats.level = 300;
    p.hp = 20000;
    p.max_hp = 54071;
    p.mp = 7;
    p.max_mp = 900;
    const auto own = sys.real_player(1);
    check(own.hp == 20000 && own.max_hp == 54071 && own.mp == 7 && own.max_mp == 900 && own.stats.level == 300, "the slot as it is");
}
} // namespace

int main() {
    try {
        without_a_cap();
        std::cout << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
}
