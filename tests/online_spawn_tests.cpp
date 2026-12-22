// The staff command /spawn (op 18, release 0.3.0; docs/SEAMLESS.md): the
// engine's monster list equals data/online/spawn_monsters.txt, which the
// server's test reads too (index, model, name), and the ordinary families of
// the enemy shuffle; the op's numbers and the sets of arguments it allows.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/randomizer.hpp"

#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::engine;
const std::filesystem::path kSource = DW4_SOURCE_DIR;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

// ---------------------------------------------------------------------------
// The list
// ---------------------------------------------------------------------------
void monster_list() {
    std::ifstream file(kSource / "data/online/spawn_monsters.txt");
    check(bool(file), "data/online/spawn_monsters.txt is readable");
    std::size_t next = 0;
    std::set<std::string> names;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::istringstream in(line);
        std::size_t index = 0;
        std::string model, name;
        check(bool(in >> index >> model) && bool(std::getline(in >> std::ws, name)), "a line has index, model and name: " + line);
        check(index == next && index < kSpawnModels.size(), "the indices count up from 0: " + line);
        check(kSpawnModels[index] == model, "the engine's model of index " + std::to_string(index) + ": " + line);
        check(!name.empty() && name.back() != ' ' && names.insert(name).second, "a name of its own: " + line);
        ++next;
    }
    check(next == kSpawnModels.size(), "the file has every monster of the engine's list");
    std::set<std::string> list(kSpawnModels.begin(), kSpawnModels.end()), ordinary;
    for (const auto& family : randomizer::families())
        if (!family.boss) ordinary.insert(std::string(family.name));
    check(list.size() == kSpawnModels.size() && list == ordinary, "the list is the ordinary families of the enemy shuffle");
}

// ---------------------------------------------------------------------------
// The op's numbers
// ---------------------------------------------------------------------------
void op_numbers() {
    // (On the wire: the server has the same ones in StaffLive.cs.)
    check(int(StaffOpKind::spawn) == 18 && int(StaffResult::not_here) == 9, "op 18 spawn, result 9 not_here");
    check(staff_presence_op(18) && !staff_presence_op(17) && !staff_presence_op(19), "spawn is a presence op");
    check(int(StaffSpawnMode::spawn) == 0 && int(StaffSpawnMode::clear) == 1 && int(StaffSpawnMode::list) == 2, "spawn 0, clear 1, list 2");
    check(kSpawnMaxCount == 5 && kSpawnMaxAlive == 10 && kSpawnMarkMax == 361, "5 a command, 10 at once, the mark up to 361");
    check(kSpawnBossHere == 0x1000000 && kSpawnBossHere >= (1 << kSpawnModels.size()), "the boss bit is above the monsters' bits");

    auto valid = [](std::int32_t a, std::int32_t b, std::int32_t c, std::int32_t d = 0) {
        return spawn_op_valid({.id = 1, .slot = 0, .op = std::uint8_t(StaffOpKind::spawn), .a = a, .b = b, .c = c, .d = d});
    };
    constexpr auto low = std::numeric_limits<std::int32_t>::min(), high = std::numeric_limits<std::int32_t>::max();
    check(valid(0, 1, 0) && valid(20, 5, 0) && valid(-1, 0, 1) && valid(-1, 0, 2), "a spawn, a clear and a list");
    for (const std::int32_t a : {low, -1, 21, high}) check(!valid(a, 1, 0), "no monster " + std::to_string(a));
    for (const std::int32_t b : {low, -1, 0, 6, high}) check(!valid(0, b, 0), "no count " + std::to_string(b));
    for (const std::int32_t c : {1, 2})
        check(!valid(0, 0, c) && !valid(-2, 0, c) && !valid(-1, 1, c) && !valid(-1, -1, c), "clear and list take no monster and no count");
    for (const std::int32_t c : {low, -1, 3, high}) check(!valid(0, 1, c) && !valid(-1, 0, c), "no mode " + std::to_string(c));
    for (const std::int32_t d : {low, -1, 1, high}) check(!valid(0, 1, 0, d) && !valid(-1, 0, 1, d) && !valid(-1, 0, 2, d), "the fourth argument is 0");
    check(!spawn_op_valid({.id = 1, .slot = 0, .op = std::uint8_t(StaffOpKind::drop), .a = 0, .b = 1}), "another op is no spawn");
}
} // namespace

int main() {
    try {
        monster_list();
        op_numbers();
        std::cout << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
}
