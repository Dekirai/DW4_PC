#include "lobby.hpp"
#include "dw4/engine/difficulty.hpp"
#include "dw4/engine/randomizer_options.hpp"

#include "character.hpp"
#include "character_texts.hpp"
#include "token_store.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <charconv>
#include <fstream>
#include <future>
#include <system_error>
#include <thread>

namespace dw4::game::online {

namespace {

class WorkerQueue final : public HttpQueue {
public:
    WorkerQueue(ServerEndpoint endpoint, std::string user_agent) : agent_(std::move(user_agent)), worker_(std::move(endpoint), agent_) {}
    void set_token(std::string token) override { worker_.set_token(std::move(token)); }
    std::uint64_t submit(HttpRequest request) override {
#ifdef _WIN32
        // A system proxy or TLS call can outlive WinHTTP's individual timeouts.
        // Only the anonymous GET may use a separate session. Account operations
        // stay ordered on worker_, even if an old status check never returns.
        if (request.path == "/status" && request.method == "GET" && !request.authorized && request.body.empty() &&
            request.headers.empty()) {
            const auto id = next_probe_++;
            for (auto& probe : probes_) {
                if (probe.result.valid()) continue;
                // No reference to the lobby, its token or the game's lifetime.
                // Unlike std::async, dropping this future never joins a blocked call.
                std::packaged_task<HttpResponse()> task([ep = worker_.endpoint(), agent = agent_] {
                    HttpWorker transport(ep, agent);
                    return transport.wait(transport.submit(api::status_request()));
                });
                probe.id = id;
                probe.result = task.get_future();
                try {
                    std::thread(std::move(task)).detach();
                } catch (const std::system_error&) {
                    probe.result = {};
                    refused_ = id;
                }
                return id;
            }
            refused_ = id;
            return id;
        }
#endif
        return worker_.submit(std::move(request));
    }
    std::optional<std::pair<std::uint64_t, HttpResponse>> poll() override {
#ifdef _WIN32
        if (refused_) {
            HttpResponse unavailable;
            unavailable.error = "status worker unavailable";
            return std::pair{std::exchange(refused_, 0), std::move(unavailable)};
        }
        for (auto& probe : probes_) {
            if (!probe.result.valid() || probe.result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
            try {
                return std::pair{probe.id, probe.result.get()};
            } catch (const std::exception&) {
                return std::pair{probe.id, HttpResponse{}};
            }
        }
#endif
        return worker_.poll();
    }

private:
    std::string agent_;
    HttpWorker worker_;
#ifdef _WIN32
    struct Probe {
        std::uint64_t id{};
        std::future<HttpResponse> result;
    };
    std::array<Probe, 2> probes_;
    std::uint64_t next_probe_ = std::uint64_t{1} << 63, refused_{};
#endif
};

constexpr const char* kAccountFile = "account.txt"; // the remembered account's name (the token beside it is DPAPI)

std::string read_account(const std::filesystem::path& folder) {
    std::ifstream in(folder / kAccountFile);
    std::string name;
    std::getline(in, name);
    while (!name.empty() && (name.back() == '\r' || name.back() == ' ')) name.pop_back();
    return name;
}

void write_account(const std::filesystem::path& folder, const std::string& account) {
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    const auto temp = folder / (std::string(kAccountFile) + ".tmp");
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << account << '\n';
        if (!out) return;
    }
    std::filesystem::rename(temp, folder / kAccountFile, error);
}

void remove_account(const std::filesystem::path& folder) {
    std::error_code error;
    std::filesystem::remove(folder / kAccountFile, error);
}

bool is_root(Screen screen) { return screen == Screen::welcome || screen == Screen::home || screen == Screen::playing; }

std::string lower(std::string text) {
    for (auto& c : text)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return text;
}

struct ScreenName {
    Screen screen;
    const char* name;
};
constexpr ScreenName kScreens[] = {
    {Screen::welcome, "welcome"},   {Screen::login, "login"},       {Screen::register_account, "register"},
    {Screen::registered, "registered"}, {Screen::recover, "recover"}, {Screen::recovered, "recovered"},
    {Screen::account, "account"},   {Screen::change_password, "password"}, {Screen::reset_character, "reset"}, {Screen::home, "home"},
    {Screen::settings, "settings"}, {Screen::confirm, "confirm"},   {Screen::starting, "starting"}, {Screen::playing, "playing"},
    {Screen::friends, "friends"}, {Screen::quests, "quests"}, {Screen::characters, "characters"},
    {Screen::new_mode, "new-mode"}, {Screen::create_character, "create-character"},
    {Screen::erase_character, "erase"}, {Screen::bring_back, "bring-back"},
    {Screen::appearance, "appearance"},
};

} // namespace

std::unique_ptr<HttpQueue> worker_queue(ServerEndpoint endpoint, std::string user_agent) {
    return std::make_unique<WorkerQueue>(std::move(endpoint), std::move(user_agent));
}

const char* screen_name(Screen screen) {
    for (const auto& s : kScreens)
        if (s.screen == screen) return s.name;
    return "?";
}

std::string tidy_reason(const std::string& reason) {
    const auto open = reason.find(" (");
    if (open == std::string::npos || reason.size() < open + 4 || reason.compare(reason.size() - 2, 2, ").") != 0) return reason;
    auto head = reason.substr(0, open);
    auto inner = reason.substr(open + 2, reason.size() - open - 4);
    const auto bare = [](std::string text) {
        while (!text.empty() && (text.back() == '.' || text.back() == ' ')) text.pop_back();
        return text;
    };
    if (bare(head) == bare(inner)) return bare(head) + ".";
    return reason;
}

const char* gate_name(Gate gate) {
    switch (gate) {
    case Gate::unknown: return "unknown";
    case Gate::checking: return "checking";
    case Gate::open: return "open";
    case Gate::unreachable: return "unreachable";
    case Gate::maintenance: return "maintenance";
    case Gate::outdated: return "outdated";
    case Gate::not_set_up: return "not_set_up";
    }
    return "?";
}

std::optional<Screen> screen_from_name(const std::string& name) {
    for (const auto& s : kScreens)
        if (name == s.name) return s.screen;
    return std::nullopt;
}

OnlineLobby::OnlineLobby(std::unique_ptr<HttpQueue> http, LobbyConfig config) : http_(std::move(http)), config_(std::move(config)) {
    remembers_login_ = !read_account(config_.folder).empty();
}

bool OnlineLobby::busy() const {
    return std::any_of(inflight_.begin(), inflight_.end(), [](const Pending& p) { return p.foreground; });
}

bool OnlineLobby::in_flight(Call call) const {
    return std::any_of(inflight_.begin(), inflight_.end(), [&](const Pending& p) { return p.call == call; });
}

void OnlineLobby::send(Call call, HttpRequest request, std::string busy_text) {
    Pending p;
    p.call = call;
    p.foreground = !busy_text.empty();
    if (p.foreground) busy_text_ = std::move(busy_text);
    p.id = http_->submit(std::move(request));
    inflight_.push_back(p);
}

void OnlineLobby::set_screen(Screen screen) {
    if (screen != Screen::friends) hide_mail();
    if (screen != Screen::appearance) {
        std::erase_if(inflight_, [](const Pending& p) { return p.call == Call::get_look || p.call == Call::put_look; });
        appearance_.reset();
    }
    if (is_root(screen)) history_.clear();
    screen_ = screen;
}

void OnlineLobby::go(Screen screen) {
    if (screen == screen_) return;
    if (test_account() && (screen == Screen::quests || screen == Screen::friends)) return;
    if (screen == Screen::appearance) {
        if (test_account() || !logged_in() || busy()) return;
        send(Call::get_look, api::look_request(), "Loading your look...");
    }
    if (screen == Screen::quests) {
        if (!logged_in()) return;
        refresh_quests();
    }
    if (screen == Screen::friends) {
        if (!logged_in()) return;
        refresh_friends();
    }
    if (screen == Screen::characters) {
        if (!shows_boxes() || in_world()) return;
        refresh_characters();
    }
    if (!is_root(screen) && screen_ != Screen::starting && screen_ != Screen::confirm) history_.push_back(screen_);
    set_screen(screen);
    error_.clear();
    info_text_.clear();
}

Screen OnlineLobby::root() const { return in_world() ? Screen::playing : logged_in() ? Screen::home : Screen::welcome; }

void OnlineLobby::back() {
    error_.clear();
    info_text_.clear();
    if (screen_ == Screen::confirm || screen_ == Screen::new_mode) start_ = false;
    while (!history_.empty()) {
        const Screen previous = history_.back();
        history_.pop_back();
        // (Screens that no longer fit: the account ones after a logout, the
        // home screen once the world session runs.)
        const bool fits = logged_in() ? previous != Screen::welcome && previous != Screen::login && previous != Screen::register_account
                                      : previous == Screen::welcome || previous == Screen::login || previous == Screen::register_account ||
                                            previous == Screen::recover;
        if (fits && !(in_world() && previous == Screen::home)) {
            set_screen(previous);
            return;
        }
    }
    set_screen(root());
}

bool OnlineLobby::can_back() const { return screen_ != root() && screen_ != Screen::starting; }

void OnlineLobby::open() {
    opened_ = true;
    error_.clear();
    if (config_.not_set_up) {
        gate_ = Gate::not_set_up;
        return;
    }
    if (in_flight(Call::status)) return;
    checking_since_ = -1;
    status_retry_ = false;
    status_error_.clear();
    gate_ = Gate::checking;
    send(Call::status, api::status_request());
}

std::string OnlineLobby::gate_text() const {
    switch (gate_) {
    case Gate::unknown:
    case Gate::open: return {};
    case Gate::checking: return status_retry_ ? "Connecting to the server... (2/2)" : "Connecting to the server...";
    case Gate::unreachable: return status_error_.empty() ? "The server does not answer. Check the connection and try again." : status_error_;
    case Gate::maintenance: return "The server is in maintenance." + (status_.motd.empty() ? std::string() : " " + status_.motd);
    case Gate::outdated: {
        std::string text = "Update required: the server needs a newer version of the game";
        if (!status_.minimum_version.empty()) text += " (" + status_.minimum_version + " or newer)";
        return text + "; this is " + config_.client_version + ".";
    }
    case Gate::not_set_up: return "Online play is not available in this build yet: the server's certificate is not set up.";
    }
    return {};
}

bool OnlineLobby::newer_version() const {
    if (status_.current_protocol > config_.protocol) return true;
    return !status_.current_version.empty() && !api::version_at_least(config_.client_version, status_.current_version);
}

int OnlineLobby::max_difficulty() const {
    if (test_account()) return engine::kUltimate;
    return character_ ? api::unlocked_difficulty(*character_) : 0;
}

int OnlineLobby::chosen_box() const {
    if (!characters_) return pick_ ? pick_ : 1;
    using characters_api::BoxState;
    const auto first = [&](auto&& fits) {
        for (const auto& b : characters_->boxes)
            if (!b.locked && fits(b)) return b.box;
        return 0;
    };
    if (pick_) return pick_;
    if (const int last = first([&](const auto& b) { return b.box == characters_->last_box && b.state != BoxState::empty; })) return last;
    if (const int living = first([](const auto& b) { return b.state == BoxState::living; })) return living;
    if (const int taken = first([](const auto& b) { return b.state == BoxState::taken; })) return taken;
    return 1;
}

void OnlineLobby::choose() {
    character_.reset();
    if (!characters_) return;
    const auto& box = characters_->boxes[std::size_t(chosen_box() - 1)];
    api::CharacterInfo c;
    if (box.state == characters_api::BoxState::living) {
        c.exists = true;
        c.name = characters_api::plain_name(box.name);
        c.digimon = characters_api::form_text(box);
        c.level = characters_api::shown_level(box);
        c.clears = box.clears;
        c.randomizer = box.preset != characters_api::Preset::normal;
        c.play_seconds = box.play_seconds;
        c.revision = std::uint32_t(box.revision);
    }
    character_ = std::move(c);
}

void OnlineLobby::use_characters(characters_api::List list) {
    characters_ = std::move(list);
    characters_error_.clear();
    if (pick_) {
        const auto& box = characters_->boxes[std::size_t(pick_ - 1)];
        if (box.locked || box.character != pick_character_) pick_ = 0;
    }
    choose();
}

void OnlineLobby::choose_box(int box) {
    if (!characters_ || in_world() || box < 1 || box > characters_api::kBoxes) return;
    const auto& b = characters_->boxes[std::size_t(box - 1)];
    if (b.locked || b.state == characters_api::BoxState::empty) return;
    pick_ = box;
    pick_character_ = b.character;
    choose();
}

std::string OnlineLobby::play_label() const {
    const std::string box = " (Box " + std::to_string(chosen_box()) + ")";
    if (!character_) return "Play" + box;
    if (!character_->exists) return "Play: new character" + box;
    // (The list names the record's model; a player reads the form's name. Whoever plays the extra form is that one, at its level.)
    return "Play: " + (character_->digimon.empty() ? std::string("your character") : character_->digimon) + " Lv " + std::to_string(character_->level) + box;
}

std::string OnlineLobby::no_character_text() const {
    const int box = chosen_box();
    if (shows_boxes() && characters_->boxes[std::size_t(box - 1)].state == characters_api::BoxState::taken)
        return "Box " + std::to_string(box) + ": a new character, not started yet.";
    return "No online character yet: your first online game starts a new one at level 1 (your local save stays as it is).";
}

void OnlineLobby::update(double now, bool shown, bool wrist_mail_open) {
    now_ = now;
    // A reply belongs to exactly one surface. Closing that view also
    // drops the request id, even if another account screen is visible.
    const bool can_show_mail = wrist_mail_ ? wrist_mail_open : shown && screen_ == Screen::friends;
    if (!mail_preview_.empty() && (!can_show_mail || now >= mail_until_ || gate_ != Gate::open)) hide_mail();
    while (auto done = http_->poll()) {
        const auto found = std::find_if(inflight_.begin(), inflight_.end(), [&](const Pending& p) { return p.id == done->first; });
        if (found == inflight_.end()) continue;
        const Pending call = *found;
        inflight_.erase(found);
        handle(call, done->second);
    }
    if (gate_ == Gate::checking) {
        if (checking_since_ < 0) checking_since_ = now;
        if (now - checking_since_ >= 12.0) {
            // Forget this id before the retry. A late reply cannot close an
            // already open lobby or trigger a second remembered login.
            std::erase_if(inflight_, [](const Pending& p) { return p.call == Call::status; });
            if (shown && !status_retry_) {
                status_retry_ = true;
                checking_since_ = now;
                send(Call::status, api::status_request());
            } else {
                gate_ = Gate::unreachable;
                status_error_ = "Server check timed out. Try again.";
            }
        }
    }
    if (!busy()) busy_text_.clear();
    if (!shown || gate_ != Gate::open) return;
    if (screen_ == Screen::quests && now - quests_at_ >= 10.0) refresh_quests();
    if (screen_ == Screen::friends && ((!friends_ && friends_error_.empty()) || now - friends_at_ >= 10.0))
        refresh_friends();
    // (The home page has no "Your characters" without a list: one that failed after the login is asked again there, too.)
    if ((screen_ == Screen::characters || (screen_ == Screen::home && !characters_)) && now - characters_at_ >= 10.0) refresh_characters();
    if ((screen_ == Screen::home || screen_ == Screen::playing) && !in_flight(Call::world) && now - counts_at_ >= config_.world_interval) refresh_world();
}

bool OnlineLobby::handle_common(const HttpResponse& response, bool authorized) {
    if (response.status == 426) {
        gate_ = Gate::outdated;
        error_.clear();
        return true;
    }
    if (authorized && response.status == 401) {
        become_logged_out("Your login has ended. Log in again.");
        return true;
    }
    if (response.status == 403 && api::problem_of(response).code == "password_change_required") {
        set_screen(Screen::change_password);
        error_ = "Change the temporary password first.";
        return true;
    }
    return false;
}

void OnlineLobby::handle(const Pending& pending, const HttpResponse& response) {
    const auto problem = [&] { return api::problem_of(response).text; };
    switch (pending.call) {
    case Call::status: {
        const auto status = api::parse_status(response);
        if (!status) {
            gate_ = Gate::unreachable;
            if (response.pin_mismatch) status_error_ = "The server certificate did not match. Check for a game update.";
            else if (response.error == "status worker unavailable")
                status_error_ = "Windows could not start another server check. Restart the game and try again.";
            return;
        }
        status_ = *status;
        if (status_.maintenance) gate_ = Gate::maintenance;
        else if (status_.minimum_protocol > config_.protocol || !api::version_at_least(config_.client_version, status_.minimum_version))
            gate_ = Gate::outdated;
        else gate_ = Gate::open;
        if (gate_ != Gate::open) return;
        if (logged_in()) {
            refresh_account();
            return;
        }
        // The remembered login: the token of the last account, checked with GET /me.
        const auto account = read_account(config_.folder);
        if (account.empty()) return;
        if (const auto token = load_token(config_.folder, config_.server_key, account)) {
            token_ = *token;
            account_ = account;
            remembered_ = true;
            http_->set_token(token_);
            send(Call::me, api::me_request(), "Logging in as " + account + "...");
        } else {
            remove_account(config_.folder);
        }
        return;
    }
    case Call::me: {
        if (const auto info = api::parse_account(response)) {
            info_ = info;
            account_ = info->name;
            if (screen_ == Screen::welcome) set_screen(Screen::home);
            if (info->must_change_password) {
                set_screen(Screen::change_password);
                error_ = "Change the temporary password first.";
            }
            refresh_characters();
            refresh_prefs();
            return;
        }
        if (response.status == 401 || response.status == 403) {
            // A refused token is forgotten; a network error keeps it.
            become_logged_out(remembered_ ? "The remembered login has ended. Log in again." : "Your login has ended. Log in again.");
            return;
        }
        if (response.status == 0) gate_ = Gate::unreachable;
        return;
    }
    case Call::characters: {
        characters_at_ = now_;
        if (handle_common(response, true)) {
            start_ = false;
            return;
        }
        if (auto list = characters_api::parse_list(response)) use_characters(std::move(*list));
        else characters_error_ = characters_api::list_failed_text(response, config_.protocol);
        // (Play before the list was here waits for it.)
        if (start_ && screen_ == Screen::starting && !in_flight(Call::characters) && !in_flight(Call::take) && !in_flight(Call::enter)) {
            if (characters_) start_request();
            else start_failed(characters_error_);
        }
        return;
    }
    case Call::take: {
        if (handle_common(response, true)) {
            start_ = false;
            return;
        }
        const auto box = characters_api::parse_box(response);
        const auto expected = preset_ == characters_api::Preset::custom ? characters_api::preset_for(creation_flags()) : preset_;
        if (!box || !characters_ || box->character == 0 || box->box != start_box_ || box->preset != expected || box->locked ||
            (expected == characters_api::Preset::custom && box->custom_flags != creation_flags())) {
            start_failed({});
            refused_character(response);
            return;
        }
        // (0: whatever an unsent save of box 1 is, it is not this one's.)
        const auto first = box->box == 1 ? 0 : characters_->boxes[0].character;
        auto list = *characters_;
        list.boxes[std::size_t(box->box - 1)] = *box;
        use_characters(std::move(list));
        choose_box(box->box);
        start_request();
        asked_first_ = first;
        return;
    }
    case Call::give_back: {
        if (handle_common(response, true)) return;
        if (!response.ok()) refused_character(response);
        else info_text_ = "The box is empty again.";
        refresh_characters();
        return;
    }
    case Call::erase: {
        if (handle_common(response, true)) return;
        using characters_api::Refusal;
        const auto ended = characters_api::parse_ended(response);
        if (!response.ok()) {
            refused_character(response);
            const auto why = characters_api::refusal(response);
            if ((why != Refusal::replaced && why != Refusal::box_empty) || screen_ != Screen::erase_character) return;
            const auto text = error_;
            back(); // (nobody left to erase)
            error_ = text;
            return;
        }
        if (screen_ == Screen::erase_character) back();
        info_text_ = characters_api::form_text(to_erase_) + " was erased (box " + std::to_string(to_erase_.box) + ").";
        if (ended && !ended->until.empty()) info_text_ += " You can bring it back until " + characters_api::date_text(ended->until) + ".";
        if (characters_) {
            auto list = *characters_;
            auto& box = list.boxes[std::size_t(to_erase_.box - 1)];
            const bool locked = box.locked;
            box = {};
            box.box = to_erase_.box;
            box.locked = locked;
            if (ended) list.ended.insert(list.ended.begin(), *ended);
            use_characters(std::move(list));
        }
        refresh_characters();
        return;
    }
    case Call::bring_back: {
        if (handle_common(response, true)) return;
        const auto box = characters_api::parse_box(response);
        if (!response.ok()) {
            refused_character(response);
            return;
        }
        if (screen_ == Screen::bring_back) back();
        info_text_ = characters_api::form_text(to_bring_back_.digimon) + " is back in box " + std::to_string(to_bring_back_.box) + ".";
        if (characters_ && box) {
            auto list = *characters_;
            list.boxes[std::size_t(box->box - 1)] = *box;
            std::erase_if(list.ended, [&](const auto& e) { return e.character == box->character; });
            use_characters(std::move(list));
        }
        refresh_characters();
        return;
    }
    case Call::login: {
        if (handle_common(response, false)) return;
        const auto login = api::parse_login(response);
        if (!login) {
            error_ = problem();
            return;
        }
        become_logged_in(login->account.empty() ? login_name_ : login->account, login->token, remember_wanted_);
        set_screen(Screen::home);
        return;
    }
    case Call::register_account: {
        if (handle_common(response, false)) return;
        const auto r = api::parse_registered(response);
        if (!r) {
            error_ = problem();
            return;
        }
        become_logged_in(r->account.empty() ? login_name_ : r->account, r->token, remember_wanted_);
        recovery_code_ = r->recovery_code;
        set_screen(Screen::registered);
        return;
    }
    case Call::recover: {
        const auto code = api::parse_recovery_code(response);
        if (!code) {
            error_ = problem();
            return;
        }
        recovery_code_ = *code;
        set_screen(Screen::recovered);
        return;
    }
    case Call::logout:
    case Call::logout_all:
        // (Whatever the answer: the token is gone here.)
        become_logged_out(pending.call == Call::logout_all && response.ok() ? "Logged out on every device." : "Logged out.");
        return;
    case Call::change_password:
        if (handle_common(response, true)) return;
        if (!response.ok()) {
            error_ = problem();
            return;
        }
        if (info_) info_->must_change_password = false;
        set_screen(Screen::account);
        history_.clear();
        info_text_ = "Password changed. Your other devices are logged out.";
        return;
    case Call::reset_character:
        if (handle_common(response, true)) return;
        if (!response.ok() && response.status != 404) {
            error_ = problem();
            return;
        }
        set_screen(Screen::account);
        history_.clear();
        info_text_ = "The online character was reset. Your next online game starts a new one at level 1, with a new story.";
        character_.reset();
        characters_.reset();
        pick_ = 0;
        refresh_characters();
        return;
    case Call::world: {
        counts_at_ = now_;
        if (const auto counts = api::parse_world_counts(response)) {
            counts_ = counts;
            ++counts_serial_;
        }
        return;
    }
    case Call::quests:
        quests_at_ = now_;
        if (screen_ == Screen::quests && handle_common(response, true)) return;
        quests_ = api::parse_quests(response);
        quest_error_ = quests_ ? "" : "Could not load quests. Try again shortly.";
        return;
    case Call::mail: {
        if ((!wrist_mail_ && screen_ != Screen::friends) || !logged_in() || test_account() ||
            (!wrist_mail_ && handle_common(response, true))) {
            hide_mail();
            return;
        }
        auto notes = api::parse_mail(response);
        if (!notes) mail_preview_ = {"Could not load private mail. Try again later."};
        else if (notes->empty()) mail_preview_ = {"No recent mail."};
        else mail_preview_ = std::move(*notes);
        return;
    }
    case Call::friends:
        // The welcome and the friends page share one rate-limited request.
        friends_at_ = now_;
        if (screen_ == Screen::friends && handle_common(response, true)) return;
        friends_ = api::parse_friends(response);
        friends_online_.reset();
        if (friends_) {
            friends_online_ = friends_->online;
            friends_error_.clear();
        } else {
            // Do not keep old locations after a refused refresh.
            friends_error_ = response.ok() ? "Could not read the friends list." : problem();
        }
        return;
    case Call::friend_action:
        if (handle_common(response, true)) return;
        if (screen_ == Screen::friends) {
            if (response.ok()) info_text_ = api::friend_action_message(friend_action_, response);
            else error_ = problem();
        }
        // The site can also have changed the relation. Only the server
        // knows whether a request crossed one already on its way.
        friends_.reset();
        friends_online_.reset();
        friends_error_.clear();
        return;
    case Call::get_look:
    case Call::put_look:
        if (screen_ != Screen::appearance || handle_common(response, true)) return;
        if (response.status == 403) {
            appearance_.reset();
            error_ = "Check your booster or staff access, then reopen this page.";
        } else if (pending.call == Call::get_look) {
            appearance_ = api::parse_look(response);
            if (!appearance_) error_ = "Could not load your look. Try again later.";
        } else if (response.status == 204) {
            info_text_ = "Look saved. Allow up to ten seconds for the change.";
        } else error_ = "Could not save your look. Check your choices and try again later.";
        return;
    case Call::prefs:
        if (handle_common(response, true)) return;
        if (const auto prefs = api::parse_online_prefs(response)) prefs_ = prefs;
        return;
    case Call::put_prefs: {
        if (handle_common(response, true)) return;
        const auto prefs = api::parse_online_prefs(response);
        if (!response.ok()) {
            error_ = problem();
            return;
        }
        if (prefs) prefs_ = prefs;
        set_screen(root());
        history_.clear();
        info_text_ = "Settings saved. They count from your next Play.";
        return;
    }
    case Call::enter: {
        if (handle_common(response, true)) {
            start_ = false;
            return;
        }
        const auto entry = api::parse_world_entry(response);
        if (!entry) {
            const auto p = api::problem_of(response);
            start_failed(p.code == "account_inactive" ? "Your account can't play online right now." : p.text);
            if (characters_api::refusal(response) != characters_api::Refusal::none) refresh_characters();
            return;
        }
        if (!api::opened(*entry, asked_box_, asked_character_)) {
            send(Call::leave, api::world_leave_request());
            start_failed(entry->box && entry->box != asked_box_
                             ? "The server opened box " + std::to_string(entry->box) + " instead of box " + std::to_string(asked_box_) + ". Press Play again."
                             : "The server opened another character. Press Play again.");
            refresh_characters();
            return;
        }
        start_ = false;
        ready_ = LobbyWorld{*entry, account_, token_, entry->relay_port ? entry->relay_port : status_.relay_port, shows_boxes(), asked_first_};
        prefs_ = entry->prefs;
        if (prefs_) prefs_->last_box = asked_box_;
        if (characters_) {
            // (After the visit Play goes on with the box that was played.)
            characters_->last_box = asked_box_;
            pick_ = 0;
            choose();
        }
        busy_text_ = "Entering the server...";
        return;
    }
    case Call::leave: return;
    }
}

void OnlineLobby::become_logged_in(const std::string& account, const std::string& token, bool remember) {
    account_ = account;
    token_ = token;
    http_->set_token(token_);
    info_.reset();
    character_.reset();
    characters_.reset();
    pick_ = 0;
    if (remember && save_token(config_.folder, config_.server_key, account_, token_)) {
        write_account(config_.folder, account_);
        remembered_ = true;
    } else {
        // Not remembered: no token of this account stays on disk.
        forget_token(config_.folder, account_);
        if (lower(read_account(config_.folder)) == lower(account_)) remove_account(config_.folder);
        remembered_ = false;
    }
    remembers_login_ = remembered_;
    send(Call::me, api::me_request());
}

void OnlineLobby::become_logged_out(const std::string& why) {
    if (!account_.empty() && remembered_) {
        forget_token(config_.folder, account_);
        remove_account(config_.folder);
    }
    std::erase_if(inflight_, [](const Pending& p) { return p.call == Call::quests; });
    quests_.reset();
    quest_error_.clear();
    quests_at_ = -1e9;
    // A reply from the previous account must never populate the new list.
    hide_mail();
    std::erase_if(inflight_, [](const Pending& p) { return p.call == Call::friends || p.call == Call::friend_action; });
    friends_.reset();
    friends_online_.reset();
    friends_error_.clear();
    friends_at_ = -1e9;
    std::erase_if(inflight_, [](const Pending& p) {
        return p.call == Call::characters || p.call == Call::take || p.call == Call::give_back || p.call == Call::erase || p.call == Call::bring_back;
    });
    characters_.reset();
    characters_error_.clear();
    characters_at_ = -1e9;
    pick_ = 0;
    to_erase_ = {};
    to_bring_back_ = {};
    token_.clear();
    http_->set_token({});
    remembered_ = false;
    remembers_login_ = !read_account(config_.folder).empty();
    info_.reset();
    character_.reset();
    prefs_.reset();
    start_ = false;
    ready_.reset();
    if (!in_world()) {
        set_screen(Screen::welcome);
        info_text_ = why;
    } else {
        error_ = why;
    }
    account_.clear();
}

void OnlineLobby::login(const std::string& user, const std::string& password, bool remember) {
    error_.clear();
    if (busy()) return;
    if (gate_ != Gate::open) {
        error_ = gate_text();
        return;
    }
    if (user.empty() || password.empty()) {
        error_ = "Enter your user name and password.";
        return;
    }
    login_name_ = user;
    remember_wanted_ = remember;
    send(Call::login, api::login_request(user, password, config_.client_version, config_.protocol), "Logging in...");
}

void OnlineLobby::register_account(const std::string& user, const std::string& password, const std::string& again, const std::string& email,
                                   bool remember) {
    error_.clear();
    if (busy()) return;
    if (gate_ != Gate::open) {
        error_ = gate_text();
        return;
    }
    if (!status_.registration_open) {
        error_ = "Registration is closed on this server.";
        return;
    }
    if (auto problem = api::check_user_name(user); !problem.empty()) {
        error_ = problem;
        return;
    }
    if (auto problem = api::check_password(password, user); !problem.empty()) {
        error_ = problem;
        return;
    }
    if (password != again) {
        error_ = "The two passwords differ.";
        return;
    }
    if (!email.empty() && (email.find('@') == std::string::npos || email.find('.') == std::string::npos)) {
        error_ = "That does not look like an e-mail address (it is optional).";
        return;
    }
    login_name_ = user;
    remember_wanted_ = remember;
    send(Call::register_account, api::register_request(user, password, email), "Creating the account...");
}

void OnlineLobby::acknowledge_code() {
    recovery_code_.clear();
    error_.clear();
    info_text_.clear();
    if (screen_ == Screen::registered) {
        set_screen(logged_in() ? Screen::home : Screen::welcome);
        if (logged_in()) refresh_world();
    } else if (screen_ == Screen::recovered) {
        set_screen(Screen::welcome);
        history_.push_back(Screen::welcome);
        screen_ = Screen::login;
        info_text_ = "Log in with the new password.";
    }
}

void OnlineLobby::recover(const std::string& user, const std::string& code, const std::string& password, const std::string& again) {
    error_.clear();
    if (busy()) return;
    if (gate_ != Gate::open) {
        error_ = gate_text();
        return;
    }
    if (user.empty() || code.empty()) {
        error_ = "Enter the user name and the recovery code.";
        return;
    }
    if (auto problem = api::check_password(password, user); !problem.empty()) {
        error_ = problem;
        return;
    }
    if (password != again) {
        error_ = "The two passwords differ.";
        return;
    }
    recover_name_ = user;
    send(Call::recover, api::recover_request(user, code, password), "Setting the new password...");
}

void OnlineLobby::logout() {
    if (busy() || !logged_in() || in_world()) return;
    send(Call::logout, api::logout_request(), "Logging out...");
}

void OnlineLobby::logout_everywhere() {
    if (busy() || !logged_in() || in_world()) return;
    send(Call::logout_all, api::logout_all_request(), "Logging out everywhere...");
}

void OnlineLobby::change_password(const std::string& current, const std::string& next, const std::string& again) {
    error_.clear();
    if (busy() || !logged_in()) return;
    if (current.empty()) {
        error_ = "Enter your current password.";
        return;
    }
    if (auto problem = api::check_password(next, account_); !problem.empty()) {
        error_ = problem;
        return;
    }
    if (next != again) {
        error_ = "The two passwords differ.";
        return;
    }
    send(Call::change_password, api::change_password_request(current, next), "Changing the password...");
}

void OnlineLobby::reset_character(const std::string& current_password) {
    error_.clear();
    if (busy() || !logged_in()) return;
    if (in_world()) {
        error_ = "Go offline first.";
        return;
    }
    if (current_password.empty()) {
        error_ = "Enter your password to confirm.";
        return;
    }
    send(Call::reset_character, character_api::reset_request(current_password), "Resetting the online character...");
}

void OnlineLobby::refused_character(const HttpResponse& response) {
    using characters_api::Refusal;
    const auto why = characters_api::refusal(response);
    error_ = api::problem_of(response).text;
    if (why == Refusal::too_many)
        if (const auto wait = characters_api::retry_after(response))
            error_ = "You made many new characters today. Try again in " + characters_api::time_played(wait + 59) + ".";
    if (why != Refusal::none && why != Refusal::name_mismatch) refresh_characters();
}

void OnlineLobby::refresh_characters() {
    if (gate_ != Gate::open || !logged_in() || in_flight(Call::characters)) return;
    characters_at_ = now_;
    send(Call::characters, characters_api::list_request());
}

void OnlineLobby::play_box(int box) {
    if (busy() || in_world() || !characters_ || box < 1 || box > characters_api::kBoxes || characters_->boxes[std::size_t(box - 1)].locked) return;
    choose_box(box);
    begin(box);
}

void OnlineLobby::give_back(int box) {
    error_.clear();
    info_text_.clear();
    if (busy() || in_world() || !characters_ || box < 1 || box > characters_api::kBoxes) return;
    const auto& b = characters_->boxes[std::size_t(box - 1)];
    if (b.state != characters_api::BoxState::taken) return;
    send(Call::give_back, characters_api::cancel_request(box, b.character), "Giving the box back...");
}

void OnlineLobby::open_erase(int box) {
    if (busy() || in_world() || !characters_ || box < 1 || box > characters_api::kBoxes) return;
    const auto& b = characters_->boxes[std::size_t(box - 1)];
    if (b.state != characters_api::BoxState::living) return;
    to_erase_ = b;
    go(Screen::erase_character);
}

void OnlineLobby::erase_character(const std::string& password, const std::string& typed_name) {
    error_.clear();
    if (busy() || !logged_in() || screen_ != Screen::erase_character) return;
    if (in_world()) error_ = "Go offline first.";
    else if (password.empty()) error_ = "Enter your password to confirm.";
    else if (!characters_api::confirms(typed_name, to_erase_.name))
        error_ = "Type " + characters_api::erase_word(to_erase_.name) + " to confirm.";
    if (!error_.empty()) return;
    send(Call::erase, characters_api::erase_request(to_erase_.box, to_erase_.character, typed_name, password), "Erasing the character...");
}

std::string OnlineLobby::bring_back_lock(const characters_api::Ended& ended) const {
    if (!characters_) return "Wait for your characters to load.";
    const auto& box = characters_->boxes[std::size_t(ended.box - 1)];
    if (box.state != characters_api::BoxState::empty) return "Box " + std::to_string(ended.box) + " is taken: it can only come back into its own box.";
    if (box.locked) return "Box " + std::to_string(ended.box) + " is closed at the moment.";
    return {};
}

void OnlineLobby::open_bring_back(std::int64_t character) {
    if (busy() || in_world() || !characters_) return;
    for (const auto& e : characters_->ended) {
        if (e.character != character) continue;
        to_bring_back_ = e;
        go(Screen::bring_back);
        return;
    }
}

void OnlineLobby::bring_back(const std::string& password) {
    error_.clear();
    if (busy() || !logged_in() || screen_ != Screen::bring_back) return;
    if (in_world()) error_ = "Go offline first.";
    else if (password.empty()) error_ = "Enter your password to confirm.";
    if (!error_.empty()) return;
    send(Call::bring_back, characters_api::bring_back_request(to_bring_back_.box, to_bring_back_.character, password), "Bringing the character back...");
}

void OnlineLobby::refresh_account() {
    if (!logged_in()) return;
    if (!in_flight(Call::me)) send(Call::me, api::me_request());
}

std::string OnlineLobby::friends_label() const {
    if (!friends_) return "Friends";
    std::string label = "Friends (" + std::to_string(friends_->online) + " online";
    if (const auto n = friends_->incoming.size()) label += ", " + std::to_string(n) + (n == 1 ? " request" : " requests");
    return label + ")";
}

bool OnlineLobby::friends_busy() const {
    return in_flight(Call::friends) || in_flight(Call::friend_action);
}

bool OnlineLobby::can_refresh_friends() const {
    // Default server limit: one GET per two seconds. Count from the reply
    // because a slow login or a save may have delayed the HTTP worker.
    return logged_in() && !friends_busy() && now_ - friends_at_ >= 2.1;
}

bool OnlineLobby::can_refresh_quests() const {
    return logged_in() && !in_flight(Call::quests) && now_ - quests_at_ >= 3.0;
}

void OnlineLobby::refresh_quests() {
    if (!can_refresh_quests()) return;
    quest_error_.clear();
    send(Call::quests, api::quests_request());
}

void OnlineLobby::hide_mail() {
    std::erase_if(inflight_, [](const Pending& p) { return p.call == Call::mail; });
    mail_preview_.clear();
    wrist_mail_ = false;
}

void OnlineLobby::toggle_mail(bool wrist) {
    if (!mail_preview_.empty()) return hide_mail();
    if ((!wrist && screen_ != Screen::friends) || !logged_in() || test_account() || gate_ != Gate::open || busy()) return;
    wrist_mail_ = wrist;
    mail_preview_ = {"Loading private mail..."};
    mail_until_ = now_ + 60.0;
    send(Call::mail, api::mail_request());
}

void OnlineLobby::refresh_friends() {
    if (!can_refresh_friends()) return;
    friends_error_.clear();
    send(Call::friends, api::friends_request());
}

bool OnlineLobby::friend_action(api::FriendAction action, const std::string& name) {
    if (screen_ != Screen::friends || !logged_in() || friends_busy() || busy()) return false;
    error_.clear();
    info_text_.clear();
    auto request = api::friend_action_request(action, name);
    if (!request) {
        error_ = "Enter a user name of 3 to 20 letters, digits, '_' or '-'.";
        return false;
    }
    if (lower(name) == lower(account_)) {
        error_ = "That is your own name.";
        return false;
    }
    hide_mail();
    friend_action_ = action;
    send(Call::friend_action, std::move(*request));
    return true;
}

void OnlineLobby::refresh_world() {
    if (gate_ != Gate::open || in_flight(Call::world)) return;
    counts_at_ = now_;
    send(Call::world, api::world_counts_request());
}

void OnlineLobby::choose_look(std::size_t group, int id) {
    if (busy() || !appearance_ || group >= look::groups.size() || !look::groups[group].allows(id, appearance_->staff)) return;
    appearance_->picks[group] = id;
    info_text_.clear();
    error_.clear();
}

void OnlineLobby::save_look() {
    if (screen_ != Screen::appearance || busy() || !logged_in() || !appearance_) return;
    auto request = api::put_look_request(*appearance_);
    if (!request) return;
    info_text_.clear();
    error_.clear();
    send(Call::put_look, std::move(*request), "Saving your look...");
}

void OnlineLobby::refresh_prefs() {
    if (!logged_in() || in_flight(Call::prefs)) return;
    send(Call::prefs, api::online_prefs_request());
}

void OnlineLobby::play() { begin(0); }

void OnlineLobby::begin(int box) {
    error_.clear();
    if (busy()) return;
    if (!can_play()) {
        error_ = !config_.refusal.empty() ? config_.refusal : gate_ != Gate::open ? gate_text() : "Log in first.";
        return;
    }
    if (in_world()) return;
    start_ = true;
    start_box_ = box;
    start_from_ = screen_ == Screen::characters ? Screen::characters : Screen::home;
    if (offline_game_) go(Screen::confirm);
    else start_request();
}

void OnlineLobby::save_settings(const api::OnlinePrefs& prefs) {
    error_.clear();
    if (busy() || !logged_in()) return;
    const auto& s = prefs.settings;
    if (s.camera_mode < 0 || s.camera_mode > 1 || s.light_mode < 0 || s.light_mode > 1 || s.rand_enemies < 0 || s.rand_enemies > 2 ||
        s.rand_zones < 0 || s.rand_zones > 2) {
        error_ = "A setting is out of range.";
        return;
    }
    send(Call::put_prefs, api::put_online_prefs_request(prefs), "Saving the settings...");
}

void OnlineLobby::confirm_start() {
    if (screen_ != Screen::confirm || !start_) return;
    start_request();
}

void OnlineLobby::cancel_start() {
    start_ = false;
    back();
}

void OnlineLobby::start_request() {
    if (!start_) return;
    set_screen(Screen::starting);
    error_.clear();
    info_text_.clear();
    if (!characters_) {
        send(Call::characters, characters_api::list_request(), "Entering the server...");
        return;
    }
    const auto& box = characters_->boxes[std::size_t((start_box_ ? start_box_ : chosen_box()) - 1)];
    if (box.locked) return start_failed("This box is closed at the moment.");
    if (box.state == characters_api::BoxState::empty) {
        // Even when only one box is open, choose the permanent rules before reserving it.
        start_box_ = box.box;
        preset_ = characters_api::Preset::normal;
        history_ = {start_from_};
        set_screen(Screen::new_mode);
        return;
    }
    asked_box_ = box.box;
    asked_character_ = box.character;
    asked_first_ = characters_->boxes[0].character;
    send(Call::enter, api::world_enter_request(box.box, config_.protocol, config_.data_hash, config_.client_version, box.character), "Entering the server...");
}

void OnlineLobby::choose_mode(characters_api::Preset preset) {
    if (!start_ || screen_ != Screen::new_mode || busy() || preset > characters_api::Preset::custom) return;
    preset_ = preset;
    custom_flags = 3;
    creation_seed.clear();
    go(Screen::create_character);
}

unsigned OnlineLobby::creation_flags() const {
    using characters_api::Preset;
    if (preset_ == Preset::custom) {
        if (const auto code = engine::randomizer::parse_code(creation_seed)) return code->flags;
        return custom_flags;
    }
    return preset_ == Preset::chaos ? 3u : preset_ == Preset::full ? 2u : 0u;
}

void OnlineLobby::set_creation_flag(unsigned mask, bool enabled) {
    if (preset_ != characters_api::Preset::custom || busy() || (mask & ~63u)) return;
    custom_flags = creation_flags();
    if (const auto code = engine::randomizer::parse_code(creation_seed)) creation_seed = std::to_string(code->seed);
    custom_flags = enabled ? custom_flags | mask : custom_flags & ~mask;
}

std::string OnlineLobby::creation_code() const {
    const int seed = selected_seed();
    return seed > 0 ? std::to_string(creation_flags()) + "-" + std::to_string(seed) : std::string{};
}

int OnlineLobby::selected_seed() const {
    if (preset_ == characters_api::Preset::normal || creation_seed.empty()) return 0;
    if (preset_ == characters_api::Preset::custom)
        if (const auto code = engine::randomizer::parse_code(creation_seed)) return int(code->seed);
    int value = 0;
    const auto end = creation_seed.data() + creation_seed.size();
    const auto [pos, error] = std::from_chars(creation_seed.data(), end, value);
    return error == std::errc{} && pos == end && value >= 0 ? value : -1;
}

void OnlineLobby::create_character() {
    if (!start_ || screen_ != Screen::create_character || busy() || !characters_ || !can_play() || in_world()) return;
    if (start_box_ < 1 || start_box_ > characters_api::kBoxes) return;
    const auto& box = characters_->boxes[std::size_t(start_box_ - 1)];
    if (box.locked || box.state != characters_api::BoxState::empty)
        return start_failed("This box is no longer available.");
    const int seed = selected_seed();
    if (seed < 0) return;
    set_screen(Screen::starting);
    send(Call::take, characters_api::take_request(start_box_, preset_, seed, creation_flags()), "Making room for a new character...");
}

void OnlineLobby::start_failed(const std::string& error) {
    start_ = false;
    set_screen(Screen::home);
    if (start_from_ == Screen::characters && shows_boxes()) {
        history_.push_back(Screen::home);
        screen_ = Screen::characters;
    }
    error_ = error;
}

std::optional<LobbyWorld> OnlineLobby::take_ready() {
    if (!ready_ || ready_->entry.ticket.empty()) return std::nullopt;
    auto world = std::move(ready_);
    ready_.reset();
    start_ = false;
    return world;
}

void OnlineLobby::session_started() {
    busy_text_.clear();
    playing_ = true;
    set_screen(Screen::playing);
    error_.clear();
    info_text_.clear();
    refresh_world();
}

void OnlineLobby::session_failed(const std::string& error) {
    // The server keeps the world session until it hears of the leave.
    if (logged_in()) send(Call::leave, api::world_leave_request());
    playing_ = false;
    ready_.reset();
    start_ = false;
    set_screen(logged_in() ? Screen::home : Screen::welcome);
    error_ = error;
    refresh_world();
}

void OnlineLobby::session_ended(const std::string& reason) {
    playing_ = false;
    leave_requested_ = false;
    set_screen(logged_in() ? Screen::home : Screen::welcome);
    error_.clear();
    info_text_ = tidy_reason(reason);
    refresh_world();
    // (The online character changed while playing.)
    refresh_characters();
}

void OnlineLobby::adopt_world(const std::string& account, const std::string& token) {
    if (token_.empty()) {
        account_ = account;
        token_ = token;
        http_->set_token(token_);
    }
    session_started();
}

} // namespace dw4::game::online
