// Far sounds (docs/SEAMLESS.md 5.3, docs/ROUND_FAR_SOUNDS_NOTES.md). The
// original keeps the players of a co-op game on one screen and plays every
// sound at full volume. Online the leash is off and the members of an
// instance can be anywhere in the stage, so each machine's output plays a
// sound effect or voice of another member's doing only while its source is
// in that machine's picture or near its own Digimon.
//
// Every script run, strike, demo work, post, model update and quick panel
// carries the origin of the sounds it starts (Engine::OriginScope): the model
// or member they come from and the members that cause them or that they happen
// to. SoundManager keeps it per play id and, once a step, projects the source
// with this machine's camera; the mixer ramps the sound in and out. Always
// heard: what the listener causes or what happens to him, what happens near
// his Digimon, what nobody caused (an enemy's own attack, a torch, a lift's
// loop) unless it is nearer another member's Digimon than his, sounds without
// a place (the HUD, shared windows, shared countdowns, music and ambience)
// and everything while a scene every member watches is on the screen. A
// member alone in his instance therefore hears what the original plays.
//
// All of it is presentation: the simulation, the sound manager's state, the
// tick state, the fingerprints and the wire never see it. Offline, in LAN
// sessions and in the hub stages no origin is kept and every sound plays.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <vector>

namespace dw4::engine {

namespace {

bool trace_sound() {
    static const bool on = std::getenv("DW4_TRACE_SOUND") != nullptr;
    return on;
}

std::uint8_t member_bit(int slot) { return slot >= 0 && slot < 4 ? std::uint8_t(1u << slot) : std::uint8_t(0); }

// Window models (i_*, j_*) that stand in the stage all the same: the panel
// over a Digimon (level up, skill up, an item's effect) and the status icons.
bool stage_panel(std::string_view model) { return model.starts_with("i_getitempnl") || model.starts_with("i_stdownic"); }

// The sounds of a countdown or an earthquake are everyone's, whatever starts
// them (a switch, an orb, a boss): the time runs and the cameras shake for
// the whole instance.
bool shared_event(std::string_view sound) { return sound.starts_with("z3COUNT") || sound == "cmQUAKE"; }

// A source's size when the model has neither a body box nor a bound (an
// effect), and the limits for the others, in world units (a Digimon is about
// 12 high).
constexpr float kDefaultRadius = 12.0f, kMinRadius = 8.0f, kMaxRadius = 220.0f;
// A bound past this is no place: stag0203's train r_trainz02 stands at the
// origin and runs along its whole track inside its model.
constexpr float kNoPlace = 600.0f;
// How far past the picture's edge, in half pictures, a source is still heard:
// more for a sound that plays already, so that a source on the edge does not
// flicker.
constexpr float kMarginIn = 0.05f, kMarginOut = 0.15f;
// Heard around the listener's Digimon whatever the picture shows (behind the
// camera, just past an edge), from the source's sphere, in world units; and
// how much more a sound that plays already keeps (the near circle and the
// nearest member), so that it does not flicker.
constexpr float kNear = 100.0f, kKeepNear = 1.15f;
// The fades, in AX frames of 5 ms: into the picture 60 ms, out of it 150 ms.
constexpr float kFadeIn = 1.0f / 12.0f, kFadeOut = 1.0f / 30.0f;
// Steps a sound is kept after neither the game nor the audio's copy of the
// driver holds it (the copy runs a few frames behind the game).
constexpr std::uint64_t kKeep = 120;

Vec3f transformed(const Mat4& m, const Vec3f& v) {
    return {v.x * m(0, 0) + v.y * m(1, 0) + v.z * m(2, 0) + m(3, 0), v.x * m(0, 1) + v.y * m(1, 1) + v.z * m(2, 1) + m(3, 1),
            v.x * m(0, 2) + v.y * m(1, 2) + v.z * m(2, 2) + m(3, 2)};
}

// The first bound below a model's node (the node's own lies in its parent's space).
const Node* bound_below(const Node* node, int depth) {
    for (const auto* child : node->children) {
        if (!child) continue;
        if (child->has_bound) return child;
        if (depth > 0)
            if (const auto* found = bound_below(child, depth - 1)) return found;
    }
    return nullptr;
}

std::string describe(const SoundOrigin& origin) {
    std::string text = origin.member >= 0 ? "member " + std::to_string(origin.member)
                       : !origin.model.empty() ? origin.model + "#" + std::to_string(origin.index)
                                               : std::string(origin.own ? "a window" : "the instance");
    text += " of";
    bool any = false;
    for (int slot = 0; slot < 4; ++slot)
        if (origin.members & (1u << slot)) {
            text += " " + std::to_string(slot);
            any = true;
        }
    return text + (any ? "" : " nobody");
}

} // namespace

// ---------------------------------------------------------------------------
// Whose a sound is and where it comes from
// ---------------------------------------------------------------------------
SoundOrigin Engine::member_origin(int slot) {
    SoundOrigin origin;
    if (slot < 0 || slot > 3) return origin;
    origin.members = member_bit(slot);
    origin.member = slot;
    return origin;
}

SoundOrigin Engine::own_window_origin(int slot) {
    SoundOrigin origin;
    origin.members = member_bit(slot);
    origin.own = origin.members != 0;
    return origin;
}

SoundOrigin Engine::origin_or_trigger(const SoundOrigin& origin, int trigger) {
    if (origin.members || origin.own || origin.placed()) {
        // (A model's update is over when what it posted is delivered.)
        SoundOrigin on = origin;
        on.self = false;
        return on;
    }
    return member_origin(trigger);
}

SoundOrigin ModelCtrlManager::sound_origin(const ModelRam& ram) const {
    SoundOrigin origin;
    if (ram.info_name.starts_with("i_") || ram.info_name.starts_with("j_")) {
        // A window: the instance's, on every screen (a member's own copy,
        // "name@slot", has its owner, SoundManager::OwnSounds), or a member's
        // exit prompt.
        if (Engine::prompt_window(ram.info_name)) return Engine::own_window_origin(ram.index);
        if (!stage_panel(ram.info_name)) return origin;
    }
    origin.model = ram.info_name;
    origin.index = ram.index;
    origin.members = ram.sound_members;
    if (ram.is_player) origin.members |= member_bit(ram.index);
    if (ram.owner_name.starts_with("p_")) origin.members |= member_bit(ram.owner_index);
    return origin;
}

// ---------------------------------------------------------------------------
// The output of this machine
// ---------------------------------------------------------------------------
bool SoundManager::in_picture(const FrameCamera& camera, float widen, const Vec3f& centre, float radius, float margin) {
    const Vec3f eye = transformed(camera.view, centre);
    const auto& p = camera.projection;
    const auto clip = [&](int j) { return eye.x * p(0, j) + eye.y * p(1, j) + eye.z * p(2, j) + p(3, j); };
    const float w = clip(3);
    const float depth = std::max(w, 0.0f) * (1.0f + margin);
    if (w <= -radius) return false; // behind the eye
    return std::fabs(clip(0) * widen) <= depth + radius * std::fabs(p(0, 0)) * widen &&
           std::fabs(clip(1)) <= depth + radius * std::fabs(p(1, 1)) && clip(2) <= std::max(w, 0.0f) + radius;
}

void SoundManager::follow_started(Engine& engine, std::uint64_t serial, const std::string& name) {
    if (!engine.scenes_scoped()) return;
    const auto& origin = engine.sound_origin();
    if (shared_event(name) || (!origin.own && !origin.placed())) {
        if (trace_sound()) engine.log("sound origin " + name + " (" + std::to_string(serial) + "): the instance");
        return;
    }
    Followed followed;
    followed.name = name;
    followed.frame = followed.seen = engine.frame();
    followed.origins.push_back({origin});
    if (trace_sound()) engine.log("sound origin " + name + " (" + std::to_string(serial) + "): " + describe(origin));
    followed_.insert_or_assign(serial, std::move(followed));
}

// The repeat lock is the whole instance's (SOUND PLAY, 50 ms): two members
// striking in two corners of the stage within it give one sound. It comes
// from both places then, else the second member would not hear his own strike.
void SoundManager::follow_refused(Engine& engine, const std::string& name, int owner) {
    if (followed_.empty() || !engine.scenes_scoped()) return;
    // The sound that holds the lock: the last one of that name.
    auto holder = followed_.end();
    for (auto it = followed_.begin(); it != followed_.end(); ++it)
        if (it->second.name == name) holder = it;
    if (holder == followed_.end()) return;
    // (The lock may be a sound of no place, which every machine plays and no entry names.)
    if (engine.frame() > holder->second.frame + 3) return;
    auto& followed = holder->second;
    const SoundOrigin origin = owner >= 0 ? Engine::own_window_origin(owner) : engine.sound_origin();
    if (!origin.own && !origin.placed()) {
        // The instance's: heard everywhere from now on (a sound mixed already fades in).
        followed.origins.clear();
        followed.wanted = true;
        return;
    }
    if (trace_sound()) engine.log("sound origin " + name + " (" + std::to_string(holder->first) + ") also: " + describe(origin));
    followed.origins.push_back({origin});
    // (`fresh` stays as it is: a sound that was mixed already keeps its level
    // and margin, and only fades if the new source changes whether it is heard.)
}

// The source's middle and size now; a source that is gone (an erased effect,
// a model made again for something else) leaves its sound where it was.
void SoundManager::locate(Engine& engine, FollowedOrigin& followed) const {
    if (followed.gone || !followed.origin.placed()) return;
    auto* models = engine.get<ModelCtrlManager>();
    if (!models) return;
    const ModelCtrlManager::ModelRam* ram = followed.origin.member >= 0 ? models->player(followed.origin.member)
                                                                        : models->find(followed.origin.model, followed.origin.index);
    const bool first = !followed.located;
    if (!ram || !ram->node) return;
    if (followed.origin.member < 0) {
        if (first && !followed.life) followed.life = ram->life;
        if (ram->life != followed.life || (!first && !ram->generated)) {
            followed.gone = true;
            return;
        }
    }
    const auto& m = ram->node->matrix;
    Vec3f lo{}, hi{};
    bool box = false;
    if (ram->hit && !ram->hit->boxes.empty()) {
        for (const auto& [a, b] : ram->hit->boxes) {
            lo = box ? Vec3f{std::min(lo.x, a.x), std::min(lo.y, a.y), std::min(lo.z, a.z)} : a;
            hi = box ? Vec3f{std::max(hi.x, b.x), std::max(hi.y, b.y), std::max(hi.z, b.z)} : b;
            box = true;
        }
    } else if (first) {
        if (const auto* bound = bound_below(ram->node, 6)) {
            lo = bound->bound_min;
            hi = bound->bound_max;
            box = true;
        }
    }
    if (box) {
        const Vec3f half{(hi.x - lo.x) * 0.5f, (hi.y - lo.y) * 0.5f, (hi.z - lo.z) * 0.5f};
        followed.offset = {(lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, (lo.z + hi.z) * 0.5f};
        const float size = std::sqrt(half.x * half.x + half.y * half.y + half.z * half.z);
        if (!(size < kNoPlace) && !ram->info_name.starts_with("x_")) return; // (never located: heard, as before)
        followed.radius = std::clamp(size, kMinRadius, kMaxRadius);
        box = size < kNoPlace;
    }
    if (!box && first) {
        followed.offset = {0, kDefaultRadius * 0.5f, 0};
        followed.radius = kDefaultRadius;
    }
    followed.point = transformed(m, followed.offset);
    followed.located = true;
}

void SoundManager::follow_sounds(Engine& engine) {
    if (followed_.empty()) return;
    const std::uint64_t frame = engine.frame();
    // The sounds still held: by the game's entries or, as tails, by the voices of the audio's copy.
    const auto hold = [&](std::uint64_t serial) {
        if (!serial) return;
        if (const auto it = followed_.find(serial); it != followed_.end()) it->second.seen = frame;
    };
    for (const auto& stream : streams_) hold(stream.serial);
    for (const auto& entry : sfp_) hold(entry.serial);
    if (mirror_.live())
        for (int i = 0; i < sndf::Driver::kVoices; ++i)
            if (mirror_.driver().voices()[std::size_t(i)].used) hold(mirror_.voice_tag(i).serial);
    std::erase_if(followed_, [&](const auto& entry) { return frame > entry.second.seen + kKeep; });
    if (followed_.empty()) return;

    const int listener = listener_slot_;
    auto* cameras = engine.get<CameraManager>();
    // The picture of this step: the member's camera (a defeated member's
    // picture follows the nearest living one's, Engine::picture_slot) with
    // the widescreen widening the renderer used.
    const int slot = engine.picture_slot();
    const bool all = listener < 0 || !cameras || !engine.scenes_scoped() || cameras->demo_picture(slot);
    FrameCamera camera;
    if (!all) cameras->frame_camera(engine, camera, slot);
    const float widen = engine.picture_widen() > 0.0f ? engine.picture_widen() : 1.0f;
    // Where this machine listens from: the Digimon its picture shows (its
    // member's, or the one a defeated member's picture follows); and the
    // other members' Digimon in the instance.
    const auto* models = engine.get<ModelCtrlManager>();
    const auto centre = [](const ModelCtrlManager::ModelRam& ram) {
        const auto& m = ram.node->matrix;
        return Vec3f{m(3, 0), m(3, 1) + kDefaultRadius * 0.5f, m(3, 2)};
    };
    std::optional<Vec3f> here;
    std::vector<Vec3f> others;
    if (!all && models)
        for (int member = 0; member < 4; ++member) {
            const auto* ram = models->player(member);
            if (!ram || !ram->node) continue;
            if (member == slot) here = centre(*ram);
            else if (member != listener) others.push_back(centre(*ram));
        }
    const auto distance = [](const Vec3f& a, const Vec3f& b) {
        const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };
    for (auto& [serial, followed] : followed_) {
        bool wanted = all || followed.origins.empty();
        const bool playing = followed.wanted && !followed.fresh;
        const float margin = playing ? kMarginOut : kMarginIn, keep = playing ? kKeepNear : 1.0f;
        for (auto& from : followed.origins) {
            locate(engine, from);
            if (from.origin.members & member_bit(listener)) wanted = true;
            else if (from.origin.own) continue;
            else if (!from.located || !here) wanted = true; // (no place found, or no Digimon to listen from: heard, as before)
            else if (!wanted) {
                const float mine = distance(from.point, *here);
                // Near the listener's Digimon; or nobody's doing and nearer
                // him than any other member (alone: always, as the original).
                bool hear = mine <= kNear * keep + from.radius;
                if (!hear && !from.origin.members) {
                    hear = true;
                    for (const auto& other : others) hear = hear && mine <= distance(from.point, other) * keep;
                }
                wanted = hear || in_picture(camera, widen, from.point, from.radius, margin);
            }
        }
        // (A sound left over from the stage before keeps its verdict.)
        if (followed.origins.empty() && !followed.fresh) continue;
        if (trace_sound() && (followed.fresh || wanted != followed.wanted)) {
            char line[160];
            const Vec3f p = followed.origins.empty() ? Vec3f{} : followed.origins.front().point;
            std::snprintf(line, sizeof line, "at (%.0f, %.0f, %.0f) radius %.0f, listener %d, frame %llu", p.x, p.y, p.z,
                          followed.origins.empty() ? 0.0f : followed.origins.front().radius, listener, static_cast<unsigned long long>(frame));
            engine.log("sound " + std::string(wanted ? "heard " : "out of the picture ") + followed.name + " (" + std::to_string(serial) + "), " +
                       (followed.origins.empty() ? std::string("the instance") : describe(followed.origins.front().origin)) + ", " + line);
        }
        followed.wanted = wanted;
        if (followed.fresh) {
            followed.fresh = false;
            followed.from = followed.level = wanted ? 1.0f : 0.0f;
        }
    }
}

void SoundManager::step_levels() {
    for (auto& [serial, followed] : followed_) {
        followed.from = followed.level;
        if (followed.wanted) followed.level = std::min(1.0f, followed.level + kFadeIn);
        else followed.level = std::max(0.0f, followed.level - kFadeOut);
    }
}

std::vector<SoundManager::FollowedSound> SoundManager::followed_sounds() const {
    std::vector<FollowedSound> out;
    for (const auto& [serial, followed] : followed_) {
        FollowedSound sound{serial, {}, {}, followed.wanted, followed.level};
        bool placed = false;
        for (const auto& from : followed.origins) {
            if (from.located && !placed) sound.point = from.point;
            placed = placed || from.located;
            sound.origins.push_back(from.origin);
        }
        out.push_back(std::move(sound));
    }
    return out;
}

} // namespace dw4::engine
