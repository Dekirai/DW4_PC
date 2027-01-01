// The comfort pictures only look (0.3.2). With the game data
// (argument 1 or DW4_TEST_DATA), headless: one play in a field and in the
// lobby, drawn as the host draws it, with the charge bar, the weapon window,
// the needs, the arrows and the port events; then the same pads from the same
// stage snapshot on a new engine without any of them. Every step's
// fingerprint and the state at the end are the same.
// On the way: what the charge bar and the weapon window say about the play
// (a real charge, accepted and refused presses, an attack, a quick panel, a
// window, a keeper's sign, another machine's player). Argument 2 names one
// section (field, refused, lobby, sign).
#include "comfort_rig.hpp"
#include "dw4/engine/lobby_travel.hpp"
#include "dw4/engine/text_fixes.hpp"
#include "hud_charge_bar.hpp"
#include "hud_display.hpp"
#include "hud_insert.hpp"
#include "hud_weapon_window.hpp"
#include "hud_zones.hpp"
#include "item_needs.hpp"
#include "local_slots.hpp"
#include "overhead_labels.hpp"
#include "stat_icons.hpp"
#include "team_arrows.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <tuple>
#include <utility>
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

void display_controls(const std::filesystem::path& data) {
    Rig rig(data, "observe_layout", 2);
    rig.engine->flags()[4] = 1;
    if (!check(rig.enter("dng101b1"), "layout: enter with two players")) return;
    auto* models = rig.engine->get<ModelCtrlManager>();
    auto& rams = models->rams();
    const auto effect = std::find_if(rams.begin(), rams.end(), [](const auto& ram) { return ram->category == "EFFECT" && ram->node; });
    if (!check(effect != rams.end(), "layout: the field has effect models")) return;
    auto& ram = **effect;
    ram.generated = true;
    ram.owner_index = 1;
    ram.owner_name = rig.model(1)->info_name;
    // A real owner in the model pool and synthetic draw items. Only the
    // player's effect fades, the player remains fully visible.
    auto picture = [&](LocalSlots slots) {
        std::vector<DrawItem> draws(3);
        draws[0].owner = ram.node;
        draws[1].owner = rig.model(1)->node;
        draws[2].state.lighting = false;
        draws[2].state.texture_forced = draws[2].state.lighting_forced = true;
        adjust_picture(*rig.engine, slots, {}, {25, 50, true, true}, draws);
        check(!draws[1].state.modulate, "layout: player model unaffected by effect strength");
        check(draws[2].state.modulate && draws[2].state.modulate->x < 0.5f, "layout: a bright hit flash dims");
        return draws[0].state.modulate.value_or(Vec4f{1, 1, 1, 1}).w;
    };
    const LocalSlots remote{LocalSlots::Mode::online, 0};
    check(picture(remote) == 0.50f && picture({}) == 0.25f, "layout: a teammate online is a local player on the same couch");
    ram.owner_name = "enemy";
    check(picture(remote) == 1, "layout: enemy effects always stay legible");
    ram.node->matrix = rig.model()->node->matrix;
    ram.hitboxes = {{70000, 28, 38, 4, {}, {8, 8, 8}}};
    const auto hint = attack_hints(*rig.engine, remote);
    check(hint[0].ticks == 24 && !hint[1].ticks, "layout: a queued hit warns only the threatened local slot");
    ram.hitboxes[0].elapsed = 30;
    check(!attack_hints(*rig.engine, remote)[0].ticks, "layout: no advance warning once the hit is active");
    ram.hitboxes.clear();
    ram.battle.flags = battle::boss;
    ram.battle.clock = 45;
    const auto blast = attack_hints(*rig.engine, remote);
    check(blast[0].ticks == 45 && blast[0].kind == Danger::area, "layout: boss area uses the combat clock and footprint");
    ram.battle.pattern = 1;
    check(!attack_hints(*rig.engine, remote)[0].ticks, "layout: the centre of a ring is safe");
}

void field(const std::filesystem::path& data) {
    Rig rig(data, "observe_field", 2);
    rig.keep_prints = true;
    rig.engine->flags()[4] = 1;
    Overlay overlay(rig);
    if (!check(rig.enter("dng101b1"), "field: two players stand in the cave")) return;
    {
        auto copy = overlay.items;
        const auto before = rig.engine->net_fingerprint();
        const auto panels = std::count_if(copy.begin(), copy.end(), status_backdrop);
        adjust_picture(*rig.engine, {}, {}, {}, copy);
        check(panels > 0 && copy.size() + std::size_t(panels) == overlay.items.size() &&
                  std::none_of(copy.begin(), copy.end(), status_backdrop), "field: only the shared strip is removed at default settings");
        const auto layout = adjust_picture(*rig.engine, {}, {100, 0, 80, 50}, {25, 50, true, true}, copy);
        check(layout && layout->top == 12 && std::abs(layout->left + layout->width - 628) < 1, "field: HP panels can be moved to the upper right");
        for (const char* meter : {"hpnm", "mpnm", "lvnm"}) {
            const auto* node = rig.engine->get<NumberCtrlManager>()->geometry_node(meter, 0);
            const auto* original = drawn_item(overlay.items, node);
            const auto* moved = drawn_item(copy, node);
            check(original && moved && moved->model(3, 1) > original->model(3, 1) + 100 &&
                      moved->state.modulate && moved->state.modulate->w <= 0.5f, std::string("field: digit placement and alpha of ") + meter);
        }
        for (const int horizontal : {0, 100}) {
            auto wide = overlay.items;
            const auto placed = adjust_picture(*rig.engine, {}, {horizontal, 100, 117, 100}, {}, wide, 107);
            const auto* node = rig.engine->get<NumberCtrlManager>()->geometry_node("lvnm", 0);
            const auto* moved = drawn_item(wide, node);
            check(placed && (horizontal == 0 ? placed->left < -94 : placed->left + placed->width > 734) &&
                      moved && moved->state.viewport && (*moved->state.viewport)[0] == -107 && (*moved->state.viewport)[2] == 854,
                  "field: a 117% panel can use either 16:9 edge without 4:3 clipping");
            const auto* original = drawn_item(overlay.items, node);
            check(original && moved && moved->state.projection && original->state.projection &&
                      std::abs((*moved->state.projection)(0, 0) * 854 - (*original->state.projection)(0, 0) * 640) < 0.001f,
                  "field: a wider viewport does not stretch the digits");
        }
        const auto left = place_split_status({}, 0, false, 107);
        const auto right = place_split_status({}, 2, true, 107);
        check(left.left == -95 && right.left + right.width == 735 &&
                  right.dx + 320 == right.left, "field: split status panels use opposite edges even with a vacant slot");
        const auto middle = place_split_status({50, 50, 125, 100}, 2, true, 107);
        check(std::abs(middle.left + middle.width * .5f - 533.5f) <= .5f, "field: manual split HUD placement is relative to each half");
        (void)attack_hints(*rig.engine, {LocalSlots::Mode::online, 1});
        check(before == rig.engine->net_fingerprint(), "field: HUD layout and warnings are purely local");
    }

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

// A maul: the disc's description says Bash, the maul is Blunt. The line names
// Blunt then (text_fixes.hpp), and the needs line behind it the number alone.
void maul(const std::filesystem::path& data) {
    Rig rig(data, "observe_maul");
    rig.engine->flags()[4] = 1;
    Overlay overlay(rig);
    if (!check(rig.enter("stagml13"), "maul: the Shop Area")) return;
    auto& p = rig.player();
    if (!check(p.devices.size() > 1 && p.devices[1].type == 0, "maul: a second weapon")) return;
    p.devices[1].record = 100;
    rig.press(b::start, 120);
    rig.press(b::a, 60);    // Equipment
    rig.press(b::a, 60);    // Weapon Slot
    rig.press(b::down, 40); // the second weapon
    std::string shown;
    for (const auto& insert : overlay.lines) {
        const auto anchor = std::find_if(overlay.items.begin(), overlay.items.end(), [&](const DrawItem& item) { return item.node == insert.anchor; });
        const auto view = anchor == overlay.items.end() ? std::nullopt : rig.engine->get<TextCtlManager>()->line_of(&*anchor->geometry);
        check(view && view->text && described_skill(*view->text) == 3 && view->fixed_skill == 0, "maul: its line says Blunt in Bash's place");
        shown += std::to_string(insert.item.geometry ? insert.item.geometry->positions.size() / 4 : 0) + " ";
    }
    const auto digits = std::to_string(p.stats.skill[0]).size();
    check(shown == "1 " + std::to_string(digits) + " ", "maul: behind it the person and the own value, no second name (" + shown + ")");
}

// With two players each has his keeper's sign over the panel, in the weapon
// window's place: the window stays away while it stands and comes again after it.
void sign(const std::filesystem::path& data) {
    if (!travel::offered()) return;
    const auto point = [](travel::Part part, std::string_view name) {
        for (const auto& place : travel::places())
            if (place.part == part && std::string_view(place.name).starts_with(name)) return travel::kFirstPoint + place.id;
        return -1;
    };
    const HudFrame frame{{0, 0, 1280, 720}, {160, 0, 1120, 720}};
    const auto panels = [&](Rig& rig) {
        HudZones zones;
        zones.begin();
        report_game_zones(zones, *rig.engine, frame, false);
        const auto box = zones.box(HudZone::status);
        return box ? box->height() / frame.wide.height() : 0.0f;
    };
    const auto is = [](float a, float c) { return std::fabs(a - c) < 1e-4f; };
    {
        Rig rig(data, "observe_sign", 2);
        rig.keep_prints = true;
        rig.engine->flags()[4] = rig.engine->flags()[501] = rig.engine->flags()[502] = 1;
        Overlay overlay(rig);
        const auto stands = [&](int slot) { return sign_box_stands(*rig.engine, slot); };
        const auto walk = [&](float y) {
            auto pads = rig.pads();
            pads[0].left = pads[1].left = {0, y};
            rig.step(pads);
        };
        // Presses once; how many switches the game told, and in how many pictures a window stood.
        const auto press = [&](int slot, std::uint32_t button, int steps) {
            std::pair<int, int> out;
            for (int i = 0; i < steps; ++i) {
                rig.step(i < 3 ? button : 0u, false, slot);
                out.first += int(switches(rig).size());
                out.second += overlay.weapon.open() || !overlay.windows.empty();
            }
            return out;
        };
        if (!check(rig.enter("stagml13", 0), "sign: the Shop Area")) return;
        check(!stands(0) && !stands(1) && is(panels(rig), kPanelZone), "sign: none at the entrance");
        check(press(0, b::right, 5).first == 1 && overlay.weapon.open(0), "sign: before the first one the window opens");
        const int shop = point(travel::Part::shops, "Weapon Shop");
        if (!check(shop > 0 && rig.enter("stagml13", shop), "sign: the Weapon Shop")) return;
        rig.idle(90);
        if (!check(stands(0) && stands(1) && !stands(2) && !stands(3) && !stands(4), "sign: both players have one")) return;
        check(is(panels(rig), kOpenPanelZone), "sign: the panels reach as high as with an open window");
        for (int slot = 0; slot < 2; ++slot) {
            const std::string who = "sign: player " + std::to_string(slot + 1);
            const auto before = hand_of(weapon_cells(*rig.engine, slot));
            const auto [told, shown] = press(slot, slot ? b::left : b::right, 40);
            check(told == 1 && hand_of(weapon_cells(*rig.engine, slot)) != before, who + " switches as always");
            check(shown == 0 && stands(slot), who + ": no window over it (" + std::to_string(shown) + " pictures)");
        }
        // Off the sign: the window opens, and on the way back it goes with the sign's first picture.
        for (int i = 0; i < 180 && (stands(0) || stands(1)); ++i) walk(-1);
        if (!check(!stands(0) && !stands(1) && is(panels(rig), kPanelZone), "sign: both walked off")) return;
        press(0, b::right, 5);
        check(overlay.weapon.open(0) && !overlay.windows.empty(), "sign: after it the window opens again");
        int with = 0;
        for (int i = 0; i < 80 && !stands(0); ++i) {
            walk(1);
            with += overlay.weapon.open(0);
        }
        check(with > 0 && stands(0) && !overlay.weapon.open(0) && overlay.windows.empty(), "sign: back on it, the open window goes (" + std::to_string(with) + " pictures before)");
        rig.idle(60);
        check(overlay.unplaced == 0, "sign: every window found its panel");
        same_without(rig, data, "observe_sign_plain", "sign");
    }
    // The two other parts have the same boxes.
    for (const auto& [part, stage, name] : {std::tuple(travel::Part::terminal, "stagml11", "Call Keeper"), std::tuple(travel::Part::central, "stagml12", "Bank Keeper")}) {
        Rig rig(data, "observe_sign", 2);
        rig.engine->flags()[4] = rig.engine->flags()[501] = rig.engine->flags()[502] = 1;
        const int at = point(part, name);
        if (!check(at > 0 && rig.enter(stage, at), std::string("sign: the ") + name)) continue;
        rig.idle(90);
        check(sign_box_stands(*rig.engine, 0) && sign_box_stands(*rig.engine, 1), std::string("sign: the ") + name + " has one for both");
    }
    // A lone player's sign is the strip beside the panel: the window stays.
    Rig rig(data, "observe_sign");
    rig.engine->flags()[4] = rig.engine->flags()[501] = rig.engine->flags()[502] = 1;
    Overlay overlay(rig);
    if (!check(rig.enter("stagml13", point(travel::Part::shops, "Weapon Shop")), "sign: the Weapon Shop alone")) return;
    rig.idle(90);
    rig.press(b::right, 5);
    check(!sign_box_stands(*rig.engine, 0) && is(panels(rig), kPanelZone) && overlay.weapon.open(0) && !overlay.windows.empty(), "sign: a lone player has his window there");
}

} // namespace

int main(int argc, char** argv) {
    const auto data = test_data(argc, argv);
    if (data.empty()) {
        std::cout << "comfort_observe: no game data, skipped (argument 1 or DW4_TEST_DATA)\n";
        return finish("comfort_observe");
    }
    const std::string only = argc > 2 ? argv[2] : "";
    try {
        if (only.empty() || only == "field") field(data);
        if (only.empty() || only == "layout") display_controls(data);
        if (only.empty() || only == "refused") refused(data);
        if (only.empty() || only == "lobby") lobby(data);
        if (only.empty() || only == "maul") maul(data);
        if (only.empty() || only == "sign") sign(data);
    } catch (const std::exception& e) {
        check(false, std::string("stopped: ") + e.what());
    }
    return finish("comfort_observe");
}
