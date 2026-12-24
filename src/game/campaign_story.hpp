#pragma once

// The story as the campaign driver plays it: what a player does in which
// order, the ways between the stages and the parts of the maze floors, each
// with what the game asks for. The lists themselves and the language of their
// conditions stand in campaign.cpp. Besides the driver only calculations over
// the lists use them (tests/randomizer_solver_tests.cpp).
#include <span>

namespace dw4::game::campaign_story {

struct Objective {
    const char* name;
    const char* done;
    const char* stage;
    const char* action;
    // >= 0: the objective's stage counts only when entered at that player
    // point (a part of the stage reached only from that side; the exits
    // leading there name their point, Exit::entry).
    int entry = -1;
    // On a maze floor (maze_regions): the stage counts when the region
    // entered reaches this region over the open links.
    const char* region = nullptr;
    // Gimmicks the objective needs ('|'-separated model name prefixes): the
    // ExploreBot goes for each one not used yet first and opens the way to
    // one it cannot reach (ExploreBot::set_wanted; without the test cheats).
    const char* wanted = nullptr;
};

struct Exit {
    const char* stage;
    const char* mat;
    const char* target;
    const char* when;
    int entry = -1;
};

struct MazeRegion {
    const char* stage;
    const char* name;
    const char* points; // '|'-separated player points arriving here
    const char* mats;   // '|'-separated exit mats in it
};

struct MazeLink {
    const char* stage;
    const char* a;
    const char* b;
    const char* when;
    bool oneway = false; // only from a to b (a ledge walked off)
};

std::span<const Objective> objectives(); // in the story's order
std::span<const Exit> exits();           // of the original game, no entrance moved
std::span<const MazeRegion> maze_regions();
std::span<const MazeLink> maze_links();

} // namespace dw4::game::campaign_story
