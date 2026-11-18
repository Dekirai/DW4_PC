#pragma once

// Data Overflow (docs/SURVIVAL.md): the rules of a survival run's engine.
//
// A run lives in an Engine of its own. The host makes that engine and hands
// it an OverflowRules (Engine::set_overflow_rules) before its first
// request_stage; the director drives the run through the Director interface
// below. Every engine hook of SURVIVAL.md 13.4 acts only while the engine
// has rules: with the pointer null (every story, test, replay and online
// engine) each hook is one untaken branch, so det.sh, the r25c campaign
// reference and every save state stay as they are. The rules are no state of
// the original game: they are in no snapshot and not in the fingerprint.
//
// The hooks (SURVIVAL.md 13.4) and where they act:
//   H2  donors          Engine loader state 3: the run's explicit family list
//                       (Engine::load_overflow_donors, DonorRequest)
//   H3  exits           Engine::request_stage (only the director's own field
//                       change passes), the soft reset (soft_reset_allowed),
//                       the console reset (set_reset_enabled) and the game
//                       over script end_g_000bcaps.lua: the director gets
//                       Director::run_end instead
//   H4  rule values     lua_host BLTisHitCheck / BLTgetDamageValue /
//                       BLPgetDamageValue; combat skill_up, recalc_player
//                       (NEXTEXP), experience_up, apply_level_ups; items
//                       pickup radius; model_ctrl MOVE (the walk speed)
//   H5  notifications   next to the observe-only port events: enemy
//                       defeated, level up, player defeated, item taken
//   H6  port hitbox     ModelCtrlManager::port_hitbox: an Art's boxes on the
//                       player for their frames, aimed, without a sequence
//   H8  run player      recalc_player's technique level lock; digivolve()
//   H9  director step   the end of every simulated Engine::step
//   H10 native scripts  Engine::run_script asks script() first: the player
//                       hit script hit_p_<form>.lua (the run's player hit
//                       rule, 4.8), the Violet Ring's first.lua (the native
//                       field start) and end_g_000bcaps.lua
//
// Everything here is deterministic: no host clock, no draw of its own (the
// engine's hit, crit and damage rolls still use the system generator).

#include "dw4/engine/managers.hpp"
#include "dw4/engine/math.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dw4::engine {

class Engine;
struct ModelScriptContext;

namespace overflow {

// What the native scripts do (T10): `original` answers hit_p_<form>.lua
// exactly as the script does and leaves every other hook inert (the T10
// comparison against the original scripts); `run` is the run's rules.
enum class RuleSet : std::uint8_t { original, run };

// What an enemy is to the run (the director marks it when it generates it).
enum class EnemyClass : std::uint8_t { normal, corrupted, guardian };

// Why a run engine wants to end (H3); the director decides what follows.
enum class EndReason : std::uint8_t {
    stage_exit,      // a stage change the director did not ask for (a gate, the return gate matz01, a gate disc)
    game_over,       // end_g_000bcaps.lua: no live player left (the original's game over)
    player_defeated, // the player hit rule saw 0 HP and the director did not revive the Digimon
};
struct RunEnd {
    EndReason reason{};
    std::string target; // stage_exit: the stage that was asked for
};

// One damaging (or missed) enemy hit on the player under the run's rules
// (Director::player_hit; the run log of 13.5).
struct HitTaken {
    int slot{};
    std::string shooter;  // the attacking model (its family)
    int shooter_index = -1;
    int kind{};           // the bullet kind (7xxxx: the eneatk row is kind % 10000)
    EnemyClass enemy{};
    int raw{};            // the damage before the run's damage-taken rule
    int damage{};         // what the player lost
    bool clamped{};       // the 35 % safety clamp cut it (logged; Normal must never)
    bool guarded{};       // classic buttons: a guarded hit at half damage
    bool missed{};        // a core's BOUGYORITSU or the evasion: no damage
    int hp_after{}, max_hp{};
    // The poison the hit left (the run's poison rule, PlayerHit): a 2 s tick
    // of this many HP, this many times (0: none).
    int poison_tick{}, poison_ticks{};
};

// H2: what the run engine loads beside its arena (after boot.lua, before the
// infos register). All of it may come from any stage, the boss arenas
// included; there is no family limit.
struct DonorRequest {
    // Regular enemy families (the randomizer's family table names each
    // family's donor stage member): their six infos, the action starters and
    // effects aimed at them, their scripts without ded_*.lua, their SE banks.
    std::vector<std::string> families;
    // Further families from a named donor: {family, donor}, the donor a
    // stage ("dng101b2": its main member) or a separate package of a stage
    // ("stag0202/separate/e_skulgrey.igb", read like boot.lua's common
    // files). Never with their ded_*.lua (no story flag, scene or door).
    std::vector<std::pair<std::string, std::string>> guardians;
    // Stream entries (BGM, jingles) of other stages, by name: {stage, names}
    // from that stage's sound list (its /s member).
    std::vector<std::pair<std::string, std::vector<std::string>>> streams;
    bool empty() const { return families.empty() && guardians.empty() && streams.empty(); }
};

class OverflowRules;

// The director's side of the hooks (lane C: OverflowDirector). Every call
// comes from inside a step of the run engine, so a director may send and
// post messages (in a Messenger::PortOnly scope) and change the rules'
// values. Default implementations do nothing.
class Director {
public:
    virtual ~Director() = default;
    // H9: once per simulated step, after the managers.
    virtual void step(Engine& engine) { (void)engine; }
    // H10: the native field start ran the arena's own lines (the stage setup
    // of its first.lua without the boss); the director adds the run's own:
    // the phase music, its spawns, paused mats, stopped generators.
    virtual void field_started(Engine& engine) { (void)engine; }
    // H3: the engine wanted to end the run (once per run; see
    // OverflowRules::ended). Nothing has left the stage: the director shows
    // its Game Over picture, the results, or moves on.
    virtual void run_end(Engine& engine, const RunEnd& end) { (void)engine; (void)end; }
    // 4.8 defeat: the player reached 0 HP. True when the director revived it
    // (Raise: it set the HP and the MUTEKI itself); false ends the run.
    virtual bool revive(Engine& engine, int slot) { (void)engine; (void)slot; return false; }
    // H4 skill rule: a skill changed by a hit (before RECALCPLAYER). The
    // ladder re-equips here (equip_strongest_weapon among the forged
    // families); the rules then recalc, store and decide the panel.
    virtual void skill_changed(Engine& engine, int slot, int skill, int before, int after) {
        (void)engine; (void)slot; (void)skill; (void)before; (void)after;
    }
    // H5 notifications (deterministic, independent of the port events).
    virtual void enemy_defeated(Engine& engine, int killer, int record, std::string_view family, int index) {
        (void)engine; (void)killer; (void)record; (void)family; (void)index;
    }
    virtual void level_up(Engine& engine, int slot, int level) { (void)engine; (void)slot; (void)level; }
    virtual void item_taken(Engine& engine, int slot, int table, int record) { (void)engine; (void)slot; (void)table; (void)record; }
    virtual void player_hit(Engine& engine, const HitTaken& hit) { (void)engine; (void)hit; }
    // H4: the run's damage dealt to an enemy (after the run's factors):
    // `source` is the port hitbox tag (> 0, an Art) or -(bullet kind).
    virtual void damage_dealt(Engine& engine, std::string_view family, int index, std::int32_t source, int damage) {
        (void)engine; (void)family; (void)index; (void)source; (void)damage;
    }
};

// Skill columns of GameSystem::Stats::skill (shinka BASE_SKILL, pcTech SKILL):
// 0 Blunt, 1 Slash, 2 Stab, 3 Bash, 4 Shot, 5 Crush, then the technique groups.
constexpr int kBlastSkill = 6, kHealSkill = 7, kForceSkill = 8;

// The run's NEXTEXP (4.5): the EXP that reaches level + 1, the sum over the
// levels l = 1..level of base + linear (l - 1) + square (l - 1)^2 (initial
// 80 / 50 / 6: 80 for level 2, about 1,000 for level 10 to 11).
int run_next_exp(int level, int base, int linear, int square);
// The run's technique level lock (H8, 6.4): ceil(lock * num / den).
int run_technique_level(int lock, int num, int den);
// The level-up rule (4.5): the new maximum times the old fraction plus
// `heal` of the new maximum (a full bar stays full), at most the maximum.
int run_level_hp(int old_value, int old_max, int new_max, double heal);
// The run's poison (4.8, OverflowRules::PlayerHit): DW4's tick (MaxHP x the
// attack's KOUKARANK / 100) times `factor` (the damage-taken rule's time,
// tier, Corrupted and family factors), at least 1; DW4's tick count (the
// SETPOISON time / 120 + 1) at most `max_ticks`, and the poisoning's total
// (tick x ticks) at most `share` of MaxHP. {0, 0} for no poison.
struct RunPoison {
    int tick{}, ticks{};
};
RunPoison run_poison(int tick, int ticks, int max_hp, double factor, int max_ticks, double share);

class OverflowRules {
public:
    explicit OverflowRules(RuleSet set = RuleSet::run) : rule_set(set) {}
    virtual ~OverflowRules() = default;
    OverflowRules(const OverflowRules&) = delete;
    OverflowRules& operator=(const OverflowRules&) = delete;

    RuleSet rule_set;
    bool run() const { return rule_set == RuleSet::run; }
    // Not owned: the host keeps the director alive while the engine lives.
    Director* director = nullptr;

    // ---- Values (SURVIVAL.md's initial values; the director changes them
    // as the run goes: the time factor every minute, caps by its offers).
    struct Damage {
        // Dealt (player to enemy, BLTgetDamageValue after the original formula).
        float art_factor = 2.5f;                    // every port hitbox (an Art, 6.3)
        std::map<std::int32_t, float> tag_factor;   // per port hitbox tag, on top of art_factor
        std::map<std::int32_t, float> technique_factor; // per pcTech family (bullet kind % 1000)
        std::array<float, 4> element_factor{1, 1, 1, 1}; // fire, ice, thunder, dark (the form's element: 1.15)
        // The Plug Lab's Strength (SURVIVAL.md 8.2, round DO balance): on every
        // hit the player deals (the host sets it: 1 + 4 % a step; 1: none).
        float lab_factor = 1.0f;
        // On every player hit on a Guardian (the director sets it at each
        // Guardian's entry: the run form's form_finale for the finale, else 1).
        float guardian_dealt = 1.0f;
        float other_factor = 1.0f;                  // every other player hit (the classic A combo)
        bool arts_always_hit = true;                // BLTisHitCheck for port boxes
        // Taken (enemy to player, BLPgetDamageValue).
        float taken_factor = 1.0f;                  // time x tier (1 + 0.04 x minutes, Hard 1.2, ...)
        float corrupted_factor = 1.5f;
        std::map<std::string, float, std::less<>> family_factor; // a family's own damage factor (14.3; the director's table)
        float hit_clamp = 0.35f;                    // a non-Guardian hit takes at most this share of MaxHP
        float guardian_clamp = 0.0f;                // ... and a Guardian's this share (0: none; the director: 0.30)
        float drain_cap = 0.02f;                    // HPDRAIN (the Drain Ram) returns at most this share of MaxHP a second (4.8; 0: DW4's)
        // A hit from an attacker within near_distance (its body, a swing:
        // the player could have walked away) and one from farther (a shot)
        // weigh their own factors; the poison a hit leaves goes with it
        // (the balance round of 05.11: the director sets them by the time).
        float near_factor = 1.0f, far_factor = 1.0f, near_distance = 15.0f;
        // The late soft defence (SURVIVAL.md 4.8, round DO balance): a
        // non-Guardian hit sees the player's DEF, SPI and evasion pulled
        // towards the run form's own values by `soft` (beta, 0: off; the
        // director sets it and the references every second). soften().
        float soft = 0.0f;
        int soft_def = 0, soft_spi = 0, soft_dex = 0; // M0, S0, X0 (the form's DEF, SPI, DEX x 101 / 100)
    } damage;
    struct Levels {
        bool run_curve = true;                      // NEXTEXP of run_next_exp instead of DW4's
        int curve_base = 80, curve_linear = 50, curve_square = 6;
        // The EXP factor of a defeat: the director sets Tuning::exp_factor
        // (the balance round of 05.11: x 1.35 on Normal); a tier's own EXP
        // factor (SURVIVAL.md 4.3: Hard x 1.5, Very Hard x 2) is not built
        // yet and would go on top of it, not replace it.
        float exp_factor = 1.0f;
        bool keep_fractions = true;                 // no refill on a level-up (4.5)
        double level_heal = 0.03;                   // ... but this share of the new MaxHP
        int tech_lock_num = 2, tech_lock_den = 3;   // TECHn_LEVEL x 2/3, rounded up
    } levels;
    struct Skills {
        bool run_rule = true;                       // the skill rule of 6.2 instead of P2ESKILLUP's rolls
        int art_gain = 1, crit_gain = 1;            // per weapon (Art) hit, x the form's GROW / 100
        int blast_gain = 2;                         // per blast technique hit
        int support_gain = 12;                      // per heal or force cast (its hit on the player)
        // The run's caps (the class cap from Forge, the group caps from
        // Train); a skill at its cap stops.
        std::array<int, 9> cap{300, 300, 300, 300, 300, 300, 300, 300, 300};
        int panel_gap = 30;                         // at most one SQ_TECUP panel in this many frames
    } skills;
    struct PlayerHit {
        int muteki = 50;                            // frames after every damaging hit (4.8)
        int status_cap = 30;                        // stun / sleep / bind of normal enemies, frames
        int guard_percent = 50;                     // classic buttons: a guarded hit's share
        float heal_cap = 0.20f;                     // a heal technique restores at most this share of MaxHP (6.4)
        // A normal or Corrupted enemy's poison: its ticks go through the
        // damage-taken rule (run_poison), at most poison_ticks of them and
        // poison_share of MaxHP in all, and a tick never takes the player's
        // last HP (DW4's poison never takes an enemy's; a run's defeat is
        // the hit rule's, where Raise can answer it). A Guardian's poison
        // is the original's.
        int poison_ticks = 5;
        float poison_share = 0.10f;
        bool poison_keeps_one = true;
    } player_hit;
    float pickup_radius = 8.0f;                     // instant pickups (items.cpp: the original's 8)
    float walk_factor = 1.0f;                       // the player's walk speed (Boost, traits)
    // The native field start opens the HUD after this many frames (the
    // original's first.lua waits 520 for the boss intro).
    int hud_delay = 30;
    DonorRequest donors;                            // H2, read at every stage load

    // ---- Enemy classes: the director marks Corrupted enemies and Guardians
    // when it generates them (normal is the default; a GENERATE of the same
    // RAM again should mark it again).
    void set_enemy_class(std::string_view family, int index, EnemyClass value);
    EnemyClass enemy_class(std::string_view family, int index) const;

    // ---- H3. The director's own stage change (the field change of 4.1,
    // O3): with the host's first request (the arena) the only
    // request_stage a run engine takes.
    void field_change(Engine& engine, std::string stage);
    // Engine::request_stage: true when the change may go on.
    bool stage_request(Engine& engine, std::string_view stage);
    // Reports the end to the director once; later ends are dropped until
    // reset_end() (a revived or continued run).
    void end_run(Engine& engine, RunEnd end);
    const std::optional<RunEnd>& ended() const { return ended_; }
    void reset_end() { ended_.reset(); }

    // ---- H4 (called by the engine; inert under the original rule set).
    bool always_hits(const ModelScriptContext& context) const;
    int dealt(Engine& engine, const ModelScriptContext& context, int damage, int attribute);
    int taken(Engine& engine, const ModelScriptContext& context, int slot, int max_hp, int damage);
    // The poison of an enemy hit under the run's rule (run_poison with the
    // damage-taken rule's factors of the hit's shooter); a Guardian's stays
    // DW4's {tick, ticks}.
    RunPoison poison(const ModelScriptContext& context, int max_hp, int tick, int ticks) const;
    // The late soft defence (SURVIVAL.md 4.8): the stats an enemy hit on the
    // player is checked and computed against (lua_host's BLPisHitCheck and
    // BLPgetDamageValue, before fight::enemy_hits / enemy_damage). The
    // original `stats` (the same object) while damage.soft <= 0 or for a
    // Guardian's hit (the finale's too); else a copy in which a value above
    // its reference r times the form's own counts as reference x r^(1-beta):
    //   mamori' = max(1, lround(mamori^(1-beta) x M0^beta))   (mamori > M0 > 0)
    //   seishin' alike with S0
    //   subayasa' = max(1, lround(subayasa x (X0 / D)^beta)),  D = subayasa x (kaihiritsu + 100) / 100 > X0 > 0
    // so a hit grows by r^beta and an evasion's hit chance by r^beta; a
    // value at or under its reference stays. Type 2 damage, BOUGYORITSU,
    // the resistances and poison stay as they are.
    const GameSystem::Stats& soften(const ModelScriptContext& context, const GameSystem::Stats& stats);
    int next_exp(int level) const;
    int exp_gain(int exp) const;
    // apply_level_ups after the levels: the run's HP / MP instead of the refill.
    void level_up(Engine& engine, int slot, int old_hp, int old_max_hp, int old_mp, int old_max_mp);
    // P2ESKILLUP replaced (true: handled).
    bool skill_up(Engine& engine, int slot, int kind, int critical);
    int technique_level(int lock) const;
    // The skill up panel (i_getitempnl01 SQ_TECUP) over the player under the
    // panel gap: every SQ_TECUP of the run goes through it (the skill ups,
    // the train offers, the chips' ¶ Data power-ups; round O1b lane E).
    // false: inside the gap, left out (tally.panels_skipped).
    bool show_panel(Engine& engine, int slot, const std::string& digimon);
    // HPDRAIN's heal of a weapon hit under the run's cap (damage.drain_cap of
    // the slot's MaxHP a second, 60 steps; SURVIVAL.md 4.8): the HP to give.
    int drain(Engine& engine, int slot, int heal);
    // The force buffs on the players (Speed, Resist, Pwr Up: support_magic's
    // SETSPEEDUP / SETREFRACT / SETPOWERUP) may last at most buff_steps +
    // rank x buff_rank_steps frames in a run (SURVIVAL.md 6.4's 6-10 s by
    // rank: buff_steps 360, buff_rank_steps 60). Off (0: DW4's TIME of 30-54 s,
    // plus the caster's INT for Speed and Pwr Up): round O1b lane E measured
    // 6-10 s and 10-14 s and the kite bot's Agumon fell at 16-22 minutes
    // (docs/ROUND_O1B_E_NOTES.md 12); the director's Pwr Up cooldown (60 s)
    // is the lever instead. Request key buff=STEPS,RANK_STEPS.
    int buff_steps = 0, buff_rank_steps = 60;
    std::set<int> buff_kept; // pcTech base rows that keep DW4's time (a balance pass)
    int buff_time(int family, int rank, int time) const;

    // ---- H5 (forwarded to the director).
    void enemy_defeated(Engine& engine, int killer, int record, std::string_view family, int index);
    void level_reached(Engine& engine, int slot, int level);
    void item_taken(Engine& engine, int slot, int table, int record);

    // ---- H9.
    void step(Engine& engine);
    // ---- H10: true when the script was answered natively.
    bool script(Engine& engine, std::string_view name);

    // ---- The run's tallies (the run log of 13.5; never read by the engine).
    struct Tally {
        std::uint64_t steps{};             // run engine steps seen by step()
        std::uint64_t no_control_steps{};  // steps without control (4.8: <= 5 %)
        int hits_taken{}, misses{}, clamps{}, guardian_clamps{}; // (guardian_clamps: guardian_clamp, not 14.2's clamp)
        double highest_hit_share{};        // of MaxHP, non-Guardians
        int panels{};                      // SQ_TECUP panels shown
        int panels_skipped{};              // panels the 30-frame gap or "nothing visible" left out
        std::int64_t drain_given{}, drain_capped{}; // HPDRAIN HP given / left out by the run's cap
        // Damage dealt by source: a port hitbox tag (> 0) or -(bullet kind)
        // of every other player hit (techniques: -(4xxxx)).
        std::map<std::int32_t, std::int64_t> dealt_by;
        // The skill points kept below one (the GROW fractions of 6.2).
        std::array<double, 9> skill_rest{};
    } tally;

    // The frame the last SQ_TECUP panel showed (-1 none).
    std::int64_t last_panel_frame = -1;
    // The Drain Ram's cap per slot: the second (engine frame / 60) and the HP given in it.
    std::array<std::int64_t, 4> drain_second{-1, -1, -1, -1};
    std::array<int, 4> drain_second_hp{};
    // The last damage-taken rule's result (taken()): the player hit handler
    // reports it with the hit (HitTaken).
    struct LastTaken {
        int raw{};
        bool clamped{};          // 14.2's hit clamp (non-Guardians only)
        bool guardian_clamped{}; // a Guardian's hit at guardian_clamp
        double range = 1.0; // the hit's near or far factor (its poison's too)
    } last_taken;

private:
    GameSystem::Stats soft_stats_; // soften()'s copy
    std::map<std::pair<std::string, int>, EnemyClass, std::less<>> classes_;
    std::optional<RunEnd> ended_;
    std::string allowed_stage_;
    bool first_taken_{};
};

// H8 / 4.1 (O3): the run's digivolution. The run's level, EXP, skills and
// UPCNT go into the new form's BASE row, then BASE2CURRENT and RECALCPLAYER;
// HP and MP keep their fractions. The model change itself is a stage load
// (the field change), so call it before OverflowRules::field_change.
void digivolve(Engine& engine, int slot, int species);

// H10 natives (player_hit.cpp, field_start.cpp): exposed for the T10 tests.
// The player hit script of every form (one script in every stage, SURVIVAL.md
// 4.8); with `rules` under RuleSet::original it does exactly what the
// script does.
void native_player_hit(Engine& engine, OverflowRules& rules);
// The native field start of an arena (its first.lua without the boss lines);
// false when the stage has none.
bool native_field_start(Engine& engine, OverflowRules& rules);
// The stages with a native field start.
bool has_native_field_start(std::string_view stage);

// Helpers for the director (lane C).
// Whether a world point is in the picture of the frame's game camera (the
// box camera; docs/SURVIVAL_O1A.md S3): inside the projection's x range
// times `widen` (1 for 4:3, 4/3 for the 16:9 picture) and its y range, in
// front of the camera. Reads the camera only (no state changes).
bool on_screen(Engine& engine, const Vec3f& point, float widen = 4.0f / 3.0f);
// The MP a technique costs in a run (4.8, the user's answer 3): the heal
// group (pcTech SKILL 7: Heal Lt, Aura, Cure Lt / Cure, Raise) pcTech MP / 8,
// every other technique nothing.
int technique_mp_cost(Engine& engine, int technique_row);

} // namespace overflow
} // namespace dw4::engine
