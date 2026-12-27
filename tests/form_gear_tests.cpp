// Usage: dw4_form_gear_tests [DATA_ROOT]
#include "comfort_rig.hpp"
#include "dw4/engine/gear.hpp"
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
} // namespace

int main(int argc, char** argv) {
    try {
        storage();
        if (argc > 1 && *argv[1] && std::filesystem::exists(argv[1])) inventory(argv[1]);
    } catch (const std::exception& e) { check(false, e.what()); }
    return finish("form_gear");
}
