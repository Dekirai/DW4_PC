#include "character_texts.hpp"

#include "dw4/engine/extra_forms.hpp"

#include "presence_data.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>

namespace dw4::game::online::characters_api {

namespace {
constexpr std::int64_t kDay = 86400;

std::int64_t days_of(std::int64_t seconds) { return seconds >= 0 ? seconds / kDay : (seconds - kDay + 1) / kDay; }

std::chrono::year_month_day date_of(std::int64_t local) {
    return std::chrono::year_month_day(std::chrono::sys_days(std::chrono::days(days_of(local))));
}

std::string date_words(std::chrono::year_month_day date, bool year) {
    static constexpr const char* kMonths[]{"January", "February", "March",     "April",   "May",      "June",
                                           "July",    "August",   "September", "October", "November", "December"};
    std::string text = std::to_string(unsigned(date.day())) + " " + kMonths[unsigned(date.month()) - 1];
    if (year) text += " " + std::to_string(int(date.year()));
    return text;
}

char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }
} // namespace

std::int64_t unix_now() { return std::int64_t(std::time(nullptr)); }

std::int64_t device_offset(std::int64_t utc) {
    const auto at = std::time_t(utc);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &at) != 0) return 0;
#else
    if (!localtime_r(&at, &local)) return 0;
#endif
    using namespace std::chrono;
    const sys_days day(year(local.tm_year + 1900) / month(unsigned(local.tm_mon + 1)) / std::chrono::day(unsigned(local.tm_mday)));
    return day.time_since_epoch().count() * kDay + local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec - utc;
}

std::int64_t parse_time(std::string_view iso) {
    // (Bounded: 20 characters of the text at most.)
    char text[21]{};
    iso.copy(text, 20);
    int y = 0, h = 0, min = 0, s = 0;
    unsigned mon = 0, d = 0;
    if (iso.size() < 20 || std::sscanf(text, "%4d-%2u-%2uT%2d:%2d:%2d", &y, &mon, &d, &h, &min, &s) != 6) return -1;
    if (iso.back() != 'Z' || y < 1970 || h < 0 || h > 23 || min < 0 || min > 59 || s < 0 || s > 60) return -1;
    const std::chrono::year_month_day date{std::chrono::year{y}, std::chrono::month{mon}, std::chrono::day{d}};
    if (!date.ok()) return -1;
    return std::chrono::sys_days{date}.time_since_epoch().count() * kDay + h * 3600 + min * 60 + s;
}

std::string day_text(std::string_view iso, std::int64_t now, Offset offset) {
    const auto at = parse_time(iso);
    if (at < 0) return {};
    const auto then = at + offset(at), here = now + offset(now);
    const auto days = days_of(here) - days_of(then);
    if (days <= 0) return "today"; // (a device whose clock is behind the server's)
    if (days == 1) return "yesterday";
    const auto date = date_of(then);
    return date_words(date, date.year() != date_of(here).year());
}

std::string date_text(std::string_view iso, Offset offset) {
    const auto at = parse_time(iso);
    return at < 0 ? std::string() : date_words(date_of(at + offset(at)), true);
}

std::string time_played(std::int64_t seconds) {
    char text[48];
    std::snprintf(text, sizeof text, "%lld h %02lld min", (long long)(seconds / 3600), (long long)(seconds / 60 % 60));
    return text;
}

std::string form_text(const std::string& model) {
    if (const auto* form = form_by_model(model)) return form->name;
    std::string text = model.starts_with("p_") ? model.substr(2) : model;
    if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] = char(text[0] - 'a' + 'A');
    return text.empty() ? "Unknown Digimon" : text;
}

std::string plain_name(std::string_view name) {
    std::string out;
    for (std::size_t i = 0; i < name.size();) {
        const auto at = [&](std::size_t k) { return i + k < name.size() ? static_cast<unsigned char>(name[i + k]) : 0u; };
        if (at(0) < 0x80) {
            out += name[i++];
            continue;
        }
        // U+FF01 to U+FF5E are EF BC 81 to EF BD 9E, the wide space U+3000 is E3 80 80.
        const unsigned code = (at(0) & 0x0F) << 12 | (at(1) & 0x3F) << 6 | (at(2) & 0x3F);
        const bool three = (at(0) & 0xF0) == 0xE0 && (at(1) & 0xC0) == 0x80 && (at(2) & 0xC0) == 0x80;
        if (three && code >= 0xFF01 && code <= 0xFF5E) out += char(code - 0xFEE0);
        else if (three && code == 0x3000) out += ' ';
        else if (three && code == 0x30FC) out += '-'; // (the name entry's long dash and middle dot: no font of the menu has them)
        else if (three && code == 0x30FB) out += '.';
        else {
            out += name[i++];
            continue;
        }
        i += 3;
    }
    const auto first = out.find_first_not_of(" \t");
    if (first == std::string::npos) return {};
    return out.substr(first, out.find_last_not_of(" \t") - first + 1);
}

std::string erase_word(std::string_view name) {
    auto plain = plain_name(name);
    return plain.empty() ? "ERASE" : plain;
}

bool confirms(std::string_view typed, std::string_view name) {
    const auto a = plain_name(typed), b = erase_word(name);
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) { return lower(x) == lower(y); });
}

std::string form_text(const Box& box) { return box.extra_level > 0 ? std::string(engine::extra_forms::name) : form_text(box.digimon); }
int shown_level(const Box& box) { return box.extra_level > 0 ? box.extra_level : box.level; }

std::string short_text(const Box& box) { return form_text(box) + " Lv " + std::to_string(shown_level(box)); }

std::string detail_text(const Box& box, std::int64_t now, Offset offset) {
    if (box.state == BoxState::empty) return "Empty";
    if (box.state == BoxState::taken) return "Not started yet";
    std::string text = plain_name(box.name);
    if (!text.empty()) text += "   ";
    text += time_played(box.play_seconds);
    if (box.playing) text += "   playing now";
    else if (const auto day = day_text(box.last_played_at, now, offset); !day.empty()) text += "   last played " + day;
    return text;
}

std::vector<BoxAction> box_actions(const Box& box) {
    std::vector<BoxAction> out;
    if (!box.locked) out.push_back(BoxAction::play);
    if (box.state == BoxState::taken) out.push_back(BoxAction::give_back);
    if (box.state == BoxState::living) {
        out.push_back(BoxAction::history);
        if (!box.playing) out.push_back(BoxAction::erase);
    }
    return out;
}

std::string short_text(const Ended& ended) { return form_text(ended.digimon) + " Lv " + std::to_string(ended.level); }

std::string erase_title(const Box& box) { return "Erase " + form_text(box) + "?"; }

std::string erase_text(const Box& box) {
    return "Level " + std::to_string(shown_level(box)) + ", " + time_played(box.play_seconds) + ", box " + std::to_string(box.box) +
           ". Its items, bank, Bits and story go with it.\nYou can bring it back for 30 days. After that it is gone for good.\n"
           "Friends, achievements and quests are not affected.";
}

std::string erase_field(const Box& box) { return "Type " + erase_word(box.name) + " to confirm"; }

std::string bring_back_title(const Ended& ended) { return "Bring back " + form_text(ended.digimon) + "?"; }

std::string bring_back_text(const Ended& ended, Offset offset) {
    std::string text = "Level " + std::to_string(ended.level) + ", " + time_played(ended.play_seconds) + ". It comes back into box " + std::to_string(ended.box) +
                       " with everything it had at its last save.";
    if (const auto until = date_text(ended.until, offset); !until.empty()) text += "\nPossible until " + until + ".";
    return text;
}

} // namespace dw4::game::online::characters_api
