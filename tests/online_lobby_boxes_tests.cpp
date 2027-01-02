// The lobby with up to four characters per account (release 0.4.0, src/game/online/lobby.hpp) over a made-up server that keeps
// the boxes: which one Play starts, taking and giving back a box, erase and bring back with their forms, answers that do not fit
// what was asked, and one character per account, where everything is as before. Also the words of character_texts.hpp.
#include "online_lobby_fakes.hpp"

#include "online/character_texts.hpp"
#include "online_run.hpp"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <iostream>

namespace {
using namespace dw4::test;
namespace chars = dw4::game::online::characters_api;

constexpr std::int64_t kKim = 9000000001;

struct Slot {
    std::int64_t character = 0; // 0: empty
    bool saved = false;
    std::string name;
    const char* model = "p_agumon";
    int level = 1;
    bool playing = false;
    std::string kind = "normal";
};

struct Harness {
    std::filesystem::path folder = std::filesystem::temp_directory_path() / ("dw4_lobby_boxes_" + std::to_string(std::rand()));
    FakeQueue* queue = nullptr;
    std::unique_ptr<OnlineLobby> lobby;
    double now = 0;
    int max_boxes = 4, last_box = 1;
    bool paused = false;
    std::array<Slot, 4> slots;
    struct Gone {
        int box;
        Slot slot;
    };
    std::vector<Gone> gone;
    std::int64_t next = kKim + 100;
    bool list_fails = false;
    int answer_box = 0;            // what /world/enter says instead of the box
    std::int64_t answer_character = 0;
    std::optional<HttpResponse> refuse; // the next answer to anything but a GET

    Harness() {
        slots[0] = {12, true, "\xEF\xBC\xAB\xEF\xBC\xA9\xEF\xBC\xAD", "p_agumon", 34};
        slots[1] = {kKim, true, "\xEF\xBC\xAC\xEF\xBD\x85\xEF\xBD\x85", "p_vmon", 8}; // "Lee" in the game's wide letters
        auto q = std::make_unique<FakeQueue>();
        queue = q.get();
        q->handler = [this](const HttpRequest& r, const std::string&) { return serve(r); };
        LobbyConfig config;
        config.protocol = dw4::game::kOnlineProtocol;
        config.data_hash = 777;
        config.client_version = "0.62.0";
        config.folder = folder;
        config.server_key = "127.0.0.1:54200";
        lobby = std::make_unique<OnlineLobby>(std::move(q), config);
    }
    ~Harness() {
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }
    void pass(int n = 3) {
        for (int i = 0; i < n; ++i) lobby->update(now += 0.1, true);
    }
    void login() {
        lobby->open();
        pass();
        lobby->login("kim", "correct horse", false);
        pass(6);
        check(lobby->screen() == Screen::home, "logged in");
    }
    // Leaves the list and refreshes it: what another device did meanwhile shows.
    void again() {
        lobby->refresh_characters();
        pass();
    }
    std::string box_json(int box) const {
        const auto& s = slots[std::size_t(box - 1)];
        const bool locked = box > max_boxes || (paused && box > 1);
        std::string text = R"({"box":)" + std::to_string(box) + R"(,"state":")" + (!s.character ? "empty" : s.saved ? "living" : "taken") + R"(","locked":)" +
                           (locked ? "true" : "false") + R"(,"character":)" + (s.character ? std::to_string(s.character) : "null");
        if (s.character) text += R"(,"kind":)" + json::quote(s.kind);
        if (s.saved)
            text += R"(,"name":)" + json::quote(s.name) + R"(,"digimon":")" + s.model + R"(","form":0,"level":)" + std::to_string(s.level) +
                    R"(,"clears":)" + (box == 1 ? "1" : "0") + R"(,"playSeconds":43500,"revision":7,"lastPlayedAt":"2026-12-03T10:00:00Z")";
        return text + R"(,"playing":)" + (s.playing ? "true}" : "false}");
    }
    HttpResponse serve(const HttpRequest& r) {
        // The general lobby fake advertises its older test protocol. This
        // four-character flow exercises the actual 0.4.0 version gate.
        if (r.path == "/status")
            return answer(200, R"({"service":"DW4Online","api":1,"maintenance":false,"motd":"","registration":"open",
                "client":{"minimumVersion":"0.62.0","currentVersion":"0.62.0","minimumProtocol":68,"currentProtocol":68},
                "relay":{"host":"127.0.0.1","port":54210,"protocol":"DW4R2"}})");
        if (r.path == "/auth/login") return answer(200, R"({"token":"T","account":{"id":5,"username":"kim"}})");
        if (r.path == "/me") return answer(200, R"({"id":5,"username":"kim","mustChangePassword":false})");
        if (r.path == "/world") return answer(200, R"({"players":1,"instances":1})");
        if (r.path == "/me/online-prefs") return answer(200, R"({"defaultVisibility":"public","lastBox":)" + std::to_string(last_box) + "}");
        if (r.path == "/auth/logout" || r.path == "/world/leave") return answer(204);
        if (r.path == "/online-characters") {
            if (list_fails) return answer(503);
            std::string text = R"({"maxBoxes":)" + std::to_string(max_boxes) + R"(,"paused":)" + (paused ? "true" : "false") + R"(,"lastBox":)" +
                               std::to_string(last_box) + R"(,"boxes":[)";
            for (int b = 1; b <= 4; ++b) text += (b > 1 ? "," : "") + box_json(b);
            text += R"(],"ended":[)";
            for (std::size_t i = 0; i < gone.size(); ++i) text += (i ? "," : "") + gone_json(gone[i]);
            return answer(200, text + "]}");
        }
        if (refuse) return *std::exchange(refuse, std::nullopt);
        const auto body = json::parse(r.body.empty() ? "{}" : r.body);
        if (r.path == "/world/enter") {
            check(body && (*body)["protocol"].i64() == 68 && (*body)["clientVersion"].str() == "0.62.0",
                  "world entry sends protocol 68 and game version 0.62.0");
            const int box = int((*body)["box"].i64().value_or(0));
            auto& s = slots[std::size_t(box - 1)];
            if ((*body)["character"].i64().value_or(0) != s.character) return problem(409, "character_replaced", "This box holds another character now.");
            last_box = box;
            const std::string run = s.kind == "light" ? R"({"seed":123,"rules":2,"options":265})" :
                                    s.kind == "full" ? R"({"seed":456,"rules":2,"options":281})" : R"({"seed":0,"rules":0,"options":0})";
            return answer(200, R"({"characterRun":)" + run + R"(,"relayTicket":"WT","ticket":"WT","relay":{"host":"127.0.0.1","port":54211},"protocol":68,"box":)" +
                                   std::to_string(answer_box ? answer_box : box) + R"(,"character":)" +
                                   std::to_string(answer_character ? answer_character : s.character) + R"(,"prefs":{"defaultVisibility":"friends"}})");
        }
        const int box = r.path.size() > 19 ? r.path[19] - '0' : 0;
        if (!r.path.starts_with("/online-characters/") || box < 1 || box > 4) return problem(404, "not_found", "No such thing.");
        auto& s = slots[std::size_t(box - 1)];
        const auto what = r.path.substr(20);
        if (what.empty() && r.method == "POST") {
            const auto kind = (*body)["kind"].str().value_or("");
            check(kind == "normal" || kind == "light" || kind == "full", "a new character's kind: " + r.body);
            if (s.saved) return problem(409, "box_taken", "There is a character in this box already.");
            if (!s.character) { s.character = next++; s.kind = kind; }
            return answer(200, box_json(box));
        }
        if (r.method == "DELETE") {
            if (what != "?character=" + std::to_string(s.character)) return problem(409, "character_replaced", "This box holds another character now.");
            if (s.saved) return problem(409, "character_started", "It has a save.");
            s = {};
            return answer(204);
        }
        if ((*body)["currentPassword"].str() != std::string("correct horse")) return problem(403, "wrong_password", "The password is wrong.");
        const auto number = (*body)["character"].i64().value_or(0);
        if (what == "/erase") {
            if (number != s.character) return problem(409, "character_replaced", "This box holds another character now.");
            gone.insert(gone.begin(), {box, s});
            s = {};
            return answer(200, gone_json(gone.front()));
        }
        for (std::size_t i = 0; i < gone.size(); ++i) {
            if (gone[i].slot.character != number || gone[i].box != box || s.character) continue;
            s = gone[i].slot;
            gone.erase(gone.begin() + std::ptrdiff_t(i));
            return answer(200, box_json(box));
        }
        return problem(409, "bring_back_expired", "This character can no longer be brought back.");
    }
    static std::string gone_json(const Gone& g) {
        return R"({"character":)" + std::to_string(g.slot.character) + R"(,"box":)" + std::to_string(g.box) + R"(,"name":)" + json::quote(g.slot.name) +
               R"(,"digimon":")" + g.slot.model + R"(","form":1,"level":)" + std::to_string(g.slot.level) +
               R"(,"playSeconds":43500,"endedAt":"2026-12-22T12:00:00Z","until":"2027-01-21T12:00:00Z"})";
    }
    const HttpRequest& last(const std::string& path) const {
        for (auto it = queue->sent.rbegin(); it != queue->sent.rend(); ++it)
            if (it->first.path == path) return it->first;
        throw std::runtime_error("not sent: " + path);
    }
    int count(const std::string& method, const std::string& path) const {
        int n = 0;
        for (const auto& [r, t] : queue->sent) n += r.method == method && r.path == path;
        return n;
    }
};

// Which box Play starts.
void choice() {
    Harness h;
    h.last_box = 2;
    h.login();
    auto& lobby = *h.lobby;
    check(lobby.shows_boxes() && lobby.chosen_box() == 2 && lobby.play_label() == "Play: Veemon Lv 8 (Box 2)", "the one played last: " + lobby.play_label());
    check(lobby.character() && lobby.character()->exists && lobby.character()->digimon == "Veemon" && lobby.max_difficulty() == 0, "its summary");
    lobby.go(Screen::characters);
    check(lobby.screen() == Screen::characters && lobby.can_back(), "the page");
    lobby.choose_box(1);
    check(lobby.chosen_box() == 1 && lobby.play_label() == "Play: Agumon Lv 34 (Box 1)" && lobby.max_difficulty() == 1, "the pick");
    check(lobby.character() && lobby.character()->name == "KIM", "a name in the card's wide letters, as the menus can write it");
    lobby.choose_box(3);
    lobby.choose_box(0);
    lobby.choose_box(5);
    check(lobby.chosen_box() == 1, "an empty box or none is no pick");
    h.again();
    check(lobby.chosen_box() == 1, "the pick stays over a refresh");
    // Somebody else is in the box: the pick was not for them.
    h.slots[0].character = 13;
    h.again();
    check(lobby.chosen_box() == 2, "dropped with its character");
    // The boxes above 1 close.
    lobby.choose_box(2);
    h.paused = true;
    h.again();
    check(lobby.chosen_box() == 1, "dropped when the box is closed, and the last one is no choice either");
    lobby.play_box(2);
    check(lobby.screen() == Screen::characters && !lobby.busy(), "a closed box is not played");
    h.paused = false;
    h.last_box = 4;
    h.slots[0] = {};
    h.again();
    check(lobby.chosen_box() == 2, "else the lowest living one");
    h.slots[1] = {};
    h.slots[2].character = 77;
    h.again();
    check(lobby.chosen_box() == 3 && lobby.play_label() == "Play: new character (Box 3)", "else one that is not started");
    check(lobby.no_character_text() == "Box 3: a new character, not started yet.", "the Account page: " + lobby.no_character_text());
    h.slots[2] = {};
    h.again();
    check(lobby.chosen_box() == 1 && lobby.play_label() == "Play: new character (Box 1)", "else box 1");
    check(lobby.no_character_text().starts_with("No online character yet"), "nobody anywhere: " + lobby.no_character_text());
}

// The enter request names box and number, the answer has to fit, and the visit's box is the next one's.
void enter() {
    Harness h;
    h.login();
    auto& lobby = *h.lobby;
    lobby.go(Screen::characters);
    lobby.play_box(2);
    check(lobby.screen() == Screen::starting, "starting");
    h.pass();
    const auto ready = lobby.take_ready();
    check(ready && ready->entry.box == 2 && ready->entry.character == kKim && ready->several && ready->first == 12, "the room's facts");
    check(h.last("/world/enter").body.find(R"("box":2,"character":9000000001)") != std::string::npos, "the request: " + h.last("/world/enter").body);
    check(lobby.prefs()->last_box == 2, "the preferences know the box");
    lobby.session_started();
    lobby.go(Screen::characters);
    check(lobby.screen() == Screen::playing, "not while playing");
    h.pass();
    h.slots[1].level = 9;
    lobby.session_ended("You went offline.");
    h.pass();
    check(lobby.chosen_box() == 2 && lobby.play_label() == "Play: Veemon Lv 9 (Box 2)", "the list is new after the visit");

    // The server opens something else: nothing starts, and it hears of the leave.
    h.answer_box = 1;
    lobby.play();
    h.pass();
    check(!lobby.take_ready() && lobby.screen() == Screen::home && lobby.error() == "The server opened box 1 instead of box 2. Press Play again." &&
              h.queue->sent_path("POST", "/world/leave"),
          "another box: " + lobby.error());
    h.answer_box = 0;
    h.answer_character = 5;
    lobby.play();
    h.pass();
    check(!lobby.take_ready() && lobby.error() == "The server opened another character. Press Play again.", "another character: " + lobby.error());
    h.answer_character = 0;

    // Another device erased it and began a new one: the refusal brings the list up to date.
    Harness fresh;
    fresh.login();
    fresh.slots[1] = {600, true, "NEW", "p_dorumon", 2};
    fresh.lobby->play_box(2);
    fresh.pass();
    check(!fresh.lobby->take_ready() && fresh.lobby->error().find("another character now") != std::string::npos, "refused: " + fresh.lobby->error());
    fresh.lobby->choose_box(2);
    check(fresh.lobby->play_label() == "Play: Dorumon Lv 2 (Box 2)", "and the new one shows: " + fresh.lobby->play_label());
}

// A new character: the box is taken, then entered by its number.
void new_character() {
    Harness h;
    h.login();
    auto& lobby = *h.lobby;
    lobby.set_offline_game(true);
    lobby.go(Screen::characters);
    lobby.play_box(3);
    check(lobby.screen() == Screen::confirm && h.count("POST", "/online-characters/3") == 0, "the offline game is asked about first");
    lobby.cancel_start();
    check(lobby.screen() == Screen::characters && h.count("POST", "/online-characters/3") == 0, "back to the page, nothing taken");
    lobby.play_box(3);
    lobby.confirm_start();
    check(lobby.screen() == Screen::new_mode && lobby.creation_mode().preset == chars::Preset::normal, "normal first");
    lobby.choose_mode(chars::Preset::light);
    lobby.creation_seed = "2147483648";
    lobby.create_character();
    check(lobby.selected_seed() < 0 && !h.count("POST", "/online-characters/3"), "a seed beyond int32 cannot take a box");
    lobby.creation_seed = "42";
    check(lobby.selected_seed() == 42 && chars::take_request(3, chars::Preset::light, 42).body == R"({"kind":"light","fixedSeed":42})", "fixed seed");
    check(lobby.screen() == Screen::create_character && lobby.creation_box() == 3, "confirm rules");
    lobby.back();
    check(lobby.screen() == Screen::new_mode && !h.count("POST", "/online-characters/3"), "back does not take a box");
    lobby.choose_mode(chars::Preset::custom);
    check(lobby.creation_flags() == 3 && !lobby.selected_seed(), "new Custom starts with Chaos and a fresh seed");
    lobby.creation_seed = "64-12345";
    lobby.create_character();
    check(lobby.selected_seed() < 0 && !h.count("POST", "/online-characters/3"), "unknown flags cannot reserve a box");
    lobby.creation_seed = "63-2147483647";
    check(lobby.creation_code() == lobby.creation_seed && lobby.creation_flags() == 63, "full-length shared code");
    lobby.set_creation_flag(32, false);
    check(lobby.creation_code() == "31-2147483647" && lobby.creation_seed == "2147483647", "toggling preserves imported seed");
    lobby.back();
    lobby.choose_mode(chars::Preset::full);
    check(lobby.creation_flags() == 2 && !lobby.selected_seed(), "new preset clears imported options");
    lobby.create_character();
    lobby.create_character();
    h.pass();
    check(h.slots[2].kind == "full" && lobby.characters()->boxes[2].preset == chars::Preset::full, "keeps full");
    const auto number = h.slots[2].character;
    auto ready = lobby.take_ready();
    check(number && ready && ready->entry.run.seed == 456 && ready->entry.box == 3 && ready->entry.character == number && ready->first == 12, "taken and entered");
    // The game ended before the first save: it waits there, not started.
    lobby.session_started();
    lobby.session_ended("");
    h.pass();
    check(lobby.play_label() == "Play: new character (Box 3)", "Play goes on with it");
    check(chars::detail_text(lobby.characters()->boxes[2], 0) == "Not started yet", "the row's words");
    lobby.set_offline_game(false);
    lobby.go(Screen::characters);
    lobby.play_box(3);
    h.pass();
    ready = lobby.take_ready();
    check(ready && ready->entry.character == number && h.count("POST", "/online-characters/3") == 1, "started again: the same number, not taken twice");
    lobby.session_failed("x");
    h.pass();
    // Given back.
    lobby.go(Screen::characters);
    lobby.give_back(2);
    check(!lobby.busy(), "one with a save is not given back");
    lobby.give_back(3);
    h.pass();
    check(!h.slots[2].character && lobby.info() == "The box is empty again." && lobby.characters()->boxes[2].state == chars::BoxState::empty, "given back");
    // Another box than the one Play would start, without a question before it.
    lobby.play_box(4);
    lobby.choose_mode(chars::Preset::light);
    lobby.create_character();
    h.pass();
    check(h.slots[3].kind == "light", "light in box 4");
    ready = lobby.take_ready();
    check(ready && ready->entry.box == 4 && h.slots[3].character == ready->entry.character && h.slots[3].character, "box 4 taken and entered");
    lobby.session_failed("x");
    h.slots[3] = {};
    h.pass();
    h.again();
    lobby.go(Screen::characters);
    // Refused: too many today.
    auto r = problem(429, "too_many_new_characters", "You made many new characters today. Try again later.");
    r.body.insert(r.body.size() - 1, R"(,"retryAfterSeconds":3700)");
    h.refuse = r;
    lobby.play_box(3);
    lobby.choose_mode(chars::Preset::normal);
    lobby.create_character();
    h.pass();
    check(lobby.screen() == Screen::characters && lobby.can_back() && lobby.error() == "You made many new characters today. Try again in 1 h 02 min.",
          "refused with the time: " + lobby.error());
    // Box 1 taken anew: an old unsent save on this PC is not this character's.
    h.slots[0] = {};
    h.again();
    lobby.play_box(1);
    lobby.choose_mode(chars::Preset::normal);
    lobby.create_character();
    h.pass();
    ready = lobby.take_ready();
    check(ready && ready->first == 0 && ready->entry.box == 1, "box 1's new character");
}

// Erase and bring back.
void erase() {
    Harness h;
    h.last_box = 2;
    h.login();
    auto& lobby = *h.lobby;
    lobby.go(Screen::characters);
    lobby.open_erase(3);
    check(lobby.screen() == Screen::characters, "nobody to erase");
    lobby.open_erase(2);
    check(lobby.screen() == Screen::erase_character && lobby.to_erase().character == kKim, "the form");
    const std::string path = "/online-characters/2/erase";
    lobby.erase_character("", "Lee");
    check(lobby.error() == "Enter your password to confirm." && h.count("POST", path) == 0, "no password");
    lobby.erase_character("correct horse", "Kim");
    check(lobby.error() == "Type Lee to confirm." && h.count("POST", path) == 0, "another name");
    lobby.erase_character("correct horse", "");
    check(h.count("POST", path) == 0, "no name");
    lobby.erase_character("a wrong one", " lee ");
    h.pass();
    check(lobby.screen() == Screen::erase_character && lobby.error() == "The password is wrong.", "a wrong password");
    lobby.erase_character("correct horse", " lee ");
    h.pass();
    check(lobby.screen() == Screen::characters && lobby.error().empty() &&
              lobby.info() == "Veemon was erased (box 2). You can bring it back until 21 January 2027.",
          "erased: " + lobby.info());
    check(h.last(path).body.find(R"("character":9000000001,"name":" lee ")") != std::string::npos, "by its number: " + h.last(path).body);
    check(lobby.chosen_box() == 1 && lobby.characters()->ended.size() == 1, "Play starts the other one now");

    // Back again, only into its own box.
    const auto gone = lobby.characters()->ended[0];
    check(lobby.bring_back_lock(gone).empty(), "the box is empty");
    h.slots[1].character = 700;
    h.again();
    check(lobby.bring_back_lock(lobby.characters()->ended[0]) == "Box 2 is taken: it can only come back into its own box.", "taken meanwhile");
    h.slots[1] = {};
    h.again();
    lobby.open_bring_back(1);
    check(lobby.screen() == Screen::characters, "nobody with that number");
    lobby.open_bring_back(kKim);
    check(lobby.screen() == Screen::bring_back, "the form");
    lobby.bring_back("");
    check(lobby.error() == "Enter your password to confirm.", "no password");
    lobby.bring_back("correct horse");
    h.pass();
    check(lobby.screen() == Screen::characters && lobby.info() == "Veemon is back in box 2." && lobby.characters()->ended.empty() &&
              lobby.characters()->boxes[1].character == kKim,
          "back: " + lobby.info());

    // Erased on another device while the form is open: the form closes, the text stays.
    lobby.open_erase(2);
    h.slots[1] = {};
    lobby.erase_character("correct horse", "Lee");
    h.pass();
    check(lobby.screen() == Screen::characters && lobby.error().find("another character now") != std::string::npos && h.gone.empty(), "somebody was faster");
    // Played on another device: the form stays with the reason.
    lobby.open_erase(1);
    h.refuse = problem(409, "character_playing", "This character is being played. Leave the game first.");
    lobby.erase_character("correct horse", "KIM");
    h.pass();
    check(lobby.screen() == Screen::erase_character && lobby.error() == "This character is being played. Leave the game first.", "played");
    lobby.back();
    check(lobby.screen() == Screen::characters, "back");
}

// One character per account: the addresses and texts of 0.3.2, no page.
void one_box() {
    Harness h;
    h.max_boxes = 1;
    h.slots[1] = {};
    h.login();
    auto& lobby = *h.lobby;
    check(!lobby.shows_boxes() && lobby.play_label() == "Play: Agumon Lv 34 (Box 1)", "as before");
    lobby.go(Screen::characters);
    check(lobby.screen() == Screen::home, "no page");
    lobby.play();
    h.pass();
    auto ready = lobby.take_ready();
    check(ready && !ready->several && ready->entry.box == 1, "played");
    lobby.session_failed("x");
    // A single open box still gives a choice, including the first time.
    h.slots[0] = {};
    h.pass();
    h.again();
    check(lobby.play_label() == "Play: new character (Box 1)", "a new one");
    lobby.play();
    lobby.back();
    check(lobby.screen() == Screen::home && !h.queue->sent_path("POST", "/online-characters/1"), "back before picking a preset");
    lobby.play();
    lobby.choose_mode(chars::Preset::light);
    lobby.create_character();
    h.pass();
    auto light = lobby.take_ready();
    check(light && light->entry.run.seed == 123 && h.count("POST", "/online-characters/1") == 1, "light in the only open box");
    lobby.session_failed("x");
    // Lowered from four to one while somebody lives in box 3: that one shows, closed.
    h.slots[2] = {50, true, "MAX", "p_girumon", 5};
    h.last_box = 3;
    h.pass();
    h.again();
    check(lobby.shows_boxes() && lobby.characters()->boxes[2].locked && lobby.chosen_box() == 1, "shown, but not played");
    lobby.go(Screen::characters);
    check(lobby.screen() == Screen::characters, "the page is there");
}

// Without a list, and over a logout.
void list_missing() {
    Harness h;
    h.list_fails = true;
    h.login();
    auto& lobby = *h.lobby;
    check(!lobby.characters() && lobby.play_label() == "Play (Box 1)" && !lobby.characters_error().empty(), "no list");
    lobby.play();
    h.pass();
    check(lobby.screen() == Screen::home && !lobby.take_ready() && lobby.error() == lobby.characters_error() && !h.queue->sent_path("POST", "/world/enter"),
          "Play does not guess: " + lobby.error());
    // A server from before the four boxes knows no such address: the line says that the two do not fit.
    HttpResponse older;
    older.status = 404;
    check(characters_api::list_failed_text(older, dw4::game::kOnlineProtocol) ==
              "The server runs another version of the game's online protocol (this game's is 68): the game or the server needs an update.",
          "the update hint names the current protocol");
    // A previous development client's hint still names that client's protocol.
    check(characters_api::list_failed_text(older, 62) == "The server runs another version of the game's online protocol (this game's is 62): the game or the server needs an update.",
          characters_api::list_failed_text(older, 62));
    older.body = R"({"code":"closed","detail":"Not now."})";
    check(characters_api::list_failed_text(older, 62) == "Could not load your characters: Not now.", characters_api::list_failed_text(older, 62));
    h.list_fails = false;
    h.last_box = 2;
    lobby.play();
    h.pass(6);
    const auto ready = lobby.take_ready();
    check(ready && ready->entry.box == 2, "it asks again and plays the right one");
    { // Nobody pressed Play: the home page asks again by itself, and says meanwhile why "Your characters" is not there.
        Harness waits;
        waits.list_fails = true;
        waits.login();
        check(!waits.lobby->shows_boxes() && !waits.lobby->characters_missing().empty() && waits.lobby->error().empty(), "the home page says it");
        waits.list_fails = false;
        waits.pass(120);
        check(waits.lobby->screen() == Screen::home && waits.lobby->shows_boxes() && waits.lobby->characters_missing().empty(), "and has it ten seconds later");
        waits.queue->sent.clear();
        waits.pass(300);
        check(!waits.queue->sent_path("GET", "/online-characters"), "then it asks no more");
    }
    lobby.session_failed("x");
    h.pass();
    lobby.refresh_characters(); // (its answer comes after the logout's)
    lobby.logout();
    std::reverse(h.queue->done.begin(), h.queue->done.end());
    h.pass();
    check(!lobby.logged_in() && !lobby.characters() && !lobby.character() && !lobby.shows_boxes(), "nothing of the account stays");
}

void words() {
    using namespace chars;
    const auto utc = [](std::int64_t) -> std::int64_t { return 0; };
    const auto east = [](std::int64_t) -> std::int64_t { return 3600; };
    const auto noon = parse_time("2026-12-24T12:00:00Z");
    check(noon == 1798113600 && parse_time("2026-12-24T12:00:00.1234567Z") == noon && parse_time("1970-01-01T00:00:00Z") == 0, "times");
    for (const char* bad : {"", "2026-12-24", "2026-13-24T12:00:00Z", "2026-02-30T12:00:00Z", "2026-12-24T25:00:00Z", "2026-12-24T12:00:00+01:00", "x026-12-24T12:00:00Z"})
        check(parse_time(bad) == -1, std::string("no time: ") + bad);
    check(day_text("2026-12-24T01:00:00Z", noon, utc) == "today" && day_text("2026-12-25T01:00:00Z", noon, utc) == "today", "today");
    check(day_text("2026-12-23T23:30:00Z", noon, utc) == "yesterday" && day_text("2026-12-23T23:30:00Z", noon, east) == "today", "by the device's day");
    check(day_text("2026-12-03T10:00:00Z", noon, utc) == "3 December" && day_text("2025-12-03T10:00:00Z", noon, utc) == "3 December 2025", "earlier");
    check(day_text("", noon, utc).empty() && date_text("2027-01-21T12:00:00Z", utc) == "21 January 2027", "a date");
    check(date_text("2026-12-31T23:30:00Z", east) == "1 January 2027", "over the year's end");
    check(std::abs(device_offset(noon)) <= 14 * 3600 && device_offset(noon) % 900 == 0, "the device's zone");
    check(time_played(43500) == "12 h 05 min", "time played");
    check(form_text("p_vmon") == "Veemon" && form_text("p_newmon") == "Newmon" && form_text("") == "Unknown Digimon" && form_text("Veemon") == "Veemon", "forms");
    check(plain_name("\xEF\xBC\xAB\xEF\xBC\xA9\xEF\xBC\xAD\xE3\x80\x80") == "KIM" && plain_name("  A b ") == "A b" && plain_name("\xC3\xA4") == "\xC3\xA4" &&
              plain_name("\xEF\xBC") == "\xEF\xBC",
          "names");
    // The long dash and the middle dot of the name entry's fourth row: no font of the menu has them, so they show and are typed as - and .
    check(plain_name("\xEF\xBC\xAB\xE3\x83\xBC\xE3\x83\xBB\xEF\xBC\xA9") == "K-.I" && confirms("k-.i", "\xEF\xBC\xAB\xE3\x83\xBC\xE3\x83\xBB\xEF\xBC\xA9"),
          "the two signs of the name entry");
    check(erase_word("") == "ERASE" && erase_word("\xE3\x80\x80") == "ERASE" && confirms("erase", "") && !confirms("", "") && !confirms("", "KIM"), "ERASE");
    check(confirms("k\xEF\xBD\x89m ", "KIM") && !confirms("KI", "KIM") && !confirms("ERASE", "KIM"), "typed names");
    Box b;
    b.state = BoxState::living;
    b.digimon = "p_agumon";
    b.name = "KIM";
    b.level = 34;
    b.play_seconds = 43500;
    b.last_played_at = "2026-12-23T10:00:00Z";
    check(short_text(b) == "Agumon Lv 34" && detail_text(b, noon, utc) == "KIM   12 h 05 min   last played yesterday", "a row: " + detail_text(b, noon, utc));
    b.playing = true;
    check(detail_text(b, noon, utc) == "KIM   12 h 05 min   playing now", "played now");
    check(detail_text(Box{}, noon, utc) == "Empty", "empty");

    // The buttons of a box: a closed one is never offered to play, and what is in it can still go.
    using enum BoxAction;
    using Actions = std::vector<BoxAction>;
    check(box_actions(b) == Actions{play, history}, "played now: not erased");
    b.playing = false;
    check(box_actions(b) == Actions{play, history, erase}, "a character");
    b.locked = true;
    check(box_actions(b) == Actions{history, erase}, "a character in a closed box");
    b.state = BoxState::taken;
    check(box_actions(b) == Actions{give_back}, "not started, closed: no Start");
    b.locked = false;
    check(box_actions(b) == Actions{play, give_back}, "not started");
    check(box_actions(Box{}) == Actions{play}, "a new character");
}
} // namespace

int main() {
    try {
        words();
        choice();
        enter();
        new_character();
        erase();
        one_box();
        list_missing();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
