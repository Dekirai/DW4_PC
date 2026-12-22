#pragma once

// The needs line: behind the first line of an equipment's description, which
// names only the demand ("Equip. Skill Blunt Skill 1200"), the own value: a
// person's picture and the number, in the game's grey when it is enough and
// in the game's own orange when it is not. No words, so it reads the same in
// every language, but for two rare cases: the right skill's name where the
// disc's text names another one, and "not for <form>".
//
// Presentation only (hud_insert.hpp): the rule the simulation uses
// (meets_equipment_requirements) is not touched and not called for a
// decision; dw4/engine/equipment_needs.hpp reads the same tables.
#include "game_font.hpp"
#include "hud_insert.hpp"
#include "stat_art.hpp"

#include "dw4/engine/equipment_needs.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace dw4::game {

struct NeedsText {
    bool person = true;      // the person's picture before the text
    std::u16string text;     // "812", "Blunt 812", "not for Agumon"
    bool missing = false;    // orange
    bool operator==(const NeedsText&) const = default;
};
// The added text of an equipment for a player, none where nothing belongs
// there (chips, disks, unidentified items). `named_skill`: the skill the
// description names, -1 for none.
std::optional<NeedsText> needs_text(const engine::EquipmentNeeds& needs, int named_skill, std::string_view skill_name, std::string_view form_name);

class ItemNeedsHud {
public:
    // The lines beside every description on screen, appended to `inserts`
    // (anchor: the description line's own node, so its window's fade,
    // clipping and order hold).
    void collect(const HudContext& hud, std::vector<HudInsert>& inserts);
    // A new stage, another language, the switch.
    void reset();

private:
    std::map<std::u16string, int> rows_; // description text to weapon / board / accessory row (see .cpp)
    std::array<GameTextLine, 4> lines_;
};

} // namespace dw4::game
