#pragma once

// The online account's achievements in a room (docs/SEAMLESS.md 11): a
// second AchievementTracker, with its own profile per account, counts this
// machine's player with the rules of the local tracker and reports to the
// server:
//
//   unlocks   an event achievement (story, bosses, challenges, techniques,
//             quests, together) goes out at once with POST
//             /achievements/unlock and the ranked context; stat and state
//             achievements are the server's (counters, the uploaded online
//             character) and are never reported;
//   stats     the profile's counters (kills, critical hits, Numemon, bosses,
//             defeats, play time) as deltas every 60 s with POST /stats, and
//             at once when a boss fell: the server sees in whose game and
//             with how many players when they arrive, and an exit after a
//             boss soon ends the group;
//   room      GET /rooms/{code} every 30 s: the room's members (Room Host,
//             Raid Night) and whether this account owns the room (the story
//             is the owner's: its challenges go only to the owner's machine).
//
// Only this machine's slot counts (never p1), and only live ticks the member
// plays itself: a catch-up replays without port events (Engine::set_replay),
// and the host calls observe() only while the session runs the member's own
// live ticks (solo or sealed), so story credits are "was there" credits of
// the instance it happened in. A report the server refuses for good is
// dropped; one it did not answer is tried again, and the open ones are kept
// in <profile>.pending for the next room.
#include "achievements.hpp"
#include "lexicon.hpp"
#include "online/achievement_api.hpp"

#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace dw4::game {

struct OnlineAchievementConfig {
    std::string room_code;
    bool owner_hint = false;            // this account opened the room (until GET /rooms answers)
    bool randomizer = false;            // the character's own run, before the first live step
    int protocol = 0;
    std::string client_version;
    int box = 1;                        // the box that is played, and its character's number (0: box 1's has none yet)
    std::int64_t character = 0;
    std::filesystem::path profile_file; // the account's cache (saves/online/<account>/achievements.dat); empty: memory only
    double stats_interval = 60.0;       // seconds between counter batches
    double room_interval = 30.0;        // seconds between room checks (0: none; the world has no room, set_world_facts)
    int max_in_flight = 4;              // unlock reports waiting for an answer at once
    std::int64_t saved_play_seconds = 0; // initial character clock, including sessions on another device
};

class OnlineAchievements {
public:
    OnlineAchievements(std::unique_ptr<online::achievements::RequestQueue> queue, OnlineAchievementConfig config);

    // The facts the host puts into the step (AchievementStep.story_owner, hosting, online_players).
    bool owner() const { return owner_; }
    int room_members() const { return room_members_; }
    // Round I1a (19.8.9): the world's facts from the session (the story's
    // owner: at home the own, in an instance the host; the instance's
    // players) instead of GET /rooms, which the world server answers 410.
    void set_world_facts(bool owner, int players) {
        owner_ = owner;
        room_members_ = players < 1 ? 1 : players;
    }
    // Account totals use the latest live context. Each event keeps the list of the step
    // that earned it, even after a world change or reconnect. The server decides the award.
    online::achievements::ReportContext report_context() const;
    // The engine's real cheat flags for the reports' context (God mode,
    // Infinite MP, One-hit; the EXP / damage rates), before every observe.
    void set_cheats(bool cheats, bool rebalanced) {
        cheats_ = cheats;
        rebalanced_ = rebalanced;
    }

    // One live step of this machine's member (after the local tracker, with
    // the same events). Returns the unlocks of the online tracker (all kinds;
    // only events are reported).
    std::vector<AchievementUnlock> observe(const AchievementStep& step, std::span<const engine::PortEvent> events, AchievementGate gate,
                                           bool randomizer, std::int64_t now_unix, double now);
    // The Digimon Lexicon's book of this account: the step's changes, the
    // same as this machine's own book takes (lexicon.hpp; also with none:
    // the first call writes the start values). They go out as "kinds" of the
    // next counter batch and count as sent once the answer names the field.
    // Returns the kinds the account has only now met.
    std::vector<int> count_lexicon(std::span<const LexiconChange> changes, std::int64_t now_unix);
    // Answers, the room check, the counter batch, retries. Every loop pass.
    void pass(double now);
    // Leaving the room (or the game): the last counter batch and the open
    // unlocks, waiting up to `seconds` for the answers; whatever is left
    // stays in <profile>.pending. Saves the profile.
    void flush(double now, double seconds);
    bool save();

    // Lines for the log, and with `toast` for the player too: an event the
    // server took ("Online achievement: <title>") and the entries only it can
    // count (AchievementOnline::online_only), from its answers to the counter
    // batches. Every other unlock has the local tracker's notice already; a
    // refusal is only logged.
    struct Notice {
        std::string text;
        bool toast = false;
    };
    std::vector<Notice> take_notices();
    // How many achievements the server added since the last call for what the
    // account had done before they existed.
    int take_caught_up() { return std::exchange(caught_up_, 0); }
    const AchievementTracker& tracker() const { return tracker_; }
    struct Pending {
        std::string code;
        online::achievements::Evidence evidence;
        double not_before = 0;
        int attempts = 0;
        std::int64_t character = 0; // who did it, whoever is played when it goes out (0: 0.3.2's, box 1's)
        bool randomizer = false;    // the character or the host was playing a randomizer run
        int story_retries = 0;      // separate from HTTP outages and retained across restarts
    };
    const std::deque<Pending>& pending() const { return pending_; }
    // Counters another character of the account left unsent: a batch of their own, with its number.
    struct OldStats {
        std::int64_t character = 0;
        std::map<std::string, std::int64_t> deltas;
        bool randomizer = false;
        double not_before = 0;
        int attempts = 0;
    };
    const std::deque<OldStats>& old_stats() const { return old_stats_; }
    std::size_t in_flight() const { return unlocks_in_flight_.size() + (stats_in_flight_ ? 1 : 0) + (room_in_flight_ ? 1 : 0); }

private:
    std::map<std::string, std::int64_t> counters() const; // the server's keys, cumulative
    std::map<std::string, std::int64_t> unsent() const;   // of them, what the server does not have
    void begin_character();
    void send_stats(double now);
    void send_old_stats(double now);
    void submit_unlocks(double now);
    void answer(std::uint64_t id, const online::HttpResponse& response, double now);
    void load_pending();
    bool save_pending() const;

    std::unique_ptr<online::achievements::RequestQueue> queue_;
    OnlineAchievementConfig config_;
    AchievementTracker tracker_;
    bool owner_;
    bool randomizer_;
    int room_members_ = 1;
    int instance_players_ = 1;
    int difficulty_ = 0;
    bool cheats_ = false;
    bool rebalanced_ = false;

    std::deque<Pending> pending_;
    std::map<std::uint64_t, Pending> unlocks_in_flight_;
    std::deque<OldStats> old_stats_;
    bool old_in_flight_ = false; // the batch in flight is old_stats_'s first
    std::optional<std::uint64_t> stats_in_flight_;
    std::map<std::string, std::int64_t> stats_sending_;
    std::map<int, LexiconReport> kinds_sending_;
    int stats_attempts_ = 0; // unanswered batches in a row that held a boss
    std::optional<std::uint64_t> room_in_flight_;
    double next_stats_ = 0, next_room_ = 0, next_save_ = 0;
    bool started_ = false;
    std::vector<Notice> notices_;
    int caught_up_ = 0;
};

} // namespace dw4::game
