// The lobby fast travel (0.3.1, dw4/engine/lobby_travel.hpp). Without game
// data: the numbers that stand in state files and on the wire. With it
// (argument 1 or DW4_TEST_DATA): T1, every place in every story state (lane
// "tests").

#include "dw4/engine/lobby_travel.hpp"

#include <cmath>
#include <iostream>
#include <set>
#include <string>

using namespace dw4::engine;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

void numbers() {
    check(travel::kFirstPoint + travel::kMaxPlaces - 1 <= 255, "an arrival point fits the u8 it has on the wire");
    check(!travel::is_point(0) && !travel::is_point(99) && travel::is_point(100) && travel::is_point(199) && !travel::is_point(200),
          "the travel's own points");
    std::set<int> ids;
    for (const auto& place : travel::places()) {
        check(place.id >= 0 && place.id < travel::kMaxPlaces && ids.insert(place.id).second, std::string(place.name) + ": an id of its own, 0..99");
        check(travel::place_of(travel::kFirstPoint + place.id) == &place, std::string(place.name) + ": found by its point");
        check(place.part < travel::Part::count && place.open, std::string(place.name) + ": a part and a story rule");
        for (const auto& spot : place.spots)
            check(std::isfinite(spot.position.x) && std::isfinite(spot.position.y) && std::isfinite(spot.position.z) && std::fabs(spot.yaw) <= 180,
                  std::string(place.name) + ": four spots");
        for (int player = 0; player < 4; ++player)
            check(travel::point_matrix(travel::part_stage(place.part), travel::kFirstPoint + place.id, player).has_value(),
                  std::string(place.name) + ": a placement for every player");
    }
    check(!travel::place_of(0) && !travel::place_of(200), "no place outside the numbers");
}

void parts() {
    check(travel::part_of("stagml11") == travel::Part::terminal && travel::part_of("stagML12") == travel::Part::central &&
              travel::part_of("STAGML13") == travel::Part::shops,
          "the three parts in any case");
    for (const char* stage : {"stagml02", "stagml14", "stagis11", "stag0101", "stagml1", "stagml111", ""})
        check(!travel::part_of(stage), std::string("no part: ") + stage);
    // The scripts get the entry whose player stands there with control.
    check(travel::script_point("stagml11", 105) == 1 && travel::script_point("stagml12", 105) == 0 && travel::script_point("stagml13", 199) == 0,
          "the natural entry for the scripts");
    check(travel::script_point("stagml12", 4) == 4 && travel::script_point("stag0101", 105) == 105, "every other number and stage unchanged");
    check(!travel::point_matrix("stag0101", 105, 0) && !travel::point_matrix("stagml12", 4, 0), "the disc's own points stay the disc's");
}

} // namespace

int main() {
    numbers();
    parts();
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "lobby_travel: all passed\n";
    return 0;
}
