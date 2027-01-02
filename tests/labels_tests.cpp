// Overhead name tags: the projection onto the window (the game camera, the
// renderer's widescreen widening, the window's pixel scale), the head point
// and its follow of the head (traces of a jump, a run and a leap), the
// distance fade, which labels show in which mode, the smooth-motion blend
// with jumps and remote players, and the AFK mark (who carries it, when it
// shows without the tag, its place in the layout, its letters).
#include "overhead_labels.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace {
using namespace dw4::game;
using dw4::engine::Vec3f;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
bool near(float a, float b, float tolerance = 0.05f) { return std::abs(a - b) <= tolerance; }

LabelView view_4x3() {
    LabelView view;
    view.camera.view = dw4::engine::look_at({0, 0, 100}, {0, 0, 0}, {0, 1, 0});
    view.camera.projection = dw4::engine::perspective_horizontal(54.43f * 3.14159265f / 180.0f, 640.0f / 448.0f, 1.0f, 4000.0f);
    view.wide_x = 160;
    view.wide_y = 0;
    view.wide_width = 960;
    view.wide_height = 720;
    view.window_height = 720;
    return view;
}

void projection() {
    auto view = view_4x3();
    const auto centre = project_label({0, 0, 0}, view);
    check(centre && near(centre->x, 640) && near(centre->y, 360), "the look-at target is the picture's centre");
    check(near(centre->distance, 100, 0.01f), "distance from the eye");
    const auto above = project_label({0, 10, 0}, view);
    check(above && near(above->x, 640) && above->y < centre->y, "higher in the world is higher on the screen (y down)");
    const auto right = project_label({10, 0, 0}, view);
    check(right && right->x > centre->x, "x to the right");
    check(!project_label({0, 0, 200}, view), "behind the camera: none");
    check(!project_label({1000, 0, 0}, view), "far outside the picture: none");
    // Widescreen: the 3D view fills a 1280-wide window with column 0 of the
    // projection widened; a point inside the 4:3 part stays where the 4:3
    // picture had it.
    LabelView wide = view;
    wide.wide_x = 0;
    wide.wide_width = 1280;
    wide.widen = (960.0f / 720.0f) / (1280.0f / 720.0f);
    for (const Vec3f p : {Vec3f{0, 0, 0}, Vec3f{20, 5, 0}, Vec3f{-30, -8, 10}}) {
        const auto narrow_point = project_label(p, view);
        const auto wide_point = project_label(p, wide);
        check(narrow_point && wide_point && near(narrow_point->x, wide_point->x, 0.1f) && near(narrow_point->y, wide_point->y, 0.1f),
              "widescreen keeps the 4:3 positions");
    }
    // The window's pixels per ImGui unit (high DPI): ImGui units are halved.
    LabelView dpi = view;
    dpi.scale_x = dpi.scale_y = 2.0f;
    const auto scaled = project_label({0, 0, 0}, dpi);
    check(scaled && near(scaled->x, 320) && near(scaled->y, 180), "framebuffer scale");
    // A picture lower in the window (wide_y from the bottom, GL style).
    LabelView letterbox = view;
    letterbox.window_height = 800;
    letterbox.wide_y = 40;
    const auto boxed = project_label({0, 0, 0}, letterbox);
    check(boxed && near(boxed->y, 800 - 40 - 360), "viewport y counts from the bottom");
    const auto eye = camera_eye(view.camera.view);
    check(near(eye.x, 0) && near(eye.y, 0) && near(eye.z, 100), "camera eye");
}

void fade_and_modes() {
    check(label_fade(100) == 1.0f && label_fade(350) == 1.0f && label_fade(700) == 0.0f && near(label_fade(525), 0.5f), "fade");
    check(parse_label_mode("auto") == LabelMode::automatic && parse_label_mode("ALL") == LabelMode::all &&
              parse_label_mode("off") == LabelMode::off && parse_label_mode("bogus") == LabelMode::automatic,
          "modes");
    for (const auto mode : {LabelMode::automatic, LabelMode::all, LabelMode::off})
        check(parse_label_mode(label_mode_name(mode)) == mode, "mode names round trip");
    // settings.ini's text and the own tag's switch; "others" (DW4_LABELS, a
    // file of 0.2.10 or earlier) is auto without the own tag.
    const auto same = [](const LabelRule& a, const LabelRule& b) { return a.mode == b.mode && a.own == b.own && a.online == b.online; };
    check(same(parse_label_rule("auto"), {LabelMode::automatic, true, false}) && same(parse_label_rule("All", false), {LabelMode::all, false, false}) &&
              same(parse_label_rule("off"), {LabelMode::off, true, false}),
          "rules");
    for (const char* others : {"others", "Others"})
        for (const bool own : {true, false})
            check(same(parse_label_rule(others, own), {LabelMode::automatic, false, false}), "others: auto without the own tag, whatever the switch says");
}

// Every mode, the own tag's switch, online or not, 1 to 4 players: whether
// the own tag and another player's show.
void who_shows() {
    for (int players = 1; players <= 4; ++players)
        for (const bool online : {false, true})
            for (const auto mode : {LabelMode::automatic, LabelMode::all, LabelMode::off})
                for (const bool own : {true, false}) {
                    const LabelRule rule{mode, own, online};
                    const std::string at = std::string(label_mode_name(mode)) + (own ? ", own on" : ", own off") + (online ? ", online, " : ", offline, ") +
                                           std::to_string(players) + " players";
                    const bool own_shows = label_visible(rule, true, players), other_shows = label_visible(rule, false, players);
                    if (mode == LabelMode::off) check(!own_shows && !other_shows, at + ": none");
                    else if (!own) check(!own_shows && other_shows, at + ": every tag but the own one");
                    else if (online) check(own_shows && other_shows, at + ": everyone, the own one also while alone");
                    else if (mode == LabelMode::all) check(own_shows && other_shows, at + ": everyone");
                    else check(own_shows == (players >= 2) && other_shows == (players >= 2), at + ": everyone with two or more");
                }
    // The former mode "others" showed every tag but the own one, for any
    // number of players, online and offline; its successor shows the same.
    for (int players = 0; players <= 8; ++players)
        for (const bool online : {false, true}) {
            auto rule = parse_label_rule("others");
            rule.online = online;
            check(!label_visible(rule, true, players) && label_visible(rule, false, players), "others keeps what it showed");
        }
}

// Round 54's measurement of the 16 forms (world units above the model's
// origin; hidden 4-player runs with the initial weapons, DW4_RENDER=1, every
// second frame): the skinned figure as the renderer draws it (the vertices
// through the palette, as the shader does) and the pose's joints. "field" is
// the SQ_WAIT stance in dng101b1, "lobby" the one in stagML11 (another idle
// for some forms). head top: the highest vertex that moves with the head
// joint (Head / Head01 and below); near top: the highest vertex (weapons
// left out) within 2 units of the head joint horizontally, which also takes
// a collar or wings beside the head - the form's table height is the higher
// of the two stances. Highest joint: any joint, the stance (both), a run
// (SQ_WALK), the combo (SQ_ATCK1 V*), holding A to charge (SQ_ATCK1 K*), the
// charged attack's leap (SQ_ATCKTM; the model's origin stays on the ground)
// and a technique (SQ_WAZA). Round 50's rule put the tag a quarter of the
// highest joint above it (1.8 at least): its range in the stance, in a run
// and its highest anywhere in those actions. While digivolving no player
// model is drawn (the Digi-Lab window hides the tags; the evolution scene
// stagML14 shows its own panels).
struct MeasuredForm {
    const char* name;
    float head_top_field, head_top_lobby, near_top_field, near_top_lobby, head_joint_field, head_joint_lobby;
    float joint_stance, joint_run, joint_attack, joint_charge, joint_leap, joint_technique;
    float r50_stance_low, r50_stance_high, r50_run_low, r50_run_high, r50_actions_high;
};
constexpr MeasuredForm kMeasured[16] = {
    {"Agumon", 8.3f, 8.3f, 8.3f, 8.3f, 6.0f, 6.0f, 6.0f, 8.0f, 9.1f, 5.8f, 17.2f, 6.0f, 7.2f, 7.8f, 6.2f, 10.0f, 21.5f},
    {"Veemon", 9.7f, 8.7f, 9.2f, 8.7f, 6.1f, 6.0f, 7.8f, 8.0f, 7.3f, 5.8f, 17.2f, 7.1f, 9.0f, 9.7f, 6.2f, 10.0f, 21.5f},
    {"Guilmon", 9.6f, 9.9f, 8.7f, 9.6f, 5.1f, 6.0f, 7.8f, 8.0f, 6.1f, 5.8f, 17.2f, 6.0f, 6.2f, 9.7f, 6.2f, 10.0f, 21.5f},
    {"Dorumon", 8.4f, 8.2f, 8.2f, 8.2f, 5.1f, 6.0f, 7.8f, 8.0f, 7.1f, 5.8f, 17.2f, 6.0f, 6.2f, 9.7f, 6.2f, 10.0f, 21.5f},
    {"WereGarurumon", 11.3f, 13.8f, 11.9f, 13.8f, 8.6f, 11.2f, 11.2f, 10.6f, 11.2f, 11.9f, 24.0f, 9.2f, 11.0f, 14.0f, 11.1f, 13.2f, 30.0f},
    {"H-Kabuterimon", 16.4f, 16.0f, 13.9f, 14.0f, 11.2f, 11.2f, 11.2f, 11.2f, 14.2f, 11.9f, 24.0f, 10.7f, 14.0f, 14.1f, 11.7f, 14.0f, 30.0f},
    {"WarGreymon", 12.1f, 13.4f, 12.1f, 12.8f, 9.4f, 10.8f, 10.8f, 12.1f, 12.8f, 10.6f, 11.4f, 9.4f, 11.4f, 13.4f, 11.8f, 15.1f, 16.0f},
    {"Cl-Angemon", 12.6f, 12.7f, 12.6f, 12.7f, 11.1f, 11.3f, 11.3f, 11.1f, 11.1f, 11.9f, 24.0f, 16.1f, 13.9f, 14.1f, 11.7f, 13.9f, 30.0f},
    {"Beelzemon BM", 13.7f, 13.8f, 13.7f, 13.8f, 11.2f, 11.2f, 13.2f, 12.9f, 13.1f, 8.8f, 10.3f, 11.9f, 16.2f, 16.5f, 11.8f, 16.1f, 16.3f},
    {"Alphamon", 14.3f, 14.4f, 13.2f, 13.2f, 11.3f, 11.3f, 11.3f, 11.3f, 11.3f, 11.9f, 24.0f, 10.8f, 14.1f, 14.1f, 11.7f, 14.1f, 30.0f},
    {"BK WarGreymon", 12.1f, 13.4f, 12.1f, 12.8f, 9.4f, 10.8f, 10.8f, 12.1f, 12.8f, 10.6f, 11.4f, 16.1f, 11.4f, 13.4f, 11.8f, 15.1f, 20.1f},
    {"IPDramon FM", 13.7f, 13.5f, 13.7f, 13.5f, 11.2f, 11.2f, 13.5f, 11.2f, 11.2f, 8.8f, 10.3f, 16.1f, 14.0f, 16.9f, 11.8f, 14.1f, 20.1f},
    {"IPDramon PM", 14.0f, 13.7f, 14.0f, 13.7f, 11.2f, 11.2f, 13.6f, 11.2f, 11.2f, 9.4f, 24.0f, 16.1f, 14.0f, 17.0f, 11.7f, 14.1f, 30.0f},
    {"MetalGarurumon", 14.3f, 14.3f, 13.7f, 13.7f, 11.3f, 11.3f, 11.3f, 11.1f, 11.2f, 8.4f, 10.3f, 16.1f, 14.0f, 14.2f, 11.1f, 13.9f, 20.1f},
    {"Gallantmon CM", 13.3f, 13.4f, 13.3f, 13.3f, 11.2f, 11.2f, 11.2f, 11.2f, 11.2f, 9.4f, 24.0f, 16.1f, 14.0f, 14.1f, 11.7f, 14.1f, 30.0f},
    {"Susanomon", 13.6f, 13.6f, 13.6f, 13.6f, 11.2f, 11.2f, 11.7f, 11.2f, 14.2f, 9.4f, 24.0f, 16.1f, 14.0f, 14.7f, 11.7f, 14.1f, 30.0f},
};

void heads() {
    dw4::engine::Node node;
    node.matrix = dw4::engine::translation(10, 5, -3);
    const auto table = head_point(node, 0);
    check(near(table.x, 10) && near(table.z, -3) && near(table.y, 5 + form_label_height(0) + 1), "a form: its height, 1 above");
    check(form_label_height(-1) == 30.0f && form_label_height(17) == 30.0f, "unknown form");
    check(near(form_label_height(16), 14.f) && near(form_head_rise(16, 7.f), 1.f), "private rig follows the driver above rest");
    // A form's tag keeps its height whatever the pose does: a raised weapon
    // arm, an attack's leap, a run's bounce (round 50 followed the highest
    // joint: Agumon's tag hopped 6.2..10.0 in a run, up to 21.5 in a leap).
    for (const float joint : {5.6f, 9.1f, 17.2f, 1.0f, 40.0f})
        check(near(head_point(node, 0, 5.0f + joint).y, 5 + form_label_height(0) + 1), "the pose does not move a form's tag");
    // The head point stands over the head joint (the followed offset moves
    // it sideways) and rises with the head (the followed lift).
    const auto over = head_point(node, 3, std::nullopt, Vec3f{1.5f, 0.0f, -0.5f});
    check(near(over.x, 11.5f) && near(over.z, -3.5f) && near(over.y, 5 + form_head(3)->height + 1), "over the head joint at its height");
    check(near(head_point(node, 3, std::nullopt, Vec3f{1.5f, 2.5f, -0.5f}).y, 5 + form_head(3)->height + 1 + 2.5f), "lifted with the head");
    check(near(head_point(node, 3, std::nullopt, Vec3f{0.0f, -4.0f, 0.0f}).y, over.y), "never below its height");
    // Without a pose (no head joint): the higher stance's height.
    check(near(head_point(node, 4).y, 5 + form_label_height(4) + 1) && form_label_height(4) > form_head(4)->height + 1.5f,
          "no pose: the higher stance (WereGarurumon's upright lobby stance)");
    // A model of no known form: the bounding box, the highest joint, else 30.
    dw4::engine::Node body;
    body.has_bound = true;
    body.bound_min = {-5, 0, -5};
    body.bound_max = {5, 26, 5};
    node.children.push_back(&body);
    check(near(head_point(node, 0).y, 5 + form_label_height(0) + 1), "a form ignores its bounding box");
    check(near(head_point(node, -1).y, 5 + 26 * 0.45f + 1), "no form: a share of the bounding box's top");
    body.bound_max.y = 900; // a cull box of a whole level
    check(near(head_point(node, -1).y, 5 + 30 + 1), "an absurd box gives way to 30 units");
    check(near(head_point(node, -1, 5.0f + 14.0f).y, 5 + 14 + 14 * 0.25f), "no form: the highest joint, a share of its height above");
    check(near(head_point(node, 17, 5.0f + 5.6f).y, 5 + 5.6f + 1.8f), "no form: at least 1.8 above the joint");
    check(near(head_point(node, -1, 5.0f + 40.0f).y, 5 + 40 + 6), "no form, a tall figure: the margin stays small");
    check(near(head_point(node, -1, 5.0f + 1.0f).y, 5 + 30 + 1), "no form: a joint at the feet is no head");
}

void measured_forms() {
    for (int species = 0; species < 16; ++species) {
        const auto& m = kMeasured[species];
        const std::string name = m.name;
        const auto* head = form_head(species);
        check(head != nullptr, name + ": in the table");
        // The joint is the measured standing height (the higher stance).
        check(near(head->joint, std::max(m.head_joint_field, m.head_joint_lobby), 0.01f), name + ": the head joint's standing height");
        // The tag in each stance (the head joint at its standing height
        // there): the bars clear the head and what is close to it, and do
        // not float above it by more than a unit (round 54 put WereGarurumon's
        // 2.9 above its field stance's head).
        for (const auto& [joint, top, stance] : {std::tuple{m.head_joint_field, m.near_top_field, "field"},
                                                 std::tuple{m.head_joint_lobby, m.near_top_lobby, "lobby"}}) {
            const float rest = head->height + form_head_rise(species, joint);
            check(rest >= top - 0.01f, name + ": the bars clear the head in the " + stance + " stance");
            check(rest - top <= 1.0f, name + ": not far above the head in the " + stance + " stance");
        }
        // Without a pose the higher stance, both covered.
        check(form_label_height(species) >= std::max(m.near_top_field, m.near_top_lobby) - 0.01f &&
                  form_label_height(species) <= std::max(m.near_top_field, m.near_top_lobby) + 1.0f,
              name + ": no pose: the higher stance");
        // The head joint (the follow's reference) sits inside the figure.
        check(m.head_joint_field < m.head_top_field && m.head_joint_lobby < m.head_top_lobby, name + ": the head joint below its top");
    }
    // Left out on purpose: weapons held up beside the head (Beelzemon BM's
    // gun at 25.5) and horns further out ahead (H-Kabuterimon's at 16.4).
    check(form_label_height(8) + 1.0f < 25.5f && form_label_height(5) < kMeasured[5].head_top_field, "left out: weapons, far horns");
    check(!form_head(-1) && !form_head(17) && form_head_rise(17, 50.0f) == 0.0f, "another species: no head");
    // WereGarurumon rests on its field stance (the reviewed 3.6 to 3.9 above
    // the head in every dungeon), its upright lobby stance lifts the tag.
    check(form_head(4)->height + 1.0f - kMeasured[4].head_top_field < 1.7f, "WereGarurumon's field tag at its head");
    check(form_head_rise(4, kMeasured[4].head_joint_lobby) > 1.5f && form_head_rise(4, kMeasured[4].head_joint_field) == 0.0f,
          "WereGarurumon's lobby stance lifts it");
}

// Round 54's trace of the figure (world units above the model's origin): the
// head joint and the head's top (its highest vertex), every frame unless
// noted.
// Guilmon's jump in the lobby (J4, frames 612..680: the ears flap up to
// 12.6, 2.0 over the bars of a steady tag).
constexpr float kGuilmonJumpJoint[] = {6.0f, 5.9f, 5.9f, 5.9f, 5.9f, 5.8f, 5.8f, 5.8f, 5.8f, 5.8f, 6.0f, 6.3f, 6.5f, 6.8f, 7.1f, 7.3f, 7.6f, 7.9f,
                                       7.9f, 7.9f, 7.9f, 7.9f, 7.9f, 7.9f, 7.9f, 7.9f, 7.9f, 7.9f, 7.9f, 7.9f, 7.9f, 7.9f, 7.9f, 7.9f, 7.9f, 7.8f,
                                       7.8f, 7.8f, 7.8f, 7.8f, 7.7f, 7.7f, 7.8f, 7.8f, 7.8f, 7.8f, 7.8f, 7.8f, 7.8f, 7.7f, 7.2f, 6.7f, 6.1f, 5.6f,
                                       5.1f, 4.6f, 4.1f, 4.4f, 4.6f, 4.9f, 5.1f, 5.3f, 5.5f, 5.7f, 5.8f, 5.8f, 5.8f, 5.8f, 5.8f};
constexpr float kGuilmonJumpTop[] = {9.8f,  9.8f,  9.8f,  9.7f,  9.7f,  9.7f,  9.6f,  9.6f,  9.5f,  9.5f,  9.5f,  9.7f,  9.9f,  10.1f,
                                     10.2f, 10.3f, 10.4f, 10.5f, 10.6f, 10.7f, 10.8f, 10.9f, 10.9f, 10.8f, 10.8f, 10.7f, 10.7f, 10.6f,
                                     10.6f, 10.8f, 11.0f, 11.2f, 11.4f, 11.8f, 12.1f, 12.4f, 12.6f, 12.5f, 12.4f, 12.2f, 12.1f, 12.1f,
                                     12.2f, 12.3f, 12.3f, 12.4f, 12.5f, 12.5f, 12.5f, 12.3f, 11.8f, 11.2f, 10.4f, 9.8f,  9.3f,  8.8f,
                                     8.2f,  8.5f,  8.8f,  9.0f,  9.2f,  9.4f,  9.5f,  9.6f,  9.6f,  9.6f,  9.5f,  9.5f,  9.4f};
// Agumon's run in dng101b1 (h1, every second frame 600..760; a short stop
// near the end): each stride bounces the head 3.6 units.
constexpr float kAgumonRunJoint[] = {5.9f, 6.1f, 6.4f, 6.1f, 5.3f, 4.6f, 4.6f, 5.3f, 6.3f, 7.3f, 7.9f, 7.9f, 7.3f, 6.3f, 5.3f, 4.6f, 4.7f,
                                     5.4f, 6.5f, 7.4f, 7.9f, 8.0f, 7.6f, 6.7f, 5.6f, 4.8f, 4.4f, 4.9f, 5.8f, 6.9f, 7.7f, 8.0f, 7.7f, 6.8f,
                                     5.8f, 4.8f, 4.5f, 4.9f, 5.9f, 7.0f, 7.8f, 8.0f, 7.8f, 7.1f, 6.1f, 5.2f, 4.6f, 4.7f, 5.4f, 6.4f, 7.3f,
                                     7.9f, 7.9f, 7.2f, 6.3f, 5.3f, 4.6f, 4.7f, 5.5f, 6.5f, 7.5f, 7.7f, 7.3f, 6.6f, 6.0f, 5.9f, 5.8f, 5.8f,
                                     5.7f, 5.7f, 5.6f, 5.9f, 6.2f, 6.0f, 5.3f, 4.6f, 4.6f, 5.3f, 6.3f, 7.3f, 7.9f};
constexpr float kAgumonRunTop[] = {8.2f, 8.5f,  8.8f,  8.5f, 7.7f, 6.9f, 6.9f, 7.6f,  8.7f,  9.6f,  10.2f, 10.2f, 9.6f, 8.6f, 7.6f, 6.9f, 7.0f,
                                   7.7f, 8.8f,  9.7f,  10.2f, 10.3f, 9.9f, 9.0f, 8.0f,  7.1f,  6.7f,  7.2f, 8.1f, 9.2f, 10.0f, 10.3f, 10.0f, 9.1f,
                                   8.1f, 7.1f,  6.7f,  7.2f, 8.2f, 9.3f, 10.1f, 10.3f, 10.1f, 9.4f,  8.5f,  7.5f, 6.9f, 6.9f, 7.7f, 8.7f, 9.6f,
                                   10.2f, 10.2f, 9.5f, 8.6f, 7.6f, 6.9f, 7.0f, 7.8f,  8.8f,  9.8f,  10.0f, 9.6f, 8.9f, 8.4f, 8.2f, 8.1f, 8.1f,
                                   8.0f, 8.0f,  7.9f,  8.2f, 8.6f, 8.4f, 7.6f, 6.9f,  6.9f,  7.6f,  8.7f,  9.6f, 10.2f};
// Agumon's charged attack in dng101b1 (F4, frames 955..1000): the leap
// carries the head 8.3 over the bars of a steady tag.
constexpr float kAgumonLeapJoint[] = {5.1f, 5.0f,  4.9f,  4.9f,  4.8f, 4.8f, 4.8f,  6.9f,  8.5f, 8.6f, 9.9f, 11.5f, 13.6f, 15.1f, 15.3f, 14.3f,
                                      12.5f, 10.7f, 9.9f, 9.6f, 10.3f, 10.4f, 9.8f, 7.8f, 4.8f, 4.6f, 4.5f, 4.6f,  4.6f,  4.6f,  4.6f,  4.9f,
                                      4.8f, 4.6f,  4.4f,  4.3f,  4.2f, 4.1f, 4.1f,  4.3f,  4.6f, 4.9f, 5.1f, 5.3f,  5.6f,  5.7f};
constexpr float kAgumonLeapTop[] = {7.3f,  7.2f,  7.2f,  7.1f, 7.0f, 7.0f, 7.0f, 9.2f, 10.5f, 10.0f, 11.1f, 13.9f, 16.4f, 17.4f, 17.6f, 16.6f,
                                    14.4f, 12.0f, 10.8f, 11.3f, 12.9f, 13.3f, 12.0f, 10.1f, 6.9f, 6.7f, 6.5f, 6.7f, 6.7f, 6.7f, 6.7f, 7.0f,
                                    6.9f,  6.8f,  6.6f,  6.5f, 6.5f, 6.4f, 6.3f, 6.6f, 6.9f, 7.1f, 7.3f, 7.6f, 7.8f, 8.0f};

// The tag's bars (above the origin) along a trace, `steps` simulation steps
// per sample; `worst` the most the head's top reached over them. `late`: the
// tag reads the pose a sample late (as a capture does, the pose traversed
// for the last picture).
std::vector<float> follow_trace(int species, const float* joint, const float* top, std::size_t count, int steps, float& worst,
                                bool late = false) {
    std::vector<float> bars;
    std::optional<HeadFollow> follow;
    worst = -100.0f;
    for (std::size_t i = 0; i < count; ++i) {
        follow = advance_head_follow(follow, Vec3f{}, form_head_rise(species, joint[late && i > 0 ? i - 1 : i]), steps);
        bars.push_back(form_head(species)->height + 1.0f + follow->lift);
        worst = std::max(worst, top[i] - bars.back());
    }
    return bars;
}

// The head's rise: up at once, held, eased back down; the run steady.
void rising_heads() {
    float worst = 0;
    static_assert(std::size(kGuilmonJumpJoint) == std::size(kGuilmonJumpTop) && std::size(kAgumonRunJoint) == std::size(kAgumonRunTop) &&
                  std::size(kAgumonLeapJoint) == std::size(kAgumonLeapTop));
    // A steady tag (round 54) had the jump's ears 2.0 over the bars, the
    // leap's head 8.3, the run's 1.0.
    const float steady_guilmon = form_head(2)->height + 1.0f, steady_agumon = form_head(0)->height + 1.0f;
    check(*std::max_element(std::begin(kGuilmonJumpTop), std::end(kGuilmonJumpTop)) - steady_guilmon > 1.9f &&
              *std::max_element(std::begin(kAgumonLeapTop), std::end(kAgumonLeapTop)) - steady_agumon > 8.0f &&
              *std::max_element(std::begin(kAgumonRunTop), std::end(kAgumonRunTop)) - steady_agumon > 0.9f,
          "a steady tag: the head through the bars");
    auto bars = follow_trace(2, kGuilmonJumpJoint, kGuilmonJumpTop, std::size(kGuilmonJumpJoint), 1, worst);
    check(worst <= 0.15f, "Guilmon's jump: the ears at most graze the bars, " + std::to_string(worst));
    check(near(bars.front(), steady_guilmon) && *std::max_element(bars.begin(), bars.end()) > steady_guilmon + 1.8f, "the jump lifts the tag");
    bars = follow_trace(0, kAgumonLeapJoint, kAgumonLeapTop, std::size(kAgumonLeapJoint), 1, worst);
    check(worst <= 0.0f, "Agumon's leap: the head below the bars, " + std::to_string(worst));
    // The pose a step late: the leap's fast rise is led (without the lead
    // the head would be 1.6 over the bars).
    follow_trace(0, kAgumonLeapJoint, kAgumonLeapTop, std::size(kAgumonLeapJoint), 1, worst, true);
    check(worst <= 0.5f, "Agumon's leap a step late: at most grazing, " + std::to_string(worst));
    follow_trace(2, kGuilmonJumpJoint, kGuilmonJumpTop, std::size(kGuilmonJumpJoint), 1, worst, true);
    check(worst <= 0.25f, "Guilmon's jump a step late, " + std::to_string(worst));
    bars = follow_trace(0, kAgumonRunJoint, kAgumonRunTop, std::size(kAgumonRunJoint), 2, worst);
    check(worst <= 0.0f, "Agumon's run: the head below the bars, " + std::to_string(worst));
    // From the first stride's top to the stop the tag keeps still.
    const auto [low, high] = std::minmax_element(bars.begin() + 10, bars.begin() + 63);
    check(*high - *low <= 0.11f, "the run's tag steady, " + std::to_string(*high - *low));
    // Held, then eased back down: half a second after a landing.
    HeadFollow follow = advance_head_follow(std::nullopt, Vec3f{}, 2.0f);
    for (int i = 0; i < 30; ++i) follow = advance_head_follow(follow, Vec3f{}, 0.0f);
    check(near(follow.lift, 2.0f, 0.001f), "held for 30 steps");
    follow = advance_head_follow(follow, Vec3f{}, 0.0f);
    check(near(follow.lift, 1.8f, 0.001f), "then a tenth of the way down per step");
    for (int i = 0; i < 30; ++i) follow = advance_head_follow(follow, Vec3f{}, 0.0f);
    check(follow.lift < 0.1f, "down after another half second");
    // A rise back to three quarters of the held one renews the hold (a
    // stride's slightly lower top), a smaller one does not.
    follow = advance_head_follow(std::nullopt, Vec3f{}, 2.0f);
    for (int i = 0; i < 25; ++i) follow = advance_head_follow(follow, Vec3f{}, 1.4f);
    check(follow.hold == 5 && near(follow.lift, 2.0f, 0.001f), "a smaller rise lets the hold run down");
    follow = advance_head_follow(follow, Vec3f{}, 1.6f);
    check(follow.hold == 30 && near(follow.lift, 2.0f, 0.001f), "a stride's lower top renews the hold, the lift kept");
    // A head that rose faster than half a unit in a step is led by the
    // excess, a slower one is not.
    HeadFollow lead = advance_head_follow(advance_head_follow(std::nullopt, Vec3f{}, 0.0f), Vec3f{}, 2.0f);
    check(near(lead.lift, 3.5f, 0.001f) && near(lead.rise, 2.0f), "a fast rise led by its excess");
    lead = advance_head_follow(lead, Vec3f{}, 2.3f);
    check(near(lead.lift, 3.5f, 0.001f) && lead.hold == 29, "then held (the slower rise below three quarters)");
    const auto slow = advance_head_follow(advance_head_follow(std::nullopt, Vec3f{}, 0.0f), Vec3f{}, 0.4f);
    check(near(slow.lift, 0.4f, 0.001f), "a jump's slow rise is not led");
    check(near(advance_head_follow(advance_head_follow(std::nullopt, Vec3f{}, 0.0f), Vec3f{}, 2.0f, 4).lift, 2.0f, 0.001f),
          "over four steps 2.0 is a slow rise");
    // The horizontal follow: cut to 3.5 units, a twentieth of the way per
    // step, the height never followed.
    const auto start = advance_head_follow(std::nullopt, Vec3f{6.0f, 9.0f, 8.0f}, 0.0f);
    check(near(start.offset.x, 2.1f, 0.001f) && near(start.offset.z, 2.8f, 0.001f) && start.offset.y == 0.0f && start.lift == 0.0f,
          "a new label: the joint's offset, at most 3.5 long");
    const auto step = advance_head_follow(HeadFollow{Vec3f{0.0f, 3.0f, 0.0f}}, Vec3f{1.0f, 0.0f, 0.0f}, 0.0f);
    check(near(step.offset.x, 0.05f, 0.001f) && step.offset.y == 0.0f && near(step.offset.z, 0.0f), "a twentieth of the way");
    HeadFollow side{};
    for (int i = 0; i < 20; ++i) side = advance_head_follow(side, Vec3f{5.0f, 0.0f, 0.0f}, 0.0f);
    check(side.offset.x > 2.1f && side.offset.x < 2.4f, "some 20 steps for most of the way");
    for (int i = 0; i < 200; ++i) side = advance_head_follow(side, Vec3f{5.0f, 0.0f, 0.0f}, 0.0f);
    check(near(side.offset.x, 3.5f, 0.01f), "never past 3.5 units");
    // A catch-up update of several steps moves as far as single steps.
    HeadFollow one = advance_head_follow(std::nullopt, Vec3f{1.0f, 0.0f, 0.0f}, 2.0f), four = one;
    for (int round = 0; round < 12; ++round) {
        for (int i = 0; i < 4; ++i) one = advance_head_follow(one, Vec3f{-2.0f, 0.0f, 1.0f}, 0.2f);
        four = advance_head_follow(four, Vec3f{-2.0f, 0.0f, 1.0f}, 0.2f, 4);
        check(near(one.offset.x, four.offset.x, 1e-4f) && near(one.offset.z, four.offset.z, 1e-4f) && near(one.lift, four.lift, 1e-4f) &&
                  one.hold == four.hold,
              "four steps at once as four single steps");
    }
    check(four.lift < 1.0f, "and the lift eased in them");
}

// OverheadLabels::follow_head: per label key, forgotten without a joint.
void label_follow() {
    OverheadLabels labels;
    dw4::engine::Node node;
    node.matrix = dw4::engine::translation(10, 5, -3);
    const auto first = labels.follow_head(1, node, 0, Vec3f{12.0f, 5.0f + 6.0f, -3.0f});
    check(first && near(first->x, 2.0f) && near(first->y, 0.0f) && near(first->z, 0.0f), "a new label: the joint's offset, standing");
    const auto rising = labels.follow_head(1, node, 0, Vec3f{13.0f, 5.0f + 6.4f, -3.0f});
    check(rising && near(rising->x, 2.05f, 0.001f) && near(rising->y, 0.4f, 0.001f), "the head's rise at once, the offset smoothly");
    check(near(head_point(node, 0, std::nullopt, rising).y, 5 + form_head(0)->height + 1 + 0.4f), "the head point lifted");
    const auto other = labels.follow_head(2, node, 0, Vec3f{10.0f, 5.0f + 6.0f, -1.0f});
    check(other && near(other->z, 2.0f) && near(other->y, 0.0f), "another key follows on its own");
    check(!labels.follow_head(1, node, 0, std::nullopt), "no joint: none");
    check(near(head_point(node, 0, std::nullopt, std::nullopt).y, 5 + form_label_height(0) + 1), "and the tag at the form's height");
    const auto again = labels.follow_head(1, node, 0, Vec3f{7.0f, 5.0f + 6.0f, -3.0f});
    check(again && near(again->x, -3.0f) && near(again->y, 0.0f), "the joint back: started afresh, not eased from before");
    const auto kept = labels.follow_head(2, node, 0, Vec3f{10.0f, 5.0f + 6.0f, -1.0f}, 3);
    check(kept && near(kept->z, 2.0f), "the other key kept");
    labels.reset();
    const auto reset = labels.follow_head(1, node, 0, Vec3f{12.0f, 5.0f + 6.0f, -3.0f});
    check(reset && near(reset->x, 2.0f), "reset forgets the follows");
    // The form a tag measures: the drawn model first (a Digi-Lab
    // digivolution changes the player's form at once, the model only with
    // the next stage load), the stats' species, the player's model name.
    check(label_species("p_agumon", "p_wargrey", 6) == 0, "the drawn model's form first");
    check(label_species("p_agumon", "p_agumon", 16) == 16, "private form uses its own height");
    check(label_species("P_WEREGARU", "", -1) == 4, "model names fold case");
    check(label_species("e_unknown", "p_wargrey", 3) == 3 && label_species("e_unknown", "p_wargrey", -1) == 6, "then the stats, then the name");
    check(label_species("e_unknown", "", -1) == -1, "none");
}

OverheadLabel label(std::uint64_t key, Vec3f head) {
    OverheadLabel l;
    l.key = key;
    l.head = head;
    l.hp = l.max_hp = 100;
    return l;
}

void blending() {
    OverheadLabels labels;
    labels.capture({label(0, {0, 30, 0}), label(1, {100, 30, 0})}, 2, "stag0101");
    labels.capture({label(0, {10, 30, 0}), label(1, {200, 30, 0}), label(2, {0, 0, 0})}, 3, "stag0101");
    const auto half = labels.blended(0.5f);
    check(half.size() == 3 && labels.players() == 3, "three labels");
    check(near(half[0].head.x, 5), "blended halfway");
    check(near(half[1].head.x, 200), "a jump is drawn where it is now");
    check(near(half[2].head.x, 0), "a new label is drawn where it is");
    check(near(labels.blended(0.0f)[0].head.x, 0) && near(labels.blended(1.0f)[0].head.x, 10), "alpha 0 previous, 1 current");
    check(near(labels.blended(-3.0f)[0].head.x, 0) && near(labels.blended(7.0f)[0].head.x, 10), "alpha clamped");
    auto replacement = label(0, {8, 30, 0});
    replacement.feet = {8, 0, 0};
    labels.capture({replacement}, 1, "stag0101", true);
    const auto corrected = labels.blended(.5f);
    check(near(corrected[0].head.x, 4) && near(corrected[0].feet.x, 4), "a corrected tick blends from the previous step");
    // Remote players: only those in this stage, keyed apart from the slots.
    OverheadLabels::RemotePlayer here{7, "Taiki", "STAG0101", {50, 0, 50}, 0, 12, 80, 100, 10, 20};
    OverheadLabels::RemotePlayer away{8, "Kira", "dng101b1", {0, 0, 0}, 0, 30, 1, 1, 1, 1};
    labels.set_remote_players({here, away});
    labels.capture({label(0, {10, 30, 0})}, 1, "stag0101");
    const auto& now = labels.current();
    check(now.size() == 2 && labels.players() == 2, "one remote player in this stage");
    check(now[1].key == 0x100 + 7 && now[1].slot == -1 && now[1].name == "Taiki" && now[1].level == 12, "the remote label");
    check(level_label(12, 0) == "Lv 12" && level_label(33, 300) == "Lv 33 (300)", "a tag's level, a lowered player's own behind it (the level sync)");
    check(near(now[1].head.y, form_label_height(0) + 1), "a remote head from the form table");
    labels.reset();
    check(labels.current().empty() && labels.players() == 0, "reset");
}

void engine_capture() {
    // An engine without game data: the joined player has no model yet, so
    // no label, but it counts as a player.
    dw4::engine::Engine engine{dw4::MountedResources{}};
    OverheadLabels labels;
    labels.capture(engine, 0);
    check(labels.current().empty() && labels.players() == 1, "player 1 joined, no model");
    check(OverheadLabels::hidden(engine), "no stage: hidden");
    check(enemy_labels(engine, {}).empty(), "no names or health bars without game data");
    auto enemy = label(1ULL << 63, {0, 20, 0});
    enemy.enemy = true;
    enemy.hp = 35401;
    enemy.max_hp = 53240;
    LabelRule quiet{LabelMode::off};
    check(tag_shown(quiet, enemy, 1) && !tag_shown(quiet, label(0, {}), 1), "health is independent of player names");
    quiet.window = true;
    check(!tag_shown(quiet, enemy, 4), "no health in menus");
    quiet.window = false;
    enemy.occlusion = 1.0f;
    check(!tag_shown(quiet, enemy, 4), "no health behind a wall");
    enemy.occlusion = 0.0f;
    enemy.hp = 0;
    check(!tag_shown(quiet, enemy, 1), "no health after defeat");
}

// Release 0.2.6 (owner decision 19.12): online every other member's tag
// names the account and carries its relation colour, in the own instance too;
// offline couch co-op and LAN keep the saves' names.
void slot_names() {
    std::array<SlotMember, 4> members;
    members[0] = {"Kim", 0};
    members[1] = {"Robin", 2 | 8}; // party, own instance
    members[2] = {"GM_Sora", 4 | 8}; // staff tag
    members[3] = {"", 1};           // not heard yet
    std::vector<OverheadLabel> tags;
    for (int slot = 0; slot < 4; ++slot) {
        auto tag = label(std::uint64_t(slot), {float(slot) * 10.0f - 15.0f, 0, 0});
        tag.slot = slot;
        tag.own = slot == 0;
        name_slot_label(tag, slot, "aaaaaaaa", &members);
        tags.push_back(tag);
    }
    check(tags[1].name == "Robin" && (tags[1].relation & 2), "online: a party member's tag names the account, green");
    check(tags[2].name == "GM_Sora" && (tags[2].relation & 4) && !(tags[2].relation & 3), "online: staff by its account name, gold");
    check(tags[3].name == "aaaaaaaa" && tags[3].relation == 0, "an account name not known yet: the save's name, white");
    // Online the own tag shows with the others', or never with its switch off.
    for (const bool own : {true, false}) {
        const auto boxes = layout_overhead_labels(tags, view_4x3(), {LabelMode::automatic, own, true}, 4,
                                                  [](const OverheadLabel&) { return std::make_pair(80.0f, 30.0f); });
        check(boxes[0].shown == own && boxes[1].shown && boxes[2].shown && boxes[3].shown, "online: the others' tags, the own one by its switch");
    }
    // Offline couch co-op and LAN hand in no members: the saves' names.
    for (int slot = 0; slot < 4; ++slot) {
        auto tag = label(std::uint64_t(slot), {});
        tag.relation = 2;
        name_slot_label(tag, slot, slot == 2 ? "" : "Taiki", nullptr);
        check(tag.name == (slot == 2 ? "Player 3" : "Taiki") && tag.relation == 0, "offline and LAN: the save's name, no relation");
    }
    // The own tag's name: online the own account's, never the save's nor what
    // a slot's member says; offline couch co-op and LAN the save's.
    for (int slot = 0; slot < 4; ++slot) {
        auto tag = label(std::uint64_t(slot), {});
        tag.own = true;
        tag.relation = 2;
        name_own_label(tag, slot, "aaaaaaaa", "Taiki_01");
        check(tag.name == "Taiki_01" && tag.relation == 0, "online: the own tag names the own account");
        name_own_label(tag, slot, "", "Taiki_01");
        check(tag.name == "Taiki_01", "online: also with a save without a name");
        name_own_label(tag, slot, "Taiki", "");
        check(tag.name == "Taiki", "offline and LAN: the own tag names the save's player");
        name_own_label(tag, slot, "", "");
        check(tag.name == "Player " + std::to_string(slot + 1), "a save without a name: the player's number");
    }
    // The online notices ("Watching Robin", "Waiting for Robin", "Robin stays here unless asked along", "Robin is leaving
    // this area - come along?") and the second screen's party panel name a member as its tag does (online_member_name):
    // online the account name once heard, else the save's name; offline couch co-op and LAN the save's.
    check(online_member_name(1, "aaaaaaaa", &members) == "Robin" && online_member_name(2, "Taiki", &members) == "GM_Sora",
          "online notices: the account name");
    check(online_member_name(3, "aaaaaaaa", &members) == "aaaaaaaa" && online_member_name(3, "", &members) == "Player 4",
          "online notices: an account name not heard yet: the save's name");
    check(online_member_name(1, "Taiki", nullptr) == "Taiki" && online_member_name(2, "", nullptr) == "Player 3",
          "offline and LAN notices: the save's name");
    check(online_member_name(-1, "Taiki", &members) == "Taiki", "a slot outside 0-3: the save's name");
    // The labels keep the members the netcode handed in until it takes them back.
    OverheadLabels labels;
    check(!labels.slot_members(), "none by default (offline)");
    labels.set_slot_members(members);
    labels.reset();
    check(labels.slot_members() && (*labels.slot_members())[1].name == "Robin", "a stage load keeps them");
    labels.set_slot_members(std::nullopt);
    check(!labels.slot_members(), "gone with the session");
    check(labels.own_name().empty(), "no own account name by default (offline)");
    labels.set_own_name("Taiki_01");
    labels.reset();
    check(labels.own_name() == "Taiki_01", "a stage load keeps the own account name");
    labels.set_own_name({});
    check(labels.own_name().empty(), "gone with the session");
}

void vr_badges() {
    std::array<SlotMember, 4> members{};
    members[1].vr = true;
    auto peer = label(1, {});
    name_slot_label(peer, 1, "Taiki", &members);
    check(peer.vr && peer.name == "Taiki" && !peer.relation && !peer.style, "LAN headset keeps the save's name");
    check(near(label_badge_width(peer, 20), 27), "one headset cell");
    members[1] = {"Robin", 2, false, 0x53, true};
    name_slot_label(peer, 1, "Taiki", &members);
    check(peer.vr && peer.name == "Robin" && peer.relation == 2, "the headset leaves account and relation intact");
    check(near(label_badge_width(peer, 10), 33.5f), "headset, booster and randomizer share the scaled row");
    name_slot_label(peer, 1, "Taiki", nullptr);
    check(!peer.vr && label_badge_width(peer, 17) == 0, "offline reuse clears the headset");

    OverheadLabels labels;
    auto own = label(0, {});
    own.own = true;
    OverheadLabels::RemotePlayer remote{7, "Kira", "stagml11", {}, 0, 12, 80, 100, 10, 20};
    remote.vr = true;
    labels.set_remote_players({remote});
    labels.capture({own, peer}, 2, "stagml11");
    check(labels.current().size() == 3 && !labels.current()[0].vr && labels.current()[2].vr, "remote VR only");
    labels.set_own_vr(true);
    labels.reset();
    remote.vr = false;
    labels.set_remote_players({remote});
    labels.capture({own, peer}, 2, "stagml11");
    check(labels.current()[0].vr && !labels.current()[2].vr, "stage change keeps local VR, remote switched to monitor");
    labels.set_own_vr(false);
    labels.capture({own, peer}, 2, "stagml11");
    check(!labels.blended(.5f)[0].vr, "headset status follows the latest sample");
}

// The one place a name's colour comes from.
void name_colours() {
    const auto colour_of = [](bool own, int relation) {
        OverheadLabel tag;
        tag.own = own;
        tag.relation = std::uint8_t(relation);
        return label_name_colour(tag);
    };
    const std::array<float, 3> own{1.0f, 0.92f, 0.55f}, party{0.45f, 0.95f, 0.45f}, friends{0.55f, 0.78f, 1.0f}, staff{1.0f, 0.80f, 0.20f},
        white{1.0f, 1.0f, 1.0f};
    OverheadLabel decorated;
    decorated.style = 0x53;
    check(label_name_colour(decorated) == std::array<float, 3>{96 / 255.0f, 192 / 255.0f, 168 / 255.0f}, "Jade with both marks");
    decorated.style = 0x7C01u;
    check(label_name_colour(decorated) == std::array<float, 3>{166 / 255.0f, 112 / 255.0f, 1.0f}, "Arc with Wings and R");
    for (int flag : {1, 2, 4, 7}) {
        decorated.relation = std::uint8_t(flag);
        check(label_name_colour(decorated) == colour_of(false, flag), "known relations keep their colours");
    }
    decorated.own = true;
    check(label_name_colour(decorated) == own, "own tag stays yellow");
    check(colour_of(true, 0) == own && colour_of(true, 7) == own, "the own name: pale yellow");
    check(colour_of(false, 2) == party && colour_of(false, 7 | 8) == party, "a party member's: green first");
    check(colour_of(false, 1) == friends && colour_of(false, 5) == friends, "a friend's: blue");
    check(colour_of(false, 4) == staff && colour_of(false, 0) == white && colour_of(false, 8) == white, "staff's: gold; else white");
}

} // namespace

// The occlusion from the picture's depth buffer: the probes above the head
// point, the projection's depth turned back into a distance, the verdict.
void occlusion() {
    const auto view = view_4x3();
    const Vec3f head{0, 0, 0};
    const auto probes = occlusion_probes(head, view);
    check(probes.size() == 3, "three probes");
    check(probes[0].y < 360 && probes[0].y > 340 && near(probes[0].x, 640, 0.5f), "the centre probe stands just above the head point");
    check(near(probes[1].x, 640 - 720 * 0.012f, 0.5f) && near(probes[2].x, 640 + 720 * 0.012f, 0.5f) && probes[1].y == probes[0].y,
          "the side probes beside it");
    check(near(probes[0].depth, 100, 0.01f), "a probe's depth is its distance along the view axis");
    // The depth the projection writes for a point at distance d, read back.
    const auto& projection = view.camera.projection;
    auto window_depth = [&](float distance) {
        const float z = -distance; // eye space
        const float clip_z = z * projection(2, 2) + projection(3, 2), clip_w = z * projection(2, 3) + projection(3, 3);
        return (clip_z / clip_w) * 0.5f + 0.5f;
    };
    for (const float d : {2.0f, 50.0f, 100.0f, 1000.0f})
        check(view_distance(window_depth(d), projection) && near(*view_distance(window_depth(d), projection), d, d * 0.002f),
              "a window depth reads back as its distance, " + std::to_string(d));
    check(!view_distance(1.0f, projection), "the cleared far plane is no distance");
    dw4::engine::Mat4 ortho; // w = 1 everywhere
    check(!view_distance(0.5f, ortho), "an orthographic projection gives none");
    auto wall_at = [&](float distance) { return [=](float, float) -> std::optional<float> { return window_depth(distance); }; };
    check(occluded_in_picture(probes, wall_at(50), projection), "a wall halfway to the camera hides the player");
    check(!occluded_in_picture(probes, wall_at(99), projection), "within the margin: the player's own surroundings");
    check(!occluded_in_picture(probes, wall_at(300), projection), "the scene behind the player");
    check(!occluded_in_picture(probes, [](float, float) -> std::optional<float> { return 1.0f; }, projection), "nothing drawn");
    check(!occluded_in_picture(probes, [](float, float) -> std::optional<float> { return std::nullopt; }, projection), "no depth to read");
    check(!occluded_in_picture(probes, [&](float x, float) -> std::optional<float> { return window_depth(x > 645 ? 300 : 50); }, projection),
          "a probe beside a pillar sees the player");
    check(!occluded_in_picture({}, wall_at(50), projection), "no probes (behind the camera)");
    LabelView behind = view;
    behind.camera.view = dw4::engine::look_at({0, 0, -100}, {0, 0, -200}, {0, 1, 0});
    check(occlusion_probes(head, behind).empty(), "behind the camera: no probes");
    // Eased over eight presented frames, a new label at once.
    OverheadLabels labels;
    check(labels.ease_occlusion(1, true) == 1.0f && labels.ease_occlusion(2, false) == 0.0f, "a new label starts as it is");
    float value = 0;
    for (int i = 0; i < 4; ++i) value = labels.ease_occlusion(1, false);
    check(near(value, 0.5f, 0.001f), "half way back after four frames");
    for (int i = 0; i < 8; ++i) value = labels.ease_occlusion(1, false);
    check(value == 0.0f, "seen again after eight");
    // A hide counts only after kHideAfterFrames frames in a row: the review's
    // 1-3 frame hides (the player's own weapon, damage numbers, effects) and
    // even 8-frame ones leave the tag as it is; real cover then eases in.
    for (int i = 0; i < 3; ++i) value = labels.ease_occlusion(2, true);
    check(value == 0.0f, "a 3 frame hide does not dim the tag");
    value = labels.ease_occlusion(2, false);
    for (int i = 0; i < OverheadLabels::kHideAfterFrames - 1; ++i) value = labels.ease_occlusion(2, true);
    check(value == 0.0f, "nor one a frame short of the limit");
    value = labels.ease_occlusion(2, false);
    check(value == 0.0f, "seen again: counting starts over");
    for (int i = 0; i < OverheadLabels::kHideAfterFrames; ++i) value = labels.ease_occlusion(2, true);
    check(near(value, 0.125f, 0.001f), "a lasting hide starts to ease in");
    value = labels.ease_occlusion(2, true);
    check(near(value, 0.25f, 0.001f), "hiding eases in too");
    for (int i = 0; i < 20; ++i) value = labels.ease_occlusion(2, true);
    check(value == 1.0f, "fully hidden behind lasting cover");
    value = labels.ease_occlusion(2, false);
    check(near(value, 0.875f, 0.001f), "seen again: eases out at once");
    labels.reset();
    check(labels.ease_occlusion(2, false) == 0.0f, "reset forgets the eased values");
}

// The layout: of two level heads' tags the nearer keeps its place, the other stacks above,
// a hidden player's tag is faint, no HP or the mode hides it.
void layout() {
    const auto view = view_4x3();
    auto size = [](const OverheadLabel&) { return std::make_pair(80.0f, 30.0f); };
    std::vector<OverheadLabel> tags = {label(0, {0, 0, 0}), label(1, {0, 0, -20}), label(2, {30, 0, 0})};
    tags[0].slot = 0;
    tags[1].slot = 1;
    tags[2].slot = 2;
    const LabelRule all{LabelMode::all};
    auto boxes = layout_overhead_labels(tags, view, all, 3, size);
    check(boxes[0].shown && near(boxes[0].x, 640 - 40) && near(boxes[0].y, 360 - 30), "the nearest tag right above its head point");
    check(boxes[1].shown && boxes[1].y + boxes[1].height + 2.0f <= boxes[0].y + 0.01f, "the one behind it moves up above it");
    check(near(boxes[1].anchor_x, 640) && boxes[1].anchor_y > boxes[1].y + boxes[1].height, "and keeps its head point (the line down)");
    check(boxes[2].shown && near(boxes[2].y, boxes[0].y, 0.5f), "a tag beside them stays where it is");
    tags[0].occlusion = 1.0f;
    tags[2].occlusion = 0.5f;
    boxes = layout_overhead_labels(tags, view, all, 3, size);
    check(near(boxes[0].alpha, 0.35f, 0.001f) && near(boxes[2].alpha, 1.0f - 0.65f * 0.5f, 0.001f) && near(boxes[1].alpha, 1.0f),
          "a hidden player's tag is faint, eased in between");
    tags[1].hp = 0;
    tags[2].own = true;
    boxes = layout_overhead_labels(tags, view, {LabelMode::automatic, false}, 3, size);
    check(boxes[0].shown && !boxes[1].shown && !boxes[2].shown, "no HP and the own tag with its switch off do not show");
    check(layout_overhead_labels(tags, view, all, 3, size)[2].shown, "the own tag with its switch on does");
    check(!layout_overhead_labels(tags, view, {LabelMode::off}, 3, size)[0].shown, "off shows none");
    tags[2].hp = 0;
    check(!layout_overhead_labels(tags, view, {LabelMode::all, true, true}, 3, size)[2].shown, "the defeated own player shows none");

    // A lower enemy would usually keep its position and push the player up.
    // The two centred boxes are clear, but the player's numbers reach into
    // the enemy's slot on the right.
    tags = {label(17, {10, -1, 0}), label(0, {})};
    tags[0].enemy = true;
    auto digits = [](const OverheadLabel&) { return std::make_pair(110.0f, 7.0f); };
    LabelStacking previous;
    previous.order = {17, 0};
    const auto plain = layout_overhead_labels(tags, view, all, 1, size);
    boxes = layout_overhead_labels(tags, view, all, 1, size, {}, &previous, digits);
    check(plain[0].x > plain[1].x + plain[1].width && near(plain[0].y + plain[0].height, plain[0].anchor_y),
          "the enemy would fit beside bars without numbers");
    check(boxes[0].shown && boxes[0].y + boxes[0].height < boxes[1].y && near(boxes[1].x, plain[1].x) &&
          near(boxes[1].y, plain[1].y) && near(boxes[1].width, plain[1].width),
          "enemy clears the number column without shifting or widening the player");
    for (int i = 1; i < 17; ++i) {
        tags.push_back(label(i, {0, -0.5f, 0}));
        tags.back().enemy = true;
    }
    boxes = layout_overhead_labels(tags, view, all, 1, size, {}, &previous, digits);
    check(boxes[1].shown && near(boxes[1].y, plain[1].y) && previous.order.front() == 0,
          "a crowd never pushes a player or their name above the screen");
    for (const auto& box : boxes) check(!box.shown || box.y >= 0.0f, "no clipped enemy numbers at the top");
}

// Another player at the own Digimon, seen by a camera that looks down as the
// game's does: the lower head's tag keeps its place, the other's moves up, no
// further than it must, and two that stand about level do not keep changing
// places (LabelStacking) while the figures sway.
void stacking() {
    auto view = view_4x3();
    view.camera.view = dw4::engine::look_at({0, 120, 160}, {0, 0, 0}, {0, 1, 0});
    constexpr float kWidth = 80.0f, kHeight = 33.0f, kGap = 2.0f, kHold = kStackHold * kHeight;
    auto size = [=](const OverheadLabel&) { return std::make_pair(kWidth, kHeight); };
    const LabelRule online{LabelMode::automatic, true, true};
    std::vector<OverheadLabel> tags = {label(0, {0, 0, 0}), label(1, {0, 0, -20})};
    tags[0].own = true;
    // How far the overlap pass moved a tag up.
    const auto lift = [](const LabelBox& box) { return box.anchor_y - (box.y + box.height); };
    const auto pixels = [&](const Vec3f& a, const Vec3f& b) { return std::abs(project_label(a, view)->y - project_label(b, view)->y); };
    check(pixels({0, 0, -20}, {}) > kHeight + kGap && pixels({0, 0, 20}, {}) > kHeight + kGap, "the walk starts and ends clear of the own tag");

    // Walking past from behind and back: one change of places each way, by a
    // tag's height and the hold at most, and no other jump.
    LabelStacking memory;
    std::optional<std::array<float, 2>> last;
    int changes = 0;
    const auto step = [&](float z) {
        tags[1].head.z = z;
        const auto boxes = layout_overhead_labels(tags, view, online, 2, size, {}, &memory);
        check(boxes[0].shown && boxes[1].shown && std::abs(boxes[0].y - boxes[1].y) >= kHeight + kGap - 0.01f, "neither tag covers the other");
        const std::array<float, 2> now{lift(boxes[0]), lift(boxes[1])};
        const float most = kHeight + kGap + kHold + 1.0f;
        check(now[0] > -0.01f && now[1] > -0.01f && now[0] < most && now[1] < most, "no tag moves up further than it must");
        if (last && (std::abs(now[0] - (*last)[0]) > 1.0f || std::abs(now[1] - (*last)[1]) > 1.0f)) ++changes;
        last = now;
    };
    for (int i = -200; i <= 200; ++i) step(float(i) * 0.1f);
    check(changes == 1, "walking past: the tags change places once");
    for (int i = 200; i >= -200; --i) step(float(i) * 0.1f);
    check(changes == 2, "and once on the way back");

    // Wherever they stand, a sway of less than the hold moves the tags no
    // further than the heads: across the screen's height and sideways.
    const auto settled = [&](const Vec3f& at, const Vec3f& sway, float moved, const std::string& what) {
        LabelStacking kept;
        std::optional<std::array<float, 2>> before;
        for (int i = 0; i < 48; ++i) {
            tags[1].head = at + sway * std::sin(float(i) * 3.14159265f / 8.0f);
            const auto boxes = layout_overhead_labels(tags, view, online, 2, size, {}, &kept);
            const std::array<float, 2> now{lift(boxes[0]), lift(boxes[1])};
            if (i >= 16 && before) // (the first sway may settle the order)
                check(std::abs(now[0] - (*before)[0]) <= moved && std::abs(now[1] - (*before)[1]) <= moved, what);
            before = now;
        }
    };
    check(pixels({0, 0, 1.5f}, {0, 0, -1.5f}) < kHold, "(the sway is less than the hold)");
    for (float z = -20.0f; z <= 20.0f; z += 0.25f) settled({0, 0, z}, {0, 0, 1.5f}, 4.0f, "a sway to and fro: no tag jumps");
    for (float x = -25.0f; x <= 25.0f; x += 0.25f)
        for (const float z : {-3.0f, 0.0f, 3.0f}) settled({x, 0, z}, {1.0f, 0, 0}, 0.5f, "a sway sideways: no tag jumps");

    // A taller form a little nearer: its head stands higher, so its tag moves.
    tags[1].head = {0, 8, 4};
    auto boxes = layout_overhead_labels(tags, view, online, 2, size);
    check(near(lift(boxes[0]), 0) && lift(boxes[1]) > 1.0f, "a taller neighbour's tag stacks on the own one");

    // A crowd behind the own Digimon stacks on its tag, which stays at its head.
    for (int i = 1; i < 8; ++i) {
        if (i > 1) tags.push_back(label(std::uint64_t(0x100 + i), {}));
        tags[std::size_t(i)].head = {float(i % 3) - 1.0f, 0, -float(i)};
    }
    boxes = layout_overhead_labels(tags, view, online, 8, size);
    check(near(lift(boxes[0]), 0), "a crowd behind: the own tag stays at the own head");
    for (std::size_t a = 0; a < boxes.size(); ++a)
        for (std::size_t b = a + 1; b < boxes.size(); ++b)
            check(std::abs(boxes[a].y - boxes[b].y) >= kHeight + kGap - 0.01f, "and no two tags cover each other");

    // The pictures' memory: the keys as placed, forgotten with the stage.
    OverheadLabels labels;
    layout_overhead_labels(tags, view, online, 8, size, {}, &labels.stacking());
    check(labels.stacking().order.size() == 8 && labels.stacking().order.front() == 0 && !labels.stacking().pairs.empty(), "what was placed is kept");
    labels.reset();
    check(labels.stacking().order.empty() && labels.stacking().pairs.empty(), "a stage load forgets it");
}

// The AFK mark's rule against the tag's, for every mode, own tag switch, this
// machine's window, player and state: online only, the player away and alive;
// off with the name tags, not with the own tag's switch; an open window here
// hides every tag and the others' marks, not the own one.
void away_rule() {
    for (const auto mode : {LabelMode::automatic, LabelMode::all, LabelMode::off})
        for (const bool own_switch : {true, false})
            for (const bool online : {true, false})
                for (const bool window : {false, true})
                    for (const bool own : {true, false})
                        for (const bool away : {true, false}) {
                            const LabelRule rule{mode, own_switch, online, window};
                            auto tag = label(0, {});
                            tag.own = own;
                            tag.away = away;
                            const std::string at = std::string(label_mode_name(mode)) + (own_switch ? ", own on" : ", own off") +
                                                   (online ? ", online" : ", offline") + (window ? ", window" : "") + (own ? ", the own player" : ", another") +
                                                   (away ? ", away" : "");
                            check(mark_shown(rule, tag) == (online && mode != LabelMode::off && away && (own || !window)), at + ": the mark");
                            check(tag_shown(rule, tag, 2) == (!window && label_visible(rule, own, 2)), at + ": the tag, away or not");
                            // Defeated: neither; a capsule: its name, never the mark.
                            tag.hp = 0;
                            check(!mark_shown(rule, tag) && !tag_shown(rule, tag, 2), at + ", defeated: neither");
                            tag.capsule = true;
                            check(!mark_shown(rule, tag) && tag_shown(rule, tag, 2) == (!window && label_visible(rule, own, 2)), at + ", a capsule: its name alone");
                            // A label of the mark alone (busy): never a tag.
                            tag.capsule = false;
                            tag.hp = 1;
                            tag.mark_only = true;
                            check(!tag_shown(rule, tag, 2), at + ", mark only: no tag");
                            check(mark_shown(rule, tag) == (online && mode != LabelMode::off && away && (own || !window)), at + ", mark only: the mark");
                        }
    check(!parse_label_rule("all").window && !LabelRule{}.window, "no window unless somebody says so");
}

// Who carries the mark: the own player by set_own_away, a member of the own
// instance by its slot, a player of another instance by its presence.
void away_players() {
    std::array<SlotMember, 4> members;
    members[0] = {"Kim", 0, true};
    members[1] = {"Robin", 2 | 8, true};
    members[2] = {"", 0, true}; // its name not heard yet
    const auto named = [&](int slot, const std::array<SlotMember, 4>* from) {
        auto tag = label(std::uint64_t(slot), {});
        tag.away = true;
        name_slot_label(tag, slot, "aaaaaaaa", from);
        return tag;
    };
    check(named(1, &members).away && named(1, &members).name == "Robin", "a member that is away");
    check(named(2, &members).away && named(2, &members).name == "aaaaaaaa", "also before its name is known");
    check(!named(3, &members).away && !named(1, nullptr).away, "one that is not; nobody offline and on LAN");

    OverheadLabels labels;
    check(!labels.own_away(), "not away by default");
    auto own = label(0, {}), other = label(1, {});
    own.own = true;
    other.away = true;
    labels.capture({own, other}, 2, "stagml11");
    check(!labels.current()[0].away && labels.current()[1].away, "the own player not away, the other one is");
    labels.set_own_away(true);
    labels.reset();
    check(labels.own_away(), "a stage load keeps it");
    own.away = false; // (the slots' members know nothing of the own player)
    labels.capture({own, label(1, {})}, 2, "stagml11");
    check(labels.current()[0].away && !labels.current()[1].away, "the own player away, on the own label alone");
    labels.set_own_away(false);
    own.away = true;
    labels.capture({own}, 1, "stagml11");
    check(!labels.current()[0].away, "back: the relay's late word does not bring the own mark back");

    // Players of other instances: a window open (busy) hides the tag, and the
    // mark stays; busy alone has no label at all, but counts.
    using Remote = OverheadLabels::RemotePlayer;
    labels.set_remote_players({Remote{7, "Taiki", "stagml11", {}, 0, 12, 80, 100, 10, 20, false, 2, true}, Remote{8, "Kira", "stagml11", {}, 0, 12, 80, 100, 10, 20, true, 0, true},
                               Remote{9, "Lee", "stagml11", {}, 0, 12, 80, 100, 10, 20, true, 0, false}, Remote{10, "Max", "stagml11", {}, 0, 12, 80, 100, 10, 20},
                               Remote{11, "Kim", "dng101b1", {}, 0, 12, 80, 100, 10, 20, false, 0, true}});
    labels.capture({own}, 1, "STAGML11");
    const auto& now = labels.current();
    check(now.size() == 4 && labels.players() == 5, "four labels, five players in the stage");
    check(now[1].key == 0x100 + 7 && now[1].away && !now[1].mark_only, "away: the tag and the mark");
    check(now[2].key == 0x100 + 8 && now[2].away && now[2].mark_only, "away with a window open: the mark alone");
    check(now[3].key == 0x100 + 10 && !now[3].away && !now[3].mark_only, "neither");
    const LabelRule rule{LabelMode::automatic, true, true};
    check(tag_shown(rule, now[1], 5) && mark_shown(rule, now[1]) && !tag_shown(rule, now[2], 5) && mark_shown(rule, now[2]) && tag_shown(rule, now[3], 5) &&
              !mark_shown(rule, now[3]),
          "and what shows of them");
    // The mark goes with the player's presence.
    labels.set_remote_players({});
    labels.capture({own}, 1, "stagml11");
    check(labels.current().size() == 1, "gone with the player");
}

// The mark's place: on top of the tag, which stays where it was; alone in the
// tag's place; the other tags move up over it.
void away_layout() {
    const auto view = view_4x3();
    auto size = [](const OverheadLabel& l) {
        check(!l.mark_only, "a label of the mark alone is not asked for a tag's size");
        return std::make_pair(80.0f, 30.0f);
    };
    const std::pair<float, float> mark{kAwayMarkWidth, kAwayMarkHeight};
    const LabelRule online{LabelMode::automatic, true, true};
    std::vector<OverheadLabel> tags = {label(0, {0, 0, 0}), label(0x101, {40, 0, 0})};
    tags[0].own = true;
    const auto before = layout_overhead_labels(tags, view, online, 2, size, mark);
    check(before[0].tag && before[0].mark_height == 0.0f && before[1].mark_height == 0.0f && near(before[0].height, 30), "nobody away: no mark, no room for one");
    tags[0].away = tags[1].away = true;
    auto boxes = layout_overhead_labels(tags, view, online, 2, size, mark);
    for (std::size_t i = 0; i < 2; ++i) {
        check(boxes[i].shown && boxes[i].tag && boxes[i].mark_height == kAwayMarkHeight, "away: the tag and the mark");
        check(near(boxes[i].y + boxes[i].mark_height, before[i].y) && near(boxes[i].y + boxes[i].height, before[i].y + before[i].height) &&
                  near(boxes[i].x, before[i].x) && boxes[i].width == before[i].width && boxes[i].alpha == before[i].alpha,
              "the tag stands where it stands without the mark");
    }
    check(!layout_overhead_labels(tags, view, online, 2, size)[0].mark_height, "no size for the mark: none");
    // A tag narrower than the mark: the box takes the mark's width, centred.
    const auto narrow = layout_overhead_labels(tags, view, online, 2, [](const OverheadLabel&) { return std::make_pair(10.0f, 30.0f); }, mark);
    check(narrow[0].width == kAwayMarkWidth && near(narrow[0].x + narrow[0].width * 0.5f, narrow[0].anchor_x), "a narrow tag");
    // The mark alone, right above the head: the own tag's switch off, a player
    // with a window open; with a window open here the own one only.
    boxes = layout_overhead_labels(tags, view, {LabelMode::automatic, false, true}, 2, size, mark);
    check(boxes[0].shown && !boxes[0].tag && boxes[0].width == kAwayMarkWidth && boxes[0].height == kAwayMarkHeight &&
              near(boxes[0].y + boxes[0].height, boxes[0].anchor_y),
          "My own name tag off: the own mark alone, at the head");
    check(boxes[1].tag && boxes[1].mark_height > 0.0f, "the other's tag and mark");
    tags[1].mark_only = true;
    boxes = layout_overhead_labels(tags, view, online, 2, size, mark);
    check(boxes[0].tag && boxes[1].shown && !boxes[1].tag && near(boxes[1].y + boxes[1].height, boxes[1].anchor_y), "a busy player's mark alone, at the head");
    tags[1].away = false;
    check(!layout_overhead_labels(tags, view, online, 2, size, mark)[1].shown, "back while busy: nothing");
    tags[1].away = true;
    tags[1].mark_only = false;
    boxes = layout_overhead_labels(tags, view, {LabelMode::automatic, true, true, true}, 2, size, mark);
    check(boxes[0].shown && !boxes[0].tag && boxes[0].mark_height > 0.0f && !boxes[1].shown, "a window open here: the own mark, nothing else");
    boxes = layout_overhead_labels(tags, view, {LabelMode::off, true, true}, 2, size, mark);
    check(!boxes[0].shown && !boxes[1].shown, "the name tags off: no mark either");
    boxes = layout_overhead_labels(tags, view, {LabelMode::all}, 2, size, mark);
    check(boxes[0].tag && boxes[1].tag && !boxes[0].mark_height && !boxes[1].mark_height, "offline and LAN: no mark");
    tags[0].hp = tags[1].hp = 0;
    tags[1].capsule = true;
    boxes = layout_overhead_labels(tags, view, online, 2, size, mark);
    check(!boxes[0].shown && boxes[1].tag && !boxes[1].mark_height, "defeated: none, and none over a capsule");
    // As faint as its tag: far away, behind a wall.
    tags = {label(0x101, {0, 0, 0})};
    tags[0].away = tags[0].mark_only = true;
    tags[0].occlusion = 1.0f;
    check(near(layout_overhead_labels(tags, view, online, 1, size, mark)[0].alpha, 0.35f, 0.001f), "behind a wall the mark is faint too");
    // Stacked: a tag or mark moves up over the mark of the player in front, the
    // own one like everybody's, and back down when that player's mark goes.
    tags = {label(0, {0, 0, 0}), label(0x101, {0, 0, 1}), label(0x102, {0, 0, -20})};
    tags[0].own = tags[0].away = tags[1].away = true;
    boxes = layout_overhead_labels(tags, view, online, 3, size, mark);
    check(near(boxes[1].y + boxes[1].height, boxes[1].anchor_y), "the player in front keeps its place");
    check(boxes[0].y + boxes[0].height + 2.0f <= boxes[1].y + 0.01f, "the own tag stands above the mark of the player in front");
    check(boxes[2].y + boxes[2].height + 2.0f <= boxes[0].y + 0.01f, "and the tag of a player behind above the own mark");
    tags[0].away = false;
    const auto back = layout_overhead_labels(tags, view, online, 3, size, mark);
    check(back[1].y == boxes[1].y && near(back[0].y, boxes[0].y + kAwayMarkHeight) && near(back[2].y, boxes[2].y + kAwayMarkHeight),
          "no room kept for a mark that is gone");
    // Two that stand about level while one or both are away: a sway changes
    // neither their places nor their pair (LabelStacking).
    for (const bool both : {false, true}) {
        tags = {label(0, {0, 0, 0}), label(0x101, {0, 0, 0})};
        tags[0].own = tags[0].away = true;
        tags[1].away = tags[1].mark_only = both;
        LabelStacking kept;
        std::optional<bool> own_lower;
        for (int i = 0; i < 48; ++i) {
            tags[1].head.y = 0.5f * std::sin(float(i) * 3.14159265f / 8.0f);
            boxes = layout_overhead_labels(tags, view, online, 2, size, mark, &kept);
            check(boxes[0].y + boxes[0].height <= boxes[1].y || boxes[1].y + boxes[1].height <= boxes[0].y, "neither covers the other");
            const bool lower = boxes[0].y > boxes[1].y;
            check(!own_lower || *own_lower == lower, "swaying beside a player that is away: no tag changes places");
            own_lower = lower;
        }
    }
}

// The letters: inside the box at every time, always one readable, all three
// for a second, no jump but at a letter's new start, where it is not seen.
void away_animation() {
    constexpr int kSteps = 3000;
    int all_readable = 0;
    auto before = away_letters(-1.0 / 1000.0);
    float highest[3]{}, lowest[3]{-1000, -1000, -1000};
    for (int step = 0; step <= kSteps; ++step) {
        const double at = kAwayPeriod * step / kSteps;
        const auto letters = away_letters(at);
        const std::string when = " at " + std::to_string(at);
        check(letters[0].letter == 'z' && letters[1].letter == 'z' && letters[2].letter == 'Z', "zzZ" + when);
        check(letters[0].size < letters[1].size && letters[1].size < letters[2].size, "each larger than the one before" + when);
        int readable = 0;
        for (std::size_t i = 0; i < 3; ++i) {
            const auto& l = letters[i];
            check(l.alpha >= 0.0f && l.alpha <= 1.0f, "an opacity" + when);
            check(l.x - l.size * 0.5f >= -kAwayMarkWidth * 0.5f - 0.01f && l.x + l.size * 0.5f <= kAwayMarkWidth * 0.5f + 0.01f &&
                      l.y + l.size * 0.5f <= 0.01f && l.y - l.size * 0.5f >= -kAwayMarkHeight - 0.01f,
                  "inside the box" + when);
            check(std::abs(l.alpha - before[i].alpha) < 0.02f, "fades, never blinks" + when);
            if (l.alpha > 0.02f) check(l.x >= before[i].x - 0.001f && l.y <= before[i].y + 0.001f, "to the right and up while it is seen" + when);
            readable += l.alpha >= 0.5f;
            highest[i] = std::min(highest[i], l.y);
            lowest[i] = std::max(lowest[i], l.y);
        }
        check(readable >= 1, "at least one letter readable" + when);
        all_readable += readable == 3;
        before = letters;
    }
    for (int i = 0; i < 3; ++i) check(lowest[i] - highest[i] > 3.0f, "each letter rises");
    check(highest[0] > highest[1] && highest[1] > highest[2], "one above the other");
    check(double(all_readable) / kSteps * kAwayPeriod > 0.95, "all three readable for about a second of the period");
    // One after the other, over again every period, for any clock.
    const auto first = away_letters(0.15 * kAwayPeriod);
    check(first[0].alpha == 1.0f && first[1].alpha == 0.0f, "the first z before the second");
    for (const double clock : {0.0, 1.0, 2.5, 1234567.0, -0.7})
        for (std::size_t i = 0; i < 3; ++i) {
            const auto a = away_letters(clock), b = away_letters(clock + 5 * kAwayPeriod);
            check(near(a[i].alpha, b[i].alpha, 0.001f) && near(a[i].x, b[i].x, 0.001f) && near(a[i].y, b[i].y, 0.001f), "over again every period");
        }
}

int main() {
    try {
        projection();
        fade_and_modes();
        who_shows();
        heads();
        measured_forms();
        rising_heads();
        label_follow();
        blending();
        engine_capture();
        slot_names();
        vr_badges();
        name_colours();
        occlusion();
        layout();
        stacking();
        away_rule();
        away_players();
        away_layout();
        away_animation();
        std::cout << checks << " name tag checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Name tag test failure: " << error.what() << '\n';
        return 1;
    }
}
