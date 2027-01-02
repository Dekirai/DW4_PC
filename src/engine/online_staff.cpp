// Release 0.2.6, the GM tools inside the engine (026_GM_design.md 3.1, 5, 10;
// 026_PLAN.md 1.2, 1.6). A STAFF tick event's op waits in
// OnlineRules::staff.pending until its slot is staff-safe; every online step
// applies the ops that may run before its simulation, so every member's
// engine applies the same op at the same step with the same result. The
// results go into the slot's ring (the upload names the applied ids) and to
// the client (take_staff_results, STAFF_DONE). Nothing here runs offline.
//
// Built: the queue, the staff-safe rule, op 18 (/spawn, its effect in
// online_spawn.cpp), ops 1-17 (give device validated as
// GameSystem::cheat_device, disk, key item; bits / bank / X-Data, level,
// heal, card, form, drop, teleport; one-hit and God as a bit per slot, only
// for a player alone (staff_alone_rule); skill, boost, device remove, HP /
// MP, disk set). The queue rests from the barrier tick to the load step
// (GM3d). The 0.2.6 security round (relay-1, 026_SECURITY_carry.md): the
// carry holds no staff part; when a JOIN or a co-arrival replaces a member's
// engine, the client hands the slot's waiting ops back as moved
// (staff_hand_back) and the relay stamps them again in the new group; a JOIN
// clears whatever staff state its slot still has (staff_join_purge). GM4's review: an id that waits or ran
// already is dropped (online_staff); a data op waits in a UI stage
// (staff_op_waits).
//
// The level sync (release 0.3.0): every number of an op and of its result is
// in the player's own scale, whatever cap the slot plays with. Level, skills
// and boosts are the real fields anyway; HP and MP go through the own maxima
// (GameSystem::real_player: heal, HP / MP). Only the HUD shows the lowered
// values. A level op that changes who is lowered takes effect in the same
// step: Engine::apply_level_sync runs after apply_staff_ops.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/gear.hpp"
#include "dw4/engine/level_sync.hpp"
#include "dw4/engine/managers.hpp"
#include "online_detail.hpp"
#include "playable_forms.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <string>
#include <string_view>

namespace dw4::engine {
namespace {
constexpr std::uint8_t bit(int slot) { return std::uint8_t(1u << slot); }

// A UI stage (stagIS*; the engine keeps stage names in lower case): a solo
// menu stage without the played record.
bool ui_stage(std::string_view stage) { return stage.starts_with("stagis"); }

StaffDone done_of(const StaffOp& op, StaffResult result, StaffWhere where = StaffWhere::none, std::int32_t value = 0) {
    return {op.id, op.op, std::uint8_t(result), std::uint8_t(where), value};
}

// Each member has a private hub simulation. At the relay's fresh presence
// sample, require a real floor for the actor, clear of walls and floor
// triggers. A position from another machine is never a trusted matrix.
StaffDone hub_teleport(Engine& engine, const StaffOp& op) {
    const detail::MxcsrGuard mxcsr;
    const auto& stage = engine.stage_name();
    if ((stage != "stagml02" && stage != "stagml11" && stage != "stagml12" && stage != "stagml13") ||
        engine.online().present != bit(op.slot)) return done_of(op, StaffResult::invalid);
    const Vec3f at{std::bit_cast<float>(op.b), std::bit_cast<float>(op.c), std::bit_cast<float>(op.d)};
    for (const float v : {at.x, at.y, at.z})
        if (!std::isfinite(v) || std::abs(v) > 100000.0f) return done_of(op, StaffResult::invalid);
    if (!engine.staff_safe(op.slot, true) || !engine.join_spawn_ready(op.slot) || !engine.online().staff.pending.empty())
        return done_of(op, StaffResult::moved);
    if (!engine.standing_floor(op.slot, at, 0.5f)) return done_of(op, StaffResult::no_space);
    const auto* actor = engine.get<ModelCtrlManager>()->player(op.slot);
    Packet packet;
    auto& m = packet.matrices.emplace_back(actor->node->matrix);
    m(3, 0) = at.x;
    m(3, 1) = at.y;
    m(3, 2) = at.z;
    engine.messenger().send(engine, "PLAYER", actor->info_name, op.slot, "SETMATRIX", packet);
    return done_of(op, StaffResult::applied);
}

const char* result_name(std::uint8_t result) {
    static const char* names[] = {"?", "applied", "full", "invalid", "expired", "moved", "no_space", "not_alone", "gone", "not_here"};
    return result < std::size(names) ? names[result] : "?";
}

// The status a lowered level leaves: the player model's HP and the HUD's
// level, HP and MP (as apply_level_ups sends them for a raise, without its
// panel): what the slot plays with, so a lowered player's lowered level.
void status_hud(Engine& engine, GameSystem& sys, int slot) {
    auto& player = sys.players[std::size_t(slot)];
    if (auto* models = engine.get<ModelCtrlManager>())
        if (auto* model = models->find(player.digimon, slot)) {
            model->max_hp = player.max_hp;
            model->hp = player.hp;
        }
    Packet level, hp_percent, hp, mp_percent, mp;
    level.ints.push_back(player.stats.fight_level());
    hp_percent.floats.push_back(100.0f * float(player.hp) / float(std::max(player.max_hp, 1)));
    hp.ints.push_back(player.hp);
    mp_percent.floats.push_back(100.0f * float(player.mp) / float(std::max(player.max_mp, 1)));
    mp.ints.push_back(player.mp);
    auto& messenger = engine.messenger();
    messenger.send(engine, "NUMBERCTRL", "lvnm", slot, "SETVALUE", level);
    messenger.send(engine, "METERCTRL", "hpmt", slot, "SETPERCENT", hp_percent);
    messenger.send(engine, "NUMBERCTRL", "hpnm", slot, "SETVALUE", hp);
    messenger.send(engine, "METERCTRL", "mpmt", slot, "SETPERCENT", mp_percent);
    messenger.send(engine, "NUMBERCTRL", "mpnm", slot, "SETVALUE", mp);
}

// Level, skill and boost operations cannot grant a form. A target of -1
// means the current form, with the same checks as a named form.
int reached_form(const Engine& engine, int slot, const GameSystem::PlayerSlot& player, int form) {
    if (form < -1) return -1;
    if (form < 0) form = player.stats.species;
    return form >= 0 && playable_forms::reached(engine, slot, player, form) ? form : -1;
}

bool equipped(const GameSystem::PlayerSlot& player, int index) {
    for (const auto* list : {&player.power_socket, &player.power_pocket, &player.main_slot, &player.main_pocket, &player.sub_slot})
        if (std::find(list->begin(), list->end(), index) != list->end()) return true;
    return false;
}

// A device's packed word without the equipped bit (bit 10: composed from the
// equipment lists, not part of what the device is).
constexpr std::uint32_t kEquippedBit = 0x400u;
std::uint32_t device_word(const ItemDevice& device) { return device.pack() & ~kEquippedBit; }
} // namespace

bool Engine::one_hit_for(int slot) const {
    return cheats_.one_hit || (slot >= 0 && slot <= 3 && (online_.staff.one_hit & bit(slot)));
}

bool Engine::god_for(int slot) const { return cheats_.god || (slot >= 0 && slot <= 3 && (online_.staff.god & bit(slot))); }

void Engine::staff_alone_rule() {
    auto& staff = online_.staff;
    if ((staff.one_hit || staff.god || staff.auto_revive) && std::popcount(unsigned(online_.present | online_.leaving)) > 1) {
        staff.one_hit = staff.god = staff.auto_revive = 0;
        log("solo staff effects off: a second member is here");
    }
}

void Engine::online_staff(const StaffOp& op) {
    DW4_ENGINE_ENTRY(write);
    if (!online_.enabled || op.slot > 3) return;
    // (One op runs once (026_PLAN GM4): an id that waits here already, or
    // has a result in a ring, came twice from a faulty relay and is dropped
    // without an answer; the first one answers. A moved op is in no ring:
    // the relay sends it again after that answer.)
    const auto same = [&](const auto& other) { return other.id == op.id; };
    bool known = std::any_of(online_.staff.pending.begin(), online_.staff.pending.end(), same);
    for (const auto& ring : online_.staff.done) known = known || std::any_of(ring.begin(), ring.end(), same);
    if (known) {
        log("staff op " + std::to_string(op.id) + " for slot " + std::to_string(op.slot) + " dropped: that id waits or ran already");
        return;
    }
    if (!(online_.present & bit(op.slot))) {
        // (A slot that left, or whose JOIN waits: the relay sends it again.)
        finish_staff(op.slot, done_of(op, StaffResult::moved));
        return;
    }
    if (op.op == std::uint8_t(StaffOpKind::teleport) && op.a < 0) {
        // Never queue a private coordinate across a stage change. A busy
        // member hands it back so the relay must resolve a fresh sample.
        finish_staff(op.slot, op.a == -1 ? hub_teleport(*this, op) : done_of(op, StaffResult::invalid));
        return;
    }
    online_.staff.pending.push_back(op);
}

bool Engine::staff_safe(int slot, bool presence) const {
    if (!online_.enabled || slot < 0 || slot > 3) return false;
    if (!(online_.present & bit(slot)) || (online_.leaving & bit(slot))) return false;
    if (!membership_safe()) return false;
    // (An item never appears under an open Device Folder or shop.)
    if (own_window_open(slot) || own_scene_running(slot)) return false;
    if (presence) {
        const auto* sys = get<GameSystem>();
        const auto* models = get<ModelCtrlManager>();
        const auto* ram = models ? models->player(slot) : nullptr;
        if (!sys || !ram || !ram->generated || !ram->node || sys->players[std::size_t(slot)].hp <= 0) return false;
    }
    return true;
}

std::vector<std::pair<int, StaffDone>> Engine::take_staff_results() {
    if (staff_results_.empty()) return {};
    DW4_ENGINE_ENTRY(write);
    return cross_out(staff_results_);
}

void Engine::finish_staff(int slot, const StaffDone& done) {
    const int s = std::clamp(slot, 0, 3);
    if (done.result != std::uint8_t(StaffResult::moved)) {
        auto& ring = online_.staff.done[std::size_t(s)];
        ring.push_back(done);
        if (ring.size() > kStaffRing) ring.erase(ring.begin(), ring.end() - std::ptrdiff_t(kStaffRing));
    }
    staff_results_.emplace_back(s, done);
    log("staff op " + std::to_string(done.id) + " (op " + std::to_string(done.op) + ") for slot " + std::to_string(s) + ": " +
        result_name(done.result) + (done.where == std::uint8_t(StaffWhere::bank) ? " (bank)" : "") +
        (replay_ ? " (replay)" : ""));
}

void Engine::drop_staff(int slot) {
    // (One-hit / God end with the player: nobody else inherits the slot's.)
    online_.staff.one_hit &= std::uint8_t(~bit(slot));
    online_.staff.god &= std::uint8_t(~bit(slot));
    online_.staff.auto_revive &= std::uint8_t(~bit(slot));
    (void)end_slot_ops_moved(slot);
    end_exact_teleports(slot);
}

void Engine::end_exact_teleports(int target) {
    // Slot numbers belong to a visit. Never follow a departed target's
    // replacement while waiting for the actor to land or close a menu.
    auto& pending = online_.staff.pending;
    for (auto it = pending.begin(); it != pending.end();) {
        if (it->op == std::uint8_t(StaffOpKind::teleport) && it->b == 1 && (target < 0 || it->a == target)) {
            finish_staff(it->slot, done_of(*it, StaffResult::gone));
            it = pending.erase(it);
        } else ++it;
    }
}

int Engine::end_slot_ops_moved(int slot) {
    int count = 0;
    auto& pending = online_.staff.pending;
    for (auto it = pending.begin(); it != pending.end();) {
        if (it->slot != slot) {
            ++it;
            continue;
        }
        const StaffOp op = *it;
        it = pending.erase(it);
        finish_staff(slot, done_of(op, StaffResult::moved));
        ++count;
    }
    return count;
}

int Engine::staff_hand_back(int slot) {
    DW4_ENGINE_ENTRY(write);
    // (026_SECURITY_carry.md 3.4: the relay takes the moved, the member is no
    // longer in that group visit, and stamps the op again by the member's new
    // path once its JOIN is sealed; every engine of the new group applies it
    // at the same tick. Ring and bits stay: the carry never held the bits.)
    if (slot < 0 || slot > 3) return 0;
    const int count = end_slot_ops_moved(slot);
    if (count > 0)
        log("staff hand back: " + std::to_string(count) + " op(s) of slot " + std::to_string(slot) + " answered moved (its engine is replaced)");
    return count;
}

void Engine::staff_join_purge(int slot) {
    // (026_SECURITY_carry.md 3.2: a joining slot was absent, so whatever staff
    // state it still holds is no op of this member: a former member's ring, or
    // ops and bits a modified host planted in its state. Erased without a
    // result on every engine at the JOIN's step; the log only when ops or
    // bits went, a former member's ring goes silently.)
    if (slot < 0 || slot > 3) return;
    auto& staff = online_.staff;
    const auto before = staff.pending.size();
    std::erase_if(staff.pending, [&](const StaffOp& op) { return op.slot == slot; });
    const auto dropped = before - staff.pending.size();
    end_exact_teleports(slot);
    const bool bits = ((staff.one_hit | staff.god | staff.auto_revive) & bit(slot)) != 0;
    staff.one_hit &= std::uint8_t(~bit(slot));
    staff.god &= std::uint8_t(~bit(slot));
    staff.auto_revive &= std::uint8_t(~bit(slot));
    staff.done[std::size_t(slot)].clear();
    if (dropped > 0 || bits)
        log("staff: slot " + std::to_string(slot) + " joins: " + std::to_string(dropped) +
            " waiting op(s) and its one-hit / God bits dropped (not this member's)");
}

void Engine::apply_staff_ops() {
    auto& pending = online_.staff.pending;
    // (GM3d: the queue rests while a stage change is pending, i.e. from the
    // barrier tick to the load step: nothing applies or expires there, so a
    // member's carry, taken at the park, holds exactly what its next engine
    // applies; after the load step the ops go on with their players.)
    if (pending.empty() || !pending_stage_.empty()) return;
    std::uint8_t blocked = 0; // slots with an op that waits: their later ops wait behind it
    for (std::size_t i = 0; i < pending.size();) {
        const StaffOp op = pending[i];
        // (One-hit / God "off" only clears the slot's bit: it never expires
        // and needs no staff-safe moment, so it ends the flag even while the
        // slot's window stays open; it keeps its place in the slot's queue,
        // so an earlier "on" still waiting can never come after it.)
        const bool off = staff_switch_off(op);
        const bool presence = staff_presence_op(op.op) && !off;
        if (presence && op.waited >= kStaffExpiryTicks) {
            pending.erase(pending.begin() + std::ptrdiff_t(i));
            finish_staff(op.slot, done_of(op, StaffResult::expired));
            continue;
        }
        // (One-hit / God are flags: they need no player model. Nor do
        // /spawn's list and clear: a fallen admin can still clear.)
        const bool model = presence && op.op != std::uint8_t(StaffOpKind::one_hit) && op.op != std::uint8_t(StaffOpKind::god) &&
                           op.op != std::uint8_t(StaffOpKind::auto_revive) &&
                           !(op.op == std::uint8_t(StaffOpKind::spawn) &&
                             (op.c == std::int32_t(StaffSpawnMode::clear) || op.c == std::int32_t(StaffSpawnMode::list)));
        if (!(blocked & bit(op.slot)) && (off || staff_safe(op.slot, model)) && !staff_op_waits(op)) {
            pending.erase(pending.begin() + std::ptrdiff_t(i));
            finish_staff(op.slot, run_staff_op(op));
            continue;
        }
        blocked |= bit(op.slot);
        ++pending[i].waited;
        ++i;
    }
}

bool Engine::staff_op_waits(const StaffOp& op) const {
    // (GM4: a data op waits while this is a UI stage (stagIS*: the title, the
    // character select, the save room, the staff roll), where a barrier's
    // carry can bring it: the record there is not the one a Game Start
    // loads, so one applied there would be answered applied and then lost
    // with the load. It applies in the next game stage. A UI stage is a solo
    // instance: no other engine decides this step.)
    if (!staff_presence_op(op.op) && ui_stage(stage_name_)) return true;
    const auto* sys = get<GameSystem>();
    if (!sys) return false;
    const auto& player = sys->players[std::size_t(op.slot)];
    // (A status computed again at 0 HP would revive the player.)
    const bool unready = !player.stats.ready || player.stats.species < 0 || player.hp <= 0;
    switch (StaffOpKind(op.op)) {
    case StaffOpKind::best_equip: {
        // Never change a weapon under a running attack, a Tech/Disk menu
        // or a pending UI transition. Later operations wait in slot order.
        const auto* models = get<ModelCtrlManager>();
        const auto* actor = models ? models->player(op.slot) : nullptr;
        return unready || ui_stage(stage_name_) || !actor || actor->panel_open ||
               (actor->seq_name != "SQ_WAIT" && actor->seq_name != "SQ_WALK");
    }
    case StaffOpKind::set_level:
        // (Another form's values change without its status.)
        if (op.b >= 0 && op.b != player.stats.species) return false;
        return unready;
    case StaffOpKind::skill:
    case StaffOpKind::boost:
        if (op.a >= 0 && op.a != player.stats.species) return false;
        return unready;
    case StaffOpKind::hp_mp:
        return unready;
    case StaffOpKind::teleport: {
        if (!join_spawn_ready(op.slot)) return true;
        const int target = op.a;
        return target >= 0 && target <= 3 && target != op.slot && (online_.present & bit(target)) && !(online_.leaving & bit(target)) &&
               !join_spawn_ready(target);
    }
    case StaffOpKind::spawn:
        return op.c == std::int32_t(StaffSpawnMode::spawn) && !join_spawn_ready(op.slot);
    default:
        return false;
    }
}

StaffDone Engine::run_staff_op(const StaffOp& op) {
    auto* sys = get<GameSystem>();
    if (!sys) return done_of(op, StaffResult::invalid);
    auto& player = sys->players[std::size_t(op.slot)];
    switch (StaffOpKind(op.op)) {
    case StaffOpKind::best_equip: {
        if (op.a < -1 || op.a > 5 || op.b || op.c || op.d || timed_run().active()) return done_of(op, StaffResult::invalid);
        const auto result = gear::best_equip(*this, op.slot, op.a);
        if (result != StaffResult::applied) return done_of(op, result);
        status_hud(*this, *sys, op.slot);
        return done_of(op, result, StaffWhere::none, GameSystem::skill_limit(player.stats.level));
    }
    case StaffOpKind::give_device: {
        ItemDevice device;
        device.type = op.a;
        device.record = op.b;
        device.value = op.c;
        device.rank = op.d;
        switch (sys->cheat_device(*this, op.slot, device, true)) {
        case 1: return done_of(op, StaffResult::applied, StaffWhere::folder, std::int32_t(device.pack()));
        case 2: return done_of(op, StaffResult::applied, StaffWhere::bank, std::int32_t(device.pack()));
        case 0: return done_of(op, StaffResult::full);
        default: return done_of(op, StaffResult::invalid);
        }
    }
    case StaffOpKind::give_disk: {
        // conItem 0-9 the disks, 10 B. Pack, 11 Key Chain (DISKFOLDER's
        // twelve slots); the folder holds at most nine of each.
        if (op.a < 0 || op.a > 11 || op.b < 1 || op.b > 9) return done_of(op, StaffResult::invalid);
        auto& count = player.disk_count(op.a);
        if (count >= 9) return done_of(op, StaffResult::full);
        count = std::min(count + op.b, 9);
        return done_of(op, StaffResult::applied, StaffWhere::none, count);
    }
    case StaffOpKind::give_key_item: {
        // The target's own story, the FLAGFOLDER its record carries
        // (make_record): slot 0's is the common FLAGFOLDER, as the pickup
        // sets it (pick_item); online that is the instance's story, which
        // every member sends with STORY into the owner's room story. A slot
        // 1-3 (a guest) keeps its own story in its BASE_FLAGFOLDER, so a
        // guest's key item never reaches the host's story.
        const auto* db = get<DatabaseManager>();
        if (op.a < 0 || op.a >= 1000 || !db || op.a >= db->rows("impItem")) return done_of(op, StaffResult::invalid);
        auto& entry = op.slot == 0 ? sys->flag_folder[op.a] : player.base_flag_folder[op.a];
        const bool had = entry != 0;
        entry = 1;
        return done_of(op, StaffResult::applied, StaffWhere::none, had ? 0 : 1);
    }
    case StaffOpKind::set_bits: {
        if (op.b < 0 || op.b > 2 || op.c < 0 || op.c > 1) return done_of(op, StaffResult::invalid);
        int& field = op.b == 0 ? player.bits : op.b == 1 ? player.bank_bits : player.xdata;
        const std::int64_t max = op.b == 2 ? GameSystem::kXDataMax : GameSystem::kBitsMax;
        const std::int64_t next = op.c == 1 ? std::int64_t(field) + op.a : std::int64_t(op.a);
        field = int(std::clamp<std::int64_t>(next, 0, max));
        return done_of(op, StaffResult::applied, StaffWhere::none, field);
    }
    case StaffOpKind::set_level: {
        // The level's start EXP (NEXTEXP of the level below). Lower: the
        // level at once, its skills down to the level's limit, the status
        // computed again (HP / MP within the new maximum). Higher or the
        // same: only the EXP, so the game's own level-up comes at the next
        // K.O. (the owner's rule); `now` (c 1) levels up at once with the
        // game's level-up panel. Another reached form keeps the values in
        // its BASE_* rows (its level-up comes at a K.O. after the change).
        auto& stats = player.stats;
        const int form = reached_form(*this, op.slot, player, op.b);
        if (op.a < 1 || op.a > 999 || op.c < 0 || op.c > 1 || form < 0)
            return done_of(op, StaffResult::invalid);
        const int level = op.a, start = GameSystem::level_start_exp(level), limit = GameSystem::skill_limit(level);
        if (form == stats.species) {
            if (level < stats.level) {
                stats.level = level;
                stats.exp = start;
                for (int& skill : stats.skill) skill = std::min(skill, limit);
                sys->recalc_player(*this, op.slot);
                sys->store_species(op.slot);
                status_hud(*this, *sys, op.slot);
            } else {
                stats.exp = start;
                sys->store_species(op.slot);
                if (op.c == 1) sys->apply_level_ups(*this, op.slot);
            }
            return done_of(op, StaffResult::applied, StaffWhere::none, stats.level);
        }
        const auto f = std::size_t(form);
        if (level < player.base_level[f] || op.c == 1) {
            player.base_level[f] = level;
            for (int& skill : player.base_skill[f]) skill = std::min(skill, limit);
        }
        player.base_exp[f] = start;
        return done_of(op, StaffResult::applied, StaffWhere::none, player.base_level[f]);
    }
    case StaffOpKind::heal:
        sys->cheat_refill(*this, op.slot);
        return done_of(op, StaffResult::applied, StaffWhere::none, sys->real_player(op.slot).hp);
    case StaffOpKind::card: {
        // One of the 50 cards (cheat_all_cards' row; any stage: the card
        // table itself is the hub's); value 1 when new.
        const int added = op.a < 0 ? -1 : sys->cheat_all_cards(op.slot, op.a);
        if (added < 0) return done_of(op, StaffResult::invalid);
        return done_of(op, StaffResult::applied, StaffWhere::none, added);
    }
    case StaffOpKind::form: {
        const int added = sys->cheat_form(op.slot, op.a);
        if (added < 0) return done_of(op, StaffResult::invalid);
        return done_of(op, StaffResult::applied, StaffWhere::none, added);
    }
    case StaffOpKind::drop: {
        // As an enemy's drop (GeneraterManager::drop: FIND_SPACE + GENERATE
        // with the record and the table id), not randomized, on the ground
        // in front of the slot's player (place_next_to, front first). The
        // stage holds a few items of each model: no free one is no_space.
        const auto* db = get<DatabaseManager>();
        if (op.a < 0 || op.a > 6 || op.b < 0 || op.c < 1 || op.c > 5 || !db) return done_of(op, StaffResult::invalid);
        static constexpr int placeholder[7] = {-1, -1, -1, 276, 31, 44, 185};
        const std::string table = GameSystem::item_tables[op.a];
        if (op.b >= std::min(db->rows(table), 1000) || op.b == placeholder[op.a]) return done_of(op, StaffResult::invalid);
        static const char* models[7] = {nullptr, nullptr, "g_000key", "g_000weapon", "g_000armor", "g_000armor", "g_000access"};
        const std::string model = models[op.a] ? std::string(models[op.a]) : db->text(table, op.b, "MODEL");
        if (model.empty()) return done_of(op, StaffResult::invalid);
        const auto spot = place_next_to(-1, op.slot, true);
        if (!spot) return done_of(op, StaffResult::no_space);
        const Vec3f at{(*spot)(3, 0), (*spot)(3, 1), (*spot)(3, 2)};
        int placed = 0;
        for (; placed < op.c; ++placed) {
            Packet find;
            messenger().send(*this, "MODELCTRL", model, -1, "FIND_SPACE", find);
            if (find.ints.empty()) break;
            Packet generate;
            generate.vectors.push_back(at);
            generate.ints = {op.b, op.a};
            messenger().send(*this, "MODELCTRL", model, find.ints[0], "GENERATE", generate);
        }
        if (placed == 0) return done_of(op, StaffResult::no_space);
        return done_of(op, StaffResult::applied, StaffWhere::none, placed);
    }
    case StaffOpKind::teleport: {
        // The slot's player next to the target's, as a travelling joiner
        // appears (place_next_to); a SETMATRIX as the TEST mat hook does.
        const int target = op.a;
        if (target < 0 || target > 3 || target == op.slot || (op.b != 0 && op.b != 1) || op.c || op.d)
            return done_of(op, StaffResult::invalid);
        if (!(online_.present & bit(target)) || (online_.leaving & bit(target))) return done_of(op, StaffResult::gone);
        std::optional<Mat4> spot;
        if (op.b == 1) {
            // Both players are grounded and ready (staff_op_waits). Take
            // the target's position at this sealed step, never a packet's
            // coordinates or the JOIN anchor's earlier place.
            const auto* models = get<ModelCtrlManager>();
            const auto& at = models->player(target)->node->matrix;
            spot = models->player(op.slot)->node->matrix;
            for (int c = 0; c < 3; ++c) {
                if (!std::isfinite(at(3, c))) return done_of(op, StaffResult::no_space);
                (*spot)(3, c) = at(3, c);
            }
        } else spot = place_next_to(op.slot, target);
        if (!spot) return done_of(op, StaffResult::gone);
        Packet packet;
        packet.matrices.push_back(*spot);
        messenger().send(*this, "PLAYER", std::string_view(player.digimon), op.slot, "SETMATRIX", packet);
        return done_of(op, StaffResult::applied, StaffWhere::none, target);
    }
    case StaffOpKind::auto_revive:
        if (op.b || op.c || op.d || (op.a && timed_run().competitive())) return done_of(op, StaffResult::invalid);
        [[fallthrough]];
    case StaffOpKind::one_hit:
    case StaffOpKind::god: {
        // A bit per slot (026_GM_design.md 4): on only while the slot's
        // player is alone in the instance; staff_alone_rule clears both
        // masks in the step a second member is here.
        if (op.a < 0 || op.a > 1) return done_of(op, StaffResult::invalid);
        auto& mask = StaffOpKind(op.op) == StaffOpKind::auto_revive ? online_.staff.auto_revive :
                     StaffOpKind(op.op) == StaffOpKind::one_hit ? online_.staff.one_hit : online_.staff.god;
        if (op.a == 1 && std::popcount(unsigned(online_.present | online_.leaving)) > 1) return done_of(op, StaffResult::not_alone);
        if (op.a == 1) mask |= bit(op.slot);
        else mask &= std::uint8_t(~bit(op.slot));
        return done_of(op, StaffResult::applied, StaffWhere::none, op.a);
    }
    case StaffOpKind::skill: {
        // a form (-1 the current one; reached), b the skill 0-8 (Blunt,
        // Slash, Stab, Bash, Shot, Crush, Blast, Heal, Force), c the value:
        // at most the limit of the form's level (P2ESKILLUP's). The current
        // form's status is computed again.
        const int form = reached_form(*this, op.slot, player, op.a);
        // (At least 1: 8036EB0C starts every skill at 1 and the game never
        // lowers one, so 0 is a value no save of the game holds.)
        if (form < 0 || op.b < 0 || op.b > 8 || op.c < 1) return done_of(op, StaffResult::invalid);
        const auto f = std::size_t(form), k = std::size_t(op.b);
        if (form == player.stats.species) {
            const int value = std::min(op.c, GameSystem::skill_limit(player.stats.level));
            player.stats.skill[k] = value;
            sys->store_species(op.slot);
            sys->recalc_player(*this, op.slot);
            status_hud(*this, *sys, op.slot);
            return done_of(op, StaffResult::applied, StaffWhere::none, value);
        }
        const int value = std::min(op.c, GameSystem::skill_limit(player.base_level[f]));
        player.base_skill[f][k] = value;
        return done_of(op, StaffResult::applied, StaffWhere::none, value);
    }
    case StaffOpKind::boost: {
        // a form (-1 the current one; reached), b the boost 0-10 (UPCNT: max
        // HP, max MP, Strength, Defense, Wisdom, Spirit, Speed, fire, ice,
        // thunder, dark), c the value 0-99,999 (the game caps the stats).
        const int form = reached_form(*this, op.slot, player, op.a);
        if (form < 0 || op.b < 0 || op.b > 10 || op.c < 0 || op.c > 99999) return done_of(op, StaffResult::invalid);
        const auto f = std::size_t(form), k = std::size_t(op.b);
        if (form == player.stats.species) {
            player.upcnt[k] = op.c;
            sys->store_species(op.slot);
            sys->recalc_player(*this, op.slot);
            status_hud(*this, *sys, op.slot);
        } else {
            player.base_upcnt[f][k] = op.c;
        }
        return done_of(op, StaffResult::applied, StaffWhere::none, op.c);
    }
    case StaffOpKind::remove_device: {
        // a 0 the Device Folder, 1 the bank; b the packed word (bit 10, the
        // equipped bit, ignored): the first device with that word, not an
        // equipped one; none: gone. An equipped device stays (the
        // equipment changes only at the next Play, DB design 5.6), and a
        // folder weapon only leaves under the folder's own rule
        // (device_may_leave: every form keeps a weapon): both invalid.
        if (op.a < 0 || op.a > 1) return done_of(op, StaffResult::invalid);
        const std::uint32_t word = std::uint32_t(op.b) & ~kEquippedBit;
        if (word & 0x800u) return done_of(op, StaffResult::invalid); // favorites stay, including in the bank
        if (op.a == 1) {
            auto& bank = player.bank_devices;
            const auto it = std::find_if(bank.begin(), bank.end(), [&](const ItemDevice& d) { return device_word(d) == word; });
            if (it == bank.end()) return done_of(op, StaffResult::gone);
            const auto packed = std::int32_t(it->pack());
            bank.erase(it);
            return done_of(op, StaffResult::applied, StaffWhere::bank, packed);
        }
        int index = -1;
        bool worn = false;
        for (int i = 0; i < int(player.devices.size()) && index < 0; ++i)
            if (device_word(player.devices[std::size_t(i)]) == word) {
                if (equipped(player, i)) worn = true;
                else index = i;
            }
        if (index < 0) return done_of(op, worn ? StaffResult::invalid : StaffResult::gone);
        if (!sys->device_may_leave(*this, op.slot, index)) return done_of(op, StaffResult::invalid);
        const auto packed = std::int32_t(player.devices[std::size_t(index)].pack());
        player.remove_device(index);
        return done_of(op, StaffResult::applied, StaffWhere::folder, packed);
    }
    case StaffOpKind::hp_mp: {
        // a HP (-1 unchanged), b MP (-1 unchanged): HP 1 to the maximum (a
        // staff op never defeats), MP 0 to the maximum; the model's HP and
        // the HUD with them. Value: the HP. All in the player's own scale: a
        // lowered player gets the same share of the small bar, and the value
        // is what a save holds then (within half a small HP of the asked one).
        if (op.a < -1 || op.b < -1 || (op.a < 0 && op.b < 0)) return done_of(op, StaffResult::invalid);
        const auto own = sys->real_player(op.slot);
        const int own_hp = std::max(own.max_hp, 1), own_mp = std::max(own.max_mp, 0);
        if (op.a >= 0) player.hp = rescaled_hp(std::clamp(op.a, 1, own_hp), own_hp, std::max(player.max_hp, 1), player.updata[6]);
        if (op.b >= 0) player.mp = rescaled(std::clamp(op.b, 0, own_mp), own_mp, std::max(player.max_mp, 0), 0);
        status_hud(*this, *sys, op.slot);
        return done_of(op, StaffResult::applied, StaffWhere::none, sys->real_player(op.slot).hp);
    }
    case StaffOpKind::disk_set: {
        // a record (conItem 0-11), b the count 0-9 (absolute).
        if (op.a < 0 || op.a > 11 || op.b < 0 || op.b > 9) return done_of(op, StaffResult::invalid);
        player.disk_count(op.a) = op.b;
        return done_of(op, StaffResult::applied, StaffWhere::none, op.b);
    }
    case StaffOpKind::spawn:
        return run_spawn_op(op);
    default:
        return done_of(op, StaffResult::invalid);
    }
}

StaffState Engine::barrier_staff(const std::array<int, 4>& origin, std::uint8_t present, bool home) const {
    // The staff state follows the players (apply_barrier): `origin` names for
    // each new slot the old slot its player came from (-1: a co-arrival or
    // nobody). A slot's waiting ops, ring and flags move with its player;
    // the ops of a player that does not stay here end without a result on
    // this engine (that member's own engine has them). One-hit / God live
    // on across stage changes while the player stays alone (026_GM_design.md
    // 4): a visit with more than one member (`present`) and the return home
    // (`home`, the story replaced) clear them. A co-arrival (origin -1)
    // starts with none: its own engine handed its waiting ops back as moved
    // (026_SECURITY_carry.md).
    const auto& old = online_.staff;
    StaffState next;
    std::array<int, 4> to{-1, -1, -1, -1};
    for (int t = 0; t < 4; ++t)
        if (const int s = origin[std::size_t(t)]; s >= 0 && s <= 3) {
            to[std::size_t(s)] = t;
            next.done[std::size_t(t)] = old.done[std::size_t(s)];
            if (old.one_hit & bit(s)) next.one_hit |= bit(t);
            if (old.god & bit(s)) next.god |= bit(t);
            if (old.auto_revive & bit(s)) next.auto_revive |= bit(t);
        }
    if (home || std::popcount(unsigned(present)) > 1) next.one_hit = next.god = next.auto_revive = 0;
    for (const auto& op : old.pending)
        if (to[op.slot] >= 0) {
            auto moved = op;
            moved.slot = std::uint8_t(to[op.slot]);
            next.pending.push_back(moved);
        }
    return next;
}

} // namespace dw4::engine
