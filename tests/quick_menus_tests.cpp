// Usage: dw4_quick_menus_tests [DATA_ROOT]
#include "comfort_rig.hpp"
#include "dw4/engine/gear.hpp"
#include "dw4/engine/online_membership.hpp"
#include "dw4/engine/quick_menus.hpp"
#include "dw4/engine/weapon_medals.hpp"
#include "dw4/save_data.hpp"

namespace {
using namespace dw4::engine;
using namespace comfort;
using Slot = GameSystem::PlayerSlot;
namespace quick = quick_menus;

std::vector<std::uint32_t> words(const std::vector<ItemDevice>& items, bool sorted = false) {
    std::vector<std::uint32_t> out;
    for (const auto& d : items) out.push_back(d.pack());
    if (sorted) std::sort(out.begin(), out.end());
    return out;
}

void shared_medal() {
    Engine engine{dw4::MountedResources{}};
    auto& sys = *engine.get<GameSystem>();
    const auto stranded = [](Slot& p) {
        p.joined = true;
        p.devices = {{0, 150, true}, {0, 150, true}, {0, 270, true}, {3, 60, true}};
        p.power_socket = {0, 1, 2};
        p.power_pocket = {3, -1, -1, -1, -1};
    };
    auto& guest = sys.players[2];
    stranded(guest);
    engine.set_lan_session(true);
    weapon_medals::changed(engine, guest, {0, 1, -1});
    check(guest.power_pocket[0] == 3 && guest.devices[3].flag, "LAN keeps the 0.5.0 simulation");
    engine.set_lan_session(false);
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 5;
    engine.set_online(rules);
    weapon_medals::changed(engine, guest, {0, 1, -1});
    check(guest.power_pocket[0] == 3 && guest.devices[3].flag, "a group retains the protocol 64 equipment state");
    BarrierResult home;
    home.decision = Decision::dissolve;
    home.own_slot = 2;
    home.rules.enabled = true;
    engine.request_stage("stagml11");
    engine.set_barrier(home);
    for (int i = 0; i < 40 && engine.barrier_set(); ++i) engine.step({});
    auto& own = sys.players[0];
    const auto released = [&] {
        return own.devices.size() == 4 && own.power_pocket[0] == -1 && own.devices[3].record == 60 && !own.devices[3].flag;
    };
    check(!engine.barrier_set() && released(), "the guest gets the exact medal back at home in slot zero");
    stranded(own);
    weapon_medals::changed(engine, own, {0, 1, -1});
    check(released(), "a private hub frees an unusable medal immediately");
}

void lists() {
    Slot p;
    for (int count : {0, 1, 96}) {
        p.bank_devices.clear();
        for (int i = 0; i < count; ++i)
            p.bank_devices.push_back({i % 4, (17 - i % 17), false, i % 6, i % 9, i % 7 == 0});
        const auto all = words(p.bank_devices, true);
        quick::sort_bank(p);
        check(all == words(p.bank_devices, true), "bank: every copy exactly once at size " + std::to_string(count));
        check(std::is_partitioned(p.bank_devices.begin(), p.bank_devices.end(), [](const ItemDevice& d) { return d.favorite; }),
              "favorites first in the bank");
        const auto once = words(p.bank_devices);
        quick::sort_bank(p);
        check(once == words(p.bank_devices), "sorting the bank twice is stable");
    }
    p.devices = {{3, 10, true}, {0, 6, false, 1, 3}, {1, 3, true}, {3, 9, false, 0, 0, true},
                 {0, 5, true, 3, 1}, {0, 8, false, 1, 20}, {0, 276, false, 0, 100}};
    p.power_socket = {4, -1, -1};
    p.power_pocket[0] = 0;
    p.main_slot[0] = 2;
    const auto all = words(p.devices, true);
    quick::sort_folder(p, false);
    check(p.devices[3].record == 8 && p.devices[4].record == 6 && p.devices[5].record == 276 && p.devices[6].favorite,
          "original order puts a favorite chip behind the weapons");
    quick::sort_folder(p, true);
    check(all == words(p.devices, true) && p.devices[3].favorite && p.devices[4].record == 8 && p.devices[6].record == 276,
          "the favorite follows the equipped items and unidentified weapons still follow known ones");
    check(p.power_socket[0] == 0 && p.devices[0].record == 5 && p.power_pocket[0] == 1 && p.devices[1].record == 10 &&
          p.main_slot[0] == 2 && p.devices[2].record == 3, "sort preserves sockets, pockets and their exact copies");
    check(quick::all_bits(0, 0) == 0 && quick::all_bits(0, 9999999) == 9999999 &&
          quick::all_bits(9999999, 9999999) == 0 && quick::all_bits(17, 91) == 91, "Y: no room, all, none, partial amount");
}

void clocks() {
    Engine engine{dw4::MountedResources{}};
    engine.step({});
    const auto delta = engine.frame_delta();
    check(delta > 0, "one field");
    ActionManager::ActionRam a;
    a.info_name = "i_stcursor01@3";
    a.timers["WAIT"] = {};
    a.timers["FADE"] = {};
    quick::advance(engine, a);
    check(a.node_clock.bias == delta && a.timers.at("WAIT").bias == delta && a.timers.at("FADE").bias == 0,
          "only a window's own motion and wait get an extra field");
    for (const auto* name : {"p_agumon", "i_stpnl05", "i_fadewn01", "i_zzstchgwn", "j_mapcur", "j_shadow", "i_bosshp"}) {
        a.info_name = name;
        quick::advance(engine, a);
        check(a.node_clock.bias == delta && a.timers.at("WAIT").bias == delta, std::string(name) + " is not a menu");
    }
}

int cursor(Rig& rig, std::string_view name, int count = 0) {
    for (const auto& m : rig.engine->get<SelectCtrlManager>()->open_selects())
        if (m.taking_input && name == m.name && (!count || m.items == count)) return m.cursor;
    return -1;
}

void open(Rig& rig, const char* program) {
    Packet packet;
    packet.ints = {0};
    packet.strings = {program};
    rig.engine->messenger().send(*rig.engine, "SUBWND", std::nullopt, -1, "GENERATE", packet);
    rig.idle(150);
    check(rig.window(), std::string(program) + " opens");
}

void close(Rig& rig) {
    for (int i = 0; i < 10 && rig.window(); ++i) rig.press(b::b, 80);
    check(!rig.window(), "menu closes");
}

struct Timing {
    int open{}, scroll{};
};

Timing bank(Rig& rig, bool fast) {
    auto& p = rig.player();
    p.bank_devices.clear();
    for (int i = 13; i > 0; --i) p.bank_devices.push_back({3, i});
    open(rig, "BANK");
    rig.press(b::down);
    rig.press(b::a, 60);
    Timing t;
    constexpr auto list = "i_stcursor01";
    for (; t.open < 180 && cursor(rig, list, 12) != 0; ++t.open) rig.step(t.open < 3 ? b::a : 0u);
    check(t.open < 180, "bank list opens");
    rig.idle(30);
    if (fast) {
        auto tap = [&](int steps, std::uint32_t button, float stick) {
            auto pads = rig.pads(button);
            pads[0].left.y = stick;
            for (int i = 0; i < steps; ++i) rig.step(pads);
            rig.step(); // one neutral sample must allow an immediate second tap
        };
        for (int steps : {5, 6, 9, 15, 29, 30}) { // A tap up to half a second gives one move.
            tap(steps, b::down, steps == 6 ? -1.f : 0.f);
            check(cursor(rig, list) == 1, "one row per D-pad tap");
            tap(steps, 0, 1.f);
            check(cursor(rig, list) == 0, "one row per stick tap");
        }
        tap(9, b::up, 0.f);
        check(cursor(rig, list) == 11, "a held tap wraps only once");
        tap(9, 0, -1.f);
        check(cursor(rig, list) == 0, "a held stick tap wraps only once");
        tap(5, b::down, 0.f);
        tap(5, b::down, 0.f);
        check(cursor(rig, list) == 2, "two distinct taps take two steps");
        tap(5, b::up, 0.f);
        tap(5, b::up, 0.f);
        check(cursor(rig, list) == 0, "two taps back to the start");
        tap(150, b::down, 0.f);
        check(cursor(rig, list) == 11, "a held D-pad stops at the last item");
        tap(6, b::down, 0.f);
        check(cursor(rig, list) == 0, "a fresh press can wrap after a hold");
        tap(6, b::up, 0.f);
        tap(150, 0, 1.f);
        check(cursor(rig, list) == 0, "a held stick stops at the first item");
        rig.idle(12);
    }
    for (; t.scroll < 180 && cursor(rig, list) != 7; ++t.scroll) {
        rig.step(b::down);
        if (fast && t.scroll < 30) check(cursor(rig, list) == 1, "no repeat in the first half second");
        if (fast && t.scroll == 30) check(cursor(rig, list) == 2, "first repeat after thirty steps");
        if (fast && t.scroll == 36) check(cursor(rig, list) >= 3, "fast scrolling resumes after the first repeat");
    }
    check(t.scroll < 180, "hold Down through seven rows");
    rig.idle(30);
    rig.press(b::right);
    check(cursor(rig, list, 1) == 0, "the last page has one row");
    rig.press(b::x);
    check(p.bank_devices[12].favorite == fast, "only fast menus mark the bank's hovered row");
    rig.press(b::right);
    check(cursor(rig, list, fast ? 12 : 1) == 0, "page wrap is optional");
    if (fast) {
        rig.press(b::up);
        check(cursor(rig, list) == 11, "first row wraps to last");
        rig.press(b::down);
        check(cursor(rig, list) == 0, "last row wraps to first");
        rig.press(b::left);
        check(cursor(rig, list, 1) == 0, "first page wraps to last");
        rig.press(b::right);
    }
    rig.press(b::y);
    check(p.bank_devices.front().record == (fast ? 1 : 13) && p.bank_devices.front().favorite == fast,
          "Y sorts only in fast mode");
    const auto old_count = p.devices.size();
    rig.press(b::a, 90);
    check(p.bank_devices.size() == 12 && p.devices.size() == old_count + 1 && p.devices.back().record == 1 &&
          p.devices.back().favorite == fast, "the shown copy moves with its favorite");
    close(rig);
    return t;
}

void bits(Rig& rig, bool fast) {
    auto& p = rig.player();
    p.bits = 320;
    p.bank_bits = 9999935;
    open(rig, "BANK");
    rig.press(b::a, 60);
    rig.press(b::down);
    rig.press(b::a, 90);
    check(cursor(rig, "i_stcursor03") == 6, "deposit editor opens");
    rig.press(b::y);
    rig.press(b::y);
    rig.press(b::y);
    rig.press(b::a, 60);
    if (fast) rig.press(b::a, 90);
    check(p.bank_bits == (fast ? 9999999 : 9999935) && p.bits == (fast ? 256 : 320), "Y deposits only what fits");
    close(rig);
    if (!fast) return;
    p.stowed_bits = 100;
    open(rig, "BANK");
    rig.press(b::down);
    rig.press(b::a, 60);
    rig.press(b::down);
    rig.press(b::a, 90);
    rig.press(b::y);
    rig.press(b::a, 60);
    rig.press(b::a, 90);
    check(p.bits == 9999999 && p.bank_bits == 256 && p.stowed_bits == 0, "withdrawal respects wallet and trip balance");
    close(rig);
}

void merchants() {
    using quick::Service;
    for (const int kind : {0, 1, 2}) {
        const int lows[] = {0, 1, 31, 101, 501, 1000};
        const int highs[] = {0, 30, 100, 500, 999, 1000};
        for (int i = 0; i < 6; ++i)
            check(device_grade({kind, 1, false, 0, lows[i]}) == i && device_grade({kind, 1, false, 0, highs[i]}) == i,
                  "color thresholds match for weapons, cores and boards");
    }
    for (const auto& d : {ItemDevice{0, 276}, ItemDevice{1, 31}, ItemDevice{2, 44}, ItemDevice{3, 1}})
        check(device_grade({d.type, d.record, false, 0, 1000}) == 0, "unidentified gear and chips pay no X-Data");

    Engine e{dw4::MountedResources{}};
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 3;
    e.set_online(rules);
    auto& p = e.get<GameSystem>()->players[1];
    p.joined = true;
    p.xdata = 9984;
    quick::Merchant shop;
    const int values[] = {1, 31, 101, 501, 1000};
    for (int i = 0; i < 5; ++i) {
        p.devices.push_back({1, 1, false, 3, values[i]});
        check(shop.confirm(e, 1, Service::salvage, 0, p.devices[0].pack(), i + 1), "each color pays its grade");
    }
    check(p.xdata == 9999 && p.devices.empty() && shop.count() == 0, "X-Data reaches its cap without reversible receipts");
    const ItemDevice piece{1, 2, false, 5, 1000};
    p.devices = {piece};
    p.xdata = 9995;
    check(!shop.confirm(e, 1, Service::salvage, 0, piece.pack(), 5) && p.xdata == 9995 && p.devices.size() == 1,
          "never lose an item when not all X-Data fits");
    p.xdata = 50;
    p.main_slot[0] = 0;
    check(!shop.offer(e, 1, Service::salvage, 0).allowed, "equipped slot protects even a stale flag");
    p.main_slot[0] = -1;
    p.devices[0].favorite = true;
    check(!shop.offer(e, 1, Service::salvage, 0).allowed, "favorite cannot be salvaged");
    p.devices[0].favorite = false;
    p.devices[0].rank = 2;
    check(!shop.confirm(e, 1, Service::salvage, 0, piece.pack(), 5) && p.xdata == 50, "changed Mods invalidate confirmation");
    p.devices[0] = piece;
    p.bits = 9999998;
    check(!shop.confirm(e, 1, Service::sell, 0, piece.pack(), 2) && p.devices.size() == 1, "changed payment invalidates sale");
    check(shop.confirm(e, 1, Service::sell, 0, piece.pack(), 1) && p.bits == 9999999 && shop.count() == 1,
          "buyback uses actual proceeds");
    p.bits = 0;
    check(!shop.confirm(e, 1, Service::buyback, 0, piece.pack(), 1) && p.devices.empty(), "insufficient funds");
    p.bits = 3;
    p.devices.resize(GameSystem::kFolderDevices);
    check(!shop.confirm(e, 1, Service::buyback, 0, piece.pack(), 1) && p.bits == 3 && shop.count() == 1,
          "a full folder does not spend Bits or lose the receipt");
    p.devices.clear();
    check(shop.confirm(e, 1, Service::buyback, 0, piece.pack(), 1) &&
          !shop.confirm(e, 1, Service::buyback, 0, piece.pack(), 1) && p.bits == 2 &&
          p.devices.size() == 1 && p.devices.front().pack() == piece.pack(), "the exact item is returned just once");
    const int price = shop.offer(e, 1, Service::sell, 0).price;
    check(shop.confirm(e, 1, Service::sell, 0, piece.pack(), price), "resale works");
    shop.finish(e, 1);
    check(!shop.confirm(e, 1, Service::buyback, 0, piece.pack(), price) && p.devices.empty(), "no buyback after leaving");

    p.devices = {piece, {0, 266, true, 1, 0, true}, {3, 60, true}, {1, 1, true, 3}, {3, 10, true},
                 {2, 1, true}, {0, 267, true, 1}, {3, 62, false, 1}, {0, 268, true}};
    p.power_socket = {1, 6, 8};
    p.power_pocket[0] = 2;
    p.main_slot[0] = 3;
    p.main_pocket[0] = 4;
    p.sub_slot[0] = 5;
    auto kept = words(p.devices);
    kept.erase(kept.begin());
    check(shop.confirm(e, 1, Service::salvage, 0, piece.pack(), 5) && words(p.devices) == kept &&
          p.power_socket == std::vector<int>{0, 5, 7} && p.power_pocket[0] == 1 && p.main_slot[0] == 2 &&
          p.main_pocket[0] == 3 && p.sub_slot[0] == 4 && p.devices[0].favorite && weapon_medals::marked(p.devices[6]),
          "all surviving copies stay in order with their sockets, Mods, reserve medal and favorite");
}

void seller(Rig& rig) {
    auto& p = rig.player();
    auto& e = *rig.engine;
    const auto before = p.devices.size();
    p.devices.push_back({1, 1, false, 2, 100});
    const int row = int(before);
    const auto sale = quick::quote(e, 0, row);
    check(sale.allowed && sale.price > 2 && !quick::quote(e, 0, -1).allowed && !quick::quote(e, 5, row).allowed,
          "quote: sellable board, invalid row and invalid player");
    check(!quick::sell(e, 0, p.power_socket[0]), "equipped weapon stays");
    p.bits = 9999997;
    open(rig, "WPU");
    rig.press(b::down);
    rig.press(b::a, 60);
    rig.press(b::a, 90);
    for (int i = 0; i < row; ++i) rig.press(b::down, 20);
    check(cursor(rig, "i_stcursor01") == row, "pointing at the spare board");
    rig.press(b::x);
    check(p.devices.back().favorite && !quick::sell(e, 0, row), "favorite cannot be sold");
    rig.press(b::a, 60);
    check(cursor(rig, "i_stcursor01") == row, "favorite's line immediately refuses A");
    rig.press(b::x);
    rig.press(b::a, 60);
    check(cursor(rig, "i_stmesscr", 2) == 0, "unmarked line opens the sole confirmation");
    rig.press(b::b, 90);
    check(p.devices.size() == before + 1 && p.bits == 9999997, "cancellation leaves the item and Bits alone");
    rig.press(b::a, 60);
    int earned = 0;
    for (int i = 0; i < 100; ++i) {
        rig.step(i < 3 ? b::a : 0u);
        for (const auto& event : rig.events)
            if (event.kind == PortEvent::Kind::bits_earned && event.slot == 0) earned += event.value;
    }
    check(p.devices.size() == before && p.bits == 9999999 && earned == 0, "two Bits credited, reversible sale not yet counted");
    for (int i = 0; i < 800 && rig.window(); ++i) {
        rig.step(i % 80 < 3 ? b::b : 0u);
        for (const auto& event : rig.events)
            if (event.kind == PortEvent::Kind::bits_earned && event.slot == 0) earned += event.value;
    }
    check(!rig.window() && earned == 2, "shop reports only the two Bits that fit on exit");
}

void shop_services(const std::filesystem::path& data, bool fast) {
    Rig rig(data, fast ? "fast_merchant" : "merchant");
    if (fast) rig.engine->cheats().play_rules = play_rule::kQuickMenus | play_rule::kSkipFilm;
    if (!check(rig.enter("stagml12"), "enter the shop area")) return;
    auto& p = rig.player();
    p.bits = 300;
    p.xdata = 7;
    const ItemDevice spare{1, 1, false, 2, 501};
    const int row = int(p.devices.size());
    p.devices.push_back(spare);
    const auto first = rig.log.size();
    rig.keep_prints = true;
    open(rig, "WPU");
    rig.press(b::down);
    rig.press(b::a, 90); // Sell
    rig.press(b::a, 90); // Devices
    for (int i = 0; i < row; ++i) rig.press(b::down);
    rig.press(b::a, 90);
    if (!fast) rig.press(b::a, 90);
    rig.press(b::a, 90);
    check(int(p.devices.size()) == row && p.bits > 300, "sold spare");
    rig.press(b::b, 100);
    rig.press(b::down);
    rig.press(b::down);
    check(cursor(rig, "i_stmesscr", 3) == 2, "third Sell option reachable");
    rig.press(b::a, 90);
    check(cursor(rig, "i_stmesscr", 2) == 0, "buyback offered");
    rig.press(b::a, 90);
    rig.press(b::a, 90);
    check(cursor(rig, "i_stmesscr", 2) == 1, "buyback defaults to cancel");
    rig.press(b::up);
    rig.press(b::a, 140);
    check(int(p.devices.size()) == row + 1 && p.devices.back().pack() == spare.pack() && p.bits == 300, "buyback restores gear");
    check(cursor(rig, "i_stmesscr", 2) == 1, "empty buyback goes back to salvage");
    rig.press(b::a, 90);
    for (int i = 0; i < row; ++i) rig.press(b::down);
    rig.press(b::a, 90);
    check(cursor(rig, "i_stmesscr", 2) == 1, "destructive action defaults to cancel");
    rig.press(b::a, 90);
    check(int(p.devices.size()) == row + 1 && p.xdata == 7, "cancel leaves the item and X-Data alone");
    rig.press(b::a, 90);
    rig.press(b::up);
    rig.press(b::a, 90);
    check(int(p.devices.size()) == row && p.xdata == 11 && p.bits == 300, "salvage awards four X-Data for orange");
    close(rig);

    // The test injects the NPC's GENERATE command directly. Re-create that
    // command, then replay the same pads from the first open frame.
    Rig replay(data, fast ? "fast_merchant_replay" : "merchant_replay");
    if (fast) replay.engine->cheats().play_rules = play_rule::kQuickMenus | play_rule::kSkipFilm;
    if (!check(replay.enter("stagml12"), "re-enter for receipt replay")) return;
    auto& other = replay.player();
    other.bits = 300;
    other.xdata = 7;
    other.devices.push_back(spare);
    Packet request;
    request.ints = {0};
    request.strings = {"WPU"};
    replay.engine->messenger().send(*replay.engine, "SUBWND", std::nullopt, -1, "GENERATE", request);
    int differences = 0, earned = 0;
    for (auto i = first; i < rig.log.size(); ++i) {
        const auto& tick = rig.log[i];
        replay.step(tick.pads, tick.travel);
        if (replay.engine->net_fingerprint() != tick.print) ++differences;
        for (const auto& event : replay.events)
            if (event.kind == PortEvent::Kind::bits_earned) earned += event.value;
    }
    check(differences == 0 && !replay.window() && words(other.devices) == words(p.devices) &&
          other.bits == p.bits && other.xdata == p.xdata && earned == 0,
          "replaying shop inputs matches every network fingerprint, both currencies and all copies without farming Bits");
}

void lab(Rig& rig) {
    auto& e = *rig.engine;
    const int before = rig.player().stats.species;
    rig.sys().cheat_form(0, 3);
    open(rig, "LABO");
    rig.press(b::a, 90);
    rig.press(b::a);
    rig.press(b::b, 90);
    check(rig.player().stats.species == before && cursor(rig, "i_stcursor01") == 0, "cancel digivolution");
    rig.press(b::a);
    rig.press(b::a, 120);
    if (!check(rig.player().stats.species == 3, "one confirmation chooses the new form")) return;
    if (cursor(rig, "i_messky") >= 0) rig.press(b::a);
    if (cursor(rig, "i_messcr", 2) >= 0) {
        rig.press(b::down);
        rig.press(b::a, 90);
    }
    if (!check(cursor(rig, "i_messcr", 3) == 0, "back to the lab menu")) return;
    const auto serial = e.stage_snapshot()->serial;
    rig.press(b::b);
    if (cursor(rig, "i_messky") >= 0) rig.press(b::a);
    if (cursor(rig, "i_messcr", 2) >= 0) rig.press(b::a);
    bool film = false;
    for (int i = 0; i < 2400; ++i) {
        rig.step();
        film |= e.stage_name() == "stagml14";
        if (rig.settled() && e.stage_snapshot() && e.stage_snapshot()->serial != serial) break;
    }
    check(!film && rig.settled() && e.stage_snapshot() && e.stage_snapshot()->serial != serial &&
          e.stage_name() == "stagml12" && rig.player().stats.species == 3 && !e.flags()[364],
          "skip film reloads the Digi-Lab and leaves the new form playable");
}

// A complete saved set bypasses just the optional equipment prompt. Both
// the long dialogue and the fast one still go back to the lab main menu.
void restored_lab(const std::filesystem::path& data, bool fast) {
    Rig rig(data, fast ? "restored_fast_lab" : "restored_original_lab");
    auto& e = *rig.engine;
    if (fast) e.cheats().play_rules = play_rule::kQuickMenus;
    if (!check(rig.enter("stagml12"), "enter the lab for saved gear")) return;
    auto& p = rig.player();
    rig.sys().cheat_form(0, 3);
    const int best = rig.sys().strongest_weapon(e, 0, 3);
    if (!check(best >= 0, "test form has a weapon")) return;
    p.form_sets_on = true;
    p.form_sets[3][0].word = gear::key(*p.device(best));
    open(rig, "LABO");
    rig.press(b::a, 90);
    rig.press(b::a, 60);
    if (!check(cursor(rig, "i_stmesscr", 2) == 0, "first lab question")) return;
    rig.press(b::a, 90);
    if (!fast) {
        if (!check(cursor(rig, "i_stmessky") >= 0, "long lab transition")) return;
        rig.press(b::a, 60);
        if (!check(cursor(rig, "i_stmesscr", 2) == 0, "second question in original lab")) return;
        rig.press(b::a, 90);
        if (!check(cursor(rig, "i_stmessky") >= 0, "long lab success message")) return;
        rig.press(b::a, 120);
    }
    check(p.stats.species == 3 && p.power_socket[0] == best && cursor(rig, "i_messcr", 3) == 0,
          fast ? "complete gear returns straight to the fast lab menu" : "complete gear returns straight to the long lab menu");
}

// A rankless hand may hide an installed chip, but removing the last weapon
// with room for it must release that exact copy, even with no free bag space.
void orphaned_pockets(Rig& rig, const std::vector<int>& chips, bool medals_on) {
    auto& e = *rig.engine;
    auto& p = rig.player();
    p.main_slot = p.sub_slot = {-1};
    p.main_pocket.assign(5, -1);
    p.devices = {{0, 266, true, 3}, {0, 267, true}, {0, 268, false, 1},
                 {3, chips[0], true, 0, 0, true}, {3, chips[3], true}, {3, chips[1]}};
    p.devices.resize(GameSystem::kFolderDevices, ItemDevice{3, chips[0]}); // copies of the favorite, unmarked
    p.power_socket = {0, 1, -1};
    p.power_pocket = {3, -1, 4, -1, -1};
    rig.sys().recalc_player(e, 0);
    const auto full = p.devices;
    const auto bank = words(p.bank_devices);
    auto& menus = *e.get<SubWindowManager>();
    const auto hidden = [&] {
        return menus.cycle_weapon(e, 0, true) && p.power_socket == std::vector<int>{1, 0, -1} &&
               p.power_pocket == std::vector<int>{3, -1, 4, -1, -1} && p.devices[3].flag && p.devices[4].flag &&
               p.devices[3].rank == (medals_on ? 1 : 0);
    };
    if (!check(hidden(), "rank zero in hand, the ranked reserve still opens both pockets")) return;
    rig.sys().apply_record(e, 1, rig.sys().make_record(e, 0), false);
    check(words(rig.player(1).devices) == words(p.devices) && rig.player(1).power_pocket == p.power_pocket,
          "loading a lower hand rank preserves the reserve's valid chips and ownership");
    check(menus.cycle_weapon(e, 0, false) && p.power_socket[0] == 0 && words(p.devices) == words(full) &&
          p.power_pocket == std::vector<int>{3, -1, 4, -1, -1}, "switching back restores the original favorite and shared chip");
    if (!check(hidden(), "switch back to the rankless hand")) return;
    const std::array<int, 3> before{p.power_socket[0], p.power_socket[1], p.power_socket[2]};
    p.devices[0].flag = false;
    p.power_socket[1] = -1;
    const auto old_save = rig.sys().make_record(e, 0); // before the repair, as left by an older client
    weapon_medals::changed(e, p, before);
    auto released = full;
    released[0].flag = released[3].flag = released[4].flag = false;
    const auto intact = [&](const Slot& s) {
        return s.power_socket == std::vector<int>{1, -1, -1} && s.power_pocket == std::vector<int>(5, -1) &&
               words(s.devices) == words(released) && words(s.bank_devices) == bank;
    };
    check(intact(p), "last ranked weapon removed: free the two chips in place in the full folder, keep the favorite");
    check(rig.sys().device_may_leave(e, 0, 4) && rig.sys().device_may_leave(e, 0, 3, true) &&
          !rig.sys().device_may_leave(e, 0, 3) && !quick::sell(e, 0, 3), "released chips can be banked, the favorite remains protected");
    rig.sys().apply_record(e, 1, old_save, false);
    check(intact(rig.player(1)), "loading a stranded pocket from an old save repairs it without losing or duplicating a chip");

    // A surviving rank-one weapon still opens pocket one, even when it is
    // in reserve. Its own waiting medal must also survive the cleanup.
    p.devices = full;
    p.devices[2].flag = true;
    p.devices[5].rank = medals_on ? 2 : 0;
    p.power_socket = {1, 0, 2};
    p.power_pocket = {3, -1, 4, -1, -1};
    p.devices[0].flag = false;
    p.power_socket[1] = -1;
    weapon_medals::changed(e, p, {1, 0, 2});
    check(p.power_pocket == std::vector<int>{3, -1, -1, -1, -1} && p.devices[3].flag && p.devices[3].favorite &&
          !p.devices[4].flag && p.devices[5].rank == (medals_on ? 2 : 0) && !p.devices[5].flag,
          "only pockets beyond the remaining rank are released, other reservations stay intact");
    check(menus.cycle_weapon(e, 0, true) && p.power_socket[0] == 2 && p.power_pocket[0] == (medals_on ? 5 : 3),
          "the remaining weapon still gets its own medal under new rules or the shared chip under original rules");
}

// Three real socket rotations, including an empty first pocket on a new
// weapon. A borrowed medal must not lose its owner when another is equipped.
void medals(const std::filesystem::path& data, bool fast) {
    Rig rig(data, fast ? "medals" : "original_medals");
    auto& e = *rig.engine;
    if (fast) e.cheats().play_rules = play_rule::kFightRules;
    if (!check(rig.enter("stagml12"), "enter the lobby to test medals")) return;
    auto& p = rig.player();
    const auto& db = *e.get<DatabaseManager>();
    std::vector<int> chips;
    for (const auto* tag : {"fire", "ice", "thunder"}) {
        for (int i = 0; i < db.rows("abChip"); ++i) {
            if (i == 185 || !db.number("abChip", i, "WU").value_or(0)) continue;
            if (db.text("abChip", i, "ZOKUSEI") == tag) {
                chips.push_back(i);
                break;
            }
        }
    }
    if (!check(chips.size() == 3, "three elemental weapon chips")) return;
    // The pocket editor rejects two chips raising the same attribute. Pick
    // a compatible shared chip instead of two grades of the same medal.
    for (int i = 0; i < db.rows("abChip"); ++i) {
        if (i == 185 || !db.number("abChip", i, "WU").value_or(0)) continue;
        bool overlap = false;
        for (const char* stat : {"TSUYOSA", "KASHIKOSA", "SEISHIN", "SUBAYASA", "RES_FIRE", "RES_ICE",
                                 "RES_THUNDER", "RES_DARK", "CHIMEIRITSU", "HPDRAIN", "MPDRAIN", "CHOHATURITSU"})
            if (db.number("abChip", i, stat).value_or(0) > 0)
                for (int chip : chips)
                    if (db.number("abChip", chip, stat).value_or(0) > 0) overlap = true;
        if (!overlap && std::find(chips.begin(), chips.end(), i) == chips.end()) {
            chips.push_back(i);
            break;
        }
    }
    if (!check(chips.size() == 4, "compatible shared weapon chip")) return;
    p.devices = {{0, 266, true, 5}, {0, 267, true, 1}, {0, 268, true, 5},
                 {3, chips[0], true}, {3, chips[1]}, {3, chips[2]}, {3, chips[3], true}};
    p.power_socket = {0, 1, 2};
    p.power_pocket = {3, 6, -1, -1, -1};
    rig.sys().recalc_player(e, 0);
    const auto rotate = [&](bool next, int weapon, int chip) {
        const auto ok = e.get<SubWindowManager>()->cycle_weapon(e, 0, next);
        check(ok && p.power_socket[0] == weapon && p.power_pocket[0] == chip && p.devices[std::size_t(chip)].flag &&
              p.power_pocket[1] == 6 && p.devices[6].flag, "rotate to " + std::to_string(weapon) + ", medal " + std::to_string(chip));
    };
    rotate(true, 1, 3);
    check(p.devices[3].rank == (fast ? 2 : 0), "the borrowed medal keeps its first weapon's socket");
    if (!fast) {
        p.devices[4].rank = 2;
        rotate(false, 0, 3);
        check(p.devices[4].rank == 2, "original rules leave the waiting marker unread");
        orphaned_pockets(rig, chips, false);
        return;
    }
    const auto replace = [&](int chip) {
        p.devices[std::size_t(p.power_pocket[0])].flag = false;
        p.power_pocket[0] = chip;
        p.devices[std::size_t(chip)].flag = true;
    };
    replace(4);
    check(weapon_medals::first(e, p, 2) == 3 && weapon_medals::first(e, p, 1) == 4,
          "the first weapon has a medal, the other unassigned socket borrows the active one");
    check(!rig.sys().device_may_leave(e, 0, 3) && rig.sys().device_may_leave(e, 0, 3, true) &&
          !quick::sell(e, 0, 3), "a waiting medal can be banked but not sold, dropped or given");
    rotate(true, 2, 4);
    replace(5);
    rotate(true, 0, 3);
    rotate(false, 2, 5);
    rotate(false, 1, 4);
    rotate(false, 0, 3);
    check(!p.devices[4].flag && !p.devices[5].flag && p.devices[4].rank == 1 && p.devices[5].rank == 2,
          "complete round trips preserve the two reserve medals");
    const auto record = rig.sys().make_record(e, 0);
    const auto file = dw4::save::write_file({}, std::span(&record, 1));
    const auto saved = dw4::save::read_file(file);
    if (check(bool(saved) && !saved->empty(), "an ordinary memory card record loads")) {
        rig.sys().apply_record(e, 1, saved->at(0), false);
        const auto& copy = rig.player(1);
        check(words(copy.devices) == words(p.devices) && copy.power_pocket == p.power_pocket &&
              copy.power_socket == p.power_socket, "the equipment flags and waiting medals survive saving");
    }
    p.devices[1].rank = 0;
    p.devices[4].rank = 0;
    rotate(true, 1, 3);
    rotate(true, 2, 5);
    rotate(true, 0, 3);
    check(!p.devices[4].flag && !p.devices[4].rank, "rank zero borrows but never claims a chip");
    quick::sort_folder(p, true);
    const auto* reserve = p.device(weapon_medals::first(e, p, 2));
    check(reserve && reserve->record == chips[2] && reserve->rank == 2, "sorting follows the chip, not its index");
    const std::array<int, 3> before{p.power_socket[0], p.power_socket[1], p.power_socket[2]};
    p.devices[std::size_t(before[2])].flag = false;
    p.power_socket[2] = -1;
    weapon_medals::changed(e, p, before);
    check(std::none_of(p.devices.begin(), p.devices.end(), weapon_medals::marked), "removing a weapon releases its medal");
    orphaned_pockets(rig, chips, true);
}

Timing walk(const std::filesystem::path& data, bool fast) {
    Rig rig(data, fast ? "quick_menus" : "original_menus");
    if (fast) rig.engine->cheats().play_rules = play_rule::kQuickMenus | play_rule::kSkipFilm;
    if (!check(rig.enter("stagml12"), "enter the lobby")) return {};
    const auto timing = bank(rig, fast);
    bits(rig, fast);
    if (fast) {
        seller(rig);
        lab(rig);
    }
    return timing;
}
} // namespace

int main(int argc, char** argv) {
    try {
        shared_medal();
        merchants();
        lists();
        clocks();
        const auto data = test_data(argc, argv);
        if (!data.empty()) {
            shop_services(data, false);
            shop_services(data, true);
            medals(data, false);
            medals(data, true);
            restored_lab(data, false);
            restored_lab(data, true);
            const auto original = walk(data, false);
            const auto fast = walk(data, true);
            std::cout << "Bank opening " << original.open << " -> " << fast.open << ", seven rows "
                      << original.scroll << " -> " << fast.scroll << " frames\n";
            check(fast.open <= original.open && fast.scroll - 30 < original.scroll,
                  "fast opening and scrolling after the deliberate initial hold");
        } else std::cout << "No game data, menu walks skipped\n";
        return finish("quick menus");
    } catch (const std::exception& e) {
        std::cerr << "quick menus: " << e.what() << '\n';
        return 1;
    }
}
