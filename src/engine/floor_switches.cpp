// The floor switches that count the players, when a member leaves
// (floor_switches.hpp, docs/SEAMLESS.md 6.5).
#include "dw4/engine/floor_switches.hpp"

#include "dw4/lua4.hpp"
#include "online_detail.hpp"

#include <algorithm>
#include <array>
#include <string>

namespace dw4::engine::detail {

void release_floor_switches(Engine& engine, Lua4Vm& lua, int players) {
    const auto now = floor_switches(engine);
    if (!now || players < 1 || now->needed() <= players) return;
    static constexpr std::array<const char*, 4> kOn{"g_sbutton00", "g_sbutton01", "g_sbutton02", "g_sbutton03"};
    const Messenger::PortOnly port_only(engine.messenger());
    const auto send = [&](int index, const char* sequence) {
        Packet none;
        engine.messenger().send(engine, "MODELCTRL", kFloorSwitch, index, sequence, none);
    };
    // As the stage's script leaves them for that many players: the first
    // ones wait, the others are on.
    int waiting = now->needed();
    int first = 0;
    for (int i = 3; i >= 0; --i) {
        if (!(now->waiting >> i & 1)) continue;
        if (waiting > players) {
            send(i, "SQ_ONLOOP");
            lua.set_global(kOn[std::size_t(i)], Lua4Value::number(1));
            --waiting;
        } else {
            first = i;
        }
    }
    // hit_g_sbutton.lua looks at the four only when one goes on. If everybody
    // who is left stands on one already, that moment is over: the first one
    // goes off, and on again by itself for whoever stands there (if it was
    // the leaver, it stays off).
    const bool all = std::all_of(kOn.begin(), kOn.end(), [&](const char* name) {
        const auto value = lua.get_global(name);
        return value.type() == Lua4Type::Number && value.as_number() == 1;
    });
    if (all) send(first, "SQ_SWOF");
}

} // namespace dw4::engine::detail
