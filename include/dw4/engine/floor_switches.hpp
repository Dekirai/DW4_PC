#pragma once

// The floor switches in front of a gate that the players hold down together:
// g_sbutton #0-#3 of stag0101, stag0104, stag0202, stag0204 and stag0304. The
// stage's script counts the players once (at the start, on a mat, or when the
// second of two waves of enemies is beaten) and gives power to that many
// switches; the others go on by themselves (SQ_ONLOOP, their Lua global
// g_sbutton00-03 set to 1). hit_g_sbutton.lua opens the gate when all four are
// on at the same time, off_g_sbutton.lua takes one back when nobody stands on
// it. Five dungeon floors have the same with g_dbutton2 (floor_switches.cpp).
//
// The original never counts again, because nobody can leave a running stage
// there. Online a member can, and on LAN a guest (docs/SEAMLESS.md 6.5):
// release_floor_switches (online_detail.hpp) then turns on the ones nobody is
// left for.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <bit>
#include <cstdint>
#include <optional>
#include <string_view>

namespace dw4::engine {

// A bit per switch; the three add up to all four.
struct FloorSwitches {
    std::uint8_t dark{};    // no power yet
    std::uint8_t waiting{}; // power: somebody has to stand on it
    std::uint8_t lit{};     // on by itself, or the gate is open
    int needed() const { return std::popcount(unsigned(waiting)); }
    bool operator==(const FloorSwitches&) const = default;
};

inline constexpr std::string_view kFloorSwitch = "g_sbutton";

enum class SwitchPower { none, dark, waiting, lit }; // none: no such switch here

// One switch of that kind. Its sequences name the part of SQ_WAIT that follows
// them: SQ_POWERON and SQ_SWOF "OFF", SQ_SWON "ON", SQ_ONLOOP "ONLOOP".
inline SwitchPower switch_power(ModelCtrlManager& models, std::string_view model, int index) {
    const auto* ram = models.find(model, index);
    if (!ram || !ram->generated) return SwitchPower::none;
    const auto part = ram->labels.find("SQ_WAIT");
    const std::string_view state = part == ram->labels.end() ? std::string_view() : std::string_view(part->second);
    return state == "OFF" || state == "ON" ? SwitchPower::waiting : state == "ONLOOP" ? SwitchPower::lit : SwitchPower::dark;
}

// The four of a gate; none in a stage without them (other stages have single
// switches of that name, whose script does not hold four together). It only
// reads.
inline std::optional<FloorSwitches> floor_switches(Engine& engine) {
    auto* models = engine.get<ModelCtrlManager>();
    if (!models) return std::nullopt;
    FloorSwitches out;
    for (int i = 0; i < 4; ++i) {
        const auto power = switch_power(*models, kFloorSwitch, i);
        if (power == SwitchPower::none) return std::nullopt;
        (power == SwitchPower::waiting ? out.waiting : power == SwitchPower::lit ? out.lit : out.dark) |= std::uint8_t(1u << i);
    }
    if (!engine.script_mentions("hit_g_sbutton.lua", "g_sbutton03")) return std::nullopt;
    return out;
}

} // namespace dw4::engine
