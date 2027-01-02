#include "characters_api.hpp"

#include "api.hpp"
#include "json.hpp"
#include "lobby_api.hpp"
#include "machine_words.hpp"

#include "dw4/engine/extra_forms.hpp"

#include <algorithm>
#include <charconv>
#include <utility>

namespace dw4::game::online::characters_api {

namespace {
std::string address(int box, const char* what = "") { return "/online-characters/" + std::to_string(box) + what; }

HttpRequest post(std::string path, std::string body) {
    HttpRequest r;
    r.method = "POST";
    r.path = std::move(path);
    r.content_type = "application/json";
    r.body = std::move(body);
    return r;
}

int small(const json::Value& v, int fallback, int lowest, int highest) {
    const auto n = v.i64();
    return n && *n >= lowest && *n <= highest ? int(*n) : fallback;
}
std::int64_t count(const json::Value& v) { return std::max<std::int64_t>(0, v.i64().value_or(0)); }

std::optional<Box> box_of(const json::Value& v) {
    Box b;
    b.box = small(v["box"], 0, 1, kBoxes);
    const auto state = v["state"].str();
    if (b.box == 0 || !state) return std::nullopt;
    b.character = count(v["character"]);
    // (A state of a later release: somebody is in the box, and this version cannot say more.)
    b.state = *state == "empty" ? BoxState::empty : *state == "living" ? BoxState::living : BoxState::taken;
    if ((b.state == BoxState::empty) != (b.character == 0)) return std::nullopt;
    b.locked = v["locked"].flag().value_or(false) || (b.state == BoxState::taken && *state != "taken");
    if (const auto kind = v["kind"].str(); kind && *kind != "normal") {
        if (*kind == "light") b.preset = Preset::light;
        else if (*kind == "full") b.preset = Preset::full;
        else if (*kind == "chaos") b.preset = Preset::chaos;
        else if (kind->starts_with("custom-") && kind->size() >= 8 && kind->size() <= 9 && (*kind)[7] != '0') {
            const auto* end = kind->data() + kind->size();
            const auto [pos, error] = std::from_chars(kind->data() + 7, end, b.custom_flags);
            b.preset = Preset::custom;
            if (error != std::errc{} || pos != end || b.custom_flags > 63 || preset_for(b.custom_flags) != Preset::custom)
                b.locked = true;
        } else b.locked = true;
    }
    b.playing = v["playing"].flag().value_or(false);
    b.created_at = v["createdAt"].str().value_or("");
    b.last_played_at = v["lastPlayedAt"].str().value_or("");
    if (b.state != BoxState::living) return b;
    b.name = v["name"].str().value_or("");
    b.digimon = v["digimon"].str().value_or("");
    b.form = small(v["form"], -1, 0, 15);
    b.level = small(v["level"], 0, 1, 9999);
    if (const auto& active = v["activeForm"]; small(active["id"], -1, 0, 255) == engine::extra_forms::kuzuhamon)
        b.extra_level = small(active["level"], 0, 1, 9999);
    b.clears = small(v["clears"], 0, 0, 15);
    b.play_seconds = count(v["playSeconds"]);
    b.revision = small(v["revision"], 0, 1, 0x7FFFFFFF);
    b.last_saved_at = v["lastSavedAt"].str().value_or("");
    return b;
}

std::optional<Ended> ended_of(const json::Value& v) {
    Ended e;
    e.character = count(v["character"]);
    e.box = small(v["box"], 0, 1, kBoxes);
    if (e.character == 0 || e.box == 0) return std::nullopt;
    e.name = v["name"].str().value_or("");
    e.digimon = v["digimon"].str().value_or("");
    e.form = small(v["form"], -1, 0, 15);
    e.level = small(v["level"], 0, 1, 9999);
    e.play_seconds = count(v["playSeconds"]);
    e.ended_at = v["endedAt"].str().value_or("");
    e.until = v["until"].str().value_or("");
    return e;
}
} // namespace

HttpRequest list_request() {
    HttpRequest r;
    r.path = "/online-characters";
    return r;
}
HttpRequest take_request(int box, Preset preset, int fixed_seed, unsigned flags) {
    if (preset == Preset::custom) preset = preset_for(flags);
    const std::string kind = preset == Preset::custom ? "custom-" + std::to_string(flags) : mode(preset).kind;
    std::string body = "{\"kind\":\"" + kind + "\"";
    if (fixed_seed > 0 && preset != Preset::normal) body += ",\"fixedSeed\":" + std::to_string(fixed_seed);
    return post(address(box), body + "}");
}
HttpRequest cancel_request(int box, std::int64_t character) {
    HttpRequest r;
    r.method = "DELETE";
    r.path = address(box) + "?character=" + std::to_string(character);
    return r;
}
HttpRequest erase_request(int box, std::int64_t character, const std::string& name, const std::string& password) {
    return post(address(box, "/erase"), "{\"currentPassword\":" + json::quote(password) + ",\"character\":" + std::to_string(character) +
                                            ",\"name\":" + json::quote(name) + "}");
}
HttpRequest bring_back_request(int box, std::int64_t character, const std::string& password) {
    return post(address(box, "/bring-back"), "{\"currentPassword\":" + json::quote(password) + ",\"character\":" + std::to_string(character) + "}");
}
HttpRequest history_request(int box) {
    HttpRequest r;
    r.path = address(box, "/history");
    return r;
}

std::string list_failed_text(const HttpResponse& response, int protocol) {
    if (response.status == 404 && api::problem_of(response).code.empty()) return api::other_protocol_text(protocol);
    return "Could not load your characters: " + (response.ok() ? std::string("the answer cannot be read.") : api::problem_of(response).text);
}

std::optional<List> parse_list(const HttpResponse& response) {
    if (!response.ok()) return std::nullopt;
    const auto v = json::parse(response.body);
    if (!v || (*v)["boxes"].kind != json::Value::Kind::array) return std::nullopt;
    List list;
    list.max_boxes = small((*v)["maxBoxes"], 1, 1, kBoxes);
    list.paused = (*v)["paused"].flag().value_or(false);
    list.last_box = small((*v)["lastBox"], 1, 1, kBoxes);
    std::array<bool, kBoxes> seen{};
    for (const auto& row : (*v)["boxes"].items) {
        auto b = box_of(row);
        if (!b || std::exchange(seen[std::size_t(b->box - 1)], true)) return std::nullopt;
        list.boxes[std::size_t(b->box - 1)] = std::move(*b);
    }
    if (!std::ranges::all_of(seen, [](bool s) { return s; })) return std::nullopt;
    for (const auto& row : (*v)["ended"].items)
        if (auto e = ended_of(row)) list.ended.push_back(std::move(*e));
    return list;
}
std::optional<Box> parse_box(const HttpResponse& response) {
    if (!response.ok()) return std::nullopt;
    const auto v = json::parse(response.body);
    return v ? box_of(*v) : std::nullopt;
}
std::optional<Ended> parse_ended(const HttpResponse& response) {
    if (!response.ok()) return std::nullopt;
    const auto v = json::parse(response.body);
    return v ? ended_of(*v) : std::nullopt;
}

bool shows_boxes(const List& list) {
    return list.max_boxes > 1 || std::any_of(list.boxes.begin() + 1, list.boxes.end(), [](const Box& b) { return b.state != BoxState::empty; }) ||
           std::any_of(list.ended.begin(), list.ended.end(), [](const Ended& e) { return e.box > 1; });
}

bool plays_another(const List& list, int box, std::int64_t character) {
    const auto& own = list.boxes[std::size_t(std::clamp(box, 1, kBoxes) - 1)];
    return own.character == character && !own.playing && std::any_of(list.boxes.begin(), list.boxes.end(), [](const Box& b) { return b.playing; });
}

std::string visit_end(const HttpResponse& ticket) {
    if (ticket.status == 401) return "Your login has ended. Log in and press Play again.";
    switch (refusal(ticket)) {
    case Refusal::box_empty: return "The character you were playing has ended on the server.";
    // (Also while it lives: the login that entered last plays another box, and this one's reconnects are refused.)
    case Refusal::replaced:
        return std::string("Another of your characters is being played on ") + kOtherMachineText +
               ", or this one has ended on the server. To go on here, press Play.";
    case Refusal::box_locked: return online::api::problem_text(ticket);
    default: break;
    }
    return online::api::reconnect_refused(ticket).value_or(std::string()); // (any other refusal with the server's own code)
}

Refusal refusal(const HttpResponse& response) {
    static constexpr std::pair<const char*, Refusal> kCodes[]{
        {"box_empty", Refusal::box_empty},
        {"character_not_started", Refusal::not_started},
        {"box_locked", Refusal::box_locked},
        {"box_taken", Refusal::box_taken},
        {"character_replaced", Refusal::replaced},
        {"character_playing", Refusal::playing},
        {"character_started", Refusal::started},
        {"bring_back_expired", Refusal::bring_back_expired},
        {"too_many_new_characters", Refusal::too_many},
        {"character_on_hold", Refusal::on_hold},
        {"unknown_box", Refusal::invalid},
        {"unknown_kind", Refusal::invalid},
        {"character_missing", Refusal::invalid},
        {"name_mismatch", Refusal::name_mismatch},
    };
    if (response.status < 400) return Refusal::none;
    const auto code = character_api::problem_code(response);
    for (const auto& [name, value] : kCodes)
        if (code == name) return value;
    return Refusal::none;
}

std::int64_t retry_after(const HttpResponse& response) {
    const auto v = json::parse(response.body);
    return v ? count((*v)["retryAfterSeconds"]) : 0;
}

} // namespace dw4::game::online::characters_api
