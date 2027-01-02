// The online client's REST side without a server: the JSON reader, the room
// settings (JSON, the settings hash text, the engine cheats), the request
// bodies and answer parsers of the API calls, the hard-coded endpoint and the
// development override (loopback only), the DPAPI token file, the SPKI pin of
// a certificate made here (no certificate is stored in the repository).
#include "online/api.hpp"
#include "online/http.hpp"
#include "online/json.hpp"
#include "online/room_settings.hpp"
#include "online/server_config.hpp"
#include "online/token_store.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wincrypt.h>
#endif

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::game::online;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void json_reader() {
    const auto v = json::parse(R"({"a":1,"b":[true,false,null],"c":{"d":"x\"y\\z\u00e9\ud83d\ude00"},"e":-12.5e1,"big":18446744073709551615})");
    check(v.has_value(), "parses");
    check((*v)["a"].i64() == 1 && (*v)["b"].items.size() == 3 && (*v)["b"].items[0].flag() == true, "numbers, arrays, booleans");
    check((*v)["c"]["d"].str() == std::string("x\"y\\z\xC3\xA9\xF0\x9F\x98\x80"), "escapes and surrogate pairs to UTF-8");
    check((*v)["e"].number == -125.0 && !(*v)["e"].i64(), "a fraction is no integer");
    check((*v)["big"].u64() == 18446744073709551615ull, "u64 range");
    check((*v)["missing"].is_null() && (*v)["a"]["deeper"].is_null(), "missing keys are null");
    for (const char* bad : {"", "{", "{\"a\":}", "[1,]", "{\"a\":1}x", "\"\x01\"", "tru", "{\"a\" 1}", "\"\\q\""})
        check(!json::parse(bad), std::string("malformed: ") + bad);
    std::string deep(40, '[');
    deep += std::string(40, ']');
    check(!json::parse(deep), "depth above 32");
    check(json::quote("a\"b\\c\n\x01") == "\"a\\\"b\\\\c\\n\\u0001\"", "quote");
    check(json::parse(json::quote("r\xC3\xA9sum\xC3\xA9"))->str() == "r\xC3\xA9sum\xC3\xA9", "UTF-8 passes through");
}

void settings() {
    RoomSettings s;
    s.difficulty = 1;
    s.camera_mode = 1;
    s.light_mode = 0;
    s.rand_seed = 4242;
    s.rand_enemies = 1;
    s.rand_zones = 2;
    s.rand_drops = true;
    const auto text = settings_json(s);
    const auto back = settings_from_json(*json::parse(text));
    check(back && *back == s, "settings JSON round trip");
    // Fast loading (0.3.0): always on online, no setting; an old server's or preference's false changes nothing.
    check(text.find("\"fastLoading\":true") != std::string::npos, "the settings say fast loading");
    check(settings_from_json(*json::parse(R"({"fastLoading":false})")) == RoomSettings{} &&
              settings_from_json(*json::parse(R"({"fastLoading":true})")) == RoomSettings{},
          "fast loading is not read");
    check(to_wire(s).fast == 1 && to_wire(RoomSettings{}).fast == 1, "every settings block says fast loading");
    {
        auto block = to_wire(s);
        block.fast = 0;
        check(from_wire(block) == online_settings(s), "a block that says otherwise is the same settings");
    }
    // (The hash's golden text and values, one on both sides: data/online/wire.json's "settingsHash", online_wire.)
    RoomSettings off = s;
    off.rand_enemies = off.rand_zones = 0;
    off.rand_drops = false; // a seed without modes is no randomizer
    check(settings_hash_text(off, 44, 123).find(";rand=0,0,0,0;") != std::string::npos, "an inactive randomizer hashes as off");
    check(settings_hash(s, 44, 123) != settings_hash(off, 44, 123) && settings_hash(s, 44, 123) == settings_hash(s, 44, 123), "hash");
    check(settings_hash(s, 44, 123) != settings_hash(s, 45, 123) && settings_hash(s, 44, 123) != settings_hash(s, 44, 124),
          "protocol and data hash count");
    check(settings_from_json(*json::parse("null")) == RoomSettings{}, "no settings: defaults");
    RoomSettings ultimate;
    ultimate.difficulty = 3;
    check(settings_from_json(*json::parse(settings_json(ultimate))) == ultimate && from_wire(to_wire(ultimate)) == ultimate,
          "Ultimate survives both settings formats");
    check(settings_hash(ultimate, 65, 123) != settings_hash(RoomSettings{2}, 65, 123), "Ultimate is a distinct world");
    auto legacy = s;
    legacy.difficulty = 3;
    check(settings_from_json(*json::parse(settings_json(legacy))) == legacy && !online_settings(legacy).randomizer() &&
              online_settings(legacy).difficulty == 3,
          "legacy Ultimate preferences parse without selecting an online character's rules");
    auto mixed = ultimate;
    mixed.run = {4242, 2, 25};
    check(from_wire(to_wire(mixed)) == mixed && settings_hash(mixed, 65, 123) != settings_hash(ultimate, 65, 123),
          "Ultimate Randomizer and standard worlds carry distinct rules");
    for (const char* bad : {R"({"difficulty":4})",
                            R"({"cameraMode":2})", R"({"randomizer":{"enabled":true,"seed":-1}})",
                            R"({"randomizer":{"enabled":true,"seed":1,"zones":5}})", "[1]"})
        check(!settings_from_json(*json::parse(bad)), std::string("out of range: ") + bad);
    dw4::engine::Cheats cheats;
    cheats.god = cheats.one_hit = cheats.infinite_mp = true;
    cheats.exp_rate = 200;
    cheats.damage_taken = 50;
    cheats.fast_loading = true;
    apply_room_cheats(s, cheats);
    check(!cheats.god && !cheats.one_hit && !cheats.infinite_mp && cheats.exp_rate == 100 && cheats.damage_taken == 100, "no cheats online");
    check(!cheats.randomizer.active(), "no online randomizer from a legacy preference");
    check(cheats.fast_loading, "the room's settings leave the engine's fast loading alone (engine::online_cheats)");
    cheats.fast_loading = false;
    auto full = online_settings(s);
    full.run = {4242, 2, 281};
    check(from_wire(to_wire(full)).run == full.run.world() && !to_wire(full).run.starts(), "the start weapon stays personal");
    check(settings_json(full) == settings_json(online_settings(s)), "the character seed never enters preferences");
    apply_room_cheats(full, cheats);
    check(cheats.randomizer == full.run.world() && cheats.randomizer.places(), "a Full room uses the host's loot, enemies and entrances");
    // The own preferences bring no randomizer since 0.4.0, whatever the account still has; the modes stay.
    const auto own = online_settings(s);
    check(!own.randomizer() && own.rand_seed == 0 && own.rand_enemies == 0 && own.rand_zones == 0 && !own.rand_drops && own.camera_mode == s.camera_mode &&
              own.light_mode == s.light_mode && own.difficulty == s.difficulty,
          "no randomizer from the own preferences");
    dw4::engine::Cheats hosts;
    apply_room_cheats(own, hosts);
    check(hosts.randomizer == dw4::engine::randomizer::Run{}, "a host's engine plays the original's");
    // A seed with nothing but the item drops: the original game.
    RoomSettings loot = off;
    loot.rand_drops = true;
    cheats.randomizer = dw4::engine::randomizer::legacy_run(77, true, 0, 0); // (left over from an offline game)
    apply_room_cheats(loot, cheats);
    check(loot.randomizer() && cheats.randomizer.seed == 0 && !cheats.randomizer.drops(), "item drops alone are no randomizer online");
    apply_room_cheats(RoomSettings{}, cheats);
    check(cheats.original(), "default room settings: the original game");
}

void api_calls() {
    const auto login = api::login_request("kim", "p\"w", "0.53.0", 60);
    check(login.method == "POST" && login.path == "/auth/login" && !login.authorized, "login request");
    const auto body = json::parse(login.body);
    check(body && (*body)["username"].str() == "kim" && (*body)["password"].str() == "p\"w" && (*body)["protocol"].i64() == 60, "login body");
    // Round I1a (19.19 and the round's contract): Play, the reconnect's ticket, leave, the counts, the prefs.
    const auto enter = api::world_enter_request(1, 59, 18446744073709551615ull, "0.53.0");
    const auto ebody = json::parse(enter.body);
    check(enter.method == "POST" && enter.path == "/world/enter" && enter.authorized && ebody && (*ebody)["box"].i64() == 1 &&
              (*ebody)["protocol"].i64() == 59 && (*ebody)["dataHash"].u64() == 18446744073709551615ull && (*ebody)["clientVersion"].str() == "0.53.0",
          "world enter request");
    const auto ticket = api::world_ticket_request(59, 7, "0.53.0");
    check(ticket.path == "/world/ticket" && json::parse(ticket.body).value()["box"].is_null(), "world ticket request");
    check(api::world_leave_request().path == "/world/leave" && api::world_counts_request().path == "/world" && !api::world_counts_request().authorized,
          "world paths");
    api::OnlinePrefs prefs;
    prefs.default_visibility = "friends";
    prefs.settings.camera_mode = 1;
    prefs.settings.rand_seed = 4242;
    prefs.settings.rand_enemies = 2;
    const auto put = api::put_online_prefs_request(prefs);
    const auto pbody = json::parse(put.body);
    check(put.method == "PUT" && put.path == "/me/online-prefs" && pbody && (*pbody)["defaultVisibility"].str() == "friends" &&
              (*pbody)["cameraMode"].i64() == 1 && (*pbody)["fastLoading"].flag() == true && (*pbody)["randomizer"]["seed"].u64() == 4242 &&
              (*pbody)["randomizer"]["enemies"].i64() == 2 && (*pbody)["difficulty"].is_null(),
          "prefs body (no difficulty: the box's)");
    check(api::online_prefs_request().path == "/me/online-prefs" && api::online_prefs_request().method == "GET", "prefs request");

    HttpResponse r;
    r.status = 200;
    r.body = R"({"service":"DW4Online","client":{"minimumProtocol":44,"currentProtocol":44},"maintenance":false,"relay":{"host":"x","port":52041}})";
    const auto status = api::parse_status(r);
    check(status && status->current_protocol == 44 && status->relay_port == 52041, "status");
    r.body = R"({"token":"abc.def","expiresAt":"2026-12-01T00:00:00Z","account":{"username":"kim","id":3}})";
    const auto l = api::parse_login(r);
    check(l && l->token == "abc.def" && l->account == "kim", "login answer");
    // POST /world/enter's answer (web's superset: relayTicket and ticket, role, relayRole, box, prefs, settings).
    r.body = R"({"relayTicket":"T1","ticket":"T1","relay":{"host":"127.0.0.1","port":57401,"protocol":"DW4R2"},"protocol":49,"role":"moderator",)"
             R"("relayRole":"staff","box":1,"heldSeat":null,"seat":null,"prefs":{"defaultVisibility":"private","invites":"anyone",)"
             R"("whereabouts":"friends","friendToasts":true},"settings":{"cameraMode":1,"lightMode":0,"fastLoading":true,)"
             R"("randomizer":{"enabled":true,"seed":4242,"drops":true,"enemies":1,"zones":1}}})";
    const auto entry = api::parse_world_entry(r);
    check(entry && entry->ticket == "T1" && entry->relay_port == 57401 && entry->relay_host == "127.0.0.1" && entry->protocol == 49 &&
              entry->role == "moderator" && entry->relay_role == "staff" && entry->box == 1 && entry->prefs.default_visibility == "private" &&
              entry->prefs.settings.camera_mode == 1 && entry->prefs.settings.light_mode == 0 &&
              entry->prefs.settings.rand_seed == 4242 && entry->prefs.settings.rand_drops && entry->prefs.settings.rand_zones == 1 &&
              entry->prefs.settings.difficulty == 0,
          "world entry answer");
    r.body = R"({"ticket":"T2"})";
    check(api::parse_world_entry(r)->ticket == "T2" && api::parse_world_entry(r)->prefs.settings.light_mode == 1, "a bare ticket: the defaults");
    r.body = R"({"relay":{"port":52041}})";
    check(!api::parse_world_entry(r), "no ticket: no entry");
    r.body = R"({"players":41,"playersOnline":41,"instances":12,"areas":{"death_valley":3}})";
    check(api::parse_world_counts(r)->players == 41 && api::parse_world_counts(r)->instances == 12, "world counts");
    {
        const auto request = api::quests_request();
        check(request.path == "/quests" && request.method == "GET" && request.authorized, "quests require the account token");
        r.body = R"({"dailyReset":"2026-12-22T00:00:00Z","weeklyReset":"2026-12-28T00:00:00Z","quests":[)";
        for (int i = 0; i < 6; ++i) {
            if (i) r.body += ",";
            r.body += R"({"title":"Defeat enemies","progress":10,"goal":10,"bits":1000,"xData":5,"paid":true,"weekly":)";
            r.body += i < 3 ? "false}" : "true}";
        }
        r.body += "]}";
        const auto board = api::parse_quests(r);
        check(board && board->quests.size() == 6 && board->daily_reset == "2026-12-22 00:00 UTC" &&
                  board->quests[5].weekly && board->quests[0].reward_text() == "1000 Bits + 5 X-Data   Delivered",
              "daily and weekly quests, UTC and delivered amounts");
        r.body.replace(r.body.find("10"), 2, "11");
        check(!api::parse_quests(r), "quest progress may not exceed its goal");
        r.body = "{}";
        check(!api::parse_quests(r), "a partial quest board is never displayed");
    }
    // The lobby's welcome after Play (19.5.1): GET /friends (web's I1a answer with the friends' presence).
    r.body = R"({"friends":[{"username":"kim","since":"2026-11-01T10:00:00Z","presence":{"online":true,"status":"In the lobby","area":null,)"
             R"("stage":"stagml11","lastSeenAt":null}},{"username":"lee","since":"2026-11-02T10:00:00Z","presence":null},)"
             R"({"username":"rin","since":"2026-11-03T10:00:00Z","presence":{"online":false,"status":"Offline","lastSeenAt":"2026-11-05T10:00:00Z"}},)"
             R"({"username":"ann","since":"2026-11-03T10:00:00Z","presence":{"online":true,"status":"Playing"}}],"requestsIn":[],"requestsOut":[]})";
    check(api::parse_friends_online(r) == 2, "friends online: two of four (one shows nothing, one offline)");
    check(api::friends_request().path == "/friends" && api::friends_request().method == "GET", "GET /friends");
    const auto list = api::parse_friends(r);
    check(list && list->players.size() == 4 && list->online == 2 && list->players[1].name == "ann" &&
              list->players[1].status == "Playing" && !list->players[2].online && list->players[2].status == "Status unavailable",
          "online first, hidden presence stays unknown");
    HttpResponse overview = r;
    overview.body = R"({"friends":[{"username":"Kim","presence":{"online":true,"status":"Playing in Death Valley","stage":"Goblin Pass"}},)"
                    R"({"username":"Lee","presence":{"online":false,"stage":"stale"}}],"requestsIn":[{"username":"Ann"}],"requestsOut":[{"username":"Ray"}]})";
    const auto full = api::parse_friends(overview);
    check(full && full->players[0].status == "Playing in Death Valley - Goblin Pass" && full->players[1].status == "Offline" &&
              full->incoming.size() == 1 && full->incoming[0] == "Ann" && full->outgoing.size() == 1 && full->outgoing[0] == "Ray",
          "locations are for online friends only, incoming and outgoing requests are separate");
    overview.body = R"({"friends":[],"requestsIn":[{"username":"../player"}]})";
    check(!api::parse_friends(overview), "invalid account names cannot create a row");
    const auto mail = api::mail_request();
    check(mail.path == "/friends/mail" && mail.method == "GET" && mail.authorized, "mail requires account login");
    overview.body = R"({"notes":[{"sender":"Kim","text":"Hi!","read":false,"attachment":true}]})";
    auto notes = api::parse_mail(overview);
    check(notes && notes->size() == 1 && notes->front() == "New - Kim (trade offer): Hi!", "private mail preview");
    overview.body = R"({"notes":[{"sender":"Kim","text":"[Notice]","read":true,"attachment":false}]})";
    check(!api::parse_mail(overview), "mail rejects unreadable or reserved text");
    overview.body = R"({"notes":[{"sender":"Kim","text":"Hi!","read":true}]})";
    check(!api::parse_mail(overview), "mail needs a definite attachment status");
    const auto editor = api::look_request();
    check(editor.path == "/me/look" && editor.method == "GET" && editor.authorized, "look editor requires login");
    overview.body = R"({"staff":false,"picks":[5,2,5,1,6,6,16]})";
    auto choices = api::parse_look(overview);
    check(choices && choices->picks[0] == 5 && choices->picks[4] == 6, "booster picks after staff choices");
    const auto save_look = api::put_look_request(*choices);
    check(save_look && save_look->method == "PUT" && save_look->authorized && save_look->path == "/me/look" &&
          save_look->body == "[5,2,5,1,6,6,16]", "saves just cosmetic ids, never an access claim");
    for (std::size_t i = 0; i < look::groups.size(); ++i) {
        auto restricted = *choices;
        restricted.picks[i] = look::groups[i].staff_pair;
        check(!api::put_look_request(restricted), "staff-only pick denied");
        restricted.staff = true;
        check(api::put_look_request(restricted).has_value(), "staff-only pick accepted for staff");
    }
    overview.body = R"({"staff":false,"picks":[3,2,5,1,6,6,16]})";
    check(!api::parse_look(overview), "reject mismatched privilege");
    overview.body = R"({"staff":true,"picks":[5,2,5,1,6,6,19]})";
    check(!api::parse_look(overview), "unknown portrait rejected");
    using Act = api::FriendAction;
    check(!api::friend_action_request(Act::accept, "../player") && !api::friend_action_request(Act::remove, "a/b"),
          "account names must be safe single path components");
    const auto add = api::friend_action_request(Act::send, "Ann_2");
    check(add && add->method == "POST" && add->authorized && add->path == "/friends/requests" && add->content_type == "application/json" &&
              add->body == R"({"username":"Ann_2"})", "send request");
    for (const auto& action : {Act::accept, Act::decline, Act::cancel, Act::remove}) {
        const auto call = api::friend_action_request(action, "Ann_2");
        const auto path = action == Act::accept ? "/friends/requests/Ann_2/accept" : action == Act::decline ? "/friends/requests/Ann_2/decline"
                         : action == Act::cancel ? "/friends/requests/Ann_2" : "/friends/Ann_2";
        check(call && call->authorized && call->body.empty() && call->path == path &&
                  call->method == (action == Act::accept || action == Act::decline ? "POST" : "DELETE"),
              "friend action matches the website's API");
    }
    overview.body = R"({"result":"friends"})";
    check(api::friend_action_message(Act::send, overview) == "You are now friends.", "crossing requests");
    r.body = R"({"error":"x"})";
    check(!api::parse_friends_online(r), "no friend list: unknown");
    check(api::welcome_text("Kim", 14, 2) == "Welcome back, Kim. 14 players online, 2 friends.", "the welcome with friends (19.5.1)");
    check(api::welcome_text("Kim", 1, 1) == "Welcome back, Kim. 1 player online, 1 friend.", "one player, one friend");
    check(api::welcome_text("Kim", 14, 0) == "Welcome back, Kim. 14 players online." &&
              api::welcome_text("Kim", 14, std::nullopt) == "Welcome back, Kim. 14 players online.",
          "no friends online: the players only");
    check(api::welcome_text("Kim", std::nullopt, std::nullopt) == "Welcome back, Kim.", "no counts: the name only");
    r.body = R"({"defaultVisibility":"friends","cameraMode":0,"lightMode":1,"fastLoading":false,"randomizer":{"enabled":false,"seed":0},"lastBox":1})";
    check(api::parse_online_prefs(r)->default_visibility == "friends" && api::parse_online_prefs(r)->settings.rand_seed == 0, "prefs answer");
    r.body = R"({"ticket":"T3"})";
    check(api::parse_ticket(r) == "T3", "ticket answer");
    r.body = R"({"relayTicket":"T4","ticket":"T4"})";
    check(api::parse_ticket(r) == "T4", "a fresh ticket from POST /world/ticket (relayTicket)");
    check(api::visibility_index("private") == 2 && std::string(api::visibility_key(1)) == "friends" && api::visibility_index("x") == 0, "visibility names");
    r.status = 403;
    r.body = R"({"type":"about:blank","title":"Forbidden","status":403,"detail":"The account can't play online.","code":"account_inactive"})";
    check(!api::parse_world_entry(r) && api::problem_text(r) == "The account can't play online.", "problem details");
    HttpResponse none;
    none.error = "WinHTTP error 12029";
    check(api::problem_text(none) == "WinHTTP error 12029", "transport errors");

    // POST /world/ticket for a reconnect: an answer that stays the same however often one asks ends the session with its text, any
    // other is asked again. (Before, the game asked every two seconds for as long as it ran.)
    const auto refused = [](int status, const std::string& body) {
        HttpResponse answer;
        answer.status = status;
        answer.body = body;
        return api::reconnect_refused(answer);
    };
    const auto problem = [](const std::string& code, const std::string& text) { return R"({"title":")" + text + R"(","code":")" + code + R"("})"; };
    check(refused(401, "") == "Your login has ended. Log in again.", "the login ended: no answer changes that");
    for (const char* code : {"account_inactive", "world_barred", "password_change_required"})
        check(refused(403, problem(code, "No entry.")) == "No entry.", std::string("403 ") + code + ": the server's words");
    check(refused(409, problem("unsupported_data", "Your game data is not supported on this server.")) == "Your game data is not supported on this server.",
          "409: this game never fits");
    check(refused(426, problem("client_outdated", "Update the game.")) == "Update the game.", "426: too old");
    check(!refused(0, ""), "no answer: again");
    for (const int status : {408, 429, 500, 502, 503, 504}) check(!refused(status, problem("busy", "Later.")), std::to_string(status) + ": again");
    check(!refused(403, "<html>blocked</html>") && !refused(409, ""), "a refusal that is not the server's own (something on the way): again");
    check(!refused(200, R"({"relayTicket":"T5"})"), "a ticket is no refusal");
}

#ifndef DW4_EXPECTED_PINS
#define DW4_EXPECTED_PINS ""
#endif

void integrity_reports() {
    const auto sample = api::link_sample_request(35, 600, 4);
    check(sample.path == "/world/link-sample" && sample.authorized && sample.best_effort &&
          sample.body == R"({"executionMs":35,"ticks":600,"corrected":4})", "only aggregate latency and tick counts");
    using Reports = api::IntegrityReports;
    using namespace std::chrono_literals;
    const Reports::Source home{1, 123, 0}, away{4, 9223372036854775807LL, 4294967295u};
    const auto now = Reports::Clock::time_point{};
    auto next = now;
    Reports batch;
    constexpr Reports::Source invalid_sources[] = {{0, 123, 1}, {5, 123, 1}, {1, 0, 1}, {1, -1, 1}};
    for (auto invalid : invalid_sources) {
        batch.add(invalid, 1, 35, 50);
        check(!batch.pending(), "a notice needs a bound character and box");
    }
    batch.add(home, 0, 35, 50);
    batch.add(home, 6, 35, 50);
    batch.add(home, 1, 50, 50);
    batch.add(home, 1, -4294967297LL, 50);
    batch.add(home, 1, 35, 8589934591LL);
    check(!batch.pending() && !batch.take(home, now, next) && next == now, "invalid notices spend no time slot");

    batch.add(home, 1, 35, 50);
    for (int i = 0; i < 300; ++i) batch.add(home, 1, 36, 51);
    batch.add(home, 4, -4294967296LL, 8589934590LL);
    for (int kind : {5, 2, 3}) batch.add(home, kind, 2, 3);
    const auto request = batch.take(home, now, next);
    check(request && request->method == "POST" && request->path == "/world/integrity" && request->authorized &&
              request->best_effort && request->content_type == "application/json" && request->headers.empty() &&
              !api::world_leave_request().best_effort, "notices use a dedicated authenticated POST with short deadlines");
    const auto body = json::parse(request->body);
    check(body && body->members.size() == 4 && (*body)["box"].i64() == 1 && (*body)["character"].i64() == 123 &&
              (*body)["wid"].i64() == 0 && (*body)["signals"].items.size() == 5, "a home report uses the real zero world id");
    const auto& signals = (*body)["signals"].items;
    for (int i = 0; i < 5; ++i) {
        const auto& s = signals[std::size_t(i)];
        check(s.members.size() == 4 && s["kind"].i64() == i + 1 && s["expected"].i64() && s["observed"].i64() &&
                  s["count"].i64() == (i == 0 ? 255 : 1), "one numeric sample per kind with a bounded count");
    }
    check(signals[0]["expected"].i64() == 35 && signals[0]["observed"].i64() == 50 &&
              signals[3]["expected"].i64() == -4294967296LL && signals[3]["observed"].i64() == 8589934590LL,
          "the first observation and both signed range limits survive");
    check(next == now + 30s && !batch.pending() && !batch.take(home, next, next), "submission consumes the report without retries");

    Reports later;
    later.add(home, 3, 5, 10);
    check(!later.take({1, 123, 1}, now + 1s, next) && !later.pending(), "discard old world even during cooldown");
    later.add(home, 3, 5, 10);
    check(!later.take({1, 124, 0}, now + 1s, next) && !later.pending(), "no carry-over to a different character");
    later.add(home, 3, 5, 10);
    later.add(away, 2, 7, 9);
    check(!later.take(away, now + 29999ms, next) && later.pending(), "the same deadline applies after login");
    check(!later.take(away, now + 30s, next, true) && later.pending(), "never queue behind an unfinished exchange");
    const auto second = later.take(away, now + 30s, next);
    check(second.has_value(), "next report allowed after thirty seconds");
    const auto other = json::parse(second->body);
    check(other && (*other)["box"].i64() == 4 && (*other)["character"].i64() == away.character &&
              (*other)["wid"].u64() == away.wid && (*other)["signals"].items.size() == 1 &&
              (*other)["signals"].items[0]["kind"].i64() == 2, "full precision and no stale hints from another source");
}

void endpoints() {
    const auto release = release_endpoint();
#ifdef DW4_LOCAL_TEST_ONLY
    check(release.url() == "https://127.0.0.1:39761/api/v1" && release.development && release.pinned &&
              release.pins.empty(), "the local kit has no public fallback or default pin");
#elif !defined(DW4_ONLINE_USE_DOMAIN)
    check(release.host == "88.198.52.221" && release.port == 8443 && release.base_path == "/api/v1" && release.pinned && !release.development,
          "the hard-coded IP endpoint, pinned");
    check(release.url() == "https://88.198.52.221:8443/api/v1", "url");
    // The pins come from the build step (CMake DW4_ONLINE_PINS or local/online_pins.txt).
    check(release.pins == split_pins(DW4_EXPECTED_PINS), "the build's pins");
    for (const auto& pin : release.pins) check(pin.size() == 44 && pin.back() == '=', "a pin is a base64 SHA-256");
    std::cout << "server pins in this build: " << release.pins.size() << '\n';
#endif
    const auto dev = development_endpoint("127.0.0.1:53210", "AAA=, BBB=");
    check(dev && dev->host == "127.0.0.1" && dev->port == 53210 && dev->pins.size() == 2 && dev->pins[1] == "BBB=" && dev->development,
          "a loopback development server");
    check(development_endpoint("localhost:53210", "")->host == "127.0.0.1", "localhost is loopback");
    check(development_endpoint("[::1]:53210", "")->host == "::1", "IPv6 loopback");
    for (const char* bad : {"88.198.52.221:443", "10.0.0.1:53210", "127.0.0.1", "127.0.0.1:0", "127.0.0.1:99999", "127.0.0:1", "127.1.2.3.4:80",
                            "example.org:443", "127.0.0.1.example.org:443", "[::2]:1"})
        check(!development_endpoint(bad, "x"), std::string("only loopback: ") + bad);
#ifndef DW4_ONLINE_DEV
    check(!server_endpoint().development, "a release build never takes the override");
#endif
    check(split_pins(" a ,, b,") == std::vector<std::string>{"a", "b"}, "pin lists");
}

void tokens() {
#ifdef _WIN32
    const auto folder = std::filesystem::temp_directory_path() / ("dw4_online_tokens_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(folder);
    check(save_token(folder, "88.198.52.221", "kim", "secret-token-123"), "saved");
    check(load_token(folder, "88.198.52.221", "kim") == "secret-token-123", "read back");
    std::ifstream raw(token_file(folder, "kim"), std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(raw), std::istreambuf_iterator<char>()};
    raw.close();
    check(bytes.rfind("DW4TOKEN", 0) == 0 && bytes.find("secret-token-123") == std::string::npos, "the file holds no plain token");
    check(!load_token(folder, "127.0.0.1", "kim"), "another server's entropy does not decrypt");
    {
        std::filesystem::copy_file(token_file(folder, "kim"), token_file(folder, "lee"));
        check(!load_token(folder, "88.198.52.221", "lee"), "another account's entropy does not decrypt");
    }
    {
        std::string damaged = bytes;
        damaged[damaged.size() - 3] ^= 0x55;
        std::ofstream out(token_file(folder, "kim"), std::ios::binary | std::ios::trunc);
        out << damaged;
    }
    check(!load_token(folder, "88.198.52.221", "kim"), "a damaged file is refused");
    forget_token(folder, "kim");
    check(!std::filesystem::exists(token_file(folder, "kim")), "forgotten");
    check(token_file(folder, "Kim/../x").filename() == "_im____x.token", "account names fold to a safe file name");
    std::filesystem::remove_all(folder);
#endif
}

#ifdef _WIN32
// A throwaway self-signed certificate made in memory (ephemeral key container).
std::vector<std::uint8_t> self_signed(const wchar_t* container) {
    HCRYPTPROV provider = 0;
    CryptAcquireContextW(&provider, container, nullptr, PROV_RSA_AES, CRYPT_DELETEKEYSET);
    if (!CryptAcquireContextW(&provider, container, nullptr, PROV_RSA_AES, CRYPT_NEWKEYSET)) return {};
    HCRYPTKEY key = 0;
    CryptGenKey(provider, AT_SIGNATURE, (2048u << 16) | CRYPT_EXPORTABLE, &key);
    const wchar_t* subject = L"CN=dw4-test";
    BYTE name[256];
    DWORD name_size = sizeof name;
    CertStrToNameW(X509_ASN_ENCODING, subject, CERT_X500_NAME_STR, nullptr, name, &name_size, nullptr);
    CERT_NAME_BLOB blob{name_size, name};
    CRYPT_KEY_PROV_INFO info{};
    info.pwszContainerName = const_cast<wchar_t*>(container);
    info.dwProvType = PROV_RSA_AES;
    info.dwKeySpec = AT_SIGNATURE;
    PCCERT_CONTEXT cert = CertCreateSelfSignCertificate(provider, &blob, 0, &info, nullptr, nullptr, nullptr, nullptr);
    std::vector<std::uint8_t> der;
    if (cert) {
        der.assign(cert->pbCertEncoded, cert->pbCertEncoded + cert->cbCertEncoded);
        CertFreeCertificateContext(cert);
    }
    if (key) CryptDestroyKey(key);
    CryptReleaseContext(provider, 0);
    HCRYPTPROV gone = 0;
    CryptAcquireContextW(&gone, container, nullptr, PROV_RSA_AES, CRYPT_DELETEKEYSET);
    return der;
}
#endif

void pins() {
#ifdef _WIN32
    const auto a = self_signed(L"dw4-online-test-a");
    const auto b = self_signed(L"dw4-online-test-b");
    if (a.empty() || b.empty()) {
        std::cout << "(no CryptoAPI key container: pin checks skipped)\n";
        return;
    }
    const auto pin_a = spki_pin_of_certificate(a);
    const auto pin_b = spki_pin_of_certificate(b);
    check(pin_a.size() == 44 && pin_a.back() == '=', "a base64 SHA-256 (44 characters)");
    check(pin_a != pin_b, "another key, another pin");
    check(spki_pin_of_certificate(a) == pin_a, "stable");
    auto damaged = a;
    damaged.resize(damaged.size() / 2);
    check(spki_pin_of_certificate(damaged).empty() && spki_pin_of_certificate({}).empty(), "malformed DER: no pin");
    // A pinned build without pins refuses every request before it opens one.
    ServerEndpoint no_pins = release_endpoint();
    no_pins.host = "127.0.0.1";
    no_pins.port = 9; // nothing is contacted
    no_pins.pins.clear();
    no_pins.pinned = true;
    HttpWorker worker(no_pins);
    const auto response = worker.wait(worker.submit(api::status_request()));
    check(response.status == 0 && response.error.find("no pin") != std::string::npos, "fail closed without pins");
#endif
}
} // namespace

int main() {
    try {
        json_reader();
        settings();
        api_calls();
        integrity_reports();
        endpoints();
        tokens();
        pins();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
