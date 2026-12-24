#include "travel_players.hpp"

#include "online/presence.hpp"
#include "online/session.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <array>
#include <numbers>
#include <utility>

namespace dw4::game {
namespace travel = engine::travel;
namespace chat = online::chat;

namespace {
constexpr std::uint8_t kFriend = 1, kParty = 2; // wire::MemberInfo's relation
constexpr std::int32_t kJunkOpen = 321;         // the Shop Area's barrier is off (stagML13's start.lua)

static_assert(kTravelAnswerSeconds > online::Session::kChatAnswerSeconds);
} // namespace

std::vector<travel::PlayerRow> travel_rows(std::span<const TravelFigure> figures, std::span<const TravelMate> party, std::string_view stage,
                                           std::uint32_t own) {
    struct Sorted {
        bool friend_only{};
        std::string key;
        travel::PlayerRow row;
    };
    std::vector<Sorted> found;
    const auto listed = [&](std::uint32_t member) {
        return std::any_of(found.begin(), found.end(), [&](const Sorted& s) { return s.row.member == member; });
    };
    const auto add = [&](bool friend_only, travel::PlayerRow row) { found.push_back({friend_only, chat::lower(row.name), std::move(row)}); };
    for (const auto& f : figures) {
        const auto mate = std::find_if(party.begin(), party.end(), [&](const TravelMate& m) { return m.member == f.member; });
        const bool in_party = mate != party.end() || (f.relation & kParty) != 0;
        if (f.member == own || !(in_party || (f.relation & kFriend)) || listed(f.member)) continue;
        travel::PlayerRow row;
        row.member = f.member;
        row.name = mate != party.end() && !mate->name.empty() ? mate->name : f.name;
        row.same_part = true;
        row.at = f.at;
        row.reachable = f.age <= kFigureFresh && !f.busy && !f.closed;
        if (!row.name.empty()) add(!in_party, std::move(row));
    }
    const auto here = travel::part_of(stage);
    for (const auto& m : party) {
        if (m.member == own || m.name.empty() || listed(m.member)) continue;
        travel::PlayerRow row;
        row.member = m.member;
        row.name = m.name;
        // (In this part without a figure: /goto refuses the own part, and
        // there is no place to stand beside. Its rules for the other parts
        // are the server's to tell.)
        const auto part = travel::part_of(m.stage);
        row.reachable = m.in_lobby && part && part != here;
        add(false, std::move(row));
    }
    std::sort(found.begin(), found.end(), [](const Sorted& a, const Sorted& b) {
        if (a.friend_only != b.friend_only) return !a.friend_only;
        return a.key != b.key ? a.key < b.key : a.row.member < b.row.member;
    });
    std::vector<travel::PlayerRow> out;
    out.reserve(found.size());
    for (auto& s : found) out.push_back(std::move(s.row));
    return out;
}

void trim_travel_rows(std::vector<travel::PlayerRow>& rows) {
    for (std::size_t i = rows.size(); i-- > 0 && rows.size() > kTravelRows;)
        if (!rows[i].reachable) rows.erase(rows.begin() + std::ptrdiff_t(i));
    if (rows.size() > kTravelRows) rows.resize(kTravelRows);
}

std::vector<travel::PlayerRow> keep_travel_rows(std::span<const travel::PlayerRow> shown, std::vector<travel::PlayerRow> now) {
    std::vector<travel::PlayerRow> out;
    out.reserve(std::max(shown.size(), now.size()));
    for (const auto& old : shown) {
        const auto it = std::find_if(now.begin(), now.end(), [&](const travel::PlayerRow& r) { return r.member == old.member; });
        if (it != now.end()) {
            out.push_back(std::move(*it));
            now.erase(it);
        } else {
            out.push_back(old);
            out.back().reachable = false;
        }
    }
    for (auto& row : now) {
        if (out.size() >= kTravelRows) break;
        out.push_back(std::move(row));
    }
    return out;
}

bool closed_spot(travel::Part part, const engine::Vec3f& at, bool junk_open) {
    switch (part) {
    case travel::Part::central: return at.x > 180.0f && at.z > -450.0f && at.z < -230.0f;
    // (The junk part lies 30 above the shops: its floor is 70, theirs 40.)
    case travel::Part::shops: return !junk_open && at.x > 200.0f && at.y > 55.0f;
    default: return false;
    }
}

bool travel_answer_line(const chat::Line& line) {
    if (line.channel != online::wire::ChatChannel::system || line.toast || line.text.empty()) return false;
    // What the relay (World/Follow.cs, World/Party.cs) and the session say of
    // others on their own. Every other line counts, so a sentence of a later
    // server still reaches the player.
    static constexpr std::array<std::string_view, 9> news{{
        " is on the way to you.",
        " Close the START menu to let them in.",
        " joined the party.",
        " left the party.",
        " was removed from the party.",
        " leads the party now.",
        " declined the invite.",
        " Answer it in F1 > Online.",
        " Join any time on the Party page or with /follow.",
    }};
    const std::string_view text = line.text;
    return !text.starts_with("Your invite to ") && std::none_of(news.begin(), news.end(), [&](std::string_view end) { return text.ends_with(end); });
}

void follow_travel_question(travel::PlayersLink& link, std::optional<TravelQuestion>& question, const chat::Log& log,
                            std::optional<std::uint32_t> following, double now) {
    if (!question) return;
    if (following == question->member) {
        // Taken: the state the window closes on (travel_players_accepted).
        link.waiting = false;
        link.answer.clear();
        question.reset();
        return;
    }
    const auto& lines = log.lines();
    for (auto it = lines.rbegin(); it != lines.rend() && it->seq > question->seq; ++it)
        if (travel_answer_line(*it)) {
            link.waiting = false;
            link.answer = it->text;
            break;
        }
    if (now - question->asked_at < kTravelAnswerSeconds) return;
    if (link.waiting) {
        link.waiting = false;
        link.answer = "The server did not answer. Try again.";
    }
    question.reset();
}

std::string take_missed_line(travel::PlayersLink& link) {
    if (link.missed.empty()) return {};
    return std::exchange(link.missed, {}) + " is not reachable now.";
}

std::string TravelPlayers::update(engine::Engine& engine, online::Session* session, const std::vector<online::RemoteSample>& figures, double now) {
    const auto part = travel::part_of(engine.stage_name());
    // (Never outside the member's own lobby: only there the simulation is
    // private and is not replayed.)
    if (!session || !part || session->in_instance() || session->closed() || !travel::offered()) {
        link_ = {};
        question_.reset();
        engine.set_travel_players(nullptr);
        return {};
    }
    const auto* windows = engine.get<engine::SubWindowManager>();
    const bool open = windows && windows->shared_window_open();
    if (!open) {
        // (Closed while the relay still thinks: its answer comes in the chat
        // and as a notice, as for a typed /goto.)
        question_.reset();
        link_.asked.reset();
        link_.waiting = false;
        link_.answer.clear();
    }

    const auto flag = engine.flags().find(kJunkOpen);
    const bool junk_open = flag != engine.flags().end() && flag->second != 0;
    std::vector<TravelFigure> here;
    for (const auto& s : figures) {
        if (travel::part_of(s.stage) != part) continue;
        const auto relation = session->member_flags(s.member);
        if (!(relation & (kFriend | kParty))) continue;
        TravelFigure f;
        f.member = s.member;
        f.name = s.name;
        f.relation = relation;
        f.at = {{s.x, s.y, s.z}, s.yaw * 180.0f / std::numbers::pi_v<float>};
        const auto it = session->remote().find(s.member);
        f.age = it != session->remote().end() ? now - it->second.received_at : kFigureFresh + 1.0;
        f.busy = s.busy;
        f.closed = closed_spot(*part, f.at.position, junk_open);
        here.push_back(std::move(f));
    }
    using Row = online::wire::PartyRow;
    std::vector<TravelMate> party;
    if (session->in_party())
        for (const auto& r : session->party().rows)
            if (!(r.flags & Row::you))
                party.push_back({r.member, r.name, r.stage, r.wid == 0 && (r.flags & Row::connected) != 0 && session->connected()});
    auto rows = travel_rows(here, party, engine.stage_name(), session->member_id());
    trim_travel_rows(rows);
    link_.rows = open ? keep_travel_rows(link_.rows, std::move(rows)) : std::move(rows);

    if (link_.asked) {
        const auto member = *std::exchange(link_.asked, std::nullopt);
        const auto mate = std::find_if(party.begin(), party.end(), [&](const TravelMate& m) { return m.member == member; });
        if (mate == party.end() || !chat::user_name(mate->name)) {
            link_.waiting = false;
            link_.answer = "That player is not in your party.";
            question_.reset();
        } else {
            // (The line's number first: without a link the session answers at
            // once.)
            question_ = TravelQuestion{member, session->chat_log().last_seq(), now};
            link_.waiting = true;
            link_.answer.clear();
            session->chat_submit("/goto " + mate->name, now);
        }
    }
    const auto* request = session->follow_request();
    follow_travel_question(link_, question_, session->chat_log(), request ? std::optional(request->member) : std::nullopt, now);
    engine.set_travel_players(&link_);
    return take_missed_line(link_);
}

} // namespace dw4::game
