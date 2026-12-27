#pragma once

// The results after a boss or a dungeon: who took how much HP, defeated how
// many and hit how hard, and how long it took. RunTracker counts them from
// the engine's observe-only events (engine/port_events.hpp) step by step; it
// knows no engine, so it is tested alone (run_step.hpp reads the engine).
// RunResult is all the panel (hud_results.hpp) and F1 > Achievements >
// Results show; the Boss Rush and the weekly challenge will fill the same.
//
// A run belongs to a dungeon key of presence_data.hpp: all its floors, and
// for a tower the final behind it. It starts with the first live step in a
// stage of the key and ends with the last blow on the last boss before
// boss_defeated, or with quest_done (quests 3 and 6); quests 2 and 5 never
// end. A way through the town or the field interrupts it, as it does the
// original's own visit (the opened doors stay open): its time stands still
// there. Another dungeon, the title, a loaded save state or the way along into
// a dungeon somebody else has begun end it without a result. Numbers belong to
// a member, not to a slot.
//
// Online whoever comes to a later floor after the others has missed steps of the
// group: from the last step before the way there until the JOIN they count too.
//
// The own row is always right: what this machine's players do, it simulates.
// (A catch-up runs without events, but only over ticks the own player did
// not play: a lost link, an own join, a resync. It stays in its visit: the
// step number jumps, and that is how it is told.) Another member's row is right only if
// that member was in every step of the run here.
#include "dw4/engine/port_events.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game {

// Profile keys keep these numbers across versions. A run uses the rules
// latched on its first live step, even if a later floor uses different ones.
inline constexpr int kOriginalRunRules = 1;
inline constexpr int kRunRules = 2;

// ---- A result

struct RunRow {
    std::string name;     // ASCII, as the member's name tag has it
    int slot = -1;        // the HUD's player 0..3 (its colour); rows stand in this order
    bool own = false;     // played on this machine
    // This machine saw every step of the member's run. Without it the numbers
    // are 0 and the row shows "-": it is never dropped and never half true.
    bool counted = false;
    std::int64_t damage{}, defeated{}, best_hit{};
    std::uint64_t id = 0; // who it is (RunMember::id)
    bool late = false;    // its own machine came later than the run (joined_later says when that shows)
    bool told = false;    // the numbers are its own machine's (take_totals)
    std::array<std::int64_t, 3> held{}; // told by a member who came later than the run, not shown yet: damage, defeated, best hit (take_totals)
    bool operator==(const RunRow&) const = default;
};

enum class RunStart : std::uint8_t {
    from_start,
    since_joined,   // "Since you joined": this machine came later than the run
    not_from_start, // "Not from the start": the visit was an old one
};

// When the panel may open.
enum class RunMoment : std::uint8_t {
    cheer,         // a dungeon's boss, a final: with the figures' cheer
    after_message, // a quest's boss: after its message window, with the control back
    lobby,         // the quests that end on the way out: in the lobby
};

struct RunResult {
    std::uint32_t serial = 0; // 1, 2, ... since the program started
    std::string dungeon;      // presence_data's key ("dng101", "zone_x", "dngq1")
    std::string title;        // the place it ended in ("Humid Cave")
    int difficulty = 0;       // 0..2
    int members = 1;          // the most players at once
    RunStart start = RunStart::from_start;
    RunMoment moment = RunMoment::cheer;
    std::int64_t milliseconds = 0;
    std::vector<RunRow> rows; // 1..4
    // For the best times of this device (best_times.hpp). `ranked`: the time
    // may be one: a run from the start that never left the dungeon, without
    // cheats, rebalancing, a bot or an administrator's help.
    bool ranked = false;
    int rules = kRunRules;
    bool randomizer = false;      // played with the randomizer: a list of its own
    std::int64_t new_best = 0;    // the best time it set (milliseconds), 0: none
    std::int64_t best_before = 0; // the one of before, 0: none
};

// "joined later" belongs behind the row's name: the table is a whole run's, or
// that of a visit that was an old one already, and this member came after it began.
bool joined_later(const RunResult& result, const RunRow& row);

// The rows whose number is the best of its column (bit: the row's index),
// all of them when several have it. 0: nothing is marked, because there is
// only one row, a row without numbers, or nobody has any.
struct RunBest {
    std::uint8_t damage{}, defeated{}, best_hit{};
};
RunBest run_best(const RunResult& result);
// "Since you joined", "Not from the start", "" for a whole run.
const char* run_start_text(RunStart start);
// "4:52.3", "1:04:52.3"; and a number with its thousands ("12,345").
std::string run_time_text(std::int64_t milliseconds);
std::string run_number_text(std::int64_t value);

// A member's own count of a run. Every machine counts its own player right
// (above), so the members of a group may tell each other their rows (online:
// the message RUN_TOTALS) and all see the same table. Only for the picture:
// never for the best times of the machine that receives it.
struct RunTotals {
    std::uint64_t member{};  // RunRow::id
    std::string dungeon;     // RunResult::dungeon
    std::int64_t steps{};    // the sender's clock, in steps of 59.94 a second
    bool from_start{};       // RunStart::from_start
    int members = 1;
    std::int64_t damage{}, defeated{}, best_hit{};
    bool operator==(const RunTotals&) const = default;
};
// What this machine tells the others of a result; nullopt unless exactly one player is its own.
std::optional<RunTotals> own_totals(const RunResult& result);
// Another member's totals take the place of what was counted for them here,
// and the longest clock is the group's. From a member who was there from the
// start a machine that joined later gets the whole time: the table is that
// run's then, the own row the one that joined later (joined_later), and what
// was counted here for a member who tells nothing is not enough any more: "-".
// Until such a member tells, "since you joined" stays what was counted here since
// then, the time as well: the others' own numbers wait in RunRow::held.
// False, and nothing changes: another
// dungeon's, or nobody's here but the own player's. RunTracker::update and
// HudResults::refresh then show the result.
bool take_totals(RunResult& result, const RunTotals& totals);

// ---- Counting

struct RunMember {
    bool present = false;
    std::uint64_t id = 0; // who it is: online the member's id, else the slot + 1; 0: not named yet (its slot tells it)
    std::string name;
    bool own = false;     // plays on this machine
    bool here = false;    // in the stage this machine simulates
};

struct RunStep {
    std::string stage;
    std::uint64_t visit{}; // changes with every stage load
    // The engine's own step number: a jump inside a visit is a time nobody
    // here counted (online, a catch-up runs without events).
    std::uint64_t tick{};
    bool live{};           // gameplay: no load, a picture, not a menu stage
    int difficulty{};
    std::array<RunMember, 4> members{};
    std::uint64_t story{}; // whose story the stage belongs to (online: its owner's key, 0 while the session goes on to the next; offline 0)
    bool late{};           // online: this machine came after the visit's first tick
    std::int64_t late_tick{}; // `late`: the visit's tick it came at (the group had played so many steps by then)
    double now{};          // a steady clock's seconds
    bool clean{};          // the visit's flags 100..299 are as its first floor's start script leaves them
    std::int64_t quest_seconds = -1; // the first side quest's own clock (COUNTER 0), -1: none
    bool state_loaded{};   // a save state was loaded in this stage
    bool assisted{};       // cheats, rebalancing or a bot in this stage (achievements.hpp, AchievementGate)
    bool randomizer{};
    int rules = kOriginalRunRules;
    std::vector<std::uint32_t> staff_ops{}; // what administrators did for the players here so far (the ids; almost always none)
    bool silent{};         // a timed run of its own fills the panel (a later release)
};

class RunTracker {
public:
    // One step and its events; a result when the run ended in it.
    std::optional<RunResult> observe(const RunStep& step, std::span<const engine::PortEvent> events);
    // Every result since the program started, the newest first (at most kKept).
    static constexpr std::size_t kKept = 50;
    const std::deque<RunResult>& results() const { return results_; }
    int active_rules() const { return active_rules_; }
    const RunResult* find(std::uint32_t serial) const;
    // A kept result with more in it (the best time, another member's totals), by its serial.
    bool update(const RunResult& result);

private:
    struct Total {
        std::uint64_t id{};
        std::string name;
        int slot{};
        bool own{};
        bool whole{}; // every step of it was seen here (the own one's always)
        bool there{}; // in the last step
        std::int64_t damage{}, defeated{}, best_hit{};
    };
    struct Run {
        std::string dungeon;
        RunStart start{};
        std::uint64_t story{}, first_visit{};
        std::int64_t steps{};
        int members{};
        bool left{}; // it was in the town or the field meanwhile
        bool assisted{}, randomizer{}, changed_rules{};
        int rules = kOriginalRunRules;
        std::vector<std::uint32_t> staff_ops; // those known, from its first step on
        std::vector<Total> totals;
    };
    void begin(const RunStep& step, std::string_view dungeon, bool fresh);
    void roster(const RunStep& step, bool first, bool missed);
    void conditions(const RunStep& step);
    void hit(const RunStep& step, const engine::PortEvent& event);
    void finish(const RunStep& step, const Run& run, RunMoment moment);
    RunResult keep(RunResult result);

    int active_rules_ = kRunRules;
    std::optional<Run> run_;
    std::map<std::string, Run> blows_; // this visit's: the run as the last blow on an enemy ("blosso") left it
    std::uint64_t visit_{}, tick_{};
    double live_at_{};     // RunStep::now of the last live step
    bool counted_ = false; // a live step of this visit was seen
    bool over_ = false;    // this visit had its result
    std::string inside_;   // the dungeon of the last live step, "" in the town and the field
    // The first side quest's own clock runs on until its end script stops it,
    // a second after the event: the result waits, so that both clocks agree.
    std::optional<RunResult> waiting_;
    int waited_{};
    std::deque<RunResult> results_;
    std::uint32_t serial_ = 0;
};

} // namespace dw4::game
