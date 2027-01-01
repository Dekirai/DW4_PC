#include "extra_form_view.hpp"
#include "form_portrait.hpp"
#include "overhead_labels.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <stb_image.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>

namespace dw4::game {
namespace {

using namespace engine;
constexpr std::size_t max_file = 32 * 1024 * 1024;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct Reader {
    std::span<const std::uint8_t> bytes;

    auto take(std::size_t n) {
        require(n <= bytes.size(), "truncated pack");
        auto result = bytes.first(n);
        bytes = bytes.subspan(n);
        return result;
    }
    std::uint32_t integer() {
        auto p = take(4);
        return p[0] | p[1] << 8 | p[2] << 16 | std::uint32_t(p[3]) << 24;
    }
    std::uint32_t count(std::uint32_t max) {
        const auto n = integer();
        require(n && n <= max, "invalid count");
        return n;
    }
    float number() {
        const auto f = std::bit_cast<float>(integer());
        require(std::isfinite(f) && std::abs(f) <= 1e5f, "invalid coordinate");
        return f;
    }
    Vec3f vec() { return {number(), number(), number()}; }

    void mesh(GeometryData& g, unsigned bones) {
        const auto vertices = count(100000), indices = count(300000);
        require(indices % 3 == 0 && bytes.size() >= 48 * vertices + 4 * indices, "invalid triangles");
        g.weight_count = 2;
        for (unsigned i = 0; i < vertices; ++i) {
            const auto v = vec();
            if (!i) g.bounds_min = g.bounds_max = v;
            auto& lo = g.bounds_min;
            auto& hi = g.bounds_max;
            lo = {std::min(v.x, lo.x), std::min(v.y, lo.y), std::min(v.z, lo.z)};
            hi = {std::max(v.x, hi.x), std::max(v.y, hi.y), std::max(v.z, hi.z)};
            g.positions.push_back(v);
            g.normals.push_back(vec());
            g.texcoords.push_back(number());
            g.texcoords.push_back(number());
            const float a = number(), b = number();
            require(a >= 0 && b >= 0 && std::abs(a + b - 1) < 0.001f, "invalid weights");
            g.weights.push_back(a);
            g.weights.push_back(b);
            for (int j = 0; j < 2; ++j) {
                const auto bone = integer();
                require(bone < bones, "invalid bone index");
                g.blend_indices.push_back(std::uint8_t(bone));
            }
        }
        for (unsigned i = 0; i < indices; ++i) {
            const auto index = integer();
            require(index < vertices, "invalid vertex index");
            g.indices.push_back(index);
        }
        g.valid = true;
    }

    void image(FormImage& image) {
        const auto png = take(count(8 * 1024 * 1024));
        int w{}, h{}, channels{};
        const int n = int(png.size());
        require(stbi_info_from_memory(png.data(), n, &w, &h, &channels) && w > 0 && h > 0 && w <= 2048 && h <= 2048,
                "invalid image size");
        std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> rgba(
            stbi_load_from_memory(png.data(), n, &image.width, &image.height, &channels, 4), stbi_image_free);
        require(rgba && image.width == w && image.height == h, "invalid PNG");
        image.pixels.assign(rgba.get(), rgba.get() + 4 * w * h);
    }
};

// The retail action still owns travel, collisions, weapon effects and hit
// frames. Fit the longer imported attacks inside the driver's action window.
struct Motion {
    std::string_view code;
    int ticks{}; // zero uses the authored duration at 60 simulation steps/s
    bool loop{};
};

Motion motion(std::string_view sequence) {
    if (sequence == "SQ_WALK" || sequence == "SQ_DEMOWALK" || sequence == "SQ_MOVE") return {"br01", 0, true};
    if (sequence == "SQ_ATCK2" || sequence == "SQ_ATCKTM") return {"ba02", 38};
    if (sequence == "SQ_ATCK3") return {"ba02", 27};
    if (sequence.starts_with("SQ_ATCK")) return {"ba01", 24};
    if (sequence == "SQ_JUMP" || sequence == "SQ_FALL") return {"bb01"};
    if (sequence == "SQ_GUARD" || sequence == "SQ_GUARD2") return {"bg01", 16};
    if (sequence == "SQ_LDMG") return {"bd02", 30};
    if (sequence == "SQ_DDMG" || sequence == "SQ_DEAD") return {"bd02", 35};
    if (sequence == "SQ_CMBK") return {"bd03", 55};
    if (sequence.find("DMG") != std::string_view::npos || sequence == "SQ_STUN") return {"bd01", 22};
    if (sequence == "SQ_WAZA") return {"bs01", 48};
    if (sequence == "SQ_ITEM" || sequence == "SQ_LVUP") return {"bv01", 44};
    if (sequence.starts_with("SQ_ENTR") || sequence == "SQ_DEMOWAIT") return {"fe01", 0, true};
    return {"bn01", 0, true};
}

// The imported fan hand is already closed. Its partner has the same
// wrist seam but open fingers, all on the same joint. Mirror the closed
// hand's triangles, including the nails, only on the two-weapon mesh.
// Leave foreign layouts (and the unarmed model) untouched.
constexpr unsigned kRight = 39, kLeft = 25, kBones = 61;
bool paired_hands(GeometryData& mesh) {
    std::vector<std::uint32_t> left, right;
    for (std::size_t i = 0; i < mesh.positions.size(); ++i) {
        const auto bone = mesh.blend_indices[2 * i];
        if (bone == kLeft || bone == kRight) {
            if (mesh.weights[2 * i] != 1.f) return false;
            (bone == kLeft ? left : right).push_back(std::uint32_t(i));
        }
    }
    if (left.size() != 489 || right.size() != left.size()) return false;
    const auto mirror = [](Vec3f v) { return Vec3f{-v.x, v.y, v.z}; };
    std::vector<std::uint32_t> twin(mesh.positions.size());
    for (std::size_t i = 0; i < right.size(); ++i) {
        const auto a = right[i], b = left[i];
        twin[a] = b;
        if (mesh.positions[b].x < .0676f && length(mirror(mesh.positions[a]) - mesh.positions[b]) > .00001f)
            return false;
    }
    std::vector<std::uint32_t> triangles;
    triangles.reserve(mesh.indices.size());
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        const auto a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
        const auto all = [&](unsigned hand) {
            return mesh.blend_indices[2 * a] == hand && mesh.blend_indices[2 * b] == hand && mesh.blend_indices[2 * c] == hand;
        };
        if (!all(kLeft)) triangles.insert(triangles.end(), {a, b, c});
        if (all(kRight)) triangles.insert(triangles.end(), {twin[a], twin[c], twin[b]});
    }
    if (triangles.size() != mesh.indices.size()) return false;
    mesh.indices = std::move(triangles);
    for (auto i : right) {
        const auto j = twin[i];
        mesh.positions[j] = mirror(mesh.positions[i]);
        mesh.normals[j] = mirror(mesh.normals[i]);
        for (int k = 0; k < 2; ++k) mesh.texcoords[2 * j + k] = mesh.texcoords[2 * i + k];
    }
    return true;
}

void bind_grip(GeometryData& mesh, bool paired) {
    for (std::size_t i = 0; i < mesh.positions.size(); ++i) {
        const auto bone = mesh.blend_indices[2 * i];
        if (bone != kRight && !(paired && bone == kLeft)) continue;
        // The wrist rim stays on its original joint. Turn the knuckles
        // and fingers with the handle, blending over the base of the palm.
        const float turn = std::clamp((std::abs(mesh.positions[i].x) - .0676f) / .004f, 0.f, 1.f);
        // The GL skinning loop ends at the first zero weight and takes
        // the normal from the first joint. Keep the stronger one first,
        // especially at the fingertips where the old joint has no weight.
        const auto grip = std::uint8_t(kBones + (bone == kLeft));
        const bool closed = turn >= .5f;
        mesh.weights[2 * i] = closed ? turn : 1.f - turn;
        mesh.weights[2 * i + 1] = closed ? 1.f - turn : turn;
        mesh.blend_indices[2 * i] = closed ? grip : bone;
        mesh.blend_indices[2 * i + 1] = closed ? bone : grip;
    }
}
} // namespace

bool ExtraFormView::load(std::span<const std::uint8_t> data) {
    if (loaded()) return true;
    try {
        require(!data.empty() && data.size() <= max_file, "invalid size");
        ExtraFormView candidate;
        candidate.decode(data);
        *this = std::move(candidate);
        std::clog << "Kuzuhamon Maid Mode: " << bones_ << " bones, " << clips_.size() << " motions loaded\n";
        return true;
    } catch (const std::exception& error) {
        std::cerr << "Kuzuhamon Maid Mode disabled: " << error.what() << '\n';
        return false;
    }
}

void ExtraFormView::decode(std::span<const std::uint8_t> bytes) {
    Reader in{bytes};
    const auto magic = in.take(8);
    require(std::equal(magic.begin(), magic.end(), "DW4FORM1") && in.integer() == extra_forms::kuzuhamon, "wrong pack or ID");
    const auto bones = in.count(128);
    bones_ = bones;
    parts_.resize(in.count(32));
    const auto clips = in.count(64);
    for (auto& part : parts_) {
        const auto flags = in.integer();
        part.image = in.integer();
        require(flags <= 1 && part.image < images_.size(), "unknown material");
        part.prop = flags == 1;
        in.mesh(part.mesh, bones);
        if (!part.prop && bones == kBones) {
            auto paired = std::make_unique<GeometryData>(part.mesh);
            if (paired_hands(*paired)) {
                part.single = std::make_unique<GeometryData>(part.mesh);
                part.paired = std::move(paired);
                bind_grip(*part.single, false);
                bind_grip(*part.paired, true);
                grip_mesh_ = true;
            }
        }
    }
    for (auto& image : images_) in.image(image);
    for (unsigned i = 0; i < clips; ++i) {
        const auto name = in.take(8);
        const std::string code(name.begin(), std::find(name.begin(), name.end(), 0));
        auto [it, fresh] = clips_.try_emplace(code);
        require(fresh && !code.empty(), "invalid motion name");
        auto& clip = it->second;
        const auto frames = in.count(3600);
        clip.duration = in.number();
        require(frames >= 2 && clip.duration > 0.001f && clip.duration <= 120 && in.bytes.size() >= 48 * bones * frames,
                "invalid motion");
        clip.samples.resize(bones * frames);
        // Converter stores the three rows of a column-vector affine map.
        for (auto& matrix : clip.samples)
            for (int row = 0; row < 3; ++row)
                for (int column = 0; column < 4; ++column) matrix(column, row) = in.number();
    }
    for (auto code : {"bn01", "br01", "ba01", "ba02", "bb01", "bg01", "bd01", "bd02", "bd03", "bs01", "bv01", "fe01"})
        require(clips_.contains(code), "missing motion");
    require(in.bytes.empty(), "unexpected pack tail");
    std::vector<PortraitPart> parts;
    for (const auto& part : parts_) parts.push_back({&part.mesh, &images_[part.image]});
    portrait_ = form_portrait(parts, std::span(clips_.at("bn01").samples).first(bones_));
}

namespace {
using Pose = std::vector<Mat4>;

void fade(Pose& pose, const Pose& from, float weight) {
    for (std::size_t i = 0; i < pose.size(); ++i)
        for (std::size_t j = 0; j < pose[i].m.size(); ++j)
            pose[i].m[j] = std::lerp(from[i].m[j], pose[i].m[j], weight);
}

void move_pose(Pose& pose, const Mat4& transform) {
    for (auto& m : pose) m = m * transform;
}

// Axis of the fan through the closed fingers in the imported bind pose.
Vec3f palm(const Mat4& hand, bool left) {
    return transform_point({left ? .07442f : -.07442f, .15199f, -.00125f}, hand);
}
Mat4 close_hand(const Pose& pose, bool left, bool sockets, int skill) {
    const auto& hand = pose[left ? kLeft : kRight];
    const auto wrist = transform_point({left ? .0672f : -.0672f, .153f, -.001f}, hand);
    const auto from = normalize(transform_point({left ? .204f : -.204f, .011f, .979f}, hand) - transform_point({}, hand));
    const bool horizontal = skill == 4 || skill == 5;
    const auto& socket = pose[left ? 60 : 59];
    const int row = horizontal ? 1 : 2;
    auto to = normalize(Vec3f{socket(row, 0), socket(row, 1), socket(row, 2)});
    if (!sockets) to = horizontal ? Vec3f{0, 1, 0} : from;
    // Swing around the wrist, preserving the forearm twist. During a
    // crossfade do not let an opposed pair of axes produce a zero quaternion.
    auto axis = cross(from, to);
    float w = 1.f + dot(from, to);
    if (w < .00001f) {
        axis = cross(from, std::abs(from.x) < .8f ? Vec3f{1, 0, 0} : Vec3f{0, 1, 0});
        w = 0;
    }
    const float scale = 1.f / std::sqrt(dot(axis, axis) + w * w);
    const auto turn = quaternion_matrix(axis.x * scale, axis.y * scale, axis.z * scale, w * scale);
    return hand * translation(-wrist.x, -wrist.y, -wrist.z) * turn * translation(wrist.x, wrist.y, wrist.z);
}
} // namespace

void ExtraFormView::sample(const Clip& clip, double progress, Pose& pose) const {
    const auto end = clip.samples.size() / bones_ - 1;
    const double pos = double(end) * std::clamp(progress, 0.0, 1.0);
    const auto first = std::size_t(pos);
    const auto next = std::min(end, first + 1);
    const auto fraction = float(pos - double(first));
    pose.resize(bones_);
    for (std::size_t i = 0; i < bones_; ++i) {
        const auto& a = clip.samples[first * bones_ + i];
        const auto& b = clip.samples[next * bones_ + i];
        for (std::size_t j = 0; j < a.m.size(); ++j)
            pose[i].m[j] = std::lerp(a.m[j], b.m[j], fraction);
    }
}

void ExtraFormView::gesture_pose(Pose& pose, const GestureSpot& spot) const {
    const auto moment = maid_gesture_moment(spot);
    const auto take = [&](const GestureKey& key, Pose& out) {
        sample(clips_.at(key.clip), double(key.key) / maid_last_key(key.clip), out);
    };
    Pose current;
    take(moment.now, current);
    if (moment.from) {
        Pose from;
        take(*moment.from, from);
        fade(current, from, moment.weight);
    } else fade(current, pose, moment.weight);
    // Spin in place. The somersault turns twice around the airborne hips.
    if (spot.id == 4 || spot.id == 6) {
        const bool flip = spot.id == 6;
        constexpr float pi = 3.14159265f;
        const float turn = float(std::clamp(spot.frame / std::max(1, maid_gesture_frames(spot.id) - 1), 0.0, 1.0));
        const float half = pi * (flip ? 2 : 1) * turn;
        const float y = flip ? transform_point({0, .1f, 0}, current.front()).y : 0;
        move_pose(current, translation(0, -y, 0) *
                  quaternion_matrix(flip ? std::sin(half) : 0, flip ? 0 : std::sin(half), 0, std::cos(half)) * translation(0, y, 0));
    }
    if (spot.id == 8 || spot.id == 9 || spot.id == 11) ground_pose(current);
    fade(current, pose, spot.weight);
    pose.swap(current);
}

// The down and get-up clips have no ground correction in the pack.
// Lift only the part below the floor, including the hanging sleeves.
void ExtraFormView::ground_pose(Pose& current) const {
    if (grip_mesh_) {
        float bottom = 0;
        for (const auto& part : parts_) {
            if (part.prop) continue;
            const auto& g = part.mesh;
            for (std::size_t i = 0; i < g.positions.size(); ++i) {
                const auto y = [&](std::size_t k) {
                    return g.weights[k] * transform_point(g.positions[i], current[g.blend_indices[k]]).y;
                };
                bottom = std::min(bottom, y(2 * i) + y(2 * i + 1));
            }
        }
        if (bottom < 0) move_pose(current, translation(0, -bottom, 0));
    }
}

void ExtraFormView::animate(Player& p, const Node* node, std::string_view sequence,
                            std::uint32_t serial, std::uint64_t frame, int skill, bool dual, Phase phase, const GestureSpot& gesture) const {
    auto action = motion(sequence);
    // The driver stays in SQ_LDMG for both the fall and the recovery.
    // Follow its actual last clip so a stun or a pause cannot end the fall early.
    if (phase == Phase::getting_up) action = {"bd03", 15};
    auto take = clips_.find(action.code);
    const char variant = action.code == "bn01" ? 'i' : action.code == "br01" ? 'r'
                       : action.code == "ba01" ? 'a' : action.code == "ba02" ? 'b' : 0;
    bool use_sockets = false;
    if (variant && bones_ == 61 && skill >= 0 && skill < 6) {
        const char key[] = {'w', char('0' + skill), char(dual ? '1' : '0'), variant, 0};
        if (const auto found = clips_.find(key); found != clips_.end()) {
            take = found;
            use_sockets = true;
            if (variant == 'a') {
                // SQ_ATCK1 lengths of the six retail driver skill families.
                constexpr int ticks[2][6] = {{29, 23, 17, 23, 37, 43}, {44, 32, 27, 32, 37, 43}};
                action.ticks = ticks[dual][skill];
            }
        }
    }
    const auto& clip = take->second;
    if (p.node != AddressKey(node) || p.last > frame || frame - p.last > 120) p = {};
    const bool jump = action.code == "bb01";
    if (sequence == "SQ_ATCK1" && p.serial == serial && phase == Phase::normal &&
        (p.phase == Phase::full || p.phase == Phase::release)) phase = Phase::release;
    const bool change = p.phase != phase;
    if (change) p.phase_start = frame;
    if (p.clip != &clip || (!action.loop && !jump && p.serial != serial) ||
        (change && (phase == Phase::charging || phase == Phase::release))) {
        p.start = frame;
        p.previous = p.base;
        p.node = AddressKey(node);
        p.serial = serial;
        p.clip = &clip;
    }
    p.phase = phase;
    p.last = frame;
    const auto elapsed = frame - p.start;
    const double t = double(elapsed) / (action.ticks ? action.ticks : clip.duration * 60.0);
    double progress = action.loop ? t - std::floor(t) : std::min(t, 1.0);
    // SQ_ATCK1 keeps its serial through the charge waits. The heavy
    // swing continues in SQ_ATCKTM. A tap never reaches those waits.
    if (phase == Phase::charging) progress = .04 + .15 * std::min(1.0, double(elapsed) / 60.0);
    if (phase == Phase::full) progress = .19 + .009 * std::sin(double(frame - p.phase_start) * .17);
    if (phase == Phase::release) progress = .19 + .81 * t;
    if (jump) {
        // A fall can select a new sequence while the same jump is still
        // in flight. Hold the suspended pose until the actor descends.
        progress = phase == Phase::falling ? .5 + .32 * std::min(1.0, double(frame - p.phase_start) / 16.0)
                                           : .5 * std::min(1.0, double(elapsed) / 16.0);
    }
    auto pose = std::make_shared<Pose>();
    sample(clip, progress, *pose);
    if (jump) {
        // bb01 includes its own launch. The actor already supplies the
        // whole flight path. Keep the legs tucking beneath the hip.
        constexpr Vec3f hip{0, .1f, 0};
        const auto delta = transform_point(hip, clip.samples.front()) - transform_point(hip, pose->front());
        move_pose(*pose, translation(delta.x, delta.y, delta.z));
    }
    const auto blend = phase == Phase::release ? 2u : 5u;
    if (elapsed >= blend) p.previous.reset();
    if (p.previous) fade(*pose, *p.previous, float(elapsed) / blend);
    if (sequence == "SQ_LDMG") ground_pose(*pose);
    p.base = pose;
    const auto* row = find_gesture(gesture.id);
    p.hide_weapon = row && row->weapon_hidden && gesture.weight > 0;
    p.use_sockets = use_sockets && !row;
    p.paired = dual;
    if (row || (grip_mesh_ && skill >= 0)) {
        pose = std::make_shared<Pose>(*p.base);
        if (row) gesture_pose(*pose, gesture);
        if (grip_mesh_ && skill >= 0 && !p.hide_weapon) {
            pose->push_back(close_hand(*pose, false, p.use_sockets, skill));
            if (dual) pose->push_back(close_hand(*pose, true, p.use_sockets, skill));
        }
    }
    p.pose = std::move(pose);
}

namespace {
// DW4FORM1 stores skin matrices including the inverse bind. The source rig
// has one prop socket. The opposite grip is on the mirrored wrist. Rebuild
// unit axes after blending so the model scale never enlarges a retail weapon.
Mat4 weapon_grip(const std::vector<Mat4>& pose, bool sockets, bool closed, bool left, int skill,
                 std::string_view model, const GeometryData& mesh) {
    // The last two matrices in a weapon take are the baked right and left
    // sockets. Original motions and older packs use the two hand joints.
    const auto& joint = pose[sockets ? (left ? 60 : 59) : (left ? 25 : 40)];
    const auto hand = kBones + unsigned(left);
    const auto center = closed ? palm(pose[hand], left) : sockets ? transform_point({}, joint)
                         : transform_point({left ? 0.07518f : -0.07518f, left ? 0.151f : 0.14437f, -0.00112f}, joint);
    auto axis = [&](int row) { return normalize({joint(row, 0), joint(row, 1), joint(row, 2)}); };
    Vec3f x = axis(0), z = axis(2);
    if (closed && !sockets) {
        z = normalize(transform_point({left ? .204f : -.204f, .011f, .979f}, pose[hand]) - transform_point({}, pose[hand]));
    } else if (left && !sockets) z = normalize(z + x * 0.8f);
    if (skill == 4 || skill == 5) {
        // Pistols and claws extend along X. Some left parts are mirrored
        // geometry, others reuse the right mesh behind a half turn.
        const float side = left ? 1.0f : -1.0f;
        const float sign = mesh.bounds_max.x > -mesh.bounds_min.x ? 1.0f : -1.0f;
        const auto forward = sockets ? z : skill == 4 ? Vec3f{0, 0, 1}
                                : normalize(Vec3f{side * 0.35f, -0.2f, 1} + axis(0) * (side * 0.55f));
        x = forward * sign;
        z = sockets ? axis(1) : Vec3f{0, 1, 0};
    }
    // The axe's cutting edge faces the opposite side of the imported
    // hand. Roll it half a turn around the haft, keeping its tip and grip.
    // The starter axe uses the common model. Mauls share its skill.
    if (model.starts_with("w_axe") || (skill == 0 && model.starts_with("w_common"))) x = x * -1.f;
    const auto y = normalize(cross(z, x));
    x = normalize(cross(y, z));
    // The two rigs stand about 14 units tall, but the upper arms start
    // 1.77 units apart on this rig versus 3.80 on WereGarurumon. Give
    // paired guns and claws some extra width for the overhead camera.
    const float size = skill == 4 || skill == 5 ? 0.55f : 0.66f;
    const Mat4 grip{{x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, center.x, center.y, center.z, 1}};
    return scaling(size, size, size) * grip;
}
} // namespace

void ExtraFormView::substitute(const Player& p, const Node* node, int skill, std::string_view weapon_name,
                               std::vector<DrawItem>& items, float lift) const {
    // Match the exact instance, never the actor's asset name. Agumon may be
    // standing next to Kuzuhamon in the same scene.
    auto belongs = [&](const DrawItem& item) { return item.owner == node; };
    auto body = std::find_if(items.begin(), items.end(), [&](const DrawItem& item) {
        return belongs(item) && item.palette;
    });
    if (body == items.end()) return;
    DrawItem draw = *body;
    draw.palette = p.pose;
    draw.model = node->runtime_matrix ? *node->runtime_matrix : node->matrix;
    draw.model(3, 1) += lift;
    auto weapon = [&](const DrawItem& item) {
        return item.attachment && item.geometry && p.pose->size() > 40 &&
               (item.attachment->name == "RArm04" || item.attachment->name == "LArm04");
    };
    bool equipped = p.hide_weapon;
    for (auto& item : items) {
        if (p.hide_weapon || !belongs(item) || !weapon(item)) continue;
        const bool left = item.attachment->name == "LArm04";
        const bool closed = grip_mesh_ && p.pose->size() > kBones + unsigned(left);
        item.model = weapon_grip(*p.pose, p.use_sockets, closed, left, skill, weapon_name, *item.geometry) * draw.model;
        equipped = true;
    }
    const auto offset = std::find_if(items.begin(), items.end(), belongs) - items.begin();
    std::erase_if(items, [&](const DrawItem& item) { return belongs(item) && (p.hide_weapon || !weapon(item)); });
    auto& s = draw.state;
    s.vertex_blend = s.texture_enabled = s.alpha_test = true;
    s.alpha_func = 4;
    s.alpha_ref = 0.1f;
    s.cull_enabled = s.lighting = false;
    s.texture = nullptr;
    s.texture_matrix.reset();
    s.texcoord_source = 0;
    s.color = {1, 1, 1, 1};
    const auto key = draw.instance;
    const auto count = std::count_if(parts_.begin(), parts_.end(), [&](const Part& part) { return !equipped || !part.prop; });
    auto at = items.insert(items.begin() + offset, std::size_t(count), draw);
    for (std::size_t i = 0; i < parts_.size(); ++i) {
        if (equipped && parts_[i].prop) continue;
        at->geometry = &parts_[i].mesh;
        if (parts_[i].single && p.pose->size() > kBones)
            at->geometry = p.paired ? parts_[i].paired.get() : parts_[i].single.get();
        at->state.form_image = &images_[parts_[i].image];
        at->instance = key ^ ((i + 1) * 0x9e3779b97f4a7c15ull);
        ++at;
    }
}

namespace {
// Each player's panel has its own model but uses one cell of the original
// charaicon atlas. Preserve the panel animation and fit the full portrait
// into the cell's UV rectangle (including in a local multiplayer game).
void panel_portrait(const Node* owner, const FormImage& portrait, std::vector<DrawItem>& items) {
    if (portrait.pixels.empty()) return;
    for (auto& item : items) {
        if (!item.owner || !item.geometry) continue;
        if (owner ? item.owner != owner : item.owner->portrait_species != extra_forms::kuzuhamon) continue;
        // In the title stage the atlas has no filename.
        if (!item.node || (item.node->name != "icon" && item.node->name != "kao" && item.node->name != "kaoShape")) continue;
        const auto& uv = item.geometry->texcoords;
        if (uv.size() < 6) continue;
        Mat4 matrix;
        for (std::size_t k = 0; k < 2; ++k) {
            float lo = uv[k], hi = uv[k];
            for (std::size_t i = k + 2; i < uv.size(); i += 2) {
                lo = std::min(lo, uv[i]);
                hi = std::max(hi, uv[i]);
            }
            if (hi <= lo) return;
            matrix(int(k), int(k)) = 1.0f / (hi - lo);
            matrix(3, int(k)) = -lo / (hi - lo);
        }
        // The panel's atlas runs bottom to top. Our portrait starts at the top.
        matrix(1, 1) = -matrix(1, 1);
        matrix(3, 1) = 1.0f - matrix(3, 1);
        item.state.texture = nullptr;
        item.state.form_image = &portrait;
        item.state.texture_matrix = matrix;
    }
}

// Measure the actual front rim in the weapon mesh. Some paired weapons
// mirror X in the mesh, others attach a second copy of the right part.
std::optional<float> strike_height(const std::vector<DrawItem>& items, const Node* actor,
                                   bool shot, bool claw, bool second) {
    struct Hand {
        float reach{}, height{};
    };
    Hand right, left;
    for (const auto& item : items) {
        if (item.owner != actor || !item.geometry || !item.attachment) continue;
        const auto& joint = item.attachment->name;
        if (joint != "RArm04" && joint != "LArm04") continue;
        auto& hand = joint == "LArm04" ? left : right;
        const auto& mesh = *item.geometry;
        const bool along_x = shot || claw;
        const float tip = along_x ? (mesh.bounds_max.x > -mesh.bounds_min.x ? mesh.bounds_max.x : mesh.bounds_min.x)
                                  : mesh.bounds_max.z;
        if (std::abs(tip) <= hand.reach) continue;
        float sum = 0;
        int n = 0;
        for (const auto& v : mesh.positions) {
            if (std::abs((along_x ? v.x : v.z) - tip) > .12f) continue;
            sum += transform_point(v, item.model).y;
            ++n;
        }
        if (!n) continue;
        // A sweep crosses the cutting edge. A projectile leaves the muzzle.
        hand = {std::abs(tip), std::lerp(item.model(3, 1), sum / float(n), shot ? 1.f : .65f)};
    }
    if (!right.reach && !left.reach) return std::nullopt;
    if (shot && right.reach && left.reach) return (right.height + left.height) * .5f;
    return ((second && left.reach) || !right.reach) ? left.height : right.height;
}
} // namespace

void ExtraFormView::align_attacks(const ModelCtrlManager& models, std::vector<DrawItem>& items, std::uint64_t frame) {
    // The retail controller still owns aiming, collision and damage. Only
    // retarget the weapon's own draws. Leave impact, charge and spell FX
    // where the simulation put them, including ground strikes (SQ_IMP).
    for (const auto& ram : models.rams()) {
        if (!ram->generated || !ram->node || ram->owner_index < 0 || ram->owner_index >= 4 ||
            ram->owner_name != extra_forms::actor || ram->attach_index != ram->owner_index ||
            ram->attach_name != ram->owner_name) continue;
        auto& p = players_[std::size_t(ram->owner_index)];
        const auto* actor = models.player(ram->owner_index);
        if (!actor || !actor->node || p.node != AddressKey(actor->node) || p.last != frame) continue;
        const bool shot = ram->info_name == "x_100gunv01";
        const bool claw = ram->info_name == "x_100armv01";
        if (!shot && !claw && ram->info_name != "x_100slashv01") continue;
        const auto& seq = ram->seq_name;
        const bool ending = seq == "SQ_ERAS";
        if (!ending && !seq.starts_with("SQ_ATCK")) continue;
        auto owns = [&](const DrawItem& item) { return item.owner == ram->node; };
        auto first = std::find_if(items.begin(), items.end(), owns);
        if (first == items.end()) continue;
        const auto pos = transform_point({}, ram->node->matrix);
        auto at = std::find_if(p.attacks.begin(), p.attacks.end(), [&](const Attack& a) {
            return a.node == AddressKey(ram->node) && (a.serial == ram->sequence_serial || (ending && a.serial + 1 == ram->sequence_serial));
        });
        if (at == p.attacks.end()) {
            if (ending) continue;
            const bool second = claw ? seq == "SQ_ATCK02"
                                     : seq == "SQ_ATCK03" || seq == "SQ_ATCK06" || seq == "SQ_ATCK09";
            const auto y = strike_height(items, actor->node, shot, claw, second);
            if (!y) continue;
            // Pooled model nodes are reused, even by successive swings of
            // the same pair. Anchor once per visible sequence, before recoil.
            if (shot && length(pos - transform_point({}, actor->node->matrix)) > 20.f) continue;
            p.attacks.push_back({AddressKey(ram->node), ram->sequence_serial, frame, pos, *y - first->model(3, 1)});
            at = p.attacks.end() - 1;
        }
        at->last = frame;
        // Both luminous bolts are one mesh. Ease the launch offset back
        // into the game's flight path without dragging it with the player.
        const float t = shot ? std::clamp((length(pos - at->origin) - 4.f) / 30.f, 0.f, 1.f) : 0.f;
        const float dy = at->lift * (1.f - t*t*(3.f - 2.f*t));
        // The original swipe extends well past the end of the shortened
        // weapon. Scale the entire arc around its authored pivot, preserving
        // the spacing of the three streaks and their animated rotation.
        const float radius = shot ? 1.f : claw ? .72f : .66f;
        const Vec3f pivot{pos.x, first->model(3, 1), pos.z};
        for (auto it = first; it != items.end(); ++it) {
            if (!owns(*it)) continue;
            auto& m = it->model;
            if (!shot) {
                m = m * translation(-pivot.x, -pivot.y, -pivot.z) * scaling(radius, radius, radius) *
                    translation(pivot.x, pivot.y, pivot.z);
            }
            m(3, 1) += dy;
        }
    }
    for (auto& p : players_)
        std::erase_if(p.attacks, [frame](const Attack& a) { return a.last > frame || frame - a.last > 12; });
}

namespace {
// PRESENCE2 carries the actor's current MOTIONSET clip rather than its
// controller sequence. The hub's driver uses the same actions for each
// weapon suffix (waitD, waitS, runG, jumpA01 etc.).
std::string_view ghost_sequence(std::string_view clip) {
    if (clip.starts_with("run")) return "SQ_WALK";
    if (clip.starts_with("jump")) return "SQ_JUMP";
    if (clip.starts_with("guard")) return "SQ_GUARD";
    if (clip.starts_with("dead")) return "SQ_DEAD";
    if (clip.starts_with("ldmg")) return "SQ_LDMG";
    if (clip.starts_with("stun") || clip.starts_with("sdmg")) return "SQ_STUN";
    if (clip.starts_with("item")) return "SQ_ITEM";
    if (clip == "fireD" || clip == "spellD") return "SQ_WAZA";
    if (clip.starts_with("vatc") || clip.starts_with("hatc") || clip.starts_with("katc") || clip.starts_with("batc"))
        return clip.ends_with("2") ? "SQ_ATCK2" : clip.ends_with("3") ? "SQ_ATCK3" : "SQ_ATCK1";
    return "SQ_WAIT";
}

std::pair<bool, bool> equipped_hands(const Node* actor, const std::vector<DrawItem>& items) {
    bool right = false, left = false;
    for (const auto& item : items) {
        if (item.owner != actor || !item.attachment) continue;
        right |= item.attachment->name == "RArm04";
        left |= item.attachment->name == "LArm04";
    }
    return {right, left};
}
} // namespace

ExtraFormView::GhostPlayback ExtraFormView::ghost_playback(const Engine& engine) const {
    if (!loaded()) return {};
    return [this, &engine, cursor = Player{}, last_weapon = std::string{}, skill = -1]
           (const Node* actor, std::string_view clip, std::string_view weapon, std::uint64_t frame,
            const GestureSpot& gesture, std::vector<DrawItem>& items) mutable {
        const auto [right, left] = equipped_hands(actor, items);
        // Consult only the local weapon table and only once per change.
        // No network-provided clip, model or skill is a private pack path.
        if (right && weapon != last_weapon) {
            const auto* db = engine.get<DatabaseManager>();
            if (db && db->rows("weapon")) {
                last_weapon = weapon;
                const int row = db->find_row("weapon", "MODEL", weapon);
                skill = row < 0 ? -1 : db->number("weapon", row, "SKILL").value_or(-1);
            }
        }
        const int equipped = right && weapon == last_weapon ? skill : -1;
        const auto sequence = ghost_sequence(clip);
        const auto phase = sequence == "SQ_LDMG" && clip.ends_with("06") ? Phase::getting_up :
                           sequence != "SQ_JUMP" ? Phase::normal : clip.ends_with("01") ? Phase::rising : Phase::falling;
        animate(cursor, actor, sequence, 0, frame, equipped, left, phase, gesture);
        substitute(cursor, actor, equipped, weapon, items);
    };
}

std::string ExtraFormView::missing_model(const Engine& engine) {
    if (missing_told_ || loaded() || !engine.extra_forms_enabled()) return {};
    const auto* sys = engine.get<GameSystem>();
    if (!sys) return {};
    for (int slot = 0; slot < 4; ++slot) {
        const auto& player = sys->players[std::size_t(slot)];
        if (!player.joined || !engine.extra_forms_enabled(slot) || player.stats.species != extra_forms::kuzuhamon) continue;
        missing_told_ = true;
        return std::string(extra_forms::name) + " has no model here and looks like Agumon. She plays and saves as usual.";
    }
    return {};
}

void ExtraFormView::replace(Engine& engine, std::vector<DrawItem>& items, ShadowFrame& shadow,
                            std::span<const GestureSpot> gestures) {
    auto* sys = engine.get<GameSystem>();
    auto* models = engine.get<ModelCtrlManager>();
    // (Offline a save window may show her while nobody in the game is her.)
    if (!sys || !models || !loaded() || (engine.online().enabled && !engine.extra_forms_enabled())) return;
    panel_portrait(nullptr, portrait_, items); // the selected box in the save or load window
    for (int slot = 0; slot < 4; ++slot) {
        auto& p = players_[std::size_t(slot)];
        const auto& player = sys->players[std::size_t(slot)];
        const auto* actor = models->player(slot);
        if (player.joined && engine.extra_forms_enabled(slot) && player.stats.species == extra_forms::kuzuhamon) {
            for (auto name : {"i_stpnl02", "i_stdigiface"}) {
                const auto* panel = models->find(name, slot);
                if (panel && panel->generated && panel->node) panel_portrait(panel->node, portrait_, items);
            }
        } else {
            p = {};
            continue;
        }
        if (!actor || !actor->node) {
            p = {};
            continue;
        }
        const auto [right, left] = equipped_hands(actor->node, items);
        Phase phase = Phase::normal;
        float lift = 0;
        if (actor->seq_name == "SQ_ATCK1") {
            if (actor->wait_name == "Atck02") phase = Phase::charging;
            if (actor->wait_name == "Atck03") phase = Phase::full;
        } else if (actor->seq_name == "SQ_ATCKTM") {
            // This leap is in the driver's skeleton. Its origin stays on
            // the ground. Follow the same rise as the name tag, with no
            // smoothing or hold, so the heavy hit lands on the right tick.
            phase = Phase::release;
            if (const auto head = player_head_joint(engine, actor->info_name, slot, *actor->node))
                lift = form_head_rise(extra_forms::kuzuhamon, head->y - actor->node->matrix(3, 1));
        } else if (actor->seq_name == "SQ_LDMG") {
            if (const auto* actions = engine.get<ActionManager>()) {
                const auto* action = actions->find(player.digimon, slot);
                if (action && action->motion.clip.ends_with("06")) phase = Phase::getting_up;
            }
        } else if (actor->seq_name == "SQ_JUMP" || actor->seq_name == "SQ_FALL") {
            const auto vertical = actor->channels.states()[1];
            phase = actor->seq_name == "SQ_FALL" || (vertical.active && vertical.mode == MotionMode::accelerate_negative)
                        ? Phase::falling : Phase::rising;
        }
        const auto gesture = std::size_t(slot) < gestures.size() ? gestures[std::size_t(slot)] : GestureSpot{};
        animate(p, actor->node, actor->seq_name, actor->sequence_serial, engine.frame(),
                right ? player.stats.weapon_skill_no : -1, left, phase, gesture);
        substitute(p, actor->node, player.stats.weapon_skill_no, player.weapons[0], items, lift);
        substitute(p, actor->node, player.stats.weapon_skill_no, player.weapons[0], shadow.casters, lift);
    }
    if (std::any_of(players_.begin(), players_.end(), [](const Player& p) { return !p.node.empty(); }))
        align_attacks(*models, items, engine.frame());
}

} // namespace dw4::game
