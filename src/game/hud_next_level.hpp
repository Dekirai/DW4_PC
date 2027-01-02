#pragma once

// "Next LV: <amount>" under each player's level in the HUD (0.2.6,
// 026_NEXTLV_HUD_design.md). Presentation only, as the overhead labels: the
// host builds the line after the step from GameSystem's player stats and the
// presented draw list and inserts it into a copy of that list (present_scene),
// right after the panel's level digits, so everything the original draws later
// (windows, talks, fades) still covers it. It never sends a message, never
// adds a TEXTCTL line or NUMBERCTRL RAM and never touches the engine's list:
// tick state, save states, snapshots, STATEHASH and the wire stay as they are.
//
// The look (NL1, hidden 1280x960 runs in dng101b1, four players): the panel's
// "LV" is part of its stpnlwn01 picture (LVShape), white at the top fading to
// a light blue at the bottom, 9 HUD units high, its left edge 44 units left of
// the panel's origin; the level digits (NUMBERCTRL lvnm, one RAM per slot,
// node lvnm1..4) stand under it; under them the MP line bends down to y -55.
// The band below, down to the screen's lower edge (y -80 from the panel), is
// free: the line stands there, left-aligned with "LV". The LV and the
// amount reuse the panel textures. The text font supplies NEXT or OWN. A
// quick panel (L / R / Z) opens above the level row and never reaches it.

#include "game_font.hpp"
#include "hud_insert.hpp"
#include "next_level_mode.hpp"

#include "dw4/engine/managers.hpp"
#include "dw4/engine/scene_graph.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game {

// The status window's rule (subwnd.cpp, STWINFONT06 font071): the EXP still
// needed, "----" at level 999, "0" when the EXP already passed the mark.
std::string next_level_amount(const engine::GameSystem::Stats& stats);
// "Next LV: " and the amount.
std::string next_level_text(const engine::GameSystem::Stats& stats);
// The line of one player: "Own LV: 300" while the level sync lowers them (the
// digits above it show the level they play at), whatever the option says; else
// the Next LV line, empty without `next_lines` (the option's answer,
// next_level_shown).
std::string hud_level_line(const engine::GameSystem::Stats& stats, bool next_lines);
// Whether the level sync lowers a player of this engine: their Own LV line
// shows also where the option hides the Next LV lines.
bool any_player_lowered(const engine::Engine& engine);
// The line under the own status window (the window has no room for it, but its
// level, values and technique names are those of the level played at): "You play
// at level 33 here (own level 300)"; "Strong items and X-Data boosts count only
// up to about level 30 here." for a guest who is not lowered while something
// they wear or bought counts less; else empty. The arrival text has the same
// words (level_sync_text.hpp).
std::string level_sync_line(const engine::DatabaseManager* db, const engine::GameSystem::PlayerSlot& player);

// Where that line and the instance's stand: the free band between the START
// menu's help strip (the button hints of a page; its lower edge is 453 of 480
// down the 4:3 picture) and the window's lower edge. Window units (ImGui's),
// the picture as net_indicator_top_y has it.
inline constexpr float kHelpStripEnd = 453.0f / 480.0f;
struct MenuFoot {
    float top{}, height{};
    float width{}; // the 4:3 picture's, centred
};
MenuFoot menu_foot(float window_w, float window_h);
struct TextSize {
    float w{}, h{};
};
// Whether the two lines (`two`; width 0: there is only one) fit into the band
// one above the other, else both stand in one line (`one`), with the font made
// smaller where even that is too wide or too high. `pad`: the box's border,
// above and below the text down to a quarter of it.
struct MenuFootFit {
    bool two_lines{};
    float font = 1.0f; // of the menus' size
    float top{}, pad_y{};
};
MenuFootFit fit_menu_foot(const MenuFoot& foot, float pad, TextSize two, TextSize one);
// Every character a line can hold ("Next LV: ", "Own LV: ", the digits, "-").
inline constexpr std::u16string_view kNextLevelGlyphs = u"Next LV: 0123456789-Own";

// The capitals' box in a glyph cell of font00 (NL1, the dumped atlas: every
// cell is 27 texels high; the ink of 'L' and 'N' covers texel rows 1..21 from
// the cell's foot, the digits 1..22, 'e' and 'x' 1..16): the capitals' foot
// and top as fractions of the cell's height.
inline constexpr float kCapBottom = 1.0f / 27.0f, kCapTop = 22.0f / 27.0f;

// The line's place and look in the panel's space (the level digits' node).
struct NextLevelLook {
    float left = -44.0f;          // x of the line's start ("LV"'s left edge)
    float cap_top = -59.0f;       // y of the capitals' top
    float cap_height = 9.0f;      // "LV"'s letter height
    float max_width = 140.0f;     // a panel's room (panels stand 150 apart)
    std::uint32_t top = 0xFFFFFFFFu;    // the label's colours (RGBA8 bytes in memory order: R, G, B, A)
    std::uint32_t bottom = 0xFFFCE5D4u; // (212, 229, 252)
    // The font's capital box in font units (NL1: the glyph cells of 'L', 'N'
    // and the digits in font00): from the pen up to the capitals' top and
    // down to their foot.
    float font_cap_top = 0.0f, font_cap_bottom = 0.0f;
    // Font units to panel units (0 before the font is known).
    float scale() const;
};

// The line's draw item for one panel: the anchor's (the level digits') state,
// node, layer, order and placement, the font's texture, the gradient
// colours, the anchor's fade carried by the modulation.
engine::DrawItem next_level_item(const engine::DrawItem& anchor, const engine::GeometryData& line, const engine::FontImage& font,
                                 const NextLevelLook& look);

class NextLevelHud {
public:
    // The lines (hud_level_line) of the joined, ready players whose level
    // digits are in `in`, appended to `inserts` (present_scene's one list,
    // hud_insert.hpp). Returns the number of lines (none: no font, a missing
    // glyph, no anchor).
    std::size_t collect(const engine::Engine& engine, const std::vector<engine::DrawItem>& in, std::vector<HudInsert>& inserts,
                        bool next_lines = true);
    // The same alone, inserted into `out` (a copy of `in`). False when no
    // line is drawn: `out` is then left as it was and the caller presents
    // `in` unchanged.
    bool add(const engine::Engine& engine, const std::vector<engine::DrawItem>& in, std::vector<engine::DrawItem>& out, bool next_lines = true);
    // The font's first missing character of the line's set (the F1 row's
    // lock, one log line), checked whenever the font changes.
    std::optional<char16_t> missing(const engine::Engine& engine);
    // The last check's answer (the F1 menu has no engine; present_scene
    // checks every picture, which costs nothing while the font stays).
    std::optional<char16_t> known_missing() const { return missing_; }
    const NextLevelLook& look() const { return look_; }

private:
    bool prepare(const engine::FontImage& font);
    void panel_line(const engine::DrawItem& anchor, const engine::Attribute* panel, const engine::FontImage& font,
                    int slot, bool own, std::string_view amount, std::vector<HudInsert>& inserts);
    std::array<engine::GeometryData, 2> prefixes_, punctuation_;
    std::array<GameTextLine, 4> amounts_;
    NextLevelLook look_;
    AddressKey checked_, checked_binding_; // the font prepare() saw last (compared only)
    std::optional<char16_t> missing_;
    std::array<GameTextLine, 4> lines_;
    std::array<std::pair<std::u16string, float>, 4> squeeze_{}; // each slot's text and its squeeze
    std::vector<HudInsert> inserts_; // of one add() (nodes and state of the engine)
};

} // namespace dw4::game
