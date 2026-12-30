// What the menus and the notices show of the local achievements
// (src/game/achievement_view.hpp): the totals without the online entries and
// without unlocks of a newer game, hidden entries, the online entries at the
// end of their group, the counts with separators, and one notice for many
// unlocks.
#include "achievement_view.hpp"

#include <algorithm>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::game;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

const AchievementLine* find_line(const std::vector<AchievementLine>& lines, std::string_view id) {
    for (const auto& line : lines)
        if (line.id == id) return &line;
    return nullptr;
}

AchievementLine line_of(const AchievementProfile& profile, const char* id) {
    const auto* def = find_achievement(id);
    check(def != nullptr, std::string("in the list: ") + id);
    const auto lines = achievement_lines(profile, def->category);
    const auto* line = find_line(lines, id);
    check(line != nullptr, std::string("shown: ") + id);
    return *line;
}

void numbers() {
    check(grouped_number(0) == "0" && grouped_number(999) == "999" && grouped_number(1000) == "1,000", "up to a thousand");
    check(grouped_number(12345) == "12,345" && grouped_number(1000000) == "1,000,000" && grouped_number(-1234567) == "-1,234,567", "separators");
    check(achievement_date(1761700000) == "2025-10-29" && achievement_date(0) == "1970-01-01", "dates");
}

void totals() {
    AchievementProfile profile;
    const auto empty = achievement_count(profile);
    std::size_t online = 0;
    for (const auto& entry : achievement_online_list()) online += entry.online_only && !entry.local_result ? 1 : 0;
    check(online > 0 && empty.done == 0 && empty.total == achievement_list().size() - online, "the total leaves the online entries out");
    // Everything this machine can unlock, and the lines of a newer game, of an older one and of the server: exactly the total.
    for (const auto& def : achievement_list()) profile.unlocked[def.id] = 1;
    profile.unlocked["from_a_newer_game"] = 1;
    profile.unlocked_randomizer["from_a_newer_game"] = 1;
    profile.unlocked["lv_999"] = 1; // retired
    profile.unlocked_randomizer["lv_999"] = 1;
    profile.unlocked_randomizer["boss_first"] = 1;
    const auto all = achievement_count(profile);
    check(all.done == all.total && all.total == empty.total, "never more than the total");
    check(achievement_randomizer_count(profile) == 1, "only known entries of randomizer runs");
    std::size_t total = 0;
    for (int category = 0; category <= int(AchievementCategory::multiplayer); ++category) {
        const auto count = achievement_count(profile, AchievementCategory(category));
        check(count.total > 0 && count.done == count.total, "every group has something to unlock here");
        check(*achievement_category_name(AchievementCategory(category)) != '\0', "every group has a name");
        total += count.total;
    }
    check(total == all.total, "the groups add up");
}

void lines() {
    // Every entry once, the online ones last in their group.
    const AchievementProfile fresh;
    std::set<std::string> seen;
    for (int category = 0; category <= int(AchievementCategory::multiplayer); ++category) {
        bool online = false;
        for (const auto& line : achievement_lines(fresh, AchievementCategory(category))) {
            check(seen.insert(line.id).second, std::string("once: ") + line.id);
            check(line.online || !online, std::string("the online entries stand last: ") + line.id);
            online |= line.online;
            check(!line.unlocked && !line.right.empty(), "nothing unlocked yet, and the right side says so");
            if (line.online) check(line.progress < 0 && line.right == kOnlineAchievementMark, std::string("marked, no bar: ") + line.id);
        }
    }
    check(seen.size() == achievement_list().size(), "every entry has a line");

    // A hidden entry gives nothing away until it is unlocked, in either list.
    std::size_t hidden = 0;
    for (const auto& def : achievement_list()) {
        if (!def.hidden) continue;
        ++hidden;
        AchievementProfile profile;
        if (def.stat) profile.stats[def.stat] = def.goal - 1;
        auto line = line_of(profile, def.id);
        check(line.title == kHiddenAchievementTitle && line.text == kHiddenAchievementText && line.progress < 0 && line.right == "-",
              std::string("hidden: ") + def.id);
        profile.unlocked_randomizer[def.id] = 86400;
        line = line_of(profile, def.id);
        check(line.title == def.title && line.randomizer == "1970-01-02" && !line.unlocked, "known from a randomizer run");
        profile.unlocked[def.id] = 0;
        line = line_of(profile, def.id);
        check(line.title == def.title && line.text == def.description && line.unlocked && line.right == "1970-01-01", "unlocked: its name and date");
    }
    check(hidden > 0, "the list has hidden entries");

    // The bars.
    AchievementProfile profile;
    profile.stats["kills"] = 187500;
    auto line = line_of(profile, "kills_250000");
    check(line.right == "187,500 / 250,000" && line.progress > 0.74f && line.progress < 0.76f, "a large counter: " + line.right);
    line = line_of(profile, "kills_100");
    check(line.right == "100 / 100" && line.progress == 1.0f, "never past the goal");
    profile.stats["play_minutes"] = 35;
    check(line_of(profile, "time_1h").right == "35 / 60 min", "the first hour in minutes");
    profile.stats["play_minutes"] = 205 * 60 + 59;
    check(line_of(profile, "time_500h").right == "205 / 500 h", "long times in hours");
}

void notices() {
    const auto list = achievement_list();
    std::vector<AchievementUnlock> unlocks;
    for (std::size_t i = 0; i < 3; ++i) unlocks.push_back({&list[i], false});
    auto got = achievement_notices(unlocks);
    check(got.size() == 3 && got[0].title == "Achievement unlocked" &&
              got[0].text == std::string(list[0].title) + " - " + list[0].description,
          "up to three: one notice each");
    // An update's catch-up, and one of a randomizer run beside it.
    for (std::size_t i = 3; i < 12; ++i) unlocks.push_back({&list[i], false});
    unlocks.push_back({&list[0], true});
    unlocks.push_back({nullptr, false});
    got = achievement_notices(unlocks);
    check(got.size() == 2 && got[0].title == "12 achievements unlocked" && got[0].text == "The Achievements page lists them.", "twelve: one notice");
    check(got[1].title == "Achievement unlocked (randomizer)", "the other list counts for itself");
    for (auto& unlock : unlocks) unlock.randomizer = true;
    got = achievement_notices(unlocks);
    check(got.size() == 1 && got[0].title == "13 achievements unlocked (randomizer)", "a first randomizer run");
    check(achievement_notices({}).empty(), "nothing");

    const std::vector<std::string> titles{"Daily Routine", "First Contact"};
    const auto online = online_achievement_notices(titles);
    check(online.size() == 2 && online[1] == "Online achievement: First Contact", "the server's names");
    check(online_achievement_notices(std::vector<std::string>(4, "x")).size() == 1, "many of them: one");
    check(online_catch_up_notice(12) == "12 online achievements added for what you already did." &&
              online_catch_up_notice(1) == "1 online achievement added for what you already did.",
          "the catch-up line");
}
} // namespace

int main() {
    try {
        numbers();
        totals();
        lines();
        notices();
        std::cout << checks << " achievement view checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Achievement view test failure: " << error.what() << '\n';
        return 1;
    }
}
