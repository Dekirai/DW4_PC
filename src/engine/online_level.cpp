// The level sync's rule in the engine (GuestLevel, online.hpp): the relay's
// order, what it asks for a slot, and the step that applies it. The values are
// GameSystem::recalc_player's and level_sync.cpp's.
//
// The order (OnlineRules::guest_level) and the slot's state (Stats::level_cap,
// grade_cap: the scale its HP, MP and values are in) are two things: an order
// comes at its tick, a slot follows it at its next GENERATE (model_ctrl.cpp)
// or in the first step in which nothing holds it back. Both are simulation
// state, so every member's engine changes the same slot in the same step.
#include "dw4/engine/boss_reward.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/level_sync.hpp"
#include "dw4/engine/randomizer.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/state_scope.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>

namespace dw4::engine {
namespace {
// What a changed cap shows. The player model's HP at once: the next hit counts
// from it. The HUD's level, HP and MP one frame later, as a level-up posts its
// own (GameSystem::apply_level_ups): the level-up that took the player over
// the cap posted the own numbers a step before, and these come behind them.
void show_level_cap(Engine& engine, const GameSystem::PlayerSlot& player, int slot) {
    if (auto* models = engine.get<ModelCtrlManager>())
        if (auto* model = models->find(player.digimon, slot)) {
            model->max_hp = player.max_hp;
            model->hp = player.hp;
        }
    // (No counterpart in the original: the message objects keep their state.)
    const Messenger::PortOnly port_only(engine.messenger());
    const auto post = [&](const char* category, const char* name, const char* command, auto value) {
        Packet packet;
        if constexpr (std::is_same_v<decltype(value), float>) packet.floats.push_back(value);
        else packet.ints.push_back(value);
        engine.messenger().post(engine.time() + kFrameNs, category, std::string(name), slot, command, std::move(packet));
    };
    const auto percent = [](int value, int max) { return 100.0f * float(value) / float(std::max(max, 1)); };
    post("NUMBERCTRL", "lvnm", "SETVALUE", player.stats.fight_level());
    post("METERCTRL", "hpmt", "SETPERCENT", percent(player.hp, player.max_hp));
    post("NUMBERCTRL", "hpnm", "SETVALUE", player.hp);
    post("METERCTRL", "mpmt", "SETPERCENT", percent(player.mp, player.max_mp));
    post("NUMBERCTRL", "mpnm", "SETVALUE", player.mp);
}
} // namespace

int guest_hit_limit(const Engine& engine, const ModelCtrlManager::ModelRam& enemy, int defense_down) {
    const auto& group = engine.online();
    const auto host = group.guest_level.host;
    const auto ordinary = lowered_hit_limit(enemy.max_hp, 0);
    if (engine.timed_run().active()) return ordinary;
    if (!group.enabled || group.guest_level.none() || host >= 4 || !(group.present & (1u << host))) return ordinary;
    const auto* sys = engine.get<GameSystem>();
    const auto* db = engine.get<DatabaseManager>();
    if (!sys || !db) return ordinary;
    const auto& player = sys->players[host];
    if (!player.joined || !player.stats.ready || player.stats.lowered()) return ordinary;
    // Use known regular families only. The two Mecha story encounters
    // reuse names which can also appear in ordinary waves.
    const auto* family = randomizer::family(enemy.info_name);
    if (!family || family->boss || enemy.label == "BOSS" ||
        find_boss_reward(engine.stage_name(), enemy.info_name, sys->difficulty)) return ordinary;
    const auto defense = db->number("enemy", enemy.record, "MAMORI");
    if (!defense || *defense <= defense_down) return ordinary;
    return lowered_hit_limit(enemy.max_hp, fight::base_weapon_damage(player.stats, *defense - defense_down));
}

void Engine::set_guest_level(const GuestLevel& level) {
    DW4_ENGINE_ENTRY(write);
    online_.guest_level = online_.enabled && level.valid() ? level : GuestLevel{};
}

LevelCap Engine::wanted_level_cap(int slot) const {
    if (timed_run_.active() && slot >= 0 && slot < 4)
        return {timed_run_.rules.cap, timed_run_.rules.cap};
    const auto& order = online_.guest_level;
    if (!online_.enabled || order.none() || slot < 0 || slot > 3 || slot == order.host || !(online_.present & (1u << slot))) return {};
    const auto* sys = get<GameSystem>();
    if (!sys) return {};
    // (The player's own level: it stays real while the slot is capped.)
    const bool above = sys->players[std::size_t(slot)].stats.level > order.cap;
    if (!above && !(order.flags & GuestLevel::gear_for_all)) return {};
    return {order.cap, order.grade};
}

void Engine::apply_level_sync() {
    auto* sys = get<GameSystem>();
    if (!sys) return;
    for (int slot = 0; slot < 4; ++slot) {
        const auto& player = sys->players[std::size_t(slot)];
        const LevelCap wanted = wanted_level_cap(slot);
        if (wanted == LevelCap{player.stats.level_cap, player.stats.grade_cap}) continue;
        // A change waits for the staff-safe moment: an own window takes a
        // changed HP for a hit or a heal, a stage without the player's model
        // has its GENERATE to come, and one at 0 HP stands up through one.
        // Offline (set_online) nobody else runs this simulation: at once.
        if (online_.enabled && !staff_safe(slot, true)) continue;
        sys->set_level_cap(*this, slot, wanted.cap, wanted.grade);
        show_level_cap(*this, player, slot);
    }
}

} // namespace dw4::engine
