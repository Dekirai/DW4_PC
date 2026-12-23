// Release 0.3.0, the staff command /spawn inside the engine (op 18,
// StaffOpKind::spawn): ordinary monsters of the running stage appear in front
// of the op's player, at the same sealed tick on every engine of the stage
// group. Which monsters, how strong, in which of the stage's own models and
// where comes from shared state only; nothing is loaded for it.
//
// They fight as any monster of the stage and pay experience only: just a
// generator's enemies drop things, and a marked monster
// (ModelRam::staff_spawned) raises no kill or critical-hit event
// (lua_host.cpp). The mark is simulation state, in the tick state and in the
// net fingerprint. The queue, the staff-safe rule and the wait for a player
// who stands are online_staff.cpp's, the spots spawn_spots' (online_travel.cpp).
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/randomizer.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::engine {
namespace {
using ModelRam = ModelCtrlManager::ModelRam;
constexpr std::size_t kMonsters = kSpawnModels.size();

// The stages without /spawn (hub and UI stages aside).
bool refused_stage(std::string_view stage) {
    static constexpr std::string_view kRefused[] = {
        // A kill counts for the quest's score.
        "dngq2b1e", "dngq2b2e", "dngq2b2h",
        // One player who falls takes the whole group out of the stage.
        "dngq3b1e", "dngq3b2e", "dngq4b1e", "dngq4b1h", "dngq4b1v", "dngq4b2e", "dngq4b2h", "dngq4b2v", "stag0103",
        // The same, and it is the ride on the moving train.
        "stag0203",
        // A scripted story fight, as every stagbs01-06.
        "staggf03",
    };
    return stage.starts_with("stagbs") || std::find(std::begin(kRefused), std::end(kRefused), stage) != std::end(kRefused);
}

// How many models of that enemy the stage has.
int enemy_models(const ModelCtrlManager& models, std::string_view name) {
    return int(std::count_if(models.rams().begin(), models.rams().end(),
                             [&](const auto& ram) { return ram->category == "ENEMY" && ram->info_name == name; }));
}

// The script that ends a boss's fight here.
bool has_end_script(const Engine& engine, std::string_view name) { return engine.has_script("ded_" + std::string(name) + ".lua"); }

bool marked(const ModelRam& ram) { return ram.generated && ram.staff_spawned != 0; }
bool going(const ModelRam& ram) { return ram.seq_name == "SQ_ERAS"; } // (generated until its next update)

// With its status icons: SQ_ERAS leaves them, as the status work runs only
// with the monster's own update.
void erase(Engine& engine, ModelCtrlManager& models, ModelRam& ram) {
    models.end_status(engine, ram);
    Packet none;
    engine.messenger().send(engine, "MODELCTRL", ram.info_name, ram.index, "SQ_ERAS", none);
}

// What the loaded stage can show: a bit and an enemy row per monster of
// kSpawnModels, row -1 without the bit.
struct StageMonsters {
    std::uint32_t mask{};
    std::array<int, kMonsters> row;
    StageMonsters() { row.fill(-1); }
};

StageMonsters stage_monsters(const Engine& engine) {
    StageMonsters out;
    const auto& stage = engine.stage_name();
    const auto* models = engine.get<ModelCtrlManager>();
    const auto* generators = engine.get<GeneraterManager>();
    const auto* db = engine.get<DatabaseManager>();
    if (!models || !generators || !db || Engine::hub_stage(stage) || refused_stage(stage)) return out;
    // The families, by the enemy shuffle's test
    // (GeneraterManager::prepare_shuffle): at least two models, a hit script
    // (without one nobody could defeat it) and no end script (it is the boss
    // here).
    std::array<bool, kMonsters> can{};
    for (std::size_t i = 0; i < kMonsters; ++i) {
        const std::string name(kSpawnModels[i]);
        // (dng205b2's Pharaohmon scene waits until any Pharaohmon runs: a
        // spawned one would open it at once.)
        if (stage == "dng205b2" && name == "e_pharaoh") continue;
        can[i] = enemy_models(*models, name) >= 2 && engine.has_script("hit_" + name + ".lua") && !has_end_script(engine, name);
    }
    // The strength: of the rows the stage's generators name for the family
    // (their pack is the difficulty's already) the one with the most HP, the
    // lowest row of equal ones. Not the crowned ones, and not two Numemon
    // rows of 12,000 and 36,000 HP that pay up to 6,000 EXP.
    const auto names = db->texts("enemy", "MODEL");
    std::array<int, kMonsters> hp{};
    int best = -1, best_hp = 0;
    for (const int row : generators->enemy_rows()) {
        if (row < 0 || row >= int(names.size()) || row == 636 || row == 637) continue;
        const auto at = std::size_t(std::find(kSpawnModels.begin(), kSpawnModels.end(), names[std::size_t(row)]) - kSpawnModels.begin());
        if (at == kMonsters || !can[at] || db->number("enemy", row, "RARITY").value_or(0) > 0) continue;
        const int most = db->number("enemy", row, "HPMAX").value_or(0);
        if (most > hp[at]) {
            hp[at] = most;
            out.row[at] = row;
        }
        if (most > best_hp) {
            best_hp = most;
            best = row;
        }
    }
    // A family no generator names (stag0104's Ogremon, a randomized room's
    // families from other stages) gets the strongest row of the others, as
    // the enemy shuffle puts a generator's row on another family's model.
    for (std::size_t i = 0; i < kMonsters; ++i) {
        if (can[i] && out.row[i] < 0) out.row[i] = best;
        if (out.row[i] >= 0) out.mask |= 1u << i;
    }
    return out;
}

// The sequence a spawned monster enters with. SQ_ENTR is a boss's entrance in
// Mecha Rogue 04 and 05 (it sets the label BOSS, whose death runs the end
// script and the white picture), and Pharaohmon's calls Mummymon. Their
// SQ_NENTR is the ordinary one, as the stages' own waves use it.
const char* entry_sequence(std::string_view model) {
    return model == "e_mecha4" || model == "e_mecha5" || model == "e_pharaoh" ? "SQ_NENTR" : "SQ_ENTR";
}
} // namespace

std::uint32_t Engine::spawnable_monsters() const { return stage_monsters(*this).mask; }

int Engine::spawn_record(int monster) const {
    return monster >= 0 && monster < int(kMonsters) ? stage_monsters(*this).row[std::size_t(monster)] : -1;
}

bool Engine::spawn_boss_here() const {
    const auto* models = get<ModelCtrlManager>();
    if (!models) return false;
    // (A family's models follow each other: each family is looked at once. A
    // marked monster is no boss, stage_monsters.)
    std::string_view seen;
    for (const auto& ram : models->rams()) {
        const std::string& name = ram->info_name;
        if (!ram->generated || ram->category != "ENEMY" || ram->staff_spawned != 0 || name == seen) continue;
        seen = name;
        // (boss_family alone would name stag0404's Imperialdramon too, an
        // ordinary flyer with four models.)
        if (name.starts_with("f_") || (randomizer::boss_family(name) && enemy_models(*models, name) == 1) || has_end_script(*this, name))
            return true;
    }
    return false;
}

int Engine::spawned_monsters() const {
    const auto* models = get<ModelCtrlManager>();
    if (!models) return 0;
    return int(std::count_if(models->rams().begin(), models->rams().end(), [](const auto& ram) { return marked(*ram); }));
}

void Engine::staff_monster_rule() {
    auto* models = get<ModelCtrlManager>();
    if (!models) return;
    const auto stays = [](const auto& ram) { return marked(*ram) && !going(*ram); };
    if (std::none_of(models->rams().begin(), models->rams().end(), stays)) return;
    const bool boss = spawn_boss_here();
    for (const auto& ram : models->rams()) {
        if (!stays(ram)) continue;
        // On the ground 1, else one more for every step in the air. One that
        // was pushed off a ledge and never lands goes without a reward:
        // nobody could defeat it, and a wave of the stage that waits for its
        // model would never end.
        const bool lost = !ram->on_ground && ram->staff_spawned >= kSpawnMarkMax;
        if (boss || lost) {
            log("staff: spawned " + ram->info_name + "#" + std::to_string(ram->index) + (boss ? " goes, a boss is here" : " goes, it never landed"));
            erase(*this, *models, *ram);
        } else {
            ram->staff_spawned = ram->on_ground ? std::uint16_t(1) : std::uint16_t(ram->staff_spawned + 1);
        }
    }
}

StaffDone Engine::run_spawn_op(const StaffOp& op) {
    const auto done = [&](StaffResult result, std::int32_t value = 0) {
        return StaffDone{op.id, op.op, std::uint8_t(result), std::uint8_t(StaffWhere::none), value};
    };
    auto* models = get<ModelCtrlManager>();
    const auto* generators = get<GeneraterManager>();
    const auto* db = get<DatabaseManager>();
    if (!spawn_op_valid(op) || hub_stage(stage_name_) || !models || !generators || !db) return done(StaffResult::invalid);
    if (op.c == std::int32_t(StaffSpawnMode::clear)) {
        int removed = 0;
        for (const auto& ram : models->rams())
            if (marked(*ram) && !going(*ram)) {
                erase(*this, *models, *ram);
                ++removed;
            }
        return done(StaffResult::applied, removed);
    }
    const auto stage = stage_monsters(*this);
    if (op.c == std::int32_t(StaffSpawnMode::list)) return done(StaffResult::applied, std::int32_t(stage.mask));
    if (spawn_boss_here()) return done(StaffResult::not_here, kSpawnBossHere);
    if (!(stage.mask & (1u << op.a))) return done(StaffResult::not_here, std::int32_t(stage.mask));
    const int alive = spawned_monsters();
    if (alive >= kSpawnMaxAlive) return done(StaffResult::full, alive);
    // The free models of the family, the highest first: FIND_SPACE gives the
    // stage's own waves the lowest. Not one a generator still lists.
    const std::string_view model = kSpawnModels[std::size_t(op.a)];
    std::vector<ModelRam*> models_left;
    for (const auto& ram : models->rams())
        if (ram->category == "ENEMY" && ram->info_name == model && !ram->generated && !generators->lists_enemy(model, ram->index))
            models_left.push_back(ram.get());
    if (models_left.empty()) return done(StaffResult::no_space, 1);
    std::sort(models_left.begin(), models_left.end(), [](const ModelRam* a, const ModelRam* b) { return a->index > b->index; });
    const auto spots = spawn_spots(op.slot, model, models_left.front()->index, std::min({op.b, kSpawnMaxAlive - alive, int(models_left.size())}));
    if (spots.empty()) return done(StaffResult::no_space, 0);
    const int row = stage.row[std::size_t(op.a)];
    for (std::size_t i = 0; i < spots.size(); ++i) {
        auto& ram = *models_left[i];
        Packet generate; // (as GeneraterManager::spawn, with the matrix a player's GENERATE takes)
        generate.matrices.push_back(spots[i]);
        generate.strings.emplace_back(entry_sequence(model));
        generate.ints = {row, db->number("enemy", row, "HPMAX").value_or(1)};
        messenger().send(*this, "MODELCTRL", model, ram.index, "GENERATE", generate);
        // GENERATE cleared the mark. It stands on a floor: on_ground still
        // says how the model's last life ended (ModelCtrlManager::command).
        ram.staff_spawned = 1;
        ram.on_ground = true;
        char text[128];
        std::snprintf(text, sizeof text, "#%d at (%.0f, %.0f, %.0f), enemy row %d", ram.index, spots[i](3, 0), spots[i](3, 1), spots[i](3, 2), row);
        log("staff spawns " + ram.info_name + text);
    }
    return done(StaffResult::applied, std::int32_t(spots.size()));
}

} // namespace dw4::engine
