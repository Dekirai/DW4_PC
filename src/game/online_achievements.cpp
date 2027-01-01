#include "online_achievements.hpp"

#include "achievement_view.hpp"
#include "dw4/engine/difficulty.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <sstream>
#include <system_error>
#include <thread>

namespace dw4::game {

namespace api = online::achievements;

namespace {
constexpr const char* kSentPrefix = "sent."; // profile stats: what the server already has of each counter
constexpr const char* kCounting = "online_character"; // profile stat: whose counters the unsent ones are (its number, 0: box 1's of 0.3.2)
constexpr const char* kBosses = "bosses_defeated";
constexpr const char* kUltimateBosses = "ultimate_bosses";
constexpr const char* kRandomUltimate = "online_random_ultimate"; // local subset, never a server counter
constexpr double kSaveSeconds = 120.0;

// The wait before an unanswered report goes out again: 10 s, doubling, at most 5 minutes.
double retry_seconds(int attempts) { return std::min(300.0, 5.0 * double(1 << std::min(attempts, 6))); }

std::filesystem::path pending_file(const std::filesystem::path& profile) {
    auto file = profile;
    file += ".pending";
    return file;
}

bool is_clear(std::string_view code) { return code == "clear_normal" || code == "clear_hard" || code == "clear_veryhard" || code == "ultimate_daemon"; }

// A standard character can visit both kinds of world before the server
// answers. A batch has one ruleset. Hold back the Randomizer subset and
// its matching boss count if both have to be sent.
bool ultimate_batch(const AchievementProfile& profile, std::map<std::string, std::int64_t>& deltas, std::int64_t& deferred) {
    const auto it = deltas.find(kUltimateBosses);
    if (it == deltas.end()) return false;
    const auto random = profile.stat(kRandomUltimate) - profile.stat("sent.online_random_ultimate");
    if (random >= it->second) return true;
    if (random > 0 && deltas.contains(kBosses) && deltas.at(kBosses) >= it->second) {
        deferred = random;
        it->second -= random;
        deltas[kBosses] -= random;
    }
    return false;
}
} // namespace

OnlineAchievements::OnlineAchievements(std::unique_ptr<api::RequestQueue> queue, OnlineAchievementConfig config)
    : queue_(std::move(queue)), config_(std::move(config)), owner_(config_.owner_hint), randomizer_(config_.randomizer) {
    if (!config_.profile_file.empty())
        if (auto profile = AchievementProfile::load(config_.profile_file)) tracker_ = AchievementTracker(std::move(*profile));
    load_pending();
    begin_character();
}

// The counters are the account's and go on; what the last character of this machine left unsent is that one's.
void OnlineAchievements::begin_character() {
    auto& stats = tracker_.profile().stats;
    // Older builds report Numemon but not the special subset. Reconcile this before the first
    // new kill or a later ordinary Numemon could absorb a special kill from a previous game.
    const auto& profile = tracker_.profile();
    const auto owed = std::max<std::int64_t>(0, profile.stat("numemon_kills") - profile.stat("sent.numemon_defeated"));
    const auto already_counted = profile.stat("special_numemon_kills") - owed;
    if (already_counted > profile.stat("sent.special_numemon_defeated"))
        stats["sent.special_numemon_defeated"] = already_counted;
    const auto last = tracker_.profile().stat(kCounting);
    if (last != config_.character && !(last == 0 && config_.box == 1)) {
        if (auto deltas = unsent(); !deltas.empty()) {
            std::int64_t deferred = 0;
            const bool random = ultimate_batch(profile, deltas, deferred);
            old_stats_.push_back({last, std::move(deltas), random});
            if (deferred) old_stats_.push_back({last, {{kBosses, deferred}, {kUltimateBosses, deferred}}, true});
            if (random || deferred) stats["sent.online_random_ultimate"] = profile.stat(kRandomUltimate);
            for (const auto& [key, value] : counters()) stats[std::string(kSentPrefix) + key] = value;
        }
    }
    if (last != config_.character) stats[kCounting] = config_.character;
    tracker_.set_own_character(config_.character, config_.box == 1);
    // A previous session may have ended on another device or before the
    // local profile flush. The loaded save is a lower bound for an existing
    // clock. Never infer eligibility, clear an assisted flag or alter an
    // already measured finish awaiting upload.
    auto& clocks = tracker_.profile().numbered;
    if (const auto it = clocks.find(config_.character); it != clocks.end() && config_.character > 0 &&
        config_.saved_play_seconds > 0 && config_.saved_play_seconds <= (INT64_MAX - 1000) / 60000) {
        const auto fields = (config_.saved_play_seconds * 60000 + 1000) / 1001;
        if (fields > it->second.play_frames) {
            it->second.play_frames = fields;
            tracker_.touch();
        }
    }
}

api::ReportContext OnlineAchievements::report_context() const {
    api::ReportContext c;
    c.room_code = config_.room_code;
    c.players = std::clamp(instance_players_, 1, 4);
    c.room_players = std::clamp(std::max(room_members_, instance_players_), 1, 10);
    c.randomizer = randomizer_;
    c.cheats = cheats_;
    c.rebalanced = rebalanced_;
    c.difficulty = difficulty_;
    c.protocol = config_.protocol;
    c.client_version = config_.client_version;
    return c;
}

std::map<std::string, std::int64_t> OnlineAchievements::counters() const {
    std::map<std::string, std::int64_t> out;
    for (const auto& counter : achievement_online_counters()) {
        std::int64_t value = tracker_.profile().stat(counter.profile_stat);
        if (std::string_view(counter.profile_stat) == "play_fields") value = value * 1001 / 60000; // whole seconds at 59.94 Hz
        out[counter.server_stat] += value;
    }
    return out;
}

std::vector<AchievementUnlock> OnlineAchievements::observe(const AchievementStep& step, std::span<const engine::PortEvent> events,
                                                           AchievementGate gate, bool randomizer, std::int64_t now_unix, double now) {
    int joined = 0;
    for (const auto& p : step.players) joined += p.joined ? 1 : 0;
    instance_players_ = std::max(1, joined);
    difficulty_ = step.difficulty;
    randomizer_ = randomizer; // live rules include a guest's own run and the host's world
    const auto bosses = tracker_.profile().stat("bosses");
    const auto ultimate = tracker_.profile().stat(kUltimateBosses);
    auto unlocks = tracker_.observe(step, events, gate, randomizer, now_unix);
    const auto defeated = tracker_.profile().stat(kUltimateBosses) - ultimate;
    if (randomizer && defeated > 0) tracker_.profile().stats[kRandomUltimate] += defeated;
    if (tracker_.profile().stat("bosses") > bosses) next_stats_ = now; // (while this machine still is where the boss fell)
    const int own = std::clamp(step.own_slot, 0, 3);
    const auto& me = step.players[std::size_t(own)];
    const auto queue_event = [&](const char* id, bool run) {
        Pending p;
        p.code = id;
        p.character = config_.character;
        p.randomizer = run;
        p.evidence.stage = step.stage;
        if (p.code == "lowlevel_apocalymon") p.evidence.level = me.level;
        // The story character's in-game time: speed goals, and the owner's clears for the speedrun boards (a guest's
        // clear is a "was there" credit without a time).
        const bool timed = p.code == "speed_normal" || p.code == "speed_fast" || (is_clear(p.code) && step.story_owner);
        if (timed) {
            if (const auto* c = tracker_.own_character(me.unique); c && c->from_start && !c->assisted && c->play_frames > 0)
                p.evidence.igt_ms = c->play_frames * 1001 / 60;
        }
        p.not_before = now;
        pending_.push_back(std::move(p));
    };
    constexpr const char* clears[] = {"clear_normal", "clear_hard", "clear_veryhard", "ultimate_daemon"};
    const int finish = tracker_.story_finish();
    bool reported_daemon = false, reported_finish = false;
    for (const auto& unlock : unlocks) {
        if (!unlock.def) continue;
        const auto* online = find_achievement_online(unlock.def->id);
        if (!online || online->kind != AchievementOnlineKind::event) continue;
        queue_event(unlock.def->id, unlock.randomizer);
        reported_daemon |= std::string_view(unlock.def->id) == "ultimate_daemon";
        reported_finish |= is_clear(unlock.def->id);
    }
    // Account achievements only unlock once. A later host finish, including
    // one on another character, must still submit that character's clock.
    if (!reported_finish && finish >= 0 && finish < 3 && step.story_owner && me.joined && me.local) {
        queue_event(clears[finish], randomizer);
        reported_finish = true;
    }
    // A prior guest victory or another character may already have earned
    // the achievement. The tracker counts only the first defeat per visit.
    if (!reported_daemon && step.story_owner && engine::is_ultimate(step.difficulty) &&
        step.stage.starts_with("stagbs06") && defeated > 0 &&
        std::any_of(events.begin(), events.end(), [](const auto& e) {
            return e.kind == engine::PortEvent::Kind::boss_defeated && e.value == engine::kUltimate && e.text == "devl3";
        })) {
        queue_event("ultimate_daemon", randomizer);
        reported_finish = true;
    }
    // Keep the measured time across a quit between the boss and the reply.
    // Repeating a time is safe, the server only accepts an improvement.
    if (reported_finish) save();
    submit_unlocks(now);
    return unlocks;
}

std::vector<int> OnlineAchievements::count_lexicon(std::span<const LexiconChange> changes, std::int64_t now_unix) {
    (void)lexicon_start(tracker_.profile(), now_unix);
    return lexicon_apply(tracker_.profile(), changes);
}

void OnlineAchievements::submit_unlocks(double now) {
    for (auto it = pending_.begin(); it != pending_.end() && int(unlocks_in_flight_.size()) < config_.max_in_flight;) {
        if (it->not_before > now) {
            ++it;
            continue;
        }
        auto context = report_context();
        context.randomizer = it->randomizer;
        // A retry can happen back in a lobby with a different difficulty.
        if (it->code.starts_with("ultimate_")) context.difficulty = engine::kUltimate;
        else if (it->code == "clear_normal") context.difficulty = 0;
        else if (it->code == "clear_hard") context.difficulty = 1;
        else if (it->code == "clear_veryhard") context.difficulty = 2;
        const auto id = queue_->submit(api::unlock_request(it->code, context, it->evidence, it->character));
        unlocks_in_flight_[id] = std::move(*it);
        it = pending_.erase(it);
    }
}

std::map<std::string, std::int64_t> OnlineAchievements::unsent() const {
    std::map<std::string, std::int64_t> deltas;
    for (const auto& [key, value] : counters()) {
        const std::int64_t delta = value - tracker_.profile().stat(std::string(kSentPrefix) + key);
        if (delta > 0) deltas[key] = delta;
    }
    return deltas;
}

void OnlineAchievements::send_stats(double) {
    if (stats_in_flight_) return;
    auto deltas = unsent();
    if (deltas.empty()) return;
    stats_sending_ = counters();
    kinds_sending_ = lexicon_report(tracker_.profile()); // (never alone: the server takes no empty batch)
    old_in_flight_ = false;
    auto context = report_context();
    if (deltas.contains(kUltimateBosses)) {
        context.difficulty = engine::kUltimate;
        std::int64_t deferred = 0;
        context.randomizer = ultimate_batch(tracker_.profile(), deltas, deferred);
        if (context.randomizer) stats_sending_[kRandomUltimate] = tracker_.profile().stat(kRandomUltimate);
        stats_sending_[kBosses] -= deferred;
        stats_sending_[kUltimateBosses] -= deferred;
    }
    stats_in_flight_ = queue_->submit(api::stats_request(deltas, context, lexicon_report_json(kinds_sending_), config_.character));
}

void OnlineAchievements::send_old_stats(double now) {
    if (stats_in_flight_ || old_stats_.empty() || old_stats_.front().not_before > now) return;
    old_in_flight_ = true;
    auto context = report_context();
    if (old_stats_.front().deltas.contains(kUltimateBosses)) {
        context.difficulty = engine::kUltimate;
        context.randomizer = old_stats_.front().randomizer;
    }
    stats_in_flight_ = queue_->submit(api::stats_request(old_stats_.front().deltas, context, {}, old_stats_.front().character));
}

void OnlineAchievements::answer(std::uint64_t id, const online::HttpResponse& response, double now) {
    const auto outcome = api::outcome_of(response);
    if (room_in_flight_ && *room_in_flight_ == id) {
        room_in_flight_.reset();
        if (const auto facts = api::parse_room_facts(response)) {
            room_members_ = std::max(1, facts->members);
            owner_ = facts->owner;
        }
        return;
    }
    if (stats_in_flight_ && *stats_in_flight_ == id) {
        stats_in_flight_.reset();
        const bool old = std::exchange(old_in_flight_, false);
        if (old && outcome == api::Outcome::retry) {
            auto& batch = old_stats_.front();
            batch.not_before = now + retry_seconds(++batch.attempts);
            return;
        }
        if (old) old_stats_.pop_front();
        else if (outcome == api::Outcome::retry) { // the next batch carries these too; with a boss it does not wait a whole interval
            if (stats_sending_[kBosses] > tracker_.profile().stat(std::string(kSentPrefix) + kBosses))
                next_stats_ = std::min(next_stats_, now + retry_seconds(++stats_attempts_));
            return;
        }
        // Taken, or refused for good (implausible, unranked): either way the server will not count them again.
        if (!old) {
            stats_attempts_ = 0;
            for (const auto& [key, value] : stats_sending_) tracker_.profile().stats[std::string(kSentPrefix) + key] = value;
            if (tracker_.profile().stat(kUltimateBosses) > tracker_.profile().stat("sent.ultimate_bosses")) next_stats_ = now;
        }
        if (outcome == api::Outcome::refused) {
            notices_.push_back({"Online counters refused: " + api::problem_code(response) + " (HTTP " + std::to_string(response.status) + ")"});
            return;
        }
        const auto unlocks = api::parse_server_unlocks(response);
        // (An older server's answer does not name the kinds: they go out
        // again with every batch until one knows them.)
        if (unlocks.kinds && !old) lexicon_confirm(tracker_.profile(), kinds_sending_);
        caught_up_ += unlocks.caught_up;
        const std::string list = unlocks.ruleset == "randomizer" ? " (randomizer)" : "";
        std::vector<std::string> titles; // (only what no local notice tells)
        for (const auto& code : unlocks.codes)
            if (const auto* online = find_achievement_online(code); online && online->online_only)
                if (const auto* def = find_achievement(code)) titles.push_back(def->title + list);
        for (auto& line : online_achievement_notices(titles)) notices_.push_back({std::move(line), true});
        return;
    }
    const auto found = unlocks_in_flight_.find(id);
    if (found == unlocks_in_flight_.end()) return;
    Pending p = std::move(found->second);
    unlocks_in_flight_.erase(found);
    const auto* def = find_achievement(p.code);
    const std::string title = def ? def->title : p.code;
    const bool clear = is_clear(p.code);
    // The relay can still be saving the flag when HTTP reaches the story
    // check. During a reconnect the world can briefly be missing as well.
    // Retry only those two refusals and keep the original evidence.
    if (clear && outcome == api::Outcome::refused && p.story_retries < 6 &&
        ((response.status == 400 && api::problem_code(response) == "requirement_not_met") ||
         (response.status == 403 && api::problem_code(response) == "world_required"))) {
        p.not_before = now + retry_seconds(++p.story_retries);
        pending_.push_back(std::move(p));
        if (!config_.profile_file.empty()) save_pending();
        return;
    }
    switch (outcome) {
    case api::Outcome::done:
        if (const auto a = api::parse_unlock(response); a && a->newly_unlocked)
            notices_.push_back({"Online achievement: " + title + (a->ruleset == "randomizer" ? " (randomizer)" : ""), true});
        break;
    case api::Outcome::refused:
        notices_.push_back({"Online achievement " + p.code + " refused: " + api::problem_code(response) + " (HTTP " +
                            std::to_string(response.status) + ")"});
        break;
    case api::Outcome::retry:
        ++p.attempts;
        p.not_before = now + retry_seconds(p.attempts);
        pending_.push_back(std::move(p));
        break;
    }
    if (clear && outcome != api::Outcome::retry && !config_.profile_file.empty()) save_pending();
}

void OnlineAchievements::pass(double now) {
    if (!started_) {
        started_ = true;
        next_room_ = now;
        next_stats_ = now + config_.stats_interval;
        next_save_ = now + kSaveSeconds;
    }
    while (auto done = queue_->poll()) answer(done->first, done->second, now);
    if (config_.room_interval > 0 && now >= next_room_ && !room_in_flight_) {
        room_in_flight_ = queue_->submit(api::room_request(config_.room_code));
        next_room_ = now + config_.room_interval;
    }
    if (now >= next_stats_ && !stats_in_flight_) { // (else right after the answer)
        send_stats(now);
        next_stats_ = now + config_.stats_interval;
    }
    send_old_stats(now);
    submit_unlocks(now);
    if (now >= next_save_) {
        save();
        next_save_ = now + kSaveSeconds;
    }
}

void OnlineAchievements::flush(double now, double seconds) {
    while (auto done = queue_->poll()) answer(done->first, done->second, now);
    send_stats(now);
    // Every open unlock goes out once more; one the server does not answer now
    // waits (its retry time lies after `now`) for the next room.
    for (auto& p : pending_) p.not_before = std::min(p.not_before, now);
    const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (std::chrono::steady_clock::now() < until) {
        submit_unlocks(now);
        bool any = false;
        while (auto done = queue_->poll()) {
            any = true;
            answer(done->first, done->second, now);
        }
        const bool ready = std::any_of(pending_.begin(), pending_.end(), [&](const Pending& p) { return p.not_before <= now; });
        if (!stats_in_flight_ && unlocks_in_flight_.empty() && !ready) break;
        if (!any) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    // Answers that did not come in time are never taken: those unlocks stay pending.
    for (auto& [id, p] : unlocks_in_flight_) pending_.push_back(std::move(p));
    unlocks_in_flight_.clear();
    stats_in_flight_.reset();
    room_in_flight_.reset();
    save();
}

bool OnlineAchievements::save() {
    if (config_.profile_file.empty()) return true;
    std::error_code error;
    std::filesystem::create_directories(config_.profile_file.parent_path(), error);
    const bool profile = tracker_.profile().save(config_.profile_file);
    return save_pending() && profile;
}

void OnlineAchievements::load_pending() {
    if (config_.profile_file.empty()) return;
    std::ifstream in(pending_file(config_.profile_file), std::ios::binary);
    std::string line;
    if (!in || !std::getline(in, line) || line.rfind("DW4PENDING 1", 0) != 0) return;
    while (std::getline(in, line)) {
        std::istringstream fields(line);
        std::string kind, code, stage;
        std::int64_t igt = -1, character = 0;
        int level = -1;
        if (line.starts_with("stats ")) {
            // "stats NUMBER [randomizer] key=value ...": another character's counters.
            OldStats batch;
            fields >> kind >> batch.character;
            for (std::string field; fields && fields >> field;) {
                if (field == "randomizer") {
                    batch.randomizer = true;
                    continue;
                }
                const auto eq = field.find('=');
                std::int64_t value = 0;
                if (eq == std::string::npos || std::from_chars(field.data() + eq + 1, field.data() + field.size(), value).ec != std::errc{} || value <= 0) continue;
                batch.deltas[field.substr(0, eq)] = value;
            }
            if (!batch.deltas.empty() && batch.character >= 0 && old_stats_.size() < 16) old_stats_.push_back(std::move(batch));
            continue;
        }
        if (!(fields >> kind >> code >> igt >> level >> stage) || kind != "unlock") continue;
        const auto* online = find_achievement_online(code);
        if (!online || online->kind != AchievementOnlineKind::event || pending_.size() >= 256) continue;
        // 0.3.2 omitted the character (box 1). 0.4.0 had numbered characters
        // but no online randomizer. Both forms remain valid without a suffix.
        std::string list;
        fields >> character >> list;
        Pending p;
        p.randomizer = list == "randomizer";
        int retries = 0;
        if (is_clear(code) && fields >> retries) p.story_retries = std::clamp(retries, 0, 6);
        p.code = code;
        p.character = std::max<std::int64_t>(0, character);
        if (igt >= 0) p.evidence.igt_ms = igt;
        if (level >= 0) p.evidence.level = level;
        if (stage != "-" && stage.size() <= 16) p.evidence.stage = stage;
        pending_.push_back(std::move(p));
    }
}

bool OnlineAchievements::save_pending() const {
    const auto file = pending_file(config_.profile_file);
    std::error_code error;
    if (pending_.empty() && unlocks_in_flight_.empty() && old_stats_.empty()) {
        std::filesystem::remove(file, error);
        return true;
    }
    std::ostringstream out;
    out << "DW4PENDING 1\n";
    auto line = [&](const Pending& p) {
        out << "unlock " << p.code << ' ' << p.evidence.igt_ms.value_or(-1) << ' ' << p.evidence.level.value_or(-1) << ' '
            << (p.evidence.stage.empty() ? std::string("-") : p.evidence.stage);
        if (p.character || p.randomizer || p.story_retries) out << ' ' << p.character;
        if (p.randomizer) out << " randomizer";
        else if (p.story_retries) out << " standard";
        if (p.story_retries) out << ' ' << p.story_retries;
        out << '\n';
    };
    for (const auto& p : pending_) line(p);
    for (const auto& [id, p] : unlocks_in_flight_) line(p);
    for (const auto& batch : old_stats_) {
        out << "stats " << batch.character;
        if (batch.randomizer) out << " randomizer";
        for (const auto& [key, value] : batch.deltas) out << ' ' << key << '=' << value;
        out << '\n';
    }
    auto temporary = file;
    temporary += ".tmp";
    {
        std::ofstream f(temporary, std::ios::binary | std::ios::trunc);
        if (!(f << out.str())) return false;
    }
    std::filesystem::rename(temporary, file, error);
    return !error;
}

std::vector<OnlineAchievements::Notice> OnlineAchievements::take_notices() {
    std::vector<Notice> out;
    out.swap(notices_);
    return out;
}

} // namespace dw4::game
