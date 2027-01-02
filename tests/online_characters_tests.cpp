// The addresses of the up to four online characters (src/game/online/characters_api.hpp, character.hpp, api.hpp) against
// data/online/characters.json: the server's test holds its side to the same bodies. No server, no game data.
#include "online_character_fakes.hpp"

#include "online/api.hpp"
#include "online/character.hpp"
#include "online/character_texts.hpp"
#include "online/characters_api.hpp"
#include "online/json.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::game::online;
namespace chars = characters_api;
using json::Value;
using Kind = Value::Kind;
constexpr std::int64_t kNumber = 9000000001;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

bool same(const Value& a, const Value& b) {
    if (a.kind != b.kind) return false;
    switch (a.kind) {
    case Kind::null: return true;
    case Kind::boolean: return a.boolean == b.boolean;
    case Kind::number:
    case Kind::string: return a.text == b.text;
    case Kind::array: return std::equal(a.items.begin(), a.items.end(), b.items.begin(), b.items.end(), same);
    case Kind::object:
        return std::equal(a.members.begin(), a.members.end(), b.members.begin(), b.members.end(),
                          [](const auto& x, const auto& y) { return x.first == y.first && same(x.second, y.second); });
    }
    return false;
}

// Back to text, for an answer's body.
std::string written(const Value& v) {
    std::string out;
    switch (v.kind) {
    case Kind::null: return "null";
    case Kind::boolean: return v.boolean ? "true" : "false";
    case Kind::number: return v.text;
    case Kind::string: return json::quote(v.text);
    case Kind::array:
        for (const auto& x : v.items) out += (out.empty() ? "" : ",") + written(x);
        return "[" + out + "]";
    case Kind::object:
        for (const auto& [name, x] : v.members) out += (out.empty() ? "" : ",") + json::quote(name) + ":" + written(x);
        return "{" + out + "}";
    }
    return out;
}

// The record of the upload in the contract: with a row of the extra form that is not in use.
CharacterRecord with_extra() {
    dw4::save::ExtraForm extra{false, 9, 111};
    extra.skill.fill(2);
    return dw4::test::make_extra_record(4660, 7, extra);
}
CharacterRecord without_extra() {
    auto r = with_extra();
    r.extra.reset();
    return r;
}
std::string extra_text() {
    const auto body = json::parse(character_api::put_request(with_extra(), 1, 0, {}).body);
    return body ? (*body)["extraForm"].str().value_or("") : "";
}

Value contract() {
    std::ifstream in(std::string(DW4_SOURCE_DIR) + "/data/online/characters.json", std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(in), {}};
    const std::string record = base64_encode(without_extra());
    for (std::size_t at; (at = text.find("\"<record>\"")) != std::string::npos;) text.replace(at + 1, 8, record);
    const std::string extra = extra_text();
    check(base64_decode(extra).value_or(std::vector<std::uint8_t>{}).size() == 100, "the extra form's 100 bytes");
    for (std::size_t at; (at = text.find("\"<extra>\"")) != std::string::npos;) text.replace(at + 1, 7, extra);
    const auto v = json::parse(text);
    check(v && (*v)["format"].str() == "dw4-online-characters/1", "data/online/characters.json");
    return *v;
}

void requests(const Value& all) {
    character_api::Context alone, two;
    alone.protocol = two.protocol = 68;
    alone.client_version = two.client_version = "0.62.0";
    two.players = 2;
    two.difficulty = 1;
    const character_api::Which which{2, kNumber};
    const std::array<std::uint32_t, 2> ops{41, 42};
    const auto digest = [](const char* byte) {
        std::string text;
        while (text.size() < 64) text += byte;
        return text;
    };
    const std::map<std::string, HttpRequest> built{
        {"list", chars::list_request()},
        {"take", chars::take_request(2)},
        {"cancel", chars::cancel_request(2, kNumber)},
        {"erase", chars::erase_request(2, kNumber, "KIM", "p\"w")},
        {"bringBack", chars::bring_back_request(2, kNumber, "p\"w")},
        {"look", character_api::get_request(false, which)},
        {"load", character_api::get_request(true, which)},
        {"history", chars::history_request(2)},
        {"create", character_api::put_request(without_extra(), 0, 120, alone, {}, which)},
        {"update", character_api::put_request(with_extra(), 7, 130, two, ops, which, digest("ab"), digest("cd"))},
        {"enter", api::world_enter_request(2, 68, 18446744073709551615ull, "0.62.0", kNumber)},
        {"ticket", api::world_ticket_request(68, 18446744073709551615ull, "0.62.0", 2, kNumber)},
    };
    for (const auto& [name, wanted] : all["requests"].members) check(built.contains(name), "a request nobody builds: " + name);
    for (const auto& [name, r] : built) {
        const auto& wanted = all["requests"][name];
        check(wanted["method"].str() == r.method && wanted["path"].str() == r.path && r.authorized, name + ": " + r.method + " " + r.path);
        const auto header = [&](const char* key) -> std::optional<std::string> {
            for (const auto& [k, v] : r.headers)
                if (k == key) return v;
            return std::nullopt;
        };
        check(wanted["ifMatch"].str() == header("If-Match") && wanted["ifNoneMatch"].str() == header("If-None-Match"), name + ": the precondition");
        if (wanted["body"].is_null()) check(r.body.empty(), name + ": no body");
        else {
            const auto body = json::parse(r.body);
            check(body && same(*body, wanted["body"]) && r.content_type == "application/json", name + ": " + r.body.substr(0, 200));
        }
    }
    // Without a number the old address, as every game before protocol 62 sends it.
    check(character_api::get_request(false).path == "/online-character", "the old address");
    const auto old = json::parse(character_api::put_request(without_extra(), 7, 130, two).body);
    check(old && old->find("character") == nullptr, "the old upload names no character");
    const auto enter = json::parse(api::world_enter_request(1, 68, 7, "0.62.0").body);
    check(enter && enter->find("character") == nullptr, "no number, no field");
}

HttpResponse answer(int status, const Value& body) {
    HttpResponse r;
    r.status = status;
    r.body = written(body);
    return r;
}

void answers(const Value& all) {
    const auto list = chars::parse_list(answer(200, all["answers"]["list"]));
    check(list && list->max_boxes == 4 && !list->paused && list->last_box == 2 && list->ended.size() == 1, "the list");
    const auto& [kim, lee, taken, empty] = list->boxes;
    check(kim.box == 1 && kim.state == chars::BoxState::living && kim.character == 12 && kim.name == "KIM" && kim.digimon == "p_agumon" &&
              kim.form == 0 && kim.level == 34 && kim.clears == 1 && kim.play_seconds == 45296 && kim.revision == 210 && !kim.playing && !kim.locked &&
              kim.created_at == "2027-01-05T18:00:00Z" && kim.last_played_at == "2027-02-01T19:30:00Z" && kim.last_saved_at == "2027-02-01T21:10:05Z",
          "box 1");
    check(lee.character == kNumber && lee.playing && lee.form == 3, "box 2, a number above 32 bits");
    check(taken.state == chars::BoxState::taken && taken.character == kNumber + 1 && taken.name.empty() && taken.level == 0 && taken.form == -1, "box 3");
    check(empty.box == 4 && empty.state == chars::BoxState::empty && empty.character == 0, "box 4");
    const auto& old = list->ended[0];
    check(old.character == 11 && old.box == 4 && old.name == "OLD" && old.form == 1 && old.level == 20 && old.play_seconds == 9000 &&
              old.ended_at == "2027-01-20T12:00:00Z" && old.until == "2027-02-19T12:00:00Z", "what can come back");
    // The Digimon she is played as shows her, the fields beside it stay the regular record's.
    check(kim.preset == chars::Preset::normal && lee.preset == chars::Preset::full && taken.preset == chars::Preset::light,
          "each box keeps its own kind, even before the first save");
    check(kim.extra_level == 41 && lee.extra_level == 0 && taken.extra_level == 0, "who plays the extra form now");
    check(chars::form_text(kim) == "Kuzuhamon MM" && chars::shown_level(kim) == 41 && chars::short_text(kim) == "Kuzuhamon MM Lv 41" &&
              chars::short_text(lee) == "Dorumon Lv 7",
          "her own name and level in the box's texts");
    check(chars::erase_title(kim) == "Erase Kuzuhamon MM?" && chars::erase_title(lee) == "Erase Dorumon?", "also where she is erased");

    // A box's own character: a look never names the extra form before this login's game knows her, a load has her row.
    const auto look = character_api::parse_character(answer(200, all["answers"]["look"]));
    check(look && look->box == 2 && look->character == kNumber && look->revision == 7 && look->reward_base == 6 && look->reward_base_digest.starts_with("abab") &&
              look->game_save == 6 && look->game_save_digest.starts_with("efef") && look->game_save_extra.empty() && !look->record.extra &&
              look->play_seconds == 3600,
          "a look");
    const auto loaded = character_api::parse_character(answer(200, all["answers"]["load"]));
    check(loaded && loaded->character == kNumber && loaded->record.extra == with_extra().extra && loaded->record.bytes == look->record.bytes &&
              loaded->game_save_extra.starts_with("cdcd"),
          "a load");

    const auto fresh = chars::parse_box(answer(200, all["answers"]["taken"]));
    for (unsigned flags = 0; flags <= 63; ++flags) {
        const auto body = json::parse(chars::take_request(2, chars::Preset::custom, 17, flags).body);
        const auto preset = chars::preset_for(flags);
        const auto kind = preset == chars::Preset::custom ? "custom-" + std::to_string(flags) : chars::mode(preset).kind;
        check(body && (*body)["kind"].str() == kind && (*body)["fixedSeed"].i64() == 17, "shared code request");
        const auto response = json::parse("{\"box\":2,\"state\":\"taken\",\"character\":40,\"kind\":\"" + kind + "\"}");
        const auto box = chars::parse_box(answer(200, *response));
        check(box && !box->locked && box->preset == preset && (preset != chars::Preset::custom || box->custom_flags == flags),
              "shared code box");
    }
    check(fresh && fresh->box == 2 && fresh->state == chars::BoxState::taken && fresh->character == kNumber, "take");
    const auto erased = chars::parse_ended(answer(200, all["answers"]["erased"]));
    check(erased && erased->character == kNumber && erased->name == "LEE" && erased->until == "2027-03-06T12:00:00Z", "erase");

    // A damaged list is no list: the game shows its error and offers nothing.
    auto three = all["answers"]["list"];
    three.members["boxes"].items.pop_back();
    check(!chars::parse_list(answer(200, three)), "a list of three boxes");
    auto nameless = all["answers"]["list"];
    nameless.members["boxes"].items[0].members["character"] = Value{};
    check(!chars::parse_list(answer(200, nameless)), "a character without a number");
    // A state of a later release: the box is not free, and this version leaves it alone.
    auto later = all["answers"]["list"];
    later.members["boxes"].items[0].members["state"].text = "resting";
    const auto shown = chars::parse_list(answer(200, later));
    check(shown && shown->boxes[0].state == chars::BoxState::taken && shown->boxes[0].locked, "an unknown state is locked");
}

void refusals(const Value& all) {
    std::set<chars::Refusal> seen;
    for (const auto& [code, about] : all["errors"].members) {
        HttpResponse r;
        r.status = int(about["status"].i64().value_or(0));
        r.body = "{\"title\":\"text\",\"status\":" + std::to_string(r.status) + ",\"code\":" + json::quote(code) + "}";
        const auto refusal = chars::refusal(r);
        check(refusal != chars::Refusal::none, "a code this game does not know: " + code);
        seen.insert(refusal);
        check(!character_api::current_revision(r), code + " never carries a revision");
    }
    check(seen.size() == std::size_t(chars::Refusal::name_mismatch), "every refusal has its code");
    HttpResponse r;
    r.status = 404;
    r.body = R"({"code":"no_online_character"})";
    check(chars::refusal(r) == chars::Refusal::none, "the old address' 404 is another code");
    r.status = 0;
    r.body.clear();
    check(chars::refusal(r) == chars::Refusal::none, "no answer");
}
} // namespace

int main() {
    try {
        const auto all = contract();
        requests(all);
        answers(all);
        refusals(all);
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
