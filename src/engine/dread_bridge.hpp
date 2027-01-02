#pragma once

#include "dw4/engine/bridge_flags.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/lua4.hpp"

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace dw4::engine {

// A floor that is already running missed another group's switch presses.
// Apply only the newly opened paths, as in that floor's start.lua. Replaying
// the whole stage start would also reset fights, rewards and moving platforms.
inline void restore_dread_bridge(Engine& engine, std::uint32_t newly_active) {
    if (!newly_active || !engine.lua_) return;
    const auto fresh = [&](int id) {
        const auto it = std::find(kBridgeFlags.begin(), kBridgeFlags.end(), id);
        return it != kBridgeFlags.end() && (newly_active & (1u << (it - kBridgeFlags.begin()))) != 0;
    };
    const Messenger::PortOnly port_only(engine.messenger());
    const auto model = [&](std::string_view name, int index, const char* command = "SQ_SILENTON") {
        Packet packet;
        engine.messenger().send(engine, "MODELCTRL", name, index, command, packet);
    };
    const auto open = [&](std::string_view name) {
        Packet packet;
        engine.messenger().send(engine, "HITLANDMODEL", name, 0, "OFFHIT", packet);
    };
    const auto door = [&](int index) {
        constexpr const char* walls[] = {"doorwall01", "doorwall02", "doorwall03", "doorwall04", "doorwall05",
                                         "doorwall06", "doorwall07", "doorwall08", "doorwall09", "doorwall10"};
        model("g_dtdoor", index);
        open(walls[index]);
    };
    // Unlike a fresh load, the barrier and its posts already have power.
    // Use the hit scripts' model indices, without their local animation delay.
    const auto barrier = [&](const char* wall, int field, int first_post) {
        model("g_dbarrierw2", field, "SQ_POWEROF");
        model("g_dbarrierw3", field, "SQ_POWEROF");
        model("g_dbarrierp", first_post, "SQ_POWEROF");
        model("g_dbarrierp", first_post + 1, "SQ_POWEROF");
        open(wall);
    };
    const auto power = [&](const char* gate, const char* global) {
        model(gate, 0, "SQ_POWERON");
        engine.lua_->set_global(global, Lua4Value::number(1));
    };
    const auto& stage = engine.stage_name();
    if (stage == "dng310f1") {
        constexpr int doors[] = {100, 100, 129, 102, 103, 104, 104, 106, 106, 130};
        for (int i = 0; i < 10; ++i)
            if (fresh(doors[i])) door(i);
        if (fresh(129)) model("g_dbutton1", 0);
        if (fresh(130)) model("g_dbutton1", 1);
    } else if (stage == "dng310f2") {
        constexpr int doors[] = {147, 146, 133, 134, 134, 136};
        for (int i = 0; i < 6; ++i)
            if (fresh(doors[i])) door(i);
        if (fresh(133)) power("g_security", "g_security");
        for (int i = 0; i < 4; ++i)
            if (fresh(144 + i)) model("g_dbutton1", i);
        if (fresh(144)) {
            model("g_dbarrierw4", 1, "SQ_POWEROF");
            barrier("barrierwall03", 1, 4);
        }
        if (fresh(145)) {
            model("g_dbarrierw4", 0, "SQ_POWEROF");
            barrier("barrierwall02", 0, 2);
        }
        if (fresh(146)) {
            model("g_dbarrierw1", 1, "SQ_POWEROF");
            barrier("barrierwall06", 3, 10);
        }
        if (fresh(147)) {
            model("g_dbarrierw1", 0, "SQ_POWEROF");
            barrier("barrierwall05", 2, 8);
        }
    } else if (stage == "dng310f3") {
        constexpr int doors[] = {180, 181, 182, 183, 185, 152, 155, 155, 151};
        for (int i = 0; i < 9; ++i)
            if (fresh(doors[i])) door(i);
        for (int i = 0; i < 6; ++i)
            if (fresh(180 + i)) model("g_dbutton1", i);
        if (fresh(184)) barrier("barrierwall03", 2, 4);
        if (fresh(186)) {
            model("g_dwbutton1", 0);
            barrier("barrierwall02", 1, 2);
        }
        if (fresh(187)) {
            model("g_dwbutton1", 1);
            barrier("barrierwall01", 0, 0);
        }
        if ((fresh(158) || fresh(159)) && engine.flag_on(158) && engine.flag_on(159)) power("g_dbossgate", "g_bossgate");
    }
}

} // namespace dw4::engine
