#pragma once

#include "map_markers.hpp"

namespace dw4::game {

// Host preferences. Never part of a character, a network frame or a replay.
struct MapOptions {
    bool enabled = true;
    bool fit = false;
    int size = 100, zoom = 100, opacity = 85;
    bool team = true, online = true, enemies = true, bosses = true;
    bool npcs = true, saves = true, items = true, boxes = true;
    bool objects = true, exits = true, spawners = false;
};

struct MapLayer {
    MapKind kind;
    const char* key;
    const char* label;
    bool MapOptions::*visible;
};

inline constexpr MapLayer kMapLayers[] = {
    {MapKind::Team, "team", "Party members", &MapOptions::team},
    {MapKind::Remote, "online", "Other online players", &MapOptions::online},
    {MapKind::Enemy, "enemies", "Enemies", &MapOptions::enemies},
    {MapKind::Boss, "bosses", "Bosses", &MapOptions::bosses},
    {MapKind::Npc, "npcs", "NPCs", &MapOptions::npcs},
    {MapKind::Save, "saves", "Save points", &MapOptions::saves},
    {MapKind::Item, "items", "Items", &MapOptions::items},
    {MapKind::Box, "boxes", "Boxes", &MapOptions::boxes},
    {MapKind::Interactive, "objects", "Interactive objects", &MapOptions::objects},
    {MapKind::Exit, "exits", "Exits", &MapOptions::exits},
    {MapKind::Spawner, "spawners", "Enemy spawners", &MapOptions::spawners},
};

struct MapScale {
    const char* key;
    const char* label;
    int MapOptions::*value;
    int low, high;
};

inline constexpr MapScale kMapScales[] = {
    {"size", "Map size", &MapOptions::size, 60, 160},
    {"zoom", "Zoom", &MapOptions::zoom, 50, 250},
    {"opacity", "Opacity", &MapOptions::opacity, 25, 100},
};

} // namespace dw4::game
