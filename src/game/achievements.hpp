#pragma once

// Local achievements: a fixed list (stable ids, English titles) unlocked
// from the engine's observe-only events (engine/port_events.hpp) and the
// players' state after each live step, kept in saves/profile.dat next to the
// program. Offline unlocks stay on this machine (the F1 menu's Achievements
// tab); in an online room a second tracker counts this machine's player for
// the online account (online_achievements.hpp) with the same rules. Nothing
// unlocks or counts while a cheat or a rebalancing value is
// in use, after a save state was loaded in the running stage, during a save
// state's replay, in test runs and while the campaign bot plays; a run with
// the randomizer (item drops, enemy or loading zone shuffle) unlocks into a
// category of its own.
#include "dw4/engine/extra_forms.hpp"
#include "dw4/engine/port_events.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::engine {
class GameSystem;
namespace timed {
struct State;
}
}

namespace dw4::game {

enum class AchievementCategory { story, bosses, challenge, growth, forms, techniques, collection, equipment, quests, combat, time, multiplayer };
const char* achievement_category_name(AchievementCategory category);

struct AchievementDef {
    const char* id;          // stable: profiles and the server key on it
    const char* title;
    const char* description;
    AchievementCategory category;
    const char* stat = nullptr; // the profile counter its progress shows (with goal)
    std::int64_t goal = 0;
    bool hidden = false;     // no name, text or progress until it is unlocked
};
std::span<const AchievementDef> achievement_list();
const AchievementDef* find_achievement(std::string_view id);

// The online account's catalogue (docs/SEAMLESS.md 11). The server adopts
// this client's ids, titles, descriptions and thresholds; the checked-in
// data/online/achievements.json (achievement_catalogue_json) is compared by
// this client's test and by the server's tests, so a change on one side
// fails both until the other follows.
//
// Who unlocks an achievement for the online account: the game reports an
// event when it happens (POST /achievements/unlock), the server unlocks a
// stat from the counters the game batches every minute (POST /stats), or a
// state from its own decode of the uploaded online character.
enum class AchievementOnlineKind { event, stat, state };
const char* achievement_online_kind_name(AchievementOnlineKind kind);
// The server's key of a category (the achievements.category column).
const char* achievement_category_key(AchievementCategory category);

// One per AchievementDef, in the same order.
struct AchievementOnline {
    const char* id;
    AchievementOnlineKind kind;
    std::int64_t goal = 0;             // the server's goal or limit (0: none): a count, a level, seconds of in-game time
    const char* server_stat = nullptr; // the server's counter of a stat achievement
    bool owner_only = false;           // a story challenge: only the room owner's machine reports it
    // The server can count it without a client counter (daily quests,
    // friends, trades, ...). The game never reports it.
    bool online_only = false;
    // The Finals can additionally be completed for the local profile.
    bool local_result = false;
};
std::span<const AchievementOnline> achievement_online_list();
const AchievementOnline* find_achievement_online(std::string_view id);
// The catalogue as data/online/achievements.json holds it (LF line ends).
std::string achievement_catalogue_json();

// The profile counters an online client batches (POST /stats) and the
// server's key of each. play_fields goes out as whole seconds of in-game
// time (59.94 fields per second).
struct AchievementCounter {
    const char* profile_stat;
    const char* server_stat;
};
std::span<const AchievementCounter> achievement_online_counters();

// The signature weapons: weapon records 250-265, one for each of the 16 forms
// (the only form whose SOUBI bit the record has). The records behind them are
// the start weapons and the unidentified weapon. (The server has the same
// table: data/online/achievements.json carries it as "signatureForms".)
inline constexpr int kSignatureFirst = 250, kSignatureCount = 16;
inline constexpr std::array<std::uint8_t, kSignatureCount> kSignatureForms{0, 1, 2, 3, 15, 5, 4, 12, 7, 14, 6, 10, 8, 13, 11, 9};
// The form a weapon record belongs to, -1 for every other weapon.
constexpr int signature_form(int record) {
    const int n = record - kSignatureFirst;
    return n >= 0 && n < kSignatureCount ? kSignatureForms[std::size_t(n)] : -1;
}

// One player as the host saw it after a step.
struct AchievementPlayer {
    bool joined{};
    bool local{};               // plays on this machine
    std::uint32_t unique{};     // UNIQUE, the character's id
    int level = 1, exp{}, species{}, hp{}, max_hp{};
    int bits{}, bank_bits{};
    int devices{};              // DEVICEFOLDER entries
    int best_rank{}, best_value{}; // the best device rank / value it holds
    // BASE_ISUSE, and behind the sixteen the extra form: it counts wherever a
    // number of forms, a level or a skill in any form is asked, but it neither
    // replaces one of the sixteen (form_all, form_master) nor is it needed.
    std::array<bool, engine::extra_forms::count> forms{};
    std::array<int, engine::extra_forms::count> form_levels{};
    int techniques{};           // WAZALIST entries of the current form
    // Weapons of the folder and the bank together.
    std::uint16_t signatures{}; // bit n: record kSignatureFirst + n
    int best_weapon_value{};    // the highest +N (not the unidentified weapon's)
    // What is equipped.
    bool signature_equipped{};  // the current form's own signature weapon in a Power Socket
    int gear_min_value{};       // the smallest +N of the best socketed weapon, the Core and the Board; 0 without all three
    int best_skill{};           // the highest skill of a reached form
    int skills_1000{};          // how many of the nine skills reach 1,000 in their best form
    int boxes{};                // loot boxes this character opened
    int xdata{};
    // The level sync (GameSystem::Stats): the scale hp and max_hp are in, 0
    // the own one. level is the real level, techniques the real list's length.
    int level_cap{}, grade_cap{};
    bool lowered() const { return level_cap > 0 && level > level_cap; } // as Stats::lowered
};
// The engine's player in `slot` as the tracker reads it (`local` is the
// caller's to set). The current form's level and skills live in its stats
// until the next form change, so the higher of both counts.
AchievementPlayer achievement_player(const engine::GameSystem& system, int slot);

// The state after a step.
struct AchievementStep {
    std::string stage;
    bool live{};            // gameplay: no load, a picture, not a menu stage
    int difficulty{};
    bool online{};          // a lockstep / room session
    bool hosting{};
    int online_players{};   // machines in the session
    std::array<AchievementPlayer, 4> players{};
    int cards{};            // owned cards (the story character's CARDLIST)
    int numemon_freed{};    // story flags 89..98 set
    std::uint64_t stage_serial{}; // changes with every stage load
    std::uint64_t stage_undone{}; // ... and the loads a restore undid (rollback_counts.hpp): their serials come back
    // The story character: player 1 offline, this machine's player in an
    // online room (docs/SEAMLESS.md 11: unlocks by the local slot, never p1).
    int own_slot = 0;
    // An online room: the story is the room owner's. Its challenges (speed,
    // deathless, rookie, solo) count only on the owner's machine, and a
    // story collection counts only when its flag rises in a live step here
    // ("was there"), never from the room story an engine received.
    bool shared_story = false;
    bool story_owner = true;
    // Round I1a (19.8.9): "Connected" (online_join) is joining someone
    // else's instance, so the world's client sets it only while it is a guest
    // there (never at home, where the server refuses it); a lockstep session
    // and the rooms count any session as before.
    bool joined_other = true;
    bool fixed_signatures{}; // rules 2 never move signatures, except the offline whole-table option
    int finals_difficulty = -1;
    bool finals_no_fall{};
    bool finals_under_ten{};
    bool lexicon_complete{}; // local profile only; the server counts its own book
};

// An offline result only. The server checks its own clock and falls online.
void observe_finals(AchievementStep& step, const engine::timed::State& run, bool assisted);

// Why nothing counts right now (open: everything counts).
enum class AchievementGate { open, disabled, cheats, rebalancing, save_state, replay, test_run, bot };
const char* achievement_gate_text(AchievementGate gate);

// How a value joins the one a profile already holds. The rule belongs to the
// key's beginning (profile_rule), so every writer, both books and every
// later release treat a key alike:
//   lex.     the Digimon Lexicon (lexicon.hpp)
//   run.     best times of the dungeons   (reserved: lowest)
//   rush.    best times of the Boss Rush  (reserved: lowest)
// The achievements' own counters have none: add_stat and max_stat know them.
// Nothing with a rule ever goes into the counters of POST /stats
// (achievement_online_counters is a closed list).
enum class ProfileRule : std::uint8_t {
    none,
    add,      // a growth
    highest,
    lowest,   // of what is set (above 0)
    join,     // a mask's bits
    earliest, // a time, of what is set
};
ProfileRule profile_rule(std::string_view key);

struct AchievementProfile {
    struct Character {
        std::int64_t play_frames{};  // in-game fields without stage loads
        std::int64_t defeats{};
        bool from_start{};           // tracked since a new game (level 1, no EXP)
        bool assisted{};             // a gate closed while it played (cheats, states)
        bool coop_very_hard{};       // played Very Hard with others
        bool beyond_rookie{};        // used a form past the rookies
    };
    // (Both may hold ids this version does not know, of a newer game: their
    // events do not happen twice, so an older game keeps them. Count only
    // entries of achievement_list().)
    std::map<std::string, std::int64_t> unlocked;            // id -> unix time
    std::map<std::string, std::int64_t> unlocked_randomizer; // the same in randomizer runs
    std::map<std::string, std::int64_t> stats;
    std::map<std::uint32_t, Character> characters;           // by UNIQUE
    // Online, up to four characters per account share a profile, and their UNIQUEs repeat: by the character's permanent
    // number (set_own_character). Entries of 0.3.2 stay above until box 1's character is played again.
    std::map<std::int64_t, Character> numbered;

    std::int64_t stat(std::string_view key) const;
    // A value joins its key's by the key's rule. False when nothing changed
    // (or the key has no rule). Whoever calls it marks the profile for saving
    // (AchievementTracker::touch), with the achievements on or off.
    bool record(std::string_view key, std::int64_t value);
    // Lines of a kind this version does not know, written again as they are.
    std::vector<std::string> unknown_lines;
    // "DW4PROFILE 1" then one line per value; broken lines are skipped.
    std::string serialize() const;
    static std::optional<AchievementProfile> parse(std::string_view text);
    // The file: written to a temporary file and moved over, the previous
    // one kept as <file>.bak.
    static std::optional<AchievementProfile> load(const std::filesystem::path& file);
    bool save(const std::filesystem::path& file) const;
};

struct AchievementUnlock {
    const AchievementDef* def{};
    bool randomizer{};
};

class AchievementTracker {
public:
    explicit AchievementTracker(AchievementProfile profile = {}) : profile_(std::move(profile)) {}
    // One step: its engine events and the state after it. `randomizer`: the
    // randomizer is on (its own category). Returns what unlocked.
    std::vector<AchievementUnlock> observe(const AchievementStep& step, std::span<const engine::PortEvent> events,
                                           AchievementGate gate, bool randomizer, std::int64_t now_unix);
    const AchievementProfile& profile() const { return profile_; }
    AchievementProfile& profile() { return profile_; }
    // The own slot plays the online character with this number (0: known by its UNIQUE). `old_entry`: it is box 1's,
    // the only one 0.3.2 can have an entry of.
    void set_own_character(std::int64_t number, bool old_entry) {
        own_number_ = number;
        old_entry_ = old_entry;
    }
    // What the profile knows of the own slot's character (null: nothing yet).
    const AchievementProfile::Character* own_character(std::uint32_t unique) const;
    bool dirty() const { return dirty_; }
    void clear_dirty() { dirty_ = false; }
    // A finish on this step is distinct from a new account achievement.
    int story_finish() const { return story_finish_; }
    // Something else than the achievements wrote into the profile (the
    // Digimon Lexicon): it is saved with the next save.
    void touch() { dirty_ = true; }
    bool unlocked(std::string_view id, bool randomizer = false) const;

private:
    void unlock(const char* id, bool randomizer, std::int64_t now, std::vector<AchievementUnlock>& out);
    void add_stat(const char* key, std::int64_t amount);
    void max_stat(const char* key, std::int64_t value);

    // The character's entry, made at its first step.
    AchievementProfile::Character& character(const AchievementPlayer& player, bool own);

    AchievementProfile profile_;
    std::int64_t own_number_{};
    bool old_entry_{};
    bool dirty_{};
    // The running stage: its serial and whether a local player lost HP in it.
    std::uint64_t stage_serial_{}, stage_undone_{};
    bool stage_damage_{};
    // Daemon spans three visits. Only a continuous run from Zone X's
    // entrance can prove a solo or no-damage win.
    int ultimate_part_{};
    bool ultimate_solo_{}, ultimate_clean_{}, ultimate_randomizer_{};
    std::uint32_t ultimate_player_{};
    // The bosses that fell in it: one hit again while it falls is no second one.
    std::vector<std::string> stage_bosses_;
    int story_finish_ = -1;
    bool stage_finished_ = false;
    // The bosses seen to fall on Hard or higher since the title (bit n:
    // kLoopBosses[n]), for "Full Circle"; never saved.
    std::uint32_t boss_loop_{};
    std::array<int, 4> last_hp_{};
    std::array<std::array<int, 2>, 4> last_scale_{}; // level_cap, grade_cap with them
    bool have_last_{};
};

} // namespace dw4::game
