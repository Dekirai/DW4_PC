#pragma once

#include "session.hpp"

namespace dw4::game::online::look {

// The chat log keeps its original colours. An open card follows the member
// instead, including a change of party, an expired look and the local switch.
// After a reconnect the old id might belong to somebody else.
inline std::uint32_t card_style(const Session& session, std::uint32_t member, std::string_view name, bool others) {
    if (member == session.member_id() || name.empty() || session.heard_name(member) != name) return 0;
    return member_style(session.style(member), false, others, session.member_flags(member));
}

// OPTIONS describes an instance. A friend inside does not make its host a
// friend, and the instance's rules need not be the host character's rules.
inline std::uint32_t host_style(const Session& session, const wire::OptionRow& row, bool others) {
    const bool present = row.state != wire::RowState::host_away && row.travel != wire::TravelState::reconnecting;
    return member_style(session.style(row.host), row.host == session.member_id(), others, session.member_flags(row.host), present);
}

} // namespace dw4::game::online::look
