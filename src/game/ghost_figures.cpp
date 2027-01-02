#include "ghost_figures.hpp"

#include "gesture_pose.hpp"
#include "vr_rig.hpp"
#include "overhead_labels.hpp"
#include "presence_data.hpp"

#include "dw4/engine/extra_forms.hpp"
#include "dw4/engine/igb_view.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/host_alloc.hpp"
#include "dw4/igb_document.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <exception>

#ifdef DW4_GHOST_PROBE
#include <chrono>
#include <cstdlib>
#endif

namespace dw4::game {

using engine::ActorPose;
using engine::AnimationDatabase;
using engine::DrawItem;
using engine::Mat4;
using engine::MotionState;
using engine::Node;
using engine::NodeKind;
using engine::ObjectView;
using engine::RenderState;
using engine::SceneCache;
using engine::TraversalContext;
using engine::Vec3f;

engine::Mat4 ghost_matrix(const Vec3f& position, float yaw) {
    // A turn about Y whose Z row is (sin yaw, 0, cos yaw): the facing the
    // sender's presence took from its node (atan2 of its Z row).
    Mat4 m;
    const float c = std::cos(yaw), s = std::sin(yaw);
    m(0, 0) = c;
    m(0, 2) = -s;
    m(2, 0) = s;
    m(2, 2) = c;
    m(3, 0) = position.x;
    m(3, 1) = position.y;
    m(3, 2) = position.z;
    return m;
}

bool same_stage(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

GhostInsert ghost_insert_points(const std::vector<DrawItem>& items) {
    GhostInsert at;
    bool blended_seen = false;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& s = items[i].state;
        const bool world = !s.projection && !s.viewport;
        if (!s.blend_enabled) {
            if (world) at.opaque = i + 1;
        } else {
            if (!blended_seen) {
                blended_seen = true;
                at.blended = std::max(at.blended, i); // (at least the first blended item's place)
            }
            if (world) at.blended = i + 1;
        }
    }
    if (!blended_seen) at.blended = items.size();
    at.blended = std::max(at.blended, at.opaque);
    return at;
}

float ghost_camera_alpha(const Vec3f& eye, const Vec3f& centre, std::optional<Vec3f> own, float radius) {
    constexpr float kNear = 25.0f, kFar = 60.0f; // eye distances: faint from kFar down to kNear
    float alpha = 1.0f;
    const float d = engine::length(centre - eye);
    if (d < kFar) alpha = std::min(alpha, kCameraAlpha + (1.0f - kCameraAlpha) * std::clamp((d - kNear) / (kFar - kNear), 0.0f, 1.0f));
    if (own && radius > 0) {
        const Vec3f to_own = *own - eye;
        const float length = engine::length(to_own);
        if (length > 1.0f) {
            const Vec3f dir = to_own * (1.0f / length);
            const float along = engine::dot(centre - eye, dir);
            // In front of the own player (by more than half the radius) and
            // close to the line of sight: a passer-by in the way.
            if (along > 0 && along < length - radius * 0.5f) {
                const float off = engine::length(centre - eye - dir * along);
                if (off < radius) alpha = std::min(alpha, kCameraAlpha + (1.0f - kCameraAlpha) * std::clamp((off / radius - 0.6f) / 0.4f, 0.0f, 1.0f));
            }
        }
        // Standing in the own player (every member arrives at the same entry
        // point of its own lobby): faint from kOverlapFar in to kOverlapNear.
        constexpr float kOverlapNear = 5.0f, kOverlapFar = 12.0f;
        const float flat = std::hypot(centre.x - own->x, centre.z - own->z);
        if (flat < kOverlapFar && std::abs(centre.y - own->y) < 30.0f)
            alpha = std::min(alpha, kCameraAlpha + (1.0f - kCameraAlpha) * std::clamp((flat - kOverlapNear) / (kOverlapFar - kOverlapNear), 0.0f, 1.0f));
    }
    return alpha;
}

// The form's model of the towns (_common/m_<form>.igb): only its clips are
// used, on the p_ model.
struct GhostFigures::Town {
    std::shared_ptr<const IgbDocument> document;
    std::unique_ptr<AnimationDatabase> database; // (none: unusable, p_ as everywhere)
    std::vector<int> bone;                       // per bone of the p_ skeleton its bone here
    std::vector<int> own;                        // ... and back (-1: p_ has none)
};

struct GhostFigures::Model {
    std::shared_ptr<const IgbDocument> document;
    std::unique_ptr<SceneCache> cache;
    Node* root{};   // the model instance (beModelCtrlNode2), placed by its runtime matrix
    Node* shadow{}; // its shadow proxy level ("Kage", the igLod's first child)
    std::unique_ptr<AnimationDatabase> database;
    std::string idle, run; // SQ_WAIT's and SQ_WALK's clips of the first weapon label
    std::vector<Node*> actors;
    std::unique_ptr<Town> town; // set_relaxed, once its package is in
    bool floor_ready{};         // GestureForm::prepare_floor is through
    bool failed{};
};

struct GhostFigures::Weapon {
    std::shared_ptr<const IgbDocument> document;
    std::unique_ptr<SceneCache> cache;
    std::vector<std::unique_ptr<Node>> selects; // one igModelViewMatrixBoneSelect per part, on this form's bone
    bool failed{};
};

struct GhostFigures::Figure {
    std::uint64_t key{};
    std::uint32_t segment{};
    int species{};
    std::string weapon;
    Vec3f position{};
    float yaw{};
    std::string clip;
    bool loop = true;
    float speed{};
    double alpha{};       // the arrival / leave fade
    double camera = 1.0;  // the camera fade (ghost_camera_alpha, eased)
    bool leaving{};
    double born{};        // the figure's clock starts here
    MotionState motion;
    bool started{};
    bool in_town{};       // `motion` runs in the towns' database (Model::town)
    std::string idle;     // the wait clip of the last real clip the member showed ("waitG"; empty: none yet)
    ActorPose pose;       // what is drawn
    std::vector<Mat4> locals, town_locals; // the motion's bone locals: in the p_ skeleton; in the towns'

    // The gesture: what the target says, as of `seen` ...
    int gesture{};
    double gesture_frame{}, gesture_up = -1;
    double seen{};
    // ... and what the last pose made of it. `shown`: the gesture (0: none);
    // `late`: it was first shown in its middle, at `began`, and blends in.
    int shown{};
    double shown_frame{}, shown_up = -1;
    bool late{};
    double began{};
    bool weapon_hidden{};
    // The last picture that was not the motion's own (bone locals; empty: it
    // was), and a blend away from such a picture that runs since `fade_at`.
    std::vector<Mat4> last, from;
    double fade_at{};
    int fade_frames{};
    std::optional<VrPose> tracking;
    GhostStyle style;
    ExtraFormView::GhostPlayback extra;
    GestureSpot extra_spot;
};

namespace {
// A model package is consumed once from the loader. The extra form
// shares the driver's nodes, never its identity or playback cursor.
int driver(int species) {
    return species == engine::extra_forms::kuzuhamon ? engine::extra_forms::actor_source : species;
}

std::string package(const std::string& name) { return "_common/" + name + ".igb"; }

constexpr double kFramesPerSecond = 60000.0 / 1001.0;
constexpr double kLateFrames = 2.0; // a gesture first shown later than this in its own time blends in (kGestureLateBlend)
constexpr int kFloorPoses = 4;      // floor curve poses a draw works ahead, for one form

// "waitS" for "waitS" and "runS"; empty for any other clip.
std::string idle_of(std::string_view clip) {
    const auto stance = clip.starts_with("wait") ? clip.substr(4) : clip.starts_with("run") ? clip.substr(3) : std::string_view();
    return stance.size() == 1 && std::string_view("DSAG").find(stance[0]) != std::string_view::npos ? "wait" + std::string(stance) : std::string();
}
// The clips the towns' models have in their own, relaxed form.
bool town_clip(std::string_view clip) { return clip.starts_with("wait") || clip.starts_with("run"); }

// A weapon package name (the weapon table's MODEL column: w_sword01,
// w_common01): anything else from the network is not loaded.
bool weapon_package(std::string_view name) {
    if (name.size() < 3 || name.size() > 24 || name.substr(0, 2) != "w_") return false;
    return std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    });
}

// The model's infos named `name` of a parsed package.
ObjectView find_info(const IgbDocument& document, std::string_view type, std::string_view name) {
    if (!document.info_list_reference) return {};
    for (const auto& element : document.object_list(*document.info_list_reference)) {
        if (!element) continue;
        ObjectView info(&document, *element);
        if (info.type() == type && info.name() == name) return info;
    }
    return {};
}

// SQ_WAIT / SQ_WALK of the model's control info: the first ACTION of the
// sequence (its first weapon label, "dual"), and that action's last
// MOTIONSET clip (RUNND1 sets waitD, then runD).
std::string sequence_clip(const ObjectView& control, const ObjectView& action, std::string_view sequence) {
    if (!control || !action) return {};
    std::string action_name;
    for (const auto& data : control.list(5)) {
        if (!data || data.str(2) != "SEQ") continue;
        for (const auto& seq : data.list(4)) {
            if (!seq || seq.str(2) != sequence) continue;
            for (const auto& command : seq.list(3))
                if (command && command.type() == "beModelCtrlACTION") {
                    action_name = std::string(command.str(2));
                    break;
                }
        }
    }
    if (action_name.empty()) return {};
    std::string clip;
    for (const auto& data : action.list(9)) {
        if (!data || data.str(2) != action_name) continue;
        for (const auto& command : data.list(3))
            if (command && command.type() == "beAction2MOTIONSET") clip = std::string(command.str(2));
    }
    return clip;
}
} // namespace

GhostFigures::GhostFigures(ExtraFormView::GhostPlayback extra) : extra_(std::move(extra)) {
#ifdef DW4_GHOST_PROBE
    if (const char* max = std::getenv("DW4_PROBE_GHOSTS_MAX")) probe_max_ = std::size_t(std::clamp(std::atoi(max), 1, 64));
    if (const char* full = std::getenv("DW4_PROBE_GHOSTS_FULL")) probe_full_ = std::size_t(std::clamp(std::atoi(full), 0, 64));
#endif
}

GhostFigures::~GhostFigures() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void GhostFigures::set_resources(const MountedResources& resources) {
    std::lock_guard lock(mutex_);
    if (resources_) return;
    DW4_HOST_HEAP_SCOPE(); // (the loader's thread reads it: never the state's memory, whoever calls)
    resources_ = std::make_unique<MountedResources>(resources);
}

bool GhostFigures::request(const std::string& path) {
    std::lock_guard lock(mutex_);
    if (!resources_) return false;
    if (requested_[path]) return true;
    requested_[path] = true;
    jobs_.push_back({path});
    if (!thread_.joinable()) thread_ = std::thread([this] { worker(); });
    wake_.notify_one();
    return true;
}

std::size_t GhostFigures::requested_packages() {
    std::lock_guard lock(mutex_);
    return requested_.size();
}

void GhostFigures::worker() {
    // Reads and parses packages (a copy of the resources; the engine's own
    // object is never touched here). Below normal work: one at a time.
    for (;;) {
        Job job;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
            if (stop_) return;
            job = std::move(jobs_.front());
            jobs_.pop_front();
        }
        std::shared_ptr<const IgbDocument> document;
        std::string error;
        try {
            document = std::make_shared<const IgbDocument>(read_igb_document(resources_->read(job.path)));
        } catch (const std::exception& e) {
            error = e.what();
        }
        std::lock_guard lock(mutex_);
        if (!requested_.contains(job.path)) continue; // (a weapon package dropped meanwhile)
        if (document) done_[job.path] = std::move(document);
        else failed_[job.path] = error.empty() ? "unreadable" : error;
    }
}

void GhostFigures::preload(int species, const std::string& weapon) {
    // (Every frame for every member: nothing is built for a known one.)
    species = driver(species);
    if (species >= 0 && species < 256) {
        const auto index = std::size_t(species);
        if (forms_requested_.size() <= index) forms_requested_.resize(index + 1);
        if (!forms_requested_[index])
            if (const auto* form = form_by_species(species)) forms_requested_[index] = request(package(form->model));
    }
    if (weapon_package(weapon)) use_weapon(weapon);
}

void GhostFigures::use_weapon(const std::string& name) {
    if (auto found = weapons_.find(name); found != weapons_.end()) {
        found->second.used = tick_;
        return;
    }
    if (weapons_.size() >= kMaxWeapons) {
        // The package asked for longest ago goes (never one of this pass:
        // with more than kMaxWeapons at once the new one waits).
        auto oldest = weapons_.end();
        for (auto it = weapons_.begin(); it != weapons_.end(); ++it)
            if (it->second.used < tick_ && (oldest == weapons_.end() || it->second.used < oldest->second.used)) oldest = it;
        if (oldest == weapons_.end()) return;
        {
            std::lock_guard lock(mutex_);
            const auto& path = oldest->second.path;
            requested_.erase(path);
            done_.erase(path);
            failed_.erase(path);
            std::erase_if(jobs_, [&](const Job& job) { return job.path == path; });
        }
        weapons_.erase(oldest);
    }
    WeaponPackage entry;
    entry.path = package(name);
    entry.used = tick_;
    if (!request(entry.path)) return; // (no resources yet)
    weapons_.emplace(name, std::move(entry));
}

GestureForm* GhostFigures::gesture_form(int species, int id) {
    // Without an installed pack the ordinary driver is still visible.
    // Use its own skeleton, including the scene clips of its two extras.
    if (species == engine::extra_forms::kuzuhamon) {
        if (extra_) return nullptr;
        species = driver(species);
    }
    if (id == 128 || id == 129) {
        auto* clips = gesture_form(species);
        if (!clips || clips->has_scene()) return clips;
        const auto path = package("s_" + std::string(form_by_species(species)->model).substr(2));
        if (!request(path)) return nullptr;
        std::shared_ptr<const IgbDocument> document;
        {
            std::lock_guard lock(mutex_);
            if (const auto found = done_.find(path); found != done_.end()) document = found->second;
            else if (!failed_.contains(path)) return nullptr;
        }
        clips->attach_scene(std::move(document));
        return clips;
    }
    if (const auto found = gesture_forms_.find(species); found != gesture_forms_.end()) return found->second.get();
    const auto* form = form_by_species(species);
    if (!form) return nullptr;
    preload(species, {});
    const auto path = package(form->model);
    std::shared_ptr<const IgbDocument> document;
    {
        std::lock_guard lock(mutex_);
        if (const auto found = done_.find(path); found != done_.end()) document = found->second;
        else if (!failed_.contains(path)) return nullptr; // still loading
    }
    // (Its own database, on this thread as the figures' models: model().)
    std::unique_ptr<GestureForm> made;
    if (document) made = std::make_unique<GestureForm>(species, std::move(document));
    if (made && !made->valid()) made.reset();
    if (!made) std::fprintf(stderr, "ghosts: %s has no clips for gestures\n", path.c_str());
    return gesture_forms_.emplace(species, std::move(made)).first->second.get();
}

void GhostFigures::set_relaxed(bool on) { relaxed_ = on; }

int GhostFigures::shown() const {
    // Members, not figures: a form change or a jump fades one figure over
    // into another of the same member. A figure still on the screen counts,
    // a staying one once its form is loaded, so a member whose new form is
    // still loading while its old figure fades out stays counted.
    std::vector<std::uint64_t> keys;
    for (const auto& f : figures_) {
        const auto it = models_.find(driver(f->species));
        const bool loaded = it != models_.end() && it->second && it->second->root;
        if (!(f->alpha > 0.0 || (!f->leaving && loaded))) continue;
        if (std::find(keys.begin(), keys.end(), f->key) == keys.end()) keys.push_back(f->key);
    }
    return int(keys.size());
}

int GhostFigures::staying() const {
    std::vector<std::uint64_t> keys;
    for (const auto& f : figures_)
        if (!f->leaving && std::find(keys.begin(), keys.end(), f->key) == keys.end()) keys.push_back(f->key);
    return int(keys.size());
}

std::size_t GhostFigures::loaded_forms() const {
    std::size_t n = 0;
    for (const auto& [species, model] : models_) n += model && model->root ? 1 : 0;
    return n;
}

GhostFigures::Model* GhostFigures::model(int species) {
    species = driver(species);
    if (auto found = models_.find(species); found != models_.end()) return found->second.get();
    const auto* form = form_by_species(species);
    if (!form) return nullptr;
    const auto path = package(form->model);
    std::shared_ptr<const IgbDocument> document;
    {
        std::lock_guard lock(mutex_);
        if (auto failed = failed_.find(path); failed != failed_.end()) {
            std::fprintf(stderr, "ghosts: %s: %s\n", path.c_str(), failed->second.c_str());
            auto model = std::make_unique<Model>();
            model->failed = true;
            return models_.emplace(species, std::move(model)).first->second.get();
        }
        const auto found = done_.find(path);
        if (found == done_.end()) return nullptr; // still loading
        document = found->second; // (kept: gesture_form makes its own database from it)
    }
    // The nodes, the animation database and the clips, on this thread (the
    // GeometryData of a first traversal too: their serials are not atomic).
    auto model = std::make_unique<Model>();
    model->document = document;
    model->cache = std::make_unique<SceneCache>();
    const auto action = find_info(*document, "beAction2Info", form->model);
    const auto control = find_info(*document, "beModelCtrlInfo", form->model);
    if (action) {
        const auto records = action.list(6);
        if (!records.empty() && records.front()) {
            model->root = model->cache->node(records.front().ref(11));
            for (const auto& actor : records.front().list(13))
                if (actor) model->actors.push_back(model->cache->node(actor));
        }
        if (const auto db = action.ref(8)) model->database = std::make_unique<AnimationDatabase>(db);
    }
    if (!model->root || !model->database || model->root->kind != NodeKind::model_node) {
        std::fprintf(stderr, "ghosts: %s has no player model %s\n", path.c_str(), form->model);
        model->failed = true;
        model->root = nullptr;
        return models_.emplace(species, std::move(model)).first->second.get();
    }
    for (Node* child : model->root->children)
        if (child->kind == NodeKind::lod && !child->children.empty()) {
            model->shadow = child->children.front();
            break;
        }
    model->idle = sequence_clip(control, action, "SQ_WAIT");
    model->run = sequence_clip(control, action, "SQ_WALK");
    if (model->idle.empty() || !model->database->has_clip(model->idle)) model->idle = model->database->first_clip_name();
    if (model->run.empty() || !model->database->has_clip(model->run)) model->run = model->idle;
    return models_.emplace(species, std::move(model)).first->second.get();
}

GhostFigures::Town* GhostFigures::town(int species, Model& model) {
    if (model.town) return model.town->database ? model.town.get() : nullptr;
    // Asked for only here, once the figure itself is there: it never waits
    // for this one.
    const std::string name = form_by_species(species)->model;
    const auto path = package("m_" + name.substr(2));
    std::shared_ptr<const IgbDocument> document;
    if (!request(path)) return nullptr;
    {
        std::lock_guard lock(mutex_);
        if (const auto found = done_.find(path); found != done_.end()) document = found->second;
        else if (!failed_.contains(path)) return nullptr; // still loading
    }
    auto town = std::make_unique<Town>();
    if (document) {
        town->document = document;
        // (The model has the same name in both packages: "p_agumon".)
        if (const auto action = find_info(*document, "beAction2Info", name))
            if (const auto db = action.ref(8)) town->database = std::make_unique<AnimationDatabase>(db);
    }
    if (town->database) {
        // Bone by name: the two skeletons are the same but for the hip's rest
        // height (and a chin bone only the towns' Agumon has), and a clip
        // evaluated in its own database brings that height with it.
        const auto& own = model.database->skeleton().names;
        const auto& names = town->database->skeleton().names;
        const auto places = [](const std::vector<std::string>& of, const std::vector<std::string>& in) {
            std::vector<int> out;
            for (const auto& bone : of) {
                const auto found = std::find(in.begin(), in.end(), bone);
                out.push_back(found == in.end() ? -1 : int(found - in.begin()));
            }
            return out;
        };
        town->bone = places(own, names);
        town->own = places(names, own);
        if (std::find(town->bone.begin(), town->bone.end(), -1) != town->bone.end()) town->database.reset();
    }
    if (!town->database) std::fprintf(stderr, "ghosts: %s has no clips for this form: the battle stance shows in the towns\n", path.c_str());
    model.town = std::move(town);
    return model.town->database ? model.town.get() : nullptr;
}

GhostFigures::Weapon* GhostFigures::weapon(const std::string& name, const Model& model) {
    const auto entry = weapons_.find(name);
    if (entry == weapons_.end()) return nullptr; // (not a weapon package, or not asked for: preload)
    entry->second.used = tick_;
    auto& forms = entry->second.forms;
    if (auto found = forms.find(&model); found != forms.end()) return found->second.get();
    const auto& path = entry->second.path;
    std::shared_ptr<const IgbDocument> document;
    {
        std::lock_guard lock(mutex_);
        if (failed_.contains(path)) {
            auto weapon = std::make_unique<Weapon>();
            weapon->failed = true;
            return forms.emplace(&model, std::move(weapon)).first->second.get();
        }
        const auto found = done_.find(path);
        if (found == done_.end()) return nullptr; // still loading
        document = found->second; // (kept: the other forms build their own parts from it)
    }
    auto weapon = std::make_unique<Weapon>();
    weapon->document = document;
    weapon->cache = std::make_unique<SceneCache>();
    // beWeaponInfo (WeaponManager::add_info): list 7 the parts, list 8 their
    // bones; GENERATE hangs each part under the model's igActor nodes in an
    // igModelViewMatrixBoneSelect of its bone.
    const auto info = find_info(*document, "beWeaponInfo", name);
    const auto& skeleton = model.database->skeleton();
    if (info) {
        const auto parts = info.list(7);
        const auto joints = info.list(8);
        for (std::size_t i = 0; i < parts.size() && i < joints.size(); ++i) {
            if (!parts[i] || !joints[i]) continue;
            const std::string joint(joints[i].str(2));
            const auto bone = std::find(skeleton.names.begin(), skeleton.names.end(), joint);
            Node* part = weapon->cache->node(parts[i]);
            if (bone == skeleton.names.end() || !part) continue;
            auto select = std::make_unique<Node>();
            select->kind = NodeKind::bone_select;
            select->name = joint;
            select->bone_index = int(bone - skeleton.names.begin());
            select->children.push_back(part);
            weapon->selects.push_back(std::move(select));
        }
    }
    if (weapon->selects.empty()) weapon->failed = true;
    return forms.emplace(&model, std::move(weapon)).first->second.get();
}

void GhostFigures::update(std::vector<GhostTarget> targets, std::optional<Vec3f> own, double now) {
    const double dt = last_update_ > 0 ? std::clamp(now - last_update_, 0.0, 0.25) : 0.0;
    last_update_ = now;
    // The nearest kMaxFigures (one per member).
#ifdef DW4_GHOST_PROBE
    const std::size_t cap = probe_max_;
#else
    constexpr std::size_t cap = kMaxFigures;
#endif
    std::erase_if(targets, [](const GhostTarget& t) { return !form_by_species(t.species); });
    if (own && targets.size() > cap) {
        std::stable_sort(targets.begin(), targets.end(), [&](const GhostTarget& a, const GhostTarget& b) {
            return engine::length(a.position - *own) < engine::length(b.position - *own);
        });
    }
    if (targets.size() > cap) targets.resize(cap);
    for (const auto& t : targets) preload(t.species, t.weapon);
    for (auto& figure : figures_) {
        const auto found = std::find_if(targets.begin(), targets.end(), [&](const GhostTarget& t) { return t.key == figure->key; });
        // Gone, another form or a jump: this figure fades out where it is
        // (a new one fades in at the new place).
        if (found == targets.end() || found->species != figure->species || found->segment != figure->segment) figure->leaving = true;
    }
    for (const auto& t : targets) {
        auto it = std::find_if(figures_.begin(), figures_.end(), [&](const auto& f) { return f->key == t.key && !f->leaving; });
        if (it == figures_.end()) {
            auto figure = std::make_unique<Figure>();
            figure->key = t.key;
            figure->segment = t.segment;
            figure->species = t.species;
            figure->born = now;
            figures_.push_back(std::move(figure));
            it = figures_.end() - 1;
        }
        auto& f = **it;
        if (!f.extra && f.species == engine::extra_forms::kuzuhamon && extra_) f.extra = extra_;
        f.position = t.position;
        f.yaw = t.yaw;
        f.clip = t.clip;
        f.loop = t.loop;
        f.speed = t.speed;
        f.weapon = t.weapon;
        if (auto idle = idle_of(t.clip); !idle.empty()) f.idle = std::move(idle);
        f.tracking = t.tracking;
        f.style = t.style;
        f.gesture = t.gesture;
        f.gesture_frame = t.gesture_frame;
        f.gesture_up = t.gesture_up;
        f.seen = now;
    }
    for (auto& figure : figures_) {
        const auto* m = model(figure->species);
        const bool ready = m && m->root;
        if (figure->leaving) figure->alpha -= dt / kFadeSeconds;
        else if (ready) figure->alpha += dt / kFadeSeconds;
        figure->alpha = std::clamp(figure->alpha, 0.0, 1.0);
    }
    std::erase_if(figures_, [](const auto& f) { return f->leaving && f->alpha <= 0.0; });
    ++tick_;
}

void GhostFigures::clear() {
    figures_.clear();
    drawn_ = 0;
    presented_.clear();
}

void GhostFigures::pose(Figure& f, Model& m, double now) {
    // The figure's own clock, MOTIONSET's way (ActionManager::execute): a new
    // clip fades in over kMotionBlendFrames from the one before (or, while a
    // fade still runs, from the pose drawn last).
    const auto time = std::int64_t((now - f.born) * 1e9);
    std::string clip = f.clip;
    if (clip.empty() || !m.database->has_clip(clip)) {
        // (A gesture stands on the stance the member had, also when he is
        // pushed or carried meanwhile.)
        if (f.speed > kWalkSpeed && f.gesture == 0) clip = m.run;
        else clip = f.clip.empty() && !f.idle.empty() && m.database->has_clip(f.idle) ? f.idle : m.idle;
    }
    Town* relaxed = relaxed_ && town_clip(clip) ? town(f.species, m) : nullptr;
    if (relaxed && !relaxed->database->clip(clip)) relaxed = nullptr;
    AnimationDatabase& database = relaxed ? *relaxed->database : *m.database;
    const bool other_package = f.started && f.in_town != (relaxed != nullptr);
    auto& motion = f.motion;
    if (!f.started || clip != motion.clip || other_package) {
        if (!f.started) {
            motion = MotionState{};
        } else if (motion.layered() || other_package) {
            // (The pose drawn last, in the skeleton the new clip runs in: a
            // clip of one package cannot play on in the other's combiner.)
            if (relaxed && !f.locals.empty()) {
                const auto& rest = database.skeleton().constant_translation;
                motion.previous_pose.assign(relaxed->own.size(), Mat4{});
                for (std::size_t b = 0; b < relaxed->own.size(); ++b) {
                    if (relaxed->own[b] >= 0) motion.previous_pose[b] = f.locals[std::size_t(relaxed->own[b])];
                    else motion.previous_pose[b] = engine::bone_track_matrix({.translation = rest[b]});
                }
            } else {
                motion.previous_pose = f.locals;
            }
            motion.previous_clip.clear();
            motion.previous_fresh = false;
            motion.hidden = false;
        } else {
            motion.previous_clip = motion.clip;
            motion.previous_clock = motion.clock;
            motion.previous_fresh = motion.fresh;
            motion.previous_pose.clear();
        }
        motion.blend_start = time;
        motion.blend = f.started ? engine::frames_to_time(kMotionBlendFrames) : 0;
        motion.clip = clip;
        motion.clock = engine::StateClock{};
        motion.fresh = true;
        f.started = true;
        f.in_town = relaxed != nullptr;
    }
    // (The loop mode belongs to the clip in every database: the wait and run
    // clips loop, a one-shot clip holds its last picture. The member's flag
    // is for the clip it named, not for the idle in an unknown one's place.)
    database.set_looping(clip, clip != f.clip || f.loop);
    motion.update(time);
    if (relaxed && engine::motion_locals(database, motion, time, f.town_locals)) {
        f.locals.resize(relaxed->bone.size());
        for (std::size_t b = 0; b < f.locals.size(); ++b) f.locals[b] = f.town_locals[std::size_t(relaxed->bone[b])];
        engine::pose_from_locals(m.database->skeleton(), f.locals, f.pose);
    } else if (relaxed) {
        MotionState plain; // (an unreadable clip there: the p_ package's)
        plain.clip = clip;
        engine::evaluate_pose(*m.database, plain, time, f.pose, f.locals);
    } else {
        engine::evaluate_pose(database, motion, time, f.pose, f.locals);
    }
    motion.evaluated();
    pose_gesture(f, m, now);
}

void GhostFigures::pose_gesture(Figure& f, Model& m, double now) {
    // Over the motion's pose of this moment (f.locals, which stays the
    // motion's own: its blends start from it): the member's gesture, or the
    // way back from one.
    f.weapon_hidden = false;
    if (f.gesture == 0 && f.shown == 0 && f.from.empty() && f.last.empty() && !f.extra_spot.id) return;
    const auto& own = m.database->skeleton();
    const auto* row = find_gesture(f.gesture);
    GestureForm* form = row && !f.locals.empty() ? gesture_form(f.species, row->id) : nullptr;
    GestureSpot spot;
    bool asked = false;
    if (form || (row && f.extra)) {
        // (A figure that fades out hears nothing any more: it goes on by itself.)
        const double unheard = f.leaving ? std::max(0.0, now - f.seen) * kFramesPerSecond : 0.0;
        spot.id = f.gesture;
        spot.weapon_class = gesture_weapon_class(f.idle);
        spot.up = f.gesture_up >= 0 ? f.gesture_up + unheard : -1.0;
        spot.frame = f.gesture_up >= 0 ? f.gesture_frame : f.gesture_frame + unheard;
        // One that ended by itself goes back to the idle now, not when the
        // member's next packet says so; so does a stop without a get-up.
        if (f.extra) asked = !maid_gesture_moment(spot).over;
        else {
            const auto& shape = gesture_shape(*row, form->species(), spot.weapon_class);
            const GestureClipKeys keys = [form](std::string_view clip) { return form->keys(clip); };
            asked = !(spot.up >= 0 ? gesture_up_moment(shape, spot.weapon_class, spot.frame, spot.up, keys)
                                   : gesture_moment(shape, spot.weapon_class, spot.frame, keys))
                         .over;
            if (!m.floor_ready) m.floor_ready = form->prepare_floor(1);
        }
    }
    const auto fade = [&f, now](int frames) {
        f.from = std::move(f.last);
        f.last.clear();
        f.fade_at = now;
        f.fade_frames = frames;
    };
    if (asked) {
        // The same one going on, or getting up now; else a new start (also of
        // the same gesture: its age fell back).
        const bool goes_on = f.shown == spot.id && (spot.up >= 0 || (f.shown_up < 0 && spot.frame + kLateFrames >= f.shown_frame));
        if (!goes_on) {
            fade(kGestureLateBlend);
            f.late = (spot.up >= 0 ? spot.up : spot.frame) > kLateFrames;
            f.began = now;
        }
        f.shown_frame = spot.frame;
        f.shown_up = spot.up;
    } else if (f.shown != 0) {
        fade(f.speed > kWalkSpeed || f.clip.starts_with("run") ? kGestureWalkBlend : kGestureEndBlend);
    }
    f.shown = asked ? spot.id : 0;
    if (asked && f.late) spot.weight = float(std::clamp((now - f.began) * kFramesPerSecond / double(kGestureLateBlend), 0.0, 1.0));
    if (f.extra) {
        if (asked) f.extra_spot = spot;
        else if (f.extra_spot.id) {
            const float weight = 1.f - float((now - f.fade_at) * kFramesPerSecond / std::max(1, f.fade_frames));
            if (weight <= 0) f.extra_spot = {};
            else f.extra_spot.weight = std::min(f.extra_spot.weight, weight);
        }
        // The extra view suppresses both weapon geometry and its own prop.
        return;
    }
    // What the gesture lies on: the motion, or the way to it from the picture before.
    std::vector<Mat4> mixed;
    if (!f.from.empty()) {
        const double part = (now - f.fade_at) * kFramesPerSecond / double(f.fade_frames);
        if (part < 1.0 && f.from.size() == f.locals.size()) mixed = mix_locals(f.from, f.locals, float(std::max(part, 0.0)));
        else f.from.clear();
    }
    if (asked) {
        GesturePicture picture;
        if (gesture_picture(*form, spot, own, mixed.empty() ? f.locals : mixed, picture)) {
            f.pose = std::move(picture.pose);
            f.last = std::move(picture.locals);
            f.weapon_hidden = row->weapon_hidden;
            return;
        }
    }
    if (!mixed.empty()) engine::pose_from_locals(own, mixed, f.pose);
    f.last = std::move(mixed);
}

void GhostFigures::draw(std::vector<DrawItem>& items, engine::ShadowFrame* shadow, const engine::FrameCamera& camera,
                        std::optional<Vec3f> own, double now) {
    drawn_ = 0;
    presented_.clear();
    if (figures_.empty()) return;
    // The scene's lights and fog: those of its first lit 3D item (every
    // model of the stage hangs below the same root light set).
    RenderState base;
    for (const auto& item : items) {
        const auto& s = item.state;
        if (!s.blend_enabled && !s.projection && !s.viewport && !s.view && s.lighting && !s.lights.empty()) {
            base.lights = s.lights;
            base.fog = s.fog;
            base.fog_params = s.fog_params;
            break;
        }
    }
    Mat4 inverse_view;
    std::optional<Vec3f> eye;
    if (engine::invert(camera.view, inverse_view)) eye = Vec3f{inverse_view(3, 0), inverse_view(3, 1), inverse_view(3, 2)};
    const double dt = last_draw_ > 0 ? std::clamp(now - last_draw_, 0.0, 0.25) : 0.0;
    last_draw_ = now;
    std::vector<DrawItem> opaque, blended;
    bool floor_worked = false;
#ifdef DW4_GHOST_PROBE
    // The half rate: the figures beyond the nearest probe_full_ keep the pose
    // of their last draw every second draw (alternating between figures).
    std::vector<std::size_t> rank(figures_.size(), 0);
    if (probe_full_ > 0 && own) {
        std::vector<std::pair<float, std::size_t>> by_distance;
        for (std::size_t i = 0; i < figures_.size(); ++i) by_distance.emplace_back(engine::length(figures_[i]->position - *own), i);
        std::sort(by_distance.begin(), by_distance.end());
        for (std::size_t r = 0; r < by_distance.size(); ++r) rank[by_distance[r].second] = r;
    }
    ++probe_draws_;
    probe_costs_ = {};
    std::size_t probe_index = 0;
#endif
    for (auto& figure : figures_) {
        auto& f = *figure;
#ifdef DW4_GHOST_PROBE
        const std::size_t index = probe_index++;
#endif
        if (f.alpha <= 0.0) continue;
        Model* m = model(f.species);
        if (!m || !m->root) continue;
#ifdef DW4_GHOST_PROBE
        const bool half = probe_full_ > 0 && rank[index] >= probe_full_ && f.started && ((probe_draws_ + index) & 1u) != 0;
        const auto pose_start = std::chrono::steady_clock::now();
        if (!half) pose(f, *m, now);
        probe_costs_.pose_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - pose_start).count();
        ++(half ? probe_costs_.reused : probe_costs_.posed);
        const auto traverse_start = std::chrono::steady_clock::now();
#else
        pose(f, *m, now);
#endif
        // The floor curves ahead of the first gesture: one form a draw, a few
        // poses (its first ones decode the mesh).
        if (!m->floor_ready && !floor_worked)
            if (auto* form = gesture_form(f.species)) {
                m->floor_ready = form->prepare_floor(kFloorPoses);
                floor_worked = true;
            }
        const float height = form_label_height(f.species);
        if (eye) {
            const Vec3f centre{f.position.x, f.position.y + height * 0.5f, f.position.z};
            const auto own_centre = own ? std::optional<Vec3f>(Vec3f{own->x, own->y + 10.0f, own->z}) : std::nullopt;
            const double target = ghost_camera_alpha(*eye, centre, own_centre, std::max(8.0f, height * 0.45f));
            const double step = dt / kCameraFadeSeconds;
            f.camera = f.camera < target ? std::min(target, f.camera + step) : std::max(target, f.camera - step);
        }
        const float alpha = float(f.alpha * f.camera);
        if (alpha <= 0.004f) continue;
        const Mat4 world = ghost_matrix(f.position, f.yaw);
        const auto time = std::int64_t((now - f.born) * 1e9);
        Weapon* arms = f.weapon.empty() || f.weapon_hidden ? nullptr : weapon(f.weapon, *m);
        if (arms && arms->failed) arms = nullptr;
        // The weapon's parts hang under the actors for this traversal only
        // (the nodes are this form's, shared by its figures).
        if (arms)
            for (Node* actor : m->actors)
                for (const auto& select : arms->selects) actor->children.push_back(select.get());
        std::vector<DrawItem> out;
        TraversalContext context;
        context.cache = m->cache.get();
        context.time = time;
        context.camera = camera;
        context.cull_camera = camera;
        context.output = &out;
        // The animated pose can be cached across passes. Bind the modified
        // copy only for this one figure and its shadow and weapon nodes.
        const bool tracked = f.tracking && !f.leaving && !f.gesture && !f.shown && !f.extra_spot.id;
        const int vr_skill = (f.weapon.starts_with("w_arm") || f.weapon == "w_common04") ? 5 :
                             (f.weapon.starts_with("w_gun") || f.weapon == "w_common03" || f.idle == "waitG") ? 4 : -1;
        const ActorPose* pose = &f.pose;
        ActorPose adjusted;
        if (tracked && !f.extra && !m->actors.empty() && m->actors.front()) {
            adjusted = f.pose;
            if (vr_rig_pose(adjusted, m->actors.front()->actor_matrix, *f.tracking, vr_skill)) pose = &adjusted;
        } else if (!f.extra && !f.gesture && !f.shown && !f.leaving &&
                   carry::visitor(f.pose, f.motion.clip, f.style.arms, adjusted)) {
            pose = &adjusted;
        }
        context.actor_pose = [pose](const Node&, bool) { return pose; };
        m->root->runtime_matrix = world;
        engine::traverse(m->root, context, Mat4{}, base, time);
        if (f.extra) {
            const auto frame = std::uint64_t(std::max(0.0, now - f.born) * 60.0);
            f.extra(m->root, f.motion.clip, f.weapon, frame, f.extra_spot, out);
            if (tracked) vr_rig_extra(*f.tracking, m->root, vr_skill, out);
        }
        // The shadow proxy, as the stage's beCopyModelCtrl2 "Kage" copies cast
        // the players' (into the light's map; a fading figure casts while it
        // is mostly there).
        if (shadow && shadow->active && f.alpha >= 0.5 && f.extra) {
            // The replacement has no separate Kage proxy. The casters
            // share its exact skin, hand transforms and pre-fade geometry.
            shadow->casters.insert(shadow->casters.end(), out.begin(), out.end());
        } else if (shadow && shadow->active && m->shadow && f.alpha >= 0.5) {
            TraversalContext caster = context;
            caster.output = &shadow->casters;
            caster.modelview_base = shadow->light_view;
            caster.projection_base = shadow->light_projection;
            engine::traverse(m->shadow, caster, world, RenderState{}, time);
        }
        if (arms)
            for (Node* actor : m->actors)
                for (const auto& select : arms->selects) std::erase(actor->children, select.get());
#ifdef DW4_GHOST_PROBE
        probe_costs_.traverse_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - traverse_start).count();
        probe_costs_.items += int(out.size());
#endif
        ++drawn_;
        if (!f.leaving && !out.empty()) presented_.emplace_back(std::uint32_t(f.key), f.position);
        const std::uint64_t instance = 0x9e3779b97f4a7c15ull ^ (f.key * 0x100000001b3ull) ^ (std::uint64_t(f.segment) << 40);
        for (auto& item : out) {
            item.instance ^= instance;
            if (item.state.modulate || item.state.blend_enabled || !item.geometry) continue;
            if (f.style.tint && item.palette && !item.attachment) item.state.modulate = f.style.tint;
            if (f.style.finish && !item.palette && item.attachment &&
                (item.attachment->name == "RArm04" || item.attachment->name == "LArm04"))
                item.state.modulate = f.style.finish;
        }
        if (alpha >= 0.999f) {
            opaque.insert(opaque.end(), std::make_move_iterator(out.begin()), std::make_move_iterator(out.end()));
            continue;
        }
        // Semi-transparent: the nearest surface's depth first (no colour),
        // then the colour where that depth is, faded; the figure never shows
        // its own inside or its far side through the near one.
        for (const auto& item : out) {
            DrawItem depth = item;
            depth.state.color_write = false;
            depth.state.blend_enabled = false;
            depth.state.modulate.reset();
            blended.push_back(std::move(depth));
        }
        for (auto& item : out) {
            auto modulate = item.state.modulate.value_or(engine::Vec4f{1, 1, 1, 1});
            modulate.w *= alpha;
            item.state.modulate = modulate;
            // The shader tests alpha after modulation. Preserve the same
            // cutout as the depth pass even at the start of the fade.
            if (item.state.form_image && item.state.alpha_test) item.state.alpha_ref *= alpha;
            if (!item.state.blend_enabled) {
                item.state.blend_enabled = true;
                item.state.blend_src = 4; // SRC_ALPHA
                item.state.blend_dst = 5; // ONE_MINUS_SRC_ALPHA
            }
            item.state.depth_write = false;
            blended.push_back(std::move(item));
        }
    }
    if (opaque.empty() && blended.empty()) return;
    const auto at = ghost_insert_points(items);
    items.insert(items.begin() + std::ptrdiff_t(at.blended), std::make_move_iterator(blended.begin()), std::make_move_iterator(blended.end()));
    items.insert(items.begin() + std::ptrdiff_t(at.opaque), std::make_move_iterator(opaque.begin()), std::make_move_iterator(opaque.end()));
}

std::vector<std::string> GhostFigures::describe() const {
    std::vector<std::string> lines;
    for (const auto& f : figures_) {
        char line[256];
        const auto it = models_.find(driver(f->species));
        const bool ready = it != models_.end() && it->second && it->second->root;
        std::snprintf(line, sizeof line, "member=%llu form=%d%s segment=%u at=(%.1f, %.1f, %.1f) yaw=%.2f clip=%s speed=%.1f alpha=%.2f camera=%.2f%s%s",
                      static_cast<unsigned long long>(f->key), f->species, ready ? "" : " (loading)", f->segment, f->position.x, f->position.y,
                      f->position.z, f->yaw, f->motion.clip.empty() ? "-" : f->motion.clip.c_str(), f->speed, f->alpha, f->camera,
                      f->leaving ? " leaving" : "", f->weapon.empty() ? "" : (" weapon=" + f->weapon).c_str());
        lines.emplace_back(line);
        if (f->in_town) lines.back() += " town";
        if (f->shown != 0) {
            std::snprintf(line, sizeof line, " gesture=%d frame=%.0f", f->shown, f->shown_frame);
            lines.back() += line;
            if (f->shown_up >= 0) lines.back() += " up=" + std::to_string(int(f->shown_up));
        }
    }
    return lines;
}

} // namespace dw4::game
