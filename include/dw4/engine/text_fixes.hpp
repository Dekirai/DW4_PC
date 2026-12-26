#pragma once

// The disc's English texts that are plainly wrong, put right as they are
// shown (docs/L10N.md 3): a word slip in each of the two messages about a
// full folder, and the weapons whose description names another skill than the one the game
// asks for, trains and counts for the damage (the weapon table's SKILL).
//
// Presentation only: a line keeps the disc's text (its source for a
// translation, a joiner's picture and the tick state); only what it is laid
// out with changes, so a room with a game that shows the disc's text stays
// in step.
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace dw4::engine {

class DatabaseManager;

// The skill the first line of an English weapon description names ("Equip.
// Skill Blunt Skill 1200": 0, weapon_skill_name's numbers), -1 for none.
int described_skill(std::u16string_view description);

// "The ... folder if full.": its "if" as "is"; false for every other text.
bool fix_full_folder(std::u16string& text);

// "You're Device Folder is full" (a quest dungeon's trade): "Your"; false for
// every other text.
bool fix_your_folder(std::u16string& text);

// `text`'s first line with the word `named` as `asked`: only where `named`
// stands there exactly once as a word of its own and `asked` not at all
// (else nothing is changed: false).
bool swap_skill_word(std::u16string& text, std::u16string_view named, std::u16string_view asked);

// The weapon descriptions whose skill is not the one the weapon asks for.
class WeaponSkillTexts {
public:
    // The skill to show for a description as a line shows it (with its digit
    // of Mods), nullopt where the disc's text is right or no weapon's.
    std::optional<int> asked(const DatabaseManager& db, std::u16string_view description);

private:
    bool read_ = false;
    std::map<std::u16string, int, std::less<>> asked_; // description (without the digit): SKILL
};

} // namespace dw4::engine
