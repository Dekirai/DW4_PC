// The unsent saves of the boxes that are not played (src/game/online/unsent_saves.hpp), against a scripted server: which go
// up, which wait, which become backups, and that nothing of it is a load or touches the box that is played.
#include "online_character_fakes.hpp"

#include "online/characters_api.hpp"
#include "online/unsent_saves.hpp"
#include "online_run.hpp"

#include <iostream>

namespace {
using namespace dw4::test;
constexpr std::int64_t kNumber = 9000000001;

struct Server {
    std::deque<std::optional<HttpResponse>> answers;
    std::vector<HttpRequest> asked;
    AskServer ask() {
        return [this](HttpRequest r) -> std::optional<HttpResponse> {
            asked.push_back(std::move(r));
            check(!answers.empty(), "an unexpected request: " + asked.back().method + " " + asked.back().path);
            auto a = std::move(answers.front());
            answers.pop_front();
            return a;
        };
    }
};

HttpResponse refused(int status, const char* code) { return answer(status, std::string("{\"code\":\"") + code + "\"}"); }

HttpResponse look(int revision, const CharacterRecord& record, int reward_base = 0, const std::string& digest = {}, int box = 2,
                  std::int64_t number = kNumber) {
    auto body = character_json(revision, record, 50, reward_base, digest);
    body.insert(1, "\"box\":" + std::to_string(box) + ",\"character\":" + std::to_string(number) + ",");
    return answer(200, body);
}

// Box 2 with an unsent level 9 on revision 7.
OnlineCard unsent(const char* name, int revision = 7, const std::string& sent = {}) {
    const OnlineCard card(fresh_folder(name));
    check(card.write(card_with_record(nullptr, make_record(5, 9), 1, false, 0)), "the cache file");
    CardCacheState s{revision, 60, true, 1, 5};
    s.character = kNumber;
    s.sent = sent;
    check(card.set_state(s), "its state");
    return card;
}

std::size_t backups(const OnlineCard& card) {
    std::error_code ec;
    std::size_t n = 0;
    for (const auto& e : std::filesystem::directory_iterator(card.backups(), ec)) n += e.is_regular_file();
    return n;
}

character_api::Context context() {
    character_api::Context c;
    c.protocol = dw4::game::kOnlineProtocol;
    return c;
}

UnsentSave send(const OnlineCard& card, Server& server, std::int64_t number = 0, int box = 2) {
    return send_unsent_save(card, {box, number}, context(), server.ask());
}

void it_goes_up() {
    const auto card = unsent("up");
    Server server;
    server.answers = {look(7, make_record(5, 8)), answer(200, "{\"revision\":8}")};
    check(send(card, server) == UnsentSave::sent, "sent");
    check(server.asked[0].method == "GET" && server.asked[0].path == "/online-characters/2?character=" + std::to_string(kNumber), "a look, never a load");
    const auto& put = server.asked[1];
    check(put.path == "/online-characters/2" && header(put, "If-Match") == "\"7\"" && body_record(put) == make_record(5, 9) &&
              (*json::parse(put.body))["character"].i64() == kNumber && (*json::parse(put.body))["playSeconds"].i64() == 60,
          "the save, with its number");
    check(!card.state().pending && card.state().revision == 8 && card.state().character == kNumber && backups(card) == 0, "settled");
    // Nothing left: not even a look.
    Server quiet;
    check(send(card, quiet) == UnsentSave::none && quiet.asked.empty(), "nothing to ask");
    std::filesystem::remove_all(card.folder());
}

void rewards_and_lost_answers() {
    {   // Rewards were credited on the revision the save is based on: the server merges on that one.
        const auto card = unsent("reward");
        Server server;
        server.answers = {look(9, make_record(5, 8), 7), answer(200, "{\"revision\":10}")};
        check(send(card, server) == UnsentSave::sent && header(server.asked[1], "If-Match") == "\"7\"", "on the revision below the rewards");
        std::filesystem::remove_all(card.folder());
    }
    {   // The server has it: its answer was lost.
        const auto card = unsent("held", 7, record_digest(make_record(5, 9)));
        Server server;
        server.answers = {look(8, make_record(5, 9))};
        check(send(card, server) == UnsentSave::none && !card.state().pending && card.state().revision == 8 && backups(card) == 0, "held");
        std::filesystem::remove_all(card.folder());
    }
    {   // This one's answer is lost: it stays pending, and the next look finds it.
        const auto card = unsent("lost");
        Server server;
        server.answers = {look(7, make_record(5, 8)), std::nullopt};
        check(send(card, server) == UnsentSave::waits && card.state().pending && card.state().sent == record_digest(make_record(5, 9)), "named before it left");
        server.answers = {look(8, make_record(5, 9))};
        check(send(card, server) == UnsentSave::none && !card.state().pending, "found at the next look");
        std::filesystem::remove_all(card.folder());
    }
    {   // The same record again, but a second id only the waiting save held. Lose the second answer too.
        const auto record = make_record(5, 9);
        const auto card = unsent("held_more_staff", 7, record_digest(record));
        auto state = card.state();
        state.pending_digest = pending_digest(record);
        state.staff_ops = {70, 71};
        state.later_staff_ops = {71};
        check(card.set_state(state), "the waiting save of box 2");
        Server server;
        server.answers = {look(8, record), std::nullopt};
        check(send(card, server) == UnsentSave::waits && server.asked.size() == 2, "one more PUT");
        const auto body = json::parse(server.asked[1].body);
        check(header(server.asked[1], "If-Match") == "\"8\"" && body && (*body)["staffOps"].items.size() == 1 &&
                  (*body)["staffOps"].items[0].i64() == 71 && card.state().later_staff_ops.empty(), "only the later id");
        server.answers = {look(9, record)};
        check(send(card, server) == UnsentSave::none && server.asked.size() == 3 && !card.state().pending, "no third PUT");
        std::filesystem::remove_all(card.folder());
    }
    {   // The first save of a box that was taken.
        const auto card = unsent("first", 0);
        Server server;
        server.answers = {refused(404, "character_not_started"), answer(201, "{\"revision\":31}")};
        check(send(card, server) == UnsentSave::sent && header(server.asked[1], "If-None-Match") == "*" && card.state().revision == 31, "the first save");
        std::filesystem::remove_all(card.folder());
    }
}

void what_waits() {
    const std::vector<std::optional<HttpResponse>> no{std::nullopt,          answer(0, ""),          answer(429, ""), answer(502, "<html></html>"), answer(404, ""),
                                                      refused(401, "login"), refused(403, "box_locked"), refused(503, "character_on_hold")};
    const auto card = unsent("waits");
    auto as_before = card.state();
    for (const auto& a : no) {
        Server server;
        server.answers = {a};
        check(send(card, server) == UnsentSave::waits && card.state() == as_before && backups(card) == 0, "the look: " + (a ? a->body : "no answer"));
    }
    // (The state keeps the digest of what went up when the server may have written it.)
    for (const auto& a : no) {
        Server server;
        server.answers = {look(7, make_record(5, 8)), a};
        const bool open = !a || a->status == 0 || a->status >= 500;
        check(send(card, server) == UnsentSave::waits && card.state().pending && card.state().revision == 7 && backups(card) == 0 &&
                  card.state().sent.empty() == !open,
              "the upload: " + (a ? a->body : "no answer"));
        card.set_state(as_before);
    }
    Server race;
    race.answers = {look(7, make_record(5, 8)), answer(409, "{\"code\":\"revision_conflict\",\"currentRevision\":7}")};
    check(send(card, race) == UnsentSave::waits && card.state().pending, "a race the server lost");
    // Another character's answer, and an unsent first save of a character that has saves now.
    Server other;
    other.answers = {look(7, make_record(5, 8), 0, {}, 2, 4)};
    check(send(card, other) == UnsentSave::waits, "another character's record");
    std::filesystem::remove_all(card.folder());
}

void what_becomes_a_backup() {
    const auto kept = [](const char* name, std::vector<std::optional<HttpResponse>> answers, int revision = 7) {
        const auto card = unsent(name, revision);
        Server server;
        server.answers = {answers.begin(), answers.end()};
        check(send(card, server) == UnsentSave::aside && backups(card) == 1 && !card.state().pending && server.answers.empty(), name);
        const auto file = std::filesystem::directory_iterator(card.backups())->path();
        check(record_of_box(*dw4::save::read_whole_file(file), 1) == make_record(5, 9), std::string(name) + ": the save");
        std::filesystem::remove_all(card.folder());
    };
    kept("ended_look", {refused(409, "character_replaced")});
    kept("empty_look", {refused(404, "box_empty")});
    kept("went_on", {look(9, make_record(5, 12))});
    kept("another_unique", {look(7, make_record(6, 1))});
    kept("ended_upload", {look(7, make_record(5, 8)), refused(409, "character_replaced")});
    kept("empty_upload", {look(7, make_record(5, 8)), refused(404, "box_empty")});
    kept("conflict", {look(7, make_record(5, 8)), answer(409, "{\"code\":\"revision_conflict\",\"currentRevision\":8}")});
    kept("refused", {look(7, make_record(5, 8)), refused(422, "invalid_record")});
    kept("first_too_late", {look(3, make_record(6, 2))}, 0);
}

// A save with the extra form (Kuzuhamon Maid Mode): her right is the account's, and a look names her only once this login's
// game knows her.
void with_the_extra_form() {
    using dw4::save::ExtraForm;
    // Box 2 as the server holds it, her row named or not.
    const auto extra_look = [](int revision, const CharacterRecord& record, bool named) {
        const auto put = json::parse(character_api::put_request(record, 1, 0, {}).body);
        const auto text = [&](const char* key) { return (*put)[key].str().value_or(""); };
        return answer(200, "{\"box\":2,\"character\":" + std::to_string(kNumber) + ",\"revision\":" + std::to_string(revision) + ",\"record\":\"" + text("record") +
                               "\",\"playSeconds\":50,\"flagged\":false,\"summary\":{},\"kuzuhamonUnlocked\":" +
                               (named ? "true,\"extraForm\":\"" + text("extraForm") + "\"}" : std::string("false,\"extraForm\":null}")));
    };
    const auto unsent_extra = [](const char* name, int revision, const CharacterRecord& save) {
        const OnlineCard card(fresh_folder(name));
        check(card.write(card_with_record(nullptr, save, 1, false, 0)), "the cache file");
        CardCacheState s{revision, 60, true, 1, 5};
        s.character = kNumber;
        s.pending_digest = pending_digest(save);
        s.base_digest = std::string(64, 'a');
        s.base_extra = std::string(64, 'b');
        check(card.set_state(s), "its state");
        return card;
    };
    const auto extra_of = [](const CharacterRecord& r) { return (*json::parse(character_api::put_request(r, 1, 0, {}).body))["extraForm"].str().value_or(""); };
    for (const bool active : {true, false}) {
        const auto save = make_extra_record(5, 9, ExtraForm{active, 12, 400});
        const auto servers = make_extra_record(5, 8, ExtraForm{false, 11, 0});
        // The look does not name her (a new login, or the right is gone): neither sent nor given up, her box's load decides.
        const auto card = unsent_extra(active ? "extra_played" : "extra_resting", 7, save);
        const auto before = card.state();
        Server unnamed;
        unnamed.answers = {extra_look(7, servers, false)};
        check(send(card, unnamed) == UnsentSave::waits && card.state() == before && backups(card) == 0, "it waits for its box's own load");
        // Named: the save goes up with her row and with what the game held of both.
        Server named;
        named.answers = {extra_look(7, servers, true), std::nullopt};
        check(send(card, named) == UnsentSave::waits, "its answer is lost");
        const auto body = json::parse(named.asked[1].body);
        check(body && (*body)["extraForm"].str() == extra_of(save) && (*body)["baseDigest"].str() == std::string(64, 'a') &&
                  (*body)["baseExtraDigest"].str() == std::string(64, 'b'),
              "her row and both digests go up");
        const auto state = card.state();
        check(state.pending && state.sent == record_digest(save) && state.sent_extra == extra_digest(save) && state.pending_digest == before.pending_digest,
              "the state names both parts before they leave");
        // The server took it after all: found by both digests, not by the record's alone.
        Server other;
        auto elsewhere = save;
        ++elsewhere.extra->exp;
        const auto kept = card.state();
        other.answers = {extra_look(8, elsewhere, true)};
        check(send(card, other) == UnsentSave::aside && backups(card) == 1, "another row of her: another game's save");
        card.set_state(kept);
        Server held;
        held.answers = {extra_look(8, save, true)};
        check(send(card, held) == UnsentSave::none && !card.state().pending && card.state().revision == 8 && card.state().sent_extra.empty(), "the server holds it");
        std::filesystem::remove_all(card.folder());
    }
    {   // A first save cannot have her: a character without one was never loaded with her.
        const auto card = unsent_extra("extra_first", 0, make_extra_record(5, 9, ExtraForm{false, 1, 0}));
        Server server;
        server.answers = {refused(404, "character_not_started")};
        check(send(card, server) == UnsentSave::waits && card.state().pending, "no first save with her");
        std::filesystem::remove_all(card.folder());
    }
    {   // Granted since that save: the server's row goes with it, not in use.
        const auto card = unsent("extra_granted");
        const auto servers = make_extra_record(5, 8, ExtraForm{false, 30, 0});
        Server server;
        server.answers = {extra_look(7, servers, true), answer(200, "{\"revision\":8}")};
        check(send(card, server) == UnsentSave::sent, "sent");
        const auto body = json::parse(server.asked[1].body);
        check(body && (*body)["extraForm"].str() == extra_of(servers) && body_record(server.asked[1]) == make_record(5, 9), "with the server's row of her");
        std::filesystem::remove_all(card.folder());
    }
}

// All boxes of an account before Play: the played one is left alone, a state of 0.3.2 is box 1's.
void all_boxes() {
    const auto folder = fresh_folder("all");
    const auto put = [&](int box, std::int64_t number) {
        const OnlineCard card(online_card_folder(folder, "Kim", box));
        card.write(card_with_record(nullptr, make_record(std::uint32_t(10 + box), 9), box - 1, false, 0));
        CardCacheState s{7, 60, true, box - 1, std::uint32_t(10 + box)};
        s.character = number;
        card.set_state(s);
    };
    put(1, 0);
    put(2, 102);
    put(3, 103);
    Server server;
    server.answers = {look(7, make_record(11, 8), 0, {}, 1, 101), answer(200, "{\"revision\":8}"), refused(409, "character_replaced")};
    const auto told = send_unsent_saves(folder, "Kim", 2, 101, context(), server.ask());
    check(server.asked.size() == 3 && server.asked[1].path == "/online-characters/1" && (*json::parse(server.asked[1].body))["character"].i64() == 101 &&
              server.asked[2].path == "/online-characters/3?character=103",
          "boxes 1 and 3");
    check(OnlineCard(online_card_folder(folder, "Kim", 2)).state().pending, "the played box's is its own load's");
    check(told.size() == 2 && told[0].find("box 1") != std::string::npos && told[1].starts_with("Unsent save, box 3:"), "the player is told");
    // Without box 1's number (nobody lives there) a save of 0.3.2 waits.
    put(1, 0);
    Server quiet;
    check(send_unsent_saves(folder, "Kim", 2, 0, context(), quiet.ask()).empty() && quiet.asked.empty(), "it waits");
    std::filesystem::remove_all(folder);
}
} // namespace

int main() {
    try {
        it_goes_up();
        rewards_and_lost_answers();
        what_waits();
        what_becomes_a_backup();
        with_the_extra_form();
        all_boxes();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
