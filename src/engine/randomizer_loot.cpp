#include "dw4/engine/randomizer_loot.hpp"

#include "dw4/engine/randomizer.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string>
#include <utility>

namespace dw4::engine::randomizer {
namespace {
constexpr std::int16_t kLightWeapons[] = {0, 25, 50, 75};
constexpr std::int16_t kHeavyWeapons[] = {100, 125, 150, 175, 200, 225};
constexpr std::int16_t kCores[] = {0, 9, 18};
constexpr std::int16_t kBoards[] = {0, 3, 6, 9, 12};
constexpr std::int16_t kLateBoards[] = {15, 18, 21, 24, 27, 36, 39}; // (30 EXP Board, 33 BIT Board: stay)
constexpr std::int16_t kMedals[] = {45, 60, 75, 90};
constexpr std::int16_t kChips[] = {0, 15, 30, 120, 135, 150, 165};
constexpr std::int16_t kRams[] = {105, 110, 115, 180};

constexpr LootKinds kGroups[] = {
    {LootGroup::light_weapon, "light", "weapon", 25, kLightWeapons},
    {LootGroup::heavy_weapon, "heavy", "weapon", 25, kHeavyWeapons},
    {LootGroup::core, "core", "armor1", 9, kCores},
    {LootGroup::board, "board", "armor2", 3, kBoards},
    {LootGroup::late_board, "late", "armor2", 3, kLateBoards},
    {LootGroup::medal, "medal", "abChip", 15, kMedals},
    {LootGroup::chip, "chip", "abChip", 15, kChips},
    {LootGroup::ram, "ram", "abChip", 5, kRams},
};
static_assert(std::size(kGroups) == std::size_t(kLootGroups));

constexpr std::uint8_t bits(std::string_view groups) {
    // One letter per group, in the order of LootGroup: l h c b B m w r.
    constexpr std::string_view letters = "lhcbBmwr";
    std::uint8_t out = 0;
    for (const char c : groups)
        for (std::size_t i = 0; i < letters.size(); ++i)
            if (letters[i] == c) out |= std::uint8_t(1u << i);
    return out;
}
constexpr std::uint8_t kAll = 0xFF;
constexpr std::uint8_t kNoMedals = bits("lhcbBwr");

// What the generators of the disc drop with four player counts and three
// difficulties (the test reads it again from the game data). The order of the
// rows decides the dealing. For Cores, group places by the usual value of
// their drops: the three busiest places of each area (deck 1) must offer
// all three kinds, then the next three, then the remaining places. Price
// affects neither which kind is drawn nor the chance of any individual
// find. The fixed groups, like the rest of the table, are part of rules 2.
constexpr LootPlace kPlaces[] = {
    // Death Valley
    {"dng101", 1, true, kAll, 2},
    {"dng102", 1, true, kAll, 1},
    {"dng103", 1, true, kAll, 1},
    {"stag0101", 1, true, kNoMedals, 2},
    {"stag0102", 1, true, kNoMedals, 1},
    {"stag0104", 1, true, kNoMedals, 2},
    // Dry Land
    {"dng204", 2, true, kAll, 2},
    {"dng205", 2, true, kAll, 1},
    {"dng206", 2, true, kAll, 2},
    {"stag0201", 2, true, kAll, 1},
    {"stag0202", 2, true, kAll, 1},
    {"stag0204", 2, true, kNoMedals, 2},
    {"stag0205", 2, true, bits("lhcbB"), 3},
    // Venom Jungle
    {"dng307", 3, true, kNoMedals, 2},
    {"dng308", 3, true, kNoMedals, 2},
    {"dng309", 3, true, kAll, 1},
    {"dng310", 3, true, kAll, 2},
    {"stag0301", 3, true, kAll, 1},
    {"stag0302", 3, true, kAll, 1},
    {"stag0303", 3, true, kAll, 3},
    {"stag0304", 3, true, bits("lhcbBw"), 3},
    // Machine Pit
    {"dng411", 4, true, kAll, 2},
    {"dng412", 4, true, kAll, 1},
    {"stag0401", 4, true, kAll, 1},
    {"stag0403", 4, true, kNoMedals, 1},
    {"stag0404", 4, true, bits("lhcmwr"), 2},
    // Drawing for themselves: the fortress behind the gob gate, the boss
    // rooms, the quest dungeons.
    {"staggf01", 1, false, bits("lhcbB")},
    {"staggf02", 1, false, bits("lh")},
    {"staggf03", 1, false, bits("lhcbB")},
    {"staggf04", 1, false, bits("lh")},
    {"stagbs01", 1, false, kAll},
    {"stagbs02", 2, false, kAll},
    {"stagbs03", 3, false, kNoMedals},
    {"stagbs06", 4, false, kAll},
    {"dngq1", 4, false, bits("lhcBmwr")},
    {"dngq2", 4, false, bits("lhcBwr")},
    {"dngq3", 4, false, bits("lhcw")},
    {"dngq4", 4, false, bits("lhcmw")},
    {"dngq6", 4, false, bits("lhbBm")},
    {"dngq7", 4, false, bits("lhcbwr")},
    {"dngq8", 4, false, kAll},
};
constexpr std::size_t kMaxDealt = 16; // places of an area at most

// A seeded shuffle of the first n entries (Fisher and Yates, from the end).
template <std::size_t N>
void shuffle(std::array<int, N>& items, std::size_t n, std::uint64_t& state) {
    for (std::size_t i = n; i > 1; --i) std::swap(items[i - 1], items[std::size_t(splitmix64(state) % i)]);
}

// The styles of the start weapons 266-275 (the weapon table's SKILL).
constexpr int kStyles[kStartWeapons] = {0, 1, 2, 3, 0, 1, 2, 3, 5, 4};
} // namespace

std::span<const LootKinds> loot_groups() { return kGroups; }
const LootKinds& loot_group(LootGroup group) { return kGroups[std::size_t(group)]; }

std::optional<LootKind> loot_kind(std::string_view table, int record) {
    for (const auto& g : kGroups) {
        if (table != g.table) continue;
        for (std::size_t k = 0; k < g.first.size(); ++k)
            if (record >= g.first[k] && record < g.first[k] + g.grades) return LootKind{g.group, int(k), record - g.first[k]};
    }
    return std::nullopt;
}

int loot_row(const LootKind& kind) { return loot_group(kind.group).first[std::size_t(kind.kind)] + kind.grade; }

std::span<const LootPlace> loot_places() { return kPlaces; }

const LootPlace* loot_place(std::string_view stage) {
    for (const auto& place : kPlaces) {
        const std::string_view name = place.name;
        if (name.starts_with("dng") ? stage.starts_with(name) : stage == name) return &place;
    }
    return nullptr;
}

int place_kind(std::uint32_t seed, const LootPlace& place, LootGroup group) {
    if (!place.holds(group)) return -1;
    const auto& kinds = loot_group(group);
    const std::size_t count = kinds.first.size();
    const std::uint64_t loot = sub_seed(seed, "loot");
    if (!place.dealt) return int(draw(loot, std::string(place.name) + "/" + kinds.name, 0) % count);
    // The deal of the area: its places in a drawn order take the kinds from a
    // shuffled deck, which starts again when it is empty.
    std::array<int, kMaxDealt> order{}, deck{};
    std::size_t places = 0;
    for (std::size_t i = 0; i < std::size(kPlaces); ++i)
        if (kPlaces[i].dealt && kPlaces[i].area == place.area && kPlaces[i].holds(group)) order[places++] = int(i);
    for (std::size_t k = 0; k < count; ++k) deck[k] = int(k);
    std::uint64_t state = draw(loot, std::string("deal/") + kinds.name, std::uint64_t(place.area));
    shuffle(order, places, state);
    shuffle(deck, count, state);
    std::size_t dealt = 0;
    for (std::size_t i = 0; i < places; ++i) {
        const auto& other = kPlaces[std::size_t(order[i])];
        if (group == LootGroup::core && other.core_deck != place.core_deck) continue;
        if (std::string_view(other.name) == place.name) return deck[dealt % count];
        ++dealt;
    }
    return -1;
}

int place_record(std::uint32_t seed, std::string_view stage, std::string_view table, int record) {
    const auto* place = loot_place(stage);
    auto kind = loot_kind(table, record);
    if (!place || !kind) return record;
    const int drawn = place_kind(seed, *place, kind->group);
    if (drawn < 0) return record;
    kind->kind = drawn;
    return loot_row(*kind);
}

int start_weapon_style(int record) {
    return record >= kStartWeapon && record < kStartWeapon + kStartWeapons ? kStyles[record - kStartWeapon] : -1;
}

std::array<int, 3> start_weapons(std::uint32_t seed, int own) {
    std::uint64_t state = draw(sub_seed(seed, "start"), "weapons", 0);
    std::array<int, 3> out{};
    std::array<bool, 6> taken{}; // styles out of the draw
    const int first = start_weapon_style(own);
    for (std::size_t n = 0; n < out.size(); ++n) {
        std::array<int, kStartWeapons> left{};
        std::size_t count = 0;
        for (int r = kStartWeapon; r < kStartWeapon + kStartWeapons; ++r) {
            const int style = start_weapon_style(r);
            if (!taken[std::size_t(style)] && !(n == 0 && style == first)) left[count++] = r;
        }
        out[n] = left[std::size_t(splitmix64(state) % count)];
        taken[std::size_t(start_weapon_style(out[n]))] = true;
    }
    return out;
}

std::array<int, 3> starter_loadout(std::uint32_t seed, int own) {
    auto state = draw(sub_seed(seed, "start"), "starter-kit", 0);
    constexpr int pistol = 275;
    const int style = start_weapon_style(own);
    const auto pick = [&](int required, int except) {
        std::array<int, kStartWeapons> pool{};
        int count = 0;
        for (int r = kStartWeapon; r < kStartWeapon + kStartWeapons; ++r)
            if (r != pistol && r != except && (required < 0 || start_weapon_style(r) == required))
                pool[count++] = r;
        return count ? pool[splitmix64(state) % count] : own;
    };
    const int first = pick(style, -1);
    return {first, pistol, pick(-1, first)};
}

} // namespace dw4::engine::randomizer
