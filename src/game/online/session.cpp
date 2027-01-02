#include "session.hpp"

#include "dw4/engine/online.hpp"
#include "dw4/engine/extra_forms.hpp"

#include "api.hpp"
#include "level_sync_text.hpp"
#include "pad_wire.hpp"
#include "machine_words.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdlib>
#include <cstdio>
#include <random>
#include <stdexcept>
#include <thread>

namespace dw4::game::online {

namespace w = wire;

namespace {
// Stage folders compared as the game names them (any case).
bool is_same_stage(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return (x >= 'A' && x <= 'Z' ? x + 32 : x) == (y >= 'A' && y <= 'Z' ? y + 32 : y);
           });
}
} // namespace

const char* mode_name(Mode mode) noexcept {
    switch (mode) {
    case Mode::connecting: return "connecting";
    case Mode::solo: return "solo";
    case Mode::sealed: return "sealed";
    case Mode::parked: return "parked";
    case Mode::transition: return "transition";
    case Mode::waiting_state: return "waiting_state";
    case Mode::catching_up: return "catching_up";
    case Mode::observing: return "observing";
    case Mode::lost: return "lost";
    case Mode::closed: return "closed";
    }
    return "?";
}

bool is_hub_stage(std::string_view stage) {
    auto lower = [](std::string_view s) {
        std::string out(s);
        for (auto& c : out) c = char(c >= 'A' && c <= 'Z' ? c + 32 : c);
        return out;
    };
    const auto s = lower(stage);
    if (s.rfind("stagis", 0) == 0) return true;
    return s == "stagml02" || s == "stagml11" || s == "stagml12" || s == "stagml13" || s == "stagml14";
}

bool is_ui_stage(std::string_view stage) {
    return stage.size() >= 6 && (stage[0] | 0x20) == 's' && (stage[1] | 0x20) == 't' && (stage[2] | 0x20) == 'a' && (stage[3] | 0x20) == 'g' &&
           (stage[4] | 0x20) == 'i' && (stage[5] | 0x20) == 's';
}

bool chunk_leads_home(std::string_view chunk) {
    const auto lower = [](char c) { return char(c >= 'A' && c <= 'Z' ? c + 32 : c); };
    const auto alnum = [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    int stages = 0;
    for (std::size_t i = 0; i + 3 <= chunk.size(); ++i) {
        if (i > 0 && alnum(chunk[i - 1])) continue;
        std::string token;
        if (i + 8 <= chunk.size() && lower(chunk[i]) == 's' && lower(chunk[i + 1]) == 't' && lower(chunk[i + 2]) == 'a' && lower(chunk[i + 3]) == 'g' &&
            alnum(chunk[i + 4]) && alnum(chunk[i + 5]) && digit(chunk[i + 6]) && digit(chunk[i + 7]) && (i + 8 == chunk.size() || !alnum(chunk[i + 8]))) {
            token = std::string(chunk.substr(i, 8));
        } else if (lower(chunk[i]) == 'd' && lower(chunk[i + 1]) == 'n' && lower(chunk[i + 2]) == 'g') {
            std::size_t end = i + 3;
            while (end < chunk.size() && alnum(chunk[end])) ++end;
            if (end - i >= 6 && end - i <= 9 && (digit(chunk[i + 3]) || lower(chunk[i + 3]) == 'q')) token = std::string(chunk.substr(i, end - i));
        }
        if (token.empty()) continue;
        ++stages;
        if (!is_hub_stage(token)) return false;
    }
    return stages > 0;
}

namespace {
// The UI stages (stagIS*: title, character select, save room, call shop,
// staff roll): the character select loads a record with its own story before
// the room story replaces it at game_started, so no STORY goes from them.
bool ui_stage(std::string_view stage) {
    return stage.size() >= 6 && (stage[4] == 'I' || stage[4] == 'i') && (stage[5] == 'S' || stage[5] == 's') && stage.substr(0, 4) == "stag";
}
int members(std::uint8_t mask) { return std::popcount(unsigned(mask)); }
int lowest(std::uint8_t mask) { return mask ? std::countr_zero(unsigned(mask)) : -1; }
double clock_seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
} // namespace

Session::Session(EngineLink& engine, SessionConfig config) : engine_(engine), config_(std::move(config)) {
    // (The chat's req: a random start per run, so a restarted game's lines
    // never meet the relay's kept (account, req) pairs of the last run.)
    chat_req_ = std::random_device{}();
    // The rate the server plans joins and resyncs with is steps per second of
    // the wall clock. Before a catch-up measured it, the calibration's steps
    // per second of pure replay count for the share of a host pass the
    // catch-up gets: its budget out of the budget plus one 60 Hz picture
    // (SEAMLESS.md 6.6: a 12 ms budget gave about 70 % of the reported rate).
    if (config_.max_replay_rate == 0 && config_.replay_budget > 0)
        config_.rate = std::max<std::uint32_t>(
            1, std::uint32_t(double(config_.rate) * config_.replay_budget / (config_.replay_budget + kFieldSeconds)));
}

void Session::send(w::Type type, const std::vector<std::uint8_t>& payload) {
    if (!transport_ || !hello_done_) return;
    const auto frame = w::encode_frame(type, payload);
    if (transport_->send(frame)) return;
    if (in_step_) {
        // The link went in this step's own sends (an INPUT, its barrier): the
        // engine runs the step all the same, and it counts. after_step loses
        // the connection once it is through (before, a member lost it in the
        // middle: the tick was run and not counted, and a barrier reached in
        // it stood there without one).
        transport_->close();
        transport_.reset();
        hello_done_ = false;
        lost_in_step_ = true;
        return;
    }
    lose_connection(now_);
}

void Session::notice(std::string text) { notices_.push_back(std::move(text)); }

void Session::trace(const char* format, ...) const {
    if (!config_.trace) return;
    char line[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof line, format, args);
    va_end(args);
    std::printf("online-trace: %s\n", line);
    std::fflush(stdout);
}

void Session::log(const char* format, ...) const {
    if (!online_log_ || !online_log_->is_open()) return;
    char line[768];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof line, format, args);
    va_end(args);
    online_log_->line("%s", line);
}

void Session::set_delay(int d, const char* why) {
    if (d == delay_) return;
    trace("delay %d -> %d (%s) mode=%s inst=%u visit=%u tick=%u", delay_, d, why, mode_name(mode_), inst_, visit_, tick_);
    log("input delay %d -> %d ticks (%s, %s, stage %s)", delay_, d, why, mode_name(mode_), engine_.stage().c_str());
    delay_ = d;
}

void Session::note_mode() {
    if (mode_ == traced_mode_) return;
    trace("mode %s -> %s inst=%u visit=%u tick=%u d=%d", mode_name(traced_mode_), mode_name(mode_), inst_, visit_, tick_, delay_);
    log("mode %s -> %s (instance %u visit %u tick %u, stage %s, input delay %d, present %x)", mode_name(traced_mode_), mode_name(mode_), inst_,
        visit_, tick_, engine_.stage().c_str(), delay_, unsigned(present_));
    if (mode_ == Mode::closed && !close_reason_.empty()) log("closed: %s", close_reason_.c_str());
    traced_mode_ = mode_;
}

void Session::report_window(double now, bool force) {
    stats_.roll_recent(now);
    if (transport_ && now - tcp_checked_at_ >= 1.0) {
        tcp_checked_at_ = now;
        net_.tcp_rtt_ms = transport_->tcp_rtt_ms();
        net_.tcp_loss = transport_->tcp_retransmits();
        if (!net_.from_relay) net_.rtt_ms = net_.tcp_rtt_ms;
    }
    if (!force && now - window_at_ < 5.0) return;
    window_at_ = now;
    const auto w = stats_.take_window();
    if (mode_ == Mode::sealed) {
        link_sample_.pads += w.samples;
        link_sample_.execution_seconds += w.exec_sum;
    }
    log_window_.add(w);
    if (force || now - log_window_at_ >= 10.0) {
        log_window_at_ = now;
        const auto& l = log_window_;
        if (l.samples)
            log("link: %s, stage %s, input delay %d ticks (%.0f ms), round trip %.0f ms (network about %.0f, wait for this game's pass %.1f, "
                "spread %.0f, tcp %.1f), relay margin %d ms, "
                "own pads %llu (not sealed as sent: %llu), latency avg %.0f ms p95 %.0f max %.0f ms, relay: %llu sealed, %llu filled, "
                "%llu late, backlog runs %zu, starved %zu, drained %zu, tcp loss episodes %lld",
                mode_name(mode_), engine_.stage().c_str(), delay_, delay_ * kFieldSeconds * 1000.0, net_.rtt_ms, net_.network_rtt_ms(),
                net_.pass_wait_ms, net_.rtt_spread_ms, net_.tcp_rtt_ms,
                net_.margin_ms, static_cast<unsigned long long>(l.samples), static_cast<unsigned long long>(l.dropped), l.exec_avg() * 1000.0,
                l.exec_quantile(0.95) * 1000.0, l.exec_max * 1000.0, static_cast<unsigned long long>(net_.sealed),
                static_cast<unsigned long long>(net_.filled), static_cast<unsigned long long>(net_.late), backlog_runs_, starved_steps(),
                drained_steps(), net_.tcp_loss);
        const auto direct = direct_.take_window();
        if (mode_ == Mode::sealed && l.samples)
            log("direct v1 enabled=%u rollback=%u players=%u cookie=%u pairs=%u active=%u sent=%u received=%u used=%u confirmed=%llu",
                unsigned(direct_enabled()), unsigned(rollback_active()), unsigned(std::popcount(unsigned(present_))),
                unsigned(direct.cookie), direct.peers, unsigned(std::popcount(unsigned(direct_mask()))), direct.sent, direct.received,
                direct_predictions_, static_cast<unsigned long long>(l.samples));
        direct_predictions_ = 0;
        log_window_ = {};
    }
    if (!w.samples && !force) return;
    trace("net mode=%s inst=%u visit=%u tick=%u d=%d samples=%llu dropped=%llu exec_avg=%.1f exec_p50=%.1f exec_p95=%.1f exec_max=%.1f "
          "present_avg=%.1f present_max=%.1f steps=%.2f starved=%zu backlogs=%zu level=%.2f rtt=%.1f spread=%.1f margin=%d late=%llu filled=%llu "
          "sealed=%llu",
          mode_name(mode_), inst_, visit_, tick_, delay_, static_cast<unsigned long long>(w.samples), static_cast<unsigned long long>(w.dropped),
          w.exec_avg() * 1000.0, w.exec_quantile(0.5) * 1000.0, w.exec_quantile(0.95) * 1000.0, w.exec_max * 1000.0, w.present_avg() * 1000.0,
          w.present_max * 1000.0, w.steps_avg(), starved_steps(), backlog_runs_, playout_level(), net_.rtt_ms, net_.rtt_spread_ms, net_.margin_ms,
          static_cast<unsigned long long>(net_.late), static_cast<unsigned long long>(net_.filled), static_cast<unsigned long long>(net_.sealed));
}

std::string Session::member_name(std::uint32_t member) const {
    if (const auto it = names_.find(member); it != names_.end() && !it->second.empty()) return it->second;
    return member != kNoMember ? "Player " + std::to_string(member) : std::string("A player");
}

std::optional<std::uint32_t> Session::slot_member(int slot) const {
    if (slot < 0 || slot > 3 || slot_members_[std::size_t(slot)] == kNoMember) return std::nullopt;
    return slot_members_[std::size_t(slot)];
}

void Session::send_style(const w::Style& style) {
    if (config_.protocol < 68 || !connected() || !inst_ || departing_ || resume_after_lost_ ||
        (mode_ != Mode::solo && mode_ != Mode::sealed) || !w::valid_style(style)) return;
    if (hub_ && (!presence_sent_ || presence_sent_->stage.empty() || presence_sent_->species != style.form)) return;
    send(w::Type::style, w::encode_style({0, inst_, visit_, style}, false));
}

bool Session::style_visible(const w::StyleMessage& m, double now) const {
    if (config_.protocol < 68 || !connected() || !inst_ || departing_ || resume_after_lost_ ||
        m.member == member_id_ || (mode_ != Mode::solo && mode_ != Mode::sealed)) return false;
    if (hub_) {
        // A hub figure has its own visit. Only a fresh PRESENCE2 in the same
        // area can establish that figure. A style can never reveal one.
        const auto it = remote_.find(m.member);
        if (it == remote_.end() || now - it->second.received_at > 2.0) return false;
        const auto& p = it->second.presence;
        return p.version && p.hp && p.inst == m.inst && p.species == m.style.form && !p.stage.empty() &&
               presence_sent_ && is_same_stage(p.stage, presence_sent_->stage);
    }
    if (m.inst != inst_ || m.visit != visit_) return false;
    for (int s = 0; s < 4; ++s)
        if ((present_ & (1u << s)) && slot_member(s) == m.member) return true;
    return false;
}

void Session::on_style(std::span<const std::uint8_t> bytes, double now) {
    const auto m = w::decode_style(bytes, true);
    if (!m || !style_visible(*m, now)) return;
    if (remote_styles_.size() >= 128 && !remote_styles_.contains(m->member)) {
        std::erase_if(remote_styles_, [now](const auto& pair) { return now - pair.second.received_at >= 3.0; });
        if (remote_styles_.size() >= 128) return;
    }
    remote_styles_[m->member] = {*m, now};
}

std::optional<w::Style> Session::style(std::uint32_t member, double now) const {
    const auto it = remote_styles_.find(member);
    if (it == remote_styles_.end() || now - it->second.received_at >= 3.0 ||
        !style_visible(it->second.message, now)) return {};
    return it->second.message.style;
}

std::string Session::heard_name(std::uint32_t member) const {
    const auto it = names_.find(member);
    return it != names_.end() ? it->second : std::string();
}

std::string Session::host_name() const { return host_ ? member_name(host_) : std::string("The host"); }

void Session::set_member_flags(std::uint32_t member, std::uint8_t flags) {
    // (P2: a change of the relation, such as the party's green tag, in the trace: MEMBER_INFO or a PRESENCE.)
    if (const auto it = member_flags_.find(member); it == member_flags_.end() || it->second != flags)
        trace("member flags member=%u flags=%u", member, unsigned(flags));
    member_flags_[member] = flags;
}

std::uint8_t Session::member_flags(std::uint32_t member) const {
    const auto it = member_flags_.find(member);
    return it == member_flags_.end() ? std::uint8_t(0) : it->second;
}

int Session::instance_players() const {
    if (!instance_ || instance_->wid == 0) return 1;
    return std::max<int>(1, int(instance_->members.size()));
}

std::uint8_t Session::membership_slots(const w::Event& e) {
    switch (e.kind) {
    case w::EventKind::join:
    case w::EventKind::leave:
    case w::EventKind::go: return e.slot < 4 ? std::uint8_t(1u << e.slot) : std::uint8_t(0);
    case w::EventKind::home: return std::uint8_t(e.mask & 0xFu);
    default: return 0;
    }
}

void Session::take_info_slots() {
    // Release 0.2.6, the name tags (owner decision 19.12, option A): each
    // INSTANCE_INFO row names the member's slot in this member's own stage
    // group, or 0xFF. The relay names a slot only once every JOIN, LEAVE,
    // HOME and GO of it is sealed and was sent here (SEAMLESS.md 12): what
    // came after this INSTANCE_INFO marks its slots stale again. A row that
    // does not fit this engine (a slot outside the own stage group, the own
    // member in another slot than this engine's, another member in the own
    // slot, a slot or member twice) voids every claim of this INSTANCE_INFO:
    // the numbering is not this engine's (a barrier's new stage group). So
    // does an INSTANCE_INFO whose own row names no slot (a joiner before its
    // JOIN went out, a link not resumed yet, a spectator): only one that
    // names this engine's own slot speaks for its numbering.
    info_slots_ = {kNoMember, kNoMember, kNoMember, kNoMember};
    info_stale_ = 0;
    if (!instance_ || instance_->wid == 0 || instance_->wid != wid_) {
        info_stale_ = 0xF;
        return;
    }
    std::uint8_t seen = 0;
    bool own_named = false;
    for (const auto& m : instance_->members) {
        if (m.slot == w::InstanceMember::no_slot) continue;
        const bool own = m.member == member_id_;
        const bool fits = (m.flags & w::InstanceMember::same_group) && m.slot < 4 && !(seen & (1u << m.slot)) &&
                          (own ? int(m.slot) == slot_ : int(m.slot) != slot_) &&
                          std::find(info_slots_.begin(), info_slots_.end(), m.member) == info_slots_.end();
        if (!fits) {
            trace("info slots refused inst=%u visit=%u tick=%u slot=%d member=%u row_slot=%u flags=%u", inst_, visit_, tick_, slot_,
                  unsigned(m.member), unsigned(m.slot), unsigned(m.flags));
            info_slots_ = {kNoMember, kNoMember, kNoMember, kNoMember};
            info_stale_ = 0xF;
            return;
        }
        seen = std::uint8_t(seen | (1u << m.slot));
        if (own) own_named = true;
        else info_slots_[m.slot] = m.member;
    }
    if (!own_named) {
        info_slots_ = {kNoMember, kNoMember, kNoMember, kNoMember};
        info_stale_ = 0xF;
    }
}

void Session::name_slots() {
    // Release 0.2.6, the name tags (owner decision 19.12, option A): a slot
    // takes the member the newest INSTANCE_INFO names in it only while the
    // engine's membership of that slot agrees: the slot is present, no JOIN,
    // LEAVE, HOME or GO of it waits (received, held or not applied yet: the
    // relay's roster runs ahead of the ticks) and none came after that
    // INSTANCE_INFO, and the engine plays the stage group the relay numbers
    // (not parked at a barrier, loading another visit or waiting for a
    // state). A slot named otherwise (BARRIER_OK's co-arrivals, an earlier
    // INSTANCE_INFO) that disagrees is forgotten until the next one: never a
    // wrong name, the save's name in white when in doubt. Names and marks
    // only: nothing the engine sees.
    if (!instance_ || instance_->wid == 0 || instance_->wid != wid_) return;
    if (mode_ != Mode::solo && mode_ != Mode::sealed && mode_ != Mode::observing && mode_ != Mode::catching_up) return;
    std::uint8_t waiting = 0;
    for (const auto& e : events_) waiting = std::uint8_t(waiting | membership_slots(e.event));
    for (const auto& [tick, body] : ticks_)
        for (const auto& e : body.events) waiting = std::uint8_t(waiting | membership_slots(e));
    for (int s = 0; s < 4; ++s) {
        const std::uint8_t bit = std::uint8_t(1u << s);
        const std::uint32_t claim = info_slots_[std::size_t(s)];
        if (s == slot_ || claim == kNoMember || (info_stale_ & bit) || (waiting & bit) || !(present_ & bit)) continue;
        auto& named = slot_members_[std::size_t(s)];
        if (named == claim) continue;
        const auto elsewhere = std::find(slot_members_.begin(), slot_members_.end(), claim);
        if (named != kNoMember || elsewhere != slot_members_.end()) {
            // (Two sources disagree: neither name until the next INSTANCE_INFO.)
            trace("slot doubt inst=%u visit=%u tick=%u slot=%d member=%u claim=%u", inst_, visit_, tick_, s, unsigned(named), unsigned(claim));
            if (elsewhere != slot_members_.end() && elsewhere - slot_members_.begin() != slot_) {
                info_stale_ = std::uint8_t(info_stale_ | (1u << (elsewhere - slot_members_.begin())));
                *elsewhere = kNoMember;
            }
            info_stale_ = std::uint8_t(info_stale_ | bit);
            named = kNoMember;
            continue;
        }
        named = claim;
        trace("slot named inst=%u visit=%u tick=%u slot=%d member=%u", inst_, visit_, tick_, s, unsigned(claim));
    }
}

std::string Session::slot_name(int slot) const {
    return slot >= 0 && slot < 4 && slot_members_[std::size_t(slot)] != kNoMember ? member_name(slot_members_[std::size_t(slot)])
                                                                                   : std::string("A player");
}

// ---- connection
void Session::attach(std::unique_ptr<Transport> transport, double now, std::string ticket) {
    now_ = now;
    if (!ticket.empty()) config_.ticket = ticket;
    direct_.close();
    direct_ready_ = direct_open_ = direct_tried_ = false;
    transport_ = std::move(transport);
    reader_ = {};
    late_pads_.pads.clear();
    inbox_.clear();
    line_.clear();
    hello_done_ = false;
    // STORY answers come in order on one connection: those of the old one
    // never come, so nothing sent on it waits for an answer, and the pending
    // set goes again on the new one (8.3).
    story_in_flight_.clear();
    story_last_ = {};
    follow_clear(); // (protocol 58: the relay sends what is open again)
    const auto hello = w::hello_line(config_.ticket, config_.protocol, config_.data_hash, config_.settings_hash);
    if (!transport_->send(std::span(reinterpret_cast<const std::uint8_t*>(hello.data()), hello.size()))) lose_connection(now);
}

void Session::lose_connection(double now) {
    vr_members_.clear();
    remote_styles_.clear();
    social_.clear();
    direct_.close();
    direct_ready_ = direct_open_ = direct_tried_ = false;
    if (transport_) transport_->close();
    transport_.reset();
    late_pads_.pads.clear();
    hello_done_ = false;
    if (mode_ == Mode::closed) return;
    if (mode_ == Mode::lost) {
        // (Again, or the new link in the middle of its own WELCOME, which took
        // the reconnect for done: it still has to come.)
        resume_after_lost_ = true;
        return;
    }
    if (mode_ == Mode::connecting) {
        mode_ = Mode::closed;
        close_reason_ = "The relay did not answer.";
        return;
    }
    // (Round I1b: an open prompt answers nobody now, 19.7.4 / 19.7.5.)
    prompt_lost(now);
    // A solo member plays on (its LOG waits); everyone else freezes.
    resume_after_lost_ = true;
    ++net_.reconnects;
    log("connection to the relay lost (%s); reconnecting", mode_name(mode_));
    // (So does one that stands alone at a gate and whose BARRIER never went:
    // nothing was decided about it, and after five seconds it goes on as NEW,
    // 3.4, poll. One whose BARRIER went waits for the new link: the relay may
    // have placed it.)
    if (mode_ == Mode::solo || mode_ == Mode::transition ||
        (mode_ == Mode::parked && barrier_unsent_ && members(group_at_barrier_) == 1 && !observer_at_barrier_)) {
        notice("Connection lost, reconnecting...");
        return;
    }
    if (rollback_active()) {
        report_rollback();
        frontier_.suspend();
        rollback_pass_ = false;
    }
    mode_before_lost_ = mode_;
    mode_ = Mode::lost;
    last_tick_at_ = now;
}

void Session::leave(const std::string& reason) {
    stop_rollback();
    flush_log(now_, true);
    send(w::Type::bye, w::encode(w::Bye{0}));
    if (transport_) transport_->close();
    transport_.reset();
    mode_ = Mode::closed;
    // ("left": the player's own choice; another reason is the client's, e.g. the own story that never came.)
    close_reason_ = reason.empty() || reason == "left" ? std::string("You went offline.") : reason;
}

namespace {
constexpr const char* kLoadAgainText = "The server did not take this game back: your online character may have changed meanwhile, for example "
                                       "by a trade. Press Play again to load it and go on.";
} // namespace

std::size_t Session::read_hello(double now) {
    std::size_t used = 0;
    while (used < inbox_.size() && !hello_done_) {
        const char c = char(inbox_[used++]);
        if (c != '\n') {
            line_ += c;
            if (line_.size() > 256) {
                lose_connection(now);
                return inbox_.size();
            }
            continue;
        }
        const auto answer = w::parse_hello_answer(line_);
        line_.clear();
        if (!answer || !answer->ok) {
            const std::string code = answer ? answer->error : std::string("bad_answer");
            if (transport_) transport_->close();
            transport_.reset();
            mode_ = Mode::closed;
            // (ERR protocol: the relay speaks another online protocol than
            // this client, e.g. a client of a newer release than its server.)
            // (ERR ticket for a member that comes back: the server does not take this running game again. After a trade on
            // the website it holds an old character; Play loads it anew.)
            close_reason_ = code == "ticket" && member_id_ != 0 ? std::string(kLoadAgainText)
                            : code == "protocol" ? api::other_protocol_text(int(config_.protocol))
                                               : "The relay refused the connection (" + code + ").";
            return inbox_.size();
        }
        hello_done_ = true;
        member_id_ = answer->member_id;
        if (!config_.own_name.empty()) names_[member_id_] = config_.own_name;
        // The instance comes with WELCOME, the server's first frame.
    }
    return used;
}

bool Session::await_hello(double timeout) {
    const auto clock = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    const double until = clock() + timeout;
    while (transport_ && !hello_done_ && mode_ != Mode::closed && clock() < until) {
        inbox_.clear();
        const bool open = transport_->receive(inbox_);
        const std::size_t used = read_hello(now_);
        // (The frames after the answer wait in the reader for the next poll.)
        if (hello_done_ && transport_ && used < inbox_.size()) {
            try {
                reader_.feed(std::span(inbox_).subspan(used));
            } catch (const w::WireError&) {
                lose_connection(now_);
                return false;
            }
        }
        if (!open && transport_) {
            lose_connection(now_);
            return false;
        }
        if (!hello_done_) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return hello_done_;
}

void Session::poll(double now) {
    now_ = now;
    // Opt in once per authenticated link. Unsupported UDP is a normal relay
    // connection. Do not retry every frame or wait on a connectivity check.
    if (!direct_enabled() || !connected()) {
        const bool withdraw = direct_open_ && connected();
        if (direct_open_) direct_.close();
        direct_open_ = direct_tried_ = false;
        if (withdraw) send(w::Type::direct_opt, {0});
    } else if (direct_ready_ && !direct_tried_ && config_.protocol >= 67) {
        direct_tried_ = true;
        direct_open_ = direct_.open(*transport_);
        if (direct_open_) send(w::Type::direct_opt, {1});
    }
    if (direct_open_) direct_.pump(now, inst_, visit_, slot_, tick_);
    if (rollback_started_ && frontier_.window_ticks() >= 600 && !frontier_.guessing()) report_rollback();
    const double gap = last_poll_at_ >= 0 ? std::max(0.0, now - last_poll_at_) : 0.0;
    poll_gap_ = std::min(gap, 1.0);
    last_poll_at_ = now;
    // (A step whose after_step never came.)
    if (std::exchange(in_step_, false) && std::exchange(lost_in_step_, false)) lose_connection(now);
    // The five seconds a solo group waits at a barrier (3.4, below) are the
    // relay's silence while this client listens. A long pass of its own (a
    // stall of the whole machine, which stops a relay on it too: W4b's failed
    // run of 0.2.0, a 6.3 s pass) counts only barrier_pass_limit of it: the
    // relay's word after the stall (its holds speak every second) still
    // comes in time. (A stall of this client alone loses nothing: the
    // relay's words wait in the socket and are read below.)
    if (mode_ == Mode::parked && gap > config_.barrier_pass_limit) parked_at_ += gap - config_.barrier_pass_limit;
    flush_late_pads(); // (the last backlog run's)
    if (transport_) {
        inbox_.clear();
        const bool open = transport_->receive(inbox_);
        std::size_t used = 0;
        if (!hello_done_) {
            used = read_hello(now);
            if (!transport_) return;
        }
        if (hello_done_) {
            // (Frames await_hello received after the answer are in the reader already.)
            try {
                if (used < inbox_.size()) reader_.feed(std::span(inbox_).subspan(used));
                while (auto frame = reader_.next()) {
                    if (informational(frame->type)) {
                        // A frame that only feeds the indicator, the tags or the
                        // room list and does not decode is skipped, not a broken
                        // connection: the same type number given to another
                        // message by another build (round 62 review: round 60's
                        // PRESENCE2 on 0x8F, NETSTAT's number since 0.1.2) would
                        // otherwise reconnect this client once a second.
                        try {
                            handle(*frame, now);
                        } catch (const w::WireError& error) {
                            if (net_.skipped_frames++ == 0)
                                log("a %s frame from the relay did not decode (%s); skipped (another server build?)", w::type_name(frame->type),
                                    error.what());
                        }
                    } else {
                        handle(*frame, now);
                    }
                    if (!transport_) break;
                }
            } catch (const w::WireError&) {
                lose_connection(now);
                return;
            }
        }
        if (!open && transport_) lose_connection(now);
    }
    if (test_stall_phase_ == 2) {
        test_stall_phase_ = 3;
        log("test: %d holds of the relay dropped after the stall", test_stall_dropped_);
        std::printf("online: test: %d holds of the relay dropped after the stall\n", test_stall_dropped_);
        std::fflush(stdout);
    }
    if (mode_ == Mode::catching_up) run_catch_up(now);
    // A member back at its gate (the link went while it stood at a barrier, or
    // it walked there without one) or a replay that ended at one: its BARRIER
    // goes, on this link, after the WELCOME's own frames above.
    // A joiner whose replay ended at the target's gate waits a moment first:
    // mostly the server answers its join (the target left, on_barrier_ok).
    // A READY that came before the group's BARRIERs made it a member though,
    // and the server waits for its BARRIER with the others' (before, none
    // came: the joiner stood there for good).
    const bool replayed_to_gate = stage_undecided() && !welcome_due() && mode_ == Mode::observing && !observer_at_barrier_;
    if (!replayed_to_gate) replay_gate_since_ = -1;
    else if (replay_gate_since_ < 0) replay_gate_since_ = now;
    if (stage_undecided() && !welcome_due() && (!replayed_to_gate || now - replay_gate_since_ >= kReplayGateWait)) park(now);
    note_mode();
    if (mode_ == Mode::solo || mode_ == Mode::sealed || mode_ == Mode::observing) report_window(now, false);
    // A solo group parked without an answer goes on as NEW (3.4); a larger
    // group keeps waiting. A held barrier (BARRIER_WAIT: the server holds it
    // for a co-arrival, a join or a boss choice) is an answer: the five
    // seconds count from the server's last word (without this machine's own
    // stalls, above), and a boss choice waits. (Not a joiner's at its target's
    // barrier: its engine has no player of its own to go on with, and the
    // relay ends a join that takes too long.)
    if (mode_ == Mode::parked && members(group_at_barrier_) == 1 && !observer_at_barrier_ && !boss_choice_ && !prompt_hold_ && now - parked_at_ > config_.barrier_timeout)
        barrier_fallback(now);
    if (prompt_ && !follow_prompt_ && auto_answer_at_ >= 0 && now >= auto_answer_at_) auto_answer(now);
    if (join_toast_due_ >= 0 && now >= join_toast_due_) join_toast(now);
    if (leave_wanted_) send_pending_leave();
    tick_go(now);
    tick_follow(now);
#ifdef DW4_ONLINE_DEV
    if (!config_.test_rules.empty() && follow_prompt_ && follow_prompt_->rules && now - follow_prompt_->shown_at >= 0.6) {
        const auto q = *follow_prompt_;
        const bool yes = config_.test_rules.front() != 0;
        if (follow_click(yes, now)) {
            config_.test_rules.erase(config_.test_rules.begin());
            std::printf("test: rules prompt path=%s answer=%s rules=%u options=%u\n",
                        q.arrival ? (q.travel ? "travel" : "arrival") : "follow", yes ? "yes" : "no", unsigned(q.rules), unsigned(q.options));
            std::fflush(stdout);
        }
    }
#endif
    chat_timers(now);
    staff_held_check();
    if (staff_load_) {
        const auto m = *staff_load_;
        if (m.inst != inst_ || m.visit != visit_ || hub_ || !connected()) {
            staff_load_.reset();
        } else if (mode_ == Mode::solo || mode_ == Mode::sealed) {
            const auto result = engine_.prepare_spawn(m.monster);
            if (result != engine::SpawnRead::pending) {
                staff_load_.reset();
                trace("staff_loaded inst=%u visit=%u id=%u result=%u", m.inst, m.visit, m.id, unsigned(result));
                send(w::Type::staff_loaded, w::encode(w::StaffLoaded{m.inst, m.visit, m.id, std::uint8_t(result)}));
            }
        }
    }
    if (staff_resend_due_ && connected()) {
        staff_resend_due_ = false;
        for (const auto& done : std::exchange(staff_unsent_, {})) {
            trace("staff_done id=%u result=%u (held, sent after the welcome)", done.id, unsigned(done.result));
            send(w::Type::staff_done, w::encode(done));
        }
    }
    if (mode_ == Mode::solo || mode_ == Mode::sealed) {
        flush_log(now, false);
        if (state_pending_) report_state(now, false);
        if (now - story_checked_at_ >= config_.story_check_interval) {
            story_checked_at_ = now;
            send_story(now, false);
        }
        send_presence(now);
    } else if (connected() && (!presence_sent_ || presence_sent_->stage.empty())) {
        hide_presence(now); // (at a barrier, joining: hidden already; whether it is away is still told)
    }
    if (test_stall_phase_ == 1) {
        // DW4_ONLINE_TEST_BARRIER_STALL (development builds, W4bs): the whole pass stalls
        // here; the next poll drops the holds that came meanwhile.
        test_stall_phase_ = 2;
        log("test: the pass stalls %.1f s at the held barrier (DW4_ONLINE_TEST_BARRIER_STALL)", config_.test_stall);
        std::printf("online: test: the pass stalls %.1f s at the held barrier\n", config_.test_stall);
        std::fflush(stdout);
        std::this_thread::sleep_for(std::chrono::duration<double>(config_.test_stall));
    }
}

namespace {
// A clip or weapon name as PRESENCE2 carries it: A-Z a-z 0-9 _ up to `limit`
// characters, anything else unknown (empty).
std::string wire_name(const std::string& name, std::size_t limit) {
    if (name.size() > limit) return {};
    for (const char c : name)
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return {};
    return name;
}
} // namespace

void Session::send_presence(double now) {
    // PRESENCE2 to a hub that takes it: ten a second while the figure moves,
    // turns or changes its motion (the others' ghost figures walk smoothly),
    // five while nothing changes; PRESENCE five a second to an older hub. In
    // a hub stage a gesture goes as a made-up clip name (gesture_name.hpp).
    const double since = now - presence_at_;
    if (since < (presence_v2_ ? config_.presence_moving_interval : config_.presence_interval)) return;
    if (departing_ && (engine_.load_serial() != departing_serial_ || now - departing_at_ > kDepartingLimit)) departing_ = false;
    const auto facts = engine_.presence(slot_);
    if (!facts.in_stage) {
        // Loading, a title screen, a defeated player's capsule: the member
        // left the stage it showed (told once, and whether it is away).
        hide_presence(now);
        presence_at_ = now;
        return;
    }
    w::Presence p;
    // An empty stage hides the tag (loads, scenes, menus, a departure); hp 0
    // shows a defeated member. (HP and MP above their maximum, as a script's
    // MDLaddHp allows, show full.)
    const bool hidden = departing_ || (presence_v2_ ? facts.figure_hidden : facts.hidden);
    p.stage = hidden ? std::string() : engine_.stage();
    p.inst = inst_;
    p.x = facts.x;
    p.y = facts.y;
    p.z = facts.z;
    p.yaw = facts.yaw;
    p.species = std::uint8_t(std::clamp(facts.species, 0, 255));
    p.level = std::uint16_t(std::clamp(facts.level, 0, 65535));
    p.max_hp = std::uint16_t(std::clamp(facts.max_hp, 0, 65535));
    p.max_mp = std::uint16_t(std::clamp(facts.max_mp, 0, 65535));
    p.hp = std::uint16_t(std::clamp(facts.hp, 0, p.max_hp > 0 ? int(p.max_hp) : 65535));
    p.mp = std::uint16_t(std::clamp(facts.mp, 0, p.max_mp > 0 ? int(p.max_mp) : 65535));
    if (facts.defeated) p.hp = 0;
    if (!presence_v2_) {
        transmit(std::move(p), now);
        return;
    }
#ifdef DW4_ONLINE_DEV
    // DW4_ONLINE_TEST_FORM=SECONDS (development builds; the ghost figure
    // scenarios of tools/online_test): the form the others' figures show
    // moves on by one every SECONDS (the engine's form stays as it is).
    static const double form_cycle = [] {
        const char* text = std::getenv("DW4_ONLINE_TEST_FORM");
        return text && *text ? std::atof(text) : 0.0;
    }();
    if (form_cycle > 0) p.species = std::uint8_t((facts.species + int(now / form_cycle)) % 16);
#endif
    p.version = w::kPresenceVersion;
    p.clip = wire_name(facts.clip, w::kMaxClip);
    p.flags = std::uint8_t((facts.clip_loops ? w::Presence::loop : 0) | (facts.busy ? w::Presence::busy : 0) |
                           (away_ ? w::Presence::away : 0));
    note_gesture(facts.gesture, now); // (one that changed without a step)
    if (gesture_shown_.id != 0 && is_hub_stage(engine_.stage())) {
        auto name = gesture_name({gesture_shown_.id, gesture_shown_.up, gesture_at_ms_});
        if (!name.empty()) {
            // A game that does not know the name draws the idle in its place:
            // without the loop flag that idle would freeze, for every figure
            // of the form (the flag belongs to the form's clip there).
            p.clip = std::move(name);
            p.flags |= w::Presence::loop;
        }
    }
    p.warp = warp_;
    p.weapon = wire_name(facts.weapon, w::kMaxWeapon);
    // (The clock is compared below without it.)
    if (presence_sent_ && since < config_.presence_interval) {
        auto same = *presence_sent_;
        same.sent_ms = 0;
        const bool still = same.stage == p.stage && same.inst == p.inst && std::abs(same.x - p.x) < 0.01f && std::abs(same.y - p.y) < 0.01f &&
                           std::abs(same.z - p.z) < 0.01f && std::abs(same.yaw - p.yaw) < 0.001f && same.clip == p.clip &&
                           same.flags == p.flags && same.warp == p.warp && same.species == p.species && same.weapon == p.weapon;
        if (still) return;
    }
    transmit(std::move(p), now);
}

void Session::hide_presence(double now) {
    // The last one sent at once with an empty stage: the hub sends it to the
    // members still in the stage it showed (its "left" path), whose tag and
    // figure of this member fade out now. Once hidden, again only when the
    // AFK mark begins or ends: the relay goes on telling the own stage group
    // what it heard last (away_told_, also over a reconnect, which forgets
    // the last one sent).
    const bool shows = presence_sent_ && !presence_sent_->stage.empty();
    const bool news = presence_v2_ && connected() && away_told_ != away_;
    if (!shows && !news) return;
    auto p = presence_sent_.value_or(w::Presence{});
    p.stage.clear();
    if (presence_v2_) {
        p.version = w::kPresenceVersion;
        p.flags = std::uint8_t((p.flags & ~w::Presence::away) | (away_ ? w::Presence::away : 0));
    }
    transmit(std::move(p), now);
}

void Session::depart(double now) {
    // A departure: from here until the next stage load the member shows
    // nowhere (the stage's own scene and fade end on its machine alone).
    if (!departing_) {
        departing_ = true;
        departing_serial_ = engine_.load_serial();
        departing_at_ = now;
        trace("presence hidden until the next stage load (serial %llu)", static_cast<unsigned long long>(departing_serial_));
    }
    hide_presence(now);
}

void Session::transmit(w::Presence p, double now) {
    presence_at_ = now;
    if (p.version == 0) {
        send(w::Type::presence, w::encode(p, false));
    } else {
        // PRESENCE2's clock; always later than the last one sent (the
        // receivers start over at a clock that goes back).
        p.sent_ms = presence_clock(now);
        if (presence_sent_ && presence_sent_->version != 0 && std::int32_t(p.sent_ms - presence_sent_->sent_ms) <= 0)
            p.sent_ms = presence_sent_->sent_ms + 1;
        send(w::Type::presence2, w::encode_presence2(p, false));
        if (connected()) away_told_ = (p.flags & w::Presence::away) != 0; // (playing on alone without a link: not told)
    }
    presence_sent_ = std::move(p);
}

std::uint32_t Session::presence_clock(double now) const {
    // The step whose place a packet carries (track_figure), the poll time
    // after a pause without steps.
    const double clock = now - step_at_ <= kStepStale ? step_at_ : now;
    return std::uint32_t(std::llround(clock * 1000.0));
}

void Session::note_gesture(const GestureShown& shown, double now) {
    // Once for each start and each get-up: the name must stay the same for the
    // whole gesture, or the others' figures would start it over at every
    // packet.
    if (shown == gesture_shown_) return;
    gesture_shown_ = shown;
    if (shown.id != 0) gesture_at_ms_ = presence_clock(now);
}

void Session::track_figure(double now) {
    // PRESENCE2's warp counter: a stage load or a step that moved the figure
    // farther than any walk (a warp, a gate) counts, so the others' figures
    // jump instead of gliding across; and its step clock. Reads the engine
    // only.
    if (!presence_v2_) return;
    step_at_ = now - step_at_ < 0.25 ? std::clamp(step_at_ + kFieldSeconds, now - kStepSlack, now) : now;
    const auto serial = engine_.load_serial();
    if (serial != figure_serial_) {
        figure_serial_ = serial;
        ++warp_;
        figure_known_ = false;
    }
    const auto facts = engine_.presence(slot_);
    note_gesture(facts.gesture, now); // (here, so the start is this step's time, not the next packet's)
    if (!facts.in_stage || facts.figure_hidden) {
        figure_known_ = false;
        return;
    }
    if (figure_known_) {
        const float dx = facts.x - figure_x_, dy = facts.y - figure_y_, dz = facts.z - figure_z_;
        if (dx * dx + dy * dy + dz * dz > kWarpStep * kWarpStep) ++warp_;
    }
    figure_x_ = facts.x;
    figure_y_ = facts.y;
    figure_z_ = facts.z;
    figure_known_ = true;
}

bool Session::informational(w::Type type) noexcept {
    return type == w::Type::direct_cookie || type == w::Type::direct_peers ||
           type == w::Type::netstat || type == w::Type::presence_of || type == w::Type::presence2_of || type == w::Type::instance_info ||
           type == w::Type::world_notice || type == w::Type::member_info || type == w::Type::offer ||
           type == w::Type::room || type == w::Type::chat || type == w::Type::chat_result || type == w::Type::party_state ||
           type == w::Type::style_of || type == w::Type::social_of ||
           type == w::Type::follow || type == w::Type::vr_pose_of || type == w::Type::gesture_of || type == w::Type::look_of ||
           type == w::Type::entrance_of || type == w::Type::run_totals_of;
}

void Session::handle(const w::Frame& frame, double now) {
    const auto& p = frame.payload;
    switch (frame.type) {
    case w::Type::welcome: on_welcome(w::decode_welcome(p), now); break;
    case w::Type::direct_cookie:
        if (direct_open_) direct_.cookie(p);
        break;
    case w::Type::direct_peers:
        if (direct_open_ && mode_ != Mode::parked) direct_.peers(p, inst_, visit_, slot_);
        break;
    case w::Type::sealed:
    case w::Type::live: {
        auto m = w::decode_ticks(p);
        for (std::size_t i = 0; i < m.ticks.size(); ++i) on_sealed(m.inst, m.visit, m.first + std::uint32_t(i), std::move(m.ticks[i]), now);
        break;
    }
    case w::Type::join_req: {
        const auto m = w::decode_join_req(p);
        // (Kind 2 home: the same JOIN_AT; SEALED(J) brings HOME, 19.6.5. Kind 3
        // go, round I1b: SEALED(J) brings GO, 19.30.7. Kind 4 staff, release
        // 0.2.6: SEALED(J) brings the GM ops' STAFF events, applied as a
        // sealed group's; the relay asks again while J is not answered.)
        if (m.kind == w::JoinKind::home && config_.test_ignore_home) {
            trace("join_req home ignored (test hook) inst=%u visit=%u", m.inst, m.visit);
            break;
        }
        if (mode_ != Mode::solo || m.inst != inst_ || m.visit != visit_ || hub_ || join_at_) break;
        if (m.kind == w::JoinKind::staff) trace("join_req staff inst=%u visit=%u tick=%u", m.inst, m.visit, tick_);
        // 1 -> 2 (6.4): J = the current tick + d (the server suggests d);
        // delayed sampling at once, the next sample repeated for the ticks
        // before J without one of their own.
        if (m.delay >= 1) set_delay(std::min<int>(m.delay, 15), "join_req");
        const std::uint32_t j = tick_ + std::uint32_t(std::max(1, delay_));
        join_at_ = j;
        delayed_.clear();
        own_pads_.rebase(tick_);
        send(w::Type::join_at, w::encode(w::JoinAt{inst_, visit_, j}));
        break;
    }
    case w::Type::staff_load: {
        const auto m = w::decode_staff_load(p);
        if (m.inst == inst_ && m.visit == visit_ && !hub_) staff_load_ = m;
        break;
    }
    case w::Type::staff_op: on_staff_op(w::decode_staff_op(p)); break;
    case w::Type::barrier_ok:
#ifdef DW4_ONLINE_DEV
        if (test_answer_cut_armed_ && mode_ == Mode::parked) {
            // (DW4_ONLINE_TEST_CUT_AT_ANSWER: the answer is lost with the link.)
            test_answer_cut_armed_ = false;
            test_answer_cut_fired_ = true;
            log("test: the link is cut as the barrier's answer comes; the answer is lost with it");
            lose_connection(now);
            break;
        }
#endif
        on_barrier_ok(w::decode_barrier_ok(p), now);
        break;
    case w::Type::options: {
        // (Round I1b, 19.18: an OPTIONS that does not decode means nothing to choose.)
        std::optional<w::Options> m;
        try {
            m = w::decode_options(p);
        } catch (const w::WireError& error) {
            log("an OPTIONS frame did not decode (%s): nothing to choose", error.what());
        }
        if (!m) {
            m.emplace();
            m->flags = w::Options::nothing;
            m->plan = gate_phase_ == GatePhase::waiting ? gate_plan_ : 0;
            m->inst = inst_;
            m->visit = visit_;
        }
        on_options(*m, now);
        break;
    }
    case w::Type::barrier_wait: {
        const auto m = w::decode_barrier_wait(p);
        if (m.reason == w::WaitReason::choice) {
            // (Round I1b, 19.7.5: the relay holds this barrier for the prompt; OPTIONS comes with it. The five-second rule waits.)
            prompt_hold_ = true;
            if (mode_ == Mode::parked) parked_at_ = now;
            loading_.clear();
            break;
        }
        if (test_stall_phase_ == 2) {
            ++test_stall_dropped_; // (DW4_ONLINE_TEST_BARRIER_STALL: a hold of the relay that "stalled" with this client)
            break;
        }
        if (config_.test_stall > 0 && test_stall_phase_ == 0 && mode_ == Mode::parked) test_stall_phase_ = 1;
        prompt_hold_ = false;
        std::string names;
        for (std::size_t i = 0; i < m.names.size(); ++i) names += (i ? (i + 1 == m.names.size() ? " and " : ", ") : "") + m.names[i];
        if (names.empty()) names = "the others";
        boss_choice_ = (m.flags & w::BarrierWait::choice_needed) != 0 || m.reason == w::WaitReason::boss_lock;
        if (!boss_choice_) boss_wait_sent_ = false;
        boss_names_ = m.names;
        if (mode_ == Mode::parked) parked_at_ = now; // the server holds the barrier: it answered
        loading_ = m.reason == w::WaitReason::co_arrival ? "Waiting for " + names + "..."
                   : boss_choice_                         ? boss_line()
                   : (m.flags & w::BarrierWait::target_menu) != 0
                       ? names + (m.names.size() == 1 ? " has" : " have") + " the START menu open. You join when it closes."
                       : "Joining " + names + "...";
        break;
    }
    case w::Type::state_data: {
        const auto chunk = w::decode_chunk(p);
        // (Parked, nothing is awaited: a state comes after BARRIER_OK. One
        // that reaches a member after its BARRIER belongs to a resync of the
        // visit it left, and restored at the next load it threw the member
        // back into the old stage.)
        if (mode_ == Mode::solo || mode_ == Mode::sealed || mode_ == Mode::connecting || mode_ == Mode::parked) break;
        if (chunk.inst != inst_ || chunk.visit != visit_) break;
        if (auto body = assembler_.add(chunk, config_.state_limit)) {
            auto state = w::decode_state_body(*body);
            state.inst = chunk.inst;
            state.visit = chunk.visit;
            // Before the own load step ran (parked / transition) it waits.
            if (mode_ == Mode::parked || mode_ == Mode::transition) stashed_state_ = std::move(state);
            else on_state(std::move(state), now);
        } else {
            loading_ = "Joining... (receiving " + std::to_string(assembler_.received() / 1024) + " of " +
                       std::to_string(assembler_.total() / 1024) + " KB)";
        }
        break;
    }
    case w::Type::resync: {
        const auto m = w::decode_inst_visit(p);
        if (m.inst != inst_ || m.visit != visit_) break;
        // Only a member that plays the instance's sealed ticks catches up
        // again: one parked after its barrier (its BARRIER is out; the state
        // would throw it back into the stage it left, restored as its load),
        // one leading alone or still catching up has nothing to repair.
        if (mode_ != Mode::sealed) {
            trace("resync ignored inst=%u visit=%u tick=%u mode=%s", inst_, visit_, tick_, mode_name(mode_));
            break;
        }
        notice("Lost sync with the group - catching up again...");
        trace("resync inst=%u visit=%u tick=%u", inst_, visit_, tick_);
        ++net_.resyncs;
        log("RESYNC: this machine lost sync with the group at tick %u of instance %u (stage %s); catching up again", tick_, inst_,
            engine_.stage().c_str());
        if (rollback_active()) {
            if (frontier_.p() > 0) frontier_.cost().resynced();
            stop_rollback();
            stats_.forget_in_flight();
        }
        resyncing_ = true;
        ready_sent_ = false;
        ticks_.clear(); // the state brings every tick from 0 again
        fallback_ = engine_.snapshot_bytes(false);
        fallback_stage_ = engine_.stage();
        own_carry_ = engine_.carry(slot_);
        mode_ = Mode::waiting_state;
        assembler_.reset();
        break;
    }
    case w::Type::presence_of:
    case w::Type::presence2_of: {
        auto m = frame.type == w::Type::presence2_of ? w::decode_presence2(p, true) : w::decode_presence(p, true);
        if (m.member == member_id_) break;
        set_member_flags(m.member, m.relation);
        auto& r = remote_[m.member];
        r.name = member_name(m.member);
        if (m.stage.empty() || !m.hp || r.presence.inst != m.inst || r.presence.stage != m.stage ||
            r.presence.species != m.species || r.presence.warp != m.warp) {
            vr_members_.erase(m.member);
            remote_styles_.erase(m.member);
        }
        tracks_.add(m, r.name, now);
        r.presence = std::move(m);
        r.received_at = now;
        break;
    }
    case w::Type::instance_info: {
        auto m = w::decode_instance_info(p);
        lagging_members_.clear();
        for (const auto& x : m.members)
            if (x.flags & w::InstanceMember::lagging) lagging_members_.insert(x.member);
        // (Release 0.3.0, the AFK mark: the others' away flags. The own row is
        // left out: this machine knows it first, away().)
        std::set<std::uint32_t> away;
        for (const auto& x : m.members) {
            if (x.member == member_id_) continue;
            const bool now_away = (x.flags & w::InstanceMember::away) != 0;
            if (now_away) away.insert(x.member);
            if (now_away != away_members_.contains(x.member)) trace("member %s member=%u", now_away ? "away" : "back", unsigned(x.member));
        }
        away_members_ = std::move(away);
        if (m.wid != 0 && m.host) host_ = m.host;
        // (A new instance: an earlier one's end says nothing about its members.)
        if (!instance_ || instance_->wid != m.wid) ended_by_ = 0;
        instance_ = std::move(m);
        // (Release 0.2.6, the name tags: its rows' slots name the members of
        // this stage group's slots whose membership the engine agrees on.)
        take_info_slots();
        name_slots();
        arrival_toast();
        join_toast(now);
        break;
    }
    case w::Type::world_notice: on_world_notice(w::decode_world_notice(p)); break;
    case w::Type::offer: on_offer(w::decode_offer(p), now); break;
    case w::Type::member_info: {
        const auto m = w::decode_member_info(p);
        if (!m.name.empty()) names_[m.member] = m.name;
        set_member_flags(m.member, m.flags);
        break;
    }
    case w::Type::ping: {
        const auto m = w::decode_ping(p);
        // (The PING came at some time since the last pass: on average half that gap ago.)
        pass_waits_[pass_wait_count_++ % pass_waits_.size()] = poll_gap_ * 500.0;
        {
            std::array<double, 31> waits{};
            const std::size_t n = std::min(pass_wait_count_, pass_waits_.size());
            std::copy_n(pass_waits_.begin(), n, waits.begin());
            std::nth_element(waits.begin(), waits.begin() + std::ptrdiff_t(n / 2), waits.begin() + std::ptrdiff_t(n));
            net_.pass_wait_ms = waits[n / 2];
        }
        if (m.delay >= 1 && m.delay <= 15 && mode_ != Mode::sealed) set_delay(m.delay, "ping"); // sealed: DELAY events change it
        net_.margin_ms = m.margin_ms;
        net_.suggested_delay = m.delay;
        const auto ms = std::uint64_t(clock_seconds() * 1000.0);
        send(w::Type::pong, w::encode(w::Pong{m.nonce, ms}));
        break;
    }
    case w::Type::snapshot_ask: {
        // Protocol 50 (round I1b's integration, W7e): the visit's load snapshot
        // never came (its uploader, the lowest slot, dropped before its
        // BARRIER_OK): this member uploads its own, the engine's stage
        // snapshot of the same load (6.8), and is the visit's uploader now.
        const auto m = w::decode_snapshot_ask(p);
        if (m.inst == inst_ && m.visit == visit_ && !hub_ && inst_ != 0 && (mode_ == Mode::solo || mode_ == Mode::sealed)) {
            uploader_slot_ = slot_;
            const auto raw = engine_.snapshot_bytes(false);
            for (const auto& c : w::make_chunks(inst_, visit_, raw)) send(w::Type::snapshot, w::encode(c));
            trace("snapshot asked inst=%u visit=%u bytes=%zu", inst_, visit_, raw.size());
            log("snapshot: the relay asked for the visit's load snapshot (its uploader left): %zu bytes sent", raw.size());
        }
        break;
    }
    case w::Type::checkpoint_ask: {
        const auto m = w::decode_checkpoint_ask(p);
        if (m.inst == inst_ && m.visit == visit_ && (mode_ == Mode::solo || mode_ == Mode::sealed) && !hub_) {
            // A periodic ask waits for the next STATEHASH tick: the members' reports make that checkpoint agreed (a
            // resync takes only an agreed one); a join's ask is answered at the next state-safe tick.
            if (m.flags & w::CheckpointAsk::periodic) periodic_asked_ = true;
            else checkpoint_asked_ = true;
            trace("checkpoint asked inst=%u visit=%u tick=%u", inst_, visit_, tick_);
        }
        break;
    }
    case w::Type::netstat: {
        // The relay's view of this member's link (round 62): the network indicator, F1 > Online, online.log.
        const auto m = w::decode_netstat(p);
        net_.rtt_ms = m.rtt_ms;
        net_.rtt_spread_ms = m.spread_ms;
        net_.margin_ms = m.margin_ms;
        net_.late = m.late;
        net_.filled = m.filled;
        net_.sealed = m.sealed;
        net_.from_relay = true;
        break;
    }
    case w::Type::reassign: {
        // After a fork this copy is the child: its stream comes with the new
        // id (frames in flight with the old id are still this instance's).
        const auto m = w::decode_reassign(p);
        if (m.inst == inst_ && m.visit == visit_) {
            previous_inst_ = inst_;
            direct_.forget();
            inst_ = m.new_inst;
            for (auto& line : lines_)
                if (line.awaiting_id) {
                    line.inst = m.new_inst;
                    line.awaiting_id = false;
                }
            trace("reassign inst=%u -> %u from tick=%u", m.inst, m.new_inst, m.from_tick);
        }
        break;
    }
    case w::Type::close: {
        const auto m = w::decode_close(p);
        trace("close reason=%u text=%s", unsigned(m.reason), m.text.c_str());
        flush_log(now, true);
        if (m.reason == w::CloseReason::stopping && mode_ != Mode::connecting) {
            // A planned server stop (19.6.9): the server comes back on the same
            // address, so the session reconnects as after a lost link. The new
            // process knows no instance: its WELCOME without the own wid starts
            // the local way home in a field (19.6.10, W24), as after a crash (W25).
            log("the server is stopping (CLOSE stopping); reconnecting");
            lose_connection(now);
            break;
        }
        if (transport_) transport_->close();
        transport_.reset();
        mode_ = Mode::closed;
        stop_rollback();
        close_code_ = std::uint8_t(m.reason);
        close_reason_ = m.reason == w::CloseReason::replaced  ? std::string("Signed in on ") + kOtherMachineText + "."
                        : m.reason == w::CloseReason::account ? "Your account can't play online right now" + (m.text.empty() ? std::string(".") : " (" + m.text + ").")
                        : m.reason == w::CloseReason::stopping ? std::string("The server is restarting. Try again in a moment.")
                                                               : "The relay closed the connection" + (m.text.empty() ? std::string(".") : " (" + m.text + ").");
        // (CLOSE replaced and account turn the reconnect off: closed() stays.)
        if (m.reason == w::CloseReason::account) close_code_ = wireCloseReplaced;
        break;
    }
    case w::Type::story_ack: on_story_ack(w::decode_story_ack(p)); break;
    // Release 0.2.6: the chat (presentation only; an undecodable one is skipped, informational()).
    case w::Type::chat: on_chat(w::decode_chat(p), now); break;
    case w::Type::chat_result: on_chat_result(w::decode_chat_result(p), now); break;
    // Release 0.2.6: the small party (presentation only, as the chat).
    case w::Type::party_state: on_party_state(w::decode_party_state(p), now); break;
    // Protocol 58: party follow and the knock at a START window (an undecodable one is skipped as well).
    case w::Type::follow: on_follow(w::decode_follow(p), now); break;
    // Protocol 62: the members' gestures and their rows of a dungeon's result (drawing only).
    case w::Type::look_of: {
        const auto value = w::decode_look_of(p);
        if (value.member == kNoMember) break;
        const auto bits = look::public_style(value.style) | (value.member == member_id_ ? value.style & look::self_flags : 0u);
        if (!bits) styles_.erase(value.member);
        else if (styles_.size() < 8192 || value.member == member_id_ || styles_.contains(value.member)) styles_[value.member] = bits;
        break;
    }
    case w::Type::entrance_of: {
        const auto value = w::decode_entrance_of(p);
        if (entrances_.size() < 64 && look::symbol(style(value.member))) entrances_.push_back(value.member);
        break;
    }
    case w::Type::vr_pose_of: on_vr_pose(p, now); break;
    case w::Type::style_of: on_style(p, now); break;
    case w::Type::social_of: on_social(p, now); break;
    case w::Type::gesture_of: on_gesture_of(w::decode_gesture_of(p)); break;
    case w::Type::run_totals_of: on_run_totals_of(w::decode_run_totals_of(p)); break;
    case w::Type::run_state: on_run_state(w::decode_run_state(p)); break;
    default: break;                  // unknown frames from a newer server are skipped
    }
}

void Session::on_sealed(std::uint32_t inst, std::uint32_t visit, std::uint32_t tick, w::TickBody body, double now) {
    if ((inst != inst_ && !(previous_inst_ && inst == previous_inst_)) || visit != visit_) return;
    // Executed already, or after the barrier of a visit. During the
    // transition steps and while a state is awaited (a join, a co-arrival, a
    // resync) tick_ still counts the old visit (or 0 before the state's
    // first tick): the new visit's ticks are kept (the relay sends a joiner
    // the target's LIVE ticks from its STATE_DATA on, while the joiner still
    // loads its own stage; on_state drops the ones before the state).
    if (tick < tick_ && mode_ != Mode::transition && mode_ != Mode::waiting_state) return;
    if (mode_ == Mode::parked) return; // ticks sealed after B are discarded (after BARRIER_OK inst / visit are the new ones)
    // (Release 0.2.6: a membership event the newest INSTANCE_INFO did not see; the relay's next one names its slots.)
    for (const auto& e : body.events) {
        const auto changed = membership_slots(e);
        info_stale_ = std::uint8_t(info_stale_ | changed);
        // The relay sends a new grant only after the slot change on this
        // stream. Retire the old key before a different player can use it.
        if (direct_open_ && changed && !ticks_.contains(tick)) direct_.forget(changed);
    }
    if (rollback_active()) {
        if (!ticks_.contains(tick)) note_sealed(tick, body);
    } else if ((mode_ == Mode::sealed || join_at_) && (body.present & (1u << slot_))) {
        own_pads_.sealed(tick, body.pads[std::size_t(slot_)].buttons);
    }
    ticks_[tick] = std::move(body);
    last_tick_at_ = now;
}

void Session::accept_earned_kuzuhamon(bool granted) {
    // Neither a local story flag nor another player's permission is a grant.
    if (hello_seen_ && granted && expected_kuzuhamon_ == false && own_confirmed_ &&
        own_confirmed_->flags[engine::extra_forms::normal_finished_flag]) {
        expected_kuzuhamon_ = true;
        earned_kuzuhamon_ = true;
    }
}

bool Session::check_kuzuhamon_grant(bool granted) {
    if (closed()) return false;
    if (expected_kuzuhamon_ && *expected_kuzuhamon_ != granted) {
        // As for CLOSE account, do not upload the old character on leave.
        close_code_ = wireCloseReplaced;
        log_.clear(); // The new relay may have no matching visit.
        leave("Your available forms changed. Sign in again to reload your character.");
        resume_after_lost_ = false;
        return false;
    }
    expected_kuzuhamon_ = granted;
    return true;
}

void Session::on_welcome(const w::Welcome& m, double now) {
    // (0.4.0: before anything of this WELCOME counts. The box is part of the own story's key, so with another one the own
    // story and the stage would go to another character's.)
    if (m.box != config_.box) {
        log("WELCOME: box %u, but this session entered box %u: closed", unsigned(m.box), unsigned(config_.box));
        if (transport_) transport_->close();
        transport_.reset();
        mode_ = Mode::closed;
        wrong_box_ = true;
        close_reason_ = "The server opened box " + std::to_string(m.box) + " instead of box " + std::to_string(config_.box) + ". Press Play again.";
        return;
    }
    if (m.run != config_.character_run) {
        if (transport_) transport_->close();
        transport_.reset();
        mode_ = Mode::closed;
        wrong_box_ = true;
        close_reason_ = "The character's rules changed. Press Play again.";
        return;
    }
    bool granted = (m.flags & w::Welcome::kuzuhamon) != 0;
    // A resumed shared visit keeps its original mask until all peers get
    // the new one together. Never change just one replica mid-fight.
    if (resume_after_lost_ && (m.flags & w::Welcome::resumable) && m.mode != w::Mode::hub &&
        !own_kuzuhamon_ && granted && own_confirmed_ && own_confirmed_->flags[engine::extra_forms::normal_finished_flag])
        granted = false;
    if (resume_after_lost_) accept_earned_kuzuhamon(granted);
    if (!check_kuzuhamon_grant(granted)) return;
    if (!hello_seen_) welcome_at_ = now;
    hello_seen_ = true;
    direct_ready_ = true;
    member_id_ = m.member;
    member_flags_.erase(member_id_); // a new admission must grant live inspection again
    styles_.clear();
    entrances_.clear();
    // (Every WELCOME: a reconnect may reach another hub build.)
    presence_v2_ = (m.flags & w::Welcome::presence_v2) != 0;
    hub_checkpoints_ = (m.flags & w::Welcome::checkpoints) != 0;
    // (A chat line that waited for its answer goes again with its req, after this WELCOME's own frames.)
    chat_resend_due_ = !chat_pending_.empty();
    staff_resend_due_ = !staff_unsent_.empty(); // (and the staff answers made meanwhile)
    // (Release 0.2.6: the connect's PARTY_STATE follows and is the truth: an
    // answer lost with the link brings that invite back, and a restarted relay
    // numbers its invites from 1 again.)
    party_answered_ = 0;
#ifdef DW4_ONLINE_DEV
    // DW4_ONLINE_TEST_PRESENCE1=1 (development builds; the ghost figure
    // scenario P2 of tools/online_test): this client acts as one from before
    // round 60 or as a client of an older hub: it sends PRESENCE, so the hub
    // sends it PRESENCE too, and its figures come from PRESENCE alone.
    static const bool presence1 = [] {
        const char* text = std::getenv("DW4_ONLINE_TEST_PRESENCE1");
        return text && *text && *text != '0';
    }();
    if (presence1) presence_v2_ = false;
#endif
    presence_sent_.reset();
    const auto old_own = own_key_;
    own_box_ = config_.box;
    own_key_ = std::make_pair(member_id_, own_box_);
    if (!config_.own_name.empty()) names_[member_id_] = config_.own_name;
    if (resume_after_lost_) {
        resume_after_lost_ = false;
        own_kuzuhamon_ = granted;
        // Round I1a (19.6.10): the relay no longer has this engine's
        // instance (a server restart, an end missed while away): the engine
        // takes the home departure itself, once it plays on alone.
        const bool lost_instance = wid_ != 0 && m.wid != wid_;
        const bool restarted = old_own.first != 0 && old_own.first != m.member;
        // The visit's story owner key (round I1a's review). A restarted relay
        // numbers its members from 1 again, so the old key may now be this
        // member's own (a guest that got its host's former id) or nobody's;
        // a lost instance's host keeper is gone. An engine on its own story
        // (at home, the host) keeps it under the new key; an engine on
        // another's story sends no STORY until the DISSOLVE's replace gives
        // it its own (19.6.10: what the field made after the last STORY_ACK
        // is lost for the host).
        if (restarted || lost_instance) {
            if (visit_owner_ == old_own) {
                visit_owner_ = own_key_;
                if (own_confirmed_) confirmed_ = own_confirmed_;
            } else {
                forget_foreign_visit();
            }
            log("reconnected as member %u (was %u)%s: the story key %s", unsigned(m.member), unsigned(old_own.first),
                lost_instance ? ", the instance is gone" : "", holds_own_story() ? "follows the new id" : "of another's story is dropped");
        }
        if ((m.flags & w::Welcome::resumable) && m.inst == inst_ && m.visit == visit_ && m.slot == slot_ && !lost_instance) {
            // Still in the instance: only the missing ticks come (6.10).
            if (!join_running() && !resyncing_) engine_.set_kuzuhamon(slot_, own_kuzuhamon_);
            send(w::Type::resume, w::encode(w::Resume{inst_, visit_, std::uint8_t(slot_), tick_ ? tick_ - 1 : 0, engine_.stage()}));
            if (mode_ == Mode::lost) mode_ = mode_before_lost_;
            // Resumed at a barrier: the relay resumes nobody it has a BARRIER
            // of, so this member's went with the link. poll sends it again.
            if (mode_ == Mode::parked) mode_ = observer_at_barrier_ ? Mode::observing : members(group_at_barrier_) > 1 ? Mode::sealed : Mode::solo;
            // The next step tells the state again: a STATE goes only when something in it changes, and the last one may have gone down
            // with the old link, or was due while there was none.
            state_flags_ = 0xFF;
            last_tick_at_ = now;
            flush_log(now, true);
            gestures_after_resume();
            return;
        }
        if (rollback_started_) {
            stop_rollback();
            stats_.forget_in_flight();
        }
        clear_gestures(); // (another stage group's, or nobody's)
        const Unresumed u{m.inst, m.visit, m.slot, lost_instance, restarted || (unresumed_ && unresumed_->restarted)};
        if (resyncing_ && mode_ == Mode::lost && mode_before_lost_ == Mode::catching_up) {
            // A resync's replay runs: the engine stands somewhere before the
            // tick the link went at, a joiner's perhaps before its own JOIN.
            // The state brought every tick up to the resync: they run first.
            trace("resync goes on unresumed inst=%u visit=%u tick=%u held=%zu", inst_, visit_, tick_, ticks_.size());
            unresumed_ = u;
            mode_ = Mode::catching_up;
            return;
        }
        go_on_unresumed(u, now);
        return;
    }
    if (mode_ != Mode::connecting) return;
    // A fresh member: the server's solo hub instance (the title), on its own story.
    visit_owner_ = own_key_;
    trace("welcome member=%u inst=%u visit=%u slot=%u mode=%u", unsigned(m.member), m.inst, m.visit, unsigned(m.slot), unsigned(m.mode));
    log("relay welcome: member %u, instance %u, input delay %u", unsigned(m.member), m.inst, unsigned(m.delay));
    inst_ = m.inst;
    visit_ = m.visit;
    slot_ = m.slot;
    present_ = std::uint8_t(1u << slot_);
    engine_.set_equip_any(slot_, (m.flags & w::Welcome::equip_any) != 0);
    own_kuzuhamon_ = granted;
    engine_.set_kuzuhamon(slot_, own_kuzuhamon_);
    slot_members_ = {kNoMember, kNoMember, kNoMember, kNoMember};
    slot_members_[std::size_t(slot_)] = member_id_;
    info_stale_ = 0xF;
    mode_of_instance_ = m.mode;
    if (m.delay >= 1) set_delay(m.delay, "welcome");
    mode_ = Mode::solo;
    own_pads_.start(tick_); // (the pads under way when the link went are no input of now)
    hub_ = m.mode == w::Mode::hub || is_hub_stage(engine_.stage());
    log_first_ = tick_;
    send(w::Type::rate, w::encode(config_.rate));
}

void Session::go_on_unresumed(const Unresumed u, double now) {
    unresumed_.reset();
    // The relay gave up a join or a resync that ran: this member goes on from
    // its own load, or from its own engine, before anything below reads its
    // slot, the present players and the stage.
    const bool own_load = join_running();
    const bool loading = mode_ == Mode::transition;
    if (own_load ? !end_join_unresumed() : resyncing_ && !end_resync_unresumed()) return;
    if (!loading) engine_.set_kuzuhamon(slot_, own_kuzuhamon_); // (the load's BARRIER_OK brings the grant with it)
    const bool at_gate = mode_ != Mode::transition && engine_.supports_barriers() && engine_.pending_stage().has_value();
    // (The relay files a member that continues alone in a field of its
    // instance at its stage, 19.15: RESUME tells it the stage. While a stage
    // loads, a join's own one or the next of an ordinary stage change, the
    // engine still names the one it leaves: once the load is done,
    // begin_visit.)
    if (loading) resume_after_load_ = !u.lost_instance && wid_ != 0;
    else if (!u.lost_instance && wid_ != 0 && !is_hub_stage(engine_.stage()))
        send(w::Type::resume, w::encode(w::Resume{inst_, visit_, std::uint8_t(slot_), tick_ ? tick_ - 1 : 0, engine_.stage()}));
    if (u.lost_instance) {
        instance_gone_ = true;
        gone_notice_ = u.restarted ? "The server restarted. Back on your own story." : "The instance has ended.";
        log("the relay no longer knows instance %u (%s): taking the home departure", wid_, u.restarted ? "server restart" : "ended");
        const std::uint8_t others = std::uint8_t(present_ & ~(1u << slot_));
        for (int s = 0; s < 4; ++s)
            if (others & (1u << s)) {
                engine_.mark_leaving(s);
                slot_members_[std::size_t(s)] = kNoMember;
            }
        alone_pending_ = std::uint8_t(alone_pending_ | others); // (go_alone's may still wait for their step)
        present_ = std::uint8_t(1u << slot_);
        wid_ = 0;
        visit_settings_ = config_.own_settings;
        host_ = 0;
    } else {
        // Removed meanwhile: this engine plays on alone until its next
        // barrier, where the server takes it as a lone arrival (round S4
        // uploads its state). (At a gate that barrier is now: it plays
        // nowhere apart, its BARRIER goes with this poll.)
        if (at_gate) log("back at the gate to %s: the barrier goes again", engine_.pending_stage()->c_str());
        else if (wid_ != 0 && is_host()) notice("Reconnected. You play this stage on your own; others can join you at the next one.");
        else if (wid_ != 0) notice("Reconnected. You're playing apart from " + host_name() + " until the next stage.");
        else if (!hub_) notice("You were removed from the group; you continue on your own.");
        // (The own member in its own slot: the engine keeps slot_; before,
        // slot 0 took it, and its player's tag showed the own account name.)
        slot_members_ = {kNoMember, kNoMember, kNoMember, kNoMember};
        slot_members_[std::size_t(slot_)] = member_id_;
    }
    info_stale_ = 0xF;
    inst_ = u.inst;
    visit_ = u.visit;
    relay_slot_ = u.slot;
    mode_of_instance_ = w::Mode::hub;
    hub_ = true;
    ticks_.clear();
    events_.clear();
    if (mode_ == Mode::lost || mode_ == Mode::parked || mode_ == Mode::sealed || mode_ == Mode::observing) {
        mode_ = Mode::solo;
        own_pads_.start(tick_);
    }
    if (own_load && !loading) begin_visit(now);
}

bool Session::join_running() const {
    if (!decision_ || resyncing_) return false; // (decision_ stays for the visit: a resync's may name the JOIN it began with)
    if (decision_->decision != w::Decision::join && decision_->decision != w::Decision::co_arrive) return false;
    const Mode mode = mode_ == Mode::lost ? mode_before_lost_ : mode_;
    return mode == Mode::transition || mode == Mode::waiting_state || mode == Mode::catching_up || mode == Mode::observing ||
           (mode == Mode::parked && observer_at_barrier_);
}

bool Session::end_join_unresumed() {
    // The link went between the JOIN's (or the co-arrival's) answer and the
    // own JOIN, and the relay did not keep the join: no state, no JOIN and no
    // other answer comes. The member plays its own load of the stage, slot 0
    // alone, as after a join that failed (before: "Joining..." for good, or a
    // stage whose figure took no input). Nothing of it is uploaded: on_welcome
    // makes it a hub group's (mode_of_instance_) until the next barrier.
    trace("join ends unresumed inst=%u visit=%u tick=%u slot=%d mode=%s", inst_, visit_, tick_, slot_,
          mode_name(mode_ == Mode::lost ? mode_before_lost_ : mode_));
    log("the join of instance %u ended with the connection: this member plays its own load of the stage", inst_);
    stashed_ok_.reset();
    stashed_state_.reset();
    assembler_.reset();
    ticks_.clear();
    events_.clear();
    loading_.clear();
    ready_sent_ = false;
    if (mode_ != Mode::transition) {
        // (While waiting for the state too: after a refused checkpoint the
        // engine there is the target's load, not the own.)
        staff_results(true); // (before the engine is replaced: a fresh one has none)
        // The rules of the group it does not join now: a JOIN names neither
        // the event's rates nor the level sync's order, so the own load was
        // made without. The member stays in the host's instance until its
        // next barrier, and the engine given back holds them, from the
        // target's state on (before that they are the own load's).
        const VisitRules rules{std::uint8_t((decision_->equip_any >> decision_->own_slot) & 1), engine_.bonus_rates(),
                               level_alone(engine_.guest_level(), host_), std::uint8_t(own_kuzuhamon_)};
        if (!engine_.restore(fallback_, &rules)) {
            mode_ = Mode::closed;
            close_reason_ = "The stage could not be restored.";
            return false;
        }
        engine_replaced_ = true;
        engine_.start_online(0, 1);
        engine_.set_split_identity(0);
        engine_.set_replay(false);
        tick_ = 0;
    }
    // (During the load the engine has that solo NEW already, on_barrier_ok;
    // begin_visit goes on by this decision.)
    decision_->decision = w::Decision::new_instance;
    slot_ = 0;
    present_ = 1;
    slot_members_ = {member_id_, kNoMember, kNoMember, kNoMember};
    return true;
}

bool Session::end_resync_unresumed() {
    // The link went during a resync the relay did not keep: the member plays
    // on in its own slot, from its own engine or from where the replay of the
    // ticks it had ended. fallback_ is no way back: since RESYNC it is the
    // shared visit's load, where slot 0 may be another member's.
    trace("resync ends unresumed inst=%u visit=%u tick=%u slot=%d", inst_, visit_, tick_, slot_);
    resyncing_ = false;
    resync_lead_.reset();
    assembler_.reset();
    loading_.clear();
    ready_sent_ = false;
    staff_answer_finished();
    engine_.set_replay(false);
    engine_.set_split_identity(slot_);
    engine_.set_view_slot(slot_);
    last_own_ = {}; // (the pads held before the resync are no input of now)
    own_pads_.start(tick_);
    mode_ = Mode::solo;
    if (engine_.present_mask() & (1u << slot_)) return true;
    // (A refused checkpoint left a joiner the visit's load, without its player, and the classic state did not come.)
    mode_ = Mode::closed;
    close_reason_ = "The stage could not be restored.";
    return false;
}

void Session::take_decision(const w::BarrierOk& ok) {
    engine_.expect_world(ok);
    trace("decision %u inst=%u visit=%u -> inst=%u visit=%u stage=%s slot=%u mode=%u delay=%u co_arrivals=%zu notice=%u", unsigned(ok.decision),
          ok.inst, ok.visit, ok.new_inst, ok.new_visit, ok.stage.c_str(), unsigned(ok.own_slot), unsigned(ok.mode), unsigned(ok.delay),
          ok.co_arrivals.size(), unsigned(ok.notice));
    log("barrier: decision %u to stage %s (instance %u visit %u, slot %u, %s, input delay %u, notice %u)", unsigned(ok.decision), ok.stage.c_str(),
        ok.new_inst, ok.new_visit, unsigned(ok.own_slot), ok.mode == w::Mode::sealed ? "sealed" : ok.mode == w::Mode::solo ? "solo-led" : "hub",
        unsigned(ok.delay), unsigned(ok.notice));
    clear_gestures(); // (here and not in begin_visit: the new visit's may come before the load ends)
    inst_ = ok.new_inst;
    visit_ = ok.new_visit;
    slot_ = ok.own_slot;
    own_kuzuhamon_ = (ok.kuzuhamon & (1u << slot_)) != 0;
    accept_earned_kuzuhamon(own_kuzuhamon_);
    relay_slot_ = -1;
    present_ = ok.present();
    // (The others' players that still waited for a step to go do not come into
    // the new stage: its load takes the answer's slots alone. Left here, the
    // first safe step there removed the own player, in slot 0 by then.)
    alone_pending_ = 0;
    mode_of_instance_ = ok.mode;
    // Round I1a: the instance this visit belongs to (0: home) and how this
    // member came into it (the toast waits for its INSTANCE_INFO).
    const bool was_in = wid_ != 0;
    if (ok.wid != wid_) {
        host_away_until_ = -1;
        // (The level sync's texts start over: another host, or home.)
        level_arrival_.reset();
        level_told_ = level_passed_ = false;
    }
    visit_settings_ = ok.wid ? ok.settings : config_.own_settings;
    wid_ = ok.wid;
    host_ = ok.wid ? ok.host : 0;
    if (ok.decision == w::Decision::dissolve || ok.wid == 0) {
        // (A way home that went straight from the barrier: the engine was
        // parked when the instance turned out gone, so the local departure
        // never ran; its notice comes with the DISSOLVE.)
        if (instance_gone_ && ok.decision == w::Decision::dissolve && !gone_notice_.empty()) notice(std::exchange(gone_notice_, {}));
        instance_gone_ = false;
        leave_wanted_ = false;
        arrival_pending_.reset();
        if (was_in && ok.decision == w::Decision::dissolve)
            notice(level_at_barrier_.lowered() ? "Back on your own story, at your own level " + std::to_string(level_at_barrier_.own) + "."
                                               : std::string("Back on your own story."));
        if (ok.decision == w::Decision::dissolve) follow_quiet_ = false;
    } else if (ok.arrival != w::Arrival::none) {
        arrival_pending_ = ok.arrival;
        arrival_visibility_ = ok.visibility;
        if (instance_ && instance_->wid == ok.wid) arrival_toast();
    }
    if (ok.delay >= 1) set_delay(std::min<int>(ok.delay, 15), "barrier_ok");
    previous_inst_.reset();
    // Who sits where in the new instance (names): the own slot, the
    // co-arrivals; the base group's other members keep their names by slot.
    std::array<std::uint32_t, 4> members{kNoMember, kNoMember, kNoMember, kNoMember};
    for (int s = 0; s < 4; ++s)
        if (const int to = ok.slot_map[std::size_t(s)]; to >= 0 && to < 4) members[std::size_t(to)] = slot_members_[std::size_t(s)];
    for (const auto& c : ok.co_arrivals) members[c.slot & 3u] = c.member;
    members[std::size_t(slot_)] = member_id_;
    slot_members_ = members;
    // (The newest INSTANCE_INFO numbered the stage group before this barrier.)
    info_slots_ = {kNoMember, kNoMember, kNoMember, kNoMember};
    info_stale_ = 0xF;
    // The snapshot's uploader: the base group's member in the lowest new slot.
    uploader_slot_ = -1;
    for (const auto to : ok.slot_map)
        if (to >= 0 && (uploader_slot_ < 0 || to < uploader_slot_)) uploader_slot_ = to;
    if (ok.decision == w::Decision::dissolve) uploader_slot_ = 0;
    if (ok.notice != w::Notice::none) {
        std::string names;
        for (std::size_t i = 0; i < ok.names.size(); ++i) names += (i ? (i + 1 == ok.names.size() ? " and " : ", ") : "") + ok.names[i];
        // (Without names: "the group", never "Your friends is ..."; round I1b's
        // integration review, W7e's fallback.)
        const bool named = !names.empty();
        const bool many = ok.names.size() > 1;
        switch (ok.notice) {
        case w::Notice::other_context: {
            // (3.7: without a quest of the own it is theirs that keeps them apart, and says so; on a quest theirs may be another one,
            // none, or the same at another step.)
            const std::string who = named ? names + (many ? " are" : " is") : std::string("the group is");
            if (engine_.session_context_hash() == 0) notice((named ? who : "The group is") + " on a quest; you play this stage on your own.");
            else notice("You are on a quest, and " + who + " not at the same point of it; you play this stage on your own.");
            break;
        }
        case w::Notice::full: notice((named ? names + "'s group" : std::string("The group")) + " is full; you play this stage on your own."); break;
        case w::Notice::too_long:
            notice((named ? names + (many ? " have" : " has") : std::string("The group has")) +
                   " been there too long to catch up; you play this stage on your own.");
            break;
        case w::Notice::hold_expired:
            // (JT4: a travel the relay could not finish in time enters where the player walked in, join design 1.5.)
            if (chosen_travel_) notice((chosen_host_.empty() ? std::string("The host") : chosen_host_) + " was busy; you entered at " + floor_title(ok.stage) + ".");
            else notice("The scene did not end in time; you play this stage on your own.");
            break;
        case w::Notice::went_alone:
            if (chosen_travel_) notice("You entered at " + floor_title(ok.stage) + ".");
            else notice("You went alone.");
            break;
        case w::Notice::join_failed:
            if (follow_quiet_) break; // (FOLLOW END said why; the way home follows)
            notice("Joining " + (named ? names : std::string("the group")) + " failed; you play this stage on your own."); break;
        default: break;
        }
    }
}

// ---- the world (round I1a, 19.5.6)
namespace {
const char* visibility_name(w::Visibility v) {
    switch (v) {
    case w::Visibility::friends: return "Friends";
    case w::Visibility::private_: return "Private";
    default: return "Public";
    }
}
} // namespace

void Session::arrival_toast() {
    if (!arrival_pending_ || !instance_ || instance_->wid != wid_ || wid_ == 0) return;
    const auto arrival = *arrival_pending_;
    arrival_pending_.reset();
    const std::string host = host_name();
    if (!is_host() && config_.character_run.active() && !mixed_world()) {
        const std::string line = host + " plays the normal game. Your Randomizer settings rest here.";
        chat_system(line, now_);
        trace("%s", line.c_str());
    }
    std::string host_stage;
    for (const auto& m : instance_->members)
        if (m.member == host_) host_stage = m.stage;
    const std::string where = host_stage.empty() ? std::string() : " " + host + " is in " + stage_title(host_stage) + ".";
    // (Round I1b, 19.5.3: a row the player chose in the prompt: the guest's
    // toast, and where the host is when he is elsewhere; I1a's "You joined"
    // stays for an arrival nobody asked, the relay's choice.)
    const bool chosen = chosen_join_;
    chosen_join_ = false;
    // ({MENU}: the F1 menu's button as the device in use shows it, View /
    // Back / Share / Minus or F1; round I1b's integration review.)
    switch (arrival) {
    case w::Arrival::new_instance: notice(std::string("New instance (") + visibility_name(arrival_visibility_) + ").  {MENU} Online menu"); break;
    case w::Arrival::auto_join:
        if (!chosen) notice("You joined " + host + "'s instance." + where + "  Leave: {MENU} Online menu");
        break;
    case w::Arrival::co_arrival: notice("You arrived together with " + host + ": you're a guest in " + host + "'s story."); break;
    case w::Arrival::guest_new:
        if (!chosen) notice("You joined " + host + "'s instance." + where + "  Leave: {MENU} Online menu");
        else if (!where.empty()) notice(where.substr(1));
        break;
    default: return;
    }
    // The guest's sentence also says at which level he plays, which the engine
    // knows once his player stands in the stage: level_texts shows it then.
    // (The co-arrival's toast names the guest's story already.)
    if (arrival == w::Arrival::co_arrival) level_arrival_.emplace();
    else if (arrival != w::Arrival::new_instance)
        level_arrival_ = "You're a guest in " + host + "'s story" +
                         (instance_->story_label.empty() ? std::string() : " (" + instance_->story_label + ")") + ". ";
}

// The level sync's texts (protocol 59), after a live step. They follow how the
// own slot plays in the own engine: lowered is a level above the cap, never the
// cap alone (with the item caps for every guest a weaker one has it too). A
// text waits until the player is in control: no load, scene or window.
void Session::level_texts() {
    if (wid_ == 0 || is_host() || arrival_pending_) return; // (arrival_pending_: "You joined ..." comes first)
    const auto level = engine_.level_facts(slot_);
    if (level.own == 0) return;
    // (Two friends of about the same level may cross the cap with every
    // level-up: going above it is told once per instance, the own level again
    // only to a player who was told that he is lowered.)
    const bool above = level.lowered() && !level_told_ && !level_passed_;
    const bool released = !level.lowered() && level_told_;
    if (!level_arrival_ && !above && !released) return;
    const auto facts = engine_.presence(slot_);
    if (!facts.in_stage || facts.defeated || facts.hidden || facts.figure_hidden) return; // (defeated: also before the player's entry)
    const std::string plays = plays_at_text(level.played()) + ".";
    // (Into the chat log too, as WORLD_NOTICE's toasts.)
    const auto tell = [&](const std::string& text) {
        notice(text);
        chat_system(text, now_, true);
    };
    if (level_arrival_) {
        if (level.lowered()) tell(*level_arrival_ + plays + " Your own level " + std::to_string(level.own) + " and your items stay yours.");
        else if (const int items = engine_.items_capped_at(slot_); items > 0)
            tell(*level_arrival_ + "Your level and items stay yours, but " + items_cap_text(items, false));
        else if (!level_arrival_->empty()) notice(*level_arrival_ + "Your level, items and Digimon stay yours.");
        level_arrival_.reset();
    } else if (above) {
        tell("You are above " + host_name() + "'s range now. " + plays);
        level_passed_ = true;
    } else {
        tell("You play at your own level again.");
    }
    level_told_ = level.lowered();
}

// The level sync's order for an engine this member plays alone in slot 0. The
// exempt slot of a stage group's order is the group's own numbering, and the
// host often has slot 0 there: alone it is slot 0 only for the host himself.
engine::GuestLevel Session::level_alone(const engine::GuestLevel& order, std::uint32_t host) const {
    return order.exempting(host != 0 && host == member_id_ ? std::uint8_t(0) : engine::GuestLevel::no_slot);
}

void Session::on_world_notice(const w::WorldNotice& m) {
    // (Release 0.2.6: the toasts of WORLD_NOTICE also go into the chat log as
    // system lines, so the log tells what happened while one looked away.)
    const std::size_t toasts = notices_.size();
    on_world_notice_toasts(m);
    for (std::size_t i = toasts; i < notices_.size(); ++i) chat_system(notices_[i], now_, true);
}

void Session::on_world_notice_toasts(const w::WorldNotice& m) {
    if (!m.name.empty()) names_[m.member] = m.name;
    const std::string name = m.name.empty() ? member_name(m.member) : m.name;
    switch (m.kind) {
    case w::NoticeKind::joined:
        if (m.member != member_id_) notice(name + " joined.");
        break;
    case w::NoticeKind::left:
        // (The host's leave ended the instance: "Kim left. The instance ends."
        // said it already; round I1b's integration review.)
        if (m.member != member_id_ && m.member != ended_by_) notice(name + " left.");
        remote_.erase(m.member);
        vr_members_.erase(m.member);
        remote_styles_.erase(m.member);
        tracks_.forget(m.member);
        lagging_members_.erase(m.member);
        away_members_.erase(m.member);
        break;
    case w::NoticeKind::went_to:
        // (With the floor, as the go-along texts: "Kim went to Sand Labyrinth
        // B2."; round I1b's integration review.)
        if (m.member != member_id_ && !m.text.empty()) notice(name + " went to " + (config_.floor_name ? config_.floor_name(m.text) : stage_title(m.text)) + ".");
        break;
    case w::NoticeKind::apart:
        // (Round I1b's integration: the stage group's own LEAVE toast went;
        // a member taken out by lag or a split barrier stays in the instance.)
        if (m.member != member_id_) notice(name + " plays apart for now.");
        break;
    case w::NoticeKind::visibility:
        notice(name + " made the instance " + visibility_name(w::Visibility(std::min<std::uint32_t>(m.argument, 2))) + ".");
        break;
    case w::NoticeKind::removed:
        // (The notice names the host; it comes before INSTANCE_INFO's wid 0.)
        notice("You were removed from " + (name.empty() ? host_name() : name) + "'s instance.");
        break;
    case w::NoticeKind::host_away:
        // (A running line with its countdown, overlay().status; the relay
        // repeats the notice every few seconds with the seconds left.)
        host_away_name_ = name;
        host_away_until_ = now_ + double(m.argument);
        break;
    case w::NoticeKind::host_back:
        host_away_until_ = -1;
        notice(name + " is back.");
        break;
    case w::NoticeKind::ended:
        host_away_until_ = -1;
        ended_by_ = m.member;
        // 19.6.10: an engine playing on apart from its instance after a
        // reconnect (no stage group of the instance holds it, so no HOME
        // comes for it) takes the home departure itself; its next barrier
        // is the relay's DISSOLVE with the own story.
        if (wid_ != 0 && mode_of_instance_ == w::Mode::hub && !is_hub_stage(engine_.stage()) && !instance_gone_) {
            instance_gone_ = true;
            gone_notice_.clear();
            if (!holds_own_story()) forget_foreign_visit();
            log("instance %u ended while this engine plays apart from it: taking the home departure", wid_);
        }
        switch (w::EndReason(m.argument)) {
        case w::EndReason::host_left: notice(name + " left. The instance ends."); break;
        case w::EndReason::host_defeated: notice(name + " was defeated. The instance ends."); break;
        case w::EndReason::host_lost: notice(name + " did not come back. The instance ends."); break;
        case w::EndReason::staff: notice("A moderator ended this instance."); break;
        case w::EndReason::server_stop: notice("The server restarted. Back on your own story."); break;
        default: notice("The instance has ended."); break;
        }
        break;
    case w::NoticeKind::lagging: lagging_members_.insert(m.member); break;
    case w::NoticeKind::lag_over: lagging_members_.erase(m.member); break;
    case w::NoticeKind::shared_progress: notice("Shared story progress saved to your story."); break;
    case w::NoticeKind::restart_in: notice("Server restart in " + std::to_string(m.argument) + " s."); break;
    case w::NoticeKind::report:
        // (Round I1b: the answer to REPORT; 19.5.6's "Report sent. Thank you.")
        switch (w::ReportResult(m.argument)) {
        case w::ReportResult::sent: notice("Report sent. Thank you."); break;
        case w::ReportResult::limit: notice("You can't send more reports today."); break;
        case w::ReportResult::not_available: notice((name.empty() ? std::string("This player") : name) + " is not available."); break;
        default: notice("Couldn't send the report. Try again later."); break;
        }
        break;
    case w::NoticeKind::go_refused: on_go_refused(m); break;
    default: break; // kinds of later rounds (friends, party)
    }
}

bool Session::can_leave_now() const {
    return wid_ && (mode_ == Mode::solo || mode_ == Mode::sealed) &&
           mode_of_instance_ != w::Mode::hub && connected() && !resume_after_lost_;
}

bool Session::leave_instance(bool idle) {
    if (wid_ == 0 || (idle && (!can_leave_now() || leave_wanted_))) return false;
    direct_.forget();
    leave_wanted_ = true;
    send_pending_leave(idle);
    // (Not sent yet: a barrier, a load, a catch-up, a reconnect, or an engine
    // playing on apart from its instance, whose INTENT the relay files under
    // its home instance and ignores; its next stage is decided inside the
    // instance, and the wish goes then.)
    if (leave_wanted_) notice("You leave the instance as soon as this stage allows it.");
    return true;
}

void Session::send_pending_leave(bool idle) {
    if (wid_ == 0) {
        leave_wanted_ = false;
        return;
    }
    if (!can_leave_now()) return;
    send(w::Type::intent, w::encode(w::Intent{inst_, visit_, w::IntentKind::leave, idle ? 1 : 0}));
    trace("leave instance wid=%u inst=%u visit=%u", wid_, inst_, visit_);
    log("leave instance %u (INTENT leave)", wid_);
    leave_wanted_ = false;
}

void Session::forget_foreign_visit() {
    visit_owner_ = std::make_pair(kNoMember, std::uint8_t(0));
    confirmed_.reset();
    lines_.clear();
    story_last_ = {};
    story_retry_at_ = 0;
    moved_on_noticed_.reset();
}

bool Session::set_visibility(w::Visibility visibility) {
    if (wid_ == 0 || !connected()) return false;
    send(w::Type::instance_op, w::encode(w::InstanceOp{w::InstanceOpKind::visibility, std::uint32_t(visibility)}));
    return true;
}

std::uint32_t Session::member_by_name(std::string_view name) const {
    auto lower = [](std::string_view s) {
        std::string out(s);
        for (auto& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
        return out;
    };
    const auto wanted = lower(name);
    for (const auto& [id, n] : names_)
        if (lower(n) == wanted) return id;
    return kNoMember;
}

bool Session::may_remove() const {
    if (wid_ == 0 || !instance_ || instance_->wid != wid_) return false;
    return host_ == member_id_ || instance_->role == w::Role::staff;
}

bool Session::remove_member(std::uint32_t member) {
    if (!connected() || !may_remove() || member == member_id_ || member == host_ || member == kNoMember) return false;
    // (Only a member the instance lists: an unknown id would reach the relay for nothing.)
    if (std::none_of(instance_->members.begin(), instance_->members.end(), [&](const w::InstanceMember& m) { return m.member == member; }))
        return false;
    send(w::Type::instance_op, w::encode(w::InstanceOp{w::InstanceOpKind::remove, member}));
    trace("remove member=%u wid=%u", member, wid_);
    log("remove member %u from instance %u", member, wid_);
    return true;
}

bool Session::report(std::uint32_t member, w::ReportReason reason) {
    if (!connected() || member == member_id_ || member == kNoMember) return false;
    // (The instance both share: this engine's when the reported member is in it now.)
    std::uint32_t wid = 0;
    if (instance_ && instance_->wid != 0)
        for (const auto& m : instance_->members)
            if (m.member == member) wid = instance_->wid;
    send(w::Type::report, w::encode(w::Report{member, reason, wid}));
    trace("report member=%u reason=%u wid=%u", member, unsigned(reason), wid);
    log("report member %u, reason %u", member, unsigned(reason));
    return true;
}

// ---- The shared clock. The host restores before every pass, including
// the ones without a new sealed tick. Nothing here commits a guessed step.
void Session::report_rollback() {
    if (!rollback_started_) return;
    const auto window = frontier_.take_window();
    link_sample_.ticks += window.ticks;
    link_sample_.corrected += window.corrected;
    if (!window.ticks && !window.rerun && !window.falls) return;
    const auto line = rollback_line(window);
    trace("%s", line.c_str());
    log("%s", line.c_str());
    const auto& cost = frontier_.cost();
    log("prediction budget: %d ticks, limit %d, fallback %s", cost.affordable(), cost.limit(), delayed_by_name(cost.delayed()));
}

int Session::prediction_ticks() const {
    return rollback_active() ? int(std::lround(frontier_.p())) : 0;
}

std::string Session::delay_details() const {
    if (mode_ != Mode::sealed) return "No shared input buffer in this stage.";
    auto label = "Server buffer: " + std::to_string(delay()) + " ticks. ";
    if (!rollback_active()) return label + "Prediction off.";
    switch (frontier_.cost().delayed()) {
    case DelayedBy::cost: return label + "Prediction paused for frame time. Retrying automatically.";
    case DelayedBy::exceptions: return label + "Prediction paused after errors until the next stage.";
    case DelayedBy::resyncs: return label + "Prediction paused after resyncs until the next stage.";
    default: return label + "Local prediction: " + std::to_string(prediction_ticks()) + " ticks.";
    }
}

void Session::stop_rollback() {
    report_rollback();
    rollback_started_ = rollback_pass_ = rollback_sampled_ = rollback_backlog_ = false;
}

void Session::note_sealed(std::uint32_t tick, const w::TickBody& body) {
    // The delay belongs to the playout clock. Its tick need not have run
    // and may already have passed on that clock when this sealed tick comes.
    for (const auto& e : body.events)
        if (e.kind == w::EventKind::delay && e.slot == slot_) frontier_.delay_event(tick, e.delay);
    if (body.present & (1u << slot_)) frontier_.sealed_pad(tick, body.pads[std::size_t(slot_)]);
}

void Session::begin_clock(BeginClock how) {
    stats_.clear_recent(); // discard solo / previous stage samples, keep the session totals
    if (!rollback_enabled_) return;
    stop_rollback();
    TickPads last;
    last.present = present_;
    for (std::size_t i = 0; i < last.pads.size(); ++i)
        if (present_ & (1u << i)) last.pads[i] = quantize_pad(last_pads_[i]);
    frontier_.begin({tick_, delay_, slot_, how != BeginClock::join, last});
    rollback_started_ = true;
    if (how == BeginClock::join) {
        // This observer's JOIN is part of the current real step. Its first
        // d pads start one tick later and go on the wire exactly once.
        for (const auto& own : frontier_.join(delay_, last_own_)) send_input_ahead(own.tick, own.pad);
    } else {
        // Either start_pads just primed the line or a leader has been
        // sending through JOIN_AT. Preserve its pending edges and flicks.
        frontier_.inherit(own_pads_);
    }
    // A load, catch-up, resync or pending JOIN can already have received
    // ticks of this visit. Only their own new slot belongs to this stream.
    for (auto it = ticks_.lower_bound(tick_); it != ticks_.end(); ++it) note_sealed(it->first, it->second);
}

int Session::plan_rollback(double elapsed, std::uint32_t through) {
    if (frontier_.confirmed() != tick_ || frontier_.guessing()) throw std::logic_error("rollback: unconfirmed session pass");
    stats_.cancel_predictions(); // a picture that never reached presented()
    rollback_pass_ = true;
    rollback_sampled_ = false;
    auto ends = lead_from_;
    for (auto it = ticks_.find(tick_); it != ticks_.end() && it->first < through && !ends; ++it)
        for (const auto& e : it->second.events)
            if (e.kind == w::EventKind::lead_from) ends = e.tick;
    const auto plan = frontier_.pass({elapsed, through, ends && *ends <= through});
    set_delay(frontier_.delay(), "delay_event");
    rollback_backlog_ = plan.backlog;
    rollback_changed_ = plan.confirm != 0;
    if (rollback_backlog_) {
        ++backlog_runs_;
        trace("backlog inst=%u visit=%u tick=%u waiting=%u run=%d", inst_, visit_, tick_, through - tick_, plan.confirm);
    }
    // A leader continuing alone must also run the solo ticks of the
    // already shown picture. They are real steps and go in the solo LOG.
    const auto after = tick_ + std::uint32_t(plan.confirm);
    if (ends && *ends <= after && frontier_.settled() > after) return int(frontier_.settled() - tick_);
    return plan.confirm;
}

bool Session::rollback_redraw() const {
    return !rollback_active() || !rollback_pass_ || rollback_changed_ || story_hold_ || !frontier_.reusable();
}

void Session::rollback_reuse() {
    if (rollback_redraw()) throw std::logic_error("rollback: missing picture");
    frontier_.reuse();
}

std::optional<std::array<PadSample, 4>> Session::next_guess(Hold hold, std::optional<double> execution) {
    if (!rollback_active() || !rollback_pass_ || !rollback_sampled_) return std::nullopt;
    // The driver passes the hold of the current picture. Never ask the
    // engine here: it can be showing a guess.
    if (story_hold_) hold = Hold::loading;
    TickPads peers{};
    if (direct_open_) {
        for (int s = 0; s < 4; ++s) {
            if (s == slot_ || !(present_ & (1u << s))) continue;
            if (const auto sample = direct_.query(s, frontier_.shown())) {
                peers.present |= std::uint8_t(1u << s);
                peers.pads[std::size_t(s)] = *sample;
            }
        }
    }
    const auto guess = frontier_.next_guess(hold, peers.present ? &peers : nullptr);
    if (!guess) return std::nullopt;
    direct_predictions_ += unsigned(std::popcount(unsigned(peers.present & guess->pads.present)));
    if (guess->pads.present & (1u << slot_))
        stats_.predicted(visit_, guess->tick, execution.value_or(now_), rollback_sample_step_, guess->pads.pads[std::size_t(slot_)]);
    std::array<PadSample, 4> pads{};
    for (std::size_t i = 0; i < pads.size(); ++i)
        pads[i] = dequantize_pad(guess->pads.pads[i], (guess->pads.present & (1u << i)) != 0);
    return pads;
}

void Session::rollback_failed() {
    stats_.cancel_predictions();
    frontier_.failed();
}

void Session::rollback_end_pass(double elapsed, double frame_ms, double work_ms, double diagnostic_ms) {
    if (!rollback_active() || !rollback_pass_) return;
    frontier_.end_pass(work_ms);
    // Only passes with a restore participate in the whole-pass budget.
    // Individual steps and commits are measured on both paths.
    frontier_.cost().pass(elapsed, frame_ms, frontier_.guessing() ? std::max(0.0, work_ms - diagnostic_ms) : 0);
    rollback_pass_ = false;
}

// ---- steps
int Session::steps_allowed(int host_steps, double elapsed) {
    switch (mode_) {
    case Mode::solo:
    case Mode::transition: return host_steps;
    case Mode::sealed:
    case Mode::observing: {
        // Only consecutive ticks from the next one count as waiting.
        std::size_t waiting = 0;
        for (auto it = ticks_.find(tick_); it != ticks_.end() && it->first == tick_ + waiting; ++it) ++waiting;
        if (rollback_active()) return plan_rollback(elapsed, tick_ + std::uint32_t(waiting));
        int due = pace_.due_steps(elapsed, waiting);
        if (due == 0 && mode_ == Mode::sealed && waiting > 0 && !pace_.primed()) {
            // A sealed stretch whose end is in hand (LEAD_FROM among its
            // events: JOIN_REQ home or an orphan JOIN_AT, where the relay
            // seals J alone and the member leads alone from J + 1) never fills
            // the playout buffer: its ticks run one a pass (round I1a's
            // integration, W6: the member froze at J for good).
            auto it = ticks_.find(tick_);
            for (std::size_t k = 0; k < waiting && due == 0; ++k, ++it)
                for (const auto& e : it->second.events)
                    if (e.kind == w::EventKind::lead_from && e.tick <= tick_ + std::uint32_t(waiting)) due = 1;
        }
        if (pace_.catching_up()) {
            ++backlog_runs_;
            trace("backlog inst=%u visit=%u tick=%u waiting=%zu run=%d", inst_, visit_, tick_, waiting, due);
        }
        return due;
    }
    default: return 0;
    }
}

double Session::present_phase() const { return paces() ? std::clamp(rollback_active() ? frontier_.phase() : pace_.phase(), 0.0, 1.0) : 0.0; }

double Session::present_accumulator(double host_accumulator) {
    switch (mode_) {
    case Mode::solo:
    case Mode::transition: held_present_ = host_accumulator; break;
    case Mode::sealed:
    case Mode::observing: held_present_ = present_phase() * kFieldSeconds; break;
    default: break; // (no steps run: the picture holds where it stood)
    }
    return held_present_;
}

bool Session::step_ready() const {
    // (The Game Start's hold, round G-core: the title waits for the room story.)
    if (story_hold_) return false;
    if (stage_undecided()) return false;
    switch (mode_) {
    case Mode::solo:
    case Mode::transition: return true;
    case Mode::sealed:
        // A JOIN or a finished load may have just changed clocks in the
        // middle of a pass. Plan this clock first.
        if (rollback_active() && !rollback_pass_) return false;
        return ticks_.contains(tick_) || (lead_from_ && tick_ >= *lead_from_);
    case Mode::observing: return ticks_.contains(tick_);
    default: return false;
    }
}

std::array<PadSample, 4> Session::pads_of(const w::TickBody& body) const {
    std::array<PadSample, 4> pads{};
    for (int s = 0; s < 4; ++s) {
        const bool here = (body.present & (1u << s)) != 0;
        pads[std::size_t(s)] = dequantize_pad(body.pads[std::size_t(s)], here);
    }
    return pads;
}

bool Session::apply_events(bool replaying) {
    bool changed = false;
    // A membership event (join, leave, intent) waits for a step the instance
    // allows it (6.5), and the membership events behind it wait with it in
    // their order; LEAD_FROM and DELAY are no simulation events and never
    // wait behind them (a partner who left during the next stage's load:
    // its LEAVE waits for the end of the entry scene, but LEAD_FROM must
    // let the remaining member lead alone at its tick, or nobody seals the
    // ticks it waits for; S19b on real game clients).
    bool held = false;
    event_held_ = join_held_ = false; // (menu_yield)
    bool own_join_held = false;
    // Round I1b (19.30.7): the GO events of this step, applied together (one
    // Engine::online_go per target) before the next membership event and at
    // the end.
    std::vector<w::Event> gos;
    for (auto it = events_.begin(); it != events_.end() && it->tick <= tick_;) {
        const auto& e = it->event;
        const bool staff_join = e.kind == w::EventKind::join && w::staff_spawn(e.spawn);
        const int spawn = staff_join ? e.spawn & 3 : e.spawn;
        if (e.kind == w::EventKind::leave && e.slot == slot_ && !replaying && mode_ == Mode::sealed) {
            // The server took this member out (6.9, 6.10: lag, a resync too
            // long, too many resyncs, a missing hash): it plays on alone.
            if (!gos.empty()) apply_gos(gos, replaying);
            go_alone();
            return true;
        }
        if (e.kind == w::EventKind::join || e.kind == w::EventKind::leave || e.kind == w::EventKind::intent || e.kind == w::EventKind::home ||
            e.kind == w::EventKind::go) {
            w::NotJoinable reason{};
            // (The GOs before a membership event apply first, and the event is
            // checked against the engine after them, 6.5: their fork and
            // departure make the step unsafe, and the event waits; before, it
            // was applied right after them, in the leavers' copy too.)
            if (!held && e.kind != w::EventKind::go && !gos.empty()) apply_gos(gos, replaying);
            // (A travel JOIN, 0.2.6, also waits up to 3 s for a member ready
            // to stand next to: Engine::join_spawn_waits, the same decision on
            // every machine from the same state and the same ticks.)
            if (!held && e.kind == w::EventKind::join) {
                // Only a relay-stamped staff JOIN can pass a boss lock. It
                // still waits for the entry demo, shared menus and forks.
                const bool ready = engine_.joinable(reason) ||
                                   (staff_join && reason == w::NotJoinable::boss && engine_.membership_safe());
                held = !ready || engine_.join_spawn_waits(spawn, tick_ - it->tick);
                if (ready && held && (tick_ - it->tick) % 60 == 0)
                    trace("join waits inst=%u visit=%u tick=%u slot=%d spawn=%u waited=%u%s", inst_, visit_, tick_, int(e.slot), unsigned(e.spawn),
                          tick_ - it->tick, replaying ? " (replay)" : "");
            } else if (!held) held = !engine_.membership_safe();
            if (held && e.kind == w::EventKind::go && tick_ >= it->tick + engine::kGoExpiryTicks) {
                // A GO not applied within 300 ticks after its tick expires on
                // every engine alike; the membership events behind it go on
                // (they wait for their own step).
                trace("go expired inst=%u visit=%u tick=%u slot=%d stamped=%u%s", inst_, visit_, tick_, int(e.slot), it->tick,
                      replaying ? " (replay)" : "");
                if (e.slot == slot_) go_expired(replaying);
                it = events_.erase(it);
                changed = true;
                continue;
            }
            if (held) {
                if (e.kind == w::EventKind::join || e.kind == w::EventKind::leave || e.kind == w::EventKind::home) event_held_ = true;
                if (e.kind == w::EventKind::join) {
                    join_held_ = true;
                    if (e.slot == slot_ && mode_ == Mode::observing) own_join_held = true;
                }
                // 6.5: a LEAVE whose tick came plays the neutral, connected
                // pad from here, and the leader's pad answers its prompts
                // and windows, so the step the LEAVE waits for comes (an exit
                // prompt or a status window it left open has no time limit).
                if (e.kind == w::EventKind::leave) engine_.mark_leaving(e.slot);
                ++it;
                continue;
            }
        }
        const int slot = e.slot;
        switch (e.kind) {
        case w::EventKind::join: {
            // (The member a travel stands next to, -1: the entrance point; read before the JOIN changes anything, as the
            // engine decides it. A trace only.)
            const int anchor = engine_.join_anchor(spawn);
            if (!engine_.join_player(slot, e.carry, e.point, spawn, e.kuzuhamon)) {
                // A carry the engine could not read: every member drops this
                // join alike (the same bytes).
                trace("join dropped inst=%u visit=%u tick=%u slot=%d (damaged carry)", inst_, visit_, tick_, slot);
                if (slot == slot_ && (mode_ == Mode::observing || mode_ == Mode::catching_up)) {
                    mode_ = Mode::closed;
                    close_reason_ = "Joining the group failed.";
                }
                break;
            }
            engine_.set_equip_any(slot, e.equip_any);
            present_ = std::uint8_t(present_ | (1u << slot));
            drop_gestures(slot, tick_);
            // (Its member: name_slots after this pass, by INSTANCE_INFO's row slot.)
            trace("join applied inst=%u visit=%u tick=%u slot=%d present=%x spawn=%u stamped=%u anchor=%d%s", inst_, visit_, tick_, slot,
                  unsigned(present_), unsigned(e.spawn), it->tick, anchor, replaying ? " (replay)" : "");
            if (!replaying) log("join: slot %d joined at tick %u (present %x)", slot, tick_, unsigned(present_));
            if (!replaying) trace_dump_until_ = tick_ + 900; // (DW4_TRACE_TICKSTATE_EVERY, development builds)
            // (No toast: the relay's WORLD_NOTICE says "<name> joined." when a
            // member takes a seat, "<name> went to <stage>." when one comes from
            // another stage of the instance (19.5.6). The stage group's own
            // "<name> joined" was a rooms leftover: the host got both, or "A
            // player joined" for a member INSTANCE_INFO no longer listed; round
            // I1b's integration.)
            if (slot == slot_ && mode_ == Mode::observing) {
                own_kuzuhamon_ = e.kuzuhamon;
                become_member(now_);
            }
            break;
        }
        case w::EventKind::leave:
            trace("leave applied inst=%u visit=%u tick=%u slot=%d", inst_, visit_, tick_, slot);
            if (!replaying) log("leave: slot %d left at tick %u", slot, tick_);
            // (No toast, as for a JOIN: WORLD_NOTICE's "<name> left." or
            // "<name> went to <stage>." tells it, 19.5.6.)
            engine_.remove_player(slot);
            present_ = std::uint8_t(present_ & ~(1u << slot));
            slot_members_[std::size_t(slot)] = kNoMember;
            drop_gestures(slot, tick_ + kGestureLead); // (the last one may have been announced)
            break;
        case w::EventKind::intent: engine_.intent(slot, w::IntentKind(e.intent_kind), e.argument); break;
        case w::EventKind::home: {
            // 19.6.5: exactly the mask takes the home departure (a fork of
            // ForkKind::home for part of the present slots; after_step reports it).
            const bool own = (e.mask & (1u << slot_)) != 0;
            trace("home applied inst=%u visit=%u tick=%u mask=%x reason=%u%s", inst_, visit_, tick_, unsigned(e.mask), unsigned(e.reason),
                  replaying ? " (replay)" : "");
            engine_.home(e.mask);
            if (!replaying && own) log("home: this member takes the home departure at tick %u (reason %u)", tick_, unsigned(e.reason));
            break;
        }
        case w::EventKind::go: gos.push_back(e); break;
        case w::EventKind::bridge:
            engine_.merge_bridge(e.bridge);
            break;
        case w::EventKind::bonus:
            trace("bonus inst=%u visit=%u tick=%u exp=%u bits=%u drop=%u xdata=%u colors=%u/%u/%u/%u/%u mods=%u/%u party=%u boss=%u flags=%u%s",
                  inst_, visit_, tick_, unsigned(e.bonus.exp), unsigned(e.bonus.bits), unsigned(e.bonus.drop), unsigned(e.bonus.xdata),
                  unsigned(e.bonus.color[0]), unsigned(e.bonus.color[1]), unsigned(e.bonus.color[2]), unsigned(e.bonus.color[3]),
                  unsigned(e.bonus.color[4]), unsigned(e.bonus.mods), unsigned(e.bonus.mods_min), unsigned(e.bonus.party),
                  unsigned(e.bonus.boss), unsigned(e.bonus.flags), replaying ? " (replay)" : "");
            engine_.set_bonus_rates(e.bonus);
            break;
        case w::EventKind::level_cap:
            // The level sync's order, at its tick (it never waits behind a held
            // membership event). The engine moves each slot to it in the first
            // step that allows it, the same on every member.
            trace("level_cap inst=%u visit=%u tick=%u cap=%u grade=%u host=%u flags=%u%s", inst_, visit_, tick_, unsigned(e.guest_level.cap),
                  unsigned(e.guest_level.grade), unsigned(e.guest_level.host), unsigned(e.guest_level.flags), replaying ? " (replay)" : "");
            engine_.set_guest_level(e.guest_level);
            break;
        case w::EventKind::staff:
            // A relay can seal the final TP while the corresponding JOIN
            // still waits for a safe frame. Both the actor and destination
            // must belong to this membership before resolving the slots.
            if (e.staff_op == std::uint8_t(engine::StaffOpKind::teleport)) {
                if (e.staff_args[0] < 0) break; // private hub messages only
                if (e.staff_args[1] == 1 && held && std::any_of(events_.begin(), it, [&](const auto& earlier) {
                        return earlier.event.kind == w::EventKind::join &&
                               (earlier.event.slot == slot || earlier.event.slot == e.staff_args[0]);
                    })) {
                    ++it;
                    continue;
                }
            }
            // Release 0.2.6, the other GM tools: at their tick, never behind a
            // waiting membership event (the engine keeps its queue until the slot
            // is staff-safe, and changes nothing before the step's pass, so
            // the GOs of the step stay one group).
            trace("staff event inst=%u visit=%u tick=%u slot=%d op=%u id=%u stamped=%u%s", inst_, visit_, tick_, slot, unsigned(e.staff_op),
                  e.staff_id, it->tick, replaying ? " (replay)" : "");
            engine_.staff(e, tick_ - it->tick);
            break;
        case w::EventKind::test:
            // Round I1b's scenario hooks: only development builds apply them
            // (a relay stamps them only with its test options on), in their
            // order with the GOs of the step.
#ifdef DW4_ONLINE_DEV
            if (!gos.empty()) apply_gos(gos, replaying);
            trace("test hook applied inst=%u visit=%u tick=%u slot=%d hook=%u argument=%d%s", inst_, visit_, tick_, slot, unsigned(e.hook),
                  int(e.argument), replaying ? " (replay)" : "");
            engine_.test_hook(slot, w::TestHook(e.hook), e.argument);
#endif
            break;
        // LEAD_FROM and DELAY are for the member that plays now: never from a
        // replayed history or while observing (a joiner before its JOIN). A
        // resync replays the member's own instance: a LEAD_FROM there that
        // the replay reaches is its own (the partner left during the
        // catch-up; finish_resync leads alone), and its own DELAY counts.
        case w::EventKind::lead_from:
            if (!replaying && mode_ == Mode::sealed) lead_from_ = e.tick;
            else if (replaying && resyncing_) resync_lead_ = e.tick;
            break;
        case w::EventKind::delay:
            if (slot == slot_ && replaying && resyncing_) set_delay(std::clamp(int(e.delay), 1, 15), "delay_replayed");
            // A travel JOIN in this slot can already have been stamped
            // while its player still waits to spawn. This DELAY is ours,
            // not a previous occupant's: prime with it when the JOIN runs.
            if (rollback_enabled_ && slot == slot_ && !replaying && own_join_held)
                set_delay(std::clamp(int(e.delay), 1, 15), "delay_held");
            if (slot == slot_ && !replaying && mode_ == Mode::sealed && !rollback_active()) {
                // From this step's sample on (6.4, PadStream): a longer
                // delay sends it for the ticks in between too, a shorter one
                // sends nothing until the pads sent run out.
                set_delay(std::clamp(int(e.delay), 1, 15), "delay_event");
            }
            break;
        }
        it = events_.erase(it);
        changed = true;
    }
    if (!gos.empty()) apply_gos(gos, replaying);
    if (changed) name_slots();
    if (!own_join_held) own_join_held_since_ = -1;
    else if (own_join_held_since_ < 0) own_join_held_since_ = now_;
    return changed;
}

void Session::send_pad(std::uint32_t tick, w::WirePad pad) {
    stats_.sampled(visit_, tick, now_, steps_, pad);
    if (mode_ == Mode::sealed && backlog_run()) {
        // A backlog run at once (a stall of this game, a resume): the relay
        // sealed this tick already, its late pad goes with the others of the
        // run. What is left there of a press the group saw and let go of
        // meanwhile would count as a second one (PadStream::late).
        if (ticks_.contains(tick)) return queue_late_pad(tick, pad);
        flush_late_pads();
        if (rollback_active()) frontier_.late(tick, {&pad, 1});
        else own_pads_.late({&pad, 1});
    }
    send_input_ahead(tick, pad);
}

void Session::send_input_ahead(std::uint32_t tick, const w::WirePad& pad) {
    flush_late_pads(); // (in tick order)
    const w::Input input{inst_, visit_, tick, {pad}};
    if (direct_open_ && rollback_active()) direct_.send(input);
    send(w::Type::input, w::encode(input));
}

void Session::queue_late_pad(std::uint32_t tick, const w::WirePad& pad) {
    auto& b = late_pads_;
    if (!b.pads.empty() && (b.inst != inst_ || b.visit != visit_ || b.first + std::uint32_t(b.pads.size()) != tick)) flush_late_pads();
    if (b.pads.empty()) {
        b.inst = inst_;
        b.visit = visit_;
        b.first = tick;
    }
    b.pads.push_back(pad);
    if (b.pads.size() >= w::kMaxInputPads) flush_late_pads();
}

void Session::flush_late_pads() {
    auto& b = late_pads_;
    if (b.pads.empty()) return;
    if (rollback_active()) frontier_.late(b.first, b.pads);
    else own_pads_.late(b.pads);
    const w::Input input{b.inst, b.visit, b.first, std::move(b.pads)};
    if (direct_open_ && rollback_active()) direct_.send(input);
    send(w::Type::input, w::encode(input));
    b.pads.clear();
}

void Session::start_pads(std::uint32_t first, const w::WirePad& pad) {
    own_pads_.start(first, pad);
    if (delay_ > 0) own_pads_.sample(first, delay_ - 1, pad, [&](std::uint32_t tick, const w::WirePad& p) { send_input_ahead(tick, p); });
}

void Session::take_pads_back(bool lead) {
    auto played = quantize_pad(last_pads_[std::size_t(slot_)]);
    if (!rollback_started_) return own_pads_.take_back(tick_, played);
    lead_pads_.clear();
    if (lead) {
        for (const auto& own : frontier_.shown_own(tick_)) {
            lead_pads_.push_back(own);
            played = own.pad;
        }
    }
    const auto first = tick_ + std::uint32_t(lead_pads_.size());
    stats_.forget_from(visit_, first);
    own_pads_ = frontier_.reclaim(first, played);
    stop_rollback();
}

void Session::start_sealed(const w::WirePad& pad) {
    start_pads(tick_, pad);
    pace_.reset();
    mode_ = Mode::sealed;
    begin_clock(BeginClock::load);
    last_tick_at_ = now_;
}

std::array<PadSample, 4> Session::step_pads(const PadSample& local, double now) {
    now_ = now;
    in_step_ = true;
    const auto own = rollback_active() ? last_own_ : quantize_pad(local);
    last_own_ = own; // (also while this member only watches or loads: its first pads are what it holds then)
    std::array<PadSample, 4> pads{};
    switch (mode_) {
    case Mode::sealed:
    case Mode::observing: {
        if (lead_from_ && tick_ >= *lead_from_ && mode_ == Mode::sealed) {
            // From L the remaining member leads alone, resampling with delay 0.
            lead_from_.reset();
            mode_ = Mode::solo;
            take_pads_back(true);
            log_first_ = tick_;
            log_.clear();
            return step_pads(local, now);
        }
        const auto it = ticks_.find(tick_);
        if (it == ticks_.end()) return last_pads_; // the host ran a step it was not given (should not happen)
        w::TickBody body = std::move(it->second);
        ticks_.erase(it);
        const bool observing = mode_ == Mode::observing;
        const bool had_events = !body.events.empty();
        for (auto& e : body.events) events_.push_back({tick_, std::move(e)});
        apply_events(false);
        if (rollback_active()) {
            // become_member can have started the clock in apply_events.
            // Retain pad values only, never actor pointers or event payloads.
            if (observing) note_sealed(tick_, body);
            rollback_tick_ = {body.present, body.pads};
            rollback_event_ = had_events;
        }
        if (mode_ == Mode::sealed) {
            if (body.present & (1u << slot_)) stats_.executed(visit_, tick_, now, steps_, body.pads[std::size_t(slot_)]);
            if (!rollback_active())
                own_pads_.sample(tick_, delay_, own, [&](std::uint32_t tick, const w::WirePad& pad) { send_pad(tick, pad); });
        }
        pads = pads_of(body);
        break;
    }
    case Mode::solo: {
        if (alone_pending_ && engine_.membership_safe()) {
            // Taken out of the group: the others' players go at the first
            // step that allows it (until then they stand, leaving).
            for (int s = 0; s < 4; ++s)
                if (alone_pending_ & (1u << s)) engine_.remove_player(s);
            trace("alone inst=%u tick=%u removed=%x", inst_, tick_, unsigned(alone_pending_));
            alone_pending_ = 0;
        }
        // 19.6.10: the local way home of an engine whose instance is gone,
        // at the first membership-safe step once it is alone.
        if (instance_gone_ && !alone_pending_ && engine_.membership_safe() && !engine_.pending_stage()) {
            if (is_hub_stage(engine_.stage()) || engine_.depart_home()) {
                trace("local way home inst=%u tick=%u stage=%s", inst_, tick_, engine_.stage().c_str());
                instance_gone_ = false;
                if (!gone_notice_.empty()) notice(std::exchange(gone_notice_, {}));
            }
        }
        apply_events(false);
        w::WirePad pad = own;
        if (!lead_pads_.empty()) {
            if (lead_pads_.front().tick != tick_) throw std::logic_error("rollback: gap in shown solo pads");
            pad = lead_pads_.front().pad;
            lead_pads_.pop_front();
        } else if (join_at_) {
            // Delayed sampling until J: this tick plays the sample taken d
            // ticks ago; the new sample is for tick + d (from J an INPUT).
            own_pads_.sample(tick_, delay_, own, [&](std::uint32_t tick, const w::WirePad& p) {
                if (tick >= *join_at_) return send_pad(tick, p);
                stats_.sampled(visit_, tick, now, steps_, p);
                delayed_.push_back(p);
            });
            if (!delayed_.empty()) {
                pad = delayed_.front();
                delayed_.pop_front();
            }
        } else {
            // (Alone every sample plays at once, behind the changes still due from a shared time.)
            own_pads_.rebase(tick_);
            own_pads_.sample(tick_, 0, own, [&](std::uint32_t, const w::WirePad& p) { pad = p; });
            stats_.sampled(visit_, tick_, now, steps_, pad);
        }
        own_pads_.sealed(tick_, pad.buttons);
        stats_.executed(visit_, tick_, now, steps_, pad, join_at_.has_value());
        pads[std::size_t(slot_)] = dequantize_pad(pad, true);
        for (int s = 0; s < 4; ++s)
            if (s != slot_) pads[std::size_t(s)] = dequantize_pad({}, false);
        if (!hub_) {
            if (log_.empty()) log_first_ = tick_;
            log_.push_back(pad);
        }
        break;
    }
    case Mode::transition:
        // The transition steps take the pads of B (6.7).
        pads = last_pads_;
        return pads;
    default: return last_pads_;
    }
    last_pads_ = pads;
    return pads;
}

void Session::after_step(double now) {
    step_done(now);
    in_step_ = false;
    if (std::exchange(lost_in_step_, false)) lose_connection(now);
}

void Session::step_done(double now) {
    now_ = now;
    ++steps_;
    const auto plays = [this] { return mode_ == Mode::solo || mode_ == Mode::sealed || mode_ == Mode::transition; };
    own_step_ = plays();
    note_mode();
    // (Every host step is a live step: the own slot's staff results of it and
    // of the events before it go out now, whatever the mode.)
    staff_results(true);
    if (mode_ == Mode::transition) {
        if (engine_.load_serial() != serial_at_barrier_) {
            begin_visit(now);
            own_step_ = plays(); // (the load of one who comes to watch is not)
        }
        return;
    }
    if (mode_ != Mode::solo && mode_ != Mode::sealed && mode_ != Mode::observing) return;
    if (rollback_active()) frontier_.confirm(rollback_tick_, rollback_event_);
    const std::uint32_t executed = tick_;
    const bool member = mode_ != Mode::observing;
    if (member) {
        track_figure(now);
        level_texts();
    }
    // A fork in this step: from here the two sides' engines differ (each has
    // despawned the other side), so the fork tick's net fingerprint is not
    // the instance's (a fork on a multiple of 60 made the relay resync the
    // stayer, S2 on real game clients).
    const auto split = engine_.take_split();
    if (member && !hub_ && executed % 60 == 0 && !split) {
        const auto fp = engine_.net_fingerprint();
        send(w::Type::netfp, w::encode(w::NetFp{inst_, visit_, executed, fp}));
        trace("netfp inst=%u visit=%u tick=%u mode=%s present=%x fp=%016llx", inst_, visit_, executed, mode_name(mode_), unsigned(present_),
              static_cast<unsigned long long>(fp));
    }
    while (!check_fp_ticks_.empty() && executed >= check_fp_ticks_.front()) {
        // The check tick of this member's checkpoint upload (protocol 48,
        // wire::kReadyCheckTicks): a joiner rebuilt from that checkpoint
        // names it in READY, the relay compares the two. (On a multiple of 60
        // the NETFP above is the one; none in a fork's step: from there the
        // sides differ, and the relay takes such a READY unchecked after a
        // short wait.)
        if (executed == check_fp_ticks_.front() && member && !hub_ && executed % 60 != 0 && !split) {
            const auto t0 = clock_seconds();
            const auto fp = engine_.net_fingerprint();
            send(w::Type::netfp, w::encode(w::NetFp{inst_, visit_, executed, fp}));
            trace("netfp inst=%u visit=%u tick=%u mode=%s present=%x fp=%016llx check=1 ms=%.3f", inst_, visit_, executed, mode_name(mode_),
                  unsigned(present_), static_cast<unsigned long long>(fp), (clock_seconds() - t0) * 1000.0);
        }
        check_fp_ticks_.erase(check_fp_ticks_.begin());
    }
    ++tick_;
    if (!load_end_ && engine_.load_ended()) load_end_ = tick_;
    if (member && !split) timed_after_step(executed);
    // (Not in a fork's step, review of round J: SPLIT goes out below, and a
    // STATEHASH or upload of tick f + 1 went into the parent before the relay
    // forked, a leaver's state of the child's side among them.)
    if (member && !hub_ && !split) checkpoint_tick(now);
#ifdef DW4_ONLINE_DEV
    // DW4_TRACE_TICKSTATE_EVERY=N with DW4_TRACE_TICKSTATE_DUMP=DIR
    // (development builds, diagnosis): the canonical state of every N-th
    // state-safe tick for 900 ticks after a JOIN (the joiner's own too), so a
    // rebuilt joiner can be compared with the members right after its JOIN,
    // not only at the next STATEHASH (lane jready's S3 finding).
    if (member && !hub_ && !split && tick_ < trace_dump_until_) {
        static const std::uint32_t every = [] {
            const char* text = std::getenv("DW4_TRACE_TICKSTATE_EVERY");
            return text && *text ? std::uint32_t(std::atoi(text)) : 0u;
        }();
        const char* dir = std::getenv("DW4_TRACE_TICKSTATE_DUMP");
        if (every > 0 && tick_ % every == 0 && dir && *dir && engine_.state_safe()) try {
            const auto bytes = engine_.save_tick_state(true);
            const std::string path = std::string(dir) + "/every_" + config_.own_name + "_" + std::to_string(inst_) + "_" +
                                     std::to_string(visit_) + "_" + std::to_string(tick_) + ".bin";
            if (FILE* f = std::fopen(path.c_str(), "wb")) {
                std::fwrite(bytes.data(), 1, bytes.size(), f);
                std::fclose(f);
            }
        } catch (const std::exception&) {
        }
    }
#endif
    if (mode_ == Mode::sealed && lead_from_ && tick_ >= *lead_from_) {
        // LEAD_FROM: from this tick the remaining member leads alone (its own
        // clock, delay 0, LOG from here); nothing more is sealed.
        lead_from_.reset();
        mode_ = Mode::solo;
        take_pads_back(true);
        ticks_.clear();
        log_first_ = tick_;
        log_.clear();
        mode_of_instance_ = wire::Mode::solo;
        trace("lead alone inst=%u visit=%u from tick=%u", inst_, visit_, tick_);
    }
    if (join_at_ && tick_ >= *join_at_) {
        // From J the instance is sealed; SEALED(J) brings the JOIN.
        join_at_.reset();
        flush_log(now, true);
        delayed_.clear();
        pace_.reset();
        mode_ = Mode::sealed;
        begin_clock(BeginClock::leader);
        trace("sealed from J inst=%u visit=%u tick=%u", inst_, visit_, tick_);
        last_tick_at_ = now;
    }
    if (split) {
        const auto side = split->local_leaves ? std::uint8_t(split->leavers) : std::uint8_t(present_ & ~split->leavers);
        // (Apart from everybody the fork is this engine's alone: the relay has no stage group it could divide, no REASSIGN comes, and
        // the visit's line goes on.)
        const bool told = member && !apart();
        if (told) send(w::Type::split, w::encode(w::Split{inst_, visit_, executed, split->leavers,
                                                           split->in_stage ? w::SplitKind::in_stage : w::SplitKind::exit}));
        present_ = std::uint8_t(present_ & side);
        if (split->local_leaves && told && !lines_.empty()) {
            // This copy becomes the child: the parent line ends here (its
            // growth up to the fork), the child's counts from the fork under
            // the id REASSIGN brings (8.3).
            const auto values = engine_.story_values();
            auto& parent = lines_.back();
            std::map<std::int32_t, std::int32_t> grown;
            for (const auto c : engine::story::additive_counters()) {
                const auto it = values.counters.find(c);
                grown[c] = std::max(0, (it == values.counters.end() ? 0 : it->second) - parent.base[c]);
            }
            parent.final_growth = std::move(grown);
            CounterLine child;
            child.visit = visit_;
            child.awaiting_id = true;
            for (const auto c : engine::story::additive_counters()) {
                const auto it = values.counters.find(c);
                child.base[c] = it == values.counters.end() ? 0 : it->second;
            }
            lines_.push_back(std::move(child));
        }
        trace("split inst=%u visit=%u tick=%u child=%x local=%d present=%x", inst_, visit_, executed, unsigned(split->leavers),
              split->local_leaves ? 1 : 0, unsigned(present_));
        for (int s = 0; s < 4; ++s)
            if (!(present_ & (1u << s))) {
                slot_members_[std::size_t(s)] = kNoMember;
                drop_gestures(s, tick_ + kGestureLead);
            }
        for (auto& e : events_)
            if (e.event.kind == w::EventKind::home) e.event.mask &= side;
        std::erase_if(events_, [&](const PendingEvent& e) {
            if (e.event.kind == w::EventKind::home) return e.event.mask == 0;
            return e.event.kind != w::EventKind::lead_from && e.event.kind != w::EventKind::join && !(side & (1u << e.event.slot));
        });
        // (A side with one member left keeps executing sealed ticks until the
        // server's LEAD_FROM: from that tick it leads alone.)
    }
    // (Also from a hub instance: the lobby gate announces a field, 3.4.)
    if (const auto heading = engine_.take_heading(); heading && member) {
        send(w::Type::heading, w::encode(w::Heading{inst_, heading->stage, std::uint8_t(std::clamp(heading->point, 0, 255)),
                                                    engine_.session_context_hash(), heading->asked}));
        // (The scene and fade before its NEXTSTAGE show nowhere else: the
        // others' figure of this member does not come back at the gate.)
        depart(now);
    }
    if (engine_.supports_barriers()) {
        if (stage_undecided() && !welcome_due()) park(now);
    } else if (member && engine_.load_serial() != serial_at_barrier_) {
        // An engine without the membership API: the stage load is reported
        // afterwards, the visit goes on as a solo NEW.
        serial_at_barrier_ = engine_.load_serial();
        flush_log(now, true);
        w::Barrier b{inst_, visit_, executed, engine_.stage(), std::uint8_t(std::clamp(engine_.pending_point(), 0, 255)), engine_.alive_mask(),
                     present_, engine_.session_context_hash(), {}};
        send(w::Type::barrier, w::encode(b));
        ++visit_;
        tick_ = 0;
        log_.clear();
        log_first_ = 0;
        hub_ = is_hub_stage(engine_.stage());
    }
    if (member && (mode_ == Mode::solo || mode_ == Mode::sealed)) report_state(now, false);
}

void Session::flush_log(double now, bool force) {
    if (log_.empty() || hub_ || !hello_done_) return;
    if (!force && now - log_sent_at_ < config_.log_interval) return;
    for (std::size_t at = 0; at < log_.size(); at += w::kMaxLogPads) {
        w::Log m{inst_, visit_, log_first_ + std::uint32_t(at), {}};
        m.pads.assign(log_.begin() + std::ptrdiff_t(at), log_.begin() + std::ptrdiff_t(std::min(log_.size(), at + w::kMaxLogPads)));
        send(w::Type::log, w::encode(m));
        if (!transport_) {
            // The connection broke in this frame: the pads from it on go
            // again after the reconnect's RESUME (the relay skips an overlap;
            // a gap would never close, and a joiner sealed from J would wait
            // for those ticks for good).
            log_.erase(log_.begin(), log_.begin() + std::ptrdiff_t(at));
            log_first_ += std::uint32_t(at);
            return;
        }
    }
    log_first_ += std::uint32_t(log_.size());
    log_.clear();
    log_sent_at_ = now;
}

void Session::report_state(double now, bool force) {
    if (hub_) return;
    w::NotJoinable reason{};
    const bool joinable = engine_.joinable(reason);
    // (load_ended: the relay takes the context of the first STATE after the
    // load end as the visit's entry context, joinable or not; round J's review:
    // from the first joinable STATE, a visit that ran into a boss right after
    // its load took the boss kill's context as its entry, and an arrival with
    // the old context joined after the kill.)
    // (Round I1b, 19.18: no present slot alive, from the engine's alive mask:
    // the go-along wait and the join holds read it, no rescue joins.)
    const std::uint8_t present = engine_.present_mask();
    const bool nobody_alive = present != 0 && (engine_.alive_mask() & present) == 0;
    const std::uint8_t flags = std::uint8_t((joinable ? w::state_flag::joinable : 0) | (engine_.membership_safe() ? w::state_flag::membership_safe : 0) |
                                            (engine_.boss_lock() ? w::state_flag::boss_lock : 0) |
                                            (load_end_ ? w::state_flag::load_ended : 0) | (nobody_alive ? w::state_flag::no_living : 0));
    const std::uint64_t context = engine_.session_context_hash();
    if (flags == state_flags_ && context == state_context_ && !force) {
        state_pending_ = false;
        return;
    }
    // The boss lock, the load end and the context at once, the rest at most once a second.
    const bool urgent = force || context != state_context_ ||
                        ((flags ^ state_flags_) & (w::state_flag::boss_lock | w::state_flag::load_ended | w::state_flag::no_living));
    if (!urgent && now - state_sent_at_ < 1.0) {
        state_pending_ = true;
        return;
    }
    state_flags_ = flags;
    state_context_ = context;
    state_sent_at_ = now;
    state_pending_ = false;
    send(w::Type::state, w::encode(w::State{inst_, visit_, tick_ ? tick_ - 1 : 0, flags, context, joinable ? w::NotJoinable::none : reason}));
    trace("report inst=%u visit=%u tick=%u joinable=%d reason=%u safe=%d boss=%d", inst_, visit_, tick_ ? tick_ - 1 : 0, joinable ? 1 : 0,
          joinable ? 0u : unsigned(reason), (flags & w::state_flag::membership_safe) ? 1 : 0, (flags & w::state_flag::boss_lock) ? 1 : 0);
}

// ---- barrier
void Session::park(double now) {
    // (Read before anything goes out: a send that finds the link closed makes
    // this member a lost one.)
    const Mode from = mode_;
    // The member leaves its stage: its tag and figure go at once (no
    // presence goes until the next stage's).
    depart(now);
    flush_log(now, true);
    barrier_tick_ = tick_ - 1;
    serial_at_barrier_ = engine_.load_serial();
    // (A member that leads alone is its group, whoever still stands in its
    // engine: after a reconnect that was not resumed, the others' players.)
    group_at_barrier_ = from == Mode::solo ? std::uint8_t(1u << slot_) : present_;
    observer_at_barrier_ = from == Mode::observing;
    // 19.6.10 at a gate: the instance is gone, the way home starts here. (The
    // stage it would name is one of that instance: a restarted relay takes
    // the BARRIER for a departure from home, on the story this engine holds.)
    if (instance_gone_) {
        const auto to = *engine_.pending_stage();
        if ((!is_hub_stage(to) || (!holds_own_story() && is_same_stage(to, "stagml02"))) && engine_.pending_home())
            trace("way home from the barrier inst=%u tick=%u instead of %s", inst_, tick_, to.c_str());
    }
    if (!observer_at_barrier_) {
        // (An observer's engine has no player of its own yet: what it brought from its own stage stays.)
        own_carry_ = engine_.carry(slot_);
        level_at_barrier_ = engine_.level_facts(slot_);
    }
    // The pending set goes first (the server merges it before it decides, so
    // BARRIER_OK brings it back in the room story); then everything refused
    // may be tried again.
    send_story(now, true);
    refused_flags_.clear();
    refused_folder_.clear();
    refused_phase_ = 0;
    go_overtaken();
    w::Barrier b;
    b.inst = inst_;
    b.visit = visit_;
    b.tick = barrier_tick_;
    b.stage = *engine_.pending_stage();
    barrier_stage_ = b.stage;
    if (!is_hub_stage(b.stage)) follow_quiet_ = false; // (a journey of its own)
    b.point = std::uint8_t(std::clamp(engine_.pending_point(), 0, 255));
    b.alive = engine_.alive_mask();
    b.present = present_;
    b.context = engine_.session_context_hash();
    b.carry = own_carry_;
    if (!observer_at_barrier_) b.bridge = engine_.bridge_progress();
    b.own = config_.own_settings;
    if (relay_slot_ >= 0 && relay_slot_ != slot_) {
        // After a reconnect that was not resumed the relay has this member
        // alone in another slot than its engine, and reads the masks by its
        // own. (Before, a host that stood in slot 1 to 3 had nobody alive in
        // slot 0: defeated, and the instance ended for everyone.)
        b.present = std::uint8_t(1u << relay_slot_);
        b.alive = std::uint8_t(((b.alive >> slot_) & 1u) << relay_slot_);
    }
    // Round I1b: a departure from home names the gate form's plan (its CHOICE
    // went before the press; 0: no answer came, the loading-screen form).
    // DW4_ONLINE_AUTOCHOICE=new (development builds) without a plan: a
    // departure from home asks for a new instance.
    const bool from_home = is_hub_stage(engine_.stage()) && !is_hub_stage(b.stage);
    if (from_home && departure_plan_ != 0) b.plan = departure_plan_;
    else if (config_.plan_new_instance && from_home && !engine_.timed_run()) b.plan = w::Barrier::plan_new_instance;
    // (Kept until the answer: the relay keeps the CHOICE for the BARRIER that
    // names it, also over a lost link; one it knows no more it asks again.)
    if (!from_home) departure_plan_ = 0;
    if (!from_home) chosen_join_ = chosen_travel_ = false;
    prompt_hold_ = false;
    send(w::Type::barrier, w::encode(b));
    barrier_unsent_ = !transport_; // (no link before, or it broke in this very send or one of the step's before it)
    trace("barrier to=%s point=%u plan=%u inst=%u visit=%u tick=%u", b.stage.c_str(), unsigned(b.point), unsigned(b.plan), b.inst, b.visit, b.tick);
    stop_rollback();
    lead_pads_.clear();
    ticks_.clear(); // ticks sealed after B are discarded
    events_.clear();
    join_at_.reset();
    delayed_.clear();
    lead_from_.reset();
    previous_inst_.reset();
    if (!observer_at_barrier_) decision_.reset(); // (an observer's join still runs, join_running)
    loading_.clear();
    // (19.5.3: "Joining Rin..." while the gate's departure to a chosen row with players here loads.)
    if (from_home && chosen_join_ && chosen_here_ && !chosen_host_.empty()) loading_ = "Joining " + chosen_host_ + "...";
    // (Round I1b: the GO's departure: "Joining Kim...", 19.30.6.)
    go_parked_at_ = -1;
    if (go_state_ == GoState::going) {
        loading_ = "Joining " + go_first_name(find_go_offer(go_offer_)) + "...";
        go_parked_at_ = now;
    }
    boss_choice_ = boss_wait_sent_ = false;
    parked_at_ = now;
    direct_.forget();
    mode_ = Mode::parked;
}

void Session::barrier_fallback(double now) {
    // A solo group parked without an answer goes on as NEW (3.4), unregistered
    // (inst 0: never offered to joiners). Round I1a's review: in the world the
    // answer keeps what the engine holds.
    //  - Into a field from an instance: a NEW inside that instance (its wid,
    //    host and the visit's owner and confirmed story stay; no arrival).
    //  - Into a field on a story whose owner key is gone (a lost instance): no
    //    owner either (no STORY until the way home's replace).
    //  - Into a hub stage from another's story or from an instance: the
    //    DISSOLVE the relay would answer (19.8.3; 19.8.9: a hub stage always
    //    runs on the own story and settings), here: the own settings back and,
    //    on another's story, the own confirmed story in place of the engine's.
    //    Without an own confirmed story yet it keeps waiting: the lobby never
    //    loads on another's story.
    //  - The level sync's order stays in both kinds of field (a guest does not
    //    get his own level back in the host's story); the way home has none.
    const bool to_hub = is_hub_stage(barrier_stage_);
    const bool foreign = !holds_own_story();
    if (to_hub && foreign && !own_confirmed_) return;
    w::BarrierOk ok;
    ok.inst = inst_;
    ok.visit = visit_;
    ok.decision = w::Decision::new_instance;
    ok.new_inst = 0;
    ok.new_visit = visit_ + 1;
    ok.stage = barrier_stage_;
    ok.own_slot = 0;
    ok.kuzuhamon = std::uint8_t(own_kuzuhamon_);
    ok.settings = config_.own_settings;
    ok.slot_map = {-1, -1, -1, -1};
    ok.slot_map[std::size_t(slot_)] = 0;
    ok.mode = w::Mode::solo;
    if (to_hub && (foreign || wid_ != 0 || engine_.timed_run())) {
        ok.decision = w::Decision::dissolve;
        ok.mode = w::Mode::hub;
        ok.owner = member_id_;
        ok.box = own_box_;
        if (foreign) {
            ok.story_mode = w::StoryMode::replace;
            ok.story = engine::story::encode_story(*own_confirmed_);
            ok.story_revision = own_confirmed_->revision;
        }
    } else if (foreign || wid_ != 0) {
        ok.owner = visit_owner_.first;
        ok.box = visit_owner_.second;
        ok.guest_level = level_alone(engine_.guest_level(), host_);
        if (wid_ != 0) {
            ok.wid = wid_;
            ok.host = host_;
            ok.settings = visit_settings_;
            if (instance_ && instance_->wid == wid_) ok.visibility = instance_->visibility;
        }
    }
    log("the relay did not answer the barrier into %s within %.0f s: %s", barrier_stage_.c_str(), config_.barrier_timeout,
        ok.decision == w::Decision::dissolve ? "home on the own story and settings" : wid_ != 0 ? "a NEW inside the instance" : "a NEW");
    notice("The server did not answer; you continue on your own.");
    on_barrier_ok(ok, now);
}

void Session::on_barrier_ok(const w::BarrierOk& answer, double now) {
    // The target left while this member waited for its own JOIN, and its engine
    // (the target's copy) stands at the target's barrier: an answer for this
    // member alone is no answer to that barrier but the join's (below) if it
    // names the stage of the own load, the join's end, or the joined stage,
    // which the target loaded again: a co-arrival of the new visit. (The two
    // differ for a traveller: "Go to Kim" leaves by any gate and joins Kim
    // wherever Kim plays. The relay counts the visit of a target that went on
    // already.)
    const auto alone = [](const std::array<std::int8_t, 4>& map) { return std::count_if(map.begin(), map.end(), [](int to) { return to >= 0; }) <= 1; };
    const bool join_ended = mode_ == Mode::parked && observer_at_barrier_ && !fallback_.empty() && answer.inst == inst_ &&
                            (answer.visit == visit_ || answer.visit == visit_ + 1) &&
                            (is_same_stage(answer.stage, engine_.stage()) || is_same_stage(answer.stage, fallback_stage_)) &&
                            answer.decision != w::Decision::dissolve && alone(answer.slot_map);
    if (mode_ == Mode::parked && !join_ended) {
        if (answer.inst != inst_ || answer.visit != visit_) return;
        w::BarrierOk ok = answer;
        if ((ok.decision == w::Decision::new_instance || ok.decision == w::Decision::dissolve) && ok.slot_map[std::size_t(slot_)] != ok.own_slot) {
            // A member that came back unresumed plays on in the slot it had,
            // while the relay has it in slot 0 of a group of its own: the
            // answer's map names that slot. The own player comes along, not
            // the one that stands in slot 0 here (before: a guest went on as
            // its host's character). A stage group's answer always maps the
            // own slot, so it is never changed.
            trace("slot map inst=%u visit=%u: slot %d is the own one here, to %u", inst_, visit_, slot_, unsigned(ok.own_slot));
            ok.slot_map = {-1, -1, -1, -1};
            ok.slot_map[std::size_t(slot_)] = std::int8_t(ok.own_slot);
        }
        decision_ = ok;
        observer_at_barrier_ = false;
        // The visit's story owner (19.8.4: the host in an instance, this
        // member at home) and its confirmed story, which the load step merges
        // or (the return home, a guest's NEW) puts in place of the engine's.
        const std::pair<std::uint32_t, std::uint8_t> owner = ok.owner ? std::make_pair(ok.owner, ok.box) : std::make_pair(member_id_, own_box_);
        if (owner != visit_owner_) {
            confirmed_.reset();
            moved_on_noticed_.reset();
            // Another's story never merges into the one this engine holds: it
            // takes its place. (The relay names an arrival once. A member from
            // home whose link went with that answer comes back with its seat,
            // and the second answer is one inside the instance, a merge.)
            // (0: no STORY named an owner yet, the engine's is the own one.)
            if (!ok.story.empty() && visit_owner_.first != 0) ok.story_mode = w::StoryMode::replace;
        }
        visit_owner_ = owner;
        if (!ok.story.empty()) {
            try {
                take_story(engine::story::decode_story(ok.story, ok.story_revision), owner);
            } catch (const std::exception&) {
            }
        }
        if (ok.decision == w::Decision::join || ok.decision == w::Decision::co_arrive) {
            // (The 0.2.6 security round, relay-1, 026_SECURITY_carry.md: the
            // carry holds no staff part. The own slot's waiting ops go back to
            // the relay as moved now; it stamps them again by this member's
            // new path once its JOIN is sealed (or by its fallback's NEW), so
            // the fallback's load snapshot holds none of them.)
            engine_.staff_hand_back(slot_);
            staff_results(true, ok.decision == w::Decision::join ? " (hand back: join)" : " (hand back: co_arrive)");
            // The own engine still loads the stage, as a solo NEW: its load
            // snapshot is the fallback if the target moves on (6.6).
            w::BarrierOk solo = ok;
            solo.decision = w::Decision::new_instance;
            solo.slot_map = {-1, -1, -1, -1};
            solo.slot_map[std::size_t(slot_)] = 0;
            solo.co_arrivals.clear();
            solo.equip_any = std::uint8_t((ok.equip_any >> ok.own_slot) & 1);
            solo.kuzuhamon = std::uint8_t((ok.kuzuhamon >> ok.own_slot) & 1);
            // (A JOIN has none: the target's state and log bring it. Between two stages of one instance the order is the same one, so
            // the own load keeps it: it is what the member plays when the join ends with its connection, end_join_unresumed.)
            const bool inside = wid_ != 0 && ok.wid == wid_ && ok.guest_level.none();
            solo.guest_level = level_alone(inside ? engine_.guest_level() : ok.guest_level, ok.host);
            solo.own_slot = 0;
            solo.mode = w::Mode::solo;
            // A staff transfer first left via HOME. The fallback snapshot
            // must load the same field and point as the JOIN, never the
            // home lobby with the target world's story and settings.
            const bool redirect = ok.decision == w::Decision::join && ok.wid != 0 && is_same_stage(barrier_stage_, "stagml11") &&
                                  !ok.redirect_stage.empty() && !is_hub_stage(ok.redirect_stage) &&
                                  is_same_stage(ok.stage, ok.redirect_stage) && ok.point == ok.redirect_point;
            engine_.set_barrier(solo, redirect);
        } else {
            engine_.set_barrier(ok);
        }
        take_decision(ok);
        departure_plan_ = 0;
        chosen_travel_ = false; // (its notice went with this answer)
        loading_.clear();
        boss_choice_ = boss_wait_sent_ = false;
        prompt_hold_ = false;
        if (prompt_ && prompt_->form == PromptForm::loading) close_prompt("answered");
        mode_ = Mode::transition;
        if (go_state_ == GoState::going) {
            // The GO's barrier is decided (a JOIN at the entrance, or a new
            // stage group there when nobody of the instance is left: "Kim
            // went on to B2." while the offer is still open deeper, else
            // "Kim left B1 before you arrived."; a decision with its own
            // notice, a quest there, says only that).
            if (ok.decision == w::Decision::new_instance && ok.wid != 0 && ok.notice == w::Notice::none) {
                const auto floor = [&](const std::string& stage) { return config_.floor_name ? config_.floor_name(stage) : stage_title(stage); };
                const std::string name = go_first_name(find_go_offer(go_offer_));
                if (!go_offer_stage_.empty() && go_offer_stage_ != ok.stage) notice(name + " went on to " + floor(go_offer_stage_) + ".");
                else notice(name + " left " + floor(ok.stage) + " before you arrived.");
            }
            go_state_ = GoState::none;
            go_offer_ = 0;
            go_offer_stage_.clear();
        }
        go_overtaken(); // (stamped while the BARRIER was on its way)
        go_parked_at_ = -1;
        go_back_asked_ = false;
        return;
    }
    const w::BarrierOk& ok = answer;
    if (mode_ == Mode::transition && decision_ && (decision_->decision == w::Decision::join || decision_->decision == w::Decision::co_arrive)) {
        // The target moved on while the own engine still loads its stage: the
        // relay answers at once, no matter how far this load is, and never
        // again (dropped here, the member waited in "Joining..." for good). A
        // target that went on in the same stage group has its next visit's
        // number in this answer already.
        if ((ok.inst != inst_ && !(previous_inst_ && ok.inst == *previous_inst_)) || ok.visit < visit_) return;
        trace("target moved on during the load inst=%u visit=%u decision=%u", inst_, visit_, unsigned(ok.decision));
        // (What came for the join so far is the old visit's.)
        stashed_state_.reset();
        assembler_.reset();
        ticks_.clear();
        events_.clear();
        if (ok.decision == w::Decision::co_arrive || ok.decision == w::Decision::join) {
            // Taken now: the new visit's state may come before the load ends.
            decision_ = ok;
            take_decision(ok);
        } else {
            stashed_ok_ = ok; // begin_visit takes it, once the fallback exists
        }
        return;
    }
    if (!engine_.supports_barriers() && mode_ == Mode::solo && ok.inst == inst_ && ok.visit + 1 == visit_) {
        // The answer to a stage load reported afterwards (an engine without
        // the membership API): the visit goes on under the server's id.
        inst_ = ok.new_inst;
        visit_ = ok.new_visit;
        if (!hub_ && inst_ != 0) {
            const auto raw = engine_.snapshot_bytes(false);
            for (const auto& c : w::make_chunks(inst_, visit_, raw)) send(w::Type::snapshot, w::encode(c));
            send(w::Type::snaphash, w::encode(w::SnapHash{inst_, visit_, w::fnv1a64(engine_.snapshot_bytes(true))}));
        }
        return;
    }
    // Release 0.2.10: the join's fallback also reaches a member whose engine
    // applied the JOIN just before: the server gave the join up when no pad of
    // it had come yet and sends this visit no tick any more.
    const bool given_up = mode_ == Mode::sealed && ok.decision == w::Decision::new_instance && joined_tick_ && !fallback_.empty() &&
                          (ok.inst == inst_ || (previous_inst_ && ok.inst == *previous_inst_)) && ok.visit == visit_;
    if (given_up) {
        trace("join given up inst=%u visit=%u tick=%u joined=%u", inst_, visit_, tick_, *joined_tick_);
        join_toast_due_ = -1;
    }
    if (mode_ == Mode::waiting_state || mode_ == Mode::catching_up || mode_ == Mode::observing || given_up || join_ended) {
        // The target moved on during the catch-up (6.6): a barrier into the
        // same stage makes this a co-arrival of the new visit (its state
        // follows); anything else: back to the own fallback, as NEW.
        decision_ = ok;
        observer_at_barrier_ = false;
        take_decision(ok);
        ticks_.clear();
        events_.clear();
        assembler_.reset();
        ready_sent_ = false;
        if (ok.decision == w::Decision::co_arrive || ok.decision == w::Decision::join) {
            mode_ = Mode::waiting_state;
            loading_ = "Joining...";
            return;
        }
        staff_results(true); // (before the engine is replaced: a fresh one has none)
        // (The fallback loaded with the rules of the answer that began the
        // join, and a JOIN names no event rates and no level cap. Those of the
        // own stage group come with this BARRIER_OK and go into the snapshot
        // itself: begin_visit uploads it, and the relay takes them as known to
        // every engine that starts from it.)
        const VisitRules rules = VisitRules::of(ok);
        if (!engine_.restore(fallback_, &rules)) {
            mode_ = Mode::closed;
            close_reason_ = "The stage could not be restored.";
            return;
        }
        // The fallback is the own solo load: slot 0 alone.
        slot_ = 0;
        present_ = 1;
        slot_members_ = {member_id_, kNoMember, kNoMember, kNoMember};
        mode_of_instance_ = w::Mode::solo;
        engine_replaced_ = true;
        gestures_new_engine();
        engine_.start_online(slot_, present_);
        engine_.set_split_identity(slot_);
        engine_.set_replay(false);
        notice(ok.decision == w::Decision::new_instance && !follow_quiet_ ? "The group moved on; you play this stage on your own." : "");
        std::erase_if(notices_, [](const std::string& s) { return s.empty(); });
        tick_ = 0;
        hub_ = is_hub_stage(engine_.stage());
        begin_visit(now);
    }
}

void Session::begin_visit(double now) {
    vr_members_.clear();
    remote_styles_.clear();
    social_.clear();
    stop_rollback();
    lead_pads_.clear();
    if (rollback_enabled_) frontier_.cost().new_stage();
    // The load step ran: tick 0 drives the next step (6.7).
    // (ticks_ holds only ticks of the new visit: the old visit's went at the
    // barrier, and a joiner's LIVE ticks that came during the transition stay.)
    ++visits_;
    tick_ = 0;
    events_.clear();
    event_held_ = join_held_ = false;
    own_join_held_since_ = -1;
    log_.clear();
    log_first_ = 0;
    stats_.forget_in_flight();
    load_end_.reset();
    next_statehash_ = config_.checkpoint_period;
    checkpoint_asked_ = false;
    periodic_asked_ = false;
    from_checkpoint_ = false;
    joined_tick_.reset();
    checkpoints_off_ = false;
    load_end_told_ = false;
    tick_hash_.reset();
    check_fp_ticks_.clear();
    ready_check_tick_.reset();
    trace_dump_until_ = 0;
    serial_at_barrier_ = engine_.load_serial();
    hub_ = mode_of_instance_ == w::Mode::hub || is_hub_stage(engine_.stage());
    state_flags_ = 0xFF;
    open_line();
    engine_.set_view_slot(slot_);
    trace("visit inst=%u visit=%u stage=%s slot=%d present=%x mode=%u", inst_, visit_, engine_.stage().c_str(), slot_, unsigned(present_),
          unsigned(mode_of_instance_));
    const auto decision = decision_ ? decision_->decision : w::Decision::new_instance;
    const w::WirePad pad = last_own_;
    own_pads_.start(tick_, pad);
    switch (decision) {
    case w::Decision::new_instance:
    case w::Decision::dissolve:
        loading_.clear(); // (a failed join's "Joining..." stayed on the screen until the next barrier)
        if (!hub_ && inst_ != 0) {
            // The leader uploads the load snapshot, every member sends the
            // canonical hash (6.8).
            if (uploader_slot_ == slot_) {
                const auto raw = engine_.snapshot_bytes(false);
                for (const auto& c : w::make_chunks(inst_, visit_, raw)) send(w::Type::snapshot, w::encode(c));
            }
            const auto canonical = engine_.snapshot_bytes(true);
            send(w::Type::snaphash, w::encode(w::SnapHash{inst_, visit_, w::fnv1a64(canonical)}));
            trace("snaphash inst=%u visit=%u hash=%016llx new", inst_, visit_, static_cast<unsigned long long>(w::fnv1a64(canonical)));
        }
        if (mode_of_instance_ != w::Mode::sealed || decision == w::Decision::dissolve) {
            mode_ = Mode::solo;
        } else {
            start_sealed(pad);
        }
        report_state(now, true);
        // (An INSTANCE_INFO of the new stage group that came during the barrier's load names its slots now.)
        name_slots();
        // (A reconnect during this load that was not resumed: the relay files this member at its stage, on_welcome.)
        if (std::exchange(resume_after_load_, false) && wid_ != 0 && !is_hub_stage(engine_.stage()))
            send(w::Type::resume, w::encode(w::Resume{inst_, visit_, std::uint8_t(slot_), 0, engine_.stage()}));
        break;
    case w::Decision::join:
    case w::Decision::co_arrive:
        // Keep the own load snapshot as the fallback; the instance's state
        // comes next.
        fallback_ = engine_.snapshot_bytes(false);
        fallback_stage_ = engine_.stage();
        ready_sent_ = false;
        mode_ = Mode::waiting_state;
        loading_ = "Joining...";
        // The join's end or its state may have come during the transition steps.
        if (stashed_ok_) {
            const w::BarrierOk ok = std::move(*stashed_ok_);
            stashed_ok_.reset();
            on_barrier_ok(ok, now);
        } else if (stashed_state_) {
            auto state = std::move(*stashed_state_);
            stashed_state_.reset();
            on_state(std::move(state), now);
        }
        break;
    }
}

// Release 0.2.6 (GM4, the GM design 3's lobby path, 10): STAFF_OP is applied
// only in the stage group the relay sent it to, this hub instance and visit
// before its barrier (nobody else simulates a hub: the op goes into the
// engine's staff queue between two steps and applies at the next one that
// allows it, STAFF_DONE after that step). Anywhere else (parked, loading,
// joining, a field group, another slot) nothing is applied and STAFF_DONE
// says moved: the relay sends it again by the path of the group this member
// is in now, so a logged group never sees an op outside its record.
// In a UI stage (stagIS*: the title, the character select, the save room, the
// staff roll) no character is in play, or the title's is not the one the Game
// Start loads (an op applied there would be answered applied and then lost
// with the load): the op waits here, unanswered, until this member's stage
// group changes, and is answered moved then (staff_held_check).
bool Session::staff_op_here(const w::StaffOpMsg& m) const {
    return mode_ == Mode::solo && hub_ && m.inst == inst_ && m.visit == visit_ && m.slot == slot_ &&
           !(engine_.supports_barriers() && engine_.pending_stage());
}

void Session::on_staff_op(const w::StaffOpMsg& m) {
    const bool here = staff_op_here(m);
    const bool held = here && is_ui_stage(engine_.stage());
    trace("staff_op inst=%u visit=%u tick=%u id=%u slot=%u op=%u %s (mode=%s inst=%u visit=%u stage=%s)", m.inst, m.visit, tick_, m.id,
          unsigned(m.slot), unsigned(m.op), held ? "held" : here ? "queued" : "moved", mode_name(mode_), inst_, visit_, engine_.stage().c_str());
    if (!here) {
        send(w::Type::staff_done, w::encode(w::StaffDoneMsg{m.id, std::uint8_t(engine::StaffResult::moved), 0, 0}));
        return;
    }
    if (m.op == std::uint8_t(engine::StaffOpKind::teleport)) {
        // A hub has no shared slots. The relay addresses only the current
        // visit. A stale coordinate or departure cannot follow a respawn,
        // a visit change or a long menu: ask the relay to resolve it again.
        const auto refuse = [&](engine::StaffResult result) { staff_answer({m.id, std::uint8_t(result), 0, 0}); };
        const bool depart = m.args[0] == -2;
        if ((depart && (m.args[1] || m.args[2] || m.args[3])) || (!depart && m.args[0] != -1))
            return refuse(engine::StaffResult::invalid);
        if (!hub_free()) return refuse(engine::StaffResult::moved);
        if (depart) {
            // HOME will post the barrier. Only the eventual placement in
            // the new visit is a successful completion of this op id.
            if (!engine_.depart_home()) refuse(engine::StaffResult::moved);
            return;
        }
    }
    if (std::any_of(staff_held_.begin(), staff_held_.end(), [&](const w::StaffOpMsg& h) { return h.id == m.id; })) {
        // (GM4's review: a faulty relay's second STAFF_OP of an op held here; one that waits or ran in the engine is dropped there.)
        trace("staff_op id=%u dropped: held already", m.id);
        return;
    }
    if (held) {
        if (staff_held_.size() >= kStaffUnsent) {
            send(w::Type::staff_done, w::encode(w::StaffDoneMsg{staff_held_.front().id, std::uint8_t(engine::StaffResult::moved), 0, 0}));
            staff_held_.erase(staff_held_.begin());
        }
        staff_held_.push_back(m);
        return;
    }
    w::Event e{w::EventKind::staff};
    e.slot = m.slot;
    e.staff_id = m.id;
    e.staff_op = m.op;
    e.staff_args = m.args;
    engine_.staff(e, 0);
}

void Session::staff_held_check() {
    if (staff_held_.empty() || !connected()) return;
    std::erase_if(staff_held_, [&](const w::StaffOpMsg& m) {
        if (staff_op_here(m)) return false;
        trace("staff_done id=%u result=moved (held in a UI stage; the stage group changed)", m.id);
        send(w::Type::staff_done, w::encode(w::StaffDoneMsg{m.id, std::uint8_t(engine::StaffResult::moved), 0, 0}));
        return true;
    });
}

// (GM3d / GM4: a live step's results are the member's answers; a replayed
// step mostly repeats ops answered before, and a stale moved would make the
// relay take back an op it stamped again. A result while the link is down
// waits for the next WELCOME: the relay keeps the op stamped until its
// answer. GM4's review: the relay stamps a resyncing member's ops too, on
// ticks its engine first runs in the replay, and a checkpoint's state
// finishes ops without a step here; the resync's end answers those from the
// engine's ring, staff_answer_finished.)
void Session::staff_results(bool live, const char* why) {
    for (const auto& r : engine_.take_staff_results()) {
        if (r.slot != slot_) continue;
        // (GM4b: the uploads name the applied data ops; a replayed step's too, the record holds what the engine applied.)
        if (r.op == std::uint8_t(engine::StaffOpKind::best_equip) && r.done.result == std::uint8_t(engine::StaffResult::applied))
            kit_changed_ = true;
        if (r.done.result == std::uint8_t(engine::StaffResult::applied) && r.op >= 1 && r.op <= 17 && !engine::staff_presence_op(r.op)) {
            staff_applied_.push_back(r.done.id);
            if (staff_applied_.size() > kStaffApplied) staff_applied_.erase(staff_applied_.begin());
        }
        if (!live) continue;
        trace("staff_done inst=%u visit=%u tick=%u id=%u result=%u where=%u value=%d%s%s", inst_, visit_, tick_, r.done.id, unsigned(r.done.result),
              unsigned(r.done.where), int(r.done.value), why, connected() ? "" : " (held)");
        staff_answer(r.done);
    }
}

void Session::staff_answer(const w::StaffDoneMsg& done) {
    if (done.result != std::uint8_t(engine::StaffResult::moved)) {
        staff_answered_.push_back(done.id);
        if (staff_answered_.size() > kStaffAnswered) staff_answered_.erase(staff_answered_.begin());
    }
    if (connected()) {
        send(w::Type::staff_done, w::encode(done));
        return;
    }
    staff_unsent_.push_back(done);
    if (staff_unsent_.size() > kStaffUnsent) staff_unsent_.erase(staff_unsent_.begin());
}

// (The ring holds the slot's last 16 final results, the group's truth after
// the resync: one this session answered is in staff_answered_ (live, maybe
// from its diverged engine: the relay keeps that first answer); any other ran
// first in the replay or inside the checkpoint's state, and nobody else
// answers for this slot. An applied data op among them joins the named list
// unless it is there already: the replay may have put it there.)
void Session::staff_answer_finished() {
    for (const auto& r : engine_.staff_finished(slot_)) {
        if (std::find(staff_answered_.begin(), staff_answered_.end(), r.done.id) != staff_answered_.end()) continue;
        if (r.op == std::uint8_t(engine::StaffOpKind::best_equip) && r.done.result == std::uint8_t(engine::StaffResult::applied))
            kit_changed_ = true;
        if (r.done.result == std::uint8_t(engine::StaffResult::applied) && r.op >= 1 && r.op <= 17 && !engine::staff_presence_op(r.op) &&
            std::find(staff_applied_.begin(), staff_applied_.end(), r.done.id) == staff_applied_.end()) {
            staff_applied_.push_back(r.done.id);
            if (staff_applied_.size() > kStaffApplied) staff_applied_.erase(staff_applied_.begin());
        }
        trace("staff_done inst=%u visit=%u tick=%u id=%u result=%u where=%u value=%d (resync: first answer)%s", inst_, visit_, tick_, r.done.id,
              unsigned(r.done.result), unsigned(r.done.where), int(r.done.value), connected() ? "" : " (held)");
        staff_answer(r.done);
    }
}

void Session::on_state(w::StateData state, double now) {
    last_own_ = {}; // (no step sampled while the state was on its way: what was held before it is no input of now)
    // (Release 0.2.6, the name tags: the state's ticks replay membership events the newest INSTANCE_INFO may predate.)
    info_stale_ = 0xF;
    if (state.checkpoint && (state.purpose == w::StatePurpose::join || (state.purpose == w::StatePurpose::resync && resyncing_))) {
        if (rebuild_from_checkpoint(state, now)) return;
        // CHECKPOINT_BAD went out: the classic state comes next.
        mode_ = Mode::waiting_state;
        loading_ = "Joining...";
        return;
    }
    from_checkpoint_ = false;
    ready_check_tick_.reset();
    check_fp_ticks_.clear(); // (a new engine: an upload of the old one has no check tick here)
    // A new state means a new catch-up and its READY (round J's review: after a
    // READY mismatch the relay sends the classic state; ready_sent_ stayed
    // true, no READY went out again, and the join hung in "Joining..." for good).
    ready_sent_ = false;
    staff_results(true); // (before the engine is replaced: a fresh one has none)
    if (!engine_.restore(state.snapshot, nullptr, state.kuzuhamon)) {
        if (resyncing_) {
            // A damaged resync: this member's own engine still runs (restore
            // drops it only for bytes it can read), so it plays on alone from
            // there in its own slot. fallback_ is no way back: since RESYNC it
            // is the shared visit's load, where slot 0 is another member's.
            log("the state of the resync could not be loaded");
            engine_.set_replay(false); // (a rebuild from a checkpoint that failed before)
            engine_.set_split_identity(slot_);
            loading_.clear();
            go_alone();
            return;
        }
        // Damaged state of a join or a co-arrival: back to the own stage, with
        // the rules it loaded with (unregistered: no upload, nobody replays it).
        notice("The group's state could not be loaded; you play this stage on your own.");
        if (!fallback_.empty() && engine_.restore(fallback_, nullptr, std::uint8_t(own_kuzuhamon_))) {
            engine_replaced_ = true;
            clear_gestures();
            engine_.start_online(0, 1);
            slot_ = 0;
            present_ = 1;
            inst_ = 0;
            mode_of_instance_ = w::Mode::solo;
            decision_.reset();
            begin_visit(now);
        } else {
            mode_ = Mode::closed;
            close_reason_ = "The stage could not be restored.";
        }
        return;
    }
    engine_replaced_ = true;
    gestures_new_engine();
    engine_.set_view_slot(slot_);
    trace("state purpose=%u inst=%u visit=%u slot=%u ticks=%zu forks=%zu", unsigned(state.purpose), state.inst, state.visit, unsigned(state.slot),
          state.ticks.size(), state.forks.size());
    tick_ = state.first;
    // The log, plus the LIVE / SEALED ticks that came meanwhile.
    for (std::size_t i = 0; i < state.ticks.size(); ++i) ticks_.emplace(state.first + std::uint32_t(i), std::move(state.ticks[i]));
    std::erase_if(ticks_, [&](const auto& t) { return t.first < state.first; });
    state_first_ = state.first;
    state_last_ = state.first + std::uint32_t(state.ticks.size());
    events_.clear();
    replay_fingerprints_.clear();
    hub_ = is_hub_stage(engine_.stage());
    open_line(); // the visit's line from its load (a joiner's growth includes the instance's: one line, taken once)
    const bool co_arrival = state.purpose == w::StatePurpose::co_arrival;
    if (co_arrival) {
        // The base spawned this member in its load step: a member from tick 0,
        // with the base's members and the other co-arrivals present (the
        // co-arrival's BARRIER_OK names only the own slot).
        present_ = engine_.present_mask();
        engine_.set_split_identity(slot_);
        engine_.set_replay(false);
        serial_at_barrier_ = engine_.load_serial();
        const auto hash = w::fnv1a64(engine_.snapshot_bytes(true));
        send(w::Type::snaphash, w::encode(w::SnapHash{inst_, visit_, hash}));
        trace("snaphash inst=%u visit=%u hash=%016llx co-arrival", inst_, visit_, static_cast<unsigned long long>(hash));
        loading_.clear();
        if (mode_of_instance_ != w::Mode::sealed) mode_ = Mode::solo;
        else start_sealed(last_own_);
        report_state(now, true);
        return;
    }
    slot_ = state.slot;
    engine_.set_view_slot(slot_);
    // The instance's members as the snapshot has them (the own slot joins by
    // its JOIN event).
    present_ = engine_.present_mask();
    engine_.set_split_identity(-1);
    engine_.set_fork_sides(state.forks);
    engine_.set_replay(true);
    replayed_steps_ = 0;
    replay_seconds_ = 0;
    starved_ = 0;
    starved_since_ = 0;
    catch_up_started_ = clock_seconds();
    mode_ = Mode::catching_up;
    run_catch_up(now);
}

void Session::run_catch_up(double now) {
    const double start = clock_seconds();
    // The wall clock of the catch-up counts the host's time between passes
    // (its picture, the frame pacing) but not the time it waited for ticks:
    // the rate it reports is the one the server can plan with.
    if (starved_since_ > 0) starved_ += start - starved_since_;
    starved_since_ = 0;
    std::uint32_t done = 0;
    while (mode_ == Mode::catching_up) {
        const auto it = ticks_.find(tick_);
        if (unresumed_ && (it == ticks_.end() || (engine_.supports_barriers() && engine_.pending_stage()))) {
            // The resync the relay gave up (on_welcome): no further tick comes.
            // The member goes on alone, into the next stage if the replay reached the exit.
            // (poll parks it then.)
            go_on_unresumed(*unresumed_, now);
            return;
        }
        // A joiner whose target left: the server redirects it (a co-arrival or
        // NEW). The ticks sealed after the target's barrier are not run: the
        // first would load the target's next stage here.
        if (engine_.supports_barriers() && engine_.pending_stage()) break;
        if (it == ticks_.end()) {
            if (const auto later = ticks_.upper_bound(tick_); later != ticks_.end() && gap_traced_ != tick_) {
                gap_traced_ = tick_;
                trace("catch-up waits for tick %u (next held %u, %zu held)", tick_, later->first, ticks_.size());
            }
            starved_since_ = clock_seconds();
            break;
        }
        // (DW4_ONLINE_RATE, test runs: a slower machine's replay rate.)
        if (config_.max_replay_rate > 0 &&
            double(replayed_steps_ + done) >= (clock_seconds() - catch_up_started_) * double(config_.max_replay_rate))
            break;
        // A record from the LEAD_FROM's tick on: the instance went on past it.
        if (resync_lead_ && tick_ >= *resync_lead_) resync_lead_.reset();
        w::TickBody body = std::move(it->second);
        ticks_.erase(it);
        for (auto& e : body.events) events_.push_back({tick_, std::move(e)});
        apply_events(true);
        engine_.replay_step(pads_of(body));
        staff_results(false); // (a replayed step's: answered before, or at the resync's end)
        (void)engine_.take_split(); // an observer keeps the side that keeps the instance id
        if (tick_ % 60 == 0 || tick_ == ready_check_tick_) replay_fingerprints_[tick_] = engine_.net_fingerprint();
        ++tick_;
        ++done;
        if (!load_end_ && engine_.load_ended()) load_end_ = tick_;
        if (engine_.supports_barriers() && engine_.pending_stage()) {
            if (unresumed_) continue;
            if (resyncing_) {
                // A resyncing member is still one of the instance: it reaches
                // the group's barrier like the others (after_step's park).
                send(w::Type::ready, w::encode(w::Ready{inst_, visit_, tick_ - 1, 0, config_.rate, own_carry_}));
                ready_sent_ = true;
                replay_seconds_ += clock_seconds() - start;
                finish_resync(now);
                park(now);
                return;
            }
            break; // (a joiner: above)
        }
        if (config_.replay_budget > 0 && (done & 63) == 0 && clock_seconds() - start > config_.replay_budget) break;
    }
    replay_seconds_ += clock_seconds() - start;
    replayed_steps_ += done;
    const std::uint32_t newest = ticks_.empty() ? tick_ : ticks_.rbegin()->first + 1;
    const std::uint32_t remaining = newest > tick_ ? newest - tick_ : 0;
    // Steps per second of the wall clock (SEAMLESS.md 6.6): a pass replays
    // for config_.replay_budget, the host's picture and pacing take the
    // rest; the time the catch-up waited for ticks does not count.
    const double wall = clock_seconds() - catch_up_started_ - starved_ - (starved_since_ > 0 ? clock_seconds() - starved_since_ : 0.0);
    const double rate = wall > 0.05 && replayed_steps_ > 0 ? double(replayed_steps_) / wall : double(config_.rate);
    const double behind = rate > 60.0 ? double(remaining) / (rate - 59.94) : 0;
    // (From a checkpoint the few ticks since it go by at once: no countdown, 6.13.5.)
    loading_ = from_checkpoint_ ? std::string("Joining...") : "Joining... (catching up, about " + std::to_string(int(behind + 0.999)) + " s)";
    if (done > 0 && (tick_ / 600 != (tick_ - done) / 600 || (engine_.supports_barriers() && engine_.pending_stage())))
        trace("catch-up inst=%u visit=%u tick=%u remaining=%u rate=%.0f%s", inst_, visit_, tick_, remaining, rate,
              engine_.supports_barriers() && engine_.pending_stage() ? " (stage pending)" : "");
    // (From a checkpoint: not before its check tick, at least kReadyCheckTicks
    // replayed steps; a multiple of 60 before it does not count.)
    const bool checked_far_enough = !replay_fingerprints_.empty() &&
                                    (!from_checkpoint_ || !ready_check_tick_ || replay_fingerprints_.rbegin()->first >= *ready_check_tick_);
    if (!ready_sent_ && !unresumed_ && remaining <= 10 && (tick_ > state_first_ || from_checkpoint_) && checked_far_enough) {
        const auto last = std::prev(replay_fingerprints_.end());
        if (replayed_steps_ > 600 && replay_seconds_ > 0) config_.rate = std::uint32_t(std::min(1e6, rate));
        w::Ready ready{inst_, visit_, last->first, last->second, config_.rate, own_carry_};
        if (from_checkpoint_) ready.flags = w::Ready::from_checkpoint;
        send(w::Type::ready, w::encode(ready));
        // (checked: the steps replayed from the checkpoint through the READY's tick.)
        const std::uint32_t checked = from_checkpoint_ && ready_check_tick_ ? last->first + w::kReadyCheckTicks - *ready_check_tick_ : 0;
        trace("ready inst=%u visit=%u tick=%u fp=%016llx rate=%u%s replayed=%llu catchup_ms=%.0f checked=%u", inst_, visit_, last->first,
              static_cast<unsigned long long>(last->second), config_.rate, from_checkpoint_ ? " from-checkpoint" : "",
              static_cast<unsigned long long>(replayed_steps_), (clock_seconds() - catch_up_started_) * 1000.0, checked);
        send(w::Type::rate, w::encode(config_.rate));
        ready_sent_ = true;
        engine_.set_replay(false);
        loading_.clear();
        pace_.reset();
        last_tick_at_ = now;
        if (resyncing_) {
            // A resync (6.9): this member never left the instance; no JOIN
            // comes, it sends its pads again from here (the server filled
            // them meanwhile).
            finish_resync(now);
            return;
        }
        mode_ = Mode::observing;
    }
}

void Session::finish_resync(double now) {
    resyncing_ = false;
    staff_answer_finished();
    engine_.set_replay(false);
    engine_.set_split_identity(slot_);
    engine_.set_view_slot(slot_);
    loading_.clear();
    pace_.reset();
    last_tick_at_ = now;
    // (The pads held before the resync are no input of now: neutral until the next sample.)
    last_own_ = {};
    if (resync_lead_ && tick_ >= *resync_lead_) {
        // The partner left during the catch-up: the replay reached the
        // LEAD_FROM, nobody seals the ticks from here; this member leads
        // alone (before, it waited sealed for good).
        trace("resynced inst=%u visit=%u tick=%u slot=%d, leads alone", inst_, visit_, tick_, slot_);
        resync_lead_.reset();
        mode_ = Mode::solo;
        own_pads_.start(tick_);
        mode_of_instance_ = wire::Mode::solo;
        ticks_.clear();
        log_.clear();
        log_first_ = tick_;
        notice("Back in sync; you continue on your own.");
        return;
    }
    resync_lead_.reset();
    next_statehash_ = (tick_ / config_.checkpoint_period + 1) * config_.checkpoint_period;
    trace("resynced inst=%u visit=%u tick=%u slot=%d", inst_, visit_, tick_, slot_);
    start_pads(tick_, last_own_);
    mode_ = Mode::sealed;
    begin_clock(BeginClock::load);
    notice("Back in sync with the group.");
}

void Session::go_alone() {
    // 6.9 / 6.10: the server took this member out of its group (its LEAVE
    // came as a sealed tick it executes no more). Its engine plays on alone
    // from its own state, unregistered until its next barrier, where the
    // server takes it as an arrival of its own: the others' players go at
    // the first membership-safe step (marked leaving meanwhile: neutral pads,
    // their prompts closed), nothing is logged or compared.
    trace("alone inst=%u visit=%u tick=%u slot=%d present=%x", inst_, visit_, tick_, slot_, unsigned(present_));
    log("taken out of the group at tick %u (lag, too many resyncs or a missing hash): playing on alone", tick_);
    const std::uint8_t others = std::uint8_t(present_ & ~(1u << slot_));
    for (int s = 0; s < 4; ++s)
        if (others & (1u << s)) {
            engine_.mark_leaving(s);
            slot_members_[std::size_t(s)] = kNoMember;
        }
    alone_pending_ = others;
    present_ = std::uint8_t(1u << slot_);
    info_stale_ = 0xF;
    // The level sync's order stays; no event changes it here any more, and it
    // can name the exempt slot of the time after this member (a JOIN into his
    // slot is sealed ahead of his LEAVE). The host's own slot is the exempt one
    // whatever it says, else he would play capped at his own old level; a
    // guest's never, else he would play at full strength where the host's JOIN
    // took his slot.
    const auto order = engine_.guest_level();
    const auto alone = is_host()             ? order.exempting(std::uint8_t(slot_))
                       : order.host == slot_ ? order.exempting(engine::GuestLevel::no_slot)
                                             : order;
    if (alone != order) engine_.set_guest_level(alone);
    ticks_.clear();
    events_.clear();
    lead_from_.reset();
    join_at_.reset();
    delayed_.clear();
    previous_inst_.reset();
    if (mode_ == Mode::sealed) take_pads_back();
    else own_pads_.start(tick_);
    clear_gestures();
    resyncing_ = false;
    mode_ = Mode::solo;
    mode_of_instance_ = wire::Mode::solo;
    // Unregistered (instance 0, as after the barrier timeout's own NEW): no
    // LOG, NETFP or STATE, and its next BARRIER is taken as a lone arrival,
    // whose BARRIER_OK names instance 0.
    inst_ = 0;
    hub_ = true;
    log_.clear();
    log_first_ = tick_;
    notice("You were taken out of the group; you continue on your own and meet again at the next stage.");
}

void Session::become_member(double now) {
    // The JOIN for this member applied: from here it sends pads; the server
    // fills them until they arrive.
    engine_.set_split_identity(slot_);
    engine_.set_view_slot(slot_);
    trace("member inst=%u visit=%u tick=%u slot=%d", inst_, visit_, tick_, slot_);
    joined_tick_ = tick_;
    if (!rollback_enabled_) start_pads(tick_ + 1, last_own_);
    mode_ = Mode::sealed;
    begin_clock(BeginClock::join);
    last_tick_at_ = now;
    // The STATEHASH raster from here (round J's review: a classic joiner kept
    // begin_visit's 600 and reported its first member tick in [600, 1200),
    // off the raster: a report the relay never completes, 5-10 ms in the
    // moment of the join).
    next_statehash_ = (tick_ / config_.checkpoint_period + 1) * config_.checkpoint_period;
    // Who is there: the toast waits for INSTANCE_INFO to name this stage
    // group (the relay sends it at the JOIN), two seconds at most.
    join_toast_due_ = now + 2.0;
    join_toast(now);
}

void Session::join_toast(double now) {
    if (join_toast_due_ < 0) return;
    // The own instance's members in this stage group (INSTANCE_INFO's flag
    // 16; a JOIN names no member), once INSTANCE_INFO has this member at the
    // engine's stage: before, it may still describe the stage group it came
    // from.
    std::vector<std::string> names;
    bool current = false;
    if (instance_) {
        const std::string stage = engine_.stage();
        for (const auto& m : instance_->members)
            if (m.member == member_id_ && is_same_stage(m.stage, stage)) current = true;
        if (current)
            for (const auto& m : instance_->members)
                if ((m.flags & w::InstanceMember::same_group) && m.member != member_id_) names.push_back(member_name(m.member));
    }
    if (names.empty() && now < join_toast_due_) return;
    join_toast_due_ = -1;
    if (names.empty()) {
        // (No INSTANCE_INFO in time: the slots' known names.)
        for (int s = 0; s < 4; ++s)
            if (s != slot_ && (present_ & (1u << s)) && slot_members_[std::size_t(s)] != kNoMember) names.push_back(slot_name(s));
    }
    std::string list;
    for (std::size_t i = 0; i < names.size(); ++i) list += (i ? (i + 1 == names.size() ? " and " : ", ") : "") + names[i];
    notice(list.empty() ? std::string("You joined the group.") : "You joined " + list + ".");
}

// ---- choices and presentation
void Session::choose_boss(w::Choice choice) {
    if (mode_ != Mode::parked) return;
    send(w::Type::barrier_choice, w::encode(w::BarrierChoice{inst_, choice}));
    trace("boss choice %s travel=%d", choice == w::Choice::wait ? "wait" : "alone", int(chosen_travel_));
    parked_at_ = now_; // the five seconds count from the choice
    if (choice == w::Choice::wait) {
        // (JT4: the relay holds on until the fight ends, without a time limit; the question stays for B, the five-second rule
        // stays off.)
        boss_wait_sent_ = true;
        loading_ = boss_line();
        return;
    }
    boss_choice_ = false;
    boss_wait_sent_ = false;
    loading_ = chosen_travel_ ? "Entering at " + floor_title(barrier_stage_) + "..." : std::string("Going alone...");
}

void Session::boss_press(bool a, bool b) {
    if (!boss_choice_ || mode_ != Mode::parked) return;
    if (b) choose_boss(w::Choice::alone);
    else if (a && !boss_wait_sent_) choose_boss(w::Choice::wait);
}

std::string Session::boss_line() const {
    // JT4 (join design 1.3): a travel names its host and where B enters ("Kim is in a boss fight. A: Wait  B: Enter at Goblin
    // Pass"); a walk-in the group there.
    if (chosen_travel_ && !chosen_host_.empty())
        return chosen_host_ + " is in a boss fight. " + (boss_wait_sent_ ? "Waiting.  B: Enter at " : "A: Wait  B: Enter at ") +
               floor_title(barrier_stage_);
    std::string names;
    for (std::size_t i = 0; i < boss_names_.size(); ++i) names += (i ? (i + 1 == boss_names_.size() ? " and " : ", ") : "") + boss_names_[i];
    if (names.empty()) names = "The group";
    return names + (boss_names_.size() > 1 ? " fight" : " fights") + " a boss. " +
           (boss_wait_sent_ ? std::string("Waiting for the fight to end.  B: Go alone") : std::string("A: Wait  B: Go alone"));
}

void Session::send_intent(w::IntentKind kind, int argument) {
    if (mode_ != Mode::solo && mode_ != Mode::sealed) return;
    if (kind == w::IntentKind::give_up && apart()) {
        // The relay has this member in no stage group, so it stamps nothing for it: the own engine takes the wish, at the next step
        // that lets a member go (apply_events), as it takes a stamped one.
        w::Event event{w::EventKind::intent};
        event.slot = std::uint8_t(slot_);
        event.intent_kind = std::uint8_t(kind);
        event.argument = argument;
        events_.push_back({tick_, std::move(event)});
        trace("give up inst=%u visit=%u tick=%u: apart, the own engine takes it", inst_, visit_, tick_);
        return;
    }
    send(w::Type::intent, w::encode(w::Intent{inst_, visit_, kind, argument}));
}

void Session::send_heading(const std::string& stage, int point) {
    send(w::Type::heading, w::encode(w::Heading{inst_, stage, std::uint8_t(std::clamp(point, 0, 255)), engine_.session_context_hash()}));
}

void Session::set_rate(std::uint32_t steps_per_second) {
    config_.rate = steps_per_second;
    send(w::Type::rate, w::encode(steps_per_second));
}

bool Session::take_engine_replaced() {
    const bool replaced = engine_replaced_;
    engine_replaced_ = false;
    return replaced;
}

std::vector<std::string> Session::take_notices() { return std::exchange(notices_, {}); }

// ---- room story (SEAMLESS.md 8.3)
void Session::take_story(const engine::RoomStory& story, std::pair<std::uint32_t, std::uint8_t> owner) {
    // (An older one overtaken in flight is dropped.)
    if (owner == std::make_pair(member_id_, own_box_) && !(own_confirmed_ && story.revision < own_confirmed_->revision)) own_confirmed_ = story;
    if (owner == visit_owner_ && !(confirmed_ && story.revision < confirmed_->revision)) confirmed_ = story;
}

void Session::open_line() {
    CounterLine line;
    line.inst = inst_;
    line.visit = visit_;
    const auto values = engine_.story_values();
    for (const auto c : engine::story::additive_counters()) {
        const auto it = values.counters.find(c);
        line.base[c] = it == values.counters.end() ? 0 : it->second;
    }
    lines_.assign(1, std::move(line));
}

void Session::send_story(double now, bool at_barrier) {
    if (const auto* run = engine_.timed_run(); run && run->active()) return;
    // (Not between a reconnect's OK line and its WELCOME: the visit's owner key
    // is checked there, round I1a's review.)
    if (!confirmed_ || !hello_done_ || !transport_ || resume_after_lost_) return;
    if (ui_stage(engine_.stage())) return;
    const auto values = engine_.story_values();
    auto delta = engine::story::pending(*confirmed_, values);
    if (!at_barrier) {
        if (delta.phase && delta.phase <= refused_phase_) delta.phase = 0;
        std::erase_if(delta.flags, [&](std::int32_t f) { return refused_flags_.contains(f); });
        std::erase_if(delta.folder, [&](std::int32_t k) { return refused_folder_.contains(k); });
    }
    std::erase_if(lines_, [](const CounterLine& l) {
        if (!l.final_growth) return false;
        for (const auto& [c, g] : *l.final_growth)
            if (g > (l.taken.contains(c) ? l.taken.at(c) : 0)) return false;
        return true;
    });
    for (auto& line : lines_) {
        if (line.awaiting_id) continue;
        for (const auto c : engine::story::additive_counters()) {
            std::int32_t growth = 0;
            if (line.final_growth) {
                growth = line.final_growth->contains(c) ? line.final_growth->at(c) : 0;
            } else {
                const auto it = values.counters.find(c);
                growth = std::max(0, (it == values.counters.end() ? 0 : it->second) - line.base[c]);
            }
            if (growth > line.taken[c] && delta.counters.size() < w::kMaxStoryLines)
                delta.counters.push_back({c, line.inst, line.visit, growth});
        }
    }
    if (delta.empty()) {
        story_last_ = {};
        return;
    }
    const bool retry_due = story_retry_at_ > 0 && now >= story_retry_at_;
    if (!at_barrier && !retry_due && delta == story_last_ && now - story_sent_at_ < config_.story_interval) return;
    story_retry_at_ = 0;
    w::Story m{inst_, visit_, confirmed_->revision, std::move(delta), visit_owner_.first, visit_owner_.second};
    send(w::Type::story, w::encode(m));
    trace("story inst=%u visit=%u rev=%u phase=%u flags=%zu keys=%zu counters=%zu%s", inst_, visit_, m.revision, unsigned(m.delta.phase),
          m.delta.flags.size(), m.delta.folder.size(), m.delta.counters.size(), at_barrier ? " barrier" : "");
    story_last_ = m.delta;
    story_sent_at_ = now;
    story_in_flight_.push_back(std::move(m));
    if (story_in_flight_.size() > 64) story_in_flight_.pop_front(); // (an old server that never answers)
}

void Session::on_story_ack(const w::StoryAck& ack) {
    // (A STORY_ACK without an owner key is the own: the session's first one,
    // before the member id is known, has the own too.)
    const auto owner = ack.owner ? std::make_pair(ack.owner, ack.box) : std::make_pair(member_id_, own_box_);
    if (visit_owner_.first == 0) visit_owner_ = std::make_pair(member_id_, own_box_);
    if (!ack.story.empty()) {
        auto story = engine::story::decode_story(ack.story, ack.revision);
        // Round G-core (8.8): a guest inside a stage is told once per visit when
        // the host's story gains a phase step or a key item its engine lacks;
        // the engine takes it only at the next barrier (never mid-stage, 8.5).
        if (owner == visit_owner_ && owner.first != member_id_ && confirmed_ && mode_ != Mode::parked && !ui_stage(engine_.stage()) &&
            moved_on_noticed_ != std::make_pair(inst_, visit_)) {
            const auto values = engine_.story_values();
            bool moved = engine::story::phase(story) > std::max(engine::story::phase(*confirmed_), engine::story::phase(values));
            for (int k = 0; k < engine::story::kKeys && !moved; ++k) {
                const auto it = values.folder.find(k);
                moved = story.folder[std::size_t(k)] && !confirmed_->folder[std::size_t(k)] && (it == values.folder.end() || !it->second);
            }
            if (moved) {
                moved_on_noticed_ = std::make_pair(inst_, visit_);
                notice(member_name(owner.first) + "'s story moved on. It reaches your game at your next stage change.");
            }
        }
        take_story(story, owner);
    }
    if (!(ack.flags & w::StoryAck::answer) || story_in_flight_.empty()) return;
    const auto sent = std::move(story_in_flight_.front());
    story_in_flight_.pop_front();
    std::set<std::int32_t> again; // counters refused for the rate, wait or not_member: sent again
    for (const auto& x : ack.refused) {
        if (x.reason == engine::StoryRefusal::rate) {
            if (x.kind == engine::StoryRefused::Kind::counter) again.insert(x.index);
            continue;
        }
        if (x.reason == engine::StoryRefusal::held) continue; // the host's grace: kept, the confirmed story brings it once merged
        // Round G-core (8.8): earned, the server merges it when due (the one-per-visit rule or a guest's spacing); not
        // sent again before the next barrier (a resend from another stage would only be refused for the stage), no
        // notice: the confirmed story brings it.
        if (x.reason == engine::StoryRefusal::queued) {
            switch (x.kind) {
            case engine::StoryRefused::Kind::phase: refused_phase_ = std::max<std::uint8_t>(refused_phase_, std::uint8_t(x.index)); break;
            case engine::StoryRefused::Kind::flag: refused_flags_.insert(x.index); break;
            case engine::StoryRefused::Kind::folder: refused_folder_.insert(x.index); break;
            case engine::StoryRefused::Kind::counter: break;
            }
            continue;
        }
        if (x.reason == engine::StoryRefusal::wait || x.reason == engine::StoryRefusal::not_member) {
            // Not yet (the visit is too young or already gave its step; the
            // server has no stage for this member right now): sent again soon,
            // not only at the next barrier, where it would come from a stage
            // that does not set it.
            if (x.kind == engine::StoryRefused::Kind::counter) again.insert(x.index);
            story_retry_at_ = now_ + config_.story_retry_interval;
            continue;
        }
        switch (x.kind) {
        case engine::StoryRefused::Kind::phase: refused_phase_ = std::max<std::uint8_t>(refused_phase_, std::uint8_t(x.index)); break;
        case engine::StoryRefused::Kind::flag: refused_flags_.insert(x.index); break;
        case engine::StoryRefused::Kind::folder: refused_folder_.insert(x.index); break;
        case engine::StoryRefused::Kind::counter: break; // taken as done (dropped ones go back at the barrier)
        }
    }
    trace("story_ack rev=%u refused=%zu", ack.revision, ack.refused.size());
    for (const auto& g : sent.delta.counters) {
        if (again.contains(g.counter)) continue;
        for (auto& line : lines_)
            if (!line.awaiting_id && line.inst == g.inst && line.visit == g.visit) line.taken[g.counter] = std::max(line.taken[g.counter], g.growth);
    }
}

Overlay Session::overlay(double now) const {
    Overlay o;
    o.loading = loading_;
    if (o.loading.empty() && story_hold_) o.loading = "Loading your story...";
    // (The own JOIN waits in the target's stage: its START menu, a scene.)
    if (o.loading.empty() && mode_ == Mode::observing && own_join_held_since_ >= 0 && now - own_join_held_since_ > 2.0)
        o.loading = "Waiting for " + waited_for() + "...";
    o.boss_choice = boss_choice_;
    o.connection_lost = mode_ == Mode::lost || (resume_after_lost_ && !hello_done_);
    if (o.connection_lost && o.loading.empty() && mode_ == Mode::lost) o.loading = "Connection lost, reconnecting...";
    if (mode_ == Mode::catching_up && state_last_ > state_first_)
        o.progress = float(std::clamp(double(tick_ - state_first_) / double(std::max(1u, state_last_ - state_first_)), 0.0, 1.0));
    o.waiting_for_server = (mode_ == Mode::sealed || mode_ == Mode::observing) && now - last_tick_at_ > 0.5;
    for (int s = 0; s < 4; ++s)
        o.lagging[std::size_t(s)] = (present_ & (1u << s)) && slot_members_[std::size_t(s)] != kNoMember &&
                                    lagging_members_.contains(slot_members_[std::size_t(s)]);
    o.slow_uplink = lagging_members_.contains(member_id_);
    // Round I1b (19.30.7): a GO's barrier the relay holds for the target's
    // floor: after 10 s "Waiting for Kim's floor..." with B: Back to the lobby.
    if (mode_ == Mode::parked && go_parked_at_ >= 0 && now - go_parked_at_ > 10.0) {
        o.loading = "Waiting for " + go_first_name(nullptr) + "'s floor...";
        o.go_back = true;
        // (The game's A / B as the controller's pictures: the line goes through prompt_text; round I1b's integration.)
        o.go_back_line = go_back_asked_ ? "End the instance for everyone?   {A} Yes   {B} No" : "{B} Back to the lobby";
    }
    if (host_away_until_ >= 0 && wid_ != 0) {
        const int left = int(std::ceil(std::max(0.0, host_away_until_ - now)));
        o.status = host_away_name_ + " lost the connection. Waiting for " + host_away_name_ + "... " + std::to_string(left) + " s";
    }
    return o;
}

// ---- Round J: checkpoints and the join from one (docs/SEAMLESS.md 6.13.4-6.13.5)

// After a member's step: STATEHASH at the first state-safe tick at or after
// every checkpoint period (with the load end K), and the donor's upload
// asked for by CHECKPOINT_ASK at the next state-safe tick.
void Session::checkpoint_tick(double now) {
    (void)now;
    if (!hub_checkpoints_ || !load_end_ || inst_ == 0 || checkpoints_off_) return;
    // A solo leader (round J's review): nobody to compare a hash with, so no
    // hash every period (5-7 ms each); the relay needs only K, once (a join
    // asks for a fresh upload anyway). From the first joiner on (sealed) the
    // reports come with hashes again.
    const bool solo = mode_ == Mode::solo;
    if (solo && load_end_told_ && !checkpoint_asked_) return;
    bool due = tick_ >= next_statehash_;
    // A whole period passed without a report (a member since a moment, or
    // a stretch without a state-safe tick on every machine alike): the
    // reports go on with the next period.
    if (due && tick_ >= next_statehash_ + config_.checkpoint_period) {
        next_statehash_ = (tick_ / config_.checkpoint_period + 1) * config_.checkpoint_period;
        due = false;
    }
    if (!due && !checkpoint_asked_) return;
    if (!engine_.state_safe()) return;
    // A membership event of an earlier tick that still waits for its step
    // (6.5: a scene runs, which is state-safe) is this session's, not the
    // engine's, and a rebuild gets only the events from T on: it would miss
    // the JOIN or LEAVE for good. The upload waits until it applied; the
    // hashes, equal on every member, do not.
    const bool event_waits = std::any_of(events_.begin(), events_.end(), [&](const auto& e) { return e.tick < tick_; });
    if (due && solo) {
        send(w::Type::statehash, w::encode(w::StateHash{inst_, visit_, tick_, 0, *load_end_, w::StateHash::load_end_only}));
        trace("statehash inst=%u visit=%u tick=%u k=%u load end only (solo)", inst_, visit_, tick_, *load_end_);
        load_end_told_ = true;
        next_statehash_ = (tick_ / config_.checkpoint_period + 1) * config_.checkpoint_period;
        periodic_asked_ = false;
        due = false;
    }
    if (due) {
        const auto t0 = clock_seconds();
        std::uint64_t hash = 0;
        try {
            hash = engine_.tick_state_hash();
        } catch (const std::exception& error) {
            // (A TickStateError: every engine of the instance is alike, so
            // every member stops here; the joins of this visit go the classic way.)
            checkpoints_off_ = true;
            checkpoint_asked_ = periodic_asked_ = false;
            log("tick state not written at tick %u (%s): no checkpoints in this visit", tick_, error.what());
            trace("statehash off inst=%u visit=%u tick=%u: %s", inst_, visit_, tick_, error.what());
            return;
        }
        tick_hash_ = std::pair{tick_, hash};
        send(w::Type::statehash, w::encode(w::StateHash{inst_, visit_, tick_, hash, *load_end_, 0}));
        // DW4_TRACE_TICKSTATE_DUMP=DIR (test runs): the canonical state of every STATEHASH, for
        // tools/online/tickstate_diff.py.
        if (const char* dir = std::getenv("DW4_TRACE_TICKSTATE_DUMP"); dir && *dir) try {
            const auto bytes = engine_.save_tick_state(true);
            const std::string path = std::string(dir) + "/statehash_" + config_.own_name + "_" + std::to_string(inst_) + "_" +
                                     std::to_string(visit_) + "_" + std::to_string(tick_) + ".bin";
            if (FILE* f = std::fopen(path.c_str(), "wb")) {
                std::fwrite(bytes.data(), 1, bytes.size(), f);
                std::fclose(f);
            }
        } catch (const std::exception&) {
        }
        trace("statehash inst=%u visit=%u tick=%u hash=%016llx k=%u ms=%.2f", inst_, visit_, tick_, static_cast<unsigned long long>(hash),
              *load_end_, (clock_seconds() - t0) * 1000.0);
        next_statehash_ = (tick_ / config_.checkpoint_period + 1) * config_.checkpoint_period;
        if (periodic_asked_ && !event_waits) {
            periodic_asked_ = false;
            checkpoint_asked_ = true;
        }
    }
    if (checkpoint_asked_ && !event_waits) upload_checkpoint();
}

void Session::upload_checkpoint() {
    checkpoint_asked_ = false;
    const auto t0 = clock_seconds();
    std::vector<std::uint8_t> raw;
    std::uint64_t hash = 0;
    try {
        raw = engine_.save_tick_state(false);
        // (The STATEHASH of this tick computed it already: the upload of a
        // periodic ask comes with it, one hash less in that frame.)
        hash = tick_hash_ && tick_hash_->first == tick_ ? tick_hash_->second : engine_.tick_state_hash();
    } catch (const std::exception& error) {
        checkpoints_off_ = true;
        log("checkpoint not taken at tick %u (%s): no checkpoints in this visit", tick_, error.what());
        return;
    }
    if (raw.empty()) return;
    std::vector<std::uint8_t> payload;
    if (config_.compress) {
        payload.push_back(1);
        const auto packed = config_.compress(raw);
        payload.insert(payload.end(), packed.begin(), packed.end());
    } else {
        payload.push_back(0);
        payload.insert(payload.end(), raw.begin(), raw.end());
    }
#ifdef DW4_ONLINE_DEV
    // DW4_ONLINE_TEST_BAD_CHECKPOINT=1 (development builds; scenario JB): the
    // upload is damaged on the way (one byte of the state flipped), so the
    // joiner's rebuild fails and the relay falls back.
    if (const char* bad = std::getenv("DW4_ONLINE_TEST_BAD_CHECKPOINT"); bad && *bad == '1' && payload.size() > 64)
        payload[payload.size() / 2] ^= 0x5A;
#endif
    constexpr std::size_t kChunk = 60 * 1024;
    for (std::size_t off = 0; off < payload.size(); off += kChunk) {
        w::Checkpoint c{inst_, visit_, tick_, hash, *load_end_, std::uint32_t(payload.size()), std::uint32_t(off), {}};
        c.bytes.assign(payload.begin() + std::ptrdiff_t(off), payload.begin() + std::ptrdiff_t(std::min(payload.size(), off + kChunk)));
        send(w::Type::checkpoint, w::encode(c));
    }
    // Its check tick's NETFP follows when that tick is executed (after_step;
    // a second upload within kReadyCheckTicks keeps the first one's, lane
    // jready's review: one slot dropped it, and its joiner waited 2 s).
    check_fp_ticks_.push_back(w::check_tick(tick_));
    if (check_fp_ticks_.size() > 4) check_fp_ticks_.erase(check_fp_ticks_.begin());
    trace("checkpoint inst=%u visit=%u tick=%u raw=%zu sent=%zu ms=%.2f check=%u", inst_, visit_, tick_, raw.size(), payload.size(),
          (clock_seconds() - t0) * 1000.0, check_fp_ticks_.back());
}

// A join from a checkpoint (6.13.2 steps 1-6): the visit's load snapshot,
// its load ticks [0, K) (the load end must come exactly at K), the tick
// state of T, its hash, the traversal its last step still lacks; then the
// ticks from T as a catch-up. false: the rebuild failed and CHECKPOINT_BAD
// went out (the classic state follows).
bool Session::rebuild_from_checkpoint(w::StateData& state, double now) {
    const double t0 = clock_seconds();
    auto bad = [&](w::CheckpointBadReason reason, const std::string& section) {
        send(w::Type::checkpoint_bad, w::encode(w::CheckpointBad{inst_, visit_, state.checkpoint_tick, reason, section.substr(0, 64)}));
        log("checkpoint of tick %u refused (%u): %s", state.checkpoint_tick, unsigned(reason), section.c_str());
        trace("checkpoint bad inst=%u visit=%u tick=%u reason=%u section=%s", inst_, visit_, state.checkpoint_tick, unsigned(reason),
              section.c_str());
        from_checkpoint_ = false;
        return false;
    };
    const auto& payload = *state.checkpoint;
    if (payload.empty()) return bad(w::CheckpointBadReason::decode, "payload");
    std::vector<std::uint8_t> raw;
    try {
        if (payload[0] == 0) raw.assign(payload.begin() + 1, payload.end());
        else if (payload[0] == 1 && config_.decompress) raw = config_.decompress(std::span(payload).subspan(1));
        else return bad(w::CheckpointBadReason::decode, "codec");
    } catch (const std::exception&) {
        return bad(w::CheckpointBadReason::decode, "decompress");
    }
    staff_results(true); // (before the engine is replaced: a fresh one has none)
    if (!engine_.restore(state.snapshot, nullptr, state.kuzuhamon)) return bad(w::CheckpointBadReason::decode, "snapshot");
    engine_replaced_ = true;
    gestures_new_engine();
    ready_sent_ = false;
    // The visit's counter line from its load, as the classic path opens it (a
    // joiner's growth includes the instance's: one line, taken once, round 59b
    // d54d7b0); opened at T it would leave out the growth before T (integration
    // of rounds G-core and J).
    open_line();
    slot_ = state.slot;
    engine_.set_view_slot(slot_);
    present_ = engine_.present_mask();
    engine_.set_split_identity(-1);
    engine_.set_fork_sides(state.forks);
    engine_.set_replay(true);
    events_.clear();
    // The load ticks: the load end comes at K exactly (6.13.2 step 2).
    const std::uint32_t k = std::uint32_t(state.load_ticks.size());
    tick_ = 0;
    for (auto& body : state.load_ticks) {
        if (engine_.load_ended()) return bad(w::CheckpointBadReason::load_end, "early");
        for (auto& e : body.events) events_.push_back({tick_, std::move(e)});
        apply_events(true);
        engine_.replay_step(pads_of(body));
        staff_results(false); // (a replayed step's: answered before, or at the resync's end)
        (void)engine_.take_split();
        ++tick_;
    }
    if (!engine_.load_ended()) return bad(w::CheckpointBadReason::load_end, "late");
    // (The apply and the hash's writer may throw on a damaged or foreign
    // state: a CHECKPOINT_BAD and the classic state, never the game's end;
    // round J's review.)
    try {
        if (const auto error = engine_.apply_tick_state(raw, state.checkpoint_kuzuhamon); !error.empty()) {
            const auto colon = error.find(':');
            const auto section = error.substr(0, colon);
            return bad(section == "header" ? w::CheckpointBadReason::version : w::CheckpointBadReason::topology, error);
        }
        if (engine_.tick_state_hash() != state.checkpoint_hash) return bad(w::CheckpointBadReason::hash, "hash");
        // The donor took the state in after_step, before that step's
        // traversal (simulation, 4.2). Made up here, after the hash and
        // before the first tick. Left to the host's next picture it was lost
        // when the ticks from T were here already and the catch-up ran in
        // this pass: a goblin's attack began one step late, and the rebuilt
        // joiner parted from its partners 60 ticks after T (scenario M1).
        engine_.traverse_scene();
    } catch (const std::exception& error) {
        return bad(w::CheckpointBadReason::topology, std::string("throws: ") + error.what());
    }
    // The members the state has: a JOIN or LEAVE before T is not among the
    // ticks from T, whose events the classic path replays (apply_events), so
    // the session takes them from the engine (S3: the second joiner had the
    // first joiner's slot missing and waited for three members for good).
    present_ = engine_.present_mask();
    for (int s = 0; s < 4; ++s)
        if (s != slot_ && !(present_ & (1u << s))) {
            slot_members_[std::size_t(s)] = kNoMember;
            drop_gestures(s, state.checkpoint_tick + kGestureLead);
        }
    // At T: the ticks from T follow as a catch-up (a few, 6.13.5).
    from_checkpoint_ = true;
    load_end_ = k;
    tick_ = state.checkpoint_tick;
    next_statehash_ = (tick_ / config_.checkpoint_period + 1) * config_.checkpoint_period;
    rebuild_ms_ = (clock_seconds() - t0) * 1000.0;
    hub_ = is_hub_stage(engine_.stage());
    trace("state purpose=%u inst=%u visit=%u slot=%u checkpoint=%u k=%u ticks=%zu rebuild_ms=%.1f raw=%zu", unsigned(state.purpose), state.inst,
          state.visit, unsigned(state.slot), state.checkpoint_tick, k, state.ticks.size(), rebuild_ms_, raw.size());
    for (std::size_t i = 0; i < state.ticks.size(); ++i) ticks_.emplace(state.first + std::uint32_t(i), std::move(state.ticks[i]));
    std::erase_if(ticks_, [&](const auto& t) { return t.first < state.first; });
    state_first_ = state.first;
    state_last_ = state.first + std::uint32_t(state.ticks.size());
    events_.clear();
    // (Its members' names come with the next INSTANCE_INFO: on_state voided
    // the older one's slots; nothing is named here.)
    name_slots();
    // READY names the checkpoint's check tick T + kReadyCheckTicks - 1, whose
    // NETFP the donor sends a quarter second after its upload, or a later
    // multiple of 60 the catch-up replayed (the members' NETFP): the relay
    // compares the rebuild with the instance after at least kReadyCheckTicks
    // replayed steps (round J's review: READY of T - 1 met no fingerprint and
    // went unchecked; since then it named the first multiple of 60 after T and
    // waited up to a second for it; protocol 48).
    check_fp_ticks_.clear();
    ready_check_tick_ = w::check_tick(state.checkpoint_tick);
    replay_fingerprints_.clear();
    replayed_steps_ = 0;
    replay_seconds_ = 0;
    starved_ = 0;
    starved_since_ = 0;
    catch_up_started_ = t0;
    mode_ = Mode::catching_up;
    run_catch_up(now);
    return true;
}

} // namespace dw4::game::online
