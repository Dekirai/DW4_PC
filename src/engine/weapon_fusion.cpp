#include "dw4/engine/weapon_fusion.hpp"

#include "dw4/engine/engine.hpp"
#include "playable_forms.hpp"

#include <algorithm>

namespace dw4::engine {
namespace {

bool in_socket(const GameSystem::PlayerSlot& p, int index) {
    return std::find(p.power_socket.begin(), p.power_socket.end(), index) != p.power_socket.end();
}

// 803B08F8's sale price without the row's KAITORI (the same for all five):
// 25 per +N point and the Mods bonus.
int bonus_price(const ItemDevice& d) {
    static const int sell_rank[6] = {0, 250, 750, 3000, 6000, 12000};
    return 25 * d.value + sell_rank[std::clamp(d.rank, 0, 5)];
}

// Whether some form of the player could use the weapon (WEAPONEQUIPCHECK's
// test: the form's SOUBI bit and its SKILL level at SKILLPOINT; each form by
// its kept skills, the current one by its current ones; a form not reached
// yet has 1 in every skill).
bool some_form_holds(bool extra, const DatabaseManager& db, const GameSystem::PlayerSlot& p, int record) {
    const auto soubi = std::uint32_t(db.number("weapon", record, "SOUBI").value_or(0));
    const int skill = db.number("weapon", record, "SKILL").value_or(0);
    const int need = db.number("weapon", record, "SKILLPOINT").value_or(0);
    if (skill < 0 || skill >= 9) return false;
    const int count = playable_forms::limit(extra, p);
    for (int species = 0; species < count; ++species) {
        const auto& skills = p.stats.species == species ? p.stats.skill : p.base_skill[std::size_t(species)];
        if ((soubi & (1u << playable_forms::weapon_row(species))) && skills[std::size_t(skill)] >= need) return true;
    }
    return false;
}

} // namespace

const char* weapon_skill_name(int skill) {
    static const char* names[9] = {"Blunt", "Slash", "Stab", "Bash", "Shot", "Crush", "Blast", "Heal", "Force"};
    return skill >= 0 && skill < 9 ? names[skill] : "";
}

bool fusion_record_allowed(int record) { return record >= 0 && record < 250 && record % 25 != 24; }

int fusion_fee(Engine& engine, int record) {
    auto* db = engine.get<DatabaseManager>();
    if (!db || !fusion_record_allowed(record)) return 0;
    return std::max(0, db->number("weapon", record + 1, "HANBAI").value_or(0)) / 2;
}

std::vector<FusionGroup> fusion_groups(Engine& engine, int slot) {
    std::vector<FusionGroup> out;
    auto* sys = engine.get<GameSystem>();
    if (!sys) return out;
    const auto& p = sys->players[std::size_t(std::clamp(slot, 0, 3))];
    std::array<int, 250> held{};
    for (const auto& d : p.devices)
        if (d.type == 0 && !d.favorite && fusion_record_allowed(d.record)) ++held[std::size_t(d.record)];
    for (const bool complete : {true, false})
        for (int r = 0; r < 250; ++r)
            if (held[std::size_t(r)] > 0 && (held[std::size_t(r)] >= 5) == complete)
                out.push_back({r, held[std::size_t(r)], fusion_fee(engine, r)});
    return out;
}

FusionPlan fusion_plan(Engine& engine, int slot, int record) {
    FusionPlan plan;
    plan.record = record;
    auto* sys = engine.get<GameSystem>();
    auto* db = engine.get<DatabaseManager>();
    if (!sys || !db || !fusion_record_allowed(record)) return plan;
    const auto& p = sys->players[std::size_t(std::clamp(slot, 0, 3))];
    const int n = int(p.devices.size());
    plan.fee = fusion_fee(engine, record);
    plan.result = ItemDevice{0, record + 1, false, 0, 0};
    plan.nobody_holds = !some_form_holds(engine.extra_forms_enabled(slot), *db, p, record + 1);

    // The record's weapons: the equipped ones in socket order, then the loose ones.
    std::vector<int> equipped, loose;
    for (const int index : p.power_socket)
        if (const auto* d = p.device(index); d && !d->favorite && d->type == 0 && d->record == record &&
                                             std::find(equipped.begin(), equipped.end(), index) == equipped.end())
            equipped.push_back(index);
    for (int i = 0; i < n; ++i) {
        const auto& d = p.devices[std::size_t(i)];
        if (d.type != 0 || d.favorite || d.record != record) continue;
        ++plan.held;
        if (d.flag || in_socket(p, i)) {
            if (std::find(equipped.begin(), equipped.end(), i) == equipped.end()) equipped.push_back(i);
        } else {
            loose.push_back(i);
        }
    }
    if (plan.held < 5) {
        plan.refusal = FusionRefusal::too_few;
        return plan;
    }

    // 1. The keeper.
    const bool holdable = sys->device_equippable(engine, slot, plan.result);
    auto better = [&](int a, int b) { // highest +N, then highest Mods, then the first in the folder
        const auto& x = p.devices[std::size_t(a)];
        const auto& y = p.devices[std::size_t(b)];
        if (x.value != y.value) return x.value > y.value;
        if (x.rank != y.rank) return x.rank > y.rank;
        return a < b;
    };
    if (!equipped.empty() && holdable) {
        plan.keeper = equipped.front();
        if (loose.size() < 4) {
            plan.refusal = FusionRefusal::unsocket;
            return plan;
        }
    } else if (loose.size() >= 5) {
        plan.keeper = *std::min_element(loose.begin(), loose.end(), better);
        loose.erase(std::find(loose.begin(), loose.end(), plan.keeper));
    } else {
        // (five held, fewer than five loose: one is equipped, and the form cannot hold the result)
        plan.refusal = FusionRefusal::cannot_hold;
        return plan;
    }

    // 2. and 3. The other four from the loose ones.
    std::vector<int> chosen{plan.keeper};
    auto cheaper = [&](int a, int b) { // lowest sale price, then the later folder place
        const int pa = bonus_price(p.devices[std::size_t(a)]), pb = bonus_price(p.devices[std::size_t(b)]);
        return pa != pb ? pa < pb : a > b;
    };
    auto take_best = [&](auto field) {
        int have = 0, best = 0;
        for (const int i : chosen) have = std::max(have, field(p.devices[std::size_t(i)]));
        for (const int i : loose) best = std::max(best, field(p.devices[std::size_t(i)]));
        if (best <= have) return;
        int pick = -1;
        for (const int i : loose)
            if (field(p.devices[std::size_t(i)]) == best && (pick < 0 || cheaper(i, pick))) pick = i;
        chosen.push_back(pick);
        loose.erase(std::find(loose.begin(), loose.end(), pick));
    };
    take_best([](const ItemDevice& d) { return d.value; });
    take_best([](const ItemDevice& d) { return d.rank; });
    std::sort(loose.begin(), loose.end(), cheaper);
    for (std::size_t k = 0; chosen.size() < 5 && k < loose.size(); ++k) chosen.push_back(loose[k]);
    std::sort(chosen.begin(), chosen.end());
    std::copy(chosen.begin(), chosen.end(), plan.five.begin());

    // The result: the best +N and the best Mods of the five, at the keeper's place.
    int sum_value = 0, sum_rank = 0;
    for (const int i : chosen) {
        const auto& d = p.devices[std::size_t(i)];
        plan.result.value = std::max(plan.result.value, d.value);
        plan.result.rank = std::max(plan.result.rank, d.rank);
        sum_value += d.value;
        sum_rank += d.rank;
    }
    plan.result.flag = p.devices[std::size_t(plan.keeper)].flag;
    plan.lost_bonus = sum_value > plan.result.value || sum_rank > plan.result.rank;

    // The weapon rule after the fusion (four leave, one changes), then the bits.
    std::vector<int> leaving;
    for (const int i : chosen)
        if (i != plan.keeper) leaving.push_back(i);
    if (!sys->folder_change_allowed(engine, slot, leaving, plan.keeper, plan.result)) {
        plan.refusal = FusionRefusal::last_weapon;
        return plan;
    }
    plan.refusal = p.bits >= plan.fee ? FusionRefusal::none : FusionRefusal::bits;
    return plan;
}

bool fusion_same(const FusionPlan& a, const FusionPlan& b) {
    return a.record == b.record && a.held == b.held && a.keeper == b.keeper && a.five == b.five &&
           a.result.pack() == b.result.pack() && a.fee == b.fee && a.refusal == b.refusal;
}

bool fusion_apply(Engine& engine, int slot, const FusionPlan& shown) {
    auto* sys = engine.get<GameSystem>();
    if (!sys) return false;
    const auto now = fusion_plan(engine, slot, shown.record);
    if (!now.ok() || !fusion_same(now, shown)) return false;
    auto& p = sys->players[std::size_t(std::clamp(slot, 0, 3))];
    const std::string before = p.weapons[0];
    const bool equipped = p.devices[std::size_t(now.keeper)].flag || in_socket(p, now.keeper);
    p.devices[std::size_t(now.keeper)] = now.result;
    for (int k = 4; k >= 0; --k)
        if (now.five[std::size_t(k)] != now.keeper) p.remove_device(now.five[std::size_t(k)]);
    p.bits -= now.fee;
    if (equipped) {
        sys->recalc_player(engine, slot);
        load_hand_weapons(engine, slot, before);
    }
    engine.port_event({PortEvent::Kind::weapon_fused, std::clamp(slot, 0, 3), now.result.record, now.result.value, {}}); // observe-only
    return true;
}

void load_hand_weapons(Engine& engine, int slot, const std::string& before) {
    auto* sys = engine.get<GameSystem>();
    auto* weapons = engine.get<WeaponManager>();
    if (!sys || !weapons) return;
    const int s = std::clamp(slot, 0, 3);
    const auto& p = sys->players[std::size_t(s)];
    for (const auto& weapon : p.weapons)
        if (!weapon.empty() && !weapons->labels(weapon)) engine.load_common_now("_common/" + weapon + ".igb");
    if (p.weapons[0].empty() || p.weapons[0] == before) return;
    const Messenger::PortOnly port_only(engine.messenger());
    Packet arms;
    engine.messenger().send(engine, "PLAYERARMS", p.weapons[0], s, "GENERATE", arms);
}

} // namespace dw4::engine
