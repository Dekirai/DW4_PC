#pragma once

// A kind's introduction card (name, type, attack, description) from the
// player's own disc, in the display language: the keys of lexicon_data.hpp in
// <stage>/separate/usa_pack.igb, read on a worker when an entry opens, the
// words through the same catalog as the story's (docs/L10N.md). 8 of the 34
// kinds have no card on the disc; the page then shows none and never makes
// one up.
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dw4 {
class MountedResources;
namespace engine {
class Engine;
}
namespace i18n {
class GameTextCatalog;
}
} // namespace dw4

namespace dw4::game {

struct LexiconLoot;

// A separate read-only view for balance testing. Never use these records
// for sightings or to populate the account's unlocked loot lists.
struct LexiconEnemyRow {
    std::string stage;
    int record{};
    bool operator==(const LexiconEnemyRow&) const = default;
};
std::vector<LexiconEnemyRow> read_lexicon_enemies(const MountedResources& resources, int place, int difficulty);

struct LexiconEnemyChoice {
    int kind{}, place{}, difficulty = -1, row{}; // kind 0 follows the nearest living enemy
    void choose_kind(int next) { kind = next; place = row = 0; }
    void choose_place(int next) { place = next; row = 0; }
    void choose_difficulty(int next) { difficulty = next; row = 0; }
};

struct LexiconEnemyPage {
    std::vector<std::string> kinds, places, rows;
    std::string title, note;
    std::vector<std::pair<std::string, std::string>> values;
};

struct LexiconText { // UTF-8, line breaks as "\n"
    std::string type, attack, description;
};

// The card as the disc has it (English, the game's own characters).
struct LexiconCard {
    std::u16string type, attack, description;
};
// Reads the kind's stage pack. nullopt: the kind has no card. Throws for an
// unreadable file.
std::optional<LexiconCard> read_lexicon_card(const MountedResources& resources, int kind);
// In the display language (null: English) and in characters the menus' fonts
// have: the game keeps '/' and ';' in cells of its own, and a translation may
// use typographic quotes and dashes.
LexiconText lexicon_text(const LexiconCard& card, const i18n::GameTextCatalog* catalog, int kind);
std::string lexicon_plain(std::u16string_view text); // one text of it

class LexiconTexts {
public:
    LexiconTexts();
    ~LexiconTexts();
    LexiconTexts(const LexiconTexts&) = delete;
    LexiconTexts& operator=(const LexiconTexts&) = delete;

    // Null while it is on its way, and for a kind without a card. The first
    // call reads it.
    const LexiconText* of(const engine::Engine& engine, int kind);
    // On the same worker, one place at a time. Null while loading.
    const LexiconLoot* loot(const engine::Engine& engine, int place);
    LexiconEnemyPage inspect(const engine::Engine& engine, LexiconEnemyChoice& choice);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dw4::game
