// Weapon fusion (FUSION_LOOTBOX design 3, 7.1): with the game data (argument
// 1 or DW4_TEST_DATA), offline, the engine headless, stagml12:
//  - steps: all 240 allowed records: the result is record + 1, the fee half
//    the next record's shop price, fusing never pays (the new weapon sells
//    for less than the fee plus one of the five), the fees 105..15,845, every
//    result needs more than skill 1;
//  - never listed: start, signature, unidentified and last-row weapons;
//  - the signature weapons' forms (src/game/achievements.hpp) against SOUBI;
//  - which five with 5, 6, 9 and 36 weapons; the best +N and the best Mods;
//  - the keeper: equipped with and without the skill, with four and with five
//    unequipped ones beside it; two and three equipped;
//  - the 0.2.5 weapon rule (GameSystem::folder_change_allowed) with and
//    without another skill-1 weapon; the current form without the skill;
//  - the warnings (lost +N / Mods, no form can hold it);
//  - the yes: bits one short, a plan that changed before the yes (neither
//    reports a fusion, port_events.hpp), the result at the keeper's place, chips stay in their pockets, an equipped
//    keeper in socket 1 recalculated; the system generator untouched;
//  - menu: the Appraisal Keeper's menu by pad (SUBWND GENERATE CNOS): the
//    menu's three lines, the list (the fee, the description), the five and
//    the question, yes: done; greyed lines refuse A; B back to the menu; a
//    lost +N: the warning, the cursor on No; a refusal's note; too few bits;
//    nothing to upgrade; Appraise an Item. still works; a 0.2.5 state
//    (classic_keeper) opens the old list at once;
//  - save (on request, argument 2 "save", argument 3 the file): the save of
//    the game's menu run (tools/menu/weapon_fusion.sh).
// Argument 2 names one section: rules, menu, save.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/random.hpp"
#include "dw4/engine/weapon_fusion.hpp"
#include "dw4/save_data.hpp"
#include "achievements.hpp" // (signature_form)

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
namespace b = dw4::pad_button;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void set_env(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str()); // (an empty value removes it)
#else
    if (value.empty()) unsetenv(name);
    else setenv(name, value.c_str(), 1);
#endif
}

std::filesystem::path scratch() {
    auto dir = std::filesystem::temp_directory_path() / "dw4_weapon_fusion_tests";
    std::filesystem::create_directories(dir / "cards" / "Card A");
    std::filesystem::create_directories(dir / "cards" / "Card B");
    return dir;
}

// Every engine log line since the last take (the engine keeps the last 400).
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
    GameSystem& sys() { return *engine->get<GameSystem>(); }
    GameSystem::PlayerSlot& p(int slot = 0) { return sys().players[std::size_t(slot)]; }
    DatabaseManager& db() { return *engine->get<DatabaseManager>(); }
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
    }
    void presses(std::uint32_t button, int n, int wait = 20) {
        for (int i = 0; i < n; ++i) press(button, wait);
    }
    bool window() { return engine->get<SubWindowManager>()->window_open(); }
    void close_all() {
        for (int i = 0; i < 12 && window(); ++i) press(b::b, 60);
        check(!window(), "the windows close");
    }
};

void start(Rig& rig, const std::filesystem::path& data, const std::string& stage) {
    rig.engine = std::make_unique<Engine>(data);
    auto& engine = *rig.engine;
    engine.set_card_root(scratch() / "cards");
    CardSetting none;
    none.mode = CardSetting::Mode::none;
    engine.set_card_setting(0, none);
    engine.set_card_setting(1, none);
    engine.cheats() = Cheats{};
    engine.cheats().fast_loading = true;
    engine.cheats().god = true;
    engine.set_port_events(false);
    auto& sys = rig.sys();
    sys.direct_start = true;
    sys.players[0].digimon = "p_agumon";
    sys.players[0].joined = true;
    for (std::size_t slot = 1; slot < sys.players.size(); ++slot) sys.players[slot].joined = false;
    sys.ninzu = 1;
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

int cell(Rig& rig, const char* table, int record, const char* column) { return rig.db().number(table, record, column).value_or(0); }

ItemDevice weapon(int record, int value = 0, int rank = 0) { return ItemDevice{0, record, false, rank, value}; }

// The folder `devices`; `sockets` the Power Socket's folder indices (-1
// empty), nothing else equipped; the current form's skills all `skill`, the
// other forms' at 1 (not reached).
void set_folder(Rig& rig, const std::vector<ItemDevice>& devices, std::vector<int> sockets, int skill) {
    auto& p = rig.p();
    p.devices = devices;
    for (auto& d : p.devices) d.flag = false;
    sockets.resize(3, -1);
    p.power_socket = sockets;
    p.power_pocket.assign(5, -1);
    p.main_slot.assign(1, -1);
    p.main_pocket.assign(5, -1);
    p.sub_slot.assign(1, -1);
    for (const int s : p.power_socket)
        if (s >= 0) p.devices[std::size_t(s)].flag = true;
    p.stats.skill.fill(skill);
    for (auto& row : p.base_skill) row.fill(1);
    rig.sys().recalc_player(*rig.engine, 0);
}

std::string five_of(const FusionPlan& plan) {
    std::string out;
    for (const int i : plan.five) out += (out.empty() ? "" : ",") + std::to_string(i);
    return "{" + out + "}";
}

void expect_five(const FusionPlan& plan, std::array<int, 5> five, int keeper, const std::string& what) {
    check(plan.five == five && plan.keeper == keeper,
          what + ": the five " + five_of(plan) + ", keeper " + std::to_string(plan.keeper));
}

// ---------------------------------------------------------------------------
// All 240 steps.
// ---------------------------------------------------------------------------
void steps(Rig& rig) {
    auto& engine = *rig.engine;
    int allowed = 0, min_fee = 1 << 30, max_fee = 0, closest = -(1 << 30);
    for (int r = 0; r < 280; ++r) {
        if (!fusion_record_allowed(r)) {
            check(fusion_fee(engine, r) == 0, "steps: no fee for a record that is not allowed");
            continue;
        }
        ++allowed;
        check(r < 250 && r % 25 != 24, "steps: only rows 0-249 below a line's last row");
        const int fee = fusion_fee(engine, r);
        check(fee == cell(rig, "weapon", r + 1, "HANBAI") / 2, "steps: the fee is half the next record's shop price");
        min_fee = std::min(min_fee, fee);
        max_fee = std::max(max_fee, fee);
        // Selling never pays, even if the other four were free.
        const int gain = cell(rig, "weapon", r + 1, "KAITORI") - cell(rig, "weapon", r, "KAITORI") - fee;
        check(gain < 0, "steps: record " + std::to_string(r) + " fused and sold pays " + std::to_string(gain));
        closest = std::max(closest, gain);
        // The result needs more than skill 1 (a form not reached yet never holds it).
        check(cell(rig, "weapon", r + 1, "SKILLPOINT") > 1, "steps: the result of " + std::to_string(r) + " needs a skill");
        check(cell(rig, "weapon", r + 1, "SKILL") == cell(rig, "weapon", r, "SKILL"), "steps: the same skill type in a line");
        check(!rig.db().text("weapon", r + 1, "NAME").empty(), "steps: the result has a name");
    }
    // The skill names of the port's texts: the start weapons' first words.
    for (int r = 266; r <= 275; ++r) {
        const std::string name = rig.db().text("weapon", r, "NAME");
        const std::string skill = weapon_skill_name(cell(rig, "weapon", r, "SKILL"));
        check(!skill.empty() && name.find(skill + " ") != std::string::npos, "steps: " + name + " is a " + skill + " weapon");
    }
    // The achievements' table of the signature weapons: each belongs to the one
    // form its record allows, and all 16 forms have one.
    std::uint32_t forms = 0;
    for (int r = 0; r <= 276; ++r) {
        const int form = dw4::game::signature_form(r);
        check((form >= 0) == (r >= 250 && r <= 265), "steps: records 250-265 are the signature weapons");
        if (form < 0) continue;
        check(cell(rig, "weapon", r, "SOUBI") == 1 << form, "steps: " + rig.db().text("weapon", r, "NAME") + " is form " + std::to_string(form) + "'s");
        check(cell(rig, "weapon", r, "SKILLPOINT") == 2500, "steps: a signature weapon needs skill 2,500");
        forms |= 1u << form;
    }
    check(forms == 0xFFFF, "steps: one signature weapon for each form");
    check(allowed == 240, "steps: 240 allowed records (" + std::to_string(allowed) + ")");
    check(min_fee == 105 && max_fee == 15845,
          "steps: fees " + std::to_string(min_fee) + ".." + std::to_string(max_fee) + " (design: 105..15,845)");
    std::cout << "  steps: 240 records, fees " << min_fee << ".." << max_fee << ", the closest to a profit " << closest << "\n";
}

// ---------------------------------------------------------------------------
// The rules on made-up folders. R = Kamikiri Maru alpha (75), T = a start
// weapon (SOUBI of every form, SKILLPOINT 0).
// ---------------------------------------------------------------------------
void rules(Rig& rig) {
    auto& engine = *rig.engine;
    auto& sys = rig.sys();
    auto& p = rig.p();
    const int R = 75;
    const int T = p.devices.empty() ? 266 : p.devices[0].record;
    check(T >= 266 && T <= 275, "rules: the start weapon T (" + std::to_string(T) + ")");
    const int need = cell(rig, "weapon", R + 1, "SKILLPOINT");
    const int fee = fusion_fee(engine, R);
    std::cout << "  rules: R " << R << " (" << rig.db().text("weapon", R, "NAME") << "), result needs skill " << need
              << ", fee " << fee << ", T " << T << "\n";
    auto plan = [&](int record = 75) { return fusion_plan(engine, 0, record); };
    p.bits = 100000;

    // Never listed: start, signature, unidentified, last-row weapons.
    set_folder(rig, {weapon(T), weapon(266), weapon(270), weapon(250), weapon(258), weapon(276), weapon(24), weapon(24),
                     weapon(24), weapon(24), weapon(24), weapon(249)},
               {0}, need);
    check(fusion_groups(engine, 0).empty(), "never: no group of start, signature, unidentified or last-row weapons");
    for (const int r : {24, 249, 250, 266, 276, -1})
        check(plan(r).refusal == FusionRefusal::not_allowed, "never: record " + std::to_string(r) + " is not allowed");

    // Groups: complete first, each part by record; the count with equipped ones.
    set_folder(rig, {weapon(T), weapon(3), weapon(R), weapon(R), weapon(3), weapon(R), weapon(R), weapon(R), weapon(100)},
               {0, 2}, need);
    const auto groups = fusion_groups(engine, 0);
    check(groups.size() == 3 && groups[0].record == R && groups[0].held == 5 && groups[0].fee == fee && groups[1].record == 3 &&
              groups[1].held == 2 && groups[2].record == 100 && groups[2].held == 1,
          "groups: R x5 first, then 3 x2 and 100 x1");
    check(plan(3).refusal == FusionRefusal::too_few, "groups: fewer than five");

    // Five plain ones: the first loose one keeps, the result plain.
    set_folder(rig, {weapon(T), weapon(R), weapon(R), weapon(R), weapon(R), weapon(R)}, {0}, need);
    auto a = plan();
    check(a.ok(), "five: allowed");
    expect_five(a, {1, 2, 3, 4, 5}, 1, "five");
    check(a.result.pack() == weapon(R + 1).pack() && a.fee == fee && !a.lost_bonus && !a.nobody_holds,
          "five: plain result, the fee, no warning");
    p.devices[1].favorite = true;
    check(plan().refusal == FusionRefusal::too_few && !fusion_apply(engine, 0, a) && p.devices.size() == 6,
          "favorite: a newly protected weapon invalidates an already displayed fusion");
    set_folder(rig, {weapon(R, 20), weapon(R), weapon(R), weapon(R), weapon(R), weapon(R), weapon(T)}, {0}, need);
    p.devices[0].favorite = true;
    a = plan();
    check(a.ok() && a.held == 5 && a.result.value == 0 && !a.result.flag &&
              std::find(a.five.begin(), a.five.end(), 0) == a.five.end(),
          "favorite: five loose weapons can fuse without using or replacing the protected socket");
    const auto protected_groups = fusion_groups(engine, 0);
    check(protected_groups.size() == 1 && protected_groups.front().held == 5,
          "favorite: fusion list counts only available weapons");
    // Six: the keeper the highest +N, the highest Mods joins, the rest later places first.
    set_folder(rig, {weapon(T), weapon(R), weapon(R, 3), weapon(R), weapon(R, 0, 1), weapon(R), weapon(R)}, {0}, need);
    a = plan();
    expect_five(a, {2, 3, 4, 5, 6}, 2, "six");
    check(a.ok() && a.result.value == 3 && a.result.rank == 1 && !a.lost_bonus, "six: +3 and Mods 1 kept, nothing lost");
    // Nine: the keeper +5 Mods 1 over +5; Mods 2 joins; the +N 5 not again; the rest the cheapest, later first.
    set_folder(rig, {weapon(T), weapon(R, 5), weapon(R, 2), weapon(R), weapon(R, 0, 2), weapon(R, 1), weapon(R), weapon(R, 5, 1),
                     weapon(R), weapon(R)},
               {0}, need);
    a = plan();
    expect_five(a, {4, 6, 7, 8, 9}, 7, "nine");
    check(a.ok() && a.result.value == 5 && a.result.rank == 2 && a.lost_bonus, "nine: +5 Mods 2, the Mods 1 lost");
    // Best +N and best Mods in two weapons: both kept.
    set_folder(rig, {weapon(T), weapon(R, 4), weapon(R, 0, 3), weapon(R), weapon(R), weapon(R)}, {0}, need);
    a = plan();
    expect_five(a, {1, 2, 3, 4, 5}, 1, "best");
    check(a.ok() && a.result.value == 4 && a.result.rank == 3 && !a.lost_bonus, "best: +4 and Mods 3 kept");
    // Two +2: one +2 is lost.
    set_folder(rig, {weapon(T), weapon(R, 2), weapon(R, 2), weapon(R), weapon(R), weapon(R)}, {0}, need);
    a = plan();
    check(a.ok() && a.result.value == 2 && a.lost_bonus, "lost: a second +2 is lost");
    // 36 (a full folder): +9 Mods 3 keeps; the others' +9 and Mods 3 are not needed; the plain ones from the end.
    {
        std::vector<ItemDevice> full{weapon(T)};
        for (int i = 1; i < 36; ++i) full.push_back(weapon(R, i == 10 || i == 30 ? 9 : 0, i == 20 || i == 30 ? 3 : 0));
        set_folder(rig, full, {0}, need);
        a = plan();
        check(a.held == 35, "36: 35 held");
        expect_five(a, {30, 32, 33, 34, 35}, 30, "36");
        check(a.ok() && a.result.value == 9 && a.result.rank == 3 && !a.lost_bonus, "36: +9 Mods 3, nothing lost");
    }

    // The keeper: equipped (socket 1) with the skill and four loose ones.
    set_folder(rig, {weapon(R), weapon(R), weapon(R), weapon(R), weapon(R), weapon(T)}, {0}, need);
    a = plan();
    expect_five(a, {0, 1, 2, 3, 4}, 0, "equipped");
    check(a.ok() && a.result.flag, "equipped: the socket-1 weapon keeps, the result equipped");
    // Equipped without the skill, four loose: refused (cannot hold).
    set_folder(rig, {weapon(R), weapon(R), weapon(R), weapon(R), weapon(R), weapon(T)}, {0}, need - 1);
    check(plan().refusal == FusionRefusal::cannot_hold, "equipped without the skill, four loose: cannot hold");
    // Equipped without the skill, five loose: the loose ones go, the equipped one stays.
    set_folder(rig, {weapon(R), weapon(R), weapon(R), weapon(R), weapon(R), weapon(R), weapon(T)}, {0}, need - 1);
    a = plan();
    expect_five(a, {1, 2, 3, 4, 5}, 1, "equipped without the skill, five loose");
    check(a.ok() && !a.result.flag && a.nobody_holds, "equipped without the skill: allowed, nobody can hold it (warning)");
    // Two equipped (sockets 1 and 2) with three loose: take the others out first.
    set_folder(rig, {weapon(R), weapon(R), weapon(R), weapon(R), weapon(R), weapon(T)}, {0, 1}, need);
    check(plan().refusal == FusionRefusal::unsocket, "two equipped, three loose: unsocket");
    // Socket 2 before socket 3 when socket 1 holds another weapon.
    set_folder(rig, {weapon(T), weapon(R), weapon(R), weapon(R), weapon(R), weapon(R), weapon(R)}, {0, 2, 1}, need);
    a = plan();
    expect_five(a, {2, 3, 4, 5, 6}, 2, "socket 2 first");
    check(a.ok() && a.result.flag, "socket 2 first: allowed");
    // Three equipped and four loose: socket 1 keeps, sockets 2 and 3 stay.
    set_folder(rig, {weapon(R), weapon(R), weapon(R), weapon(R), weapon(R), weapon(R), weapon(R), weapon(T)}, {0, 1, 2}, need);
    a = plan();
    expect_five(a, {0, 3, 4, 5, 6}, 0, "three equipped");
    check(a.ok(), "three equipped: allowed");

    // The 0.2.5 weapon rule: five R as the only skill-1 weapons (the forms
    // not reached yet would lose their last one), with T beside them allowed.
    set_folder(rig, {weapon(R), weapon(R), weapon(R), weapon(R), weapon(R)}, {}, need);
    check(plan().refusal == FusionRefusal::last_weapon, "rule: five R alone: a form would lose its last weapon");
    set_folder(rig, {weapon(R), weapon(R), weapon(R), weapon(R), weapon(R), weapon(T)}, {}, need);
    check(plan().ok(), "rule: with T beside them: allowed");
    // The current form without the skill and nothing else: no weapon it can equip after.
    set_folder(rig, {weapon(R), weapon(R), weapon(R), weapon(R), weapon(R)}, {}, 1);
    a = plan();
    check(a.refusal == FusionRefusal::last_weapon && a.nobody_holds, "rule: no skill, nothing else: refused");
    // The rule itself: one leaving = device_may_leave.
    set_folder(rig, {weapon(T), weapon(R)}, {}, need);
    const int leave0[1] = {0}, leave1[1] = {1};
    check(sys.folder_change_allowed(engine, 0, leave0, -1, ItemDevice{}) == sys.device_may_leave(engine, 0, 0) &&
              sys.folder_change_allowed(engine, 0, leave1, -1, ItemDevice{}) == sys.device_may_leave(engine, 0, 1),
          "rule: one leaving device as device_may_leave");
    check(sys.folder_change_allowed(engine, 0, {}, 0, weapon(276)) && sys.folder_change_allowed(engine, 0, {}, 1, weapon(276)),
          "rule: T or R changed into the unidentified weapon: the other covers every form");
    set_folder(rig, {weapon(T), ItemDevice{2, 0, false, 0, 0}}, {}, need);
    check(!sys.folder_change_allowed(engine, 0, {}, 0, weapon(276)) && sys.folder_change_allowed(engine, 0, {}, 1, weapon(276)),
          "rule: the only weapon changed into the unidentified one is refused, a board into a weapon is allowed");
    const int both[2] = {0, 1};
    check(!sys.folder_change_allowed(engine, 0, both, -1, ItemDevice{}), "rule: every weapon leaving is refused");

    // The yes: bits one short, then exactly the fee.
    set_folder(rig, {weapon(T), weapon(R), weapon(R, 2), weapon(R), weapon(R), weapon(R)}, {0}, need);
    p.bits = fee - 1;
    check(plan().refusal == FusionRefusal::bits, "yes: one bit short");
    p.bits = fee;
    a = plan();
    check(a.ok(), "yes: exactly the fee");
    // A plan that changed before the yes: nothing happens.
    p.devices[4].value = 7;
    const auto before = p.devices;
    engine.set_port_events(true); // (observe-only: what the achievements count)
    check(!fusion_apply(engine, 0, a) && p.devices.size() == before.size() && p.bits == fee, "yes: a changed plan does nothing");
    p.devices[4].value = 0;
    p.bits = fee - 1;
    check(!fusion_apply(engine, 0, a) && p.devices.size() == 6, "yes: too few bits at the yes does nothing");
    p.bits = fee;
    check(engine.take_port_events().empty(), "yes: a refused fusion reports nothing");
    const SystemRandom random_before = fight::generator();
    check(fusion_apply(engine, 0, a), "yes: done");
    const auto fused = engine.take_port_events();
    engine.set_port_events(false);
    check(fused.size() == 1 && fused[0].kind == PortEvent::Kind::weapon_fused && fused[0].slot == 0 && fused[0].value == R + 1 &&
              fused[0].extra == 2,
          "yes: one weapon_fused with the result's record and +N");
    check(p.devices.size() == 2 && p.devices[0].record == T && p.devices[1].pack() == weapon(R + 1, 2).pack() && p.bits == 0,
          "yes: T and the result +2, the fee paid");
    check(fight::generator() == random_before, "yes: the system generator untouched");

    // An equipped keeper in socket 1 with chips in its pockets: the chips stay.
    set_folder(rig, {weapon(R, 0, 2), weapon(R), ItemDevice{3, 0, false, 0, 0}, weapon(R), weapon(R), weapon(T), weapon(R),
                     ItemDevice{3, 1, false, 0, 0}},
               {0}, need);
    p.power_pocket = {2, 7, -1, -1, -1};
    p.devices[2].flag = p.devices[7].flag = true;
    sys.recalc_player(engine, 0);
    p.bits = 100000;
    const int strength_before = p.stats.tsuyosa;
    a = plan();
    expect_five(a, {0, 1, 3, 4, 6}, 0, "chips");
    check(fusion_apply(engine, 0, a), "chips: done");
    check(p.devices.size() == 4 && p.devices[0].record == R + 1 && p.devices[0].rank == 2 && p.devices[0].flag &&
              p.power_socket[0] == 0 && p.power_pocket[0] == 1 && p.power_pocket[1] == 3 && p.devices[1].type == 3 &&
              p.devices[3].type == 3 && p.devices[2].record == T,
          "chips: the result in socket 1, both chips still in its pockets (renumbered)");
    check(p.stats.tsuyosa == strength_before + cell(rig, "weapon", R + 1, "TSUYOSA") - cell(rig, "weapon", R, "TSUYOSA"),
          "chips: the player recalculated with the new weapon");
    check(p.weapons[0] == rig.db().text("weapon", R + 1, "MODEL"), "chips: the model in hand");
    std::cout << "  rules: done\n";
}


// ---------------------------------------------------------------------------
// The keeper's menu by pad (design 3.4): SUBWND GENERATE CNOS as the
// keeper's talk script sends it.
// ---------------------------------------------------------------------------
void open_keeper(Rig& rig) {
    Packet open;
    open.strings = {"CNOS"};
    open.ints = {0};
    rig.tap.lines.clear();
    rig.engine->messenger().send(*rig.engine, "SUBWND", std::nullopt, -1, "GENERATE", open);
    for (int i = 0; i < 150; ++i) rig.step();
    check(rig.window(), "CNOS opens");
}

// The texts of the trace since the last clear (DW4_TRACE_TEXT), for a failure.
std::string seen(Rig& rig) {
    std::string out;
    for (const auto& line : rig.tap.lines)
        if (line.find("text STWINFONT") != std::string::npos) out += "\n    " + line;
    return out;
}
void expect_text(Rig& rig, const std::string& text, const std::string& what) {
    check(rig.tap.has(text), what + ": \"" + text + "\" shown; the texts:" + seen(rig));
}

void menu(Rig& rig) {
    auto& engine = *rig.engine;
    auto& p = rig.p();
    const int R = 75, T = 266;
    const int need = cell(rig, "weapon", R + 1, "SKILLPOINT");
    const int fee = fusion_fee(engine, R);
    check(!engine.classic_keeper(), "menu: a live load has the keeper's new menu");

    // 1. The menu, the list, the five, yes: done; then the greyed lines and back.
    set_folder(rig, {weapon(T), weapon(R), weapon(R, 2), weapon(R), weapon(R), weapon(R), weapon(100)}, {0}, need);
    p.bits = 1000;
    open_keeper(rig);
    expect_text(rig, "Appraise an Item.", "menu");
    expect_text(rig, "Upgrade a Weapon.", "menu");
    expect_text(rig, "Buy a Loot Box.", "menu");
    rig.press(b::down, 20);
    rig.tap.lines.clear();
    rig.press(b::a, 90); // Upgrade a Weapon.
    expect_text(rig, "Upgrade a Weapon.", "list title");
    expect_text(rig, "Kamikiri Maru", "list");
    expect_text(rig, "  x5", "list");
    expect_text(rig, std::to_string(fee), "list: the fee");
    expect_text(rig, "Needs " + std::string(weapon_skill_name(cell(rig, "weapon", R + 1, "SKILL"))) + " Skill " + std::to_string(need) +
                         " (you: " + std::to_string(need) + ")",
                "list: the description");
    expect_text(rig, "Strength ", "list: the stats");
    rig.tap.lines.clear();
    rig.press(b::a, 60); // the five and the question
    expect_text(rig, "5 Kamikiri Maru ", "five: the question");
    expect_text(rig, "Fee: " + std::to_string(fee) + " BITS. This is final.", "five");
    expect_text(rig, "+2 (the best of the five).", "five");
    expect_text(rig, "Mods: 0", "five: the Mods on the right");
    check(!rig.tap.has("are lost."), "five: no warning for plain ones beside one +2");
    rig.tap.lines.clear();
    rig.press(b::a, 60); // the choice
    expect_text(rig, "Yes, upgrade it.", "five: the choice");
    rig.tap.lines.clear();
    rig.press(b::a, 90); // yes (the cursor starts on it)
    expect_text(rig, " is yours.", "done");
    check(p.devices.size() == 3 && p.devices[1].pack() == weapon(R + 1, 2).pack() && p.bits == 1000 - fee,
          "done: Kamikiri Maru beta +2, the fee paid");
    rig.press(b::a, 60); // the note
    // The list again: beta x1 and the other record x1, both greyed: A does nothing.
    rig.tap.lines.clear();
    rig.press(b::a, 60);
    check(p.devices.size() == 3 && !rig.tap.has("This is final."), "greyed: A does nothing");
    rig.tap.lines.clear();
    rig.press(b::b, 60); // the list closes: the menu again
    expect_text(rig, "Appraise an Item.", "back: the menu");
    rig.close_all();

    // 2. A +N lost: the warning, the cursor on No: A changes nothing.
    set_folder(rig, {weapon(T), weapon(R, 2), weapon(R, 2), weapon(R), weapon(R), weapon(R)}, {0}, need);
    p.bits = 1000;
    open_keeper(rig);
    rig.press(b::down, 20);
    rig.press(b::a, 90);
    rig.tap.lines.clear();
    rig.press(b::a, 60);
    expect_text(rig, "The +N and Mods of the others are lost.", "lost");
    rig.press(b::a, 60); // the choice
    rig.press(b::a, 90); // No (the cursor starts on it)
    check(p.devices.size() == 6 && p.bits == 1000, "lost: the cursor on No, nothing changed");
    rig.tap.lines.clear();
    rig.press(b::a, 60); // the same line again: B on the question is no too
    rig.press(b::b, 90);
    check(p.devices.size() == 6 && p.bits == 1000 && rig.window(), "lost: B on the question, nothing changed");
    rig.close_all();

    // 3. A refusal: two equipped, three loose.
    set_folder(rig, {weapon(R), weapon(R), weapon(R), weapon(R), weapon(R), weapon(T)}, {0, 1}, need);
    open_keeper(rig);
    rig.press(b::down, 20);
    rig.press(b::a, 90);
    rig.tap.lines.clear();
    rig.press(b::a, 60);
    expect_text(rig, "Take the others out of their", "unsocket");
    rig.press(b::a, 60);
    check(p.devices.size() == 6, "unsocket: nothing changed");
    rig.close_all();

    // 4. Not enough bits: the game's own note.
    set_folder(rig, {weapon(T), weapon(R), weapon(R), weapon(R), weapon(R), weapon(R)}, {0}, need);
    p.bits = fee - 1;
    open_keeper(rig);
    rig.press(b::down, 20);
    rig.press(b::a, 90);
    rig.tap.lines.clear();
    rig.press(b::a, 60);
    check(!rig.tap.has("This is final.") && p.devices.size() == 6, "bits: refused" + seen(rig));
    rig.press(b::a, 60);
    rig.close_all();

    // 5. Nothing to upgrade: the note, then the menu.
    set_folder(rig, {weapon(T)}, {0}, need);
    open_keeper(rig);
    rig.press(b::down, 20);
    rig.tap.lines.clear();
    rig.press(b::a, 90);
    expect_text(rig, "Bring me five weapons with the same", "empty");
    rig.tap.lines.clear();
    rig.press(b::a, 60);
    expect_text(rig, "Appraise an Item.", "empty: back to the menu");
    rig.close_all();

    // 6. Appraise an Item. still works: the unknown weapon for 300 bits.
    set_folder(rig, {weapon(T), weapon(276)}, {0}, need);
    p.bits = 1000;
    open_keeper(rig);
    rig.press(b::a, 90); // Appraise an Item.
    rig.press(b::down, 20);
    rig.press(b::a, 60); // the unknown weapon
    rig.press(b::a, 60); // the note
    rig.press(b::a, 90); // yes
    check(p.bits == 700 && p.devices[1].record != 276, "appraise: identified for 300 bits");
    rig.close_all();
    std::cout << "  menu: done\n";

    // 7. A save state of 0.2.5 (D14): the old list at once, no menu.
    auto snap = *engine.stage_snapshot();
    snap.classic_keeper = true;
    engine.restore(snap);
    for (int i = 0; i < 600; ++i) rig.step();
    check(engine.classic_keeper(), "classic: the restored state keeps the old list");
    set_folder(rig, {weapon(T), weapon(276)}, {0}, need);
    p.bits = 1000;
    open_keeper(rig);
    check(!rig.tap.has("Appraise an Item."), "classic: no menu" + seen(rig));
    rig.press(b::down, 20);
    rig.press(b::a, 60);
    rig.press(b::a, 60);
    rig.press(b::a, 90);
    check(p.bits == 700 && p.devices[1].record != 276, "classic: identified at once");
    rig.close_all();
    std::cout << "  menu: the old list of a 0.2.5 state\n";
}

// ---------------------------------------------------------------------------
// The save of the game's menu run (tools/menu/weapon_fusion.sh): Agumon with
// T in socket 1, five R (one +2), five of the record with the longest names
// (the widest texts; its result needs more skill than 30), one other weapon,
// 5,000 bits, every skill 30; written with the port's save writer.
// ---------------------------------------------------------------------------
void run_save(Rig& rig, const std::filesystem::path& path) {
    auto& db = rig.db();
    const int R = 75, T = 266;
    int L = -1;
    std::size_t widest = 0;
    for (int r = 0; r < 250; ++r)
        if (fusion_record_allowed(r) && r != R) {
            const auto width = db.text("weapon", r, "NAME").size() + db.text("weapon", r + 1, "NAME").size();
            if (width > widest) widest = width, L = r;
        }
    check(L >= 0, "save: the record with the longest names");
    std::vector<ItemDevice> folder{weapon(T), weapon(R), weapon(R, 2), weapon(R), weapon(R), weapon(R)};
    for (int i = 0; i < 5; ++i) folder.push_back(weapon(L));
    folder.push_back(weapon(100));
    set_folder(rig, folder, {0}, cell(rig, "weapon", R + 1, "SKILLPOINT"));
    rig.p().bits = 5000;
    std::vector<dw4::save::Record> records{rig.sys().make_record(*rig.engine, 0)};
    const auto file = dw4::save::write_file(std::vector<std::uint8_t>(dw4::save::kHeaderSize, 0), records);
    const auto head = dw4::save::encode_gci_entry(dw4::save::GciEntry{});
    std::vector<std::uint8_t> gci(head.begin(), head.end());
    gci.insert(gci.end(), file.begin(), file.end());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(gci.data()), std::streamsize(gci.size()));
    check(bool(out), "save: written to " + path.string());
    std::cout << "  save: R " << R << " x5 (one +2), L " << L << " x5 (" << db.text("weapon", L, "NAME").size() << " + "
              << db.text("weapon", L + 1, "NAME").size() << " bytes of names), 100 x1, 5000 bits\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        const char* env = std::getenv("DW4_TEST_DATA");
        const std::filesystem::path data = argc > 1 && argv[1][0] ? argv[1] : env ? env : "";
        if (data.empty() || !std::filesystem::exists(data)) {
            std::cout << "weapon_fusion: no game data, skipped\n";
            return 0;
        }
        set_env("DW4_TRACE_TEXT", "1");
        set_env("DW4_CARD_RECORD", "");
        const std::string only = argc > 2 ? argv[2] : "";
        Rig rig;
        start(rig, data, "stagml12");
        if (only.empty() || only == "rules") {
            steps(rig);
            rules(rig);
        }
        if (only.empty() || only == "menu") menu(rig);
        if (only == "save") run_save(rig, argc > 3 ? std::filesystem::path(argv[3]) : scratch() / "fusion_run.gci");
        std::cout << "weapon_fusion: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "weapon_fusion FAILED: " << error.what() << '\n';
        return 1;
    }
}
