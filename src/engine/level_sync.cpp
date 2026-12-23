// The level sync's arithmetic (dw4/engine/level_sync.hpp).
#include "dw4/engine/level_sync.hpp"

#include <algorithm>
#include <iterator>
#include <string_view>

namespace dw4::engine {
namespace {
// --- The rows of the item tables ---
// weapon: ten lines of 25 grades, the light ones (0, 25, 50, 75) from skill 1
// on, the others from 90 (175 Crush, 200 Shot) or 210 (100 Blunt, 125 Slash,
// 150 Stab, 225 Bash); then 16 signature weapons, one per form, which ask for
// 2500; then the start weapons, which ask for nothing; 276 is the unknown one.
constexpr int kSignatureWeapon = 250, kStartWeapon = 266, kWeaponEnd = 276;
constexpr int kSignatureLine[kStartWeapon - kSignatureWeapon] = {0,   25,  50,  75,  100, 100, 125, 125,
                                                                 150, 150, 175, 175, 200, 200, 200, 225};
// Where a line goes whose first grade asks for too much already: the light
// line of the same skill. Crush and Shot have none: their start weapon.
constexpr int kLighterLine[kSignatureWeapon / kWeaponLineRows] = {0, 25, 50, 75, 0, 25, 50, 274, 275, 75};

constexpr int weapon_line(int record) {
    return record < kSignatureWeapon ? record / kWeaponLineRows * kWeaponLineRows : kSignatureLine[record - kSignatureWeapon];
}

// The rows of a Core's or a Board's family, up to its own grade; first -1: no
// family. The special ones (level 93) go to the family that fills the same
// columns.
struct Family {
    int first = -1, last = -1;
};

constexpr Family core_family(int record) {
    if (record >= 0 && record < 3 * kCoreFamilyRows) return {record / kCoreFamilyRows * kCoreFamilyRows, record};
    switch (record) {
    case 27:            // Invincible
    case 30:            // Talis of Order
        return {0, 8};  // Brave
    case 28: return {9, 17};  // Mythlandia: Cipher
    case 29: return {18, 26}; // Rainbow Veil: Element
    default: return {};
    }
}

constexpr Family board_family(int record) {
    if (record >= 0 && record < 14 * kBoardFamilyRows) return {record / kBoardFamilyRows * kBoardFamilyRows, record};
    if (record == 42) return {42, 42}; // Filter Board: one grade, level 1
    if (record == 43) return {0, 2};   // Talis of Chaos: Achilles
    return {};
}

// The levels from which the Mod shops sell the next grade (shopChip).
constexpr int kModSteps[] = {1, 47, 88, 128, 198};

// The best Mod of the same kind the shops sell at `grade`; -1: no pattern.
// Drain, Dread and Assault Rams (105-119) and the Defence ROM (180-184) have
// five grades in five rows. The others have 15 rows: alpha, beta and gamma,
// each followed by its four trained steps, which no shop sells.
constexpr int sold_chip(int record, int grade) {
    int step = 0;
    while (step + 1 < int(std::size(kModSteps)) && grade >= kModSteps[step + 1]) ++step;
    if ((record >= 105 && record < 120) || (record >= 180 && record < 185)) return record / 5 * 5 + step;
    if (record >= 0 && record < 180) return record / 15 * 15 + 5 * std::min(step, 2);
    return -1;
}

int most_added(const ItemDevice& item, int cap) { return std::min(item.value, cap + 1); } // (roll_value: what a find of that level can have)

ItemDevice played_armor(const DatabaseManager& db, std::string_view table, const ItemDevice& item, Family family, int cap, int grade) {
    if (cap <= 0 || family.first < 0) return item;
    auto allowed = [&](int row) { return db.number(table, row, "LVPOINT").value_or(0) <= grade; };
    ItemDevice played = item;
    played.value = most_added(item, cap);
    if (allowed(item.record)) return played;
    // (The first grade of every family asks for level 1.)
    played.record = family.last;
    while (played.record > family.first && !allowed(played.record)) --played.record;
    return played;
}
} // namespace

ItemDevice played_weapon(const DatabaseManager& db, const ItemDevice& weapon, int cap) {
    if (cap <= 0 || weapon.record < 0 || weapon.record >= kWeaponEnd) return weapon;
    const int skill = GameSystem::skill_limit(cap);
    auto allowed = [&](int row) { return db.number("weapon", row, "SKILLPOINT").value_or(0) <= skill; };
    ItemDevice played = weapon;
    played.value = most_added(weapon, cap);
    if (allowed(weapon.record)) return played; // (the start weapons always)
    int line = weapon_line(weapon.record);
    int last = weapon.record < kSignatureWeapon ? weapon.record : line + kWeaponLineRows - 1;
    if (!allowed(line)) {
        line = kLighterLine[line / kWeaponLineRows];
        last = line < kSignatureWeapon ? line + kWeaponLineRows - 1 : line;
    }
    played.record = last;
    while (played.record > line && !allowed(played.record)) --played.record;
    return played;
}

ItemDevice played_core(const DatabaseManager& db, const ItemDevice& core, int cap, int grade) {
    return played_armor(db, "armor1", core, core_family(core.record), cap, grade);
}

ItemDevice played_board(const DatabaseManager& db, const ItemDevice& board, int cap, int grade) {
    return played_armor(db, "armor2", board, board_family(board.record), cap, grade);
}

int played_chip(const DatabaseManager& db, int record, std::string_view column, int grade) {
    const int own = db.number("abChip", record, column).value_or(0);
    if (grade <= 0 || own <= 0) return own;
    const int sold = sold_chip(record, grade);
    return sold < 0 ? own : std::min(own, db.number("abChip", sold, column).value_or(own));
}

bool items_count_less(const DatabaseManager& db, const GameSystem::PlayerSlot& player) {
    const int cap = player.stats.level_cap, grade = player.stats.grade_cap;
    if (cap <= 0) return false;
    if (std::any_of(player.upcnt.begin(), player.upcnt.end(), [&](int boost) { return boost > cap; })) return true;
    const auto less = [](const ItemDevice& own, const ItemDevice& played) { return played.record != own.record || played.value < own.value; };
    const auto* weapon = player.device(player.power_socket[0]);
    if (weapon && less(*weapon, played_weapon(db, *weapon, cap))) return true;
    if (const auto* core = player.device(player.main_slot[0]); core && less(*core, played_core(db, *core, cap, grade))) return true;
    if (const auto* board = player.device(player.sub_slot[0]); board && less(*board, played_board(db, *board, cap, grade))) return true;
    // The Mods as recalc_player counts them: the weapon's active ones (its
    // rank) and the Core's.
    const auto mod_less = [&](int index) {
        static constexpr std::string_view columns[] = {"TSUYOSA", "KASHIKOSA", "SEISHIN", "SUBAYASA", "RES_FIRE", "RES_ICE", "RES_THUNDER", "RES_DARK",
                                                       "CHIMEIRITSU", "CHOHATURITSU", "HPDRAIN", "MPDRAIN"};
        const auto* mod = player.device(index);
        return mod && mod->type >= 3 && std::any_of(std::begin(columns), std::end(columns), [&](std::string_view column) {
            return played_chip(db, mod->record, column, grade) < db.number("abChip", mod->record, column).value_or(0);
        });
    };
    const std::size_t rank = weapon && weapon->rank >= 1 && weapon->rank <= 5 ? std::size_t(weapon->rank) : 0;
    const auto active = player.power_pocket.begin() + std::ptrdiff_t(std::min(player.power_pocket.size(), rank));
    return std::any_of(player.power_pocket.begin(), active, mod_less) || std::any_of(player.main_pocket.begin(), player.main_pocket.end(), mod_less);
}

} // namespace dw4::engine
