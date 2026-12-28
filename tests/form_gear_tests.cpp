// Usage: dw4_form_gear_tests [DATA_ROOT]
#include "comfort_rig.hpp"
#include "dw4/engine/gear.hpp"
#include "dw4/engine/weapon_medals.hpp"
#include "form_gear.hpp"

#include <algorithm>
#include <fstream>

namespace {
using namespace comfort;
using namespace dw4::engine;
namespace book = dw4::game::form_gear;

void storage() {
    const auto root = std::filesystem::temp_directory_path() / "dw4_comfort_tests" / "form_gear";
    book::Sets sets{};
    for (std::size_t n = 0; n < sets.size(); ++n) {
        sets[n][0] = {std::uint32_t(266 + n), 0};
        sets[n][14] = {0x3024, std::uint8_t(n)};
    }
    check(book::write(root, 123, sets), "save references for all 17 forms");
    check(book::read(root, 123) == sets, "file round trip");
    Engine engine{dw4::MountedResources{}};
    auto& p = engine.get<GameSystem>()->players[0];
    p.joined = true;
    p.unique = 123;
    const PortEvent called{PortEvent::Kind::character_called, 0, 0, 0, {}};
    book::observe(engine, called, root, true, nullptr, 0);
    check(p.form_sets_on && p.form_sets == sets, "offline reads this character's sets");
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 1;
    engine.set_online(rules);
    check(!p.form_sets_on && p.form_sets == book::Sets{}, "entering online clears the offline flag and every reference");
    book::observe(engine, called, root, true, nullptr, 0);
    check(!p.form_sets_on && p.form_sets == book::Sets{}, "an online call cannot read a local file with the same id");
    p.form_sets_on = true;
    p.form_sets[0][0] = {123u, 0};
    book::observe(engine, {PortEvent::Kind::digivolution, 0, 0, 0, {}}, root, true, nullptr, 0);
    check(book::read(root, 123) == sets, "no online event overwrites a local character's sets");
    engine.set_online({});
    dw4::game::SessionStart lan;
    lan.use_gear[0] = true;
    lan.gear_a.sets.emplace(p.unique, sets);
    book::observe(engine, called, {}, false, &lan, 0);
    check(p.form_sets_on && p.form_sets == sets, "LAN still uses the sets and switch from START");
    check(book::read(root, 0) == book::Sets{}, "no anonymous slot");
    { std::ofstream out(book::file(root, 123), std::ios::binary | std::ios::trunc); out << "D4G"; }
    check(book::read(root, 123) == book::Sets{}, "truncated reference file is empty");
    check(gear::key({3, 5, true, 1, 0, true}) == gear::key({3, 5}), "chip identity ignores reserve socket");
    check(gear::key({0, 5, true, 1}) != gear::key({0, 5}), "weapon rank stays part of the key");
}

void inventory(const std::filesystem::path& data) {
    Rig rig(data, "form_tests");
    if (!check(rig.enter("stagml12"), "lobby")) return;
    auto& e = *rig.engine;
    auto& p = rig.player();
    p.devices = {{0, 266, true, 5}, {0, 267, true, 1}, {0, 268, true, 5}};
    p.power_socket = {0, 1, 2};
    p.main_slot = {-1};
    p.sub_slot = {-1};
    p.main_pocket.assign(5, -1);
    p.power_pocket.assign(5, -1);
    rig.sys().recalc_player(e, 0);
    check(gear::check(e, p, gear::current(p)).empty(), "legitimate starter weapons");
    gear::Layout removed;
    removed.fill(-1);
    gear::remember(p);
    check(gear::restore(e, 0, removed) < 0, "Original has no auto equip");
    p.form_sets_on = true;
    gear::remember(p);
    auto inventory = [&]() {
        std::vector<std::uint32_t> out;
        for (const auto* folder : {&p.devices, &p.bank_devices})
            for (const auto& d : *folder) out.push_back(d.pack() & ~0x400u);
        std::sort(out.begin(), out.end());
        return out;
    };
    p.power_socket = {0, -1, -1};
    p.devices[1].flag = p.devices[2].flag = false;
    p.bank_devices.push_back(p.devices.back());
    p.devices.pop_back();
    p.devices[1].value = 12;
    const auto contents = inventory();
    check(gear::restore(e, 0, removed) == 0 && p.devices.size() == 3 && p.bank_devices.empty(), "upgrade and bank retrieval");
    check(inventory() == contents, "no created items");
    check(p.device(p.power_socket[1]) && p.device(p.power_socket[1])->value == 12, "uses the upgraded version");
    p.power_socket = {0, -1, -1};
    p.devices[1].flag = p.devices[2].flag = false;
    p.bank_devices.push_back(p.devices.back());
    p.devices.pop_back();
    p.devices.resize(36, ItemDevice{3, 5});
    p.bank_devices.resize(96, ItemDevice{3, 6});
    const auto full = inventory();
    check(gear::restore(e, 0, removed) == 1 && p.bank_devices[0].record == 268 && inventory() == full,
          "no unrelated bag item is deposited");
    removed[6] = 17;
    p.devices[17].favorite = true;
    check(gear::restore(e, 0, removed) == 1 && p.bank_devices[0].record == 268 && p.devices[17].favorite,
          "a favorite stays put");
    p.devices[17].favorite = false;
    check(gear::restore(e, 0, removed) == 0 && inventory() == full && p.bank_devices.size() == 96 && p.devices.size() == 36,
          "swap with both folders full");
    check(p.power_socket[2] == 17 && p.bank_devices[0].type == 3 && p.bank_devices[0].record == 5,
          "only gear just taken off can be exchanged");
    const auto second = p.power_socket[1];
    if (second >= 0) p.devices[std::size_t(second)] = {3, 7};
    p.power_socket[1] = -1;
    const auto after_sale = inventory();
    check(gear::restore(e, 0, removed) == 1 && p.power_socket[1] == -1 && inventory() == after_sale, "do not recreate a missing item");
    const auto sets = p.form_sets;
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 1;
    e.set_lobby_options(0);
    e.set_online(rules);
    check(e.lobby_rule(play_rule::kLobbyDigivolve) && !e.lobby_rule(play_rule::kStowBits), "online lobby Digivolve is independent of stowing");
    e.set_lobby_options(play_rule::kStowBits);
    check(e.lobby_rule(play_rule::kLobbyDigivolve) && e.lobby_rule(play_rule::kStowBits), "online stowing stays personal");
    p.form_sets_on = true;
    p.form_sets = sets;
    check(gear::restore(e, 0, removed) < 0 && !gear::room_for_hand(e, 0, p.stats.species, p.bank_devices[0]) &&
          inventory() == after_sale, "even a stale set cannot retrieve or equip online");
}

std::vector<std::uint32_t> words(const std::vector<ItemDevice>& items) {
    std::vector<std::uint32_t> out;
    for (const auto& d : items) out.push_back(d.pack());
    return out;
}

bool valid_start(Rig& rig, int slot) {
    auto& p = rig.player(slot);
    rig.sys().recalc_player(*rig.engine, slot);
    return check(p.joined && p.stats.ready && p.hp > 0 && rig.model(slot) &&
                 gear::check(*rig.engine, p, gear::current(p)).empty(), "an active player with a valid starting loadout");
}

void suggestions(const std::filesystem::path& data) {
    Rig rig(data, "form_suggestions");
    auto& e = *rig.engine;
    e.cheats().play_rules = play_rule::kFightRules;
    if (!check(rig.enter("stagml12"), "lobby for equipment suggestions")) return;
    auto& p = rig.player();
    if (!check(p.stats.species >= 0 && p.stats.species < 16, "a starter with an ordinary weapon mask")) return;
    const auto& db = *e.get<DatabaseManager>();
    auto first = [&](const char* table, auto ok) {
        for (int i = 0; i < db.rows(table); ++i)
            if (ok(i)) return i;
        return -1;
    };
    const auto level = [&](const char* table, int row) { return db.number(table, row, "LVPOINT").value_or(1000); };
    const int core = first("armor1", [&](int r) { return r != 31 && level("armor1", r) <= p.stats.level; });
    const int board = first("armor2", [&](int r) {
        return r != 44 && level("armor2", r) <= p.stats.level && !db.text("armor2", r, "SHUSEINOURYOKU").empty();
    });
    const int locked = first("weapon", [&](int r) {
        const auto mask = std::uint32_t(db.number("weapon", r, "SOUBI").value_or(0));
        const int skill = db.number("weapon", r, "SKILL").value_or(-1);
        return r != 276 && (mask & (1u << p.stats.species)) && skill >= 0 && skill < int(p.stats.skill.size()) &&
               db.number("weapon", r, "SKILLPOINT").value_or(0) > p.stats.skill[std::size_t(skill)];
    });
    if (!check(core >= 0 && board >= 0 && locked >= 0, "wearable armor and a weapon above the current skill")) return;

    // Copies of one model deliberately compete. A favorite beats a higher
    // +N, then +N beats rank, then rank breaks the tie for the last socket.
    p.devices = {{0, 266, true, 1}, {0, 266, false, 1, 50}, {0, 266, false, 2, 50},
                 {0, 266, false, 1, 1, true}, {0, 266, false, 1, 51}, {0, locked, false, 5, 500, true},
                 {1, core, false, 2, 1}, {1, core, false, 1, 12}, {2, board}, {2, board, false, 0, 15},
                 {0, 276, false, 5, 500, true}, {1, 31, false, 5, 500, true}, {2, 44, false, 0, 500, true}};
    p.devices.resize(36, ItemDevice{0, 276});
    p.bank_devices = {{0, 266, false, 5, 999, true}, {1, core, false, 5, 999, true}, {3, 45, false, 0, 0, true}};
    p.power_socket = {0, -1, -1};
    p.main_slot = p.sub_slot = {-1};
    p.main_pocket.assign(5, -1);
    p.power_pocket.assign(5, -1);
    if (!valid_start(rig, 0)) return;
    const auto original = gear::current(p);
    const auto bag = words(p.devices), bank = words(p.bank_devices);
    const auto suggestion = gear::suggest(e, p);
    check(gear::current(p) == original && words(p.devices) == bag && words(p.bank_devices) == bank,
          "the preview changes neither equipment nor either folder");
    const gear::Layout expected{3, 4, 2, 7, 9, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    check(suggestion == expected && gear::check(e, p, suggestion).empty(),
          "three usable weapons, Core and Board with their bonuses, no locked, unidentified or bank items");
    auto forged = suggestion;
    forged[2] = forged[1];
    check(!gear::equip_suggested(e, 0, forged), "cannot equip the same copy twice");
    p.devices[3].favorite = false;
    check(!gear::equip_suggested(e, 0, suggestion), "reject a still wearable preview after the favorite changes");
    p.devices[3].favorite = true;
    const int hp = p.hp;
    p.hp = 0;
    check(gear::suggest(e, p) == original && !gear::equip_suggested(e, 0, suggestion) && p.hp == 0,
          "a defeat during confirmation cannot re-equip or revive the player");
    p.hp = hp;
    check(gear::current(p) == original && words(p.devices) == bag, "rejected requests leave all flags and slots alone");
    p.hp = 1;
    p.mp = 0;
    check(gear::equip_suggested(e, 0, suggestion) && gear::current(p) == expected, "apply the preview with a full folder");
    check(p.hp == 1 && p.mp == 0, "keep damage and MP spent while the menu was open");
    auto equipped = bag;
    for (std::size_t i = 0; i < equipped.size(); ++i) {
        equipped[i] &= ~0x400u;
        if (std::find(expected.begin(), expected.end(), int(i)) != expected.end()) equipped[i] |= 0x400u;
    }
    check(words(p.devices) == equipped && words(p.bank_devices) == bank, "only the equipped flags changed");
    check(gear::suggest(e, p) == expected && !gear::equip_suggested(e, 0, expected) && words(p.devices) == equipped,
          "applying again is a no-op");

    // Three identical weapons, each known by its folder index. The reserve
    // weapon owns the ice medal even though its equipped flag is clear.
    const auto chip = [&](int row, const char* field) { return db.number("abChip", row, field).value_or(0); };
    const int red = first("abChip", [&](int r) {
        return r != 185 && chip(r, "WU") && !chip(r, "BLUEAB") && !chip(r, "TSUYOSA");
    });
    const int blue = first("abChip", [&](int r) { return r != 185 && chip(r, "BLUEAB") && !chip(r, "WU"); });
    if (!check(red >= 0 && blue >= 0 && chip(45, "WU") && chip(60, "WU"), "weapon and Core Mods from the tables")) return;
    p.devices = {{0, 266, true, 2}, {0, 266, true, 2}, {0, 266, true, 2}, {1, core, true, 1},
                 {3, 45, true}, {3, 60, false, 1, 0, true}, {3, red}, {3, red, false, 0, 0, true},
                 {3, blue}, {3, 185, false, 0, 0, true}, {3, 45, false, 0, 0, true}};
    p.power_socket = {2, 1, 0};
    p.main_slot = {3};
    p.sub_slot = {-1};
    p.power_pocket = {4, -1, -1, -1, -1};
    p.main_pocket.assign(5, -1);
    if (!valid_start(rig, 0)) return;
    const auto before = words(p.devices);
    const auto mods = gear::suggest(e, p);
    const gear::Layout filled{2, 1, 0, 3, -1, 4, 7, -1, -1, -1, 8, -1, -1, -1, -1};
    check(mods == filled && words(p.devices) == before && gear::check(e, p, mods).empty(),
          "keep socket ties and existing Mods, fill only matching open pockets, prefer the favorite copy");
    check(gear::equip_suggested(e, 0, mods) && gear::current(p) == filled && p.devices[5].rank == 1 &&
          !p.devices[5].flag && p.devices[5].favorite && weapon_medals::first(e, p, 1) == 5,
          "leave another weapon's reserved medal alone");
    check(e.get<SubWindowManager>()->cycle_weapon(e, 0, true) && p.power_pocket[0] == 5 && p.power_pocket[1] == 7 &&
          e.get<SubWindowManager>()->cycle_weapon(e, 0, false) && gear::current(p) == filled,
          "the first pocket follows its weapon and the shared Mod survives both directions");

    // Nothing in hand conflicts with the favorite, so only its binding
    // protects it. The spare weapon's rank does not open four more pockets.
    p.devices = {{0, 266, true, 1, 50}, {0, 266, true, 5, 10}, {3, 60, false, 1, 0, true}, {3, 45}, {3, red}};
    p.power_socket = {0, 1, -1};
    p.main_slot = {-1};
    p.power_pocket.assign(5, -1);
    p.main_pocket.assign(5, -1);
    if (!valid_start(rig, 0)) return;
    const auto hand = gear::suggest(e, p);
    check((hand[5] == 3 || hand[5] == 4) && std::all_of(hand.begin() + 6, hand.end(), [](int i) { return i == -1; }),
          "fill the one active pocket from a free Mod, never the favorite tied to the reserve");
    check(gear::equip_suggested(e, 0, hand) && p.devices[2].rank == 1 && !p.devices[2].flag &&
          weapon_medals::first(e, p, 1) == 2, "the reserve still has its first medal");
}

void online_suggestions(const std::filesystem::path& data) {
    Rig rig(data, "form_suggestions_online", 2);
    if (!check(rig.enter("stagml12"), "two players for online suggestions")) return;
    auto& e = *rig.engine;
    auto& a = rig.player(0);
    auto& b = rig.player(1);
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 3;
    e.set_online(rules);
    const auto& db = *e.get<DatabaseManager>();
    int locked = -1;
    for (int i = 0; i < db.rows("armor1"); ++i)
        if (i != 31 && db.number("armor1", i, "LVPOINT").value_or(0) > std::max(a.stats.level, b.stats.level)) {
            locked = i;
            break;
        }
    if (!check(locked >= 0, "find a level-restricted Core")) return;
    for (int slot : {0, 1}) {
        auto& p = rig.player(slot);
        p.devices.push_back({1, locked, false, 1, 0, true});
        if (!valid_start(rig, slot)) return;
    }
    e.set_equip_any(1, true);
    const int pick = int(b.devices.size()) - 1;
    const auto partner = words(a.devices);
    const auto proposal = gear::suggest(e, b);
    check(gear::suggest(e, a)[3] == -1 && proposal[3] == pick, "only the wearer with the grant may use the restricted Core");
    const auto old = gear::current(b);
    e.set_equip_any(1, false);
    check(!gear::equip_suggested(e, 1, proposal) && gear::current(b) == old, "recheck the grant at confirmation");
    e.set_equip_any(1, true);
    check(gear::equip_suggested(e, 1, proposal) && gear::current(b)[3] == pick && words(a.devices) == partner,
          "apply only to the admitted slot");
}
} // namespace

int main(int argc, char** argv) {
    try {
        storage();
        if (argc > 1 && *argv[1] && std::filesystem::exists(argv[1])) {
            inventory(argv[1]);
            suggestions(argv[1]);
            online_suggestions(argv[1]);
        }
    } catch (const std::exception& e) { check(false, e.what()); }
    return finish("form_gear");
}
