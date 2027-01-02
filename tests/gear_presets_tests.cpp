#include "gear_book.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/weapon_medals.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
using namespace dw4::engine;
using namespace dw4::engine::gear;
namespace book = dw4::game::gear_book;
namespace fs = std::filesystem;
int count = 0;
void require(bool ok, const std::string& reason) {
    ++count;
    if (!ok) throw std::runtime_error(reason);
}

void files() {
    Player p;
    p.unique = 123;
    p.stats.species = 16;
    p.devices = {{0, 7, true, 2, 9}, {0, 7, true, 2, 9, true}, {1, 0, true, 1, 10}, {3, 5, true}};
    p.power_socket = {1, 0, -1};
    p.main_slot = {2};
    p.power_pocket[0] = 3;
    p.joined = p.stats.ready = true;
    auto preset = capture(p);
    Outfit out{};
    require(valid(preset) && preset.pieces[0].ordinal == 1 && preset.pieces[1].ordinal == 0, "two copies");
    require(resolve(p, preset, out).empty() && out == worn(p), "identity");
    p.devices[1].favorite = false;
    std::swap(p.devices[0], p.devices[2]);
    require(resolve(p, preset, out).empty() && out.layout[3] == 0 && out.layout[0] != out.layout[1], "reordered inventory");
    p.devices.pop_back();
    auto old = out;
    require(!resolve(p, preset, out).empty() && old == out, "missing chip, no partial write");
    const auto dir = fs::temp_directory_path() / ("dw4-gear-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto path = book::file(dir, p, 1);
    require(book::file(dir, p, -1).empty() && book::file(dir, p, book::kCount).empty(), "slot limits");
    p.stats.species = 7;
    require(book::file(dir, p, 1) != path && !resolve(p, preset, out).empty(), "distinct species");
    p.stats.species = 16;
    p.unique++;
    require(book::file(dir, p, 1) != path && !resolve(p, preset, out).empty(), "distinct character");
    const book::Entry entry{"Boss run", preset};
    require(book::save(path, entry) && book::load(path) == entry, "read and write");
    const auto priorities = book::order_file(dir, p);
    auto order = default_order;
    std::swap(order[0], order[2]);
    require(book::load_order(priorities) == default_order && book::save_order(priorities, order) &&
            book::load_order(priorities) == order, "local Mod priority round trip");
    const auto old_order = order;
    std::rotate(order.begin() + 1, order.begin() + 2, order.end());
    auto backup = priorities;
    backup += ".bak";
    require(book::save_order(priorities, order) && book::load_order(book::order_file(dir, p)) == order &&
            book::load_order(backup) == old_order, "persist reordered priorities on a second launch");
    const auto other_box = dir / "box-2" / "gear";
    require(book::save_order(book::order_file(other_box, p), old_order) &&
            book::load_order(book::order_file(other_box, p)) == old_order &&
            book::load_order(book::order_file(dir, p)) == order, "same character ids in two folders remain isolated");
    auto invalid_order = order;
    invalid_order[1] = invalid_order[0];
    require(!book::save_order(priorities, invalid_order) && book::load_order(priorities) == order, "reject duplicate effect");
    {
        std::ofstream corrupt(priorities, std::ios::trunc | std::ios::binary);
        corrupt.write(reinterpret_cast<const char*>(invalid_order.data()), invalid_order.size());
    }
    require(book::load_order(priorities) == default_order && book::save_order(priorities, order),
            "duplicate effect in an otherwise complete file is ignored");
    invalid_order[1] = 255;
    require(!valid_order(invalid_order) && !book::save_order({}, order), "no invalid id or empty path");
    require(book::load_order(book::order_file(dir / "other", p)) == default_order &&
            book::order_file({}, p).empty(), "account and session isolation");
    --p.unique;
    require(book::order_file(dir, p) != priorities, "order is character specific");
    for (int i = 0; i < book::kCount; ++i) {
        const auto local = book::file(dir, p, i);
        const book::Entry set{"Loadout " + std::to_string(i + 1), preset};
        require(book::save(local, set) && !book::load(book::file(other_box, p, i)) &&
                book::load(local) == set, "private preset " + std::to_string(i + 1));
    }
    require(book::save(path, entry), "restore test entry");
    ++p.unique;
    --p.stats.species;
    require(book::order_file(dir, p) != priorities, "order is form specific");
    ++p.stats.species;
    { std::ofstream append(priorities, std::ios::app | std::ios::binary); append.put('x'); }
    require(book::load_order(priorities) == default_order, "oversize priorities fall back to default");
    fs::resize_file(priorities, order.size() - 1);
    require(book::load_order(priorities) == default_order, "truncated priorities fall back to default");
    require(!book::save(path, {"", preset}) && !book::save(path, {std::string(33, 'a'), preset}), "invalid names");
    auto bad = preset;
    bad.pieces[1] = bad.pieces[0];
    require(!book::save(path, {"invalid", bad}) && book::load(path) == entry, "repeated piece, keep old file");
    { std::ofstream append(path, std::ios::app | std::ios::binary); append.put('x'); }
    require(!book::load(path), "trailing byte");
    fs::resize_file(path, 11);
    require(!book::load(path), "truncated");
    fs::remove_all(dir);
    book::History actions{{1, 0, old}, {2, 1, old}};
    for (int bad = 0; bad < 4; ++bad) {
        auto wrong = actions;
        if (bad == 0) wrong.back().outfit.medals[0] = 36;
        if (bad == 1) wrong.back().slot = 4;
        if (bad == 2) wrong.back().outfit.layout[0] = -1;
        if (bad == 3) wrong.back().after = 0;
        std::vector<std::uint8_t> raw;
        StateArchive invalid(raw);
        bool failed = false;
        try { book::archive(invalid, wrong, 2); } catch (const std::runtime_error&) { failed = true; }
        require(failed, "reject malformed equipment action");
    }
    std::vector<std::uint8_t> bytes;
    StateArchive writer(bytes);
    book::archive(writer, actions, 2);
    book::History copy;
    StateArchive reader{std::span<const std::uint8_t>(bytes)};
    book::archive(reader, copy, 2);
    require(reader.at_end() && copy == actions, "sparse actions round trip");
    for (int i = 0; i < 2; ++i) {
        if (i) bytes.pop_back();
        StateArchive invalid{std::span<const std::uint8_t>(bytes)};
        bool failed = false;
        try { book::archive(invalid, copy, i ? 2 : 1); } catch (const std::exception&) { failed = true; }
        require(failed, "refuse out of range and truncated actions");
    }
}
void game(const fs::path& data, const char* stage) {
    auto owner = std::make_unique<Engine>(data);
    auto& e = *owner;
    CardSetting none;
    none.mode = CardSetting::Mode::none;
    e.set_card_setting(0, none);
    e.set_card_setting(1, none);
    e.cheats().fast_loading = true;
    e.cheats().play_rules = play_rule::kFightRules;
    auto& sys = *e.get<GameSystem>();
    sys.direct_start = true;
    auto& p = sys.players[0];
    p.digimon = "p_agumon";
    p.joined = true;
    sys.ninzu = 1;
    e.request_stage(stage);
    std::array<dw4::PadSample, 4> pads{};
    pads[0].connected = true;
    for (int i = 0; i < 6000 && (i < 300 || !availability(e, 0).empty()); ++i) {
        pads[0].buttons = i > 320 && i % 10 < 3 ? dw4::pad_button::a : 0;
        e.step(pads);
        if (!e.held()) e.traverse_scene();
    }
    const auto reason = availability(e, 0);
    if (!reason.empty()) {
        auto* actor = e.get<ModelCtrlManager>()->player(0);
        std::cerr << "window " << e.get<SubWindowManager>()->window_open() << " actor flags " << (actor && actor->generated)
                  << (actor && actor->frozen) << (actor && actor->control_enabled) << '\n';
    }
    require(reason.empty(), "setup " + e.stage_name() + " " + reason);
    require(!availability(e, 1).empty() && !availability(e, -1).empty(), "no inactive player");
    auto* db = e.get<DatabaseManager>();
    require(p.devices.size() == 3, "starter folder");
    for (const auto& d : p.devices)
        require(!describe(*db, &d).starts_with('?') && !describe(*db, &d).starts_with(' '), "drop the icon prefix");
    int grades = 0;
    for (int i = 0; i < db->rows("weapon"); ++i) {
        if (db->text("weapon", i, "NAME").find("\x83\xBF") == std::string::npos) continue;
        ItemDevice weapon{0, i};
        require(describe(*db, &weapon).find("Alpha") != std::string::npos, "distinguish Greek grades");
        ++grades;
    }
    require(grades > 0, "observed Alpha weapons");
    int chip = -1;
    for (int i = 0; i < db->rows("abChip"); ++i)
        if (db->number("abChip", i, "WU").value_or(0) && db->number("abChip", i, "TSUYOSA").value_or(0)) { chip = i; break; }
    require(chip >= 0, "red chip");
    p.devices[0].rank = 2;
    p.devices[0].favorite = true;
    p.devices.push_back({3, chip, true});
    p.devices.push_back({3, chip, false});
    p.power_pocket[0] = 3;
    sys.recalc_player(e, 0);
    auto saved = capture(p);
    const auto first = current(p);
    const auto initial = numbers(e, p, true);
    auto next = first;
    std::swap(next[0], next[1]);
    const auto before = e.fingerprint();
    const auto projected = preview(e, p, next, true);
    const auto hand = weapon_view(e, p, 0, first[0]);
    const auto other = weapon_view(e, p, 0, first[1]);
    const auto reverse = weapon_view(e, p, 1, first[0]);
    require(hand && hand->layout == first && hand->switching && hand->free() == 1 &&
            hand->capacity == 2 && !hand->sleeping && hand->occupied == 1, "active Mod capacity");
    require(other && other->switching && other->layout == next &&
            other->sleeping == (p.devices[first[1]].rank == 0 ? 1 : 0), "alternate slot keeps shared pocket");
    require(reverse && reverse->layout == first, "compare from a different base");
    require(hand->skill >= 0 && hand->skill < 6 && hand->trained == p.stats.skill[hand->skill] &&
            hand->required == db->number("weapon", p.devices[first[0]].record, "SKILLPOINT").value_or(-1),
            "weapon requirements match the database");
    require(!weapon_view(e, p, 0, 3) && !weapon_view(e, p, 3, 0) && !weapon_view(e, p, 0, -1) &&
            !weapon_view(e, p, -1, 0) && !weapon_view(e, p, 2, 9999), "reject invalid weapon choices");
    auto bag = p;
    bag.devices.push_back({0, 276});
    require(!weapon_view(e, bag, 0, 5), "unidentified weapon stays hidden");
    auto loose = p.devices[first[0]];
    loose.flag = false;
    bag.devices.push_back(loose);
    const auto replacement = weapon_view(e, bag, 1, 6);
    auto replaced = next;
    replaced[0] = 6;
    replaced[5] = -1;
    require(replacement && replacement->layout == replaced && !replacement->switching &&
            replacement->free() == 2 && !replacement->sleeping && current(bag) == first, "loose weapon clears only its own Mod bank");
    require(e.fingerprint() == before && current(p) == first, "preview has no effect");
    {
        auto test = p;
        // One free weapon pocket competing with one free Core pocket,
        // both accepting Wisdom and Spirit. No duplicate copy of either.
        int core = -1;
        for (int i = 0; i < db->rows("armor1"); ++i)
            if (i != 31 && db->number("armor1", i, "LVPOINT").value_or(1000) <= p.stats.level) { core = i; break; }
        require(core >= 0, "starter Core in equipment table");
        test.power_socket = {0, -1, -1};
        test.devices.resize(1);
        test.devices[0].rank = 1;
        test.devices.push_back({1, core, true, 1});
        test.devices.push_back({3, 0});
        test.devices.push_back({3, 15, false, 0, 0, true});
        test.main_slot = {1};
        test.sub_slot = {-1};
        test.power_pocket.assign(5, -1);
        test.main_pocket.assign(5, -1);
        const auto initial_gear = worn(test);
        const auto standard = suggest(e, test);
        auto priority = default_order;
        const auto wisdom = suggest_ordered(e, test, priority, false);
        require(wisdom.layout[10] == 2 && wisdom.layout[5] == 3 && validate(e, test, wisdom).empty(),
                "selected Wisdom goes to Core before weapon");
        std::swap(priority[1], priority[2]);
        const auto spirit = suggest_ordered(e, test, priority, false);
        require(spirit.layout[10] == 3 && spirit.layout[5] == 2 && validate(e, test, spirit).empty(),
                "dragging Spirit above Wisdom changes both allocations");
        priority[0] = 255;
        require(suggest_ordered(e, test, priority, false) == initial_gear && worn(test) == initial_gear &&
                suggest(e, test) == standard && e.fingerprint() == before, "preview is local and invalid order is harmless");
        test.power_pocket[0] = 2;
        test.devices[2].flag = true;
        require(suggest_ordered(e, test, default_order, true).layout[5] == 2 &&
                suggest_ordered(e, test, default_order, false) == wisdom, "preserve installed Mods only on request");
        test.devices[0].rank = 3;
        test.devices[1].rank = 0;
        test.devices.push_back({3, 0, false, 0, 0, true});
        const auto duplicates = suggest_ordered(e, test, default_order, false);
        require(duplicates.layout[5] == 4 && duplicates.layout[6] == 3 && duplicates.layout[7] == -1 &&
                validate(e, test, duplicates).empty(), "prefer a favorite copy and never duplicate an effect in the same pocket");
    }
    auto result = gear::equip(e, 0, {next});
    require(result.empty(), "apply rotated " + result);
    require(p.power_pocket[0] == 3 && p.devices[3].flag && p.devices[0].favorite, "inactive mods stay in place");
    require(projected.strength == p.stats.tsuyosa && projected.hp == p.max_hp && projected.delay == p.stats.attack_delay, "preview equals worn");
    auto invalid = next;
    invalid[1] = invalid[0];
    const auto untouched = e.fingerprint();
    require(!gear::equip(e, 0, {invalid}).empty(), "no reused weapon");
    invalid = first;
    invalid[6] = 4;
    require(!gear::equip(e, 0, {invalid}).empty(), "no repeated effect");
    invalid[6] = 99;
    require(!gear::equip(e, 0, {invalid}).empty() && untouched == e.fingerprint(), "invalid transaction atomic");
    require(gear::equip(e, 0, {first}).empty() && initial == numbers(e,p,true), "restore values");
    Outfit target;
    require(resolve(p, saved, target).empty() && gear::equip(e, 0, target).empty(), "restore preset");
    p.devices[first[1]].rank = 1;
    target.medals[0] = 4;
    require(gear::equip(e, 0, target).empty() && weapon_medals::first(e, p, 1) == 4, "equip personal medal");
    auto reserve = capture(p);
    auto switch_view = weapon_view(e, p, 0, first[1]);
    require(switch_view && switch_view->layout[5] == 4, "switch preview uses the right personal medal");
    require(gear::equip(e, 0, {first}).empty() && !weapon_medals::marked(p.devices[4]), "release previous medal");
    require(resolve(p, reserve, target).empty() && gear::equip(e, 0, target).empty() && worn(p) == target,
            "restore reserve without persisting the temporary rank in its item key");
    auto borrowed = target;
    borrowed.medals[0] = first[5];
    require(gear::equip(e, 0, borrowed).empty() && valid(capture(p)), "active medal may be borrowed");
    const auto intact = e.fingerprint();
    borrowed.medals[1] = first[5];
    require(!gear::equip(e, 0, borrowed).empty() && e.fingerprint() == intact, "reject two owners of one medal");
    e.set_lan_session(true);
    require(!gear::equip(e, 0, target).empty(), "no LAN writes");
    e.set_lan_session(false);
    p.hp = 0;
    require(!gear::equip(e, 0, {first}).empty() && !p.hp, "no revive");
    p.hp = 1;
    require(!gear::equip(e, 0, {first}, true).empty(), "online guard cannot authorize offline");
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 1;
    e.set_online(rules);
    require(!gear::equip(e, 0, {first}).empty(), "no online mutation without visit confirmation");
    const auto online_before = e.fingerprint();
    require(!gear::equip(e, 0, {invalid}, true).empty() && online_before == e.fingerprint(), "online invalid set atomic");
    const auto applied = gear::equip(e, 0, {first}, true);
    require(applied.empty() && worn(p) == Outfit{first} && p.hp == 1, "confirmed private online home: " + applied);
    e.set_view_slot(1);
    require(!gear::equip(e, 0, target, true).empty() && worn(p) == Outfit{first}, "no writes to another player's slot");
    e.set_view_slot(0);
    rules.staff.pending.push_back({1, 0, std::uint8_t(StaffOpKind::best_equip)});
    e.set_online(rules);
    require(!gear::equip(e, 0, target, true).empty() && worn(p) == Outfit{first}, "do not race a queued staff op");
    rules.staff.pending.clear();
    rules.leaving = 1;
    e.set_online(rules);
    require(!gear::equip(e, 0, target, true).empty(), "no edits on departure");
    rules.leaving = 0;
    rules.present = 3;
    e.set_online(rules);
    require(!gear::equip(e, 0, target, true).empty() && worn(p) == Outfit{first}, "no shared writes");
}
} // namespace
int main(int argc, char** argv) try {
    files();
    if (argc > 1 && argv[1][0]) {
        game(argv[1], "stagml12");
        game(argv[1], "stagml11");
    } else std::cout << "No disc, skipping live stages\n";
    std::cout << "Gear tests: " << count << " checks passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "Gear test failed after " << count << ": " << e.what() << '\n';
    return 1;
}
