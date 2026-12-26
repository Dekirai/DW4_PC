#pragma once

// The best times on this device: the fastest whole run through a dungeon, for
// each difficulty and each number of players (the most at once), runs with
// the randomizer apart. RunResult::ranked says which runs may be one.
//
// They live in the profile file as counters every version since 0.2.9 keeps
// and writes back unread:
//   stat run.<dungeon>.<difficulty>.<players>.v<rules>[.random] <milliseconds>
// They stay on this device: never in the online account, never in POST /stats.
#include "achievements.hpp"
#include "run_tracker.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game {

// The rules a time was fought under. A release that changes the fights counts
// one up: its list begins empty, and the times of before stay in the file
// under their own number.
inline constexpr int kRunRules = 1;

std::string best_time_key(std::string_view dungeon, int difficulty, int players, bool randomizer, int rules = kRunRules);
// The best time of a result's kind, 0: none yet.
std::int64_t best_time(const AchievementProfile& profile, const RunResult& result);
// Keeps a ranked result's time if none is better and says so in the result
// (new_best, best_before). Times count as they are shown: the same tenth of a
// second is no new best. True when the profile changed (it needs saving).
bool keep_best_time(AchievementProfile& profile, RunResult& result);

// A line of the list: one dungeon on one difficulty.
struct BestTimes {
    std::string dungeon; // presence_data's key
    std::string place;   // "Humid Cave"; a tower by its own name
    std::string end;     // where a tower's run ends ("Apokarimon Space"), "" elsewhere
    int difficulty = 0;
    bool randomizer = false;
    std::array<std::int64_t, 4> times{}; // for 1..4 players, 0: none
    std::array<bool, 4> fresh{};         // set since the program started
};
// In the order of the areas, then by difficulty, the randomizer's last.
// Only this version's rules; what it cannot read stays in the file unshown.
std::vector<BestTimes> best_times(const AchievementProfile& profile, const std::deque<RunResult>& results = {});
// The same for the menus (`achievements`: this device's profile); invented
// ones beside the invented results of DW4_RESULTS_PREVIEW.
std::vector<BestTimes> best_times_shown(const AchievementTracker* achievements, const RunTracker* tracker);

// "Normal", "Hard, with Apokarimon Space", "Normal, randomizer".
std::string best_times_line_text(const BestTimes& line);
// A line's time ("4:52.3"; the first side quest's clock "5:09"), "-" for none.
std::string best_times_text(const BestTimes& line, int players);
// "Alone", "2 players", ...
const char* best_times_column(int players);
// "New best time: 0:12.4 faster than before (5:04.7).", "" for a result that is none.
std::string best_time_note(const RunResult& result);
inline constexpr const char* kBestTimesAbout = "Whole runs from the first floor to the end. A way out of the dungeon, a loaded save state, cheats "
                                               "or an administrator's help do not count.";
inline constexpr const char* kNoBestTimes = "No best times yet. Play a dungeon from its first floor to its end without leaving it.";

} // namespace dw4::game
