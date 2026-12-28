#pragma once

#include "rollback_counts.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace dw4::engine {
class Engine;
}

namespace dw4::game {
namespace online {
struct RemoteSample;
}

enum class MapKind { Own, Team, Remote, Enemy, Boss, Npc, Save, Item, Box, Interactive, Exit, Spawner };

struct MapMarker {
    MapKind kind;
    float x, z, yaw{}; // world coordinates, facing (sin(yaw), cos(yaw)) in XZ
    int slot = -1;
};

// A place in the stage, world coordinates.
struct MapPlace {
    float x, z;
};

// A part of the game's own HUD in the 640 x 480 coordinates of its 4:3
// picture, origin at the upper left.
struct HudPart {
    float left, top, right, bottom;
};

// Whether a talk or a scene has this machine's picture: a demo camera runs,
// or the scripts took one of the two HUD layers out of it. WN01 holds the
// player panels and the original floor map, WN00 the item panels. Another
// member's own talk (docs/SEAMLESS.md 5.3) hides nothing here.
bool map_scene(engine::Engine& engine);

// The boss HP bar while it shows.
std::optional<HudPart> boss_bar(const engine::Engine& engine);

// Host presentation only. The stage cache holds no pointers into the engine,
// so it can also survive a rewind or the replacement of the engine.
class MapMarkers {
public:
    // Replace out with this picture's markers in paint order (own player
    // last) and return the place the map follows: the own player, or while
    // that one is defeated the partner whose camera this picture shows. No
    // place means no map: no own player here, or nobody left standing.
    std::optional<MapPlace> collect(const engine::Engine& engine, int own_slot, std::span<const online::RemoteSample> remote,
                                    std::vector<MapMarker>& out);

private:
    void read_stage(const engine::Engine& engine);

    std::string stage_;
    SerialMark mark_; // the stage load read (a load a restore undid is read again)
    std::map<std::string, MapKind, std::less<>> scripted_;
    std::vector<MapMarker> exits_;
};

} // namespace dw4::game
