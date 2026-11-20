// The LAN page's model (src/game/lan_page.hpp): the address and port rules,
// the locks (online, the machine's refusal, Data Overflow, a game under way),
// the question before a running game ends, the requests the loop carries out,
// the lines of each phase and the trace lines test runs wait for.
#include "lan_page.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::game;
using namespace dw4::game::lan;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

bool has_line(const std::vector<InfoLine>& lines, const std::string& part, InfoTone tone) {
    for (const auto& line : lines)
        if (line.tone == tone && line.text.find(part) != std::string::npos) return true;
    return false;
}

void addresses() {
    std::string error;
    auto t = parse_target("192.168.1.20", error);
    check(t && t->host == "192.168.1.20" && t->port == kDefaultPort, "an address without a port takes --join's port");
    t = parse_target("  10.0.0.5:61046 ", error);
    check(t && t->host == "10.0.0.5" && t->port == 61046, "address:port, spaces around it ignored");
    t = parse_target("127.0.0.1:61042", error);
    check(t && t->host == "127.0.0.1" && t->port == 61042, "loopback (the adb tunnels' way)");
    error.clear();
    check(!parse_target("", error) && error.find("Type the host's address first") == 0, "empty: " + error);
    // (No host names: their lookup could stop the game; no leading zeros: the system's parser reads them as octal.)
    for (const char* bad : {"192.168.1.300", "192.168.1", "1.2.3.4.5", "192.168..1", "my pc", "-host", "host.", "pc_name", "pc", "name.local",
                            "living-room.local:52041", "192.168.1.2O", "192.168.001.010", "010.0.0.1", "1.2.3.04", "+1.2.3.4"}) {
        error.clear();
        check(!parse_target(bad, error) && error == "\"" + std::string(bad) + "\" is no address: type the host's address, e.g. 192.168.1.20 or "
                                                                                 "192.168.1.20:52040.",
              std::string("no address: ") + bad + " (" + error + ")");
    }
    for (const char* ipv6 : {"fe80::1", "a:b:c", "[fe80::1]:52040", "::1"}) {
        error.clear();
        check(!parse_target(ipv6, error) && error == "LAN games play over IPv4 only: type the host's IPv4 address, e.g. 192.168.1.20 (its LAN page "
                                                     "shows it).",
              std::string("IPv6: ") + ipv6 + " (" + error + ")");
    }
    t = parse_target("0.0.0.0", error);
    check(t && t->host == "0.0.0.0", "single zeros are numbers");
    t = parse_target("10.0.0.255:1024", error);
    check(t && t->host == "10.0.0.255" && t->port == 1024, "the limits");
    for (const char* bad : {"192.168.1.20:", "192.168.1.20:80", "192.168.1.20:65536", "192.168.1.20:5x", "192.168.1.20:999999"}) {
        error.clear();
        check(!parse_target(bad, error) && error == "The port is a number from 1024 to 65535.", std::string("a bad port: ") + bad + " (" + error + ")");
    }
    check(parse_port("1024", error) == 1024 && parse_port("65535", error) == 65535 && parse_port(" 52040 ", error) == 52040, "the port's range");
    check(!parse_port("1023", error) && !parse_port("-1", error) && !parse_port("", error), "ports outside the range");
}

void locks_and_requests() {
    LanPage page;
    Facts f;
    check(page.lock(f).empty() && !page.asks(f), "offline on the title: Host and Join work without a question");
    page.host(f);
    auto r = page.take_request();
    check(r && r->kind == Request::Kind::host && r->port == kDefaultPort && r->players == 2, "Host: the default port and two players");
    check(!page.take_request(), "a request is taken once");

    page.port = 61046;
    page.players = 9;
    page.host(f);
    r = page.take_request();
    check(r && r->port == 61046 && r->players == 4, "the form's port; at most four players");
    page.port = 80;
    page.host(f);
    check(!page.take_request() && page.error() == "The port is a number from 1024 to 65535.", "a port outside the range: " + page.error());
    check(!page.error_on_join(), "the port's error goes under Host");

    page.address = " 192.168.1.20:52041 ";
    page.join(f);
    r = page.take_request();
    check(r && r->kind == Request::Kind::join && r->target.host == "192.168.1.20" && r->target.port == 52041 && r->address == "192.168.1.20:52041",
          "Join: the parsed target and the trimmed text to remember");
    check(page.error().empty(), "a request clears the last error");
    page.address = "nowhere at all";
    page.join(f);
    check(!page.take_request() && page.error().find("is no address") != std::string::npos, "a malformed address stays on the page");
    check(page.error_on_join(), "the address's error goes under Join");

    f.game_running = true;
    check(page.asks(f) && page.lock(f).empty(), "an offline game past the title: a question, no lock");
    check(question_title(true) == "Host a LAN game?" && question_title(false) == "Join a LAN game?", "the question's titles");
    check(question_text().find("progress since your last save is lost") != std::string::npos, "the question names the loss");
    check(has_line(page.lines(f), "Your game is running: save in the game first", InfoTone::warn), "the page warns of the running game");

    Facts online;
    online.online = true;
    page.host(online);
    check(!page.take_request() && page.error() == "Go offline first: online play and a LAN game do not run at the same time.",
          "online: Host refused (" + page.error() + ")");
    page.join(online);
    check(!page.take_request(), "online: Join refused");
    check(has_line(page.lines(online), "Go offline first", InfoTone::warn), "the lock shows as a line");

    Facts refused;
    refused.refusal = "LAN play is not possible on this computer: its math does not give the game's exact results.";
    page.host(refused);
    check(!page.take_request() && page.error() == refused.refusal, "the machine's refusal first");
    Facts overflow;
    overflow.overflow = true;
    check(page.lock(overflow) == "Leave Data Overflow first.", "Data Overflow");
    Facts busy;
    busy.phase = Phase::hosting;
    page.join(busy);
    check(!page.take_request(), "no second session while one waits");

    page.cancel();
    r = page.take_request();
    check(r && r->kind == Request::Kind::cancel, "Cancel");
    page.leave();
    r = page.take_request();
    check(r && r->kind == Request::Kind::leave, "Leave");
}

void phases() {
    LanPage page;
    Facts f;
    check(page.trace(f).empty(), "the start traces nothing");
    check(has_line(page.lines(f), "without an account", InfoTone::normal), "idle: what a LAN game is");
    page.failed("Nobody is hosting at 127.0.0.1:61046: check the address and the port, and that the host waits for players.", true);
    check(page.error_on_join() && !has_line(page.lines(f), "Nobody is hosting", InfoTone::error), "idle: the last error under Join, not in the lines");
    check(page.trace(f) == "lan: error: Nobody is hosting at 127.0.0.1:61046: check the address and the port, and that the host waits for players.",
          "the error's trace");
    check(page.trace(f).empty(), "an unchanged state traces nothing");

    page.clear_error();
    page.port = 61046;
    page.addresses = {"192.168.1.20", "10.0.0.7"};
    f.phase = Phase::hosting;
    f.host = true;
    f.status = "Waiting for players: 1 of 2";
    auto lines = page.lines(f);
    check(has_line(lines, "Waiting for players: 1 of 2", InfoTone::normal), "hosting: the wait");
    check(has_line(lines, "Others join with one of 192.168.1.20:61046, 10.0.0.7:61046.", InfoTone::ok), "hosting: the addresses with the port");
    check(has_line(lines, "forwarded", InfoTone::dim), "hosting: the router note");
    check(page.trace(f) == "lan: hosting on port 61046: Waiting for players: 1 of 2", "the wait's trace");
    page.port = kDefaultPort;
    page.addresses = {"192.168.1.20"};
    check(has_line(page.lines(f), "Others join with 192.168.1.20.", InfoTone::ok), "the default port: the address alone");
    page.addresses.clear();
    check(has_line(page.lines(f), "has no network address", InfoTone::warn), "no address: say so");

    f.phase = Phase::joining;
    f.host = false;
    f.status = "Connecting to 192.168.1.20:52040...";
    check(has_line(page.lines(f), "Connecting to 192.168.1.20:52040...", InfoTone::normal), "joining: the connect");
    check(page.trace(f) == "lan: joining: Connecting to 192.168.1.20:52040...", "the join's trace");

    f.phase = Phase::playing;
    f.slot = 1;
    f.players = 2;
    f.delay = 3;
    lines = page.lines(f);
    check(has_line(lines, "Playing a LAN game as player 2 of 2 (input delay 3 steps).", InfoTone::normal), "playing: the session");
    check(has_line(lines, "When the host leaves, you play on alone.", InfoTone::dim), "playing: the guest's note");
    check(page.trace(f) == "lan: playing as player 2 of 2", "the session's trace");
    f.desync = 600;
    check(has_line(page.lines(f), "Desync at step 600.", InfoTone::error), "a desync");
    page.failed("Cannot host on port 61046: another program may use it. Choose another port.", false);
    check(!page.error_on_join() && page.trace(Facts{}) == "lan: error: Cannot host on port 61046: another program may use it. Choose another port.",
          "a host's error under Host, traced");

    f = Facts{};
    page.clear_error();
    check(page.trace(f) == "lan: idle", "back to idle");

    // Player 3 or 4: no save of their own goes back.
    f.phase = Phase::playing;
    f.slot = 2;
    f.players = 3;
    check(has_line(page.lines(f), kNoSaveNote, InfoTone::dim), "player 3: no own save");
    f.slot = 1;
    check(!has_line(page.lines(f), kNoSaveNote, InfoTone::dim), "player 2: its save goes back");
}

// Nothing typed is logged: the trace lines name a joined address "<address>"
// (the port stays), a malformed one too.
void typed_not_traced() {
    LanPage page;
    Facts f;
    page.address = "192.168.1.300";
    page.join(f);
    const std::string malformed = page.trace(f);
    check(malformed == "lan: error: \"<address>\" is no address: type the host's address, e.g. 192.168.1.20 or 192.168.1.20:52040.",
          "a malformed address: " + malformed);
    page.address = "10.0.0.5:61046";
    page.join(f);
    check(page.take_request().has_value(), "a join");
    f.phase = Phase::joining;
    f.status = "Connecting to 10.0.0.5:61046...";
    check(page.trace(f) == "lan: joining: Connecting to <address>:61046...", "the connect's trace");
    f.status = "Connected to 10.0.0.5:61046; waiting for the host's answer...";
    check(page.trace(f) == "lan: joining: Connected to <address>:61046; waiting for the host's answer...", "the answer's trace");
    check(has_line(page.lines(f), "Connected to 10.0.0.5:61046;", InfoTone::normal), "the page itself shows the address");
    f = Facts{};
    page.failed("Nobody is hosting at 10.0.0.5:61046: check the address and the port, and that the host waits for players.", true);
    check(page.trace(f) == "lan: error: Nobody is hosting at <address>:61046: check the address and the port, and that the host waits for players.",
          "the connect's error");
}
} // namespace

int main() {
    try {
        addresses();
        locks_and_requests();
        typed_not_traced();
        phases();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
