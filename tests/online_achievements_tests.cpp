// The online account's achievements (docs/SEAMLESS.md 11, src/game/
// online_achievements.hpp) against a fake request queue: the request bodies
// and the ranked context, events only (never stats or states), this machine's
// slot only, the owner's story challenges, the counter batches with their
// retries and refusals, the room check, the open reports kept for the next
// room, and the answer parsers of online/achievement_api.hpp.
#include "online_achievements_fakes.hpp"

#include "online_achievements.hpp"

#include "online/json.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::test;

void requests_and_parsers() {
    api::ReportContext c;
    c.room_code = "ROOM42";
    c.players = 2;
    c.room_players = 5;
    c.randomizer = true;
    c.difficulty = 2;
    c.protocol = 44;
    c.client_version = "1.2.3";
    api::Evidence e;
    e.igt_ms = 123456;
    e.level = 9;
    e.stage = "stagBS06";
    const auto r = api::unlock_request("story_daemon", c, e);
    check(r.method == "POST" && r.path == "/achievements/unlock" && r.content_type == "application/json" && r.authorized, "unlock request");
    const auto v = json::parse(r.body);
    check(v && (*v)["code"].str() == "story_daemon", "code");
    const auto& ctx = (*v)["context"];
    check(ctx["roomCode"].str() == "ROOM42" && ctx["players"].i64() == 2 && ctx["roomPlayers"].i64() == 5 && ctx["randomizer"].flag() == true &&
              ctx["cheats"].flag() == false && ctx["rebalanced"].flag() == false && ctx["saveStateLoaded"].flag() == false &&
              ctx["difficulty"].i64() == 2 && ctx["protocol"].i64() == 44 && ctx["clientVersion"].str() == "1.2.3",
          "the ranked context: " + r.body);
    check((*v)["evidence"]["igtMs"].i64() == 123456 && (*v)["evidence"]["level"].i64() == 9 && (*v)["evidence"]["stage"].str() == "stagBS06",
          "evidence");
    const auto bare = json::parse(api::unlock_request("online_join", c, {}).body);
    check(bare && (*bare)["evidence"].kind == json::Value::Kind::object && (*bare)["evidence"].members.empty(), "no evidence: {}");
    const auto stats = json::parse(api::stats_request({{"enemies_defeated", 3}, {"defeats", 0}, {"play_seconds", 60}}, c).body);
    check(stats && (*stats)["deltas"]["enemies_defeated"].i64() == 3 && (*stats)["deltas"]["play_seconds"].i64() == 60 &&
              !(*stats)["deltas"].find("defeats"),
          "stats: zero deltas left out");
    check(api::room_request("ROOM42").path == "/rooms/ROOM42" && api::room_request("ROOM42").method == "GET", "room request");

    const auto facts = api::parse_room_facts({200, R"({"room":{"code":"ROOM42","players":3},"you":{"owner":true}})", {}, false, {}});
    check(facts && facts->members == 3 && facts->owner, "room facts");
    const auto outsider = api::parse_room_facts({200, R"({"room":{"code":"ROOM42","players":3}})", {}, false, {}});
    check(outsider && !outsider->owner, "the public summary: not the owner");
    check(!api::parse_room_facts({404, R"({"code":"room_not_found"})", {}, false, {}}), "no room");
    check(!api::parse_room_facts({200, R"({"room":{"players":99}})", {}, false, {}}), "a member count out of range");
    const auto unlock = api::parse_unlock({200, R"({"code":"x","ruleset":"standard","newlyUnlocked":true})", {}, false, {}});
    check(unlock && unlock->newly_unlocked && unlock->ruleset == "standard", "unlock answer");
    check(api::problem_code({400, R"({"code":"requirement_not_met","title":"t"})", {}, false, {}}) == "requirement_not_met", "problem code");
    check(api::outcome_of({200, "", {}, false, {}}) == api::Outcome::done, "200 done");
    for (const int status : {0, 401, 408, 429, 500, 503}) check(api::outcome_of({status, "", {}, false, {}}) == api::Outcome::retry, "retry " + std::to_string(status));
    for (const int status : {400, 403, 404, 409, 426}) check(api::outcome_of({status, "", {}, false, {}}) == api::Outcome::refused, "refused " + std::to_string(status));
}

void events_only_for_this_slot() {
    Harness h;
    h.sync->pass(0);
    auto rooms = h.take("/rooms/ABC123");
    check(rooms.size() == 1 && rooms[0].request.method == "GET", "the room check at once");
    h.reply(rooms[0].id, 200, R"({"room":{"players":3},"you":{"owner":false}})");
    h.sync->pass(1);
    check(h.sync->room_members() == 3 && !h.sync->owner(), "room facts taken");

    auto step = room_step(1, false, 3);
    // The partner's kill and a level 10 state: nothing to report (stats batch later, states are the server's).
    step.players[1].level = 10;
    const PortEvent partner_kill[] = {{Kind::enemy_defeated, 0, 1, 0, "e_goburi"}};
    auto unlocks = h.sync->observe(step, partner_kill, AchievementGate::open, false, 100, 2);
    bool lv10 = false, join = false;
    for (const auto& u : unlocks) {
        lv10 |= std::string(u.def->id) == "lv_10";
        join |= std::string(u.def->id) == "online_join";
    }
    check(lv10 && join, "the online tracker unlocks both");
    auto posts = h.take("/achievements/unlock");
    check(posts.size() == 1 && body(posts[0])["code"].str() == "online_join", "only the event goes out (not lv_10)");
    const auto ctx = body(posts[0])["context"];
    check(ctx["roomCode"].str() == "ABC123" && ctx["players"].i64() == 2 && ctx["roomPlayers"].i64() == 3, "instance 2, room 3");
    check(h.sync->tracker().profile().stat("kills") == 0, "the partner's kill is not this machine's");
    h.reply(posts[0].id, 200, R"({"code":"online_join","ruleset":"standard","newlyUnlocked":true})");
    h.sync->pass(3);
    const auto notices = h.sync->take_notices();
    check(notices.size() == 1 && notices[0].text == "Online achievement: Connected" && notices[0].toast, "a notice for the new unlock");

    // A boss: was there (the guest gets the boss and the clear, not the owner's challenges).
    const PortEvent daemon[] = {{Kind::boss_defeated, -1, 0, 0, "devl3"}, {Kind::story_flag, -1, 406, 1, {}}};
    h.sync->observe(step, daemon, AchievementGate::open, false, 101, 4);
    posts = h.take("/achievements/unlock");
    std::set<std::string> codes;
    for (const auto& p : posts) codes.insert(*body(p)["code"].str());
    for (const char* id : {"boss_first", "story_daemon", "clear_normal", "nodmg_boss"}) check(codes.count(id), std::string("reported: ") + id);
    std::set<std::string> waiting;
    for (const auto& p : h.sync->pending()) waiting.insert(p.code);
    check(waiting.count("mp_couch") && waiting.count("online_raid"), "the rest waits for a free place");
    check(!codes.count("speed_fast") && !codes.count("deathless_clear"), "a guest: no story challenges");
    for (const auto& p : posts) {
        if (body(p)["code"].str() == "clear_normal")
            check(!body(p)["evidence"].find("igtMs"), "a guest's clear has no speedrun time");
        check(body(p)["evidence"]["stage"].str() == "stag0101", "the stage as evidence");
    }
    check(posts.size() == 4, "at most four in flight");
    // A closed gate: nothing.
    const PortEvent boss2[] = {{Kind::boss_defeated, -1, 0, 0, "blosso"}};
    h.sync->observe(step, boss2, AchievementGate::cheats, false, 102, 5);
    check(h.take("/achievements/unlock").empty(), "cheats: nothing reported");
}

void owner_and_evidence() {
    OnlineAchievementConfig config;
    config.owner_hint = true;
    Harness h(config);
    auto step = room_step(1, true);
    h.sync->observe(step, {}, AchievementGate::open, false, 1, 0); // tracked from the start (level 1)
    h.take("/achievements/unlock");
    for (int i = 0; i < 1000; ++i) h.sync->observe(step, {}, AchievementGate::open, false, 2, 0);
    const PortEvent clear[] = {{Kind::story_flag, -1, 406, 1, {}}};
    h.sync->observe(step, clear, AchievementGate::open, false, 3, 0);
    // Answer the first batch so the rest goes out.
    for (int round = 0; round < 3; ++round) {
        for (const auto& p : h.sent) h.reply(p.id, 200, R"({"newlyUnlocked":true,"ruleset":"standard"})");
        h.sent.clear();
        h.sync->pass(1 + round);
    }
    // (All went out by now: collect from the notices instead of the requests.)
    const auto notices = h.sync->take_notices();
    std::set<std::string> seen;
    for (const auto& notice : notices) seen.insert(notice.text);
    for (const char* title : {"Online achievement: Digital World Saved", "Online achievement: Speed Demon", "Online achievement: Never Fallen",
                              "Online achievement: Rookie Pride", "Online achievement: Swift Tamer"})
        check(seen.count(title), std::string("the owner: ") + title);

    // The evidence of the owner's clear and speed goal: the character's in-game time.
    Harness t(config);
    auto s = room_step(0, true);
    t.sync->observe(s, {}, AchievementGate::open, false, 1, 0);
    for (int i = 0; i < 599; ++i) t.sync->observe(s, {}, AchievementGate::open, false, 1, 0);
    auto ride = s;
    ride.live = false;
    const PortEvent skipped[] = {{Kind::ride_skipped, -1, 10507, 0, "stag0103"}};
    t.sync->observe(ride, skipped, AchievementGate::open, false, 1, 0);
    constexpr auto expected_ms = std::int64_t(601 + 10507) * 1001 / 60;
    t.sent.clear();
    const PortEvent vh[] = {{Kind::story_flag, -1, 406, 1, {}}};
    t.sync->observe(s, vh, AchievementGate::open, false, 2, 0);
    bool timed_clear = false, timed_speed = false;
    for (const auto& p : t.sent) {
        const auto b = body(p);
        if (b["code"].str() == "clear_normal") timed_clear = b["evidence"]["igtMs"].i64() == expected_ms;
        if (b["code"].str() == "speed_fast") timed_speed = b["evidence"]["igtMs"].i64() == expected_ms;
    }
    check(timed_clear, "the owner's clear includes the 601 live fields and the remaining time on the boat");
    // speed_fast may still wait (four in flight): the deque holds it with its time.
    bool queued_speed = false;
    for (const auto& p : t.sync->pending())
        if (p.code == "speed_fast") queued_speed = p.evidence.igt_ms == expected_ms;
    check(timed_speed || queued_speed, "the speed goal carries the in-game time");

    // Underdog: the own slot's level.
    Harness u;
    auto low = room_step(1, false);
    low.players[1].level = 11;
    low.players[0].level = 80;
    const PortEvent apocalymon[] = {{Kind::boss_defeated, -1, 0, 0, "apocaly"}};
    u.sync->observe(low, apocalymon, AchievementGate::open, false, 1, 0);
    bool level = false;
    auto look = [&](const std::string& code, const api::Evidence& e) {
        if (code == "lowlevel_apocalymon") level = e.level == 11;
    };
    for (const auto& p : u.sent) {
        const auto b = body(p);
        if (b["code"].str() == "lowlevel_apocalymon") level = b["evidence"]["level"].i64() == 11;
    }
    for (const auto& p : u.sync->pending()) look(p.code, p.evidence);
    check(level, "lowlevel_apocalymon with this machine's level 11");
}

void counters_batches() {
    OnlineAchievementConfig config;
    config.stats_interval = 60;
    Harness h(config);
    h.sync->pass(0);
    h.take("/rooms/ABC123");
    auto step = room_step(0, false);
    std::vector<PortEvent> kills(30, PortEvent{Kind::enemy_defeated, 0, 1, 0, "e_numemon"});
    kills[0].extra = 1;
    kills.push_back({Kind::bits_earned, 0, 432, 0, {}});
    kills.push_back({Kind::bits_earned, 1, 2000, 0, {}});
    kills.push_back({Kind::bits_stowed, 0, 300, 0, {}});
    kills.push_back({Kind::critical_hit, 0, 0, 0, {}});
    kills.push_back({Kind::enemy_defeated, 1, 1, 1, "e_goburi"}); // the partner's crown
    h.sync->observe(step, kills, AchievementGate::open, false, 1, 1);
    for (int i = 0; i < 3596; ++i) h.sync->observe(step, {}, AchievementGate::open, false, 1, 1); // 3597 live fields
    h.take("/achievements/unlock");
    h.sync->pass(30);
    check(h.take("/stats").empty(), "no batch before a minute");
    h.sync->pass(60);
    auto stats = h.take("/stats");
    check(stats.size() == 1, "a batch after a minute");
    auto d = body(stats[0])["deltas"];
    check(d["bits_earned"].i64() == 432, "only the local player earned Bits, no transfers");
    check(d["crowned_defeated"].i64() == 1, "a crown is counted only for its killer");
    check(d["enemies_defeated"].i64() == 30 && d["numemon_defeated"].i64() == 30 && d["critical_hits"].i64() == 1 &&
              d["play_seconds"].i64() == 3597 * 1001 / 60000 && !d.find("defeats") && !d.find("bosses_defeated"),
          "the deltas by the server's keys: " + stats[0].request.body);
    // No answer (a network error): the next batch carries them again, plus the new ones.
    h.reply(stats[0].id, 0, "");
    h.sync->pass(61);
    const PortEvent more[] = {{Kind::enemy_defeated, 0, 1, 0, "e_goburi"}};
    h.sync->observe(step, more, AchievementGate::open, false, 2, 62);
    h.sync->pass(121);
    stats = h.take("/stats");
    check(stats.size() == 1 && body(stats[0])["deltas"]["enemies_defeated"].i64() == 31, "a retry carries the lost deltas");
    h.reply(stats[0].id, 200, R"({"totals":{},"unlocked":[]})");
    h.sync->pass(122);
    check(h.sync->tracker().profile().stat("sent.enemies_defeated") == 31, "what the server has");
    h.sync->pass(182);
    check(h.take("/stats").empty(), "nothing new: no batch");
    // A refusal (implausible) is not sent again.
    h.sync->observe(step, more, AchievementGate::open, false, 3, 183);
    h.sync->pass(242);
    stats = h.take("/stats");
    check(stats.size() == 1 && body(stats[0])["deltas"]["enemies_defeated"].i64() == 1, "one more kill");
    h.reply(stats[0].id, 400, R"({"code":"stats_implausible"})");
    h.sync->pass(243);
    check(h.sync->tracker().profile().stat("sent.enemies_defeated") == 32, "a refused batch is dropped");
    const auto notices = h.sync->take_notices();
    check(!notices.empty() && notices.back().text.find("stats_implausible") != std::string::npos && !notices.back().toast,
          "the refusal goes to the log only");
}

// A boss does not wait for the minute: the server judges it (somebody else's
// game, a group of four) by where the player is when the counters arrive.
void boss_batches() {
    OnlineAchievementConfig config;
    config.stats_interval = 60;
    config.room_interval = 0;
    Harness h(config);
    h.sync->pass(0);
    auto step = room_step(0, false);
    const PortEvent kill[] = {{Kind::enemy_defeated, 0, 1, 0, "e_goburi"}};
    const auto boss = [&](const char* name, double now) {
        const PortEvent events[] = {{Kind::boss_defeated, -1, 0, 0, name}};
        h.sync->observe(step, events, AchievementGate::open, false, 1, now);
    };
    const auto batches = [&](double now) {
        h.sync->pass(now);
        return h.take("/stats");
    };
    const char* taken = R"({"totals":{},"unlocked":[]})";

    h.sync->observe(step, kill, AchievementGate::open, false, 1, 5);
    check(batches(19).empty(), "a kill waits for the minute");
    boss("blosso", 20);
    auto stats = batches(20);
    check(stats.size() == 1 && body(stats[0])["deltas"]["bosses_defeated"].i64() == 1 && body(stats[0])["deltas"]["enemies_defeated"].i64() == 1,
          "a boss goes out in the same pass, with what waited");
    h.reply(stats[0].id, 200, taken);
    // The player is elsewhere when the next batch is due: it carries no boss.
    h.sync->observe(step, kill, AchievementGate::open, false, 1, 30);
    check(batches(79).empty(), "the next minute begins with the boss's batch");
    stats = batches(80);
    check(stats.size() == 1 && !body(stats[0])["deltas"].find("bosses_defeated"), "the boss is told once");

    // A boss while a batch is open: right after its answer.
    boss("mammos", 81);
    check(batches(81).empty() && batches(85).empty(), "one batch at a time");
    h.reply(stats[0].id, 200, taken);
    stats = batches(86);
    check(stats.size() == 1 && body(stats[0])["deltas"]["bosses_defeated"].i64() == 1 && !body(stats[0])["deltas"].find("enemies_defeated"),
          "the second boss after the answer");

    // No answer: again after 10 s, then 20 s; once taken, the minute counts again.
    h.reply(stats[0].id, 0, "");
    check(batches(87).empty() && batches(96).empty(), "not at once");
    stats = batches(97);
    check(stats.size() == 1 && body(stats[0])["deltas"]["bosses_defeated"].i64() == 1, "a lost boss after 10 s");
    h.reply(stats[0].id, 503, "");
    check(batches(98).empty() && batches(117).empty(), "the second wait is longer");
    stats = batches(118);
    check(stats.size() == 1, "after 20 s");
    h.reply(stats[0].id, 200, taken);
    h.sync->observe(step, kill, AchievementGate::open, false, 1, 119);
    check(batches(177).empty(), "taken");
    stats = batches(178);
    check(stats.size() == 1, "a minute later");
    h.reply(stats[0].id, 0, "");
    check(batches(179).empty() && batches(237).empty() && batches(238).size() == 1, "without a boss an unanswered batch waits the minute");
    check(h.sync->tracker().profile().stat("sent.bosses_defeated") == 2, "both bosses arrived");

    // A boss that does not count sends nothing.
    Harness closed(config);
    closed.sync->pass(0);
    const PortEvent daemon[] = {{Kind::boss_defeated, -1, 0, 0, "devl3"}};
    closed.sync->observe(step, daemon, AchievementGate::cheats, false, 1, 1);
    closed.sync->pass(1);
    check(closed.take("/stats").empty(), "cheats: no batch");
}

// The server's answers to the counters: what only it counts gets a notice
// here, everything else has the local tracker's; what it added for earlier
// deeds is a number.
void server_unlocks() {
    const auto got = api::parse_server_unlocks({200, R"({"totals":{},"unlocked":["daily_1",7,"kills_100"],"caughtUp":12})", {}, false, {}});
    check(got.codes == std::vector<std::string>{"daily_1", "kills_100"} && got.caught_up == 12 && got.ruleset.empty(), "codes and the number");
    const auto older = api::parse_server_unlocks({200, R"({"totals":{},"unlocked":[]})", {}, false, {}});
    check(older.codes.empty() && older.caught_up == 0, "an older server names no number");
    check(api::parse_server_unlocks({200, R"({"caughtUp":-4})", {}, false, {}}).caught_up == 0 &&
              api::parse_server_unlocks({200, R"({"caughtUp":99999999})", {}, false, {}}).caught_up == 1000,
          "a number out of range is bounded");
    check(api::parse_server_unlocks({422, R"({"caughtUp":3})", {}, false, {}}).caught_up == 0, "a refusal unlocks nothing");

    OnlineAchievementConfig config;
    config.stats_interval = 60;
    config.room_interval = 0;
    Harness h(config);
    h.sync->pass(0);
    auto step = room_step(0, false);
    double now = 0;
    const PortEvent kill[] = {{Kind::enemy_defeated, 0, 1, 0, "e_goburi"}};
    const auto batch = [&](const std::string& answer) {
        h.sync->observe(step, kill, AchievementGate::open, false, 1, now + 1);
        h.take("/achievements/unlock");
        now += 61;
        h.sync->pass(now);
        const auto stats = h.take("/stats");
        check(stats.size() == 1, "a batch");
        h.reply(stats[0].id, 200, answer);
        h.sync->pass(now + 1);
        return h.sync->take_notices();
    };
    auto notices = batch(R"({"totals":{},"unlocked":["daily_1","kills_100","no_such_code"],"caughtUp":0})");
    check(notices.size() == 1 && notices[0].text == "Online achievement: Daily Routine" && notices[0].toast,
          "the daily quest is told, the kills are the local tracker's");
    check(h.sync->take_caught_up() == 0, "nothing from before");
    notices = batch(R"({"totals":{},"unlocked":[],"caughtUp":12})");
    check(notices.empty() && h.sync->take_caught_up() == 12 && h.sync->take_caught_up() == 0, "earlier deeds: a number, once");
    notices = batch(R"({"totals":{},"unlocked":["daily_30","weekly_10","friend_1","trade_1"],"caughtUp":3})");
    check(notices.size() == 1 && notices[0].text.rfind("4 online achievements unlocked.", 0) == 0 && notices[0].toast, "four at once: one notice");
    check(h.sync->take_caught_up() == 3, "beside the names");
    notices = batch(R"({"totals":{},"unlocked":["trade_1"],"caughtUp":0,"ruleset":"randomizer"})");
    check(notices.size() == 1 && notices[0].text == "Online achievement: Fair Trade (randomizer)", "a randomizer instance's own list");
    notices = batch(R"({"totals":{},"unlocked":["friend_1"],"caughtUp":0,"ruleset":"standard"})");
    check(notices.size() == 1 && notices[0].text == "Online achievement: First Contact", "the standard list needs no mark");
}

// A guest earned the trophy first. A later host finish has its own time,
// even when the flag and the boss arrive on separate steps.
void ranked_finish_after_guest(int difficulty, bool randomizer) {
    OnlineAchievementConfig config;
    config.max_in_flight = 32;
    config.character = 123;
    Harness h(config);
    const char* codes[] = {"clear_normal", "clear_hard", "clear_veryhard", "ultimate_daemon"};
    const auto code = codes[difficulty];
    auto step = room_step(1, false);
    step.stage = "stagbs06";
    step.difficulty = difficulty;
    const PortEvent daemon[] = {{Kind::boss_defeated, -1, difficulty, 0, "devl3"}};
    const PortEvent flag[] = {{Kind::story_flag, -1, 406 + difficulty, 1, {}}};
    auto clear = [&] {
        std::vector<FakeQueue::Sent> found;
        for (auto& post : h.take("/achievements/unlock")) {
            if (body(post)["code"].str() == code) found.push_back(std::move(post));
            else h.reply(post.id, 200, "{}");
        }
        return found;
    };
    h.sync->observe(step, daemon, AchievementGate::open, randomizer, 1, 0);
    const auto guest = clear();
    check(guest.size() == 1 && !body(guest.front())["evidence"]["igtMs"].i64(), "guest gets credit without a time");
    h.reply(guest.front().id, 200, "{}");
    h.sync->pass(0);
    ++step.stage_serial;
    step.hosting = step.story_owner = true;
    h.sync->observe(step, daemon, AchievementGate::open, randomizer, 2, 1);
    h.sync->observe(step, daemon, AchievementGate::open, randomizer, 3, 1);
    if (difficulty < 3) h.sync->observe(step, flag, AchievementGate::open, randomizer, 3, 1);
    const auto host = clear();
    check(host.size() == 1, "one timed submission on the host's own finish");
    const auto measured = body(host.front())["evidence"]["igtMs"].i64();
    check(measured == 2 * 1001 / 60, "the first finish tick supplies the time");
    h.reply(host.front().id, 400, R"({"code":"requirement_not_met"})");
    h.sync->pass(2);
    step.stage = "stagml12";
    ++step.stage_serial;
    step.difficulty = 0;
    h.sync->observe(step, {}, AchievementGate::open, false, 4, 3);
    check(clear().empty(), "do not retry on every frame");
    h.sync->pass(15);
    const auto retry = clear();
    check(retry.size() == 1, "the story can be confirmed after the first post");
    const auto message = body(retry.front());
    check(message["evidence"]["igtMs"].i64() == measured && message["context"]["difficulty"].i64() == difficulty &&
          message["context"]["randomizer"].flag() == randomizer, "retry keeps the original measured time, difficulty and rules");
    h.reply(retry.front().id, 200, "{}");
    h.sync->pass(16);
    h.sync->pass(400);
    check(clear().empty(), "confirmed time is never sent again");
}

void ultimate_retry(bool randomizer) {
    OnlineAchievementConfig config;
    config.max_in_flight = 32;
    Harness h(config);
    h.sync->pass(0);
    auto step = room_step(0, true);
    step.stage = "stagbs06";
    step.difficulty = 3;
    const PortEvent daemon[] = {{Kind::boss_defeated, -1, 3, 0, "devl3"}};
    Harness again(config);
    auto visit = step;
    for (int n = 0; n < 3; ++n) {
        ++visit.stage_serial;
        visit.story_owner = n != 0;
        again.sync->observe(visit, daemon, AchievementGate::open, randomizer, 1, 1);
        again.sync->observe(visit, daemon, AchievementGate::open, randomizer, 1, 1);
        int count = 0;
        for (const auto& p : again.take("/achievements/unlock")) {
            const auto payload = body(p);
            check(payload["code"].str() != "clear_veryhard", "a fourth clear is not a third clear");
            if (payload["code"].str() != "ultimate_daemon") continue;
            check(payload["context"]["randomizer"].flag() == randomizer, "the story's own leaderboard");
            check((payload["evidence"]["igtMs"].i64().value_or(0) > 0) == visit.story_owner, "only the owner's Ultimate time");
            ++count;
        }
        check(count == 1, "one Ultimate entry per visit, including after a guest clear");
    }
    h.sync->observe(step, daemon, AchievementGate::open, randomizer, 1, 1);
    h.sync->pass(1);
    const auto reports = [&] {
        int daemon_reports = 0;
        for (const auto& post : h.take("/achievements/unlock")) {
            const auto payload = body(post);
            if (payload["code"].str() == "ultimate_daemon") {
                check(payload["context"]["difficulty"].i64() == 3 && payload["evidence"]["stage"].str() == "stagbs06" &&
                          payload["context"]["randomizer"].flag() == randomizer, "the victory keeps its difficulty, stage and rules");
                ++daemon_reports;
            }
            h.reply(post.id, 503, "");
        }
        check(daemon_reports == 1, "one Ultimate victory report");
        const auto batch = h.take("/stats");
        check(batch.size() == 1 && body(batch[0])["deltas"]["ultimate_bosses"].i64() == 1 &&
                  body(batch[0])["context"]["difficulty"].i64() == 3 && body(batch[0])["context"]["randomizer"].flag() == randomizer,
              "Ultimate boss batch retains its difficulty and rules");
        h.reply(batch[0].id, 503, "");
    };
    reports();
    h.sync->pass(2);
    step.difficulty = 2;
    ++step.stage_serial;
    step.stage = "stagml11";
    h.sync->observe(step, {}, AchievementGate::open, !randomizer, 3, 3);
    check(h.sync->report_context().difficulty == 2, "subsequent play on Very Hard");
    h.sync->pass(12);
    reports();
}

void ranked_restart(bool randomizer) {
    const auto folder = std::filesystem::temp_directory_path() / ("dw4_igt_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    check(std::filesystem::create_directory(folder), "separate test profile");
    OnlineAchievementConfig config;
    config.profile_file = folder / "account" / "achievements.dat";
    config.character = 321;
    config.max_in_flight = 32;
    std::int64_t measured = 0;
    {
        Harness h(config);
        auto step = room_step(0, true);
        step.stage = "stagbs06";
        step.difficulty = 2;
        const PortEvent daemon[] = {{Kind::boss_defeated, -1, 2, 0, "devl3"}};
        h.sync->observe(step, daemon, AchievementGate::open, randomizer, 1, 0);
        for (auto& post : h.take("/achievements/unlock"))
            if (body(post)["code"].str() == "clear_veryhard")
                measured = body(post)["evidence"]["igtMs"].i64().value_or(0);
        check(measured > 0, "timed clear pending before shutdown");
        // No flush or pass. The game closes before the response.
    }
    for (int attempt = 0; attempt <= 6; ++attempt) {
        Harness h(config);
        check(std::any_of(h.sync->pending().begin(), h.sync->pending().end(), [attempt](const auto& p) {
            return p.code == "clear_veryhard" && p.story_retries == attempt;
        }), "restart keeps story retry count");
        h.sync->pass(0);
        bool seen = false;
        for (auto& post : h.take("/achievements/unlock")) {
            const auto payload = body(post);
            if (payload["code"].str() != "clear_veryhard") {
                h.reply(post.id, 200, "{}");
                continue;
            }
            check(!seen && payload["character"].i64() == 321 && payload["context"]["difficulty"].i64() == 2 &&
                  payload["context"]["randomizer"].flag() == randomizer && payload["evidence"]["igtMs"].i64() == measured,
                  "restart preserves a single matching time");
            seen = true;
            if (attempt == 0) h.reply(post.id, 403, R"({"code":"world_required"})");
            else h.reply(post.id, 400, R"({"code":"requirement_not_met"})");
        }
        check(seen, "pending time loaded");
        h.sync->pass(1);
    }
    Harness last(config);
    check(std::none_of(last.sync->pending().begin(), last.sync->pending().end(), [](const auto& p) {
        return p.code == "clear_veryhard";
    }), "restarts cannot reset the retry limit");
    std::error_code error;
    std::filesystem::remove_all(folder, error);
}

void retries_and_pending() {
    const auto folder = std::filesystem::temp_directory_path() / ("dw4_online_ach_" + std::to_string(std::rand()));
    OnlineAchievementConfig config;
    config.profile_file = folder / "account" / "achievements.dat";
    {
        Harness h(config);
        auto step = room_step(0, false);
        h.sync->observe(step, {}, AchievementGate::open, false, 1, 0); // online_join
        auto posts = h.take("/achievements/unlock");
        check(posts.size() == 1, "sent");
        h.reply(posts[0].id, 503, "");
        h.sync->pass(1);
        check(h.sync->pending().size() == 1 && h.sync->pending().front().attempts == 1, "a 503 waits for a retry");
        h.sync->pass(5);
        check(h.take("/achievements/unlock").empty(), "not before its time");
        h.sync->pass(11);
        posts = h.take("/achievements/unlock");
        check(posts.size() == 1, "tried again after 10 s");
        // Leaving with no answer: kept for the next room.
        h.sync->flush(12, 0.05);
        check(std::filesystem::exists(config.profile_file), "the profile is saved");
        auto pending = config.profile_file;
        pending += ".pending";
        check(std::filesystem::exists(pending), "the open report is kept");
    }
    {
        OnlineAchievementConfig next = config;
        next.room_code = "NEXT01";
        Harness h(next);
        check(h.sync->pending().size() == 1 && h.sync->pending().front().code == "online_join", "loaded in the next room");
        check(h.sync->tracker().unlocked("online_join"), "the tracker remembers the unlock");
        h.sync->pass(0);
        auto posts = h.take("/achievements/unlock");
        check(posts.size() == 1 && body(posts[0])["context"]["roomCode"].str() == "NEXT01", "sent with the new room");
        h.reply(posts[0].id, 400, R"({"code":"requirement_not_met"})");
        h.sync->flush(1, 1.0);
        auto pending = next.profile_file;
        pending += ".pending";
        check(!std::filesystem::exists(pending) && h.sync->pending().empty(), "a refusal is dropped, nothing left");
        const auto notices = h.sync->take_notices();
        check(!notices.empty() && notices.back().text.find("requirement_not_met") != std::string::npos && !notices.back().toast,
              "the refusal goes to the log only");
    }
    std::error_code error;
    std::filesystem::remove_all(folder, error);
}

} // namespace

// Round I1a (19.8.9): the world has no room to ask (GET /rooms answers
// 410): no room check at all, the session's facts instead.
void world_facts() {
    OnlineAchievementConfig config;
    config.room_code = "world";
    config.room_interval = 0;
    Harness h(config);
    h.sync->pass(0);
    h.sync->pass(100);
    check(h.take("/rooms/world").empty(), "the world: no room check");
    check(!h.sync->owner() && h.sync->room_members() == 1, "before the session's facts: the hint");
    h.sync->set_world_facts(true, 3);
    check(h.sync->owner() && h.sync->room_members() == 3 && h.sync->report_context().room_players == 3, "the host of three");
    h.sync->set_world_facts(false, 0);
    check(!h.sync->owner() && h.sync->room_members() == 1, "a guest; at least one player");
}

// The Digimon Lexicon's part of a counter batch: it never travels alone, and
// only an answer that names the field makes it count as sent.
void lexicon_kinds_batches() {
    OnlineAchievementConfig config;
    config.stats_interval = 60;
    config.room_interval = 0;
    Harness h(config);
    h.sync->pass(0);
    const auto step = room_step(0, false);
    double now = 0;
    const std::vector<LexiconChange> met{{"lex.first.01", 1000}, {"lex.at.01.n", 2}, {"lex.kills.01", 1}, {"lex.fell.01", 1}};
    check(h.sync->count_lexicon(met, 1000) == std::vector<int>{1}, "the account meets it");
    now = 61;
    h.sync->pass(now);
    check(h.take("/stats").empty(), "no batch for the kinds alone");
    const PortEvent kill[] = {{Kind::enemy_defeated, 0, 1, 0, "e_goburi"}};
    const auto batch = [&](int status, const std::string& answer) {
        h.sync->observe(step, kill, AchievementGate::open, false, 1, now + 1);
        h.take("/achievements/unlock");
        now += 61;
        h.sync->pass(now);
        const auto stats = h.take("/stats");
        check(stats.size() == 1, "a batch");
        const auto v = body(stats[0]);
        check(v["deltas"]["enemies_defeated"].i64() == 1 && !v["deltas"].find("lex.kills.01"), "the counters as before");
        h.reply(stats[0].id, status, answer);
        h.sync->pass(now + 1);
        return v["kinds"];
    };
    const auto whole = [&](const json::Value& kinds, int kills) {
        const auto& kind = kinds["01"];
        return kinds.members.size() == 1 && kind.members.size() == 4 && kind["kills"].i64() == kills && kind["fell"].i64() == 1 &&
               kind["n"].i64() == 2 && kind["first"].i64() == 1000;
    };
    check(whole(batch(200, R"({"totals":{},"unlocked":[]})"), 1), "what was counted");
    check(whole(batch(422, R"({"code":"stat_out_of_range"})"), 1), "a server that does not know the field confirms nothing");
    check(whole(batch(0, ""), 1), "nor does a refusal");
    h.sync->count_lexicon(std::vector<LexiconChange>{{"lex.kills.01", 2}}, 1100);
    h.sync->observe(step, kill, AchievementGate::open, false, 1, now + 1); // (an unanswered batch's counter goes out with the next one)
    h.take("/achievements/unlock");
    now += 61;
    h.sync->pass(now);
    const auto late = h.take("/stats");
    check(late.size() == 1 && whole(body(late[0])["kinds"], 3), "all of it with the next one");
    h.reply(late[0].id, 200, R"({"totals":{},"unlocked":[],"kinds":1})");
    h.sync->pass(now + 1);
    check(batch(200, R"({"totals":{},"unlocked":[]})").is_null(), "confirmed: nothing more to say");
    h.sync->count_lexicon(std::vector<LexiconChange>{{"lex.kills.01", 1}}, 1200);
    const auto more = batch(200, R"({"totals":{},"unlocked":[],"kinds":1})");
    check(more["01"].members.size() == 1 && more["01"]["kills"].i64() == 1, "only what grew");
}

int main() {
    try {
        requests_and_parsers();
        world_facts();
        events_only_for_this_slot();
        owner_and_evidence();
        counters_batches();
        boss_batches();
        server_unlocks();
        lexicon_kinds_batches();
        for (int difficulty = 0; difficulty <= 3; ++difficulty)
            for (const bool randomizer : {false, true}) ranked_finish_after_guest(difficulty, randomizer);
        ultimate_retry(false);
        ultimate_retry(true);
        for (const bool randomizer : {false, true}) ranked_restart(randomizer);
        retries_and_pending();
        std::cout << checks << " online achievement checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Online achievement test failure: " << error.what() << '\n';
        return 1;
    }
}
