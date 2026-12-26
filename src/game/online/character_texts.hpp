#pragma once

// The words for an account's online characters (release 0.4.0): the page "Your characters" in both looks, the lower screen and
// the notices say them in the same way. No ImGui, no clock of their own: the tests give the time.
#include "characters_api.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game::online::characters_api {

// A device's time zone: seconds to add to UTC at that time.
using Offset = std::int64_t (*)(std::int64_t utc);
std::int64_t device_offset(std::int64_t utc);
std::int64_t unix_now();

// "2027-02-01T19:30:00Z" (a fraction of a second is allowed) in seconds since 1970; -1: no time.
std::int64_t parse_time(std::string_view iso);
// "today", "yesterday", "3 December", another year's "3 December 2026"; "" for no time.
std::string day_text(std::string_view iso, std::int64_t now, Offset offset = device_offset);
// Always with the year: "21 January 2027".
std::string date_text(std::string_view iso, Offset offset = device_offset);
// "12 h 05 min"
std::string time_played(std::int64_t seconds);

// "p_vmon": "Veemon". A model this version does not know: its name without "p_", with a capital letter. "": "Unknown Digimon".
std::string form_text(const std::string& model);
// What the character of a box plays now: the extra form with its own level, else the record's form.
std::string form_text(const Box& box);
int shown_level(const Box& box);
// A player's name with the wide letters of the game as ordinary ones (UTF-8), without outer spaces.
std::string plain_name(std::string_view name);
// The word to type before an erase: the name as the list shows it, ERASE for a character without one.
std::string erase_word(std::string_view name);
// Whether it was typed: upper and lower case, wide letters and outer spaces do not matter. (The server checks it again.)
bool confirms(std::string_view typed, std::string_view name);

// "Veemon Lv 8"
std::string short_text(const Box& box);
// "KIM   12 h 05 min   last played yesterday"; a box that is not started or empty: what it says instead.
std::string detail_text(const Box& box, std::int64_t now, Offset offset = device_offset);
std::string short_text(const Ended& ended);

// What can be done with a box now, in the order of its buttons (play: also "New character" and "Start"). A closed box is not
// played, but what is in it can be given back or erased; a character that is played now is not erased.
enum class BoxAction : std::uint8_t { play, history, give_back, erase };
std::vector<BoxAction> box_actions(const Box& box);

// The page and its two forms.
inline constexpr const char* kPageNote =
    "Every character has its own items, bank, Bits and story. Friends, achievements and quests belong to the account.";
std::string erase_title(const Box& box);  // "Erase Veemon?"
std::string erase_text(const Box& box);   // what goes, what stays, and that it can come back
std::string erase_field(const Box& box);  // "Type Lee to confirm"
std::string bring_back_title(const Ended& ended);
std::string bring_back_text(const Ended& ended, Offset offset = device_offset);

} // namespace dw4::game::online::characters_api
