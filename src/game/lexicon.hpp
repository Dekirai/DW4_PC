#pragma once

// The Digimon Lexicon: what one book knows of each kind (lexicon_data.hpp),
// and the counting that fills it. A book is an AchievementProfile: this
// machine's (saves/profile.dat) and the online account's
// (online_achievements.hpp); its entries are ordinary "stat" lines, which an
// older game keeps and writes again. The rule how a new value joins an old
// one belongs to the key (achievements.hpp, profile_rule).
//
//   lex.kills.NN      defeats by this machine's own last hit
//   lex.crowned.NN    those with a crown
//   lex.wins.NN       a boss that fell while an own player was there
//   lex.fell.NN       fell while an own player was in the stage, whoever hit last; stops at kLexiconFell
//   lex.first.NN      the first meeting, unix seconds; its presence is "found"
//   lex.at.NN.n|h|v|u the places met on Normal, Hard, Very Hard and Ultimate (bit: the place's id)
//   lex.before        every defeat from before the counting (the page's line; its presence: the start values are in)
//
// NN: the kind's id with two digits. Everything here but the look itself
// (lexicon_sight.hpp) works without an engine, so it is tested alone.
#include "achievements.hpp"
#include "lexicon_data.hpp"

#include "dw4/engine/port_events.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game {

// So many of a kind must fall before its loot is known.
inline constexpr int kLexiconFell = 10;

enum class LexiconStat { kills, crowned, wins, fell, first, at_normal, at_hard, at_very_hard, at_ultimate };
std::string lexicon_key(LexiconStat stat, int kind); // "lex.kills.07", "lex.at.07.n"
inline constexpr std::string_view kLexiconBefore = "lex.before";

// ---- Reading a book

struct LexiconEntry {
    std::int64_t kills{}, crowned{}, wins{}, fell{};
    std::int64_t first{};                    // unix seconds, 0: not met
    std::array<std::uint64_t, 4> places{};   // by difficulty
    bool found() const { return first > 0; }
    std::uint64_t met_places() const { return places[0] | places[1] | places[2] | places[3]; }
};
LexiconEntry lexicon_entry(const AchievementProfile& book, int kind);

struct LexiconTotals {
    int found{};             // of kLexiconKinds
    std::int64_t kills{};    // the sum of every kind
    std::int64_t before{};   // defeats from before the counting ("... earlier defeats were not counted by kind.")
};
LexiconTotals lexicon_totals(const AchievementProfile& book);

// The kinds' ids in the page's four orders. The story's order keeps every kind
// in its place; by name and by defeats (a boss: its wins) those not found
// stand last, in the story's order, so that no place in the list gives a name
// away; "not found yet" puts them first.
enum class LexiconOrder { story, name, most_defeated, not_found };
std::vector<int> lexicon_order(const AchievementProfile& book, LexiconOrder order);
const char* lexicon_order_name(LexiconOrder order); // "Story", "Name", "Most defeated", "Not found yet"

// ---- Counting

// What one step brought, for every book alike.
struct LexiconChange {
    std::string key;
    std::int64_t value{};
};
// The changes into a book by each key's rule. Returns the kinds this book
// has only now found, in the changes' order (the notice, the small picture).
std::vector<int> lexicon_apply(AchievementProfile& book, std::span<const LexiconChange> changes);
// The values a book starts with, once (lex.before): the nine dungeon bosses
// of "dungeon_boss_mask" met and won, the "numemon_kills" as Numemon's, and
// the rest of "kills" as the earlier defeats nobody split. True when it wrote.
bool lexicon_start(AchievementProfile& book, std::int64_t now_unix);

struct LexiconStep {
    std::string stage;
    std::uint64_t visit{};        // changes with every stage load
    int difficulty{};             // 0..3
    bool live{};                  // gameplay: no load, a picture, not a menu stage
    std::array<bool, 4> local{};  // the slots that play on this machine and have joined
    // What closes the counting: "found" needs no gate but goes with replays,
    // test runs and bots; defeats and wins need the open one. (`disabled`,
    // the achievements' own switch, closes nothing here.)
    AchievementGate gate = AchievementGate::open;
    bool mixed_enemies{};         // the randomizer's enemy shuffle: no place is noted
    std::int64_t now_unix{};
};

class LexiconCounter {
public:
    // One step: its events and the kinds the look found (lexicon_sight.hpp;
    // empty between two looks). A defeat of the main body counts for the
    // player of this machine that hit last ("Defeated by you"); its fall and
    // a boss's win count with any own player in the stage. A boss wins where
    // it is one (LexiconKind::boss_places), at its boss_defeated or, without
    // one (win_at_defeat), at its enemy_defeated.
    std::vector<LexiconChange> observe(const LexiconStep& step, std::span<const engine::PortEvent> events, std::span<const int> seen);

private:
    std::uint64_t visit_{};
    std::uint64_t told_{}; // this visit's kinds whose meeting and place were told (bit: the kind's id)
    std::uint64_t won_{};  // this visit's wins: one that is hit again while it falls is no second one
};

// ---- The account's book on the server (docs/SEAMLESS.md 11)

// One kind of the field "kinds" of POST /stats: what grew since the server
// confirmed it, whole masks and the first meeting (data/online/
// lexicon_stats.json has an example).
struct LexiconReport {
    std::int64_t kills{}, crowned{}, wins{}; // growth
    std::array<std::uint64_t, 4> places{};   // the whole mask where it changed, else 0
    std::int64_t first{};                    // where it changed, else 0
    std::int64_t fell{};                     // capped total, never an increment
    bool empty() const { return !kills && !crowned && !wins && !places[0] && !places[1] && !places[2] && !places[3] && !first && !fell; }
    bool operator==(const LexiconReport&) const = default;
};
// What the server has not confirmed yet, by kind; the confirmed values stand
// in the same profile as "sent." + key.
std::map<int, LexiconReport> lexicon_report(const AchievementProfile& book);
// The server named the field in its answer: `reports` is confirmed.
void lexicon_confirm(AchievementProfile& book, const std::map<int, LexiconReport>& reports);
// {"02":{"kills":3,"n":3},...}, "" for nothing to say.
std::string lexicon_report_json(const std::map<int, LexiconReport>& reports);

} // namespace dw4::game
