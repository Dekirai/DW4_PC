// The pause menu's loadout (docs/ROUND_PAUSE_LOADOUT_NOTES.md): with the
// game data (argument 1 or DW4_TEST_DATA), offline, scripted pads through the
// START menu's Equipment > Weapon Slot page:
//  - walk: dng101b1, a Device Folder weapon into socket 3 (its package loads
//    at once, nothing is hung on the model), a swap of sockets 1 and 3 (the
//    new weapon in hand: chips off, the "arms" line), Remove of socket 3,
//    socket 1's Remove refused, the socket-1 weapon greyed while the edited
//    socket is empty, an unusable weapon refused with call 130, a chip listed
//    in the socket's Device Folder list but greyed; the same pads twice give
//    the same net fingerprints;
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
//    host's full-folder notice, port_events.hpp); with room it picks them up;
//  - quick: dng101b1, Y in the Device Folder list (stage 5): the hint with
//    the Y button's glyph cell; an equipped weapon, a chip, the unidentified
//    weapon: nothing; an unusable weapon: call 130; a weapon into socket 2
//    (its package, no "arms"), a board (the old one and its chip off), an
//    accessory (B first), a weapon from page 2 into socket 1 (chips off, the
//    "arms" line); the list opens again on its page and line. Once in
//    English (the hint's glyphs in both game fonts) and once with the
//    committed German catalog (its row shown, no DW4_L10N_MISSES line): the
//    same net fingerprints;
//  - auto: Z in the same list, A to apply, B to cancel, Z for Mods. A
//    local player and a guest use the same controls in English and German.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/game_options.hpp"
#include "dw4/engine/gear.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/scene_graph.hpp"
#include "dw4/i18n/game_text.hpp"
#include "dw4/save_data.hpp"
#include "../src/engine/subwnd_windows.hpp"
#include "comfort_rig.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

std::filesystem::path misses_path() { return std::filesystem::temp_directory_path() / "dw4_pause_loadout_tests_misses.txt"; }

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
    void step(std::uint32_t buttons = 0, bool legacy_controls = false) {
        std::array<PadSample, 4> pads{};
        pads[0].connected = true;
        pads[0].buttons = buttons;
        engine->step(pads, legacy_controls);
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

std::shared_ptr<const dw4::i18n::GameTextCatalog> german();
bool shown(Rig& rig, const char* layer, const char* line);

// The host sees a stable key on A. The native UI and the next input must
// stay identical with no observer, and with different display languages.
std::vector<std::uint64_t> status_options(const std::filesystem::path& data, bool observe, bool in_german = false) {
    Rig rig;
    start(rig, data, "dng101b1");
    auto& engine = *rig.engine;
    engine.set_port_events(observe);
    if (in_german) engine.set_display_text(german());
    auto cursor_at = [&](int row) {
        for (const auto& menu : engine.get<SelectCtrlManager>()->open_selects())
            if (menu.name == "i_stcursor02" && menu.items == 4 && menu.taking_input && menu.cursor == row) return true;
        return false;
    };
    const auto pages = game_options::pages(false);
    check(pages.size() >= 2 && pages.front().rows.size() >= 2, "options: real pages and rows to navigate");
    auto changes = [&](std::optional<game_options::Key> expected = std::nullopt, int delta = 1) {
        int count = 0;
        for (const auto& event : engine.take_port_events()) {
            if (event.kind != PortEvent::Kind::option_changed) continue;
            check(expected && event.slot == 0 && event.value == int(*expected) && event.extra == delta,
                  "options: the owner, key and step of the selected row");
            ++count;
        }
        check(count == int(observe && expected.has_value()), "options: one event per observed change only");
    };
    auto list_at = [&](std::size_t page, int row) {
        for (const auto& menu : engine.get<SelectCtrlManager>()->open_selects())
            if (menu.name == "i_stcursor01" && menu.items == int(pages[page].rows.size()) && menu.taking_input &&
                menu.cursor == row) return true;
        return false;
    };
    rig.press(b::start, 120);
    check(rig.window() && cursor_at(0), "options: status starts on Equipment");
    for (const char* line : {"font000", "font001", "font002", "font003"})
        check(shown(rig, "STWINFONT09", line), "options: visible native status row");
    check(rig.tap.has("text STWINFONT09/font000: Equipment") && rig.tap.has("text STWINFONT09/font001: Folder") &&
              rig.tap.has("text STWINFONT09/font002: Techniques") && rig.tap.has("text STWINFONT09/font003: Options"),
          "options: all four native status labels");
    if (in_german)
        check(rig.tap.has("text shown STWINFONT09/font000: Ausr<00fc>stung") &&
                  rig.tap.has("text shown STWINFONT09/font001: Ordner") && rig.tap.has("text shown STWINFONT09/font002: Techniken") &&
                  rig.tap.has("text shown STWINFONT09/font003: Optionen"),
              "options: all four German labels on the status window");
    rig.presses(b::down, 3);
    check(cursor_at(3), "options: fourth status row");
    changes();
    rig.press(b::a, 120);
    check(list_at(0, 0) && !shown(rig, "STWINFONT09", "font003") && shown(rig, "STWINFONT14", "font000"),
          "options: A opens the native list in place of the status choices");
    check(shown(rig, "STWINFONT12", "font000") && shown(rig, "STWINFONT13", "font000") &&
              shown(rig, "STWINFONT23", "font000") && shown(rig, "STWINFONT23", "font001") &&
              shown(rig, "STWINFONT29", "font001") && shown(rig, "STWINFONT29", "font002"),
          "options: title, page, page numbers and controls are visible");
    check(rig.tap.has("text STWINFONT14/font000: " + game_options::token(pages[0].rows[0].key)),
          "options: TEXTSET stores the key independently of the local value");
    rig.tap.lines.clear();
    rig.press(b::down);
    check(list_at(0, 1) && rig.tap.has(std::string("text STWINFONT29/font000: ") + pages[0].rows[1].hint),
          "options: the hint follows the selected row");
    changes();
    for (int repeat = 0; repeat < 2; ++repeat) {
        rig.press(b::a, 90);
        changes(pages[0].rows[1].key);
        check(list_at(0, 1), "options: A preserves the row");
    }
    for (std::size_t page = 1; page < pages.size(); ++page) {
        rig.tap.lines.clear();
        rig.press(b::right, 45);
        check(list_at(page, 0) && rig.tap.has(std::string("text STWINFONT13/font000: ") + pages[page].title) &&
                  rig.tap.has("text STWINFONT23/font000: " + std::to_string(page + 1)),
              "options: right turns the native page and returns to the first row");
        if (pages[page].rows.size() < std::size(subwnd::DeviceList::lines))
            check(!shown(rig, "STWINFONT14", subwnd::DeviceList::lines[pages[page].rows.size()]),
                  "options: no previous item remains under a shorter page");
        changes();
    }
    rig.press(b::x, 45);
    changes(pages.back().rows.front().key, -1);
    check(list_at(pages.size() - 1, 0), "options: X steps back without moving the cursor");
    rig.press(b::left, 45);
    check(list_at(pages.size() - 2, 0), "options: left returns one page");
    rig.press(b::a, 90);
    changes(pages[pages.size() - 2].rows.front().key);
    rig.press(b::b, 120);
    check(rig.window() && cursor_at(3) && shown(rig, "STWINFONT09", "font003") &&
              !shown(rig, "STWINFONT14", "font000") && !shown(rig, "STWINFONT29", "font002"),
          "options: B closes the list and returns to the fourth status row");
    rig.press(b::a, 120);
    check(list_at(0, 0), "options: a fresh visit starts on the first page");
    rig.press(b::b, 120);
    rig.press(b::up);
    check(cursor_at(2), "options: back to Techniques");
    rig.press(b::b, 120);
    check(!rig.window(), "options: B closes status normally");
    changes();
    for (const char* line : {"font000", "font001", "font002", "font003"})
        check(!shown(rig, "STWINFONT09", line), "options: each native status row is off after B");
    return rig.prints;
}

// Two members can be in different native pages. The view here belongs
// to the host, but the guest's button still names the guest in the event.
void member_options(const std::filesystem::path& data) {
    comfort::Rig rig(data, "status_options", 2);
    auto& engine = *rig.engine;
    OnlineRules rules;
    rules.enabled = true;
    rules.present = rules.player_cameras = 3;
    rules.leash_off = true;
    rules.guest_level = {2, 1, 0, 0};
    engine.set_online(rules);
    engine.set_split_identity(1);
    engine.flags()[505] = engine.flags()[507] = 1;
    engine.cheats().play_rules = play_rule::kOnline;
    check(rig.enter("stag0101", 3), "options: two online characters in Goblin Pass");
    for (int slot : {0, 1}) {
        rig.press(b::start, 120, false, slot);
        for (int i = 0; i < 3; ++i) rig.press(b::down, 20, false, slot);
        rig.press(b::a, 90, false, slot);
    }
    const auto pages = game_options::pages(true);
    check(pages.size() >= 2 && pages[1].rows.size() >= 2, "options: online pages");
    for (const auto& page : pages)
        for (const auto& row : page.rows)
            check(row.key != game_options::Key::form_sets, "options: no online form gear row");
    rig.press(b::right, 45, false, 1);
    rig.press(b::down, 30, false, 1);
    bool host = false, guest = false;
    for (const auto& menu : engine.get<SelectCtrlManager>()->open_selects()) {
        if (!menu.taking_input) continue;
        if (menu.name == "i_stcursor01@0") host = menu.cursor == 0 && menu.items == int(pages[0].rows.size());
        if (menu.name == "i_stcursor01@1") guest = menu.cursor == 1 && menu.items == int(pages[1].rows.size());
    }
    check(host && guest, "options: the guest turned a page while the host stayed on the first row");
    int changed = 0;
    for (int i = 0; i < 90; ++i) {
        rig.step(i < 3 ? b::a : 0u, false, 1);
        for (const auto& event : rig.events)
            if (event.kind == PortEvent::Kind::option_changed) {
                ++changed;
                check(event.slot == 1 && event.value == int(pages[1].rows[1].key) && event.extra == 1,
                      "options: the guest's own option event");
            }
    }
    check(changed == 1, "options: one event from one member");
    rig.press(b::b, 90, false, 1);
    rig.press(b::b, 120, false, 1);
    check(!engine.own_window_open(1) && engine.own_window_open(0), "options: the guest leaves the host's window open");
    rig.press(b::b, 90);
    rig.press(b::b, 120);
    check(!rig.window(), "options: both members have returned to play");
}

// In play the D-pad rotates only equipped, usable weapons. A chip remains
// installed across rank changes and a save round trip, even at capacity.
// Recorded inputs from before 0.2.8 keep their meaning.
void cycle(const std::filesystem::path& data) {
    Rig rig;
    start(rig, data, "dng101b1");
    const auto picks = set_up(rig);
    auto& p = rig.p();
    auto& engine = *rig.engine;
    auto* sys = engine.get<GameSystem>();
    const std::string x = model_of(engine, p.devices[3]);
    p.devices[1].flag = false;
    p.devices[3].flag = true;
    p.power_socket[1] = 3;
    p.devices[3].rank = 0;
    p.devices.resize(36);
    sys->recalc_player(engine, 0);
    const auto initial = p.power_socket;
    rig.step(b::right, true);
    rig.step();
    rig.press(b::left | b::right);
    rig.press(b::right | b::up);
    check(p.power_socket == initial && p.power_pocket[0] == 5, "cycle: old recordings and chords leave the hand alone");
    rig.press(b::l);
    const auto* player = engine.get<ModelCtrlManager>()->player(0);
    check(player && player->panel_open, "cycle: opened the quick panel");
    rig.press(b::right);
    rig.press(b::l);
    check(p.power_socket == initial && p.power_pocket[0] == 5, "cycle: panel input leaves the hand alone");
    rig.tap.lines.clear();
    for (int i = 0; i < 32; ++i) rig.step(b::right);
    rig.step();
    check(!rig.window() && p.power_socket == std::vector<int>({3, 2, 0}), "cycle: a held direction rotates only once");
    check(p.stats.weapon_model == x && p.weapons[0] == x && loaded(engine, x) && rig.tap.has("player 0 arms " + x + ":"),
          "cycle: a new package, stats, model and moveset");
    check(p.devices.size() == 36 && p.power_pocket[0] == 5 && p.devices[5].record == picks.chip && p.devices[5].flag &&
              p.devices[0].flag && p.devices[2].flag && p.devices[3].flag, "cycle: full folder keeps mods installed");
    const auto inactive = p.stats.tsuyosa;
    p.devices[3].rank = 1;
    sys->recalc_player(engine, 0);
    check(p.stats.tsuyosa > inactive, "cycle: mod is effective only with an open pocket");
    p.devices[3].rank = 0;
    sys->recalc_player(engine, 0);
    rig.press(b::left);
    check(p.power_socket == initial && p.power_pocket[0] == 5 && p.devices[5].flag, "cycle: left reverses right without detaching mods");
    p.devices[3].flag = false;
    p.power_socket[1] = -1;
    sys->recalc_player(engine, 0);
    rig.press(b::right);
    check(p.power_socket == std::vector<int>({2, -1, 0}) && p.power_pocket[0] == 5 && p.devices[5].flag, "cycle: skip an empty socket");
    const auto supported = dw4::save::encode(sys->make_record(engine, 0));
    p.devices[0].flag = false;
    p.devices[4].flag = true;
    p.power_socket[2] = 4;
    p.devices[5].flag = true;
    p.power_pocket[0] = 5;
    sys->recalc_player(engine, 0);
    const auto stranded = dw4::save::encode(sys->make_record(engine, 0));
    rig.press(b::left);
    check(p.power_socket == std::vector<int>({2, -1, 4}) && p.power_pocket[0] == 5 && p.devices[5].flag,
          "cycle: no usable spare keeps chips installed");
    p.power_socket = {4, -1, 2};
    sys->recalc_player(engine, 0);
    rig.press(b::right);
    check(p.power_socket == std::vector<int>({2, -1, 4}), "cycle: an ineligible hand can switch to a usable spare");
    const auto released = [&] {
        return rig.p().devices.size() == 36 && rig.p().power_pocket[0] == -1 && !rig.p().devices[5].flag &&
               rig.p().devices[5].record == picks.chip;
    };
    check(released(), "cycle: no remaining weapon supports the chip, so it is free in the full folder");
    const auto saved = dw4::save::encode(sys->make_record(engine, 0));
    sys->apply_record(engine, 0, dw4::save::decode(saved), false);
    check(released(), "cycle: the saved game preserves the free chip");
    sys->apply_record(engine, 0, dw4::save::decode(stranded), false);
    check(released(), "cycle: an older save with no compatible weapon releases the chip once");
    sys->apply_record(engine, 0, dw4::save::decode(supported), false);
    check(rig.p().power_socket == std::vector<int>({2, -1, 0}) && rig.p().power_pocket[0] == 5 && rig.p().devices[5].flag &&
              rig.p().devices[5].record == picks.chip, "cycle: the ranked reserve keeps the installed mod on a smaller hand");
}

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
    // The list is the whole Device Folder (kind 0 only enables weapons): the
    // red chip (folder line 5, off since the swap) is listed, greyed.
    rig.press(b::a, 40);
    rig.tap.lines.clear();
    rig.press(b::a, 60);
    // (The name's longest ASCII run: the text trace writes its Shift-JIS
    // marks as <hex>.)
    std::string chip_name;
    {
        const std::string sjis = engine.get<DatabaseManager>()->text("abChip", picks.chip, "NAME");
        std::string run;
        for (std::size_t i = 0; i < sjis.size(); ++i) {
            const auto c = static_cast<unsigned char>(sjis[i]);
            if (c >= 0x20 && c < 0x7F) {
                run.push_back(char(c));
            } else {
                if ((c >= 0x81 && c <= 0x9F) || c >= 0xE0) ++i; // (a lead byte: its trail byte too)
                run.clear();
            }
            if (run.size() > chip_name.size()) chip_name = run;
        }
    }
    const bool chip_listed = std::any_of(rig.tap.lines.begin(), rig.tap.lines.end(), [&](const std::string& line) {
        return line.rfind("text STWINFONT14/font005: ", 0) == 0 && line.find(chip_name) != std::string::npos;
    });
    check(chip_name.size() >= 3 && chip_listed, "the socket's list shows the folder's chip too (line 5: " + chip_name + ")");
    rig.presses(b::down, 3);
    rig.press(b::a, 40);
    check(p.power_socket == std::vector<int>({3, 1, -1}), "socket 1's weapon does not leave socket 1 empty");
    rig.press(b::down, 20);
    rig.tap.lines.clear();
    rig.press(b::a, 60);
    check(rig.tap.has("cannot be equipped"), "U: \"This Item cannot be equipped.\" (call 130)");
    check(p.power_socket == std::vector<int>({3, 1, -1}) && !p.devices[4].flag, "U changes nothing");
    rig.press(b::a, 40);  // the message ends, the list again
    rig.press(b::down, 20);  // the chip (line 5)
    rig.tap.lines.clear();
    rig.press(b::a, 60);
    check(!rig.tap.has("cannot be equipped") && p.power_socket == std::vector<int>({3, 1, -1}) && !p.devices[5].flag &&
              p.power_pocket[0] == -1 && rig.window(),
          "the chip is greyed in the socket's list: A on it changes nothing (CURSOR_NG, no message)");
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

// quick (stage 5): Y in the pause Device Folder list. The folder: 0-2 the
// start weapons (sockets), 3 X (usable), 4 U (unusable), 5 a red chip, 6 a
// board, 7 an accessory, 8 the unidentified weapon, 9 the board worn (main
// slot) with 10 a blue chip in its pocket, 11 a red chip in socket 1's
// pocket, 12 a second usable weapon Z (page 2).
const char* const kHint = "STWINFONT29/font100: <2252> Favorite (F)   <2312> Equip   <2235> Auto";
const char* const kHintDe = "text shown STWINFONT29/font100: <2252> Favorit (F)   <2312> Ausr<00fc>sten   <2235> Auto";

std::shared_ptr<const dw4::i18n::GameTextCatalog> german() {
#ifdef DW4_SOURCE_DIR
    std::ifstream in(std::filesystem::path(DW4_SOURCE_DIR) / "data" / "lang" / "de" / "game.tsv", std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const auto parsed = dw4::i18n::GameTextCatalog::parse(text);
    check(parsed.shipped && parsed.rejected == 0 && parsed.accepted > 4000, "quick: the committed German catalog reads");
    return parsed.catalog;
#else
    return nullptr;
#endif
}

void admin_equipment(const std::filesystem::path& data) {
    Rig rig;
    start(rig, data, "dng101b1");
    auto& engine = *rig.engine;
    auto* db = engine.get<DatabaseManager>();
    auto& p = rig.p();
    const auto picks = pick(rig);
    auto above_level = [&](const char* table, int unknown) {
        for (int r = 0; r < db->rows(table); ++r)
            if (r != unknown && db->number(table, r, "LVPOINT").value_or(0) > p.stats.level) return r;
        throw std::runtime_error(std::string("missing high-level device in ") + table);
    };
    p.devices.push_back({0, picks.unusable});
    p.devices.push_back({1, above_level("armor1", 31)});
    p.devices.push_back({2, above_level("armor2", 44)});
    p.devices.push_back({0, 276});
    p.devices.push_back({3, picks.chip});
    p.devices.push_back({0, db->rows("weapon")});
    engine.get<GameSystem>()->players[1] = p;
    auto usable = [&](int slot, int device) { return subwnd::device_usable(engine, slot, device); };
    for (int d = 3; d <= 5; ++d) check(!usable(0, d), "offline requirements still apply");
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 3;
    engine.set_online(rules);
    engine.set_equip_any(1, true);
    for (int d = 3; d <= 5; ++d) {
        check(!usable(0, d), "the admin's partner still needs the required skill and level");
        check(usable(1, d), "the admitted admin can equip the weapon, board and accessory");
    }
    for (int d = 6; d <= 8; ++d) check(!usable(1, d), "unidentified gear, chips and invalid rows stay unavailable");
    engine.set_equip_any(1, false);
    check(!usable(1, 3), "revoking permission restores requirements");
    engine.set_online(OnlineRules{});
}

std::vector<std::uint64_t> quick(const std::filesystem::path& data, bool in_german) {
    Rig rig;
    start(rig, data, "dng101b1");
    auto& engine = *rig.engine;
    auto* db = engine.get<DatabaseManager>();
    const auto picks = pick(rig);
    auto& p = rig.p();
    check(p.devices.size() == 3 && p.power_socket == std::vector<int>({0, 1, 2}), "quick: the start weapons in sockets 1-3");
    std::vector<std::string> models;
    for (const auto& d : p.devices) models.push_back(model_of(engine, d));
    models.push_back(db->text("weapon", picks.usable, "MODEL"));
    auto first = [&](const char* table, auto&& ok) {
        for (int r = 0; r < db->rows(table); ++r)
            if (!db->text(table, r, "NAME").empty() && ok(r)) return r;
        return -1;
    };
    const int level = p.stats.level;
    const int board = first("armor1", [&](int r) { return r != 31 && db->number("armor1", r, "LVPOINT").value_or(0) <= level; });
    const int accessory = first("armor2", [&](int r) { return r != 44 && db->number("armor2", r, "LVPOINT").value_or(0) <= level; });
    const int blue = first("abChip", [&](int r) { return db->number("abChip", r, "BLUEAB").value_or(0) != 0; });
    const int species = p.stats.species;
    const int z = first("weapon", [&](int r) {
        const std::string model = db->text("weapon", r, "MODEL");
        const auto soubi = std::uint32_t(db->number("weapon", r, "SOUBI").value_or(0));
        const int skill = db->number("weapon", r, "SKILL").value_or(0);
        const int have = skill >= 0 && skill < int(p.stats.skill.size()) ? p.stats.skill[std::size_t(skill)] : 0;
        return r != 276 && !model.empty() && (soubi & (1u << species)) != 0 && have >= db->number("weapon", r, "SKILLPOINT").value_or(0) &&
               std::find(models.begin(), models.end(), model) == models.end() && !loaded(engine, model);
    });
    check(board >= 0 && accessory >= 0 && blue >= 0 && z >= 0, "quick: a board, an accessory, a blue chip and a second weapon to test with (" +
                                                                  std::to_string(board) + ", " + std::to_string(accessory) + ", " +
                                                                  std::to_string(blue) + ", " + std::to_string(z) + ")");
    p.devices.push_back({0, picks.usable, false, 0, 0});   // 3 X
    p.devices.push_back({0, picks.unusable, false, 0, 0}); // 4 U
    p.devices.push_back({3, picks.chip, false, 0, 0});     // 5
    p.devices.push_back({1, board, false, 0, 0});          // 6
    p.devices.push_back({2, accessory, false, 0, 0});      // 7
    p.devices.push_back({0, 276, false, 0, 0});            // 8
    p.devices.push_back({1, board, true, 1, 0});           // 9 (worn)
    p.devices.push_back({3, blue, true, 0, 0});            // 10
    p.devices.push_back({3, picks.chip, true, 0, 0});      // 11
    p.devices.push_back({0, z, false, 0, 0});              // 12 Z
    p.devices[0].rank = 2;
    p.main_slot[0] = 9;
    p.main_pocket[0] = 10;
    p.power_pocket[0] = 11;
    engine.get<GameSystem>()->recalc_player(engine, 0);
    const std::string x = model_of(engine, p.devices[3]), zm = model_of(engine, p.devices[12]), w1 = model_of(engine, p.devices[0]);
    if (in_german) engine.set_display_text(german());
    const auto before = p.devices;
    auto flags = [&] {
        std::vector<bool> out;
        for (const auto& d : p.devices) out.push_back(d.flag);
        return out;
    };
    auto unchanged = [&](const std::vector<bool>& was) {
        return flags() == was && p.power_socket == std::vector<int>({0, 1, 2}) && p.main_slot[0] == 9 && p.sub_slot[0] == -1;
    };
    const auto start_flags = flags();

    // START > Folder > Device Folder: the hint names the quick equip.
    rig.press(b::start, 120);
    check(rig.window(), "quick: START opens the status window");
    rig.press(b::down, 20);
    rig.press(b::a, 60);  // Folder
    rig.tap.lines.clear();
    rig.press(b::a, 90);  // Device Folder: line 0
    check(rig.tap.has(std::string("text ") + kHint), "quick: the list's Favorite, Equip and Auto hint");
    if (in_german) check(rig.tap.has(kHintDe), "quick: the German hint from data/lang/de/game.tsv");
    else check(!rig.tap.has("text shown STWINFONT29/font100"), "quick: English shows the hint as it is");

    // X is per copy, including an equipped device and a chip. Toggling
    // does not change the selected line or any equipment flags.
    rig.tap.lines.clear();
    rig.press(b::x, 20);
    check(p.devices[0].favorite && unchanged(start_flags) && rig.tap.has("text STWINFONT16/font000: F"),
          "favorite: X marks the equipped weapon and fills the right column");
    rig.press(b::x, 20);
    check(!p.devices[0].favorite && unchanged(start_flags), "favorite: a second X clears only the mark");
    rig.press(b::right, 45);
    rig.press(b::x, 20);
    check(p.devices[12].favorite && !p.devices[0].favorite, "favorite: X marks the line on page two");
    rig.press(b::left, 45);
    // 1. Y on an equipped weapon, a chip and the unidentified weapon: CURSOR_NG, nothing opens.
    rig.tap.lines.clear();
    rig.press(b::y, 60);   // line 0: W1 (socket 1)
    rig.presses(b::down, 5);
    rig.press(b::x, 20);
    check(p.devices[5].favorite && p.devices[12].favorite && unchanged(start_flags), "favorite: mark a chip independently");
    rig.press(b::y, 60);   // line 5: the red chip
    rig.presses(b::down, 3);
    rig.press(b::y, 60);   // line 8: the unidentified weapon
    check(!rig.tap.has("Select the socket") && !rig.tap.has("cannot be equipped") && unchanged(start_flags) && rig.window(),
          "quick: Y on an equipped weapon, a chip or an unidentified weapon opens nothing (CURSOR_NG)");

    // 2. U: "This Item cannot be equipped." (call 130), then the list again.
    rig.presses(b::up, 4);
    rig.tap.lines.clear();
    rig.press(b::y, 60);   // line 4: U
    check(rig.tap.has("cannot be equipped") && unchanged(start_flags), "quick: U gets \"This Item cannot be equipped.\" and changes nothing");
    rig.tap.lines.clear();
    rig.press(b::a, 60);
    check(rig.tap.has(std::string("text ") + kHint), "quick: after the message the list and its hint again");

    // 3. X > socket 2: the package loads, nothing is hung on the model.
    rig.press(b::up, 20);
    rig.tap.lines.clear();
    rig.press(b::y, 90);   // line 3: X > the socket cursor
    check(rig.tap.has("Select the socket"), "quick: Y on X opens the socket cursor (\"Select the socket.\", call 136)");
    check(unchanged(start_flags), "quick: nothing changes before A");
    rig.press(b::down, 20);
    rig.tap.lines.clear();
    rig.press(b::a, 120);  // socket 2
    check(p.power_socket == std::vector<int>({0, 3, 2}) && !p.devices[1].flag && p.devices[3].flag, "quick: X into socket 2, W2 back in the folder");
    check(loaded(engine, x) && !rig.tap.has(" arms "), "quick: X's package loads at once, no PLAYERARMS for socket 2");
    check(p.stats.weapon_model == w1 && p.power_pocket[0] == 11 && p.devices[11].flag, "quick: the weapon in hand and its chip unchanged");
    check(rig.tap.has(std::string("text ") + kHint) && rig.window(), "quick: back to the Device Folder list");
    // The list opened again on line 3: one down is U.
    rig.press(b::down, 20);
    rig.tap.lines.clear();
    rig.press(b::y, 60);
    check(rig.tap.has("cannot be equipped"), "quick: the list opened again on X's line (one down: U)");
    rig.press(b::a, 60);

    // 4. The board: the Armor Slot, its old board and pocket chip come off.
    rig.presses(b::down, 2);
    rig.tap.lines.clear();
    rig.press(b::y, 90);   // line 6
    check(!rig.tap.has("Select the socket") && p.main_slot[0] == 9, "quick: Y on a board opens the Armor Slot");
    rig.press(b::a, 120);
    check(p.main_slot[0] == 6 && p.devices[6].flag && !p.devices[9].flag, "quick: the board equipped, the old one back in the folder");
    check(p.main_pocket[0] == -1 && !p.devices[10].flag, "quick: the old board's chip comes off");

    // 5. The accessory: B leaves the Sub Slot unchanged, A equips.
    rig.press(b::down, 20);
    rig.press(b::y, 90);   // line 7
    rig.press(b::b, 120);
    check(p.sub_slot[0] == -1 && !p.devices[7].flag && rig.window(), "quick: B at the Sub Slot changes nothing, the list again");
    rig.press(b::y, 90);
    rig.press(b::a, 120);
    check(p.sub_slot[0] == 7 && p.devices[7].flag, "quick: the accessory equipped");

    // 6. Page 2: Z > socket 1, chips off, Z in hand; the list opens again on page 2.
    rig.press(b::right, 40);
    rig.tap.lines.clear();
    rig.press(b::y, 90);   // page 2, line 0: Z
    check(rig.tap.has("Select the socket"), "quick: Y on Z (page 2)");
    rig.tap.lines.clear();
    rig.press(b::a, 120);  // socket 1
    check(p.power_socket == std::vector<int>({12, 3, 2}) && p.devices[12].flag && !p.devices[0].flag, "quick: Z into socket 1, W1 back in the folder");
    check(p.power_pocket[0] == -1 && !p.devices[11].flag, "quick: socket 1 changed: its chip is off");
    check(loaded(engine, zm) && p.stats.weapon_model == zm && rig.tap.has("player 0 arms " + zm + ":"), "quick: Z in hand (the arms line)");
    check(rig.tap.has("text STWINFONT23/font000: 2"), "quick: the list opened again on page 2");
    rig.tap.lines.clear();
    rig.press(b::y, 60);   // Z is equipped now
    check(!rig.tap.has("Select the socket"), "quick: Y on the equipped Z opens nothing");

    for (int i = 0; i < 8 && rig.window(); ++i) rig.press(b::b, 60);
    check(!rig.window(), "quick: the status window closes");
    check(p.devices.size() == before.size(), "quick: no device gained or lost");
    if (!in_german) {
        // The hint's glyphs: every one in the game fonts (bectext.igb).
        const auto hint = decode_game_text("\x81\xe0 Favorite (F)   \x81\xdc Equip   \x81\xe6 Auto");
        check(hint == u"≒ Favorite (F)   ⌒ Equip   \u2235 Auto", "quick: the hint's glyph bytes are the X, Y and Z button cells");
        for (const char* name : {"NORMAL", "MINIMUM"}) {
            const auto* font = engine.get<TextCtlManager>()->font(name);
            check(font != nullptr, std::string("quick: the font ") + name);
            for (const char16_t c : hint) check(font->glyphs.contains(std::uint32_t(c)), std::string("quick: ") + name + " has every glyph of the hint");
        }
    }
    std::cout << "  quick: " << (in_german ? "German" : "English") << ", " << rig.prints.size() << " presses\n";
    return rig.prints;
}

// Drive the real folder, including its cursor and its native preview. For
// the online case the host watches while only the guest touches the pad.
std::vector<std::uint64_t> auto_folder(const std::filesystem::path& data, bool online, bool in_german) {
    const int slot = online ? 1 : 0;
    comfort::Rig rig(data, "auto_folder", slot + 1);
    auto& engine = *rig.engine;
    if (online) {
        OnlineRules rules;
        rules.enabled = true;
        rules.present = rules.player_cameras = 3;
        rules.leash_off = true;
        engine.set_online(rules);
        engine.set_split_identity(1);
        engine.flags()[505] = engine.flags()[507] = 1;
        engine.cheats().play_rules = play_rule::kOnline;
    }
    check(rig.enter(online ? "stag0101" : "dng101b1", online ? 3 : 0), "auto: field with status menus");
    if (in_german) engine.set_display_text(german());
    auto& p = rig.player(slot);
    const auto* db = engine.get<DatabaseManager>();
    const auto* windows = engine.get<SubWindowManager>();
    check(db && windows && p.devices.size() == 3 && p.devices[0].flag && p.main_slot[0] == -1 && p.sub_slot[0] == -1,
          "auto: three starter weapons and empty armor slots");
    auto armor = [&](const char* table, int unknown, bool fits) {
        for (int r = 0; r < db->rows(table); ++r) {
            const auto need = db->number(table, r, "LVPOINT");
            if (r != unknown && need && (*need <= p.stats.level) == fits && !db->text(table, r, "NAME").empty()) return r;
        }
        throw std::runtime_error(std::string("auto: missing armor in ") + table);
    };
    // On the second page the first two lines are different copies: one
    // unidentified weapon and the only usable Core. A reset to row 0 or a
    // different page must fail even when the preview made no changes.
    const int high = armor("armor1", 31, false);
    while (p.devices.size() < 12) p.devices.push_back({1, high, false, 5, 800});
    p.devices.push_back({0, 276});
    p.devices.push_back({1, armor("armor1", 31, true), false, 1, 25});
    p.devices.push_back({2, armor("armor2", 44, true), false, 0, 25});
    check(!subwnd::device_usable(engine, slot, 3) && subwnd::device_usable(engine, slot, 13) &&
              subwnd::device_usable(engine, slot, 14), "auto: level requirements separate the available copies");
    auto gear = [](const GameSystem::PlayerSlot& player) {
        std::vector<std::uint32_t> words;
        for (const auto& d : player.devices) words.push_back(d.pack());
        const std::array<std::vector<int>, 5> slots{player.power_socket, player.power_pocket, player.main_slot,
                                                   player.main_pocket, player.sub_slot};
        return std::pair{words, slots};
    };
    const auto before = gear(p), host = gear(rig.player(0));
    LogTap tap;
    tap.take(engine);
    std::vector<std::uint64_t> prints;
    auto press = [&](std::uint32_t key, int wait = 90) {
        tap.lines.clear();
        for (int frame = 0; frame < 3 + wait; ++frame) {
            rig.step(frame < 3 ? key : 0u, false, slot);
            tap.take(engine);
        }
        prints.push_back(engine.net_fingerprint());
        if (online) check(gear(rig.player(0)) == host && !engine.own_window_open(0), "auto: guest input leaves the host alone");
    };
    auto folder = [&](int page, int line) {
        const auto device = windows->described_device(engine, slot);
        check(device && device->pack() == p.devices[std::size_t(12 * page + line)].pack(), "auto: same highlighted copy");
        bool cursor = false;
        for (const auto& menu : engine.get<SelectCtrlManager>()->open_selects())
            if (menu.name == (online ? "i_stcursor01@1" : "i_stcursor01") && menu.taking_input &&
                menu.items == (page ? 3 : 12) && menu.cursor == line) cursor = true;
        check(cursor, "auto: device folder cursor on the same page and line");
        check(tap.has(std::string("text ") + kHint) && (!in_german || tap.has(kHintDe)), "auto: folder hint with Z");
    };
    auto preview = [&](bool mods) {
        check(!windows->described_device(engine, slot) &&
                  tap.has(mods ? "text STWINFONT13/font000: Mods" : "text STWINFONT13/font000: Auto Equip") &&
                  tap.has(mods ? "text STWINFONT23/font000: 2" : "text STWINFONT23/font000: 1"),
              "auto: native preview title and page number");
        if (in_german && !mods)
            check(tap.has("text shown STWINFONT13/font000: Auto-Ausr."), "auto: German preview title");
        const auto row = windows->weapon_row(engine, slot);
        const auto offer = dw4::engine::gear::suggest(engine, p);
        check(row && row->settled && row->weapon && p.device(offer[0]) &&
                  row->weapon->pack() == p.device(offer[0])->pack(), "auto: 3D preview follows the proposed hand");
        check(gear(p) == before, "auto: preview changes no worn item, pocket or inventory flag");
    };
    press(b::start, 120);
    press(b::down, 20);
    press(b::a, 60);
    press(b::a);
    folder(0, 0);
    press(b::z); // already wearing the first weapon
    preview(false);
    press(b::z);
    preview(true);
    press(b::z);
    preview(false);
    press(b::b, 120);
    folder(0, 0);
    check(gear(p) == before, "auto: B on the equipment page cancels");

    press(b::right, 45);
    press(b::down, 20);
    press(b::z);
    preview(false);
    press(b::z);
    preview(true);
    press(b::b, 120);
    folder(1, 1);
    check(gear(p) == before, "auto: B on Mods cancels without changing the second folder page");
    press(b::z);
    preview(false);
    press(b::a, 120);
    folder(1, 1);
    check(p.main_slot[0] == 13 && p.sub_slot[0] == 14 && p.devices[13].flag && p.devices[14].flag,
          "auto: A equips the usable Core and Board");
    check(p.devices.size() == before.first.size(), "auto: no copies added or removed");
    for (std::size_t i = 0; i < p.devices.size(); ++i) {
        auto expected = ItemDevice::unpack(before.first[i]);
        if (i == 13 || i == 14) expected.flag = true;
        check(p.devices[i].pack() == expected.pack(), "auto: no other item or flag changes");
    }
    const auto equipped = gear(p);
    press(b::z);
    check(tap.has("text STWINFONT29/font000: Already equipped.") && gear(p) == equipped,
          "auto: opening the same preview again reports no remaining upgrade");
    press(b::b, 120);
    folder(1, 1);
    check(gear(p) == equipped, "auto: the current setup survives a second preview");
    for (int i = 0; i < 6 && rig.window(); ++i) press(b::b, 90);
    check(!rig.window(), "auto: B leaves the status menu normally");
    return prints;
}
} // namespace

int main(int argc, char** argv) {
    try {
        const char* env = std::getenv("DW4_TEST_DATA");
        const std::filesystem::path data = argc > 1 && argv[1][0] ? argv[1] : env ? env : "";
        if (data.empty() || !std::filesystem::exists(data)) {
            std::cout << "pause_loadout: no game data, skipped\n";
            return 0;
        }
        // The text trace (log lines only; the checks read the menu texts).
        // DW4_L10N_MISSES: the shown texts without a translation (quick's
        // German run; a fresh file each run).
        std::error_code gone;
        std::filesystem::remove(misses_path(), gone);
        const std::string misses = misses_path().string();
#ifdef _WIN32
        _putenv_s("DW4_TRACE_TEXT", "1");
        _putenv_s("DW4_L10N_MISSES", misses.c_str());
#else
        setenv("DW4_TRACE_TEXT", "1", 1);
        setenv("DW4_L10N_MISSES", misses.c_str(), 1);
#endif
        const std::string only = argc > 2 ? argv[2] : "";
        if (only.empty() || only == "options") {
            const auto observed = status_options(data, true);
            check(observed == status_options(data, false), "options: same net fingerprints with and without a viewer");
            member_options(data);
#ifdef DW4_SOURCE_DIR
            check(observed == status_options(data, true, true), "options: same net fingerprints in English and German");
#endif
        }
        if (only.empty() || only == "cycle") cycle(data);
        if (only.empty() || only == "admin") admin_equipment(data);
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
        if (only.empty() || only == "auto") {
            for (bool online : {false, true}) {
                const auto english = auto_folder(data, online, false);
#ifdef DW4_SOURCE_DIR
                check(english == auto_folder(data, online, true), "auto: identical input and fingerprints in English and German");
#endif
            }
        }
        if (only.empty() || only == "quick") {
            const auto english = quick(data, false);
            const auto in_german = quick(data, true);
            check(english == in_german, "quick: the same pads in English and German: the same net fingerprints");
#ifdef DW4_SOURCE_DIR
            // DW4_L10N_MISSES (set below for the whole run): the German run
            // found a translation for the hint.
            std::ifstream misses(misses_path(), std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>(misses), std::istreambuf_iterator<char>()};
            check(text.find("{Y} Equip") == std::string::npos, "quick: DW4_L10N_MISSES has no line for the hint");
            std::cout << "  quick: DW4_L10N_MISSES " << std::count(text.begin(), text.end(), '\n') << " lines, none for the hint\n";
#endif
        }
        std::cout << "pause_loadout: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "pause_loadout FAILED: " << error.what() << '\n';
        return 1;
    }
}
