#pragma once

// Lobby fast travel (port, 0.3.2): D-pad Down in one of the lobby's three
// parts opens a window with their places; A brings the player there.
//
// Unlike the rest of 0.3.2 this is simulation, driven by the pad and one
// permission per step (Engine::step's `travel`), so a save state replays it.
// It never runs where a step is shared: the host gives the permission only
// in the lobby, never on LAN (the others compute the same steps), an
// online lobby is each member's own private simulation, and press() asks for
// the three parts itself. No new state: the page and the line live in the
// open window (never in a tick state or a snapshot), an arrival in another
// part is the arrival point kFirstPoint + id in the number the game has.
//
// An arrival point from here on is a dead end for a program without this
// table: its scripts get an unknown number, the player stays hidden. It must
// never reach another program (LAN closed, the relay answers a lobby change
// with an instance of the member's own, state files with one are version 3).
#include "dw4/engine/math.hpp"
#include "dw4/pad.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::engine {

class Engine;

namespace travel {

// The choices of the design, one line each.
inline constexpr std::uint32_t kButton = pad_button::down;
inline constexpr bool kEverybodyTravels = true; // couch co-op: the opener takes every joined player along

// The SUBWND program (the original has 0..10) and its GENERATE name.
inline constexpr int kProgram = 11;
inline constexpr const char* kProgramName = "TRAVEL";

// The parts with places. (Never a target and never a place to leave from:
// the Commander Room stagml02, whose way out runs the Terminal Area's story
// script; stagml14; the menu stages.)
enum class Part : std::uint8_t { terminal, central, shops, count };
inline constexpr std::size_t kParts = std::size_t(Part::count);
const char* part_stage(Part part);   // "stagML11", as NEXTSTAGE takes it
const char* part_title(Part part);   // "Terminal Area", the game's own sign
// The part of a stage name (any case), none for every other stage.
std::optional<Part> part_of(std::string_view stage);

// An arrival point of ours: kFirstPoint + a place's id, at most 199 (u8 on
// the wire and in the relay).
inline constexpr int kFirstPoint = 100, kMaxPlaces = 100;
inline constexpr bool is_point(int point) { return point >= kFirstPoint && point < kFirstPoint + kMaxPlaces; }

struct Spot {
    Vec3f position{};
    float yaw{}; // degrees, 0 = +Z, 90 = +X
};
struct Place {
    int id{};                  // 0..99, never reused (it stands in state files)
    Part part{};
    const char* name{};        // the words of the game's own signs, English (the window translates them like the disc's texts)
    std::array<Spot, 4> spots; // 10 from the keeper and facing him (or facing the gate), then behind and beside (couch co-op); all four proven by ctest lobby_travel_places
    // Whether the story has opened it; another part's place is decided by
    // flags alone, one of the stage in play also by its living model.
    bool (*open)(const Engine& engine){};
};
std::span<const Place> places();
const Place* place_of(int point); // by arrival point, null for none
// The feature is in this build: without a table the menus, the hint and the
// button leave it out (release 0.3.2 can go out without it).
inline bool offered() { return !places().empty(); }
// The places to offer of a part, in the table's order: locked ones are left
// out (no spoiler).
std::vector<const Place*> open_places(const Engine& engine, Part part);

// PLAYERPOINT: a player's placement at an arrival point of ours, none when
// the number or the stage is not one of ours (the disc's list then answers
// as always).
std::optional<Mat4> point_matrix(std::string_view stage, int point, int player);
// What the stage's scripts get for the number (GETGENERATEPOS): the part's
// natural entry (1 in the Terminal Area, 0 in the others: the player stands
// there, no warp), every other number unchanged. An unknown one would leave
// the player hidden and without control.
int script_point(std::string_view stage, int point);

// The pad (model_ctrl.cpp, beside the weapon change): slot pressed kButton
// alone while standing or walking with its own control. With permission it
// opens the travel window. Otherwise a private online lobby can still open
// Digivolve directly. CURSOR_NG where the place forbids it
// (the Commander Room, the console corridor). True when it took the press.
bool press(Engine& engine, int slot);

// What press() would do now, for a menu's row (reads only, sends nothing):
// the window opens; somebody is busy (a window, a quick panel, a scene, a
// jump, an attack); the consoles' corridor, which nobody leaves this way.
enum class Answer : std::uint8_t { opens, busy, closed };
Answer would_open(Engine& engine, int slot);

// The window's answer (SubWindowManager::update, after it closed and the
// world runs again): `choice` is an arrival point of ours, kFigure + the
// row of the Players page, or anything else for nothing.
inline constexpr int kFigure = 1000;
void leave(Engine& engine, int slot, int choice);

// The page "Players" (online only): the host's list, never the simulation's.
// It is safe only because an online lobby is private and is not replayed;
// the host never sets it offline or on LAN, and the page then is not there.
struct PlayerRow {
    std::uint32_t member{};
    std::string name;       // UTF-8
    bool reachable = false; // grey "Not reachable now" otherwise
    bool same_part = false; // a figure of this stage: placed beside it
    Spot at{};              // same_part: where the figure stands
};
struct PlayersLink {
    std::vector<PlayerRow> rows;         // the host, every pass
    std::optional<std::uint32_t> asked;  // the page: a member of another part (the host sends the /goto command and clears it)
    bool waiting = false;                // the host: asked, no answer yet
    std::string answer;                  // the host: the server's own sentence, shown in the window; empty for none
    std::string missed;                  // the engine: a figure that could not be reached any more once the window was closed (the host says so and clears it)
};

} // namespace travel
} // namespace dw4::engine
