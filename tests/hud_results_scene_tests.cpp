// The panel with the results after a boss on the real game (hud_results.hpp).
// With the game data (argument 1 or DW4_TEST_DATA), headless: what the panel
// reads of the engine in a field, in the lobby, at a load, under the START
// menu, beside the fast travel and at a final boss, also while a script hides
// the HUD; where its two items stand in the draw list; and that a play with it
// has the same fingerprints as the same pads without it.
#include "comfort_rig.hpp"
#include "hud_challenge_clock.hpp"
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

    // The nodes of the HUD's two layers (WN00: the quest clock, WN01: the
    // players' panels, the boss's bar) and of the layers behind them.
    void layers(std::set<const Node*>& hud, std::set<const Node*>& behind) const {
        bool after = false;
        for (const auto* group : rig.engine->get<LayerManager>()->groups()) {
            const auto take = [](const auto& self, const Node* node, std::set<const Node*>& into) -> void {
                if (!node || !into.insert(node).second) return;
                for (const auto* child : node->children) self(self, child, into);
            };
            if (after) take(take, group, behind);
            else if (group->name == "WN00" || group->name == "WN01") {
                take(take, group, hud);
                after = group->name == "WN01";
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
    check(quads > 240 && quads % 2 == 0, "field: the game's font has every character (" + std::to_string(quads / 2) + " of them and their shadows)");
    // In the font's picture the next character begins right behind a cell: no quad reaches its edge.
    std::set<float> edges;
    if (const auto* font = game_font(*rig.engine))
        for (const auto& [code, glyph] : font->glyphs) edges.insert(glyph.u1);
    int to_edge = 0;
    for (std::size_t q = 0; q < quads; ++q) to_edge += edges.contains(words.geometry->texcoords[q * 8 + 2]);
    check(!edges.empty() && to_edge == 0, "field: no stroke of the next character beside one (" + std::to_string(to_edge) + " cells to their edge)");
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

// MaloMyotismon's arena: the end script takes the control and closes the bar,
// the figures cheer; then the HUD goes for a while, as other bosses' scripts
// do for a message; the control comes back with it.
void final_boss(const std::filesystem::path& data) {
    Rig rig(data, "results_final");
    rig.engine->flags()[4] = 1;
    Overlay overlay(rig);
    if (!check(rig.enter("stagbs02"), "final: in the arena")) return;
    for (int i = 0; i < 1500 && !(overlay.scene.boss_bar && overlay.scene.control); ++i) rig.step();
    if (!check(overlay.scene.boss_bar && overlay.scene.control && overlay.hud_drawn(), "final: the fight, with the boss's bar")) return;
    rig.idle(30); // (the entry script shows the HUD again some steps later)
    std::string bar;
    for (const auto& ram : rig.engine->get<ModelCtrlManager>()->rams())
        if (ram->generated && ram->info_name.starts_with("i_bosshp")) bar = ram->info_name;
    send(rig, "MODELCTRL", std::nullopt, -1, "OFCTRL");
    send(rig, "MODELCTRL", bar, 0, "SQ_CLOSE");
    send(rig, "LAYERCTL", std::nullopt, -1, "SWITCH", {"WN00", "CLR"}); // (the finals hide this one)
    overlay.panel.offer(invented(RunMoment::cheer, 1), overlay.now);
    rig.idle(120);
    check(!overlay.scene.boss_bar, "final: a closed bar stands no more, though its figure stays");
    check(!overlay.scene.control && overlay.hud_drawn(), "final: no control, the players' panels stay");
    check(!overlay.panel.open() && overlay.panel.waiting(), "final: it waits for the cheer");
    send(rig, "PLAYER", std::nullopt, -1, "SQ_ENJOY");
    rig.idle(10);
    check(overlay.scene.cheer && overlay.panel.open() && overlay.inserts.size() == 2, "final: with the cheer");
    send(rig, "LAYERCTL", std::nullopt, -1, "SWITCH", {"WN01", "CLR"});
    rig.idle(60);
    check(!overlay.hud_drawn() && overlay.panel.open() && overlay.inserts.size() == 2, "final: also while the whole HUD is hidden");
    send(rig, "MODELCTRL", std::nullopt, -1, "ONCTRL");
    rig.idle(20);
    for (const char* layer : {"WN01", "WN00"}) send(rig, "LAYERCTL", std::nullopt, -1, "SWITCH", {layer, "SET"});
    rig.idle(int(kResultsSeconds * 60) - 40);
    check(overlay.panel.open() && overlay.hud_drawn(), "final: six seconds from the control on");
    rig.idle(60);
    check(!overlay.panel.open(), "final: then gone");
    check(overlay.unplaced == 0 && overlay.wrong_place == 0, "final: in its place in each of " + std::to_string(overlay.drawn) + " pictures");
}

// A talk that locks the pads, and players who are defeated: their figure is
// gone until somebody revives it.
void talks_and_defeats(const std::filesystem::path& data) {
    Rig rig(data, "results_defeat", 2);
    rig.engine->flags()[4] = 1;
    Overlay overlay(rig);
    if (!check(rig.enter("dng101b1"), "defeat: two players stand in the cave")) return;
    send(rig, "STAGECTL", std::nullopt, -1, "PADINPUT", {"DISABLE"});
    rig.idle(2);
    check(!overlay.scene.control, "talk: no control while a keeper's talk locks the pads");
    send(rig, "STAGECTL", std::nullopt, -1, "PADINPUT", {"ENABLE"});
    rig.idle(2);
    check(overlay.scene.control, "talk: it comes back after it");
    const auto defeat = [&](int slot) {
        const std::string name = rig.model(slot)->info_name;
        {
            const Messenger::PortOnly scope(rig.engine->messenger());
            Packet hp;
            hp.ints = {slot, 0, 0, 0};
            rig.engine->messenger().send(*rig.engine, "GAMERAM", std::nullopt, 0, "ADDHP", hp);
        }
        send(rig, "PLAYER", name, slot, "SQ_DEAD");
        for (int i = 0; i < 900 && rig.model(slot); ++i) rig.step();
        rig.idle(30);
        return !rig.model(slot);
    };
    if (!check(defeat(1), "defeat: player 2 is defeated")) return;
    check(overlay.scene.control, "defeat: on one screen the other one's control counts");
    overlay.slots = {LocalSlots::Mode::online, 1};
    rig.idle(2);
    check(overlay.scene.control, "defeat: online the defeated one's picture is the partner's, and so is the moment");
    overlay.panel.offer(invented(RunMoment::after_message, 2), overlay.now);
    rig.idle(90);
    check(overlay.panel.open(), "defeat: the panel comes for a defeated player too");
}

// The first side quest's stages have the original's clock. Their first scene
// and its message leave the figures' control flag alone.
void quest_clock(const std::filesystem::path& data) {
    Rig rig(data, "results_quest");
    rig.engine->flags()[4] = 1;
    Overlay overlay(rig);
    int message = 0, with_control = 0;
    const auto picture = rig.picture;
    rig.picture = [&] {
        picture();
        for (const auto& ram : rig.engine->get<ModelCtrlManager>()->rams())
            if (ram->generated && ram->info_name == "i_messwn" && ram->seq_name == "SQ_OPEN") {
                ++message;
                with_control += overlay.scene.control;
            }
    };
    if (!check(rig.enter("dngq1b1e"), "quest: Barbarian Cave")) return;
    for (int i = 0; i < 1500 && !overlay.scene.clock; ++i) rig.step(i % 40 < 3 ? b::a : 0u);
    check(message > 0 && with_control == 0, "quest: nobody has the control while its first message stands (" + std::to_string(with_control) + " of " +
                                                std::to_string(message) + " pictures)");
    for (int i = 0; i < 900 && !(overlay.scene.clock && overlay.scene.control); ++i) rig.step();
    check(overlay.scene.clock, "quest: its clock stands");
    const auto before = overlay.items.size();
    hide_quest_clock(*rig.engine, overlay.items);
    check(overlay.items.size() == before, "quest: the original clock remains outside timed challenges");
    overlay.panel.offer(invented(RunMoment::after_message, 1), overlay.now);
    rig.idle(80);
    const HudFrame frame{{0, 0, 640, 480}, {0, 0, 640, 480}};
    const auto box = overlay.panel.box(frame);
    check(box && box->left > 126 && box->left < 127 && box->right > 546, "quest: the panel stands right of it");
    check(overlay.drawn > 0 && overlay.unplaced == 0 && overlay.wrong_place == 0, "quest: over the clock's layer, under the windows");
}

// The lobby has two things of its own: the panel of the side quests that end
// there, and the fast travel. The travel's window goes first: it closes a panel
// that stands, one that waits comes after it, or where the trip leads to.
void fast_travel(const std::filesystem::path& data) {
    Rig rig(data, "results_travel");
    rig.engine->flags()[4] = rig.engine->flags()[501] = rig.engine->flags()[502] = 1;
    Overlay overlay(rig);
    if (!check(rig.enter("stagml12"), "travel: in the Central Area")) return;
    overlay.panel.offer(invented(RunMoment::lobby, 2), overlay.now);
    rig.idle(60);
    check(overlay.scene.place == Place::lobby && overlay.panel.open(), "travel: a side quest's panel stands in the lobby");
    rig.press(b::down, 30, true);
    check(rig.window() && overlay.scene.window && !overlay.panel.open() && !overlay.panel.waiting(), "travel: the fast travel's window opens and closes it for good");
    overlay.panel.offer(invented(RunMoment::lobby, 2), overlay.now);
    rig.idle(120);
    check(rig.window() && !overlay.panel.open() && overlay.panel.waiting(), "travel: one that comes meanwhile waits behind the window");
    rig.press(b::b, 20);
    check(!overlay.panel.open(), "travel: not in the picture in which it closes");
    rig.idle(60);
    check(!rig.window() && overlay.panel.open(), "travel: then it opens");
    // A trip to another part of the lobby, another stage.
    rig.press(b::down, 60, true);
    overlay.panel.offer(invented(RunMoment::lobby, 2), overlay.now);
    int over_the_trip = 0;
    const auto picture = rig.picture;
    rig.picture = [&] {
        picture();
        over_the_trip += overlay.panel.open() && (overlay.scene.place != Place::lobby || overlay.scene.window || !overlay.scene.control);
    };
    rig.press(b::right, 30);
    rig.press(b::a, 0);
    for (int i = 0; i < 1500 && !overlay.panel.open(); ++i) rig.step();
    check(lower(rig.engine->stage_name()) == "stagml13", "travel: the trip leads to the Shop Area (" + rig.engine->stage_name() + ")");
    check(overlay.panel.open() && over_the_trip == 0, "travel: there it opens, once the player stands");
    check(overlay.unplaced == 0 && overlay.wrong_place == 0, "travel: in its place in each of " + std::to_string(overlay.drawn) + " pictures");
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
        talks_and_defeats(data);
        quest_clock(data);
        fast_travel(data);
    } catch (const std::exception& e) {
        check(false, std::string("stopped: ") + e.what());
    }
    return finish("hud_results_scene");
}
