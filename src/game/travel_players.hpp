#pragma once

// The host's half of the travel window's page "Players" (online only,
// dw4/engine/lobby_travel.hpp): whom the page lists, and the way to a party
// member in another part of the lobby, which is the chat command /goto: the
// server checks and moves, no second way into it. Members of this part are
// placed beside their figure by the engine alone.
#include "dw4/engine/lobby_travel.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::engine {
class Engine;
}

namespace dw4::game {
namespace online {
class Session;
struct RemoteSample;
}

// Whom the page may list: a figure of this part ...
struct TravelFigure {
    std::uint32_t member{};
    std::string name;
    std::uint8_t relation{}; // MEMBER_INFO: 1 friend, 2 party
    engine::travel::Spot at{};
    double age = 0;          // seconds since its sample
    bool busy = false;       // in a window
};
// ... or a party row.
struct TravelMate {
    std::uint32_t member{};
    std::string name, stage;
    bool in_lobby = false; // the row's instance is a lobby
};
inline constexpr double kFigureFresh = 1.5; // the relay's own rule for "stands there"
// The page's rows: party members first, then friends, by name; nobody twice.
std::vector<engine::travel::PlayerRow> travel_rows(std::span<const TravelFigure> figures, std::span<const TravelMate> party, std::string_view stage,
                                                   std::uint32_t own);

class TravelPlayers {
public:
    // Once a pass, after the session's samples (`session` null offline and on
    // LAN: no page). Hands the engine the list, sends what the page asked
    // for and takes the server's sentence out of the chat's system lines.
    void update(engine::Engine& engine, online::Session* session, const std::vector<online::RemoteSample>& figures, double now);

private:
    engine::travel::PlayersLink link_;
};

} // namespace dw4::game
