#include "gesture_pose.hpp"

#include "presence_data.hpp"

#include "dw4/engine/igb_view.hpp"
#include "dw4/engine/scene_graph.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <limits>
#include <utility>

namespace dw4::game {

using engine::ActorPose;
using engine::Mat4;
using engine::Vec3f;

namespace {

// ---- The timeline
//
// Everything counts pictures at 60 a second: a part's first picture is its
// frame 0, and a part that begins at frame n shows its first picture there.
// Between two whole frames (the lobby's figures are drawn at the display's own
// rate) the keys and the weights go on evenly, over the borders of the parts
// too: the last picture's frame up to the next part's first one is already
// that part's fade.

constexpr double kKeysPerFrame = 0.5; // 30 keys a second
constexpr double kEndless = std::numeric_limits<double>::infinity();

struct ClipLength {
    int keys = 0;      // the last usable key
    double period = 0; // keys until a looping clip begins again
};
using ClipLengths = std::function<ClipLength(std::string_view clip)>;

// One part with its clip's keys: what plays when.
struct Part {
    std::string clip;
    double first = 0;  // its keys, inside the clip
    double pace = 0;   // keys a frame, below 0: backwards
    double turn = 0;   // to and fro: frames from the first to the last key; 0: one way
    double time = 1;   // frames of one time, until the next one begins
    double played = 1; // pictures of all times
    double shown = 1;  // ... with the ones it is held for
    int times = 1;     // 0: endless
    int blend = 0, seam = 0;
    double keys = 0;   // the clip's last usable key
};

// `reached`: the key a clip that starts at its end starts at instead (a
// get-up, see rise()).
Part make_part(const GesturePart& part, char weapon_class, const ClipLengths& lengths, double reached = kEndless) {
    Part p;
    p.clip = gesture_clip(part, weapon_class);
    const auto length = lengths(p.clip);
    p.keys = std::max(length.keys, 0);
    p.first = part.first < 0 ? std::min(p.keys, reached) : std::min(double(part.first), p.keys);
    const double last = part.last < 0 ? p.keys : std::min(double(part.last), p.keys);
    const double pace = kKeysPerFrame * std::max(double(part.speed), 0.01);
    // Whole frames from the first to the last key (the pace gives way by less than one).
    const double steps = std::max(1.0, std::round(std::abs(last - p.first) / pace));
    p.pace = (last - p.first) / steps;
    p.time = steps;
    p.times = std::max(part.times, 0);
    p.blend = std::max(part.blend, 0);
    p.seam = std::max(part.seam, 0);
    if (part.to_and_fro) {
        p.turn = steps;
        p.time = 2 * steps; // (back at the first key: the next time's start)
    } else if (p.times == 0 && p.seam == 0 && part.first == 0 && part.last < 0 && p.keys > 0) {
        // The whole clip over and over: at its own length, as the game loops
        // it. (Behind the last usable key it closes with its first one. A clip
        // the game plays once has that key too, but jumps to it: such a one
        // has a seam and loops its usable keys.)
        p.pace = pace;
        p.time = std::max(length.period, p.keys) / pace;
    }
    if (p.times == 0) {
        p.played = p.shown = kEndless;
        return p;
    }
    // One time shows both its ends; a repeated part leaves the end key out at
    // every seam and at its end (the next part goes on from there).
    p.played = p.times == 1 && !part.to_and_fro ? steps + 1 : p.time * p.times;
    // Every part ends at full weight, so the next fade needs one picture of it.
    p.shown = std::max(p.played, double(p.blend + 2));
    return p;
}

std::vector<Part> plan(std::span<const GesturePart> parts, char weapon_class, const ClipLengths& lengths) {
    std::vector<Part> out;
    out.reserve(parts.size());
    for (const auto& part : parts) out.push_back(make_part(part, weapon_class, lengths));
    return out;
}

// The key of a part's frame (held at its last picture).
GestureKey key_at(const Part& p, double frame) {
    const double x = std::clamp(frame, 0.0, p.played - 1);
    double at = p.times == 1 && p.turn <= 0 ? x : std::fmod(x, p.time);
    if (p.turn > 0 && at > p.turn) at = 2 * p.turn - at;
    return {p.clip, float(p.first + p.pace * at)};
}
GestureKey last_key(const Part& p) { return key_at(p, p.shown - 1); }

struct Moment : GestureMoment {
    bool opening = false; // the first part's fade: from the present pose, or from the picture a get-up begins at
};

// A further time of a part that does not close by itself: the time before
// runs on beyond its end key while the new one fades in, so the turn keeps
// its speed.
void seam_at(const Part& p, double frame, Moment& moment) {
    if (p.seam <= 0 || p.times == 1 || p.turn > 0) return;
    const double time = std::floor(frame / p.time), at = frame - time * p.time;
    double since = 0; // frames since that time's first picture
    if (time >= 1 && at < p.seam - 1) since = at;
    else if (at > p.time - 1 && (p.times == 0 || time + 1 < p.times)) since = at - p.time; // (on the way there)
    else return;
    const auto key = [&p](double value) { return float(std::clamp(value, 0.0, p.keys)); };
    moment.now = {p.clip, key(p.first + p.pace * since)};
    moment.from = GestureKey{p.clip, key(p.first + p.pace * (p.time + since))};
    moment.weight = float((since + 1) / p.seam);
}

// `holds`: the last picture stays (a staying gesture without an endless part).
Moment run(const std::vector<Part>& parts, int rounds, bool holds, double frame) {
    Moment moment;
    if (parts.empty()) {
        moment.over = true;
        return moment;
    }
    if (!(frame > 0)) frame = 0; // (a NaN too)
    frame = std::min(frame, 1e12);
    double round = 0;
    for (const auto& p : parts) round += p.shown;
    double index = 0;
    if (round < kEndless) {
        if (rounds > 0 && frame > round * rounds - 1) {
            moment.over = !holds && frame >= round * rounds;
            frame = round * rounds - 1;
        }
        index = std::floor(frame / round);
        frame = std::max(0.0, frame - index * round);
    }
    std::size_t i = 0;
    while (i + 1 < parts.size() && frame >= parts[i].shown) frame -= parts[i++].shown;
    const Part& p = parts[i];
    if (frame > p.shown - 1) {
        // From the last picture on to the next part's first one.
        const Part& next = i + 1 < parts.size() ? parts[i + 1] : parts.front();
        moment.now = key_at(next, 0);
        moment.from = last_key(p);
        moment.weight = float(std::min(1.0, (frame - (p.shown - 1)) / std::max(next.blend, 1)));
        return moment;
    }
    moment.now = key_at(p, frame);
    if (frame < p.blend - 1) {
        moment.weight = float((frame + 1) / p.blend);
        if (i > 0) moment.from = last_key(parts[i - 1]);
        else if (index > 0) moment.from = last_key(parts.back());
        else moment.opening = true;
        return moment;
    }
    seam_at(p, frame, moment);
    return moment;
}

// A staying gesture that ends with a finite part holds its last picture. (Only
// those have a get-up besides the endless ones, for which it says nothing.)
bool holds(const GestureShape& shape) { return !shape.get_up.empty(); }

Moment play(const GestureShape& shape, char weapon_class, double frame, const ClipLengths& lengths) {
    return run(plan(shape.parts, weapon_class, lengths), shape.rounds, holds(shape), frame);
}

// The get-up of a gesture that was stopped at `stopped`. A clip that runs
// backwards from its end begins where the gesture was in it: one stopped
// while it still falls turns round there.
Moment rise(const GestureShape& shape, char weapon_class, const Moment& stopped, double up, const ClipLengths& lengths) {
    auto parts = plan(shape.get_up, weapon_class, lengths);
    if (shape.get_up.front().first < 0 && parts.front().clip == stopped.now.clip)
        parts.front() = make_part(shape.get_up.front(), weapon_class, lengths, stopped.now.key);
    return run(parts, 1, false, up);
}

int whole_frames(const std::vector<Part>& parts, int rounds) {
    double round = 0;
    for (const auto& p : parts) round += p.shown;
    const double all = round * rounds;
    return rounds > 0 && all < 1e9 ? int(all) : 0;
}

// (With the key counts alone a looping clip is taken to close one key after
// its last one; gesture_picture knows the clip's duration.)
ClipLengths lengths_of(const GestureClipKeys& keys) {
    return [&keys](std::string_view clip) {
        const int last = keys ? keys(clip) : 0;
        return ClipLength{last, double(last + 1)};
    };
}

// ---- Bones

constexpr int kFloorSteps = 2; // floor curve values a key: one for each picture at 60 a second
constexpr std::string_view kRootBone = "RotateRoot"; // the clips' travel and the port's shifts
constexpr std::string_view kHipBone = "JointRoot";

int bone_of(const std::vector<std::string>& names, std::string_view name) {
    const auto found = std::find(names.begin(), names.end(), name);
    return found == names.end() ? -1 : int(found - names.begin());
}

// A bone's matrix in actor space (row vectors: local * parent).
Mat4 world_of(const engine::Skeleton& skeleton, std::span<const Mat4> locals, int bone) {
    Mat4 world;
    for (int b = bone; b >= 0 && std::size_t(b) < locals.size();) {
        world = b == bone ? locals[std::size_t(b)] : world * locals[std::size_t(b)];
        const int parent = skeleton.parent[std::size_t(b)];
        b = parent < b ? parent : -1; // (parents come first, as evaluate_pose takes them)
    }
    return world;
}

// Moves a whole figure by `by` in actor space. (The parent of `root`, the
// bone RotateRoot, stands at the origin in every clip; a turned one is taken
// along.)
void shift(const engine::Skeleton& skeleton, int root, std::vector<Mat4>& locals, const Vec3f& by) {
    const int parent = skeleton.parent[std::size_t(root)];
    const Mat4 p = parent >= 0 && parent < root ? world_of(skeleton, locals, parent) : Mat4{};
    auto& local = locals[std::size_t(root)];
    for (int i = 0; i < 3; ++i) local(3, i) += by.x * p(i, 0) + by.y * p(i, 1) + by.z * p(i, 2);
}

// The mix of two bone locals as the game's own cross-fade makes it: the
// quaternions on the shorter way (original_interpolate_rotation turns the sign
// of the far one), the translations in a line. The game leaves the length of
// the mixed quaternion as it is; here it goes back to 1, as a mix is mixed
// again (parts, start, end).
Mat4 mix(const Mat4& from, const Mat4& to, float weight) {
    if (!(weight > 0)) return from;
    if (weight >= 1) return to;
    auto track = engine::blend_bone_track(engine::matrix_bone_track(from), engine::matrix_bone_track(to), weight);
    auto& q = track.rotation;
    const float length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(length > 1e-6f)) return to;
    for (auto& part : q) part /= length;
    return engine::bone_track_matrix(track);
}

bool finite(const std::vector<Mat4>& locals) {
    for (const auto& local : locals)
        for (const float value : local.m)
            if (!std::isfinite(value)) return false;
    return true;
}

// The model's infos named `name` of a parsed package.
engine::ObjectView find_info(const IgbDocument& document, std::string_view type, std::string_view name) {
    if (!document.info_list_reference) return {};
    for (const auto& element : document.object_list(*document.info_list_reference)) {
        if (!element) continue;
        engine::ObjectView info(&document, *element);
        if (info.type() == type && (name.empty() || info.name() == name)) return info;
    }
    return {};
}

} // namespace

GestureMoment gesture_moment(const GestureShape& shape, char weapon_class, double frame, const GestureClipKeys& keys) {
    return play(shape, weapon_class, frame, lengths_of(keys));
}

GestureMoment gesture_up_moment(const GestureShape& shape, char weapon_class, double frame, double up, const GestureClipKeys& keys) {
    const auto lengths = lengths_of(keys);
    const auto stopped = play(shape, weapon_class, frame, lengths);
    if (shape.get_up.empty()) {
        GestureMoment moment = stopped;
        moment.over = true;
        return moment;
    }
    auto moment = rise(shape, weapon_class, stopped, up, lengths);
    if (moment.opening) moment.from = stopped.now;
    return moment;
}

int gesture_frames(const GestureShape& shape, char weapon_class, const GestureClipKeys& keys) {
    return holds(shape) ? 0 : whole_frames(plan(shape.parts, weapon_class, lengths_of(keys)), shape.rounds);
}

int gesture_up_frames(const GestureShape& shape, char weapon_class, const GestureClipKeys& keys) {
    return whole_frames(plan(shape.get_up, weapon_class, lengths_of(keys)), 1);
}

// ---- Kuzuhamon Maid Mode. Use only the twelve takes present in every
// DW4FORM1 pack. Keys here refer to the 30 Hz source. The view resamples them
// against the actual number of matrices stored in the installed pack.
int maid_last_key(std::string_view clip) {
    if (clip == "bb01") return 12;
    if (clip == "ba01") return 46;
    if (clip == "ba02") return 64;
    if (clip == "bg01" || clip == "bd02") return 30;
    if (clip == "bd01") return 27;
    if (clip == "bd03") return 68;
    if (clip == "bs01" || clip == "bv01") return 80;
    if (clip == "fe01") return 60;
    return 0;
}

namespace {
GestureShape maid_shape(int id) {
    // bb01 is the hop, fe01 raises the left hand, bs01 lifts the right
    // straight overhead. The view turns the body as a unit for the spins.
    static constexpr GesturePart hop{.clip = "bb01", .blend = 5};
    static constexpr GesturePart lift{.clip = "bs01", .first = 19, .last = 55, .blend = 10};
    static constexpr GesturePart guard{.clip = "bg01", .first = 22, .last = 4, .blend = 8};
    static constexpr GesturePart sweep{.clip = "ba01", .first = 9, .last = 33, .speed = 1.5f, .blend = 7};
    static constexpr std::array victory{hop, lift};
    static constexpr std::array wave{
        GesturePart{.clip = "fe01", .last = 20, .speed = 1.5f, .blend = 8},
        GesturePart{.clip = "fe01", .first = 20, .last = 30, .speed = 1.2f, .times = 3, .to_and_fro = true},
    };
    static constexpr std::array dance{guard, hop, sweep, hop, wave[0]};
    static constexpr std::array spin{GesturePart{.clip = "ba01", .speed = 1.2f, .blend = 8}};
    static constexpr std::array box{guard, sweep, GesturePart{.clip = "ba02", .first = 32, .last = 56, .speed = 1.65f, .blend = 8}};
    static constexpr std::array roll{GesturePart{.clip = "bb01", .speed = .6f, .blend = 5}};
    static constexpr std::array fist{
        lift, GesturePart{.clip = "bs01", .first = 55, .last = 68, .times = 2, .to_and_fro = true},
    };
    static constexpr std::array help{
        GesturePart{.clip = "bd03", .first = 63, .last = 21, .speed = 1.6f, .blend = 8},
        GesturePart{.clip = "bd03", .first = 21, .last = 13, .times = 0, .to_and_fro = true},
    };
    static constexpr std::array help_up{GesturePart{.clip = "bd03", .first = 21, .speed = 1.6f, .blend = 6}};
    static constexpr std::array rest{
        GesturePart{.clip = "bd03", .first = 61, .last = 34, .blend = 10},
        GesturePart{.clip = "bd03", .first = 34, .last = 36, .speed = .125f, .times = 0, .to_and_fro = true},
    };
    static constexpr std::array rest_up{GesturePart{.clip = "bd03", .first = 34, .speed = 1.6f, .blend = 5}};
    static constexpr std::array dizzy{
        GesturePart{.clip = "bd01", .first = 4, .last = 13, .speed = .65f, .times = 0, .to_and_fro = true, .blend = 10},
    };
    // Skip the knockback launch for Play Dead. bd03 begins where bd02 ends.
    static constexpr std::array dead{GesturePart{.clip = "bd02", .first = 14, .blend = 10}};
    static constexpr std::array dead_up{GesturePart{.clip = "bd03", .speed = 1.6f, .blend = 7}};
    static constexpr std::array fight{
        guard, GesturePart{.clip = "bg01", .first = 4, .last = 11, .speed = .4f, .times = 0, .to_and_fro = true},
    };
    static constexpr std::array show{hop, sweep, wave[0], hop};
    static constexpr std::array power{GesturePart{.clip = "bv01", .blend = 10}};
    static constexpr std::array finish{sweep, hop, lift};
    static constexpr std::array salute{
        guard, GesturePart{.clip = "fe01", .first = 13, .last = 29, .blend = 10},
        GesturePart{.clip = "fe01", .first = 29, .last = 32, .speed = .15f},
        GesturePart{.clip = "fe01", .first = 32, .speed = 1.5f},
    };
    static constexpr std::array thunder{
        GesturePart{.clip = "ba02", .first = 9, .last = 38, .blend = 8},
        GesturePart{.clip = "ba02", .first = 38, .last = 52, .speed = 1.75f},
        sweep, GesturePart{.clip = "ba01", .first = 33},
    };
    switch (id) {
    case 1: return {.parts = victory};
    case 2: return {.parts = wave};
    case 3: return {.parts = dance, .rounds = 0};
    case 4: return {.parts = spin};
    case 5: return {.parts = box, .rounds = 2};
    case 6: return {.parts = roll, .rounds = 2};
    case 7: return {.parts = fist};
    case 8: return {.parts = help, .get_up = help_up};
    case 9: return {.parts = rest, .get_up = rest_up};
    case 10: return {.parts = dizzy};
    case 11: return {.parts = dead, .get_up = dead_up};
    case 12: return {.parts = fight};
    case 128: return {.parts = show};
    case 129: return {.parts = power};
    case 130: return {.parts = finish};
    case 131: return {.parts = salute};
    case 132: return {.parts = thunder};
    default: return {};
    }
}
} // namespace

int maid_gesture_frames(int id) { return gesture_frames(maid_shape(id), 'D', maid_last_key); }

GestureMoment maid_gesture_moment(const GestureSpot& spot) {
    const auto shape = maid_shape(spot.id);
    return spot.up >= 0 ? gesture_up_moment(shape, 'D', spot.frame, spot.up, maid_last_key)
                        : gesture_moment(shape, 'D', spot.frame, maid_last_key);
}

// ---- A form's clips

struct GestureForm::Impl {
    int species = 0;
    std::shared_ptr<const IgbDocument> document; // (the views below point into it)
    std::unique_ptr<engine::AnimationDatabase> database;
    std::shared_ptr<const IgbDocument> scene_document;
    std::unique_ptr<engine::AnimationDatabase> scene_clips;
    std::vector<int> scene_bones;

    auto* source(std::string_view name) const {
        return name == "enjoy" || name == "entr" ? scene_clips.get() : database.get();
    }
    engine::ObjectView model; // the model instance's node
    engine::Skeleton none;    // skeleton() of a package without a model
    int root = -1, hip = -1;

    // The floor curves.
    struct Curve {
        std::string clip;
        int first = 0, last = 0; // in steps of 1 / kFloorSteps key
        std::vector<float> low;  // the lowest point at each
    };
    std::vector<Curve> curves;
    std::size_t curve = 0; // the one being worked on
    bool curves_planned = false, curves_ready = false;
    std::unique_ptr<engine::SceneCache> scene; // the model's nodes and meshes, only for these
    engine::Node* scene_root = nullptr;
    ActorPose scene_pose;

    // Which of the form's bones each bone of a figure's skeleton takes, and
    // the other way round; -1: none. Known by the names: a skeleton's address
    // is used again after a stage load. (A form has three: p_, m_ and q_.)
    struct BoneMap {
        std::vector<std::string> names;
        std::vector<int> from, to;
        int root = -1, hip = -1;
    };
    std::vector<BoneMap> maps;

    const engine::Skeleton& skeleton() const { return database->skeleton(); }

    ClipLength length(std::string_view name) const {
        auto* db = source(name);
        const auto* clip = db ? db->clip(name) : nullptr;
        if (!clip) return {};
        // The stream has a key each 1/30 s and one, partial, at or behind the
        // end: that one is left out.
        const double period = double(clip->channels.duration()) * 30.0;
        return {std::max(1, int(std::ceil(period - 3e-4)) - 1), period};
    }

    bool locals(std::string_view name, float key, std::vector<Mat4>& out) {
        if (!database) return false;
        auto* db = source(name);
        if (!db) return false;
        const auto* clip = db->clip(name);
        if (!clip) return false;
        // The clips of this database loop (no MOTIONSET ever set them): a clip
        // played once would hold at its duration - 1/30 s, before its last
        // usable key, and give key 0 at exactly that time (motion_source_time).
        double at = key > 0 ? double(key) : 0.0;
        const double period = double(clip->channels.duration()) * 30.0;
        if (at >= period) at = std::fmod(at, period);
        engine::MotionState motion;
        motion.clip = name;
        // (Half a unit of the clock's 2^18 ns on top: to the nearest one, not down.)
        motion.clock.base = std::int64_t(at * (1e9 / 30.0)) + (1 << 17);
        if (db == database.get()) return engine::motion_locals(*database, motion, 0, out);

        // A scene has its own hierarchy, translation mask and travel (even
        // through the floor). Keep the player's bone lengths and root. Copy
        // rotations by name, and only the height of the hip. Imperialdramon
        // FM never lands in enjoy, so its hip stays at its own idle height.
        std::vector<Mat4> sampled;
        if (!engine::motion_locals(*db, motion, 0, sampled) || !locals("waitD", 0, out) || out.size() != scene_bones.size()) return false;
        for (std::size_t i = 0; i < out.size(); ++i) {
            const int j = scene_bones[i];
            if (j < 0 || std::size_t(j) >= sampled.size()) continue;
            const auto& from = sampled[std::size_t(j)];
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c) out[i](r, c) = from(r, c);
            if (int(i) == hip && !(species == 11 && name == "enjoy")) out[i](3, 1) = from(3, 1);
        }
        return true;
    }

    // The lowest point of the drawn mesh in actor space for bone locals of the
    // form's skeleton: the level a near camera sees (the shadow proxy is the
    // LOD's other child), as the renderer skins it.
    std::optional<float> lowest(const std::vector<Mat4>& locals) {
        if (!scene) {
            scene = std::make_unique<engine::SceneCache>();
            scene_root = model ? scene->node(model) : nullptr;
            if (scene_root) scene_root->runtime_matrix = Mat4{};
        }
        if (!scene_root) return std::nullopt;
        engine::pose_from_locals(skeleton(), locals, scene_pose);
        std::vector<engine::DrawItem> items;
        engine::TraversalContext context;
        context.cache = scene.get();
        context.output = &items;
        context.actor_pose = [this](const engine::Node&, bool) -> const ActorPose* { return &scene_pose; };
        engine::traverse(scene_root, context, Mat4{}, engine::RenderState{}, 0);
        float low = std::numeric_limits<float>::max();
        std::vector<engine::Vec4f> heights; // the palette's matrices' part that makes a height
        for (const auto& item : items) {
            if (!item.geometry || !item.palette || !item.geometry->weight_count) continue;
            const auto& mesh = *item.geometry;
            heights.clear();
            for (const auto& entry : *item.palette) {
                const Mat4 m = entry * item.model;
                heights.push_back({m(0, 1), m(1, 1), m(2, 1), m(3, 1)});
            }
            const std::size_t count = mesh.weight_count;
            for (std::size_t v = 0; v < mesh.positions.size(); ++v) {
                const auto& p = mesh.positions[v];
                float y = 0;
                for (std::size_t k = v * count; k < (v + 1) * count; ++k) {
                    if (mesh.weights[k] == 0 || mesh.blend_indices[k] >= heights.size()) continue;
                    const auto& h = heights[mesh.blend_indices[k]];
                    y += mesh.weights[k] * (p.x * h.x + p.y * h.y + p.z * h.z + h.w);
                }
                low = std::min(low, y);
            }
        }
        return low < std::numeric_limits<float>::max() && std::isfinite(low) ? std::optional<float>(low) : std::nullopt;
    }

    // The keys the floor rows show (a seam's run beyond its end too).
    void plan_curves() {
        curves_planned = true;
        const ClipLengths lengths = [this](std::string_view clip) { return length(clip); };
        for (const auto& row : gesture_table())
            for (const char weapon_class : {'D', 'S', 'A', 'G'}) {
                const auto& shape = gesture_shape(row, species, weapon_class);
                if (!shape.floor) continue;
                for (const auto parts : {shape.parts, shape.get_up})
                    for (const auto& part : parts) {
                        const auto p = make_part(part, weapon_class, lengths);
                        if (p.keys <= 0) continue;
                        const double end = p.first + p.pace * (p.turn > 0 ? p.turn : p.time), run_on = end + p.pace * p.seam;
                        const int first = kFloorSteps * std::max(0, int(std::floor(std::min({p.first, end, run_on}))));
                        const int last = kFloorSteps * std::min(int(p.keys), int(std::ceil(std::max({p.first, end, run_on}))));
                        const auto same = std::find_if(curves.begin(), curves.end(), [&p](const Curve& c) { return c.clip == p.clip; });
                        if (same == curves.end()) {
                            curves.push_back({p.clip, first, last, {}});
                        } else {
                            same->first = std::min(same->first, first);
                            same->last = std::max(same->last, last);
                        }
                    }
            }
    }

    const BoneMap& map(const engine::Skeleton& own) {
        for (const auto& known : maps)
            if (known.names == own.names) return known;
        if (maps.size() >= 8) maps.clear();
        BoneMap made;
        made.names = own.names;
        for (const auto& name : own.names) made.from.push_back(bone_of(skeleton().names, name));
        for (const auto& name : skeleton().names) made.to.push_back(bone_of(own.names, name));
        made.root = bone_of(own.names, kRootBone);
        made.hip = bone_of(own.names, kHipBone);
        maps.push_back(std::move(made));
        return maps.back();
    }

    // The hip's place in the figure's present pose (the idle's when the
    // skeleton has no hip).
    std::optional<Vec3f> hip_place(const BoneMap& bones, const engine::Skeleton& own, std::span<const Mat4> present) {
        Mat4 at;
        if (bones.hip >= 0) {
            at = world_of(own, present, bones.hip);
        } else {
            std::vector<Mat4> idle;
            if (!locals("waitD", 0, idle)) return std::nullopt;
            at = world_of(skeleton(), idle, hip);
        }
        return Vec3f{at(3, 0), at(3, 1), at(3, 2)};
    }

    // One moment laid over `figure`, bone locals of the figure's skeleton.
    // The clips are finished on their own skeleton first: sampled, mixed, the
    // hip put over the feet's place, the body on the floor. Whole locals go
    // over, not only the rotations: some clips move the shoulders, and one
    // that carries no hip height means the p_ package's rest height, which the
    // m_ and q_ models do not share. `opening`: the first part fades in over
    // `figure` as it is. `now` gets the clips' part, on their own skeleton.
    bool lay(const GestureRow& row, const GestureShape& shape, const Moment& moment, const BoneMap& bones, std::optional<Vec3f> place,
             std::vector<Mat4>& figure, std::vector<Mat4>& now) {
        std::vector<Mat4> from;
        if (!locals(moment.now.clip, moment.now.key, now)) return false;
        const bool mixed = !moment.opening && moment.from && moment.weight < 1;
        if (mixed) {
            if (!locals(moment.from->clip, moment.from->key, from)) return false;
            for (std::size_t b = 0; b < now.size(); ++b) now[b] = mix(from[b], now[b], moment.weight);
        }
        if (row.hip_held && place && root >= 0 && hip >= 0) {
            const Mat4 at = world_of(skeleton(), now, hip);
            shift(skeleton(), root, now, {place->x - at(3, 0), 0, place->z - at(3, 2)});
        }
        if (shape.floor && root >= 0) {
            // (A mix of two pictures is on no curve, and the curves may still
            // be missing: the mesh itself then.)
            auto low = mixed ? std::nullopt : floor(moment.now.clip, moment.now.key);
            if (!low) low = lowest(now);
            if (low) shift(skeleton(), root, now, {0, -*low, 0});
        }
        const float weight = moment.opening ? moment.weight : 1.0f;
        for (std::size_t b = 0; b < figure.size(); ++b)
            if (bones.from[b] >= 0) figure[b] = mix(figure[b], now[std::size_t(bones.from[b])], weight);
        return true;
    }

    // A figure that is between its present pose and the gesture (the first
    // part's fade, GestureSpot::weight): the mix of two turned bodies has its
    // hip and its lowest point somewhere else, a rookie on its way to the hand
    // up to 0.4 body heights under the floor. So the hip goes back over its
    // place, and the lowest point stands where `share` (of the gesture) puts it
    // between the present pose's and the floor. `now`: the clips' part, for the
    // bones the figure lacks.
    void settle(const GestureRow& row, const GestureShape& shape, const BoneMap& bones, const engine::Skeleton& own,
                std::span<const Mat4> present, float share, const std::vector<Mat4>& now, std::optional<Vec3f> place,
                std::vector<Mat4>& figure) {
        if (bones.root < 0) return;
        if (row.hip_held && place && bones.hip >= 0) {
            const Mat4 at = world_of(own, figure, bones.hip);
            shift(own, bones.root, figure, {place->x - at(3, 0), 0, place->z - at(3, 2)});
        }
        std::vector<Mat4> idle;
        if (!shape.floor || !locals("waitD", 0, idle)) return;
        // (Measured on the form's own mesh, whatever model the figure has.)
        auto whole = idle;
        for (std::size_t b = 0; b < whole.size(); ++b)
            if (bones.to[b] >= 0) whole[b] = present[std::size_t(bones.to[b])];
        const auto before = lowest(whole);
        for (std::size_t b = 0; b < whole.size(); ++b)
            whole[b] = bones.to[b] >= 0 ? figure[std::size_t(bones.to[b])] : mix(idle[b], now[b], share);
        const auto low = lowest(whole);
        if (before && low) shift(own, bones.root, figure, {0, (1 - share) * *before - *low, 0});
    }

    std::optional<float> floor(std::string_view clip, float key) const {
        if (!curves_ready) return std::nullopt;
        for (const auto& c : curves) {
            if (c.clip != clip || c.low.empty()) continue;
            const float last = float(c.low.size() - 1);
            float at = key * float(kFloorSteps) - float(c.first);
            if (!(at > -1) || !(at < last + 1)) return std::nullopt;
            at = std::clamp(at, 0.0f, last);
            const auto i = std::size_t(at);
            const float part = at - float(i);
            return part > 0 ? c.low[i] * (1 - part) + c.low[i + 1] * part : c.low[i];
        }
        return std::nullopt;
    }

    bool picture(const GestureSpot& spot, const engine::Skeleton& own, std::span<const Mat4> present, GesturePicture& out);
};

GestureForm::GestureForm(int species, std::shared_ptr<const IgbDocument> document) : impl_(std::make_unique<Impl>()) {
    auto& d = *impl_;
    d.species = species;
    d.document = std::move(document);
    const auto* form = form_by_species(species);
    if (!form || !d.document) return;
    try {
        // (The player model's action info, as GhostFigures::model takes it.)
        const auto action = find_info(*d.document, "beAction2Info", form->model);
        if (!action) return;
        if (const auto records = action.list(6); !records.empty() && records.front()) d.model = records.front().ref(11);
        const auto clips = action.ref(8);
        if (!clips) return;
        auto database = std::make_unique<engine::AnimationDatabase>(clips);
        if (!database->skeleton().valid || database->first_clip_name().empty()) return;
        d.root = bone_of(database->skeleton().names, kRootBone);
        d.hip = bone_of(database->skeleton().names, kHipBone);
        d.database = std::move(database);
    } catch (const std::exception&) {
        d.database.reset(); // a damaged package: no gestures for this form
    }
}

GestureForm::~GestureForm() = default;

bool GestureForm::has_scene() const { return bool(impl_->scene_document); }

void GestureForm::attach_scene(std::shared_ptr<const IgbDocument> document) {
    auto& d = *impl_;
    if (!document || !d.database || d.scene_document) return;
    d.scene_document = std::move(document);
    try {
        const auto action = find_info(*d.scene_document, "beAction2Info", {});
        if (!action || !action.ref(8)) return;
        auto db = std::make_unique<engine::AnimationDatabase>(action.ref(8));
        if (!db->skeleton().valid || !db->clip("enjoy") || !db->clip("entr")) return;
        for (const auto& name : d.skeleton().names) d.scene_bones.push_back(bone_of(db->skeleton().names, name));
        d.scene_clips = std::move(db);
    } catch (const std::exception&) {
        d.scene_clips.reset(); // the base gestures are independent of this package
    }
}

bool GestureForm::valid() const { return impl_->database != nullptr; }
int GestureForm::species() const { return impl_->species; }
const engine::Skeleton& GestureForm::skeleton() const { return impl_->database ? impl_->skeleton() : impl_->none; }
int GestureForm::keys(std::string_view clip) const { return impl_->length(clip).keys; }

bool GestureForm::locals(std::string_view clip, float key, std::vector<Mat4>& out) {
    try {
        return impl_->locals(clip, key, out);
    } catch (const std::exception&) {
        return false;
    }
}

bool GestureForm::prepare_floor(int poses) {
    auto& d = *impl_;
    if (d.curves_ready || !d.database) return true;
    try {
        if (!d.curves_planned) d.plan_curves();
        std::vector<Mat4> locals;
        for (; poses > 0 && d.curve < d.curves.size(); --poses) {
            auto& c = d.curves[d.curve];
            std::optional<float> low;
            if (d.locals(c.clip, float(c.first + int(c.low.size())) / float(kFloorSteps), locals)) low = d.lowest(locals);
            if (!low) { // no mesh to measure: this clip keeps its own height
                c.low.clear();
                ++d.curve;
                continue;
            }
            c.low.push_back(*low);
            if (c.first + int(c.low.size()) > c.last) ++d.curve;
        }
        d.curves_ready = d.curve >= d.curves.size();
    } catch (const std::exception&) {
        d.curves.clear();
        d.curves_ready = true;
    }
    return d.curves_ready;
}

std::optional<float> GestureForm::floor(std::string_view clip, float key) const { return impl_->floor(clip, key); }

// ---- A figure's pose

bool GestureForm::Impl::picture(const GestureSpot& spot, const engine::Skeleton& own, std::span<const Mat4> present, GesturePicture& out) {
    const auto* row = find_gesture(spot.id);
    if (!row || !database || present.empty() || present.size() != own.names.size() || own.parent.size() != own.names.size()) return false;
    const auto& shape = gesture_shape(*row, species, spot.weapon_class);
    const auto& bones = map(own);
    const ClipLengths lengths = [this](std::string_view clip) { return length(clip); };
    const auto place = row->hip_held && hip >= 0 ? hip_place(bones, own, present) : std::nullopt;
    std::vector<Mat4> figure(present.begin(), present.end()), now;
    auto moment = play(shape, spot.weapon_class, spot.frame, lengths);
    if (spot.up >= 0) {
        if (shape.get_up.empty()) {
            moment.over = true;
        } else {
            const auto stopped = moment;
            moment = rise(shape, spot.weapon_class, stopped, spot.up, lengths);
            // It fades in from the whole picture of that moment, also one that
            // was still fading in itself.
            if (moment.opening && !lay(*row, shape, stopped, bones, place, figure, now)) return false;
        }
    }
    if (!lay(*row, shape, moment, bones, place, figure, now)) return false;
    const float weight = spot.weight > 0 ? std::min(spot.weight, 1.0f) : 0.0f; // (a NaN: 0)
    if (weight < 1)
        for (std::size_t b = 0; b < figure.size(); ++b) figure[b] = mix(present[b], figure[b], weight);
    if (weight > 0 && (weight < 1 || moment.opening))
        settle(*row, shape, bones, own, present, weight * (moment.opening ? moment.weight : 1.0f), now, place, figure);
    if (!finite(figure)) return false;
    out.locals = std::move(figure);
    out.over = moment.over;
    engine::pose_from_locals(own, out.locals, out.pose);
    return true;
}

bool gesture_picture(GestureForm& form, const GestureSpot& spot, const engine::Skeleton& own, std::span<const Mat4> present,
                     GesturePicture& out) {
    try {
        return form.impl_->picture(spot, own, present, out);
    } catch (const std::exception&) {
        return false; // (unusable math: a present pose that is not finite)
    }
}

std::vector<Mat4> mix_locals(std::span<const Mat4> from, std::span<const Mat4> to, float weight) {
    std::vector<Mat4> out(to.begin(), to.end());
    if (from.size() != to.size()) return out;
    try {
        for (std::size_t b = 0; b < out.size(); ++b) out[b] = mix(from[b], to[b], weight);
    } catch (const std::exception&) {
        out.assign(to.begin(), to.end());
    }
    return out;
}

} // namespace dw4::game
