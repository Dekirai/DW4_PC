// Release 0.2.6: the chat in the world session (the chat design 4-5 with its
// critic; the wire is SEAMLESS.md 6.3 "Round 026"). A typed line becomes
// CHAT_SEND, a new channel for the input line or a system line of the
// client's own; CHAT lines go into the session's log ring, CHAT_RESULT
// answers the own line (as text when refused, "Not sent." when none comes in
// kChatAnswerSeconds), and a line still waiting goes again with the same req
// after a reconnect (the relay runs a command once per req).
//
// Presentation only: nothing here reaches the engine, the sealed record, the
// snapshots, the tick state or the fingerprints.
#include "session.hpp"

#include <algorithm>
#include <ctime>

namespace dw4::game::online {
namespace w = wire;

chat::Context Session::chat_context() const {
    chat::Context c;
    const auto stage = engine_.stage();
    c.in_instance = wid_ != 0;
    // (At home as the relay decides it: no seat in an instance and a hub stage.)
    c.home = wid_ == 0 && is_hub_stage(stage);
    c.private_instance = c.in_instance && instance_ && instance_->wid == wid_ && instance_->visibility == w::Visibility::private_;
    if (!c.home && !stage.empty()) c.stage = config_.floor_name ? config_.floor_name(stage) : stage_title(stage);
    c.last_whisperer = chat_last_whisperer_;
    c.whisper_partner = chat_whisper_partner_;
    c.global = chat_global_;
    c.in_party = party_.party != 0;
    return c;
}

std::vector<std::string> Session::chat_names() const {
    std::vector<std::string> out;
    for (const auto& [member, name] : names_)
        if (member != member_id_ && !name.empty()) out.push_back(name);
    return out;
}

bool Session::chat_enter(std::string_view typed, double now) { return chat_submit(typed, now) != chat::Action::none; }

chat::Action Session::chat_submit(std::string_view typed, double now) {
    chat_tab_ = {};
    auto parsed = chat::parse(typed, chat_context(), chat_current_);
    if (parsed.channel == w::ChatSendChannel::command && parsed.action == chat::Action::send &&
        (chat::lower(parsed.text) == "/lfg" || chat::lower(parsed.text.substr(0, 5)) == "/lfg ")) {
        const auto args = parsed.text.size() > 5 ? parsed.text.substr(5) : std::string("list");
        parsed.text = "/lfg " + std::to_string(engine_.session_context_hash()) + " " + args;
        if (chat::length(parsed.text) > w::kChatCommandChars) {
            chat_system("Use /lfg, /lfg post, /lfg join NAME, /lfg check or /lfg close.", now);
            return chat::Action::local;
        }
    }
    chat_current_ = parsed.current;
    switch (parsed.action) {
    case chat::Action::none:
    case chat::Action::set_channel: return parsed.action;
    case chat::Action::local: chat_system(parsed.system, now); return parsed.action;
    case chat::Action::gesture: gesture_ask_ = parsed.gesture; return parsed.action; // (no line, nothing sent)
    case chat::Action::send: break;
    }
    if (!connected()) {
        chat_system(chat::kNotSent, now);
        return chat::Action::send;
    }
    if (++chat_req_ == 0) ++chat_req_;
    ChatPending pending{w::ChatSend{chat_req_, parsed.channel, parsed.target, parsed.text}, now};
    send(w::Type::chat_send, w::encode(pending.line));
    // (The structured trace never carries the text: channel and length only.)
    trace("chat send req=%u channel=%u length=%zu", pending.line.req, unsigned(parsed.channel), chat::length(parsed.text));
    // (P2: a typed "/invite <name>" is one of the relay's invites in order, as the Party page's.)
    if (parsed.channel == w::ChatSendChannel::command && parsed.text.size() > 8 && chat::lower(parsed.text.substr(0, 8)) == "/invite ") {
        const std::string_view rest = std::string_view(parsed.text).substr(8);
        const std::string name(rest.substr(0, rest.find(' ')));
        if (!name.empty()) party_sent_.push_back({0, chat::lower(name), now + 10.0, false});
    }
    const bool help = parsed.channel == w::ChatSendChannel::command && chat::lower(parsed.text) == "/help";
    chat_pending_.push_back(std::move(pending));
    // (A line of its own, whatever the relay answers and whether it does.)
    if (help && !config_.test_account) {
        chat_system(chat::kGestureHelp, now);
        chat_system("Quest groups: /lfg, /lfg post, /lfg join NAME, /lfg check or /lfg close.", now);
    }
    return chat::Action::send;
}

std::string Session::chat_tab(std::string_view typed) {
    const auto names = chat_names();
    auto r = chat::tab(typed, names, chat_context(), chat_current_, chat_tab_);
    chat_current_ = r.current;
    return std::move(r.line);
}

void Session::chat_whisper(std::string_view name) {
    if (!chat::user_name(name)) return;
    chat_tab_ = {};
    chat_current_ = {chat::Channel::whisper, chat::lower(name)};
    chat_whisper_partner_ = std::string(name);
}

chat::Action Session::chat_block(std::string_view name, double now) {
    if (!chat::user_name(name)) return chat::Action::none;
    // (The relay's command table: /block calls the social service; a block
    // is never revealed to the other side.)
    const auto current = chat_current_;
    const auto action = chat_submit(chat::block_command(name), now);
    chat_current_ = current;
    return action;
}

void Session::chat_system(std::string text, double now, bool toast) {
    chat::Line line;
    line.channel = w::ChatChannel::system;
    line.text = std::move(text);
    line.local = true;
    line.toast = toast;
    line.at = now;
    line.wall = std::int64_t(std::time(nullptr));
    chat_log_.add(std::move(line));
}

void Session::on_chat(const w::Chat& m, double now) {
    // (The sender's name for the card and Tab: a room line can come from a
    // stranger whom no MEMBER_INFO introduced.)
    if (m.sender != 0 && !m.sender_name.empty()) names_[m.sender] = m.sender_name;
    if (m.channel == w::ChatChannel::whisper_from && !m.sender_name.empty()) chat_last_whisperer_ = chat_whisper_partner_ = m.sender_name;
    if (m.channel == w::ChatChannel::whisper_to && !m.other.empty()) chat_whisper_partner_ = m.other;
    // ([chat] global off: a Global line never reaches this machine's log.)
    if (m.channel == w::ChatChannel::global && !chat_global_) return;
    // (As the send's trace: channel, sender and length, never the text.)
    trace("chat line channel=%u sender=%u length=%zu", unsigned(m.channel), m.sender, chat::length(m.text));
    // (P2: the relay's answers to the invites sent from here, and their ends;
    // its answers to /block and /unblock for the shown invite.)
    if (m.channel == w::ChatChannel::system) {
        party_block_line(m.text, now);
        if (!party_sent_.empty()) party_sent_answer(m.text, now);
    }
    chat::Line line;
    line.channel = m.channel;
    line.flags = m.flags;
    line.style = look::public_style(style(m.sender));
    line.sender = m.sender;
    line.sender_name = m.sender_name;
    line.other = m.other;
    line.text = m.text;
    line.at = now;
    line.wall = std::int64_t(std::time(nullptr));
    chat_log_.add(std::move(line));
}

void Session::on_chat_result(const w::ChatResult& m, double now) {
    const auto it = std::find_if(chat_pending_.begin(), chat_pending_.end(), [&](const ChatPending& p) { return p.line.req == m.req; });
    if (it == chat_pending_.end()) return; // (an answer after "Not sent.", or to a line of another connection)
    const auto line = std::move(it->line);
    chat_pending_.erase(it);
    trace("chat result req=%u code=%u seconds=%u", m.req, unsigned(m.result), m.seconds);
    if (m.result == w::ChatResultCode::done) return;
    chat_system(chat::result_text(m, line.channel, line.target), now);
}

void Session::chat_timers(double now) {
    if (chat_resend_due_ && connected()) {
        chat_resend_due_ = false;
        chat_resend(now);
    }
    for (auto it = chat_pending_.begin(); it != chat_pending_.end();) {
        if (now - it->sent_at < kChatAnswerSeconds) {
            ++it;
            continue;
        }
        log("chat: no answer to line %u in %.0f s", it->line.req, kChatAnswerSeconds);
        it = chat_pending_.erase(it);
        chat_system(chat::kNotSent, now);
    }
}

void Session::chat_resend(double now) {
    for (auto& p : chat_pending_) {
        send(w::Type::chat_send, w::encode(p.line));
        p.sent_at = now;
        trace("chat resend req=%u", p.line.req);
    }
}

} // namespace dw4::game::online
