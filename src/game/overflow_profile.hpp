#pragma once

// Data Overflow's meta file (docs/SURVIVAL.md 8, round O1b lane F):
// saves/overflow.dat beside the program, never the story save.
//
// What it keeps: whether the NPC's intro was seen, the Sim Bits (8.1), the
// Plug Lab's steps per form (8.2), the starting loadout per form (8.3), the
// Data Records (8.4) with their dates, per-form bests and the totals the
// records are checked against. What a record opens is derived from the
// records, never stored twice.
//
// The file is text (8.5), one fact per line, "end" as its last line. Unknown
// lines (a later version's) are kept and written back as they were, so an
// older program never drops a newer one's data (a known kind of line in a
// later version's shape as "keep <version> <line>" under this version's
// header, which would otherwise read it as damage). A file that is not complete
// (no header, no "end": a damaged or cut file) is never trusted over the
// backup: load() takes overflow.dat, else overflow.dat.bak, else what the
// damaged file still holds, else a new profile; a damaged file is kept as
// overflow.dat.damaged before the next write replaces it. Writes go through
// dw4::save::write_file_atomic (temporary file, flushed, read back, renamed;
// the previous file becomes the .bak only when it is complete).
//
// Nothing here needs a window or an engine: the lobby screens (lane D) read
// the profile and call the store's writes, the run driver turns a run into
// RunConfig values (apply_meta) and records its end (record_run).

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace dw4::engine {
class Engine;
}

namespace dw4::game::overflow {

struct RunRequest; // overflow_run.hpp

// The file's version (the header "DW4OVERFLOW <n>"). A file of a later
// version is read as far as this one understands it; its unknown lines stay.
inline constexpr int kProfileVersion = 1;
// The economy a file's Sim Bits were earned under (its line "economy <n>";
// a file without it: 1, main a304d6c9 and before, 5 % of the defeats at
// DW4's level band). A new profile is 2 (the economy below); a write keeps
// the number the file had (an old file stays 1 until the player answers the
// recount, a later build's number stays), so the recount's question
// (recount_bits, docs/ROUND_DO_BALANCE_NOTES.md option B) still sees it.
inline constexpr int kEconomyVersion = 2;

// ---------------------------------------------------------------------------
// The Plug Lab (8.2)
// ---------------------------------------------------------------------------
// Seven stats per form, 10 steps each; step n costs 100 x n Sim Bits (a stat
// 5,500, a form 38,500); no refund. What a step does (round DO balance,
// docs/ROUND_DO_BALANCE_NOTES.md 3.2; main a304d6c9 gave a flat +5 UPCNT,
// which a single run Plug matched from level 20 on):
//   - MaxHP, MaxMP, Def., Wisdom, Spirit, Speed: +kPlugLabStatPercent % of
//     the form's own value at the run level (the shinka row's GROW and INI,
//     no UPCNT), given as UPCNT at the start and again at every level-up;
//     full +50 %;
//   - Strength: +kPlugLabDamagePercent % on all damage the player deals
//     (OverflowRules::Damage::lab_factor; the form's own STR is a small
//     part of the late STR next to the weapon's); full +40 %.
// kPlugLabPoints stays the unit of the request key plug_lab= (5 x steps by
// UPCNT index) and of the file's steps.
inline constexpr int kPlugLabSteps = 10;
inline constexpr int kPlugLabPoints = 5;
inline constexpr int kPlugLabPrice = 100;
inline constexpr int kPlugLabStatPercent = 5;
inline constexpr int kPlugLabDamagePercent = 4;
// A stat's UPCNT for `steps` steps on the form's own value (own x steps x
// kPlugLabStatPercent / 100, rounded down; 0 for no steps). `percent`: a
// balance pass's own value (the run keys lab_stat= / lab_damage=).
int plug_lab_bonus(int steps, int own_value, int percent = kPlugLabStatPercent);
// The damage factor of `steps` Strength steps (1 + steps x kPlugLabDamagePercent / 100).
double plug_lab_damage(int steps, int percent = kPlugLabDamagePercent);
// The effect of `steps` steps of a stat (UPCNT index) in percent (Strength: of the damage).
int plug_lab_percent(int upcnt, int steps);
// The Plug Lab's stats on a run's player 0 at its run level (the driver at
// the run's start and at every level-up): `given` (UPCNT by index, the
// Plug Lab's so far) is topped up to plug_lab_bonus(steps, own) for MaxHP,
// MaxMP, Def., Wisdom, Spirit and Speed (`own`: the form's values at the
// level without UPCNT, GameSystem::grown_stats; Strength stays 0, it is the
// damage factor), then RECALCPLAYER and the species' store. `first`: full
// HP and MP; else a living player's HP and MP grow by the maxima's delta.
void give_plug_lab(engine::Engine& run, const std::array<int, 7>& steps, std::array<int, 11>& given, bool first,
                   int percent = kPlugLabStatPercent);
// The Plug Lab's stats as UPCNT indices (GameSystem's player.upcnt: 0 MHP,
// 1 MMP, 2 STR, 3 DEF, 4 WIS, 5 SPI, 6 SPD) in the screen's order: Strength,
// Def., MaxHP, MaxMP, Wisdom, Spirit, Speed.
inline constexpr std::array<int, 7> kPlugLabStats = {2, 3, 0, 1, 4, 5, 6};
// The file's key of an UPCNT index ("str", "def", "mhp", "mmp", "wis", "spi",
// "spd"); nullptr for another index.
const char* plug_lab_key(int upcnt);
const char* plug_lab_name(int upcnt); // "Strength", "Def.", ...
// The price of the next step after `steps` (0 when the stat is full).
int plug_lab_price(int steps);

// ---------------------------------------------------------------------------
// The profile
// ---------------------------------------------------------------------------
struct FormStats {
    int runs = 0;
    std::array<int, 3> clears{}; // Normal, Hard, Very Hard
    double best_seconds = 0;     // the longest run (Endless has its own)
    int best_level = 0;
    int best_defeats = 0;
    double best_endless = 0;
    // A later version's keys on this form's line (kept for the write).
    std::vector<std::pair<std::string, std::string>> extra;
};

struct Loadout {
    std::string armor; // a gear key of a Core or a Board (lane E's gear_table), "" none
    std::string chip;  // a gear key of a chip, "" none
    bool operator==(const Loadout&) const = default;
};

struct OverflowProfile {
    int version = kProfileVersion; // the version the file was written with
    int economy = kEconomyVersion; // the economy its Sim Bits were earned under (a file without the line: 1)
    bool seen_intro = false;
    std::int64_t sim_bits = 0;     // the balance (the Plug Lab spends it)
    std::int64_t earned_total = 0; // every Sim Bit ever earned (the Banker record)
    // Plug Lab steps per form and UPCNT index (0-6), 0-10 each.
    std::map<std::string, std::array<int, 7>, std::less<>> plugs;
    std::map<std::string, Loadout, std::less<>> loadouts;
    std::map<std::string, FormStats, std::less<>> forms;
    // Data Records done: key -> the date it was met (yyyymmdd; 1 when unknown).
    std::map<std::string, std::int64_t, std::less<>> records;
    // Totals over every run: defeats, runs, casts, crates, tech_fire,
    // tech_ice, tech_bolt, tech_dark, guardians, clears, seconds.
    std::map<std::string, std::int64_t, std::less<>> totals;
    // The last form and tier picked (the character select starts there).
    std::string last_form = "p_agumon";
    std::string last_tier = "normal";
    // Lines this version does not know, in their order (kept for the write).
    std::vector<std::string> unknown;

    const FormStats* form(std::string_view model) const;
    Loadout loadout(std::string_view model) const;
    int plug_steps(std::string_view model, int upcnt) const; // 0 for an unknown form or stat
    std::int64_t total(std::string_view key) const;
    bool record(std::string_view key) const { return records.count(key) != 0; }

    std::string serialize() const;
    // Empty when the text is not a profile at all (no header). `complete`
    // says whether it ended with "end" (a cut file parses as far as it goes).
    static std::optional<OverflowProfile> parse(std::string_view text, bool* complete = nullptr);
    bool operator==(const OverflowProfile&) const;
};

// A complete profile file: the header and "end" as the last line.
bool complete_profile(std::span<const std::uint8_t> bytes);

// "21:12.4" from seconds and back (the file's best times).
std::string time_text(double seconds);
std::optional<double> parse_time(std::string_view text);

// ---------------------------------------------------------------------------
// Data Records (8.4) and what they open
// ---------------------------------------------------------------------------
struct RecordDef {
    const char* key;       // the file's key ("gate_keeper")
    const char* title;     // "Gate Keeper"
    const char* condition; // "Defeat any Guardian."
    const char* opens;     // "Cipher Core" (the screen's text)
};
std::span<const RecordDef> record_table();
const RecordDef* find_record(std::string_view key);
// The gear keys a record opens (lane E's gear_table keys; empty for records
// that open tiers or offers).
std::vector<std::string> record_gear(std::string_view key);
// The starting set of gear keys every profile has (7.1-7.3 "start"): the
// form's own PWR Medal is "pwr_medal".
std::span<const char* const> start_gear();
// The start set plus everything the records opened (start set first, no key
// twice), and only the record-opened ones (RunConfig::gear_open).
// opened_gear lists only gear the run can equip (gear_built: the start set
// and the record gear lane E's gear_table() has, in O1b the Drain Ram), so
// the select never offers a key the director ignores; gear_open lists every
// key the records opened (the director skips keys it has no row for).
std::vector<std::string> opened_gear(const OverflowProfile& profile);
bool gear_built(std::string_view key);
// What the record opens is in this build (every gear key of it gear_built;
// a tier, an offer or a mode: not before O2-O4). The results' NEW! line names
// only a built unlock; the records page marks the others "coming later".
bool record_built(const RecordDef& record);
std::vector<std::string> gear_open(const OverflowProfile& profile);
// Whether a gear key is a Core / a chip that goes only into the core pocket
// (8.3: such a chip needs a Core as the armour). Keys of lane E's start set
// and of record_gear.
bool gear_is_core(std::string_view key);
bool gear_is_board(std::string_view key);
bool gear_is_chip(std::string_view key);
bool gear_core_pocket_only(std::string_view key);
// Whether a loadout may start a run with this profile (opened keys, the
// right slots, a core-pocket chip only with a Core).
bool loadout_allowed(const OverflowProfile& profile, const Loadout& loadout);

// The four Rookies (start forms) and the 16 forms in the face sheet's order.
std::span<const char* const> overflow_forms();
bool rookie_form(std::string_view model);
// A start form is open (5.3): the Rookies always, a form the story save has
// reached (17.1 answer 7: bit n of `story_forms` = the shinka row n; read
// only), or its unlock condition met in the mode.
bool form_unlocked(const OverflowProfile& profile, std::string_view model, std::uint32_t story_forms = 0);
// The unlock condition's text for a locked face ("Survive 10:00 with Agumon.").
std::string form_unlock_text(std::string_view model);
// The forms the story's character has reached (bit n: shinka row n; player
// 1's BASE_ISUSE in the story engine), only read (17.1 answer 7).
std::uint32_t story_forms(const engine::Engine& story);

// ---------------------------------------------------------------------------
// A run's end (4.9)
// ---------------------------------------------------------------------------
struct RunReport {
    std::string form = "p_agumon";
    int tier = 0;            // 0 Normal, 1 Hard, 2 Very Hard
    bool endless = false;
    double seconds = 0;      // the run clock
    int level = 1;
    int defeats = 0;
    std::string outcome = "retired"; // cleared, defeated, retired, time_up, window_closed
    std::int64_t bits = 0;   // the run's bits (its minutes, defeats, Guardians and pickups; the BIT Board raised them already)
    std::vector<std::string> guardians; // Guardian families defeated ("e_blosso", ...)
    bool awakened = false;   // a signature weapon awakened
    int casts = 0;           // techniques cast
    std::array<int, 4> tech_defeats{}; // technique defeats with Fire, Ice, Bolt, Dark
    int crates = 0;
    bool cleared() const { return outcome == "cleared"; }
};

struct RunReward {
    std::int64_t sim_bits = 0;
    std::vector<std::string> new_records; // keys, in record_table order
};

// ---------------------------------------------------------------------------
// The economy (4.7, 4.9, 8.1; round DO balance, docs/ROUND_DO_BALANCE_NOTES.md)
// ---------------------------------------------------------------------------
// What a run pays, all of it x the tier's factor (1 / 1.5 / 2):
//   - kMinuteBits for every full minute of the run clock (it stops in the
//     level-up windows and after the end; Normal's 25:00 pays 1,000);
//   - kDefeatBitsPercent of the defeats (the Guardians' and LordKnightmon's
//     too) leave kDefeatBitsLow .. kDefeatBitsHigh - 1 bits (0.065 a defeat);
//   - kGuardianBits by the Guardian's stage (1-3; the finale pays the clear);
//   - kClearBits for the clear;
//   - the run's bits of these sources x (100 + BITRITSU) / 100 (the BIT
//     Board's +10 %, BitTally; pickups have it from DW4's own rule).
// Defeat, TIME UP and Retire keep everything (4.9). A Normal run pays about
// 1,000-2,300 (the bots' most 2,295; the model of 25 minutes, 7,000 defeats,
// three Guardians and the clear 2,405): a Plug Lab stat (5,500) is about four
// new-player runs, a form (38,500) about twenty. (Main a304d6c9 paid 5 % of
// the defeats at DW4's level band, 10-55 up to level 18 ... 566-1160: 13,000-
// 23,000 a run, three full stats after one run.) The time is the base, so a
// harder late run does not pay less and short runs are no farm.
// The tuning lever (the ladder of the notes): the drop band first (revision
// 2's bots: 5-14 gave a new player's median 1,660-1,730 once the finale could
// be won, 5,500 in 3.2-3.3 runs; 4-9 brings it into 3.5-6), kMinuteBits only
// when the career model misses by more than 20 %.
inline constexpr int kMinuteBits = 40;
inline constexpr int kDefeatBitsPercent = 1;
inline constexpr int kDefeatBitsLow = 4, kDefeatBitsHigh = 10;
inline constexpr std::array<int, 3> kGuardianBits{100, 150, 200};
inline constexpr int kClearBits = 500;
// The bits of a defeat (before BITRITSU). Until the run drops g_000bit itself
// (O2) the driver credits them at the defeat, with its own generator
// (`random`, a splitmix64 state seeded from the run's seed), so the run's
// engine and the director's draws stay as they are.
int defeat_bits(std::uint64_t& random);
// The run's bits by source as the driver credits them, each x (100 +
// BITRITSU) / 100 kept in hundredths: the BIT Board's +10 % (SURVIVAL.md 7)
// counts on the whole income, also on the drops' 4-9 bits (an integer x 110
// / 100 of each would drop it). A run without BITRITSU: the plain sums.
struct BitTally {
    enum Source { time, guardians, drops };
    std::array<std::int64_t, 3> raw{};   // the bits without BITRITSU
    std::array<std::int64_t, 3> rated{}; // x (100 + BITRITSU), in hundredths
    void add(Source source, int amount, int bit_rate);
    std::int64_t part(Source source) const { return rated[std::size_t(source)] / 100; }
    std::int64_t total() const { return (rated[0] + rated[1] + rated[2]) / 100; }
    std::int64_t raw_total() const { return raw[0] + raw[1] + raw[2]; }
};
std::uint64_t bits_seed(std::uint32_t run_seed);
// The bits of the run's full minutes (kMinuteBits x floor(seconds / 60)).
std::int64_t minute_bits(double run_seconds);
// A Guardian's bits by its stage (1-3; 0 for any other).
int guardian_bits(int stage);

// The tier's Sim Bits factor (4.3: 1, 1.5, 2).
double tier_factor(int tier);
// Sim Bits of a run (4.9): its bits x the tier's factor, +kClearBits x the
// factor for a clear.
std::int64_t run_sim_bits(const RunReport& report);
// Adds a run to a profile: the Sim Bits, the form's line, the totals and the
// records it meets (dated `date`, yyyymmdd). Pure; MetaStore::record_run
// saves after it.
RunReward add_run(OverflowProfile& profile, const RunReport& report, std::int64_t date);
// Records whose conditions the profile's totals and bests already meet
// (a record a later version adds is checked against the file's totals; also
// after add_run). Returns the keys newly set.
std::vector<std::string> check_records(OverflowProfile& profile, std::int64_t date);

// ---------------------------------------------------------------------------
// The Plug Lab's screen rows and purchase
// ---------------------------------------------------------------------------
struct PlugLabRow {
    int upcnt{};
    const char* name{};
    int steps{};        // 0-10
    int points{};       // 5 x steps (the request key's unit)
    int next_price{};   // 0 when full
    int percent{};      // the effect now: % of the stat (Strength: of the damage dealt)
    int next_percent{}; // ... after the next step (full: percent)
};
std::array<PlugLabRow, 7> plug_lab_rows(const OverflowProfile& profile, std::string_view model);
enum class BuyResult { bought, not_enough, maxed, bad_stat };
const char* buy_result_text(BuyResult result);
BuyResult buy_plug(OverflowProfile& profile, std::string_view model, int upcnt);
// A run's Plug Lab points by UPCNT index (0-10; 7-10, the resistances, stay 0).
std::array<int, 11> plug_lab_points(const OverflowProfile& profile, std::string_view model);

// ---------------------------------------------------------------------------
// The recount of an old file (round DO balance, docs/ROUND_DO_BALANCE_NOTES.md
// option B; the player decides in Gekomon's talk)
// ---------------------------------------------------------------------------
// A file earned under economy 1 (main a304d6c9: one run paid three full Plug
// Lab stats) is asked once whether its Plug Lab is recounted.
bool recount_offered(const OverflowProfile& profile); // economy 1 and anything earned
// What its totals pay in this economy: kMinuteBits x the full minutes of
// total seconds, the drops' expected 0.065 a defeat, the Guardians by stage
// (kGuardianBits; the finale pays the clear), kClearBits a clear (Normal).
std::int64_t recount_bits(const OverflowProfile& profile);
int plug_steps_total(const OverflowProfile& profile); // every form's Plug Lab steps
// The answer: `recount` sets every Plug Lab step to 0 and the balance and
// earned_total to recount_bits (records, totals, bests and loadouts stay);
// either answer makes the file economy kEconomyVersion (asked once).
void answer_recount(OverflowProfile& profile, bool recount);

// ---------------------------------------------------------------------------
// The run's request
// ---------------------------------------------------------------------------
// The meta of a run in RunRequest::options, for the keys the request does
// not have yet (a test run's own values win): armor=<key>, chip=<key> (the
// form's loadout), plug_lab=n0,...,n10 (by UPCNT index), gear_open=k1,k2.
void apply_meta(const OverflowProfile& profile, RunRequest& request);
// plug_lab=... back into points (absent or malformed: none).
std::array<int, 11> parse_plug_lab(std::string_view text);
// A run counts in the player's file only as the lobby could start it: a
// Rookie or an opened form, tier=normal, an armor= / chip= this profile has
// opened, nothing else. Any other key (bot=, a balance key, plug_lab=, a tier
// before O4 opens them) makes a practice run (the review of round DO balance:
// `--overflow-run tier=veryhard plug_lab=...` without --smoke-test paid x 2
// into saves/overflow.dat): its results show what it would pay and the file
// stays as it was (the driver; a test's own copy, DW4_OVERFLOW_PROFILE, is
// written as before). The first such key; "" for a lobby's run. Call it
// before apply_meta (which adds plug_lab= and gear_open= itself).
std::string practice_key(const OverflowProfile& profile, const RunRequest& request);

// ---------------------------------------------------------------------------
// The store: the profile, its file and the writes of 8.5
// ---------------------------------------------------------------------------
enum class LoadSource { none, file, backup, salvaged, fresh };

class MetaStore {
public:
    // Reads `path` (empty: a profile in memory only, never written; test runs
    // without DW4_OVERFLOW_PROFILE). A locked file is tried `attempts`
    // times, 150 ms apart.
    void open(const std::filesystem::path& path, int attempts = 4);
    const std::filesystem::path& path() const { return path_; }
    const OverflowProfile& profile() const { return profile_; }
    LoadSource source() const { return source_; }
    // What the load had to do (empty for a good file or none): for the log.
    const std::string& load_note() const { return note_; }
    const std::string& last_error() const { return error_; }
    // The file was there but could not be read at open (locked): this
    // session never writes (the change stays in memory, last_error says so).
    bool read_only() const { return read_only_; }
    // A short line for the screens when the profile is not being saved
    // (read only, or the last write failed); empty when all is well.
    std::string save_problem() const;
    // A session that opened read only (the file was locked) and has changed
    // nothing since reads the file again (the lobby's dialog opens: the other
    // program may have let it go); true when it is no longer read only. A
    // session with unsaved changes stays read only (a load would drop them).
    bool retry_locked();

    // The writes of 8.5 (each saves at once; false when nothing changed or
    // the step is not allowed; a failed write keeps the change in memory and
    // says why in last_error()).
    bool mark_intro_seen();
    bool set_loadout(std::string_view model, const Loadout& loadout);
    BuyResult buy_plug(std::string_view model, int upcnt);
    bool set_last(std::string_view model, std::string_view tier);
    // A run's results opened: Sim Bits, records, bests (`date` yyyymmdd; 0:
    // today). Saves. `practice` (practice_key): what the run would pay and
    // meet, the profile and the file untouched.
    RunReward record_run(const RunReport& report, std::int64_t date = 0, bool practice = false);
    const std::optional<RunReport>& last_report() const { return last_report_; }
    const RunReward& last_reward() const { return last_reward_; }
    // The recount's answer (answer_recount; only while recount_offered). A
    // recount first copies the file to <file>.economy1 (once; the way back).
    // Saves.
    bool answer_recount(bool recount);

    // A whole profile (tests, a reset in the F1 panel): replaces and saves.
    bool replace(OverflowProfile profile);
    bool save();

private:
    std::filesystem::path path_;
    OverflowProfile profile_;
    LoadSource source_ = LoadSource::none;
    bool read_only_ = false;
    bool unsaved_ = false; // a change while read only (retry_locked keeps it)
    std::string note_, error_;
    std::optional<RunReport> last_report_;
    RunReward last_reward_;
};

// The process-wide store (game_main opens it; the lobby screens and the run
// driver use it).
MetaStore& meta();

// ---------------------------------------------------------------------------
// The lobby screens' side (lane D, overflow_lobby.hpp)
// ---------------------------------------------------------------------------
// D's LobbyMeta from a profile. A template, so this header needs nothing of
// D's: it fills D's field names (seen_intro, sim_bits, earned_total, forms
// {runs, best_seconds, best_level, clears}, plugs (the Plug Lab rows'
// steps in kPlugLabStats order: Strength, Def., MaxHP, MaxMP, Wisdom,
// Spirit, Speed), armors / chips ("" first, then the opened keys), records
// (done keys), locked_forms). Call it after every change of the store.
template <typename LobbyMeta>
void fill_lobby_meta(const OverflowProfile& profile, LobbyMeta& meta, std::uint32_t story_forms = 0) {
    constexpr std::int64_t kIntMax = 2'147'483'647;
    meta.seen_intro = profile.seen_intro;
    meta.sim_bits = int(std::min(profile.sim_bits, kIntMax));
    meta.earned_total = int(std::min(profile.earned_total, kIntMax));
    meta.forms.clear();
    for (const auto& [model, stats] : profile.forms) {
        auto& form = meta.forms[model];
        form.runs = stats.runs;
        form.best_seconds = stats.best_seconds;
        form.best_level = stats.best_level;
        form.clears = stats.clears[0] + stats.clears[1] + stats.clears[2];
    }
    meta.plugs.clear();
    for (const auto& entry : profile.plugs) {
        std::array<int, 7> row{};
        for (std::size_t i = 0; i < 7; ++i) row[i] = profile.plug_steps(entry.first, kPlugLabStats[i]);
        meta.plugs[entry.first] = row;
    }
    // (A step's effect by row: Strength's on the damage, the others' on the stat.)
    if constexpr (requires { meta.plug_percent; })
        for (std::size_t i = 0; i < 7; ++i) meta.plug_percent[i] = plug_lab_percent(kPlugLabStats[i], 1);
    // (An economy 1 file's question: recount its Plug Lab? Gekomon asks once.)
    if constexpr (requires { meta.recount_offer; }) {
        meta.recount_offer = recount_offered(profile);
        meta.recount_bits = int(std::min(recount_bits(profile), kIntMax));
        meta.recount_steps = plug_steps_total(profile);
    }
    meta.armors.assign(1, std::string());
    meta.chips.assign(1, std::string());
    for (auto& key : opened_gear(profile)) {
        if (gear_is_chip(key)) meta.chips.push_back(key);
        else meta.armors.push_back(key);
    }
    // The last loadout per form (8.3, 8.5: the select starts there), only
    // one this profile may still start with.
    if constexpr (requires { meta.loadouts; }) {
        meta.loadouts.clear();
        for (const auto& [model, loadout] : profile.loadouts)
            if (loadout_allowed(profile, loadout)) meta.loadouts[model] = {loadout.armor, loadout.chip};
    }
    // The select's last form (8.5 `last`: the select starts there).
    if constexpr (requires { meta.last_form; }) meta.last_form = profile.last_form;
    meta.records.clear();
    for (const auto& record : record_table())
        if (profile.record(record.key)) meta.records.push_back(record.key);
    meta.locked_forms.clear();
    for (const char* model : overflow_forms())
        if (!form_unlocked(profile, model, story_forms)) meta.locked_forms.push_back(model);
}
// The Plug Lab screen's row (0-6, kPlugLabStats order) bought for a form.
BuyResult buy_plug_row(std::string_view model, int row);
// A run the character select starts (its request's form, tier, armor= and
// chip=): the loadout and the last choice are kept for the next select (8.5:
// written after a loadout change).
void remember_start(const RunRequest& request);

// The merge's glue for D's OverflowLobby (templates on D's names, so this
// lane builds without D): connect_lobby once (the lobby's LobbyMeta from the
// store, the first meeting written through on_intro_seen), lobby_action for
// every LobbyAction the lobby returns (buy_plug buys the row, start_run keeps
// the loadout and choice, intro_seen writes the first meeting; the meta is
// filled again), refresh_lobby after a run came back.
template <typename Lobby>
void refresh_lobby(Lobby& lobby, std::uint32_t story = 0) {
    fill_lobby_meta(meta().profile(), lobby.meta(), story);
    // (The lobby's screens say when the profile is not being saved.)
    if constexpr (requires { lobby.meta().save_problem; }) lobby.meta().save_problem = meta().save_problem();
}
template <typename Lobby>
void connect_lobby(Lobby& lobby, std::uint32_t story = 0) {
    refresh_lobby(lobby, story);
    lobby.on_intro_seen = [&lobby] {
        meta().mark_intro_seen();
        lobby.meta().seen_intro = true;
    };
}
template <typename Lobby, typename Action>
BuyResult lobby_action(Lobby& lobby, const Action& action, std::uint32_t story = 0) {
    using Kind = std::remove_cvref_t<decltype(action.kind)>;
    BuyResult result = BuyResult::bought;
    if (action.kind == Kind::buy_plug) result = buy_plug_row(action.form, action.stat);
    else if (action.kind == Kind::start_run) remember_start(action.request);
    else if (action.kind == Kind::intro_seen) meta().mark_intro_seen();
    // (The recount's answer: stat 1 recount, 0 keep the steps.)
    if constexpr (requires { Kind::recount; })
        if (action.kind == Kind::recount) meta().answer_recount(action.stat != 0);
    refresh_lobby(lobby, story);
    return result;
}
// The file a program uses: DW4_OVERFLOW_PROFILE when set; none in test runs
// (`test_run`); else <program folder>/saves/overflow.dat.
std::filesystem::path profile_path(const std::filesystem::path& program_folder, bool test_run);

// Today as yyyymmdd (local time).
std::int64_t today();

} // namespace dw4::game::overflow
