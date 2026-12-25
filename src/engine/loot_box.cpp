#include "dw4/engine/loot_box.hpp"

#include "dw4/engine/engine.hpp"
#include "playable_forms.hpp"

#include <algorithm>

namespace dw4::engine {
namespace {

std::uint64_t splitmix64(std::uint64_t& state) {
    state += 0x9E3779B97F4A7C15ull;
    std::uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

template <std::size_t N>
int pick(const std::array<int, N>& shares, std::uint64_t draw) {
    int r = int(draw % std::uint64_t(kLootScale));
    for (std::size_t i = 0; i < N; ++i) {
        if (r < shares[i]) return int(i);
        r -= shares[i];
    }
    return int(N) - 1;
}

// The weapon shop's level steps (SubWindowManager::fill_stocks): the stock
// row is one step past each of these levels; its best grade is row + 1.
int shop_row(int level) {
    static constexpr int steps[] = {9,  16, 21, 26, 31,  36,  41,  46,  51,  60,  67,  72,  77,  82,  87,
                                    92, 97, 102, 107, 112, 117, 127, 137, 147, 157, 167, 177, 187, 197};
    int row = 0;
    while (row < 24 && level > steps[row]) ++row;
    return row;
}

// The Cores' LVPOINT by grade (armor1, checked against the table in the tests).
constexpr int kCoreLevels[9] = {1, 22, 37, 61, 78, 93, 113, 138, 168};

// Rows (the tests check the names, LVPOINT and prices against the game's tables).
// Cores: armor1, 3 lines of 9 grades (3 names x alpha, beta, gamma).
constexpr int kCoreRow0[3] = {0, 9, 18};
// Boards: armor2, 14 kinds of 3 grades: kind k grade g is row 3k + g - 1.
// Mod chips: abChip. The 11 stat families have 15 rows each: alpha, beta and
// gamma 5 rows apart, the rows between are their X-Data steps ("+30" ..
// "+480", never from a box); the 4 Ram / Defence ROM families have alpha ..
// epsilon in a row.
struct ChipFamily {
    int row0;   // alpha
    int grades; // 3 or 5
    int stride; // rows from one grade to the next
};
constexpr ChipFamily kChips[15] = {
    {0, 3, 5},   {15, 3, 5},  {30, 3, 5},  {45, 3, 5},  {60, 3, 5},  {75, 3, 5},  {90, 3, 5}, {105, 5, 1},
    {110, 5, 1}, {115, 5, 1}, {120, 3, 5}, {135, 3, 5}, {150, 3, 5}, {165, 3, 5}, {180, 5, 1},
};

int base_grade(LootCategory category, int level) {
    const auto& o = kLootOdds;
    switch (category) {
    case LootCategory::weapon: return std::min(shop_row(level) + 1, o.weapon_base_max);
    case LootCategory::core: {
        int best = 0;
        while (best < 9 && level >= kCoreLevels[best]) ++best;
        return std::clamp(best - 2, 1, o.core_base_max);
    }
    case LootCategory::board: return level >= o.board_beta_level ? 2 : 1;
    case LootCategory::chip: return level >= o.chip_beta_level ? 2 : 1;
    default: return 0;
    }
}

} // namespace

LootRoll loot_roll(std::uint32_t unique, std::u16string_view name, std::uint32_t number) {
    // FNV-1a over "loot box", UNIQUE, the name's code units and the number
    // (little endian), the private stream's seed.
    std::uint64_t h = 0xCBF29CE484222325ull;
    auto byte = [&](std::uint8_t b) { h = (h ^ b) * 0x100000001B3ull; };
    for (const char c : std::string_view("loot box")) byte(std::uint8_t(c));
    for (int i = 0; i < 4; ++i) byte(std::uint8_t(unique >> (8 * i)));
    for (const char16_t c : name) {
        byte(std::uint8_t(c));
        byte(std::uint8_t(c >> 8));
    }
    byte(0);
    byte(0);
    for (int i = 0; i < 4; ++i) byte(std::uint8_t(number >> (8 * i)));
    std::uint64_t state = h;
    const auto& o = kLootOdds;
    // Every draw is made for every box, in this order, whatever it is used for.
    LootRoll roll;
    roll.category = LootCategory(pick(o.category, splitmix64(state)));
    roll.kind = int(splitmix64(state) % std::uint64_t(o.kinds[std::size_t(roll.category)]));
    roll.luck = LootLuck(pick(o.luck, splitmix64(state)));
    roll.mods = pick(o.mods, splitmix64(state));
    roll.plus_on = int(splitmix64(state) % std::uint64_t(kLootScale)) < o.plus;
    roll.plus = 1 + int(splitmix64(state) % std::uint64_t(o.plus_max));
    if (roll.category == LootCategory::xdata) roll.kind = pick(o.xdata, splitmix64(state));
    else splitmix64(state);
    return roll;
}

int loot_last_grade(LootCategory category, int kind) {
    switch (category) {
    case LootCategory::weapon: return 25;
    case LootCategory::core: return 9;
    case LootCategory::board: return 3;
    case LootCategory::chip: return kChips[std::clamp(kind, 0, 14)].grades;
    default: return 0;
    }
}

std::array<int, 4> loot_grades(LootCategory category, int kind, int level) {
    std::array<int, 4> grades{};
    if (category == LootCategory::xdata) return grades;
    const bool big = category == LootCategory::weapon || category == LootCategory::core;
    const auto& up = big ? kLootOdds.steps_up : kLootOdds.steps_up_small;
    const int base = base_grade(category, level), last = loot_last_grade(category, kind);
    for (std::size_t i = 0; i < 4; ++i) grades[i] = std::min(base + up[i], last);
    return grades;
}

int loot_record(LootCategory category, int kind, int grade) {
    const int g = grade - 1;
    switch (category) {
    case LootCategory::weapon: return 25 * std::clamp(kind, 0, 9) + g;
    case LootCategory::core: return kCoreRow0[std::clamp(kind, 0, 2)] + g;
    case LootCategory::board: return 3 * std::clamp(kind, 0, 13) + g;
    case LootCategory::chip: {
        const auto& f = kChips[std::clamp(kind, 0, 14)];
        return f.row0 + f.stride * g;
    }
    default: return -1;
    }
}

LootContent loot_content(const LootRoll& roll, int level) {
    LootContent content;
    content.roll = roll;
    if (roll.category == LootCategory::xdata) {
        content.xdata = kLootOdds.xdata_amount[std::size_t(std::clamp(roll.kind, 0, 2))];
        return content;
    }
    const auto grades = loot_grades(roll.category, roll.kind, level);
    const auto luck = std::size_t(roll.luck);
    content.device = true;
    content.grade = grades[luck];
    content.base = grades[0];
    content.last = loot_last_grade(roll.category, roll.kind);
    // D13: the word of the lowest luck that gives this grade, if that is Great or Super.
    std::size_t lowest = luck;
    while (lowest > 0 && grades[lowest - 1] == grades[luck]) --lowest;
    if (lowest >= std::size_t(LootLuck::great)) content.shown = LootLuck(lowest);
    auto& d = content.item;
    d.type = roll.category == LootCategory::weapon ? 0 : roll.category == LootCategory::core ? 1 : roll.category == LootCategory::board ? 2 : 3;
    d.record = loot_record(roll.category, roll.kind, content.grade);
    d.flag = false;
    d.rank = d.type <= 1 ? roll.mods : 0;
    // +N: the roll's 1..100 scaled to 1..min(level, 100), rounded up (never
    // lower at a higher level; from level 100 on the roll itself).
    const int top = std::clamp(level, 1, kLootOdds.plus_max);
    d.value = d.type <= 2 && roll.plus_on ? (roll.plus * top + kLootOdds.plus_max - 1) / kLootOdds.plus_max : 0;
    return content;
}

int loot_level(const GameSystem::PlayerSlot& p, bool include_extra) {
    int level = p.stats.level;
    const int count = playable_forms::limit(include_extra, p);
    for (int i = 0; i < count; ++i) level = std::max(level, p.base_level[std::size_t(i)]);
    return std::max(level, 1);
}

LootRefusal loot_refusal(const GameSystem::PlayerSlot& p) {
    if (p.bits < kLootBoxPrice) return LootRefusal::bits;
    if (p.devices.size() >= GameSystem::kFolderDevices) return LootRefusal::folder_full;
    if (p.boxes_opened >= kLootBoxLast) return LootRefusal::last_box;
    return LootRefusal::none;
}

std::optional<LootContent> loot_open(Engine& engine, int slot, std::uint32_t number) {
    auto* sys = engine.get<GameSystem>();
    if (!sys || slot < 0 || slot >= int(sys->players.size())) return std::nullopt;
    auto& p = sys->players[std::size_t(slot)];
    if (loot_refusal(p) != LootRefusal::none || p.boxes_opened != number) return std::nullopt;
    auto content = loot_content(loot_roll(p.unique, p.name, number), loot_level(p, engine.extra_forms_enabled(slot)));
    p.bits -= kLootBoxPrice;
    p.boxes_opened = number + 1;
    if (content.device) p.devices.push_back(content.item);
    else p.xdata = std::min(p.xdata + content.xdata, std::max(p.xdata, kLootXdataCap));
    engine.port_event({PortEvent::Kind::loot_opened, slot, std::int32_t(number), std::int32_t(content.shown), {}}); // observe-only
    return content;
}

} // namespace dw4::engine
