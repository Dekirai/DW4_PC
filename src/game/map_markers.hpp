#pragma once

#include <cstdint>
#include <map>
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

// Host presentation only. The stage cache holds no pointers into the engine,
// so it can also survive a rewind or the replacement of the engine.
class MapMarkers {
public:
    // Replace out with this picture's markers in paint order (own player
    // last). No own player in the world means no map.
    void collect(const engine::Engine& engine, int own_slot, std::span<const online::RemoteSample> remote,
                 std::vector<MapMarker>& out);

private:
    void read_stage(const engine::Engine& engine);

    std::string stage_;
    std::uint64_t serial_{};
    std::map<std::string, MapKind, std::less<>> scripted_;
    std::vector<MapMarker> exits_;
};

} // namespace dw4::game
