#include "turning_figure.hpp"

#include "dw4/igb_document.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace dw4::game {

using engine::DrawItem;
using engine::GeometryData;
using engine::Mat4;
using engine::Node;
using engine::ObjectView;
using engine::RenderState;
using engine::Vec3f;

// ------------------------------------------------------------------ layout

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

// ---------------------------------------------------------------- measuring

namespace {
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
} // namespace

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

void widen(TurningBody& body, float by) {
    body.radius *= by;
    body.half_height *= by;
    for (auto& [radius, height] : body.rim) radius *= by, height *= by;
}

// ------------------------------------------------------------------ figures

ObjectView find_info(const IgbDocument& document, std::string_view type, std::string_view name) {
    if (!document.info_list_reference) return {};
    for (const auto& element : document.object_list(*document.info_list_reference)) {
        if (!element) continue;
        ObjectView info(&document, *element);
        if (info.type() == type && info.name() == name) return info;
    }
    return {};
}

std::string idle_clip(const ObjectView& control, const ObjectView& action) {
    if (!control || !action) return {};
    for (const auto& data : control.list(5)) {
        if (!data || data.str(2) != "SEQ") continue;
        for (const auto& sequence : data.list(4)) {
            if (!sequence || sequence.str(2) != "SQ_WAIT") continue;
            for (const auto& command : sequence.list(3)) {
                if (!command || command.type() != "beModelCtrlACTION") continue;
                std::string clip;
                for (const auto& entry : action.list(9)) {
                    if (!entry || entry.str(2) != command.str(2)) continue;
                    for (const auto& step : entry.list(3))
                        if (step && step.type() == "beAction2MOTIONSET") clip = std::string(step.str(2));
                }
                return clip;
            }
        }
    }
    return {};
}

namespace {
// Counts the placements below `node`.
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
} // namespace

void check_nodes(const Node* root) {
    std::map<const Node*, std::size_t> known;
    (void)placements(root, known);
}

void check_texture(const DrawItem& item) {
    if (item.state.texture)
        if (const auto smaller = item.state.texture->texture.ref(16)) (void)smaller.elements();
}

Mat4 preview_view(float distance) { return turn_x(kPreviewPitch) * engine::translation(0, 0, -distance); }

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

void add_reach(FigureSkin& known, const std::vector<DrawItem>& items, std::vector<Vec3f>& points) {
    for (const auto& item : items) {
        const auto& g = *item.geometry;
        auto [skin, fresh] = known.try_emplace(&g);
        if (fresh) {
            check_texture(item);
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
}

// ------------------------------------------------------------------ drawing

std::array<engine::Attribute, 3> preview_lights() {
    struct Light {
        Vec3f direction;
        float strength;
    };
    const Light lights[3] = {{{0.55f, -0.6f, -0.65f}, 0.62f}, {{-0.8f, -0.1f, -0.5f}, 0.22f}, {{0.1f, -0.5f, 0.85f}, 0.3f}};
    std::array<engine::Attribute, 3> out;
    for (std::size_t i = 0; i < out.size(); ++i) {
        auto& light = out[i];
        const Vec3f d = engine::normalize(lights[i].direction);
        light.kind = engine::AttrKind::light;
        light.matrix(0, 0) = d.x;
        light.matrix(0, 1) = d.y;
        light.matrix(0, 2) = d.z;
        light.color = {lights[i].strength, lights[i].strength, lights[i].strength, 1};
        light.ambient = i == 0 ? engine::Vec4f{0.33f, 0.33f, 0.33f, 1} : engine::Vec4f{};
    }
    return out;
}

void place_in_room(std::vector<DrawItem>& items, const RoomView& room, const std::array<engine::Attribute, 3>& lights) {
    const float near_plane = room.distance * 0.4f, far_plane = room.distance * 2.0f;
    Mat4 projection;
    projection(0, 0) = 2 * room.scale * room.distance / room.width;
    projection(1, 1) = 2 * room.scale * room.distance / room.height;
    projection(2, 0) = -2 * room.off_x / room.width;
    projection(2, 1) = -2 * room.off_y / room.height;
    projection(2, 2) = -(far_plane + near_plane) / (far_plane - near_plane);
    projection(2, 3) = -1;
    projection(3, 2) = -2 * far_plane * near_plane / (far_plane - near_plane);
    projection(3, 3) = 0;
    for (auto& item : items) {
        auto& s = item.state;
        s.view = preview_view(room.distance);
        s.projection = projection;
        s.viewport = room.viewport;
        s.fog = false;
        s.lights = {&lights[0], &lights[1], &lights[2]};
        s.ambient = {1, 1, 1, 1};
    }
    std::stable_partition(items.begin(), items.end(), [](const DrawItem& item) { return !item.state.blend_enabled; });
}

} // namespace dw4::game
