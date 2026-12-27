// Usage: dw4_security_hole_tests [DATA_ROOT]
#include "comfort_rig.hpp"
#include "dw4/engine/gear.hpp"
#include "dw4/engine/level_sync.hpp"
#include "dw4/engine/quick_menus.hpp"
#include "dw4/engine/security_hole.hpp"

namespace {
using namespace comfort;
using namespace dw4::engine;

int cursor(Rig& rig, int rows = 0) {
    for (const auto& m : rig.engine->get<SelectCtrlManager>()->open_selects())
        if (m.taking_input && m.name == "i_stcursor01" && (!rows || rows == m.items)) return m.cursor;
    return -1;
}

void close(Rig& rig) {
    for (int i = 0; i < 6 && rig.window(); ++i) rig.press(b::b, 70);
    check(!rig.window() && rig.settled(), "the stage resumes after B");
}

bool ready(Rig& rig, bool original = false) {
    auto& e = *rig.engine;
    e.flags()[505] = e.flags()[507] = 1;
    if (!original) e.cheats().play_rules = play_rule::kHoleServices | play_rule::kQuickMenus;
    if (!check(rig.enter("stag0101", 3), "enter Goblin Pass")) return false;
    check(!hole::offered(e, -1) && !hole::offered(e, 4), "absent slots have no services");
    auto* models = e.get<ModelCtrlManager>();
    ModelCtrlManager::ModelRam* gate = nullptr;
    for (const auto& m : models->rams())
        if (m->info_name == "g_security" && m->generated && m->node) gate = m.get();
    if (!check(gate != nullptr, "first tutorial gate generated")) return false;
    auto& matrix = rig.model()->node->matrix;
    for (int j = 0; j < 3; ++j) matrix(3, j) = gate->node->matrix(3, j);
    rig.idle(65);
    const auto old = gate->labels;
    gate->labels["SQ_WAIT"] = "DEF";
    check(!hole::offered(e, 0), "unpowered switch");
    gate->labels = old;
    if (original) {
        rig.press(b::down, 60);
        return check(!hole::offered(e, 0) && !rig.window(), "original mode leaves Down alone");
    }
    if (!hole::offered(e, 0)) {
        const auto pos = rig.position();
        std::cerr << "Pad " << pos.x << ' ' << pos.y << ' ' << pos.z << " rules=" << int(e.play_rules())
                  << " player=" << rig.model()->seq_name << " gate=" << gate->seq_name << " SQ_WAIT=" << gate->labels["SQ_WAIT"]
                  << " actor=" << rig.player().digimon << " on_ground=" << rig.model()->on_ground << " on_pad=" << hole::on_pad(e, 0) << '\n';
    }
    return check(hole::offered(e, 0), "on a powered pad");
}

bool open(Rig& rig, int row) {
    rig.press(b::down, 100);
    if (!check(rig.window() && cursor(rig, 4) == 0, "Down opens four services at Sell")) return false;
    for (int i = 0; i < row; ++i) rig.press(b::down);
    rig.press(b::a, 70);
    return check(rig.window() && cursor(rig) == 0, "service " + std::to_string(row) + " opens");
}

void field(const std::filesystem::path& data) {
    Rig rig(data, "hole_field");
    if (!ready(rig)) return;
    auto& p = rig.player();
    auto& e = *rig.engine;
    p.bits = 9;
    p.bank_bits = 11;
    const auto starter = p.devices;
    const int size = int(starter.size());
    const auto spots = p.power_socket;
    p.devices.push_back({1, 1, false, 2, 100});
    const auto sale = quick_menus::quote(e, 0, size);
    if (!check(sale.allowed, "spare Core can be sold") || !open(rig, 0)) return;
    for (int i = 0; i < size; ++i) rig.press(b::down);
    rig.press(b::x);
    rig.press(b::a);
    check(p.devices.back().favorite && cursor(rig) == size, "favorite cannot be sold on the pad");
    rig.press(b::x);
    rig.press(b::a, 60);
    check(cursor(rig, 2) == 0 && p.bits == 9, "one confirmation before a sale");
    rig.press(b::b, 60);
    check(cursor(rig) == size && p.bits == 9, "B on the confirmation returns to the item");
    rig.press(b::a, 60);
    rig.press(b::a, 60);
    check(p.devices.size() == starter.size() && p.bits == 9 + sale.price, "confirmed price and exact copy");
    close(rig);

    const ItemDevice stored{1, 2, false, 2, 88, true};
    p.devices.push_back(stored);
    p.bank_devices.assign(96, {1, 1, false});
    if (!open(rig, 1)) return;
    rig.press(b::a, 60);
    for (int i = 0; i < size; ++i) rig.press(b::down);
    rig.press(b::a, 60);
    check(p.bank_devices.size() == 96 && p.devices.back().pack() == stored.pack(), "full bank refuses deposit");
    close(rig);
    p.bank_devices.resize(95);
    if (!open(rig, 1)) return;
    rig.press(b::a, 60);
    for (int i = 0; i < size; ++i) rig.press(b::down);
    rig.press(b::a, 60);
    check(p.bank_devices.size() == 96 && p.bank_devices.back().pack() == stored.pack() && p.devices.size() == starter.size(),
          "deposit into the last space keeps favorite and rank");
    close(rig);
    p.devices.resize(36, {1, 1, false});
    if (!open(rig, 1)) return;
    rig.press(b::down);
    rig.press(b::a, 60);
    rig.press(b::y);
    rig.press(b::a, 60);
    check(p.devices.size() == 36 && p.bank_devices.size() == 96 && p.bank_devices.front().pack() == stored.pack(),
          "sort bank, full folder refuses withdrawal");
    close(rig);
    p.devices.resize(starter.size());
    if (!open(rig, 1)) return;
    rig.press(b::down);
    rig.press(b::a, 60);
    rig.press(b::a, 60);
    check(p.devices.size() == starter.size() + 1 && p.devices.back().pack() == stored.pack() && p.bank_devices.size() == 95 &&
          p.power_socket == spots, "withdraw the favorite and keep every socket");
    close(rig);

    p.bits = 80;
    p.bank_bits = 9999980;
    if (!open(rig, 2)) return;
    rig.press(b::a, 60);
    rig.press(b::y);
    rig.press(b::a, 60);
    check(p.bits == 61 && p.bank_bits == 9999999, "Y deposits only what fits");
    p.stowed_bits = 10;
    rig.press(b::down);
    rig.press(b::a, 60);
    rig.press(b::up);
    rig.press(b::a, 60);
    check(p.bits == 62 && p.bank_bits == 9999998 && p.stowed_bits == 9, "withdraw one and reduce auto-stowed balance");
    close(rig);
}

void change(Rig& rig, bool lobby) {
    auto& p = rig.player();
    auto& e = *rig.engine;
    const auto from = p.stats.species;
    const auto serial = e.stage_snapshot()->serial;
    const auto before = rig.position();
    if (!check(from == 0, "test begins with Agumon")) return;
    check(!hole::change_form(e, 0, 3) && !hole::change_form(e, 0, extra_forms::kuzuhamon), "locked forms");
    rig.sys().cheat_form(0, 3);
    const auto items = p.devices;
    p.devices.clear();
    check(!hole::change_form(e, 0, 3) && rig.model()->generated && p.stats.species == from, "missing weapon refuses change");
    p.devices = items;
    rig.sys().change_hp(e, 0, 0);
    if (lobby) {
        rig.press(b::down, 100, true);
        if (!check(cursor(rig) == 0, "lobby travel opened")) return;
        rig.press(b::a, 150);
    } else if (!open(rig, 3)) return;
    if (!check(cursor(rig, 2) == 0, "forms start with current form")) return;
    rig.press(b::down);
    rig.press(b::a, 60);
    if (!check(cursor(rig, 2) == 0, "one confirmation for new form")) return;
    const int hp = p.hp = p.max_hp / 2, mp = p.mp = p.max_mp / 3;
    const int max_hp = p.max_hp, max_mp = p.max_mp;
    bool changed = false;
    for (int i = 0; i < 160; ++i) {
        rig.step(i < 3 ? b::a : 0u);
        if (p.stats.species == from) continue;
        changed = true;
        check(p.hp == rescaled(hp, max_hp, p.max_hp, 1) && p.mp == rescaled(mp, max_mp, p.max_mp, 0),
              "HP and MP retain their shares");
        break;
    }
    if (!check(changed && p.stats.species == 3 && p.digimon == "p_dorumon", "changed without a reload")) return;
    rig.idle(90);
    check(rig.settled() && rig.model()->info_name == p.digimon && rig.model()->hp == p.hp &&
          flat(before, rig.position()) < 0.1f && e.stage_snapshot()->serial == serial && !p.weapons[0].empty(),
          "new actor stands ready at the same spot");
    check(hole::change_form(e, 0, from), "change back and reuse loaded model");
    rig.idle(90);
    check(rig.settled() && rig.model()->info_name == "p_agumon" && p.stats.species == from, "original actor active again");
}

// Online, an individual guest may use the pad while the host stays away.
// Feed the member's real pad through SELECTCTRL, including a defeat while
// the sale question is up. Nothing changes in the host's slot.
void member(const std::filesystem::path& data) {
    Rig rig(data, "hole_member", 2);
    auto& e = *rig.engine;
    OnlineRules rules;
    rules.enabled = true;
    rules.present = rules.player_cameras = 3;
    rules.leash_off = true;
    rules.guest_level = {2, 1, 0, 0};
    e.set_online(rules);
    e.set_split_identity(1);
    e.flags()[505] = e.flags()[507] = 1;
    e.cheats().play_rules = play_rule::kOnline;
    if (!check(rig.enter("stag0101", 3), "two members in Goblin Pass")) return;
    auto* models = e.get<ModelCtrlManager>();
    const auto at = e.get<MatCtrlManager>()->mat_centre("matx01");
    if (!check(at.has_value(), "guest pad exists")) return;
    auto* actor = models->find(rig.player(1).digimon, 1);
    if (!check(actor && actor->node, "guest stands in the field")) return;
    actor->node->matrix(3, 0) = at->x;
    actor->node->matrix(3, 2) = at->z;
    rig.idle(65);
    auto& guest = rig.player(1);
    auto& host = rig.player(0);
    if (!check(hole::offered(e, 1), "only one player needed on the pad")) return;
    const int host_species = host.stats.species, host_bits = host.bits;
    const auto host_items = host.devices.size();
    rig.sys().cheat_form(1, 3);
    guest.base_level[3] = 25;
    guest.form_sets_on = true;
    guest.bank_devices = {{1, 1, false, 2, 4, true}};
    guest.bank_bits = 4211;
    auto press = [&](std::uint32_t button, int delay = 40) { rig.press(button, delay, false, 1); };
    press(b::down, 100);
    for (int i = 0; i < 3; ++i) press(b::down);
    press(b::a, 70);
    press(b::down);
    press(b::a, 70);
    if (!check(e.own_window_open(1), "guest asks to change form in the personal window")) return;
    guest.hp = guest.max_hp / 2;
    guest.mp = guest.max_mp / 2;
    const auto before = guest;
    for (int i = 0; i < 150 && guest.stats.species != 3; ++i) rig.step(i < 3 ? b::a : 0u, false, 1);
    if (!check(guest.stats.species == 3 && !e.own_window_open(1), "guest changes form")) return;
    check(guest.stats.level == 25 && guest.stats.fight_level() == 2 &&
          guest.hp == rescaled(before.hp, before.max_hp, guest.max_hp, 1) &&
          guest.mp == rescaled(before.mp, before.max_mp, guest.max_mp, 0),
          "level sync and fractional health survive the guest's change");
    rig.idle(60);
    check(rig.model(1) && rig.model(1)->info_name == guest.digimon, "guest actor is ready");
    const int size = int(guest.devices.size());
    const int bits = guest.bits;
    guest.devices.push_back({1, 1, false, 2, 100});
    press(b::down, 100);
    if (!check(e.own_window_open(1) && e.own_input_held(1) && !e.own_window_open(0) && !e.own_input_held(0) &&
               !e.get<SubWindowManager>()->shared_window_open(), "guest alone holds a menu")) return;
    check(e.state_unsafe_reason() == "window program", "checkpoint waits for the guest's menu");
    press(b::b, 100);
    if (!check(e.state_safe(), "checkpoint allowed after leaving the menu: " + e.state_unsafe_reason())) return;
    const auto bytes = e.save_tick_state();
    const auto sets = guest.form_sets;
    guest.form_sets = {};
    guest.form_sets_on = false;
    guest.bank_devices.clear();
    guest.bank_bits = 0;
    e.apply_tick_state(bytes);
    check(guest.form_sets_on && guest.form_sets == sets && guest.bank_devices.size() == 1 &&
          guest.bank_bits == 4211 && e.save_tick_state() == bytes, "online checkpoint round trip with form equipment");
    press(b::down, 100);
    if (!check(e.own_window_open(1), "guest reopens the menu after resync")) return;
    press(b::a, 70);
    for (int i = 0; i < size; ++i) press(b::down);
    press(b::a, 70);
    bool question = false;
    for (const auto& m : e.get<SelectCtrlManager>()->open_selects())
        if (m.taking_input && m.name == "i_stcursor01@1" && m.items == 2 && m.cursor == 0) question = true;
    check(question, "guest at sale confirmation");
    guest.hp = 0;
    press(b::a, 100);
    check(!rig.window() && !e.own_input_held(1) && guest.bits == bits && int(guest.devices.size()) == size + 1,
          "defeat prevents the sale and releases the pad");
    check(host.stats.species == host_species && host.bits == host_bits && host.devices.size() == host_items,
          "the host is unchanged");
}

void sweep(Rig& rig) {
    auto& e = *rig.engine;
    auto& p = rig.player();
    if (!rig.settled()) return;
    for (int i = 0; i < extra_forms::first; ++i) {
        rig.sys().cheat_form(0, i);
        p.devices.push_back({0, e.get<DatabaseManager>()->number("shinka", i, "INI_WEAPON1").value_or(0), false});
    }
    p.base_isuse[extra_forms::kuzuhamon] = 1;
    for (int i = 1; i <= extra_forms::count; ++i) {
        const int species = i % extra_forms::count;
        if (!check(hole::change_form(e, 0, species), "in-place form " + std::to_string(species))) return;
        rig.idle(24);
        if (!check(rig.settled() && rig.model()->info_name == p.digimon && p.stats.species == species &&
                   p.power_socket[0] >= 0 && rig.sys().weapon_fits(e, 0, species, p.power_socket[0]),
                   "live actor with a matching weapon " + std::to_string(species))) return;
    }
}

void forms(const std::filesystem::path& data) {
    Rig rig(data, "hole_forms");
    if (!ready(rig)) return;
    for (const auto actor : extra_forms::original_models)
        check(rig.engine->has_script("hit_" + std::string(actor) + ".lua"), "hit script for " + std::string(actor));
    change(rig, false);
    sweep(rig);
}

// An open window cannot become a network checkpoint. A file save replays
// the input log from stage entry, including a declined question and the next
// choice. Both routes must reconstruct exactly one change with the same gear.
void reentry(const std::filesystem::path& data) {
    Rig rig(data, "hole_reentry");
    auto& e = *rig.engine;
    e.cheats().play_rules = play_rule::kLobbyDigivolve | play_rule::kQuickMenus;
    if (!check(rig.enter("stagml12"), "prepare the replay character")) return;
    auto& p = rig.player();
    rig.sys().cheat_form(0, 3);
    const int best = rig.sys().strongest_weapon(e, 0, 3);
    if (!check(best >= 0, "replay character has a matching weapon")) return;
    p.form_sets_on = true;
    p.form_sets[3][0].word = gear::key(*p.device(best));
    p.bank_devices = {{1, 1, false, 2, 4, true}};
    p.bank_bits = 4211;
    p.bits = 60;
    rig.keep_prints = true;
    if (!check(rig.enter("stagml13"), "replay stage in Shop Area")) return;
    rig.press(b::down, 100, true);
    rig.press(b::a, 150);
    if (!check(cursor(rig, 2) == 0, "replay begins on the forms list")) return;
    rig.press(b::down);
    rig.press(b::a, 60);
    rig.press(b::b, 60);
    if (!check(cursor(rig, 2) == 1 && p.stats.species == 0, "cancel returns to the selected form")) return;
    rig.press(b::a, 60);
    if (!check(cursor(rig, 2) == 0 && e.state_unsafe_reason() == "offline", "offline uses replay for the repeated confirmation")) return;
    const auto snapshot = decode_snapshot(e.snapshot_bytes(SnapshotForm::raw));
    const auto log = rig.log;
    const bool drawn = rig.load_drawn;
    rig.press(b::a, 100);
    if (!check(rig.settled() && p.stats.species == 3 && p.form_sets_on && p.form_sets[3][0].word != gear::Reference{}.word,
               "one confirmed change after one cancellation")) return;
    const auto hash = e.net_fingerprint();
    {
        Rig again(data, "hole_reentry_copy");
        check(again.replay_differences(snapshot, log, drawn) == 0, "F9 reproduces each step up to the confirmation");
        check(cursor(again, 2) == 0, "F9 restores the confirmation and cursor");
        again.press(b::a, 100);
        check(again.engine->net_fingerprint() == hash && again.player().stats.species == 3 &&
              again.player().form_sets == p.form_sets && again.player().power_socket == p.power_socket &&
              again.player().bank_bits == p.bank_bits && again.player().bank_devices.size() == 1 && p.bank_devices.size() == 1 &&
              again.player().bank_devices.front().pack() == p.bank_devices.front().pack(),
              "replaying the answer restores the same gear, actor and bank");
    }
}

void lobby(const std::filesystem::path& data) {
    Rig rig(data, "hole_travel");
    auto& e = *rig.engine;
    e.cheats().play_rules = play_rule::kLobbyDigivolve;
    if (!check(rig.enter("stagml12"), "enter the lobby")) return;
    for (const int flag : {1, 409}) {
        e.flags()[flag] = 1;
        check(!hole::lobby_available(e), "lab restriction " + std::to_string(flag));
        e.flags()[flag] = 0;
    }
    if (check(hole::lobby_available(e), "fast travel offers the lab")) change(rig, true);
}
} // namespace

int main(int argc, char** argv) {
    try {
        const auto data = test_data(argc, argv);
        if (data.empty()) {
            std::cout << "No game data, Security Hole walks skipped\n";
            return 0;
        }
        {
            Rig rig(data, "hole_original");
            ready(rig, true);
        }
        forms(data);
        lobby(data);
        field(data);
        member(data);
        reentry(data);
        return finish("Security Hole");
    } catch (const std::exception& e) {
        std::cerr << "Security Hole: " << e.what() << '\n';
        return 1;
    }
}
