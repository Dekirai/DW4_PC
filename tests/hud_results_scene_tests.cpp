// The panel with the results after a boss on the real game (hud_results.hpp).
// With the game data (argument 1 or DW4_TEST_DATA), headless: what the panel
// reads of the engine in a field, in the lobby, at a load, under the START
// menu and at a final boss, whose end hides the HUD's layer; where its two
// items stand in the draw list; and that a play with it has the same
// fingerprints as the same pads without it.
#include "comfort_rig.hpp"
#include "hud_results.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using namespace comfort;
using namespace dw4::game;
using namespace dw4::engine;
using Place = ResultsScene::Place;

namespace {

RunResult invented(RunMoment moment, int members) {
    RunResult r;
    r.serial = 1;
    r.dungeon = "dng101";
    r.title = "Humid Cave";
    r.members = members;
    r.moment = moment;
    r.milliseconds = 292300;
    for (int i = 0; i < members; ++i)
        r.rows.push_back({std::string("Player") + char('A' + i), i, true, true, 88888888 - i, 100 + i, 204});
    return r;
}

// The host's part of a pass.
struct Overlay {
    Rig& rig;
    LocalSlots slots;
    double now = 0;
    HudResults panel;
    ResultsScene scene;
    std::vector<DrawItem> items, shown;
    std::vector<HudInsert> inserts;
    int drawn = 0, unplaced = 0, wrong_place = 0;
    std::uint64_t serial = 0;

    explicit Overlay(Rig& r) : rig(r) {
        rig.picture = [this] { draw(); };
    }
    ~Overlay() { rig.picture = nullptr; }

    // The nodes of the HUD's layer and of the layers behind it.
    void layers(std::set<const Node*>& hud, std::set<const Node*>& behind) const {
        bool after = false;
        for (const auto* group : rig.engine->get<LayerManager>()->groups()) {
            const auto take = [](const auto& self, const Node* node, std::set<const Node*>& into) -> void {
                if (!node || !into.insert(node).second) return;
                for (const auto* child : node->children) self(self, child, into);
            };
            if (after) take(take, group, behind);
            else if (group->name == "WN00") {
                take(take, group, hud);
                after = true;
            }
        }
    }
    void draw() {
        auto& engine = *rig.engine;
        now += 1.0 / 60;
        if (const auto* snapshot = engine.stage_snapshot(); snapshot && snapshot->serial != serial) {
            serial = snapshot->serial;
            panel.new_stage();
        }
        FrameCamera camera;
        Vec4f clear;
        ShadowFrame shadow;
        engine.render(items, camera, clear, &shadow);
        scene = results_scene(engine, slots);
        panel.update(engine, slots, now, false);
        inserts.clear();
        panel.collect({engine, items, slots, now, 0}, inserts);
        if (inserts.empty()) return;
        ++drawn;
        unplaced += int(inserts.size()) - int(insert_after_anchors(items, inserts, shown));
        std::set<const Node*> hud, behind;
        layers(hud, behind);
        const auto at = std::size_t(inserts.front().at);
        for (std::size_t i = 0; i < items.size(); ++i)
            if (items[i].state.blend_enabled && (i < at ? behind.contains(items[i].node) : hud.contains(items[i].node))) {
                ++wrong_place;
                break;
            }
    }
    bool hud_drawn() const { return drawn_item(items, rig.engine->get<NumberCtrlManager>()->geometry_node("hpnm", 0)) != nullptr; }
};

void send(Rig& rig, const char* category, std::optional<std::string_view> name, int index, const char* command, std::vector<std::string> strings = {}) {
    const Messenger::PortOnly scope(rig.engine->messenger());
    Packet packet;
    for (auto& text : strings) packet.strings.emplace_back(std::move(text));
    rig.engine->messenger().send(*rig.engine, category, name, index, command, packet);
}

void field(const std::filesystem::path& data) {
    Rig rig(data, "results_field", 2);
    rig.keep_prints = true;
    rig.engine->flags()[4] = 1;
    Overlay overlay(rig);
    if (!check(rig.enter("dng101b1"), "field: two players stand in the cave")) return;
    check(overlay.scene.place == Place::field && overlay.scene.control && !overlay.scene.window && !overlay.scene.cheer && !overlay.scene.boss_bar &&
              !overlay.scene.clock,
          "field: the players have the control, nothing stands in the way");
    overlay.panel.offer(invented(RunMoment::cheer, 4), overlay.now);
    rig.idle(30);
    check(!overlay.panel.open() && overlay.inserts.empty(), "field: not at once");
    rig.idle(40);
    if (!check(overlay.panel.open() && overlay.inserts.size() == 2, "field: the panel, its shapes and its words")) return;
    const auto& shapes = overlay.inserts[0].item;
    const auto& words = overlay.inserts[1].item;
    check(shapes.geometry && words.geometry && !words.geometry->indices.empty() && words.state.texture && !shapes.state.texture, "field: both have something to draw");
    const auto quads = words.geometry->positions.size() / 4;
    check(quads > 120, "field: the game's font has every character (" + std::to_string(quads) + " of them)");
    check(words.geometry->bounds_min.x >= shapes.geometry->bounds_min.x && words.geometry->bounds_max.x <= shapes.geometry->bounds_max.x &&
              words.geometry->bounds_min.y >= shapes.geometry->bounds_min.y && words.geometry->bounds_max.y <= shapes.geometry->bounds_max.y,
          "field: the words stay inside, also eight digits in every column");
    check(shapes.model(3, 0) == 0 && shapes.model(3, 1) == 0 && !shapes.state.depth_write, "field: in the 2D layers' own units");
    const auto* geometry = words.geometry;
    // An attack does not close it.
    for (int i = 0; i < 60; ++i) rig.step(i % 20 < 3 ? b::a : 0u);
    check(overlay.panel.open(), "field: an attack does not close it");
    check(!overlay.inserts.empty() && overlay.inserts[1].item.geometry == geometry, "field: its meshes are made once");
    check(rig.settle(), "field: standing again");
    rig.press(b::start, 30);
    check(overlay.scene.window && !overlay.panel.open() && overlay.inserts.empty(), "field: the START menu closes it");
    rig.press(b::b, 90);
    check(rig.settle(), "field: play goes on");
    // Six seconds.
    overlay.panel.offer(invented(RunMoment::cheer, 1), overlay.now);
    rig.idle(60 + int(kResultsSeconds * 60) - 5);
    check(overlay.panel.open(), "field: open for six seconds");
    rig.idle(40);
    check(!overlay.panel.open() && !overlay.panel.waiting(), "field: then gone");
    // A quick panel is no window.
    overlay.panel.offer(invented(RunMoment::cheer, 1), overlay.now);
    rig.idle(80);
    rig.press(b::l, 20);
    check(rig.model()->panel_open && overlay.panel.open(), "field: a quick panel does not close it");
    rig.press(b::l, 40);
    check(overlay.drawn > 200 && overlay.unplaced == 0 && overlay.wrong_place == 0,
          "field: behind the HUD and under the windows in each of " + std::to_string(overlay.drawn) + " pictures");
    // For the lobby: through the load.
    overlay.panel.offer(invented(RunMoment::lobby, 2), overlay.now);
    rig.idle(120);
    check(!overlay.panel.open() && overlay.panel.waiting(), "field: one for the lobby waits");
    {
        const auto snapshot = *rig.engine->stage_snapshot();
        const auto log = rig.log;
        Rig plain(data, "results_field_plain", rig.players);
        plain.collect_events = false;
        const int different = plain.replay_differences(snapshot, log, rig.load_drawn);
        check(different == 0, "field: " + std::to_string(log.size()) + " steps, " + std::to_string(different) + " with another fingerprint without the panel");
    }
    int while_loading = 0;
    const auto picture = rig.picture;
    rig.picture = [&] {
        picture();
        while_loading += overlay.scene.place == Place::none && overlay.panel.open();
    };
    rig.engine->flags()[501] = rig.engine->flags()[502] = 1;
    check(rig.enter("stagml12"), "lobby: the Central Area");
    rig.idle(60);
    check(overlay.scene.place == Place::lobby && overlay.panel.open() && while_loading == 0, "lobby: there it opens, not over the load");
    rig.engine->request_stage("dng101b1");
    for (int i = 0; i < 300 && !rig.engine->loading(); ++i) rig.step();
    rig.idle(2);
    check(!overlay.panel.open() && !overlay.panel.waiting(), "lobby: the next stage closes it for good");
}

// MaloMyotismon's arena: the end script takes the control, closes the bar and
// hides the HUD's layer, the figures cheer, then the control comes back and
// 20 steps later the HUD.
void final_boss(const std::filesystem::path& data) {
    Rig rig(data, "results_final");
    rig.engine->flags()[4] = 1;
    Overlay overlay(rig);
    if (!check(rig.enter("stagbs02"), "final: in the arena")) return;
    for (int i = 0; i < 1500 && !(overlay.scene.boss_bar && overlay.scene.control); ++i) rig.step();
    if (!check(overlay.scene.boss_bar && overlay.scene.control && overlay.hud_drawn(), "final: the fight, with the boss's bar")) return;
    std::string bar;
    for (const auto& ram : rig.engine->get<ModelCtrlManager>()->rams())
        if (ram->generated && ram->info_name.starts_with("i_bosshp")) bar = ram->info_name;
    send(rig, "MODELCTRL", std::nullopt, -1, "OFCTRL");
    send(rig, "MODELCTRL", bar, 0, "SQ_CLOSE");
    send(rig, "LAYERCTL", std::nullopt, -1, "SWITCH", {"WN00", "CLR"});
    overlay.panel.offer(invented(RunMoment::cheer, 1), overlay.now);
    rig.idle(120);
    check(!overlay.scene.boss_bar && !overlay.scene.control && !overlay.hud_drawn(), "final: no bar, no control, no HUD");
    check(!overlay.panel.open() && overlay.panel.waiting(), "final: it waits for the cheer");
    send(rig, "PLAYER", std::nullopt, -1, "SQ_ENJOY");
    rig.idle(10);
    check(overlay.scene.cheer && overlay.panel.open() && overlay.inserts.size() == 2, "final: with the cheer, though the HUD is hidden");
    rig.idle(60);
    send(rig, "MODELCTRL", std::nullopt, -1, "ONCTRL");
    rig.idle(20);
    send(rig, "LAYERCTL", std::nullopt, -1, "SWITCH", {"WN00", "SET"});
    rig.idle(int(kResultsSeconds * 60) - 40);
    check(overlay.panel.open() && overlay.hud_drawn(), "final: six seconds from the control on");
    rig.idle(60);
    check(!overlay.panel.open(), "final: then gone");
    check(overlay.unplaced == 0 && overlay.wrong_place == 0, "final: in its place in each of " + std::to_string(overlay.drawn) + " pictures");
}

// The first side quest's stages have the original's clock.
void quest_clock(const std::filesystem::path& data) {
    Rig rig(data, "results_quest");
    rig.engine->flags()[4] = 1;
    Overlay overlay(rig);
    if (!check(rig.enter("dngq1b1e"), "quest: Barbarian Cave")) return;
    for (int i = 0; i < 900 && !(overlay.scene.clock && overlay.scene.control); ++i) rig.step();
    check(overlay.scene.clock, "quest: its clock stands");
    overlay.panel.offer(invented(RunMoment::after_message, 1), overlay.now);
    rig.idle(80);
    const HudFrame frame{{0, 0, 640, 480}, {0, 0, 640, 480}};
    const auto box = overlay.panel.box(frame);
    check(box && box->left > 126 && box->left < 127 && box->right > 546, "quest: the panel stands right of it");
}

} // namespace

int main(int argc, char** argv) {
    const auto data = test_data(argc, argv);
    if (data.empty()) {
        std::cout << "hud_results_scene: no game data, skipped (argument 1 or DW4_TEST_DATA)\n";
        return finish("hud_results_scene");
    }
    try {
        field(data);
        final_boss(data);
        quest_clock(data);
    } catch (const std::exception& e) {
        check(false, std::string("stopped: ") + e.what());
    }
    return finish("hud_results_scene");
}
