#include "achievement_view.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace dw4::game {
namespace {

bool online_only(const AchievementDef& def) {
    const auto* online = find_achievement_online(def.id);
    return online && online->online_only && !online->local_result;
}

// The play time is counted in minutes: "35 / 60 min", from ten hours on
// "205 / 1,000 h". Every other counter as it is.
std::string progress_text(const AchievementDef& def, std::int64_t value) {
    const bool minutes = std::string_view(def.stat) == "play_minutes";
    const bool hours = minutes && def.goal >= 600;
    const std::int64_t unit = hours ? 60 : 1;
    return grouped_number(value / unit) + " / " + grouped_number(def.goal / unit) + (hours ? " h" : minutes ? " min" : "");
}

} // namespace

std::string grouped_number(std::int64_t value) {
    std::string text = std::to_string(value);
    const std::size_t first = value < 0 ? 1 : 0;
    for (std::size_t at = text.size(); at > first + 3;) {
        at -= 3;
        text.insert(at, 1, ',');
    }
    return text;
}

std::string achievement_date(std::int64_t unix_seconds) {
    const std::chrono::sys_days days = std::chrono::floor<std::chrono::days>(std::chrono::sys_seconds(std::chrono::seconds(unix_seconds)));
    const std::chrono::year_month_day date(days);
    char text[16];
    std::snprintf(text, sizeof text, "%04d-%02u-%02u", int(date.year()), unsigned(date.month()), unsigned(date.day()));
    return text;
}

AchievementCount achievement_count(const AchievementProfile& profile) {
    AchievementCount all;
    for (int category = 0; category <= int(AchievementCategory::multiplayer); ++category) {
        const auto one = achievement_count(profile, AchievementCategory(category));
        all.done += one.done;
        all.total += one.total;
    }
    return all;
}

AchievementCount achievement_count(const AchievementProfile& profile, AchievementCategory category) {
    AchievementCount count;
    for (const auto& def : achievement_list()) {
        if (def.category != category || online_only(def)) continue;
        ++count.total;
        count.done += profile.unlocked.count(def.id) ? 1 : 0;
    }
    return count;
}

std::size_t achievement_randomizer_count(const AchievementProfile& profile) {
    std::size_t count = 0;
    for (const auto& [id, when] : profile.unlocked_randomizer) count += find_achievement(id) ? 1 : 0;
    return count;
}

std::vector<AchievementLine> achievement_lines(const AchievementProfile& profile, AchievementCategory category) {
    std::vector<AchievementLine> lines, online;
    for (const auto& def : achievement_list()) {
        if (def.category != category) continue;
        AchievementLine line;
        line.id = def.id;
        line.title = def.title;
        line.text = def.description;
        if (online_only(def)) {
            line.online = true;
            line.right = kOnlineAchievementMark;
            online.push_back(std::move(line));
            continue;
        }
        const auto found = profile.unlocked.find(def.id);
        const auto random = profile.unlocked_randomizer.find(def.id);
        if (random != profile.unlocked_randomizer.end()) line.randomizer = achievement_date(random->second);
        if (found != profile.unlocked.end()) {
            line.unlocked = true;
            line.right = achievement_date(found->second);
        } else if (def.hidden && line.randomizer.empty()) {
            line.title = kHiddenAchievementTitle;
            line.text = kHiddenAchievementText;
            line.right = "-";
        } else if (def.stat && def.goal > 0) {
            const auto value = std::clamp<std::int64_t>(profile.stat(def.stat), 0, def.goal);
            line.progress = float(double(value) / double(def.goal));
            line.right = progress_text(def, value);
        } else {
            line.right = "-";
        }
        lines.push_back(std::move(line));
    }
    for (auto& line : online) lines.push_back(std::move(line));
    return lines;
}

std::vector<AchievementNotice> achievement_notices(std::span<const AchievementUnlock> unlocks) {
    std::vector<AchievementNotice> notices;
    for (const bool randomizer : {false, true}) {
        const std::string list = randomizer ? " (randomizer)" : "";
        const auto count = std::count_if(unlocks.begin(), unlocks.end(), [&](const auto& u) { return u.def && u.randomizer == randomizer; });
        if (std::size_t(count) > kSingleAchievementNotices) {
            notices.push_back({std::to_string(count) + " achievements unlocked" + list, "The Achievements page lists them."});
            continue;
        }
        for (const auto& unlock : unlocks)
            if (unlock.def && unlock.randomizer == randomizer)
                notices.push_back({"Achievement unlocked" + list, std::string(unlock.def->title) + " - " + unlock.def->description});
    }
    return notices;
}

std::vector<std::string> online_achievement_notices(std::span<const std::string> titles) {
    if (titles.size() > kSingleAchievementNotices)
        return {std::to_string(titles.size()) + " online achievements unlocked. Your profile on the website lists them."};
    std::vector<std::string> notices;
    for (const auto& title : titles) notices.push_back("Online achievement: " + title);
    return notices;
}

std::string online_catch_up_notice(int count) {
    return count == 1 ? std::string("1 online achievement added for what you already did.")
                      : grouped_number(count) + " online achievements added for what you already did.";
}

} // namespace dw4::game
