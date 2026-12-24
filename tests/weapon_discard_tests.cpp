// The start weapons' sale and discard (docs/ROUND_WEAPON_NOTES.md): with the
// game data (argument 1 or DW4_TEST_DATA), offline, the engine headless,
// scripted pads:
//  - facts: the weapons the original never breaks (ISHAKAI 0), their prices,
//    forms and skills, and every form's start weapons (INI_WEAPON1-3),
//    printed for the notes;
//  - rule: GameSystem::device_may_leave on made-up folders: the only weapon
//    the form can equip is refused; with a second one it is allowed; a second
//    weapon the form cannot equip (another form's SOUBI, a SKILLPOINT above
//    the skill, the unidentified record) does not count; an equipped weapon
//    counts (it stays); boards, accessories and chips always leave; every
//    form keeps a weapon it could use (the forms not reached yet have 1 in
//    every skill, the others their kept skills), checked against the rule's
//    purpose on 400 made-up folders with made-up skills;
//  - folder: START > Folder > Device Folder > Break: a start weapon broken
//    while the socket-1 weapon stays; an equipped one refused with call 144;
//    the only weapon the form can equip refused with call 145 while a weapon
//    the form cannot equip and a board break; with a trained weapon in socket
//    1 the last start weapon refused with call 145 (the forms at skill 1 need
//    it) and every form stays open in the Digi-Lab; the same pads twice give
//    the same net fingerprints;
//  - give: Give of a weapon to a second player while another stays; the
//    only weapon the form can equip refused with call 147;
//  - shop: stagml12's weapon shop (WPU) > Sell > Devices: the equipped start
//    weapon greyed, an unequipped one sold at its price, the only weapon the
//    form can equip greyed while another weapon sells;
//  - bank: BANK > Deposit > Devices: an unequipped start weapon deposited,
//    the only weapon the form can equip greyed;
//  - save: a folder without a start weapon written with the port's save
//    writer (make_record, save::write_file, a GCI entry) and loaded back by a
//    new engine through DW4_CARD_RECORD; then the save of the game's scripted
//    menu run (tools/menu/weapon_discard.sh), written to argument 3 when
//    given (argument 2 names one section: rule, folder, give, shop, save);
//  - "card GCI" (on request only) lists a card's Device Folders.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/save_data.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <span>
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

void set_env(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str()); // (an empty value removes it)
#else
    if (value.empty()) unsetenv(name);
    else setenv(name, value.c_str(), 1);
#endif
}

std::filesystem::path scratch() {
    auto dir = std::filesystem::temp_directory_path() / "dw4_weapon_discard_tests";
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
    std::vector<std::uint64_t> prints; // the net fingerprint after every press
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
        prints.push_back(engine->net_fingerprint());
    }
    void presses(std::uint32_t button, int n, int wait = 20) {
        for (int i = 0; i < n; ++i) press(button, wait);
    }
    bool window() { return engine->get<SubWindowManager>()->window_open(); }
    void close_all() {
        for (int i = 0; i < 10 && window(); ++i) press(dw4::pad_button::b, 60);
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

// 803B08F8's sale price (KAITORI + 25 per value point + the rank bonus).
int sell_price(Rig& rig, const ItemDevice& d) {
    static const int sell_rank[6] = {0, 250, 750, 3000, 6000, 12000};
    static const char* tables[4] = {"weapon", "armor1", "armor2", "abChip"};
    int price = cell(rig, tables[std::clamp(d.type, 0, 3)], d.record, "KAITORI");
    if (d.type == 2) price += 25 * d.value;
    else if (d.type <= 1) price += 25 * d.value + sell_rank[std::clamp(d.rank, 0, 5)];
    return price;
}

// Test records for Agumon at level 1 (every skill 1): X a weapon every form
// can equip at skill 1 (transferable, sold for 1 bit or more), U a weapon of
// another form only (the 16 form weapons 250-265 are the only ones without
// every form's SOUBI bit; they sell for 0), S a weapon of every form whose
// SKILLPOINT is above its skill (sold for 1 bit or more), a board.
struct Picks {
    int x = -1, u = -1, s = -1, board = -1;
};
Picks pick(Rig& rig) {
    auto& db = rig.db();
    auto& p = rig.p();
    const int species = p.stats.species;
    Picks out;
    for (int r = 1; r < db.rows("weapon"); ++r) {
        if (r == 276 || db.text("weapon", r, "MODEL").empty() || cell(rig, "weapon", r, "ISHAKAI") == 0) continue;
        const auto soubi = std::uint32_t(cell(rig, "weapon", r, "SOUBI"));
        const int skill = cell(rig, "weapon", r, "SKILL");
        const int need = cell(rig, "weapon", r, "SKILLPOINT");
        const bool fits = (soubi & (1u << species)) != 0;
        const int level = skill >= 0 && skill < int(p.stats.skill.size()) ? p.stats.skill[std::size_t(skill)] : 0;
        const bool price = cell(rig, "weapon", r, "KAITORI") >= 1;
        if (out.x < 0 && fits && (soubi & 0xFFFFu) == 0xFFFFu && need <= 1 && level >= need && price &&
            cell(rig, "weapon", r, "ISJYOUDO") != 0)
            out.x = r;
        if (out.u < 0 && !fits) out.u = r;
        if (out.s < 0 && fits && (soubi & 0xFFFFu) == 0xFFFFu && level < need && price) out.s = r;
    }
    for (int r = 0; r < db.rows("armor1") && out.board < 0; ++r)
        if (r != 31 && !db.text("armor1", r, "NAME").empty() && cell(rig, "armor1", r, "LVPOINT") <= p.stats.level) out.board = r;
    check(out.x > 0 && out.u > 0 && out.s > 0 && out.board >= 0,
          "test records (X " + std::to_string(out.x) + ", U " + std::to_string(out.u) + ", S " + std::to_string(out.s) + ", board " +
              std::to_string(out.board) + ")");
    return out;
}

// The folder `devices` with socket 1 on `socket1` (-1: every socket empty)
// and nothing else equipped.
void set_folder(Rig& rig, const std::vector<ItemDevice>& devices, int socket1, int slot = 0) {
    auto& p = rig.p(slot);
    p.devices = devices;
    for (auto& d : p.devices) d.flag = false;
    p.power_socket.assign(3, -1);
    p.power_pocket.assign(5, -1);
    p.main_slot.assign(1, -1);
    p.main_pocket.assign(5, -1);
    p.sub_slot.assign(1, -1);
    if (socket1 >= 0) {
        p.power_socket[0] = socket1;
        p.devices[std::size_t(socket1)].flag = true;
    }
    rig.sys().recalc_player(*rig.engine, slot);
}

ItemDevice weapon(int record) { return ItemDevice{0, record, false, 0, 0}; }

// ---------------------------------------------------------------------------
// Facts for the notes.
// ---------------------------------------------------------------------------
void facts(Rig& rig) {
    auto& db = rig.db();
    std::cout << "  facts: weapons with ISHAKAI 0 (record name KAITORI HANBAI SOUBI SKILL SKILLPOINT ISJYOUDO MODEL):\n";
    int unbreakable = 0;
    std::uint32_t all_forms = 0;
    for (int f = 0; f < 16; ++f) all_forms |= 1u << f;
    bool every_form = true, priceless = true;
    for (int r = 0; r < db.rows("weapon"); ++r) {
        if (db.text("weapon", r, "MODEL").empty() || cell(rig, "weapon", r, "ISHAKAI") != 0) continue;
        ++unbreakable;
        const auto soubi = std::uint32_t(cell(rig, "weapon", r, "SOUBI"));
        every_form = every_form && (soubi & all_forms) == all_forms;
        priceless = priceless && cell(rig, "weapon", r, "KAITORI") == 0;
        char line[256];
        std::snprintf(line, sizeof line, "    %d %s %d %d %08X %d %d %d %s\n", r, db.text("weapon", r, "NAME").c_str(),
                      cell(rig, "weapon", r, "KAITORI"), cell(rig, "weapon", r, "HANBAI"), unsigned(soubi), cell(rig, "weapon", r, "SKILL"),
                      cell(rig, "weapon", r, "SKILLPOINT"), cell(rig, "weapon", r, "ISJYOUDO"), db.text("weapon", r, "MODEL").c_str());
        std::cout << line;
    }
    std::cout << "  facts: " << unbreakable << " of them; every form's SOUBI bit: " << (every_form ? "yes" : "no")
              << "; KAITORI 0 for all: " << (priceless ? "yes" : "no") << '\n';
    // The server refuses exactly these weapons in website trades (TradeRules.FirstBoundWeapon).
    bool bound = db.rows("weapon") == 277;
    for (int r = 0; r < db.rows("weapon"); ++r) bound = bound && (cell(rig, "weapon", r, "ISJYOUDO") == 0) == (r >= 250);
    check(bound, "the weapons that are not transferable are records 250 to 276");
    std::cout << "  facts: the forms' start weapons (shinka row MODEL_NAME NAME INI_WEAPON1-3):\n";
    for (int f = 0; f < 16 && f < db.rows("shinka"); ++f)
        std::cout << "    " << f << ' ' << db.text("shinka", f, "MODEL_NAME") << ' ' << db.text("shinka", f, "NAME") << ' '
                  << cell(rig, "shinka", f, "INI_WEAPON1") << ' ' << cell(rig, "shinka", f, "INI_WEAPON2") << ' '
                  << cell(rig, "shinka", f, "INI_WEAPON3") << '\n';
    std::printf("  facts: the unidentified weapon 276: SOUBI %08X SKILL %d SKILLPOINT %d\n", unsigned(cell(rig, "weapon", 276, "SOUBI")),
                cell(rig, "weapon", 276, "SKILL"), cell(rig, "weapon", 276, "SKILLPOINT"));
    // The weapons a form not reached yet (every skill 1) can wield.
    std::cout << "  facts: weapons with SKILLPOINT 1 or less (record name SOUBI SKILL SKILLPOINT HANBAI KAITORI ISHAKAI):\n";
    for (int r = 0; r < db.rows("weapon"); ++r) {
        if (r == 276 || db.text("weapon", r, "MODEL").empty() || cell(rig, "weapon", r, "SKILLPOINT") > 1) continue;
        std::printf("    %d %s %08X %d %d %d %d %d\n", r, db.text("weapon", r, "NAME").c_str(), unsigned(cell(rig, "weapon", r, "SOUBI")),
                    cell(rig, "weapon", r, "SKILL"), cell(rig, "weapon", r, "SKILLPOINT"), cell(rig, "weapon", r, "HANBAI"),
                    cell(rig, "weapon", r, "KAITORI"), cell(rig, "weapon", r, "ISHAKAI"));
    }
    // SOUBI (the forms) and SKILLPOINT over every identified weapon.
    std::map<std::uint32_t, int> soubi_counts;
    std::map<int, int> need_counts;
    for (int r = 0; r < db.rows("weapon"); ++r) {
        if (r == 276 || db.text("weapon", r, "MODEL").empty()) continue;
        ++soubi_counts[std::uint32_t(cell(rig, "weapon", r, "SOUBI"))];
        ++need_counts[cell(rig, "weapon", r, "SKILLPOINT")];
    }
    std::cout << "  facts: SOUBI values (count):";
    for (const auto& [soubi, n] : soubi_counts) std::printf(" %08X (%d)", unsigned(soubi), n);
    std::cout << "\n  facts: weapons of one form only (record:form):";
    for (int r = 0; r < db.rows("weapon"); ++r) {
        const auto soubi = std::uint32_t(cell(rig, "weapon", r, "SOUBI"));
        if (r == 276 || db.text("weapon", r, "MODEL").empty() || soubi == 0 || (soubi & (soubi - 1)) != 0) continue;
        int form = 0;
        while (!(soubi & (1u << form))) ++form;
        std::cout << ' ' << r << ':' << form;
    }
    std::cout << "\n  facts: SKILLPOINT values (count):";
    for (const auto& [need, n] : need_counts) std::cout << ' ' << need << " (" << n << ')';
    std::cout << '\n';
    // The other worthless weapons (a sale price below 1 at value 0, rank 0).
    std::cout << "  facts: other weapons with KAITORI 0:";
    for (int r = 0; r < db.rows("weapon"); ++r)
        if (!db.text("weapon", r, "MODEL").empty() && cell(rig, "weapon", r, "ISHAKAI") != 0 && cell(rig, "weapon", r, "KAITORI") == 0)
            std::cout << ' ' << r;
    std::cout << '\n';
}

// ---------------------------------------------------------------------------
// The rule.
// ---------------------------------------------------------------------------
void rule(const std::filesystem::path& data) {
    Rig rig;
    start(rig, data, "dng101b1");
    auto& engine = *rig.engine;
    auto& sys = rig.sys();
    auto& db = rig.db();
    auto& p = rig.p();
    check(p.devices.size() == 3 && p.power_socket == std::vector<int>({0, 1, 2}), "the start weapons in sockets 1-3");
    for (const auto& d : p.devices)
        check(d.type == 0 && cell(rig, "weapon", d.record, "ISHAKAI") == 0, "Agumon's start weapons are ISHAKAI 0 weapons");
    facts(rig);
    const int t = p.devices[0].record, t2 = p.devices[1].record;
    const auto picks = pick(rig);
    auto may = [&](int index) { return sys.device_may_leave(engine, 0, index); };
    auto can = [&](int index) { return sys.weapon_equippable(engine, 0, index); };

    // 1. The only weapon the form can equip.
    set_folder(rig, {weapon(t)}, -1);
    check(can(0) && !may(0), "rule: the only weapon is refused");
    set_folder(rig, {weapon(t)}, 0);
    check(!may(0), "rule: the only weapon in socket 1 is refused as well");
    // 2. A second weapon the form can equip.
    set_folder(rig, {weapon(t), weapon(picks.x)}, -1);
    check(may(0) && may(1), "rule: with a second equippable weapon either may leave");
    const auto plain = p.devices[1].pack();
    p.devices[1].favorite = true;
    check(!may(1) && may(0) && sys.device_may_leave(engine, 0, 1, true), "favorite: allow deposits only");
    check(p.devices[1].pack() == (plain | 0x800u) && ItemDevice::unpack(plain | 0x800u).favorite &&
              ItemDevice::unpack(plain).pack() == plain && !ItemDevice::unpack(plain).favorite,
          "favorite: bit 11 round trips and old devices retain their bytes");
    set_folder(rig, {weapon(t), weapon(t2)}, -1);
    check(may(0) && may(1), "rule: two start weapons: either may leave");
    // 3. A second weapon the form cannot equip does not count.
    set_folder(rig, {weapon(t), weapon(picks.u)}, -1);
    check(!can(1) && !may(0) && may(1), "rule: another form's weapon does not count (it may leave itself)");
    set_folder(rig, {weapon(t), weapon(picks.s)}, -1);
    check(!can(1) && !may(0) && may(1), "rule: a weapon above the skill does not count");
    set_folder(rig, {weapon(t), weapon(276)}, -1);
    check(!can(1) && !may(0) && may(1), "rule: the unidentified weapon does not count");
    // 4. The equipped weapon counts: it stays.
    set_folder(rig, {weapon(picks.x), weapon(t)}, 0);
    check(may(1), "rule: the socket-1 weapon counts for an unequipped start weapon");
    check(may(0), "rule: an equipped weapon may leave by the rule (the menus keep the original's refusal)");
    // 5. Boards, accessories and chips always leave, even without any weapon.
    set_folder(rig, {ItemDevice{1, picks.board, false, 0, 0}, ItemDevice{2, 0, false, 0, 0}, ItemDevice{3, 0, false, 0, 0}}, -1);
    check(may(0) && may(1) && may(2), "rule: non-weapons are unaffected");
    for (auto& d : p.devices) d.favorite = true;
    check(!may(0) && !may(1) && !may(2), "favorite: protect both armors and chips from sale, giving and discard");
    set_folder(rig, {weapon(t), ItemDevice{1, picks.board, false, 0, 0}}, -1);
    check(may(1) && !may(0), "rule: a board leaves beside the only weapon, the weapon does not");
    check(!may(-1) && !may(5), "rule: no device, no leave");
    // 6. The current form's skills: S counts for it once its skill reaches
    // SKILLPOINT (part 1 of the rule), but the forms at skill 1 still need
    // T (part 2, the review of 11.12: a form not reached yet has 1 in every
    // skill, and the Digi-Lab opens a form only with a weapon it can use).
    const int species = p.stats.species;
    const int skill = cell(rig, "weapon", picks.s, "SKILL");
    const int need = cell(rig, "weapon", picks.s, "SKILLPOINT");
    const auto skills_before = p.stats.skill;
    const auto base_before = p.base_skill;
    auto usable_everywhere = [&] {
        for (int f = 0; f < 16; ++f)
            if (!sys.weapon_usable(engine, 0, f)) return false;
        return true;
    };
    const int other = species == 4 ? 5 : 4; // (a form with the SOUBI bit of S and T)
    set_folder(rig, {weapon(picks.s), weapon(t)}, 0);
    p.stats.skill[std::size_t(skill)] = need;
    check(can(0) && can(1), "rule: S equippable once the skill reaches its SKILLPOINT");
    check(!may(1), "rule: T stays while S fits the current form only (the other forms have skill 1)");
    check(sys.weapon_usable(engine, 0, species, 1) && sys.weapon_usable(engine, 0, other) && !sys.weapon_usable(engine, 0, other, 1),
          "rule: weapon_usable's except leaves T out (the current form keeps S, another form has none)");
    for (int f = 0; f < 16; ++f)
        if (f != species) p.base_skill[std::size_t(f)][std::size_t(skill)] = need;
    check(may(1), "rule: every form's kept skill at S's SKILLPOINT: S covers them, T may leave");
    p.base_skill[std::size_t(other)][std::size_t(skill)] = 1;
    check(!may(1), "rule: one form back at skill 1 (as a form not reached yet): T stays");
    p.base_skill = base_before;
    // X fits every form at skill 1: T may leave beside it, and X beside T.
    set_folder(rig, {weapon(picks.s), weapon(t), weapon(picks.x)}, 0);
    p.stats.skill[std::size_t(skill)] = need;
    check(may(1) && may(2) && usable_everywhere(), "rule: X or T may leave while the other stays");
    // U, a weapon of one form only: T stays for the other forms, U goes.
    set_folder(rig, {weapon(picks.s), weapon(t), weapon(picks.u)}, 0);
    p.stats.skill[std::size_t(skill)] = need;
    check(!may(1) && may(2), "rule: U (one form) does not stand in for T");
    p.stats.skill = skills_before;

    // 7. The rule against its purpose on made-up folders and skills (a fixed
    // seed): a weapon may leave exactly when, with it gone, the current form
    // still has a weapon it can equip and no form lost its last usable one.
    std::vector<int> records;
    for (int r = 0; r < db.rows("weapon"); ++r)
        if (!db.text("weapon", r, "MODEL").empty()) records.push_back(r);
    std::map<int, int> needs;
    for (const int r : records) ++needs[cell(rig, "weapon", r, "SKILLPOINT")];
    std::vector<int> levels{1};
    for (const auto& [n, count] : needs)
        if (n > 1) levels.push_back(n);
    std::uint32_t seed = 0x20261211u;
    auto next = [&](int n) {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return int(seed % std::uint32_t(n));
    };
    int allowed = 0, refused = 0;
    for (int round = 0; round < 400; ++round) {
        std::vector<ItemDevice> folder;
        const int n = 1 + next(6);
        for (int i = 0; i < n; ++i) folder.push_back(weapon(records[std::size_t(next(int(records.size())))]));
        if (next(3) == 0) folder.push_back(ItemDevice{1, picks.board, false, 0, 0});
        set_folder(rig, folder, next(2) ? next(n) : -1);
        for (auto& level : p.stats.skill) level = levels[std::size_t(next(int(levels.size())))];
        for (int f = 0; f < 16; ++f)
            for (auto& level : p.base_skill[std::size_t(f)]) level = next(2) ? 1 : levels[std::size_t(next(int(levels.size())))];
        const auto full = p.devices;
        std::array<bool, 16> open{};
        for (int f = 0; f < 16; ++f) open[std::size_t(f)] = sys.weapon_usable(engine, 0, f);
        for (int i = 0; i < int(full.size()); ++i) {
            const bool rule_says = may(i);
            p.devices = full;
            p.devices.erase(p.devices.begin() + i);
            bool purpose = true;
            if (full[std::size_t(i)].type == 0) {
                bool equippable = false;
                for (int j = 0; j < int(p.devices.size()); ++j) equippable = equippable || can(j);
                purpose = equippable;
                for (int f = 0; f < 16; ++f)
                    if (open[std::size_t(f)] && !sys.weapon_usable(engine, 0, f)) purpose = false;
            }
            p.devices = full;
            check(rule_says == purpose, "rule: folder " + std::to_string(round) + " line " + std::to_string(i) + ": the rule " +
                                            (rule_says ? "lets it go" : "keeps it") + ", its purpose disagrees");
            (rule_says ? allowed : refused)++;
        }
    }
    p.stats.skill = skills_before;
    p.base_skill = base_before;
    std::cout << "  rule: start weapons " << t << " / " << t2 << ", X " << picks.x << ", U " << picks.u << ", S " << picks.s << " (skill " << skill
              << " needs " << need << "); 400 made-up folders: " << allowed << " lines may leave, " << refused << " stay\n";
}

namespace b = dw4::pad_button;

// START > Folder > Device Folder: the list's cursor on line 0.
void open_device_folder(Rig& rig) {
    rig.press(b::start, 120);
    check(rig.window(), "START opens the status window");
    rig.press(b::down, 20);
    rig.press(b::a, 60); // Folder
    rig.press(b::a, 90); // Device Folder
}

// From the Device Folder list's line 0: line `line` > Break, the answers.
void break_line(Rig& rig, int line) {
    rig.presses(b::down, line);
    rig.press(b::a, 40); // the device menu: Break / Sort / Give
    rig.tap.lines.clear();
    rig.press(b::a, 60); // Break
}

// ---------------------------------------------------------------------------
// The Device Folder's Break; returns the net fingerprints.
// ---------------------------------------------------------------------------
std::vector<std::uint64_t> folder(const std::filesystem::path& data, bool report) {
    Rig rig;
    start(rig, data, "dng101b1");
    auto& p = rig.p();
    const int t1 = p.devices[0].record, t2 = p.devices[1].record, t3 = p.devices[2].record;
    const auto picks = pick(rig);

    set_folder(rig, {weapon(t1), weapon(t2), weapon(t3)}, 0);
    p.devices[1].favorite = true;
    open_device_folder(rig);
    break_line(rig, 1);
    check(rig.tap.has("This Item cannot be damaged.") && !rig.tap.has("Break Item?"),
          "folder: a marked spare cannot be broken");
    rig.press(b::a, 60);
    check(p.devices.size() == 3 && p.devices[1].favorite, "folder: the marked spare stays");
    rig.close_all();

    // 1. Socket 1 keeps T1; T2 and T3 unequipped, U and a board.
    set_folder(rig, {weapon(t1), weapon(t2), weapon(t3), weapon(picks.u), ItemDevice{1, picks.board, false, 0, 0}}, 0);
    open_device_folder(rig);
    break_line(rig, 1);
    check(rig.tap.has("Break Item?"), "folder: T2 (a start weapon) asks \"Break Item?\" (call 78)");
    check(!rig.tap.has("cannot be damaged"), "folder: no \"This Item cannot be damaged.\" for T2");
    rig.press(b::a, 40);
    check(rig.tap.has("Yes break this Item."), "folder: the yes / no of call 79");
    rig.press(b::a, 90); // yes
    check(p.devices.size() == 4 && p.devices[1].record == t3 && p.power_socket[0] == 0 && p.devices[0].flag,
          "folder: T2 broken, T1 stays in socket 1");
    rig.close_all();

    // 2. The equipped T1: the original's "Equipped Item cannot be damaged.".
    open_device_folder(rig);
    break_line(rig, 0);
    check(rig.tap.has("Equipped Item cannot be damaged."), "folder: the equipped weapon is refused with call 144");
    rig.press(b::a, 60);
    check(p.devices.size() == 4 && p.devices[0].record == t1, "folder: T1 stays");
    rig.close_all();

    // 3. Every socket empty (a made-up folder): T1 is the only weapon the form
    // can equip; S (SKILLPOINT above the skill) and U do not count.
    set_folder(rig, {weapon(t1), weapon(picks.s), weapon(picks.u), ItemDevice{1, picks.board, false, 0, 0}}, -1);
    open_device_folder(rig);
    break_line(rig, 0);
    check(rig.tap.has("This Item cannot be damaged.") && !rig.tap.has("Break Item?"),
          "folder: the only weapon the form can equip is refused with call 145");
    rig.press(b::a, 60);
    check(p.devices.size() == 4 && p.devices[0].record == t1, "folder: T1 stays");
    rig.close_all();
    open_device_folder(rig);
    break_line(rig, 1);
    check(rig.tap.has("Break Item?"), "folder: S (cannot be equipped) breaks: T1 stays");
    rig.press(b::a, 40);
    rig.press(b::a, 90);
    check(p.devices.size() == 3 && p.devices[1].record == picks.u, "folder: S broken");
    rig.close_all();
    open_device_folder(rig);
    break_line(rig, 2);
    check(rig.tap.has("Break Item?"), "folder: the board breaks beside the only weapon");
    rig.press(b::a, 40);
    rig.press(b::a, 90);
    check(p.devices.size() == 2 && p.devices[0].record == t1 && p.devices[1].record == picks.u, "folder: the board broken, T1 and U stay");
    rig.close_all();
    open_device_folder(rig);
    break_line(rig, 0);
    check(rig.tap.has("This Item cannot be damaged."), "folder: T1 still refused (U cannot be equipped)");
    rig.press(b::a, 60);
    rig.close_all();
    check(p.devices.size() == 2, "folder: nothing else broken");

    // 4. The review of 11.12: S trained and in socket 1, T2 and T3
    // unequipped. T2 breaks (T3 stays for the forms at skill 1), then T3 is
    // refused with call 145, and every form stays open in the Digi-Lab.
    const int skill = cell(rig, "weapon", picks.s, "SKILL");
    set_folder(rig, {weapon(picks.s), weapon(t2), weapon(t3)}, 0);
    p.stats.skill[std::size_t(skill)] = cell(rig, "weapon", picks.s, "SKILLPOINT");
    open_device_folder(rig);
    break_line(rig, 1);
    check(rig.tap.has("Break Item?"), "folder: T2 breaks beside the trained S and T3");
    rig.press(b::a, 40);
    rig.press(b::a, 90);
    check(p.devices.size() == 2 && p.devices[1].record == t3 && p.devices[0].flag, "folder: T2 broken, S stays in socket 1");
    rig.close_all();
    open_device_folder(rig);
    break_line(rig, 1);
    check(rig.tap.has("This Item cannot be damaged.") && !rig.tap.has("Break Item?"),
          "folder: T3, the last weapon the forms at skill 1 can use, refused with call 145");
    rig.press(b::a, 60);
    rig.close_all();
    check(p.devices.size() == 2 && p.devices[1].record == t3, "folder: T3 stays");
    for (int f = 0; f < 16; ++f)
        check(rig.sys().weapon_usable(*rig.engine, 0, f), "folder: form " + std::to_string(f) + " keeps a weapon it can use (the Digi-Lab)");
    p.stats.skill[std::size_t(skill)] = 1;
    if (report)
        std::cout << "  folder: T2 broken, T1 refused (144 equipped, 145 the last equippable), S and a board broken; beside a trained S the "
                     "last start weapon refused (145), every form open\n";
    return rig.prints;
}

// ---------------------------------------------------------------------------
// Give to a second player.
// ---------------------------------------------------------------------------
void give(const std::filesystem::path& data) {
    Rig rig;
    start(rig, data, "dng101b1");
    auto& p = rig.p();
    const int t1 = p.devices[0].record;
    const auto picks = pick(rig);
    // (Player 2 joins; its start weapons come with its creation, whenever
    // that is: the checks count what arrives.)
    auto& other = rig.p(1);
    other.joined = true;
    // 1. Socket 1 keeps T1: X goes to player 2.
    set_folder(rig, {weapon(t1), weapon(picks.x)}, 0);
    open_device_folder(rig);
    rig.press(b::down, 20);
    rig.press(b::a, 40);
    rig.presses(b::down, 2);
    rig.tap.lines.clear();
    rig.press(b::a, 90); // Give > the partner list
    rig.tap.lines.clear();
    const auto held = other.devices.size();
    rig.press(b::a, 90); // player 2
    check(rig.tap.has("Give this Item."), "give: \"Give this Item.\" (call 131)");
    check(p.devices.size() == 1 && other.devices.size() == held + 1 && other.devices.back().record == picks.x,
          "give: X moved to player 2 (sizes " + std::to_string(p.devices.size()) + " / " + std::to_string(other.devices.size()) + ")");
    rig.press(b::a, 60);
    rig.close_all();
    // 2. Every socket empty: X is the only weapon the form can equip.
    const auto kept = other.devices.size();
    set_folder(rig, {weapon(picks.x), weapon(picks.u)}, -1);
    open_device_folder(rig);
    rig.press(b::a, 40);
    rig.presses(b::down, 2);
    rig.tap.lines.clear();
    rig.press(b::a, 90); // Give
    check(rig.tap.has("This Item cannot be sent."), "give: the only weapon the form can equip: call 147");
    check(p.devices.size() == 2 && other.devices.size() == kept, "give: nothing moved");
    rig.press(b::a, 60);
    rig.close_all();
    other.joined = false;
    std::cout << "  give: X given while T1 stays; the last equippable refused with call 147\n";
}

// ---------------------------------------------------------------------------
// The weapon shop's Sell and the bank's deposit.
// ---------------------------------------------------------------------------
void open_program(Rig& rig, const char* program) {
    Packet open;
    open.strings = {program};
    open.ints = {0};
    rig.engine->messenger().send(*rig.engine, "SUBWND", std::nullopt, -1, "GENERATE", open);
    for (int i = 0; i < 150; ++i) rig.step();
    check(rig.window(), std::string(program) + " opens");
}

// WPU > Sell > Devices: the list's cursor on line 0.
void open_sell_list(Rig& rig) {
    open_program(rig, "WPU");
    rig.press(b::down, 20);
    rig.press(b::a, 60); // Sell
    rig.press(b::a, 90); // Devices
}

// A on the list's line `line`: true when the sale is offered (call 1561).
bool offer(Rig& rig, int line) {
    rig.presses(b::down, line);
    rig.tap.lines.clear();
    rig.press(b::a, 60);
    return rig.tap.has("Do you want to sell this Item?");
}

// Player 1 as a memory card file through the port's save writer
// (GameSystem::make_record, save::write_file, the GCI entry): box 0, read
// back with save::read_file before it is returned.
std::filesystem::path write_save(Rig& rig, const std::filesystem::path& path) {
    std::vector<dw4::save::Record> records{rig.sys().make_record(*rig.engine, 0)};
    const auto file = dw4::save::write_file(std::vector<std::uint8_t>(dw4::save::kHeaderSize, 0), records);
    const auto head = dw4::save::encode_gci_entry(dw4::save::GciEntry{});
    std::vector<std::uint8_t> gci(head.begin(), head.end());
    gci.insert(gci.end(), file.begin(), file.end());
    {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(gci.data()), std::streamsize(gci.size()));
        check(bool(out), "the test save is written: " + path.string());
    }
    const auto back = dw4::save::read_file(std::span<const std::uint8_t>(gci).subspan(dw4::save::kGciEntrySize));
    check(back && !back->empty() && (*back)[0].used && (*back)[0].devices == records[0].devices, "the test save reads back");
    return path;
}

void shop(const std::filesystem::path& data) {
    Rig rig;
    start(rig, data, "stagml12");
    auto& p = rig.p();
    const int t1 = p.devices[0].record, t2 = p.devices[1].record, t3 = p.devices[2].record;
    const auto picks = pick(rig);
    const int price_t2 = sell_price(rig, weapon(t2));
    const int price_s = sell_price(rig, weapon(picks.s));

    set_folder(rig, {weapon(t1), weapon(t2), weapon(t3)}, 0);
    p.devices[1].favorite = true;
    open_sell_list(rig);
    check(!offer(rig, 1) && p.devices.size() == 3 && p.devices[1].favorite, "shop: a favorite cannot be sold");
    rig.close_all();

    // 1. Socket 1 keeps T1: T1 greyed (equipped), T2 sold at its price.
    set_folder(rig, {weapon(t1), weapon(t2), weapon(t3), weapon(picks.u)}, 0);
    p.bits = 1000;
    open_sell_list(rig);
    check(!offer(rig, 0), "shop: the equipped T1 is greyed");
    check(offer(rig, 1), "shop: T2 (a start weapon) is offered for sale");
    rig.press(b::a, 40);
    check(rig.tap.has("Sell this Item."), "shop: the yes / no of call 1562");
    rig.press(b::a, 90); // yes
    check(p.devices.size() == 3 && p.devices[1].record == t3 && p.devices[0].flag, "shop: T2 sold, T1 stays");
    check(p.bits == 1000 + price_t2, "shop: the sale pays KAITORI (" + std::to_string(price_t2) + ")");
    rig.close_all();

    // 2. Every socket empty: T1 is the only weapon the form can equip.
    set_folder(rig, {weapon(t1), weapon(picks.s)}, -1);
    open_sell_list(rig);
    check(!offer(rig, 0), "shop: the only weapon the form can equip is greyed");
    check(offer(rig, 1), "shop: S (the skill too low) is offered (T1 stays)");
    rig.press(b::a, 40);
    rig.press(b::a, 90);
    check(p.devices.size() == 1 && p.devices[0].record == t1 && p.bits == 1000 + price_t2 + price_s, "shop: S sold");
    rig.close_all();
    // 3. The original's own rule stays: a weapon priced 0 that is no start
    // weapon (U, a form weapon) is not sold.
    set_folder(rig, {weapon(t1), weapon(t2), weapon(picks.u)}, 0);
    open_sell_list(rig);
    check(!offer(rig, 2), "shop: U (price 0, no start weapon) stays greyed as in the original");
    rig.close_all();
    // 4. (The review of 11.12.) S trained and in socket 1: the last start
    // weapon is greyed (the forms at skill 1 need it); with a second one
    // beside it, either is offered.
    const int skill = cell(rig, "weapon", picks.s, "SKILL");
    set_folder(rig, {weapon(picks.s), weapon(t2)}, 0);
    p.stats.skill[std::size_t(skill)] = cell(rig, "weapon", picks.s, "SKILLPOINT");
    open_sell_list(rig);
    check(!offer(rig, 1), "shop: the last start weapon is greyed beside a trained S");
    rig.close_all();
    set_folder(rig, {weapon(picks.s), weapon(t2), weapon(t3)}, 0);
    open_sell_list(rig);
    check(offer(rig, 1), "shop: one of two start weapons is offered beside a trained S");
    rig.close_all(); // (B: no sale)
    check(p.devices.size() == 3, "shop: nothing sold on B");
    p.stats.skill[std::size_t(skill)] = 1;
    std::cout << "  shop: T2 sold for " << price_t2 << " bits, the equipped and the last equippable weapon greyed, S sold for " << price_s
              << ", U (0 bits) greyed\n";

    // 5. The bank: an unequipped start weapon deposited; the only weapon the
    // form can equip greyed.
    set_folder(rig, {weapon(t1), weapon(t2), weapon(picks.u)}, 0);
    p.bank_devices.clear();
    p.devices[1].favorite = true;
    open_program(rig, "BANK");
    rig.press(b::a, 60); // Deposit
    rig.press(b::a, 90); // Devices
    rig.press(b::down, 20);
    rig.press(b::a, 60); // T2
    check(p.bank_devices.size() == 1 && p.bank_devices[0].record == t2 && p.bank_devices[0].favorite && p.devices.size() == 2,
          "bank: T2 deposited with its favorite mark");
    rig.close_all();
    set_folder(rig, {weapon(t1), weapon(picks.u)}, -1);
    open_program(rig, "BANK");
    rig.press(b::a, 60);
    rig.press(b::a, 90);
    rig.press(b::a, 60); // T1: greyed
    check(p.bank_devices.size() == 1 && p.devices.size() == 2, "bank: the only weapon the form can equip stays");
    rig.press(b::down, 20);
    rig.press(b::a, 60); // U
    check(p.bank_devices.size() == 2 && p.devices.size() == 1 && p.devices[0].record == t1, "bank: U deposited");
    rig.close_all();
    std::cout << "  bank: T2 deposited, the last equippable weapon greyed\n";
}

// ---------------------------------------------------------------------------
// The saves: a folder without a start weapon loads back; the scripted menu
// run's save (argument 3, default the scratch folder).
// ---------------------------------------------------------------------------
void saves(const std::filesystem::path& data, const std::filesystem::path& gci_out) {
    Rig rig;
    start(rig, data, "dng101b1");
    auto& p = rig.p();
    const int t1 = p.devices[0].record, t2 = p.devices[1].record, t3 = p.devices[2].record;
    const auto picks = pick(rig);

    // 1. X in socket 1, no start weapon left, written with the port's save
    // writer and loaded back by a new engine.
    set_folder(rig, {weapon(picks.x), weapon(picks.u)}, 0);
    p.devices[0].favorite = true;
    p.bank_devices = {weapon(picks.u)};
    p.bank_devices[0].favorite = true;
    const auto path = write_save(rig, scratch() / "weapon_nostart.gci");
    set_env("DW4_CARD_RECORD", path.string() + ":0");
    Rig back;
    start(back, data, "dng101b1");
    set_env("DW4_CARD_RECORD", "");
    auto& q = back.p();
    check(back.tap.has("player 1 loaded card record 0"), "save: the test save loads (DW4_CARD_RECORD)");
    check(q.devices.size() == 2 && q.devices[0].record == picks.x && q.devices[1].record == picks.u && q.power_socket[0] == 0 &&
              q.devices[0].flag,
          "save: the folder without a start weapon comes back, X in socket 1");
    check(q.stats.weapon_model == back.db().text("weapon", picks.x, "MODEL"), "save: X in hand after the load");
    check(q.devices[0].favorite && !q.devices[1].favorite && q.bank_devices.size() == 1 && q.bank_devices[0].favorite,
          "save: two otherwise equal copies keep distinct marks across an actual GCI");
    p.bank_devices.clear();
    std::cout << "  save: a folder without a start weapon loads back, X in hand\n";

    // 2. The scripted menu run's save (tools/menu/weapon_discard.sh): the
    // three start weapons (T1 in socket 1, T2 and T3 unequipped) and X.
    set_folder(rig, {weapon(t1), weapon(t2), weapon(t3), weapon(picks.x)}, 0);
    p.bits = 1000;
    const auto run_save = write_save(rig, gci_out.empty() ? scratch() / "weapon_run.gci" : gci_out);
    set_env("DW4_CARD_RECORD", run_save.string() + ":0");
    Rig again;
    start(again, data, "stagml12");
    set_env("DW4_CARD_RECORD", "");
    auto& r = again.p();
    check(r.devices.size() == 4 && r.devices[1].record == t2 && r.devices[2].record == t3 && r.power_socket[0] == 0 && r.bits == 1000,
          "save: the scripted run's save loads back");
    std::cout << "  save: " << run_save.filename().string() << " written for the scripted menu run\n";
}
// ---------------------------------------------------------------------------
// card GCI: every used record's Device Folder as the game reads it (record,
// name, equipped, the sockets), for the online scenario's lines.
// ---------------------------------------------------------------------------
void card(const std::filesystem::path& data, const std::filesystem::path& gci) {
    std::ifstream in(gci, std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    check(bytes.size() > dw4::save::kGciEntrySize, "card: " + gci.string() + " read");
    const auto records = dw4::save::read_file(std::span<const std::uint8_t>(bytes).subspan(dw4::save::kGciEntrySize));
    check(records.has_value(), "card: the records read");
    for (std::size_t box = 0; box < records->size(); ++box) {
        if (!(*records)[box].used) continue;
        set_env("DW4_CARD_RECORD", gci.string() + ":" + std::to_string(box));
        Rig rig;
        start(rig, data, "dng101b1");
        set_env("DW4_CARD_RECORD", "");
        auto& p = rig.p();
        std::cout << "  card record " << box << ": " << p.digimon << " level " << p.stats.level << ", sockets";
        for (const int s : p.power_socket) std::cout << ' ' << s;
        std::cout << '\n';
        for (std::size_t i = 0; i < p.devices.size(); ++i) {
            const auto& d = p.devices[i];
            static const char* tables[4] = {"weapon", "armor1", "armor2", "abChip"};
            const char* table = tables[std::clamp(d.type, 0, 3)];
            std::cout << "    line " << i << ": " << table << ' ' << d.record << ' ' << rig.db().text(table, d.record, "NAME")
                      << (d.flag ? " (equipped)" : "")
                      << (d.type == 0 ? std::string(" equippable ") + (rig.sys().weapon_equippable(*rig.engine, 0, int(i)) ? "yes" : "no") +
                                            (cell(rig, "weapon", d.record, "ISHAKAI") == 0 ? ", a start weapon" : "")
                                      : std::string())
                      << '\n';
        }
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        const char* env = std::getenv("DW4_TEST_DATA");
        const std::filesystem::path data = argc > 1 && argv[1][0] ? argv[1] : env ? env : "";
        if (data.empty() || !std::filesystem::exists(data)) {
            std::cout << "weapon_discard: no game data, skipped\n";
            return 0;
        }
        set_env("DW4_TRACE_TEXT", "1"); // (log lines only; the checks read the menu texts)
        set_env("DW4_CARD_RECORD", "");
        const std::string only = argc > 2 ? argv[2] : "";
        const std::filesystem::path gci_out = argc > 3 ? argv[3] : "";
        if (only == "card") {
            card(data, gci_out);
            return 0;
        }
        if (only.empty() || only == "rule") rule(data);
        if (only.empty() || only == "folder") {
            const auto first = folder(data, true);
            const auto second = folder(data, false);
            check(first == second, "folder: the same pads twice: the same net fingerprints");
            std::cout << "  folder: " << first.size() << " presses, equal fingerprints\n";
        }
        if (only.empty() || only == "give") give(data);
        if (only.empty() || only == "shop") shop(data);
        if (only.empty() || only == "save") saves(data, gci_out);
        std::cout << "weapon_discard: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "weapon_discard FAILED: " << error.what() << '\n';
        return 1;
    }
}
