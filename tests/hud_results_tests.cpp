// The panel with the results after a boss (src/game/hud_results.hpp).
#include "hud_results.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::game;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

} // namespace

int main() {
    try {
        HudResults panel;
        check(!panel.open(), "no result, no panel");
        const HudFrame frame{{0, 0, 1280, 720}, {160, 0, 1120, 720}};
        check(!panel.box(frame) && !panel.tap(640, 60, frame), "and no room taken");
        panel.new_stage();
        panel.reset();
        check(!panel.open(), "still none");
        std::cout << "hud_results: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "hud_results: " << error.what() << '\n';
        return 1;
    }
}
