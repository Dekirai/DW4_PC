#pragma once

// The LAN page of both F1 menus (docs/PLAYER_GUIDE.md "LAN and direct play",
// docs/CONSOLE_MENU.md "The LAN page"): host or join a direct session
// (netplay.hpp) from the menu, as --host / --join do from the command line.
// One model, two presentations: the PC's F1 Online tab (game_main.cpp) and
// the console menu's Online > LAN game page (console_pages.cpp) show the same
// form, texts, locks and question; game_main carries out the requests
// (NetSession::host / join / close, end_session) once per pass and tells the
// page what happened. No ImGui, no SDL, no sockets here: lan_page_tests.cpp.
#include "f1_actions.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game::lan {

inline constexpr int kDefaultPort = 52040; // --host / --join's default (game_main Options::net_port)
inline constexpr int kDefaultDelay = 3;    // --net-delay's default (input delay in steps)
inline constexpr int kMinPort = 1024, kMaxPort = 65535;
inline constexpr int kMinPlayers = 2, kMaxPlayers = 4;

// A host to join: "192.168.1.20", "192.168.1.20:52041" (IPv4 numbers only:
// a host name's lookup could stop the game for seconds; no leading zeros).
struct Target {
    std::string host;
    int port = kDefaultPort;
};
// The typed address (spaces around it ignored; without a port the default
// one); nullopt and the page's text in `error` when it is none.
std::optional<Target> parse_target(std::string_view text, std::string& error);
// A port as typed (kMinPort .. kMaxPort).
std::optional<int> parse_port(std::string_view text, std::string& error);

enum class Phase : std::uint8_t { idle, hosting, joining, playing };

// What the game loop knows this pass (game_main fills it from NetSession,
// the online session and the engine).
struct Facts {
    Phase phase = Phase::idle;
    bool host = false;                      // this machine hosts (hosting, or playing as player 1)
    std::string status;                     // NetSession::lobby's line ("Waiting for players: 1 of 2", "Connecting to ...")
    int slot = 0, players = 0, delay = 0;   // a running session: the own slot (0-based), the players, the input delay
    std::optional<std::uint64_t> desync;    // the step of a desync
    bool online = false;                    // a world session runs, or the online screens start one
    bool overflow = false;                  // a Data Overflow run
    bool game_running = false;              // an offline game past the title: the session's start ends it
    std::string refusal;                    // this machine cannot play LAN (online::lan_refusal: the math self-test)
};

struct Request {
    enum class Kind : std::uint8_t { host, join, cancel, leave } kind = Kind::host;
    int port = kDefaultPort;  // host
    int players = kMinPlayers; // host
    Target target;            // join
    std::string address;      // join: as typed (settings.ini [lan] address remembers it)
};

class LanPage {
public:
    // The form (settings.ini [lan] port and address fill it at the start).
    int port = kDefaultPort;
    int players = kMinPlayers;
    std::string address;
    // The addresses to tell the others while hosting (local_addresses() at
    // the host's start; a test run's loopback host: 127.0.0.1).
    std::vector<std::string> addresses;

    // Why Host and Join do nothing now ("" when they work).
    std::string lock(const Facts& facts) const;
    // Host and Join ask first while an offline game runs (its end).
    bool asks(const Facts& facts) const { return facts.game_running; }
    // Host / Join (after the question's yes): a request for the loop, or the
    // reason on the page (a lock, a malformed address).
    void host(const Facts& facts);
    void join(const Facts& facts);
    void cancel(); // the wait's Cancel (hosting or joining)
    void leave();  // Leave the session (after its question)
    std::optional<Request> take_request();

    // The loop's answers: a host or a join (`join`) that failed, also in its
    // wait. The page shows why under that button until the next Host or Join.
    void failed(const std::string& error, bool join) {
        error_ = error;
        error_on_join_ = join;
    }
    void clear_error() { error_.clear(); }
    const std::string& error() const { return error_; }
    bool error_on_join() const { return error_on_join_; }

    // The page's lines under its title: what a LAN game is, the wait and the
    // addresses, the running session, the running offline game's warning.
    // (The last error shows under its button: error(), error_on_join().)
    std::vector<InfoLine> lines(const Facts& facts) const;
    // A "lan: ..." line when the page's state changed since the last call
    // (logged by game_main; test runs wait for them), else "". The address
    // typed for the last Join shows as "<address>" (nothing typed is logged).
    std::string trace(const Facts& facts);

private:
    std::optional<Request> request_;
    std::string typed_; // the last Join's typed text as the texts quote it ("HOST:", "\"TEXT\"": trace() leaves it out)
    std::string error_;
    bool error_on_join_ = false;
    std::string traced_;
};

// The texts both menus show.
inline constexpr const char* kTitle = "LAN game";
inline constexpr const char* kAbout =
    "Play together on your network without an account: one machine hosts, the others join with its address. Up to four players; everyone "
    "starts at the title together.";
inline constexpr const char* kSavesNote =
    "The host's save (slot A) and the first guest's save (as slot B) are copied into the game; what you save there goes back to your own save "
    "when you leave the LAN game. Players 3 and 4 play without a save of their own.";
inline constexpr const char* kNoSaveNote = "Players 3 and 4 play without a save of their own: nothing of this game goes back to yours.";
inline constexpr const char* kRouterNote = "Players outside your network need this port forwarded to this machine on your router.";
inline constexpr const char* kJoinHint = "The host's address, e.g. 192.168.1.20 or 192.168.1.20:52040";
inline constexpr const char* kRunningNote = "Your game is running: save in the game first. It ends when the LAN game starts.";
inline constexpr const char* kLeaveTitle = "Leave the LAN game?";
inline constexpr const char* kLeaveText =
    "The LAN game ends for this machine and your game goes back to the title; the others play on without you. What players 1 and 2 saved in "
    "it goes back to their own saves.";
std::string question_title(bool host); // "Host a LAN game?" / "Join a LAN game?"
std::string question_text();           // the running game's end

} // namespace dw4::game::lan
