#include "dw4/engine/battle_variant.hpp"

#include "dw4/engine/managers.hpp"
#include "dw4/engine/play_rule.hpp"
#include "dw4/engine/randomizer.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace dw4::engine {
namespace battle {
namespace {
constexpr std::array<Trait, 6> traits{drain, explosive, armour, berserk, reflect, summon};
constexpr std::array<std::string_view, 6> names{"Vampire", "Blast", "Shield", "Berserk", "Mirror", "Caller"};
constexpr std::array<std::string_view, 4> elements{"Fire", "Ice", "Thunder", "Dark"};
constexpr std::array<std::string_view, 3> tells{"Pulse", "Ring", "Cross"};

int weakness(const State& state, int hp, int maximum) {
    return (state.pattern + phase(hp, maximum)) % 4;
}
} // namespace

State elite_roll(std::uint64_t roll, int difficulty, int max_hp, bool can_summon) {
    State result;
    if (difficulty < 0 || difficulty > kUltimate || max_hp <= 1) return result;
    // One in 32 / 24 / 16 / 12. Draw without replacement on Ultimate.
    constexpr int odds[] = {32, 24, 16, 12};
    const auto divisor = std::uint64_t(odds[difficulty]);
    if (roll % divisor) return result;
    roll /= divisor;
    const auto count = traits.size() - (can_summon ? 0u : 1u);
    auto first = std::size_t(roll % count);
    result.flags = traits[first];
    if (is_ultimate(difficulty)) {
        const auto second = std::size_t((roll / count) % (count - 1));
        result.flags |= traits[second + (second >= first)];
    }
    if (result.has(armour)) result.left = std::max(1, max_hp / 6);
    if (result.has(drain)) result.healing = std::max(1, max_hp / 5);
    if (result.has(summon)) result.clock = 90;
    return result;
}

State boss_state(int max_hp, int players, int arena) {
    State result;
    result.flags = boss;
    result.pattern = std::uint8_t(unsigned(arena) % 3);
    result.clock = 300;
    // Two separate plates. Both can be broken even with a non-elemental weapon.
    result.left = result.right = std::max(1, enemy_value(max_hp, 3 + std::clamp(players, 1, 4)));
    return result;
}

// Each side has finite armour. Damage left over on the breaking strike reaches
// the body and every hit does at least one damage. Never turn a miss into a hit.
int absorb(State& state, int hp, int maximum, int damage, bool right, int attribute) {
    if (damage <= 0 || hp <= 0 || (!state.has(armour) && !state.has(boss))) return damage;
    auto& plate = right && state.has(boss) ? state.right : state.left;
    const bool weak = state.has(boss) && attribute == weakness(state, hp, maximum);
    if (weak) damage = std::min(99999, enemy_value(damage, 125));
    if (plate <= 0) return damage;
    const int blocked = std::min(plate, damage / (weak ? 4 : 2));
    plate -= blocked;
    if (state.has(boss) && !plate && state.clock <= kTell) state.clock = 180;
    return damage - blocked;
}

int drain_hit(State& state, int hp, int maximum, int lost) {
    if (!state.has(drain) || hp <= 0 || hp >= maximum || lost <= 0) return 0;
    const int heal = std::min({state.healing, maximum - hp, std::max(1, lost / 4)});
    state.healing -= heal;
    return heal;
}

std::string label(const State& state, int hp, int maximum) {
    if (state.has(echo)) return "Echo";
    if (state.has(boss)) {
        std::string text = "Phase " + std::to_string(phase(hp, maximum) + 1);
        if (state.left) text += " L";
        if (state.right) text += " R";
        text += " / Weak to ";
        text += elements[std::size_t(weakness(state, hp, maximum))];
        if (state.clock <= kTell) {
            text += " / ";
            text += tells[state.pattern % 3];
            text += "!";
        }
        return text;
    }
    std::string text;
    for (std::size_t i = 0; i < traits.size(); ++i) {
        if (!state.has(traits[i])) continue;
        if (!text.empty()) text += " + ";
        text += names[i];
        if (traits[i] == armour && !state.left) text += " down";
        if (traits[i] == berserk && enraged(state, hp, maximum)) text += "!";
    }
    return text;
}
} // namespace battle

namespace {
using Model = ModelCtrlManager::ModelRam;

int party_size(const GameSystem& sys) {
    return std::max(1, int(std::count_if(sys.players.begin(), sys.players.end(), [](const auto& p) { return p.joined; })));
}

bool targetable(const Model* model) {
    return model && model->generated && model->node && model->hp > 0 && !model->frozen && model->control_enabled &&
           model->seq_name != "SQ_ERAS" && model->seq_name != "SQ_HIDE" && model->seq_name != "SQ_SILENT" &&
           model->seq_name != "SQ_DEAD" && model->seq_name != "SQ_DDMG";
}

// Supplementary hazards deal chip damage only. A lethal hit must still come
// through the game's own hit scripts so the party and quest death rules run.
void hazard(Engine& engine, const Model& target, int percent) {
    auto* sys = engine.get<GameSystem>();
    if (!sys || !target.is_player || target.index < 0 || target.index >= 4 || !targetable(&target) ||
        target.muteki != 0 || target.seq_name == "SQ_GUARD" || target.seq_name == "SQ_GUARD2" ||
        engine.god_for(target.index)) return;
    const auto& player = sys->players[std::size_t(target.index)];
    if (!player.joined || player.hp < 2 || target.hp != player.hp) return;
    const int damage = std::min(player.hp - 1, std::max(1, enemy_value(player.max_hp, percent)));
    sys->change_hp(engine, target.index, -damage);
    const auto& m = target.node->matrix;
    show_number(engine, 3, damage, {m(3, 0), m(3, 1), m(3, 2)});
}
} // namespace

void ModelCtrlManager::start_variant(Engine& engine, ModelRam& ram, bool generator) {
    const auto* sys = engine.get<GameSystem>();
    if (!sys || ram.staff_spawned || !ram.generated || ram.category != "ENEMY" || ram.record < 0 ||
        ram.hp <= 1 || engine.timed_run().competitive()) return;
    const auto& stage = engine.stage_name();
    if (!generator) {
        // Story bosses can come from Lua directly as well as a generator.
        if (is_ultimate(sys->difficulty)) {
            for (std::size_t i = 0; i < timed::story.size(); ++i) {
                const auto& arena = timed::story[i];
                // Daemon 2 opens on the f_devl21 controller. The actual
                // damageable body after the entrance scene is f_devl22.
                const auto body = arena.stage == "stagbs05" ? std::string_view("f_devl22") : arena.model;
                if (arena.stage == stage && ram.info_name == body) {
                    ram.battle = battle::boss_state(ram.max_hp, party_size(*sys), int(i));
                    break;
                }
            }
        }
        return;
    }
    if (ram.battle.flags || !(engine.play_rules() & play_rule::kFightRules) ||
        randomizer::fixed_stage(stage) || stage == "stag0203" || stage == "stag0000" ||
        ram.record == 54 || ram.record == 636 || ram.record == 637) return;
    const auto* family = randomizer::family(ram.info_name);
    if (!family || family->boss || engine.has_script("ded_" + ram.info_name + ".lua")) return;
    const auto* db = engine.get<DatabaseManager>();
    if (!db || db->number("enemy", ram.record, "RARITY").value_or(0) > 0) return;
    // A copy of the RNG makes successive visits vary without taking a roll
    // from drops, hit checks, AI or the randomizer. No wall clock or slot UI.
    auto rng = fight::generator();
    const auto seed = randomizer::sub_seed(rng(), stage);
    const auto draw = randomizer::draw(seed, ram.info_name, engine.frame() * 65536 + std::uint32_t(ram.index));
    // These ordinary families have no scripted offspring or boss duties.
    // Quest scripts can count deaths themselves. Never add a body there.
    const auto& name = ram.info_name;
    const bool caller = !stage.starts_with("dngq") && !engine.randomizer_donor(name) &&
                        (name == "e_goburi" || name == "e_ogre" || name == "e_scum" || name == "e_cockatri" ||
                         name == "e_minotaru" || name == "e_mecha1" || name == "e_mecha2" || name == "e_mecha3");
    ram.battle = battle::elite_roll(draw, sys->difficulty, ram.max_hp, caller);
}

int ModelCtrlManager::variant_hit(Engine& engine, ModelRam& ram, int slot, int damage, int attribute, bool projectile) {
    auto& state = ram.battle;
    if (damage <= 0 || !ram.node || ram.hp <= 0 || ram.staff_spawned) return damage;
    const auto* shooter = player(slot);
    bool right = false;
    if (shooter && shooter->node) {
        const auto& a = shooter->node->matrix;
        const auto& b = ram.node->matrix;
        right = (a(3, 0) - b(3, 0)) * b(0, 0) + (a(3, 2) - b(3, 2)) * b(0, 2) > 0.f;
        if (state.has(battle::reflect) && !state.counter && projectile) {
            state.counter = 60;
            hazard(engine, *shooter, 3);
            damage = std::max(1, damage / 2);
        }
    }
    return battle::absorb(state, ram.hp, ram.max_hp, damage, right, attribute);
}

void ModelCtrlManager::variant_fall(ModelRam& ram) {
    if (!ram.battle.has(battle::explosive) || ram.staff_spawned || !ram.node || bursts_.size() >= battle::kMaxBursts) return;
    const auto& m = ram.node->matrix;
    bursts_.push_back({m(3, 0), m(3, 1), m(3, 2)});
}

void ModelCtrlManager::update_bursts(Engine& engine) {
    for (auto& burst : bursts_) {
        if (burst.ticks == 1) {
            for (int i = 0; i < 4; ++i) {
                const auto* target = player(i);
                if (!targetable(target)) continue;
                const auto& m = target->node->matrix;
                if (battle::danger(burst, m(3, 0), m(3, 1), m(3, 2))) hazard(engine, *target, 7);
            }
        }
        --burst.ticks;
    }
    std::erase_if(bursts_, [](const auto& burst) { return !burst.ticks; });
}

bool ModelCtrlManager::summon_echo(Engine& engine, ModelRam& ram) {
    const auto* generators = engine.get<GeneraterManager>();
    if (!generators || !enters_with(ram.info_name, "SQ_ENTR")) return false;
    // Preserve a free RAM for the next wave. Never reuse a pending drop's
    // model. Use the same collision-tested placement as a guest monster.
    ModelRam* spare = nullptr;
    int free = 0;
    for (const auto& entry : rams_) {
        if (entry->generated || entry->info_name != ram.info_name || generators->lists_enemy(entry->info_name, entry->index)) continue;
        if (!spare || entry->index > spare->index) spare = entry.get();
        ++free;
    }
    if (free < 2 || !spare) return false;
    int nearest = -1;
    float best = 100.f * 100.f;
    for (int i = 0; i < 4; ++i) {
        const auto* p = player(i);
        if (!targetable(p)) continue;
        const auto& m = p->node->matrix;
        const auto& b = ram.node->matrix;
        const float dx = m(3, 0) - b(3, 0), dz = m(3, 2) - b(3, 2);
        const float distance = dx * dx + dz * dz;
        if (distance < best) {
            best = distance;
            nearest = i;
        }
    }
    if (nearest < 0) return false;
    auto spots = engine.spawn_spots(nearest, ram.info_name, spare->index, 1);
    if (spots.empty()) return false;
    Packet generate;
    generate.matrices.push_back(spots.front());
    generate.strings.emplace_back("SQ_ENTR");
    generate.ints = {ram.record, std::max(1, ram.max_hp / 3)};
    engine.messenger().send(engine, "MODELCTRL", spare->info_name, spare->index, "GENERATE", generate);
    if (!spare->generated) return false;
    spare->on_ground = true;
    spare->battle.flags = battle::echo;
    spare->battle.parent = ram.index + 1;
    spare->battle.clock = battle::kEchoLife;
    return true;
}

void ModelCtrlManager::update_variant(Engine& engine, ModelRam& ram) {
    auto& state = ram.battle;
    if (state.has(battle::echo)) {
        const auto* owner = find(ram.info_name, state.parent - 1);
        if (owner && owner->generated && owner->hp > 0 && owner->battle.has(battle::summon) && state.clock > 1) {
            --state.clock;
            return;
        }
        end_status(engine, ram);
        Packet none;
        engine.messenger().send(engine, "MODELCTRL", ram.info_name, ram.index, "SQ_ERAS", none);
        return;
    }
    if (!targetable(&ram)) return;
    if (state.counter) --state.counter;
    if (state.has(battle::summon) && state.clock && !--state.clock && !summon_echo(engine, ram)) state.clock = 60;
    if (!state.has(battle::boss) || ram.hp >= ram.max_hp || ram.muteki > 0 || !state.clock) return;
    if (state.clock > 1) {
        --state.clock;
        return;
    }
    const auto* sys = engine.get<GameSystem>();
    const auto& b = ram.node->matrix;
    const int phase = battle::phase(ram.hp, ram.max_hp);
    for (int i = 0; i < 4; ++i) {
        const auto* target = player(i);
        if (!targetable(target)) continue;
        const auto& m = target->node->matrix;
        if (battle::danger(state, m(3, 0) - b(3, 0), m(3, 1) - b(3, 1), m(3, 2) - b(3, 2)))
            hazard(engine, *target, 6 + 2 * phase);
    }
    state.pattern = std::uint8_t((state.pattern + (phase == 1 ? 2 : 1)) % 3);
    state.clock = std::uint16_t(330 - 60 * phase - 15 * (sys ? party_size(*sys) - 1 : 0));
}

} // namespace dw4::engine
