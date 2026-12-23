#include "team_arrows.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>

namespace dw4::game {
namespace {

// How strongly a point behind the camera pulls its mark down, as a share of
// the picture's half height per unit behind it. 0 would let a member who
// walks round a level camera change from the right edge to the left one in a
// single picture; the game's own camera looks down, there his place on the
// floor already lies below the picture.
constexpr float kBehindDown = 0.5f;
// Between a mark and any other box (also keeps rounding from touching it).
constexpr float kGap = 2.0f;
// How far a side of the picture without a free place moves in, at most, as a
// share of the marks' room: the open panels take 38 % from below, the
// largest map about half of a side.
constexpr float kMoveInX = 0.30f, kMoveInY = 0.50f;
// What the distance from the place of the last picture counts beside the
// way from the wanted place, when a mark has to choose a free one.
constexpr float kKeepPlace = 0.25f;
// What a place before a box (off the border) counts beside its depth, as a
// share of the way once around: a mark slides past a short box, but it
// stands under a boss's bar in the middle of the upper edge instead of
// going far to its side.
constexpr float kBeforeBox = 0.05f;
// A group is four members, one of them this machine's.
constexpr std::size_t kMostMarks = 3;
// A new mark comes in over this many seconds.
constexpr double kComeIn = 0.15;

struct Point {
    float x{}, y{};
};

float middle_x(const HudBox& box) { return (box.left + box.right) * 0.5f; }
float middle_y(const HudBox& box) { return (box.top + box.bottom) * 0.5f; }

HudBox around(Point p, std::array<float, 2> size) {
    return {p.x - size[0] * 0.5f, p.y - size[1] * 0.5f, p.x + size[0] * 0.5f, p.y + size[1] * 0.5f};
}

// The middles a mark of `size` may not take because of `box` (its inside).
HudBox kept_off(const HudBox& box, std::array<float, 2> size) {
    const float w = size[0] * 0.5f + kGap, h = size[1] * 0.5f + kGap;
    return {box.left - w, box.top - h, box.right + w, box.bottom + h};
}

bool blocked(Point p, std::span<const HudBox> off) {
    return std::any_of(off.begin(), off.end(),
                       [&](const HudBox& b) { return p.x > b.left && p.x < b.right && p.y > b.top && p.y < b.bottom; });
}

enum class Side : std::uint8_t { top, right, bottom, left };
constexpr Side kSides[] = {Side::top, Side::right, Side::bottom, Side::left};

// The way round `room` from its upper left corner, clockwise.
float way(const HudBox& room, Side side, Point p) {
    const float w = room.width(), h = room.height();
    switch (side) {
    case Side::top: return p.x - room.left;
    case Side::right: return w + (p.y - room.top);
    case Side::bottom: return w + h + (room.right - p.x);
    default: return 2 * w + h + (room.bottom - p.y);
    }
}
float way_between(float a, float b, float round) {
    const float d = std::fabs(a - b);
    return std::min(d, std::max(0.0f, round - d));
}

// The places on one side of `room` where a blocked stretch can end: every
// box's edges on that line.
template <class Visit>
void side_places(const HudBox& room, Side side, std::span<const HudBox> off, const Visit& visit) {
    for (const auto& b : off) {
        if (side == Side::top || side == Side::bottom) {
            const float y = side == Side::top ? room.top : room.bottom;
            for (const float x : {b.left, b.right})
                if (x >= room.left && x <= room.right) visit(Point{x, y});
        } else {
            const float x = side == Side::left ? room.left : room.right;
            for (const float y : {b.top, b.bottom})
                if (y >= room.top && y <= room.bottom) visit(Point{x, y});
        }
    }
}

bool side_has_room(const HudBox& room, Side side, std::span<const HudBox> off) {
    const Point from{side == Side::right ? room.right : room.left, side == Side::bottom ? room.bottom : room.top};
    const Point to{side == Side::left ? room.left : room.right, side == Side::top ? room.top : room.bottom};
    if (!blocked(from, off) || !blocked(to, off)) return true;
    bool free = false;
    side_places(room, side, off, [&](Point p) { free = free || !blocked(p, off); });
    return free;
}

// Moves a side of `room` in to the first line that has a free place; it
// stays where it is when there is none within `most`.
void move_in(HudBox& room, Side side, std::span<const HudBox> off, float most) {
    HudBox tried = room;
    float& line = side == Side::top ? tried.top : side == Side::bottom ? tried.bottom : side == Side::left ? tried.left : tried.right;
    const float start = line;
    const bool grows = side == Side::top || side == Side::left; // (inwards is a larger coordinate)
    for (std::size_t pass = 0; pass <= off.size(); ++pass) {
        if (side_has_room(tried, side, off)) {
            room = tried;
            return;
        }
        // The next line on which one of the boxes across this one ends.
        float next = grows ? std::numeric_limits<float>::infinity() : -std::numeric_limits<float>::infinity();
        for (const auto& b : off) {
            const float low = side == Side::top || side == Side::bottom ? b.top : b.left;
            const float high = side == Side::top || side == Side::bottom ? b.bottom : b.right;
            if (!(line > low && line < high)) continue;
            next = grows ? std::min(next, high) : std::max(next, low);
        }
        if (!std::isfinite(next) || std::fabs(next - start) > most) return;
        line = next;
    }
}

// From the border point `p` straight in to the first free place, nullopt
// without one within `most`.
std::optional<Point> before_box(Point p, Side side, std::span<const HudBox> off, float most) {
    const Point start = p;
    for (std::size_t pass = 0; pass <= off.size(); ++pass) {
        const auto in_way = std::find_if(off.begin(), off.end(), [&](const HudBox& b) { return blocked(p, {&b, 1}); });
        if (in_way == off.end()) return p;
        switch (side) {
        case Side::top: p.y = in_way->bottom; break;
        case Side::bottom: p.y = in_way->top; break;
        case Side::left: p.x = in_way->right; break;
        default: p.x = in_way->left; break;
        }
        if (std::fabs(p.x - start.x) + std::fabs(p.y - start.y) > most) return std::nullopt;
    }
    return std::nullopt;
}

// The side of `room` its border point `p` is on.
Side side_of(const HudBox& room, Point p) {
    const float d[] = {std::fabs(p.y - room.top), std::fabs(room.right - p.x), std::fabs(room.bottom - p.y), std::fabs(p.x - room.left)};
    return kSides[std::min_element(std::begin(d), std::end(d)) - std::begin(d)];
}

// A mark's free place at the edge, nullopt without one.
std::optional<Point> edge_place(const EdgeMarker& at, const HudBox& picture, std::span<const HudBox> taken, std::span<const HudBox> marks,
                                std::array<float, 2> size, const std::optional<std::array<float, 2>>& last) {
    HudBox room{picture.left + size[0] * 0.5f, picture.top + size[1] * 0.5f, picture.right - size[0] * 0.5f, picture.bottom - size[1] * 0.5f};
    if (room.right < room.left || room.bottom < room.top) return std::nullopt; // (a mark larger than the picture)
    std::vector<HudBox> off;
    off.reserve(taken.size() + marks.size());
    for (const auto& box : taken)
        if (!box.empty()) off.push_back(kept_off(box, size));
    const float most_x = room.width() * kMoveInX, most_y = room.height() * kMoveInY;
    for (const Side side : {Side::bottom, Side::top, Side::left, Side::right})
        move_in(room, side, off, side == Side::top || side == Side::bottom ? most_y : most_x);
    for (const auto& box : marks) off.push_back(kept_off(box, size));

    Point wanted{std::clamp(at.x, room.left, room.right), std::clamp(at.y, room.top, room.bottom)};
    if (wanted.x > room.left && wanted.x < room.right && wanted.y > room.top && wanted.y < room.bottom) {
        // (Inside: on along the arrow to the border.)
        float t = std::numeric_limits<float>::infinity();
        if (at.dx > 0) t = std::min(t, (room.right - wanted.x) / at.dx);
        if (at.dx < 0) t = std::min(t, (room.left - wanted.x) / at.dx);
        if (at.dy > 0) t = std::min(t, (room.bottom - wanted.y) / at.dy);
        if (at.dy < 0) t = std::min(t, (room.top - wanted.y) / at.dy);
        if (!std::isfinite(t)) t = 0;
        wanted = {std::clamp(wanted.x + at.dx * t, room.left, room.right), std::clamp(wanted.y + at.dy * t, room.top, room.bottom)};
    }
    if (!blocked(wanted, off)) return wanted;

    const float round = 2 * (room.width() + room.height());
    const Side own = side_of(room, wanted);
    const float from = way(room, own, wanted);
    std::optional<Point> best;
    float best_cost = std::numeric_limits<float>::infinity();
    const auto offer = [&](Point p, float cost) {
        if (last) cost += kKeepPlace * std::hypot(p.x - (*last)[0], p.y - (*last)[1]);
        if (cost >= best_cost || blocked(p, off)) return;
        best = p;
        best_cost = cost;
    };
    for (const Side side : kSides)
        side_places(room, side, off, [&](Point p) {
            if (const float slide = way_between(from, way(room, side, p), round); slide <= round * kMarkSlide) offer(p, slide);
        });
    if (const auto p = before_box(wanted, own, off, own == Side::top || own == Side::bottom ? most_y : most_x))
        offer(*p, round * kBeforeBox + std::fabs(p->x - wanted.x) + std::fabs(p->y - wanted.y));
    return best;
}

// A mark's free place inside the picture: its own, else beside the box it
// would cover.
std::optional<Point> inner_place(const EdgeMarker& at, const HudBox& picture, std::span<const HudBox> taken, std::span<const HudBox> marks,
                                 std::array<float, 2> size) {
    const HudBox room{picture.left + size[0] * 0.5f, picture.top + size[1] * 0.5f, picture.right - size[0] * 0.5f,
                      picture.bottom - size[1] * 0.5f};
    if (room.right < room.left || room.bottom < room.top) return std::nullopt;
    std::vector<HudBox> off;
    off.reserve(taken.size() + marks.size());
    for (const auto& box : taken)
        if (!box.empty()) off.push_back(kept_off(box, size));
    for (const auto& box : marks) off.push_back(kept_off(box, size));
    const Point wanted{std::clamp(at.x, room.left, room.right), std::clamp(at.y, room.top, room.bottom)};
    if (!blocked(wanted, off)) return wanted;
    std::optional<Point> best;
    float best_way = size[1] * 2;
    const auto visit = [&](Point p) {
        const float far = std::hypot(p.x - wanted.x, p.y - wanted.y);
        if (far > best_way || p.x < room.left || p.x > room.right || p.y < room.top || p.y > room.bottom || blocked(p, off)) return;
        best = p;
        best_way = far;
    };
    for (const auto& b : off) {
        visit({wanted.x, b.top});
        visit({wanted.x, b.bottom});
        visit({b.left, wanted.y});
        visit({b.right, wanted.y});
    }
    return best;
}

} // namespace

EdgeMarker edge_marker(const engine::Vec3f& p, const LabelView& view, const HudBox& area, bool was_outside) {
    // The projection of project_label (overhead_labels.cpp), kept in clip
    // space: there a point behind the camera has a direction as well.
    const engine::Mat4 vp = view.camera.view * view.camera.projection;
    const float x = (p.x * vp(0, 0) + p.y * vp(1, 0) + p.z * vp(2, 0) + vp(3, 0)) * view.widen;
    const float y = p.x * vp(0, 1) + p.y * vp(1, 1) + p.z * vp(2, 1) + vp(3, 1);
    const float w = p.x * vp(0, 3) + p.y * vp(1, 3) + p.z * vp(2, 3) + vp(3, 3);
    const float scale_x = std::max(view.scale_x, 1e-3f), scale_y = std::max(view.scale_y, 1e-3f);
    const float half_w = view.wide_width * 0.5f / scale_x, half_h = view.wide_height * 0.5f / scale_y;
    const float centre_x = view.wide_x / scale_x + half_w, centre_y = (view.window_height - view.wide_y) / scale_y - half_h;

    EdgeMarker out;
    out.distance = engine::length(p - camera_eye(view.camera.view));
    const float limit = (was_outside ? 1.0f - 2.0f * kEdgeBorder : 1.0f) * w;
    if (w > 1e-4f && std::fabs(x) <= limit && std::fabs(y) <= limit) {
        out.x = centre_x + x / w * half_w;
        out.y = centre_y - y / w * half_h;
        return out;
    }
    out.outside = true;
    // From the area's middle to the point on the screen, times w: the same
    // direction without the division, so nothing leaps where w goes through 0.
    const float ahead = std::max(w, 0.0f), behind = std::max(-w, 0.0f);
    out.dx = (centre_x - middle_x(area)) * ahead + x * half_w;
    out.dy = (centre_y - middle_y(area)) * ahead - y * half_h + behind * kBehindDown * half_h;
    const float length = std::hypot(out.dx, out.dy);
    if (std::isfinite(length) && length > 1e-6f) {
        out.dx /= length;
        out.dy /= length;
    } else {
        out.dx = 0.0f; // (at the camera itself)
        out.dy = 1.0f;
    }
    float t = std::numeric_limits<float>::infinity();
    if (std::fabs(out.dx) > 1e-6f) t = std::min(t, area.width() * 0.5f / std::fabs(out.dx));
    if (std::fabs(out.dy) > 1e-6f) t = std::min(t, area.height() * 0.5f / std::fabs(out.dy));
    if (!std::isfinite(t)) t = 0.0f;
    out.x = middle_x(area) + out.dx * t;
    out.y = middle_y(area) + out.dy * t;
    return out;
}

HudBox mark_area(const HudBox& picture, std::span<const HudBox> taken) {
    HudBox area = picture;
    for (const auto& box : taken) {
        if (box.empty() || box.left > picture.left + 1.0f || box.right < picture.right - 1.0f) continue;
        if (box.bottom >= picture.bottom - 1.0f) area.bottom = std::min(area.bottom, box.top);
        else if (box.top <= picture.top + 1.0f) area.top = std::max(area.top, box.bottom);
    }
    return area.height() < picture.height() * 0.25f ? picture : area;
}

bool mark_shows(const EdgeMarker& at, bool was_shown) { return at.outside || at.distance >= (was_shown ? kFarMarkEnd : kFarMark); }

std::vector<TeamMark> team_marks(std::span<const OverheadLabel> labels, int own_slot, int picture_slot, bool lobby) {
    std::vector<TeamMark> marks;
    for (const auto& label : labels) {
        if (marks.size() >= kMostMarks) break;
        // (A figure with a window open has no tag and no mark, also while it
        // stands here for its AFK mark alone.)
        if (label.own || label.mark_only) continue;
        if (lobby) {
            // (The lobby is this member's own; the others are figures in it.)
            if (label.slot >= 0 || !(label.relation & 2)) continue;
        } else if (label.slot < 0 || label.slot == own_slot || label.slot == picture_slot) {
            continue;
        }
        if (!label.capsule) {
            // Defeated: the way to him is his capsule's label, which follows
            // when the body has gone.
            if (label.hp <= 0) continue;
            if (label.slot >= 0 &&
                std::any_of(labels.begin(), labels.end(), [&](const OverheadLabel& o) { return o.capsule && o.slot == label.slot; }))
                continue;
        }
        TeamMark mark;
        mark.key = label.key;
        mark.slot = label.slot;
        mark.name = label.name;
        mark.name_colour = label_name_colour(label);
        mark.hp = label.capsule ? 0 : label.hp;
        mark.max_hp = label.max_hp;
        mark.defeated = label.capsule;
        mark.at = label.head;
        marks.push_back(std::move(mark));
    }
    return marks;
}

std::vector<PlacedMark> place_marks(std::span<const TeamMark> marks, std::span<const EdgeMarker> at, const HudBox& picture,
                                    std::span<const HudBox> taken, std::array<float, 2> full, std::array<float, 2> arrow,
                                    std::span<const std::optional<std::array<float, 2>>> last) {
    const std::size_t count = std::min(marks.size(), at.size());
    std::vector<PlacedMark> out(count);
    std::vector<std::size_t> order(count);
    std::iota(order.begin(), order.end(), std::size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return at[a].distance < at[b].distance; });
    std::vector<HudBox> placed;
    for (const std::size_t i : order) {
        auto& mark = out[i];
        mark.mark = i;
        mark.at = at[i];
        const std::array<float, 2> whole{marks[i].width > 0 ? marks[i].width : full[0], full[1]};
        const auto before = i < last.size() ? last[i] : std::nullopt;
        for (const MarkSize size : {MarkSize::full, MarkSize::arrow}) {
            if (size == MarkSize::arrow && !at[i].outside) break; // (inside there is no arrow)
            const auto extent = size == MarkSize::full ? whole : arrow;
            const auto place = at[i].outside ? edge_place(at[i], picture, taken, placed, extent, before)
                                             : inner_place(at[i], picture, taken, placed, extent);
            if (!place) continue;
            mark.size = size;
            mark.at.x = place->x;
            mark.at.y = place->y;
            mark.box = around(*place, extent);
            placed.push_back(mark.box);
            break;
        }
    }
    return out;
}

TeamArrows::Placing TeamArrows::place(const Input& input, const Sizes& sizes) {
    Placing out;
    std::vector<Shown> before;
    before.swap(shown_);
    if (!input.view || input.picture.empty()) return out;
    const HudBox area = mark_area(input.picture, input.taken);
    std::vector<EdgeMarker> at;
    std::vector<std::optional<std::array<float, 2>>> last;
    std::vector<double> since;
    for (auto& mark : team_marks(input.labels, input.own_slot, input.picture_slot, input.lobby)) {
        const auto old = std::find_if(before.begin(), before.end(), [&](const Shown& s) { return s.key == mark.key; });
        const bool known = old != before.end();
        auto place = edge_marker(mark.at, *input.view, area, known && old->at.outside);
        if (!mark_shows(place, known)) continue;
        if (!place.outside) place.y -= sizes.lift;
        if (sizes.width) mark.width = sizes.width(mark);
        const bool stood = known && old->size != MarkSize::none;
        last.push_back(stood ? std::optional(std::array<float, 2>{old->at.x, old->at.y}) : std::nullopt);
        since.push_back(stood ? std::min(old->since, input.now) : input.now);
        at.push_back(place);
        out.marks.push_back(std::move(mark));
    }
    out.placed = place_marks(out.marks, at, input.picture, input.taken, {0.0f, sizes.height}, sizes.arrow, last);
    for (const auto& placed : out.placed) {
        const auto& mark = out.marks[placed.mark];
        out.alpha.push_back(float(std::clamp((input.now - since[placed.mark]) / kComeIn, 0.0, 1.0)));
        shown_.push_back({mark.key, mark.slot, mark.defeated, placed.at, placed.size, placed.box, since[placed.mark]});
    }
    return out;
}

bool TeamArrows::marks(std::uint64_t key) const {
    return std::any_of(shown_.begin(), shown_.end(), [&](const Shown& s) { return s.key == key && s.size != MarkSize::none; });
}

std::vector<OverheadLabel> TeamArrows::unmarked(std::span<const OverheadLabel> labels) const {
    std::vector<OverheadLabel> out;
    out.reserve(labels.size());
    for (const auto& label : labels)
        if (!marks(label.key)) out.push_back(label);
    return out;
}

std::string TeamArrows::trace() const {
    std::string out;
    for (const auto& s : shown_) {
        static constexpr const char* kSizeNames[] = {"full", "arrow", "none"};
        char text[192];
        std::snprintf(text, sizeof text, "%sslot=%d%s %s %s (%.0f, %.0f)-(%.0f, %.0f) to (%.2f, %.2f) distance %.0f", out.empty() ? "" : "; ",
                      s.slot, s.defeated ? " defeated" : "", s.at.outside ? "edge" : "inside", kSizeNames[std::size_t(s.size)], s.box.left,
                      s.box.top, s.box.right, s.box.bottom, s.at.dx, s.at.dy, s.at.distance);
        out += text;
    }
    return out.empty() ? "none" : out;
}

} // namespace dw4::game
