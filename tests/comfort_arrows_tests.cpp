// The arrows to team mates (0.3.2, src/game/team_arrows.hpp), without
// drawing: where a member's mark stands for any place in the world,
// whom the marks are for, and that no mark ever covers another
// overlay, whatever stands on the screen.
#include "comfort_rig.hpp"
#include "hud_zones.hpp"
#include "overhead_labels.hpp"
#include "team_arrows.hpp"

#include <algorithm>
#include <numbers>
#include <set>
#include <string>
#include <vector>

using namespace comfort;
using namespace dw4::game;
using dw4::engine::Vec3f;

namespace {

bool near(float a, float c, float e = 0.5f) { return std::fabs(a - c) <= e; }
constexpr float kDegree = std::numbers::pi_v<float> / 180;

// The game's camera and 3D view in a 1280 x 720 window, at 4:3 or wide.
LabelView view_of(bool wide, Vec3f eye = {0, 0, 100}, Vec3f target = {0, 0, 0}) {
    LabelView view;
    view.camera.view = dw4::engine::look_at(eye, target, {0, 1, 0});
    view.camera.projection = dw4::engine::perspective_horizontal(54.43f * kDegree, 640.0f / 480.0f, 1.0f, 4000.0f);
    view.wide_x = wide ? 0.0f : 160.0f;
    view.wide_width = wide ? 1280.0f : 960.0f;
    view.wide_height = view.window_height = 720;
    view.widen = wide ? 960.0f / 1280.0f : 1.0f;
    return view;
}
HudBox picture_of(const LabelView& view) { return {view.wide_x, 0, view.wide_x + view.wide_width, view.wide_height}; }
// Half the width the 4:3 picture shows 100 units before the camera.
const float kHalf = 100 * std::tan(54.43f * kDegree / 2);

void edges() {
    for (const bool wide : {false, true}) {
        const auto view = view_of(wide);
        const auto picture = picture_of(view);
        const std::string what = wide ? "16:9" : "4:3";
        const auto at = [&](Vec3f p, bool was = false) { return edge_marker(p, view, picture, was); };
        const auto middle = at({0, 0, 0});
        check(!middle.outside && near(middle.x, 640) && near(middle.y, 360) && middle.dx == 0 && middle.dy == 0 && near(middle.distance, 100, 0.01f),
              what + ": in the middle of the picture, no arrow");
        const auto same = project_label({20, 5, 0}, view);
        const auto inside = at({20, 5, 0});
        check(same && !inside.outside && near(inside.x, same->x, 0.1f) && near(inside.y, same->y, 0.1f), what + ": inside the picture where the name tag stands");
        const auto right = at({1000, 0, 0}), left = at({-1000, 0, 0}), above = at({0, 1000, 0}), below = at({0, -1000, 0});
        check(right.outside && near(right.x, picture.right) && near(right.y, 360) && right.dx > 0.99f, what + ": to the right");
        check(left.outside && near(left.x, picture.left) && near(left.y, 360) && left.dx < -0.99f, what + ": to the left");
        check(above.outside && near(above.y, picture.top) && near(above.x, 640) && above.dy < -0.99f, what + ": above");
        check(below.outside && near(below.y, picture.bottom) && near(below.x, 640) && below.dy > 0.99f, what + ": below");
        const auto corner = at({1000, 1000, 0});
        check(corner.outside && corner.dx > 0.5f && corner.dy < -0.5f && (near(corner.x, picture.right) || near(corner.y, picture.top)), what + ": up to the right");
        // Behind the camera: never nothing, and on the member's own side.
        for (const Vec3f p : {Vec3f{0, 0, 200}, Vec3f{40, 0, 200}, Vec3f{-40, 0, 200}, Vec3f{0, 0, 100}, Vec3f{0, 0, 101}, Vec3f{30, 0, 100}, Vec3f{-300, 0, 140}}) {
            const auto mark = at(p);
            check(mark.outside && std::isfinite(mark.x) && std::isfinite(mark.y) && near(std::hypot(mark.dx, mark.dy), 1, 0.01f), what + ": behind the camera: at the edge");
            check(near(mark.x, picture.left) || near(mark.x, picture.right) || near(mark.y, picture.top) || near(mark.y, picture.bottom), what + ": on the border");
            if (p.x > 0) check(mark.x > 640 && mark.dx > 0, what + ": behind to the right stays right");
            if (p.x < 0) check(mark.x < 640 && mark.dx < 0, what + ": behind to the left stays left");
        }
        // The border against flicker: it leaves the edge only 4 % inside.
        const float half = kHalf / view.widen;
        check(!at({0.97f * half, 0, 0}).outside && at({0.97f * half, 0, 0}, true).outside, what + ": 1.5 % inside the edge: as it was");
        check(!at({0.90f * half, 0, 0}, true).outside && at({1.01f * half, 0, 0}).outside, what + ": 5 % inside: no arrow any more; outside: one at once");
    }
    // Widescreen shows more: what the 4:3 picture cuts off stands inside.
    const Vec3f between{1.2f * kHalf, 0, 0};
    check(edge_marker(between, view_of(false), picture_of(view_of(false)), false).outside && !edge_marker(between, view_of(true), picture_of(view_of(true)), false).outside,
          "beside the 4:3 picture, inside the wide one");
    // ImGui units of a high-DPI window.
    auto dpi = view_of(true);
    dpi.scale_x = dpi.scale_y = 2;
    const auto mark = edge_marker({1000, 0, 0}, dpi, {0, 0, 640, 360}, false);
    check(near(mark.x, 640) && near(mark.y, 180), "ImGui units");
}

void circle() {
    for (const bool wide : {false, true})
        for (const float height : {0.0f, 60.0f}) {
            // The member walks once round the camera; the camera looks level or down on the floor.
            const auto view = view_of(wide, {0, height, 0}, {0, 0, -100});
            const auto picture = picture_of(view);
            EdgeMarker last = edge_marker({0, 0, -90}, view, picture, false);
            float leap = 0;
            int outside = 0, turns = 0;
            for (int degree = 1; degree <= 360; ++degree) {
                const float a = float(degree) * kDegree;
                const auto mark = edge_marker({90 * std::sin(a), 0, -90 * std::cos(a)}, view, picture, last.outside);
                leap = std::max(leap, std::hypot(mark.x - last.x, mark.y - last.y));
                outside += mark.outside;
                turns += mark.outside != last.outside;
                last = mark;
            }
            const std::string what = std::string(wide ? "16:9" : "4:3") + (height > 0 ? ", the camera above" : ", a level camera");
            check(leap <= 0.12f * picture.width(), what + ": the mark never leaps (at most " + std::to_string(leap) + " a degree)");
            check(outside > 200 && turns == 2, what + ": it leaves the picture once and comes back once");
        }
}

OverheadLabel label(std::uint64_t key, int slot, Vec3f at, std::uint8_t relation = 0) {
    OverheadLabel l;
    l.key = key;
    l.slot = slot;
    l.name = "P" + std::to_string(key);
    l.hp = 50;
    l.max_hp = 100;
    l.head = at;
    l.feet = at;
    l.relation = relation;
    return l;
}
std::set<std::uint64_t> keys(const std::vector<TeamMark>& marks) {
    std::set<std::uint64_t> out;
    for (const auto& m : marks) out.insert(m.key);
    return out;
}
using Keys = std::set<std::uint64_t>;

void whom() {
    auto own = label(0, 0, {0, 0, 0});
    own.own = true;
    std::vector<OverheadLabel> field{own, label(1, 1, {100, 0, 0}), label(2, 2, {200, 0, 0}, 1), label(3, 3, {300, 0, 0}, 2), label(0x107, -1, {50, 0, 0}, 1)};
    check(keys(team_marks(field, 0, 0, false)) == Keys{1, 2, 3}, "a field: the own group whatever their relation, not a player of another one, not oneself");
    check(keys(team_marks(field, 0, 2, false)) == Keys{1, 3}, "the picture stays with a partner while oneself is defeated: no mark for him");
    for (const auto& mark : team_marks(field, 0, 0, false))
        if (mark.key == 3) {
            check(mark.name == "P3" && mark.slot == 3 && mark.hp == 50 && mark.max_hp == 100 && !mark.defeated && mark.at.x == 300, "name, HP and place are the label's");
            check(mark.name_colour == label_name_colour(field[3]), "the name's colour is the name tag's");
        }

    // Defeated: the capsule, never the body's last place.
    auto down = field;
    down[1].hp = 0;
    check(keys(team_marks(down, 0, 0, false)) == Keys{2, 3}, "defeated and no capsule yet: no mark at the body");
    auto capsule = label(0x81, 1, {140, 0, 9});
    capsule.capsule = true;
    down.push_back(capsule);
    const auto marks = team_marks(down, 0, 0, false);
    const auto it = std::find_if(marks.begin(), marks.end(), [](const TeamMark& m) { return m.slot == 1; });
    check(marks.size() == 3 && it != marks.end() && it->key == 0x81 && it->defeated && it->at.x == 140 && it->hp == 0, "his mark leads to the capsule");

    // The lobby: figures, party alone.
    std::vector<OverheadLabel> lobby{own, label(0x101, -1, {10, 0, 0}, 1), label(0x102, -1, {20, 0, 0}, 2), label(0x103, -1, {30, 0, 0}, 3), label(0x104, -1, {40, 0, 0}, 0),
                                     label(0x105, -1, {40, 0, 0}, 4)};
    check(keys(team_marks(lobby, 0, 0, true)) == Keys{0x102, 0x103}, "the lobby: party members' figures alone (friends have their tag)");
    // A party member with a window open has no tag, away or not: the AFK mark
    // alone (mark_only) brings no arrow.
    auto busy = lobby;
    busy[2].away = busy[2].mark_only = true;
    busy[3].away = true;
    check(keys(team_marks(busy, 0, 0, true)) == Keys{0x103}, "a figure that stands there for its AFK mark alone: no mark; away with its tag: one");
    std::vector<OverheadLabel> many{own};
    for (int i = 0; i < 6; ++i) many.push_back(label(0x110 + std::uint64_t(i), -1, {float(i), 0, 0}, 2));
    check(team_marks(many, 0, 0, true).size() == 3, "at most three");
    check(team_marks({}, 0, 0, false).empty() && team_marks(std::vector<OverheadLabel>{own}, 0, 0, true).empty(), "alone: none");

    // Inside the picture a mark only where the name tag has faded.
    EdgeMarker at;
    at.distance = 300;
    check(!mark_shows(at, false) && !mark_shows(at, true), "near: the tag alone");
    at.distance = 520;
    check(!mark_shows(at, false) && mark_shows(at, true), "at the border: as it was");
    at.distance = 700;
    check(mark_shows(at, false) && label_fade(525) <= 0.51f, "far away the mark takes over at the tag's half fade");
    at.distance = 10;
    at.outside = true;
    check(mark_shows(at, false), "outside the picture: always");
}

struct Screen {
    const char* name;
    HudBox picture;
    float unit; // the height the overlays scale with
};
// The overlays of one picture, as hud_zones.hpp knows them.
struct Shown {
    bool open_panel = false, quest = false, boss = false, messages = false, touch = false, state = false, group = false, chat = false;
    bool counters = false, notice = false, panels = false, results = false;
    float boss_x = kBossBarX; // (the first side quest's bar stands at 40)
    int map = 100;            // 0 off
};
std::vector<HudBox> taken_by(const Screen& screen, const Shown& shown) {
    const auto& p = screen.picture;
    const float w = p.width(), h = p.height(), k = h / 480;
    HudZones zones;
    zones.begin();
    const float panels = shown.open_panel ? kOpenPanelZone : shown.counters ? kCounterPanelZone : kPanelZone;
    zones.report(HudZone::status, {p.left, p.bottom - h * panels, p.right, p.bottom});
    const float middle = (p.left + p.right) / 2, left = middle - 320 * k; // the 4:3 part
    const HudFrame frame{p, {left, p.top, middle + 320 * k, p.bottom}};
    if (shown.quest) zones.report(HudZone::quest, {left + 30 * k, p.top, middle, p.top + 96 * k});
    if (shown.boss) zones.report(HudZone::boss, boss_bar_box(frame, shown.boss_x));
    float below = p.top;
    if (shown.map) {
        const float unit = std::min(w, h), side = unit * 0.0032f * float(shown.map), margin = unit * 0.022f;
        zones.report(HudZone::minimap, {p.right - margin - side, p.top + margin, p.right - margin, p.top + margin + side});
        below = p.top + margin + side;
    }
    if (shown.messages) zones.report(HudZone::messages, {p.right - 0.34f * w, p.top + 0.02f * h, p.right - 0.01f * w, p.top + 0.2f * h});
    if (shown.touch) zones.report(HudZone::touch_menu, {p.right - 0.12f * h, below + 0.01f * h, p.right - 0.02f * h, below + 0.11f * h});
    if (shown.state) zones.report(HudZone::state, {p.left + 10, p.top + 10, p.left + 0.25f * w, p.top + 0.12f * h});
    if (shown.group) zones.report(HudZone::group, {middle - 0.2f * w, p.top + 0.03f * h, middle + 0.2f * w, p.top + 0.14f * h});
    if (shown.chat) zones.report(HudZone::chat, {p.left + 0.01f * w, p.top + 0.36f * h, p.left + 0.33f * w, p.top + 0.62f * h});
    if (shown.notice) zones.report(HudZone::notice, {p.left, p.top + 0.26f * h, p.right, p.top + 0.38f * h});
    // (Four members and the line under them, the highest the results get: hud_results.hpp.)
    if (shown.results) zones.report(HudZone::results, {left + 92 * k, p.top + 9 * k, left + 548 * k, p.top + 117 * k});
    // (The second screen's window at its first place, upper right.)
    if (shown.panels) zones.report(HudZone::panels, {p.right - 12 - std::min(330.0f, 0.5f * w), p.top + 56, p.right - 12, p.top + 56 + std::min(360.0f, 0.6f * h)});
    return zones.boxes();
}

EdgeMarker on_border(const HudBox& area, float degree, float distance) {
    EdgeMarker at;
    at.outside = true;
    at.distance = distance;
    at.dx = std::cos(degree * kDegree);
    at.dy = std::sin(degree * kDegree);
    float t = 1e9f;
    if (std::fabs(at.dx) > 1e-5f) t = std::min(t, area.width() / 2 / std::fabs(at.dx));
    if (std::fabs(at.dy) > 1e-5f) t = std::min(t, area.height() / 2 / std::fabs(at.dy));
    at.x = (area.left + area.right) / 2 + at.dx * t;
    at.y = (area.top + area.bottom) / 2 + at.dy * t;
    return at;
}

void places() {
    const Screen screens[] = {{"4:3", {160, 0, 1120, 720}, 720}, {"16:9", {0, 0, 1920, 1080}, 1080}, {"16:9 at the Thor's size", {0, 0, 853, 480}, 480}, {"16:10", {0, 0, 1280, 800}, 800}};
    std::vector<Shown> all;
    for (const int map : {0, 60, 100, 160})
        for (int bits = 0; bits < 256; ++bits) {
            // (Every pair of overlays and more: each bit one of them.)
            Shown s;
            s.map = map;
            s.open_panel = bits & 1, s.quest = bits & 2, s.boss = bits & 4, s.messages = bits & 8;
            s.touch = bits & 16, s.state = bits & 32, s.group = bits & 64, s.chat = bits & 128;
            s.counters = bits % 3 == 0, s.notice = bits % 5 == 0, s.panels = bits % 11 < 4, s.boss_x = bits % 7 < 3 ? 40.0f : kBossBarX;
            s.results = bits % 13 < 5;
            all.push_back(s);
        }
    std::vector<TeamMark> marks(3);
    int overlaps = 0, outside = 0, wrong_size = 0, missing = 0, unreadable = 0, away = 0;
    long long placed_marks = 0;
    const auto inside = [](const HudBox& box, const HudBox& picture) {
        return box.left >= picture.left - 0.01f && box.right <= picture.right + 0.01f && box.top >= picture.top - 0.01f && box.bottom <= picture.bottom + 0.01f;
    };
    for (const auto& screen : screens)
        for (const float size : {0.5f, 1.0f, 2.0f}) {
            const float k = screen.unit / 720 * size;
            const std::array<float, 2> full{150 * k, 44 * k}, arrow{26 * k, 26 * k};
            for (const auto& shown : all) {
                const auto taken = taken_by(screen, shown);
                const auto area = mark_area(screen.picture, taken);
                for (int turn = 0; turn < 12; ++turn) {
                    // Three members, two of them close together.
                    const std::vector<EdgeMarker> at{on_border(area, float(turn * 30), 100), on_border(area, float(turn * 30 + 4), 60), on_border(area, float(turn * 47 + 120), 300)};
                    const auto placed = place_marks(marks, at, screen.picture, taken, full, arrow);
                    if (placed.size() != 3) {
                        ++missing;
                        continue;
                    }
                    for (std::size_t i = 0; i < placed.size(); ++i) {
                        const auto& p = placed[i];
                        if (p.mark != i) ++missing;
                        if (p.size == MarkSize::none) continue;
                        ++placed_marks;
                        const auto& want = p.size == MarkSize::full ? full : arrow;
                        if (std::fabs(p.box.width() - want[0]) > 0.1f || std::fabs(p.box.height() - want[1]) > 0.1f) ++wrong_size;
                        if (!inside(p.box, screen.picture)) ++outside;
                        if (!near(p.at.dx, at[i].dx, 1e-4f) || !near(p.at.dy, at[i].dy, 1e-4f)) ++away; // (the arrow still points to the member)
                        for (const auto& box : taken) overlaps += p.box.overlaps(box);
                        for (std::size_t j = 0; j < i; ++j) overlaps += placed[j].size != MarkSize::none && p.box.overlaps(placed[j].box);
                        unreadable += !std::isfinite(p.box.left) || !std::isfinite(p.box.top);
                    }
                }
            }
        }
    check(overlaps == 0, "no mark covers an overlay or another mark (" + std::to_string(overlaps) + ")");
    check(outside == 0 && unreadable == 0, "every mark inside the picture (" + std::to_string(outside) + ")");
    check(wrong_size == 0 && missing == 0 && away == 0, "one answer per mark, its own size and direction");
    check(placed_marks > 50000, "marks were placed (" + std::to_string(placed_marks) + ")");

    // The usual picture (panels, map 100): every mark whole, wherever the members are.
    const Screen wide{"16:9", {0, 0, 1280, 720}, 720};
    const auto usual = taken_by(wide, {});
    const auto area = mark_area(wide.picture, usual);
    check(near(area.bottom, 720 * (1 - kPanelZone), 1) && area.right == 1280, "the marks' lines start from the middle of the picture above the panels");
    int small = 0;
    for (int turn = 0; turn < 360; turn += 5) {
        const std::vector<EdgeMarker> at{on_border(area, float(turn), 100), on_border(area, float(turn + 120), 60), on_border(area, float(turn + 240), 300)};
        for (const auto& p : place_marks(marks, at, wide.picture, usual, {150, 44}, {26, 26})) small += p.size != MarkSize::full;
    }
    check(small == 0, "panels and map alone: every mark with name and bar");
    // The results after a boss beside the marks, also over an open weapon window: every member keeps his mark or its arrow.
    Shown after;
    after.results = true;
    for (const bool open : {false, true})
        for (const auto& screen : screens) {
            after.open_panel = open; // (the weapon window or a quick panel under it all)
            const auto taken = taken_by(screen, after);
            const auto free_part = mark_area(screen.picture, taken);
            const float k = screen.unit / 720;
            int gone = 0, covered = 0;
            for (int turn = 0; turn < 360; turn += 3)
                for (const auto& p : place_marks(std::span(marks).first(1), std::vector<EdgeMarker>{on_border(free_part, float(turn), 100)}, screen.picture, taken, {150 * k, 44 * k}, {26 * k, 26 * k})) {
                    gone += p.size == MarkSize::none;
                    for (const auto& box : taken) covered += p.size != MarkSize::none && p.box.overlaps(box);
                }
            check(gone == 0 && covered == 0, std::string(screen.name) + ": the results leave every mark a place (" + std::to_string(gone) + " gone, " + std::to_string(covered) + " covered)");
        }
    // A boss's bar runs nearly over the whole 4:3 part: a mark beside its middle stands under it, not on its ends.
    for (const float x : {kBossBarX, 40.0f})
        for (const auto& screen : screens) {
            Shown fight;
            fight.boss = true, fight.boss_x = x;
            const auto taken = taken_by(screen, fight);
            const auto over = mark_area(screen.picture, taken);
            const float unit = screen.picture.height() / 480, middle = (screen.picture.left + screen.picture.right) / 2;
            const HudBox bar{middle + (x - 240) * unit, screen.picture.top + 23 * unit, middle + (x + 240) * unit, screen.picture.top + 47 * unit};
            const float k = screen.unit / 720;
            int on_bar = 0;
            for (int turn = 0; turn < 360; turn += 3)
                for (const auto& p : place_marks(std::span(marks).first(1), std::vector<EdgeMarker>{on_border(over, float(turn), 100)}, screen.picture, taken, {150 * k, 44 * k}, {26 * k, 26 * k}))
                    on_bar += p.size != MarkSize::none && p.box.overlaps(bar);
            check(on_bar == 0, std::string(screen.name) + ": no mark on the boss's bar (" + std::to_string(on_bar) + ")");
        }
    // Nothing in the way: at its own place. Two at one place: the nearer one keeps it.
    const auto free = place_marks(std::span(marks).first(1), std::vector<EdgeMarker>{on_border(wide.picture, 0, 100)}, wide.picture, {}, {150, 44}, {26, 26});
    check(free.size() == 1 && free[0].size == MarkSize::full && near(free[0].box.right, 1280, 1) && near((free[0].box.top + free[0].box.bottom) / 2, 360, 1), "free: at the edge, at its height");
    const auto pair = place_marks(std::span(marks).first(2), std::vector<EdgeMarker>{on_border(wide.picture, 0, 200), on_border(wide.picture, 0, 50)}, wide.picture, {}, {150, 44}, {26, 26});
    check(pair.size() == 2 && near((pair[1].box.top + pair[1].box.bottom) / 2, 360, 1) && !pair[0].box.overlaps(pair[1].box), "stacked: the nearer member keeps the place");
    // No room at all: gone, not on top of something.
    const std::vector<HudBox> everything{{0, 0, 1280, 720}};
    check(place_marks(std::span(marks).first(1), std::vector<EdgeMarker>{on_border(wide.picture, 90, 10)}, wide.picture, everything, {150, 44}, {26, 26})[0].size == MarkSize::none,
          "no free place: no mark");
    // Inside the picture, far away: without an arrow, so never the arrow alone.
    EdgeMarker far;
    far.x = 640, far.y = 200, far.distance = 600;
    const auto there = place_marks(std::span(marks).first(1), std::vector<EdgeMarker>{far}, wide.picture, usual, {150, 44}, {26, 26});
    check(there[0].size == MarkSize::full && near((there[0].box.left + there[0].box.right) / 2, 640, 1), "a far member inside the picture: at his place");
}

void memory() {
    const auto view = view_of(true);
    auto own = label(0, 0, {0, 0, 0});
    own.own = true;
    std::vector<OverheadLabel> labels{own, label(1, 1, {1000, 0, 0}), label(2, 2, {5, 0, 0})};
    TeamArrows arrows;
    TeamArrows::Input input;
    input.labels = labels;
    input.view = &view;
    input.picture = picture_of(view);
    input.now = 10;
    TeamArrows::Sizes sizes;
    sizes.width = [](const TeamMark&) { return 120.0f; };
    sizes.height = 40;
    sizes.arrow = {24, 24};
    const auto first = arrows.place(input, sizes);
    check(first.marks.size() == 1 && first.marks[0].key == 1 && first.placed.size() == 1 && first.placed[0].size == MarkSize::full && near(first.placed[0].box.width(), 120),
          "one member outside, one near in the picture: one mark");
    check(arrows.marks(1) && !arrows.marks(2) && arrows.unmarked(labels).size() == 2, "the mark takes over from his name tag");
    check(arrows.trace().find("slot=1") != std::string::npos, "the trace line of test runs names him");
    input.now = 11;
    check(arrows.place(input, sizes).alpha.at(0) == 1, "a standing mark is whole");
    input.labels = std::span(labels).first(1);
    check(arrows.place(input, sizes).marks.empty() && !arrows.marks(1) && arrows.trace() == "none", "he is gone: no mark");
    input.labels = labels;
    arrows.place(input, sizes);
    arrows.reset();
    check(arrows.shown().empty(), "a new stage forgets them");
    input.view = nullptr;
    check(arrows.place(input, sizes).marks.empty(), "no camera, no marks");
}

} // namespace

int main() {
    edges();
    circle();
    whom();
    places();
    memory();
    return finish("comfort_arrows");
}
