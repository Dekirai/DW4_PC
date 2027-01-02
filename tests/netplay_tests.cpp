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
// a host of 49 (0.2.9, 0.2.10) alike. LAN protocol 52 (release 0.4.0: a
// player's gesture for the others): a guest and a host of 50 (0.3.1) or 51 (0.3.2) alike,
// and the message itself among three machines. LAN protocol 53 (release 0.4.0:
// the host's play rules in the start message): a guest and a host of 52 (0.4.0) alike.
// Raw sockets play the earlier builds' side, byte for byte as their
// netplay.cpp writes it. Ports:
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

#include <array>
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
// This build's LAN protocol (netplay.cpp kProtocol, 58 since new Randomizer rules).
constexpr std::uint32_t kLanProtocol = 58;
constexpr std::uint8_t kHello = 1, kReject = 8, kGesture = 9, kVrPose = 10;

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
// Hand-written hello with an empty card. Older versions stop after the file count.
std::vector<std::uint8_t> guest_hello(std::uint32_t protocol, const std::string& tag) {
    Bytes p;
    p.u32(protocol);
    p.text(tag);
    p.u64(kHash);
    p.u32(0);
    if (protocol == kLanProtocol) {
        p.out.push_back(0); // gear per form off
        p.out.push_back(0); // no character references
    }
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
    start.fast_loading = true;
    start.randomizer = {4242, dw4::engine::randomizer::kRulesPlaces, dw4::engine::randomizer::kPresetFull};
    start.gear_a.enabled = true;
    start.gear_a.sets[123][16][14] = {321u, 2};
    start.play_rules = 11; // (the host's play rules, Cheats::play_rules)
    return start;
}

// A host of this build and an earlier release's guest: the update text for
// the guest, the host's own line.
void old_guest(std::uint32_t protocol, const std::string& tag, const std::string& who) {
    NetSession host;
    std::string error;
    check(host.host(port(), 2, 3, kHash, error, true), "the host listens on loopback (" + error + ")");
    const raw_socket guest = connect_raw(port());
    send_all(guest, guest_hello(protocol, tag));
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
    check(expected == "Your game is older than the host's: update it to play together" + versions + "the host's 58).",
          who + ": an update text for the older guest");
    check(status == "Waiting for players: 1 of 2. A player with an older game could not join: it needs an update" + versions + "yours 58).",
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
          "LAN protocol 58");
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
// loadout), 45 (0.2.3 and 0.2.4), 46 (0.2.5), 49 (0.2.9 and 0.2.10), 50 (0.3.0 and 0.3.1), 51
// (0.3.2) or 52 (0.4.0), and a guest of this build, which shows its text as sent.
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
    check(error == "Rejected: The host's game is older than yours: the host needs an update to play together (LAN version 58, the host's " + who + ").",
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
    check(guest.start().gear_a == host_start().gear_a && guest.start().use_gear[0] && !guest.start().use_gear[1],
          "the host's gear travels with the card, the guest has an independent setting");
    auto current_gear = host.start().gear_a.sets.at(123);
    current_gear[4][3] = {321u, 1};
    for (auto* session : {&host, &guest}) {
        session->remember_gear(0, 123, current_gear);
        session->remember_gear(1, 567, current_gear);
        check(session->start().gear_a.sets.at(123) == current_gear && session->start().gear_b.sets.empty(),
              "a second call in this session uses the owner's latest gear and respects an opt-out");
    }
    check(host.start().play_rules == 11 && guest.start().play_rules == 11 && guest.start().randomizer == host_start().randomizer && guest.start().fast_loading,
          "the host's play rules hold for the guest");
    host.close();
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
    for (auto* machine : machines) check(!machine->desync() && !machine->playing_after_leave(8), "no desync, everybody plays");
    // Player 4 leaves after step 8: from step 9 on every machine counts three.
    // Then the host: whoever is left plays on alone.
    const auto playing = [&](NetSession& machine) {
        for (int i = 0; i < 300 && !machine.playing_after_leave(9); ++i) {
            for (auto* each : machines)
                if (each->active()) each->poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return int(machine.playing_after_leave(9).value_or(0));
    };
    last.close();
    check(playing(host) == 0b0111 && playing(again) == 0b0111 && playing(other) == 0b0111, "after player 4 left the other three play on, on every machine");
    check(!host.playing_after_leave(8) && !again.playing_after_leave(8), "in the last step that player sent all four still play");
    host.close();
    for (int i = 0; i < 300 && again.playing_after_leave(9) != 0b0010; ++i) {
        again.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(again.playing_after_leave(9) == 0b0010, "without the host everybody plays on alone");
    for (auto* machine : machines) machine->close();
    first.close();
}

// Optional LAN tracking uses presentation time only. It never advances
// lockstep, submits a gesture or comes back to the sender.
void vr_movement(NetSession& host, NetSession& second, NetSession& third, auto&& passes) {
    VrPose head, hands;
    head.mask = 1;
    hands.mask = 7;
    hands.pose[1] = dw4::engine::translation(-.2f, -.3f, -.45f);
    hands.pose[2] = dw4::engine::translation(.25f, -.2f, -.5f);
    host.send_vr_pose(head);
    second.send_vr_pose(hands);
    check(passes([&] { return host.vr_pose(1) && second.vr_pose(0) && third.vr_pose(0) && third.vr_pose(1); }),
          "host and guest poses arrive at both other machines");
    const auto a = third.vr_pose(0), b = third.vr_pose(1);
    check(a && a->mask == 1 && b && b->mask == 7 && b->pose[1](3, 0) < -.19f && b->pose[2](3, 0) > .24f,
          "the relay keeps slot and hand identity");
    for (auto* machine : {&host, &second, &third}) {
        check(!machine->vr_pose(machine->local_slot()) && !machine->vr_pose(-1) && !machine->vr_pose(4),
              "local and out-of-range poses stay absent");
        check(!machine->ready(4) && machine->take_gestures().empty(), "poses cannot satisfy input or play a gesture");
    }
    second.send_vr_pose({});
    check(passes([&] { return !host.vr_pose(1) && !third.vr_pose(1); }) && third.vr_pose(0),
          "withdrawing a pose clears only its sender immediately");
    std::this_thread::sleep_for(std::chrono::duration<double>(kVrExpiry + .02));
    check(!second.vr_pose(0) && !third.vr_pose(0), "tracking expires without more messages");
}

// Protocol 52: a gesture reaches every other machine with its player's slot
// and its step, a guest's through the host; nobody hears its own.
void gestures() {
    NetSession host, second, third;
    std::string error;
    check(!host.others_here(), "no session: nobody else is here");
    host.send_gesture(GestureOp::stays, 3, 10); // (no session: nothing happens)
    check(host.host(port(), 3, 3, kHash, error, true), "the host listens (" + error + ")");
    const auto passes = [&](auto&& done) {
        for (int i = 0; i < 300; ++i) {
            if (done()) return true;
            std::string s, e;
            for (auto* machine : {&host, &second, &third}) {
                if (machine->in_lobby()) machine->lobby(host_start(), s, e);
                machine->poll();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    };
    check(second.join("127.0.0.1", port(), kHash, {}, error), "a guest connects (" + error + ")");
    check(passes([&] { return host.slot_joined(1); }), "the first guest is in the lobby");
    check(third.join("127.0.0.1", port(), kHash, {}, error), "another guest connects (" + error + ")");
    check(passes([&] { return host.active() && second.active() && third.active(); }), "the session starts on all three");
    for (auto* machine : {&host, &second, &third}) check(machine->others_here() && machine->take_gestures().empty(), "others are here, no gesture yet");

    // The host queues one join notice per guest before the first gesture.
    check(host.take_message() == "Player 2 joined." && host.take_message() == "Player 3 joined." &&
              host.take_message().empty(), "both joins arrive in order");
    vr_movement(host, second, third, passes);
    std::array<std::vector<GestureMessage>, 3> heard;
    const auto listen_for = [&](std::size_t count) {
        heard = {};
        NetSession* const machines[3] = {&host, &second, &third};
        (void)passes([&] {
            for (std::size_t m = 0; m < 3; ++m)
                for (auto& message : machines[m]->take_gestures()) heard[m].push_back(message);
            return heard[0].size() + heard[1].size() + heard[2].size() >= count;
        });
    };
    const std::uint64_t late = 0x1'0000'0007ull; // (the step goes in 64 bits)
    second.send_gesture(GestureOp::stays, 3, late);
    listen_for(2);
    const std::vector<GestureMessage> dance{{1, GestureOp::stays, 3, late}};
    check(heard[0] == dance && heard[2] == dance && heard[1].empty(), "a guest's reaches the host and the other guest");
    host.send_gesture(GestureOp::by_itself, 2, 40);
    second.send_gesture(GestureOp::stop, 3, 41);
    listen_for(4);
    const GestureMessage wave{0, GestureOp::by_itself, 2, 40}, stop{1, GestureOp::stop, 3, 41};
    check(heard[0] == std::vector{stop} && heard[1] == std::vector{wave} && heard[2].size() == 2, "the host's reaches both guests");
    check((heard[2] == std::vector{wave, stop} || heard[2] == std::vector{stop, wave}) && host.take_gestures().empty(), "each once");
    // Who leaves with a gesture that stays says no stop: from the first step it never sent, its slot has none any more.
    VrPose tracking;
    tracking.mask = 7;
    third.send_vr_pose(tracking);
    third.submit_local(20, {});
    third.send_gesture(GestureOp::stays, 3, 20);
    listen_for(2);
    check(host.vr_pose(2) && second.vr_pose(2), "tracking before guest departure");
    third.close();
    listen_for(2);
    check(!host.vr_pose(2) && !second.vr_pose(2), "leaving removes tracking from host and other guest");
    const std::vector<GestureMessage> third_left{{2, GestureOp::stop, 0, 21}};
    check(heard[0] == third_left && heard[1] == third_left, "a guest that left dances nowhere any more");
    check(host.take_message() == "Player 3 left the session." && host.take_message().empty(), "the host hears exactly who left");
    check(host.others_here(), "one guest is still here");
    host.send_vr_pose(tracking);
    host.submit_local(30, {});
    host.send_gesture(GestureOp::stays, 3, 30);
    listen_for(1);
    check(second.vr_pose(0).has_value(), "tracking before host departure");
    host.close();
    listen_for(1);
    check(!second.vr_pose(0), "host departure removes tracking");
    check(heard[1] == std::vector<GestureMessage>{{0, GestureOp::stop, 0, 31}} && !second.others_here(), "nor does a host that left");
    second.close();
}

// A guest that names another slot than its own is not believed, and a message
// that is cut short ends its connection like any other damaged one.
void forged_gesture() {
    NetSession host;
    std::string error, status;
    check(host.host(port(), 2, 3, kHash, error, true), "the host listens (" + error + ")");
    const raw_socket guest = connect_raw(port());
    send_all(guest, guest_hello(kLanProtocol, online::kLanGame));
    for (int i = 0; i < 500 && !host.active(); ++i) {
        if (host.in_lobby()) host.lobby(host_start(), status, error);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(host.active(), "a guest by hand is in the session (" + error + ")");
    // Unknown optional messages, invalid poses and spoofed slots never
    // consume the real player's burst. A third simultaneous sample is dropped.
    Bytes bundle;
    const auto pose = [&](std::uint8_t slot, std::uint8_t mask, std::size_t size = 38) {
        std::vector<std::uint8_t> payload(size, 0);
        payload[0] = slot;
        payload[1] = mask;
        const auto packet = frame(kVrPose, payload);
        bundle.out.insert(bundle.out.end(), packet.begin(), packet.end());
    };
    for (const int slot : {0, 2, 3, 4, 255}) pose(std::uint8_t(slot), 7);
    pose(1, 7, 37);
    pose(1, 7, 39);
    pose(1, 2);
    pose(1, 1);
    pose(1, 3);
    pose(1, 7);
    send_all(guest, bundle.out);
    const auto gesture = [](std::uint8_t slot, std::uint8_t op, std::uint8_t id, std::uint64_t step) {
        Bytes b;
        b.out = {slot, op, id};
        b.u64(step);
        return frame(kGesture, b.out);
    };
    for (const int slot : {0, 2, 3, 4, 255}) send_all(guest, gesture(std::uint8_t(slot), 2, 3, 10));
    send_all(guest, gesture(1, 2, 3, 11));
    std::vector<GestureMessage> heard;
    for (int i = 0; i < 300 && heard.empty(); ++i) {
        host.poll();
        heard = host.take_gestures();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(heard == std::vector<GestureMessage>{{1, GestureOp::stays, 3, 11}}, "only the guest's own slot counts");
    const auto tracking = host.vr_pose(1);
    check(tracking && tracking->mask == 3 && !host.vr_pose(0) && !host.vr_pose(2),
          "malformed and excessive poses are ignored without closing the connection");
    send_all(guest, frame(kGesture, {1, 2, 3}));
    for (int i = 0; i < 300 && host.others_here(); ++i) {
        host.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    // No input frame ever arrived. Disconnecting releases slot 1 from the first step.
    check(!host.others_here() && host.take_gestures() == std::vector<GestureMessage>{{1, GestureOp::stop, 0, 1}},
          "a cut one ends the connection and delivers only the local stop");
    close_raw(guest);
    host.close();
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
        old_guest(50, "GDJEB2", "a 0.3.1 guest (LAN 50, before the simulation's repairs)");
        old_guest(51, "GDJEB2", "a 0.3.2 guest (LAN 51, before the gestures)");
        old_guest(52, "GDJEB2", "a development guest (LAN 52, before the play rules)");
        earlier_host(50);
        earlier_host(52);
        old_guest(53, "GDJEB2", "a 0.4.0 guest with an unversioned randomizer");
        earlier_host(53);
        old_guest(54, "GDJEB2", "a 0.5.1 guest without Ultimate or timed runs");
        earlier_host(54);
        old_guest(55, "GDJEB2", "a guest without the Undead Yard randomizer fix");
        earlier_host(55);
        old_guest(56, "GDJEB2", "a guest without the boat and train shortcuts");
        earlier_host(56);
        old_guest(57, "GDJEB2", "a guest without the 0.8.0 rules");
        earlier_host(57);
        same_build();
        nobody_hosting();
        host_cancels();
        guest_rejoins();
        gestures();
        forged_gesture();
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
