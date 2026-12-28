// The picture beside the state (docs/ROLLBACK_D2.md, "The picture writes nothing"): dw4/engine/picture_cache.hpp and
// Engine::render in the rollback arena.
//
// With game data (argument 1 or DW4_TEST_DATA) the same visits of a town and a dungeon run with no picture, one and
// five a step, offline, with the shared camera and with a camera per member, in the arena and as the one pass that
// simulates and draws on the CRT heap: the same net fingerprint after every step, the same tick state at the end, the
// same picture, and no page of the arena written by one.
#include "engine_home.hpp"

#include "arena_guard.hpp"
#include "arena_heap.hpp"
#include "state_arena.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/picture_cache.hpp"
#include "dw4/engine/tick_state.hpp"
#include "dw4/state_scope.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
using dw4::game::EngineHome;
using dw4::game::EnginePlace;
using dw4::game::HomeOptions;

int g_checks = 0, g_failures = 0;
void check(bool ok, const std::string& what) {
    ++g_checks;
    if (ok) return;
    ++g_failures;
    std::cout << "FAIL " << what << std::endl;
}

// ---------------------------------------------------------------- the cache itself

void cache() {
    auto cache = make_picture_cache();
    const Node a, b;
    GeometryData* const first = &cache->particles(&a, 0);
    GeometryData* const second = &cache->particles(&a, 1);
    first->positions.assign(100, {1, 2, 3});
    for (std::size_t i = 0; i < 300; ++i) (void)cache->particles(&b, i);
    check(first != second && &cache->particles(&a, 0) == first && &cache->particles(&a, 1) == second, "cache: a record's buffer keeps its address");
    check(first->positions.size() == 100, "cache: and its contents");
    int x = 0, y = 0;
    ActionPeek* const peek = &cache->peek(&x);
    peek->locals.resize(20);
    check(&cache->peek(&y) != peek && &cache->peek(&x) == peek, "cache: one pose for each action");
    cache->new_stage();
    check(cache->particles(&a, 0).positions.empty() && cache->peek(&x).locals.empty(), "cache: a new stage starts empty");
}

// ---------------------------------------------------------------- a picture's contents

// Everything the renderer reads of a draw list, without an address.
class Digest {
public:
    void bytes(const void* at, std::size_t n) {
        const auto* p = static_cast<const unsigned char*>(at);
        for (std::size_t i = 0; i < n; ++i) hash_ = (hash_ ^ p[i]) * 0x100000001b3ull;
    }
    template <class T>
        requires std::is_arithmetic_v<T> || std::is_enum_v<T>
    void add(T value) {
        bytes(&value, sizeof(value));
    }
    void add(const Vec3f& v) { add(v.x), add(v.y), add(v.z); }
    void add(const Vec4f& v) { add(v.x), add(v.y), add(v.z), add(v.w); }
    void add(const Mat4& m) { bytes(m.m.data(), sizeof(m.m)); }
    template <class T> void add(const std::optional<T>& v) {
        add(v.has_value());
        if (v) add(*v);
    }
    template <class T> void add(const std::vector<T>& v) {
        add(v.size());
        if constexpr (std::is_arithmetic_v<T>) bytes(v.data(), v.size() * sizeof(T));
        else
            for (const auto& x : v) add(x);
    }
    void add(const std::array<std::int32_t, 4>& v) {
        for (const auto x : v) add(x);
    }
    void add(const ObjectView& view) { add(view ? view.reference() : 0xffffffffu); }
    void add(const Attribute* a) {
        add(a != nullptr);
        if (a) add(a->object), add(a->color), add(a->ambient), add(a->matrix);
    }
    std::uint64_t value() const { return hash_; }

private:
    std::uint64_t hash_ = 0xcbf29ce484222325ull;
};

struct Picture {
    std::vector<DrawItem> items;
    ShadowFrame shadow;
    FrameCamera camera;
    Vec4f clear{};
    void draw(Engine& engine, const PictureView& view = {}) { engine.render(items, camera, clear, &shadow, view); }
    void drop() {
        std::vector<DrawItem>().swap(items);
        std::vector<DrawItem>().swap(shadow.casters);
        std::vector<DrawItem>().swap(shadow.receivers);
    }
};

void add(Digest& d, const std::vector<DrawItem>& items) {
    d.add(items.size());
    for (const auto& item : items) {
        d.add(item.node->object), d.bytes(item.node->name.data(), item.node->name.size());
        const GeometryData& g = *item.geometry;
        d.add(g.positions), d.add(g.normals), d.add(g.colors), d.add(g.texcoords), d.add(g.weights), d.add(g.blend_indices), d.add(g.indices);
        d.add(g.weight_count), d.add(g.valid), d.add(g.streamed);
        const RenderState& s = item.state;
        d.add(item.model), d.add(s.texture), d.add(s.texture_enabled), d.add(s.blend_enabled), d.add(s.blend_src), d.add(s.blend_dst);
        d.add(s.alpha_test), d.add(s.alpha_func), d.add(s.alpha_ref), d.add(s.depth_test), d.add(s.depth_write), d.add(s.depth_func);
        d.add(s.cull_enabled), d.add(s.cull_mode), d.add(s.lighting), d.add(s.color), d.add(s.modulate), d.add(s.texture_matrix), d.add(s.texcoord_source);
        d.add(s.diffuse), d.add(s.ambient), d.add(s.emission), d.add(s.fog), d.add(s.fog_params), d.add(s.lights.size());
        for (const auto* light : s.lights) d.add(light);
        d.add(s.projection), d.add(s.view), d.add(s.viewport), d.add(s.color_write), d.add(s.vertex_blend);
        d.add(item.layer), d.add(item.order), d.add(item.phase), d.add(item.texture_phase), d.add(item.sequence_time), d.add(item.texture_sequence_time);
        d.add(item.palette != nullptr);
        if (item.palette) d.add(*item.palette);
    }
}
std::uint64_t digest(const Picture& p) {
    Digest d;
    add(d, p.items);
    d.add(p.camera.view), d.add(p.camera.projection), d.add(p.clear), d.add(p.shadow.active);
    if (p.shadow.active) {
        d.add(p.shadow.light_view), d.add(p.shadow.light_projection), d.add(p.shadow.factor);
        add(d, p.shadow.casters), add(d, p.shadow.receivers);
    }
    return d.value();
}

// ---------------------------------------------------------------- the visits

enum class Cameras {
    offline, // one player, not online
    shared,  // two members and one camera: outside the arena the one pass that simulates and draws
    each     // two members, a camera for each
};
struct Plan {
    const char* stage = "";
    Cameras cameras = Cameras::offline;
    std::uint64_t ticks = 0;
    std::size_t players() const { return cameras == Cameras::offline ? 1 : 2; }
};
constexpr Plan kPlans[] = {
    {"stag0101", Cameras::offline, 900}, // a town, with its water, effects and the status window
    {"dng101b1", Cameras::offline, 800}, // a dungeon, left by its exit shortly before that, and as long in the town behind it
    {"stag0101", Cameras::shared, 900},
    {"dng101b1", Cameras::shared, 900},
    {"stag0101", Cameras::each, 900},
    {"dng101b1", Cameras::each, 900},
};
constexpr std::uint64_t kLoadLimit = 2400, kSafeLimit = 300;

// (tests/tick_state_tests.cpp's walk; START opens the status window and B closes it.)
PadSample pad_for(std::uint64_t frame, int slot) {
    PadSample p;
    p.connected = true;
    static const int dirs[8][2] = {{0, 60}, {42, 42}, {60, 0}, {42, -42}, {0, -60}, {-42, -42}, {-60, 0}, {-42, 42}};
    const auto& dir = dirs[(frame / std::uint64_t(150 + 40 * slot) + std::uint64_t(slot)) % 8];
    p.left.x = float(dir[0]) / 74.0f;
    p.left.y = float(dir[1]) / 74.0f;
    if ((frame + std::uint64_t(slot) * 11) % 37 < 2) p.buttons |= dw4::pad_button::a;
    if ((frame + std::uint64_t(slot) * 7) % 211 < 2) p.buttons |= dw4::pad_button::x;
    if (slot == 0 && frame % 500 < 2) p.buttons = dw4::pad_button::start;
    if (slot == 0 && frame % 500 >= 90 && frame % 500 < 92) p.buttons = dw4::pad_button::b;
    return p;
}

void start(Engine& engine, const Plan& plan) {
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_rollback_picture_tests_cards");
    {
        DW4_ENGINE_WRITE(engine);
        if (auto* sound = engine.get<SoundManager>()) (void)sound->missing_cues(engine, {});
        auto* system = engine.get<GameSystem>();
        system->direct_start = true;
        const char* const species[] = {"p_agumon", "p_dorumon"};
        for (std::size_t s = 0; s < plan.players(); ++s) {
            system->players[s].joined = true;
            system->players[s].digimon = species[s];
        }
    }
    if (plan.cameras != Cameras::offline) {
        OnlineRules rules;
        rules.enabled = true;
        rules.present = 3;
        rules.player_cameras = plan.cameras == Cameras::each ? 3 : 0;
        engine.set_online(rules);
        engine.set_split_identity(0);
    }
    engine.request_stage(plan.stage);
}

struct Seen {
    std::vector<std::uint64_t> prints;   // the net fingerprint after every step's pictures
    std::vector<std::uint64_t> pictures; // the first picture of every step
    std::vector<std::uint8_t> state;     // the canonical tick state at the end
    std::string unsafe;                  // why there is none
    std::uint64_t waited = 0;            // steps after the visit to a tick that has one
    std::size_t first_pages = 0, first_pictures = 0; // written by the pictures that may decode something
    std::size_t other_pages = 0, other_pictures = 0;
    std::size_t particles = 0, moved = 0; // particle items; buffers beyond one for each record of a timer
    std::size_t arena_particles = 0;
    std::size_t items = 0, palettes = 0, shadows = 0;
};

// One visit. `pictures`: how many each step shows; the first is the plain one, the others are drawn wider, with the
// step's before camera, from aside: whatever a display or a menu may ask for.
Seen visit(EngineHome& home, Engine& engine, const Plan& plan, int pictures) {
    Seen seen;
    start(engine, plan);
    Picture picture, other;
    bool stood = false; // (offline the walk may leave by an exit: the next stage is a part of the visit then)
    std::optional<Mat4> before;
    std::map<const Node*, std::set<const GeometryData*>> buffers; // what each timer's items pointed to
    dw4::rollback::StateArena* const arena = home.in_arena() ? home.arena() : nullptr;
    const auto pages = [&] { return arena ? arena->collect() : 0; };
    while (!engine.load_end_frame() ? engine.frame() < kLoadLimit : engine.frame() < engine.load_end_frame() + plan.ticks) {
        std::array<PadSample, 4> pads{};
        for (int s = 0; s < int(plan.players()); ++s) pads[std::size_t(s)] = pad_for(engine.frame(), s);
        engine.step(pads);
        stood = stood || engine.load_end_frame();
        if (!engine.held()) {
            if (!pictures) engine.traverse_scene();
            for (int k = 0; k < pictures; ++k) {
                Picture& shown = k ? other : picture;
                PictureView view;
                if (k == 1 || k == 4) view.previous_view = before;
                if (k == 3) {
                    view.debug_camera = picture.camera;
                    view.debug_camera->view(3, 2) -= 40.0f;
                }
                engine.set_picture_widen(k == 2 ? 0.75f : k == 4 ? 0.5f : 1.0f);
                // (The step's own traversal first: render() would catch up with it.)
                if (!k && arena) engine.traverse_scene();
                (void)pages();
                shown.draw(engine, view);
                const std::size_t written = pages();
                // The first picture, and the first of each wider kind, may meet something nobody has decoded yet:
                // drawn once more, it must not.
                seen.first_pages += written;
                ++seen.first_pictures;
                if (arena && written) {
                    shown.draw(engine, view);
                    seen.other_pages += pages();
                    ++seen.other_pictures;
                }
            }
            engine.set_picture_widen(1.0f);
            if (pictures) {
                seen.pictures.push_back(digest(picture));
                before = picture.camera.view;
                for (const auto& item : picture.items) {
                    ++seen.items;
                    seen.palettes += item.palette != nullptr;
                    if (item.node->kind != NodeKind::particle_timer) continue;
                    ++seen.particles;
                    seen.arena_particles += arena && arena->heap()->owns(item.geometry);
                    if (engine.load_end_frame()) buffers[item.node].insert(item.geometry);
                }
                seen.shadows += picture.shadow.active;
            }
        }
        seen.prints.push_back(engine.net_fingerprint());
        home.commit();
    }
    check(stood, std::string("visit of ") + plan.stage + ": a stage stands");
    for (const auto& [node, list] : buffers) seen.moved += list.size() > node->particles.size() ? list.size() - node->particles.size() : 0;
    // The state at the end, at the next tick that has one. Only an online engine has: the offline player becomes a
    // member alone for it.
    if (plan.cameras == Cameras::offline) {
        OnlineRules alone;
        alone.enabled = true;
        alone.present = 1;
        engine.set_online(alone);
        engine.set_split_identity(0);
    }
    for (std::uint64_t n = 0; n < kSafeLimit && !engine.state_safe(); ++n, ++seen.waited) {
        std::array<PadSample, 4> pads{};
        for (std::size_t s = 0; s < plan.players(); ++s) pads[s].connected = true;
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
        home.commit();
    }
    seen.unsafe = engine.state_unsafe_reason();
    if (seen.unsafe.empty()) seen.state = engine.save_tick_state(TickForm::canonical);
    picture.drop();
    other.drop();
    engine.set_online(OnlineRules{});
    return seen;
}

std::size_t common(const std::vector<std::uint64_t>& a, const std::vector<std::uint64_t>& b) {
    std::size_t n = 0;
    while (n < a.size() && n < b.size() && a[n] == b[n]) ++n;
    return n;
}
void same_state(const std::string& at, const Seen& a, const Seen& b) {
    const std::size_t n = common(a.prints, b.prints);
    check(!a.prints.empty() && n == a.prints.size() && n == b.prints.size(),
          at + ": the same state after every step (" + std::to_string(n) + " of " + std::to_string(a.prints.size()) + ")");
    // (Two states that were never saved are equal as well: that is no comparison.)
    std::string where = std::to_string(a.state.size()) + " bytes";
    if (a.state.empty() || b.state.empty()) where = "none was saved: " + (a.state.empty() ? a.unsafe : b.unsafe);
    else if (a.state != b.state) where = "first " + first_differing_section(a.state, b.state);
    check(!a.state.empty() && a.state == b.state, at + ": the same tick state at the end (" + where + ")");
}

void visits(const std::filesystem::path& data) {
    HomeOptions options;
    options.enabled = true;
    EngineHome home(options);
    check(home.enabled(), "visits: the arena is made");
    if (!home.enabled()) return;
    for (const Plan& plan : kPlans) {
        const std::string at = std::string(plan.stage) + (plan.cameras == Cameras::offline ? ", offline" : plan.cameras == Cameras::shared ? ", the shared camera" : ", a camera per member");
        const auto run = [&](EnginePlace place, int pictures) {
            Engine& engine = home.replace(data, place);
            Seen seen = visit(home, engine, plan, pictures);
            home.clear();
            return seen;
        };
        const Seen none = run(EnginePlace::session, 0);
        const Seen one = run(EnginePlace::session, 1);
        const Seen five = run(EnginePlace::session, 5);
        const Seen plain = run(EnginePlace::offline, 1);
        std::cout << at << ": " << one.items << " items in " << one.pictures.size() << " pictures, " << one.palettes << " skinned, " << one.particles << " particle items, "
                  << one.shadows << " with a shadow; first pictures wrote " << one.first_pages << " / " << five.first_pages << " pages in " << one.first_pictures << " / "
                  << five.first_pictures << ", drawn again " << one.other_pages << " / " << five.other_pages << " in " << one.other_pictures << " / " << five.other_pictures
                  << "; tick state " << none.state.size() << " bytes, " << none.waited << " steps later" << std::endl;
        same_state(at + ", no picture and one", none, one);
        same_state(at + ", one picture and five", one, five);
        same_state(at + ", in the arena and as one pass on the CRT heap", one, plain);
        const std::size_t n = common(one.pictures, plain.pictures);
        check(!one.pictures.empty() && n == one.pictures.size() && n == plain.pictures.size(),
              at + ": every picture is the one pass's (" + std::to_string(n) + " of " + std::to_string(plain.pictures.size()) + ")");
        check(one.pictures == five.pictures, at + ": further pictures change none");
        check(one.other_pages == 0 && five.other_pages == 0, at + ": a picture writes nothing");
        check(one.first_pages == 0 && five.first_pages == 0, at + ": nor does the first one (" + std::to_string(one.first_pages) + ", " + std::to_string(five.first_pages) + " pages)");
        check(one.moved == 0 && plain.moved == 0, at + ": the particles' buffers keep their addresses (" + std::to_string(one.moved) + " moved)");
        check(one.arena_particles == 0, at + ": and lie outside the arena");
        check(one.items > 0 && one.palettes > 0 && one.shadows > 0, at + ": there is something to see");
        if (std::string_view(plan.stage) == "stag0101") check(one.particles > 0, at + ": with particles");
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        cache();
        std::filesystem::path data;
        if (argc > 1) data = argv[1];
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (!data.empty() && std::filesystem::exists(data)) visits(data);
        else std::cout << "rollback picture: no game data (DW4_TEST_DATA), the visits are skipped" << std::endl;
    } catch (const std::exception& e) {
        std::cout << "FAIL " << e.what() << std::endl;
        return 1;
    }
    std::cout << "rollback picture tests: " << g_checks << " checks, " << g_failures << " failures" << std::endl;
    return g_failures ? 1 : 0;
}
