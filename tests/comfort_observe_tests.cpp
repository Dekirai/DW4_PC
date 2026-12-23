// The comfort pictures only look (0.3.1). With the game data
// (argument 1 or DW4_TEST_DATA), headless: one play in a field and in the
// lobby, drawn as the host draws it, with the charge bar, the weapon window,
// the needs, the arrows and the port events; then the same pads from the same
// stage snapshot on a new engine without any of them. Every step's
// fingerprint and the state at the end are the same.
// On the way: what the charge bar and the weapon window say about the play
// (a real charge, accepted and refused presses, an attack, a quick panel, a
// window, another machine's player). Argument 2 names one section (field,
// refused, lobby).
#include "comfort_rig.hpp"
#include "dw4/engine/lobby_travel.hpp"
#include "hud_charge_bar.hpp"
#include "hud_insert.hpp"
#include "hud_weapon_window.hpp"
#include "hud_zones.hpp"
#include "item_needs.hpp"
#include "local_slots.hpp"
#include "overhead_labels.hpp"
#include "stat_icons.hpp"
#include "team_arrows.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using namespace comfort;
using namespace dw4::game;
using namespace dw4::engine;
using Phase = ChargeState::Phase;

namespace {

// The host's part of a pass, everything on.
struct Overlay {
    Rig& rig;
    LocalSlots slots;
    double now = 0;
    ChargeBarHud charge;
    WeaponWindowHud weapon;
    ItemNeedsHud needs;
    StatIcons icons;
    OverheadLabels labels;
    TeamArrows arrows;
    // The last picture.
    std::vector<DrawItem> items, shown;
    std::vector<HudInsert> bars, windows, lines;
    // Over the whole play.
    int pictures = 0, unplaced = 0, icon_lines = 0, need_lines = 0, marks = 0;

    explicit Overlay(Rig& r) : rig(r) {
        rig.picture = [this] { draw(); };
    }
    ~Overlay() { rig.picture = nullptr; }
    void draw() {
        auto& engine = *rig.engine;
        now += 1.0 / 60;
        for (const auto& event : rig.events) weapon.observe(event, slots, now);
        weapon.update(engine, slots, now);
        LabelView view;
        view.wide_width = 1280, view.wide_height = view.window_height = 720, view.widen = 0.75f;
        Vec4f clear;
        // (With its shadows, as the host asks: without them it is another
        // traversal than the replay's, and enemies then act differently.)
        ShadowFrame shadow;
        engine.render(items, view.camera, clear, &shadow);
        const HudContext hud{engine, items, slots, now, 0.25 / 60};
        bars.clear(), windows.clear(), lines.clear();
        charge.collect(hud, bars);
        weapon.collect(hud, windows);
        needs.collect(hud, lines);
        std::vector<HudInsert> all = bars;
        all.insert(all.end(), windows.begin(), windows.end());
        all.insert(all.end(), lines.begin(), lines.end());
        unplaced += int(all.size()) - int(insert_after_anchors(items, all, shown));
        icons.update(&engine, true);
        for (const auto& item : items)
            if (item.node && item.geometry && !icons.layout(*item.geometry).pictures.empty()) ++icon_lines;
        need_lines += !lines.empty();
        labels.capture(engine, slots.own);
        const auto tags = labels.blended(0.5f);
        TeamArrows::Input input;
        input.labels = tags;
        input.view = &view;
        input.picture = {0, 0, 1280, 720};
        input.own_slot = slots.own;
        input.picture_slot = engine.picture_slot();
        input.lobby = travel::part_of(engine.stage_name()).has_value();
        input.now = now;
        TeamArrows::Sizes sizes;
        sizes.width = [](const TeamMark&) { return 120.0f; };
        sizes.height = 40;
        sizes.arrow = {24, 24};
        if (!OverheadLabels::hidden(engine)) marks += !arrows.place(input, sizes).placed.empty();
        ++pictures;
    }
};

// The play once more without any of it, from the running stage's snapshot.
void same_without(Rig& rig, const std::filesystem::path& data, const char* cards, const std::string& what) {
    const auto snapshot = *rig.engine->stage_snapshot();
    const auto log = rig.log;
    std::vector<std::uint8_t> plain_end;
    {
        Rig plain(data, cards, rig.players);
        plain.collect_events = false;
        const int different = plain.replay_differences(snapshot, log, rig.load_drawn);
        check(different == 0, what + ": " + std::to_string(log.size()) + " steps, " + std::to_string(different) + " with another fingerprint without the pictures");
        plain_end = plain.carried();
    }
    check(!plain_end.empty() && rig.carried() == plain_end, what + ": the same story, characters and items carried into the next stage");
}

// Three weapons in hand that `slot` can use, on the start weapons' sockets.
std::string row_of(const std::array<WeaponCell, 3>& cells) {
    std::string out;
    for (const auto& cell : cells) out += cell.name + "|";
    return out;
}
std::string hand_of(const std::array<WeaponCell, 3>& cells) {
    for (const auto& cell : cells)
        if (cell.in_hand) return cell.name;
    return {};
}
std::vector<PortEvent> switches(const Rig& rig) {
    std::vector<PortEvent> out;
    for (const auto& event : rig.events)
        if (event.kind == PortEvent::Kind::weapon_switched) out.push_back(event);
    return out;
}

void field(const std::filesystem::path& data) {
    Rig rig(data, "observe_field", 2);
    rig.keep_prints = true;
    rig.engine->flags()[4] = 1;
    Overlay overlay(rig);
    if (!check(rig.enter("dng101b1"), "field: two players stand in the cave")) return;

    // Holding A: the attack, the charge rising to its end, then full.
    std::vector<ChargeState> seen;
    int bars = 0, second = 0;
    for (int i = 0; i < 180; ++i) {
        rig.step(b::a);
        seen.push_back(player_charge(*rig.engine, 0));
        bars += !overlay.bars.empty();
        second += player_charge(*rig.engine, 1).phase != Phase::none;
        check(overlay.bars.empty() == (seen.back().phase == Phase::none), "field: a bar exactly while a charge runs");
    }
    const auto first = std::find_if(seen.begin(), seen.end(), [](const ChargeState& s) { return s.phase == Phase::charging; });
    const auto full = std::find_if(seen.begin(), seen.end(), [](const ChargeState& s) { return s.phase == Phase::full; });
    if (check(first != seen.end() && full != seen.end() && first < full, "field: A held: charging, then full")) {
        check(std::all_of(seen.begin(), first, [](const ChargeState& s) { return s.phase == Phase::none; }), "field: nothing before the charge");
        check(std::is_sorted(first, full, [](const ChargeState& a, const ChargeState& c) { return a.share < c.share; }), "field: the share only rises");
        check(std::all_of(first, full, [](const ChargeState& s) { return s.phase == Phase::charging; }) && first->share < 0.1f && std::prev(full)->share > 0.9f,
              "field: from empty to the end, without a gap");
        const auto steps = full - first;
        check(steps >= 55 && steps <= 65, "field: about 60 steps of charge (" + std::to_string(steps) + ")");
        check(std::all_of(full, seen.end(), [](const ChargeState& s) { return s.phase == Phase::full; }), "field: full until A is let go");
    }
    check(bars > 60 && second == 0, "field: the bar of the one who charges alone");
    rig.idle(3);
    check(player_charge(*rig.engine, 0).phase == Phase::none && overlay.bars.empty(), "field: let go: no bar");
    // Another machine's player: simulated here, never drawn.
    check(rig.settle(), "field: standing again");
    overlay.slots = {LocalSlots::Mode::online, 1};
    int foreign = 0;
    for (int i = 0; i < 120; ++i) {
        rig.step(b::a);
        foreign += !overlay.bars.empty();
    }
    check(foreign == 0, "field: a charge on another machine: no bar here");
    rig.idle(60);
    check(rig.settle(), "field: standing again");
    rig.press(b::right, 5);
    check(!overlay.weapon.open(), "field: nor its weapon window");
    overlay.slots = {};
    rig.idle(30);

    // The weapon window: the row stands still, the hand moves on.
    const auto start = weapon_cells(*rig.engine, 0);
    std::set<std::string> hands;
    check(start[0].device >= 0 && start[1].device >= 0 && start[2].device >= 0, "field: three weapons");
    int told = 0;
    for (const auto button : {b::right, b::right, b::right, b::left, b::left, b::left}) {
        int events = 0;
        for (int i = 0; i < 3; ++i) {
            rig.step(button);
            for (const auto& event : switches(rig)) {
                ++events;
                check(event.slot == 0 && event.extra == 1 && event.value == (button == b::right ? 1 : -1), "field: a switch is told with its direction");
            }
        }
        told += events;
        check(events == 1 && overlay.weapon.open(0) && !overlay.weapon.refused(0) && !overlay.windows.empty(), "field: one press, one event, the window");
        const auto cells = weapon_cells(*rig.engine, 0);
        check(row_of(cells) == row_of(start), "field: the weapons stand still in the row");
        hands.insert(hand_of(cells));
        rig.idle(20);
    }
    check(told == 6 && hands.size() == 3 && hand_of(weapon_cells(*rig.engine, 0)) == hand_of(start), "field: three presses go round, three the other way back");
    rig.idle(int(kWeaponWindowSeconds * 60) + 5);
    check(!overlay.weapon.open() && overlay.windows.empty(), "field: gone by itself");
    check(!overlay.weapon.open(1), "field: the partner's never opened");

    // It closes with a quick panel; in one, and in an attack, a press says nothing.
    rig.press(b::right, 5);
    check(overlay.weapon.open(0), "field: open again");
    int quiet = 0;
    const auto listen = [&](std::uint32_t button, int steps) {
        for (int i = 0; i < steps; ++i) {
            rig.step(button);
            quiet += int(switches(rig).size());
        }
    };
    listen(b::l, 3);
    listen(0, 20);
    check(rig.model()->panel_open && !overlay.weapon.open(), "field: a quick panel closes it");
    listen(b::right, 3);
    listen(0, 20);
    listen(b::l, 3);
    listen(0, 40);
    check(rig.settle(), "field: the panel is closed");
    listen(b::a, 4);
    check(rig.model()->seq_name.starts_with("SQ_ATCK"), "field: an attack (" + rig.model()->seq_name + ")");
    listen(b::right, 3);
    listen(0, 3);
    check(quiet == 0 && !overlay.weapon.open(), "field: no event from a panel or an attack");
    check(rig.settle(), "field: standing again");
    rig.press(b::right, 5);
    listen(b::start, 3);
    listen(0, 60);
    check(rig.window() && !overlay.weapon.open() && overlay.windows.empty(), "field: the status window closes it too");
    check(overlay.icon_lines > 0, "field: the status window's labels get their pictures");
    rig.press(b::b, 90);
    check(rig.settle(), "field: play goes on");

    // The partner walks away for a while (the arrows' part of the play).
    for (int i = 0; i < 240; ++i) {
        auto pads = rig.pads();
        pads[1].left = {i < 120 ? 1.0f : -1.0f, 0.4f};
        rig.step(pads);
    }
    rig.idle(60);
    check(overlay.pictures > 1000 && overlay.unplaced == 0, "field: every bar and window found its panel (" + std::to_string(overlay.unplaced) + " not)");
    std::cout << "field: " << overlay.pictures << " pictures, " << overlay.icon_lines << " lines with a picture, " << overlay.need_lines << " with needs, marks in "
              << overlay.marks << '\n';
    same_without(rig, data, "observe_field_plain", "field");
}

// One weapon alone: refused.
void refused(const std::filesystem::path& data) {
    Rig rig(data, "observe_refused");
    rig.keep_prints = true;
    rig.engine->flags()[4] = 1;
    if (!check(rig.enter("stagml12"), "refused: the Central Area")) return;
    // (Changed before the next stage's snapshot, so the replay has it too.)
    auto& p = rig.player();
    check(p.devices.size() == 3, "refused: the three start weapons");
    for (std::size_t i = 1; i < p.devices.size(); ++i) p.devices[i].flag = false;
    for (std::size_t i = 1; i < p.power_socket.size(); ++i) p.power_socket[i] = -1;
    rig.sys().recalc_player(*rig.engine, 0);
    Overlay overlay(rig);
    if (!check(rig.enter("dng101b1"), "refused: the cave")) return;
    int events = 0;
    for (int i = 0; i < 3; ++i) {
        rig.step(b::left);
        for (const auto& event : switches(rig)) {
            ++events;
            check(event.value == -1 && event.extra == 0, "refused: told as refused");
        }
    }
    check(events == 1 && overlay.weapon.refused(0) && !overlay.windows.empty(), "refused: the short window");
    rig.idle(int(kWeaponRefusedSeconds * 60) + 5);
    check(!overlay.weapon.open(), "refused: gone sooner");
    same_without(rig, data, "observe_refused_plain", "refused");
}

void lobby(const std::filesystem::path& data) {
    Rig rig(data, "observe_lobby");
    rig.keep_prints = true;
    rig.engine->flags()[4] = 1;
    Overlay overlay(rig);
    if (!check(rig.enter("stagml13"), "lobby: the Shop Area")) return;
    // The status window's Weapon Slot page and the folder it opens: the stats, the weapons, the needs.
    rig.press(b::start, 120);
    check(rig.window(), "lobby: the status window");
    rig.press(b::a, 60);   // Equipment
    rig.press(b::a, 60);   // Weapon Slot
    rig.press(b::down, 40); // the second weapon
    check(overlay.need_lines > 0, "lobby: the weapon's description names what the player has");
    rig.press(b::a, 40);   // its menu
    rig.press(b::a, 60);   // Equip Weapon Unit: the Device Folder
    rig.press(b::down, 40);
    for (int i = 0; i < 10 && rig.window(); ++i) rig.press(b::b, 60);
    check(rig.settle(), "lobby: closed again");
    check(overlay.icon_lines > 0, "lobby: pictures before the labels");
    // The travel window under the same pictures.
    if (travel::offered()) {
        rig.press(b::down, 60, true);
        check(rig.window(), "lobby: the travel window");
        rig.press(b::down, 20);
        rig.press(b::right, 40);
        rig.press(b::b, 90);
        check(rig.settle(), "lobby: closed");
    }
    std::cout << "lobby: " << overlay.pictures << " pictures, " << overlay.icon_lines << " lines with a picture, " << overlay.need_lines << " with needs\n";
    check(overlay.unplaced == 0, "lobby: every inserted line found its anchor");
    same_without(rig, data, "observe_lobby_plain", "lobby");
}

} // namespace

int main(int argc, char** argv) {
    const auto data = test_data(argc, argv);
    if (data.empty()) {
        std::cout << "comfort_observe: skipped, no game data (argument 1 or DW4_TEST_DATA)\n";
        return finish("comfort_observe");
    }
    const std::string only = argc > 2 ? argv[2] : "";
    try {
        if (only.empty() || only == "field") field(data);
        if (only.empty() || only == "refused") refused(data);
        if (only.empty() || only == "lobby") lobby(data);
    } catch (const std::exception& e) {
        check(false, std::string("stopped: ") + e.what());
    }
    return finish("comfort_observe");
}
