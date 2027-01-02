#pragma once

// Online co-op: lockstep sessions over TCP. The host and up to three guests
// run the same deterministic simulation from the same start; every step
// waits until the controller input of all players for that step has
// arrived. Local input is sent `delay` steps ahead, the host relays every
// player's input to the others, guests report state fingerprints so a
// desync shows. The memory cards are shared: the host's Card A and the first
// guest's Card A (as Card B) are copied to every machine at the start and
// written back to their owners when the session ends.
#include "dw4/pad.hpp"
#include "dw4/engine/randomizer_options.hpp"
#include "dw4/engine/gear_set.hpp"
#include "gesture_table.hpp"
#include "vr_pose.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game {

struct CardFile {
    std::string name;
    std::vector<std::uint8_t> bytes;
};

struct CardGear {
    bool enabled{};
    std::map<std::uint32_t, engine::gear::FormSets> sets;
    bool operator==(const CardGear&) const = default;
};

struct SessionStart {
    int players{};            // joined machines (host included)
    int delay{};              // input delay in steps
    std::string stage;        // the stage both start with
    std::uint8_t cheats{};    // bit 0 god, 1 infinite MP, 2 one hit
    int exp_rate = 100, damage_dealt = 100, damage_taken = 100; // rebalancing
    engine::randomizer::Run randomizer;                         // the host's whole run
    bool fast_loading{};                                        // PC fast loading (Cheats::fast_loading)
    std::uint8_t play_rules{};                                  // the host's play rules (Cheats::play_rules)
    std::vector<CardFile> card_a, card_b;
    CardGear gear_a, gear_b;
    std::array<bool, 4> use_gear{};
};

class NetSession {
public:
    enum class Role { offline, host, guest };
    NetSession();
    ~NetSession();
    NetSession(const NetSession&) = delete;
    NetSession& operator=(const NetSession&) = delete;

    // Host: listen and wait for players - 1 guests. Guest: connect and say
    // hello with this machine's Card A files; the connect runs on without
    // blocking (lobby() says "Connecting to ..." and, when it fails, that
    // nobody hosts or answers there). Errors are the players' texts.
    // loopback: listen on 127.0.0.1 only (test runs; no firewall prompt).
    bool host(int port, int players, int delay, std::uint64_t data_hash, std::string& error, bool loopback = false);
    bool join(const std::string& address, int port, std::uint64_t data_hash, std::vector<CardFile> card_a, std::string& error, const CardGear& gear = {});
    // Lobby: accept / handshake until the session starts. The host passes
    // what the start message carries (its stage, cheats and Card A).
    // Returns true once started; `status` describes the wait.
    bool lobby(const SessionStart& host_start, std::string& status, std::string& error);
    const SessionStart& start() const { return start_; }
    // A card can be called several times without closing the session.
    // Every machine has observed this same digivolution. Reuse its references
    // on the next call instead of reverting to the initial START message.
    void remember_gear(int slot, std::uint32_t id, const engine::gear::FormSets& sets) {
        if (!id || slot < 0 || slot >= 4 || !start_.use_gear[std::size_t(slot)]) return;
        for (auto* gear : {&start_.gear_a, &start_.gear_b}) {
            if (auto item = gear->sets.find(id); item != gear->sets.end()) {
                item->second = sets;
                return;
            }
        }
        // A new character is unknown to the initial card. Only the two
        // players supplying cards can persist a previously unseen slot.
        if (slot > 1) return;
        auto& card = (slot ? start_.gear_b : start_.gear_a).sets;
        if (card.size() < 4) card.emplace(id, sets);
    }

    // Ends the session (or the lobby): sockets close, the game plays on alone.
    void close();
    bool in_lobby() const { return role_ != Role::offline && !started_; }
    Role role() const { return role_; }
    bool active() const { return role_ != Role::offline && started_; }
    int local_slot() const { return slot_; }
    bool slot_joined(int slot) const;
    // Another machine still plays along.
    bool others_here() const;

    // Input for a step (engine frame numbers, 1 = the first step).
    void submit_local(std::uint64_t frame, const PadSample& sample);
    bool ready(std::uint64_t frame) const;
    std::array<PadSample, 4> take(std::uint64_t frame);
    // The slots that still play in that step (a bit each), once somebody has
    // left; none while everybody who started does. The same on every machine
    // that stays, until the host leaves.
    std::optional<std::uint8_t> playing_after_leave(std::uint64_t frame) const;
    // Network I/O; call every loop and while waiting.
    void poll();
    // The own player's gesture at a step (counted as the input's frames), for
    // the others' pictures; and what the others told since the last call. The
    // host passes a guest's on. Drawing only: no step waits for one, and none
    // is in a fingerprint.
    void send_gesture(GestureOp op, int id, std::uint64_t frame);
    std::vector<GestureMessage> take_gestures();
    // Optional headset and grip movement for the other players' pictures.
    // Absent, withdrawn or stale tracking returns the native animation.
    void send_vr_pose(const VrPose& pose);
    std::optional<VrPose> vr_pose(int slot) const;
    // State checks every few steps; a mismatch is reported once.
    void report_fingerprint(std::uint64_t frame, std::uint64_t value);
    std::optional<std::uint64_t> desync() const { return desync_; }
    std::string take_message(); // joins, leaves, desyncs for the screen

private:
    struct Peer;
    void send(Peer& peer, std::uint8_t type, const std::vector<std::uint8_t>& payload);
    void broadcast(std::uint8_t type, const std::vector<std::uint8_t>& payload, int except_slot = -1);
    void handle(Peer& peer, std::uint8_t type, const std::vector<std::uint8_t>& payload);
    void store_input(int slot, std::uint64_t frame, const PadSample& sample);
    void drop_peer(Peer& peer);
    void gone_from(int slot, std::uint64_t frame);

    Role role_ = Role::offline;
    bool started_{};
    int slot_{};
    int players_wanted_{};
    int delay_{};
    std::uint64_t data_hash_{};
    std::vector<CardFile> card_a_;
    std::intptr_t listener_ = -1;
    std::vector<std::unique_ptr<Peer>> peers_;
    SessionStart start_;
    std::array<bool, 4> joined_{};
    std::array<std::uint64_t, 4> left_from_{}; // frame from which a slot is gone (0 none)
    std::map<std::uint64_t, std::array<std::optional<PadSample>, 4>> inputs_;
    std::vector<GestureMessage> gestures_; // the others', not taken yet
    struct PoseStream {
        VrPoseTrack track;
        double next{};
        bool visible{};
        bool allow(bool present, double now);
    };
    std::array<PoseStream, 4> poses_{}; // local slot is rate-limited too, never echoed
    std::map<std::uint64_t, std::uint64_t> fingerprints_; // host: own values
    std::map<std::uint64_t, std::uint64_t> pending_fingerprints_;
    std::optional<std::uint64_t> desync_;
    std::deque<std::string> messages_;
    std::string refused_note_; // host: the last guest refused for its LAN protocol (the lobby's status names it)
    std::string target_;        // guest: "host:port" as joined (the lobby's texts)
    std::string connect_error_; // guest: the connect failed (refused, nobody answered)
};

// This machine's IPv4 addresses to tell the guests (the LAN page while
// hosting): the network adapters that are up, without loopback and
// link-local addresses; on Windows only those with a gateway when one has
// one, elsewhere only the LAN interfaces' (lan_interface) when one is up.
// At most four.
std::vector<std::string> local_addresses();
// An interface name (getifaddrs: Linux, Android) of the local network: Wi-Fi,
// Ethernet, a hotspot, a bridge, USB tethering; not mobile data or a VPN.
bool lan_interface(std::string_view name);

} // namespace dw4::game
