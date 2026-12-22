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
#include <exception>
#include <numbers>
#include <utility>

namespace dw4::game {

using engine::DrawItem;
using engine::GeometryData;
using engine::Mat4;
using engine::Node;
using engine::NodeKind;
using engine::ObjectView;
using engine::RenderState;
using engine::Vec3f;

WeaponPreviewLook weapon_preview_look(bool test_run) {
    if (!test_run) return kWeaponPreviewLook;
    static const WeaponPreviewLook look = [] {
        const char* name = std::getenv("DW4_WEAPON_PREVIEW");
        const std::string_view value = name ? name : "";
        return value == "alone" ? WeaponPreviewLook::alone : value == "held" ? WeaponPreviewLook::held : WeaponPreviewLook::off;
    }();
    return look;
}

// ------------------------------------------------------------------ layout
namespace {
// The shop's windows (measured on their meshes, polySurfaceShape312 and
// win01): the price window ends at x 238 and starts at y 145, the page number
// ends at y -125, the message window starts below it; the button help above
// ends at y 156 and at x 312.
constexpr float kPriceRight = 238.0f, kPriceTop = 145.0f, kPageBottom = -125.0f, kHelpRight = 312.0f;
constexpr float kWindowGap = 4.0f;  // between the shop's windows
constexpr float kBorder = 4.0f;     // the frame line's width
constexpr float kMaxWidth = 170.0f; // in widescreen: a portrait panel, not the whole side
constexpr float kPad = 6.0f;        // around the model and the name
constexpr float kLineHeight = 19.0f; // the buy list's rows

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

PanelRect weapon_panel(float half_width) {
    PanelRect r;
    r.left = kPriceRight + kWindowGap;
    r.right = half_width > 330.0f ? std::max(kHelpRight, std::min(half_width - 8.0f, r.left + kMaxWidth)) : kHelpRight;
    r.top = kPriceTop;
    r.bottom = kPageBottom;
    return r;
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

PreviewLayout layout_bodies(const std::vector<TurningBody>& bodies, float room_width, float room_height) {
    PreviewLayout out;
    if (bodies.empty() || room_width <= 0 || room_height <= 0) return out;
    // Room units per model unit for a group `width` x `height` (its turn's
    // whole room) whose nearest point stands `radius` before the middle.
    const auto fit = [&](float width, float height, float radius, float& distance) {
        distance = 7.0f * std::max({width, height, 1.0f}) * 0.5f;
        const float nearer = 1.0f - radius / distance;
        return std::min(room_width / std::max(width, 0.01f), room_height / std::max(height, 0.01f)) * nearer;
    };
    const float down = std::sin(kPreviewPitch), flat = std::cos(kPreviewPitch);
    const auto tall = [&](const TurningBody& b) { return 2 * (b.half_height * flat + b.radius * down); };
    if (bodies.size() == 1) {
        const auto& b = bodies.front();
        out.scale = fit(2 * b.radius, tall(b), b.radius, out.distance);
        // A slender one leans, as far as it hardly gets smaller by it.
        for (const float lean : {0.36f, 0.27f, 0.18f, 0.09f}) {
            const float c = std::cos(lean), s = std::sin(lean);
            const TurningBody leaning{b.radius * c + b.half_height * s, b.half_height * c + b.radius * s};
            float distance = 0;
            const float scale = fit(2 * leaning.radius, tall({b.radius, leaning.half_height}), b.radius, distance);
            if (scale < out.scale * 0.93f) continue;
            out.scale = scale;
            out.distance = distance;
            out.lean = lean;
            break;
        }
        return out;
    }
    const auto &a = bodies[0], &b = bodies[1];
    const float radius = std::max(a.radius, b.radius);
    const float gap = 0.12f * radius + 0.3f;
    // `step`: how much higher the first one stands, from level to all above.
    const float all_above = (tall(a) + tall(b)) * 0.5f + gap;
    constexpr int kSteps = 24;
    float best = 0;
    for (int i = 0; i <= kSteps; ++i) {
        const float step = all_above * float(i) / float(kSteps);
        float apart = 0; // their axes', from the slices that stand at the same height
        for (int k = 0; k <= 32 && i < kSteps; ++k) {
            const float y = b.half_height * (float(k) / 16.0f - 1.0f), other = y - step;
            if (std::abs(other) <= a.half_height) apart = std::max(apart, a.radius_at(other) + b.radius_at(y) + gap);
        }
        const float left = std::min(-a.radius, apart - b.radius), right = std::max(a.radius, apart + b.radius);
        const float bottom = std::min(step - tall(a) * 0.5f, -tall(b) * 0.5f), top = std::max(step + tall(a) * 0.5f, tall(b) * 0.5f);
        float distance = 0;
        const float scale = fit(right - left, top - bottom, radius, distance);
        if (scale * (i ? 1.0f : 1.1f) <= best) continue; // (level unless a step shows them clearly larger)
        best = scale * (i ? 1.0f : 1.1f);
        out.scale = scale;
        out.distance = distance;
        out.at[0] = {-(left + right) * 0.5f, (step - (bottom + top) * 0.5f) / flat, 0};
        out.at[1] = {apart - (left + right) * 0.5f, -(bottom + top) * 0.5f / flat, 0};
    }
    return out;
}

float TurningBody::radius_at(float height) const {
    if (half_height <= 0 || std::all_of(slices.begin(), slices.end(), [](float r) { return r == 0; })) return radius;
    const int count = int(slices.size());
    const int at = std::clamp(int((height / half_height + 1) * 0.5f * float(count)), 0, count - 1);
    return std::max({slices[std::size_t(at)], slices[std::size_t(std::max(at - 1, 0))], slices[std::size_t(std::min(at + 1, count - 1))]});
}

// ----------------------------------------------------------------- loading
struct WeaponPreview::Loaded {
    std::shared_ptr<const IgbDocument> document;
    // A form's: its animations with the idle clips read, by weapon label.
    std::unique_ptr<engine::AnimationDatabase> database;
    std::map<std::string, std::string, std::less<>> idle;
    double milliseconds{};
};

struct WeaponPreview::Body {
    std::vector<Node*> parts;
    Mat4 stand;     // from the weapon's own space into the panel's, turned by nothing yet
    Vec3f middle{}; // after `stand`
    TurningBody size;
};

struct WeaponPreview::Package {
    Loaded loaded;
    std::unique_ptr<engine::SceneCache> cache;
    std::uint64_t used{};
    bool built{}, failed{};
    // A weapon: its parts and the bones they hang on, the parts in the hands
    // as bodies (upright in the hand; a second set with what lies along the
    // arm raised), the label of its idle motion ("slash", "dual", "gun").
    std::vector<std::pair<std::string, Node*>> parts;
    std::vector<Body> bodies, raised;
    std::string label;
    // The room it took in a form's hands, measured once per form.
    std::string held_form;
    TurningBody held;
    Vec3f held_middle{};
    // A form.
    Node* root{};
    std::vector<Node*> actors;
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

// The middle and the turning room of what `items` draw, after `stand`.
bool measure(const std::vector<DrawItem>& items, const Mat4& stand, Vec3f& middle, TurningBody& size) {
    std::vector<Vec3f> points;
    for (const auto& item : items)
        for (const auto& position : item.geometry->positions) points.push_back(engine::transform_point(position, item.model * stand));
    if (points.empty()) return false;
    Vec3f low = points.front(), high = low;
    for (const auto& q : points) {
        low = {std::min(low.x, q.x), std::min(low.y, q.y), std::min(low.z, q.z)};
        high = {std::max(high.x, q.x), std::max(high.y, q.y), std::max(high.z, q.z)};
    }
    middle = (low + high) * 0.5f;
    size = {};
    size.half_height = (high.y - low.y) * 0.5f;
    // The slices, from points along every triangle's edges (a blade has
    // corners only at its ends).
    const auto note = [&](const Vec3f& p) {
        const Vec3f q = p - middle;
        const float r = std::hypot(q.x, q.z);
        const int count = int(size.slices.size());
        const int at = std::clamp(int((q.y / std::max(size.half_height, 1e-3f) + 1) * 0.5f * float(count)), 0, count - 1);
        size.slices[std::size_t(at)] = std::max(size.slices[std::size_t(at)], r);
        size.radius = std::max(size.radius, r);
    };
    std::size_t base = 0;
    for (const auto& item : items) {
        const auto& g = *item.geometry;
        for (std::size_t i = 0; i + 2 < g.indices.size(); i += 3)
            for (std::size_t k = 0; k < 3; ++k) {
                const Vec3f from = points[base + g.indices[i + k]], to = points[base + g.indices[i + (k + 1) % 3]];
                for (int s = 0; s < 16; ++s) note(from + (to - from) * (float(s) / 16.0f));
            }
        base += g.positions.size();
    }
    return true;
}
} // namespace

// Reads and parses packages, always the first wanted one that is not there
// yet: what the cursor stands on overtakes everything asked for before.
struct WeaponPreview::Loader {
    std::mutex mutex;
    std::condition_variable wake;
    std::unique_ptr<MountedResources> resources;
    std::vector<std::string> wanted;
    std::map<std::string, Loaded> done; // (without a document: unreadable)
    bool stop{};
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
        if (wanted == names) return;
        wanted = std::move(names);
        if (wanted.empty()) return;
        if (!thread.joinable()) thread = std::thread([this] { run(); });
        wake.notify_one();
    }
    void run() {
        std::unique_lock lock(mutex);
        for (;;) {
            wake.wait(lock, [this] { return stop || !wanted.empty(); });
            if (stop) return;
            const std::string name = wanted.front();
            lock.unlock();
            auto loaded = load(name);
            lock.lock();
            std::erase(wanted, name);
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

void WeaponPreview::drop(const std::string& name) {
    const auto found = packages_.find(name);
    if (found == packages_.end()) return;
    if (found->second->loaded.document) released_.push_back(found->second->loaded.document.get());
    packages_.erase(found);
}

void WeaponPreview::drop_all() {
    row_keys_.clear();
    row_models_.clear();
    loader_->want({});
    while (!packages_.empty()) drop(std::string(packages_.begin()->first));
    std::lock_guard lock(loader_->mutex);
    loader_->done.clear();
}

// A package that is there, with its nodes (made here on the picture's
// thread: the geometry's serials are not atomic); null while it loads.
WeaponPreview::Package* WeaponPreview::package(const std::string& name) {
    const auto found = packages_.find(name);
    if (found == packages_.end()) return nullptr;
    auto& p = *found->second;
    p.used = pass_;
    if (p.built) return &p;
    p.built = true;
    p.failed = true;
    if (!p.loaded.document) return &p;
    p.cache = std::make_unique<engine::SceneCache>();
    const auto& document = *p.loaded.document;
    if (is_form(name)) {
        const auto action = find_info(document, "beAction2Info", name);
        const auto records = action ? action.list(6) : std::vector<ObjectView>{};
        if (records.empty() || !records.front() || !p.loaded.database) return &p;
        p.root = p.cache->node(records.front().ref(11));
        for (const auto& actor : records.front().list(13))
            if (actor) p.actors.push_back(p.cache->node(actor));
        p.failed = !p.root || p.root->kind != NodeKind::model_node;
        return &p;
    }
    const auto info = find_info(document, "beWeaponInfo", name);
    if (!info) return &p;
    for (const auto& row : info.list(9))
        if (row && row.str(2) == "SQ_WAIT") p.label = std::string(row.str(3));
    const auto parts = info.list(7), joints = info.list(8);
    for (std::size_t i = 0; i < parts.size() && i < joints.size(); ++i)
        if (Node* node = parts[i] && joints[i] ? p.cache->node(parts[i]) : nullptr) p.parts.emplace_back(std::string(joints[i].str(2)), node);
    // The parts in the hands (two weapons also carry something on the back
    // or the legs, which belongs to the figure).
    for (const char* hand : {"RArm04", "LArm04"}) {
        Body body;
        for (const auto& [joint, node] : p.parts)
            if (joint == hand) body.parts.push_back(node);
        if (body.parts.empty()) continue;
        std::vector<DrawItem> items;
        engine::TraversalContext context;
        context.cache = p.cache.get();
        context.output = &items;
        for (Node* node : body.parts) engine::traverse(node, context, Mat4{}, RenderState{}, 0);
        body.stand = upright();
        if (!measure(items, body.stand, body.middle, body.size)) continue;
        // Raised: what reaches along the arm (a glove's claws, a barrel;
        // -X from the right hand, X from the left) points up.
        Body raised = body;
        raised.stand = upright() * turn_z(hand[0] == 'R' ? -std::numbers::pi_v<float> / 2 : std::numbers::pi_v<float> / 2);
        (void)measure(items, raised.stand, raised.middle, raised.size);
        p.raised.push_back(std::move(raised));
        p.bodies.push_back(std::move(body));
    }
    p.failed = p.bodies.empty();
    return &p;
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
void WeaponPreview::place(std::vector<DrawItem>& items, const PanelRect& room, float scale, float distance) const {
    // (The viewport reaches past the room by the pad: a lens never cuts the
    // model at the room's edge.)
    const int x0 = int(std::floor(room.left - kPad + 1 + 320)), x1 = int(std::ceil(room.right + kPad - 1 + 320));
    const int y0 = int(std::floor(240 - room.top - kPad + 1)), y1 = int(std::ceil(240 - room.bottom + kPad - 1));
    const float width = float(x1 - x0), height = float(y1 - y0);
    const float off_x = (room.left + room.right) * 0.5f - (float(x0 + x1) * 0.5f - 320);
    const float off_y = (room.top + room.bottom) * 0.5f - (240 - float(y0 + y1) * 0.5f);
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

bool WeaponPreview::alone_items(Package& weapon, const PanelRect& room, double turn_seconds, double seconds, std::vector<DrawItem>& out) {
    const auto layout_of = [&](const std::vector<Body>& bodies) {
        std::vector<TurningBody> sizes;
        for (const auto& body : bodies) sizes.push_back(body.size);
        return layout_bodies(sizes, room.width(), room.height());
    };
    // As it lies in the hand; raised when that shows it much larger (a glove,
    // a gun in the narrow panel).
    auto layout = layout_of(weapon.bodies);
    const auto* bodies = &weapon.bodies;
    if (weapon.bodies.front().size.radius > weapon.bodies.front().size.half_height)
        if (const auto raised = layout_of(weapon.raised); raised.scale > layout.scale * 1.25f) {
            layout = raised;
            bodies = &weapon.raised;
        }
    if (layout.scale <= 0) return false;
    engine::TraversalContext context;
    context.cache = weapon.cache.get();
    context.time = std::int64_t(seconds * 1e9);
    context.output = &out;
    for (std::size_t i = 0; i < bodies->size(); ++i) {
        const auto& body = (*bodies)[i];
        const auto& at = layout.at[i];
        const Mat4 world = body.stand * engine::translation(-body.middle.x, -body.middle.y, -body.middle.z) *
                           turn_y(float(turn_seconds) * kPreviewTurn) * turn_z(-layout.lean) * engine::translation(at.x, at.y, at.z);
        context.camera.view = preview_view(layout.distance);
        for (Node* node : body.parts) engine::traverse(node, context, world, RenderState{}, context.time);
    }
    place(out, room, layout.scale, layout.distance);
    return true;
}

bool WeaponPreview::held_items(const engine::Engine& engine, const engine::ItemDevice& device, int player, Package& weapon, const PanelRect& room,
                               double turn_seconds, double seconds, std::vector<DrawItem>& out, bool& waiting) {
    const auto* sys = engine.get<engine::GameSystem>();
    const auto* database = engine.get<engine::DatabaseManager>();
    if (!sys || !database || player < 0 || player > 3) return false;
    const int species = sys->players[std::size_t(player)].stats.species;
    const auto* form = form_by_species(species);
    // The weapon's own list of forms (SOUBI), and the form's idle motion for
    // its kind. (Level and skill do not matter: it is what it would look like.)
    const auto forms = std::uint32_t(database->number("weapon", device.record, "SOUBI").value_or(0));
    if (!form || species < 0 || species > 31 || !(forms & (1u << species))) return false;
    const std::string name = form->model;
    auto* body = package(name);
    if (!body) {
        waiting = true;
        return false;
    }
    const auto clip = body->loaded.idle.find(weapon.label);
    if (body->failed || clip == body->loaded.idle.end()) return false;
    auto& motions = *body->loaded.database;
    const auto time = std::int64_t(seconds * 1e9);
    engine::MotionState motion;
    motion.clip = clip->second;
    engine::ActorPose pose;
    std::vector<Mat4> locals;
    motions.set_looping(motion.clip, true);
    engine::evaluate_pose(motions, motion, time, pose, locals);
    // The parts hang under the actors by their bones for this traversal, as
    // WEAPON GENERATE hangs a player's.
    const auto& skeleton = motions.skeleton();
    std::vector<std::unique_ptr<Node>> selects;
    for (const auto& [joint, node] : weapon.parts) {
        const auto bone = std::find(skeleton.names.begin(), skeleton.names.end(), joint);
        if (bone == skeleton.names.end()) continue;
        auto select = std::make_unique<Node>();
        select->kind = NodeKind::bone_select;
        select->name = joint;
        select->bone_index = int(bone - skeleton.names.begin());
        select->children.push_back(node);
        selects.push_back(std::move(select));
    }
    if (selects.empty()) return false;
    engine::TraversalContext context;
    context.cache = body->cache.get();
    context.time = time;
    context.output = &out;
    context.camera.view = preview_view(90.0f); // (the near level of detail)
    context.actor_pose = [&pose](const Node&, bool) -> const engine::ActorPose* { return &pose; };
    for (Node* actor : body->actors)
        for (const auto& select : selects) actor->children.push_back(select.get());
    body->root->runtime_matrix = Mat4{};
    engine::traverse(body->root, context, Mat4{}, RenderState{}, time);
    for (Node* actor : body->actors) actor->children.resize(actor->children.size() - selects.size());
    for (auto& item : out)
        if (!item.node || std::any_of(selects.begin(), selects.end(), [&](const auto& s) { return s.get() == item.node; })) item.node = nullptr;
    if (weapon.held_form != name) {
        weapon.held_form = name;
        weapon.held = {};
        std::vector<Vec3f> points;
        for (const auto& item : out) {
            const auto& g = *item.geometry;
            const bool skinned = item.palette && !item.palette->empty() && g.weight_count > 0;
            for (std::size_t v = 0; v < g.positions.size(); ++v) {
                Vec3f p = g.positions[v];
                if (skinned) {
                    Vec3f sum{};
                    for (std::uint32_t k = 0; k < g.weight_count; ++k) {
                        const std::size_t at = v * g.weight_count + k;
                        if (at >= g.weights.size() || at >= g.blend_indices.size() || g.blend_indices[at] >= item.palette->size()) continue;
                        sum = sum + engine::transform_point(p, (*item.palette)[g.blend_indices[at]]) * g.weights[at];
                    }
                    p = sum;
                }
                points.push_back(engine::transform_point(p, item.model));
            }
        }
        if (points.empty()) return false;
        Vec3f low = points.front(), high = low;
        for (const auto& p : points) {
            low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
        }
        weapon.held_middle = (low + high) * 0.5f;
        weapon.held.half_height = (high.y - low.y) * 0.5f;
        for (const auto& p : points)
            weapon.held.radius = std::max(weapon.held.radius, std::hypot(p.x - weapon.held_middle.x, p.z - weapon.held_middle.z));
    }
    const float tall = 2 * (weapon.held.half_height * std::cos(kPreviewPitch) + weapon.held.radius * 0.5f * std::sin(kPreviewPitch));
    if (tall <= 0.01f) return false;
    const float distance = 5.0f * std::max(weapon.held.half_height, weapon.held.radius);
    const float scale = std::min(room.height() / tall, room.width() / (2 * weapon.held.radius)) * (1 - 0.6f * weapon.held.radius / distance);
    const Mat4 world = engine::translation(-weapon.held_middle.x, -weapon.held_middle.y, -weapon.held_middle.z) * turn_y(float(turn_seconds) * kPreviewTurn - 0.35f);
    for (auto& item : out) item.model = item.model * world;
    place(out, room, scale, distance);
    return true;
}

const std::vector<DrawItem>& WeaponPreview::add(const engine::Engine& engine, const std::vector<DrawItem>& in, double seconds, float half_width,
                                                WeaponPreviewLook look) {
    const auto* windows = look == WeaponPreviewLook::off ? nullptr : engine.get<engine::SubWindowManager>();
    auto shop = windows ? windows->shop_row() : std::nullopt;
    if (shop && shop->program != 6) shop.reset();
    const double passed = std::clamp(seconds - last_seconds_, 0.0, 0.1);
    last_seconds_ = seconds;
    open_ = std::clamp(open_ + (shop ? passed : -passed) / kOpenSeconds, 0.0, 1.0);
    if (!shop && open_ <= 0) {
        if (row_ >= 0 || !packages_.empty()) {
            drop_all();
            if (trace_ && cost_count_)
                std::printf("weapon preview: closed; %d pictures, %.3f ms on average, %.3f ms at most\n", cost_count_, cost_sum_ / cost_count_, cost_max_);
            cost_sum_ = cost_max_ = 0;
            cost_count_ = 0;
        }
        row_ = -1;
        device_.reset();
        shown_.clear();
        turning_.clear();
        return in;
    }
    const auto started = std::chrono::steady_clock::now();
    ++pass_;
    {
        std::lock_guard lock(loader_->mutex);
        if (!loader_->resources) loader_->resources = std::make_unique<MountedResources>(engine.resources());
        for (auto& [name, loaded] : loader_->done) {
            if (packages_.contains(name)) continue;
            auto entry = std::make_unique<Package>();
            entry->loaded = std::move(loaded);
            entry->used = pass_;
            if (trace_) std::printf("weapon preview: %s loaded in %.2f ms\n", name.c_str(), entry->loaded.milliseconds);
            packages_.emplace(name, std::move(entry));
        }
        loader_->done.clear();
    }
    // The row's weapon. Between a page turn and its new lines (one step) the
    // list still shows the old names: only the same device stays.
    const auto* database = engine.get<engine::DatabaseManager>();
    std::string weapon_name;
    if (shop && database) {
        const auto& stock = *shop->stock;
        row_keys_.resize(stock.size(), ~0u);
        row_models_.resize(stock.size());
        for (std::size_t i = 0; i < stock.size(); ++i) {
            const bool there = stock[i] && stock[i]->type == 0;
            const std::uint32_t key = there ? stock[i]->pack() : ~0u;
            if (key == row_keys_[i]) continue;
            row_keys_[i] = key;
            row_models_[i] = there ? database->text("weapon", stock[i]->record, "MODEL") : std::string();
        }
        static const std::string none;
        const auto model_of = [&](int row) -> const std::string& { return row >= 0 && row < int(row_models_.size()) ? row_models_[std::size_t(row)] : none; };
        const auto device = shop->row >= 0 && shop->row < int(stock.size()) ? stock[std::size_t(shop->row)] : std::nullopt;
        const bool same = device && device_ && device->pack() == device_->pack();
        if (device && device->type == 0 && (shop->settled || same)) {
            device_ = device;
            weapon_name = model_of(shop->row);
        } else {
            device_.reset();
        }
        // Wanted next: this row's, then its neighbours', outwards.
        std::vector<std::string> wanted;
        const auto want = [&](const std::string& name) {
            if (name.empty() || wanted.size() >= kMaxWeapons - 2 || std::find(wanted.begin(), wanted.end(), name) != wanted.end()) return;
            if (const auto found = packages_.find(name); found != packages_.end()) found->second->used = pass_;
            wanted.push_back(name);
        };
        want(model_of(shop->row));
        if (look == WeaponPreviewLook::held)
            if (const auto* sys = engine.get<engine::GameSystem>(); sys && shop->player >= 0 && shop->player < 4)
                if (const auto* form = form_by_species(sys->players[std::size_t(shop->player)].stats.species)) want(form->model);
        for (int away = 1; away < int(stock.size()); ++away) {
            want(model_of(shop->row + away));
            want(model_of(shop->row - away));
        }
        std::erase_if(wanted, [&](const std::string& name) { return packages_.contains(name); });
        loader_->want(std::move(wanted));
        row_ = shop->row;
        player_ = shop->player;
    } else {
        device_.reset();
    }
    while (packages_.size() > kMaxWeapons) {
        const auto oldest = std::min_element(packages_.begin(), packages_.end(), [](const auto& a, const auto& b) { return a.second->used < b.second->used; });
        if (oldest->second->used >= pass_) break;
        drop(std::string(oldest->first));
    }

    // The window's style: the shop's title box in this very picture; the
    // panel goes right behind the buy list's windows.
    const DrawItem* style = nullptr;
    const DrawItem* row_line = nullptr;
    std::size_t place_at = 0;
    const auto* text = engine.get<engine::TextCtlManager>();
    char line_name[16];
    std::snprintf(line_name, sizeof line_name, "font%03d", shop ? shop->line : 0);
    for (std::size_t i = 0; i < in.size(); ++i) {
        const auto& item = in[i];
        if (!item.node || !item.geometry) continue;
        if (item.node->name == "polySurfaceShape202") {
            style = &item;
            place_at = std::max(place_at, i + 1);
        } else if (item.node->name == "polySurfaceShape312") {
            place_at = std::max(place_at, i + 1);
        } else if (!row_line && text && !weapon_name.empty() && item.node->name == line_name) {
            const auto line = text->line_of(item.geometry);
            if (line && line->layer == "STWINFONT14") row_line = &item;
        }
    }
    if (!style) {
        shown_.clear();
        return in;
    }

    const PanelRect full = weapon_panel(half_width);
    const bool narrow = full.width() < 120.0f;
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

    // The model and the name, once the panel stands open.
    std::string now_shown;
    Package* weapon = weapon_name.empty() || open_ < 1 ? nullptr : package(weapon_name);
    if (weapon && !weapon->failed && row_line) {
        const float name_height = kLineHeight * (narrow ? 2.0f : 1.0f) + 4;
        PanelRect inside{full.left + kBorder, full.bottom + kBorder, full.right - kBorder, full.top - kBorder};
        const PanelRect name_area{inside.left + (narrow ? 2.0f : kPad), inside.bottom + 2, inside.right - (narrow ? 2.0f : kPad), inside.bottom + 2 + name_height};
        const PanelRect room{inside.left + kPad, name_area.top + kPad, inside.right - kPad, inside.top - kPad};
        if (turning_ != weapon_name) turn_start_ = seconds;
        const double turned = seconds - turn_start_;
        std::vector<DrawItem> model;
        bool waiting = false;
        bool ready = look == WeaponPreviewLook::held && held_items(engine, *device_, player_, *weapon, room, turned, seconds, model, waiting);
        if (!ready && !waiting) {
            model.clear();
            ready = alone_items(*weapon, room, turned, seconds, model);
        }
        if (ready && !model.empty()) {
            now_shown = weapon_name;
            // The depth behind the model: the far plane (the scene and the
            // windows left theirs), and again after it, so nothing later in
            // the picture meets the model's.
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
            // The name: the row's own glyph quads, brought from the text
            // layer's camera into the panel's units.
            if (row_line->state.projection && row_line->geometry->positions.size() >= 4) {
                if (!name_ || name_serial_ != row_line->geometry->serial.value || name_key_ != full.right) {
                    name_serial_ = row_line->geometry->serial.value;
                    name_key_ = full.right;
                    const Mat4 to_units = row_line->model * row_line->state.view.value_or(Mat4{}) * *row_line->state.projection;
                    GeometryData line;
                    line.positions.reserve(row_line->geometry->positions.size());
                    for (const auto& p : row_line->geometry->positions) {
                        const Vec3f q = engine::transform_point(p, to_units);
                        line.positions.push_back({q.x * 320, q.y * 240, 0});
                    }
                    line.texcoords = row_line->geometry->texcoords;
                    line.colors = row_line->geometry->colors;
                    std::vector<bool> spaces(line.positions.size() / 4, false);
                    const auto* font = game_font(engine);
                    const auto glyph = font ? font->glyphs.find(u' ') : decltype(font->glyphs.find(u' ')){};
                    if (font && glyph != font->glyphs.end())
                        for (std::size_t q = 0; q < spaces.size() && q * 8 + 1 < line.texcoords.size(); ++q)
                            spaces[q] = std::abs(line.texcoords[q * 8] - glyph->second.u0) < 1e-4f && std::abs(line.texcoords[q * 8 + 1] - glyph->second.v1) < 1e-4f;
                    name_ = std::make_unique<GeometryData>(wrap_line(line, spaces, name_area, kLineHeight, narrow ? 2 : 1));
                }
                if (!name_->positions.empty()) {
                    DrawItem item = *row_line;
                    item.geometry = name_.get();
                    item.model = Mat4{};
                    flat_state(item.state, flat);
                    panel.push_back(std::move(item));
                }
            }
        }
    }
    turning_ = now_shown.empty() ? turning_ : now_shown;
    shown_ = std::move(now_shown);
    list_.clear();
    list_.reserve(in.size() + panel.size());
    list_.insert(list_.end(), in.begin(), in.begin() + std::ptrdiff_t(place_at));
    list_.insert(list_.end(), std::make_move_iterator(panel.begin()), std::make_move_iterator(panel.end()));
    list_.insert(list_.end(), in.begin() + std::ptrdiff_t(place_at), in.end());
    if (trace_) trace(engine, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
    return list_;
}

void WeaponPreview::trace(const engine::Engine& engine, double milliseconds) {
    cost_sum_ += milliseconds;
    cost_max_ = std::max(cost_max_, milliseconds);
    ++cost_count_;
    const std::string state = std::to_string(row_) + " " + (shown_.empty() ? "-" : shown_);
    if (state == traced_) return;
    traced_ = state;
    std::printf("weapon preview: frame %llu row %s (%.3f ms, %zu packages kept)\n", static_cast<unsigned long long>(engine.frame()), state.c_str(),
                milliseconds, packages_.size());
}

} // namespace dw4::game
