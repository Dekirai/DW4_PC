#include "subwnd_travel.hpp"

#include "dw4/engine/engine.hpp"

// Lane "players": the page's lines and what A does there; empty yet.

namespace dw4::engine::subwnd {

bool travel_players_page(const Engine& engine) { return engine.travel_players() != nullptr; }
std::vector<TravelLine> travel_player_lines(const Engine&) { return {}; }
TravelPick travel_players_pick(Engine&, int) { return {}; }
std::string travel_players_message(const Engine&) { return {}; }

} // namespace dw4::engine::subwnd
