// An asset-free DW4FORM1 fixture, plus a real actor and HUD when data is available.
#include "../src/game/extra_form_view.hpp"
#include "../src/game/form_asset.hpp"
#include "../src/game/form_file.hpp"
#include "../src/game/online/cloud_save.hpp"
#include "../src/game/ghost_figures.hpp"
#include "../src/game/overhead_labels.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace dw4::engine;
using dw4::game::ExtraFormView;
using Bytes = std::vector<std::uint8_t>;

void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

Bytes fixture() {
    Bytes out;
    auto u32 = [&](std::uint32_t x) {
        for (int i = 0; i < 4; ++i) out.push_back(std::uint8_t(x >> (8 * i)));
    };
    auto f = [&](float x) { u32(std::bit_cast<std::uint32_t>(x)); };
    auto name = [&](std::string_view s) {
        out.insert(out.end(), s.begin(), s.end());
        out.resize(out.size() + 8 - s.size());
    };
    name("DW4FORM1");
    u32(extra_forms::kuzuhamon);
    u32(41); // includes both weapon sockets
    u32(1);
    u32(12);
    u32(0);
    u32(0);
    u32(3);
    u32(3);
    for (int i = 0; i < 3; ++i) {
        f(float(i == 1)); f(float(i == 2)); f(0);
        f(0); f(0); f(1);
        f(0); f(0);
        f(1); f(0);
        u32(0); u32(0);
    }
    u32(0); u32(1); u32(2);
    std::uint8_t white[] = {255, 255, 255, 255};
    Bytes png;
    auto write = [](void* dst, void* data, int n) {
        auto& bytes = *static_cast<Bytes*>(dst);
        const auto* p = static_cast<std::uint8_t*>(data);
        bytes.insert(bytes.end(), p, p + n);
    };
    check(stbi_write_png_to_func(write, &png, 1, 1, 4, white, 4) != 0, "write test PNG");
    for (int i = 0; i < 2; ++i) {
        u32(std::uint32_t(png.size()));
        out.insert(out.end(), png.begin(), png.end());
    }
    for (const auto* code : {"bn01","br01","ba01","ba02","bb01","bg01","bd01","bd02","bd03","bs01","bv01","fe01"}) {
        name(code);
        u32(2);
        f(1);
        for (int frame = 0; frame < 2 * 41; ++frame) {
            const int t = frame / 41;
            const auto clip = std::string_view(code);
            f(1); f(0); f(0); f(float(t) * (clip == "bd02" ? 2.f : clip == "bd03" ? 3.f : 1.f));
            f(0); f(1); f(0); f(frame % 41 == 25 ? 13.f : frame % 41 == 40 ? 10.f : 0.f);
            f(0); f(0); f(1); f(0);
        }
    }
    return out;
}

void knockdown(const ExtraFormView& view) {
    Engine engine{dw4::MountedResources{}};
    Node actor;
    auto play = view.ghost_playback(engine);
    auto root = [&](std::string_view clip, unsigned frame) {
        std::vector<DrawItem> draws(1);
        draws[0].owner = &actor;
        draws[0].palette = std::make_shared<std::vector<Mat4>>();
        play(&actor, clip, "", frame, {}, draws);
        return draws.front().palette->front()(3, 0);
    };
    root("sdmgD", 0);
    check(root("sdmgD", 25) == 1, "a light hit plays the flinch");
    root("ldmgD01", 26);
    check(root("ldmgD04", 56) == 2 && root("ldmgD05", 67) == 2, "knockback falls and stays down");
    root("ldmgD06", 68);
    check(root("ldmgD06", 83) == 3, "the last damage clip gets up");
}

// The model as a file beside the program: only the exact file is read, and
// anything else leaves the game without a model.
void model_file(const Bytes& good) {
    using namespace dw4::game;
    namespace fs = std::filesystem;
    check(kKuzuhamonFile.sha256.size() == 64 && kKuzuhamonFile.sha256.find_first_not_of("0123456789abcdef") == std::string_view::npos &&
          !is_form_file(kKuzuhamonFile, good), "the released file is named by its hash");
    const auto digest = online::sha256_hex(good);
    const FormFile file{"model test.dw4form", good.size(), digest};
    const auto folder = fs::temp_directory_path() / ("dw4_form_file_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(folder);
    auto write = [&](const Bytes& data) {
        std::ofstream(folder / file.name, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    };
    const bool missing = read_form_file(folder, file).empty();
    write(good);
    const auto read = read_form_file(folder, file);
    auto other = good;
    other.back() ^= 1;
    write(other);
    const bool changed = read_form_file(folder, file).empty();
    other.pop_back();
    write(other);
    const bool shorter = read_form_file(folder, file).empty();
    fs::remove_all(folder);
    check(missing && read_form_file(folder, file).empty(), "no file, no model");
    check(read == good && ExtraFormView{}.load(read), "the file beside the program is the model");
    check(changed && shorter, "a damaged file or another release's is not used");
}

void hub_figures(Engine& engine, const ExtraFormView& view) {
    using namespace dw4::game;
    FrameCamera camera;
    camera.view = look_at({100, 80, 250}, {100, 10, 50}, {0, 1, 0});
    camera.projection = perspective(.8f, 4.f / 3.f, 1.f, 4000.f);
    auto run = [&](const ExtraFormView& pack) {
        GhostFigures ghosts(pack.ghost_playback(engine));
        ghosts.set_resources(engine.resources());
        std::vector<GhostTarget> targets{{1, 0, {80, 0, 50}, 0, extra_forms::kuzuhamon, "waitG", true, 0, "w_common04"},
                                         {2, 0, {100, 0, 50}, 0, 0, "waitD", true, 0, ""},
                                         {3, 0, {120, 0, 50}, 0, extra_forms::kuzuhamon, "waitD", true, 0, ""}};
        double now = 1;
        std::vector<DrawItem> draws;
        ShadowFrame shadow;
        shadow.active = true;
        auto step = [&](double dt) {
            draws.clear();
            shadow.casters.clear();
            now += dt;
            ghosts.update(targets, std::nullopt, now);
            ghosts.draw(draws, &shadow, camera, std::nullopt, now);
        };
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        do {
            step(0);
            if (ghosts.shown() == 3) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        } while (std::chrono::steady_clock::now() < deadline);
        check(ghosts.shown() == 3 && ghosts.loaded_forms() == 1, "the hub shares Agumon's package across both forms");
        step(.10);
        check(ghosts.drawn() == 3, "the hub draws each member");
        auto custom = [](const DrawItem& i) { return i.state.form_image && i.palette; };
        if (!pack.loaded()) {
            check(std::none_of(draws.begin(), draws.end(), custom) &&
                  std::any_of(draws.begin(), draws.end(), [](const DrawItem& i) { return bool(i.palette); }),
                  "without the pack the original skin is visible");
            return;
        }
        check(std::any_of(draws.begin(), draws.end(), [&](const DrawItem& i) {
            return custom(i) && i.state.blend_enabled && i.state.modulate && i.state.modulate->w < .5f &&
                   std::abs(i.state.alpha_ref - .1f * i.state.modulate->w) < .001f;
        }), "the extra skin follows the arrival fade");
        step(.25);
        auto armed = [](const DrawItem& i) { return i.attachment && i.attachment->name == "RArm04"; };
        while (std::none_of(draws.begin(), draws.end(), armed) && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            step(0);
        }
        targets[2].clip = "runD";
        step(.05);
        step(.10);
        const auto hand = std::find_if(draws.begin(), draws.end(), armed);
        check(hand != draws.end() && std::abs(length({hand->model(0, 0), hand->model(0, 1), hand->model(0, 2)}) - .55f) < .001f,
              "the remote pistol uses its local skill and the extra form's grip");
        std::vector<const DrawItem*> bodies;
        for (const auto& item : draws) {
            if (custom(item)) bodies.push_back(&item);
            if (custom(item) || armed(item))
                check(std::any_of(shadow.casters.begin(), shadow.casters.end(), [&](const DrawItem& s) {
                    return s.geometry == item.geometry && s.model.m == item.model.m && s.palette == item.palette;
                }), "the hub shadow follows the replacement skin and weapon");
        }
        check(bodies.size() == 2 && bodies[0]->palette != bodies[1]->palette &&
              bodies[0]->model(3, 0) == 80 && bodies[1]->model(3, 0) == 120 &&
              (*bodies[0]->palette)[0](3, 0) > (*bodies[1]->palette)[0](3, 0) + .1f,
              "only the running figure changes takes, Agumon keeps its own skin");
        targets[0].gesture = 131;
        targets[0].gesture_frame = 0;
        step(.01);
        targets[0].gesture_frame = 42;
        step(.7);
        check(std::none_of(draws.begin(), draws.end(), armed), "a remote Royal Salute stows the pistol");
        check(std::none_of(shadow.casters.begin(), shadow.casters.end(), armed), "its shadow stows the pistol too");
        targets[0].gesture = 0;
        step(.01);
        step(.4);
        check(std::any_of(draws.begin(), draws.end(), armed), "the remote figure re-equips its pistol after the fade");
    };
    run(ExtraFormView{});
    run(view);
}

// Use the actual imported mesh. A correctly placed socket alone will not
// catch fingers that GL collapses to the origin at a leading zero weight.
void grip_weights(const Engine& engine, const ExtraFormView& view) {
    Node actor, right, left;
    right.name = "RArm04";
    left.name = "LArm04";
    GeometryData handle;
    for (bool paired : {false, true}) {
        std::vector<DrawItem> items(paired ? 3 : 2);
        for (auto& item : items) item.owner = &actor;
        items[0].palette = std::make_shared<std::vector<Mat4>>();
        items[1].geometry = &handle;
        items[1].attachment = &right;
        if (paired) {
            items[2].geometry = &handle;
            items[2].attachment = &left;
        }
        view.ghost_playback(engine)(&actor, "waitG", "w_common04", 0, {}, items);
        unsigned tips = 0, wrists = 0;
        for (const auto& item : items) {
            if (!item.state.form_image || !item.palette) continue;
            const auto& g = *item.geometry;
            for (std::size_t k = 0; k < g.weights.size(); k += 2) {
                const auto a = g.blend_indices[k], b = g.blend_indices[k + 1];
                if (a < 61 && b < 61) continue;
                check(a < item.palette->size() && b < item.palette->size(), "both grip joints are present");
                const auto first = g.weights[k], second = g.weights[k + 1];
                check(first >= second && std::abs(first + second - 1.f) < .0001f,
                      "the strongest grip joint comes first for the normal and GL's zero terminator");
                const auto side = a == 62 || b == 62 ? 2u : 1u;
                if (first == 1.f && a >= 61) tips |= side;
                if (first < 1.f && second > 0) wrists |= side;
            }
        }
        check(tips == (paired ? 3u : 1u) && wrists == tips, "every armed hand has solid fingers and a blended wrist");
    }
}

int weapon_hands(const DrawItem& body, const std::vector<DrawItem>& draws, const ShadowFrame* shadow = nullptr) {
    int hands = 0;
    for (const auto& item : draws) {
        if (item.owner != body.owner || !item.attachment) continue;
        const bool left = item.attachment->name == "LArm04";
        if (!left && item.attachment->name != "RArm04") continue;
        const unsigned joint = left ? 62 : 61;
        const auto& hand = body.palette->at(joint);
        const auto world = hand * body.model;
        const auto center = transform_point({left ? .07442f : -.07442f, .15199f, -.00125f}, world);
        const auto origin = transform_point({}, item.model);
        check(length(origin - center) < .001f, "the grip follows the closed palm");
        const auto dir = normalize(transform_point({left ? .204f : -.204f, .011f, .979f}, world) - transform_point({}, world));
        const auto shaft = normalize(transform_point({0, 0, 1}, item.model) - origin);
        check(dot(dir, shaft) > .999f, "the shaft passes between the curled fingers");
        hands |= left ? 2 : 1;
        if (!shadow) continue;
        check(std::any_of(shadow->casters.begin(), shadow->casters.end(), [&](const DrawItem& i) {
            return i.owner == body.owner && i.attachment && i.attachment->name == item.attachment->name &&
                   i.geometry == item.geometry && i.model.m == item.model.m;
        }), "each hand casts its own weapon at its visible grip");

        // Check the fingers themselves, independently of the socket constants.
        // The middle of the handle must be surrounded by the hand in both
        // transverse directions, including on the mirrored left mesh.
        const auto x = normalize(transform_point({1, 0, 0}, item.model) - origin);
        const auto y = normalize(transform_point({0, 1, 0}, item.model) - origin);
        unsigned sides = 0;
        for (const auto& part : draws) {
            if (part.owner != body.owner || part.palette != body.palette || !part.state.form_image) continue;
            const auto& g = *part.geometry;
            for (std::size_t k = 0; k < g.positions.size(); ++k) {
                if (g.blend_indices[2 * k] != joint || g.weights[2 * k] != 1.f) continue;
                const auto d = transform_point(g.positions[k], world) - origin;
                if (std::abs(dot(d, shaft)) > .25f) continue;
                const float dx = dot(d, x), dy = dot(d, y);
                if (dx < -.03f) sides |= 1;
                if (dx > .03f) sides |= 2;
                if (dy < -.03f) sides |= 4;
                if (dy > .03f) sides |= 8;
            }
        }
        check(sides == 15, "closed fingers wrap around the handle near its center");
    }
    return hands;
}

void actor(const std::filesystem::path& data, ExtraFormView& view, std::span<const std::uint8_t> pack) {
    auto game = std::make_unique<Engine>(data);
    auto& engine = *game;
    engine.set_card_setting(0, {CardSetting::Mode::none});
    engine.set_card_setting(1, {CardSetting::Mode::none});
    auto& sys = *engine.get<GameSystem>();
    sys.direct_start = true;
    sys.ninzu = 1;
    sys.players[0].joined = true;
    sys.players[0].digimon = extra_forms::actor;
    engine.request_stage("stag0102");
    std::array<dw4::PadSample, 4> pads{};
    pads[0].connected = true;
    auto step = [&] {
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    };
    for (int i = 0; i < 940; ++i) step();
    auto picture = [&](bool custom, Mat4* grip = nullptr) {
        std::vector<DrawItem> items;
        FrameCamera camera;
        Vec4f clear;
        ShadowFrame shadow;
        engine.render(items, camera, clear, &shadow);
        const auto* actor = engine.get<ModelCtrlManager>()->player(0)->node;
        auto equipped = [actor](const DrawItem& i) { return i.owner == actor && i.attachment; };
        const auto original = std::find_if(items.begin(), items.end(), equipped);
        check(original != items.end(), "the test character has a weapon");
        const auto* mesh = original->geometry;
        const auto original_pose = original->model;
        view.replace(engine, items, shadow);
        auto model = [](const DrawItem& i) { return i.state.form_image && i.palette; };
        auto found = std::find_if(items.begin(), items.end(), model);
        check((found != items.end()) == custom, "only extra actor draws the new body");
        if (!custom) return 0.0f;
        check(found->state.form_image->pixels.size() == 4 && found->palette->size() == 41, "image and skin palette");
        const auto weapon = std::find_if(items.begin(), items.end(), equipped);
        check(weapon != items.end() && weapon->geometry == mesh && weapon->model.m != original_pose.m,
              "equipped weapon follows the imported hand");
        const auto& m = weapon->model;
        if (grip) *grip = m;
        const int skill = sys.players[0].stats.weapon_skill_no;
        const float expected = skill == 4 || skill == 5 ? .55f : .66f;
        for (int axis = 0; axis < 3; ++axis)
            check(std::abs(length({m(axis, 0), m(axis, 1), m(axis, 2)}) - expected) < .001f,
                  "weapon scale is uniform in all axes");
        check(std::any_of(shadow.casters.begin(), shadow.casters.end(), [&](const DrawItem& i) {
            return equipped(i) && i.geometry == mesh && i.model.m == weapon->model.m;
        }), "weapon and shadow follow the same socket");
        check(std::any_of(items.begin(), items.end(), [](const DrawItem& i) {
            return i.state.form_image && !i.palette && i.state.form_image->width == 96;
        }), "HUD portrait belongs to the extra actor");
        const auto caster = std::find_if(shadow.casters.begin(), shadow.casters.end(), model);
        check(shadow.active && caster != shadow.casters.end() && caster->palette == found->palette &&
              caster->geometry == found->geometry && caster->model.m == found->model.m,
              "shadow proxy uses the exact visible mesh, pose and position");
        check(std::none_of(shadow.casters.begin(), shadow.casters.end(), [&](const DrawItem& i) {
            return i.owner == found->owner && !i.state.form_image && !equipped(i);
        }), "no original player silhouette remains");
        return (*found->palette)[0](3, 0);
    };
    picture(false);
    ExtraFormView none; // (a build without the model)
    check(none.missing_model(engine).empty(), "nobody plays the extra form: nothing to say");
    sys.players[0].base_isuse[extra_forms::kuzuhamon] = 1; // previously granted private test character
    sys.load_species(engine, 0, extra_forms::kuzuhamon);
    {
        std::vector<DrawItem> items;
        FrameCamera camera;
        Vec4f clear;
        ShadowFrame shadow;
        engine.render(items, camera, clear, &shadow);
        const auto* actor = engine.get<ModelCtrlManager>()->player(0)->node;
        none.replace(engine, items, shadow);
        check(std::any_of(items.begin(), items.end(), [&](const DrawItem& i) { return i.owner == actor && i.palette && !i.state.form_image; }),
              "without the model she has her actor's figure");
        check(!none.missing_model(engine).empty() && none.missing_model(engine).empty(), "and the game says so once");
        check(view.missing_model(engine).empty(), "with the model there is nothing to say");
    }
    check(picture(true) == 0, "motion starts at first sample");
    {
        auto& skill = sys.players[0].stats.weapon_skill_no;
        auto& model = sys.players[0].weapons[0];
        const auto saved = skill;
        const auto saved_model = model;
        Mat4 axe, blade, maul, starter;
        skill = 0;
        model = "w_axe03";
        picture(true, &axe);
        model = "w_maul01";
        picture(true, &maul);
        model = "w_common00";
        picture(true, &starter);
        skill = 1;
        model = "w_sword01";
        picture(true, &blade);
        skill = saved;
        model = saved_model;
        check(starter.m == axe.m && maul.m == blade.m, "the starter axe follows the axe, the maul keeps its original grip");
        for (int i = 0; i < 3; ++i)
            check(std::abs(axe(0, i) + blade(0, i)) < .001f && std::abs(axe(1, i) + blade(1, i)) < .001f &&
                  axe(2, i) == blade(2, i) && axe(3, i) == blade(3, i), "the axe turns around its shaft, preserving the grip");
    }
    for (int i = 0; i < 15; ++i) step();
    check(std::abs(picture(true) - 0.25f) < 0.001f, "motion advances with simulation");
    hub_figures(engine, view);
    check(std::abs(picture(true) - 0.25f) < 0.001f, "remote poses leave the local player's clock alone");
    // Load the three actual controller models from the stage scripts.
    // The test rig's right and left hands are at y=10 and y=13. The
    // controller's original attack effects originate much lower.
    auto& p = sys.players[0];
    const int weapons[] = {275, 274, 267};
    for (int i = 0; i < 3; ++i) p.devices.at(p.power_socket.at(i)).record = weapons[i];
    sys.recalc_player(engine, 0);
    engine.request_stage("stag0102");
    for (int i = 0; i < 3000 && (engine.pending_stage() || engine.loading() || !engine.stage_active()); ++i) step();
    check(engine.stage_active() && !engine.pending_stage() && !engine.loading(), "weapon stage loaded");
    for (int i = 0; i < 500; ++i) step();
    ExtraFormView actual;
    if (!pack.empty()) check(actual.load(pack), "the supplied pack loads for the pose checks");
    auto attack = [&](std::string_view model, bool custom) {
        auto* models = engine.get<ModelCtrlManager>();
        const bool shot = model == "x_100gunv01";
        const bool real = custom && actual.loaded();
        const int expected_hands = model == "x_100slashv01" ? 1 : 3;
        auto grips = [&](std::vector<DrawItem> draws, ShadowFrame shadow) {
            const auto* actor = models->player(0);
            actual.replace(engine, draws, shadow);
            auto body = std::find_if(draws.begin(), draws.end(), [&](const DrawItem& i) {
                return i.owner == actor->node && i.state.form_image && i.palette;
            });
            check(body != draws.end(), "the equipped player has the imported skin");
            check(body->palette->size() == (expected_hands == 3 ? 63u : 62u), "only equipped hands use the closed grip");
            check(weapon_hands(*body, draws, &shadow) == expected_hands, "both pistols, both claws or just the right blade");
        };
        int swinging = 0, resting = 0;
        int masks = 0;
        bool returned = false;
        float launch = 0;
        for (int tick = 0; tick < 78; ++tick) {
            pads[0].buttons = tick < 4 ? dw4::pad_button::a : 0;
            step();
            std::vector<DrawItem> draws;
            FrameCamera camera;
            Vec4f clear;
            ShadowFrame shadow;
            engine.render(draws, camera, clear, &shadow);
            // Start the attack and idle clips, then sample each past its five-step fade.
            // Keep the synthetic rig below for the independent effect checks.
            if (real) {
                const auto* actor = models->player(0);
                check(actor && actor->node, "the armed actor remains present");
                if (actor->seq_name.starts_with("SQ_ATCK")) {
                    if (++swinging == 1 || swinging == 7) grips(draws, shadow);
                } else if (swinging && actor->seq_name == "SQ_WAIT") {
                    if (++resting == 1 || resting == 7) grips(draws, shadow);
                }
            }
            const auto before = draws;
            view.replace(engine, draws, shadow);
            for (const auto& ram : models->rams()) {
                if (!ram->generated || ram->info_name != model || !ram->seq_name.starts_with("SQ_ATCK")) continue;
                auto owns = [&](const DrawItem& i) { return i.owner == ram->node; };
                const auto old = std::find_if(before.begin(), before.end(), owns);
                if (old == before.end()) continue;
                const auto now = std::find_if(draws.begin(), draws.end(), owns);
                check(now != draws.end(), "weapon effect survives the actor replacement");
                const int bit = ram->seq_name == "SQ_ATCK02" ? 2 : 1;
                const auto dy = now->model(3, 1) - old->model(3, 1);
                if (!custom) check(now->model.m == old->model.m, "ordinary actor retains its own attack effects");
                else if (!(masks & bit)) {
                    const auto y = now->model(3, 1) - models->player(0)->node->matrix(3, 1);
                    const float expected = shot ? 12.55f : bit == 2 ? 13.f : 10.f;
                    check(std::abs(y - expected) < 1.f, "the attack starts at the appropriate hand or paired muzzle");
                    if (!shot) {
                        auto span = [](const Mat4& m) { return length({m(0, 0), m(0, 1), m(0, 2)}); };
                        const float radius = model == "x_100armv01" ? .72f : .66f;
                        check(std::abs(span(now->model) - radius * span(old->model)) < .001f,
                              "shortened weapon has a matching swipe radius");
                    }
                    launch = dy;
                } else if (shot) {
                    check(dy >= -.001f && dy <= launch + .001f, "shot leaves the animated hand");
                    returned |= std::abs(dy) < .001f;
                }
                masks |= bit;
            }
        }
        if (real) check(swinging >= 7 && resting >= 7, "each weapon reached an attack and a settled idle pose");
        check(masks == (model == "x_100armv01" ? 3 : 1), "expected weapon sequences reached the renderer");
        if (shot && custom) check(returned, "at range the bolt is back on its simulated path");
    };
    auto cycle = [&] {
        pads[0].buttons = dw4::pad_button::right;
        step();
        pads[0].buttons = 0;
        for (int i = 0; i < 30; ++i) step();
    };
    attack("x_100gunv01", true);
    cycle();
    attack("x_100armv01", true);
    cycle();
    attack("x_100slashv01", true);
    if (!pack.empty()) {
        using namespace dw4::game;
        grip_weights(engine, actual);
        const auto* actor = engine.get<ModelCtrlManager>()->player(0);
        auto captured = [&](int id = 0, double frame = 0.) {
            std::vector<DrawItem> draws;
            FrameCamera camera;
            Vec4f clear;
            ShadowFrame shadow;
            engine.render(draws, camera, clear, &shadow);
            const auto before = engine.net_fingerprint();
            const std::array<GestureSpot, 1> gesture{{{.id = id, .frame = frame}}};
            actual.replace(engine, draws, shadow, gesture);
            check(before == engine.net_fingerprint(), "the extra pose leaves the engine alone");
            auto body = std::find_if(draws.begin(), draws.end(), [](const DrawItem& i) { return i.state.form_image && i.palette; });
            check(body != draws.end(), "the pack supplies a skinned model");
            if (actor->seq_name == "SQ_ATCKTM") {
                const auto head = player_head_joint(engine, actor->info_name, 0, *actor->node);
                const auto& base = actor->node->runtime_matrix ? *actor->node->runtime_matrix : actor->node->matrix;
                const float rise = head ? form_head_rise(extra_forms::kuzuhamon, head->y - actor->node->matrix(3, 1)) : 0;
                check(std::abs(body->model(3, 1) - base(3, 1) - rise) < .001f, "the release follows the skeleton's leap");
            }
            const auto& pose = *body->palette;
            check(std::all_of(pose.begin(), pose.end(), [](const Mat4& m) {
                return std::all_of(m.m.begin(), m.m.end(), [](float v) { return std::isfinite(v); });
            }), "all sampled matrices are finite");
            const int hands = weapon_hands(*body, draws);
            if (id && find_gesture(id)->weapon_hidden) check(!hands, "a bare-handed gesture hides the weapon");
            if (actor->seq_name == "SQ_WAIT" && !id) check(hands, "the idle carries a weapon");
            return *body->palette;
        };
        const auto stand = captured();
        for (const auto& row : gesture_table()) {
            const auto gesture = captured(row.id, 29);
            check(gesture[39].m != stand[39].m || gesture[25].m != stand[25].m, "the extra form plays each gesture");
        }
        check(captured()[39].m == stand[39].m, "the next idle has no trace of the gesture");
        int airborne = 0, charging = 0, full = 0;
        float low = 100.f, high = -100.f;
        Mat4 early, late;
        for (int i = 0; i < 96; ++i) {
            pads[0].buttons = i < 3 ? dw4::pad_button::x : 0;
            step();
            const auto pose = captured();
            if ((actor->seq_name == "SQ_JUMP" || actor->seq_name == "SQ_FALL") && ++airborne > 5) {
                const float y = transform_point({0, .1f, 0}, pose.front()).y;
                low = std::min(low, y);
                high = std::max(high, y);
            }
        }
        check(airborne > 12 && high - low < .01f, "the actual jump follows the actor's height exactly once");
        for (int i = 0; i < 180; ++i) {
            pads[0].buttons = dw4::pad_button::a;
            step();
            const auto pose = captured();
            if (actor->wait_name == "Atck02") {
                if (++charging == 10) early = pose[39];
                late = pose[39];
            }
            if (actor->wait_name == "Atck03") ++full;
        }
        check(charging >= 55 && full > 5 && early.m != late.m, "the charge winds up and stays ready");
        pads[0].buttons = 0;
        bool released = false;
        for (int i = 0; i < 108; ++i) {
            step();
            if (actor->seq_name == "SQ_ATCKTM") {
                const auto pose = captured();
                released |= pose[39].m != late.m;
            }
        }
        check(released, "full charge transitions to a heavy swing");
    }
    sys.load_species(engine, 0, 0);
    picture(false);
    attack("x_100slashv01", false);
}
} // namespace

int main(int argc, char** argv) {
    try {
        ExtraFormView view;
        const auto model = dw4::game::embedded_kuzuhamon();
#ifdef DW4_EMBEDDED_KUZUHAMON
        check(!model.empty() && ExtraFormView{}.load(model), "embedded model must decode");
#else
        check(model.empty(), "base builds contain no extra model");
#endif
        auto load = [&](const Bytes& data) { return view.load(data); };
        auto good = fixture();
        for (int offset : {0, 8, 12, 24, 28, 32, 75, 80, 184, 200}) {
            auto bad = good;
            bad[offset] = 0xff;
            check(!load(bad) && !view.loaded(), "bad field must disable pack");
        }
        auto bad = good;
        bad.pop_back();
        check(!load(bad), "truncated clip");
        good.push_back(1);
        check(!load(good), "trailing bytes");
        good.pop_back();
        check(load(good), "valid pack after failed loads");
        knockdown(view);
        model_file(good);
        if (argc > 1 && *argv[1]) {
            const auto file = argc > 2 ? dw4::game::read_form_file(argv[2]) : Bytes{};
            if (argc > 2) check(!file.empty(), "the requested test model must be present");
            actor(argv[1], view, file.empty() ? model : std::span<const std::uint8_t>(file));
        }
        std::cout << "Form renderer checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
