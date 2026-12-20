// Release 0.2.6: the small party in the world session (the chat design 6;
// the wire and the rules are SEAMLESS.md 6.3 "Round 026"). PARTY_STATE
// replaces the session's whole party state (the rows and the oldest open
// invite, also the empty state every connect brings); the session's calls
// send PARTY_OP, and the relay answers them with CHAT system lines.
//
// Presentation only: nothing here reaches the engine, the sealed record, the
// snapshots, the tick state or the fingerprints.
#include "session.hpp"

#include <algorithm>

namespace dw4::game::online {
namespace w = wire;

namespace {
// (An invite the relay has not answered yet is dropped after this long: the
// answer was lost with the link. One it took lives for World:PartyInviteSeconds,
// 60 by default, and a little more: the relay's "Your invite to kim is
// closed." ends it at the right time.)
constexpr double kAnswerWait = 10.0;
constexpr double kInviteSeconds = 62.0;

bool same_name(std::string_view a, std::string_view b) { return !a.empty() && chat::lower(a) == chat::lower(b); }

// "<name><tail>": the name, or empty when the text is not of that form.
std::string_view name_before(std::string_view text, std::string_view tail) {
    if (text.size() <= tail.size() || !text.ends_with(tail)) return {};
    return text.substr(0, text.size() - tail.size());
}
std::string_view name_between(std::string_view text, std::string_view head, std::string_view tail) {
    if (!text.starts_with(head)) return {};
    return name_before(text.substr(head.size()), tail);
}
} // namespace

bool Session::party_leader() const {
    return std::any_of(party_.rows.begin(), party_.rows.end(),
                       [](const w::PartyRow& r) { return (r.flags & w::PartyRow::you) && (r.flags & w::PartyRow::leader); });
}

const Session::PartyInvite* Session::party_invite(double now) const {
    if (party_invite_.id == 0 || now >= party_invite_.until) return nullptr;
    return &party_invite_;
}

std::string Session::party_invite_text(const PartyInvite& invite) {
    const std::string who = invite.from_name.empty() ? std::string("A player") : invite.from_name;
    if (invite.size <= 1) return who + " invites you to a party.";
    return who + " invites you to a party (" + std::to_string(invite.size) + " members).";
}

bool Session::party_blocked(std::uint32_t from, std::string_view from_name) const {
    // (The name the relay introduced for that member, as the block's answer names it.)
    const auto it = names_.find(from);
    const std::string_view known = it != names_.end() ? std::string_view(it->second) : std::string_view();
    return std::any_of(party_blocked_.begin(), party_blocked_.end(),
                       [&](const std::string& x) { return same_name(x, from_name) || same_name(x, known); });
}

void Session::on_party_state(w::PartyState m, double now) {
    // (The whole state each time: a change while this member had no link,
    // such as a remove or the party's end, comes only as the connect's state.)
    // (A state without the answered invite: the relay is past it. Its numbers
    // start at 1 again after a restart, so the next invite may carry it.)
    if (m.invite != party_answered_) party_answered_ = 0;
    if (m.invite == 0 || m.invite == party_answered_ ||
        party_blocked(m.invite_from, m.invite_from_name)) {
        // (19.12: not from a blocked player. The relay keeps a blocked
        // player's open invite and sends it again at a reconnect: hidden here.)
        party_invite_ = {};
    } else if (m.invite != party_invite_.id) {
        party_invite_ = {m.invite, m.invite_from, m.invite_from_name, std::max(1, int(m.invite_size)), now, now + m.invite_seconds};
        if (!m.invite_from_name.empty()) names_[m.invite_from] = m.invite_from_name;
        // (Also in the chat's log, where the notice's line stays.)
        chat_system(party_invite_text(party_invite_) + " Answer it in F1 > Online.", now);
        log("party invite %u from %s (%u), party of %u, %u s", m.invite, m.invite_from_name.c_str(), m.invite_from, unsigned(m.invite_size),
            unsigned(m.invite_seconds));
    } else {
        // (The same invite again: the relay's seconds are the newer count.)
        party_invite_.until = now + m.invite_seconds;
        party_invite_.size = std::max(1, int(m.invite_size));
    }
    for (const auto& r : m.rows) {
        if (!r.name.empty() && !(r.flags & w::PartyRow::you)) names_[r.member] = r.name;
        // (An invited player who is a member now: that invite is over.)
        std::erase_if(party_sent_, [&](const PartySent& x) { return x.member == r.member || same_name(x.name, r.name); });
    }
    if (!(m == party_)) {
        unsigned own = 0;
        for (const auto& r : m.rows)
            if (r.flags & w::PartyRow::you) own = r.flags;
        trace("party state party=%u rows=%zu own=%u invite=%u", m.party, m.rows.size(), own, m.invite);
    }
    if (m.party != party_.party || m.rows.size() != party_.rows.size())
        log("party %u, %zu members%s", m.party, m.rows.size(), m.party == 0 ? " (none)" : "");
    party_ = std::move(m);
    // (The input line's Party channel ends with the party.)
    if (party_.party == 0 && chat_current_.channel == chat::Channel::party) chat_current_ = {};
}

bool Session::party_send(w::PartyOp op) {
    if (!connected()) return false;
    send(w::Type::party_op, w::encode(op));
    trace("party_op op=%u argument=%u name=%s", unsigned(op.op), op.argument, op.name.c_str());
    return true;
}

bool Session::party_invite_member(std::uint32_t member, double now) {
    if (member == 0 || member == kNoMember || member == member_id_) return false;
    if (!party_send({w::PartyOpKind::invite, member, {}})) return false;
    // (The relay names a card's invite by the name it introduced, "That player" for one it never did.)
    const std::string name = member_name(member);
    party_sent_.push_back({member, name.empty() ? std::string("That player") : name, now + kAnswerWait, false});
    return true;
}

bool Session::party_invite_name(std::string_view name, double now) {
    if (name.empty()) return false;
    // (A name the relay can never know answers as an unknown one does.)
    if (!chat::user_name(name)) {
        chat_system(std::string(name) + " is not available.", now);
        return false;
    }
    if (!party_send({w::PartyOpKind::invite, 0, chat::lower(name)})) return false;
    party_sent_.push_back({0, chat::lower(name), now + kAnswerWait, false});
    return true;
}

bool Session::party_answer(bool accept, double now) {
    const auto* invite = party_invite(now);
    if (!invite) return false;
    if (!party_send({accept ? w::PartyOpKind::accept : w::PartyOpKind::decline, invite->id, {}})) return false;
    log("party invite %u %s", invite->id, accept ? "accepted" : "declined");
    party_answered_ = invite->id;
    party_invite_ = {};
    return true;
}

bool Session::party_leave() {
    if (!in_party()) return false;
    return party_send({w::PartyOpKind::leave, 0, {}});
}

bool Session::party_promote(std::uint32_t member) {
    if (!party_leader()) return false;
    const auto it = std::find_if(party_.rows.begin(), party_.rows.end(), [&](const w::PartyRow& r) { return r.member == member; });
    // (Only a connected member's row: the relay answers an offline one "That player is offline.")
    if (it == party_.rows.end() || (it->flags & w::PartyRow::you) || !(it->flags & w::PartyRow::connected)) return false;
    return party_send({w::PartyOpKind::promote, member, {}});
}

bool Session::party_remove(std::uint32_t member) {
    if (!party_leader() || member == 0) return false;
    const auto it = std::find_if(party_.rows.begin(), party_.rows.end(), [&](const w::PartyRow& r) { return r.member == member; });
    if (it == party_.rows.end() || (it->flags & w::PartyRow::you)) return false;
    return party_send({w::PartyOpKind::remove, member, {}});
}

void Session::party_block_line(std::string_view text, double now) {
    // (ModerationCommands.cs: "You block kim now: neither of you sees the
    // other's chat." and "You no longer block kim.")
    std::string_view who = name_between(text, "You block ", " now: neither of you sees the other's chat.");
    if (!who.empty()) {
        if (std::none_of(party_blocked_.begin(), party_blocked_.end(), [&](const std::string& x) { return same_name(x, who); }))
            party_blocked_.push_back(chat::lower(who));
        if (party_invite(now) && party_blocked(party_invite_.from, party_invite_.from_name)) {
            // (Not declined: a block is never revealed; the relay closes the invite at its end.)
            log("party invite %u hidden (blocked)", party_invite_.id);
            trace("party invite hidden id=%u (blocked)", party_invite_.id);
            party_invite_ = {};
        }
        return;
    }
    who = name_between(text, "You no longer block ", ".");
    if (!who.empty()) std::erase_if(party_blocked_, [&](const std::string& x) { return same_name(x, who); });
}

void Session::party_sent_prune(double now) {
    std::erase_if(party_sent_, [now](const PartySent& x) { return now >= x.until; });
}

std::vector<Session::PartySent> Session::party_sent(double now) const {
    std::vector<PartySent> out;
    for (const auto& x : party_sent_)
        if (now < x.until) out.push_back(x);
    return out;
}

void Session::party_sent_answer(const std::string& text, double now) {
    party_sent_prune(now);
    const std::string_view t = text;
    // The relay's answer to an invite (World/Party.cs, in the order the invites went): the oldest unanswered one takes it.
    const bool taken = t == "Invite sent.";
    const bool refused = !taken && (!name_before(t, " is not available.").empty() || t == "You can't invite yourself." ||
                                    !name_before(t, " is already in your party.").empty() || !name_before(t, " is already in a party.").empty() ||
                                    t.starts_with("You're sending invites too fast.") || !name_between(t, "You already invited ", ".").empty() ||
                                    !name_between(t, "Too many invites to ", ". Try again later.").empty() || t == "Your party is full." ||
                                    t == "You're doing that too fast.");
    if (taken || refused) {
        const auto it = std::find_if(party_sent_.begin(), party_sent_.end(), [](const PartySent& x) { return !x.taken; });
        if (it == party_sent_.end()) return;
        if (taken) {
            it->taken = true;
            it->until = now + kInviteSeconds;
            return;
        }
        // ("You already invited kim.": the earlier one is still open; this one is the same invite.)
        const std::string_view again = name_between(t, "You already invited ", ".");
        const bool known = !again.empty() && std::any_of(party_sent_.begin(), party_sent_.end(), [&](const PartySent& x) {
            return x.taken && &x != &*it && same_name(x.name, again);
        });
        trace("party invite answer refused member=%u", it->member);
        if (!again.empty() && !known) {
            it->taken = true;
            it->until = now + kInviteSeconds;
        } else {
            party_sent_.erase(it);
        }
        return;
    }
    // An open invite's end: the invited player declined it, it ran out (or that player joined a party or left), or joined this one.
    std::string_view who = name_before(t, " declined the invite.");
    if (who.empty()) who = name_between(t, "Your invite to ", " is closed.");
    if (who.empty()) who = name_before(t, " joined the party.");
    if (!who.empty()) std::erase_if(party_sent_, [&](const PartySent& x) { return x.taken && same_name(x.name, who); });
}

std::string Session::party_invite_grey(std::uint32_t member, double now) const {
    if (!connected()) return "Not connected to the server.";
    if (member == member_id_) return "That's you.";
    for (const auto& r : party_.rows)
        if (r.member == member) return "Already in your party.";
    const std::string name = member_name(member);
    std::size_t open = 0;
    for (const auto& x : party_sent_) {
        if (now >= x.until) continue;
        if (x.member == member || same_name(x.name, name)) return "Invite sent: waiting for an answer.";
        ++open;
    }
    // (The relay counts the party's members and its open invites, four at most; this machine knows its own invites.)
    if (std::max<std::size_t>(party_.rows.size(), 1) + open >= w::kPartyMaxMembers) return "Your party is full.";
    if (instance_)
        for (const auto& x : instance_->members)
            if (x.member == member && !(x.flags & w::InstanceMember::connected)) return "Not connected right now.";
    return {};
}

} // namespace dw4::game::online
