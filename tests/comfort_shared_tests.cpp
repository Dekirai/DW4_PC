// The comfort update's shared pieces (0.3.2): the slots of this machine, the
// overlays' boxes (hud_zones.hpp), our own pictures (stat_art.hpp), the draw
// items in a panel's space (hud_panel_items.hpp), one insert list for every
// HUD part (hud_insert.hpp) and the host's rules of the lobby fast travel
// (travel_host.hpp: the step's permission, the save state file's version).

#include "hud_insert.hpp"
#include "hud_panel_items.hpp"
#include "hud_zones.hpp"
#include "local_slots.hpp"
#include "stat_art.hpp"
#include "travel_host.hpp"

#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>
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

void slots() {
    const auto couch = local_slots(false, false, 0);
    check(couch(0) && couch(3) && !couch(4) && !couch(-1), "offline every slot plays here");
    const auto lan = local_slots(false, true, 2);
    check(lan(2) && !lan(0) && lan.lan() && !lan.online(), "LAN: the own slot alone");
    const auto online = local_slots(true, false, 1);
    check(online(1) && !online(0) && online.online(), "online: the own slot alone");
    check(local_slots(true, false, -1)(0), "online before the session gave a slot: slot 0");
}

void zones() {
    HudZones z;
    z.begin();
    z.report(HudZone::chat, {0, 100, 200, 300});
    check(z.boxes().size() == 1, "a report of this picture");
    z.begin();
    check(z.boxes().size() == 1, "not reported yet: the last picture's box");
    z.report(HudZone::chat, {0, 150, 200, 300});
    check(z.boxes().size() == 1 && z.box(HudZone::chat)->top == 150, "reported: only the new box");
    z.report(HudZone::messages, {});
    z.report(HudZone::online_lines, {300, 400, 500, 420});
    z.report(HudZone::online_lines, {280, 430, 520, 450});
    check(z.boxes().size() == 3, "an empty box is none, a zone may have two");
    const auto lines = z.box(HudZone::online_lines);
    check(lines && lines->left == 280 && lines->top == 400 && lines->right == 520 && lines->bottom == 450, "a zone's boxes joined");
    z.begin();
    z.begin();
    check(z.boxes().empty() && !z.box(HudZone::chat), "a box that went away is gone after one picture");

    // 1920 x 1080 with widescreen, the window at twice the ImGui units.
    const HudFrame frame{viewport_box(0, 0, 1920, 1080, 1080, 2, 2), viewport_box(240, 0, 1440, 1080, 1080, 2, 2)};
    check(near(frame.wide.right, 960) && near(frame.wide.bottom, 540) && near(frame.screen.left, 120) && near(frame.unit(), 1.125f), "a window in ImGui units");
    const auto middle = frame.layer_box(-10, -20, 10, 20);
    check(near((middle.left + middle.right) / 2, 480) && near((middle.top + middle.bottom) / 2, 270) && near(middle.height(), 45), "a layer box, y up");
    // A letterboxed picture: GL counts from below.
    const auto bars = viewport_box(0, 100, 800, 600, 900, 1, 1);
    check(near(bars.top, 200) && near(bars.bottom, 800), "a viewport's box from the top");

    // A boss's HP bar is 480 of the 640 units wide and 24 high; the first side quest's stands 40 to the right.
    const auto bar = boss_bar_box(frame), quest = boss_bar_box(frame, 40, 205);
    const auto covers = [](const HudBox& box, const HudBox& what) {
        return box.left <= what.left && box.right >= what.right && box.top <= what.top && box.bottom >= what.bottom;
    };
    check(covers(bar, frame.layer_box(-240, 193, 240, 217)) && covers(quest, frame.layer_box(-200, 193, 280, 217)), "the whole bar, wherever it stands");
    check(near((bar.left + bar.right) / 2, 480) && bar.height() < 30 * frame.unit() && bar.width() < 500 * frame.unit(), "and little more");
    // The second side quest's counters reach layer y -96, the quick panel panel y 98 (the panel stands at -160).
    const auto over = [&](float zone) { return frame.wide.bottom - frame.wide.height() * zone; };
    check(over(kCounterPanelZone) <= frame.layer_box(0, -160, 1, -96).top && over(kPanelZone) > over(kCounterPanelZone) &&
              over(kOpenPanelZone) <= frame.layer_box(0, -160, 1, -62).top,
          "the panels' zone reaches over what stands on them");
}

// The share of a cell's square a picture inks, and whether it stays off the
// square's edge.
void pictures() {
    const auto& atlas = stat_atlas();
    check(atlas.image.width == StatAtlas::kWidth && atlas.image.height == StatAtlas::kHeight &&
              atlas.image.rgba.size() == std::size_t(StatAtlas::kWidth) * StatAtlas::kHeight * 4,
          "the atlas's size");
    std::set<std::vector<std::uint8_t>> shapes;
    for (std::size_t i = 0; i < kStatIconCount; ++i) {
        const auto uv = stat_icon_uv(StatIcon(i)), cell = stat_cell_uv(StatIcon(i));
        const int x0 = int(std::lround(uv[0] * atlas.image.width)), y0 = int(std::lround(uv[1] * atlas.image.height));
        const int x1 = int(std::lround(uv[2] * atlas.image.width)), y1 = int(std::lround(uv[3] * atlas.image.height));
        check(x1 - x0 == StatAtlas::kIconSize && y1 - y0 == StatAtlas::kIconSize, "picture " + std::to_string(i) + ": a square");
        check(cell[0] <= uv[0] && cell[1] <= uv[1] && cell[2] >= uv[2] && cell[3] >= uv[3], "picture " + std::to_string(i) + ": inside its cell");
        int inked = 0;
        bool edge = false;
        std::vector<std::uint8_t> silhouette;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                const auto* p = &atlas.image.rgba[(std::size_t(y) * std::size_t(atlas.image.width) + std::size_t(x)) * 4];
                const bool on = p[3] > 127;
                silhouette.push_back(on);
                inked += on;
                if (on && (x == x0 || y == y0 || x == x1 - 1 || y == y1 - 1)) edge = true;
            }
        const float share = float(inked) / float(StatAtlas::kIconSize * StatAtlas::kIconSize);
        check(share > 0.12f && share < 0.9f, "picture " + std::to_string(i) + ": inks " + std::to_string(share) + " of its square");
        check(!edge, "picture " + std::to_string(i) + ": reaches its square's edge");
        shapes.insert(std::move(silhouette));
    }
    check(shapes.size() == kStatIconCount, "every picture has a shape of its own");
    check(weapon_type_icon("w_axe03", 1) == StatIcon::axe && weapon_type_icon("w_common01", 4) == StatIcon::gun &&
              weapon_type_icon("w_unknown", 99) == StatIcon::blade,
          "the weapon types by package, then by skill");
}

void panel_items() {
    engine::GeometryData digits;
    digits.positions = {{0, 0, 3}};
    engine::DrawItem anchor;
    anchor.geometry = &digits;
    anchor.model = engine::translation(100, 50, 0);
    anchor.state.color = {1, 1, 1, 0.5f};
    anchor.state.modulate = engine::Vec4f{1, 1, 1, 0.8f};
    const auto rect = panel_rect(anchor, {42, -7, 104, -1}, {1, 0, 0, 1}, 1);
    const auto corner = [&](const engine::DrawItem& item, std::size_t v) {
        const auto& p = item.geometry->positions[v];
        const auto& m = item.model;
        return engine::Vec3f{p.x * m(0, 0) + p.y * m(1, 0) + p.z * m(2, 0) + m(3, 0), p.x * m(0, 1) + p.y * m(1, 1) + p.z * m(2, 1) + m(3, 1),
                             p.x * m(0, 2) + p.y * m(1, 2) + p.z * m(2, 2) + m(3, 2)};
    };
    const auto tl = corner(rect, 0), br = corner(rect, 2);
    check(near(tl.x, 142) && near(tl.y, 49) && near(br.x, 204) && near(br.y, 43) && near(tl.z, 3), "a rectangle in the panel's space at the digits' depth");
    check(!rect.state.texture_enabled && rect.state.color.x == 1 && rect.state.color.y == 0, "a plain colour");
    check(rect.state.modulate && near(rect.state.modulate->w, 0.4f), "the panel's fade");
    const auto wide = panel_rect(anchor, {0, 0, 10, 10}, {1, 1, 1, 1}, 2);
    check(wide.geometry == rect.geometry && wide.instance != rect.instance, "one geometry, a placement of its own");
    const auto picture = panel_picture(anchor, {0, 0, 10, 10}, StatIcon::axe, {1, 1, 1, 1}, 3);
    check(picture.state.texture == &stat_art_binding() && picture.state.texture_enabled && !picture.state.texture->image &&
              picture.geometry->texcoords.size() == 8 && near(picture.geometry->texcoords[1], stat_icon_uv(StatIcon::axe)[1]),
          "a picture: the atlas's binding, v top at the upper corners");
}

void one_list() {
    engine::Node hp0, hp1, gone;
    std::vector<engine::DrawItem> in(3), out;
    in[0].node = &hp0;
    in[1].node = &hp1;
    in[2].node = &hp0; // (the same node drawn twice: only the first one is an anchor)
    engine::DrawItem a, b, c;
    a.layer = 11;
    b.layer = 12;
    c.layer = 13;
    check(insert_after_anchors(in, {{&hp0, a}, {&hp1, c}, {&hp0, b}, {&gone, a}}, out) == 3, "three placed, the one without an anchor left out");
    check(out.size() == 6 && out[1].layer == 11 && out[2].layer == 12 && out[4].layer == 13, "after their anchors, in the list's order");
    check(drawn_item(in, &hp1) == &in[1] && !drawn_item(in, &gone) && !drawn_item(in, nullptr), "an anchor's drawn item");
}

void travel_rules() {
    std::array<PadSample, 4> pads{};
    check(!travel_step(true, false, true, 1, pads), "no button, no permission");
    pads[1].buttons = pad_button::down;
    check(travel_step(true, false, true, 1, pads), "offline and in the own online lobby, any player's pad");
    check(!travel_step(false, false, true, 1, pads), "the switch");
    check(!travel_step(true, true, true, 1, pads), "a LAN guest does not initiate a trip");
    pads[0].buttons = pad_button::down;
    check(travel_step(false, true, true, 1, pads) && travel_step(true, true, true, 1, pads),
          "LAN player one can open Challenges, regardless of local options");
    pads[0].buttons = 0;
    check(!travel_step(true, false, false, 1, pads), "never outside the lobby");
    check(!travel_step(true, false, true, 2, pads), "never in a stage two machines simulate");
    pads[1].buttons = pad_button::up;
    check(!travel_step(true, false, true, 1, pads), "another button");

    check(state_file_version(false, 0) == 2 && state_file_version(false, 5) == 2, "a file without travel: 0.3.1 reads it");
    check(state_file_version(true, 0) == 3, "a step with the permission: 0.3.1 refuses the file");
    check(state_file_version(false, engine::travel::kFirstPoint) == 3, "made after an arrival by travel: refused too");

    using engine::travel::Answer;
    check(travel_refusal(true, false, true, true, Answer::opens).empty(), "the button works in the lobby");
    check(!travel_refusal(true, true, true, true, Answer::opens).empty() && !travel_refusal(true, false, false, false, Answer::opens).empty() &&
              !travel_refusal(true, false, true, false, Answer::opens).empty() && !travel_refusal(false, false, true, true, Answer::opens).empty(),
          "grey on LAN, outside the lobby, in the Commander Room, switched off");
    check(!travel_refusal(true, false, true, true, Answer::busy).empty() && !travel_refusal(true, false, true, true, Answer::closed).empty(),
          "grey while a window is open or a scene runs, and in the consoles' corridor");
    check(travel_refusal(true, false, false, false, Answer::busy) == travel_refusal(true, false, false, false, Answer::opens),
          "outside the lobby that is the reason, whatever else is open");
    PromptFace face;
    check(travel_hint(face, true).find("F1 > General") != std::string::npos && travel_hint(face, false).find("F1 > Settings") != std::string::npos,
          "no key for the button: the menu's row, by the menu's own page name");
    face.key = "Down";
    check(travel_hint(face, false).find("{DDOWN}") == 0, "a key: the button");
}

// The press F1's row and a UI test run make: some steps, whatever the engine's frame counter does.
void fed_press() {
    FedPress fed;
    check(fed.take() == 0, "nothing pressed");
    fed.press(pad_button::down);
    int held = 0;
    for (int step = 0; step < 100; ++step) held += fed.take() == pad_button::down;
    check(held == 3 && fed.take() == 0, "held for three steps, then up for good");
    fed.press(pad_button::down);
    check(fed.take() == pad_button::down, "down in the first step");
    fed.clear(); // (a state was loaded, a session started, the console restarted)
    check(fed.take() == 0 && fed.take() == 0, "a new engine gets nothing of it");
    fed.press(pad_button::a, 1);
    check(fed.take() == pad_button::a && fed.take() == 0, "a press of one step");
    fed.press(pad_button::a);
    fed.press(pad_button::b);
    check(fed.take() == pad_button::b, "the newer press");
}

} // namespace

int main() {
    slots();
    zones();
    pictures();
    panel_items();
    one_list();
    travel_rules();
    fed_press();
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "comfort_shared: all passed\n";
    return 0;
}
