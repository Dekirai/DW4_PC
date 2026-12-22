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
#include <string_view>
#include <unordered_map>
#include <vector>

namespace dw4::game {

// The only words of the port's own here. A language translates them by their
// English text like any other line (docs/L10N.md); the form's name follows.
inline constexpr std::u16string_view kNotFor = u"not for";
// The game's own orange for a value that got worse or is short (alpha 1).
inline constexpr engine::Vec3f kNeedsMissing{0.9f, 0.4f, 0.2f};

struct NeedsText {
    bool person = true;      // the person's picture before the text
    std::u16string text;     // "812", "Blunt 812", "not for Agumon"
    bool missing = false;    // orange
    bool operator==(const NeedsText&) const = default;
};
// The added text of an equipment for a player, none where nothing belongs
// there (chips, disks, unidentified items). `named_skill`: the skill the
// description names, -1 for none. The names are UTF-8, as they are shown.
std::optional<NeedsText> needs_text(const engine::EquipmentNeeds& needs, int named_skill, std::string_view skill_name, std::string_view form_name,
                                    std::u16string_view not_for = kNotFor);
// The skill the first line of an English description names ("Equip. Skill
// Blunt Skill 1200": 0), -1 for none.
int described_skill(std::u16string_view description);

// Where `width` more font units find room beside a laid-out description:
// behind its first line, else behind its last ("Mods:3"), never past
// `max_width` (none: nowhere, the text is left out, not cut). x and y are
// the text's own coordinates (y: the row's pen).
struct NeedsPlace {
    float x = 0, y = 0;
};
std::optional<NeedsPlace> needs_place(const engine::GeometryData& description, float line_height, float max_width, float width);

class ItemNeedsHud {
public:
    // The lines beside every description on screen, appended to `inserts`
    // (anchor: the description line's own node, so its window's fade,
    // clipping and order hold).
    void collect(const HudContext& hud, std::vector<HudInsert>& inserts);
    // A new stage, another language, the switch.
    void reset();

private:
    // What a laid-out line of the game's font is, by its geometry's serial.
    struct Described {
        int row = -1; // -1: no equipment's description
        int named_skill = -1;
        float max_width = 0;
    };
    const Described* described(const engine::Engine& engine, const engine::GeometryData& geometry);
    void read_rows(const engine::DatabaseManager& db);

    std::map<std::u16string, int> rows_; // description text to weapon / board / accessory row (see .cpp)
    std::unordered_map<std::uint64_t, Described> described_;
    std::array<GameTextLine, 4> lines_;
    int player_ = 0; // whose window is open
};

} // namespace dw4::game
