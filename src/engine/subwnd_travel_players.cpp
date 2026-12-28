#include "subwnd_travel.hpp"

#include "dw4/engine/engine.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

// The travel window's page "Players": its lines, what A does on one, and the
// text below. The list is the host's (Engine::travel_players), so the page is
// there only in an online member's own lobby, which nobody shares or replays.
// The texts are the port's own (English, docs/L10N.md).

namespace dw4::engine::subwnd {
namespace {
// The message window's room: three lines of the message font.
constexpr std::size_t kLineChars = 40, kLines = 3;

// A sentence broken at its spaces. The message font has no slash: the one of
// a chat command's name goes ("/goto" is "goto").
std::string message_lines(std::string_view text) {
    std::string out;
    std::size_t width = 0, lines = 1;
    while (!text.empty()) {
        const auto end = std::min(text.find(' '), text.size());
        auto word = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        if (word.size() > 1 && word[0] == '/' && std::isalpha(static_cast<unsigned char>(word[1]))) word.remove_prefix(1);
        if (word.empty()) continue;
        if (width && width + 1 + word.size() > kLineChars) {
            if (lines == kLines) return out + "...";
            ++lines;
            out += '\n';
            width = 0;
        } else if (width) {
            out += ' ';
            ++width;
        }
        out += word;
        width += word.size();
    }
    return out;
}
} // namespace

bool travel_players_page(const Engine& engine) { return engine.travel_players() != nullptr; }

std::vector<TravelLine> travel_player_lines(const Engine& engine) {
    std::vector<TravelLine> out;
    const auto* link = engine.travel_players();
    if (!link) return out;
    for (const auto& row : link->rows) out.push_back({row.name, row.reachable});
    // (Never an empty page: the cursor needs a line to stand on.)
    if (out.empty()) out.push_back({"Nobody here now", false});
    return out;
}

TravelPick travel_players_pick(Engine& engine, int line) {
    // The host keeps the answer, including its string storage.
    DW4_HOST_HEAP_SCOPE();
    auto* link = engine.travel_players();
    if (!link || line < 0 || std::size_t(line) >= link->rows.size()) return {};
    if (link->asked || link->waiting) return {}; // (one question at a time)
    const auto& row = link->rows[std::size_t(line)];
    if (!row.reachable) {
        link->answer = row.name + " is not reachable now.";
        return {};
    }
    link->answer.clear();
    if (row.same_part) return {TravelPick::Do::leave, travel::kFigure + line};
    link->asked = row.member;
    return {TravelPick::Do::wait, -1};
}

std::string travel_players_message(const Engine& engine) {
    const auto* link = engine.travel_players();
    if (!link) return {};
    if (link->asked || link->waiting) return "Asking the server...";
    if (!link->answer.empty()) return message_lines(link->answer);
    if (link->rows.empty()) return message_lines("Listed here: your party in the lobby and friends in this part of it.");
    return {};
}

// After a pick that said `wait`: the server took the request. The window
// closes now with selection -1; the member's own lobby must be free before the
// server can call it away. (A refusal leaves its sentence in `answer`.)
bool travel_players_accepted(const Engine& engine) {
    const auto* link = engine.travel_players();
    return link && !link->asked && !link->waiting && link->answer.empty();
}

} // namespace dw4::engine::subwnd
