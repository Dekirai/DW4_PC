// The best times on this device (src/game/best_times.hpp): which runs set one,
// their lines in the profile, and the list of both menus.
#include "best_times.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::game;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

RunResult result_of(const char* dungeon, std::int64_t milliseconds, int difficulty = 0, int members = 1) {
    RunResult result;
    result.dungeon = dungeon;
    result.difficulty = difficulty;
    result.members = members;
    result.milliseconds = milliseconds;
    result.ranked = true;
    result.rules = kOriginalRunRules;
    return result;
}

void kept() {
    AchievementProfile profile;
    auto first = result_of("dng101", 304'749);
    check(keep_best_time(profile, first) && first.new_best == 304'700 && first.best_before == 0, "the first one is a best time, as it is shown");
    check(profile.stats.size() == 1 && profile.stat("run.dng101.0.1.v1") == 304'700, "its line");
    check(best_time_note(first) == "New best time: the first one of this kind.", "nothing to compare it with");
    auto slower = result_of("dng101", 304'800);
    check(!keep_best_time(profile, slower) && !slower.new_best && best_time_note(slower).empty(), "a slower one is none");
    auto same = result_of("dng101", 304'701);
    check(!keep_best_time(profile, same) && !same.new_best, "the same tenth of a second is none");
    auto faster = result_of("dng101", 292'349);
    check(keep_best_time(profile, faster) && faster.new_best == 292'300 && faster.best_before == 304'700 && best_time(profile, faster) == 292'300, "a faster one");
    check(best_time_note(faster) == "New best time: 0:12.4 faster than before (5:04.7).", best_time_note(faster));

    // Difficulty, players and the randomizer each have their own.
    auto hard = result_of("dng101", 900'000, 1), two = result_of("dng101", 900'000, 0, 2), random = result_of("dng101", 900'000);
    random.randomizer = true;
    check(keep_best_time(profile, hard) && keep_best_time(profile, two) && keep_best_time(profile, random), "other kinds of run");
    check(profile.stat("run.dng101.1.1.v1") == 900'000 && profile.stat("run.dng101.0.2.v1") == 900'000 && profile.stat("run.dng101.0.1.v1.random") == 900'000 &&
              profile.stat("run.dng101.0.1.v1") == 292'300,
          "each in its own line");
    // A run that does not count leaves the profile as it is.
    auto helped = result_of("dng101", 1000);
    helped.ranked = false;
    const auto text = profile.serialize();
    check(!keep_best_time(profile, helped) && !helped.new_best && profile.serialize() == text, "a run that does not count");
    // The first side quest's own clock counts whole seconds.
    auto quest = result_of("dngq1", 309'000);
    keep_best_time(profile, quest);
    quest = result_of("dngq1", 297'000);
    check(keep_best_time(profile, quest) && best_time_note(quest) == "New best time: 0:12 faster than before (5:09).", best_time_note(quest));
}

// The rules' number: the next rules begin a list of their own, and neither
// they nor an older game lose a line of the other.
void rules() {
    check(kOriginalRunRules == 1 && kRunRules == 2 && best_time_key("dng206", 2, 4, false, kOriginalRunRules) == "run.dng206.2.4.v1" &&
              best_time_key("dng206", 2, 4, true) == "run.dng206.2.4.v2.random",
          "the names of the lines");
    check(profile_rule(best_time_key("dng206", 2, 4, true)) == ProfileRule::lowest, "the profile keeps the lowest of them");
    const std::string file = "DW4PROFILE 1\nstat kills 5\nstat run.dng101.0.1.v1 292300\nstat run.dng101.0.1.v1.random 400000\nstat run.dng101.0.1.v2 100000\n"
                             "stat run.dng101.4.1.v1 700000\nstat run.dng999.0.1.v1 700000\nstat run.later.kind 7\nstat rush.first.0.1 8\nend\n";
    auto profile = AchievementProfile::parse(file);
    check(profile && profile->serialize() == file, "a file with lines this version does not show comes back as it was");
    const auto lines = best_times(*profile);
    check(lines.size() == 3 && lines[0].rules == kRunRules && lines[0].times[0] == 100'000 && lines[1].rules == kOriginalRunRules &&
              lines[1].times[0] == 292'300 && !lines[1].randomizer && lines[2].times[0] == 400'000 && lines[2].randomizer,
          "the active rules first, then the original times");
    auto slower = result_of("dng101", 200'000);
    check(keep_best_time(*profile, slower) && slower.best_before == 292'300 && profile->stat("run.dng101.0.1.v2") == 100'000,
          "another rules' time is neither compared nor touched");
    auto modern = result_of("dng101", 91'000);
    modern.rules = kRunRules;
    check(keep_best_time(*profile, modern) && modern.best_before == 100'000 && best_time(*profile, slower) == 200'000,
          "the new fights never replace an original record");
    const auto original = best_times(*profile, {modern}, kOriginalRunRules);
    check(original.size() == 3 && original.front().rules == kOriginalRunRules && !original.front().fresh[0] && original.back().fresh[0],
          "only the right list highlights the new time, including in the original mode");
    check(std::string(best_times_group(kOriginalRunRules)) == "Original rules" && std::string(best_times_group(kRunRules)) == "New fight rules",
          "each group names the rules");
    auto ultimate = result_of("dng101", 700'000, 3);
    ultimate.rules = kRunRules;
    check(keep_best_time(*profile, ultimate) && best_time(*profile, modern) == 91'000, "Ultimate keeps its own time");
    auto shuffled = ultimate;
    shuffled.randomizer = true;
    shuffled.milliseconds = 600'000;
    check(keep_best_time(*profile, shuffled) && best_time(*profile, shuffled) == 600'000 && best_time(*profile, ultimate) == 700'000,
          "an Ultimate Randomizer time cannot replace the standard one");
    const auto expanded = best_times(*profile);
    check(expanded.size() == 5 && best_times_line_text(expanded[1]) == "Ultimate" && expanded[1].times[0] == 700'000,
          "Ultimate appears after Normal for the active fight rules");
    AchievementProfile broken;
    broken.stats["run.dng101.0.1.v3"] = 1000;
    for (const char* key : {"run.", "run.dng101", "run.dng101.0.1", "run.dng101.0.1.1", "run.dng101.0.1.v", "run.dng101.0.1.v1x", "run.dng101.x.1.v1",
                            "run.dng101.0.0.v1", "run.dng101.0.5.v1", "run.dng101.-1.1.v1", "run.dng101.0.1.v1.other", "run.dng101.0.1.v1.random.x"})
        broken.stats[key] = 1000;
    broken.stats["run.dng101.0.1.v1"] = 0;
    check(best_times(broken).empty(), "what is no best time is not shown");
}

void list() {
    check(best_times(AchievementProfile{}).empty() && best_times_shown(nullptr, nullptr).empty(), "no best times yet");
    AchievementProfile profile;
    std::deque<RunResult> results;
    const auto play = [&](RunResult result) {
        keep_best_time(profile, result);
        results.push_front(result);
    };
    profile.stats["run.dng101.0.2.v1"] = 362'700; // (an earlier day's)
    play(result_of("dngq1", 309'000));
    play(result_of("dng206", 902'100, 0, 2));
    play(result_of("dng101", 451'000));
    auto random = result_of("dng101", 500'000);
    random.randomizer = true;
    play(random);
    play(result_of("dng101", 5'071'900, 2));
    play(result_of("zone_x", 600'000));
    const auto lines = best_times(profile, results);
    std::string order;
    for (const auto& line : lines) order += line.place + " - " + best_times_line_text(line) + "\n";
    check(order == "Humid Cave - Normal\nHumid Cave - Very Hard\nHumid Cave - Normal, randomizer\nVirus Lab - Normal, with Demon Shift\nZone X - Normal\n"
                   "Barbarian Cave - Normal\n",
          order);
    check(best_times_text(lines[0], 1) == "7:31.0" && best_times_text(lines[0], 2) == "6:02.7" && best_times_text(lines[0], 3) == "-" &&
              best_times_text(lines[1], 1) == "1:24:31.9" && best_times_text(lines[5], 1) == "5:09" && best_times_text(lines[0], 5) == "-",
          "its times");
    check(lines[0].fresh[0] && !lines[0].fresh[1] && !lines[0].fresh[2], "the new ones are marked");
    check(std::string(best_times_column(1)) == "Alone" && std::string(best_times_column(4)) == "4 players", "the columns");
}

} // namespace

int main() {
    try {
        kept();
        rules();
        list();
        std::cout << "best_times: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "best_times: " << error.what() << '\n';
        return 1;
    }
}
