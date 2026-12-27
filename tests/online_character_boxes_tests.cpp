// One of up to four online characters (release 0.4.0) in the game's upload state machine, without a server: the box's
// folder, the number in the card cache's state and in every request, the record's place on the card, which 404 may start a
// new game, and what a save does whose character has ended meanwhile.
#include "online_character_fakes.hpp"

#include "online/api.hpp"
#include "online/character.hpp"
#include "online/characters_api.hpp"
#include "online/json.hpp"
#include "online_run.hpp"

#include <filesystem>
#include <iostream>
#include <string>

namespace {
using namespace dw4::test;
using character_api::Which;
constexpr std::int64_t kNumber = 9000000001;

HttpResponse refused(int status, const char* code) {
    return answer(status, std::string("{\"title\":\"The server's text.\",\"code\":\"") + code + "\"}");
}

// The answer to a numbered GET.
HttpResponse loaded(const Which& which, int revision, const CharacterRecord& record, long long play, int reward_base = 0,
                    const std::string& digest = {}) {
    auto body = character_json(revision, record, play, reward_base, digest);
    body.insert(1, "\"box\":" + std::to_string(which.box) + ",\"character\":" + std::to_string(which.character) + ",");
    return answer(200, body);
}

CharacterSync make_sync(const OnlineCard& card, FakeHttp& http, const Which& which) {
    CharacterSync::Config config;
    config.card = card;
    config.which = which;
    config.several = true;
    config.context.protocol = dw4::game::kOnlineProtocol;
    config.submit = [&http](HttpRequest r) { return http.submit(std::move(r)); };
    return CharacterSync(config);
}

std::int64_t body_number(const HttpRequest& r) { return (*json::parse(r.body))["character"].i64().value_or(0); }

std::size_t backups(const OnlineCard& card) {
    std::error_code ec;
    std::size_t n = 0;
    for (const auto& e : std::filesystem::directory_iterator(card.backups(), ec)) n += e.is_regular_file();
    return n;
}

void folders_and_state() {
    const std::filesystem::path x("x");
    check(online_card_folder(x, "Kim", 1) == x / "kim" && online_card_folder(x, "Kim") == x / "kim", "box 1 keeps its folder");
    for (int box = 2; box <= 4; ++box) check(online_card_folder(x, "Kim", box) == x / "kim" / ("box" + std::to_string(box)), "the other boxes' folders");
    check(online_card_folder(x, "Kim", 0) == x / "kim" && online_card_folder(x, "Kim", 9) == x / "kim" / "box4", "no other folder");
    check(Which{1, 5}.place() == 0 && Which{2, 5}.place() == 1 && Which{4, 5}.place() == 3 && Which{}.place() == 0, "box n on place n-1");

    const OnlineCard card(fresh_folder("boxstate"));
    CardCacheState s{7, 60, true, 1, 42};
    s.character = kNumber;
    check(card.set_state(s) && card.state() == s, "the state holds the number");
    s.character = 0;
    check(card.set_state(s) && card.state() == s && card.state().character == 0, "a state of 0.3.2 has none");
    std::filesystem::remove_all(card.folder());
}

// Box 2 from its first look to the second save: the number is in every request, the record on the card's second place.
void a_new_character_in_box_two() {
    const Which which{2, kNumber};
    const OnlineCard card(fresh_folder("newbox2"));
    FakeHttp http;
    auto sync = make_sync(card, http, which);
    std::string error;
    check(sync.enter(refused(404, "character_not_started"), error), "a taken box starts the new game");
    check(!card.read() && sync.box() == 1, "an empty card, the record comes to place 1");
    sync.auto_save(make_record(5, 1), CharacterSync::Why::stage_change);
    auto [id, create] = http.take();
    check(create.path == "/online-characters/2" && header(create, "If-None-Match") == "*" && body_number(create) == kNumber, "the create names box and number");
    check(record_of_box(*card.read(), 1) == make_record(5, 1) && !record_used(*record_of_box(*card.read(), 0)), "place 1 of the card");
    check(card.state().character == kNumber && card.state().box == 1 && card.state().pending, "the state names the character");
    sync.on_response(id, answer(201, "{\"revision\":31}"));
    sync.auto_save(make_record(5, 2), CharacterSync::Why::stage_change);
    auto [id2, update] = http.take();
    check(header(update, "If-Match") == "\"31\"" && update.path == "/online-characters/2" && body_number(update) == kNumber, "and the update");
    // A conflict reads this character again, no other one.
    sync.on_response(id2, answer(409, "{\"code\":\"revision_conflict\",\"currentRevision\":33}"));
    auto [id3, look] = http.take();
    check(look.path == "/online-characters/2?character=" + std::to_string(kNumber), "the reload names it too");
    sync.on_response(id3, loaded(which, 33, make_record(5, 9), 100));
    check(record_of_box(*card.read(), 1) == make_record(5, 9) && sync.box() == 1 && sync.ended().empty(), "on the same place");
    std::filesystem::remove_all(card.folder());

    // The next entry, and an unsent save's.
    const OnlineCard again(fresh_folder("againbox2"));
    {
        FakeHttp h;
        auto s = make_sync(again, h, which);
        check(s.enter(loaded(which, 31, make_record(5, 2), 50), error), "enter");
        check(s.box() == 1 && record_of_box(*again.read(), 1) == make_record(5, 2) && again.state().character == kNumber, "place 1");
        s.auto_save(make_record(5, 3), CharacterSync::Why::leave);
    }
    FakeHttp h;
    auto s = make_sync(again, h, which);
    check(s.enter(loaded(which, 31, make_record(5, 2), 50), error), "enter after a crash");
    auto [put_id, put] = h.take();
    check(body_record(put) == make_record(5, 3) && body_number(put) == kNumber && header(put, "If-Match") == "\"31\"", "the unsent save goes up");
    s.on_response(put_id, answer(200, "{\"revision\":32}"));
    auto [get_id, get] = h.take();
    check(get.path == "/online-characters/2?character=" + std::to_string(kNumber) + "&load=1", "and is read again as a load");
    s.on_response(get_id, loaded(which, 32, make_record(5, 3), 60));
    check(s.settle([](std::uint64_t) { return HttpResponse{}; }, error) && record_of_box(*again.read(), 1) == make_record(5, 3), "settled");
    std::filesystem::remove_all(again.folder());
}

// A 404 starts a new game only when the server says that the box is taken and has no save yet.
void only_not_started_is_a_new_game() {
    const OnlineCard card(fresh_folder("only404"));
    CardCacheState s{0, 60, true, 1, 5};
    s.character = kNumber;
    card.write(card_with_record(nullptr, make_record(5, 3), 1, false, 0));
    card.set_state(s);
    const auto before = card.read_cache_file();
    for (const auto& r : {refused(404, "box_empty"), refused(404, "no_online_character"), refused(404, "not_found"), answer(404, "<html></html>"),
                          answer(404, ""), refused(409, "character_replaced"), refused(403, "box_locked"), refused(503, "character_on_hold")}) {
        FakeHttp http;
        auto sync = make_sync(card, http, {2, kNumber});
        std::string error;
        check(!sync.enter(r, error) && !error.empty() && !sync.entered(), "not entered: " + r.body);
        check(http.sent.empty() && card.state() == s && card.read_cache_file() == before && backups(card) == 0, "nothing touched: " + r.body);
    }
    // Without a number (the old address) the old code, and only it.
    for (const auto& [r, starts] : {std::pair{refused(404, "no_online_character"), true}, std::pair{answer(404, "<html></html>"), false}}) {
        const OnlineCard old(fresh_folder("old404"));
        FakeHttp http;
        auto sync = make_sync(old, http, {});
        std::string error;
        check(sync.enter(r, error) == starts, "the old address: " + r.body);
        std::filesystem::remove_all(old.folder());
    }
    // Another character's answer is no answer.
    for (const auto& w : {Which{3, kNumber}, Which{2, kNumber + 1}}) {
        FakeHttp http;
        auto sync = make_sync(card, http, {2, kNumber});
        std::string error;
        check(!sync.enter(loaded(w, 4, make_record(5, 3), 60), error) && http.sent.empty() && card.state() == s, "another character's record");
    }
    // The unsent first save of this number goes up as the new character it is.
    FakeHttp http;
    auto sync = make_sync(card, http, {2, kNumber});
    std::string error;
    check(sync.enter(refused(404, "character_not_started"), error), "taken, not started");
    auto [id, put] = http.take();
    check(header(put, "If-None-Match") == "*" && body_number(put) == kNumber && body_record(put) == make_record(5, 3), "the first save");
    std::filesystem::remove_all(card.folder());
}

// The unsent save of a box whose character is another one now (erased and made new, given back and taken again).
void a_save_of_the_box_before() {
    for (const bool started : {false, true}) {
        const OnlineCard card(fresh_folder("before"));
        CardCacheState s{started ? 7 : 0, 60, true, 1, 5};
        s.character = kNumber;
        card.write(card_with_record(nullptr, make_record(5, 3), 1, false, 0));
        card.set_state(s);
        FakeHttp http;
        auto sync = make_sync(card, http, {2, kNumber + 1});
        std::string error;
        // (The successor happens to have the same UNIQUE and the same revision: the number tells them apart.)
        check(sync.enter(started ? loaded({2, kNumber + 1}, 7, make_record(5, 1), 10) : refused(404, "character_not_started"), error), "enter");
        check(http.sent.empty() && backups(card) == 1 && !card.state().pending && card.state().character == kNumber + 1, "kept aside, never sent");
        const auto notices = sync.take_notices();
        check(notices.size() == 1 && notices[0].find("Unsent save, box 2") != std::string::npos, "and the player is told");
        std::filesystem::remove_all(card.folder());
    }
    // A state of 0.3.2 names no character: box 1's, when the revision is the one it was based on.
    for (const bool same : {true, false}) {
        const OnlineCard card(fresh_folder("legacy"));
        card.write(card_with_record(nullptr, make_record(5, 3), 0, false, 0));
        card.set_state({7, 60, true, 0, 5});
        FakeHttp http;
        auto sync = make_sync(card, http, {1, 12});
        std::string error;
        check(sync.enter(loaded({1, 12}, same ? 7 : 9, make_record(5, 1), 10), error), "enter");
        check(http.sent.size() == (same ? 1u : 0u) && backups(card) == (same ? 0u : 1u), "0.3.2's unsent save");
        if (same) check(body_number(http.sent[0].second) == 12 && card.state().character == 12, "it goes up with the number");
        std::filesystem::remove_all(card.folder());
    }
}

// The character ended while it was played: the save goes into the backups, nothing is read again, nothing is retried, and
// the visit has to end.
void the_character_ended_meanwhile() {
    for (const auto& r : {refused(409, "character_replaced"), refused(404, "box_empty")}) {
        const Which which{3, kNumber};
        const OnlineCard card(fresh_folder("ended"));
        FakeHttp http;
        auto sync = make_sync(card, http, which);
        std::string error;
        check(sync.enter(loaded(which, 7, make_record(5, 1), 10), error), "enter");
        sync.auto_save(make_record(5, 2), CharacterSync::Why::stage_change);
        sync.auto_save(make_record(5, 3), CharacterSync::Why::stage_change);
        auto [id, put] = http.take();
        (void)put;
        sync.on_response(id, r);
        check(http.sent.empty() && sync.blocked() && sync.idle() && !sync.ended().empty(), "it stops: " + r.body);
        check(backups(card) == 1 && !card.state().pending, "one backup, nothing pending");
        sync.auto_save(make_record(5, 4), CharacterSync::Why::leave);
        sync.tick(1000);
        check(http.sent.empty() && backups(card) == 1, "the leaving save goes there too");
        const auto file = std::filesystem::directory_iterator(card.backups())->path();
        check(record_of_box(*dw4::save::read_whole_file(file), 2) == make_record(5, 4), "the newest is kept");
        std::filesystem::remove_all(card.folder());
    }
    // At the entry's unsent save, and at the look after a conflict: no room, no new game.
    const Which which{3, kNumber};
    const OnlineCard card(fresh_folder("endedentry"));
    CardCacheState s{7, 60, true, 2, 5};
    s.character = kNumber;
    card.write(card_with_record(nullptr, make_record(5, 3), 2, false, 0));
    card.set_state(s);
    FakeHttp http;
    auto sync = make_sync(card, http, which);
    std::string error;
    check(sync.enter(loaded(which, 7, make_record(5, 1), 10), error), "enter");
    check(!sync.settle([&](std::uint64_t) { return refused(409, "character_replaced"); }, error) && error == sync.ended(), "not settled: " + error);
    check(backups(card) == 1 && !card.state().pending, "kept aside");
    {
        const OnlineCard other(fresh_folder("endedlook"));
        FakeHttp h;
        auto l = make_sync(other, h, which);
        check(l.enter(loaded(which, 7, make_record(5, 1), 10), error), "enter");
        l.auto_save(make_record(5, 2), CharacterSync::Why::stage_change);
        auto [id, put] = h.take();
        (void)put;
        l.on_response(id, answer(409, "{\"code\":\"revision_conflict\",\"currentRevision\":9}"));
        check(l.ended().empty(), "a conflict alone ends nothing");
        l.on_response(h.take().first, refused(409, "character_replaced"));
        check(!l.ended().empty() && backups(other) == 1, "the look says it ended");
        std::filesystem::remove_all(other.folder());
    }
    std::filesystem::remove_all(card.folder());
}

// Refusals that say nothing about the character: the save waits.
void a_locked_box_or_a_hold_keeps_the_save() {
    const Which which{2, kNumber};
    const OnlineCard card(fresh_folder("locked"));
    FakeHttp http;
    auto sync = make_sync(card, http, which);
    std::string error;
    check(sync.enter(loaded(which, 7, make_record(5, 1), 10), error), "enter");
    sync.auto_save(make_record(5, 2), CharacterSync::Why::stage_change);
    sync.on_response(http.take().first, refused(503, "character_on_hold"));
    sync.tick(20);
    sync.on_response(http.take().first, answer(404, "<html></html>"));
    check(card.state().pending && sync.ended().empty() && !sync.blocked(), "a 404 without a code is a server that is not ready");
    sync.tick(40);
    sync.on_response(http.take().first, refused(403, "box_locked"));
    check(card.state().pending && card.state().revision == 7 && sync.ended().empty() && backups(card) == 0, "locked: it waits");
    std::filesystem::remove_all(card.folder());
}

// The relay opened another box than the one entered: nothing goes up, the save waits for this character's next visit.
void another_box_was_opened() {
    const Which which{2, kNumber};
    const OnlineCard card(fresh_folder("wrongbox"));
    FakeHttp http;
    auto sync = make_sync(card, http, which);
    std::string error;
    check(sync.enter(loaded(which, 7, make_record(5, 1), 10), error), "enter");
    sync.wrong_box();
    sync.auto_save(make_record(5, 2), CharacterSync::Why::leave);
    check(http.sent.empty() && sync.idle() && card.state().pending && card.state().revision == 7, "kept here");
    check(record_of_box(*card.read(), 1) == make_record(5, 2) && sync.take_notices().size() == 1, "and told once");
    std::filesystem::remove_all(card.folder());
}

// What the server's answers mean for the visit.
void entries_and_tickets() {
    namespace chars = characters_api;
    const auto entry = [](const char* fields) { return *api::parse_world_entry(answer(200, std::string("{\"ticket\":\"T\"") + fields + "}")); };
    check(api::opened(entry(",\"box\":2,\"character\":9000000001"), 2, kNumber), "what was asked for");
    check(!api::opened(entry(",\"box\":1,\"character\":9000000001"), 2, kNumber) && !api::opened(entry(",\"box\":2,\"character\":5"), 2, kNumber) &&
              !api::opened(entry(",\"box\":2"), 2, kNumber) && !api::opened(entry(""), 1, 0),
          "another box, another character, nothing said");
    check(api::opened(entry(",\"box\":1"), 1, 0) && api::opened(entry(",\"box\":1,\"character\":5"), 1, 0), "box 1 without a number");

    check(chars::visit_end(refused(404, "box_empty")).find("has ended") != std::string::npos, "the visit ends: nobody lives in the box");
    // (The server says it of a character that ended, and of a living one while another device plays another box.)
    const auto replaced = chars::visit_end(refused(409, "character_replaced"));
    check(replaced.find("Another of your characters is being played") != std::string::npos && replaced.find(", or this one has ended") != std::string::npos,
          "the visit ends, for one of two reasons: " + replaced);
    for (const char* code : {"box_locked", "account_inactive", "world_barred", "password_change_required"})
        check(chars::visit_end(refused(403, code)) == "The server's text.", std::string("with the server's words: ") + code);
    check(!chars::visit_end(answer(401, "")).empty() && !chars::visit_end(refused(426, "client_outdated")).empty(), "a login that ended, an outdated game");
    for (const auto& r : {answer(0, ""), answer(429, ""), refused(503, "maintenance"), refused(503, "relay_unavailable"), answer(502, "<html></html>"),
                          refused(429, "rate_limited"), answer(404, ""), answer(403, "<html></html>")})
        check(chars::visit_end(r).empty(), "it asks again: " + std::to_string(r.status) + r.body);

    chars::List list;
    for (int i = 0; i < 4; ++i) list.boxes[std::size_t(i)].box = i + 1;
    list.boxes[0].state = chars::BoxState::living;
    list.boxes[0].character = 12;
    check(!chars::shows_boxes(list), "one character, one box: as before");
    list.boxes[2].state = chars::BoxState::taken;
    list.boxes[2].character = 13;
    check(chars::shows_boxes(list), "somebody is in box 3");
    list.boxes[2] = {.box = 3};
    list.ended.push_back({.character = 14, .box = 1});
    check(!chars::shows_boxes(list), "box 1's erased one alone");
    list.ended.push_back({.character = 15, .box = 2});
    check(chars::shows_boxes(list), "one of box 2 can come back");
    list.ended.clear();
    list.max_boxes = 4;
    check(chars::shows_boxes(list), "four boxes open");

    list.boxes[1].state = chars::BoxState::living;
    list.boxes[1].character = kNumber;
    check(!chars::plays_another(list, 1, 12), "nobody plays");
    list.boxes[1].playing = true;
    check(chars::plays_another(list, 1, 12) && !chars::plays_another(list, 1, 11), "box 2 is played, box 1 has still this character");
    list.boxes[0].playing = true;
    check(!chars::plays_another(list, 1, 12), "box 1 is played");
}
} // namespace

int main() {
    try {
        folders_and_state();
        a_new_character_in_box_two();
        only_not_started_is_a_new_game();
        a_save_of_the_box_before();
        the_character_ended_meanwhile();
        a_locked_box_or_a_hold_keeps_the_save();
        another_box_was_opened();
        entries_and_tickets();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
