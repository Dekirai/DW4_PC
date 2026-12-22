#pragma once

// Private to the lobby fast travel window (subwnd_travel.cpp) and its page
// "Players" (subwnd_travel_players.cpp).
#include "subwnd_windows.hpp"

#include "dw4/engine/lobby_travel.hpp"

#include <memory>
#include <string>
#include <vector>

namespace dw4::engine::subwnd {

// The window: heading "Fast Travel", one page per part and the page
// "Players" while the host gave a list (Engine::travel_players). It opens on
// the page of the part the player stands in; Up/Down choose, Left/Right
// change the page, A goes, B closes. The choice is left in
// Window::selection for travel::leave.
std::unique_ptr<Window> make_travel_window();

// One line of a page.
struct TravelLine {
    std::string text; // UTF-8
    bool enabled = true;
};

// The page "Players". The window draws, moves the cursor and closes; these
// say what stands there and what A does.
bool travel_players_page(const Engine& engine); // there is one
std::vector<TravelLine> travel_player_lines(const Engine& engine);
// A on a line: what the window does next.
struct TravelPick {
    enum class Do : std::uint8_t {
        refuse, // CURSOR_NG
        leave,  // close and travel::leave with `choice`
        wait,   // stay open: the server was asked, travel_players_message shows its answer
    };
    Do what = Do::refuse;
    int choice = -1;
};
TravelPick travel_players_pick(Engine& engine, int line);
// The message window's text on that page, empty for none.
std::string travel_players_message(const Engine& engine);
// After a pick that said `wait`: the server took the request. The window
// closes then, with nothing chosen (the server moves the player, and only
// out of a free lobby).
bool travel_players_accepted(const Engine& engine);

} // namespace dw4::engine::subwnd
