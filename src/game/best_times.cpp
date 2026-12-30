#include "best_times.hpp"
#include "dw4/engine/difficulty.hpp"

#include "hud_results.hpp"
#include "presence_data.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <optional>
#include <tuple>
#include <utility>

namespace dw4::game {
namespace {

constexpr std::string_view kPrefix = "run.", kRandom = "random";
constexpr std::int64_t kTenth = 100; // milliseconds: what a time shows

struct Key {
    std::string_view dungeon;
    int difficulty = 0, players = 0, rules = 0;
    bool randomizer = false;
};

std::optional<Key> parse_key(std::string_view text) {
    if (!text.starts_with(kPrefix)) return std::nullopt;
    text.remove_prefix(kPrefix.size());
    std::vector<std::string_view> parts;
    for (;;) {
        const auto dot = text.find('.');
        parts.push_back(text.substr(0, dot));
        if (dot == std::string_view::npos) break;
        text.remove_prefix(dot + 1);
    }
    const auto number = [](std::string_view part, int& out) {
        const auto end = std::from_chars(part.data(), part.data() + part.size(), out);
        return end.ec == std::errc{} && end.ptr == part.data() + part.size();
    };
    Key key;
    if (parts.size() != 4 && !(parts.size() == 5 && parts[4] == kRandom)) return std::nullopt;
    if (!number(parts[1], key.difficulty) || !number(parts[2], key.players) || !parts[3].starts_with('v') || !number(parts[3].substr(1), key.rules))
        return std::nullopt;
    key.dungeon = parts[0];
    key.randomizer = parts.size() == 5;
    return key;
}

} // namespace

std::string best_time_key(std::string_view dungeon, int difficulty, int players, bool randomizer, int rules) {
    return std::string(kPrefix) + std::string(dungeon) + '.' + std::to_string(difficulty) + '.' + std::to_string(players) + ".v" + std::to_string(rules) +
           (randomizer ? "." + std::string(kRandom) : "");
}

std::int64_t best_time(const AchievementProfile& profile, const RunResult& result) {
    return profile.stat(best_time_key(result.dungeon, result.difficulty, result.members, result.randomizer, result.rules));
}

bool keep_best_time(AchievementProfile& profile, RunResult& result) {
    const auto time = std::max(kTenth, result.milliseconds / kTenth * kTenth);
    if (!result.ranked || result.dungeon.empty() || (result.rules != kOriginalRunRules && result.rules != kRunRules)) return false;
    const auto before = best_time(profile, result);
    if (!profile.record(best_time_key(result.dungeon, result.difficulty, result.members, result.randomizer, result.rules), time)) return false;
    result.new_best = time;
    result.best_before = before;
    return true;
}

std::vector<BestTimes> best_times(const AchievementProfile& profile, const std::deque<RunResult>& results, int active) {
    const auto areas = area_table();
    const auto of = [&](std::string_view dungeon) {
        return std::find_if(areas.begin(), areas.end(), [&](const AreaInfo& area) { return area.dungeon && dungeon == area.dungeon; });
    };
    std::vector<std::pair<std::tuple<bool, int, std::ptrdiff_t, bool, int>, BestTimes>> lines;
    for (auto stat = profile.stats.lower_bound(std::string(kPrefix)); stat != profile.stats.end() && stat->first.starts_with(kPrefix); ++stat) {
        const auto key = parse_key(stat->first);
        if (!key || (key->rules != kOriginalRunRules && key->rules != kRunRules)) continue;
        if (key->difficulty < 0 || key->difficulty > engine::kMaxDifficulty || key->players < 1 || key->players > 4 || stat->second <= 0) continue;
        const auto area = of(key->dungeon);
        if (area == areas.end()) continue;
        const std::tuple order{key->rules != active, key->rules, area - areas.begin(), key->randomizer, key->difficulty};
        auto line = std::find_if(lines.begin(), lines.end(), [&](const auto& entry) { return entry.first == order; });
        if (line == lines.end()) {
            BestTimes fresh;
            fresh.rules = key->rules;
            fresh.dungeon = key->dungeon;
            fresh.place = area->place;
            // (The final behind a tower stands among the areas with the tower's key.)
            for (const auto& other : areas)
                if (other.dungeon && key->dungeon == other.dungeon && fresh.place != other.place) fresh.end = other.place;
            fresh.difficulty = key->difficulty;
            fresh.randomizer = key->randomizer;
            line = lines.insert(lines.end(), {order, std::move(fresh)});
        }
        const auto place = std::size_t(key->players - 1);
        line->second.times[place] = stat->second;
        line->second.fresh[place] = std::any_of(results.begin(), results.end(), [&](const RunResult& result) {
            return result.new_best > 0 && result.dungeon == key->dungeon && result.difficulty == key->difficulty && result.members == key->players &&
                   result.randomizer == key->randomizer && result.rules == key->rules;
        });
    }
    std::sort(lines.begin(), lines.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<BestTimes> out;
    for (auto& line : lines) out.push_back(std::move(line.second));
    return out;
}

std::vector<BestTimes> best_times_shown(const AchievementTracker* achievements, const RunTracker* tracker) {
    const auto& results = results_shown(tracker);
    const int active = tracker ? tracker->active_rules() : kRunRules;
#ifdef DW4_ONLINE_DEV
    if (const char* preview = std::getenv("DW4_RESULTS_PREVIEW"); preview && *preview) {
        static const AchievementProfile invented = [] {
            AchievementProfile profile;
            const auto add = [&](const char* dungeon, int difficulty, std::array<std::int64_t, 4> times, bool randomizer = false) {
                for (int i = 0; i < 4; ++i) profile.record(best_time_key(dungeon, difficulty, i + 1, randomizer), times[std::size_t(i)]);
            };
            add("dng101", 0, {451000, 362700, 0, 292300});
            add("dng101", 2, {5071900, 0, 3892300, 0});
            add("dng102", 0, {768900, 555200, 0, 0});
            add("dng102", 0, {0, 702400, 0, 0}, true);
            add("dng103", 1, {0, 1902100, 0, 1534800});
            add("dng204", 0, {1100400, 0, 0, 0});
            add("dng206", 0, {0, 902100, 0, 0});
            add("dngq1", 0, {309000, 0, 0, 0});
            return profile;
        }();
        return best_times(invented, results, active);
    }
#endif
    return achievements ? best_times(achievements->profile(), results, active) : std::vector<BestTimes>{};
}

std::string best_times_line_text(const BestTimes& line) {
    std::string text = difficulty_name(line.difficulty);
    if (!line.end.empty()) text += ", with " + line.end;
    if (line.randomizer) text += ", randomizer";
    return text;
}

std::string best_times_text(const BestTimes& line, int players) {
    const auto time = players >= 1 && players <= 4 ? line.times[std::size_t(players - 1)] : 0;
    return time > 0 ? results_time_text(line.dungeon, time) : "-";
}

const char* best_times_column(int players) {
    static constexpr std::array names{"Alone", "2 players", "3 players", "4 players"};
    return names[std::size_t(std::clamp(players, 1, 4) - 1)];
}

std::string best_time_note(const RunResult& result) {
    if (result.new_best <= 0) return {};
    if (result.best_before <= 0) return "New best time: the first one of this kind.";
    return "New best time: " + results_time_text(result.dungeon, result.best_before - result.new_best) + " faster than before (" +
           results_time_text(result.dungeon, result.best_before) + ").";
}

} // namespace dw4::game
