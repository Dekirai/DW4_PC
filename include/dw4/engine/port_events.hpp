#pragma once

// Observe-only engine events for the PC host (achievements, presence): what
// happened in a step, reported from a few hooks in the reconstructed game
// logic. The engine collects them only while a host asks for them
// (Engine::set_port_events); collecting never changes the simulation, and
// the list is neither part of Engine::fingerprint() nor of a StageSnapshot,
// so save states, lockstep sessions and the Dolphin comparisons are the same
// with and without a host reading them.
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace dw4::engine {

class Engine;

struct PortEvent {
    enum class Kind : std::uint8_t {
        // A boss fell. text: the boss key (the dungeon bosses' ded_e_<key>.lua
        // death scripts: blosso, mammos, skulgrey, anomalo, tonogeko, mecha4,
        // diabolo, mecha5, ldknight, reported when the script sets its first
        // flag; the boss stages' defeat flags: apocaly 67, belvam 68, luce 69,
        // devl3 70). value: the difficulty; extra: 1 when a boss stage's flag
        // was set already (the boss fell in this story before, or it was hit
        // again while it falls).
        boss_defeated,
        // An enemy fell to a hit (BLTcalcEXPUp). slot: the defeating player
        // (-1 none), value: its enemy record, extra: 1 for a crowned enemy,
        // text: its model (e_nume, ...).
        enemy_defeated,
        // slot reached the level in value.
        level_up,
        // slot became the species in value (the Digi-Lab's change; extra: the
        // species before).
        digivolution,
        // slot reached the species in value for the first time (SETSHINKA).
        form_reached,
        // slot can now use the pcTech row in value (a new technique or a
        // higher rank of one; extra: the rank 0..4).
        technique,
        // Player 1's card list got the card in value (extra: the booster
        // card's RARE value, 0 for a script's card).
        card,
        // A quest's goal was reached: value 1..8, extra: the difficulty.
        // Quests 2 and 5 have none that ends them: they are done when the
        // group sets out for the town (port_stage_left).
        quest_done,
        // slot was defeated (its bit capsule is left behind).
        player_defeated,
        // slot's A press on its item found the folder full, so the item stays
        // lying (pick_item: 9 of that disk, or 36 devices; the original says
        // nothing). value: 0 the Disk Folder, 1 the Device Folder; extra: the
        // item's record; text: its table (conItem, weapon, armor1, ...). The
        // host's full-folder notice (src/game/folder_notice.hpp) reads it.
        pickup_refused,
        // slot's hit was critical (BLTisCritical).
        critical_hit,
        // A stage script changed a story flag (FLGset): value the flag,
        // extra the new value.
        story_flag,
        // The character select made a new character for slot (a new game;
        // value: its UNIQUE as int32). The randomizer binds only new games.
        new_character,
        // A memory card write of slot's save panel finished (docs/SEAMLESS.md
        // 7.5, the online character's upload): value the card (0 = A, 1 = B),
        // extra the box the character went into (0..3; -1 for a FILEMAKE,
        // which only makes the empty file). Only successful writes.
        card_written,
        // The character select called slot's character from a card box
        // ("Call Digimon"; value: its UNIQUE as int32, extra: the box). The
        // online character (docs/SEAMLESS.md 9) decides at the Game Start
        // whether the game is a new character (new_character) or a called one.
        character_called,
        // slot picked up X-Data that an event's rate raised (online only,
        // OnlineRules::bonus): value the amount it got, extra the amount the
        // item's picture shows. The host's notice (src/game/event_notice.hpp).
        xdata_bonus,
        // slot fused five weapons (fusion_apply): value the result's weapon
        // record, extra its +N.
        weapon_fused,
        // slot opened a loot box (loot_open): value the box's number (0 for
        // the first), extra the word shown (LootLuck: 0 Normal .. 3 Super!).
        loot_opened,
        // slot pressed the D-pad for another weapon outside a panel: value 1
        // the next, -1 the previous; extra: 1 changed, 0 refused (no other
        // usable weapon). The host's weapon window (src/game/hud_weapon_window.hpp).
        weapon_switched,
        // slot's hit took HP from an enemy (MDLaddHp of a hit script whose
        // shooter is a player). value: the HP it really lost (before minus
        // after), extra: the number shown (what the script asked for, which
        // may be more than it had left), last: this hit brought its HP from
        // above 0 to 0, text: its model (e_nume, ...). Only the enemies that
        // port_enemy names, none that /spawn made; nothing for poison, which
        // has no owner. The results after a boss (src/game/run_tracker.hpp).
        damage_dealt,
        // slot has the additional form for the first time (offline and LAN: its
        // own story has finished Normal): at the load of a save without her
        // progress, when the story ends or on a legacy stage load. value: its
        // UNIQUE as int32. The host's notice (src/game/form_notice.hpp).
        extra_form_unlocked,
        // Net wallet credit from a pickup, reward or sale. Transfers do not count.
        gear_restored, // value: number of missing pieces, extra: form
        bits_earned,
        pickup_banked, // value: bank count, text: item name
        bits_stowed,   // value: amount put away on departure
        // A on a local option. slot: player (-1 at the title), value:
        // game_options::Key, extra: step. The host alone owns the values.
        option_changed,
        // A at the Save Keeper in the online lobby. No card write requested.
        save_keeper,
        // Local combat meter only. The actual award after the party split,
        // equipment and event rates. Never infer EXP from a level or save edit.
        exp_earned,
        // As damage_dealt for a staff spawn. Keep this out of boss results.
        practice_damage,
        // A successful repeat-ride shortcut. value: only the unplayed
        // portion of the route, in fields. Shared by all local riders.
        ride_skipped,
    };
    Kind kind{};
    std::int32_t slot = -1;
    std::int32_t value{};
    std::int32_t extra{};
    std::string text;
    bool last = false; // damage_dealt only
};

const char* port_event_name(PortEvent::Kind kind);

// NEXTSTAGE can depart only once. The barrier save sees this same event
// just before the host drains it for the confirmed step's achievements.
inline int skipped_ride_fields(std::span<const PortEvent> events) {
    for (const auto& event : events)
        if (event.kind == PortEvent::Kind::ride_skipped && event.value > 0) return event.value;
    return 0;
}

// Whether a model of the category ENEMY is one of the game's enemies: turrets,
// towers, levers and walls (g_, x_) and the bits round Apokarimon are of that
// category too, but lose a fixed 50 a hit, show no number and give no EXP.
bool port_enemy(std::string_view model);

// FLGset set flag from `before` to `after` (called for every FLGset): a
// running boss death script's boss, a boss stage's defeat flag set (also when
// it was set already), and on a change the story flag event and, on a rising
// edge, the quests' goals.
void port_flag_changed(Engine& engine, std::int32_t flag, int before, int after);
// NEXTSTAGE names the next stage (called before the request, so the engine
// still stands in the old one): the end of quests 2 and 5.
void port_stage_left(Engine& engine, std::string_view target);
// A script starts (Engine::run_script): true for a dungeon boss's death
// script, which port_script_finished must close when the run ends.
bool port_script_started(Engine& engine, std::string_view name);
void port_script_finished(Engine& engine);

} // namespace dw4::engine
