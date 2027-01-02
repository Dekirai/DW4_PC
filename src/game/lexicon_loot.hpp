#pragma once

// The original drops, read from the same disc as the game. A page is
// one place, including every floor of it. The web export uses the same
// reader as the menus, without mounting or running a stage.
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace dw4 {
class MountedResources;
}

namespace dw4::game {

struct LexiconDrop {
    std::string group, name, band;
    bool last{}; // only the final enemy of a wave
    std::int64_t regular_hits{}, regular_rolls{}, last_hits{}, last_rolls{};
    std::string menu_name() const; // grades in words for fonts without Greek
    std::string odds() const; // regular / last roll
    bool operator==(const LexiconDrop&) const = default;
};

struct LexiconWave {
    int enemies{};
    std::vector<LexiconDrop> items;
    std::string label(std::size_t index) const;
    bool operator==(const LexiconWave&) const = default;
};

struct LexiconElements {
    // Original technique resistances in thousandths, before the Randomizer.
    // One kind can use several enemy records in the same place.
    static constexpr std::array names{"Fire", "Ice", "Thunder", "Dark"};
    std::array<int, 4> low{}, high{};
    std::string resistance(std::size_t element) const;
    std::string weakest() const;
};

struct LexiconLoot {
    // (kind, difficulty). Never expose a row without the corresponding
    // sighting in this book, even when two difficulties share the list.
    std::map<std::pair<int, int>, std::vector<LexiconDrop>> entries;
    std::map<int, LexiconElements> elements;
    std::map<std::tuple<int, int, int>, std::vector<LexiconWave>> waves;
    const std::vector<LexiconDrop>& for_kind(int kind, int difficulty) const;
    const std::vector<LexiconWave>& variants(int kind, int difficulty, int players) const;
    bool failed{};
};

inline constexpr const char* kLexiconChests = "Its treasure lies in the chests after the fight.";
inline constexpr const char* kLexiconNoDrops = "No item drops are listed here.";
inline constexpr const char* kLexiconBaseDrops = "Original lists before bonuses. Events can raise the chances.";
inline constexpr const char* kLexiconMixedDrops = "Original lists. Your Randomizer changes the loot.";
inline constexpr const char* kLexiconRolls = "Per roll, regular / last in wave. A dash means no list.";
inline constexpr const char* kLexiconResists = "Base technique resistance. Lower means more damage.";
inline constexpr const char* kLexiconShuffled = "Original resistances. Your Randomizer shuffles the elements.";

class LexiconLootSource {
public:
    explicit LexiconLootSource(const MountedResources& resources);
    // Menus group weapon grades to fit the panel. Item searches need the
    // exact grades, including grades exclusive to the end of a wave.
    LexiconLoot read(const MountedResources& resources, int place, bool separate_grades = false) const;

private:
    std::map<int, std::vector<std::string>> files_;
    std::map<std::string, std::vector<std::string>, std::less<>> names_;
    std::vector<std::array<int, 4>> resist_;
};

} // namespace dw4::game
