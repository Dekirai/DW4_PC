// The pause menu's loadout (docs/ROUND_PAUSE_LOADOUT_NOTES.md): with the
// game data (argument 1 or DW4_TEST_DATA), offline, scripted pads through the
// START menu's Equipment > Weapon Slot page:
//  - walk: dng101b1, a Device Folder weapon into socket 3 (its package loads
//    at once, nothing is hung on the model), a swap of sockets 1 and 3 (the
//    new weapon in hand: chips off, the "arms" line), Remove of socket 3,
//    socket 1's Remove refused, the socket-1 weapon greyed while the edited
//    socket is empty, an unusable weapon refused with call 130; the same pads
//    twice give the same net fingerprints;
//  - lab: stagml12, the Digi-Lab's equipment page (CtrlEquip mode 1) as
//    before: no swaps, no package load, no "arms" line;
//  - critique: stagml12, a pause equip into socket 3, then the lab's
//    re-equip permutation and its leave without a change: the leave's
//    PLAYERARMS finds the weapon's package (the "arms" line);
//  - disks: dng101b1, Folder > Disk Folder's "Break / Sort / Give": 3 of 7
//    broken with the count picker (call 74's "Give to? " line and the
//    partner row hidden), cancelled at the count and at the question (No and
//    B), a single disk without the picker, "No disk " for none, the B. Pack
//    protected, Sort and Give one line down; the records stay a permutation
//    with counts 0-9 and survive a save record's round trip; the same pads
//    twice give the same net fingerprints;
//  - full: dng101b1, a disk drop with 9 held and a weapon drop with 36
//    devices: the A press leaves them lying and reports pickup_refused (the
//    host's full-folder notice, port_events.hpp); with room it picks them up.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/scene_graph.hpp"
#include "dw4/save_data.hpp"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

std::filesystem::path card_dir() {
    auto dir = std::filesystem::temp_directory_path() / "dw4_pause_loadout_tests_cards";
    std::filesystem::create_directories(dir / "Card A");
    std::filesystem::create_directories(dir / "Card B");
    return dir;
}

// Every engine log line since the last take (the engine keeps the last 400;
// deque references stay valid across push_back / pop_front).
struct LogTap {
    const std::string* seen{};
    std::vector<std::string> lines;
    void take(const Engine& engine) {
        const auto& log = engine.log_lines();
        auto it = log.begin();
        if (seen)
            for (auto at = log.begin(); at != log.end(); ++at)
                if (&*at == seen) {
                    it = std::next(at);
                    break;
                }
        for (; it != log.end(); ++it) lines.push_back(*it);
        if (!log.empty()) seen = &log.back();
    }
    bool has(const std::string& part) const {
        for (const auto& line : lines)
            if (line.find(part) != std::string::npos) return true;
        return false;
    }
};

struct Rig {
    std::unique_ptr<Engine> engine;
    LogTap tap;
    std::vector<std::uint64_t> prints; // the net fingerprint after every press
    GameSystem::PlayerSlot& p() { return engine->get<GameSystem>()->players[0]; }
    void step(std::uint32_t buttons = 0) {
        std::array<PadSample, 4> pads{};
        pads[0].connected = true;
        pads[0].buttons = buttons;
        engine->step(pads);
        if (!engine->held()) engine->traverse_scene();
        tap.take(*engine);
    }
    // A press of 3 frames, then `wait` idle frames.
    void press(std::uint32_t button, int wait = 40) {
        for (int i = 0; i < 3; ++i) step(button);
        for (int i = 0; i < wait; ++i) step();
        prints.push_back(engine->net_fingerprint());
    }
    void presses(std::uint32_t button, int n, int wait = 20) {
        for (int i = 0; i < n; ++i) press(button, wait);
    }
    bool window() { return engine->get<SubWindowManager>()->window_open(); }
};

void start(Rig& rig, const std::filesystem::path& data, const std::string& stage) {
    rig.engine = std::make_unique<Engine>(data);
    auto& engine = *rig.engine;
    engine.set_card_root(card_dir());
    CardSetting none;
    none.mode = CardSetting::Mode::none;
    engine.set_card_setting(0, none);
    engine.set_card_setting(1, none);
    engine.cheats() = Cheats{};
    engine.cheats().fast_loading = true;
    engine.cheats().god = true;
    engine.set_port_events(false);
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    sys->players[0].digimon = "p_agumon";
    sys->players[0].joined = true;
    for (std::size_t slot = 1; slot < sys->players.size(); ++slot) sys->players[slot].joined = false;
    sys->ninzu = 1;
    engine.request_stage(stage);
    auto* models = engine.get<ModelCtrlManager>();
    int frames = 0;
    for (; frames < 6000; ++frames) {
        rig.step();
        const auto* self = models->player(0);
        if (!engine.loading() && engine.stage_active() && self && self->generated) break;
    }
    check(frames < 6000, stage + ": the player is up");
    for (int i = 0; i < 240; ++i) rig.step(); // (the stage's start demo)
}

std::string model_of(Engine& engine, const ItemDevice& d) {
    return engine.get<DatabaseManager>()->text("weapon", d.record, "MODEL");
}
bool loaded(Engine& engine, const std::string& model) { return engine.get<WeaponManager>()->labels(model) != nullptr; }

struct Picks {
    int usable = -1, unusable = -1, chip = -1;
};
// A weapon Agumon (level 1, skill 1) can use whose model differs from the
// three it starts with, one it cannot use, and a red (WU) chip.
Picks pick(Rig& rig) {
    auto& engine = *rig.engine;
    auto* db = engine.get<DatabaseManager>();
    auto& p = rig.p();
    std::vector<std::string> models;
    for (const auto& d : p.devices) models.push_back(model_of(engine, d));
    Picks out;
    const int species = p.stats.species;
    for (int r = 1; r < db->rows("weapon") && (out.usable < 0 || out.unusable < 0); ++r) {
        const auto soubi = std::uint32_t(db->number("weapon", r, "SOUBI").value_or(0));
        const int skill = db->number("weapon", r, "SKILL").value_or(0);
        const int need = db->number("weapon", r, "SKILLPOINT").value_or(0);
        const std::string model = db->text("weapon", r, "MODEL");
        if (model.empty() || r == 276) continue;
        const bool fits = (soubi & (1u << species)) != 0;
        const int level = skill >= 0 && skill < int(p.stats.skill.size()) ? p.stats.skill[std::size_t(skill)] : 0;
        if (out.usable < 0 && fits && level >= need && std::find(models.begin(), models.end(), model) == models.end() &&
            !loaded(engine, model))
            out.usable = r;
        if (out.unusable < 0 && !fits) out.unusable = r;
    }
    for (int r = 0; r < db->rows("abChip") && out.chip < 0; ++r)
        if (db->number("abChip", r, "WU").value_or(0) != 0 && db->number("abChip", r, "TSUYOSA").value_or(0) > 0) out.chip = r;
    check(out.usable > 0 && out.unusable > 0 && out.chip >= 0, "weapon and chip records to test with");
    return out;
}

// The folder of the walk: 0-2 the start weapons (socketed), 3 the usable
// weapon X, 4 the unusable U, 5 a red chip in socket 1's first pocket.
Picks set_up(Rig& rig) {
    const auto picks = pick(rig);
    auto& p = rig.p();
    check(p.devices.size() == 3 && p.power_socket == std::vector<int>({0, 1, 2}), "the start weapons in sockets 1-3");
    p.devices.push_back({0, picks.usable, false, 0, 0});
    p.devices.push_back({0, picks.unusable, false, 0, 0});
    p.devices[0].rank = 2;
    p.devices.push_back({3, picks.chip, true, 0, 0});
    p.power_pocket[0] = 5;
    rig.engine->get<GameSystem>()->recalc_player(*rig.engine, 0);
    return picks;
}

namespace b = dw4::pad_button;

// START > Equipment > Weapon Slot: the socket cursor on socket 1.
void open_weapon_slot(Rig& rig) {
    rig.press(b::start, 120);
    check(rig.window(), "START opens the status window");
    rig.press(b::a, 60); // Equipment
    rig.press(b::a, 60); // Weapon Slot
}

// The walk of the pause menu; returns the final net fingerprints.
std::vector<std::uint64_t> walk(const std::filesystem::path& data, bool report) {
    Rig rig;
    start(rig, data, "dng101b1");
    auto& engine = *rig.engine;
    const auto picks = set_up(rig);
    auto& p = rig.p();
    const std::string x = model_of(engine, p.devices[3]);
    const std::string w1 = model_of(engine, p.devices[0]);
    if (report) std::cout << "  walk: X record " << picks.usable << " (" << x << "), U record " << picks.unusable << ", chip " << picks.chip << '\n';
    check(!loaded(engine, x), "X's package is not loaded before");

    // 1. Socket 3 > Equip Weapon Unit. > X (line 3).
    open_weapon_slot(rig);
    rig.presses(b::down, 2);
    rig.press(b::a, 40);  // socket 3 > the action menu
    check(rig.tap.has("Equip Weapon Unit") && rig.tap.has("Remove Equipment"), "the action menu is the lab's call 46");
    rig.press(b::a, 60);  // Equip Weapon Unit. > the Device Folder
    rig.presses(b::down, 3);
    rig.tap.lines.clear();
    rig.press(b::a, 90);  // X
    check(p.power_socket == std::vector<int>({0, 1, 3}), "X in socket 3");
    check(!p.devices[2].flag && p.devices[3].flag, "W3 back in the folder, X equipped");
    check(loaded(engine, x), "X's package loads at once (socket 3)");
    check(!rig.tap.has(" arms "), "no PLAYERARMS for socket 3");
    check(p.stats.weapon_model == w1 && p.power_pocket[0] == 5, "the weapon in hand and its chip unchanged");

    // 2. Socket 1 > Equip > X (socket 3's): the swap.
    rig.presses(b::up, 2);
    rig.press(b::a, 40);
    rig.press(b::a, 60);
    rig.presses(b::down, 3);
    rig.tap.lines.clear();
    rig.press(b::a, 90);
    check(p.power_socket == std::vector<int>({3, 1, 0}), "sockets 1 and 3 swapped");
    check(p.devices[0].flag && p.devices[3].flag, "both stay equipped");
    check(p.power_pocket[0] == -1 && !p.devices[5].flag, "socket 1 changed: its chip is off");
    check(p.stats.weapon_model == x && p.weapons[0] == x, "X in hand");
    check(rig.tap.has("player 0 arms " + x + ":"), "X hung on the model (the arms line)");

    // 3. Socket 1 > Remove Equipment is refused; socket 3 > Remove.
    rig.press(b::a, 40);
    rig.presses(b::down, 2);
    rig.press(b::a, 40);
    check(p.power_socket[0] == 3, "socket 1 is never removed");
    rig.press(b::b, 40);  // back to the socket cursor
    rig.presses(b::down, 2);
    rig.press(b::a, 40);
    rig.presses(b::down, 2);
    rig.press(b::a, 60);
    check(p.power_socket == std::vector<int>({3, 1, -1}) && !p.devices[0].flag, "W1 removed from socket 3");

    // 4. Socket 3 (empty) > Equip: X (socket 1's) is greyed, U is refused.
    rig.press(b::a, 40);
    rig.press(b::a, 60);
    rig.presses(b::down, 3);
    rig.press(b::a, 40);
    check(p.power_socket == std::vector<int>({3, 1, -1}), "socket 1's weapon does not leave socket 1 empty");
    rig.press(b::down, 20);
    rig.tap.lines.clear();
    rig.press(b::a, 60);
    check(rig.tap.has("cannot be equipped"), "U: \"This Item cannot be equipped.\" (call 130)");
    check(p.power_socket == std::vector<int>({3, 1, -1}) && !p.devices[4].flag, "U changes nothing");
    rig.press(b::a, 40);  // the message ends, the list again
    rig.press(b::b, 60);  // the list closes
    check(p.power_socket == std::vector<int>({3, 1, -1}), "B in the list changes nothing");
    for (int i = 0; i < 6 && rig.window(); ++i) rig.press(b::b, 60);
    check(!rig.window(), "the status window closes");
    check(p.stats.weapon_model == x, "X still in hand");
    return rig.prints;
}

// The Digi-Lab's equipment page: LABO in stagml12, Equipment > Weapon Slot.
void open_lab_weapon_slot(Rig& rig) {
    Packet labo;
    labo.strings = {"LABO"};
    labo.ints = {0};
    rig.engine->messenger().send(*rig.engine, "SUBWND", std::nullopt, -1, "GENERATE", labo);
    for (int i = 0; i < 150; ++i) rig.step();
    check(rig.window(), "LABO opens the Digi-Lab");
    rig.press(b::down, 30);
    rig.press(b::a, 90); // Equipment
    rig.press(b::a, 60); // Weapon Slot
}

void lab(const std::filesystem::path& data) {
    Rig rig;
    start(rig, data, "stagml12");
    auto& engine = *rig.engine;
    set_up(rig);
    auto& p = rig.p();
    const std::string x = model_of(engine, p.devices[3]);
    open_lab_weapon_slot(rig);
    rig.presses(b::down, 2);
    rig.press(b::a, 40);
    rig.press(b::a, 60);  // Equip Weapon Unit.
    rig.tap.lines.clear();
    rig.press(b::a, 40);  // line 0: W1 (socket 1) is not selectable in the lab
    check(p.power_socket == std::vector<int>({0, 1, 2}), "the lab offers no swaps");
    rig.presses(b::down, 3);
    rig.press(b::a, 90);  // X
    check(p.power_socket == std::vector<int>({0, 1, 3}) && !p.devices[2].flag && p.devices[3].flag, "the lab equips X into socket 3");
    check(!loaded(engine, x), "the lab loads no package (the stage reload does)");
    check(!rig.tap.has(" arms "), "the lab sends no PLAYERARMS before its leave");
}

// The critique's case: the pause equip into socket 3 keeps the stage-load
// invariant the lab's leave without a change relies on.
void critique(const std::filesystem::path& data) {
    Rig rig;
    start(rig, data, "stagml12");
    auto& engine = *rig.engine;
    set_up(rig);
    auto& p = rig.p();
    const std::string x = model_of(engine, p.devices[3]);
    open_weapon_slot(rig);
    rig.presses(b::down, 2);
    rig.press(b::a, 40);
    rig.press(b::a, 60);
    rig.presses(b::down, 3);
    rig.press(b::a, 90);
    check(p.power_socket == std::vector<int>({0, 1, 3}) && loaded(engine, x), "stagml12: X into socket 3 from the pause menu, loaded");
    for (int i = 0; i < 6 && rig.window(); ++i) rig.press(b::b, 60);
    check(!rig.window(), "the status window closes");
    // The lab (no swaps): Remove X from socket 3, X into socket 1, W1 into
    // socket 3.
    open_lab_weapon_slot(rig);
    rig.presses(b::down, 2);
    rig.press(b::a, 40);  // socket 3
    rig.presses(b::down, 2);
    rig.press(b::a, 60);  // Remove Equipment
    check(p.power_socket == std::vector<int>({0, 1, -1}), "the lab removes X from socket 3");
    rig.presses(b::up, 2);
    rig.press(b::a, 40);  // socket 1
    rig.press(b::a, 60);  // Equip Weapon Unit.
    rig.presses(b::down, 3);
    rig.press(b::a, 90);  // X
    check(p.power_socket == std::vector<int>({3, 1, -1}), "the lab equips X into socket 1");
    rig.presses(b::down, 2);
    rig.press(b::a, 40);  // socket 3
    rig.press(b::a, 60);
    rig.press(b::a, 90);  // W1 (line 0)
    check(p.power_socket == std::vector<int>({3, 1, 0}), "the lab's permutation: X, W2, W1");
    rig.press(b::b, 60);  // the socket cursor ends
    rig.press(b::b, 90);  // the equipment page ends
    rig.presses(b::down, 2, 30);
    rig.tap.lines.clear();
    rig.press(b::a, 90);  // Exit: no change by the lab's count, the message
    for (int i = 0; i < 4 && rig.window(); ++i) rig.press(b::a, 90);
    check(!rig.window(), "the lab closes without a stage change");
    check(rig.tap.has("player 0 arms " + x + ":"), "the lab's leave hangs X on the model (its package is there)");
}

// Whether a text line shows: every switch on the way from the global root to
// its node has the bit of that branch on (nullopt: the node is not there).
std::optional<bool> shown_below(const Node* at, const Node* target, int depth) {
    if (!at || depth > 64) return std::nullopt;
    if (at == target) return true;
    for (std::size_t i = 0; i < at->children.size(); ++i)
        if (auto found = shown_below(at->children[i], target, depth + 1)) return *found && at->child_enabled(i);
    return std::nullopt;
}
bool shown(Rig& rig, const char* layer, const char* line) {
    auto& engine = *rig.engine;
    const Node* node = engine.get<TextCtlManager>()->line_node(layer, line);
    check(node != nullptr, std::string("the text line ") + layer + "/" + line);
    return shown_below(engine.global_root(), node, 0).value_or(false);
}

// The disk folder's Break (stage 3); returns the net fingerprints.
std::vector<std::uint64_t> disks(const std::filesystem::path& data, bool report) {
    Rig rig;
    start(rig, data, "dng101b1");
    auto& engine = *rig.engine;
    auto& p = rig.p();
    // Slots: 0 HP Disk alpha x7, 1 HP Disk beta x1, 2 the B. Pack x3 (an odd
    // imported order: record 10 among the ten shown slots), 3 MP Disk alpha
    // x0, 4 MP Disk beta x5; slot 10 holds record 2.
    for (auto& disk : p.disks) disk.count = 0;
    std::swap(p.disks[2], p.disks[10]);
    p.disks[0].count = 7;
    p.disks[1].count = 1;
    p.disks[2].count = 3;
    p.disks[4].count = 5;
    check(p.disks[2].record == 10 && p.disks[10].record == 2, "the B. Pack in slot 3");

    rig.press(b::start, 120);
    check(rig.window(), "START opens the status window");
    rig.press(b::down, 20);
    rig.press(b::a, 60);  // Folder
    rig.presses(b::down, 2);
    rig.press(b::a, 90);  // Disk Folder: the list on slot 1
    rig.tap.lines.clear();
    rig.press(b::a, 40);  // HP Disk alpha x7 > the menu
    check(rig.tap.has("text STWINFONT26/font000: Break") && rig.tap.has("STWINFONT26/font001: Sort") &&
              rig.tap.has("STWINFONT26/font002: Give"),
          "the disk menu is the device menu's call 67: Break / Sort / Give");

    // 1. Break 3 of 7: the count frame.
    rig.tap.lines.clear();
    rig.press(b::a, 60);  // Break
    check(rig.tap.has("STWINFONT39/font001: How many?"), "the count frame: \"How many?\" (call 74)");
    check(rig.tap.has("STWINFONT38/font000: 7") && rig.tap.has("STWINFONT38/font001: 1"), "7 held, 1 to break");
    check(shown(rig, "STWINFONT39", "font001") && shown(rig, "STWINFONT38", "font000") && shown(rig, "STWINFONT38", "font001") &&
              shown(rig, "STWINFONT14", "font000"),
          "the frame shows the name, \"How many?\", the count held and the count to break");
    check(!shown(rig, "STWINFONT39", "font000"), "call 74's \"Give to? \" line is off");
    check(!shown(rig, "STWINFONT14", "font001") && !shown(rig, "STWINFONT15", "font001"), "the partner row is empty");
    rig.tap.lines.clear();
    rig.presses(b::up, 2);
    check(rig.tap.has("STWINFONT38/font001: 3"), "up twice: 3");
    rig.tap.lines.clear();
    rig.press(b::a, 40);
    check(rig.tap.has("Break Item?"), "\"Break Item?\" (call 78)");
    check(p.disks[0].count == 7, "nothing broken before the answer");
    rig.tap.lines.clear();
    rig.press(b::a, 40);
    check(rig.tap.has("Yes break this Item.") && rig.tap.has("No change Item."), "the yes / no of call 79");
    rig.press(b::a, 90);  // yes
    check(p.disks[0].count == 4 && p.disks[0].record == 0, "3 of 7 broken: 4 left");
    check(rig.window(), "back to the disk list");

    // 2. Cancelled at the count (B) and at the question (No, B).
    rig.press(b::a, 40);
    rig.press(b::a, 60);
    rig.press(b::b, 90);
    check(p.disks[0].count == 4 && rig.window(), "B at the count: nothing broken, the list again");
    rig.press(b::a, 40);
    rig.press(b::a, 60);
    rig.press(b::up, 20);
    rig.press(b::a, 40);  // 2 > "Break Item?"
    rig.press(b::a, 40);  // > yes / no
    rig.press(b::down, 20);
    rig.press(b::a, 90);  // No
    check(p.disks[0].count == 4 && rig.window(), "No: nothing broken");
    rig.press(b::a, 40);
    rig.press(b::a, 60);
    rig.press(b::a, 40);
    rig.press(b::a, 40);
    rig.press(b::b, 90);  // B at the question
    check(p.disks[0].count == 4 && rig.window(), "B at the question: nothing broken");

    // 3. HP Disk beta x1: no count picker.
    rig.press(b::down, 20);
    rig.press(b::a, 40);
    rig.tap.lines.clear();
    rig.press(b::a, 40);  // Break
    check(rig.tap.has("Break Item?") && !rig.tap.has("How many?"), "one disk: straight to \"Break Item?\"");
    rig.press(b::a, 40);
    rig.press(b::a, 90);  // yes
    check(p.disks[1].count == 0 && p.disks[1].record == 1, "the last HP Disk beta broken, the slot keeps its record");

    // 4. None left: "No disk " (call 141).
    rig.press(b::a, 40);
    rig.tap.lines.clear();
    rig.press(b::a, 40);
    check(rig.tap.has("STWINFONT29/font000: No disk"), "none left: \"No disk \" (call 141)");
    rig.press(b::a, 60);
    check(p.disks[1].count == 0 && rig.window(), "nothing changes");

    // 5. The B. Pack: "This Item cannot be damaged." (call 145).
    rig.press(b::down, 20);
    rig.press(b::a, 40);
    rig.tap.lines.clear();
    rig.press(b::a, 40);
    check(rig.tap.has("cannot be damaged"), "the B. Pack: \"This Item cannot be damaged.\" (call 145)");
    rig.press(b::a, 60);
    check(p.disks[2].record == 10 && p.disks[2].count == 3, "the B. Pack kept");

    // 6. Sort (line 1): the B. Pack's slot 3 with slot 5 (MP Disk beta x5).
    rig.press(b::a, 40);
    rig.press(b::down, 20);
    rig.press(b::a, 40);  // Sort > the target cursor
    rig.presses(b::down, 2);
    rig.press(b::a, 60);
    check(p.disks[2].record == 4 && p.disks[2].count == 5 && p.disks[4].record == 10 && p.disks[4].count == 3,
          "Sort (line 1) swaps slots 3 and 5");

    // 7. Give (line 2) with nobody to give to: its message, nothing moves.
    rig.press(b::a, 40);
    rig.presses(b::down, 2);
    rig.tap.lines.clear();
    rig.press(b::a, 40);
    check(rig.tap.has("STWINFONT29/font000:"), "Give (line 2): the give's message (nobody to give to)");
    if (report)
        for (const auto& line : rig.tap.lines)
            if (line.find("STWINFONT29/font000") != std::string::npos) std::cout << "  disks: give alone: " << line << '\n';
    rig.press(b::a, 60);
    check(p.disks[2].record == 4 && p.disks[2].count == 5, "Give alone changes nothing");
    for (int i = 0; i < 6 && rig.window(); ++i) rig.press(b::b, 60);
    check(!rig.window(), "the status window closes");

    // The folder: a permutation of the records 0-11 with counts 0-9.
    std::array<int, 12> seen{};
    for (const auto& disk : p.disks) {
        check(disk.record >= 0 && disk.record < 12 && disk.count >= 0 && disk.count <= 9, "records 0-11, counts 0-9");
        ++seen[std::size_t(disk.record)];
    }
    for (const int n : seen) check(n == 1, "the records stay a permutation");
    // The save record's round trip keeps slots, records and counts (a count
    // of 0 keeps its record).
    auto* sys = engine.get<GameSystem>();
    const auto before = p.disks;
    const auto bytes = dw4::save::encode(sys->make_record(engine, 0));
    sys->apply_record(engine, 0, dw4::save::decode(bytes), false);
    for (std::size_t i = 0; i < before.size(); ++i)
        check(rig.p().disks[i].record == before[i].record && rig.p().disks[i].count == before[i].count, "the save round trip keeps every disk slot");
    if (report) std::cout << "  disks: HP Disk alpha 7 > 4, HP Disk beta 1 > 0, B. Pack kept, " << rig.prints.size() << " presses\n";
    return rig.prints;
}

// full (stage 4): a drop at the player's feet (the drop model g_000item,
// generated as a hit script does: FIND_SPACE, GENERATE with the place and
// I<record>/I<table>; port-only sends, the test's own). Its name label goes
// to player 1; with no room in the folder the A press leaves it lying and
// reports pickup_refused (the host's full-folder notice); with room the same
// press picks it up, without the event.
void full(const std::filesystem::path& data) {
    Rig rig;
    start(rig, data, "dng101b1");
    auto& engine = *rig.engine;
    engine.set_port_events(true);
    auto* models = engine.get<ModelCtrlManager>();
    const auto* self = models->player(0);
    check(self && self->node, "full: the player");
    const Vec3f at{self->node->matrix(3, 0), self->node->matrix(3, 1), self->node->matrix(3, 2)};
    auto drop = [&](int record, int table) -> const ModelCtrlManager::ModelRam* {
        const Messenger::PortOnly scope(engine.messenger());
        Packet find;
        engine.messenger().send(engine, "MODELCTRL", std::string_view("g_000item"), -1, "FIND_SPACE", find);
        check(!find.ints.empty(), "full: a free g_000item RAM");
        Packet generate;
        generate.vectors.push_back({at.x + 0.5f, at.y, at.z});
        generate.ints = {record, table};
        engine.messenger().send(engine, "MODELCTRL", std::string_view("g_000item"), find.ints[0], "GENERATE", generate);
        const ModelCtrlManager::ModelRam* made = nullptr;
        for (const auto& r : models->rams())
            if (r->info_name == "g_000item" && r->index == find.ints[0]) made = r.get();
        check(made && made->generated && made->item_table == table && made->item_record == record, "full: the drop is made");
        for (int i = 0; i < 60 && made->item_label != 0; ++i) rig.step();
        check(made->item_label == 0, "full: its label goes to player 1");
        engine.take_port_events();
        return made;
    };
    auto refusals = [&] {
        std::vector<PortEvent> found;
        for (auto& e : engine.take_port_events())
            if (e.kind == PortEvent::Kind::pickup_refused) found.push_back(std::move(e));
        return found;
    };
    // A disk: HP Disk alpha (record 0) at 9.
    rig.p().disk_count(0) = 9;
    const auto* disk = drop(0, 0);
    rig.press(b::a, 30);
    auto events = refusals();
    check(events.size() == 1 && events[0].slot == 0 && events[0].value == 0 && events[0].extra == 0 && events[0].text == "conItem",
          "full: a tenth HP Disk alpha reports pickup_refused (" + std::to_string(events.size()) + ")");
    check(rig.p().disk_count(0) == 9 && disk->item_table == 0 && disk->generated, "full: the disk stays lying, 9 held");
    check(!rig.tap.has("player 0 picked up"), "full: nothing picked up");
    // Room again (a disk used): the same press picks it up.
    rig.p().disk_count(0) = 8;
    for (int i = 0; i < 60 && disk->item_label != 0; ++i) rig.step();
    rig.press(b::a, 30);
    check(rig.p().disk_count(0) == 9 && disk->item_table == -1 && rig.tap.has("player 0 picked up"), "full: with room it is picked up");
    check(refusals().empty(), "full: a pickup is no refusal");
    // A device with 36 in the folder: a weapon drop (record 25).
    auto& devices = rig.p().devices;
    ItemDevice filler; // (a Blunt Axe, unequipped)
    filler.record = 266;
    while (devices.size() < 36) devices.push_back(filler);
    const auto* weapon = drop(25, 3);
    rig.press(b::a, 30);
    events = refusals();
    check(events.size() == 1 && events[0].slot == 0 && events[0].value == 1 && events[0].extra == 25 && events[0].text == "weapon",
          "full: a 37th device reports pickup_refused");
    check(devices.size() == 36 && weapon->item_table == 3, "full: the weapon stays lying, 36 held");
    devices.pop_back();
    for (int i = 0; i < 60 && weapon->item_label != 0; ++i) rig.step();
    rig.press(b::a, 30);
    check(devices.size() == 36 && weapon->item_table == -1 && devices.back().type == 0 && devices.back().record == 25,
          "full: with room the weapon is picked up");
    check(refusals().empty(), "full: no refusal for it");
    std::cout << "  full: a disk and a weapon refused, then picked up\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        const char* env = std::getenv("DW4_TEST_DATA");
        const std::filesystem::path data = argc > 1 ? argv[1] : env ? env : "";
        if (data.empty() || !std::filesystem::exists(data)) {
            std::cout << "pause_loadout: no game data, skipped\n";
            return 0;
        }
        // The text trace (log lines only; the checks read the menu texts).
#ifdef _WIN32
        _putenv_s("DW4_TRACE_TEXT", "1");
#else
        setenv("DW4_TRACE_TEXT", "1", 1);
#endif
        const std::string only = argc > 2 ? argv[2] : "";
        if (only.empty() || only == "walk") {
            const auto first = walk(data, true);
            const auto second = walk(data, false);
            check(first == second, "the same pads twice: the same net fingerprints");
            std::cout << "  walk: " << first.size() << " presses, equal fingerprints\n";
        }
        if (only.empty() || only == "lab") lab(data);
        if (only.empty() || only == "critique") critique(data);
        if (only.empty() || only == "disks") {
            const auto first = disks(data, true);
            const auto second = disks(data, false);
            check(first == second, "disks: the same pads twice: the same net fingerprints");
        }
        if (only.empty() || only == "full") full(data);
        std::cout << "pause_loadout: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "pause_loadout FAILED: " << error.what() << '\n';
        return 1;
    }
}
