#include "achievements.hpp"

#include "dw4/card_store.hpp"
#include "dw4/engine/difficulty.hpp"
#include "dw4/engine/loot_box.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/timed_run.hpp"

#include <algorithm>
#include <bit>
#include <fstream>
#include <limits>
#include <sstream>

namespace dw4::game {
namespace {

using C = AchievementCategory;
using Kind = engine::PortEvent::Kind;

// The most forms of one character, the extra form counted. ("best_forms" are
// the disc's sixteen alone: form_all's, and what a profile had before.)
constexpr const char* kAnyForms = "best_any_forms";

// The rule list. Ids never change once released (profiles and the online
// account key on them); titles, descriptions and goals may. A retired one
// leaves the list and its id is never used again (lv_999, level 999); a
// profile that holds it keeps the line and shows and counts it nowhere.
constexpr AchievementDef kAchievements[] = {
    // Story (the boss stages' defeat flags and the clear flags 406..408).
    {"story_apocalymon", "Tower Toppler", "Defeat Apokarimon in Apokarimon Space.", C::story},
    {"story_belphemon", "Vampire Slayer", "Defeat MaloMyotismon at Demon Shift.", C::story},
    {"story_lucemon", "Fallen Angel", "Defeat Lucemon at the Hades Obelisk.", C::story},
    {"story_lordknightmon", "Knight Fall", "Defeat LordKnightmon in the Electro Mine.", C::story},
    {"story_daemon", "Demon Lord", "Defeat Daemon in Zone X.", C::story},
    {"clear_normal", "Digital World Saved", "Finish the story on Normal.", C::story},
    {"clear_hard", "Hardened Tamer", "Finish the story on Hard.", C::story},
    {"clear_veryhard", "Legend of the Digital World", "Finish the story on Very Hard.", C::story},
    // Dungeon bosses (their ded_e_*.lua death scripts).
    {"boss_first", "Boss Breaker", "Defeat your first boss.", C::bosses},
    {"boss_blossomon", "Withered Bloom", "Defeat Blossomon.", C::bosses},
    {"boss_mammothmon", "Mammoth Task", "Defeat Mammothmon.", C::bosses},
    {"boss_skullgreymon", "Bone Breaker", "Defeat SkullGreymon.", C::bosses},
    {"boss_anomalocarimon", "Deep Trouble", "Defeat Scorpiomon.", C::bosses},
    {"boss_tonosama", "Royal Flush", "Defeat ShogunGekomon.", C::bosses},
    {"boss_vine_tunnel", "Jungle Machine", "Defeat the boss of the Vine Tunnel.", C::bosses},
    {"boss_diaboromon", "Infinite Loop", "Defeat Diaboromon.", C::bosses},
    {"boss_mecha_nest", "Nest Cleaner", "Defeat the boss of the Mecha Nest.", C::bosses},
    {"boss_dungeon_all", "Key Keeper", "Defeat all nine dungeon bosses.", C::bosses, "dungeon_bosses", 9},
    {"boss_loop_hard", "Full Circle", "Defeat all 13 bosses on Hard or higher without returning to the title.", C::bosses},
    {"boss_50", "Boss Hunter", "Defeat 50 bosses.", C::bosses, "bosses", 50},
    {"boss_250", "Boss Crusher", "Defeat 250 bosses.", C::bosses, "bosses", 250},
    {"boss_1000", "Every Boss's Nightmare", "Defeat 1,000 bosses.", C::bosses, "bosses", 1000},
    // Challenges.
    {"nodmg_boss", "Untouchable", "Defeat a boss without losing HP in its stage.", C::challenge},
    {"nodmg_daemon_vh", "Flawless Demon Lord", "Defeat Daemon on Very Hard without losing HP in Zone X.", C::challenge},
    {"deathless_clear", "Never Fallen", "Finish the story with a new character that was never defeated.", C::challenge},
    {"solo_veryhard", "Lone Tamer", "Finish the story on Very Hard with a character that only ever played it alone.", C::challenge},
    {"lowlevel_apocalymon", "Underdog", "Defeat Apokarimon at level 12 or below.", C::challenge},
    {"speed_normal", "Swift Tamer", "Finish the story with a new character in under 8 hours of play.", C::challenge},
    {"speed_fast", "Speed Demon", "Finish the story with a new character in under 4 hours of play.", C::challenge},
    {"rookie_clear", "Rookie Pride", "Finish the story with a new character that never used a form past the rookies.", C::challenge},
    {"quest_veryhard", "Quest Veteran", "Reach a quest's goal in a Very Hard quest dungeon.", C::challenge},
    {"ultimate_daemon", "Beyond Very Hard", "Defeat Daemon on Ultimate.", C::challenge},
    {"ultimate_no_damage", "Flawless Zone X", "Defeat Daemon on Ultimate without losing HP in any part of Zone X.", C::challenge},
    {"ultimate_solo", "One Against Daemon", "Defeat Daemon on Ultimate alone through all three parts of Zone X.", C::challenge},
    {"rush_finals", "The Final Bell", "Complete The Finals in Boss Rush.", C::challenge},
    {"rush_veryhard", "Trial by Fire", "Complete The Finals on Very Hard.", C::challenge},
    {"rush_no_fall", "Still Standing", "Complete The Finals without anyone falling.", C::challenge},
    {"rush_under_ten", "Beat the Clock", "Complete The Finals in under 10 minutes of combat.", C::challenge},
    {"weekly_first", "Week One", "Complete a weekly challenge online.", C::challenge},
    {"weekly_ten", "Ten Weeks Strong", "Complete weekly challenges in 10 different weeks.", C::challenge},
    // Levels.
    {"lv_10", "Getting Stronger", "Reach level 10.", C::growth, "best_level", 10},
    {"lv_50", "Seasoned", "Reach level 50.", C::growth, "best_level", 50},
    {"lv_99", "Veteran", "Reach level 99.", C::growth, "best_level", 99},
    {"lv_200", "Elite", "Reach level 200.", C::growth, "best_level", 200},
    {"lv_500", "Unstoppable", "Reach level 300.", C::growth, "best_level", 300},
    {"skill_500", "Apprentice", "Raise a skill to 500.", C::growth, "best_skill", 500},
    {"skill_1000", "Adept", "Raise a skill to 1,000.", C::growth, "best_skill", 1000},
    {"skill_2500", "Weapon Master", "Raise a skill to 2,500.", C::growth, "best_skill", 2500},
    {"skill_3500", "Beyond Mastery", "Raise a skill to 3,500.", C::growth, "best_skill", 3500},
    {"skill_all_1000", "Jack of All Trades", "Raise all nine skills of one character to 1,000 (any forms).", C::growth, "best_skills_1000", 9},
    // Forms.
    {"form_evolve", "Digivolution!", "Reach a form past the rookies.", C::forms},
    {"form_rookies", "Rookie Squad", "Reach all four rookie forms with one character.", C::forms},
    {"form_eight", "Halfway Evolved", "Reach eight forms with one character.", C::forms, kAnyForms, 8},
    {"form_all", "Complete Evolution", "Reach all sixteen forms with one character.", C::forms, "best_forms", 16},
    {"form_susanoomon", "Fusion of Legends", "Reach Susanoomon.", C::forms},
    {"form_master", "Form Master", "Raise all sixteen forms of one character to level 99.", C::forms, "best_forms_99", 16},
    {"form_four_100", "Strong Foundation", "Raise four forms of one character to level 100.", C::forms, "best_forms_100", 4},
    // Techniques.
    {"tech_first", "Technique!", "Learn a new technique.", C::techniques},
    {"tech_full", "Full Repertoire", "Know all six techniques of a form.", C::techniques},
    {"tech_rank5", "Grandmaster Technique", "Raise a technique to its fifth rank.", C::techniques},
    // Collection.
    {"card_first", "Collector", "Get your first card.", C::collection},
    {"card_rare", "Lucky Draw", "Draw a rare card from a booster pack.", C::collection},
    {"card_25", "Half Album", "Own 25 cards.", C::collection, "best_cards", 25},
    {"card_50", "Complete Album", "Own all 50 cards.", C::collection, "best_cards", 50},
    {"bits_100k", "Saving Up", "Hold 100,000 bits (with the bank).", C::collection},
    {"bits_1m", "Millionaire", "Hold 1,000,000 bits (with the bank).", C::collection},
    {"bits_max", "Bit Tycoon", "Hold 9,999,999 bits in your wallet.", C::collection},
    {"xdata_max", "Full Data Bank", "Hold 9,999 X-Data.", C::collection, "best_xdata", 9999},
    {"hoarder", "Hoarder", "Fill all 36 places of your device folder.", C::collection},
    {"folder_full", "No Vacancy", "Leave an item behind because your device folder is full.", C::collection, nullptr, 0, true},
    {"item_rank5", "Master Craft", "Hold a device of rank 5.", C::collection},
    {"item_pink", "Legendary Find", "Hold a purple device (+1000 or more).", C::collection},
    {"numemon_free", "Numemon Liberator", "Free all ten Numemon.", C::collection, "numemon_freed", 10},
    {"lexicon_complete", "Walking Encyclopaedia", "Meet all 34 kinds in the Digimon Lexicon.", C::collection},
    // Equipment (the folder and the bank together; what is equipped where the words say so).
    {"sig_first", "Signature Move", "Own the signature weapon of any Digimon.", C::equipment, "best_signatures", 1},
    {"sig_equipped", "Made for Each Other", "Equip a Digimon with its own signature weapon.", C::equipment},
    {"sig_rookies", "Rookie Armory", "Own the signature weapons of all four rookies at once.", C::equipment, "best_rookie_signatures", 4},
    {"sig_all", "Sixteen Legends", "Own all sixteen signature weapons at once.", C::equipment, "best_signatures", 16},
    {"weapon_green", "Green Light", "Own a green weapon (+31 or more).", C::equipment},
    {"weapon_yellow", "Golden Edge", "Own a yellow weapon (+101 or more).", C::equipment},
    {"set_green", "Color Coordinated", "Equip a weapon, a Core and a Board of +31 or more each.", C::equipment},
    {"fusion_1", "Five Become One", "Fuse five weapons into a better one.", C::equipment, "fusions", 1},
    {"fusion_25", "Master Smith", "Fuse weapons 25 times.", C::equipment, "fusions", 25},
    {"fusion_100", "The Forge Never Sleeps", "Fuse weapons 100 times.", C::equipment, "fusions", 100},
    {"fusion_last", "End of the Line", "Fuse a weapon into the last one of its line.", C::equipment},
    {"box_1", "What's in the Box?", "Open a loot box.", C::equipment, "best_boxes", 1},
    {"box_50", "Box Office", "Open 50 loot boxes with one character.", C::equipment, "best_boxes", 50},
    {"box_500", "Unboxing Legend", "Open 500 loot boxes with one character.", C::equipment, "best_boxes", 500},
    {"box_super", "Super!", "Get a Super! result from a loot box.", C::equipment},
    // Quests.
    {"quest_first", "Side Job", "Reach the goal of a quest.", C::quests},
    {"quest_all", "Quest Master", "Reach the goals of all eight quests.", C::quests, "quests", 8},
    {"daily_1", "Daily Routine", "Finish a daily online quest.", C::quests},
    {"daily_30", "Creature of Habit", "Finish 30 daily online quests.", C::quests},
    {"daily_100", "Part of the Furniture", "Finish 100 daily online quests.", C::quests},
    {"weekly_10", "Week After Week", "Finish 10 weekly online quests.", C::quests},
    {"daily_streak_7", "Perfect Week", "Finish a daily online quest on seven days in a row.", C::quests},
    // Combat (counted for the players of this machine).
    {"kills_100", "Hunter", "Defeat 100 enemies.", C::combat, "kills", 100},
    {"kills_1000", "Slayer", "Defeat 1,000 enemies.", C::combat, "kills", 1000},
    {"kills_10000", "Exterminator", "Defeat 10,000 enemies.", C::combat, "kills", 10000},
    {"kills_100000", "Digital Legend", "Defeat 100,000 enemies.", C::combat, "kills", 100000},
    {"kills_250000", "Unrelenting", "Defeat 250,000 enemies.", C::combat, "kills", 250000},
    {"crowned_10", "Crown Collector", "Defeat 10 crowned enemies.", C::combat, "crowned_kills", 10},
    {"crowned_100", "Kingslayer", "Defeat 100 crowned enemies.", C::combat, "crowned_kills", 100},
    {"crowned_1000", "End of the Monarchy", "Defeat 1,000 crowned enemies.", C::combat, "crowned_kills", 1000},
    {"crit_1000", "Critical Mass", "Land 1,000 critical hits.", C::combat, "criticals", 1000},
    {"crit_10000", "Razor Sharp", "Land 10,000 critical hits.", C::combat, "criticals", 10000},
    {"crit_100000", "Precision Machine", "Land 100,000 critical hits.", C::combat, "criticals", 100000},
    {"numemon_hunter", "Numemon Hunter", "Defeat 500 Numemon.", C::combat, "numemon_kills", 500},
    {"first_defeat", "Ouch", "Be defeated for the first time.", C::combat},
    {"defeats_100", "Practice Makes Perfect", "Be defeated 100 times.", C::combat, "defeats", 100, true},
    {"raise_ally", "Second Chance", "See a defeated partner get back up in the same stage.", C::combat},
    // Time (in-game time without stage loads).
    {"time_1h", "Getting Started", "Play for 1 hour.", C::time, "play_minutes", 60},
    {"time_10h", "Dedicated", "Play for 10 hours.", C::time, "play_minutes", 600},
    {"time_100h", "Devoted", "Play for 100 hours.", C::time, "play_minutes", 6000},
    {"time_500h", "Lifer", "Play for 500 hours.", C::time, "play_minutes", 30000},
    // Together.
    {"mp_couch", "Couch Co-op", "Defeat a boss with two or more players.", C::multiplayer},
    {"mp_fullhouse", "Full House", "Defeat a boss with four players.", C::multiplayer},
    {"full_boss_10", "Dream Team", "Defeat 10 bosses online in a group of four.", C::multiplayer},
    {"online_join", "Connected", "Play an online session.", C::multiplayer},
    {"online_host", "Room Host", "Host an online session with three or more players.", C::multiplayer},
    {"online_raid", "Raid Night", "Defeat a boss in an online session.", C::multiplayer},
    {"party_follow", "Right Behind You", "Follow a party member to where they play.", C::multiplayer},
    {"guest_boss_10", "Helping Hand", "Defeat 10 bosses in someone else's game.", C::multiplayer},
    {"guest_boss_100", "Everyday Hero", "Defeat 100 bosses in someone else's game.", C::multiplayer},
    {"friend_1", "First Contact", "Make a friend online.", C::multiplayer},
    {"trade_1", "Fair Trade", "Finish a trade with another player.", C::multiplayer},
    {"event_play", "Life of the Party", "Play 30 minutes during a server event.", C::multiplayer},
};

// The online form of every achievement, in the order of kAchievements
// (docs/SEAMLESS.md 11). Events are the moments the game sees (story and
// boss credits go to every member of the instance it happened in); stats are
// the counters the server adds up (the game's own, and with the last mark the
// ones only the server writes); states are what the server reads from the
// uploaded online character. Goals are the server's units: speed limits in
// seconds of in-game time (loads excluded), lowlevel the highest level.
using OK = AchievementOnlineKind;
constexpr AchievementOnline kOnline[] = {
    {"story_apocalymon", OK::event},
    {"story_belphemon", OK::event},
    {"story_lucemon", OK::event},
    {"story_lordknightmon", OK::event},
    {"story_daemon", OK::event},
    {"clear_normal", OK::event},
    {"clear_hard", OK::event},
    {"clear_veryhard", OK::event},
    {"boss_first", OK::event},
    {"boss_blossomon", OK::event},
    {"boss_mammothmon", OK::event},
    {"boss_skullgreymon", OK::event},
    {"boss_anomalocarimon", OK::event},
    {"boss_tonosama", OK::event},
    {"boss_vine_tunnel", OK::event},
    {"boss_diaboromon", OK::event},
    {"boss_mecha_nest", OK::event},
    {"boss_dungeon_all", OK::event},
    {"boss_loop_hard", OK::event},
    {"boss_50", OK::stat, 50, "bosses_defeated"},
    {"boss_250", OK::stat, 250, "bosses_defeated"},
    {"boss_1000", OK::stat, 1000, "bosses_defeated"},
    {"nodmg_boss", OK::event},
    {"nodmg_daemon_vh", OK::event},
    {"deathless_clear", OK::event, 0, nullptr, true},
    {"solo_veryhard", OK::event, 0, nullptr, true},
    {"lowlevel_apocalymon", OK::event, 12},
    {"speed_normal", OK::event, 8 * 3600, nullptr, true},
    {"speed_fast", OK::event, 4 * 3600, nullptr, true},
    {"rookie_clear", OK::event, 0, nullptr, true},
    {"quest_veryhard", OK::event},
    {"ultimate_daemon", OK::event},
    {"ultimate_no_damage", OK::event},
    {"ultimate_solo", OK::event},
    {"rush_finals", OK::stat, 1, "rush_finals", false, true, true},
    {"rush_veryhard", OK::stat, 1, "rush_veryhard", false, true, true},
    {"rush_no_fall", OK::stat, 1, "rush_no_fall", false, true, true},
    {"rush_under_ten", OK::stat, 1, "rush_under_ten", false, true, true},
    {"weekly_first", OK::stat, 1, "challenge_weeks", false, true},
    {"weekly_ten", OK::stat, 10, "challenge_weeks", false, true},
    {"lv_10", OK::state, 10},
    {"lv_50", OK::state, 50},
    {"lv_99", OK::state, 99},
    {"lv_200", OK::state, 200},
    {"lv_500", OK::state, 300},
    {"skill_500", OK::state, 500},
    {"skill_1000", OK::state, 1000},
    {"skill_2500", OK::state, 2500},
    {"skill_3500", OK::state, 3500},
    {"skill_all_1000", OK::state, 9},
    {"form_evolve", OK::event},
    {"form_rookies", OK::state},
    {"form_eight", OK::state, 8},
    {"form_all", OK::state, 16},
    {"form_susanoomon", OK::state},
    {"form_master", OK::state, 16},
    {"form_four_100", OK::state, 4},
    {"tech_first", OK::event},
    {"tech_full", OK::event},
    {"tech_rank5", OK::event},
    {"card_first", OK::state, 1},
    {"card_rare", OK::event},
    {"card_25", OK::state, 25},
    {"card_50", OK::state, 50},
    {"bits_100k", OK::state, 100000},
    {"bits_1m", OK::state, 1000000},
    {"bits_max", OK::state, 9999999},
    {"xdata_max", OK::state, 9999},
    {"hoarder", OK::state, 36},
    {"folder_full", OK::event},
    {"item_rank5", OK::state, 5},
    {"item_pink", OK::state, 1000},
    {"numemon_free", OK::event},
    {"lexicon_complete", OK::stat, 34, "lexicon_found", false, true, true},
    {"sig_first", OK::state, 1},
    {"sig_equipped", OK::state},
    {"sig_rookies", OK::state, 4},
    {"sig_all", OK::state, 16},
    {"weapon_green", OK::state, 31},
    {"weapon_yellow", OK::state, 101},
    {"set_green", OK::state, 31},
    {"fusion_1", OK::stat, 1, "weapons_fused"},
    {"fusion_25", OK::stat, 25, "weapons_fused"},
    {"fusion_100", OK::stat, 100, "weapons_fused"},
    {"fusion_last", OK::event},
    {"box_1", OK::state, 1},
    {"box_50", OK::state, 50},
    {"box_500", OK::state, 500},
    {"box_super", OK::event},
    {"quest_first", OK::event},
    {"quest_all", OK::event},
    {"daily_1", OK::stat, 1, "quests_daily", false, true},
    {"daily_30", OK::stat, 30, "quests_daily", false, true},
    {"daily_100", OK::stat, 100, "quests_daily", false, true},
    {"weekly_10", OK::stat, 10, "quests_weekly", false, true},
    {"daily_streak_7", OK::stat, 7, "quest_streak", false, true},
    {"kills_100", OK::stat, 100, "enemies_defeated"},
    {"kills_1000", OK::stat, 1000, "enemies_defeated"},
    {"kills_10000", OK::stat, 10000, "enemies_defeated"},
    {"kills_100000", OK::stat, 100000, "enemies_defeated"},
    {"kills_250000", OK::stat, 250000, "enemies_defeated"},
    {"crowned_10", OK::stat, 10, "crowned_defeated"},
    {"crowned_100", OK::stat, 100, "crowned_defeated"},
    {"crowned_1000", OK::stat, 1000, "crowned_defeated"},
    {"crit_1000", OK::stat, 1000, "critical_hits"},
    {"crit_10000", OK::stat, 10000, "critical_hits"},
    {"crit_100000", OK::stat, 100000, "critical_hits"},
    {"numemon_hunter", OK::stat, 500, "numemon_defeated"},
    {"first_defeat", OK::event},
    {"defeats_100", OK::stat, 100, "defeats"},
    {"raise_ally", OK::event},
    {"time_1h", OK::stat, 3600, "play_seconds"},
    {"time_10h", OK::stat, 36000, "play_seconds"},
    {"time_100h", OK::stat, 360000, "play_seconds"},
    {"time_500h", OK::stat, 1800000, "play_seconds"},
    {"mp_couch", OK::event},
    {"mp_fullhouse", OK::event},
    {"full_boss_10", OK::stat, 10, "full_bosses", false, true},
    {"online_join", OK::event},
    {"online_host", OK::event},
    {"online_raid", OK::event},
    {"party_follow", OK::stat, 1, "follows_done", false, true},
    {"guest_boss_10", OK::stat, 10, "guest_bosses", false, true},
    {"guest_boss_100", OK::stat, 100, "guest_bosses", false, true},
    {"friend_1", OK::stat, 1, "friends_made", false, true},
    {"trade_1", OK::stat, 1, "trades_done", false, true},
    {"event_play", OK::stat, 1800, "event_seconds", false, true},
};
static_assert(std::size(kOnline) == std::size(kAchievements), "one online form per achievement");

constexpr AchievementCounter kCounters[] = {
    {"bits_earned", "bits_earned"},
    {"kills", "enemies_defeated"},   {"criticals", "critical_hits"}, {"numemon_kills", "numemon_defeated"},
    {"bosses", "bosses_defeated"},   {"defeats", "defeats"},         {"play_fields", "play_seconds"},
    {"crowned_kills", "crowned_defeated"}, {"fusions", "weapons_fused"},
    {"special_numemon_kills", "special_numemon_defeated"}, // (among the numemon_defeated of the same batch)
    {"ultimate_bosses", "ultimate_bosses"},
};

// The enemy records of the two special Numemon. They are Numemon like the others for every achievement; the online
// account counts them once more beside those.
constexpr bool special_numemon(int record) { return record == 636 || record == 637; }

std::string json_text(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + '"';
}

// The dungeon bosses (death script keys) and their achievements.
struct DungeonBoss {
    const char* key;
    const char* id;
};
constexpr DungeonBoss kDungeonBosses[] = {
    {"blosso", "boss_blossomon"}, {"mammos", "boss_mammothmon"}, {"skulgrey", "boss_skullgreymon"},
    {"anomalo", "boss_anomalocarimon"}, {"tonogeko", "boss_tonosama"}, {"mecha4", "boss_vine_tunnel"},
    {"diabolo", "boss_diaboromon"}, {"mecha5", "boss_mecha_nest"}, {"ldknight", nullptr},
};

// The 13 bosses of "Full Circle", as boss_defeated names them: those of the
// nine dungeons and the four of the boss stages. (The scripts mark the same 13
// with the flags 598-610, on Hard and Very Hard.)
constexpr const char* kLoopBosses[] = {"blosso", "mammos",   "skulgrey", "anomalo", "tonogeko", "mecha4", "diabolo",
                                       "mecha5", "ldknight", "apocaly",  "belvam",  "luce",     "devl3"};
constexpr std::uint32_t kLoopAll = (1u << std::size(kLoopBosses)) - 1;
static_assert(std::size(kLoopBosses) == 13);

constexpr std::int64_t kFieldsPerHour = 215784; // 59.94 fields per second

bool starts_with(std::string_view text, std::string_view prefix) {
    if (text.size() < prefix.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(text[i])) != prefix[i]) return false;
    return true;
}

// The signature weapons' entries. Only the old whole-table shuffle moves them.
bool is_signature(std::string_view id) { return id.starts_with("sig_"); }

// An achievement id as the list writes them.
bool id_text(std::string_view key) {
    return !key.empty() && key.size() < 64 &&
           std::all_of(key.begin(), key.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

} // namespace

const char* achievement_category_name(AchievementCategory category) {
    switch (category) {
    case C::story: return "Story";
    case C::bosses: return "Bosses";
    case C::challenge: return "Challenges";
    case C::growth: return "Levels";
    case C::forms: return "Forms";
    case C::techniques: return "Techniques";
    case C::collection: return "Collection";
    case C::equipment: return "Equipment";
    case C::quests: return "Quests";
    case C::combat: return "Combat";
    case C::time: return "Time";
    case C::multiplayer: return "Together";
    }
    return "";
}

std::span<const AchievementDef> achievement_list() { return kAchievements; }

const AchievementDef* find_achievement(std::string_view id) {
    for (const auto& def : kAchievements)
        if (id == def.id) return &def;
    return nullptr;
}

const char* achievement_online_kind_name(AchievementOnlineKind kind) {
    switch (kind) {
    case OK::event: return "event";
    case OK::stat: return "stat";
    case OK::state: return "state";
    }
    return "";
}

const char* achievement_category_key(AchievementCategory category) {
    switch (category) {
    case C::story: return "story";
    case C::bosses: return "boss";
    case C::challenge: return "challenge";
    case C::growth: return "level";
    case C::forms: return "digivolution";
    case C::techniques: return "technique";
    case C::collection: return "collection";
    case C::equipment: return "equipment";
    case C::quests: return "quest";
    case C::combat: return "combat";
    case C::time: return "time";
    case C::multiplayer: return "multiplayer";
    }
    return "";
}

std::span<const AchievementOnline> achievement_online_list() { return kOnline; }

const AchievementOnline* find_achievement_online(std::string_view id) {
    for (const auto& online : kOnline)
        if (id == online.id) return &online;
    return nullptr;
}

std::span<const AchievementCounter> achievement_online_counters() { return kCounters; }

std::string achievement_catalogue_json() {
    std::string out = "{\n  \"format\": \"dw4-achievements/1\",\n";
    out += "  \"source\": \"src/game/achievements.cpp (dw4_achievements_tests --export)\",\n";
    out += "  \"signatureForms\": [";
    for (std::size_t i = 0; i < std::size(kSignatureForms); ++i) out += (i ? ", " : "") + std::to_string(kSignatureForms[i]);
    out += "],\n  \"achievements\": [\n";
    for (std::size_t i = 0; i < std::size(kAchievements); ++i) {
        const auto& def = kAchievements[i];
        const auto& online = kOnline[i];
        out += "    {\"id\": " + json_text(def.id) + ", \"title\": " + json_text(def.title) + ", \"description\": " +
               json_text(def.description) + ", \"category\": " + json_text(achievement_category_key(def.category)) +
               ", \"kind\": " + json_text(achievement_online_kind_name(online.kind)) +
               ", \"goal\": " + (online.goal ? std::to_string(online.goal) : std::string("null")) +
               ", \"stat\": " + (online.server_stat ? json_text(online.server_stat) : std::string("null")) +
               ", \"ownerOnly\": " + (online.owner_only ? "true" : "false") + ", \"hidden\": " + (def.hidden ? "true" : "false") +
               ", \"onlineOnly\": " + (online.online_only ? "true" : "false") + "}";
        out += i + 1 < std::size(kAchievements) ? ",\n" : "\n";
    }
    out += "  ]\n}\n";
    return out;
}

const char* achievement_gate_text(AchievementGate gate) {
    switch (gate) {
    case AchievementGate::open: return "Achievements count.";
    case AchievementGate::disabled: return "Achievements are switched off.";
    case AchievementGate::cheats: return "Paused: a cheat is on in this stage.";
    case AchievementGate::rebalancing: return "Paused: rebalancing is not at 100%.";
    case AchievementGate::save_state: return "Paused until the next stage: a save state was loaded.";
    case AchievementGate::replay: return "Paused while a save state replays.";
    case AchievementGate::test_run: return "Off in test runs.";
    case AchievementGate::bot: return "Off while a bot plays.";
    }
    return "";
}

AchievementPlayer achievement_player(const engine::GameSystem& system, int slot) {
    AchievementPlayer seen;
    if (slot < 0 || slot >= int(system.players.size())) return seen;
    const auto& player = system.players[std::size_t(slot)];
    const auto& stats = player.stats;
    seen.joined = player.joined && stats.ready;
    seen.unique = player.unique;
    seen.level = stats.level;
    seen.exp = stats.exp;
    seen.species = stats.species;
    seen.hp = player.hp;
    seen.max_hp = player.max_hp;
    seen.level_cap = stats.level_cap;
    seen.grade_cap = stats.grade_cap;
    seen.bits = player.bits;
    seen.bank_bits = player.bank_bits;
    seen.xdata = player.xdata;
    seen.boxes = int(player.boxes_opened);
    seen.techniques = int(player.wazalist.size());

    // Forms, their levels and the best value of each skill in any reached form.
    const bool in_form = stats.species >= 0 && stats.species < int(seen.forms.size());
    for (const auto& [species, reached] : player.base_isuse)
        if (species >= 0 && species < int(seen.forms.size()) && reached) seen.forms[std::size_t(species)] = true;
    std::copy_n(player.base_level.begin(), seen.form_levels.size(), seen.form_levels.begin());
    std::array<int, 9> skills{};
    const auto keep_best = [&](const std::array<int, 9>& form) {
        for (std::size_t k = 0; k < skills.size(); ++k) skills[k] = std::max(skills[k], form[k]);
    };
    for (std::size_t f = 0; f < seen.forms.size(); ++f)
        if (seen.forms[f]) keep_best(player.base_skill[f]);
    if (in_form) {
        auto& level = seen.form_levels[std::size_t(stats.species)];
        level = std::max(level, stats.level);
        keep_best(stats.skill);
    }
    for (const int skill : skills) {
        seen.best_skill = std::max(seen.best_skill, skill);
        seen.skills_1000 += skill >= 1000 ? 1 : 0;
    }

    // Devices. The unidentified rows show no colour, whatever their +N.
    const auto identified = [](const engine::ItemDevice& d) {
        return !(d.type == 0 && d.record == 276) && !(d.type == 1 && d.record == 31) && !(d.type == 2 && d.record == 44);
    };
    seen.devices = int(player.devices.size());
    for (const auto& device : player.devices) {
        seen.best_rank = std::max(seen.best_rank, device.rank);
        seen.best_value = std::max(seen.best_value, device.value);
    }
    for (const auto* place : {&player.devices, &player.bank_devices})
        for (const auto& device : *place) {
            if (device.type != 0 || !identified(device)) continue;
            seen.best_weapon_value = std::max(seen.best_weapon_value, device.value);
            if (signature_form(device.record) >= 0) seen.signatures |= std::uint16_t(1u << (device.record - kSignatureFirst));
        }
    // Equipped: any of the three Power Sockets, the Core's and the Board's place.
    int weapon = 0, core = 0, board = 0;
    for (const int index : player.power_socket)
        if (const auto* d = player.device(index); d && d->type == 0 && identified(*d)) {
            weapon = std::max(weapon, d->value);
            // (The extra form has none of its own: the signature weapon of the form whose weapons it fights with does not count.)
            seen.signature_equipped |= in_form && signature_form(d->record) == stats.species;
        }
    for (const int index : player.main_slot)
        if (const auto* d = player.device(index); d && d->type == 1 && identified(*d)) core = std::max(core, d->value);
    for (const int index : player.sub_slot)
        if (const auto* d = player.device(index); d && d->type == 2 && identified(*d)) board = std::max(board, d->value);
    seen.gear_min_value = std::min({weapon, core, board});
    return seen;
}

std::int64_t AchievementProfile::stat(std::string_view key) const {
    const auto found = stats.find(std::string(key));
    return found == stats.end() ? 0 : found->second;
}

namespace {
// The rules by the key's beginning, the longest first where two fit; `most`:
// a counter that stops there (0: none).
struct ProfileRuleRow {
    std::string_view prefix;
    ProfileRule rule;
    std::int64_t most = 0;
};
constexpr ProfileRuleRow kProfileRules[] = {
    {"lex.kills.", ProfileRule::add},      {"lex.crowned.", ProfileRule::add}, {"lex.wins.", ProfileRule::add},
    {"lex.fell.", ProfileRule::add, 10},   {"lex.at.", ProfileRule::join},     {"lex.first.", ProfileRule::earliest},
    {"lex.before", ProfileRule::highest},  {"run.", ProfileRule::lowest},      {"rush.", ProfileRule::lowest},
};
const ProfileRuleRow* profile_rule_row(std::string_view key) {
    for (const auto& row : kProfileRules)
        if (key.starts_with(row.prefix)) return &row;
    return nullptr;
}
} // namespace

ProfileRule profile_rule(std::string_view key) {
    const auto* row = profile_rule_row(key);
    return row ? row->rule : ProfileRule::none;
}

bool AchievementProfile::record(std::string_view key, std::int64_t value) {
    const auto* row = profile_rule_row(key);
    // (0 says nothing under every rule but "highest", where it marks that the
    // key is there: lex.before.)
    if (!row || value < 0 || (value == 0 && row->rule != ProfileRule::highest) || key.size() >= 64) return false;
    const auto [place, fresh] = stats.try_emplace(std::string(key), 0);
    auto& held = place->second;
    std::int64_t next = held;
    switch (row->rule) {
    case ProfileRule::none: break;
    case ProfileRule::add: next = held > std::numeric_limits<std::int64_t>::max() - value ? held : held + value; break;
    case ProfileRule::highest: next = std::max(held, value); break;
    case ProfileRule::lowest:
    case ProfileRule::earliest: next = held > 0 ? std::min(held, value) : value; break;
    case ProfileRule::join: next = held | value; break;
    }
    if (row->most > 0) next = std::min(next, std::max(held, row->most));
    const bool changed = fresh || next != held;
    held = next;
    return changed;
}

std::string AchievementProfile::serialize() const {
    std::ostringstream out;
    out << "DW4PROFILE 1\n";
    for (const auto& [id, time] : unlocked) out << "unlock " << id << ' ' << time << '\n';
    for (const auto& [id, time] : unlocked_randomizer) out << "unlock_randomizer " << id << ' ' << time << '\n';
    for (const auto& [key, value] : stats) out << "stat " << key << ' ' << value << '\n';
    const auto line_of = [&](const char* kind, std::int64_t key, const Character& c) {
        out << kind << ' ' << key << ' ' << c.play_frames << ' ' << c.defeats << ' ' << int(c.from_start) << ' ' << int(c.assisted)
            << ' ' << int(c.coop_very_hard) << ' ' << int(c.beyond_rookie) << '\n';
    };
    for (const auto& [unique, c] : characters) line_of("char", unique, c);
    for (const auto& [number, c] : numbered) line_of("online_char", number, c); // (a game before 0.4.0 keeps the line as it is)
    for (const auto& line : unknown_lines) out << line << '\n';
    out << "end\n"; // a complete file (save: only a complete one becomes the .bak)
    return out.str();
}

std::optional<AchievementProfile> AchievementProfile::parse(std::string_view text) {
    std::istringstream in{std::string(text)};
    std::string line;
    if (!std::getline(in, line) || line.rfind("DW4PROFILE ", 0) != 0) return std::nullopt;
    AchievementProfile profile;
    while (std::getline(in, line)) {
        std::istringstream fields(line);
        std::string kind, key;
        if (!(fields >> kind)) continue;
        if (kind == "unlock" || kind == "unlock_randomizer") {
            std::int64_t time = 0;
            if (fields >> key >> time && id_text(key))
                (kind == "unlock" ? profile.unlocked : profile.unlocked_randomizer)[key] = time;
        } else if (kind == "stat") {
            std::int64_t value = 0;
            if (fields >> key >> value && !key.empty() && key.size() < 64) profile.stats[key] = value;
        } else if (kind == "char" || kind == "online_char") {
            std::int64_t key_number = 0;
            Character c;
            int from_start = 0, assisted = 0, coop = 0, beyond = 0;
            if (fields >> key_number >> c.play_frames >> c.defeats >> from_start >> assisted >> coop >> beyond) {
                c.from_start = from_start != 0;
                c.assisted = assisted != 0;
                c.coop_very_hard = coop != 0;
                c.beyond_rookie = beyond != 0;
                if (kind == "online_char") profile.numbered[key_number] = c;
                else if (key_number >= 0 && key_number <= 0xFFFFFFFFLL) profile.characters[std::uint32_t(key_number)] = c;
            }
        } else if (kind != "end" && line.size() <= 512 && profile.unknown_lines.size() < 1000) {
            if (line.back() == '\r') line.pop_back();
            profile.unknown_lines.push_back(line);
        }
    }
    // A profile from before the extra form counted has only the sixteen's number.
    if (const auto forms = profile.stat("best_forms"); forms > profile.stat(kAnyForms)) profile.stats[kAnyForms] = forms;
    return profile;
}

std::optional<AchievementProfile> AchievementProfile::load(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream text;
    text << in.rdbuf();
    return parse(text.str());
}

bool AchievementProfile::save(const std::filesystem::path& file) const {
    // The atomic save write (flushed, read back; the previous file becomes the
    // .bak only when it is a complete profile).
    const auto text = serialize();
    const auto complete = [](std::span<const std::uint8_t> bytes) {
        const std::string_view content(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return content.starts_with("DW4PROFILE ") && content.ends_with("\nend\n");
    };
    return dw4::save::write_file_atomic(file, std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()), true, nullptr, complete);
}

bool AchievementTracker::unlocked(std::string_view id, bool randomizer) const {
    const auto& map = randomizer ? profile_.unlocked_randomizer : profile_.unlocked;
    return map.count(std::string(id)) != 0;
}

void AchievementTracker::unlock(const char* id, bool randomizer, std::int64_t now, std::vector<AchievementUnlock>& out) {
    auto& map = randomizer ? profile_.unlocked_randomizer : profile_.unlocked;
    if (!map.try_emplace(id, now).second) return;
    dirty_ = true;
    out.push_back({find_achievement(id), randomizer});
}

void AchievementTracker::add_stat(const char* key, std::int64_t amount) {
    profile_.stats[key] += amount;
    dirty_ = true;
}

void AchievementTracker::max_stat(const char* key, std::int64_t value) {
    auto& stat = profile_.stats[key];
    if (value > stat) {
        stat = value;
        dirty_ = true;
    }
}

const AchievementProfile::Character* AchievementTracker::own_character(std::uint32_t unique) const {
    if (own_number_) {
        const auto found = profile_.numbered.find(own_number_);
        return found == profile_.numbered.end() ? nullptr : &found->second;
    }
    const auto found = profile_.characters.find(unique);
    return found == profile_.characters.end() ? nullptr : &found->second;
}

AchievementProfile::Character& AchievementTracker::character(const AchievementPlayer& p, bool own) {
    const bool begins = p.level <= 1 && p.exp == 0;
    const bool numbered = own && own_number_;
    AchievementProfile::Character* entry = nullptr;
    bool fresh = false;
    if (numbered) {
        const auto [it, made] = profile_.numbered.try_emplace(own_number_);
        entry = &it->second;
        fresh = made;
        // (What 0.3.2 kept of box 1's character by its UNIQUE. One that only begins has none: another one's UNIQUE is the same.)
        // And when 0.3.2 was played in between: it began one in the middle of the story, with what was played there.
        if (const auto old = profile_.characters.find(p.unique);
            old_entry_ && !begins && old != profile_.characters.end() && (fresh || !old->second.from_start)) {
            const auto was = old->second;
            profile_.characters.erase(old);
            if (fresh) {
                *entry = was;
            } else {
                entry->play_frames += was.play_frames;
                entry->defeats += was.defeats;
                entry->assisted |= was.assisted;
                entry->coop_very_hard |= was.coop_very_hard;
                entry->beyond_rookie |= was.beyond_rookie;
            }
            fresh = false;
            dirty_ = true;
        }
    } else {
        const auto [it, made] = profile_.characters.try_emplace(p.unique);
        entry = &it->second;
        fresh = made;
    }
    if (fresh) {
        entry->from_start = begins;
        dirty_ = true;
    }
    return *entry;
}

void observe_finals(AchievementStep& step, const engine::timed::State& run, bool assisted) {
    step.finals_difficulty = -1;
    step.finals_no_fall = false;
    step.finals_under_ten = false;
    if (!run.summary() || !run.cleared || run.invalid || assisted || run.wait != 599 ||
        run.rules.kind != engine::timed::Kind::finals || run.rules.course != 1 || run.rules.difficulty > engine::kMaxDifficulty)
        return;
    step.finals_difficulty = run.rules.difficulty;
    step.finals_no_fall = run.falls == 0;
    const auto ms = engine::timed::milliseconds(run.total());
    step.finals_under_ten = ms > 0 && ms < 600000;
}

std::vector<AchievementUnlock> AchievementTracker::observe(const AchievementStep& step, std::span<const engine::PortEvent> events,
                                                           AchievementGate gate, bool randomizer, std::int64_t now) {
    std::vector<AchievementUnlock> out;
    story_finish_ = -1;
    // A new stage: its damage record starts over.
    if (step.stage_serial != stage_serial_ || step.stage_undone != stage_undone_) {
        stage_serial_ = step.stage_serial;
        stage_undone_ = step.stage_undone;
        stage_damage_ = false;
        have_last_ = false;
        stage_bosses_.clear();
        stage_finished_ = false;
    }
    // "Full Circle" starts over at the title and with every character made or
    // called for the story's place (whatever the gate says).
    if (starts_with(step.stage, "stagis10")) boss_loop_ = 0;
    for (const auto& e : events)
        if ((e.kind == Kind::new_character || e.kind == Kind::character_called) && e.slot == step.own_slot) boss_loop_ = 0;
    // The story character: player 1 offline, this machine's player online.
    const auto& p1 = step.players[std::size_t(std::clamp(step.own_slot, 0, 3))];
    // (Two HP of the same scale: the level sync puts a guest's HP into the
    // small bar, which is no damage.)
    bool local_alive_hp_loss = false;
    for (int slot = 0; slot < 4; ++slot) {
        const auto& p = step.players[std::size_t(slot)];
        const std::array<int, 2> scale{p.level_cap, p.grade_cap};
        if (have_last_ && p.joined && p.local && scale == last_scale_[std::size_t(slot)] && p.hp < last_hp_[std::size_t(slot)]) local_alive_hp_loss = true;
        last_scale_[std::size_t(slot)] = scale;
    }
    if (local_alive_hp_loss) stage_damage_ = true;
    // A partner defeated in this stage got back up.
    bool partner_raised = false;
    int joined = 0;
    for (int slot = 0; slot < 4; ++slot) {
        const auto& p = step.players[std::size_t(slot)];
        joined += p.joined ? 1 : 0;
        if (have_last_ && p.joined && last_hp_[std::size_t(slot)] == 0 && p.hp > 0) partner_raised = true;
    }
    for (int slot = 0; slot < 4; ++slot) last_hp_[std::size_t(slot)] = step.players[std::size_t(slot)].hp;
    have_last_ = true;

    if (step.live) {
        const int part = !engine::is_ultimate(step.difficulty) ? 0
                       : starts_with(step.stage, "stagbs04") ? 1
                       : starts_with(step.stage, "stagbs05") ? 2
                       : starts_with(step.stage, "stagbs06") ? 3 : 0;
        if (part != ultimate_part_) {
            if (part == 1) {
                ultimate_player_ = p1.unique;
                ultimate_randomizer_ = randomizer;
                ultimate_solo_ = ultimate_clean_ = true;
            } else if (!part || part != ultimate_part_ + 1) {
                ultimate_solo_ = ultimate_clean_ = false;
            }
            ultimate_part_ = part;
        }
        if (part) {
            if (!p1.joined || !p1.local || p1.unique != ultimate_player_ || randomizer != ultimate_randomizer_ || gate != AchievementGate::open)
                ultimate_solo_ = ultimate_clean_ = false;
            if (joined != 1 || step.online_players > 1) ultimate_solo_ = false;
            if (stage_damage_ || p1.hp <= 0) ultimate_clean_ = false;
        }
    }

    // The characters of this machine: a closed gate marks them assisted.
    if (gate == AchievementGate::disabled || gate == AchievementGate::test_run || gate == AchievementGate::replay ||
        gate == AchievementGate::bot)
        return out;
    // A skip's NEXTSTAGE step no longer presents a picture. Charge just
    // the skipped fields even on that non-live step, once per local rider
    // and once for the profile. The speed goals read these same clocks.
    const int played = int(step.live) + engine::skipped_ride_fields(events);
    for (const auto& p : step.players) {
        if (!p.joined || !p.local || !played) continue;
        auto& c = character(p, &p == &p1);
        if (gate != AchievementGate::open && !c.assisted) {
            c.assisted = true;
            dirty_ = true;
        }
        c.play_frames += played;
        dirty_ = true;
        if (p.species >= 4 && !c.beyond_rookie) {
            c.beyond_rookie = true;
            dirty_ = true;
        }
        if (step.difficulty == 2 && (joined > 1 || step.online_players > 1) && !c.coop_very_hard) {
            c.coop_very_hard = true;
            dirty_ = true;
        }
    }
    if (gate != AchievementGate::open) return out;
    auto give = [&](const char* id) { unlock(id, randomizer, now, out); };
    if (step.live && step.lexicon_complete) give("lexicon_complete");
    if (!step.shared_story && !randomizer && step.finals_difficulty >= 0) {
        give("rush_finals");
        if (step.finals_difficulty == 2) give("rush_veryhard");
        if (step.finals_no_fall) give("rush_no_fall");
        if (step.finals_under_ten) give("rush_under_ten");
    }

    // In-game time: the profile's minutes.
    if (played) {
        add_stat("play_fields", played);
        const std::int64_t minutes = profile_.stat("play_fields") * 60 / kFieldsPerHour;
        max_stat("play_minutes", minutes);
    }

    bool local_player = false;
    for (const auto& p : step.players) local_player |= p.joined && p.local;
    auto local_slot = [&](int slot) { return slot >= 0 && slot < 4 && step.players[std::size_t(slot)].local; };
    const AchievementProfile::Character* story_character = nullptr;
    if (p1.joined && p1.local) story_character = own_character(p1.unique);
    // The story finished on a difficulty (Daemon's fall sets 406 + it; a
    // flag set before this profile existed does not rise again, the boss
    // event still comes).
    auto story_clear = [&](int difficulty) {
        // Ultimate shares the retail scripts but earns its own clear below.
        if (difficulty < 0 || difficulty > 2 || engine::is_ultimate(step.difficulty)) return;
        // A final blow and the script's clear flag can be separate frames.
        // Capture the first one in this visit, even after a guest unlock.
        if (!stage_finished_ && step.difficulty == difficulty && starts_with(step.stage, "stagbs06")) {
            stage_finished_ = true;
            story_finish_ = difficulty;
        }
        give(difficulty == 0 ? "clear_normal" : difficulty == 1 ? "clear_hard" : "clear_veryhard");
        // (Online the story is the room owner's: a guest gets the clear, never its challenges.)
        if (!step.story_owner || !story_character || !story_character->from_start || story_character->assisted) return;
        if (story_character->defeats == 0) give("deathless_clear");
        if (!story_character->beyond_rookie) give("rookie_clear");
        if (story_character->play_frames < 8 * kFieldsPerHour) give("speed_normal");
        if (story_character->play_frames < 4 * kFieldsPerHour) give("speed_fast");
        if (difficulty == 2 && !story_character->coop_very_hard) give("solo_veryhard");
    };

    bool numemon_rose = false; // a Numemon freed in this step (flags 89..98)
    std::int64_t numemon_mask_rose = 0; // which (bit n: flag 89 + n), for the online mask
    for (const auto& e : events) {
        switch (e.kind) {
        case Kind::boss_defeated: {
            if (!local_player) break;
            // A boss hit again while it falls (the defeat flag is set once
            // more) is still the one of this stage visit.
            if (std::find(stage_bosses_.begin(), stage_bosses_.end(), e.text) != stage_bosses_.end()) break;
            stage_bosses_.push_back(e.text);
            add_stat("bosses", 1);
            give("boss_first");
            const bool ultimate = engine::is_ultimate(step.difficulty) && e.value == step.difficulty;
            if (ultimate && ((e.text == "apocaly" && starts_with(step.stage, "stagbs01")) ||
                             (e.text == "belvam" && starts_with(step.stage, "stagbs02")) ||
                             (e.text == "luce" && starts_with(step.stage, "stagbs03")) ||
                             (e.text == "devl3" && starts_with(step.stage, "stagbs06"))))
                add_stat("ultimate_bosses", 1);
            if (e.text == "apocaly") {
                give("story_apocalymon");
                if (p1.joined && p1.local && p1.level <= 12) give("lowlevel_apocalymon");
            } else if (e.text == "belvam") {
                give("story_belphemon");
            } else if (e.text == "luce") {
                give("story_lucemon");
            } else if (e.text == "devl3") {
                give("story_daemon");
                if (step.difficulty == 2 && e.value == 2 && !stage_damage_) give("nodmg_daemon_vh");
                if (ultimate && starts_with(step.stage, "stagbs06")) {
                    give("ultimate_daemon");
                    if (ultimate_part_ == 3 && ultimate_clean_ && !stage_damage_) give("ultimate_no_damage");
                    if (ultimate_part_ == 3 && ultimate_solo_ && joined == 1 && step.online_players <= 1) give("ultimate_solo");
                }
                // (extra 1: fallen before in this story; that is no second finish.)
                if (e.extra == 0 && !ultimate) story_clear(e.value);
            }
            // (The quest dungeons' bosses have the dungeons' names, but the
            // game itself does not count them for the round of 13 either.)
            if (e.value >= 1 && !starts_with(step.stage, "dngq"))
                for (std::size_t i = 0; i < std::size(kLoopBosses); ++i)
                    if (e.text == kLoopBosses[i]) boss_loop_ |= 1u << i;
            if (boss_loop_ == kLoopAll) give("boss_loop_hard");
            for (std::size_t i = 0; i < std::size(kDungeonBosses); ++i) {
                if (e.text != kDungeonBosses[i].key) continue;
                if (kDungeonBosses[i].id) give(kDungeonBosses[i].id);
                if (e.text == "ldknight" && starts_with(step.stage, "dng412")) give("story_lordknightmon");
                const std::int64_t bit = std::int64_t(1) << i;
                const std::int64_t mask = profile_.stat("dungeon_boss_mask") | bit;
                profile_.stats["dungeon_boss_mask"] = mask;
                std::int64_t count = 0;
                for (std::size_t b = 0; b < std::size(kDungeonBosses); ++b) count += (mask >> b) & 1;
                max_stat("dungeon_bosses", count);
                if (count >= 9) give("boss_dungeon_all");
                dirty_ = true;
            }
            if (!stage_damage_) give("nodmg_boss");
            if (joined >= 2) give("mp_couch");
            if (joined >= 4) give("mp_fullhouse");
            if (step.online && step.online_players >= 2) give("online_raid");
            break;
        }
        case Kind::story_flag:
            if (local_player && e.extra != 0 && e.value >= 406 && e.value <= 408) story_clear(e.value - 406);
            if (e.extra != 0 && e.value >= 89 && e.value <= 98) {
                numemon_rose = true;
                numemon_mask_rose |= std::int64_t(1) << (e.value - 89);
            }
            break;
        case Kind::enemy_defeated:
            if (!local_slot(e.slot)) break;
            add_stat("kills", 1);
            if (e.extra == 1) add_stat("crowned_kills", 1);
            if (starts_with(e.text, "e_nume")) {
                add_stat("numemon_kills", 1);
                if (special_numemon(e.value)) add_stat("special_numemon_kills", 1);
            }
            break;
        case Kind::critical_hit:
            if (local_slot(e.slot)) add_stat("criticals", 1);
            break;
        case Kind::player_defeated:
            if (!local_slot(e.slot)) break;
            give("first_defeat");
            add_stat("defeats", 1);
            // (A guest the level sync lowers falls with the host's strength:
            // that ends no "Never Fallen" of his own story.)
            if (const auto& fallen = step.players[std::size_t(e.slot)]; !fallen.lowered())
                ++character(fallen, &fallen == &p1).defeats;
            break;
        case Kind::digivolution:
        case Kind::form_reached:
            if (local_slot(e.slot) && e.value >= 4) give("form_evolve");
            if (local_slot(e.slot) && e.value == 15) give("form_susanoomon");
            break;
        case Kind::technique:
            if (!local_slot(e.slot)) break;
            give("tech_first");
            if (e.extra >= 4) give("tech_rank5");
            break;
        case Kind::card:
            // (Cards are kept in player 1's record; online the shops are solo hub stages.)
            if (!local_player || step.own_slot != 0) break;
            give("card_first");
            if (e.extra >= 2) give("card_rare");
            break;
        case Kind::quest_done: {
            if (!local_player || e.value < 1 || e.value > 8) break;
            give("quest_first");
            const std::int64_t mask = profile_.stat("quest_mask") | (std::int64_t(1) << (e.value - 1));
            profile_.stats["quest_mask"] = mask;
            std::int64_t count = 0;
            for (int q = 0; q < 8; ++q) count += (mask >> q) & 1;
            max_stat("quests", count);
            if (count >= 8) give("quest_all");
            if (step.difficulty == 2 && step.stage.size() >= 8 && (step.stage.back() == 'v' || step.stage.back() == 'V') &&
                starts_with(step.stage, "dngq"))
                give("quest_veryhard");
            dirty_ = true;
            break;
        }
        case Kind::level_up:
            break; // levels are read from the state below
        case Kind::new_character:
            break; // (the randomizer's bond, game_main)
        case Kind::character_called:
            break; // (the online character's Game Start, online_run)
        case Kind::bits_earned:
            if (local_slot(e.slot) && e.value > 0) add_stat("bits_earned", e.value);
            break;
        case Kind::option_changed:
        case Kind::save_keeper:
        case Kind::gear_restored:
        case Kind::bits_stowed:
            break;
        case Kind::pickup_banked:
            if (local_slot(e.slot)) give("folder_full");
            break;
        case Kind::pickup_refused: // (value 1: the Device Folder; also the notice of folder_notice.hpp)
            if (local_slot(e.slot) && e.value == 1) give("folder_full");
            break;
        case Kind::weapon_fused:
            if (!local_slot(e.slot)) break;
            add_stat("fusions", 1);
            if (e.value % 25 == 24) give("fusion_last");
            break;
        case Kind::loot_opened:
            if (local_slot(e.slot) && e.extra == int(engine::LootLuck::super)) give("box_super");
            break;
        case Kind::xdata_bonus:
            break; // (the event's notice, event_notice.hpp)
        case Kind::weapon_switched:
            break; // (the weapon window, hud_weapon_window.hpp)
        case Kind::damage_dealt:
            break; // (the results after a boss, run_tracker.hpp)
        case Kind::ride_skipped:
            break; // already accounted for above
        case Kind::practice_damage:
        case Kind::exp_earned:
            break; // (the optional combat meter only)
        case Kind::extra_form_unlocked:
            break; // (its notice, form_notice.hpp; the forms are counted from the state below)
        case Kind::card_written:
            break; // (the online character's upload, online_run; no achievement counts card writes)
        }
    }

    // State rules for this machine's players.
    for (const auto& p : step.players) {
        if (!p.joined || !p.local) continue;
        // (The highest level of any reached form, as the server counts it: a form can stand above the one in use.)
        int best_level = p.level;
        for (std::size_t f = 0; f < p.forms.size(); ++f)
            if (p.forms[f]) best_level = std::max(best_level, p.form_levels[f]);
        max_stat("best_level", best_level);
        // (All sixteen forms, reached or at 99, are the disc's own sixteen.)
        int forms = 0, any_forms = 0, forms_99 = 0, forms_100 = 0;
        for (std::size_t f = 0; f < p.forms.size(); ++f) {
            if (!p.forms[f]) continue;
            const bool regular = f < std::size_t(engine::extra_forms::first);
            ++any_forms;
            forms += regular ? 1 : 0;
            forms_99 += regular && p.form_levels[f] >= 99 ? 1 : 0;
            forms_100 += p.form_levels[f] >= 100 ? 1 : 0;
        }
        max_stat("best_forms", forms);
        max_stat(kAnyForms, any_forms);
        max_stat("best_forms_99", forms_99);
        max_stat("best_forms_100", forms_100);
        max_stat("best_skill", p.best_skill);
        max_stat("best_skills_1000", p.skills_1000);
        max_stat("best_xdata", p.xdata);
        max_stat("best_boxes", p.boxes);
        // Only the old table shuffle can hand out signature weapons.
        if (!randomizer || step.fixed_signatures) {
            max_stat("best_signatures", std::popcount(p.signatures));
            max_stat("best_rookie_signatures", std::popcount(std::uint16_t(p.signatures & 0xF)));
            if (p.signature_equipped) give("sig_equipped");
        }
        if (p.best_weapon_value >= 31) give("weapon_green");
        if (p.best_weapon_value >= 101) give("weapon_yellow");
        if (p.gear_min_value >= 31) give("set_green");
        if (p.forms[0] && p.forms[1] && p.forms[2] && p.forms[3]) give("form_rookies");
        if (p.techniques >= 6) give("tech_full");
        const std::int64_t bits = std::int64_t(p.bits) + p.bank_bits;
        if (bits >= 100000) give("bits_100k");
        if (bits >= 1000000) give("bits_1m");
        if (p.bits >= 9999999) give("bits_max");
        if (p.devices >= 36) give("hoarder");
        if (p.best_rank >= 5) give("item_rank5");
        if (p.best_value >= 1000) give("item_pink");
    }
    if (local_player) {
        max_stat("best_cards", step.cards);
        // Online the flags come with the room story: only the Numemon this
        // account freed in its own live steps count (round G-core, docs/
        // SEAMLESS.md 8.8: a mask in the profile, as quest_mask; freeing the
        // tenth where the owner freed nine is one, not Numemon Liberator).
        if (!step.shared_story) max_stat("numemon_freed", step.numemon_freed);
        else if (numemon_mask_rose) {
            const std::int64_t mask = profile_.stat("numemon_mask") | numemon_mask_rose;
            profile_.stats["numemon_mask"] = mask;
            dirty_ = true;
            max_stat("numemon_freed", std::popcount(std::uint64_t(mask)));
        }
    }
    if (partner_raised && joined >= 2 && local_player) give("raise_ally");
    if (step.online && step.joined_other && local_player) give("online_join");
    if (step.online && step.hosting && step.online_players >= 3) give("online_host");
    // Counter goals.
    for (const auto& def : kAchievements)
        if (def.stat && def.goal > 0 && profile_.stat(def.stat) >= def.goal &&
            !(randomizer && !step.fixed_signatures && is_signature(def.id))) give(def.id);
    return out;
}

} // namespace dw4::game
