// The crown beside a crowned enemy (src/game/crown_icons.hpp), with the game
// data (argument 1 or DW4_TEST_DATA), in stag0102, where the game has crowned
// Goburimon of its own:
//  - the game never sends SETRAREICON itself, so its own picture has no crown;
//    with CrownIcons every crowned enemy has one, 60 fields after it came;
//  - it is the crown the simulation's own icon makes when SETRAREICON is sent
//    by hand (the original's way): the same geometry, place, facing, size,
//    colour and drawing state, for every rarity;
//  - the pictures leave the simulation alone: the same fingerprints and tick
//    state hashes with and without, alone and online with either camera;
//  - a fall, an erased enemy, a new one in its model, another stage, a state
//    taken back, a viewer who comes later, smooth motion.
#include "crown_icons.hpp"
#include "interpolation.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/tick_state.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
using dw4::game::CrownIcons;
using ModelRam = ModelCtrlManager::ModelRam;

int checks{};
void check(bool ok, const std::string& what) {
    ++checks;
    if (!ok) throw std::runtime_error(what);
}

// Goburimon of rarity 1 to 5 on Normal, and an ordinary one.
constexpr int kCrowned[5] = {379, 382, 385, 388, 391};
constexpr int kOrdinary = 1;
constexpr const char* kModel = "e_goburi";

struct Rig {
    // `present`: 0 offline, else the members' mask; `cameras`: theirs.
    explicit Rig(const std::filesystem::path& data, std::uint8_t present = 0, std::uint8_t cameras = 0) : engine(data) {
        engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_crown_icons_tests_cards");
        engine.cheats().god = true;
        auto* sys = engine.get<GameSystem>();
        sys->direct_start = true;
        for (int slot = 0; slot < 4; ++slot) sys->players[std::size_t(slot)].joined = ((present ? present : 1) >> slot & 1) != 0;
        if (present) {
            OnlineRules rules;
            rules.enabled = true;
            rules.present = present;
            rules.player_cameras = cameras;
            engine.set_online(rules);
            engine.set_split_identity(0);
        }
        go("stag0102");
        // Past the stage's start (A leafs through its talk).
        int waited = 0;
        const auto ready = [&] {
            const auto* player = models().player(0);
            return player && player->control_enabled && player->on_ground && (!present || engine.staff_safe(0, true));
        };
        while (waited < 300 || !ready()) {
            if (++waited > 4000) throw std::runtime_error("the player never gets ready");
            buttons = waited > 300 && waited % 40 < 3 ? dw4::pad_button::a : 0;
            step();
        }
        buttons = 0;
        steps(30);
        // Only the enemies of the test, and they stand still.
        send("GENERATER", std::nullopt, -1, "RESET");
        for (const auto& ram : models().rams())
            if (ram->category == "ENEMY") ram->generated = false;
    }
    ~Rig() { engine.set_online({}); }

    Engine engine;
    // For a member who joins later: the stage's load snapshot and the steps of
    // the load.
    std::uint64_t serial{};
    std::vector<std::uint8_t> snapshot;
    std::vector<std::array<PadSample, 4>> load_log;
    bool loaded = true;
    CrownIcons crowns;
    bool with_crowns = true;
    std::uint16_t buttons{}; // the first player's pad
    std::vector<DrawItem> items;
    FrameCamera camera;
    ShadowFrame shadow;

    ModelCtrlManager& models() { return *engine.get<ModelCtrlManager>(); }
    void go(const std::string& stage) {
        engine.request_stage(stage);
        for (int i = 0; i < 6000; ++i) {
            step();
            if (engine.stage_name() == stage && engine.stage_active() && !engine.loading() && !engine.pending_stage()) return;
        }
        throw std::runtime_error(stage + " does not load");
    }
    void step() {
        std::array<PadSample, 4> pads{};
        const auto present = engine.online().enabled ? engine.online().present : 1;
        for (int slot = 0; slot < 4; ++slot) pads[std::size_t(slot)].connected = (present >> slot & 1) != 0;
        pads[0].buttons = buttons;
        engine.step(pads);
        if (const auto* s = engine.stage_snapshot(); s && s->serial != serial) {
            serial = s->serial;
            snapshot = engine.snapshot_bytes(SnapshotForm::raw);
            load_log.clear();
            loaded = false;
        } else if (!loaded) {
            load_log.push_back(pads);
            loaded = engine.load_end_frame() == engine.frame();
        }
        // As the host: no picture in a held field.
        if (engine.held()) return;
        Vec4f clear;
        engine.render(items, camera, clear, &shadow);
        if (with_crowns) crowns.add(engine, items, camera);
    }
    void steps(int count) {
        for (int i = 0; i < count; ++i) step();
    }
    void send(std::string_view category, std::optional<std::string_view> name, int index, std::string_view command, Packet packet = {}) {
        engine.messenger().send(engine, category, name, index, command, packet);
    }
    // An enemy beside the player, as a generator makes it, and held there.
    ModelRam& make(int index, int record, float side) {
        auto* ram = models().find(kModel, index);
        check(ram && !ram->generated, "a free Goburimon " + std::to_string(index));
        const auto* player = models().player(0);
        check(player && player->node, "a player");
        Packet packet;
        packet.ints = {record, 250};
        packet.vectors = {{player->node->matrix(3, 0) + side, player->node->matrix(3, 1), player->node->matrix(3, 2) + 10.0f}, {0, 0, 0}};
        send("MODELCTRL", kModel, index, "GENERATE", std::move(packet));
        send("MODELCTRL", kModel, index, "OFCTRL");
        check(ram->generated && ram->record == record, "a Goburimon of record " + std::to_string(record));
        return *ram;
    }
    // The original's own way (0x8034BD18..0x8034BD74).
    void command(int index, int rarity) {
        Packet rare;
        rare.ints = {rarity};
        // (Sent between two steps: a generator's enemy comes within the next.)
        engine.messenger().post(engine.time() + frames_to_time(61), "MODELCTRL", kModel, index, "SETRAREICON", std::move(rare));
    }
    // The crowns in the picture: two items each, the line and the crown.
    std::vector<const DrawItem*> icon_items() {
        std::set<const Node*> nodes;
        const auto walk = [&](const auto& self, const Node* node) -> void {
            if (!node || !nodes.insert(node).second) return;
            for (const auto* child : node->children) self(self, child);
        };
        if (const auto* icon = models().find("i_rareicon", 0)) walk(walk, icon->node);
        std::vector<const DrawItem*> out;
        for (const auto& item : items)
            if (nodes.contains(item.node)) out.push_back(&item);
        return out;
    }
    int crowns_drawn() {
        const auto found = icon_items();
        check(found.size() % 2 == 0, "a crown is a line and a crown: " + std::to_string(found.size()) + " items");
        return int(found.size() / 2);
    }
};

// What a crown item is to the renderer.
struct Look {
    std::string node;
    Mat4 model, uv;
    bool textured{}, blended{}, lit{}, depth_test{}, depth_write{}, fog{};
    int src{}, dst{};
    Vec4f modulate{};
    std::size_t vertices{}, lights{};
    std::string image;
    // How many blended items of the 3D scene come after it (the drawing order).
    int blended_after{};
};
std::vector<Look> looks(Rig& rig) {
    std::vector<Look> out;
    const auto icons = rig.icon_items();
    for (const auto* item : icons) {
        const auto& s = item->state;
        Look l;
        l.node = item->node->name;
        l.model = item->model;
        l.uv = s.texture_matrix.value_or(Mat4{});
        l.textured = s.texture_enabled && s.texture;
        l.blended = s.blend_enabled;
        l.lit = s.lighting;
        l.depth_test = s.depth_test;
        l.depth_write = s.depth_write;
        l.fog = s.fog;
        l.src = s.blend_src;
        l.dst = s.blend_dst;
        l.modulate = s.modulate.value_or(Vec4f{1, 1, 1, 1});
        l.vertices = item->geometry->positions.size();
        l.lights = s.lights.size();
        if (s.texture) l.image = std::string(s.texture->image.str(2));
        for (const auto* other = item + 1; other < rig.items.data() + rig.items.size(); ++other)
            if (other->state.blend_enabled && !other->state.projection && !other->state.viewport &&
                std::find(icons.begin(), icons.end(), other) == icons.end())
                ++l.blended_after;
        out.push_back(l);
    }
    // (By place, so that both ways list the same crown at the same index.)
    std::sort(out.begin(), out.end(), [](const Look& a, const Look& b) {
        return std::make_tuple(a.node, a.model(3, 0), a.model(3, 2)) < std::make_tuple(b.node, b.model(3, 0), b.model(3, 2));
    });
    return out;
}
float apart(const Mat4& a, const Mat4& b) {
    float most = 0;
    for (std::size_t i = 0; i < a.m.size(); ++i) most = std::max(most, std::abs(a.m[i] - b.m[i]));
    return most;
}

constexpr int kStill = 110; // so long the enemies of the next run stand still
// The same enemies twice: once the simulation makes the icons, once the
// picture does.
std::map<int, std::vector<Look>> watch(const std::filesystem::path& data, const std::vector<int>& rarities, bool by_command) {
    Rig rig(data);
    rig.with_crowns = !by_command;
    for (std::size_t i = 0; i < rarities.size(); ++i) {
        const int index = int(i);
        rig.make(index, kCrowned[rarities[i] - 1], 12.0f * float(i) - 18.0f);
        if (by_command) rig.command(index, rarities[i]);
    }
    std::map<int, std::vector<Look>> out;
    for (int field = 1; field <= 180; ++field) {
        rig.step();
        out[field] = looks(rig);
        if (field == kStill) rig.send("MODELCTRL", kModel, 0, "ONCTRL"); // (one of them goes for the player)
    }
    return out;
}

void as_the_original(const std::filesystem::path& data) {
    for (const auto& rarities : {std::vector<int>{1, 2, 3, 4}, std::vector<int>{5}}) {
        const auto original = watch(data, rarities, true), ours = watch(data, rarities, false);
        const auto wanted = rarities.size() * 2;
        int first = 0, first_ours = 0;
        for (const auto& [field, list] : original)
            if (!first && !list.empty()) first = field;
        for (const auto& [field, list] : ours)
            if (!first_ours && !list.empty()) first_ours = field;
        check(first >= 60 && first <= 63, "the simulation's icon comes with the 60 fields' delay: " + std::to_string(first));
        check(first_ours == first, "the picture's crown comes at the same time: " + std::to_string(first_ours) + " and " + std::to_string(first));
        // The fade in, then two swells.
        float place = 0, uv = 0;
        for (int field = first; field <= 180; ++field) {
            const auto &a = original.at(field), &b = ours.at(field);
            check(a.size() == wanted && b.size() == wanted, "every crowned enemy has its crown in field " + std::to_string(field) + ": " +
                                                                std::to_string(a.size()) + " and " + std::to_string(b.size()) + " items");
            for (std::size_t i = 0; i < a.size(); ++i) {
                const auto &x = a[i], &y = b[i];
                check(x.node == y.node && x.vertices == y.vertices && x.textured == y.textured && x.image == y.image, "the same part of the icon");
                check(x.blended == y.blended && x.src == y.src && x.dst == y.dst && x.lit == y.lit && x.depth_test == y.depth_test &&
                          x.depth_write == y.depth_write && x.fog == y.fog && x.lights == y.lights,
                      "the same drawing state of " + x.node);
                check(x.modulate.x == y.modulate.x && std::abs(x.modulate.w - y.modulate.w) < 0.005f,
                      "the same colour of " + x.node + " in field " + std::to_string(field) + ": " + std::to_string(x.modulate.w) + " and " +
                          std::to_string(y.modulate.w));
                check(x.blended_after == y.blended_after, "the same place in the drawing order: " + std::to_string(x.blended_after) + " and " +
                                                              std::to_string(y.blended_after) + " blended items after " + x.node);
                if (field <= kStill) place = std::max(place, apart(x.model, y.model));
                uv = std::max(uv, apart(x.uv, y.uv));
            }
        }
        // Then they walk. The original's status work runs before its enemy moves:
        // its icon stands where the enemy was a step ago, the picture's where
        // the enemy is.
        float walked = 0, behind = 0;
        for (int field = kStill; field < 180; ++field) {
            const auto &a = original.at(field + 1), &b = ours.at(field);
            for (std::size_t i = 0; i < a.size(); ++i) {
                if (a[i].node != "baselineShape") continue; // (at the enemy's own place)
                for (int axis = 0; axis < 3; ++axis) {
                    behind = std::max(behind, std::abs(a[i].model(3, axis) - b[i].model(3, axis)));
                    walked = std::max(walked, std::abs(ours.at(kStill)[i].model(3, axis) - b[i].model(3, axis)));
                }
            }
        }
        std::cout << "rarity " << rarities.front() << "..: first field " << first << " / " << first_ours << ", largest difference " << place
                  << " (placement), " << uv << " (texture), " << behind << " on the way over " << walked << '\n';
        check(place < 0.005f && uv < 0.001f, "the same place, facing, size and colour");
        check(behind < 0.005f && walked > 1.0f, "it goes with its enemy");
    }
}

// The same run with and without the crowns in its pictures.
void simulation_untouched(const std::filesystem::path& data, std::uint8_t present, std::uint8_t cameras, const std::string& what) {
    std::vector<std::uint64_t> with, without;
    int hashes = 0;
    for (const bool crowns : {true, false}) {
        Rig rig(data, present, cameras);
        rig.with_crowns = crowns;
        rig.make(0, kCrowned[0], -12);
        rig.make(1, kCrowned[4], 12);
        rig.make(2, kOrdinary, 0);
        rig.send("MODELCTRL", kModel, 0, "ONCTRL"); // (one of them fights)
        auto& prints = crowns ? with : without;
        for (int field = 0; field < 240; ++field) {
            rig.step();
            prints.push_back(rig.engine.fingerprint());
            prints.push_back(rig.engine.net_fingerprint());
            // (Only a room has a tick state, and not in every tick.)
            if (field % 20 == 19 && rig.engine.state_unsafe_reason().empty()) {
                prints.push_back(rig.engine.tick_state_hash());
                ++hashes;
            }
        }
        check(rig.crowns_drawn() == (crowns ? 2 : 0), what + ": two crowns, none on the ordinary one and none by the game itself: " +
                                                          std::to_string(rig.crowns_drawn()));
        if (!crowns) continue;
        // The crown looks at this picture's camera: its face is the billboard's.
        Mat4 eye;
        check(invert(rig.camera.view, eye), what + ": a camera");
        for (const auto* item : rig.icon_items()) {
            const Vec3f to{eye(3, 0) - item->model(3, 0), eye(3, 1) - item->model(3, 1), eye(3, 2) - item->model(3, 2)};
            const Vec3f face{item->model(2, 0), item->model(2, 1), item->model(2, 2)};
            check(dot(to, face) / (length(to) * length(face)) > 0.98f, what + ": the crown faces the camera");
        }
    }
    check(with == without, what + ": the simulation runs the same with the crowns in the picture");
    check(!present || hashes >= 2, what + ": tick states were compared");
    std::cout << what << ": " << with.size() << " prints equal, " << hashes / 2 << " tick states among them\n";
}

// The game's own crowned generators (stag0102 has them for rarity 1 to 5).
void generators(const std::filesystem::path& data) {
    for (const int rarity : {1, 5}) {
        Rig rig(data);
        Packet which;
        const std::string name = "GENE-a0" + std::to_string(rarity);
        which.strings = {name};
        rig.send("GENERATER", std::nullopt, -1, "START", std::move(which));
        const ModelRam* ram = nullptr;
        for (int i = 0; i < 900 && !ram; ++i) {
            // (It waits for a player close by.)
            for (const auto& radar : rig.engine.get<GeneraterManager>()->radar_waiting()) {
                if (radar.name != name) continue;
                auto& at = rig.models().player(0)->node->matrix;
                at(3, 0) = radar.base.x;
                at(3, 1) = radar.base.y;
                at(3, 2) = radar.base.z;
            }
            rig.step();
            for (const auto& r : rig.models().rams())
                if (r->category == "ENEMY" && r->generated && r->record == kCrowned[rarity - 1]) ram = r.get();
        }
        check(ram != nullptr, "the crowned generator makes its enemy");
        rig.steps(62);
        check(rig.crowns.shown() >= 1, "a generator's crowned enemy has its crown");
        std::cout << "generator of rarity " << rarity << ": " << rig.crowns.shown() << " crowns\n";
    }
}

// Under the status window the crown is drawn when the simulation's own icon
// would be: alone (the window switches layers off) and in a room (only this
// machine's picture leaves them out).
void menus(const std::filesystem::path& data) {
    for (const std::uint8_t present : {0, 3}) {
        const std::string what = present ? "in a room" : "alone";
        std::vector<int> drawn[2];
        for (const bool by_command : {true, false}) {
            Rig rig(data, present, present);
            rig.with_crowns = !by_command;
            rig.make(0, kCrowned[0], 0);
            if (by_command) rig.command(0, 1);
            rig.steps(80);
            check(rig.crowns_drawn() == 1, what + ": the crown before the window");
            bool opened = false;
            for (int i = 0; i < 300; ++i) {
                rig.buttons = i < 3 ? dw4::pad_button::start : i >= 150 && i < 153 ? dw4::pad_button::b : 0;
                rig.step();
                opened = opened || rig.engine.get<SubWindowManager>()->window_open() || rig.engine.own_window_open(0);
                drawn[by_command].push_back(rig.crowns_drawn());
            }
            check(opened, what + ": the status window opens");
            check(rig.crowns_drawn() == 1, what + ": the crown after the window");
        }
        const auto covered = std::count(drawn[0].begin(), drawn[0].end(), 0);
        std::cout << what << ": " << covered << " fields under the status window without a crown\n";
        check(covered > 30, what + ": the status window hides the crown");
        check(drawn[0] == drawn[1], what + ": drawn in the same fields as the simulation's own icon");
    }
}

// A member who joins while the enemy stands there: its engine gets the group's
// state, its picture has the crown a second later, and both go on in step.
void joiner(const std::filesystem::path& data) {
    std::vector<std::uint8_t> snapshot, state;
    std::vector<std::array<PadSample, 4>> load_log;
    std::vector<std::uint64_t> prints; // the group's from the state on
    {
        Rig group(data, 3, 3); // (gone before the joiner's engine: one online engine at a time)
        group.make(0, kCrowned[3], 0);
        for (int i = 0; i < 400 && state.empty(); ++i) {
            group.step();
            if (i >= 100 && group.engine.state_unsafe_reason().empty()) state = group.engine.save_tick_state();
        }
        check(!state.empty() && group.crowns_drawn() == 1, "the group sees the crown");
        prints.push_back(group.engine.net_fingerprint());
        for (int i = 0; i < 120; ++i) {
            group.step();
            prints.push_back(group.engine.net_fingerprint());
        }
        check(group.crowns_drawn() == 1, "and still does");
        snapshot = group.snapshot;
        load_log = group.load_log;
    }
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_crown_icons_tests_cards");
    engine.cheats().god = true;
    engine.restore(decode_snapshot(snapshot));
    if (!engine.held()) engine.traverse_scene();
    engine.set_split_identity(1);
    engine.set_replay(true);
    for (const auto& pads : load_log) {
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    }
    engine.set_replay(false);
    engine.apply_tick_state(state);
    check(engine.net_fingerprint() == prints[0], "the joiner is at the group's step");
    CrownIcons crowns;
    std::vector<DrawItem> items;
    FrameCamera camera;
    Vec4f clear;
    int first = 0;
    for (int i = 1; i <= 120; ++i) {
        std::array<PadSample, 4> pads{};
        pads[0].connected = pads[1].connected = true;
        engine.step(pads);
        engine.render(items, camera, clear, nullptr);
        crowns.add(engine, items, camera);
        if (!first && crowns.shown() == 1) first = i;
        check(engine.net_fingerprint() == prints[std::size_t(i)], "the joiner stays in step");
    }
    check(first >= 60 && first <= 62 && crowns.shown() == 1, "the joiner sees the crown: " + std::to_string(first));
    std::cout << "a joiner sees the crown after " << first << " fields, 120 steps equal\n";
    engine.set_online({});
}

void lives(const std::filesystem::path& data) {
    Rig rig(data, 1); // (a room of one: it has a tick state to go back to)
    auto& ram = rig.make(0, kCrowned[1], 0);
    rig.steps(50);
    check(rig.crowns_drawn() == 0, "not before 60 fields");
    rig.steps(30);
    check(rig.crowns_drawn() == 1, "then the crown is there");
    // A viewer who comes later (a member who joins, a resync).
    CrownIcons late;
    const auto view = [&](CrownIcons& icons) {
        auto items = rig.items;
        std::erase_if(items, [&](const DrawItem& item) {
            const auto own = rig.icon_items();
            return std::any_of(own.begin(), own.end(), [&](const DrawItem* i) { return i->node == item.node; });
        });
        icons.add(rig.engine, items, rig.camera);
        return icons.shown();
    };
    view(late);
    for (int i = 0; i < 70; ++i) {
        rig.step();
        view(late);
    }
    check(late.shown() == 1, "a later viewer sees it too");
    // Smooth motion: between two steps the crown stands between its places.
    dw4::game::MotionInterpolator smooth;
    const auto x_of = [&] { return rig.icon_items().front()->model(3, 0); };
    smooth.capture(rig.items, rig.camera, rig.shadow);
    const float before = x_of();
    ram.node->matrix(3, 0) += 2.0f;
    rig.step();
    smooth.advance();
    smooth.capture(rig.items, rig.camera, rig.shadow);
    const float after = x_of();
    auto shadow = rig.shadow;
    auto camera = rig.camera;
    smooth.blend(rig.items, camera, shadow, 0.5f);
    check(after - before > 1.0f && std::abs(x_of() - (before + after) * 0.5f) < 0.2f, "smooth motion takes the crown along");
    // A state taken back: the crown of an enemy that fell since is back.
    std::vector<std::uint8_t> state;
    for (int i = 0; i < 300 && state.empty(); ++i) {
        rig.step();
        if (rig.engine.state_unsafe_reason().empty()) state = rig.engine.save_tick_state();
    }
    check(!state.empty(), "a state can be taken");
    rig.steps(10);
    // A fall takes the crown at once, for the rest of this life.
    ram.hp = 0;
    rig.step();
    check(rig.crowns_drawn() == 0, "no crown at 0 HP");
    ram.hp = 10;
    rig.steps(3);
    check(rig.crowns_drawn() == 0, "and none again in this life");
    rig.engine.apply_tick_state(state);
    rig.steps(2);
    check(rig.crowns_drawn() == 1, "a state from before the fall has it");
    // Erased with HP left (/spawn clear, a generator's wipe).
    ram.generated = false;
    rig.step();
    check(rig.crowns_drawn() == 0, "an erased enemy leaves no crown");
    rig.make(0, kOrdinary, 0);
    rig.steps(100);
    check(rig.crowns_drawn() == 0, "an ordinary one in its model has none");
    ram.generated = false;
    rig.make(0, kCrowned[2], 0);
    rig.steps(50);
    check(rig.crowns_drawn() == 0, "a new crowned one waits its 60 fields");
    rig.steps(30);
    check(rig.crowns_drawn() == 1, "and has its crown");
    // A script's own SETRAREICON: one crown, not two.
    Packet rare;
    rare.ints = {3};
    rig.send("MODELCTRL", kModel, 0, "SETRAREICON", std::move(rare));
    rig.steps(5);
    check(rig.crowns_drawn() == 1 && rig.crowns.shown() == 0, "never two crowns on one enemy");
    // Another stage (without a reset, which the host does at every load).
    rig.go("stag0101");
    rig.steps(120);
    check(rig.crowns_drawn() == 0 && rig.crowns.shown() == 0, "none of it in the next stage");
    rig.crowns.reset();
    rig.go("stag0102");
    rig.steps(5);
}
} // namespace

int main(int argc, char** argv) {
    std::filesystem::path data = argc > 1 ? argv[1] : "";
    if (data.empty())
        if (const char* value = std::getenv("DW4_TEST_DATA")) data = value;
    if (data.empty()) {
        std::cout << "crown_icons: no game data, skipped (argument 1 or DW4_TEST_DATA)\n";
        return 0;
    }
    try {
        simulation_untouched(data, 0, 0, "alone");
        simulation_untouched(data, 3, 0, "online, the shared camera");
        simulation_untouched(data, 3, 3, "online, a camera per member");
        as_the_original(data);
        generators(data);
        menus(data);
        joiner(data);
        lives(data);
    } catch (const std::exception& error) {
        std::cerr << "crown_icons: " << error.what() << '\n';
        return 1;
    }
    std::cout << "crown_icons: " << checks << " checks passed\n";
}
