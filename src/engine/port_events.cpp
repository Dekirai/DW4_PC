// Observe-only port events (port_events.hpp): the hooks' shared helpers.
// Nothing here writes engine state; every function returns at once while
// the host collects no events.
#include "dw4/engine/port_events.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/online_story.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace dw4::engine {
namespace {

int difficulty(const Engine& engine) {
    const auto* sys = engine.get<GameSystem>();
    return sys ? sys->difficulty : 0;
}

bool starts_with_folded(std::string_view text, std::string_view prefix) {
    if (text.size() < prefix.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(text[i])) != prefix[i]) return false;
    return true;
}

// The boss stages' defeat flags, set by the boss's hit script when its HP
// reaches 0 (stagBS01 hit_f_apocaly.lua 67, stagBS02 hit_f_belvam.lua 68,
// stagBS03 hit_f_luce.lua 69, stagBS06 hit_f_devl3.lua 70). They are the
// story flags of a difficulty, so they are set from the first defeat on; a
// boss fought again in the same story sets its flag again.
constexpr std::pair<std::int32_t, const char*> kBossFlags[] = {{67, "apocaly"}, {68, "belvam"}, {69, "luce"}, {70, "devl3"}};

// The goal flags of the two quests that go on after them: "defeat as many as
// you can" has its flag from the opening scene (dngq2b1e first.lua) and loses
// it when everyone is down (end_g_000bcaps.lua); the trades set theirs with
// each one (dngq5b1* itemchange*.lua). With the flag on, the town gives the
// reward (treasure02.lua, treasure05.lua), so these quests are done when the
// group sets out for it.
constexpr std::int32_t kQuest2Flag = 385, kQuest5Flag = 388;

// The stages whose scripts set those flags without a fight: the title's
// gameStart.lua restores them from the chosen difficulty's copies, and the
// developers' stage has switches for them.
bool restores_story(std::string_view stage) { return starts_with_folded(stage, "stagis10") || starts_with_folded(stage, "stag0000"); }

} // namespace

const char* port_event_name(PortEvent::Kind kind) {
    switch (kind) {
    case PortEvent::Kind::boss_defeated: return "boss_defeated";
    case PortEvent::Kind::enemy_defeated: return "enemy_defeated";
    case PortEvent::Kind::level_up: return "level_up";
    case PortEvent::Kind::digivolution: return "digivolution";
    case PortEvent::Kind::form_reached: return "form_reached";
    case PortEvent::Kind::technique: return "technique";
    case PortEvent::Kind::card: return "card";
    case PortEvent::Kind::quest_done: return "quest_done";
    case PortEvent::Kind::player_defeated: return "player_defeated";
    case PortEvent::Kind::gear_restored: return "gear_restored";
    case PortEvent::Kind::bits_earned: return "bits_earned";
    case PortEvent::Kind::bits_stowed: return "bits_stowed";
    case PortEvent::Kind::option_changed: return "option_changed";
    case PortEvent::Kind::save_keeper: return "save_keeper";
    case PortEvent::Kind::exp_earned: return "exp_earned";
    case PortEvent::Kind::practice_damage: return "practice_damage";
    case PortEvent::Kind::ride_skipped: return "ride_skipped";
    case PortEvent::Kind::pickup_banked: return "pickup_banked";
    case PortEvent::Kind::pickup_refused: return "pickup_refused";
    case PortEvent::Kind::critical_hit: return "critical_hit";
    case PortEvent::Kind::story_flag: return "story_flag";
    case PortEvent::Kind::new_character: return "new_character";
    case PortEvent::Kind::card_written: return "card_written";
    case PortEvent::Kind::character_called: return "character_called";
    case PortEvent::Kind::xdata_bonus: return "xdata_bonus";
    case PortEvent::Kind::weapon_fused: return "weapon_fused";
    case PortEvent::Kind::loot_opened: return "loot_opened";
    case PortEvent::Kind::weapon_switched: return "weapon_switched";
    case PortEvent::Kind::damage_dealt: return "damage_dealt";
    case PortEvent::Kind::extra_form_unlocked: return "extra_form_unlocked";
    }
    return "?";
}

bool port_enemy(std::string_view model) { return (model.starts_with("e_") || model.starts_with("f_")) && model != "f_bit"; }

void port_flag_changed(Engine& engine, std::int32_t flag, int before, int after) {
    if (!engine.port_events_enabled() || engine.timed_run().finals()) return;
    // A dungeon boss's death script sets its flags only on the run that ends
    // the fight: not while the group of a multi-part boss still stands
    // (dng308b3 ded_e_mecha4.lua counts g_bossRest down first) and not when
    // every joined player is down (the HP sum test at its start returns).
    if (auto& scripts = engine.port_boss_scripts(); after != 0 && !scripts.empty() && !scripts.back().empty()) {
        engine.port_event({PortEvent::Kind::boss_defeated, -1, difficulty(engine), 0, scripts.back()});
        scripts.back().clear();
    }
    // Weekly dungeons count ordinary defeats. Their quest flags are
    // temporary, so none may grant a story or board-quest achievement.
    if (engine.timed_run().active()) return;
    if (before != after) engine.port_event({PortEvent::Kind::story_flag, -1, flag, after, {}});
    if (after != 0)
        for (const auto& [boss_flag, key] : kBossFlags)
            if (flag == boss_flag && !restores_story(engine.stage_name()))
                engine.port_event({PortEvent::Kind::boss_defeated, -1, difficulty(engine), before != 0 ? 1 : 0, key});
    if (before != 0 || after == 0) return;
    // Quest goals: the lobby's questNN.lua clears 384..389 when quest 1..6
    // is taken (and sets 376..381 for it); the quest dungeon sets its own
    // flag when the goal is reached (dngq1b2e ded_e_mammos 384, dngq3b1e
    // matz01 386, dngq4b2e/h/v ded_e_anomalo 387, dngq6b01 matz15/16 389).
    // The lobby's treasureNN.lua sets them too, so only the dungeons count.
    // Quests 2 and 5 set theirs long before they end (port_stage_left).
    // Quests 7 and 8 have one flag per difficulty (dngq7b2e ded_e_tonogeko
    // 447 / 449 / 451, dngq8b3e/h/v ded_e_ldknight 448 / 450 / 452).
    if (flag >= 384 && flag <= 389 && flag != kQuest2Flag && flag != kQuest5Flag && starts_with_folded(engine.stage_name(), "dngq"))
        engine.port_event({PortEvent::Kind::quest_done, -1, flag - 383, difficulty(engine), {}});
    if (flag >= 447 && flag <= 452) {
        const int quest = (flag - 447) % 2 == 0 ? 7 : 8;
        engine.port_event({PortEvent::Kind::quest_done, -1, quest, (flag - 447) / 2, {}});
    } else if (flag == story::ultimate_script_flag(451) || flag == story::ultimate_script_flag(452)) {
        engine.port_event({PortEvent::Kind::quest_done, -1, flag == story::ultimate_script_flag(451) ? 7 : 8, 3, {}});
    }
}

void port_stage_left(Engine& engine, std::string_view target) {
    // (Not presenting: a request waits already, the group left before.)
    if (!engine.port_events_enabled() || !engine.presenting() || !starts_with_folded(target, "stagml")) return;
    const auto done = [&](std::int32_t flag, int quest, std::string_view dungeon) {
        if (engine.flag_on(flag) && starts_with_folded(engine.stage_name(), dungeon))
            engine.port_event({PortEvent::Kind::quest_done, -1, quest, difficulty(engine), {}});
    };
    done(kQuest2Flag, 2, "dngq2");
    done(kQuest5Flag, 5, "dngq5");
}

bool port_script_started(Engine& engine, std::string_view name) {
    if (!engine.port_events_enabled() || !starts_with_folded(name, "ded_e_")) return false;
    // The dungeon bosses' death scripts (ded_e_<key>.lua): the boss counts
    // once the run sets a flag (port_flag_changed).
    std::string key(name.substr(6));
    if (key.size() > 4 && key.compare(key.size() - 4, 4, ".lua") == 0) key.resize(key.size() - 4);
    engine.port_boss_scripts().push_back(std::move(key));
    return true;
}

void port_script_finished(Engine& engine) {
    if (auto& scripts = engine.port_boss_scripts(); !scripts.empty()) scripts.pop_back();
}

} // namespace dw4::engine
