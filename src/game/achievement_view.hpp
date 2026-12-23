#pragma once

// What the player sees of the local achievements (achievements.hpp): the
// groups and rows of the F1 menu's Achievements tab and of the console menu's
// page (docs/CONSOLE_MENU.md, on the Thor on either screen), and the unlock
// notices. Both menus draw the same lines, so they always agree on
//
//   hidden entries      a hidden achievement nobody unlocked here shows
//                       neither its name nor its goal nor a bar;
//   online entries      what only the server can count stands at the end of
//                       its group, marked "Online account", and is no part of
//                       "x of y": the local list can be completed;
//   the counted totals  entries of the list only. A profile may hold unlocks
//                       of a newer game that this one does not know.
//
// No SDL / ImGui here (tests/achievement_view_tests.cpp).
#include "achievements.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game {

inline constexpr std::string_view kHiddenAchievementTitle = "Hidden achievement";
inline constexpr std::string_view kHiddenAchievementText = "Keep playing to discover it.";
inline constexpr std::string_view kOnlineAchievementMark = "Online account";
// The menus' word about the entries above and below the bars.
inline constexpr std::string_view kOnlineAchievementAbout =
    "Entries marked \"Online account\" need your online account; the server counts them and its website lists them.";
// More unlocks than this in one step become one notice.
inline constexpr std::size_t kSingleAchievementNotices = 3;

// 1234567 -> "1,234,567".
std::string grouped_number(std::int64_t value);
// "2026-12-22" (UTC).
std::string achievement_date(std::int64_t unix_seconds);

struct AchievementCount {
    std::size_t done = 0, total = 0;
};
// The entries this machine can unlock (no online ones) and how many it did.
AchievementCount achievement_count(const AchievementProfile& profile);
AchievementCount achievement_count(const AchievementProfile& profile, AchievementCategory category);
// The entries unlocked in randomizer runs.
std::size_t achievement_randomizer_count(const AchievementProfile& profile);

struct AchievementLine {
    const char* id = "";
    std::string title, text;
    bool unlocked = false;             // in the normal list
    bool online = false;               // only the online account can hold it (dimmed, no bar)
    float progress = -1.0f;            // 0..1; below 0: no bar
    std::string right;                 // the date, "12,345 / 1,000,000", "Online account" or "-"
    std::string randomizer;            // the date of its unlock in a randomizer run, or empty
};
// A group's lines in the list's order, the online entries last.
std::vector<AchievementLine> achievement_lines(const AchievementProfile& profile, AchievementCategory category);

struct AchievementNotice {
    std::string title, text;
};
// The notices of one step's unlocks: one each, or one per list (normal,
// randomizer) when there are more than kSingleAchievementNotices of it (an
// update that adds achievements finds many held already).
std::vector<AchievementNotice> achievement_notices(std::span<const AchievementUnlock> unlocks);
// The server's: names of online entries it just unlocked, and how many others
// it added for what the account had already done.
std::vector<std::string> online_achievement_notices(std::span<const std::string> titles);
std::string online_catch_up_notice(int count);

} // namespace dw4::game
