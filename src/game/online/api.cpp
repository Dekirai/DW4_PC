#include "api.hpp"

#include "chat.hpp"
#include "json.hpp"
#include "machine_words.hpp"

#include <algorithm>
#include <cctype>

namespace dw4::game::online::api {

namespace {
HttpRequest post(std::string path, std::string body) {
    HttpRequest r;
    r.method = "POST";
    r.path = std::move(path);
    r.body = std::move(body);
    if (!r.body.empty()) r.content_type = "application/json";
    return r;
}
std::optional<json::Value> body_of(const HttpResponse& response) {
    if (!response.ok()) return std::nullopt;
    return json::parse(response.body);
}
} // namespace

HttpRequest quests_request() {
    HttpRequest r;
    r.path = "/quests";
    return r;
}

std::string Quest::progress_text() const {
    return title + "   " + std::to_string(progress) + " / " + std::to_string(goal);
}

std::string Quest::reward_text() const {
    std::string line = std::to_string(bits) + " Bits";
    if (xdata) line += " + " + std::to_string(xdata) + " X-Data";
    if (progress == goal) line += paid ? "   Delivered" : "   Pending delivery";
    return line;
}

std::optional<QuestBoard> parse_quests(const HttpResponse& response) {
    const auto body = body_of(response);
    if (!body) return std::nullopt;
    const auto reset = [](const json::Value& v) -> std::string {
        const auto s = v.str().value_or("");
        if (s.size() != 20 || s[4] != '-' || s[7] != '-' || s.substr(10) != "T00:00:00Z") return {};
        for (std::size_t i = 0; i < 10; ++i)
            if (i != 4 && i != 7 && (s[i] < '0' || s[i] > '9')) return {};
        return s.substr(0, 10) + " 00:00 UTC";
    };
    QuestBoard board;
    board.daily_reset = reset((*body)["dailyReset"]);
    board.weekly_reset = reset((*body)["weeklyReset"]);
    const auto& rows = (*body)["quests"];
    if (board.daily_reset.empty() || board.weekly_reset.empty() || rows.kind != json::Value::Kind::array || rows.items.size() != 6)
        return std::nullopt;
    int weekly_count = 0;
    for (const auto& row : rows.items) {
        const auto title = row["title"].str().value_or("");
        const auto weekly = row["weekly"].flag(), paid = row["paid"].flag();
        const auto goal = row["goal"].i64().value_or(-1), progress = row["progress"].i64().value_or(-1);
        const auto bits = row["bits"].i64().value_or(-1), xdata = row["xData"].i64().value_or(-1);
        if (!weekly || !paid || title.empty() || title.size() > 80 || goal < 1 || goal > 10000000 ||
            progress < 0 || progress > goal || (*paid && progress != goal) ||
            bits < 0 || bits > 9999999 || xdata < 0 || xdata > 9999) return std::nullopt;
        if (*weekly) ++weekly_count;
        board.quests.push_back({title, *weekly, int(progress), int(goal), int(bits), int(xdata), *paid});
    }
    if (weekly_count != 3) return std::nullopt;
    return board;
}

HttpRequest status_request() {
    HttpRequest r;
    r.path = "/status";
    r.authorized = false;
    return r;
}

HttpRequest login_request(const std::string& user, const std::string& password, const std::string& client_version, int protocol) {
    auto r = post("/auth/login", "{\"username\":" + json::quote(user) + ",\"password\":" + json::quote(password) +
                                     ",\"deviceName\":" + json::quote(kDeviceName) + ",\"clientVersion\":" + json::quote(client_version) +
                                     ",\"protocol\":" + std::to_string(protocol) + "}");
    r.authorized = false;
    return r;
}

int visibility_index(const std::string& name) {
    if (name == "friends") return 1;
    if (name == "private") return 2;
    return 0;
}
const char* visibility_key(int index) { return index == 1 ? "friends" : index == 2 ? "private" : "public"; }

namespace {
std::string entry_body(int box, std::int64_t character, int protocol, std::uint64_t data_hash, const std::string& client_version) {
    std::string body = "{";
    if (box > 0) body += "\"box\":" + std::to_string(box) + ",";
    if (character > 0) body += "\"character\":" + std::to_string(character) + ",";
    return body + "\"protocol\":" + std::to_string(protocol) + ",\"dataHash\":" + std::to_string(data_hash) +
           ",\"clientVersion\":" + json::quote(client_version) + "}";
}
// The settings of the online preferences (no difficulty: the box's).
std::string prefs_settings_json(const RoomSettings& s) {
    const bool on = s.rand_seed != 0;
    return "\"cameraMode\":" + std::to_string(s.camera_mode) + ",\"lightMode\":" + std::to_string(s.light_mode) +
           ",\"fastLoading\":true,\"randomizer\":{\"enabled\":" + (on ? "true" : "false") +
           ",\"seed\":" + std::to_string(s.rand_seed) + ",\"drops\":" + (s.rand_drops ? "true" : "false") +
           ",\"enemies\":" + std::to_string(s.rand_enemies) + ",\"zones\":" + std::to_string(s.rand_zones) + "}";
}
OnlinePrefs prefs_of(const json::Value& prefs, const json::Value& settings) {
    OnlinePrefs p;
    if (const auto v = prefs["defaultVisibility"].str()) p.default_visibility = visibility_key(visibility_index(*v));
    if (const auto s = settings_from_json(settings)) p.settings = *s;
    p.settings.difficulty = 0;
    if (const auto box = prefs["lastBox"].i64(); box && *box >= 1 && *box <= 4) p.last_box = int(*box);
    return p;
}
} // namespace

HttpRequest world_enter_request(int box, int protocol, std::uint64_t data_hash, const std::string& client_version, std::int64_t character) {
    return post("/world/enter", entry_body(box, character, protocol, data_hash, client_version));
}
HttpRequest world_ticket_request(int protocol, std::uint64_t data_hash, const std::string& client_version, int box, std::int64_t character) {
    return post("/world/ticket", entry_body(box, character, protocol, data_hash, client_version));
}
HttpRequest world_leave_request() { return post("/world/leave", ""); }

void IntegrityReports::add(Source source, int kind, std::int64_t expected, std::int64_t observed) {
    if (source != source_) *this = {};
    constexpr auto valid = [](std::int64_t n) { return n >= -4294967296LL && n <= 8589934590LL; };
    if (source.box < 1 || source.box > 4 || source.character <= 0 || kind < 1 || kind > int(signals_.size()) ||
        !valid(expected) || !valid(observed) || expected == observed)
        return;
    source_ = source;
    auto& signal = signals_[std::size_t(kind - 1)];
    if (!signal.count) signal = {expected, observed, 1};
    else if (signal.count < 255) ++signal.count;
}

std::optional<HttpRequest> IntegrityReports::take(Source current, Clock::time_point now, Clock::time_point& next, bool busy) {
    if (current != source_) *this = {};
    if (!pending() || busy || now < next) return std::nullopt;
    const auto signals = signals_;
    *this = {};
    next = now + std::chrono::seconds(30);
    auto body = "{\"box\":" + std::to_string(current.box) + ",\"character\":" + std::to_string(current.character) +
                ",\"wid\":" + std::to_string(current.wid) + ",\"signals\":[";
    for (std::size_t i = 0; i < signals.size(); ++i) {
        const auto& s = signals[i];
        if (!s.count) continue;
        if (body.back() != '[') body += ',';
        body += "{\"kind\":" + std::to_string(i + 1) + ",\"expected\":" + std::to_string(s.expected) +
                ",\"observed\":" + std::to_string(s.observed) + ",\"count\":" + std::to_string(s.count) + "}";
    }
    auto request = post("/world/integrity", body + "]}");
    request.best_effort = true;
    return request;
}

HttpRequest link_sample_request(int execution_ms, int ticks, int corrected) {
    auto request = post("/world/link-sample", "{\"executionMs\":" + std::to_string(execution_ms) +
        ",\"ticks\":" + std::to_string(ticks) + ",\"corrected\":" + std::to_string(corrected) + "}");
    request.best_effort = true;
    return request;
}

HttpRequest world_counts_request() {
    HttpRequest r;
    r.path = "/world";
    r.authorized = false;
    return r;
}
HttpRequest friends_request() {
    HttpRequest r;
    r.path = "/friends";
    return r;
}
HttpRequest mail_request() {
    HttpRequest r;
    r.path = "/friends/mail";
    return r;
}

std::optional<std::vector<std::string>> parse_mail(const HttpResponse& response) {
    const auto body = body_of(response);
    if (!body) return std::nullopt;
    const auto& notes = (*body)["notes"];
    if (notes.kind != json::Value::Kind::array || notes.items.size() > 8) return std::nullopt;
    std::vector<std::string> lines;
    for (const auto& note : notes.items) {
        const auto sender = note["sender"].str(), text = note["text"].str();
        const auto read = note["read"].flag(), offer = note["attachment"].flag();
        if (!sender || !chat::user_name(*sender) || !read || !offer || !text ||
            text->find_first_not_of(' ') == std::string::npos || !chat::drawable(*text) || chat::length(*text) > 160)
            return std::nullopt;
        lines.push_back((*read ? "" : "New - ") + *sender + (*offer ? " (trade offer)" : "") + ": " + *text);
    }
    return lines;
}
std::optional<HttpRequest> friend_action_request(FriendAction action, const std::string& name) {
    // All valid user names are safe as a single URL path component.
    if (!chat::user_name(name)) return std::nullopt;
    const auto request = "/friends/requests/" + name;
    switch (action) {
    case FriendAction::send: return post("/friends/requests", "{\"username\":" + json::quote(name) + "}");
    case FriendAction::accept: return post(request + "/accept", "");
    case FriendAction::decline: return post(request + "/decline", "");
    case FriendAction::cancel:
    case FriendAction::remove: {
        HttpRequest r;
        r.method = "DELETE";
        r.path = action == FriendAction::cancel ? request : "/friends/" + name;
        return r;
    }
    }
    return std::nullopt;
}

HttpRequest look_request() {
    HttpRequest r;
    r.path = "/me/look";
    return r;
}

std::optional<look::Editor> parse_look(const HttpResponse& response) {
    const auto body = body_of(response);
    if (!body) return std::nullopt;
    const auto staff = (*body)["staff"].flag();
    const auto& picks = (*body)["picks"];
    look::Editor edit;
    if (!staff || picks.kind != json::Value::Kind::array || picks.items.size() != edit.picks.size()) return std::nullopt;
    edit.staff = *staff;
    for (std::size_t i = 0; i < edit.picks.size(); ++i) {
        const auto n = picks.items[i].i64();
        if (!n || *n < 0 || *n > 255 || !look::groups[i].allows(int(*n), edit.staff)) return std::nullopt;
        edit.picks[i] = int(*n);
    }
    return edit;
}

std::optional<HttpRequest> put_look_request(const look::Editor& edit) {
    if (!edit.valid()) return std::nullopt;
    std::string body = "[";
    for (int id : edit.picks) {
        if (body.size() > 1) body += ',';
        body += std::to_string(id);
    }
    auto r = post("/me/look", body + "]");
    r.method = "PUT";
    return r;
}

HttpRequest online_prefs_request() {
    HttpRequest r;
    r.path = "/me/online-prefs";
    return r;
}
HttpRequest put_online_prefs_request(const OnlinePrefs& p) {
    auto r = post("/me/online-prefs", "{\"defaultVisibility\":" + json::quote(visibility_key(visibility_index(p.default_visibility))) + "," +
                                          prefs_settings_json(p.settings) + "}");
    r.method = "PUT";
    return r;
}

std::optional<ServerStatus> parse_status(const HttpResponse& response) {
    const auto v = body_of(response);
    if (!v) return std::nullopt;
    ServerStatus s;
    const auto& client = (*v)["client"];
    s.current_protocol = int(client["currentProtocol"].i64().value_or(0));
    s.minimum_protocol = int(client["minimumProtocol"].i64().value_or(0));
    s.current_version = client["currentVersion"].str().value_or("");
    s.minimum_version = client["minimumVersion"].str().value_or("");
    if (const auto registration = (*v)["registration"].str()) s.registration_open = *registration == "open";
    s.maintenance = (*v)["maintenance"].flag().value_or(false);
    s.motd = (*v)["motd"].str().value_or("");
    if (const auto port = (*v)["relay"]["port"].i64(); port && *port > 0 && *port < 65536) s.relay_port = int(*port);
    return s;
}

std::optional<Login> parse_login(const HttpResponse& response) {
    const auto v = body_of(response);
    if (!v) return std::nullopt;
    const auto token = (*v)["token"].str();
    if (!token || token->empty()) return std::nullopt;
    Login l;
    l.token = *token;
    const auto& account = (*v)["account"];
    l.account = account["username"].str().value_or(account.str().value_or(""));
    return l;
}

std::optional<WorldEntry> parse_world_entry(const HttpResponse& response) {
    const auto v = body_of(response);
    if (!v) return std::nullopt;
    WorldEntry e;
    e.ticket = (*v)["relayTicket"].str().value_or((*v)["ticket"].str().value_or(""));
    if (e.ticket.empty()) return std::nullopt;
    e.relay_host = (*v)["relay"]["host"].str().value_or("");
    if (const auto port = (*v)["relay"]["port"].i64(); port && *port > 0 && *port < 65536) e.relay_port = int(*port);
    e.protocol = int((*v)["protocol"].i64().value_or(0));
    e.role = (*v)["role"].str().value_or("player");
    e.relay_role = (*v)["relayRole"].str().value_or("member");
    if (const auto box = (*v)["box"].i64(); box && *box >= 1 && *box <= 4) e.box = int(*box);
    e.character = std::max<std::int64_t>(0, (*v)["character"].i64().value_or(0));
    e.prefs = prefs_of((*v)["prefs"], (*v)["settings"]);
    const auto& run = (*v)["characterRun"];
    if (e.protocol >= 64 || run.kind == json::Value::Kind::object) {
        auto seed = run["seed"].u64(), rules = run["rules"].u64(), options = run["options"].u64();
        if (!seed || *seed > 0x7fffffffu || !rules || *rules > 255 || !options || *options > 0xffffffffu) return std::nullopt;
        e.run = {std::uint32_t(*seed), std::uint8_t(*rules), std::uint32_t(*options)};
        if (!wire::valid_run(e.run, true) || (e.run.active() && !e.character)) return std::nullopt;
    }
    return e;
}

std::optional<WorldCounts> parse_world_counts(const HttpResponse& response) {
    const auto v = body_of(response);
    if (!v) return std::nullopt;
    WorldCounts c;
    c.players = int((*v)["players"].i64().value_or((*v)["playersOnline"].i64().value_or(0)));
    c.instances = int((*v)["instances"].i64().value_or(0));
    return c;
}

std::optional<Friends> parse_friends(const HttpResponse& response) {
    const auto v = body_of(response);
    if (!v || (*v)["friends"].kind != json::Value::Kind::array) return std::nullopt;
    Friends list;
    for (const auto& row : (*v)["friends"].items) {
        const auto name = row["username"].str();
        if (!name || !chat::user_name(*name)) return std::nullopt;
        const auto& presence = row["presence"];
        const auto online = presence["online"].flag();
        Friend player{*name, online ? "Offline" : "Status unavailable", online.value_or(false)};
        if (player.online) {
            ++list.online;
            player.status = presence["status"].str().value_or("Online");
            if (const auto stage = presence["stage"].str(); stage && !stage->empty()) player.status += " - " + *stage;
        }
        list.players.push_back(std::move(player));
    }
    // Preserve the server's alphabetical order within each group.
    std::stable_partition(list.players.begin(), list.players.end(), [](const Friend& f) { return f.online; });
    const auto requests = [](const json::Value& rows, std::vector<std::string>& names) {
        if (!rows.is_null() && rows.kind != json::Value::Kind::array) return false;
        for (const auto& row : rows.items) {
            const auto name = row["username"].str();
            if (!name || !chat::user_name(*name)) return false;
            names.push_back(*name);
        }
        return true;
    };
    if (!requests((*v)["requestsIn"], list.incoming) || !requests((*v)["requestsOut"], list.outgoing)) return std::nullopt;
    return list;
}

std::optional<int> parse_friends_online(const HttpResponse& response) {
    if (const auto list = parse_friends(response)) return list->online;
    return std::nullopt;
}

std::string friend_action_message(FriendAction action, const HttpResponse& response) {
    switch (action) {
    case FriendAction::send:
        // Crossing requests immediately create a friendship. A hidden block
        // has exactly the same reply as a normal outgoing request.
        if (const auto v = body_of(response); v && (*v)["result"].str() == "friends") return "You are now friends.";
        return "Friend request sent.";
    case FriendAction::accept: return "You are now friends.";
    case FriendAction::decline: return "Friend request declined.";
    case FriendAction::cancel: return "Friend request cancelled.";
    case FriendAction::remove: return "Friend removed.";
    }
    return {};
}

std::string welcome_text(const std::string& name, std::optional<int> players, std::optional<int> friends_online) {
    std::string text = "Welcome back, " + name + ".";
    if (players) {
        text += " " + std::to_string(*players) + (*players == 1 ? " player" : " players") + " online";
        if (friends_online && *friends_online > 0)
            text += ", " + std::to_string(*friends_online) + (*friends_online == 1 ? " friend" : " friends");
        text += ".";
    } else if (friends_online && *friends_online > 0) {
        text += " " + std::to_string(*friends_online) + (*friends_online == 1 ? " friend" : " friends") + " online.";
    }
    return text;
}

std::optional<OnlinePrefs> parse_online_prefs(const HttpResponse& response) {
    const auto v = body_of(response);
    if (!v) return std::nullopt;
    return prefs_of(*v, *v);
}

bool opened(const WorldEntry& entry, int box, std::int64_t character) {
    return entry.box == box && (!character || entry.character == character);
}

std::optional<std::string> parse_ticket(const HttpResponse& response) {
    const auto v = body_of(response);
    if (!v) return std::nullopt;
    auto t = (*v)["relayTicket"].str();
    if (!t || t->empty()) t = (*v)["ticket"].str();
    if (!t || t->empty()) return std::nullopt;
    return t;
}

std::string other_protocol_text(int protocol) {
    return "The server runs another version of the game's online protocol (this game's is " + std::to_string(protocol) + "): the game or the server needs an update.";
}

std::string problem_text(const HttpResponse& response) {
    if (response.status == 0) return response.error.empty() ? std::string("no answer from the server") : response.error;
    if (const auto v = json::parse(response.body)) {
        for (const char* key : {"detail", "title", "code"})
            if (const auto text = (*v)[key].str(); text && !text->empty()) return *text;
    }
    return "HTTP " + std::to_string(response.status);
}

std::optional<std::string> reconnect_refused(const HttpResponse& response) {
    if (response.status == 401) return "Your login has ended. Log in again.";
    if (response.status != 403 && response.status != 409 && response.status != 426) return std::nullopt;
    // (Only with the server's own problem code: a proxy or a filter on the way answers 403 too, and that passes.)
    const auto v = json::parse(response.body);
    if (!v) return std::nullopt;
    const auto code = (*v)["code"].str();
    if (!code || code->empty()) return std::nullopt;
    return problem_text(response);
}

} // namespace dw4::game::online::api
