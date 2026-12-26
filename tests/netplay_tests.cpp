// The LAN session's hello over loopback (netplay.cpp, docs/ANDROID.md "Online
// and LAN play since protocol 51"): the way a LAN session through an adb
// tunnel arrives, where only the hello tells the machines apart. Since
// protocol 51 (LAN protocol 44) one game tag for the PC and Android; a host
// refuses a guest of LAN protocol 43 (0.2.1 and earlier PCs, the earlier
// Android builds with their own tag) with an update text and names it in its
// own status line; a guest answered by a host of 43 ("Another program
// version." only) says that the host needs the update; two games of this
// build meet and start. LAN protocol 45 (round pause loadout: the START
// menu's Weapon Slot is the Digi-Lab's loadout, so a 44 build reads the same
// pads differently): a guest of 44 (game 0.47.0) is refused the same way,
// and a host of 44 names the versions itself. LAN protocol 46 (release 0.2.5:
// the dungeon floor map moves, the start weapons break and sell): a guest and
// a host of 45 (0.2.3, 0.2.4) alike. LAN protocol 47 (release 0.2.6: the
// Appraisal Keeper's menu of three lines, weapon fusion and the loot boxes):
// a guest and a host of 46 (0.2.5) alike. LAN protocol 50 (release 0.3.0:
// the X-Data shop's prices and its purchases of several points): a guest and
// a host of 49 (0.2.9, 0.2.10) alike. Raw sockets play the earlier builds'
// side, byte for byte as their netplay.cpp writes it. Ports:
// DW4_TEST_LAN_PORT (default 61147), loopback only.
#include "netplay.hpp"
#include "online/cpu_gate.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
using raw_socket = SOCKET;
constexpr raw_socket kNoSocket = INVALID_SOCKET;
void close_raw(raw_socket s) { closesocket(s); }
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using raw_socket = int;
constexpr raw_socket kNoSocket = -1;
void close_raw(raw_socket s) { close(s); }
#endif

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace dw4::game;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

int port() {
    const char* text = std::getenv("DW4_TEST_LAN_PORT");
    return text ? std::atoi(text) : 61147;
}

constexpr std::uint64_t kHash = 0x1234abcdull;
// This build's LAN protocol (netplay.cpp kProtocol; 50 since release 0.3.0).
constexpr std::uint32_t kLanProtocol = 50;
constexpr std::uint8_t kHello = 1, kWelcome = 2, kStart = 3, kReject = 8;

// A message as netplay.cpp frames it: type u8, payload size u32 LE, payload.
struct Bytes {
    std::vector<std::uint8_t> out;
    void u32(std::uint32_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(std::uint8_t(v >> (8 * i)));
    }
    void u64(std::uint64_t v) {
        for (int i = 0; i < 8; ++i) out.push_back(std::uint8_t(v >> (8 * i)));
    }
    void text(const std::string& v) {
        u32(std::uint32_t(v.size()));
        out.insert(out.end(), v.begin(), v.end());
    }
};
std::vector<std::uint8_t> frame(std::uint8_t type, const std::vector<std::uint8_t>& payload) {
    Bytes f;
    f.out.push_back(type);
    f.u32(std::uint32_t(payload.size()));
    f.out.insert(f.out.end(), payload.begin(), payload.end());
    return f.out;
}
// An earlier release's hello: its LAN protocol, its tag, the data hash, no card files.
std::vector<std::uint8_t> old_hello(std::uint32_t protocol, const std::string& tag) {
    Bytes p;
    p.u32(protocol);
    p.text(tag);
    p.u64(kHash);
    p.u32(0);
    return frame(kHello, p.out);
}

void send_all(raw_socket s, const std::vector<std::uint8_t>& bytes) {
    std::size_t at = 0;
    while (at < bytes.size()) {
        const int sent = int(send(s, reinterpret_cast<const char*>(bytes.data() + at), int(bytes.size() - at), 0));
        if (sent <= 0) throw std::runtime_error("send failed");
        at += std::size_t(sent);
    }
}
// One message (blocking; the socket has a receive timeout).
bool receive_message(raw_socket s, std::uint8_t& type, std::vector<std::uint8_t>& payload) {
    std::vector<std::uint8_t> head(5);
    std::size_t at = 0;
    const auto fill = [&](std::vector<std::uint8_t>& into) {
        at = 0;
        while (at < into.size()) {
            const int got = int(recv(s, reinterpret_cast<char*>(into.data() + at), int(into.size() - at), 0));
            if (got <= 0) return false;
            at += std::size_t(got);
        }
        return true;
    };
    if (!fill(head)) return false;
    type = head[0];
    const std::uint32_t size = std::uint32_t(head[1]) | std::uint32_t(head[2]) << 8 | std::uint32_t(head[3]) << 16 | std::uint32_t(head[4]) << 24;
    payload.assign(size, 0);
    return fill(payload);
}
std::string text_of(const std::vector<std::uint8_t>& payload) {
    if (payload.size() < 4) return {};
    const std::uint32_t n = std::uint32_t(payload[0]) | std::uint32_t(payload[1]) << 8 | std::uint32_t(payload[2]) << 16 | std::uint32_t(payload[3]) << 24;
    return std::string(payload.begin() + 4, payload.begin() + 4 + std::min<std::size_t>(n, payload.size() - 4));
}
void set_timeout(raw_socket s) {
#ifdef _WIN32
    DWORD ms = 5000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof ms);
#else
    timeval tv{5, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#endif
}
sockaddr_in loopback(int p) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(std::uint16_t(p));
    return a;
}
raw_socket connect_raw(int p) {
    const raw_socket s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    const sockaddr_in a = loopback(p);
    if (s == kNoSocket || connect(s, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) throw std::runtime_error("cannot connect to the host");
    set_timeout(s);
    return s;
}

SessionStart host_start() {
    SessionStart start;
    start.stage = "stagis10";
    return start;
}

// A host of this build and an earlier release's guest: the update text for
// the guest, the host's own line.
void old_guest(std::uint32_t protocol, const std::string& tag, const std::string& who) {
    NetSession host;
    std::string error;
    check(host.host(port(), 2, 3, kHash, error, true), "the host listens on loopback (" + error + ")");
    const raw_socket guest = connect_raw(port());
    send_all(guest, old_hello(protocol, tag));
    // (The host reads the hello within its lobby passes; its reply waits in the guest's socket.)
    std::string status;
    for (int i = 0; i < 500 && status.find("could not join") == std::string::npos; ++i) {
        host.lobby(host_start(), status, error);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    // (The rejection goes out at the host's next passes.)
    for (int i = 0; i < 10; ++i) {
        host.lobby(host_start(), status, error);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::uint8_t type = 0;
    std::vector<std::uint8_t> payload;
    check(receive_message(guest, type, payload) && type == kReject, who + ": the host rejects the hello");
    const std::string expected = *online::lan_hello_problem(protocol, kLanProtocol, tag, kHash, kHash);
    check(text_of(payload) == expected, who + ": the guest reads \"" + text_of(payload) + "\"");
    const std::string versions = " (LAN version " + std::to_string(protocol) + ", ";
    check(expected == "Your game is older than the host's: update it to play together" + versions + "the host's 50).",
          who + ": an update text for the older guest");
    check(status == "Waiting for players: 1 of 2. A player with an older game could not join: it needs an update" + versions + "yours 50).",
          who + ": the host's status names it (\"" + status + "\")");
    check(!host.active() && error.empty(), who + ": nothing started, the host waits on");
    close_raw(guest);
    host.close();
}

// An earlier release's host (LAN protocol 43: "Another program version." for
// any other protocol) and a guest of this build.
void old_host() {
    const raw_socket listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    const sockaddr_in a = loopback(port());
    int one = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&one), sizeof one);
    check(listener != kNoSocket && bind(listener, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0 && listen(listener, 4) == 0,
          "the old host listens");
    NetSession guest;
    std::string error;
    check(guest.join("127.0.0.1", port(), kHash, {}, error), "the guest connects (" + error + ")");
    const raw_socket peer = accept(listener, nullptr, nullptr);
    check(peer != kNoSocket, "the old host accepts");
    set_timeout(peer);
    std::string status;
    // (The hello goes out at the guest's next passes.)
    for (int i = 0; i < 10; ++i) {
        guest.lobby(host_start(), status, error);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::uint8_t type = 0;
    std::vector<std::uint8_t> payload;
    check(receive_message(peer, type, payload) && type == kHello, "the guest says hello");
    check(payload.size() >= 4 && std::uint32_t(payload[0] | payload[1] << 8 | payload[2] << 16 | payload[3] << 24) == kLanProtocol,
          "LAN protocol 50");
    const std::string tag = text_of(std::vector<std::uint8_t>(payload.begin() + 4, payload.end()));
    check(tag == online::kLanGame && tag == "GDJEB2", "one tag on every platform: \"" + tag + "\"");
    Bytes reject;
    reject.text(online::kOldHostRejection);
    send_all(peer, frame(kReject, reject.out));
    bool refused = false;
    for (int i = 0; i < 500 && !refused; ++i) {
        error.clear();
        guest.lobby(host_start(), status, error);
        refused = !error.empty();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(error == "Rejected: The host's game is older than yours: the host needs an update to play together.", "the guest's text: \"" + error + "\"");
    close_raw(peer);
    close_raw(listener);
}

// A host of an earlier LAN protocol that names the versions itself (its
// lan_hello_problem for a newer guest): 44 (game 0.47.0, before the pause
// loadout), 45 (0.2.3 and 0.2.4), 46 (0.2.5) or 49 (0.2.9 and 0.2.10), and a guest
// of this build, which shows its text as sent.
void earlier_host(std::uint32_t host_protocol) {
    const std::string who = std::to_string(host_protocol);
    const raw_socket listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    const sockaddr_in a = loopback(port());
    int one = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&one), sizeof one);
    check(listener != kNoSocket && bind(listener, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0 && listen(listener, 4) == 0,
          "the " + who + " host listens");
    NetSession guest;
    std::string error;
    check(guest.join("127.0.0.1", port(), kHash, {}, error), "the guest connects to the " + who + " host (" + error + ")");
    const raw_socket peer = accept(listener, nullptr, nullptr);
    check(peer != kNoSocket, "the " + who + " host accepts");
    set_timeout(peer);
    std::string status;
    for (int i = 0; i < 10; ++i) {
        guest.lobby(host_start(), status, error);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::uint8_t type = 0;
    std::vector<std::uint8_t> payload;
    check(receive_message(peer, type, payload) && type == kHello && payload.size() >= 4, "the guest says hello to the " + who + " host");
    const std::uint32_t protocol = std::uint32_t(payload[0] | payload[1] << 8 | payload[2] << 16 | payload[3] << 24);
    // (What that host's netplay.cpp answers: lan_hello_problem(the guest's protocol, its own, ...).)
    Bytes reject;
    reject.text(*online::lan_hello_problem(protocol, host_protocol, online::kLanGame, kHash, kHash));
    send_all(peer, frame(kReject, reject.out));
    bool refused = false;
    for (int i = 0; i < 500 && !refused; ++i) {
        error.clear();
        guest.lobby(host_start(), status, error);
        refused = !error.empty();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(error == "Rejected: The host's game is older than yours: the host needs an update to play together (LAN version 50, the host's " + who + ").",
          "the guest's text for the " + who + " host: \"" + error + "\"");
    check(!guest.active(), "nothing started with the " + who + " host");
    close_raw(peer);
    close_raw(listener);
}

// Two games of this build: the hello passes (the same tag on the PC and on
// Android), the session starts on both.
void same_build() {
    NetSession host, guest;
    std::string error;
    check(host.host(port(), 2, 3, kHash, error, true), "the host listens (" + error + ")");
    check(guest.join("127.0.0.1", port(), kHash, {}, error), "the guest connects (" + error + ")");
    bool host_started = false, guest_started = false;
    std::string status;
    for (int i = 0; i < 500 && !(host_started && guest_started); ++i) {
        std::string e1, e2;
        if (!host_started) host_started = host.lobby(host_start(), status, e1);
        if (!guest_started) guest_started = guest.lobby(host_start(), status, e2);
        check(e1.empty() && e2.empty(), "no rejection: " + e1 + e2);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(host_started && guest_started, "the session starts on both");
    check(host.local_slot() == 0 && guest.local_slot() == 1 && guest.start().stage == "stagis10", "the guest plays slot 2 from the host's start");
    check(host.start().status_release && guest.start().status_release, "both end status effects with their model");
    host.close();
    guest.close();
}

// A game of the same LAN protocol from before 0.56.1 on one side: the session
// starts, and this build's side plays the status effects as that one does.
void guest_without_release() {
    NetSession host;
    std::string error, status;
    check(host.host(port(), 2, 3, kHash, error, true), "the host listens (" + error + ")");
    const raw_socket guest = connect_raw(port());
    send_all(guest, old_hello(kLanProtocol, online::kLanGame));
    bool started = false;
    for (int i = 0; i < 500 && !started; ++i) {
        started = host.lobby(host_start(), status, error);
        check(error.empty(), "no rejection: " + error);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(started && !host.start().status_release, "a guest whose hello ends with its cards");
    close_raw(guest);
    host.close();
}
void host_without_release() {
    const raw_socket listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    const sockaddr_in a = loopback(port());
    int one = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&one), sizeof one);
    check(listener != kNoSocket && bind(listener, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0 && listen(listener, 4) == 0, "a host listens");
    NetSession guest;
    std::string error, status;
    check(guest.join("127.0.0.1", port(), kHash, {}, error), "the guest connects (" + error + ")");
    const raw_socket peer = accept(listener, nullptr, nullptr);
    check(peer != kNoSocket, "that host accepts");
    set_timeout(peer);
    for (int i = 0; i < 10; ++i) {
        guest.lobby(host_start(), status, error);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::uint8_t type = 0;
    std::vector<std::uint8_t> payload;
    check(receive_message(peer, type, payload) && type == kHello, "the guest says hello");
    auto plain = old_hello(kLanProtocol, online::kLanGame); // (5 bytes of frame, then the hello)
    check(payload.size() == plain.size() - 5 + 1 && std::equal(plain.begin() + 5, plain.end(), payload.begin()) && payload.back() == 1,
          "that hello and one byte more");
    Bytes start;
    for (const int value : {2, 3}) start.out.push_back(std::uint8_t(value)); // players, delay
    start.text("stagis10");
    start.out.push_back(0);                                // cheats
    for (int i = 0; i < 3; ++i) start.u32(100);            // rates
    start.u32(0);                                          // drop seed
    start.out.push_back(0);                                // fast loading
    start.u32(0);                                          // randomizer
    start.out.insert(start.out.end(), 2, std::uint8_t(0)); // enemies, zones
    start.u32(0);                                          // no cards
    start.u32(0);
    start.out.push_back(3); // who plays
    send_all(peer, frame(kWelcome, {1}));
    send_all(peer, frame(kStart, start.out));
    bool started = false;
    for (int i = 0; i < 500 && !started; ++i) {
        started = guest.lobby(host_start(), status, error);
        check(error.empty(), "no rejection: " + error);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(started && guest.local_slot() == 1 && !guest.start().status_release, "a start that ends with who plays");
    close_raw(peer);
    close_raw(listener);
    guest.close();
}

// The host's Cancel while a guest waits (the LAN page): the guest's text
// says that nothing started, not that it plays on alone.
void host_cancels() {
    NetSession host, guest;
    std::string error, status;
    check(host.host(port(), 3, 3, kHash, error, true), "the host waits for two guests (" + error + ")");
    check(guest.join("127.0.0.1", port(), kHash, {}, error), "the guest connects (" + error + ")");
    for (int i = 0; i < 100 && status.rfind("Joined as player 2", 0) != 0; ++i) {
        std::string host_status, e1, e2;
        host.lobby(host_start(), host_status, e1);
        guest.lobby(host_start(), status, e2);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(status.rfind("Joined as player 2", 0) == 0, "the guest joined and waits: \"" + status + "\"");
    host.close();
    bool failed = false;
    for (int i = 0; i < 500 && !failed; ++i) {
        error.clear();
        failed = !guest.lobby(host_start(), status, error) && !error.empty();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(error == "The host closed the connection before the game started: it stopped waiting for players.", "the guest's text: \"" + error + "\"");
    guest.close();
}

// A guest's Cancel after its hello, then a new join (the LAN page's Cancel
// and Join again, without a restart): the host frees the slot before the
// start, the new guest takes it and plays from step 1 on every machine (its
// inputs arrive at the host and at the other guests; nothing marks the slot
// as gone). Four players, so another guest is in the lobby when the first
// one leaves and hears what the host says.
void guest_rejoins() {
    NetSession host, first, other, again, last;
    std::string error;
    check(host.host(port(), 4, 3, kHash, error, true), "the host waits for three guests (" + error + ")");
    const auto lobby_until = [&](NetSession& guest, const std::string& prefix) {
        std::string status;
        for (int i = 0; i < 300 && status.rfind(prefix, 0) != 0; ++i) {
            std::string host_status, e1, e2;
            host.lobby(host_start(), host_status, e1);
            guest.lobby(host_start(), status, e2);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return status;
    };
    check(first.join("127.0.0.1", port(), kHash, {}, error), "the first guest connects (" + error + ")");
    check(lobby_until(first, "Joined as player 2").rfind("Joined as player 2", 0) == 0, "the first guest joined as player 2");
    check(other.join("127.0.0.1", port(), kHash, {}, error), "another guest connects (" + error + ")");
    check(lobby_until(other, "Joined as player 3").rfind("Joined as player 3", 0) == 0, "the other guest joined as player 3");
    first.close(); // (the first guest's Cancel)
    std::string host_status;
    for (int i = 0; i < 300 && host_status != "Waiting for players: 2 of 4"; ++i) {
        std::string e1, e2, s2;
        host.lobby(host_start(), host_status, e1);
        other.lobby(host_start(), s2, e2);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(host_status == "Waiting for players: 2 of 4", "the host lost the first guest: \"" + host_status + "\"");
    check(!host.slot_joined(1), "player 2's slot is free again");
    check(again.join("127.0.0.1", port(), kHash, {}, error), "the guest joins again (" + error + ")");
    check(lobby_until(again, "Joined as player 2").rfind("Joined as player 2", 0) == 0, "the guest is player 2 again");
    check(last.join("127.0.0.1", port(), kHash, {}, error), "the last guest connects (" + error + ")");
    NetSession* machines[4] = {&host, &again, &other, &last};
    bool started[4] = {};
    for (int i = 0; i < 500 && !(started[0] && started[1] && started[2] && started[3]); ++i) {
        for (int m = 0; m < 4; ++m) {
            std::string s, e;
            if (!started[m]) started[m] = machines[m]->lobby(host_start(), s, e);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(started[0] && started[1] && started[2] && started[3], "the session starts on all four");
    check(again.local_slot() == 1 && other.local_slot() == 2 && last.local_slot() == 3, "the new guest plays player 2, the others 3 and 4");
    // Steps 1-3 are the input delay's; from step 4 on each machine's own input.
    const auto sample = [](std::uint32_t buttons) { return dw4::PadSample{true, {}, {}, buttons}; };
    for (std::uint64_t step = 1; step <= 8; ++step) {
        if (step > 3)
            for (int m = 0; m < 4; ++m) machines[m]->submit_local(step, sample(0x100u * std::uint32_t(m + 1) + std::uint32_t(step)));
        bool all = false;
        for (int i = 0; i < 500 && !all; ++i) {
            all = true;
            for (auto* machine : machines) {
                machine->poll();
                all = all && machine->ready(step);
            }
            if (!all) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        check(all, "step " + std::to_string(step) + " is ready on every machine");
        for (int m = 0; m < 4; ++m) {
            const auto pads = machines[m]->take(step);
            const std::string where = "step " + std::to_string(step) + " on machine " + std::to_string(m + 1);
            if (step <= 3) {
                check(pads[1].connected && pads[1].buttons == 0, where + ": the delay's empty input for player 2");
                continue;
            }
            for (int slot = 0; slot < 4; ++slot)
                check(pads[std::size_t(slot)].connected && pads[std::size_t(slot)].buttons == 0x100u * std::uint32_t(slot + 1) + step,
                      where + ": player " + std::to_string(slot + 1) + "'s input" + (slot == 1 ? " (the guest that joined again)" : ""));
        }
    }
    for (auto* machine : machines) check(!machine->desync(), "no desync");
    for (auto* machine : machines) machine->close();
    first.close();
}

// A join where nobody listens (the LAN page's "nobody hosts there"): the
// connect does not block the game, the lobby says why it ended.
void nobody_hosting() {
    NetSession guest;
    std::string error, status;
    const int empty_port = port() + 1;
    const std::string expected =
        "Nobody is hosting at 127.0.0.1:" + std::to_string(empty_port) + ": check the address and the port, and that the host waits for players.";
    if (!guest.join("127.0.0.1", empty_port, kHash, {}, error)) {
        // (A system that refuses a loopback connect at once says so at the join.)
        check(error == expected, "the join's text: \"" + error + "\"");
        return;
    }
    bool failed = false;
    std::string waiting;
    for (int i = 0; i < 1500 && !failed; ++i) {
        error.clear();
        failed = !guest.lobby(host_start(), status, error) && !error.empty();
        if (!failed && waiting.empty()) waiting = status;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(waiting.empty() || waiting == "Connecting to 127.0.0.1:" + std::to_string(empty_port) + "...", "the wait's line: \"" + waiting + "\"");
    check(failed && error == expected, "the lobby's text: \"" + error + "\"");
    check(!guest.active() && guest.in_lobby(), "nothing started (the page closes the session)");
    guest.close();
}
} // namespace

int main() {
#ifdef _WIN32
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
#endif
    try {
        if (online::lan_refusal()) {
            std::cout << "this machine refuses LAN play: " << *online::lan_refusal() << '\n';
            return 1;
        }
        old_guest(43, "GDJEB2", "a 0.2.1 PC guest");
        old_guest(43, "GDJEB2/android", "an earlier Android guest");
        old_guest(44, "GDJEB2", "a 0.47.0 guest (LAN 44, the original pause Weapon Slot)");
        old_guest(45, "GDJEB2", "a 0.2.4 guest (LAN 45, the floor map without its classes)");
        old_guest(46, "GDJEB2", "a 0.2.5 guest (LAN 46, the keeper's old appraisal list)");
        old_guest(47, "GDJEB2", "a 0.2.7 guest (LAN 47, before weapon cycling)");
        old_host();
        earlier_host(44);
        earlier_host(45);
        earlier_host(46);
        earlier_host(47);
        old_guest(48, "GDJEB2", "a 0.2.8 guest (LAN 48, before persistent weapon mods)");
        earlier_host(48);
        old_guest(49, "GDJEB2", "a 0.2.10 guest (LAN 49, the X-Data shop's old prices)");
        earlier_host(49);
        same_build();
        guest_without_release();
        host_without_release();
        nobody_hosting();
        host_cancels();
        guest_rejoins();
        // The interface names getifaddrs reports (Linux, Android): the local
        // network's first (Wi-Fi, Ethernet, a hotspot), not mobile data or a VPN.
        for (const char* name : {"wlan0", "wlan1", "eth0", "enp3s0", "ap0", "swlan0", "br0", "rndis0", "usb0"})
            check(lan_interface(name), std::string("a LAN interface: ") + name);
        for (const char* name : {"rmnet_data0", "rmnet0", "ccmni1", "v4-rmnet_data0", "tun0", "ppp0", "ipsec0", "dummy0", ""})
            check(!lan_interface(name), std::string("not a LAN interface: ") + name);
        // The addresses the LAN page shows while hosting: dotted IPv4, no
        // loopback or link-local, at most four (their values are not logged).
        const auto addresses = local_addresses();
        check(addresses.size() <= 4, "at most four addresses");
        for (const auto& a : addresses) {
            int parts = 0, value = -1;
            bool ok = !a.empty();
            for (const char c : a + ".") {
                if (c == '.') {
                    ok = ok && value >= 0 && value <= 255;
                    ++parts;
                    value = -1;
                } else {
                    ok = ok && c >= '0' && c <= '9';
                    value = (value < 0 ? 0 : value * 10) + (c - '0');
                }
            }
            check(ok && parts == 4 && a.rfind("127.", 0) != 0 && a.rfind("169.254.", 0) != 0, "a local address in dotted form");
        }
        std::cout << "local addresses: " << addresses.size() << '\n';
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
