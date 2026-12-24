// The travel window's page "Players" (0.3.1): whom the host lists and in
// which order (src/game/travel_players.hpp), what becomes of a /goto it sent
// for the page, and the engine's half of the page (subwnd_travel.hpp): its
// lines and what A does on one. No session, no server, no game data; the way
// itself is the online scenario CF2's (tools/online_test).
#include "comfort_rig.hpp"
#include "online/chat.hpp"
#include "subwnd_travel.hpp"
#include "travel_players.hpp"

#include <optional>
#include <string>
#include <vector>

using namespace comfort;
using namespace dw4::game;
namespace travel = dw4::engine::travel;
namespace subwnd = dw4::engine::subwnd;
using dw4::engine::Vec3f;
using Row = travel::PlayerRow;

namespace {

constexpr std::uint32_t kMe = 1;
constexpr std::uint8_t kFriend = 1, kParty = 2;

TravelFigure figure(std::uint32_t member, const char* name, std::uint8_t relation) {
    TravelFigure f;
    f.member = member;
    f.name = name;
    f.relation = relation;
    f.at = {{float(member), 40, 0}, 90};
    return f;
}
std::string names(const std::vector<Row>& rows) {
    std::string out;
    for (const auto& row : rows) out += (out.empty() ? "" : ",") + row.name + (row.reachable ? "" : "-");
    return out;
}

void rows() {
    const std::vector<TravelFigure> figures{figure(5, "zoe", kFriend), figure(6, "Anna", kFriend), figure(7, "mia", kParty), figure(8, "Ben", kFriend | kParty),
                                            figure(9, "stranger", 0), figure(kMe, "me", kParty)};
    const std::vector<TravelMate> party{{7, "mia", "stagml12", true}, {8, "Ben", "stagml12", true}, {10, "cara", "stagml13", true}, {kMe, "me", "stagml12", true}};
    const auto rows = travel_rows(figures, party, "stagML12", kMe);
    check(names(rows) == "Ben,cara,mia,Anna,zoe", "the party first, then friends, by name in any case; no stranger, not oneself, nobody twice: " + names(rows));
    for (const auto& row : rows) {
        check(row.same_part == (row.name != "cara"), row.name + ": beside the figure in this part, by the server into another one");
        if (row.same_part) check(row.at.position.x == float(row.member) && row.at.yaw == 90, row.name + ": where the figure stands");
    }
    check(travel_rows({}, {}, "stagml12", kMe).empty(), "nobody: no row");

    // Grey: not a fresh sample, in a window, in a part the own story still bars.
    auto old = figure(20, "old", kFriend), busy = figure(21, "busy", kFriend), closed = figure(22, "closed", kFriend), fresh = figure(23, "fresh", kFriend);
    old.age = kFigureFresh + 0.1;
    fresh.age = kFigureFresh - 0.1;
    busy.busy = true;
    closed.closed = true;
    check(names(travel_rows(std::vector<TravelFigure>{old, busy, closed, fresh}, {}, "stagml12", kMe)) == "busy-,closed-,fresh,old-", "not reachable now: grey, but listed");
    // A party member in a field, in the Commander Room or not connected; one in this part without a figure (30 at most are sent).
    const std::vector<TravelMate> away{{30, "field", "stag0101", false}, {31, "room", "stagml02", true}, {32, "off", "stagml13", false}, {33, "here", "stagml12", true}, {34, "shops", "stagml13", true}};
    check(names(travel_rows({}, away, "stagml12", kMe)) == "field-,here-,off-,room-,shops", "party members nobody can be brought to: grey");
}

void still_page() {
    const auto row = [](std::uint32_t member, const char* name, bool reachable = true) {
        Row r;
        r.member = member;
        r.name = name;
        r.reachable = reachable;
        return r;
    };
    const std::vector<Row> shown{row(1, "a"), row(2, "b"), row(3, "c")};
    const auto kept = keep_travel_rows(shown, {row(9, "0"), row(3, "c", false), row(1, "a")});
    check(names(kept) == "a,b-,c-,0", "an open page: every line keeps its place, who left turns grey, a new one comes last: " + names(kept));
    std::vector<Row> many;
    for (std::uint32_t i = 0; i < kTravelRows + 4; ++i) many.push_back(row(100 + i, "m", i % 4 != 0));
    trim_travel_rows(many);
    check(many.size() == kTravelRows, "no more rows than the window has lines");
    int grey = 0;
    for (const auto& r : many) grey += !r.reachable;
    check(grey == 0, "the grey ones go first");
    check(travel::kFigure + int(kTravelRows) > travel::kFigure && !travel::is_point(travel::kFigure), "a row's choice is no arrival point");
}

void closed_places() {
    // The page brings nobody where the table of places would not (its two closed spots).
    using travel::Part;
    check(closed_spot(Part::central, {280, 40, -340}, true), "the console corridor: never");
    check(closed_spot(Part::shops, {400, 70, 292}, false) && !closed_spot(Part::shops, {400, 70, 292}, true), "the junk part: behind its barrier only");
    check(!closed_spot(Part::shops, {60, 40, 270}, false) && !closed_spot(Part::central, {-120, 40, -40}, false) && !closed_spot(Part::terminal, {115, 10, -72}, false), "everywhere else");
    for (const auto& place : travel::places())
        for (const auto& spot : place.spots) check(!closed_spot(place.part, spot.position, true), std::string(place.name) + ": no place in a closed spot");
}

online::chat::Line line(const char* text, bool toast = false, online::wire::ChatChannel channel = online::wire::ChatChannel::system) {
    online::chat::Line l;
    l.text = text;
    l.toast = toast;
    l.channel = channel;
    return l;
}

void answers() {
    using online::chat::Log;
    check(travel_answer_line(line("You're already in the same area.")) && travel_answer_line(line("Not sent.")), "the relay's and the session's sentences");
    check(!travel_answer_line(line("hello", false, online::wire::ChatChannel::party)) && !travel_answer_line(line("A notice", true)) && !travel_answer_line(line("kim joined the party.")),
          "no chat, no toast, not the party's news");

    // Refused: the sentence stands in the window.
    Log log;
    log.add(line("An old line."));
    travel::PlayersLink link;
    link.waiting = true;
    std::optional<TravelQuestion> question = TravelQuestion{7, log.last_seq(), 100};
    follow_travel_question(link, question, log, std::nullopt, 100.1);
    check(link.waiting && link.answer.empty(), "an older line is no answer");
    log.add(line("kim is on the way to you."));
    follow_travel_question(link, question, log, std::nullopt, 100.5);
    check(link.waiting, "nor is somebody else's way");
    log.add(line("They can't be reached from your part of the story."));
    follow_travel_question(link, question, log, std::nullopt, 101);
    check(!link.waiting && link.answer == "They can't be reached from your part of the story.", "the server's own sentence, word for word");

    // Taken.
    link = {};
    link.waiting = true;
    question = TravelQuestion{7, log.last_seq(), 200};
    follow_travel_question(link, question, log, 8, 200.5);
    check(link.waiting, "a request for somebody else");
    follow_travel_question(link, question, log, 7, 201);
    check(!link.waiting && link.answer.empty() && !question, "the relay took it: no text, the window may close");

    // No word at all.
    link = {};
    link.waiting = true;
    question = TravelQuestion{7, log.last_seq(), 300};
    follow_travel_question(link, question, log, std::nullopt, 300 + kTravelAnswerSeconds - 0.1);
    check(link.waiting, "still asking");
    follow_travel_question(link, question, log, std::nullopt, 300 + kTravelAnswerSeconds + 0.1);
    check(!link.waiting && !link.answer.empty() && !question, "no answer: the page says so and the next press may ask again");
}

void page() {
    dw4::engine::Engine engine{dw4::MountedResources{}};
    check(!subwnd::travel_players_page(engine) && subwnd::travel_player_lines(engine).empty(), "offline and on LAN: no such page");
    check(subwnd::travel_players_pick(engine, 0).what == subwnd::TravelPick::Do::refuse && subwnd::travel_players_message(engine).empty(), "and nothing to pick");

    travel::PlayersLink link;
    engine.set_travel_players(&link);
    check(subwnd::travel_players_page(engine) && subwnd::travel_player_lines(engine).size() == 1 && !subwnd::travel_player_lines(engine)[0].enabled, "nobody here: one grey line");
    check(subwnd::travel_players_pick(engine, 0).what == subwnd::TravelPick::Do::refuse && !subwnd::travel_players_message(engine).empty(), "it says so");
    Row beside, away, gone;
    beside.member = 5, beside.name = "kim", beside.reachable = beside.same_part = true, beside.at = {{1, 40, 2}, 0};
    away.member = 6, away.name = "lee", away.reachable = true;
    gone.member = 7, gone.name = "max";
    link.rows = {beside, away, gone};
    const auto lines = subwnd::travel_player_lines(engine);
    check(lines.size() == 3 && lines[0].text == "kim" && lines[0].enabled && lines[1].enabled && !lines[2].enabled, "a line per row, grey when not reachable");
    const auto near_by = subwnd::travel_players_pick(engine, 0);
    check(near_by.what == subwnd::TravelPick::Do::leave && near_by.choice == travel::kFigure && !link.asked, "in this part: straight to the figure, without the server");
    check(subwnd::travel_players_pick(engine, 2).what == subwnd::TravelPick::Do::refuse && !link.asked && !subwnd::travel_players_message(engine).empty(), "grey: refused with a word");
    check(subwnd::travel_players_pick(engine, 3).what == subwnd::TravelPick::Do::refuse && subwnd::travel_players_pick(engine, -1).what == subwnd::TravelPick::Do::refuse, "no such line");
    const auto far = subwnd::travel_players_pick(engine, 1);
    check(far.what == subwnd::TravelPick::Do::wait && link.asked == 6u, "in another part: the server is asked, the window stays");
    check(subwnd::travel_players_pick(engine, 0).what == subwnd::TravelPick::Do::refuse && link.asked == 6u, "one question at a time");
    link.asked.reset();
    link.waiting = true;
    check(!subwnd::travel_players_message(engine).empty(), "it says that it waits");
    link.waiting = false;
    link.answer = "Not now.";
    check(subwnd::travel_players_message(engine) == "Not now.", "the server's answer");
    link.answer = "One two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen nineteen twenty twentyone twentytwo twentythree";
    const auto text = subwnd::travel_players_message(engine);
    check(std::count(text.begin(), text.end(), '\n') <= 2, "a long one in the window's three lines");
    engine.set_travel_players(nullptr);
    check(!subwnd::travel_players_page(engine), "the list taken away: no page");

    // A trip that failed after the window was closed: one line, once.
    check(take_missed_line(link).empty(), "nothing missed: no line");
    link.missed = "kim";
    check(take_missed_line(link) == "kim is not reachable now." && link.missed.empty() && take_missed_line(link).empty(), "a missed figure is told once");
}

} // namespace

int main() {
    rows();
    still_page();
    closed_places();
    answers();
    page();
    return finish("comfort_players");
}
