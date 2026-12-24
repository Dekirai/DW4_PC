#pragma once

// The host's half of the travel window's page "Players" (online only,
// dw4/engine/lobby_travel.hpp): whom the page lists, and the way to a party
// member in another part of the lobby, which is the chat command /goto: the
// server checks and moves, no second way into it. Members of this part are
// placed beside their figure by the engine alone.
//
// The way of a /goto: the page names the member (PlayersLink::asked), the
// command goes out once, and the window stays open until the relay spoke.
//  - It took the request (its FOLLOW STATUS: Session::follow_request): no
//    text, no waiting. The window must close now: the relay's departure needs
//    the lobby free (Session::hub_free) and is asked for again every second.
//  - It refused: its own sentence stands in the window, which stays open.
#include "dw4/engine/lobby_travel.hpp"
#include "online/chat.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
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
    bool closed = false;     // stands where the own story lets nobody walk (closed_spot)
};
// ... or a party row.
struct TravelMate {
    std::uint32_t member{};
    std::string name, stage;
    bool in_lobby = false; // the row's instance is a lobby (and the member is connected)
};
inline constexpr double kFigureFresh = 1.5; // the relay's own rule for "stands there"
// The page's rows: party members first, then friends, by name; nobody twice.
// Strangers' figures are left out. A party member who cannot be reached (out
// in a field, in the Commander Room, in this part but not shown) stays as a
// grey row, so nobody of the party is missing without a word.
std::vector<engine::travel::PlayerRow> travel_rows(std::span<const TravelFigure> figures, std::span<const TravelMate> party, std::string_view stage,
                                                   std::uint32_t own);

// The window's lines. More rows lose their last ones, grey ones first.
inline constexpr std::size_t kTravelRows = 12;
void trim_travel_rows(std::vector<engine::travel::PlayerRow>& rows);
// While a window is open nobody changes the line under the cursor, and the
// choice (kFigure + the row) means the same member until the window is gone:
// `shown` keep their places with what `now` says of them, those that are gone
// turn grey, new ones follow at the end.
std::vector<engine::travel::PlayerRow> keep_travel_rows(std::span<const engine::travel::PlayerRow> shown, std::vector<engine::travel::PlayerRow> now);

// Where the own story may still bar the way on foot, so nobody is placed there
// either: the console corridor of the Central Area (never a target), and the
// Shop Area's junk part until flag 321 opened its barrier (`junk_open`).
bool closed_spot(engine::travel::Part part, const engine::Vec3f& at, bool junk_open);

// A /goto on its way.
struct TravelQuestion {
    std::uint32_t member{};
    std::uint64_t seq{}; // the chat log's last line before it
    double asked_at{};
};
// The session tells "Not sent." after 5 s without an answer; a second more,
// then the page says it itself.
inline constexpr double kTravelAnswerSeconds = 6.0;
// Whether a line of the chat log can be the relay's or the session's word on
// the question: a system line, no toast, not the news of somebody else.
bool travel_answer_line(const online::chat::Line& line);
// What became of it, once a pass: `following` is the member of the relay's
// running request. After a refusal it listens on until its time is over: a
// line that only happened to come first gives way to the real answer.
void follow_travel_question(engine::travel::PlayersLink& link, std::optional<TravelQuestion>& question, const online::chat::Log& log,
                            std::optional<std::uint32_t> following, double now);

// The line for a trip to a figure that failed once the window was closed (the
// member left, opened a window, or no ground beside it is free); empty for
// none. Takes it out of the link.
std::string take_missed_line(engine::travel::PlayersLink& link);

class TravelPlayers {
public:
    // Once a pass, after the session's samples (`session` null offline and on
    // LAN: no page). Hands the engine the list, sends what the page asked
    // for and takes the server's sentence out of the chat's system lines.
    // Returns the notice to show now (take_missed_line), empty for none.
    std::string update(engine::Engine& engine, online::Session* session, const std::vector<online::RemoteSample>& figures, double now);

private:
    engine::travel::PlayersLink link_;
    std::optional<TravelQuestion> question_;
};

} // namespace dw4::game
