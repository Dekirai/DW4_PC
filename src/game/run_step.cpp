#include "run_step.hpp"

#include "online/session.hpp"
#include "overhead_labels.hpp"
#include "presence_data.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>

namespace dw4::game {
namespace {

// The first floors' start.lua clears the flags 100..299 (doors, chests, the
// boss) when COUNTER 2 names another place, and sets two of them again in the
// first side quest (108 and 109, by the number of players) and one in the
// last (143). Zone X clears nothing and has none: every way in begins there.
bool fresh_flags(const engine::Engine& engine, const AreaInfo& area) {
    if (std::string_view(area.kind) == "boss") return true;
    const std::string_view dungeon = area.dungeon;
    for (std::int32_t flag = 100; flag < 300; ++flag) {
        if (dungeon == "dngq1" && (flag == 108 || flag == 109)) continue;
        if (dungeon == "dngq8" && flag == 143) continue;
        if (engine.flag_on(flag)) return false;
    }
    return true;
}

// Online: the members in this engine's slots by the names of their tags, and
// those of the instance on another floor of the same dungeon, in the places
// nobody holds here.
void online_members(RunStep& out, const online::Session& session, const AreaInfo& area) {
    const auto stages_dungeon = [](std::string_view stage) {
        const auto* there = find_area(stage);
        return there && there->dungeon ? std::string_view(there->dungeon) : std::string_view();
    };
    for (int slot = 0; slot < 4; ++slot) {
        auto& member = out.members[std::size_t(slot)];
        if (!member.present) continue;
        member.own = slot == session.own_slot();
        member.id = 0;
        const auto id = member.own ? std::optional(session.member_id()) : session.slot_member(slot);
        if (!id) continue;
        member.id = *id;
        if (auto name = member.own ? session.own_name() : session.heard_name(*id); !name.empty()) member.name = std::move(name);
    }
    if (!session.in_instance() || !session.instance() || session.instance()->wid != session.wid()) return;
    for (const auto& row : session.instance()->members) {
        // (Those of the own stage group stand in the engine's slots, or are about to.)
        if (row.member == session.member_id() || (row.flags & online::wire::InstanceMember::same_group) || stages_dungeon(row.stage) != area.dungeon)
            continue;
        // (A slot without a name may be this very member's, whose arrival here the instance's list does not know yet.)
        const auto taken = [&](const RunMember& member) { return member.present && (member.id == row.member || member.id == 0); };
        const auto free = [](const RunMember& member) { return !member.present; };
        if (std::any_of(out.members.begin(), out.members.end(), taken)) continue;
        auto place = std::find_if(out.members.begin(), out.members.end(), free);
        if (row.slot < 4 && !out.members[row.slot].present) place = out.members.begin() + row.slot;
        if (place == out.members.end()) return;
        place->present = true;
        place->id = row.member;
        place->name = session.member_name(row.member);
    }
}

} // namespace

RunStep run_step(const engine::Engine& engine, const AchievementStep& step, const online::Session* session, bool state_loaded) {
    RunStep out;
    out.rules = (engine.play_rules() & engine::play_rule::kFightRules) ? kRunRules : kOriginalRunRules;
    out.stage = step.stage;
    out.visit = step.stage_serial;
    out.tick = engine.frame();
    out.live = step.live;
    out.difficulty = step.difficulty;
    out.state_loaded = state_loaded;
    if (session) {
        // (Once the server has answered at the way out, the session names the next stage's owner while this one still stands.)
        const auto [member, box] = session->visit_owner();
        if (session->mode() != online::Mode::transition) out.story = std::uint64_t(member) << 8 | box;
        if (const auto joined = session->joined_tick()) out.late = true, out.late_tick = *joined;
    }
    // (The rest only where a run can be: the town and the field need none of it.)
    const auto* area = find_area(step.stage);
    if (!step.live || !area || !area->dungeon) return out;
    out.clean = fresh_flags(engine, *area);
    if (std::string_view(area->dungeon) == "dngq1") out.quest_seconds = engine.counter(0);
    for (const auto& ring : engine.online().staff.done)
        for (const auto& done : ring)
            if (done.result == std::uint8_t(engine::StaffResult::applied)) out.staff_ops.push_back(done.id);
    const auto* sys = engine.get<engine::GameSystem>();
    for (int slot = 0; slot < 4; ++slot) {
        const auto& player = step.players[std::size_t(slot)];
        if (!player.joined || (session && !(session->present() >> slot & 1))) continue;
        auto& member = out.members[std::size_t(slot)];
        member.present = member.here = true;
        member.own = player.local;
        member.id = std::uint64_t(slot) + 1;
        member.name = online_member_name(slot, sys ? ascii_player_name(sys->players[std::size_t(slot)].name) : std::string(), nullptr);
    }
    if (session) online_members(out, *session, *area);
    return out;
}

} // namespace dw4::game
