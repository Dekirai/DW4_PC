#include "weapon_preview.hpp"

#include "game_font.hpp"
#include "presence_data.hpp"

#include "dw4/engine/igb_view.hpp"
#include "dw4/igb_document.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <exception>
#include <numbers>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/resource.h>
#endif

namespace dw4::game {

using engine::DrawItem;
using engine::GeometryData;
using engine::Mat4;
using engine::Node;
using engine::NodeKind;
using engine::ObjectView;
using engine::RenderState;
using engine::Vec3f;

// ------------------------------------------------------------------ layout
namespace {
// The game's windows, measured on their meshes over all their animation
// pictures: the prices end at x 238 and start at y 145, a device list ends at
// x 87, the sockets' frame at x 138; the item menu's cursor reaches down to
// y 82.7. The page number ends at y -125, the message window starts below it;
// the button help above ends at y 156 and at x 312.
constexpr float kPriceRight = 238.0f, kListRight = 87.0f, kSocketsRight = 138.0f, kMenuBottom = 82.0f;
constexpr float kPriceTop = 145.0f, kPageBottom = -125.0f, kHelpRight = 312.0f;
constexpr float kWindowGap = 4.0f;  // between the game's windows
constexpr float kBorder = 4.0f;     // the frame line's width
constexpr float kMaxWidth = 170.0f; // beside the prices in widescreen: a portrait panel, not the whole side
constexpr float kPad = 6.0f;        // around the model and the name
constexpr float kNarrowPad = 3.0f;  // around the model in a narrow panel, where the width decides the size
constexpr float kLineHeight = 19.0f; // the lists' rows
constexpr float kTextSize = 100.0f;  // and their text: units per unit of the font MINIMUM
constexpr float kTextAlpha = 0.8f;   // which lets the window through

Mat4 turn_x(float angle) {
    Mat4 m;
    const float c = std::cos(angle), s = std::sin(angle);
    m(1, 1) = c;
    m(1, 2) = s;
    m(2, 1) = -s;
    m(2, 2) = c;
    return m;
}
Mat4 turn_y(float angle) {
    Mat4 m;
    const float c = std::cos(angle), s = std::sin(angle);
    m(0, 0) = c;
    m(0, 2) = -s;
    m(2, 0) = s;
    m(2, 2) = c;
    return m;
}
Mat4 turn_z(float angle) {
    Mat4 m;
    const float c = std::cos(angle), s = std::sin(angle);
    m(0, 0) = c;
    m(0, 1) = s;
    m(1, 0) = -s;
    m(1, 1) = c;
    return m;
}
// The weapons' own space: Z runs up the blade from the hand, X across it, Y
// through it. Upright: Z up, the flat side to the viewer.
Mat4 upright() {
    Mat4 m;
    m(1, 1) = m(2, 2) = 0;
    m(1, 2) = -1;
    m(2, 1) = 1;
    return m;
}
} // namespace

PanelRect weapon_panel(float half_width, PanelPlace place) {
    PanelRect r{kPriceRight + kWindowGap, kPageBottom, kHelpRight, kPriceTop};
    switch (place) {
    case PanelPlace::list: r.left = kListRight + kWindowGap; break;
    case PanelPlace::menu:
        r.left = kListRight + kWindowGap;
        r.top = kMenuBottom;
        break;
    case PanelPlace::sockets: r.left = kSocketsRight + kWindowGap; break;
    case PanelPlace::prices:
        if (half_width > 330.0f) r.right = std::max(kHelpRight, std::min(half_width - 8.0f, r.left + kMaxWidth));
        break;
    }
    return r;
}

PanelAreas panel_areas(const PanelRect& panel) {
    PanelAreas a;
    const float width = panel.width();
    const bool narrow = width < 120.0f;
    a.name_lines = width < 90.0f ? 0 : width < 150.0f ? 2 : 1;
    a.pad = narrow ? kNarrowPad : kPad;
    a.inside = {panel.left + kBorder, panel.bottom + kBorder, panel.right - kBorder, panel.top - kBorder};
    const float side = narrow ? 2.0f : kPad, foot = a.inside.bottom;
    a.name = {a.inside.left + side, foot, a.inside.right - side, foot};
    if (a.name_lines) a.name.bottom = foot + 2, a.name.top = foot + 2 + kLineHeight * float(a.name_lines) + 4;
    a.room = {a.inside.left + a.pad, a.name.top + a.pad, a.inside.right - a.pad, a.inside.top - a.pad};
    return a;
}

GeometryData stretch_window(const GeometryData& window, const PanelRect& to) {
    GeometryData out;
    out.positions = window.positions;
    out.texcoords = window.texcoords;
    out.indices = window.indices;
    out.colors = window.colors;
    if (window.positions.empty()) return out;
    PanelRect from{1e9f, 1e9f, -1e9f, -1e9f};
    for (const auto& p : window.positions) {
        from.left = std::min(from.left, p.x);
        from.right = std::max(from.right, p.x);
        from.bottom = std::min(from.bottom, p.y);
        from.top = std::max(from.top, p.y);
    }
    const float middle_x = (from.left + from.right) * 0.5f, middle_y = (from.bottom + from.top) * 0.5f;
    for (auto& p : out.positions) {
        p.x += p.x < middle_x ? to.left - from.left : to.right - from.right;
        p.y += p.y < middle_y ? to.bottom - from.bottom : to.top - from.top;
        p.z = 0;
    }
    out.valid = true;
    return out;
}

GeometryData wrap_line(const GeometryData& line, const std::vector<bool>& is_space, const PanelRect& area, float line_height, int max_lines) {
    GeometryData out;
    const std::size_t quads = std::min(line.positions.size() / 4, is_space.size());
    if (!quads || line.texcoords.size() < quads * 8 || max_lines < 1) return out;
    struct Span {
        std::size_t first{}, last{}; // quads, last inclusive
        float left{}, right{};
    };
    std::vector<Span> words;
    float low = 1e9f, high = -1e9f;
    for (std::size_t q = 0; q < quads; ++q) {
        if (is_space[q]) continue;
        float x0 = 1e9f, x1 = -1e9f;
        for (std::size_t k = 0; k < 4; ++k) {
            const auto& p = line.positions[q * 4 + k];
            x0 = std::min(x0, p.x);
            x1 = std::max(x1, p.x);
            low = std::min(low, p.y);
            high = std::max(high, p.y);
        }
        if (words.empty() || (q > 0 && is_space[q - 1])) words.push_back({q, q, x0, x1});
        words.back().last = q;
        words.back().left = std::min(words.back().left, x0);
        words.back().right = std::max(words.back().right, x1);
    }
    if (words.empty()) return out;
    // The breaks with the narrowest widest line; fewer lines when they fit.
    const auto width_of = [&](std::size_t a, std::size_t b) { return words[b].right - words[a].left; };
    std::vector<std::size_t> best{0}; // each line's first word
    float best_width = width_of(0, words.size() - 1);
    for (int lines = 2; lines <= max_lines && best_width > area.width(); ++lines) {
        // (At most three words a name: every choice of breaks is tried.)
        std::vector<std::size_t> starts(std::size_t(lines), 0);
        const auto place = [&](const auto& self, std::size_t at, std::size_t word) -> void {
            if (at == starts.size()) {
                float widest = 0;
                for (std::size_t i = 0; i < starts.size(); ++i)
                    widest = std::max(widest, width_of(starts[i], i + 1 < starts.size() ? starts[i + 1] - 1 : words.size() - 1));
                if (widest < best_width) {
                    best_width = widest;
                    best = starts;
                }
                return;
            }
            for (std::size_t w = word; w < words.size(); ++w) {
                starts[at] = w;
                self(self, at + 1, w + 1);
            }
        };
        if (words.size() >= starts.size() && words.size() <= 8) place(place, 1, 1);
    }
    const float scale = best_width > area.width() ? area.width() / best_width : 1.0f;
    const float centre_x = (area.left + area.right) * 0.5f, centre_y = (area.bottom + area.top) * 0.5f;
    const float pitch = line_height * scale, middle = (low + high) * 0.5f;
    for (std::size_t i = 0; i < best.size(); ++i) {
        const std::size_t first = best[i], last = i + 1 < best.size() ? best[i + 1] - 1 : words.size() - 1;
        const float line_middle = (words[first].left + words[last].right) * 0.5f;
        const float y = centre_y + pitch * (float(best.size() - 1) * 0.5f - float(i));
        for (std::size_t q = words[first].first; q <= words[last].last; ++q) {
            if (is_space[q]) continue;
            const auto base = std::uint32_t(out.positions.size());
            for (std::size_t k = 0; k < 4; ++k) {
                const auto& p = line.positions[q * 4 + k];
                out.positions.push_back({centre_x + (p.x - line_middle) * scale, y + (p.y - middle) * scale, 0});
                out.texcoords.push_back(line.texcoords[(q * 4 + k) * 2]);
                out.texcoords.push_back(line.texcoords[(q * 4 + k) * 2 + 1]);
                if (line.colors.size() >= quads * 4) out.colors.push_back(line.colors[q * 4 + k]);
            }
            out.indices.insert(out.indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
        }
    }
    out.valid = true;
    return out;
}

namespace {
// What a turn covers on the screen, in room units at scale 1.
struct Cover {
    float left = 1e9f, right = -1e9f, bottom = 1e9f, top = -1e9f;
};
// Both ends of (a0 + a1 cos t + a2 sin t) / (b0 + b1 cos t + b2 sin t) over a
// full turn t: the values whose level line touches the circle. (The point
// stays before the camera: b0 > |b1, b2|.)
std::pair<float, float> turn_ends(double a0, double a1, double a2, double b0, double b1, double b2) {
    const double a = b1 * b1 + b2 * b2 - b0 * b0, b = a0 * b0 - a1 * b1 - a2 * b2, c = a1 * a1 + a2 * a2 - a0 * a0;
    const double root = std::sqrt(std::max(b * b - a * c, 0.0));
    return {float((-b + root) / a), float((-b - root) / a)};
}
// The turn of `body` about its axis, leaning by `lean`, its middle at `at`,
// seen by the preview's camera `distance` away: exact for its circles, and so
// for everything within their hull.
void add_turn(Cover& cover, const TurningBody& body, const Vec3f& at, float lean, float distance) {
    const double down = std::sin(kPreviewPitch), flat = std::cos(kPreviewPitch), cl = std::cos(lean), sl = std::sin(lean);
    const auto circle = [&](float radius, float y) {
        const double r = radius, up = y * cl + at.y;
        const double b0 = distance - up * down - at.z * flat, b1 = r * sl * down, b2 = -r * flat;
        const auto [left, right] = turn_ends(y * sl + at.x, r * cl, 0, b0, b1, b2);
        const auto [bottom, top] = turn_ends(up * flat - at.z * down, -r * sl * flat, -r * down, b0, b1, b2);
        cover.left = std::min(cover.left, left * distance);
        cover.right = std::max(cover.right, right * distance);
        cover.bottom = std::min(cover.bottom, bottom * distance);
        cover.top = std::max(cover.top, top * distance);
    };
    if (body.rim.empty()) {
        circle(body.radius, -body.half_height);
        circle(body.radius, body.half_height);
    }
    for (const auto& [radius, y] : body.rim) circle(radius, y);
}
} // namespace

PreviewLayout layout_bodies(const std::vector<TurningBody>& bodies, float room_width, float room_height, bool may_lean) {
    PreviewLayout best;
    if (bodies.empty() || room_width <= 0 || room_height <= 0) return best;
    // A group `width` x `height` model units large: the camera stands seven
    // times half its size away, and the whole turn's picture fills the room.
    const auto fill = [&](PreviewLayout l, float width, float height) {
        l.distance = 3.5f * std::max({width, height, 1.0f});
        Cover cover;
        for (std::size_t i = 0; i < bodies.size() && i < l.at.size(); ++i) add_turn(cover, bodies[i], l.at[i], l.lean, l.distance);
        const float wide = std::max(cover.right - cover.left, 0.01f), tall = std::max(cover.top - cover.bottom, 0.01f);
        l.scale = std::min(room_width / wide, room_height / tall);
        l.shift_x = (cover.left + cover.right) * -0.5f * l.scale;
        l.shift_y = (cover.bottom + cover.top) * -0.5f * l.scale;
        l.width = wide * l.scale;
        l.height = tall * l.scale;
        return l;
    };
    if (bodies.size() == 1) {
        const auto& b = bodies.front();
        best = fill({}, 2 * b.radius, 2 * b.half_height);
        // A slender one leans, as far as it hardly gets smaller by it.
        for (const float lean : {0.36f, 0.27f, 0.18f, 0.09f}) {
            if (!may_lean) break;
            PreviewLayout l;
            l.lean = lean;
            l = fill(l, 2 * b.radius, 2 * b.half_height);
            if (l.scale < best.scale * 0.93f) continue;
            return l;
        }
        return best;
    }
    const auto &a = bodies[0], &b = bodies[1];
    const float down = std::sin(kPreviewPitch), flat = std::cos(kPreviewPitch);
    const auto tall = [&](const TurningBody& body) { return 2 * (body.half_height * flat + body.radius * down); };
    const float gap = 0.12f * std::max(a.radius, b.radius) + 0.3f;
    // `step`: how much higher the first one stands, from level to all above.
    const float all_above = (tall(a) + tall(b)) * 0.5f + gap;
    constexpr int kSteps = 24;
    float reached = 0;
    for (int i = 0; i <= kSteps; ++i) {
        const float step = all_above * float(i) / float(kSteps);
        float apart = 0; // their axes', from the slices that stand at the same height
        for (int k = 0; k <= 32 && i < kSteps; ++k) {
            const float y = b.half_height * (float(k) / 16.0f - 1.0f), other = y - step;
            if (std::abs(other) <= a.half_height) apart = std::max(apart, a.radius_at(other) + b.radius_at(y) + gap);
        }
        const float left = std::min(-a.radius, apart - b.radius), right = std::max(a.radius, apart + b.radius);
        const float bottom = std::min(step - tall(a) * 0.5f, -tall(b) * 0.5f), top = std::max(step + tall(a) * 0.5f, tall(b) * 0.5f);
        PreviewLayout l;
        l.at[0] = {-(left + right) * 0.5f, (step - (bottom + top) * 0.5f) / flat, 0};
        l.at[1] = {apart - (left + right) * 0.5f, -(bottom + top) * 0.5f / flat, 0};
        l = fill(l, right - left, top - bottom);
        const float worth = l.scale * (i ? 1.0f : 1.1f); // (level unless a step shows them clearly larger)
        if (worth <= reached) continue;
        reached = worth;
        best = l;
    }
    return best;
}

float TurningBody::radius_at(float height) const {
    if (half_height > 0 && std::any_of(slices.begin(), slices.end(), [](float r) { return r > 0; })) {
        const int count = int(slices.size());
        const int at = std::clamp(int((height / half_height + 1) * 0.5f * float(count)), 0, count - 1);
        return std::max({slices[std::size_t(at)], slices[std::size_t(std::max(at - 1, 0))], slices[std::size_t(std::min(at + 1, count - 1))]});
    }
    // The circles' own outline between those above and below (at least what
    // the body has there).
    float wide = -1;
    for (const auto& low : rim)
        for (const auto& high : rim)
            if (low[1] <= height && height <= high[1]) {
                const float part = high[1] > low[1] ? (height - low[1]) / (high[1] - low[1]) : 0.0f;
                wide = std::max(wide, low[0] + (high[0] - low[0]) * part);
            }
    return wide < 0 ? radius : wide;
}

// ----------------------------------------------------------------- loading
struct WeaponPreview::Loaded {
    std::shared_ptr<const IgbDocument> document;
    // A form's: its animations with the idle clips read, by weapon label.
    std::unique_ptr<engine::AnimationDatabase> database;
    std::map<std::string, std::string, std::less<>> idle;
    double milliseconds{};
};

// A body turned upright: `stand` from the weapon's own space into the
// panel's, turned by nothing yet, its axis through `middle` after that.
struct WeaponPreview::Standing {
    Mat4 stand;
    Vec3f middle{};
    TurningBody size;
};

struct WeaponPreview::Body {
    std::vector<Node*> parts;
    std::vector<Vec3f> points; // in the weapon's own space, in every moment of its own motion
    bool moves{};
    // As it lies in the hand, and with what lies along the arm raised.
    Standing upright, raised;
};

struct WeaponPreview::Shown {
    float width{}, height{}; // the room
    std::string form;        // in whose hands ("": by itself)
    PreviewLayout layout;
    std::vector<Standing> stands; // by body (in a form's hands: the whole figure)
};

struct WeaponPreview::Idle {
    std::string clip;
    // Moment by moment through the whole clip: the bones. What the form's
    // own body reaches in any of them (its outermost points). Complete once it
    // has kIdleMoments, a part of them in each picture.
    std::vector<std::vector<Mat4>> bones;
    std::vector<Vec3f> points;
    Mat4 actor; // the drawn actor's place, which the bones stand on
};

struct WeaponPreview::Package {
    std::string name;
    Loaded loaded;
    std::unique_ptr<engine::SceneCache> cache;
    std::uint64_t used{};
    bool built{}, failed{};
    int waited{}; // pictures it has waited for its textures (textures_missing)
    // A weapon: its parts, the bones they hang on and their outermost points,
    // the parts in the hands as bodies, the label of its idle motion
    // ("slash", "dual", "gun").
    struct Part {
        std::string joint;
        Node* node{};
        std::vector<Vec3f> points;
    };
    std::vector<Part> parts;
    std::vector<Body> bodies;
    std::string label;
    // Measured once for each room (the item menu's panel is lower than the
    // list's) and form. A deque: what it holds stays where it is.
    std::deque<Shown> shown;
    const Shown* shown_in(const PanelRect& room, std::string_view form) const {
        for (const auto& s : shown)
            if (s.width == room.width() && s.height == room.height() && s.form == form) return &s;
        return nullptr;
    }
    // A form, and for every part of its skin the points each bone moves.
    Node* root{};
    std::map<std::string, Idle, std::less<>> idles; // by weapon label
    std::map<const GeometryData*, std::vector<std::vector<Vec3f>>> skin;
};

namespace {
ObjectView find_info(const IgbDocument& document, std::string_view type, std::string_view name) {
    if (!document.info_list_reference) return {};
    for (const auto& element : document.object_list(*document.info_list_reference)) {
        if (!element) continue;
        ObjectView info(&document, *element);
        if (info.type() == type && info.name() == name) return info;
    }
    return {};
}

// SQ_WAIT's clip for every weapon label: the ACTION behind the label, that
// action's last MOTIONSET (MODELCTRL's SETLABEL picks the same).
std::map<std::string, std::string, std::less<>> idle_clips(const ObjectView& control, const ObjectView& action) {
    std::map<std::string, std::string, std::less<>> clips;
    if (!control || !action) return clips;
    for (const auto& data : control.list(5)) {
        if (!data || data.str(2) != "SEQ") continue;
        for (const auto& sequence : data.list(4)) {
            if (!sequence || sequence.str(2) != "SQ_WAIT") continue;
            std::string label;
            for (const auto& command : sequence.list(3)) {
                if (!command) continue;
                if (command.type() == "beModelCtrlLABEL") label = std::string(command.str(2));
                if (command.type() != "beModelCtrlACTION" || label.empty() || clips.contains(label)) continue;
                for (const auto& entry : action.list(9)) {
                    if (!entry || entry.str(2) != command.str(2)) continue;
                    for (const auto& step : entry.list(3))
                        if (step && step.type() == "beAction2MOTIONSET") clips[label] = std::string(step.str(2));
                }
            }
        }
    }
    return clips;
}

bool is_form(std::string_view name) { return name.starts_with("p_"); }

// ------------------------------------------------------------------ measuring

// Moments a weapon's own motion and a form's idle motion are measured at, and
// what is added for the way between two of them.
constexpr int kMotionMoments = 48, kIdleMoments = 24, kIdlePart = 8;
constexpr float kBetweenMoments = 1.02f;

struct Flat {
    float x{}, y{};
};
// The corners of the convex hull.
std::vector<Flat> hull_of(std::vector<Flat> points) {
    std::sort(points.begin(), points.end(), [](const Flat& a, const Flat& b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
    if (points.size() < 3) return points;
    std::vector<Flat> hull;
    const auto side = [&](std::size_t floor, const Flat& p) {
        while (hull.size() > floor + 1) {
            const Flat &a = hull[hull.size() - 2], &b = hull.back();
            if ((double(b.x) - a.x) * (double(p.y) - a.y) - (double(b.y) - a.y) * (double(p.x) - a.x) > 0) break;
            hull.pop_back();
        }
        hull.push_back(p);
    };
    for (const auto& p : points) side(0, p);
    hull.pop_back();
    const std::size_t back = hull.size();
    for (auto p = points.rbegin(); p != points.rend(); ++p) side(back, *p);
    hull.pop_back();
    return hull;
}

// The smallest circle around a hull's corners.
struct Circle {
    double x{}, y{}, r{};
};
Circle circle_around(const std::vector<Flat>& points) {
    const auto two = [](const Flat& a, const Flat& b) {
        return Circle{(double(a.x) + b.x) / 2, (double(a.y) + b.y) / 2, std::hypot(double(a.x) - b.x, double(a.y) - b.y) / 2};
    };
    const auto outside = [](const Circle& c, const Flat& p) { return std::hypot(p.x - c.x, p.y - c.y) > c.r * (1 + 1e-6) + 1e-6; };
    const auto three = [&](const Flat& a, const Flat& b, const Flat& c) {
        const double bx = double(b.x) - a.x, by = double(b.y) - a.y, cx = double(c.x) - a.x, cy = double(c.y) - a.y;
        const double area = 2 * (bx * cy - by * cx);
        if (std::abs(area) < 1e-9) { // (in one line: the two ends)
            const Circle all[3]{two(a, b), two(a, c), two(b, c)};
            return *std::max_element(all, all + 3, [](const Circle& p, const Circle& q) { return p.r < q.r; });
        }
        const double x = (cy * (bx * bx + by * by) - by * (cx * cx + cy * cy)) / area, y = (bx * (cx * cx + cy * cy) - cx * (bx * bx + by * by)) / area;
        return Circle{a.x + x, a.y + y, std::hypot(x, y)};
    };
    if (points.empty()) return {};
    Circle c{points[0].x, points[0].y, 0};
    for (std::size_t i = 1; i < points.size(); ++i) {
        if (!outside(c, points[i])) continue;
        c = {points[i].x, points[i].y, 0};
        for (std::size_t j = 0; j < i; ++j) {
            if (!outside(c, points[j])) continue;
            c = two(points[i], points[j]);
            for (std::size_t k = 0; k < j; ++k)
                if (outside(c, points[k])) c = three(points[i], points[j], points[k]);
        }
    }
    return c;
}

// The points that reach furthest in any of 98 directions: the picture of a
// turn depends on the convex hull alone, and these are its corners.
std::vector<Vec3f> outermost(const std::vector<Vec3f>& points) {
    static const std::vector<Vec3f> axes = [] {
        std::vector<Vec3f> out;
        for (int x = -2; x <= 2; ++x)
            for (int y = -2; y <= 2; ++y)
                for (int z = -2; z <= 2; ++z) {
                    if (std::max({std::abs(x), std::abs(y), std::abs(z)}) != 2) continue;
                    if (x < 0 || (x == 0 && (y < 0 || (y == 0 && z < 0)))) continue; // (its opposite is in)
                    out.push_back(engine::normalize({float(x), float(y), float(z)}));
                }
        return out;
    }();
    if (points.size() <= axes.size() * 2) return points;
    std::vector<std::size_t> corners;
    for (const auto& axis : axes) {
        std::size_t low = 0, high = 0;
        float least = engine::dot(points[0], axis), most = least;
        for (std::size_t i = 1; i < points.size(); ++i) {
            const float d = engine::dot(points[i], axis);
            if (d < least) least = d, low = i;
            if (d > most) most = d, high = i;
        }
        corners.push_back(low);
        corners.push_back(high);
    }
    std::sort(corners.begin(), corners.end());
    corners.erase(std::unique(corners.begin(), corners.end()), corners.end());
    std::vector<Vec3f> out;
    for (const std::size_t i : corners) out.push_back(points[i]);
    return out;
}

void add_point(std::vector<Vec3f>& points, const Vec3f& p) {
    // (Not a number counts as out of bounds too.)
    if (!(std::abs(p.x) < 1e5f && std::abs(p.y) < 1e5f && std::abs(p.z) < 1e5f)) throw std::runtime_error("a corner lies out of all bounds");
    points.push_back(p);
}

// The turn of `points` (after `stand`) about its best upright axis, the
// middle of the smallest circle around them seen from above; `middle` lies on
// it at half their height.
TurningBody turning_body(const std::vector<Vec3f>& points, const Mat4& stand, Vec3f& middle) {
    if (points.empty()) throw std::runtime_error("it has no shape");
    std::vector<Vec3f> turned;
    std::vector<Flat> above;
    turned.reserve(points.size());
    above.reserve(points.size());
    float low = 1e9f, high = -1e9f;
    for (const auto& p : points) {
        const Vec3f q = turned.emplace_back(engine::transform_point(p, stand));
        above.push_back({q.x, q.z});
        low = std::min(low, q.y);
        high = std::max(high, q.y);
    }
    const Circle circle = circle_around(hull_of(std::move(above)));
    middle = {float(circle.x), (low + high) * 0.5f, float(circle.y)};
    std::vector<Flat> circles;
    circles.reserve(points.size() + 2);
    TurningBody body;
    body.half_height = (high - low) * 0.5f;
    for (const auto& q : turned) {
        const float radius = std::hypot(q.x - middle.x, q.z - middle.z);
        body.radius = std::max(body.radius, radius);
        circles.push_back({radius, q.y - middle.y});
    }
    // (A circle reaches to both sides, so its height on the axis belongs to
    // the hull too.)
    circles.push_back({0, -body.half_height});
    circles.push_back({0, body.half_height});
    for (const auto& corner : hull_of(std::move(circles))) body.rim.push_back({corner.x, corner.y});
    return body;
}

// Its largest distances from the axis slice by slice, from the triangles'
// edges: within a slice the furthest point of a triangle lies on one of them,
// at its end or where it crosses into the next slice.
void slice(TurningBody& body, const std::vector<Vec3f>& triangles, const Mat4& stand, const Vec3f& middle) {
    const int count = int(body.slices.size());
    if (body.half_height <= 1e-3f) return;
    const float thick = 2 * body.half_height / float(count);
    const auto note = [&](int at, const Vec3f& p) {
        auto& r = body.slices[std::size_t(std::clamp(at, 0, count - 1))];
        r = std::max(r, std::hypot(p.x, p.z));
    };
    for (std::size_t i = 0; i + 2 < triangles.size(); i += 3) {
        std::array<Vec3f, 3> corner;
        for (std::size_t k = 0; k < 3; ++k) corner[k] = engine::transform_point(triangles[i + k], stand) - middle;
        for (std::size_t k = 0; k < 3; ++k) {
            const Vec3f &a = corner[k], &b = corner[(k + 1) % 3];
            const float from = (a.y + body.half_height) / thick, to = (b.y + body.half_height) / thick;
            note(int(from), a);
            const int first = std::max(int(std::ceil(std::min(from, to))), 0), last = std::min(int(std::floor(std::max(from, to))), count);
            for (int edge = first; edge <= last && from != to; ++edge) {
                const Vec3f p = a + (b - a) * ((float(edge) - from) / (to - from));
                note(edge - 1, p);
                note(edge, p);
            }
        }
    }
}

void widen(TurningBody& body, float by) {
    body.radius *= by;
    body.half_height *= by;
    for (auto& [radius, height] : body.rim) radius *= by, height *= by;
}

// A damaged package's nodes may form a ring or place each other over and
// over: a traversal would not come back. Counts the placements below `node`.
std::size_t placements(const Node* node, std::map<const Node*, std::size_t>& known) {
    if (!node) return 0;
    const auto [at, fresh] = known.emplace(node, 0);
    if (!fresh) {
        if (!at->second) throw std::runtime_error("its nodes form a ring");
        return at->second;
    }
    std::size_t sum = 1;
    const auto below = [&](const Node* child) {
        sum += placements(child, known);
        if (sum > 20000) throw std::runtime_error("its nodes are placed too often");
    };
    for (const Node* child : node->children) below(child);
    for (const Node* child : node->appearance_roots) below(child);
    below(node->copy_source);
    return at->second = sum;
}
void check_nodes(const Node* root) {
    std::map<const Node*, std::size_t> known;
    (void)placements(root, known);
}

// The renderer walks a texture's list of smaller pictures at its first draw,
// outside of any guard: one that leads nowhere throws here instead. (A picture
// that cannot be decoded is its own business: it leaves the texture out.)
void check_texture(const DrawItem& item) {
    if (item.state.texture)
        if (const auto smaller = item.state.texture->texture.ref(16)) (void)smaller.elements();
}

// The longest pass of a motion the nodes have of their own (nanoseconds, 0:
// they stand still; a moving texture does not count), at most ten minutes
// (a damaged one says anything).
std::int64_t own_motion(const Node* node) {
    if (!node) return 0;
    std::int64_t longest = 0;
    if (node->sequence && node->sequence->valid && !node->texture_transform)
        longest = std::clamp<std::int64_t>(node->sequence->duration, 0, 600'000'000'000);
    for (const Node* child : node->children) longest = std::max(longest, own_motion(child));
    return longest;
}
} // namespace

// Reads and parses packages, always the first wanted one that is not there
// yet: what the cursor stands on overtakes everything asked for before.
struct WeaponPreview::Loader {
    std::mutex mutex;
    std::condition_variable wake;
    std::unique_ptr<const MountedResources> resources; // set once, before the first name is wanted
    std::vector<std::string> wanted;
    std::string loading;                // what the worker is at, of this round
    std::map<std::string, Loaded> done; // (without a document: unreadable)
    // One round from a window's opening to its closing: what arrives after it
    // is thrown away.
    std::uint64_t round{};
    std::size_t loads{};
    bool stop{};
    // DW4_WEAPON_PREVIEW_DELAY=ms: every package takes that much longer (tests).
    const std::chrono::milliseconds delay{[] {
        const char* ms = std::getenv("DW4_WEAPON_PREVIEW_DELAY");
        return ms ? std::clamp(std::atoi(ms), 0, 10'000) : 0;
    }()};
    std::thread thread;

    ~Loader() {
        {
            std::lock_guard lock(mutex);
            stop = true;
        }
        wake.notify_all();
        if (thread.joinable()) thread.join();
    }
    void want(std::vector<std::string> names) {
        std::lock_guard lock(mutex);
        std::erase_if(names, [&](const std::string& name) { return name == loading || done.contains(name); });
        if (wanted == names) return;
        wanted = std::move(names);
        if (wanted.empty()) return;
        if (!thread.joinable()) thread = std::thread([this] { run(); });
        wake.notify_all();
    }
    void new_round() {
        std::lock_guard lock(mutex);
        ++round;
        wanted.clear();
        loading.clear();
        done.clear();
    }
    void run() {
        // (Below the game's own threads, as the texture packs' worker.)
#ifdef _WIN32
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#else
        (void)setpriority(PRIO_PROCESS, 0, 5); // (0: this thread alone, on Linux and Android)
#endif
        std::unique_lock lock(mutex);
        for (;;) {
            wake.wait(lock, [this] { return stop || !wanted.empty(); });
            if (stop) return;
            const std::string name = wanted.front();
            wanted.erase(wanted.begin());
            loading = name;
            const auto own = round;
            lock.unlock();
            auto loaded = load(name);
            lock.lock();
            ++loads;
            if (delay.count() > 0) wake.wait_for(lock, delay, [this] { return stop; });
            if (own != round) continue;
            loading.clear();
            done.insert_or_assign(name, std::move(loaded));
        }
    }
    Loaded load(const std::string& name) const {
        const auto start = std::chrono::steady_clock::now();
        Loaded out;
        try {
            out.document = std::make_shared<const IgbDocument>(read_igb_document(resources->read("_common/" + name + ".igb")));
            if (is_form(name)) {
                const auto action = find_info(*out.document, "beAction2Info", name);
                if (const auto database = action ? action.ref(8) : ObjectView{}) {
                    out.database = std::make_unique<engine::AnimationDatabase>(database);
                    out.idle = idle_clips(find_info(*out.document, "beModelCtrlInfo", name), action);
                    std::erase_if(out.idle, [&](const auto& clip) { return !out.database->has_clip(clip.second); });
                    for (const auto& [label, clip] : out.idle) (void)out.database->clip(clip); // (decoded here, not in a picture)
                }
            }
        } catch (const std::exception& error) {
            std::fprintf(stderr, "weapon preview: %s: %s\n", name.c_str(), error.what());
            out = {};
        } catch (...) {
            out = {};
        }
        out.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return out;
    }
};

WeaponPreview::WeaponPreview() : loader_(std::make_unique<Loader>()), trace_(std::getenv("DW4_TRACE_WEAPON_PREVIEW") != nullptr) {
    // Three directional lights of its own: from the upper left before the
    // model, a weak one from the right, one from behind for the edges.
    struct Light {
        Vec3f direction;
        float strength;
    };
    const Light lights[3] = {{{0.55f, -0.6f, -0.65f}, 0.62f}, {{-0.8f, -0.1f, -0.5f}, 0.22f}, {{0.1f, -0.5f, 0.85f}, 0.3f}};
    for (std::size_t i = 0; i < lights_.size(); ++i) {
        auto& light = lights_[i];
        const Vec3f d = engine::normalize(lights[i].direction);
        light.kind = engine::AttrKind::light;
        light.matrix(0, 0) = d.x;
        light.matrix(0, 1) = d.y;
        light.matrix(0, 2) = d.z;
        light.color = {lights[i].strength, lights[i].strength, lights[i].strength, 1};
        light.ambient = i == 0 ? engine::Vec4f{0.33f, 0.33f, 0.33f, 1} : engine::Vec4f{};
    }
}

WeaponPreview::~WeaponPreview() = default;

std::vector<const void*> WeaponPreview::take_released() { return std::exchange(released_, {}); }

std::vector<std::shared_ptr<const IgbDocument>> WeaponPreview::documents() const {
    std::vector<std::shared_ptr<const IgbDocument>> out;
    out.reserve(packages_.size());
    for (const auto& [name, package] : packages_)
        if (package->loaded.document) out.push_back(package->loaded.document);
    return out;
}

std::size_t WeaponPreview::loads() const {
    std::lock_guard lock(loader_->mutex);
    return loader_->loads;
}

void WeaponPreview::drop(const std::string& name) {
    const auto found = packages_.find(name);
    if (found == packages_.end()) return;
    if (found->second->loaded.document) released_.push_back(found->second->loaded.document.get());
    packages_.erase(found);
}

void WeaponPreview::drop_all() {
    loader_->new_round();
    while (!packages_.empty()) drop(std::string(packages_.begin()->first));
}

// A package that is there, with its nodes (made here on the picture's
// thread: the geometry's serials are not atomic). Throws what a damaged one
// throws, once: it counts as failed from then on.
WeaponPreview::Package* WeaponPreview::package(const std::string& name) {
    const auto found = packages_.find(name);
    if (found == packages_.end()) return nullptr;
    auto& p = *found->second;
    p.used = pass_;
    if (p.built) return &p;
    if (worked_) return nullptr;
    worked_ = is_form(name) ? "form built" : "weapon built";
    ++built_;
    p.built = p.failed = true;
    if (!p.loaded.document) { // (the worker has said why)
        ++failures_;
        return &p;
    }
    at_work_ = name;
    p.cache = std::make_unique<engine::SceneCache>();
    if (is_form(name)) build_form(p);
    else build_weapon(p);
    p.failed = false;
    return &p;
}

void WeaponPreview::build_form(Package& p) {
    const auto action = find_info(*p.loaded.document, "beAction2Info", p.name);
    const auto records = action ? action.list(6) : std::vector<ObjectView>{};
    if (records.empty() || !records.front() || !p.loaded.database) throw std::runtime_error("it has no figure");
    p.root = p.cache->node(records.front().ref(11));
    if (!p.root || p.root->kind != NodeKind::model_node) throw std::runtime_error("it has no figure");
    check_nodes(p.root);
}

void WeaponPreview::build_weapon(Package& p) {
    const auto info = find_info(*p.loaded.document, "beWeaponInfo", p.name);
    if (!info) throw std::runtime_error("it has no weapon");
    for (const auto& row : info.list(9))
        if (row && row.str(2) == "SQ_WAIT") p.label = std::string(row.str(3));
    const auto parts = info.list(7), joints = info.list(8);
    std::vector<Body> hands(2);
    std::vector<Vec3f> triangles[2];
    for (std::size_t i = 0; i < parts.size() && i < joints.size(); ++i) {
        Node* node = parts[i] && joints[i] ? p.cache->node(parts[i]) : nullptr;
        if (!node) continue;
        check_nodes(node);
        auto& part = p.parts.emplace_back();
        part.joint = std::string(joints[i].str(2));
        part.node = node;
        // Its points in every moment of its own motion. The moments are the
        // golden section of the longest pass apart, so shorter ones are met
        // at ever new places too.
        const std::int64_t pass = own_motion(node);
        std::vector<Vec3f> points;
        std::map<const GeometryData*, std::vector<Vec3f>> corners;
        const int hand = part.joint == "RArm04" ? 0 : part.joint == "LArm04" ? 1 : -1;
        for (int moment = 0; moment < (pass > 0 ? kMotionMoments : 1); ++moment) {
            std::vector<DrawItem> items;
            engine::TraversalContext context;
            context.cache = p.cache.get();
            context.time = std::int64_t(double(pass) * 0.6180339887 * moment);
            context.output = &items;
            engine::traverse(node, context, Mat4{}, RenderState{}, context.time);
            for (const auto& item : items) {
                const auto& geometry = *item.geometry;
                check_texture(item);
                if (pass <= 0) {
                    const std::size_t base = points.size();
                    for (const auto& q : geometry.positions) add_point(points, engine::transform_point(q, item.model));
                    if (hand >= 0)
                        for (const std::uint32_t index : geometry.indices) triangles[hand].push_back(points.at(base + index));
                    continue;
                }
                auto [own, fresh] = corners.try_emplace(&geometry);
                if (fresh) own->second = outermost(geometry.positions);
                for (const auto& q : own->second) add_point(points, engine::transform_point(q, item.model));
            }
        }
        part.points = outermost(points);
        if (hand < 0) continue;
        // (The parts in the hands stand alone; what two weapons also carry on
        // the back or the legs belongs to the figure.)
        auto& body = hands[std::size_t(hand)];
        body.parts.push_back(node);
        body.moves = body.moves || pass > 0;
        const auto& kept = pass > 0 ? part.points : points;
        body.points.insert(body.points.end(), kept.begin(), kept.end());
    }
    for (int hand = 0; hand < 2; ++hand) {
        auto& body = hands[std::size_t(hand)];
        if (body.points.empty()) continue;
        // Raised: what reaches along the arm (a glove's claws, a barrel;
        // -X from the right hand, X from the left) points up.
        body.upright.stand = upright();
        body.raised.stand = upright() * turn_z(hand == 0 ? -std::numbers::pi_v<float> / 2 : std::numbers::pi_v<float> / 2);
        for (Standing* standing : {&body.upright, &body.raised}) {
            standing->size = turning_body(body.points, standing->stand, standing->middle);
            if (body.moves) widen(standing->size, kBetweenMoments);
            else slice(standing->size, triangles[hand], standing->stand, standing->middle);
        }
        p.bodies.push_back(std::move(body));
    }
    if (p.bodies.empty()) throw std::runtime_error("nothing of it lies in a hand");
}

// ----------------------------------------------------------------- drawing
namespace {
// The camera of a room `scale` units per model unit at `distance`.
Mat4 preview_view(float distance) { return turn_x(kPreviewPitch) * engine::translation(0, 0, -distance); }

// The panel's own 2D camera: the units above over a viewport as wide as the
// picture (whole units, so its pixels are the 2D layers' pixels).
struct FlatView {
    std::array<std::int32_t, 4> viewport{};
    Mat4 projection;
};
FlatView flat_view(float half_width) {
    FlatView v;
    const int half = std::max(320, int(half_width));
    v.viewport = {320 - half, 0, 2 * half, 480};
    v.projection(0, 0) = 1.0f / float(half);
    v.projection(1, 1) = 1.0f / 240.0f;
    return v;
}
void flat_state(RenderState& s, const FlatView& flat) {
    s.projection = flat.projection;
    s.view = Mat4{};
    s.viewport = flat.viewport;
    s.depth_test = false;
    s.depth_write = false;
    s.cull_enabled = false;
    s.lighting = false;
    s.fog = false;
}
} // namespace

// The model's items into the room: its camera, the lights, opaque first.
void WeaponPreview::place(std::vector<DrawItem>& items, const PanelAreas& areas, const PreviewLayout& layout) const {
    // (The viewport reaches past the room by the pad: a lens never cuts the
    // model at the room's edge.)
    const auto& room = areas.room;
    const float reach = areas.pad - 1;
    const int x0 = int(std::floor(room.left - reach + 320)), x1 = int(std::ceil(room.right + reach + 320));
    const int y0 = int(std::floor(240 - room.top - reach)), y1 = int(std::ceil(240 - room.bottom + reach));
    const float width = float(x1 - x0), height = float(y1 - y0), scale = layout.scale, distance = layout.distance;
    const float off_x = layout.shift_x + (room.left + room.right) * 0.5f - (float(x0 + x1) * 0.5f - 320);
    const float off_y = layout.shift_y + (room.top + room.bottom) * 0.5f - (240 - float(y0 + y1) * 0.5f);
    const float near_plane = distance * 0.4f, far_plane = distance * 2.0f;
    Mat4 projection;
    projection(0, 0) = 2 * scale * distance / width;
    projection(1, 1) = 2 * scale * distance / height;
    projection(2, 0) = -2 * off_x / width;
    projection(2, 1) = -2 * off_y / height;
    projection(2, 2) = -(far_plane + near_plane) / (far_plane - near_plane);
    projection(2, 3) = -1;
    projection(3, 2) = -2 * far_plane * near_plane / (far_plane - near_plane);
    projection(3, 3) = 0;
    for (auto& item : items) {
        auto& s = item.state;
        s.view = preview_view(distance);
        s.projection = projection;
        s.viewport = std::array<std::int32_t, 4>{x0, y0, x1 - x0, y1 - y0};
        s.fog = false;
        s.lights = {&lights_[0], &lights_[1], &lights_[2]};
        s.ambient = {1, 1, 1, 1};
    }
    std::stable_partition(items.begin(), items.end(), [](const DrawItem& item) { return !item.state.blend_enabled; });
}

// How the weapon alone stands largest in a room.
WeaponPreview::Shown WeaponPreview::stand_in(const std::vector<Body>& bodies, float width, float height) {
    const auto with = [&](std::vector<Standing> stands, bool may_lean = true) {
        std::vector<TurningBody> sizes;
        for (const auto& standing : stands) sizes.push_back(standing.size);
        return Shown{width, height, {}, layout_bodies(sizes, width, height, may_lean), std::move(stands)};
    };
    // As it lies in the hand; raised when that shows it much larger (a glove,
    // a gun in the narrow panel).
    std::vector<Standing> upright, raised;
    for (const auto& body : bodies) {
        upright.push_back(body.upright);
        raised.push_back(body.raised);
    }
    auto best = with(std::move(upright));
    if (const auto& first = bodies.front().upright.size; first.radius > first.half_height)
        if (auto other = with(std::move(raised)); other.layout.scale > best.layout.scale * 1.25f) best = std::move(other);
    // One weapon that its width keeps small (the narrow panel): without the
    // lean where that costs size, and tilted within its flat side: a hook or
    // a ring beside a handle turns in less room then. (There is hardly more
    // to win: the turn is as wide as the smallest circle around the weapon
    // seen from above. A search over all axes in steps of two degrees made
    // the ten weapons the narrow panel brings here at most 5 % larger, eight
    // of them less than 3 %.)
    if (bodies.size() == 1 && best.layout.height < 0.6f * height) {
        const auto& body = bodies.front();
        const Mat4 stand = best.stands.front().stand;
        const auto corners = outermost(body.points); // (these find the tilt, all of them decide the size)
        const auto tilted = [&](float angle, const std::vector<Vec3f>& points) {
            Standing standing;
            standing.stand = stand * turn_z(angle);
            standing.size = turning_body(points, standing.stand, standing.middle);
            if (body.moves) widen(standing.size, kBetweenMoments);
            return with({std::move(standing)}, false);
        };
        constexpr float kStep = 0.035f;
        int found = 0;
        float worth = tilted(0, corners).layout.scale * 1.04f;
        for (int i = -14; i <= 14; ++i)
            if (const float scale = tilted(kStep * float(i), corners).layout.scale; scale > worth) worth = scale, found = i;
        for (int i = found ? found - 1 : 0; i <= (found ? found + 1 : 0); ++i)
            if (auto other = tilted(kStep * float(i), body.points); other.layout.scale > best.layout.scale) best = std::move(other);
    }
    return best;
}

bool WeaponPreview::textures_missing(Package& p) const {
    if (p.waited >= kTextureWait || !textures_wait || !p.loaded.document) return false;
    if (!textures_wait(p.loaded.document.get())) {
        p.waited = kTextureWait; // (scanned once is scanned)
        return false;
    }
    ++p.waited;
    return true;
}

void WeaponPreview::alone_items(Package& weapon, const PanelAreas& areas, double turn_seconds, double seconds, std::vector<DrawItem>& out) const {
    const auto* known = weapon.shown_in(areas.room, "");
    if (!known) known = &weapon.shown.emplace_back(stand_in(weapon.bodies, areas.room.width(), areas.room.height()));
    const auto& shown = *known;
    const auto& layout = shown.layout;
    engine::TraversalContext context;
    context.cache = weapon.cache.get();
    context.time = std::int64_t(seconds * 1e9);
    context.output = &out;
    context.camera.view = preview_view(layout.distance);
    for (std::size_t i = 0; i < weapon.bodies.size(); ++i) {
        const auto& standing = shown.stands[i];
        const auto& at = layout.at[i];
        const Mat4 world = standing.stand * engine::translation(-standing.middle.x, -standing.middle.y, -standing.middle.z) *
                           turn_y(float(turn_seconds) * kPreviewTurn) * turn_z(-layout.lean) * engine::translation(at.x, at.y, at.z);
        for (Node* node : weapon.bodies[i].parts) engine::traverse(node, context, world, RenderState{}, context.time);
    }
    place(out, areas, layout);
}

namespace {
// A form's figure in its idle motion at `time`, drawn into `out`; `actor`
// takes the place of the actor its bones stand on.
void draw_figure(Node* root, engine::SceneCache& cache, engine::AnimationDatabase& motions, const std::string& clip, std::int64_t time,
                 engine::ActorPose& pose, Mat4& actor, std::vector<DrawItem>& out) {
    engine::MotionState motion;
    motion.clip = clip;
    std::vector<Mat4> locals;
    motions.set_looping(clip, true);
    if (!engine::evaluate_pose(motions, motion, time, pose, locals)) throw std::runtime_error("its idle motion cannot be read");
    engine::TraversalContext context;
    context.cache = &cache;
    context.time = time;
    context.output = &out;
    context.camera.view = preview_view(90.0f); // (the near level of detail)
    context.actor_pose = [&pose](const Node&, bool) -> const engine::ActorPose* { return &pose; };
    context.actor_hook = [&actor](const Node& node, const Mat4& model, engine::TraversalContext&) { actor = node.actor_matrix * model; };
    root->runtime_matrix = Mat4{};
    engine::traverse(root, context, Mat4{}, RenderState{}, time);
}

bool skinned(const DrawItem& item) { return item.palette && !item.palette->empty() && item.geometry->weight_count > 0; }

int bone_of(const engine::Skeleton& skeleton, std::string_view joint) {
    const auto found = std::find(skeleton.names.begin(), skeleton.names.end(), joint);
    return found == skeleton.names.end() ? -1 : int(found - skeleton.names.begin());
}
} // namespace

// The idle motion behind a weapon's label, once measured over its whole
// length; null while it is not (this picture has built something else
// already, or the next one measures the rest).
const WeaponPreview::Idle* WeaponPreview::idle(Package& form, const std::string& label) {
    auto& idle = form.idles[label];
    if (idle.bones.size() == kIdleMoments) return &idle;
    if (worked_) return nullptr;
    worked_ = "motion measured";
    auto& motions = *form.loaded.database;
    idle.clip = form.loaded.idle.at(label);
    const auto* clip = motions.clip(idle.clip);
    if (!clip) throw std::runtime_error("its idle motion cannot be read");
    auto& points = idle.points;
    std::vector<DrawItem> items;
    for (int left = kIdlePart; left > 0 && idle.bones.size() < kIdleMoments; --left) {
        const auto moment = double(idle.bones.size());
        engine::ActorPose pose;
        items.clear();
        const auto time = std::int64_t(double(clip->duration) * moment / double(kIdleMoments));
        draw_figure(form.root, *form.cache, motions, idle.clip, time, pose, idle.actor, items);
        for (const auto& item : items) {
            const auto& g = *item.geometry;
            auto [skin, fresh] = form.skin.try_emplace(&g);
            if (fresh) {
                check_texture(item);
                // By bone: a corner that several bones move lies between the
                // places each of them alone would take it to.
                skin->second.resize(skinned(item) ? 256 : 1);
                if (!skinned(item)) skin->second[0] = g.positions;
                else
                    for (std::size_t at = 0; at < g.weights.size() && at < g.blend_indices.size(); ++at)
                        if (g.weights[at] > 0 && at / g.weight_count < g.positions.size())
                            skin->second[g.blend_indices[at]].push_back(g.positions[at / g.weight_count]);
                for (auto& cloud : skin->second) cloud = outermost(cloud);
            }
            for (std::size_t bone = 0; bone < skin->second.size(); ++bone) {
                if (skin->second[bone].empty()) continue;
                const Mat4 to = skinned(item) && bone < item.palette->size() ? (*item.palette)[bone] * item.model : item.model;
                for (const auto& p : skin->second[bone]) add_point(points, engine::transform_point(p, to));
            }
        }
        idle.bones.push_back(std::move(pose.bone_world));
    }
    if (idle.bones.size() < kIdleMoments) return nullptr;
    if (points.empty()) throw std::runtime_error("it has no shape");
    points = outermost(points);
    ++built_;
    return &idle;
}

bool WeaponPreview::held_items(const engine::Engine& engine, const engine::ItemDevice& device, int player, Package& weapon, const PanelAreas& areas,
                               double turn_seconds, double seconds, std::vector<DrawItem>& out, bool& waiting) {
    const auto* sys = engine.get<engine::GameSystem>();
    const auto* database = engine.get<engine::DatabaseManager>();
    if (!sys || !database || player < 0 || player > 3) return false;
    const int species = sys->players[std::size_t(player)].stats.species;
    // (The extra form has no figure of its own on the disc, and its actor's
    // would be another Digimon: the weapon stands there alone.)
    const auto* info = species < engine::extra_forms::first ? form_by_species(species) : nullptr;
    // The weapon's own list of forms (SOUBI), and the form's idle motion for
    // its kind. (Level and skill do not matter: it is what it would look like.)
    const auto forms = std::uint32_t(database->number("weapon", device.record, "SOUBI").value_or(0));
    if (!info || species < 0 || species > 31 || !(forms & (1u << species))) return false;
    auto* form = package(info->model);
    if (!form) {
        waiting = true;
        return false;
    }
    if (form->failed || !form->loaded.idle.contains(weapon.label)) return false;
    if (textures_missing(*form)) waiting = true; // (measured below all the same)
    const auto& skeleton = form->loaded.database->skeleton();
    if (std::none_of(weapon.parts.begin(), weapon.parts.end(), [&](const auto& part) { return bone_of(skeleton, part.joint) >= 0; })) return false;
    at_work_ = form->name;
    const auto* idle = this->idle(*form, weapon.label);
    if (!idle) {
        waiting = true;
        return false;
    }
    if (waiting) return false;
    const auto time = std::int64_t(seconds * 1e9);
    engine::ActorPose pose;
    Mat4 actor;
    draw_figure(form->root, *form->cache, *form->loaded.database, idle->clip, time, pose, actor, out);
    // The parts stand on their bones, as WEAPON GENERATE hangs a player's,
    // but are drawn by themselves: nothing of the weapon stays in the form.
    at_work_ = weapon.name;
    engine::TraversalContext context;
    context.cache = weapon.cache.get();
    context.time = time;
    context.output = &out;
    context.camera.view = preview_view(90.0f);
    for (const auto& part : weapon.parts)
        if (const int bone = bone_of(skeleton, part.joint); bone >= 0)
            engine::traverse(part.node, context, pose.bone_world.at(std::size_t(bone)) * actor, RenderState{}, time);
    const auto* held = weapon.shown_in(areas.room, form->name);
    if (!held) {
        // The room of the figure with the weapon, over the whole idle motion.
        std::vector<Vec3f> points = idle->points;
        for (const auto& bones : idle->bones)
            for (const auto& part : weapon.parts)
                if (const int bone = bone_of(skeleton, part.joint); bone >= 0) {
                    const Mat4 to = bones.at(std::size_t(bone)) * idle->actor;
                    for (const auto& p : part.points) add_point(points, engine::transform_point(p, to));
                }
        Standing figure;
        figure.size = turning_body(points, figure.stand, figure.middle);
        widen(figure.size, kBetweenMoments);
        held = &weapon.shown.emplace_back(Shown{areas.room.width(), areas.room.height(), form->name,
                                                layout_bodies({figure.size}, areas.room.width(), areas.room.height(), false), {figure}});
    }
    const auto& middle = held->stands.front().middle;
    const Mat4 world = engine::translation(-middle.x, -middle.y, -middle.z) * turn_y(float(turn_seconds) * kPreviewTurn - 0.35f);
    for (auto& item : out) item.model = item.model * world;
    place(out, areas, held->layout);
    return true;
}

void WeaponPreview::model_items(const engine::Engine& engine, WeaponLook look, const std::string& name, const PanelAreas& areas, double seconds,
                                std::vector<DrawItem>& out) {
    std::string failure;
    at_work_ = name;
    try {
        auto* weapon = package(name);
        if (!weapon || weapon->failed) return;
        if (turning_ != name) turn_start_ = seconds; // (until it is shown)
        const double turned = seconds - turn_start_;
        bool waiting = textures_missing(*weapon);
        if (look == WeaponLook::held && held_items(engine, *kept_->weapon, kept_->player, *weapon, areas, turned, seconds, out, waiting)) return;
        out.clear();
        if (!waiting) alone_items(*weapon, areas, turned, seconds, out);
        return;
    } catch (const std::exception& error) {
        failure = error.what();
    } catch (...) {
        failure = "unknown failure";
    }
    // Damaged: never again while the window is open.
    out.clear();
    ++failures_;
    if (const auto found = packages_.find(at_work_); found != packages_.end()) found->second->failed = true;
    std::fprintf(stderr, "weapon preview: %s: %s\n", at_work_.c_str(), failure.c_str());
}

// ------------------------------------------------------------------ the row

// The four answers of SubWindowManager::weapon_row. "Not settled" repeats what
// stands there, at the answer's place, and opens nothing: the list's lines
// still show the row before in those steps too.
void WeaponPreview::follow(const std::optional<Row>& row) {
    if (!row || (kept_ && kept_->player != row->player)) kept_.reset();
    if (!row) return;
    const auto beside_list = [](PanelPlace place) { return place == PanelPlace::list || place == PanelPlace::menu; };
    if (row->place != place_ && !(beside_list(row->place) && beside_list(place_))) {
        // Another place: the panel opens there anew, it never slides. (For
        // the item menu it only gets lower, in one picture.)
        open_ = 0;
        kept_.reset();
    }
    place_ = row->place;
    if (row->settled) kept_ = Kept{row->player, row->weapon};
}

// The weapon table's MODEL and NAME by record, read once per stage: a lookup
// of one cell walks the whole table. (Empty while a stage's tables are not
// there: read again then, or its weapons would stay empty for the stage.)
void WeaponPreview::read_table(const engine::Engine& engine) {
    const auto* snapshot = engine.stage_snapshot();
    const std::uint64_t serial = snapshot ? snapshot->serial : 0;
    if (!table_.models.empty() && table_.serial == serial && table_.stage == engine.stage_name()) return;
    table_ = {};
    const auto* database = engine.get<engine::DatabaseManager>();
    if (!database) return;
    const auto models = database->texts("weapon", "MODEL");
    if (std::all_of(models.begin(), models.end(), [](std::string_view model) { return model.empty(); })) return;
    for (const auto name : database->texts("weapon", "NAME")) table_.names.push_back(engine::decode_game_text(name));
    table_.models.assign(models.begin(), models.end()); // (own copies: the views go with the stage's table)
    table_.stage = engine.stage_name();
    table_.serial = serial;
}

const std::string& WeaponPreview::model_of(int record) const {
    static const std::string none;
    return record >= 0 && std::size_t(record) < table_.models.size() ? table_.models[std::size_t(record)] : none;
}

void WeaponPreview::take_loaded(const engine::Engine& engine) {
    std::lock_guard lock(loader_->mutex);
    if (!loader_->resources) loader_->resources = std::make_unique<const MountedResources>(engine.resources());
    for (auto& [name, loaded] : loader_->done) {
        if (packages_.contains(name)) continue;
        auto entry = std::make_unique<Package>();
        entry->name = name;
        entry->loaded = std::move(loaded);
        entry->used = pass_;
        if (trace_) std::printf("weapon preview: %s loaded in %.2f ms\n", name.c_str(), entry->loaded.milliseconds);
        packages_.emplace(name, std::move(entry));
    }
    loader_->done.clear();
}

// Wanted: this row's package, the player's form, then the neighbours',
// outwards. What is wanted is never dropped for the limit.
void WeaponPreview::load_ahead(const engine::Engine& engine, const Row& row, WeaponLook look) {
    std::vector<std::string> wanted;
    const auto want = [&](std::string_view name) {
        if (name.empty() || wanted.size() >= kMaxWeapons - 2 || std::find(wanted.begin(), wanted.end(), name) != wanted.end()) return;
        if (const auto found = packages_.find(name); found != packages_.end()) found->second->used = pass_;
        wanted.emplace_back(name);
    };
    if (row.weapon) want(model_of(row.weapon->record));
    if (look == WeaponLook::held)
        if (const auto* sys = engine.get<engine::GameSystem>(); sys && row.player >= 0 && row.player < 4)
            if (const int species = sys->players[std::size_t(row.player)].stats.species; species < engine::extra_forms::first)
                if (const auto* form = form_by_species(species)) want(form->model);
    for (const int record : row.around) want(model_of(record));
    std::erase_if(wanted, [&](const std::string& name) { return packages_.contains(name); });
    loader_->want(std::move(wanted));
    while (packages_.size() > kMaxWeapons) {
        const auto oldest = std::min_element(packages_.begin(), packages_.end(), [](const auto& a, const auto& b) { return a.second->used < b.second->used; });
        if (oldest->second->used >= pass_) break;
        drop(std::string(oldest->first));
    }
}

// ----------------------------------------------------------------- the panel

// The name, laid out here and not taken from the row: the row may carry marks
// or a count, stands in another text layer at the sockets, and on the item
// menu's pages there is none.
bool WeaponPreview::caption(const engine::Engine& engine, const DrawItem& style, const PanelAreas& areas, DrawItem& out) {
    if (!areas.name_lines || !kept_ || !kept_->weapon) return false;
    const int record = kept_->weapon->record;
    const auto* text = engine.get<engine::TextCtlManager>();
    const auto* font = text ? text->font("MINIMUM") : nullptr; // (the lists' own)
    if (!font || !font->binding || record < 0 || std::size_t(record) >= table_.names.size()) return false;
    const Name key{record, font, font->binding.get(), engine.display_text(), areas.name};
    if (!name_ || !(key == name_key_)) {
        const auto shown = shown_weapon_name(engine, *font, table_.names[std::size_t(record)]);
        auto line = engine::layout_text(*font, shown.text, 0, 0.0f, shown.x_scale);
        for (auto& p : line.positions) p = p * kTextSize;
        std::vector<bool> spaces; // (one quad for every glyph with a size)
        for (const char16_t c : shown.text)
            if (const auto glyph = font->glyphs.find(std::uint32_t(c)); glyph != font->glyphs.end() && glyph->second.width > 0 && glyph->second.height > 0)
                spaces.push_back(c == u' ' || c == u'\u3000');
        name_ = std::make_unique<GeometryData>(wrap_line(line, spaces, areas.name, kLineHeight, areas.name_lines));
        name_key_ = key;
    }
    if (name_->positions.empty()) return false;
    const Vec3f colour = engine::device_color(*kept_->weapon);
    out = style;
    out.geometry = name_.get();
    out.palette.reset();
    out.model = Mat4{};
    auto& s = out.state;
    s.texture = font->binding.get();
    s.texture_enabled = true;
    s.texture_forced = false;
    s.texture_matrix.reset();
    s.texcoord_source = 0;
    s.vertex_blend = false;
    s.color = {colour.x, colour.y, colour.z, kTextAlpha};
    return true;
}

const std::vector<DrawItem>& WeaponPreview::add(const engine::Engine& engine, const std::vector<DrawItem>& in, double seconds, float half_width,
                                                WeaponLook look) {
    try {
        return add_panel(engine, in, seconds, half_width, look);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "weapon preview: %s\n", error.what());
    } catch (...) {
        std::fprintf(stderr, "weapon preview: unknown failure\n");
    }
    broken_ = true;
    ++failures_;
    shown_.clear();
    return in;
}

const std::vector<DrawItem>& WeaponPreview::add_panel(const engine::Engine& engine, const std::vector<DrawItem>& in, double seconds,
                                                      float half_width, WeaponLook look) {
    const auto started = std::chrono::steady_clock::now();
    const auto spent = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count(); };
    const auto* windows = look == WeaponLook::off ? nullptr : engine.get<engine::SubWindowManager>();
    const int view = engine.view_slot();
    const auto row = windows ? windows->weapon_row(engine, view) : std::nullopt;
    const double passed = std::clamp(seconds - last_seconds_, 0.0, 0.1);
    last_seconds_ = seconds;
    follow(row);
    const bool opens = kept_ && open_ <= 0;
    // Another look acts in this very picture: F1 holds the game's time while
    // it is open, so beside its menu nothing would open or close.
    const bool changed = look_ && *look_ != look;
    look_ = look;
    if (changed) open_ = kept_ ? 1 : 0;
    else open_ = kept_ ? std::min(open_ + passed / kOpenSeconds, 1.0) : std::max(open_ - passed / kCloseSeconds, 0.0);
    if (!kept_ && open_ <= 0) {
        shown_.clear();
        turning_.clear();
        // The packages stay as long as this member's window does: from a
        // socket to its list and back nothing loads twice. (Not
        // window_open(): that is true for another member's window too.)
        const bool window = windows && (windows->shared_window_open() || windows->own_window_open(view));
        if (!window && in_use_) {
            const std::size_t count = packages_.size();
            drop_all();
            in_use_ = broken_ = false;
            failures_ = 0;
            if (trace_)
                std::printf("weapon preview: closed in %.3f ms (%zu packages); %d pictures, %.3f ms on average, %.3f ms at most\n", spent(), count,
                            cost_count_, cost_count_ ? cost_sum_ / cost_count_ : 0.0, cost_max_);
            cost_sum_ = cost_max_ = 0;
            cost_count_ = 0;
        }
        return in;
    }
    in_use_ = true;
    if (broken_) return in;
    worked_ = nullptr;
    ++pass_;
    take_loaded(engine);
    if (row && row->settled) {
        read_table(engine);
        load_ahead(engine, *row, look);
    }
    const std::string weapon_name = kept_ && kept_->weapon ? model_of(kept_->weapon->record) : std::string();

    // The window's style: the title box in this very picture; the panel goes
    // right behind it and the prices.
    const DrawItem* style = nullptr;
    std::size_t place_at = 0;
    for (std::size_t i = 0; i < in.size(); ++i) {
        const auto& item = in[i];
        if (!item.node || !item.geometry) continue;
        const bool title = item.node->name == "polySurfaceShape202";
        if (title) style = &item;
        if (title || item.node->name == "polySurfaceShape312") place_at = i + 1;
    }
    if (!style) {
        shown_.clear();
        return in;
    }

    const PanelRect full = weapon_panel(half_width, place_);
    const PanelAreas areas = panel_areas(full);
    const FlatView flat = flat_view(half_width);
    PanelRect rect = full;
    const float ease = float(open_ * (2 - open_));
    const float centre = (full.top + full.bottom) * 0.5f, half = std::max(12.0f, full.height() * 0.5f * ease);
    rect.top = centre + half;
    rect.bottom = centre - half;
    std::vector<DrawItem> panel;
    {
        const std::array<float, 5> key{rect.left, rect.bottom, rect.right, rect.top, float(style->geometry->serial.value)};
        if (!window_ || key != window_key_) {
            window_ = std::make_unique<GeometryData>(stretch_window(*style->geometry, rect));
            window_key_ = key;
        }
        DrawItem item = *style;
        item.geometry = window_.get();
        item.model = Mat4{};
        item.palette.reset();
        flat_state(item.state, flat);
        panel.push_back(std::move(item));
    }

    // The model and the name, once the panel stands open. Neither waits for
    // the other: the name is there with the row, and it stays when there is
    // no model to show.
    std::string now_shown;
    const bool opened = open_ >= 1;
    std::vector<DrawItem> model;
    if (!weapon_name.empty()) model_items(engine, look, weapon_name, areas, seconds, model); // (built while the panel still opens)
    if (opened && !model.empty()) {
        now_shown = weapon_name;
        // The depth behind the model: the far plane (the scene and the
        // windows left theirs), and again after it, so nothing later in
        // the picture meets the model's.
        const auto& inside = areas.inside;
        const std::array<float, 5> key{inside.left, inside.bottom, inside.right, inside.top, 0};
        if (!mask_ || key != mask_key_) {
            mask_ = std::make_unique<GeometryData>();
            mask_->positions = {{inside.left, inside.top, 1}, {inside.right, inside.top, 1}, {inside.right, inside.bottom, 1}, {inside.left, inside.bottom, 1}};
            mask_->indices = {0, 2, 1, 0, 3, 2};
            mask_->valid = true;
            mask_key_ = key;
        }
        DrawItem mask;
        mask.geometry = mask_.get();
        mask.node = style->node;
        flat_state(mask.state, flat);
        mask.state.depth_test = mask.state.depth_write = true;
        mask.state.depth_func = 7; // ALWAYS
        mask.state.color_write = false;
        mask.state.alpha_test = false;
        panel.push_back(mask);
        for (auto& item : model) item.node = item.node ? item.node : style->node;
        panel.insert(panel.end(), std::make_move_iterator(model.begin()), std::make_move_iterator(model.end()));
        panel.push_back(mask);
    }
    if (DrawItem name; opened && caption(engine, *style, areas, name)) {
        flat_state(name.state, flat);
        panel.push_back(std::move(name));
    }
    const bool other = !now_shown.empty() && now_shown != turning_;
    if (!now_shown.empty()) turning_ = now_shown;
    shown_ = std::move(now_shown);
    list_.clear();
    list_.reserve(in.size() + panel.size());
    list_.insert(list_.end(), in.begin(), in.begin() + std::ptrdiff_t(place_at));
    list_.insert(list_.end(), std::make_move_iterator(panel.begin()), std::make_move_iterator(panel.end()));
    list_.insert(list_.end(), in.begin() + std::ptrdiff_t(place_at), in.end());
    if (trace_) trace(engine, opens ? "opens" : !kept_ ? "closes" : worked_ ? worked_ : other ? "other weapon" : "stands", spent());
    return list_;
}

void WeaponPreview::trace(const engine::Engine& engine, const char* what, double milliseconds) {
    static constexpr const char* places[] = {"prices", "list", "menu", "sockets"};
    cost_sum_ += milliseconds;
    cost_max_ = std::max(cost_max_, milliseconds);
    ++cost_count_;
    std::string state = places[std::size_t(place_)];
    if (kept_ && kept_->weapon) state += " weapon " + std::to_string(kept_->weapon->record) + " +" + std::to_string(kept_->weapon->value);
    else state += kept_ ? " no weapon" : " nothing";
    state += " " + (shown_.empty() ? "-" : shown_);
    // (Every change, and every picture that takes long.)
    if (state == traced_ && milliseconds < 1) return;
    traced_ = state;
    std::printf("weapon preview: frame %llu %s (%s, %.3f ms, %zu packages kept)\n", static_cast<unsigned long long>(engine.frame()), state.c_str(),
                what, milliseconds, packages_.size());
}

} // namespace dw4::game
