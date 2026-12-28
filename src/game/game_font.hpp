#pragma once

// The game's own text font for lines the port adds in the game's look
// (presentation only): font00 "NORMAL" of bectext.igb, the font of every menu
// and dialog and of the HUD's quick panels. The HUD's "Next LV" line
// (hud_next_level.hpp) draws it in the scene's draw list.
// Nothing here reads or changes the simulation:
// the font is the TEXTCTL manager's, loaded once from the disc.

#include "address_key.hpp"
#include "dw4/engine/managers.hpp"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game {

// The NORMAL font, null before bectext.igb is read.
const engine::FontImage* game_font(const engine::Engine& engine);

// The first character of `text` the font has no glyph for (a broken disc
// extract, a font mod), none when it has them all. Such a line is not drawn:
// the port never mixes in a foreign font.
std::optional<char16_t> missing_glyph(const engine::FontImage& font, std::u16string_view text);

// A name of the game's tables as the port's own windows print it (the weapon
// window, the 3D weapon preview): in the display language, by the whole
// English text (TextCtlManager::display_text's rule: a translation the font
// cannot draw stays English), and without the sword the disc puts before
// every weapon's NAME: a picture there shows the kind already.
struct ShownName {
    std::u16string text;
    float x_scale = 1; // the translation's squeeze
};
ShownName shown_weapon_name(const engine::Engine& engine, const engine::FontImage& font, std::u16string english);

// The ink width of one line as layout_text lays it out (left-aligned, font
// units): the right edge of its last glyph.
float text_width(const engine::FontImage& font, std::u16string_view text);

// One line for overlays drawn in the game font: the glyph quads on one pen
// as layout_text lays a single line (x0 = pen + x offset, the glyph on the
// pen's y 0), plus two characters the chat allows and NORMAL lacks, composed
// from the font's own glyphs: '/' is the '|' stroke sheared, ';' is the
// upper dot of ':' over ','. A character the font lacks otherwise moves the
// pen by 0.06 and draws nothing (as layout_text).
struct TextQuad {
    // Corners top-left, top-right, bottom-right, bottom-left (font units, y
    // up) and their texture coordinates.
    std::array<std::array<float, 2>, 4> corner{};
    std::array<std::array<float, 2>, 4> uv{};
};
struct TextRun {
    std::vector<TextQuad> quads;
    std::vector<std::size_t> first_quad; // per character: its first quad's index (size = the text's + 1)
    float advance = 0;                   // the pen after the last character
};
TextRun overlay_text(const engine::FontImage& font, std::u16string_view text);
// The pen's advance of a line (overlay_text's, without the quads).
float overlay_advance(const engine::FontImage& font, std::u16string_view text);
// Whether overlay_text draws the character (a glyph of the font or a composed one).
bool overlay_draws(const engine::FontImage& font, char16_t c);

// One laid-out line, kept while its font, text and squeeze stay: the
// renderer keys its meshes by the geometry's address and serial, so an
// unchanged line uploads once.
class GameTextLine {
public:
    // The line's glyph quads (layout_text, left-aligned), squeezed by x_scale.
    const engine::GeometryData& get(const engine::FontImage& font, std::u16string_view text, float x_scale = 1.0f);
    // Gradient vertex colours (packed RGBA8 in memory order, as the original
    // geometry's): `top` at each quad's upper edge, `bottom` at its lower.
    const engine::GeometryData& get(const engine::FontImage& font, std::u16string_view text, float x_scale, std::uint32_t top,
                                    std::uint32_t bottom);
    void clear() { geometry_.reset(); }

private:
    bool from(const engine::FontImage& font) const { return font_ == AddressKey(&font) && binding_ == AddressKey(font.binding.get()); }
    AddressKey font_, binding_; // the font the quads are from (compared only)
    std::u16string text_;
    float x_scale_ = 0;
    std::uint32_t top_ = 0, bottom_ = 0;
    bool colored_ = false;
    std::unique_ptr<engine::GeometryData> geometry_;
};

} // namespace dw4::game
