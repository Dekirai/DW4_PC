#pragma once

// The DW4Online REST calls of the world session (docs/SEAMLESS.md 6.2, 10;
// round I1a, 19.19 and the round's contract): status, login, the world's
// entry, a relay ticket for a reconnect, leave, the world's counts and the
// online preferences. Request builders and answer parsers are separate from
// the transport, so they are tested without a server.
//
//   GET  /status                       -> client.currentProtocol, client.minimumProtocol, maintenance, relay.port
//   POST /auth/login                   {username, password, deviceName, clientVersion, protocol} -> token, account
//   POST /world/enter                  {box, character, protocol, dataHash, clientVersion} (character: protocol 62, its number)
//        -> relayTicket (or ticket), relay {host, port}, protocol, role, relayRole, box, prefs, settings
//   POST /world/ticket                 the same body and answer (a reconnect)
//   POST /world/integrity              {box, character, wid, signals} (optional, no answer used)
//   POST /world/leave                  -> 204
//   GET  /world                        -> players (playersOnline), instances, areas
//   GET  /me/online-prefs              -> defaultVisibility, invites, whereabouts, friendToasts, cameraMode, lightMode,
//                                         fastLoading (always true), randomizer {enabled, seed, drops, enemies, zones},
//                                         lastBox
//   PUT  /me/online-prefs              any subset of the same -> the stored object
#include "http.hpp"
#include "look.hpp"
#include "room_settings.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dw4::game::online::api {

struct Quest {
    std::string title;
    bool weekly = false;
    int progress = 0, goal = 0, bits = 0, xdata = 0;
    bool paid = false;
    std::string progress_text() const;
    std::string reward_text() const;
};
struct QuestBoard {
    std::string daily_reset, weekly_reset;
    std::vector<Quest> quests;
};
HttpRequest quests_request();
std::optional<QuestBoard> parse_quests(const HttpResponse& response);

struct ServerStatus {
    int current_protocol = 0, minimum_protocol = 0;
    std::string current_version, minimum_version; // client.currentVersion / minimumVersion ("" = none)
    bool maintenance = false;
    bool registration_open = true;                // "registration": "open"
    int relay_port = 52041;
    std::string motd;
};
struct Login {
    std::string token;
    std::string account; // the server's spelling of the account name
};
// The online preferences (19.17.1's online_prefs): the default visibility of
// a new instance (Q9: the last choice) and the host settings of 19.8.7
// (camera, light, randomizer; the difficulty is the box's,
// chosen at the Game Start).
struct OnlinePrefs {
    std::string default_visibility = "public"; // public | friends | private
    RoomSettings settings;                    // difficulty unused
    int last_box = 1;
};
// POST /world/enter (and /world/ticket).
struct WorldEntry {
    std::string ticket;
    std::string relay_host;  // empty: the server's host
    int relay_port = 0;      // 0: from GET /status
    int protocol = 0;
    std::string role = "player", relay_role = "member";
    int box = 0;                // the box the login plays now (0: the server did not say)
    std::int64_t character = 0; // and the number of its character (0: box 1 has none yet)
    OnlinePrefs prefs;
    engine::randomizer::Run run{};
};
// Whether the server opened what was asked for (`character` 0: no number was sent).
bool opened(const WorldEntry& entry, int box, std::int64_t character);
// GET /world (public): the home screen's line.
struct WorldCounts {
    int players = 0, instances = 0;
};
// "Public" / "Friends" / "Private" and back (0-2, the wire's Visibility).
int visibility_index(const std::string& name);
const char* visibility_key(int index);

HttpRequest status_request();
HttpRequest link_sample_request(int execution_ms, int ticks, int corrected);
HttpRequest login_request(const std::string& user, const std::string& password, const std::string& client_version, int protocol);
// `character`: the number GET /online-characters gave for the box (0: not sent, the living character of the box).
HttpRequest world_enter_request(int box, int protocol, std::uint64_t data_hash, const std::string& client_version, std::int64_t character = 0);
// `box` 0: not sent. A reconnect names what it played: the server refuses it when that is not in the box any more.
HttpRequest world_ticket_request(int protocol, std::uint64_t data_hash, const std::string& client_version, int box = 0, std::int64_t character = 0);
HttpRequest world_leave_request();
HttpRequest world_counts_request();

// Keep at most one observation and a saturated count per kind for this
// character and world. A different binding discards the old observations.
// The host supplies one monotonic deadline shared by successive logins.
class IntegrityReports {
public:
    using Clock = std::chrono::steady_clock;
    struct Source {
        int box = 0;
        std::int64_t character = 0;
        std::uint32_t wid = 0;
        bool operator==(const Source&) const = default;
    };
    void add(Source source, int kind, std::int64_t expected, std::int64_t observed);
    bool pending() const { return source_.character > 0; }
    // Consume on submission, even when the exchange later fails. Never retry.
    std::optional<HttpRequest> take(Source current, Clock::time_point now, Clock::time_point& next, bool busy = false);

private:
    struct Signal {
        std::int64_t expected = 0, observed = 0;
        int count = 0;
    };
    Source source_;
    std::array<Signal, 5> signals_{};
};

// The server filters presence according to each friend's privacy settings.
// Never fill a hidden location from other players or cached world data.
struct Friend {
    std::string name, status;
    bool online = false;
};
struct Friends {
    std::vector<Friend> players;
    std::vector<std::string> incoming, outgoing;
    int online = 0;
};
enum class FriendAction { send, accept, decline, cancel, remove };
HttpRequest friends_request();
HttpRequest mail_request();
// The latest eight incoming messages. A preview never marks a message as read.
std::optional<std::vector<std::string>> parse_mail(const HttpResponse& response);
std::optional<HttpRequest> friend_action_request(FriendAction action, const std::string& name);
std::optional<Friends> parse_friends(const HttpResponse& response);
std::string friend_action_message(FriendAction action, const HttpResponse& response);
HttpRequest online_prefs_request();
HttpRequest look_request();
std::optional<look::Editor> parse_look(const HttpResponse& response);
std::optional<HttpRequest> put_look_request(const look::Editor& edit);
HttpRequest put_online_prefs_request(const OnlinePrefs& prefs);

std::optional<ServerStatus> parse_status(const HttpResponse& response);
std::optional<Login> parse_login(const HttpResponse& response);
std::optional<WorldEntry> parse_world_entry(const HttpResponse& response);
std::optional<std::string> parse_ticket(const HttpResponse& response);
std::optional<WorldCounts> parse_world_counts(const HttpResponse& response);
// The friends whose presence says online (a friend who shows nothing has presence null).
std::optional<int> parse_friends_online(const HttpResponse& response);
// The lobby's welcome after Play (19.5.1): "Welcome back, Kim. 14 players online, 2 friends."; the
// players' part only with GET /world's count, the friends' only with one or more online.
std::string welcome_text(const std::string& name, std::optional<int> players, std::optional<int> friends_online);
std::optional<OnlinePrefs> parse_online_prefs(const HttpResponse& response);
// The server's problem text (RFC 7807 "detail" / "title" / "code"), or the
// transport error, for messages.
std::string problem_text(const HttpResponse& response);
// The server or the relay speaks another online protocol than this game.
std::string other_protocol_text(int protocol);
// POST /world/ticket for a reconnect: the text for the player when the answer is final (the login ended, the account may not enter,
// the game does not fit), so asking again is of no use; nothing while the next try may work (no answer, a limit, a server error).
std::optional<std::string> reconnect_refused(const HttpResponse& response);

} // namespace dw4::game::online::api
