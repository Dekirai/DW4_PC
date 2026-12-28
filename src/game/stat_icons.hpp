#pragma once

// Pictures in the game's own text lines: Strength, Defense, Wisdom, Spirit,
// Speed, BITS and Next Level get one before their label (the resistances
// have the disc's already), and the sword the disc puts before every weapon
// becomes the weapon type's picture in the same cell.
//
// Made at draw time only, in the renderer's split of a laid-out line, like
// the controller pictures (prompt_layout.hpp): the line's quads move by one
// cell and one quad of our atlas (stat_art.hpp) is added. The engine's text,
// the disc's strings, the translations, texture packs and the snapshot stay
// as they are: a character of ours in the text would reach other players'
// screens.
#include "address_key.hpp"
#include "stat_art.hpp"

#include "dw4/engine/managers.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game {

// A cell's advance in font units (measured: 0.145).
inline constexpr float kStatIconAdvance = 0.145f;
// The glyph the disc puts before every weapon's name: a sword (U+2208).
inline constexpr char16_t kWeaponGlyph = 0x2208;

// The picture of a label by the text the line was set with: the disc's
// English source, so every language and imported catalogue works without an
// entry of its own. None for every other text.
std::optional<StatIcon> stat_label_icon(std::u16string_view text);

// What becomes of one laid-out line.
struct StatIconLayout {
    struct Picture {
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0, z = 0; // the text's coordinates (y up), a whole glyph cell
        StatIcon icon = StatIcon::strength;
    };
    float shift = 0;                       // every quad's move along x (0 for a swap in the same cell)
    std::optional<std::size_t> dropped;    // the disc's quad a picture replaces
    std::vector<Picture> pictures;         // none: the line stays as it is
};
// `line`: the text line's own view (its raw text, alignment and field
// width). A label gets its picture only when it is left aligned and its ink
// plus kStatIconAdvance fits its field; never squeezed or cut. `weapon`: the
// type of the weapon a list row names, none for no weapon.
StatIconLayout layout_stat_icons(const engine::GeometryData& geometry, const engine::TextCtlManager::LineView& line, std::optional<StatIcon> weapon);

// Where the weapon glyph stands in a text: 0, 1 behind an equip marker, none
// for every other text.
std::optional<std::size_t> weapon_glyph_at(std::u16string_view text);

// The weapons' pictures by name ("<sword>Slash Sword"), from the weapon table.
class WeaponNames {
public:
    // Reads the table; false while it holds no weapon.
    bool read(const engine::DatabaseManager& db);
    void add(std::u16string name, StatIcon icon);
    void clear() { icons_.clear(); }
    bool empty() const { return icons_.empty(); }
    // The type of the weapon a line's text names: its text from the weapon
    // glyph on is a weapon's name, alone or with more behind a space (a
    // count, the Mods). None for every other text, an unidentified weapon
    // and a name two types share.
    std::optional<StatIcon> find(std::u16string_view text) const;

private:
    std::map<std::u16string, std::optional<StatIcon>, std::less<>> icons_;
};

// What the renderer asks (GlRenderer::set_stat_icons). A line with a
// controller picture in it is never asked for: it keeps that one.
class StatIconSource {
public:
    virtual ~StatIconSource() = default;
    virtual bool active() const = 0;
    // Changes whenever an earlier answer no longer holds (the switch, the
    // language); never 0.
    virtual std::uint64_t generation() const = 0;
    virtual StatIconLayout layout(const engine::GeometryData& geometry) const = 0;
};

// The host's: the engine's text lines and its weapon table.
class StatIcons final : public StatIconSource {
public:
    // Every pass, before the picture (`on`: the switch).
    void update(const engine::Engine* engine, bool on);
    void reset();
    bool active() const override { return on_ && engine_; }
    std::uint64_t generation() const override { return generation_; }
    StatIconLayout layout(const engine::GeometryData& geometry) const override;

private:
    const engine::Engine* engine_ = nullptr;
    AddressKey catalog_; // the display language's
    bool on_ = false;
    std::uint64_t generation_ = 1;
    mutable WeaponNames weapons_; // read when the first weapon is drawn
};

} // namespace dw4::game
