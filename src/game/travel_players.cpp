#include "travel_players.hpp"

#include "dw4/engine/engine.hpp"

// Lane "players": the interface stands (0.3.1's first commit); the engine
// gets no list, so the window has no page "Players".

namespace dw4::game {

std::vector<engine::travel::PlayerRow> travel_rows(std::span<const TravelFigure>, std::span<const TravelMate>, std::string_view, std::uint32_t) {
    return {};
}

void TravelPlayers::update(engine::Engine& engine, online::Session*, const std::vector<online::RemoteSample>&, double) {
    link_ = {};
    engine.set_travel_players(nullptr);
}

} // namespace dw4::game
