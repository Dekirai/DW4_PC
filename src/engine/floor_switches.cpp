// The floor switches that count the players, when a member leaves
// (floor_switches.hpp, docs/SEAMLESS.md 6.5).
#include "dw4/engine/floor_switches.hpp"

#include "dw4/lua4.hpp"
#include "online_detail.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <vector>

namespace dw4::engine::detail {
namespace {

// A switch, and what its script sets while it is on: a Lua global, or a flag.
struct Switch {
    int index;
    const char* global;
    int flag;
};

constexpr std::string_view kFloor = "g_dbutton2"; // held down
constexpr std::string_view kPress = "g_dbutton1"; // pressed once, on for good

// The switches that have to be on at the same time, in the order in which the
// scripts turn them on by themselves for fewer players.
constexpr Switch kGate[] = {{3, "g_sbutton03", 0}, {2, "g_sbutton02", 0}, {1, "g_sbutton01", 0}, {0, "g_sbutton00", 0}};
// Barbarian Cave (board quest), door doorwall04.
constexpr Switch kQuest1[] = {{1, nullptr, 108}, {2, nullptr, 109}, {0, nullptr, 107}};
// Cursed Dungeon (board quest), doorwall09 and doorwall11.
constexpr Switch kQuest8[] = {{0, "g_button01", 0}, {1, "g_button02", 0}, {2, "g_button03", 0}, {3, "g_button04", 0}};
constexpr Switch kDng204b1[] = {{1, nullptr, 123}, {0, nullptr, 122}}; // doorwall01
constexpr Switch kDng205b1[] = {{1, nullptr, 126}, {0, nullptr, 125}}; // doorwall08
// doorwall07. (A switch of these four that the floor's start made one to press
// is no g_dbutton2; its flag counts all the same.)
constexpr Switch kDng205b2[] = {{0, nullptr, 160}, {3, nullptr, 163}, {2, nullptr, 162}, {1, nullptr, 161}};

struct Group {
    std::string_view stage, model;
    std::span<const Switch> switches;
};
constexpr Group kFloors[] = {{"dngq1b1e", kFloor, kQuest1},
                             {"dngq8b1e", kFloor, kQuest8},
                             {"dng204b1", kFloor, kDng204b1},
                             {"dng205b1", kFloor, kDng205b1},
                             {"dng205b2", kFloor, kDng205b2}};

std::optional<Group> group_of(Engine& engine) {
    for (const auto& group : kFloors)
        if (group.stage == engine.stage_name()) return group;
    if (floor_switches(engine)) return Group{{}, kFloorSwitch, kGate};
    return std::nullopt;
}

} // namespace

void release_floor_switches(Engine& engine, Lua4Vm& lua, int players) {
    auto* models = engine.get<ModelCtrlManager>();
    if (!models || players < 1) return;
    const auto group = group_of(engine);
    if (!group) return;
    std::vector<Switch> waiting;
    for (const auto& one : group->switches)
        if (switch_power(*models, group->model, one.index) == SwitchPower::waiting) waiting.push_back(one);
    if (int(waiting.size()) <= players) return;
    const Messenger::PortOnly port_only(engine.messenger());
    const auto send = [&](std::string_view model, int index, const char* command, Packet packet = {}) {
        engine.messenger().send(engine, "MODELCTRL", model, index, command, packet);
    };
    const auto set = [&](const Switch& one, int value) {
        if (one.global) lua.set_global(one.global, Lua4Value::number(value));
        else engine.flags()[one.flag] = std::uint8_t(value);
    };
    const auto on = [&](const Switch& one) {
        if (!one.global) {
            const auto flag = engine.flags().find(one.flag);
            return flag != engine.flags().end() && flag->second != 0;
        }
        const auto value = lua.get_global(one.global);
        return value.type() == Lua4Type::Number && value.as_number() == 1;
    };
    // As the stage's script leaves them for that many players: the first ones
    // of the order are on, the others wait.
    const auto released = waiting.size() - std::size_t(players);
    for (std::size_t i = 0; i < released; ++i) {
        send(group->model, waiting[i].index, "SQ_ONLOOP");
        set(waiting[i], 1);
        engine.log("floor switch " + std::string(group->model) + " #" + std::to_string(waiting[i].index) + " goes on: nobody is left for it");
    }
    const auto& first = waiting.back();
    // dng205b2 for one player: hit_g_dbutton2.lua keeps the switches on behind
    // the open door only for two and more, so stepping off would shut the door
    // at the next visit, from the side without switches. The floor's start
    // makes switches to press for one player; so does this.
    if (players == 1 && group->stage == "dng205b2") {
        const auto* ram = models->find(group->model, first.index);
        if (!ram || !ram->node) return;
        Packet place;
        const auto& m = ram->node->matrix;
        place.vectors = {Vec3f{m(3, 0), m(3, 1), m(3, 2)}, Vec3f{}};
        set(first, 0);
        send(group->model, first.index, "REMOVE");
        send(kPress, first.index, "GENERATE", place);
        send(kPress, first.index, "SQ_POWERON");
        return;
    }
    // The scripts look at all of them only when one goes on. If everybody who
    // is left stands on one already, that moment is over: one goes off, and on
    // again by itself for whoever stands there (if it was the leaver, it stays
    // off).
    if (std::all_of(group->switches.begin(), group->switches.end(), on)) send(group->model, first.index, "SQ_SWOF");
}

} // namespace dw4::engine::detail
