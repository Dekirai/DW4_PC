// The weapon window (0.3.2, src/game/hud_weapon_window.hpp) without game
// data: the order of the three cells over every filling of the sockets and
// every switch, the elements, the time it stands, what opens and closes it,
// and its shapes in the panel's space. The switch in a real stage is
// comfort_observe_tests'.
#include "comfort_rig.hpp"
#include "hud_weapon_window.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace comfort;
using namespace dw4::game;
using dw4::engine::PortEvent;

namespace {

bool near(double a, double c, double e = 1e-4) { return std::fabs(a - c) <= e; }

// What SubWindowManager::cycle_weapon does to the sockets: the usable ones
// change places, gaps and unusable ones stay, but an unusable hand moves.
bool cycle(std::array<int, 3>& sockets, const std::set<int>& usable, bool next) {
    if (sockets[0] < 0) return false;
    std::size_t previous = 0;
    for (std::size_t i = 1; i < 3; ++i) {
        const std::size_t other = next ? i : 3 - i;
        if (sockets[other] < 0 || !usable.contains(sockets[other])) continue;
        std::swap(sockets[previous], sockets[other]);
        previous = other;
    }
    return previous != 0;
}

std::array<int, 3> row_of(const std::array<int, 3>& sockets, const std::set<int>& usable) {
    std::array<bool, 3> can{};
    for (std::size_t i = 0; i < 3; ++i) can[i] = sockets[i] >= 0 && usable.contains(sockets[i]);
    const auto order = weapon_cell_order(sockets, can);
    std::array<int, 3> row{};
    for (std::size_t i = 0; i < 3; ++i) row[i] = sockets[std::size_t(order[i])];
    return row;
}

// Every filling of three sockets with devices of any index.
void order() {
    check(weapon_cell_order({7, 2, 5}, {true, true, true}) == std::array<int, 3>{1, 2, 0}, "three usable: from the smallest device index on, in their cyclic order");
    check(weapon_cell_order({7, 2, 5}, {true, true, false}) == std::array<int, 3>{1, 0, 2}, "an unusable one behind them");
    check(weapon_cell_order({-1, -1, 4}, {false, false, true}) == std::array<int, 3>{2, 0, 1}, "gaps at the end");
    const std::vector<std::array<int, 3>> fillings{{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}, {4, -1, 9},
                                                   {9, -1, 4}, {4, 9, -1}, {9, 4, -1}, {5, -1, -1}, {3, 30, 12}, {-1, 3, 5}, {-1, -1, -1}};
    for (const auto& start : fillings)
        for (int mask = 0; mask < 8; ++mask) {
            std::set<int> usable;
            for (std::size_t i = 0; i < 3; ++i)
                if (start[i] >= 0 && (mask >> i & 1)) usable.insert(start[i]);
            const std::string what = "sockets " + std::to_string(start[0]) + ", " + std::to_string(start[1]) + ", " + std::to_string(start[2]) + ", usable mask " + std::to_string(mask);
            const auto row = row_of(start, usable);
            auto sorted_row = row, sorted_start = start;
            std::sort(sorted_row.begin(), sorted_row.end());
            std::sort(sorted_start.begin(), sorted_start.end());
            check(sorted_row == sorted_start, what + ": every socket has one cell");
            const auto rank = [&](int device) { return device < 0 ? 2 : usable.contains(device) ? 0 : 1; };
            check(rank(row[0]) <= rank(row[1]) && rank(row[1]) <= rank(row[2]), what + ": usable, unusable, empty");
            for (const bool next : {true, false}) {
                auto sockets = start;
                for (int press = 0; press < 6; ++press) {
                    const int hand = sockets[0];
                    const auto before = row_of(sockets, usable);
                    if (!cycle(sockets, usable, next)) break;
                    const auto after = row_of(sockets, usable);
                    check(after == before, what + ": the row keeps still over a press");
                    if (!usable.contains(hand)) continue;
                    const auto place = [&](int device) { return int(std::find(before.begin(), before.end(), device) - before.begin()); };
                    const int count = int(usable.size());
                    check(place(sockets[0]) == (place(hand) + (next ? 1 : count - 1)) % count, what + (next ? ": right" : ": left") + std::string(" moves the mark one cell"));
                }
            }
        }
}

// The first medal with an element among the weapon's open pockets.
void elements() {
    using Medal = std::optional<int>;
    const std::vector<Medal> thunder_third{{}, {}, 2, {}, {}};
    check(!weapon_element(thunder_third, 1) && !weapon_element(thunder_third, 2), "one or two pockets open: the third medal does nothing");
    check(weapon_element(thunder_third, 3) == 2 && weapon_element(thunder_third, 5) == 2, "three and more: thunder");
    const std::vector<Medal> two{{}, 3, {}, 0, {}};
    check(weapon_element(two, 5) == 3 && weapon_element(two, 1) == std::nullopt, "the first one counts");
    check(!weapon_element(two, 0) && !weapon_element({}, 5), "no pocket, no element");
}

PortEvent press(int slot, bool changed, int value = 1) { return {PortEvent::Kind::weapon_switched, slot, value, changed ? 1 : 0, {}}; }

void time() {
    const auto couch = local_slots(false, false, 0);
    WeaponWindowHud hud;
    check(!hud.open() && !hud.open(0), "shut at the start");
    hud.observe(press(0, true), couch, 10);
    check(hud.open() && hud.open(0) && !hud.open(1) && !hud.refused(0), "an accepted press opens the own window alone");
    hud.observe(press(2, false), couch, 10);
    check(hud.open(2) && hud.refused(2) && !hud.refused(0), "a refused press opens it with the refusal");
    hud.observe({PortEvent::Kind::enemy_defeated, 1, 1, 0, {}}, couch, 10);
    check(!hud.open(1), "no other event opens one");
    hud.reset();
    check(!hud.open(), "a new stage: shut");

    // Another machine's player never.
    const auto online = local_slots(true, false, 1), lan = local_slots(false, true, 1);
    for (const auto& slots : {online, lan}) {
        hud.observe(press(0, true), slots, 10);
        check(!hud.open(), "online and on LAN not for the others' presses");
        hud.observe(press(1, true), slots, 10);
        check(hud.open(1), "but for the own one");
        hud.reset();
    }

    check(near(weapon_window_alpha(10, 10, 11.5), 0) && near(weapon_window_alpha(10 + kWeaponWindowFade / 2, 10, 11.5), 0.5) &&
              near(weapon_window_alpha(10.7, 10, 11.5), 1) && near(weapon_window_alpha(11.5 - kWeaponWindowFade / 4, 10, 11.5), 0.25) &&
              weapon_window_alpha(12, 10, 11.5) == 0,
          "it fades in and out");
    check(kWeaponRefusedSeconds < kWeaponWindowSeconds && kWeaponWindowSeconds <= 2, "a moment, a refusal shorter");

    // Without a player to show (an engine without a game) an open window goes.
    const dw4::engine::Engine engine{dw4::MountedResources{}};
    hud.observe(press(0, true), couch, 10);
    hud.update(engine, couch, 10.1);
    check(!hud.open(), "no player there: it closes at once");
    check(weapon_window_blocked(engine, 0) && weapon_window_blocked(engine, -1) && weapon_window_blocked(engine, 4), "blocked without a player");
}

std::array<WeaponCell, 3> three_weapons() {
    std::array<WeaponCell, 3> cells;
    const StatIcon types[] = {StatIcon::axe, StatIcon::gun, StatIcon::claw};
    for (std::size_t i = 0; i < 3; ++i) {
        cells[i].device = int(i) + 4;
        cells[i].usable = i != 2;
        cells[i].in_hand = i == 1;
        cells[i].type = types[i];
        cells[i].rank = int(i) + 1;
    }
    return cells;
}
// An item's box in the panel's space.
PanelBox box_of(const dw4::engine::DrawItem& item) {
    PanelBox box{1e9f, 1e9f, -1e9f, -1e9f};
    for (const auto& p : item.geometry->positions) {
        const float x = p.x * item.model(0, 0) + p.y * item.model(1, 0) + item.model(3, 0), y = p.x * item.model(0, 1) + p.y * item.model(1, 1) + item.model(3, 1);
        box = {std::min(box.left, x), std::min(box.bottom, y), std::max(box.right, x), std::max(box.top, y)};
    }
    return box;
}

void shapes() {
    const WeaponWindowLook look;
    dw4::engine::GeometryData digits;
    digits.positions = {{0, 0, 0}};
    dw4::engine::DrawItem anchor;
    anchor.geometry = &digits;
    anchor.layer = 7;
    const auto cells = three_weapons();
    check(look.bottom >= 38 && look.top <= 98, "over the ring, no higher than a quick panel (the zone of hud_zones.hpp)");
    PanelBox last{};
    for (int place = 0; place < 3; ++place) {
        const auto box = weapon_cell_box(look, place);
        check(box.left >= look.left && box.right <= look.right + 0.01f && box.bottom >= look.bottom && box.top <= look.top, "a cell inside the window");
        check(place == 0 || box.left >= last.right, "the cells stand side by side");
        last = box;
    }
    for (const bool refused : {false, true}) {
        std::vector<dw4::engine::DrawItem> items;
        weapon_window_shapes(anchor, cells, refused, 0.5f, look, items);
        const std::string what = refused ? "a refused press" : "the window";
        std::set<std::uint64_t> instances;
        int pictures = 0;
        for (const auto& item : items) {
            const auto box = box_of(item);
            check(box.left >= look.left - 0.01f && box.right <= look.right + 0.01f && box.bottom >= look.bottom - 0.01f && box.top <= look.top + 0.01f,
                  what + ": nothing beside its box");
            check(item.layer == anchor.layer, what + ": on the panel's layer");
            check(item.state.color.w <= 0.51f, what + ": faded as a whole");
            check(instances.insert(item.instance).second, what + ": every item a placement of its own");
            if (item.state.texture == &stat_art_binding()) ++pictures;
        }
        check(pictures == (refused ? 1 : 3), what + ": " + std::to_string(pictures) + " pictures");
    }
    // The mark is a shape, not the brightness alone: the weapon in hand adds items.
    auto nothing_in_hand = cells;
    for (auto& cell : nothing_in_hand) cell.in_hand = false;
    std::vector<dw4::engine::DrawItem> with, without;
    weapon_window_shapes(anchor, cells, false, 1, look, with);
    weapon_window_shapes(anchor, nothing_in_hand, false, 1, look, without);
    check(with.size() >= without.size() + 5, "the weapon in hand has a frame and a triangle");
    // Empty sockets keep their dark cell, without a picture.
    std::array<WeaponCell, 3> none;
    std::vector<dw4::engine::DrawItem> empty;
    weapon_window_shapes(anchor, none, false, 1, look, empty);
    check(empty.size() >= 4 && std::none_of(empty.begin(), empty.end(), [](const auto& item) { return item.state.texture == &stat_art_binding(); }),
          "empty sockets: the cells without pictures");
}

} // namespace

int main() {
    order();
    elements();
    time();
    shapes();
    return finish("comfort_weapons");
}
