// The engine's picture (Engine::render) and the scene traversals of a step
// without one (traverse_scene, the per-slot cameras' union pass). What a
// picture leaves out or moves: online_cameras.cpp.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/picture_cache.hpp"
#include "dw4/state_scope.hpp"
#include "online_detail.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>

namespace dw4::engine {

TraversalContext Engine::frame_context(std::vector<DrawItem>* out, FrameCamera& camera, Vec4f& clear_color, const PictureView& view,
                                       const PictureOverrides* overrides) {
    clear_color = {0, 0, 0, 1};
    if (auto* bk = get<BkColorManager>()) clear_color = bk->color();
    if (auto* cam = get<CameraManager>()) cam->frame_camera(*this, camera);
    TraversalContext context;
    // The stage camera's igFrustCullTraversal (8040B3EC) traverses the
    // whole frame (ROOTATTR: scenes and 2D layers) with the game's camera.
    context.cull = true;
    context.cull_camera = camera;
    context.picture_cull = !view.debug_camera;
    context.picture_widen = picture_->widen;
    if (!view.debug_camera) context.picture_previous_view = view.previous_view;
    if (view.debug_camera) camera = *view.debug_camera;
    context.cache = &scenes_;
    context.pictures = picture_.get();
    context.time = time_;
    context.camera = camera;
    context.output = out;
    context.frame = frame_;
    if (auto* models = get<ModelCtrlManager>()) models->install_actor_hook(*this, context);
    if (auto* actions = get<ActionManager>()) {
        context.actor_pose = [this, actions](const Node& actor, bool traversed) {
            return traversed ? actions->pose_for(actor, time_) : actions->peek_pose(actor, time_, *picture_);
        };
        if (overrides) {
            // A picture with poses of its own (PictureOverrides): the actors
            // of those players' models, resolved once for this pass. Every
            // detail level is one of them, and so is the actor the shadow
            // proxy copies its pose from (copy_model asks with the player's
            // own actor). Only the peek path takes them. A pose made for
            // another skeleton than the model's present one (its form or
            // its stage changed since) is left out.
            std::vector<std::pair<const Node*, const ActorPose*>> given;
            if (const auto* sys = get<GameSystem>())
                for (int slot = 0; slot < 4; ++slot) {
                    const auto* pose = overrides->poses[std::size_t(slot)];
                    const auto* ram = pose ? actions->find(sys->players[std::size_t(slot)].digimon, slot) : nullptr;
                    if (!ram || !ram->database || pose->skeleton != &ram->database->skeleton()) continue;
                    for (const auto* actor : ram->actors)
                        if (actor) given.emplace_back(actor, pose);
                }
            if (!given.empty())
                context.actor_pose = [simulated = std::move(context.actor_pose), given = std::move(given)](const Node& actor, bool traversed) {
                    if (!traversed)
                        for (const auto& [node, pose] : given)
                            if (node == &actor) return pose;
                    return simulated(actor, traversed);
                };
        }
    }
    Mat4 inverse_view;
    if (invert(camera.view, inverse_view)) context.camera_position = {inverse_view(3, 0), inverse_view(3, 1), inverse_view(3, 2)};
    return context;
}

float Engine::picture_widen() const { return picture_->widen; }
void Engine::set_picture_widen(float widen) { picture_->widen = widen; }

namespace {
// DW4_TRACE_TRAVERSAL_TIME (development measurement, PictureCache::traversal_ns):
// the CPU time of each traversal pass. Off, it reads no clock.
bool trace_traversal_time() {
    static const bool on = std::getenv("DW4_TRACE_TRAVERSAL_TIME") != nullptr;
    return on;
}
struct PassTimer {
    std::uint64_t& ns;
    std::uint64_t& count;
    bool on = trace_traversal_time();
    std::chrono::steady_clock::time_point start = on ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    ~PassTimer() {
        if (!on) return;
        ns += std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count());
        ++count;
    }
};
} // namespace

// Per-slot cameras (OnlineRules::player_cameras, docs/SEAMLESS.md 4.2): the
// simulation pass of the step, culled against the union of every member
// camera's frustum (the first member's camera first: it takes the
// view-dependent values), without draw items, and the shadow casters under
// every member's light. Every machine of an instance computes every member's
// camera from the lockstep inputs, so the union is the same everywhere. With
// one camera it is the original traversal.
void Engine::traverse_union() {
    if (rebooting_) return;
    PassTimer timer{picture_->traversal_ns[2], picture_->traversal_count[2]};
    FrameCamera camera;
    Vec4f clear_color;
    TraversalContext context = frame_context(nullptr, camera, clear_color);
    if (auto* cameras = get<CameraManager>()) {
        bool first = true;
        for (int slot = 0; slot < 4; ++slot) {
            if (!(online_.player_cameras & (1u << slot))) continue;
            FrameCamera own;
            cameras->frame_camera(*this, own, slot);
            if (first) context.cull_camera = own;
            else context.extra_cull.push_back(own);
            first = false;
        }
    }
    context.union_cull = true;
    traverse(&global_root_, context);
    if (auto* shadows = get<ShadowManager>()) shadows->traverse(context);
    union_frame_ = frame_;
    union_time_ = time_;
}

void Engine::traverse_scene() {
    DW4_ENGINE_ENTRY(step);
    // As render(): the same nodes in the same order with the same camera,
    // time and poses; only the draw items (geometry, particle quads, skin
    // palettes, lights) are left out.
    if (rebooting_) return;
    const detail::MxcsrGuard mxcsr;
    if (online_.player_cameras) {
        traverse_union();
        return;
    }
    PassTimer timer{picture_->traversal_ns[1], picture_->traversal_count[1]};
    FrameCamera camera;
    Vec4f clear_color;
    TraversalContext context = frame_context(nullptr, camera, clear_color);
    traverse(&global_root_, context);
    if (auto* shadows = get<ShadowManager>()) shadows->traverse(context);
    scene_frame_ = frame_;
    scene_time_ = time_;
}

void Engine::watch_items(std::vector<DrawItem>& out, FrameCamera& camera, bool culled, const PictureView& view) {
    DW4_ENGINE_ENTRY(picture);
    const detail::MxcsrGuard mxcsr;
    DW4_HOST_HEAP_SCOPE(); // (as a picture's pass of its own)
    out.clear();
    if (rebooting_) return;
    Vec4f clear_color;
    TraversalContext context = frame_context(&out, camera, clear_color, view);
    context.simulate = false;
    if (!culled) context.cull = context.picture_cull = false;
    traverse(&global_root_, context);
}

void Engine::render(std::vector<DrawItem>& out, FrameCamera& camera, Vec4f& clear_color, ShadowFrame* shadow, const PictureView& view,
                    const PictureOverrides* overrides) {
    // A picture of its own: the step's simulating traversal comes first, as an
    // entry of its own, once per step (a traversal at the same world time
    // changes nothing).
    const bool apart = picture_apart() || (overrides && overrides->any());
    if (apart && !rebooting_ && !scene_traversed()) traverse_scene();
    DW4_ENGINE_ENTRY(picture);
    const detail::MxcsrGuard mxcsr;
    // (What a picture makes is the host's: its lists, and in a pass of its own
    // everything on the way there as well. The one pass that simulates and draws
    // runs outside the arena only.)
    DW4_HOST_HEAP_SCOPE();
    out.clear();
    // VISetBlack (0x803162E0): a rebooting console shows black.
    if (rebooting_) {
        clear_color = {0, 0, 0, 1};
        if (shadow) shadow->active = false;
        return;
    }
    if (apart) {
        // This machine's picture changes nothing: every node takes its peek
        // path. It keeps the widescreen widening and the smooth motion rule
        // (the previous step's view of this camera, set by the host).
        PassTimer timer{picture_->traversal_ns[3], picture_->traversal_count[3]};
        TraversalContext context = frame_context(&out, camera, clear_color, view, overrides);
        context.simulate = false;
        std::vector<std::pair<const Node*, Vec3f>> shifts;
        if (online_.player_cameras) {
            // Per-slot cameras: its own.
            FrameCamera local = context.cull_camera;
            if (auto* cameras = get<CameraManager>()) cameras->frame_camera(*this, local, picture_slot());
            context.cull_camera = local;
            context.camera = view.debug_camera ? *view.debug_camera : local;
            camera = context.camera;
            Mat4 inverse_view;
            if (invert(camera.view, inverse_view)) context.camera_position = {inverse_view(3, 0), inverse_view(3, 1), inverse_view(3, 2)};
            // The floor map centred on this machine's member (picture_map_shifts).
            picture_map_shifts(shifts);
            if (!shifts.empty()) context.picture_shifts = &shifts;
        }
        // A local player camera needs a matching frustum. The simulation
        // above still traverses the authored camera(s) in their usual order.
        if (overrides && overrides->camera && !view.debug_camera) {
            camera = context.camera = context.cull_camera = *overrides->camera;
            Mat4 inverse;
            if (invert(camera.view, inverse)) context.camera_position = {inverse(3, 0), inverse(3, 1), inverse(3, 2)};
        }
        // Not this machine's: in a multi-member instance the other members' item
        // name lines and exit prompts, and (SEAMLESS.md 5.3, also with the
        // shared camera of a solo instance) the other members' window copies and
        // the layers its own window hides.
        std::vector<const Node*> hidden;
        if (online_.player_cameras || (online_.enabled && scoped_picture_filter())) picture_hidden_roots(hidden);
        if (overrides) hidden.insert(hidden.end(), overrides->hidden.begin(), overrides->hidden.end());
        const auto shadow_hidden = hidden.size();
        if (overrides) hidden.insert(hidden.end(), overrides->eye_hidden.begin(), overrides->eye_hidden.end());
        if (!hidden.empty()) context.picture_hidden = &hidden;
        traverse(&global_root_, context);
        // Keep private layers and gesturing weapons out of both passes.
        hidden.resize(shadow_hidden);
        std::stable_partition(out.begin(), out.end(), [](const DrawItem& item) { return !item.state.blend_enabled; });
        if (shadow) {
            shadow->active = false;
            if (auto* shadows = get<ShadowManager>()) shadows->render(*this, context, *shadow);
        }
        return;
    }
    PassTimer timer{picture_->traversal_ns[0], picture_->traversal_count[0]};
    TraversalContext context = frame_context(&out, camera, clear_color, view);
    traverse(&global_root_, context);
    // The scene traversal submits its packages to the igSorter it holds at
    // +0x44 (geometry 801DDB84 -> 80205684). Its begin (801DB82C) resets the
    // sorter (8020551C), its end (801DB688) flushes it (80204A80, vtable
    // 804B37AC +5C). DW4 runs it with _mode (+0xC) SORT_TRANSPARENT (1) and
    // _transparencyDrawMode (+0x4C) 0: a package whose effective
    // igBlendStateAttr is on goes to _transpPackages (+0x18), every other one
    // is drawn at once in traversal order; the flush appends the closed
    // compound packages (_opaquePackages +0x1C: in the stages only the
    // igProjectiveShadowShader receiver pass 801FE348, which the renderer
    // draws at the boundary) and then the transparent ones in submission
    // order, without a distance sort (bits 4/8 clear). The whole frame is one
    // traversal of ROOTATTR (the layers live under its LAYERPARENT, 80301368),
    // so the 2D layers share both lists with the 3D scene.
    std::stable_partition(out.begin(), out.end(), [](const DrawItem& item) { return !item.state.blend_enabled; });
    if (shadow) {
        shadow->active = false;
        if (auto* shadows = get<ShadowManager>()) shadows->render(*this, context, *shadow);
    }
}

} // namespace dw4::engine
