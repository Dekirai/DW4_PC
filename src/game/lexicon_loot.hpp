#pragma once

// The original drops, read from the same disc as the game. A page is
// one place, including every floor of it. The web export uses the same
// reader as the menus, without mounting or running a stage.
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace dw4 {
class MountedResources;
}

namespace dw4::game {

struct LexiconDrop {
    std::string group, name, band;
    bool last{}; // only the final enemy of a wave
    std::string menu_name() const; // grades in words for fonts without Greek
    bool operator==(const LexiconDrop&) const = default;
};

struct LexiconLoot {
    // (kind, difficulty). Never expose a row without the corresponding
    // sighting in this book, even when two difficulties share the list.
    std::map<std::pair<int, int>, std::vector<LexiconDrop>> entries;
    const std::vector<LexiconDrop>& for_kind(int kind, int difficulty) const;
    bool failed{};
};

inline constexpr const char* kLexiconChests = "Its treasure lies in the chests after the fight.";
inline constexpr const char* kLexiconNoDrops = "No item drops are listed here.";
inline constexpr const char* kLexiconBaseDrops = "Original lists before bonuses. Events can raise the chances.";
inline constexpr const char* kLexiconMixedDrops = "Original lists. Your Randomizer changes the loot.";

class LexiconLootSource {
public:
    explicit LexiconLootSource(const MountedResources& resources);
    // Menus group weapon grades to fit the panel. Item searches need the
    // exact grades, including grades exclusive to the end of a wave.
    LexiconLoot read(const MountedResources& resources, int place, bool separate_grades = false) const;

private:
    std::map<int, std::vector<std::string>> files_;
    std::map<std::string, std::vector<std::string>, std::less<>> names_;
};

} // namespace dw4::game
