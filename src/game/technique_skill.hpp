#pragma once

// The MP Techniques page and the second screen show the same progress.
// The rank used in a fight can be capped when visiting a lower level host.
#include <algorithm>
#include <string>

namespace dw4::game {

struct TechniqueSkill {
    int current{}, limit{}, normal{}, critical{}, effective{};
};

// The roll is out of 100000. Keep even a one-in-100000 hit visible.
inline std::string technique_percent(int chance) {
    chance = std::clamp(chance, 0, 100000);
    std::string value = std::to_string(chance / 1000);
    if (chance % 1000) {
        value += "." + std::to_string(1000 + chance % 1000).substr(1);
        while (value.back() == '0') value.pop_back();
    }
    return value + "%";
}

} // namespace dw4::game
