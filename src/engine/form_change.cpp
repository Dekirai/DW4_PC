#include "dw4/engine/security_hole.hpp"

#include "form_change.hpp"
#include "dw4/engine/level_sync.hpp"
#include "dw4/engine/lobby_travel.hpp"
#include "dw4/engine/weapon_medals.hpp"
#include "playable_forms.hpp"

#include <utility>

namespace dw4::engine::hole {
namespace {

// As for an online JOIN, including the reduced packages on a four-player
// floor and the topology journal for a resync. Resolve every resource before
// removing the current actor, even when the new form shares its actor.
bool prepare(Engine& engine, int slot, const GameSystem::PlayerSlot& p) {
    auto* models = engine.get<ModelCtrlManager>();
    auto* arms = engine.get<WeaponManager>();
    if (!arms || p.digimon.empty() || p.weapons[0].empty()) return false;
    if (!engine.main_lobby() && !engine.has_script("hit_" + p.digimon + ".lua")) return false;
    const auto& files = engine.loaded_files();
    const bool quarter = std::any_of(files.begin(), files.end(), [](const auto& file) {
        return file.logical_path.starts_with("_common/q_");
    });
    if (!models->find(p.digimon, slot)) {
        const auto plain = "_common/" + p.digimon + ".igb";
        if (!quarter || !p.digimon.starts_with("p_") || !engine.load_common_now("_common/q_" + p.digimon.substr(2) + ".igb"))
            if (!engine.load_common_now(plain)) return false;
    }
    const auto* actor = models->find(p.digimon, slot);
    if (!actor || !actor->is_player || !actor->node || !models->has_sequence(p.digimon, "SQ_WAIT") ||
        (actor->generated && actor != models->player(slot))) return false;
    for (const auto& name : p.weapons)
        if (!name.empty() && !arms->labels(name) &&
            (!engine.load_common_now("_common/" + name + ".igb") || !arms->labels(name))) return false;
    return engine.messenger().count("PLAYER", p.digimon, slot) != 0;
}
} // namespace

bool change_form(Engine& engine, int slot, int species) {
    if (slot < 0 || slot >= 4 || species < 0 || species >= extra_forms::count) return false;
    const bool lobby = lobby_available(engine);
    if (lobby ? travel::would_open(engine, slot) != travel::Answer::opens : !offered(engine, slot)) return false;
    auto* models = engine.get<ModelCtrlManager>();
    auto* sys = engine.get<GameSystem>();
    if (!sys || !models) return false;
    auto& p = sys->players[std::size_t(slot)];
    const auto* original = models->player(slot);
    if (!original || !original->node || original->info_name != p.digimon || !p.stats.ready || !p.joined || p.hp <= 0 ||
        p.stats.species == species || !playable_forms::reached(engine, slot, p, species) || !sys->weapon_usable(engine, slot, species))
        return false;
    const auto before = p;
    form_change::Notices notices(engine);
    const auto position = original->node->matrix;
    auto& messenger = engine.messenger();
    const Messenger::PortOnly port_only(messenger);

    sys->set_level_cap(engine, slot, 0, 0);
    gear::remember(p);
    if (weapon_medals::enabled(engine))
        for (auto& item : p.devices)
            if (weapon_medals::marked(item)) item.rank = 0;
    sys->store_species(slot);
    sys->load_species(engine, slot, species);
    sys->recalc_player(engine, slot);
    sys->equip_strongest_weapon(engine, slot);
    for (auto* list : {&p.main_slot, &p.sub_slot, &p.power_pocket, &p.main_pocket})
        for (int& index : *list) {
            if (index >= 0 && index < int(p.devices.size())) p.devices[std::size_t(index)].flag = false;
            index = -1;
        }
    sys->recalc_player(engine, slot);
    gear::restore(engine, slot, gear::current(before));
    if (p.stats.species != species || p.power_socket.empty() || !p.device(p.power_socket[0]) || !prepare(engine, slot, p)) {
        p = before;
        return false;
    }

    // GENERATE normally follows a death. Here the living player carries
    // status and timers across; a form change must not cure poison or renew
    // a buff. Neither the player's capsule nor the stage is regenerated.
    auto* old = models->find(before.digimon, slot);
    auto status = std::exchange(old->status, std::nullopt);
    auto timers = std::move(old->named_timers);
    Packet remove, arms, generate;
    messenger.send(engine, "PLAYER", before.digimon, slot, "REMOVE", remove);
    messenger.send(engine, "PLAYERARMS", std::nullopt, slot, "REMOVE", arms);
    generate.matrices.push_back(position);
    generate.strings.emplace_back("SQ_WAIT");
    messenger.send(engine, "PLAYER", p.digimon, slot, "GENERATE", generate);
    auto* actor = models->find(p.digimon, slot);
    actor->on_ground = true;
    actor->status = std::move(status);
    actor->named_timers = std::move(timers);
    p.updata = before.updata;
    p.downdata = before.downdata;
    // GENERATE has reapplied the level cap for this slot. Convert once
    // between the two fight scales, avoiding a round trip through level 1.
    sys->recalc_player(engine, slot);
    p.hp = rescaled_hp(before.hp, before.max_hp, p.max_hp, p.updata[6]);
    p.mp = rescaled(before.mp, before.max_mp, p.max_mp, 0);
    actor->max_hp = p.max_hp;
    sys->change_hp(engine, slot, 0);
    sys->change_mp(engine, slot, 0);
    Packet portrait;
    messenger.send(engine, "MODELCTRL", "i_stpnl02", slot, p.digimon, portrait);
    engine.port_event({PortEvent::Kind::digivolution, slot, species, before.stats.species, {}});
    notices.commit();
    return true;
}
} // namespace dw4::engine::hole
