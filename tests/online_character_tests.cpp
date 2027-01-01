// The online character without a server (docs/SEAMLESS.md 9): base64, the
// request bodies and answers of /online-character, the virtual card (the
// record in a box of both data copies, the cache state) and the upload state
// machine with a scripted HTTP worker: create, If-Match, the newest save
// winning while one is in flight, unchanged saves skipped, 409 (stop, keep the
// local cache, reload the server's character), a record of another
// character, retries after 429 and network errors (a lost answer's save again
// first when a newer one waits), the recovery of an unsent
// save at the next room entry.
#include "online_character_fakes.hpp"

#include "online/achievement_api.hpp"
#include "online/character.hpp"
#include "online/cloud_save.hpp"
#include "online/json.hpp"

#include "dw4/card_store.hpp"
#include "dw4/engine/extra_forms.hpp"
#include "dw4/save_data.hpp"

#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::test;

// What the game says it holds for the PUT's If-Match ("": not named).
std::string base_digest(const HttpRequest& r) {
    const auto v = json::parse(r.body);
    check(v.has_value(), "the PUT body is JSON");
    return (*v)["baseDigest"].str().value_or("");
}

// GM4b (character.hpp, "The staff ops an upload names").
using Ids = std::vector<std::uint32_t>;
Ids body_staff_ops(const HttpRequest& r) {
    const auto v = json::parse(r.body);
    check(v && v->find("staffOps") && (*v)["staffOps"].kind == json::Value::Kind::array, "the PUT carries staffOps (an array)");
    Ids out;
    for (const auto& item : (*v)["staffOps"].items) out.push_back(std::uint32_t(item.i64().value_or(0)));
    return out;
}

void base64_round_trip() {
    for (std::size_t n = 0; n < 40; ++n) {
        std::vector<std::uint8_t> bytes(n);
        for (std::size_t i = 0; i < n; ++i) bytes[i] = std::uint8_t(i * 37 + 11);
        const auto text = base64_encode(bytes);
        check(text.size() == (n + 2) / 3 * 4, "base64 length");
        check(base64_decode(text) == bytes, "base64 round trip " + std::to_string(n));
    }
    check(base64_encode(std::vector<std::uint8_t>{'M', 'a', 'n'}) == "TWFu", "RFC 4648 vector");
    check(base64_encode(std::vector<std::uint8_t>{'M', 'a'}) == "TWE=", "one pad");
    check(!base64_decode("TWE") && !base64_decode("TW=u") && !base64_decode("T!E="), "malformed base64");
}

void requests() {
    const auto record = make_record(77, 5);
    character_api::Context ctx;
    ctx.room_code = "ABC123";
    ctx.players = 3;
    ctx.room_players = 7;
    ctx.difficulty = 1;
    ctx.protocol = 44;
    ctx.client_version = "0.56.0";
    const auto create = character_api::put_request(record, 0, 120, ctx);
    check(create.method == "PUT" && create.path == "/online-character", "PUT /online-character");
    check(header(create, "If-None-Match") == "*" && header(create, "If-Match").empty(), "a create sends If-None-Match: *");
    const std::string held(64, 'a');
    check(base_digest(character_api::put_request(record, 7, 130, ctx, {}, {}, held)) == held, "an update names what the game holds");
    check(create.body.find("baseDigest") == std::string::npos && character_api::put_request(record, 0, 130, ctx, {}, {}, held).body.find("baseDigest") ==
              std::string::npos, "a create is based on nothing");
    const auto update = character_api::put_request(record, 7, 130, ctx);
    check(update.body.find("baseDigest") == std::string::npos, "not known: not named");
    check(header(update, "If-Match") == "\"7\"", "an update sends If-Match with the revision");
    const auto v = json::parse(update.body);
    check(v && (*v)["playSeconds"].i64() == 130, "play seconds");
    check((*v)["context"]["roomCode"].str() == "ABC123" && (*v)["context"]["players"].i64() == 3 && (*v)["context"]["difficulty"].i64() == 1 &&
              (*v)["context"]["cheats"].flag() == false && (*v)["context"]["saveStateLoaded"].flag() == false &&
              (*v)["context"]["protocol"].i64() == 44 && (*v)["context"]["roomPlayers"].i64() == 7,
          "the ranked play context");
    {
        auto alone = ctx;
        alone.room_players = 0;
        const auto a = json::parse(character_api::put_request(record, 7, 130, alone).body);
        check(a && !(*a)["context"].find("roomPlayers"), "no roomPlayers when the room's size is unknown");
    }
    {
        // The engine's real flags, no constant (SEAMLESS.md 9.1.10).
        auto cheated = ctx;
        cheated.cheats = true;
        const auto a = json::parse(character_api::put_request(record, 7, 130, cheated).body);
        check(a && (*a)["context"]["cheats"].flag() == true && (*a)["context"]["rebalanced"].flag() == false, "cheats on in the context");
        auto rebalanced = ctx;
        rebalanced.rebalanced = true;
        const auto b = json::parse(character_api::put_request(record, 7, 130, rebalanced).body);
        check(b && (*b)["context"]["cheats"].flag() == false && (*b)["context"]["rebalanced"].flag() == true, "rebalancing in the context");
        dw4::game::online::achievements::ReportContext report;
        report.cheats = true;
        const auto r = json::parse(dw4::game::online::achievements::context_json(report));
        check(r && (*r)["cheats"].flag() == true && (*r)["rebalanced"].flag() == false, "cheats on in the achievement context");
        report.cheats = false;
        report.rebalanced = true;
        const auto q = json::parse(dw4::game::online::achievements::context_json(report));
        check(q && (*q)["cheats"].flag() == false && (*q)["rebalanced"].flag() == true, "rebalancing in the achievement context");
    }
    check(body_record(update) == record, "the record travels as base64");

    const auto c = character_api::parse_character(answer(200, character_json(4, record, 999)));
    check(c && c->revision == 4 && c->record == record && c->play_seconds == 999, "GET answer");
    check(!character_api::parse_character(answer(404, "{\"code\":\"no_online_character\"}")), "404 is no character");
    check(!character_api::parse_character(answer(200, "{\"revision\":4,\"record\":\"AAAA\"}")), "a short record is refused");
    check(character_api::parse_saved(answer(201, "{\"revision\":1,\"summary\":{}}")) == 1, "PUT 201");
    const auto conflict = answer(409, "{\"type\":\"urn:dw4online:problem:revision_conflict\",\"title\":\"changed\",\"status\":409,"
                                      "\"code\":\"revision_conflict\",\"currentRevision\":9}");
    check(character_api::problem_code(conflict) == "revision_conflict" && character_api::current_revision(conflict) == 9, "409 answer");
    const auto reset = character_api::reset_request("pw \"x\"");
    check(reset.method == "POST" && reset.path == "/online-character/reset" && json::parse(reset.body).has_value(), "reset request");
}

void card_layout() {
    const auto a = make_record(1, 3, "Alpha"), b = make_record(2, 9, "Beta");
    auto gci = card_with_record(nullptr, a, 0, false, 12345);
    check(gci.size() == dw4::save::kGciEntrySize + dw4::save::kFileSize, "a whole GCI");
    check(dw4::save::valid_save_gci(gci), "both copies pass the game's check");
    check(record_of_box(gci, 0) == a, "box 0 holds the record");
    check(record_of_box(gci, 1) && !record_used(*record_of_box(gci, 1)), "the other boxes are empty");
    const auto records = dw4::save::read_file(std::span<const std::uint8_t>(gci).subspan(dw4::save::kGciEntrySize));
    check(records && (*records)[0].unique == 1 && (*records)[0].level == 3 && dw4::save::name_from_card((*records)[0].name) == "Alpha",
          "the game's reader sees the character");
    check(record_unique(a) == 1 && record_name(a) == "Alpha" && record_used(a), "record fields");
    // A second box keeps the first (the save room's other boxes), unless asked otherwise.
    const auto both = card_with_record(&gci, b, 2, true, 0);
    check(record_of_box(both, 0) == a && record_of_box(both, 2) == b, "keep the other boxes");
    check(std::equal(gci.begin(), gci.begin() + 0x40 + 0x2000, both.begin()), "entry and header stay");
    const auto only = card_with_record(&both, b, 0, false, 0);
    check(record_of_box(only, 0) == b && !record_used(*record_of_box(only, 2)), "a room entry's card holds only the online character");
    // A damaged copy 1 falls back to copy 2.
    auto damaged = both;
    damaged[dw4::save::kGciEntrySize + 0x2000 + 100] ^= 0xFF;
    check(record_of_box(damaged, 2) == b, "the second copy");
    auto local = *records;
    local[0].extra = dw4::save::ExtraForm{false, 9, 111};
    local[0].flags[dw4::engine::extra_forms::normal_finished_flag] = 1; // (an offline save has her by its own story)
    const auto file = dw4::save::write_file({}, local);
    std::copy(file.begin(), file.end(), gci.begin() + dw4::save::kGciEntrySize);
    check(!record_of_box(gci, 0) && !record_of_box(gci, 0, true) && record_of_box(gci, 1),
          "Offline form progress cannot be sent as an online character, even in a normal form or by an account that has the form");
    check(!character_box(gci, 0), "Play skips a save that uses the offline unlock");
    // All four positions must work with a server grant. The in-memory card
    // may also have an earlier character when the player opens a different box.
    for (int i = 0; i < int(dw4::save::kRecordsPerCopy); ++i) {
        auto granted = b;
        granted.extra = dw4::save::ExtraForm{false, 9, 111};
        granted.extra->skill.fill(1);
        const auto single = card_with_record(nullptr, granted, i, false, 0);
        const auto several = card_with_record(&only, granted, i, true, 0);
        check(character_box(single, 0) == i && character_box(single, 3) == i, "Play finds the form in every position");
        check(character_box(several, i) == i && record_of_box(several, i, true) == granted,
              "Play prefers the selected character with extra progress");
    }
    check(character_box(both, 0) == 0 && character_box(both, 1) == 2 && character_box(both, 3) == 0, "the first used box, asked from the online character's on");
    const auto none = dw4::save::write_file({}, {});
    auto unused = gci;
    std::copy(none.begin(), none.end(), unused.begin() + dw4::save::kGciEntrySize);
    check(!character_box(unused, 0), "no character on a card without one");
}

void cache_state() {
    const OnlineCard card(fresh_folder("state"));
    check(card.state() == CardCacheState{}, "no state file: defaults");
    const CardCacheState s{12, 3600, true, 2, 4242};
    check(card.set_state(s) && card.state() == s, "state round trip");
    const CardCacheState sent{12, 3600, true, 2, 4242, record_digest(make_record(4242, 3))};
    check(sent.sent.size() == 64 && card.set_state(sent) && card.state() == sent, "state round trip with the unsettled save's digest");
    const CardCacheState held{12, 3600, false, 2, 4242, {}, {}, {}, record_digest(make_record(4242, 5))};
    check(card.set_state(held) && card.state() == held, "state round trip with the digest of what the game holds");
    // The digest leaves the story bytes out (the server composes the account's own story into what it keeps).
    auto storied = make_record(4242, 3);
    storied[dw4::save::kStoryOffset + 5] = 1;
    check(record_digest(storied) == sent.sent && record_digest(make_record(4242, 4)) != sent.sent, "the digest is the record outside the story");
    const auto store = card.store();
    check(store.kind() == dw4::save::CardStore::Kind::memory && store.save_path(0) == card.file(), "slot A in memory, its crash copy the cache file");
    check(!store.slot_exists(1), "card B is absent");
    check(online_card_folder("x", "Kim.Lee") == std::filesystem::path("x") / "kim_lee", "account folder");
    std::filesystem::remove_all(card.folder());
}

CharacterSync make_sync(const OnlineCard& card, FakeHttp& http, bool guest = false) {
    CharacterSync::Config config;
    config.card = card;
    config.guest = guest;
    config.context.protocol = 44;
    config.submit = [&http](HttpRequest r) { return http.submit(std::move(r)); };
    return CharacterSync(config);
}

void extra_form_saves() {
    namespace save = dw4::save;
    using Why = CharacterSync::Why;
    auto active = save::decode(make_record(42, 1).bytes);
    active.digimon = "p_agumon";
    active.base_isuse[0] = 1;
    active.base_level[0] = 1;
    active.level = 2;
    active.hp = 91;
    active.mp = 17;
    active.max_mp = 40;
    active.extra = save::ExtraForm{true, 2, 341};
    active.extra->skill.fill(1);
    active.extra->upcnt[3] = 7;
    const CharacterRecord local{save::encode(active), active.extra};
    const auto box = save::encode_box(active);
    const auto tail = base64_encode(std::span(box).subspan(save::kRecordSize, 100));
    active.level = 1;
    const CharacterRecord base{save::encode(active)};
    const auto get = [&](int rev, bool unlocked, const std::string& extra) {
        std::string body = character_json(rev, base, 0);
        body.pop_back();
        body += unlocked ? ",\"kuzuhamonUnlocked\":true" : ",\"kuzuhamonUnlocked\":false";
        if (!extra.empty()) body += ",\"extraForm\":\"" + extra + "\"";
        return answer(200, body + "}");
    };
    const auto initial = character_api::parse_character(get(2, true, ""));
    check(initial && initial->record.extra && !initial->record.extra->active && initial->record.extra->level == 1 &&
              initial->record.extra->skill[8] == 1 && initial->record.bytes == base.bytes,
          "a new server grant starts at level one and keeps the original character");
    {
        const OnlineCard before(fresh_folder("earned_form"));
        FakeHttp wire;
        auto playing = make_sync(before, wire);
        std::string error;
        check(playing.enter(get(2, false, ""), error) && !playing.kuzuhamon_unlocked(), "started without a form");
        playing.earned_kuzuhamon();
        playing.auto_save(initial->record, Why::stage_change);
        const auto upload = wire.take().second;
        check(playing.kuzuhamon_unlocked() && header(upload, "If-Match") == "\"2\"" &&
              upload.body.find("\"extraForm\"") != std::string::npos, "the running character saves the first earned row on its existing revision");
    }
    check(!character_api::parse_character(get(2, true, "AAAA")), "the tail must contain exactly 100 bytes");
    auto invalid = box;
    invalid[save::kRecordSize + 11] ^= 1;
    check(!character_api::parse_character(get(2, true, base64_encode(std::span(invalid).subspan(save::kRecordSize, 100)))),
          "the extra row belongs to this character's UNIQUE");
    const auto locked = character_api::parse_character(get(2, false, tail));
    check(locked && locked->record == base, "a tail without a server grant confers no form");
    check(record_digest(base) == record_digest(local), "the reward digest uses the unmodified retail form's level");
    auto other = make_record(42, 17);
    auto inactive = other;
    inactive.extra = local.extra;
    inactive.extra->active = false;
    const auto request_inactive = character_api::put_request(inactive, 3, 0, {});
    check(body_record(request_inactive) == other && request_inactive.body.find("\"extraForm\"") != std::string::npos,
          "switching back to another species preserves its own level and the inactive row");
    check(character_api::put_request(other, 3, 0, {}).body.find("\"extraForm\"") == std::string::npos,
          "the original request layout is unchanged without a grant");

    const OnlineCard card(fresh_folder("extra_form"));
    FakeHttp http;
    auto sync = make_sync(card, http);
    std::string error;
    check(sync.enter(get(2, true, tail), error) && sync.kuzuhamon_unlocked(), "enter with a server grant");
    const auto loaded = card.read();
    check(loaded && record_of_box(*loaded, 0, true) == local && !record_of_box(*loaded, 0),
          "the card restores the active level, original row, HP, MP and extra stats");
    for (int i = 0; i < int(save::kRecordsPerCopy); ++i) {
        const auto active_card = card_with_record(nullptr, local, i, false, 0);
        check(character_box(active_card, i) == i && character_box(active_card, 0) == i,
              "Play finds the active extra form in each card position");
    }
    sync.auto_save(local, Why::stage_change);
    check(http.sent.empty(), "an identical extra form save is skipped");

    auto updated = local;
    updated.extra->exp += 5;
    check(card.write(card_with_record(&*loaded, updated, 3, true, 0)), "save into the last card box");
    sync.card_written(3);
    auto [id, request] = http.take();
    const auto data = json::parse(request.body);
    const auto sent = data ? (*data)["extraForm"].str().value_or("") : "";
    check(body_record(request) == base && sent != tail && base64_decode(sent).value().size() == 100,
          "PUT normalizes only the base LEVEL and sends the new tail separately");
    const auto remote = character_api::parse_character(get(3, true, sent));
    check(remote && remote->record == updated, "form-only progress survives GET after PUT");
    check(card.state().sent == record_digest(base) && card.state().sent_extra.size() == 64 &&
              record_of_box(*card.read(), 3, true) == updated, "both parts of the unsettled save are tracked");
    sync.on_response(id, answer(500, "{}"));
    sync.leaving();
    sync.tick(1);
    auto [retry_id, retry] = http.take();
    check(retry.body == request.body && retry_id != id, "the same extra row goes up after a lost answer");

    // The PUT reached the server. Its answer did not reach the game before
    // the next change, which differs only in the extra form's EXP.
    auto newer = updated;
    ++newer.extra->exp;
    sync.auto_save(newer, Why::leave);
    auto reconnect = make_sync(card, http);
    check(reconnect.enter(get(3, true, sent), error), "recover after a lost answer");
    auto [pending_id, pending] = http.take();
    const auto pending_data = json::parse(pending.body);
    const auto pending_extra = pending_data ? (*pending_data)["extraForm"].str().value_or("") : "";
    const auto recovered = character_api::parse_character(get(4, true, pending_extra));
    check(header(pending, "If-Match") == "\"3\"" && body_record(pending) == base && recovered && recovered->record == newer,
          "the later extra-only progress is uploaded on the confirmed revision");
    check(reconnect.on_response(pending_id, answer(500, "{}")), "the newer progress stays pending");

    {
        // Staff changed only the extra form while another one is in use: the record's own bytes are as before, the save goes
        // up all the same, with the new row and the operation's id.
        const OnlineCard staff_card(fresh_folder("extra_form_staff"));
        FakeHttp staff_http;
        auto staff = make_sync(staff_card, staff_http);
        auto resting = local;
        resting.extra->active = false;
        resting.bytes = base.bytes;
        const auto resting_box = card_with_record(nullptr, resting, 0, false, 0);
        const auto resting_put = json::parse(character_api::put_request(resting, 2, 0, {}).body);
        check(record_of_box(resting_box, 0, true) == resting && resting_put &&
                  staff.enter(get(2, true, (*resting_put)["extraForm"].str().value_or("")), error), "enter with the form not in use");
        auto changed = resting;
        changed.extra->level = 50;
        changed.extra->exp = 500000;
        staff.staff_applied(70);
        staff.auto_save(changed, Why::stage_change);
        auto [staff_id, put] = staff_http.take();
        const auto put_data = json::parse(put.body);
        const auto row = character_api::parse_character(get(3, true, put_data ? (*put_data)["extraForm"].str().value_or("") : ""));
        check(body_record(put) == base && body_staff_ops(put) == Ids{70} && row && row->record.extra == changed.extra,
              "a change of the extra form alone goes up with its operation");
        staff.on_response(staff_id, answer(200, "{\"revision\":3}"));
        check(staff.staff_named().empty(), "and leaves the list with it");
    }

    auto revoked = make_sync(card, http);
    check(revoked.enter(answer(200, character_json(3, base, 0)), error) && !revoked.kuzuhamon_unlocked(),
          "a missing grant revokes the extra form");
    revoked.auto_save(newer, Why::leave);
    check(http.sent.empty() && record_of_box(*card.read(), 0, true) == base && !card.state().pending,
          "a private cache and a stale active record cannot regain the form");
    std::filesystem::remove_all(card.folder());

    // The account's forms change while a save waits on this PC: what the save can hold goes up all the same.
    const auto regular = [&](int rev, const CharacterRecord& record, bool unlocked) {
        std::string body = character_json(rev, record, 0);
        body.pop_back();
        return answer(200, body + ",\"kuzuhamonUnlocked\":" + (unlocked ? "true" : "false") + "}");
    };
    const auto backed_up = [](const OnlineCard& kept) { return std::filesystem::exists(kept.backups()); };
    for (const bool lost_answer : {false, true}) {
        // The grant ends; the save plays another form and only carries the extra one.
        const OnlineCard ended(fresh_folder("extra_form_ended"));
        FakeHttp web;
        auto playing = make_sync(ended, web);
        check(playing.enter(get(2, true, tail), error), "enter with the grant");
        auto carried = base;
        carried.extra = local.extra;
        carried.extra->active = false;
        ++carried.extra->exp;
        playing.auto_save(carried, Why::stage_change);
        const auto first = web.take();
        check(first.second.body.find("\"extraForm\"") != std::string::npos, "it goes up with the form first");
        CharacterRecord last = make_record(42, 77);
        last.extra = carried.extra;
        if (lost_answer) playing.auto_save(last, Why::leave); // (the first one is on the server, its answer never came)
        auto after = make_sync(ended, web);
        check(after.enter(regular(lost_answer ? 3 : 2, base, false), error) && !after.kuzuhamon_unlocked(), "enter without the grant");
        const auto put = web.take().second;
        check(header(put, "If-Match") == (lost_answer ? "\"3\"" : "\"2\"") && put.body.find("\"extraForm\"") == std::string::npos &&
                  body_record(put) == (lost_answer ? make_record(42, 77) : base) && !backed_up(ended),
              "the regular character goes up without the form");
        // (The game ends before the answer: the next entry still knows the save.)
        auto again = make_sync(ended, web);
        check(again.enter(regular(lost_answer ? 3 : 2, base, false), error) && web.sent.size() == 1 && !backed_up(ended), "and once more after a crash");
        std::filesystem::remove_all(ended.folder());

        // The grant comes; the save on this PC knows nothing of the form yet.
        const OnlineCard given(fresh_folder("extra_form_given"));
        FakeHttp net;
        auto before = make_sync(given, net);
        check(before.enter(regular(2, base, false), error), "enter before the grant");
        before.auto_save(make_record(42, 5), Why::stage_change);
        (void)net.take();
        if (lost_answer) before.auto_save(make_record(42, 6), Why::leave);
        auto with = make_sync(given, net);
        check(with.enter(regular(lost_answer ? 3 : 2, lost_answer ? make_record(42, 5) : base, true), error) && with.kuzuhamon_unlocked(), "enter with the new grant");
        const auto up = net.take().second;
        const auto up_data = json::parse(up.body);
        const auto row = character_api::parse_character(get(4, true, up_data ? (*up_data)["extraForm"].str().value_or("") : ""));
        check(header(up, "If-Match") == (lost_answer ? "\"3\"" : "\"2\"") && body_record(up) == make_record(42, lost_answer ? 6 : 5) && row &&
                  row->record.extra && !row->record.extra->active && row->record.extra->level == 1 && !backed_up(given),
              "the save goes up with the fresh form beside it, not in use");
        std::filesystem::remove_all(given.folder());
    }
    // The server holds the very last save of before the grant: nothing goes up, nothing is kept aside.
    {
        const OnlineCard held(fresh_folder("extra_form_held"));
        FakeHttp net;
        auto before = make_sync(held, net);
        check(before.enter(regular(2, base, false), error), "enter before the grant");
        before.auto_save(make_record(42, 5), Why::leave);
        (void)net.take();
        auto with = make_sync(held, net);
        check(with.enter(regular(3, make_record(42, 5), true), error) && net.sent.empty() && !backed_up(held) && with.revision() == 3,
              "a lost answer before the grant");
        std::filesystem::remove_all(held.folder());
    }

    // The lost save stands in the server's character with a reward in it: the server names it by its original record, and the
    // extra form is the one that went up. With another extra form it is not this game's save.
    active.bits += 500;
    const CharacterRecord rewarded{save::encode(active)};
    for (const bool same : {true, false}) {
        const OnlineCard merged_card(fresh_folder("extra_form_merged"));
        FakeHttp web;
        auto before = make_sync(merged_card, web);
        check(before.enter(get(2, true, tail), error), "enter before the lost save");
        before.auto_save(updated, Why::stage_change);
        check(base_digest(web.take().second) == record_digest(base), "the update names the original record the game holds");
        before.auto_save(newer, Why::leave);
        std::string body = character_json(4, rewarded, 0, 0, {}, 4, record_digest(base));
        body.pop_back();
        body += ",\"kuzuhamonUnlocked\":true,\"extraForm\":\"" + (same ? sent : tail) + "\"}";
        auto after = make_sync(merged_card, web);
        check(after.enter(answer(200, body), error), "enter after the lost save");
        if (!same) {
            check(web.sent.empty() && std::filesystem::exists(merged_card.backups()) &&
                      record_of_box(*merged_card.read(), 0, true)->bytes != updated.bytes,
                  "another extra form: another game's save, this one is kept aside");
        } else {
            const auto put = web.take().second;
            const auto put_data = json::parse(put.body);
            const auto up = character_api::parse_character(get(5, true, put_data ? (*put_data)["extraForm"].str().value_or("") : ""));
            check(header(put, "If-Match") == "\"4\"" && base_digest(put) == record_digest(base) && up && up->record == newer &&
                      !std::filesystem::exists(merged_card.backups()),
                  "the newer extra form goes up on the lost save's revision");
        }
        std::filesystem::remove_all(merged_card.folder());
    }
}

void new_character() {
    const OnlineCard card(fresh_folder("new"));
    FakeHttp http;
    auto sync = make_sync(card, http);
    std::string error;
    check(sync.enter(answer(404, "{\"code\":\"no_online_character\"}"), error), "404 enters with an empty card");
    check(!std::filesystem::exists(card.file()), "no card file: the new game flow");
    const auto r1 = make_record(500, 1);
    sync.add_play_time(30.4);
    sync.auto_save(r1, CharacterSync::Why::stage_change);
    check(card.state().pending && record_of_box(*card.read(), 0) == r1, "the save is in the cache before the upload");
    auto [id, put] = http.take();
    check(header(put, "If-None-Match") == "*", "the first save creates the character");
    check(json::parse(put.body).value()["playSeconds"].i64() == 30, "the session's play time");
    // A newer save while the first is in flight waits; the newest wins.
    const auto r2 = make_record(500, 2), r3 = make_record(500, 3);
    sync.auto_save(r2, CharacterSync::Why::stage_change);
    sync.auto_save(r3, CharacterSync::Why::stage_change);
    check(http.sent.empty(), "one upload at a time");
    check(sync.on_response(id, answer(201, "{\"revision\":1}")), "the answer is the sync's");
    check(sync.revision() == 1 && sync.unique() == 500, "revision 1");
    auto [id2, put2] = http.take();
    check(header(put2, "If-Match") == "\"1\"" && body_record(put2) == r3, "the newest waiting save follows with If-Match");
    check(sync.take_caught_up() == 0, "a server that names no caught-up achievements");
    check(sync.on_response(id2, answer(200, "{\"revision\":2,\"unlocked\":[\"lv_10\"],\"caughtUp\":3}")), "second answer");
    check(sync.revision() == 2 && !card.state().pending && card.state().revision == 2, "confirmed: nothing pending");
    check(sync.take_caught_up() == 3 && sync.take_caught_up() == 0, "achievements for what the character already held: told once");
    // An unchanged save is skipped.
    sync.auto_save(r3, CharacterSync::Why::leave);
    check(http.sent.empty(), "identical to the confirmed record: no upload");
    // Another character is never uploaded.
    sync.auto_save(make_record(999, 50), CharacterSync::Why::stage_change);
    check(http.sent.empty(), "another UNIQUE is not the online character");
    check(sync.idle() && sync.uploads() == 2, "two uploads");
    std::filesystem::remove_all(card.folder());
}

void save_room_and_conflict() {
    const OnlineCard card(fresh_folder("conflict"));
    FakeHttp http;
    auto sync = make_sync(card, http);
    const auto server = make_record(42, 10, "Kim");
    std::string error;
    check(sync.enter(answer(200, character_json(5, server, 7200)), error), "enter with the server's character");
    check(record_of_box(*card.read(), 0) == server && card.state().revision == 5 && !card.state().pending, "the card holds revision 5");
    // The save room writes box 1 (the game's own write), card_written uploads it.
    const auto saved = make_record(42, 11, "Kim");
    const auto before = card.read();
    card.write(card_with_record(&*before, saved, 1, true, 0));
    sync.card_written(1);
    auto [id, put] = http.take();
    check(header(put, "If-Match") == "\"5\"" && body_record(put) == saved, "the written box goes up with If-Match 5");
    check(json::parse(put.body).value()["playSeconds"].i64() == 7200, "the server's play time carries on");
    // Another PC saved meanwhile: 409. Nothing is overwritten, the server's character is reloaded.
    sync.on_response(id, answer(409, "{\"code\":\"revision_conflict\",\"currentRevision\":6}"));
    check(sync.blocked(), "uploads stop for this room session");
    auto notices = sync.take_notices();
    check(!notices.empty() && notices.back().find("another PC") != std::string::npos, "the player is told");
    check(std::filesystem::exists(card.backups()) && !std::filesystem::is_empty(card.backups()), "the local cache was kept in backups");
    auto [reload_id, get] = http.take();
    check(get.method == "GET" && get.path == "/online-character", "the server's character is loaded again (no load of the game)");
    check(character_api::get_request(true).path == "/online-character?load=1", "the room entry's GET is the game's load");
    const auto other = make_record(42, 14, "Kim");
    sync.on_response(reload_id, answer(200, character_json(6, other, 9000)));
    check(record_of_box(*card.read(), 0) == other && card.state().revision == 6 && !card.state().pending, "the card holds revision 6");
    sync.auto_save(make_record(42, 12, "Kim"), CharacterSync::Why::stage_change);
    check(http.sent.empty() && sync.blocked(), "no silent overwrite later either");
    std::filesystem::remove_all(card.folder());
}

void retries_and_recovery() {
    const OnlineCard card(fresh_folder("retry"));
    {
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        sync.enter(answer(200, character_json(3, make_record(8, 4), 100)), error);
        sync.tick(0);
        const auto r = make_record(8, 5);
        sync.auto_save(r, CharacterSync::Why::stage_change);
        auto [id, put] = http.take();
        sync.on_response(id, answer(429, "{\"code\":\"rate_limited\"}"));
        check(!sync.blocked() && http.sent.empty(), "a rate limit waits");
        sync.tick(5);
        check(http.sent.empty(), "not before the retry time");
        sync.tick(25);
        auto [id2, again] = http.take();
        check(body_record(again) == r && header(again, "If-Match") == "\"3\"", "the same save again");
        sync.on_response(id2, answer(0, ""));
        sync.tick(40);
        auto [id3, third] = http.take();
        check(body_record(third) == r, "after a network error too");
        // A 409 naming the save's own base revision is a lost race on the server (a deadlock), not another PC.
        sync.on_response(id3, answer(409, "{\"code\":\"revision_conflict\",\"currentRevision\":3}"));
        check(!sync.blocked() && http.sent.empty(), "a lost server race waits briefly");
        sync.tick(43);
        auto [id4, fourth] = http.take();
        (void)id4;
        check(body_record(fourth) == r && header(fourth, "If-Match") == "\"3\"", "and goes again");
        // The PC crashes now: the cache holds the pending save.
    }
    check(card.state().pending && card.state().revision == 3, "pending save of revision 3 in the cache");
    {
        // Next room entry: the server still has revision 3 -> the unsent save goes up first.
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(3, make_record(8, 4), 100)), error), "enter");
        auto [id, put] = http.take();
        check(header(put, "If-Match") == "\"3\"" && body_record(put) == make_record(8, 5), "the unsent save is recovered");
        sync.on_response(id, answer(200, "{\"revision\":4}"));
        check(!card.state().pending && card.state().revision == 4, "recovered");
    }
    {
        // A pending save whose base revision the server no longer has: the server wins, the cache is kept aside.
        card.set_state({4, 100, true, 0, 8});
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(9, make_record(8, 20), 500)), error), "enter");
        check(http.sent.empty(), "nothing is uploaded over the newer revision");
        check(record_of_box(*card.read(), 0) == make_record(8, 20) && !card.state().pending, "the server's revision 9 is on the card");
        check(!sync.take_notices().empty(), "the player is told");
    }
    {
        // A failed GET does not enter the room.
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(!sync.enter(answer(500, ""), error) && !error.empty(), "no guess at the character");
    }
    std::filesystem::remove_all(card.folder());
}

// Round 56 review: "Create Digimon" (the character select's first option)
// while the account has an online character. The new character's saves were
// skipped silently (another UNIQUE) or, with the UNIQUE the frame count gave
// the old one too, overwrote it. Now the new game is never uploaded and the
// player is told at once; a Game Start with the card's character saves again.
// A save in flight whose answer is lost (the server wrote it: revision 4) while a newer one waits: the lost one goes
// again first on its own base revision (the server's replay rule answers it with 4), then the newer one on 4. The newer
// one on 3 would have met the write as a 409 and stopped the uploads ("saved on another PC").
void lost_answer_with_a_newer_save_waiting() {
    const OnlineCard card(fresh_folder("lost"));
    FakeHttp http;
    auto sync = make_sync(card, http);
    std::string error;
    sync.enter(answer(200, character_json(3, make_record(8, 4), 100)), error);
    sync.tick(0);
    const auto first = make_record(8, 5), second = make_record(8, 6);
    sync.auto_save(first, CharacterSync::Why::stage_change);
    auto [id, put] = http.take();
    check(body_record(put) == first && header(put, "If-Match") == "\"3\"", "the first save goes on 3");
    sync.auto_save(second, CharacterSync::Why::stage_change);
    check(http.sent.empty(), "the second waits for the first's answer");
    sync.on_response(id, answer(0, ""));
    check(!sync.idle() && sync.status_text().find("saving") != std::string::npos, "still saving after the lost answer");
    sync.auto_save(second, CharacterSync::Why::stage_change);
    check(http.sent.empty(), "a save meanwhile waits too");
    sync.tick(15);
    auto [id2, again] = http.take();
    check(body_record(again) == first && header(again, "If-Match") == "\"3\"", "the lost save goes again first, on 3");
    check(http.sent.empty(), "one at a time");
    sync.on_response(id2, answer(200, "{\"revision\":4}"));
    auto [id3, next] = http.take();
    check(body_record(next) == second && header(next, "If-Match") == "\"4\"", "then the newer save on 4");
    sync.on_response(id3, answer(200, "{\"revision\":5}"));
    check(sync.idle() && !sync.blocked() && sync.revision() == 5, "both saved, nothing blocked");
    // A rate limit (429) wrote nothing: the newest save goes alone.
    sync.auto_save(make_record(8, 7), CharacterSync::Why::stage_change);
    auto [id4, p4] = http.take();
    (void)p4;
    sync.auto_save(make_record(8, 8), CharacterSync::Why::stage_change);
    sync.on_response(id4, answer(429, "{\"code\":\"rate_limited\"}"));
    sync.tick(40);
    auto [id5, p5] = http.take();
    check(body_record(p5) == make_record(8, 8) && header(p5, "If-Match") == "\"5\"", "after 429 the newest save goes");
    (void)id5;
    std::filesystem::remove_all(card.folder());
}

// int-022 review: the answer is lost while NO newer save waits, and the newer save comes only before the retry (a
// second stage change within the 10 s; Android's onStop ends a PUT with status 0). The lost save must still go again
// first on its own base revision: the newer one on 3 would meet the server's revision 4 (the lost write) as a 409 and
// stop the uploads for the room session ("saved on another PC"). A rate limit or another lost answer on the resend
// keeps it owed; a server error (5xx) counts as a lost answer.
void newer_save_after_the_lost_answer() {
    const OnlineCard card(fresh_folder("lost_after"));
    FakeHttp http;
    auto sync = make_sync(card, http);
    std::string error;
    sync.enter(answer(200, character_json(3, make_record(8, 4), 100)), error);
    sync.tick(0);
    const auto first = make_record(8, 5), second = make_record(8, 6);
    sync.auto_save(first, CharacterSync::Why::stage_change);
    auto [id, put] = http.take();
    check(body_record(put) == first && header(put, "If-Match") == "\"3\"", "the first save goes on 3");
    sync.on_response(id, answer(0, ""));
    check(http.sent.empty() && !sync.idle(), "nothing waits, the lost save is owed");
    sync.auto_save(second, CharacterSync::Why::stage_change);
    check(http.sent.empty(), "the newer save before the retry waits");
    sync.tick(5);
    check(http.sent.empty(), "not before the retry time");
    sync.tick(11);
    auto [id2, again] = http.take();
    check(body_record(again) == first && header(again, "If-Match") == "\"3\"", "the lost save goes again first, on 3");
    // A rate limit on the resend: still owed, it goes again (not the newer one on 3).
    sync.on_response(id2, answer(429, "{\"code\":\"rate_limited\"}"));
    sync.tick(32);
    auto [id3, third] = http.take();
    check(body_record(third) == first && header(third, "If-Match") == "\"3\"", "after a 429 on the resend the lost save again");
    // A server error on it: the same.
    sync.on_response(id3, answer(503, "{\"code\":\"unavailable\"}"));
    sync.tick(43);
    auto [id4, fourth] = http.take();
    check(body_record(fourth) == first && header(fourth, "If-Match") == "\"3\"", "after a server error the lost save again");
    check(http.sent.empty(), "one at a time");
    // The server's replay rule: the same record on 3 is answered with the revision the lost write made.
    sync.on_response(id4, answer(200, "{\"revision\":4}"));
    auto [id5, next] = http.take();
    check(body_record(next) == second && header(next, "If-Match") == "\"4\"", "then the newer save on 4");
    sync.on_response(id5, answer(200, "{\"revision\":5}"));
    check(sync.idle() && !sync.blocked() && sync.revision() == 5 && !card.state().pending, "both saved, nothing blocked");
    // A save equal to the last confirmed one while a lost save is owed waits too (the lost one may be on the server).
    const auto third_record = make_record(8, 7);
    sync.auto_save(third_record, CharacterSync::Why::stage_change);
    auto [id6, p6] = http.take();
    check(body_record(p6) == third_record && header(p6, "If-Match") == "\"5\"", "a third save on 5");
    sync.on_response(id6, answer(0, ""));
    sync.auto_save(second, CharacterSync::Why::stage_change); // (revision 5's record)
    check(http.sent.empty() && !sync.idle(), "it is not skipped as unchanged");
    sync.tick(60);
    auto [id7, p7] = http.take();
    check(body_record(p7) == third_record && header(p7, "If-Match") == "\"5\"", "the lost third save again");
    sync.on_response(id7, answer(200, "{\"revision\":6}"));
    auto [id8, p8] = http.take();
    check(body_record(p8) == second && header(p8, "If-Match") == "\"6\"", "then the save back to revision 5's record, on 6");
    sync.on_response(id8, answer(200, "{\"revision\":7}"));
    check(sync.idle() && sync.revision() == 7, "saved");
    // A 409 at the save's own base revision settles it: the server holds no lost write.
    sync.auto_save(make_record(8, 9), CharacterSync::Why::stage_change);
    auto [id9, p9] = http.take();
    (void)p9;
    sync.on_response(id9, answer(0, ""));
    sync.auto_save(make_record(8, 10), CharacterSync::Why::stage_change);
    sync.tick(80);
    auto [id10, p10] = http.take();
    check(body_record(p10) == make_record(8, 9), "the lost save again");
    sync.on_response(id10, answer(409, "{\"code\":\"revision_conflict\",\"currentRevision\":7}"));
    check(!sync.blocked(), "a lost race, not another PC");
    sync.tick(83);
    auto [id11, p11] = http.take();
    check(body_record(p11) == make_record(8, 10) && header(p11, "If-Match") == "\"7\"", "the server is at 7: the newest save goes on 7");
    sync.on_response(id11, answer(200, "{\"revision\":8}"));
    check(sync.idle() && !sync.blocked() && sync.revision() == 8, "saved, nothing blocked");
    std::filesystem::remove_all(card.folder());
}

void new_game_beside_the_online_character() {
    const OnlineCard card(fresh_folder("foreign"));
    FakeHttp http;
    auto sync = make_sync(card, http);
    const auto online = make_record(3420661002u, 30, "Kim");
    std::string error;
    check(sync.enter(answer(200, character_json(4, online, 9000)), error), "enter with the online character");
    // The character select makes a new character with the same UNIQUE (the same frame of a fresh engine).
    sync.new_game(3420661002u);
    sync.game_started();
    auto notices = sync.take_notices();
    check(notices.size() == 1 && notices[0].find("NEW character") != std::string::npos, "the player is told at once");
    check(sync.status_text().find("not saving") != std::string::npos, "the status line says it");
    sync.auto_save(make_record(3420661002u, 1, "Kim"), CharacterSync::Why::stage_change);
    sync.auto_save(make_record(3420661002u, 2, "Kim"), CharacterSync::Why::leave);
    check(http.sent.empty() && !card.state().pending && card.state().revision == 4, "nothing goes up or into the cache");
    check(sync.take_notices().empty(), "told once");
    // Back at the title, the card's character: its saves go up again.
    sync.game_started();
    check(sync.status_text().find("saved (revision 4)") != std::string::npos, "the status line is back");
    sync.auto_save(make_record(3420661002u, 31, "Kim"), CharacterSync::Why::stage_change);
    auto [id, put] = http.take();
    check(header(put, "If-Match") == "\"4\"" && body_record(put) == make_record(3420661002u, 31, "Kim"), "the online character saves");
    sync.on_response(id, answer(200, "{\"revision\":5}"));
    // A save of another UNIQUE (a second card character): skipped, and the player is told the first time.
    sync.auto_save(make_record(77, 9, "Lee"), CharacterSync::Why::stage_change);
    notices = sync.take_notices();
    check(http.sent.empty() && notices.size() == 1 && notices[0].find("not your online character") != std::string::npos,
          "another character's first skipped save is told");
    std::filesystem::remove_all(card.folder());
}

// Round 59 review: Create Digimon reports the new character at the status
// window; B back out of it, the name entry and the partner selection, then
// Call Digimon from the card and START: the online character was never saved
// for the whole session. The Game Start decides from the title's last choice
// now. A box the save room filled with another character stays another
// character when it is called later, even with the online character's
// UNIQUE.
void the_title_decides_at_the_game_start() {
    const OnlineCard card(fresh_folder("title"));
    FakeHttp http;
    auto sync = make_sync(card, http);
    const auto online = make_record(3420661002u, 30, "Kim");
    std::string error;
    check(sync.enter(answer(200, character_json(4, online, 9000)), error), "enter with the online character");
    // K3 (the same UNIQUE) and K3b (another one): a new character, taken back, the card's character called.
    int revision = 4;
    for (const std::uint32_t made : {3420661002u, 4037944336u}) {
        sync.new_game(made);
        check(!sync.take_notices().empty(), "told at the status window");
        sync.character_called(0, 3420661002u);
        sync.game_started();
        check(!sync.foreign() && sync.status_text().find("not saving") == std::string::npos, "the called online character saves");
        sync.auto_save(make_record(3420661002u, 27 + revision, "Kim"), CharacterSync::Why::stage_change);
        auto [id, put] = http.take();
        check(header(put, "If-Match") == "\"" + std::to_string(revision) + "\"", "the stage change goes up");
        sync.on_response(id, answer(200, "{\"revision\":" + std::to_string(++revision) + "}"));
    }
    // A new character that does start: not uploaded; the save room puts it into box 1.
    sync.new_game(77);
    sync.game_started();
    check(sync.foreign(), "a new character's game");
    const auto stranger = make_record(3420661002u, 2, "Kim"); // (a UNIQUE collision)
    const auto before = card.read();
    card.write(card_with_record(&*before, stranger, 1, true, 0));
    sync.card_written(1);
    check(http.sent.empty(), "not uploaded");
    (void)sync.take_notices();
    // Called from box 1 later, it is still not the online character.
    sync.character_called(1, 3420661002u);
    sync.game_started();
    check(sync.foreign(), "box 1 holds another character");
    sync.auto_save(stranger, CharacterSync::Why::stage_change);
    check(http.sent.empty(), "its saves are not uploaded");
    // Box 0 again: the online character.
    sync.character_called(0, 3420661002u);
    sync.game_started();
    check(!sync.foreign(), "box 0 is the online character");
    std::filesystem::remove_all(card.folder());
}

// Round 59 review: another PC of the account entered the room and the relay
// replaced this connection; this PC's leaving save made the other PC's first
// upload a 409. The saves stay pending in the card cache now.
void replaced_by_another_pc() {
    const OnlineCard card(fresh_folder("replaced"));
    FakeHttp http;
    auto sync = make_sync(card, http);
    std::string error;
    sync.enter(answer(200, character_json(2, make_record(9, 5), 600)), error);
    sync.replaced();
    check(sync.blocked() && sync.status_text().find("another PC") != std::string::npos, "the status line says why");
    check(!sync.take_notices().empty(), "the player is told");
    sync.auto_save(make_record(9, 6), CharacterSync::Why::leave);
    check(http.sent.empty(), "no upload");
    check(card.state().pending && card.state().revision == 2 && record_of_box(*card.read(), 0) == make_record(9, 6),
          "the leaving save is pending in the cache, based on revision 2");
    std::filesystem::remove_all(card.folder());
}

// Round 59 review: after a 409 the session's later saves were kept nowhere
// (the next room entry rebuilt the cache without a backup). They go into the
// backup the conflict made.
void saves_after_a_conflict_go_into_its_backup() {
    const OnlineCard card(fresh_folder("blocked"));
    FakeHttp http;
    auto sync = make_sync(card, http);
    std::string error;
    sync.enter(answer(200, character_json(3, make_record(5, 10), 600)), error);
    sync.auto_save(make_record(5, 11), CharacterSync::Why::stage_change);
    auto [id, put] = http.take();
    sync.on_response(id, answer(409, "{\"code\":\"revision_conflict\",\"currentRevision\":4}"));
    auto [reload_id, get] = http.take();
    sync.on_response(reload_id, answer(200, character_json(4, make_record(5, 12), 700)));
    sync.auto_save(make_record(5, 13), CharacterSync::Why::stage_change);
    sync.auto_save(make_record(5, 14), CharacterSync::Why::leave);
    check(http.sent.empty(), "nothing goes up");
    std::filesystem::path kept;
    for (const auto& e : std::filesystem::directory_iterator(card.backups())) kept = e.path();
    const auto bytes = dw4::save::read_whole_file(kept);
    check(bytes && record_of_box(*bytes, 0) == make_record(5, 14), "the backup holds the session's newest save");
    check(record_of_box(*card.read(), 0) == make_record(5, 12), "the cache holds the server's character");
    std::filesystem::remove_all(card.folder());
}

// Round 56 review: a refused login (Log out everywhere, a password change on
// another PC) stopped every later save of the session. The saves now go on
// into the card cache as pending, and the next room entry uploads the newest.
void refused_login_keeps_saving_into_the_cache() {
    const OnlineCard card(fresh_folder("auth"));
    {
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        sync.enter(answer(200, character_json(7, make_record(21, 10), 600)), error);
        sync.auto_save(make_record(21, 11), CharacterSync::Why::stage_change);
        auto [id, put] = http.take();
        sync.on_response(id, answer(401, "{\"code\":\"unauthorized\",\"title\":\"Not logged in.\"}"));
        check(sync.blocked() && http.sent.empty(), "no upload with a refused login");
        sync.auto_save(make_record(21, 12), CharacterSync::Why::stage_change);
        sync.auto_save(make_record(21, 13), CharacterSync::Why::leave);
        sync.tick(100);
        check(http.sent.empty(), "nothing is sent later either");
        check(card.state().pending && card.state().revision == 7 && record_of_box(*card.read(), 0) == make_record(21, 13),
              "the newest save is pending in the cache, based on revision 7");
        check(sync.status_text().find("when you play online again") != std::string::npos, "the status line says where it goes");
    }
    {
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(7, make_record(21, 10), 600)), error), "the next room entry");
        auto [id, put] = http.take();
        check(header(put, "If-Match") == "\"7\"" && body_record(put) == make_record(21, 13), "the newest save goes up first");
    }
    std::filesystem::remove_all(card.folder());
}

bool told_saved_elsewhere(CharacterSync& sync) {
    bool told = false;
    for (const auto& n : sync.take_notices()) told = told || n.find("was saved on") != std::string::npos;
    return told;
}

// int-022 review: the room entry took this PC's own lost write for another PC's save ("saved on another PC or device
// since this PC's last save", a backup, the card from the server), and a newer pending save stayed in the backup only.
// The save that went up without an answer that settled it (onStop cut the PUT and Android ended the app, the network
// stayed away, a crash) is named in the card state: the server's next revision holding that record is this PC's own,
// and a newer pending save goes up on it.
void own_lost_write_at_the_next_entry() {
    const OnlineCard card(fresh_folder("ownlost"));
    const auto base = make_record(8, 4), a = make_record(8, 5), l = make_record(8, 6), b = make_record(8, 7);
    {
        // A goes on 3, its answer is lost; the leaving save L waits behind it; the session ends.
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        sync.enter(answer(200, character_json(3, base, 100)), error);
        sync.tick(100);
        sync.auto_save(a, CharacterSync::Why::stage_change);
        auto [id, put] = http.take();
        check(card.state().sent == record_digest(a), "the save in flight is named in the card state");
        sync.on_response(id, answer(0, ""));
        sync.auto_save(l, CharacterSync::Why::leave);
        check(http.sent.empty(), "L waits behind the owed save");
        check(card.state().revision == 3 && card.state().pending && card.state().sent == record_digest(a), "L pending on 3, A unsettled");
    }
    {
        // The server wrote A as revision 4: this PC's own write; L goes up on it.
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(4, a, 160)), error), "enter");
        check(!told_saved_elsewhere(sync), "not told of another PC's save");
        check(!std::filesystem::exists(card.backups()), "no backup");
        auto [id, put] = http.take();
        check(header(put, "If-Match") == "\"4\"" && body_record(put) == l, "L goes up on the lost write's revision");
        sync.on_response(id, answer(200, "{\"revision\":5}"));
        check(!card.state().pending && card.state().revision == 5 && card.state().sent.empty(), "settled");
    }
    {
        // B goes on 5 and the app ends with the PUT in flight (no answer at all), nothing newer.
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        sync.enter(answer(200, character_json(5, l, 200)), error);
        sync.auto_save(b, CharacterSync::Why::stage_change);
        (void)http.take();
    }
    {
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(6, b, 260)), error), "enter");
        check(http.sent.empty() && sync.take_notices().empty(), "the server holds the save: nothing to upload, nothing to tell");
        check(!card.state().pending && card.state().revision == 6 && card.state().sent.empty() && record_of_box(*card.read(), 0) == b,
              "the card holds revision 6");
    }
    {
        // Another record right after the state's revision is another PC's save: told and kept aside, as before.
        card.set_state({6, 260, true, 0, 8, record_digest(make_record(8, 8))});
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(7, make_record(8, 9), 300)), error), "enter");
        check(http.sent.empty() && told_saved_elsewhere(sync), "another PC's save: nothing uploaded, the player is told");
        check(std::filesystem::exists(card.backups()) && record_of_box(*card.read(), 0) == make_record(8, 9), "the cache kept aside");
    }
    std::filesystem::remove_all(card.folder());

    // A new character's create whose answer was lost: the server made it as revision 7 (the revisions go on after a reset).
    const OnlineCard fresh(fresh_folder("ownlost_new"));
    const auto c1 = make_record(600, 1), c2 = make_record(600, 2);
    {
        FakeHttp http;
        auto sync = make_sync(fresh, http);
        std::string error;
        sync.enter(answer(404, "{\"code\":\"no_online_character\"}"), error);
        sync.tick(0);
        sync.auto_save(c1, CharacterSync::Why::stage_change);
        auto [id, put] = http.take();
        check(header(put, "If-None-Match") == "*", "a create");
        sync.on_response(id, answer(0, ""));
        sync.auto_save(c2, CharacterSync::Why::stage_change);
        check(fresh.state().revision == 0 && fresh.state().sent == record_digest(c1), "the create is named");
    }
    {
        FakeHttp http;
        auto sync = make_sync(fresh, http);
        std::string error;
        check(sync.enter(answer(200, character_json(7, c1, 30)), error), "enter");
        check(!told_saved_elsewhere(sync), "the create is this PC's own");
        auto [id, put] = http.take();
        check(header(put, "If-Match") == "\"7\"" && body_record(put) == c2, "the newer save goes up on the created revision");
    }
    std::filesystem::remove_all(fresh.folder());
}

// int-022 review: a create whose answer was lost goes again as a create; the server's replay rule answers it with the
// revision it made (before: 409 character_exists, and the uploads stopped: "saved on another PC").
void lost_create_goes_again() {
    const OnlineCard card(fresh_folder("lostcreate"));
    FakeHttp http;
    auto sync = make_sync(card, http);
    std::string error;
    sync.enter(answer(404, "{\"code\":\"no_online_character\"}"), error);
    sync.tick(0);
    const auto c1 = make_record(700, 1), c2 = make_record(700, 2);
    sync.auto_save(c1, CharacterSync::Why::stage_change);
    auto [id, put] = http.take();
    sync.on_response(id, answer(503, "{\"code\":\"unavailable\"}"));
    sync.auto_save(c2, CharacterSync::Why::stage_change);
    sync.tick(11);
    auto [id2, again] = http.take();
    check(header(again, "If-None-Match") == "*" && body_record(again) == c1, "the lost create goes again as a create");
    sync.on_response(id2, answer(201, "{\"revision\":3}"));
    auto [id3, next] = http.take();
    check(header(next, "If-Match") == "\"3\"" && body_record(next) == c2, "then the newer save on the revision the create made");
    sync.on_response(id3, answer(200, "{\"revision\":4}"));
    check(sync.idle() && !sync.blocked() && sync.revision() == 4, "saved, nothing blocked");
    std::filesystem::remove_all(card.folder());
}

// int-022 review: the leave waits 8 s at most, but a save owed after a lost answer went again only after 10 s, so
// neither it nor the leaving save went up in that window. leaving() lets it go at once (and again 1 s after another
// lost answer); a rate limit keeps its wait.
void the_leave_sends_an_owed_save_at_once() {
    const OnlineCard card(fresh_folder("leave"));
    FakeHttp http;
    auto sync = make_sync(card, http);
    std::string error;
    sync.enter(answer(200, character_json(3, make_record(8, 4), 100)), error);
    sync.tick(100);
    const auto a = make_record(8, 5), l = make_record(8, 6);
    sync.auto_save(a, CharacterSync::Why::stage_change);
    auto [id, put] = http.take();
    sync.tick(100.5);
    sync.on_response(id, answer(0, ""));
    sync.tick(101.5);
    sync.leaving();
    sync.auto_save(l, CharacterSync::Why::leave);
    check(http.sent.empty() && !sync.idle(), "the leaving save waits behind the owed one");
    sync.tick(101.6);
    auto [id2, again] = http.take();
    check(body_record(again) == a && header(again, "If-Match") == "\"3\"", "the owed save goes at once");
    sync.tick(102);
    sync.on_response(id2, answer(0, ""));
    sync.tick(102.5);
    check(http.sent.empty(), "another lost answer: not at once");
    sync.tick(103.1);
    auto [id3, third] = http.take();
    check(body_record(third) == a && header(third, "If-Match") == "\"3\"", "again after 1 s");
    sync.on_response(id3, answer(200, "{\"revision\":4}"));
    auto [id4, next] = http.take();
    check(body_record(next) == l && header(next, "If-Match") == "\"4\"", "then the leaving save on 4");
    sync.on_response(id4, answer(200, "{\"revision\":5}"));
    check(sync.idle() && !card.state().pending, "both saved within the leave's wait");
    // A rate limit keeps its wait while leaving.
    sync.auto_save(make_record(8, 7), CharacterSync::Why::stage_change);
    auto [id5, p5] = http.take();
    (void)p5;
    sync.on_response(id5, answer(429, "{\"code\":\"rate_limited\"}"));
    sync.leaving();
    sync.tick(110);
    check(http.sent.empty(), "a rate limit's wait stays");
    sync.tick(124);
    auto [id6, p6] = http.take();
    (void)id6;
    check(body_record(p6) == make_record(8, 7), "the save after the rate limit's wait");
    std::filesystem::remove_all(card.folder());
}

// int-022 review: replaced() left a waiting or owed save counted by idle(), so the leave after it spun its whole 8 s on
// the main thread (the window froze) though nothing may go up any more. The saves stay pending in the card cache.
void replaced_while_a_save_is_owed() {
    const OnlineCard card(fresh_folder("replaced_owed"));
    {
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        sync.enter(answer(200, character_json(2, make_record(9, 5), 600)), error);
        sync.tick(10);
        const auto a = make_record(9, 6);
        sync.auto_save(a, CharacterSync::Why::stage_change);
        auto [id, put] = http.take();
        sync.on_response(id, answer(0, ""));
        check(!sync.idle(), "owed");
        sync.replaced();
        check(sync.idle(), "replaced: nothing goes up, so the leave does not wait");
        sync.leaving();
        sync.auto_save(make_record(9, 7), CharacterSync::Why::leave);
        sync.tick(30);
        check(http.sent.empty() && sync.idle(), "no upload");
        check(card.state().pending && card.state().revision == 2 && card.state().sent == record_digest(a) &&
                  record_of_box(*card.read(), 0) == make_record(9, 7),
              "the leaving save is pending on 2, the lost one named");
    }
    std::filesystem::remove_all(card.folder());
    // Replaced while a save flies and a newer one waits: the answer is waited for, the newer save stays pending.
    const OnlineCard flying(fresh_folder("replaced_flying"));
    {
        FakeHttp http;
        auto sync = make_sync(flying, http);
        std::string error;
        sync.enter(answer(200, character_json(2, make_record(9, 5), 600)), error);
        sync.auto_save(make_record(9, 6), CharacterSync::Why::stage_change);
        auto [id, put] = http.take();
        sync.auto_save(make_record(9, 7), CharacterSync::Why::stage_change);
        sync.replaced();
        check(!sync.idle(), "the save in flight is waited for");
        sync.on_response(id, answer(200, "{\"revision\":3}"));
        check(sync.idle() && http.sent.empty(), "the waiting save does not go up");
        check(flying.state().pending && flying.state().revision == 3 && flying.state().sent.empty() &&
                  record_of_box(*flying.read(), 0) == make_record(9, 7),
              "it stays pending on revision 3");
    }
    std::filesystem::remove_all(flying.folder());
}

// Round G-core (docs/SEAMLESS.md 8.8): every record the sync caches or
// uploads carries the account's own story bytes (792..1891), never the room
// owner's the engine holds in someone else's room; a guest's card store
// writes them over the save room's write; an old cache is rewritten at entry.
dw4::save::StoryBytes story_of(const CharacterRecord& r) {
    dw4::save::StoryBytes s{};
    std::copy_n(r.begin() + std::ptrdiff_t(dw4::save::kStoryOffset), s.size(), s.begin());
    return s;
}
CharacterRecord with_story_bytes(CharacterRecord r, int phase_flag, int key) {
    std::fill_n(r.begin() + std::ptrdiff_t(dw4::save::kStoryOffset), dw4::save::kStoryBytes, std::uint8_t(0));
    r[dw4::save::kStoryOffset + std::size_t(phase_flag)] = 1;
    r[dw4::save::kStoryOffset + 1024 + std::size_t(key)] = 1;
    return r;
}

void guest_records_keep_the_own_story() {
    const OnlineCard card(fresh_folder("ownstory"));
    // A cache from before round G-core: the save room wrote the owner's story (phase 6, K10) into box 0 and box 2.
    const auto own = with_story_bytes(make_record(77, 9, "Guest"), 2, 0);       // its own: phase 2, K0
    const auto borrowed = with_story_bytes(make_record(77, 9, "Guest"), 6, 10); // the owner's: phase 6, K10
    auto old = card_with_record(nullptr, borrowed, 0, true, 0);
    old = card_with_record(&old, borrowed, 2, true, 0);
    card.write(old);
    FakeHttp http;
    auto sync = make_sync(card, http, true);
    std::string error;
    check(sync.enter(answer(200, character_json(3, own, 100)), error), "enter with the own character");
    check(sync.own_story() == story_of(own), "the own story comes from the GET");
    check(story_of(*record_of_box(*card.read(), 0)) == story_of(own), "the entry's card holds the own story");
    // An automatic save of the engine's record (the owner's story in the room) goes up and into the cache with the own story.
    auto played = with_story_bytes(make_record(77, 10, "Guest"), 6, 10);
    sync.auto_save(played, CharacterSync::Why::stage_change);
    auto [id, put] = http.take();
    check(story_of(body_record(put)) == story_of(own), "the upload carries the own story");
    {
        const auto r = body_record(put);
        check(std::equal(r.begin(), r.begin() + std::ptrdiff_t(dw4::save::kStoryOffset), played.begin()), "the personal bytes are the engine's");
    }
    check(story_of(*record_of_box(*card.read(), 0)) == story_of(own), "the cache holds the own story");
    sync.on_response(id, answer(200, "{\"revision\":4}"));
    // The same save again: unchanged (like compared with like), no upload.
    sync.auto_save(played, CharacterSync::Why::leave);
    check(http.sent.empty(), "an unchanged save with a borrowed engine story is skipped");
    // The save room through a guest's store: the override puts the own story into every used box of both copies.
    auto store = card.store();
    store.set_story_override(sync.own_story());
    const auto before = card.read();
    const auto box1 = with_story_bytes(make_record(77, 11, "Guest"), 6, 10);
    auto written = card_with_record(&*before, box1, 1, true, 0);
    check(store.write(0, written), "the save room's write");
    const auto file = *card.read();
    check(dw4::save::valid_save_gci(file), "the file stays a valid save (checksums fixed)");
    for (int box = 0; box < 2; ++box) check(story_of(*record_of_box(file, box)) == story_of(own), "every used box holds the own story");
    sync.card_written(1);
    auto [id2, put2] = http.take();
    const auto up = body_record(put2);
    check(story_of(up) == story_of(own) && std::equal(up.begin(), up.begin() + std::ptrdiff_t(dw4::save::kStoryOffset), box1.begin()),
          "the save room's upload: the own story, the box's personal bytes");
    // A 409: the reload's record brings the own story of the server (another PC played its own room meanwhile).
    sync.on_response(id2, answer(409, "{\"code\":\"revision_conflict\",\"currentRevision\":6}"));
    sync.take_notices();
    for (const auto& entry : std::filesystem::directory_iterator(card.backups())) {
        const auto bytes = dw4::save::read_whole_file(entry.path());
        check(bytes && story_of(*record_of_box(*bytes, 0)) == story_of(own), "the backup holds the own story");
    }
    auto [reload, get] = http.take();
    const auto newer = with_story_bytes(make_record(77, 12, "Guest"), 3, 1);
    sync.on_response(reload, answer(200, character_json(6, newer, 200)));
    check(sync.own_story() == story_of(newer), "the 409 reload's own story");
    std::filesystem::remove_all(card.folder());

    // 404: the own story is empty, and an old cache's boxes get it before the backup keeps them.
    const OnlineCard empty(fresh_folder("ownstory404"));
    empty.write(card_with_record(nullptr, borrowed, 0, true, 0));
    FakeHttp http2;
    auto none = make_sync(empty, http2, true);
    check(none.enter(answer(404, "{\"code\":\"no_online_character\"}"), error), "404 enters");
    check(none.own_story() == dw4::save::StoryBytes{}, "no character: no own story");
    for (const auto& entry : std::filesystem::directory_iterator(empty.backups())) {
        const auto bytes = dw4::save::read_whole_file(entry.path());
        check(bytes && story_of(*record_of_box(*bytes, 0)) == dw4::save::StoryBytes{}, "the 404 backup holds no borrowed story");
    }
    std::filesystem::remove_all(empty.folder());

    // The recovery path: an unsent save with a borrowed story at the server's revision goes up with the own story.
    const OnlineCard crash(fresh_folder("ownstorycrash"));
    crash.write(card_with_record(nullptr, with_story_bytes(make_record(77, 13, "Guest"), 6, 10), 0, true, 0));
    crash.set_state({3, 100, true, 0, 77});
    FakeHttp http3;
    auto again = make_sync(crash, http3, true);
    check(again.enter(answer(200, character_json(3, own, 100)), error), "enter with an unsent save");
    auto [id3, put3] = http3.take();
    check(story_of(body_record(put3)) == story_of(own) && dw4::save::decode(body_record(put3)).level == 13,
          "the recovered save goes up with the own story");
    check(story_of(*record_of_box(*crash.read(), 0)) == story_of(own), "and is on the card with it");
    std::filesystem::remove_all(crash.folder());
}

void owner_records_keep_the_engine_story() {
    // The room owner's engine story is his own (the room story): a stage change or save room save that only moved it on
    // goes up with it (character_test C1 / C2: "unchanged" would skip the save room's upload and the one that meets a 409).
    const OnlineCard card(fresh_folder("ownerstory"));
    FakeHttp http;
    auto sync = make_sync(card, http, false);
    std::string error;
    const auto start = with_story_bytes(make_record(88, 5, "Owner"), 1, 0);
    check(sync.enter(answer(200, character_json(1, start, 50)), error), "the owner enters with his character");
    check(story_of(*record_of_box(*card.read(), 0)) == story_of(start), "the entry's card holds his story");
    const auto moved = with_story_bytes(make_record(88, 5, "Owner"), 2, 0); // the same character, the story one phase on
    sync.auto_save(moved, CharacterSync::Why::stage_change);
    auto [id, put] = http.take();
    check(body_record(put) == moved, "a save that only moved the owner's story on goes up with the engine's story");
    check(story_of(*record_of_box(*card.read(), 0)) == story_of(moved), "the owner's cache holds the engine's story");
    sync.on_response(id, answer(200, "{\"revision\":2}"));
    sync.auto_save(moved, CharacterSync::Why::leave);
    check(http.sent.empty(), "the same record again is unchanged");
    std::filesystem::remove_all(card.folder());
}

// Round I1a's review: every member's records carry the own story (an engine in
// someone else's instance holds the host's), and that own story moves on at
// home and as a host: the session's own confirmed story keeps the bytes
// current, so a save that only moved the own story on is not "unchanged" and
// the upload, the cache and the save room's store carry the newest.
void own_story_follows_the_session() {
    const OnlineCard card(fresh_folder("ownmoves"));
    FakeHttp http;
    auto sync = make_sync(card, http, true);
    std::string error;
    const auto own = with_story_bytes(make_record(66, 7, "Home"), 2, 0);
    check(sync.enter(answer(200, character_json(3, own, 100)), error), "enter");
    const auto played = with_story_bytes(make_record(66, 8, "Home"), 2, 0);
    sync.auto_save(played, CharacterSync::Why::stage_change);
    auto [id, put] = http.take();
    sync.on_response(id, answer(200, "{\"revision\":4}"));
    sync.auto_save(played, CharacterSync::Why::stage_change);
    check(http.sent.empty(), "the same save is unchanged");
    // The own story moves on in the lobby (a key item, a counter): the session's own STORY_ACK.
    dw4::engine::RoomStory moved;
    const auto start = story_of(own);
    std::copy_n(start.begin(), moved.flags.size(), moved.flags.begin());
    std::copy_n(start.begin() + std::ptrdiff_t(moved.flags.size()), moved.folder.size(), moved.folder.begin());
    moved.revision = 9;
    moved.flags[19] = 1;
    moved.folder[3] = 1;
    moved.counters[2] = 0x01020304;
    const auto bytes = record_story_bytes(moved);
    check(bytes[19] == 1 && bytes[1024 + 3] == 1, "flags and folder at the record's offsets");
    check(bytes[1036 + 8] == 0x01 && bytes[1036 + 9] == 0x02 && bytes[1036 + 10] == 0x03 && bytes[1036 + 11] == 0x04,
          "the counters big endian, as the record holds them");
    sync.set_own_story(bytes);
    sync.auto_save(played, CharacterSync::Why::stage_change);
    check(!http.sent.empty(), "a save after the own story moved on is not unchanged");
    auto [id2, put2] = http.take();
    check(story_of(body_record(put2)) == bytes, "the upload carries the newest own story");
    check(story_of(*record_of_box(*card.read(), 0)) == bytes, "and the cache");
    sync.on_response(id2, answer(200, "{\"revision\":5}"));
    auto store = card.store();
    store.set_story_override(sync.own_story());
    const auto before = card.read();
    check(store.write(0, card_with_record(&*before, played, 1, true, 0)), "the save room's write");
    for (int box = 0; box < 2; ++box) check(story_of(*record_of_box(*card.read(), box)) == bytes, "the save room's boxes hold the newest own story");
    std::filesystem::remove_all(card.folder());
}

// 0.2.6, the DB design's stage C: the card in play is built in memory from the server's answer; the cache file is a
// crash-recovery copy that is written but never read for play. A player who edits online_card.dat (or its state file)
// between two sessions, or while the game runs, cannot change what the title loads.
namespace stage_c {

// The bytes behind the 64-byte directory entry (its time differs between two builds of a card).
std::vector<std::uint8_t> after_entry(const std::vector<std::uint8_t>& gci) {
    return {gci.begin() + std::ptrdiff_t(dw4::save::kGciEntrySize), gci.end()};
}

// Writes `gci` as the cache file behind the store's back (an editor, not the game).
void edit_file(const OnlineCard& card, const std::vector<std::uint8_t>& gci) {
    check(dw4::save::write_file_atomic(card.file(), gci, false), "the edited cache file is written");
}

// A wait that answers the next request with the next scripted answer (and checks its method).
struct Script {
    FakeHttp& http;
    std::deque<std::pair<std::string, HttpResponse>> answers;
    std::vector<HttpRequest> asked;
    HttpResponse operator()(std::uint64_t id) {
        auto [sent_id, request] = http.take();
        check(sent_id == id, "settle waits for the request it sent");
        check(!answers.empty(), "a scripted answer for " + request.method);
        auto [method, response] = answers.front();
        answers.pop_front();
        check(request.method == method, "the request is a " + method);
        asked.push_back(request);
        return response;
    }
};

void edited_cache_file_is_never_played() {
    const OnlineCard card(fresh_folder("stagec_edit"));
    // The last session's cache, then edited: level 99 in box 0 and a stranger in box 2, a marker in the header.
    auto edited = card_with_record(nullptr, make_record(8, 99), 0, true, 0);
    edited = card_with_record(&edited, make_record(31337, 99, "Cheat"), 2, true, 0);
    edited[dw4::save::kGciEntrySize + 100] = 0x5A;
    edit_file(card, edited);
    card.set_state({3, 100, false, 0, 8});
    FakeHttp http;
    auto sync = make_sync(card, http);
    std::string error;
    const auto server = make_record(8, 4);
    check(sync.enter(answer(200, character_json(3, server, 100)), error), "enter");
    check(sync.settle(nullptr, error), "nothing to settle");
    const auto played = *card.read();
    check(after_entry(played) == after_entry(card_with_record(nullptr, server, 0, false, 0)), "the card is the server's record alone");
    const auto store = card.store();
    check(store.read(0) == played && !store.read(1) && !store.slot_exists(1), "the engine's store reads the card in memory; card B absent");
    // Edited while the game runs: the store still reads the card in memory.
    edit_file(card, edited);
    check(card.store().read(0) == played && card.read() == played, "an edit of the file during play changes nothing");
    check(http.sent.empty(), "nothing goes up");
    // The engine's write (the save room) goes to memory and to the crash copy.
    const auto saved = make_record(8, 5);
    const auto written = card_with_record(&played, saved, 0, true, 0);
    check(store.write(0, written), "the save room's write");
    check(card.read() == written && dw4::save::read_whole_file(card.file()) == written, "memory and crash copy hold the write");
    check(store.usage(0).files == 1 && store.describe(0).find("memory") == 0, "usage and description of the memory card");
    std::filesystem::remove_all(card.folder());
}

void recovered_save_refused() {
    const OnlineCard card(fresh_folder("stagec_refused"));
    // An edited cache with a pending save of the server's revision: it goes up, the server refuses it (422).
    const auto cheat = make_record(8, 99);
    edit_file(card, card_with_record(nullptr, cheat, 1, true, 0));
    card.set_state({3, 100, true, 1, 8});
    FakeHttp http;
    auto sync = make_sync(card, http);
    std::string error;
    const auto server = make_record(8, 4);
    check(sync.enter(answer(200, character_json(3, server, 100)), error), "enter");
    check(record_of_box(*card.read(), 0) == server && !record_of_box(*card.read(), 1).value_or(CharacterRecord{})[0],
          "until the answer the card holds the server's record");
    Script wait{http, {{"PUT", answer(422, "{\"code\":\"invalid_record\",\"title\":\"level out of range\"}")}}, {}};
    check(sync.settle(std::ref(wait), error), "settled by the refusal");
    check(body_record(wait.asked[0]) == cheat, "the cache's save went up (the server judges it)");
    check(after_entry(*card.read()) == after_entry(card_with_record(nullptr, server, 0, false, 0)), "the card is the server's record");
    check(record_of_box(*dw4::save::read_whole_file(card.file()), 0) == server, "the crash copy too");
    check(!card.state().pending && card.state().revision == 3 && card.state().box == 0, "nothing pending");
    bool kept = false;
    for (const auto& entry : std::filesystem::directory_iterator(card.backups()))
        if (const auto bytes = dw4::save::read_whole_file(entry.path()); bytes && record_of_box(*bytes, 1) == cheat) kept = true;
    check(kept, "the refused save is kept in backups/");
    check(!sync.take_notices().empty() && sync.box() == 0, "the player is told");
    // The next save goes up on the server's revision from the server's record.
    sync.auto_save(make_record(8, 5), CharacterSync::Why::stage_change);
    auto [id, put] = http.take();
    (void)id;
    check(header(put, "If-Match") == "\"3\"", "the next save on revision 3");
    std::filesystem::remove_all(card.folder());
}

void recovered_save_taken() {
    const OnlineCard card(fresh_folder("stagec_taken"));
    const auto unsent = make_record(8, 5);
    edit_file(card, card_with_record(nullptr, unsent, 2, true, 0));
    card.set_state({3, 150, true, 2, 8});
    FakeHttp http;
    auto sync = make_sync(card, http);
    std::string error;
    check(sync.enter(answer(200, character_json(3, make_record(8, 4), 100)), error), "enter");
    // The server takes it as revision 4 and (a database edit merged in) holds level 6: the card is the server's.
    const auto merged = make_record(8, 6);
    Script wait{http, {{"PUT", answer(200, "{\"revision\":4}")}, {"GET", answer(200, character_json(4, merged, 150))}}, {}};
    check(sync.settle(std::ref(wait), error), "settled");
    check(body_record(wait.asked[0]) == unsent && header(wait.asked[0], "If-Match") == "\"3\"", "the unsent save went up on 3");
    check(after_entry(*card.read()) == after_entry(card_with_record(nullptr, merged, 0, false, 0)), "the card is the server's record read again");
    check(!card.state().pending && card.state().revision == 4 && sync.revision() == 4 && sync.box() == 0, "revision 4");
    std::filesystem::remove_all(card.folder());
}

void recovered_save_without_an_answer() {
    const OnlineCard card(fresh_folder("stagec_noanswer"));
    const auto unsent = make_record(8, 5);
    const auto cache = card_with_record(nullptr, unsent, 0, true, 0);
    edit_file(card, cache);
    card.set_state({3, 150, true, 0, 8});
    for (const int status : {0, 503, 429, 401}) {
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(3, make_record(8, 4), 100)), error), "enter");
        Script wait{http, {{"PUT", answer(status, status ? "{\"code\":\"x\"}" : "")}}, {}};
        check(!sync.settle(std::ref(wait), error) && !error.empty(), "not settled: the room is not entered (" + std::to_string(status) + ")");
        check(record_of_box(*card.read(), 0) == make_record(8, 4), "the card never held the unsent save");
        check(dw4::save::read_whole_file(card.file()) == cache, "the cache file keeps the save");
        check(card.state().pending && card.state().revision == 3 && card.state().box == 0, "still pending for the next Play");
    }
    {
        // The upload was taken, but the server's record cannot be read again: not settled either.
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(3, make_record(8, 4), 100)), error), "enter");
        Script wait{http, {{"PUT", answer(200, "{\"revision\":4}")}, {"GET", answer(0, "")}}, {}};
        check(!sync.settle(std::ref(wait), error) && !error.empty(), "the reload failed: not settled");
        check(record_of_box(*card.read(), 0) == make_record(8, 4) && !card.state().pending && card.state().revision == 4,
              "the next Play loads revision 4 from the server");
    }
    std::filesystem::remove_all(card.folder());
}

void recovered_save_conflict_and_new_character() {
    {
        const OnlineCard card(fresh_folder("stagec_conflict"));
        const auto unsent = make_record(8, 5);
        edit_file(card, card_with_record(nullptr, unsent, 0, true, 0));
        card.set_state({3, 150, true, 0, 8});
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(3, make_record(8, 4), 100)), error), "enter");
        const auto newer = make_record(8, 9);
        Script wait{http,
                    {{"PUT", answer(409, "{\"code\":\"revision_conflict\",\"currentRevision\":5}")}, {"GET", answer(200, character_json(5, newer, 300))}},
                    {}};
        check(sync.settle(std::ref(wait), error) && sync.blocked(), "settled by the conflict's reload");
        check(record_of_box(*card.read(), 0) == newer, "the card holds the server's newest");
        bool kept = false;
        for (const auto& entry : std::filesystem::directory_iterator(card.backups()))
            if (const auto bytes = dw4::save::read_whole_file(entry.path()); bytes && record_of_box(*bytes, 0) == unsent) kept = true;
        check(kept, "the unsent save is kept in backups/");
        std::filesystem::remove_all(card.folder());
    }
    {
        // A new character whose first upload never arrived (404), refused now: no card, the new game flow.
        const OnlineCard card(fresh_folder("stagec_new"));
        edit_file(card, card_with_record(nullptr, make_record(600, 99), 0, true, 0));
        card.set_state({0, 10, true, 0, 600});
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(404, "{\"code\":\"no_online_character\"}"), error), "enter without a character");
        check(!card.read() && !card.store().slot_exists(0), "no card until the server took it");
        Script wait{http, {{"PUT", answer(422, "{\"code\":\"invalid_record\"}")}}, {}};
        check(sync.settle(std::ref(wait), error), "settled by the refusal");
        check(!card.read() && !std::filesystem::exists(card.file()) && card.state() == CardCacheState{}, "the new game flow");
        // Taken instead: the card is the server's record read again.
        edit_file(card, card_with_record(nullptr, make_record(600, 2), 0, true, 0));
        card.set_state({0, 10, true, 0, 600});
        FakeHttp http2;
        auto sync2 = make_sync(card, http2);
        check(sync2.enter(answer(404, "{\"code\":\"no_online_character\"}"), error), "enter again");
        Script wait2{http2, {{"PUT", answer(201, "{\"revision\":1}")}, {"GET", answer(200, character_json(1, make_record(600, 2), 10))}}, {}};
        check(sync2.settle(std::ref(wait2), error), "settled");
        check(header(wait2.asked[0], "If-None-Match") == "*" && record_of_box(*card.read(), 0) == make_record(600, 2) && sync2.revision() == 1,
              "the new character from the server");
        std::filesystem::remove_all(card.folder());
    }
}

} // namespace stage_c

void sha256_vectors() {
    check(sha256_hex({}) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA-256 of nothing");
    const std::string abc = "abc";
    check(sha256_hex(std::span(reinterpret_cast<const std::uint8_t*>(abc.data()), abc.size())) ==
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "SHA-256 of abc");
    const std::string two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    check(sha256_hex(std::span(reinterpret_cast<const std::uint8_t*>(two.data()), two.size())) ==
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
          "SHA-256 of two blocks");
    std::vector<std::uint8_t> million(1000000, 'a');
    check(sha256_hex(million) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", "SHA-256 of a million a");
}

void cloud_backup() {
    using namespace dw4::game::online::cloud;
    const auto folder = fresh_folder("cloud");
    const auto store = dw4::save::CardStore::single_file(folder / "savedata.dat", folder / "savedata_b.dat");
    const auto local = card_with_record(nullptr, make_record(11, 30, "Local"), 0, false, 1);
    check(store.write(0, local), "a local save");
    FakeHttp http;
    CloudBackup::Config config;
    config.submit = [&http](HttpRequest r) { return http.submit(std::move(r)); };
    config.device = "test-pc";
    config.client_version = "0.56.0";
    CloudBackup cloud(config);
    cloud.refresh();
    auto [meta_id, meta] = http.take();
    check(meta.path == "/cloud-save/meta", "meta request");
    cloud.on_response(meta_id, answer(404, "{\"code\":\"no_cloud_save\"}"));
    check(cloud.known() && !cloud.overview(), "no backup yet");
    cloud.upload(*store.read(0));
    auto [up_id, up] = http.take();
    check(up.method == "PUT" && header(up, "If-None-Match") == "*" && header(up, "X-Sha256") == sha256_hex(local) &&
              header(up, "X-Device-Name") == "test-pc" && up.body.size() == local.size(),
          "the first upload");
    cloud.on_response(up_id, answer(201, "{\"revision\":1,\"format\":\"gci\",\"sizeBytes\":90176,\"sha256\":\"" + sha256_hex(local) + "\"}"));
    auto [meta2_id, meta2] = http.take();
    (void)meta2;
    const auto newer = card_with_record(nullptr, make_record(11, 35, "Cloud"), 0, false, 2);
    const std::string overview = "{\"latest\":{\"revision\":3,\"format\":\"gci\",\"sizeBytes\":90176,\"sha256\":\"" +
                                 sha256_hex(newer) +
                                 "\",\"deviceName\":\"other-pc\",\"uploadedAt\":\"2026-10-30T10:00:00Z\"},"
                                 "\"boxes\":[{\"box\":0,\"used\":true,\"playerName\":\"Cloud\",\"digimon\":\"p_dorumon\",\"level\":35}],"
                                 "\"history\":[{\"revision\":2,\"format\":\"gci\",\"sha256\":\"00\"},{\"revision\":1,\"sha256\":\"" +
                                 sha256_hex(local) + "\"}]}";
    cloud.on_response(meta2_id, answer(200, overview));
    check(cloud.overview() && cloud.overview()->latest.revision == 3 && cloud.overview()->boxes.size() == 1 &&
              cloud.overview()->history.size() == 2 && cloud.overview()->boxes[0].level == 35,
          "the overview");
    // An upload over revision 3 that meets a newer one: 409, nothing overwritten.
    cloud.upload(*store.read(0));
    auto [up2_id, up2] = http.take();
    check(header(up2, "If-Match") == "\"3\"", "the upload carries the revision the player saw");
    cloud.on_response(up2_id, answer(409, "{\"code\":\"revision_conflict\",\"currentRevision\":4}"));
    check(cloud.message_is_error() && cloud.message().find("another PC") != std::string::npos, "409 is shown");
    // Download: a wrong body is refused, the right one replaces the local save after a backup.
    cloud.download(0, store, folder / "backups");
    auto [down_id, down] = http.take();
    check(down.path == "/cloud-save", "download the latest");
    cloud.on_response(down_id, answer(200, std::string(local.begin(), local.end())));
    check(cloud.message_is_error() && store.read(0) == local, "a checksum mismatch leaves the local save alone");
    cloud.download(0, store, folder / "backups");
    auto [down2_id, down2] = http.take();
    (void)down2;
    cloud.on_response(down2_id, answer(200, std::string(newer.begin(), newer.end())));
    check(!cloud.message_is_error() && store.read(0) == newer, "the download is the local save now");
    check(std::filesystem::exists(folder / "backups") && !std::filesystem::is_empty(folder / "backups"), "the old save was backed up");
    cloud.download(1, store, folder / "backups");
    auto [down3_id, down3] = http.take();
    check(down3.path == "/cloud-save?revision=1", "an older revision");
    cloud.on_response(down3_id, answer(200, std::string(local.begin(), local.end())));
    check(store.read(0) == local, "revision 1 back");
    cloud.restore(2);
    auto [rest_id, rest] = http.take();
    check(rest.method == "POST" && rest.path == "/cloud-save/restore/2", "restore request");
    (void)rest_id;
    std::filesystem::remove_all(folder);
}

void reward_recovery() {
    const OnlineCard card(fresh_folder("reward_recovery"));
    std::string error;
    const auto unsent = make_record(42, 12);
    {
        FakeHttp http;
        auto sync = make_sync(card, http);
        check(sync.enter(answer(200, character_json(3, make_record(42, 10), 100)), error), "enter before the boost");
        sync.staff_applied(70);
        sync.auto_save(make_record(42, 11), CharacterSync::Why::stage_change);
        sync.staff_applied(71);
        sync.auto_save(unsent, CharacterSync::Why::leave);
        const auto state = card.state();
        check(state.pending && state.revision == 3 && state.staff_ops == Ids{70, 71}, "the pending save has its own applied ids");
        check(state.pending_digest == record_digest(unsent) && state.sent != state.pending_digest,
              "the waiting save and the older in-flight save are distinct");
    }
    {
        FakeHttp http;
        auto sync = make_sync(card, http);
        const auto paid = make_record(42, 10);
        check(sync.enter(answer(200, character_json(5, paid, 100, 2)), error), "only rewards since the pending save");
        check(record_of_box(*card.read(), 0) == paid, "only the server's record is playable before recovery");
        const auto merged = make_record(42, 13);
        stage_c::Script wait{http, {{"PUT", answer(200, "{\"revision\":6}")}, {"GET", answer(200, character_json(6, merged, 150))}}, {}};
        check(sync.settle(std::ref(wait), error), "the reward merge settled");
        check(header(wait.asked[0], "If-Match") == "\"3\"" && body_record(wait.asked[0]) == unsent &&
                  body_staff_ops(wait.asked[0]) == Ids{70, 71}, "the original base and the cached ids go up together");
        check(wait.asked[1].path == "/online-character?load=1" && record_of_box(*card.read(), 0) == merged,
              "recovery loads the merged record and ends its pending staff changes");
        check(sync.revision() == 6 && !card.state().pending && card.state().staff_ops.empty(), "the merged revision has no outstanding ids");
    }
    {
        // A live credit could produce the same record as the server's reward revision.
        // The rejected op must not be dropped and the stale record sent again without it.
        FakeHttp http;
        auto sync = make_sync(card, http);
        stage_c::edit_file(card, card_with_record(nullptr, unsent, 1, true, 0));
        const auto digest = record_digest(unsent);
        card.set_state({6, 150, true, 1, 42, digest, digest, {80}});
        check(sync.enter(answer(200, character_json(7, unsent, 150, 6)), error), "matching digest with a reward-only advance");
        stage_c::Script wait{http, {{"PUT", answer(422, R"({"code":"staff_op_unknown","ids":[80]})")}}, {}};
        check(sync.settle(std::ref(wait), error) && wait.asked.size() == 1 && body_staff_ops(wait.asked[0]) == Ids{80},
              "a reward is distinguished from a lost PUT answer even with equal bytes");
        check(sync.revision() == 7 && card.state().revision == 7 && !card.state().pending &&
                  !std::filesystem::is_empty(card.backups()), "refusal keeps a backup and the full server revision");
    }
    for (const int base : {0, 3, 5, 6}) {
        FakeHttp http;
        auto sync = make_sync(card, http);
        stage_c::edit_file(card, card_with_record(nullptr, unsent, 0, true, 0));
        card.set_state({2, 100, true, 0, 42});
        check(sync.enter(answer(200, character_json(5, make_record(42, 14), 150, base)), error) && http.sent.empty(),
              "a missing or invalid range or an earlier save from another PC stays protected");
    }
    std::filesystem::remove_all(card.folder());
}

// own_lost_write_at_the_next_entry with a Discord or quest reward written after the save: the server's record holds the reward, so
// it is no copy of the save any more. The server names the save below the rewards by its digest.
void own_lost_write_below_a_reward() {
    const auto base = make_record(50, 10), sent = make_record(50, 11), newer = make_record(50, 12), paid = make_record(50, 20);
    const auto digest = record_digest(sent);
    // The game goes on `state` with `sent` in flight and no answer; `later`: a newer save waits behind it.
    const auto lose = [&](const OnlineCard& card, const HttpResponse& entry, bool later) {
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(entry, error), "enter before the reward");
        sync.tick(0);
        sync.auto_save(sent, CharacterSync::Why::stage_change);
        auto [id, put] = http.take();
        check(put.method == "PUT" && body_record(put) == sent, "the save goes up");
        sync.on_response(id, answer(0, ""));
        if (later) {
            sync.staff_applied(90); // (the reward reached the running game)
            sync.auto_save(newer, CharacterSync::Why::leave);
        }
        check(card.state().pending && card.state().sent == digest, "the save is named, its answer is missing");
    };
    const auto start = answer(200, character_json(3, base, 100));
    {
        // Nothing newer: the server has it, with the rewards on top. Nothing to upload, nothing to tell.
        const OnlineCard card(fresh_folder("reward_ownlost"));
        lose(card, start, false);
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(6, paid, 160, 4, digest)), error), "enter");
        check(http.sent.empty() && sync.take_notices().empty() && !std::filesystem::exists(card.backups()), "the save is known again");
        check(sync.revision() == 6 && !card.state().pending && record_of_box(*card.read(), 0) == paid, "the character with the rewards is played");
        std::filesystem::remove_all(card.folder());
    }
    {
        // A newer save goes up on the lost save's revision with the ids it holds, so the server merges it with the reward.
        const OnlineCard card(fresh_folder("reward_ownlost_newer"));
        lose(card, start, true);
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(5, paid, 160, 4, digest)), error), "enter");
        check(!told_saved_elsewhere(sync) && !std::filesystem::exists(card.backups()), "not another PC's save");
        const auto merged = make_record(50, 21);
        stage_c::Script wait{http, {{"PUT", answer(200, "{\"revision\":6}")}, {"GET", answer(200, character_json(6, merged, 170))}}, {}};
        check(sync.settle(std::ref(wait), error), "settled");
        check(header(wait.asked[0], "If-Match") == "\"4\"" && body_record(wait.asked[0]) == newer && body_staff_ops(wait.asked[0]) == Ids{90},
              "the newer save goes up on the lost one's revision");
        check(sync.revision() == 6 && record_of_box(*card.read(), 0) == merged, "the merged character is played");
        std::filesystem::remove_all(card.folder());
    }
    {
        // A new character's create, then the reward.
        const OnlineCard card(fresh_folder("reward_ownlost_new"));
        lose(card, answer(404, "{\"code\":\"no_online_character\"}"), false);
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(8, paid, 60, 7, digest)), error), "enter");
        check(http.sent.empty() && sync.take_notices().empty() && !std::filesystem::exists(card.backups()), "the create is known again");
        std::filesystem::remove_all(card.folder());
    }
    for (const auto& other : {std::string(), record_digest(make_record(50, 13))}) {
        // Another record below the rewards, or a server that does not name it: kept aside and told, as before.
        const OnlineCard card(fresh_folder("reward_notown"));
        lose(card, start, true);
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(5, paid, 160, 4, other)), error), "enter");
        check(http.sent.empty() && told_saved_elsewhere(sync) && std::filesystem::exists(card.backups()), "another PC's save stays protected");
        std::filesystem::remove_all(card.folder());
    }
    {
        // The ids of the cached save are unknown (the card and its state do not belong together): it does not go up.
        const OnlineCard card(fresh_folder("reward_ownlost_torn"));
        lose(card, start, true);
        stage_c::edit_file(card, card_with_record(nullptr, make_record(50, 14), 0, true, 0));
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(5, paid, 160, 4, digest)), error), "enter");
        check(http.sent.empty() && std::filesystem::exists(card.backups()), "a save without its ids is kept aside");
        std::filesystem::remove_all(card.folder());
    }
}

// 0.3.2 (M10): the game names what it holds for the revision its save goes up on, also when the save goes up at the next Play.
void held_record_is_named() {
    using Why = CharacterSync::Why;
    const auto start = make_record(60, 10), first = make_record(60, 11), second = make_record(60, 12), merged = make_record(60, 20);
    const auto hold = record_digest(first);
    const OnlineCard card(fresh_folder("held"));
    {
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(3, start, 100)), error) && card.state().base_digest == record_digest(start), "loaded: the server's record");
        sync.tick(0);
        sync.auto_save(first, Why::stage_change);
        auto [id, put] = http.take();
        check(header(put, "If-Match") == "\"3\"" && base_digest(put) == record_digest(start), "the first save is based on what was loaded");
        // Merged with a reward that came into the tables only (4): the game still holds its own record.
        sync.on_response(id, answer(200, "{\"revision\":5}"));
        check(card.state().revision == 5 && !card.state().pending && card.state().base_digest == hold, "saved: the own record");
        sync.auto_save(second, Why::stage_change);
        auto [id2, put2] = http.take();
        check(header(put2, "If-Match") == "\"5\"" && base_digest(put2) == hold, "the next one on it");
        sync.on_response(id2, answer(0, "")); // (and the game ends)
    }
    const auto next = answer(200, character_json(5, merged, 150, 0, {}, 5, hold));
    const auto state = card.state();
    const auto play_again = [&](const std::string& expected, const char* what) {
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(next, error), "the next Play");
        const auto put = http.take().second;
        check(header(put, "If-Match") == "\"5\"" && body_record(put) == second && base_digest(put) == expected, what);
        check(!told_saved_elsewhere(sync) && !std::filesystem::exists(card.backups()), "nothing is kept aside");
    };
    // The save goes up at the next Play, again and again until an answer comes, and names the same record.
    play_again(hold, "the unsent save names what the game held");
    check(card.state().revision == 5 && card.state().base_digest == hold && card.state().sent == record_digest(second), "still so after another end");
    play_again(hold, "and once more");
    // A state of 0.3.1 does not know it, and a record the state does not describe names nothing.
    auto old = state;
    old.base_digest.clear();
    card.set_state(old);
    play_again("", "a 0.3.1 state: as before");
    auto torn = state;
    torn.pending_digest = record_digest(make_record(60, 13));
    card.set_state(torn);
    play_again("", "another record than the state's: as before");
    // Taken: the card is the merged character, which the game holds from then on.
    card.set_state(state);
    {
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(next, error), "the next Play");
        const auto both = make_record(60, 21);
        stage_c::Script wait{http, {{"PUT", answer(200, "{\"revision\":6}")}, {"GET", answer(200, character_json(6, both, 160))}}, {}};
        check(sync.settle(std::ref(wait), error) && base_digest(wait.asked[0]) == hold, "settled");
        check(card.state().revision == 6 && card.state().base_digest == record_digest(both), "the reloaded record is held");
        sync.auto_save(make_record(60, 22), Why::stage_change);
        check(base_digest(http.take().second) == record_digest(both), "and named");
    }
    std::filesystem::remove_all(card.folder());
}

// 0.3.2 (M11): the lost save was merged, so the server's record has another digest and more revisions than one lie between. The server
// names it by the record this game sent: no other PC's save, and the newer one goes up on it.
void own_lost_write_in_a_merged_save() {
    const auto base = make_record(61, 10), sent = make_record(61, 11), newer = make_record(61, 12), merged = make_record(61, 20), paid = make_record(61, 30);
    const auto digest = record_digest(sent);
    const auto lose = [&](const OnlineCard& card, const HttpResponse& entry, bool later) {
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(entry, error), "enter before the merge");
        sync.tick(0);
        sync.staff_applied(90);
        sync.auto_save(sent, CharacterSync::Why::stage_change);
        sync.on_response(http.take().first, answer(0, ""));
        if (later) sync.auto_save(newer, CharacterSync::Why::leave);
        check(card.state().pending && card.state().sent == digest, "the save is named, its answer is missing");
    };
    const auto start = answer(200, character_json(3, base, 100));
    // The merged save on top (4: a reward in the tables, 5: the save), and with another reward above it.
    const auto on_top = answer(200, character_json(5, merged, 160, 0, {}, 5, digest));
    const auto below = answer(200, character_json(6, paid, 160, 5, record_digest(merged), 5, digest));
    for (const auto& now : {on_top, below}) {
        const auto record = character_api::parse_character(now)->record;
        {
            // Nothing newer: nothing to upload, nothing to tell, nothing kept aside.
            const OnlineCard card(fresh_folder("merged_ownlost"));
            lose(card, start, false);
            FakeHttp http;
            auto sync = make_sync(card, http);
            std::string error;
            check(sync.enter(now, error), "enter");
            check(http.sent.empty() && sync.take_notices().empty() && !std::filesystem::exists(card.backups()), "the save is known again");
            check(!card.state().pending && record_of_box(*card.read(), 0) == record && card.state().base_digest == record_digest(record),
                  "the character with the reward is played");
            std::filesystem::remove_all(card.folder());
        }
        // A newer save goes up on the lost one's revision and names the lost one as what the game holds.
        const OnlineCard card(fresh_folder("merged_ownlost_newer"));
        lose(card, start, true);
        for (int play = 0; play < 2; ++play) {
            // (The first Play's answer is lost as well: the second one finds the same state and sends the same save.)
            FakeHttp http;
            auto sync = make_sync(card, http);
            std::string error;
            check(sync.enter(now, error), "enter");
            check(!told_saved_elsewhere(sync) && !std::filesystem::exists(card.backups()), "not another PC's save");
            const auto& put = http.sent.front().second;
            check(header(put, "If-Match") == "\"5\"" && body_record(put) == newer && base_digest(put) == digest && body_staff_ops(put) == Ids{90},
                  "the newer save goes up on the lost one's revision");
            check(card.state().revision == 5 && card.state().base_digest == digest && card.state().sent == record_digest(newer), "the state names both");
        }
        {
            // That one arrived too, merged as 7: known again, nothing goes up twice.
            FakeHttp http;
            auto sync = make_sync(card, http);
            std::string error;
            check(sync.enter(answer(200, character_json(7, make_record(61, 40), 170, 0, {}, 7, record_digest(newer))), error), "enter");
            check(http.sent.empty() && !std::filesystem::exists(card.backups()) && sync.revision() == 7, "the recovered save is known again");
        }
        std::filesystem::remove_all(card.folder());
    }
    {
        // A new character's create, merged over by nothing, and a newer save.
        const OnlineCard card(fresh_folder("merged_ownlost_new"));
        lose(card, answer(404, "{\"code\":\"no_online_character\"}"), true);
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(8, sent, 60, 0, {}, 8, digest)), error), "enter");
        check(header(http.sent.front().second, "If-Match") == "\"8\"" && base_digest(http.sent.front().second) == digest, "on the create");
        std::filesystem::remove_all(card.folder());
    }
    // Another PC's save, staff's change on top (the server names none), a 0.3.1 server, a cache that is not the state's record: kept aside.
    for (const int now : {0, 1, 2, 3}) {
        const OnlineCard card(fresh_folder("merged_notown"));
        lose(card, start, true);
        if (now == 3) stage_c::edit_file(card, card_with_record(nullptr, make_record(61, 14), 0, true, 0));
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        const auto named = now == 0 ? record_digest(make_record(61, 13)) : digest;
        check(sync.enter(now == 0 || now == 3 ? answer(200, character_json(5, merged, 160, 0, {}, 5, named)) : answer(200, character_json(6 - now, merged, 160)),
                         error), "enter");
        check(http.sent.empty() && told_saved_elsewhere(sync) && std::filesystem::exists(card.backups()), "kept aside as before");
        std::filesystem::remove_all(card.folder());
    }
}

// The server merged a staff change of the extra form alone into this game's save: the original record stays as it was sent, only the extra
// form differs. The server names the save by both parts, and the game says for both what it holds, so neither the newer save on this PC
// nor the change is lost.
void extra_form_in_a_merged_save() {
    namespace save = dw4::save;
    const auto text_of = [](const HttpRequest& put, const char* field) {
        const auto v = json::parse(put.body);
        check(v.has_value(), "the PUT body is JSON");
        return (*v)[field].str().value_or("");
    };
    const auto extra_of = [&](const CharacterRecord& r) { return text_of(character_api::put_request(r, 1, 0, {}), "extraForm"); };
    const auto extra_digest = [&](const CharacterRecord& r) { return sha256_hex(base64_decode(extra_of(r)).value()); };
    // The server's answer: `named` is the save its newest revision came from ("gameSave"), `with_extra` whether it names the extra form, too.
    const auto entry = [&](int revision, const CharacterRecord& r, const CharacterRecord* named, bool with_extra, int reward_above = 0) {
        const auto outside = body_record(character_api::put_request(r, 1, 0, {}));
        std::string body = character_json(revision + reward_above, outside, 0, reward_above ? revision : 0, record_digest(r), named ? revision : 0,
                                          named ? record_digest(*named) : "");
        body.pop_back();
        body += ",\"kuzuhamonUnlocked\":true,\"extraForm\":\"" + extra_of(r) + "\"";
        if (named && with_extra) body += ",\"gameSaveExtraDigest\":\"" + extra_digest(*named) + "\"";
        return answer(200, body + "}");
    };
    const auto backed_up = [](const OnlineCard& card) { return std::filesystem::exists(card.backups()); };
    std::string error;
    for (const bool in_use : {false, true}) {
        const auto playing = [&](int exp, int level = 2) {
            auto r = save::decode(make_record(43, 1).bytes);
            if (in_use) r.digimon = "p_agumon";
            r.base_isuse[0] = 1;
            r.level = in_use ? level : 1;
            r.extra = save::ExtraForm{in_use, level, exp};
            r.extra->skill.fill(1);
            return CharacterRecord{save::encode(r), r.extra};
        };
        const auto start = playing(100), sent = playing(200), newer = playing(300);
        auto merged = playing(500000, 50);
        merged.extra->upcnt[3] = 75;
        check(record_digest(merged) == record_digest(sent) && extra_digest(merged) != extra_digest(sent), "only the extra form differs");
        // Revision 10 is played, the save goes up on it; the server merged staff's change (11) into it (12).
        const auto play = [&](const OnlineCard& card, bool answered, bool later) {
            FakeHttp http;
            auto sync = make_sync(card, http);
            check(sync.enter(entry(10, start, nullptr, false), error), "enter before the change");
            sync.auto_save(sent, CharacterSync::Why::stage_change);
            auto [id, put] = http.take();
            check(base_digest(put) == record_digest(start) && text_of(put, "baseExtraDigest") == extra_digest(start), "the update names both parts it holds");
            sync.on_response(id, answered ? answer(200, "{\"revision\":12}") : answer(0, ""));
            if (later) sync.auto_save(newer, CharacterSync::Why::leave);
            if (answered && later)
                check(text_of(http.take().second, "baseExtraDigest") == extra_digest(sent), "after the answer: what this game sent, not what the server holds");
        };
        const auto goes_up = [&](const OnlineCard& card, const HttpResponse& now, const std::string& what) {
            // (The first Play's answer is lost as well: the second one sends the same.)
            for (int time = 0; time < 2; ++time) {
                FakeHttp http;
                auto sync = make_sync(card, http);
                check(sync.enter(now, error), what + ": enter");
                check(!backed_up(card) && !told_saved_elsewhere(sync), what + ": not another PC's save");
                const auto put = http.take().second;
                check(header(put, "If-Match") == "\"12\"" && text_of(put, "extraForm") == extra_of(newer) && base_digest(put) == record_digest(sent) &&
                          text_of(put, "baseExtraDigest") == extra_digest(sent),
                      what + ": the newer save goes up and says what this game holds");
            }
        };
        for (const bool answered : {false, true})
            for (const int reward : {0, 1}) {
                const OnlineCard card(fresh_folder("extra_merged"));
                play(card, answered, true);
                goes_up(card, entry(12, merged, &sent, true, reward), answered ? "answered" : "lost answer");
                // It arrives, and the server's character is read again: from then on that one is what the game holds.
                FakeHttp http;
                auto sync = make_sync(card, http);
                check(sync.enter(entry(12, merged, &sent, true), error), "enter once more");
                stage_c::Script wait{http, {{"PUT", answer(200, "{\"revision\":13}")}, {"GET", entry(13, merged, &newer, true)}}, {}};
                check(sync.settle(std::ref(wait), error) && record_of_box(*sync.card().read(), 0, true) == merged, "the merged character is played");
                sync.auto_save(playing(500001, 50), CharacterSync::Why::stage_change);
                check(text_of(http.take().second, "baseExtraDigest") == extra_digest(merged), "the next save is based on it");
                std::filesystem::remove_all(card.folder());
            }
        {
            // Nothing newer on this PC: the server holds it all.
            const OnlineCard card(fresh_folder("extra_merged_same"));
            play(card, false, false);
            FakeHttp http;
            auto sync = make_sync(card, http);
            check(sync.enter(entry(12, merged, &sent, true), error) && http.sent.empty() && !backed_up(card) && sync.take_notices().empty() &&
                      record_of_box(*card.read(), 0, true) == merged && !card.state().pending, "the lost save is known again, staff's change is played");
            std::filesystem::remove_all(card.folder());
        }
        // A server that does not name the extra form, or another game's one: kept aside, as before.
        for (const bool named : {false, true}) {
            const OnlineCard card(fresh_folder("extra_merged_other"));
            play(card, false, true);
            FakeHttp http;
            auto sync = make_sync(card, http);
            const auto other = playing(201);
            check(sync.enter(entry(12, merged, named ? &other : &sent, named), error) && http.sent.empty() && told_saved_elsewhere(sync) && backed_up(card),
                  "another game's extra form: this save is kept aside");
            std::filesystem::remove_all(card.folder());
        }
        // A cache that is not the state's record says nothing about what the game holds.
        {
            const OnlineCard card(fresh_folder("extra_merged_crash"));
            play(card, true, true);
            stage_c::edit_file(card, card_with_record(nullptr, playing(400), 0, true, 0));
            FakeHttp http;
            auto sync = make_sync(card, http);
            check(sync.enter(entry(12, merged, &sent, true), error), "enter after the crash");
            const auto put = http.take().second;
            check(base_digest(put).empty() && put.body.find("baseExtraDigest") == std::string::npos, "neither digest");
            std::filesystem::remove_all(card.folder());
        }
        // The recovered save names an op the server refuses: over the merge it does not go again without the id, over a save the server
        // kept as it came it does.
        for (const bool over_merge : {true, false}) {
            const OnlineCard card(fresh_folder("extra_merged_op"));
            {
                FakeHttp http;
                auto sync = make_sync(card, http);
                check(sync.enter(entry(10, start, nullptr, false), error), "enter");
                sync.auto_save(sent, CharacterSync::Why::stage_change);
                sync.on_response(http.take().first, answer(200, "{\"revision\":12}"));
                sync.staff_applied(80);
                sync.auto_save(newer, CharacterSync::Why::leave);
            }
            FakeHttp http;
            auto sync = make_sync(card, http);
            check(sync.enter(entry(12, over_merge ? merged : sent, &sent, true), error), "enter");
            sync.on_response(http.take().first, answer(422, R"({"code":"staff_op_unknown","ids":[80]})"));
            check(over_merge ? http.sent.empty() && backed_up(card) : body_staff_ops(http.take().second).empty() && !backed_up(card),
                  over_merge ? "over the merge: kept aside" : "over its own save: again without the id");
            std::filesystem::remove_all(card.folder());
        }
    }
    // An account without the form names none of it, nor does a new character.
    const OnlineCard card(fresh_folder("extra_merged_none"));
    FakeHttp http;
    auto sync = make_sync(card, http);
    check(sync.enter(answer(200, character_json(3, make_record(43, 4), 0)), error), "enter without the form");
    sync.auto_save(make_record(43, 5), CharacterSync::Why::stage_change);
    check(http.take().second.body.find("baseExtraDigest") == std::string::npos, "no extra form, no digest of one");
    std::filesystem::remove_all(card.folder());
    // The form was granted after that game's Play: the server kept a row it had of it, at rest, beside a save that named none. The lost
    // save (12, over a staff revision) is this game's all the same, and the newer one goes up with that row.
    const OnlineCard later(fresh_folder("extra_merged_granted"));
    const auto plain = [](int level, bool granted) {
        auto r = save::decode(make_record(43, level).bytes);
        r.base_isuse[0] = 1;
        if (granted) r.extra.emplace(save::ExtraForm{false, 40, 300000}).skill.fill(1);
        return CharacterRecord{save::encode(r), r.extra};
    };
    {
        FakeHttp web;
        auto before = make_sync(later, web);
        check(before.enter(answer(200, character_json(10, plain(1, false), 0)), error), "enter before the grant");
        before.auto_save(plain(2, false), CharacterSync::Why::stage_change);
        before.on_response(web.take().first, answer(0, ""));
        before.auto_save(plain(3, false), CharacterSync::Why::leave);
    }
    const auto kept = plain(2, true);
    FakeHttp web;
    auto after = make_sync(later, web);
    check(after.enter(entry(12, kept, &kept, true), error) && !told_saved_elsewhere(after) && !backed_up(later), "enter with the form");
    const auto put = web.take().second;
    check(header(put, "If-Match") == "\"12\"" && base_digest(put) == record_digest(kept) && text_of(put, "extraForm") == extra_of(kept) &&
              put.body.find("baseExtraDigest") == std::string::npos, "the newer save goes up with the server's row, whose digest it never held");
    std::filesystem::remove_all(later.folder());
}

// The pending save goes up on this game's own merged save and names an op the server refuses: it does not go again without the id, it
// is kept aside.
void unknown_op_above_a_merged_save() {
    const auto start = make_record(62, 10), sent = make_record(62, 11), newer = make_record(62, 12), merged = make_record(62, 20);
    const auto own = record_digest(sent), next = record_digest(newer);
    const auto refused = answer(422, R"({"code":"staff_op_unknown","ids":[80]})");
    const auto play = [&](const char* name, const dw4::game::online::CardCacheState& state, const HttpResponse& entry, bool again) {
        const OnlineCard card(fresh_folder(name));
        stage_c::edit_file(card, card_with_record(nullptr, newer, 0, true, 0));
        card.set_state(state);
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(entry, error), std::string(name) + ": enter");
        const auto held = character_api::parse_character(entry)->record;
        stage_c::Script wait{http, {{"PUT", refused}}, {}};
        if (again) {
            wait.answers.emplace_back("PUT", answer(200, "{\"revision\":6}"));
            wait.answers.emplace_back("GET", answer(200, character_json(6, newer, 170)));
        }
        check(sync.settle(std::ref(wait), error), std::string(name) + ": settled");
        check(header(wait.asked[0], "If-Match") == "\"5\"" && body_record(wait.asked[0]) == newer && body_staff_ops(wait.asked[0]) == Ids{80},
              std::string(name) + ": the save goes up with its id");
        if (again) {
            check(wait.asked.size() == 3 && body_record(wait.asked[1]) == newer && body_staff_ops(wait.asked[1]).empty() &&
                      !std::filesystem::exists(card.backups()), std::string(name) + ": nothing to merge, it goes again without the id");
        } else {
            check(wait.asked.size() == 1 && http.sent.empty(), std::string(name) + ": it does not go again");
            bool kept = false;
            for (const auto& entry_file : std::filesystem::directory_iterator(card.backups()))
                if (const auto bytes = dw4::save::read_whole_file(entry_file.path()); bytes && record_of_box(*bytes, 0) == newer) kept = true;
            check(kept && !sync.take_notices().empty(), std::string(name) + ": kept in backups/, and the player is told");
            check(sync.revision() == 5 && !card.state().pending && card.state().base_digest == record_digest(held) &&
                      record_of_box(*card.read(), 0) == held, std::string(name) + ": the server's character is played");
            // The next save starts from that record, so nothing of the merge is missing in it.
            sync.auto_save(make_record(62, 21), CharacterSync::Why::stage_change);
            const auto put = http.take().second;
            check(header(put, "If-Match") == "\"5\"" && base_digest(put) == record_digest(held) && body_staff_ops(put).empty(),
                  std::string(name) + ": the next save is based on it");
        }
        std::filesystem::remove_all(card.folder());
    };
    const auto on_merge = answer(200, character_json(5, merged, 160, 0, {}, 5, own));
    const dw4::game::online::CardCacheState answered{5, 150, true, 0, 62, {}, next, {80}, own};
    play("unknown_op_answered", answered, on_merge, false);
    play("unknown_op_lost", {3, 150, true, 0, 62, own, next, {80}, record_digest(start)}, on_merge, false);
    // Where the server writes the save as it is, it goes again without the id, as before: the revision is the save as this game sent it,
    // the server stored it changed without a merge, a 0.3.1 server, a 0.3.1 state.
    play("unknown_op_plain", answered, answer(200, character_json(5, sent, 160, 0, {}, 5, own)), true);
    play("unknown_op_clamped", answered, answer(200, character_json(5, merged, 160, 0, {}, 5, record_digest(merged))), true);
    play("unknown_op_old_server", answered, answer(200, character_json(5, merged, 160)), true);
    play("unknown_op_old_state", {5, 150, true, 0, 62, {}, next, {80}}, on_merge, true);
}

// A stage save behind an early PUT can hold one more staff edit without changing the record.
// The server might have taken the PUT or missed it entirely. Only the local cache survives.
void unchanged_staff_save_after_a_lost_answer() {
    using Why = CharacterSync::Why;
    const auto run = [](const char* name, bool accepted, bool another) {
        const OnlineCard card(fresh_folder(name));
        const auto record = make_record(42, 10, "Kim");
        const auto digest = record_digest(record);
        const auto start = answer(200, character_json(5, record, 120));
        std::string error;
        {
            FakeHttp http;
            auto sync = make_sync(card, http);
            check(sync.enter(start, error), "enter before the lost answer");
            sync.tick(10);
            sync.staff_applied(70);
            sync.tick(12);
            sync.auto_save(record, Why::staff_change);
            check(body_staff_ops(http.take().second) == Ids{70}, "the first PUT");
            if (another) sync.staff_applied(71);
            sync.auto_save(record, Why::stage_change);
            check(http.sent.empty() && card.state().later_staff_ops == (another ? Ids{71} : Ids{}), "only new ids marked locally");
        }
        FakeHttp http;
        auto sync = make_sync(card, http);
        const auto held = answer(200, character_json(6, record, 120, 0, {}, 6, digest));
        check(sync.enter(accepted ? held : start, error), "recover equal records");
        if (accepted && !another) {
            check(http.sent.empty() && !card.state().pending && sync.revision() == 6, "no extra id: no repeat upload");
        } else {
            const auto [id, put] = http.take();
            check(header(put, "If-Match") == (accepted ? "\"6\"" : "\"5\"") && body_staff_ops(put) == (accepted ? Ids{71} : Ids{70, 71}),
                  "only the ids missing from the recovered revision");
            check(card.state().later_staff_ops.empty(), "the recovery PUT names all remaining ids");
            const int revision = accepted ? 7 : 6;
            sync.on_response(id, answer(200, "{\"revision\":" + std::to_string(revision) + "}"));
            const auto [get, read] = http.take();
            check(read.method == "GET", "reload the server's merged character");
            sync.on_response(get, answer(200, character_json(revision, record, 120)));
            check(http.sent.empty() && !card.state().pending && sync.revision() == revision, "recovery settles once");
        }
        std::filesystem::remove_all(card.folder());
    };
    run("staff_same_held", true, false);
    run("staff_same_more", true, true);
    run("staff_same_missing", false, true);
}

void periodic_saves() {
    using Why = CharacterSync::Why;
    const OnlineCard card(fresh_folder("periodic"));
    FakeHttp http;
    auto sync = make_sync(card, http);
    std::string error;
    const auto base = make_record(42, 10, "Kim"), next = make_record(42, 11, "Kim"), last = make_record(42, 12, "Kim");
    check(sync.enter(answer(200, character_json(5, base, 120)), error), "periodic save enters");
    sync.game_started();
    sync.tick(600);
    sync.add_play_time(59.5);
    sync.add_ride_time(160.25);
    check(sync.play_seconds() == 339 && !sync.periodic_save_due(), "ride duration adds to the character but not to the autosave timer");
    sync.auto_save(next, Why::periodic);
    check(http.sent.empty() && !sync.periodic_save_due(), "loading time does not count towards the minute");
    sync.add_play_time(0.5);
    check(sync.periodic_save_due(), "one minute of live play");
    sync.auto_save(base, Why::periodic);
    check(http.sent.empty() && !sync.periodic_save_due() && !card.state().pending, "unchanged check resets the timer without a PUT");
    sync.add_play_time(60);
    sync.auto_save(next, Why::periodic);
    auto [id, put] = http.take();
    check(header(put, "If-Match") == "\"5\"" && body_record(put) == next &&
          card.state().pending && record_of_box(*card.read(), 0) == next, "periodic save caches before sending");
    sync.add_play_time(60);
    check(!sync.periodic_save_due(), "no periodic write during an outstanding request");
    sync.auto_save(last, Why::stage_change);
    sync.on_response(id, answer(200, R"({"revision":6})"));
    auto [id2, put2] = http.take();
    check(header(put2, "If-Match") == "\"6\"" && body_record(put2) == last, "the newer stage save follows");
    sync.on_response(id2, answer(200, R"({"revision":7})"));
    check(!sync.periodic_save_due() && !card.state().pending, "stage save restarts the interval");
    sync.add_play_time(60);
    sync.staff_applied(33);
    sync.auto_save(last, Why::periodic);
    check(!sync.periodic_save_due() && http.sent.empty(), "the minute cannot bypass a staff batch");
    sync.tick(602);
    sync.auto_save(last, Why::staff_change);
    auto [id3, put3] = http.take();
    sync.on_response(id3, answer(200, R"({"revision":8})"));
    check(body_staff_ops(put3) == Ids{33} && !sync.periodic_save_due(), "staff save restarts the interval");
    sync.add_play_time(60);
    sync.replaced();
    sync.auto_save(next, Why::periodic);
    check(!sync.periodic_save_due() && http.sent.empty() && !card.state().pending, "no periodic cache write after replacement");
    std::filesystem::remove_all(card.folder());
}

void staff_ops_named() {
    using Why = CharacterSync::Why;
    {
        const OnlineCard card(fresh_folder("best_equip"));
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        const auto base = make_record(42, 10, "Kim"), equipped = make_record(42, 11, "Kim"), next = make_record(42, 12, "Kim");
        check(sync.enter(answer(200, character_json(5, base, 120)), error), "live equipment save enters");
        sync.game_started();
        sync.tick(10);
        sync.kit_applied();
        sync.tick(11.9);
        sync.kit_applied();
        check(!sync.staff_save_due(), "live equipment batches from the first edit");
        sync.tick(12);
        check(sync.staff_save_due(), "live equipment prompts an early snapshot with no merge IDs");
        sync.auto_save(equipped, Why::staff_change);
        auto [id1, put1] = http.take();
        check(body_staff_ops(put1).empty() && body_record(put1) == equipped && card.state().pending,
              "equipment and skills travel in the same cached save without a second staff grant");
        sync.kit_applied();
        sync.on_response(id1, answer(200, R"({"revision":6})"));
        sync.tick(19);
        check(!sync.staff_save_due(), "a second command respects the normal upload rate");
        sync.tick(22);
        check(sync.staff_save_due(), "the previous acknowledgement does not consume new equipment");
        sync.auto_save(next, Why::stage_change);
        auto [id2, put2] = http.take();
        sync.on_response(id2, answer(200, R"({"revision":7})"));
        sync.tick(35);
        check(body_record(put2) == next && body_staff_ops(put2).empty() && !sync.staff_save_due() && !card.state().pending,
              "a stage snapshot already covers the equipment");
    }
    {
        const OnlineCard card(fresh_folder("staff_after_refusal"));
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        const auto base = make_record(42, 10, "Kim");
        check(sync.enter(answer(200, character_json(5, base, 120)), error), "staff refusal enters");
        sync.tick(10);
        sync.staff_applied(70);
        sync.tick(12);
        sync.auto_save(base, Why::staff_change);
        auto [id1, put1] = http.take();
        check(body_staff_ops(put1) == Ids{70}, "the staff change is named");
        sync.on_response(id1, answer(422, R"({"code":"invalid_record"})"));
        sync.tick(13);
        check(!sync.staff_save_due() && !sync.periodic_save_due() && http.sent.empty(), "no hot loop after a validation refusal");
        sync.add_play_time(60);
        sync.tick(73);
        check(sync.periodic_save_due(), "a refused staff change cannot starve the next periodic save");
        const auto changed = make_record(42, 11, "Kim");
        sync.auto_save(changed, Why::periodic);
        auto [id2, put2] = http.take();
        check(body_staff_ops(put2) == Ids{70} && body_record(put2) == changed, "next snapshot retains the unacknowledged op");
        sync.on_response(id2, answer(200, R"({"revision":6})"));
        check(sync.staff_named().empty() && !card.state().pending, "accepted retry settles the change");
    }
    {
        const OnlineCard card(fresh_folder("staff_quick"));
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        const auto base = make_record(42, 10, "Kim");
        check(sync.enter(answer(200, character_json(5, base, 120)), error), "early staff save enters");
        sync.tick(10);
        check(!sync.staff_save_due(), "no periodic upload without data changes");
        sync.staff_applied(70);
        sync.tick(11.9);
        sync.staff_applied(71);
        check(!sync.staff_save_due(), "staff changes coalesce");
        sync.tick(12);
        check(sync.staff_save_due(), "deadline follows the first change");
        sync.auto_save(base, Why::staff_change);
        auto [id1, put1] = http.take();
        check(body_staff_ops(put1) == Ids{70, 71} && card.state().pending && !sync.staff_save_due(),
              "even an unchanged record names new ids and survives an interrupted upload");
        sync.staff_applied(72);
        sync.auto_save(base, Why::stage_change);
        check(http.sent.empty(), "the stage change waits for the early upload");
        sync.on_response(id1, answer(200, R"({"revision":6})"));
        auto [id2, put2] = http.take();
        check(header(put2, "If-Match") == "\"6\"" && body_staff_ops(put2) == Ids{70, 71, 72},
              "same record but another new id goes on the next revision");
        sync.on_response(id2, answer(200, R"({"revision":7})"));
        check(!card.state().pending && sync.staff_named().empty(), "both uploads settled");
        sync.staff_applied(73);
        sync.tick(21.9);
        check(!sync.staff_save_due(), "leave upload capacity for stage changes");
        sync.tick(22);
        check(sync.staff_save_due(), "cooled down");
        const auto changed = make_record(42, 11, "Kim");
        sync.auto_save(changed, Why::staff_change);
        auto [id3, put3] = http.take();
        check(body_staff_ops(put3) == Ids{73}, "only the remaining id");
        sync.auto_save(changed, Why::stage_change);
        sync.on_response(id3, answer(200, R"({"revision":8})"));
        sync.tick(45);
        check(http.sent.empty() && sync.idle() && !sync.staff_save_due(), "no duplicate after the early save");
        sync.staff_applied(74);
        sync.tick(48);
        sync.replaced();
        check(!sync.staff_save_due(), "a superseded login cannot send early saves");
        std::filesystem::remove_all(card.folder());
    }
    {
        // Named until an accepted upload named them; the 422 staff_op_unknown retry.
        const OnlineCard card(fresh_folder("staff"));
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(5, make_record(42, 10, "Kim"), 100)), error), "enter revision 5");
        sync.auto_save(make_record(42, 11, "Kim"), Why::stage_change);
        auto [id1, put1] = http.take();
        check(body_staff_ops(put1).empty() && put1.body.find("staffCheats") == std::string::npos, "no op yet: staffOps [], no staffCheats");
        sync.on_response(id1, answer(200, "{\"revision\":6}"));
        // Two applied data ops (70 twice: a replayed step's), then a save names both.
        sync.staff_applied(70);
        sync.staff_applied(71);
        sync.staff_applied(70);
        check(sync.staff_named() == Ids{70, 71}, "each id once, oldest first");
        sync.auto_save(make_record(42, 12, "Kim"), Why::stage_change);
        auto [id2, put2] = http.take();
        check(header(put2, "If-Match") == "\"6\"" && body_staff_ops(put2) == Ids{70, 71}, "the upload on revision 6 names 70 and 71");
        // 72 applies while it flies; the next save waits and names all three (70 and 71 are not accepted yet).
        sync.staff_applied(72);
        sync.auto_save(make_record(42, 13, "Kim"), Why::stage_change);
        check(http.sent.empty(), "one upload at a time");
        sync.on_response(id2, answer(200, "{\"revision\":8}")); // (merged on the GM revision 7)
        check(sync.staff_named() == Ids{72}, "the accepted upload's ids leave the list");
        auto [id3, put3] = http.take();
        check(header(put3, "If-Match") == "\"8\"" && body_staff_ops(put3) == Ids{70, 71, 72},
              "the waiting save names what its record holds (70 and 71 again: the base holds them, harmless)");
        // 422 staff_op_unknown with ids [71]: exactly 71 dropped, the same save (same revision, same record) again.
        sync.on_response(id3, answer(422, "{\"code\":\"staff_op_unknown\",\"title\":\"x\",\"ids\":[71]}"));
        auto [id4, put4] = http.take();
        check(header(put4, "If-Match") == "\"8\"" && body_record(put4) == make_record(42, 13, "Kim") && body_staff_ops(put4) == Ids{70, 72},
              "the same save again without 71");
        check(sync.take_notices().empty(), "no notice for the retry");
        // A second staff_op_unknown for that save refuses it like any 422: no third try, and 72 is dropped too.
        sync.on_response(id4, answer(422, "{\"code\":\"staff_op_unknown\",\"ids\":[72]}"));
        check(http.sent.empty() && sync.staff_named().empty(), "the same save goes again once only; 72 left the list");
        check(!sync.take_notices().empty(), "the refusal is told");
        // A refused id never comes back (a replay applies 71 again); a new op is named.
        sync.staff_applied(71);
        sync.staff_applied(72);
        sync.staff_applied(73);
        sync.auto_save(make_record(42, 14, "Kim"), Why::stage_change);
        auto [id5, put5] = http.take();
        check(header(put5, "If-Match") == "\"8\"" && body_staff_ops(put5) == Ids{73}, "refused ids are never named again");
        // A 422 staff_op_unknown without ids (no 0.2.6 server) is a plain refusal.
        sync.on_response(id5, answer(422, "{\"code\":\"staff_op_unknown\"}"));
        check(http.sent.empty() && sync.staff_named() == Ids{73}, "no ids: refused, nothing dropped");
        std::filesystem::remove_all(card.folder());
    }
    {
        // Overflow: the oldest id leaves the list unnamed; an upload names at most 32.
        const OnlineCard card(fresh_folder("staff_full"));
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(5, make_record(42, 10, "Kim"), 100)), error), "enter");
        for (std::uint32_t id = 1000; id < 1040; ++id) sync.staff_applied(id);
        check(sync.staff_named().size() == CharacterSync::kStaffNamed && sync.staff_named().front() == 1008 &&
                  sync.staff_named().back() == 1039 && sync.staff_overflow() == 8,
              "40 applied without an upload: the newest 32 stay, 8 left unnamed");
        sync.auto_save(make_record(42, 11, "Kim"), Why::leave);
        auto [id, put] = http.take();
        check(body_staff_ops(put).size() == 32 && body_staff_ops(put).front() == 1008, "the upload names 32");
        (void)id;
        std::filesystem::remove_all(card.folder());
    }
    {
        // The card boxes: a call plays that box's record, so the list becomes the one it was written with; a new
        // character holds none; staffCheats while the own one-hit / God is on.
        const OnlineCard card(fresh_folder("staff_card"));
        FakeHttp http;
        auto sync = make_sync(card, http);
        std::string error;
        check(sync.enter(answer(200, character_json(5, make_record(42, 10, "Kim"), 100)), error), "enter");
        sync.staff_applied(80);
        const auto room = make_record(42, 11, "Kim");
        const auto before = card.read();
        card.write(card_with_record(&*before, room, 1, true, 0));
        sync.card_written(1); // (the save room wrote box 1 with 80 applied)
        auto [id1, put1] = http.take();
        check(body_record(put1) == room && body_staff_ops(put1) == Ids{80}, "the save room's upload names 80");
        sync.staff_applied(81); // (applied after the write: the box does not hold it)
        sync.on_response(id1, answer(422, "{\"code\":\"invalid_record\"}"));
        check(sync.staff_named() == Ids{80, 81}, "a refused save accepts nothing");
        sync.character_called(1, 42);
        sync.game_started();
        check(sync.staff_named() == Ids{80}, "box 1 called: its list (81 is not in the game any more)");
        sync.staff_applied(82);
        auto context = character_api::Context{};
        context.staff_cheats = true;
        sync.set_context(context);
        sync.auto_save(make_record(42, 12, "Kim"), Why::stage_change); // (into box 1, the online character's)
        auto [id2, put2] = http.take();
        check(body_staff_ops(put2) == Ids{80, 82}, "the auto save names 80 and 82");
        const auto v = json::parse(put2.body);
        check(v && (*v)["context"]["staffCheats"].flag() == true && (*v)["context"]["cheats"].flag() == false,
              "staffCheats: true in the context, cheats stays false");
        sync.on_response(id2, answer(200, "{\"revision\":7}"));
        check(sync.staff_named().empty(), "accepted: nothing left to name");
        sync.staff_applied(83);
        sync.character_called(1, 42);
        check(sync.staff_named().empty(), "box 1 (written with 80, 82, both accepted since): nothing to name");
        sync.staff_applied(84);
        sync.new_game(99);
        check(sync.staff_named().empty(), "a new character holds no op");
        std::filesystem::remove_all(card.folder());
    }
}

} // namespace

int main() {
    try {
        base64_round_trip();
        requests();
        card_layout();
        cache_state();
        extra_form_saves();
        new_character();
        save_room_and_conflict();
        retries_and_recovery();
        lost_answer_with_a_newer_save_waiting();
        newer_save_after_the_lost_answer();
        new_game_beside_the_online_character();
        the_title_decides_at_the_game_start();
        replaced_by_another_pc();
        saves_after_a_conflict_go_into_its_backup();
        refused_login_keeps_saving_into_the_cache();
        own_lost_write_at_the_next_entry();
        lost_create_goes_again();
        the_leave_sends_an_owed_save_at_once();
        replaced_while_a_save_is_owed();
        guest_records_keep_the_own_story();
        owner_records_keep_the_engine_story();
        own_story_follows_the_session();
        stage_c::edited_cache_file_is_never_played();
        stage_c::recovered_save_refused();
        stage_c::recovered_save_taken();
        stage_c::recovered_save_without_an_answer();
        stage_c::recovered_save_conflict_and_new_character();
        sha256_vectors();
        cloud_backup();
        unchanged_staff_save_after_a_lost_answer();
        periodic_saves();
        staff_ops_named();
        reward_recovery();
        own_lost_write_below_a_reward();
        held_record_is_named();
        own_lost_write_in_a_merged_save();
        extra_form_in_a_merged_save();
        unknown_op_above_a_merged_save();
    } catch (const std::exception& e) {
        std::cerr << "FAIL after " << checks << " checks: " << e.what() << '\n';
        return 1;
    }
    std::cout << "online character: " << checks << " checks passed\n";
    return 0;
}
