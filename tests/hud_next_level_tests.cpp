// The HUD's "Next LV" line (0.2.6, hud_next_level.hpp): the amount (the
// status window's rule), the NEXTEXP range, the insertion into the presented
// draw list, the line's draw item, the modes; with the game data (argument 1
// or DW4_TEST_DATA) the real NORMAL font of bectext.igb: every glyph of the
// line and the longest line's width at the HUD scale.

#include "hud_next_level.hpp"
#include "comfort_rig.hpp"

#include "dw4/engine/managers.hpp"
#include "dw4/igb_document.hpp"
#include "dw4/resources.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace dw4;
using namespace dw4::game;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}
bool near(float a, float b, float e = 1e-3f) { return std::fabs(a - b) <= e; }

// NEXTEXP (combat.cpp, 80370DBC): the cumulative EXP that reaches level + 1.
std::int64_t nextexp(std::int64_t level) { return level >= 999 ? 0 : (level + 140) * level * level + level * 200; }

engine::GameSystem::Stats stats_at(int level, int exp) {
    engine::GameSystem::Stats s;
    s.ready = true;
    s.level = level;
    s.next_exp = int(nextexp(level));
    s.exp = exp;
    return s;
}

void amounts() {
    // A player who just reached the level (the EXP of NEXTEXP of the level below).
    const auto fresh = [](int level) { return stats_at(level, int(nextexp(level - 1))); };
    check(next_level_text(fresh(1)) == "Next LV: 341", "level 1: 341 to level 2 (" + next_level_text(fresh(1)) + ")");
    check(next_level_amount(fresh(2)) == std::to_string(nextexp(2) - nextexp(1)), "level 2");
    check(next_level_amount(fresh(50)) == "21411", "level 50: 21411 (" + next_level_amount(fresh(50)) + ")");
    check(next_level_amount(fresh(998)) == "3264519", "level 998: the largest step, 7 digits (" + next_level_amount(fresh(998)) + ")");
    check(next_level_text(stats_at(999, 2000000000)) == "Next LV: ----", "level 999: ----");
    check(next_level_amount(stats_at(10, int(nextexp(10)))) == "0", "EXP at the mark: 0");
    check(next_level_amount(stats_at(10, int(nextexp(10)) + 5)) == "0", "EXP past the mark: 0");
    // NEXTEXP fits int32 at every level, and no step has more than 7 digits.
    std::int64_t largest = 0;
    for (int level = 1; level < 999; ++level) {
        check(nextexp(level) < (std::int64_t(1) << 31), "NEXTEXP fits int32");
        largest = std::max(largest, nextexp(level) - nextexp(level - 1));
    }
    check(largest == 3264519, "the largest step is level 998's");
}

// The level sync: a lowered player's line names the own level, in every mode;
// the sentence under the status window.
void lowered() {
    auto guest = stats_at(300, int(nextexp(299)));
    check(hud_level_line(guest, true) == "Next LV: 353161" && hud_level_line(guest, false).empty(),
          "no cap: the Next LV line, only where it is on (" + hud_level_line(guest, true) + ")");
    guest.level_cap = 300; // (the item caps for every guest: a cap, but not lowered)
    guest.grade_cap = 273;
    check(hud_level_line(guest, true).starts_with("Next LV: ") && hud_level_line(guest, false).empty(), "at the cap: as without one");
    guest.level_cap = 33;
    guest.grade_cap = 30;
    check(hud_level_line(guest, true) == "Own LV: 300" && hud_level_line(guest, false) == "Own LV: 300", "lowered: the own level in every mode");
    for (const char16_t c : std::u16string(u"Own LV: 0123456789"))
        check(kNextLevelGlyphs.find(c) != std::u16string_view::npos, "the line's characters are in the checked set");
    engine::GameSystem::PlayerSlot player;
    player.stats = guest;
    check(level_sync_line(nullptr, player) == "You play at level 33 here (own level 300)", "the line of a lowered guest");
    const engine::DatabaseManager tables;
    player.stats.level = 33;
    check(level_sync_line(&tables, player).empty() && level_sync_line(nullptr, player).empty(), "at the cap and nothing above it: none");
    player.upcnt[2] = 34;
    check(level_sync_line(&tables, player) == "Strong items and X-Data boosts count only up to about level 30 here.",
          "at the cap with a boost above it: the level of the grades");
    player.stats.level_cap = player.stats.grade_cap = 0;
    check(level_sync_line(&tables, player).empty(), "no cap: none");
}

// The box of the line and the instance's: always between the help strip's
// lower edge and the window's, inside the 4:3 picture, whatever the menus' size.
void menu_foot_box() {
    // The strip ends at 906 of 960 and at 1019 of 1080 (pictures of the Device
    // Folder); a character of the menus' font is 7 x 13 at 100 %, a line with
    // room for a button's picture 18 high.
    const auto wide = menu_foot(1920, 1080), four_three = menu_foot(1280, 960), tall = menu_foot(960, 1280);
    check(near(four_three.top, 906) && near(four_three.height, 54) && near(four_three.width, 1280), "4:3: 54 units under the strip");
    check(near(wide.top, 1019.25f) && near(wide.height, 60.75f) && near(wide.width, 1440), "16:9: the picture's width, not the window's");
    check(near(tall.top, 280 + 720 * kHelpStripEnd) && near(tall.width, 960) && tall.height > 300, "a taller window: the bar below the picture too");
    const auto fits = [&](const MenuFoot& foot, float scale, std::size_t level, std::size_t instance, const std::string& what) {
        const auto width = [&](std::size_t letters) { return float(letters) * 7 * scale; };
        const float pad = 8 * scale, line = 18 * scale;
        const TextSize two{level && instance ? width(std::max(level, instance)) : 0.0f, (13 + 4) * scale + line};
        const TextSize one{width(level && instance ? level + 3 + instance : level + instance), line};
        const auto fit = fit_menu_foot(foot, pad, two, one);
        const auto& text = fit.two_lines ? two : one;
        const float height = text.h * fit.font + 2 * fit.pad_y, box = text.w * fit.font + 2 * pad;
        check(fit.top >= foot.top - 0.01f && fit.top + height <= foot.top + foot.height + 0.01f, what + ": between the strip and the window's edge");
        check(box <= foot.width + 0.01f, what + ": inside the 4:3 picture");
        check(!fit.two_lines || (fit.font == 1.0f && two.w > 0), what + ": two lines in full size");
        return fit;
    };
    const auto lowered = level_sync_line(nullptr, [] {
        engine::GameSystem::PlayerSlot p;
        p.stats = stats_at(999, 0);
        p.stats.level_cap = 330;
        return p;
    }()).size();
    const std::size_t items = std::string("Strong items and X-Data boosts count only up to about level 300 here.").size(),
                      kim = std::string("Instance: Kim's (Public)").size(), longest = std::string("Instance: abcdefghijklmnopqrst's (Friends)").size();
    check(fits(four_three, 1, lowered, kim, "100 %, 4:3").two_lines && fits(four_three, 1, items, longest, "100 %, 4:3, items").two_lines,
          "100 % in a 4:3 window: two lines");
    check(fits(wide, 1, lowered, longest, "100 %, 16:9").two_lines, "100 % in a 16:9 window: two lines");
    // The handheld: one line, in full size for a lowered guest.
    auto fit = fits(wide, 2.31f, lowered, kim, "231 %");
    check(!fit.two_lines && fit.font == 1.0f, "231 %: one line in full size");
    fit = fits(wide, 2.31f, lowered, longest, "231 %, a name of 20 letters");
    check(!fit.two_lines && fit.font > 0.98f, "231 %: with the longest name too (" + std::to_string(fit.font) + ")");
    fit = fits(wide, 2.31f, items, longest, "231 %, items");
    check(!fit.two_lines && fit.font > 0.75f, "231 %: the longest line stays above 170 % (" + std::to_string(fit.font) + ")");
    check(fits(wide, 2.31f, 0, kim, "231 %, the instance alone").font == 1.0f && fits(wide, 2.31f, items, 0, "231 %, the level alone").font == 1.0f,
          "231 %: one of them alone in full size");
    for (const float scale : {1.0f, 1.5f, 2.0f, 2.31f, 3.0f, 4.0f})
        for (const auto& foot : {menu_foot(640, 480), four_three, wide, menu_foot(3840, 2160), tall})
            for (const auto level : {std::size_t(0), lowered, items})
                (void)fits(foot, scale, level, longest, std::to_string(int(scale * 100)) + " %, " + std::to_string(int(foot.width)) + " wide");
}

void modes() {
    check(parse_next_level_mode("off") == NextLevelMode::off && parse_next_level_mode("Everywhere") == NextLevelMode::everywhere &&
              parse_next_level_mode("online") == NextLevelMode::online && parse_next_level_mode("bogus") == NextLevelMode::online,
          "mode names");
    for (const auto mode : {NextLevelMode::off, NextLevelMode::online, NextLevelMode::everywhere})
        check(parse_next_level_mode(next_level_mode_name(mode)) == mode, "mode names round trip");
    check(!next_level_shown(NextLevelMode::off, true) && !next_level_shown(NextLevelMode::off, false), "off: never");
    check(next_level_shown(NextLevelMode::online, true) && !next_level_shown(NextLevelMode::online, false), "online: only online");
    check(next_level_shown(NextLevelMode::everywhere, true) && next_level_shown(NextLevelMode::everywhere, false), "everywhere");
    // (NLT1: the ping box left the lower left corner to the first panel's line.)
    for (const auto mode : {NextLevelMode::off, NextLevelMode::online, NextLevelMode::everywhere})
        for (const bool online : {false, true})
            check(net_indicator_on_top(mode, online) == next_level_shown(mode, online), "the ping box goes up exactly while the lines show");
    check(!net_indicator_on_top(NextLevelMode::off, true) && net_indicator_on_top(NextLevelMode::online, true),
          "online: off keeps the lower left, the default moves it");
    check(net_indicator_on_top(NextLevelMode::off, true, true) && !net_indicator_on_top(NextLevelMode::off, false, true),
          "a lowered player's Own LV line moves it with the option off too");
    for (const auto mode : {NextLevelMode::off, NextLevelMode::online, NextLevelMode::everywhere})
        for (const bool online : {false, true})
            for (const bool lowered : {false, true})
                check(!net_indicator_on_top(mode, online, lowered, true), "an open status window or shop: the box leaves the window's panels at the upper left");
    // On top, the box keeps out of the quest timer's and name's column (the
    // 4:3 picture's upper left: from 30 of 640 on, down to 96 of 480).
    check(net_indicator_top_y(1280, 960, 16, 300, 16) == 192.0f, "4:3 window: the box goes below the column (96 / 480 of 960)");
    check(net_indicator_top_y(1280, 960, 16, 300, 250) == 250.0f, "4:3 window: a box under a tall notice stays under it");
    check(net_indicator_top_y(1920, 1080, 18, 240, 18) == 18.0f, "16:9 window: the bar left of the picture holds the box (it ends at 258, the column starts at 307.5)");
    check(net_indicator_top_y(1920, 1080, 18, 320, 18) == 216.0f, "16:9 window: a box reaching into the column goes below it");
    check(net_indicator_top_y(960, 1280, 16, 200, 16) == 424.0f, "a taller window: the picture starts at 280, the column ends at 424");
    check(net_indicator_top_y(1280, 960, 16, 14, 16) == 16.0f, "a box left of the column (at 30 / 640 x 1280 = 60) stays in the corner");
}

void insertion() {
    engine::Node a, b, c, d;
    engine::GeometryData g;
    auto item = [&](const engine::Node* node, std::uint32_t order) {
        engine::DrawItem i;
        i.node = node;
        i.geometry = &g;
        i.order = order;
        return i;
    };
    const std::vector<engine::DrawItem> in{item(&a, 1), item(&b, 2), item(&c, 3), item(&b, 4)};
    std::vector<engine::DrawItem> out;
    // The line of b after b's first item, c's after c's, d's (not drawn) left out.
    const std::vector<HudInsert> inserts{{&c, item(&c, 30)}, {&b, item(&b, 20)}, {&d, item(&d, 40)}};
    check(insert_after_anchors(in, inserts, out) == 2, "two anchors drawn, two lines");
    std::vector<std::uint32_t> orders;
    for (const auto& i : out) orders.push_back(i.order);
    check(orders == std::vector<std::uint32_t>{1, 2, 20, 3, 30, 4}, "each line right after its anchor, the original order kept");
    check(insert_after_anchors(in, {}, out) == 0 && out.size() == in.size(), "no lines: the list as it is");
    for (std::size_t i = 0; i < in.size() && i < out.size(); ++i) check(out[i].node == in[i].node && out[i].order == in[i].order, "same items");
}

engine::FontImage synthetic_font() {
    engine::FontImage font;
    font.name = "NORMAL";
    font.line_height = 0.28f;
    font.binding = std::make_unique<engine::Attribute>();
    for (const char16_t c : kNextLevelGlyphs) {
        engine::Glyph g;
        g.advance = 0.1f;
        g.width = 0.1f;
        g.height = 0.27f;
        font.glyphs[std::uint32_t(c)] = g;
    }
    return font;
}

void item_look() {
    auto font = synthetic_font();
    check(!missing_glyph(font, kNextLevelGlyphs), "the stand-in font has the line's glyphs");
    check(missing_glyph(font, u"Next LV: 12%") == u'%', "a missing glyph is named");
    check(near(text_width(font, u"Next"), 0.4f), "ink width: the last glyph's right edge");
    GameTextLine line;
    const auto& first = line.get(font, u"Next LV: 12", 1.0f, 0xFFFFFFFFu, 0xFFFCE5D4u);
    const auto serial = first.serial.value;
    check(&line.get(font, u"Next LV: 12", 1.0f, 0xFFFFFFFFu, 0xFFFCE5D4u) == &first && first.serial.value == serial,
          "an unchanged line is the same geometry");
    check(first.colors.size() == first.positions.size() && first.colors[0] == 0xFFFFFFFFu && first.colors[3] == 0xFFFCE5D4u,
          "the gradient: white at the top, the label's blue at the foot");
    check(line.get(font, u"Next LV: 13", 1.0f, 0xFFFFFFFFu, 0xFFFCE5D4u).serial.value != serial, "a new amount is a new geometry");

    NextLevelLook look;
    look.font_cap_bottom = 0.0f;
    look.font_cap_top = 0.18f;
    engine::Node node;
    engine::GeometryData digits;
    digits.positions = {{-40, -51, -90}, {-10, -36, -90}};
    engine::DrawItem anchor;
    anchor.node = &node;
    anchor.geometry = &digits;
    anchor.model = engine::translation(-260, -160, 0);
    anchor.order = 105;
    anchor.state.color = {1, 1, 1, 0.5f};
    anchor.state.depth_test = true;
    const auto& geometry = line.get(font, u"Next LV: 12", 1.0f, 0xFFFFFFFFu, 0xFFFCE5D4u);
    const auto it = next_level_item(anchor, geometry, font, look);
    check(it.geometry == &geometry && it.node == &node && it.order == 105 && it.state.texture == font.binding.get() && it.state.texture_enabled,
          "the line: its glyphs, the font's texture, the digits' node and order");
    check(near(look.scale(), 50.0f) && near(it.model(0, 0), 50.0f) && near(it.model(1, 1), 50.0f), "font units to panel units");
    // The capitals' top (font y 0.18) lands at cap_top, the start at left, at the digits' depth.
    const auto top = engine::transform_point({0, 0.18f, 0}, it.model);
    check(near(top.x, -260 + look.left) && near(top.y, -160 + look.cap_top) && near(top.z, -90), "the line's place under the level");
    check(it.state.modulate && near(it.state.modulate->w, 0.5f) && it.state.depth_test && !it.state.cull_enabled, "the panel's fade carried");
}

// The overlays' line (game_font.hpp overlay_text: the chat box and the
// /notice): glyphs on one pen, '/' and ';' composed from '|', ':' and ','.
void overlay_line() {
    engine::FontImage font;
    font.binding = std::make_unique<engine::Attribute>();
    const auto glyph = [&](char16_t c, float advance, float x, float y, float w, float h, float u0, float v0) {
        engine::Glyph g;
        g.advance = advance, g.x_offset = x, g.y_offset = y, g.width = w, g.height = h;
        g.u0 = u0, g.v0 = v0, g.u1 = u0 + 0.01f, g.v1 = v0 + 0.02f;
        font.glyphs[std::uint32_t(c)] = g;
    };
    glyph(u'a', 0.10f, 0.01f, 0.0f, 0.08f, 0.15f, 0.1f, 0.1f);
    glyph(u' ', 0.05f, 0.0f, 0.0f, 0.0f, 0.0f, 0.2f, 0.2f);
    glyph(u'|', 0.06f, 0.02f, -0.05f, 0.02f, 0.30f, 0.3f, 0.3f);
    glyph(u':', 0.05f, 0.01f, 0.0f, 0.03f, 0.14f, 0.4f, 0.4f);
    glyph(u',', 0.05f, 0.01f, -0.04f, 0.03f, 0.06f, 0.5f, 0.5f);
    auto run = overlay_text(font, u"a a");
    check(run.quads.size() == 2 && run.first_quad == std::vector<std::size_t>{0, 1, 1, 2} && near(run.advance, 0.25f),
          "glyphs on one pen; a space moves it and draws nothing");
    check(near(run.quads[1].corner[0][0], 0.16f) && near(run.quads[1].corner[0][1], 0.15f) && near(run.quads[1].corner[2][1], 0.0f) &&
              near(run.quads[1].uv[0][1], 0.12f) && near(run.quads[1].uv[2][1], 0.1f),
          "x0 = pen + x offset; the top edge takes v1 (as layout_text)");
    const auto plain = engine::layout_text(font, u"a a", 0, 0.0f);
    check(plain.positions.size() == 8 && near(plain.positions[4].x, run.quads[1].corner[0][0]) && near(plain.positions[6].y, run.quads[1].corner[2][1]),
          "the same place as layout_text");
    run = overlay_text(font, u"a/a");
    const float lean = 0.30f * 0.16f;
    check(run.quads.size() == 3 && run.first_quad[1] == 1 && run.first_quad[2] == 2 && near(run.advance, 0.10f + 0.06f + 2 * lean + 0.10f),
          "'/': one quad, the stroke's advance and its lean");
    const auto& slash = run.quads[1];
    check(near(slash.corner[3][0], 0.10f + 0.02f) && near(slash.corner[1][0], 0.10f + 2 * lean + 0.02f + 0.02f) &&
              near(slash.corner[0][1], 0.25f) && near(slash.corner[3][1], -0.05f) && near(slash.uv[0][0], 0.3f),
          "'/': the '|' cell, its top to the right, its foot to the left");
    run = overlay_text(font, u";");
    check(run.quads.size() == 2 && near(run.advance, 0.05f), "';': two quads, the wider advance");
    check(near(run.quads[0].corner[3][1], 0.07f) && near(run.quads[0].corner[0][1], 0.14f) && near(run.quads[0].uv[3][1], 0.41f) &&
              near(run.quads[0].uv[0][1], 0.42f),
          "';': the colon's upper half");
    check(near(run.quads[1].corner[3][1], -0.04f) && near(run.quads[1].uv[0][0], 0.5f), "';': the comma under it");
    check(near(overlay_advance(font, u"a/;a b"), overlay_text(font, u"a/;a b").advance), "the advance alone is the run's");
    check(overlay_draws(font, u'/') && overlay_draws(font, u';') && !overlay_draws(font, u'#'), "what the line draws");
    run = overlay_text(font, u"a#a");
    check(run.quads.size() == 2 && near(run.advance, 0.26f), "a missing glyph: the pen moves 0.06, nothing drawn");
    font.glyphs.erase(std::uint32_t(u'|'));
    check(!overlay_draws(font, u'/'), "no '|': no '/' either");
}

void panel_texture(const std::filesystem::path& data) {
    comfort::Rig rig(data, "next_level_panel");
    rig.engine->flags()[4] = 1;
    if (!rig.enter("dng101b1")) return check(false, "Next LV: the cave loads");
    auto& game = *rig.engine;
    engine::FrameCamera camera;
    engine::Vec4f clear;
    engine::ShadowFrame shadow;
    std::vector<engine::DrawItem> items, shown;
    game.render(items, camera, clear, &shadow);
    const auto* node = game.get<engine::NumberCtrlManager>()->geometry_node("lvnm", 0);
    const auto* original = drawn_item(items, node);
    if (!original) return check(false, "Next LV: the original level is visible");
    const auto before = game.net_fingerprint();
    NextLevelHud line;
    std::vector<HudInsert> parts;
    check(line.collect(game, items, parts) == 1, "Next LV: a composite line still counts as a single player");
    check(insert_after_anchors(items, parts, shown) == parts.size(), "Next LV: every part follows the level position");
    bool digits = false, lv = false;
    for (const auto& part : parts) {
        const auto* texture = part.item.state.texture;
        if (texture == original->state.texture && part.item.geometry->positions.size() == 12) digits = true;
        if (texture && texture->image && texture->image.str(22) == "stpnlwn01.png" && part.item.geometry->positions.size() == 4) lv = true;
    }
    check(lv && digits, "Next LV: the original LV cell and the level's digit texture show 341");
    parts.clear();
    check(!line.collect(game, items, parts, false) && game.net_fingerprint() == before,
          "Next LV: hiding and showing the label cannot change simulation state");

    // The label, panel LV, colon and number stay separate. In particular,
    // a cap or a lowered guest must not replace another player's cached mesh.
    auto& stats = game.get<engine::GameSystem>()->players[0].stats;
    const auto saved = stats;
    auto collect = [&](int level, int cap, std::size_t count) -> const engine::GeometryData* {
        stats.level = level;
        stats.level_cap = cap;
        stats.next_exp = 3264519;
        stats.exp = 0;
        parts.clear();
        if (line.collect(game, items, parts) != 1 || parts.size() != count) {
            check(false, "panel: one cached prefix per player, even at the level cap");
            return nullptr;
        }
        const auto* g = parts.front().item.geometry;
        check(g && g->valid && !g->colors.empty() && g->colors.size() == g->positions.size() && g->texcoords.size() == g->positions.size() * 2 &&
              g->colors.front() != g->colors.back(), "panel: shaded letters have an edge and textured face");
        if (g) for (auto i : g->indices) check(i < g->positions.size(), "panel: valid glyph triangle");
        return g;
    };
    const auto* next = collect(998, 0, 4);
    if (next) check(next->bounds_max.x + 2 + 25 + 7 * 8 <= line.look().max_width &&
                    parts.back().item.geometry->positions.size() == 28, "seven digits fit beside NEXT LV");
    const auto check_letters = [&](const engine::GeometryData* mesh, std::u16string_view word) {
        const auto* font = game_font(game);
        if (!mesh || !font || mesh->texcoords.empty()) return check(false, "HUD font cells available");
        // Even the outline layers must avoid sampling the next letter in font00.
        for (std::size_t i = 0; i < mesh->texcoords.size(); i += 2) {
            const auto u = mesh->texcoords[i];
            bool inside = false;
            for (auto c : word) {
                const auto& g = font->glyphs.at(c);
                const auto half = std::abs(g.v1 - g.v0) / 54.f;
                inside |= u >= g.u0 + half && u <= g.u1 - half;
            }
            check(inside, "letter UV clears neighbouring font cells by at least half a texel");
        }
    };
    check_letters(next, u"NEXT");
    const auto* own = collect(300, 33, 4);
    check_letters(own, u"OWN");
    check(own && own != next && own->bounds_max.x + 27 + 3 * 8 <= line.look().max_width, "OWN LV for a lowered player");
    check(collect(999, 0, 3) == next, "level cap reuses NEXT and draws dashes with the colon");
    stats = saved;
}

void real_font(const std::filesystem::path& data, const char* charset) {
    const auto resources = MountedResources::open(data);
    const auto document = read_igb_document(resources.read("bectext.igb"));
    const auto fonts = engine::read_font_images(document);
    const auto found = fonts.find("NORMAL");
    check(found != fonts.end(), "bectext.igb has NORMAL");
    if (found == fonts.end()) return;
    const auto& font = *found->second;
    const auto missing = missing_glyph(font, kNextLevelGlyphs);
    check(!missing, "NORMAL has every glyph of the line");
    // The chat's characters (data/online/chat_charset.txt): NORMAL has them
    // all but '/' and ';', which the overlays compose from its own glyphs.
    if (charset) {
        std::ifstream in(charset, std::ios::binary);
        check(in.good(), "chat_charset.txt opens");
        std::string line, lacking;
        int count = 0;
        while (std::getline(in, line)) {
            if (!line.starts_with("U+")) continue;
            const auto c = char16_t(std::stoul(line.substr(2, 4), nullptr, 16));
            ++count;
            if (!font.glyphs.contains(std::uint32_t(c))) lacking += char(c);
            check(overlay_draws(font, c), "the overlays draw " + line);
        }
        check(count == 142 && lacking == "/;", "NORMAL lacks '/' and ';' of the chat's 142 characters (it lacks: " + lacking + ")");
        const auto slash = overlay_text(font, u"/"), semicolon = overlay_text(font, u";");
        check(slash.quads.size() == 1 && semicolon.quads.size() == 2 && slash.advance > 0 && semicolon.advance > 0, "'/' and ';' composed");
    }
    // NL1 evidence: the cells the capitals and digits stand in.
    for (const char16_t c : std::u16string(u"LNex:0189-")) {
        const auto& g = font.glyphs.at(std::uint32_t(c));
        std::printf("  glyph '%c' advance %.4f x %.4f y %.4f w %.4f h %.4f uv (%.5f, %.5f)-(%.5f, %.5f)\n", char(c), g.advance, g.x_offset,
                    g.y_offset, g.width, g.height, g.u0, g.v0, g.u1, g.v1);
    }
    NextLevelLook look;
    const auto& l = font.glyphs.at(u'L');
    look.font_cap_top = l.y_offset + l.height * kCapTop;
    look.font_cap_bottom = l.y_offset + l.height * kCapBottom;
    const float width = text_width(font, u"Next LV: 3264519") * look.scale();
    std::printf("  longest line: %.1f panel units unsqueezed (room %.0f), scale %.2f\n", width, look.max_width, look.scale());
    check(width > 0, "the longest line has a width");
}

} // namespace

int main(int argc, char** argv) {
    try {
        amounts();
        lowered();
        menu_foot_box();
        modes();
        insertion();
        item_look();
        overlay_line();
        const char* env = std::getenv("DW4_TEST_DATA");
        const std::filesystem::path data = argc > 1 && argv[1][0] ? argv[1] : env ? env : "";
        if (!data.empty() && std::filesystem::exists(data)) {
            real_font(data, argc > 2 ? argv[2] : nullptr);
            panel_texture(data);
        }
        else std::cout << "hud_next_level: no game data, the real font skipped\n";
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "hud_next_level: all passed\n";
    return 0;
}
