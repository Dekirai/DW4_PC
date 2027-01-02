#include "appearance.hpp"

#include "dw4/engine/weapon_fusion.hpp"

#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace dw4::engine;
using namespace dw4::game::appearance;
namespace fs = std::filesystem;
int checks{};
void check(bool ok, const char* text) {
    ++checks;
    if (!ok) throw std::runtime_error(text);
}

void files(const fs::path& folder) {
    Player p;
    p.name = u"../A?";
    check(file(folder, p).empty(), "no profile without character");
    p.unique = 300;
    const auto path = file(folder, p);
    check(path.parent_path() == folder, "no raw name path");
    p.name = u"Other";
    check(file(folder, p) != path, "same timestamp, different names");
    p.devices = {{0, 266}, {1, 21}, {0, 276}};
    p.bank_devices = {{0, 25}};
    Book book;
    check(book.learn(p, 266) && book.learn(p, 25), "folder and bank");
    check(!book.learn(p, 21) && !book.learn(p, 276) && !book.learn(p, 44), "no armor, unidentified or unowned design");
    check(!book.learn(p, -1) && !book.learn(p, 266) && !book.learn(p, 277), "bad or repeated record");
    p.bank_devices.clear();
    book.looks[267] = 26;
    check(book.design(267) == 25 && book.design(266) == -1 && book.design(276) == -1, "kept after sale");
    book.colors[0] = Tint::jade;
    book.colors[extra_forms::kuzuhamon] = Tint::dusk;
    book.poses[0] = {dw4::game::carry::Style::open, dw4::game::carry::Style::close, dw4::game::carry::Style::original};
    book.finishes[267] = Finish::pulse;
    Book copy;
    check(save(path, book) && load(path, copy) && book == copy, "persistent designs and choices");
    check(finish(Finish::pulse, 0).x < finish(Finish::pulse, 90).x &&
          finish(Finish::pulse, 0).x == finish(Finish::pulse, 180).x, "pulse period");
    check(tint(Tint::dusk).w == 1 && finish(Finish::steel, 10).w == 1, "opacity stays intact");
    for (int i = 0; i < 6; ++i) {
        auto bad = book;
        if (i == 0) bad.colors[0] = Tint(17);
        if (i == 1) bad.finishes[0] = Finish(5);
        if (i == 2) bad.looks[267] = 278;
        if (i == 3) bad.learned[25] = 0;
        if (i == 4) bad.learned[25] = 2;
        if (i == 5) bad.poses[0].idle = dw4::game::carry::Style(3);
        check(!save(path, bad) && load(path, copy) && book == copy, "reject invalid data before replacing file");
    }
    std::ifstream in(path, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(in)), {});
    in.close();
    for (const auto& data : {bytes.substr(0, bytes.size() - 1), bytes + "x", std::string(4096, 'z'), "x" + bytes.substr(1)}) {
        std::ofstream(path, std::ios::binary) << data;
        check(!load(path, copy) && copy == book, "reject broken files");
    }
    fs::remove(path);
}

void field(const fs::path& data, const fs::path& folder) {
    auto game = std::make_unique<Engine>(data);
    auto& e = *game;
    auto& sys = *e.get<GameSystem>();
    auto& models = *e.get<ModelCtrlManager>();
    auto& p = sys.players[0];
    auto& partner = sys.players[1];
    sys.direct_start = true;
    sys.ninzu = 2;
    e.cheats().fast_loading = true;
    CardSetting none;
    none.mode = CardSetting::Mode::none;
    std::array<dw4::PadSample, 4> pads{};
    for (int i = 0; i < 2; ++i) {
        sys.players[i].unique = 200 + i;
        sys.players[i].name = i ? u"Two" : u"One";
        pads[i].connected = sys.players[i].joined = true;
        e.set_card_setting(i, none);
    }
    e.request_stage("stag0101");
    auto step = [&] {
        e.step(pads);
        if (!e.held()) e.traverse_scene();
    };
    auto ready = [&](int slot) {
        const auto* actor = models.player(slot);
        return actor && actor->generated && actor->node && actor->seq_name == "SQ_WAIT" && actor->control_enabled &&
               !actor->muteki && e.pad_input_enabled() && !e.demo().running();
    };
    for (int i = 0; i < 1800 && (!ready(0) || !ready(1)); ++i) step();
    check(ready(0) && ready(1), "enter Goblin Pass");
    Collection collection;
    collection.folder = folder;
    auto* book = collection.profile(p);
    auto* other = collection.profile(partner);
    check(book && other && book != other && p.stats.species == partner.stats.species, "two profiles for one form");
    check(equipped(p) == 266, "starter axe");
    check(collection.compatible(e, 266, 10), "one-hand Blunt");
    check(!collection.compatible(e, 266, 100), "one versus two hands");
    check(!collection.compatible(e, 266, 25), "different skills");
    check(!collection.compatible(e, 0, 1), "same model");
    check(!collection.compatible(e, 275, 263) && !collection.compatible(e, 272, 259), "additional chest or leg joints");
    check(!collection.compatible(e, -1, 0) && !collection.compatible(e, 275, 276), "invalid design");
    for (int row = 0; row < kWeaponCount; ++row) {
        bool any = false;
        for (int alt = 0; alt < kWeaponCount && !any; ++alt) any = collection.compatible(e, row, alt);
        check(any == (row != 259 && row != 263), "each ordinary weapon has a compatible look");
    }
    auto render = [&] {
        std::vector<DrawItem> draws;
        FrameCamera camera;
        Vec4f clear;
        e.render(draws, camera, clear);
        return draws;
    };
    const auto* one = models.player(0)->node;
    const auto* two = models.player(1)->node;
    auto hand = [&](const std::vector<DrawItem>& draws, const Node* owner, const char* joint = "RArm04") -> const DrawItem& {
        for (const auto& item : draws)
            if (item.owner == owner && item.attachment && item.attachment->name == joint) return item;
        throw std::runtime_error("missing attachment");
    };
    auto original = render();
    auto current = original;
    collection.apply(e, current, false);
    check(hand(original, one).geometry == hand(current, one).geometry && current.size() == original.size(), "default look");
    p.bank_devices.push_back({0, 10}); // Crusher has two visible parts on one joint
    check(book->learn(p, 10), "register an identified bank weapon");
    p.bank_devices.pop_back();
    book->looks[266] = 11;
    book->finishes[266] = Finish::brass;
    book->colors[0] = Tint::dusk;
    other->colors[0] = Tint::jade;
    auto before = e.fingerprint();
    const auto chosen = collection.local_style(p);
    check(chosen && chosen->weapon == 267 && chosen->design == 11 && chosen->tint == std::uint8_t(Tint::dusk) &&
          chosen->finish == std::uint8_t(Finish::brass), "online style describes owned choices");
    Seats seats{};
    seats[1] = chosen;
    auto team = original;
    collection.apply(e, team, true, &seats);
    check(hand(team, one).geometry == hand(original, one).geometry && !hand(team, one).state.modulate,
          "unspecified online seat ignores this device's book");
    check(equipped(partner) == 266 && hand(team, two).geometry != hand(original, two).geometry &&
          team.size() == original.size() + 1, "peer uses the two-part weapon design");
    bool peer_finish = false, peer_tint = false;
    for (const auto& item : team) {
        if (item.owner != two || !item.state.modulate) continue;
        if (item.attachment && item.state.texture) peer_finish |= item.state.modulate->z == finish(Finish::brass, 0).z;
        if (item.palette) peer_tint |= item.state.modulate->y == tint(Tint::dusk).y;
    }
    check(peer_finish && peer_tint, "peer finish and tint follow the sender");
    for (int stale = 0; stale < 3; ++stale) {
        seats[1] = chosen;
        if (!stale) seats[1]->weapon = 1;
        if (stale == 1) seats[1]->form = 17;
        if (stale == 2) seats[1]->design = 277;
        team = original;
        collection.apply(e, team, true, &seats);
        check(hand(team, two).geometry == hand(original, two).geometry && !hand(team, two).state.modulate,
              "ignore stale or invalid peer weapon style");
    }
    check(before == e.fingerprint(), "online styling is invisible to lockstep");
    collection.apply(e, current, true);
    check(hand(current, one).geometry == hand(original, one).geometry && !hand(current, one).state.modulate, "LAN gate");
    e.set_replay(true);
    collection.apply(e, current, false);
    e.set_replay(false);
    check(current.size() == original.size(), "replay gate");
    collection.apply(e, current, false);
    check(current.size() == original.size() + 1 && hand(current, one).geometry != hand(original, one).geometry,
          "both parts of the replacement");
    check(hand(current, two).geometry == hand(original, two).geometry && !hand(current, two).state.modulate,
          "other player keeps the original weapon");
    bool first = false, second = false, styled = false;
    for (const auto& item : current) {
        if (item.palette && item.owner == one) first |= item.state.modulate && item.state.modulate->y == tint(Tint::dusk).y;
        if (item.palette && item.owner == two) second |= item.state.modulate && item.state.modulate->y == tint(Tint::jade).y;
        if (item.owner == one && item.attachment)
            styled |= item.state.texture && item.state.modulate && item.state.modulate->z == finish(Finish::brass, 0).z;
    }
    check(first && second && styled, "separate tints and finish");
    check(before == e.fingerprint() && equipped(p) == 266, "appearance leaves simulation and inventory intact");
    auto warning = original;
    for (auto& item : warning) if (item.owner == one) item.state.modulate = Vec4f{1, .14f, .05f, .8f};
    collection.apply(e, warning, false);
    for (const auto& item : warning) if (item.owner == one)
        check(item.state.modulate && item.state.modulate->y == .14f && item.state.modulate->w == .8f, "preserve native flash and alpha");
    const auto prior = p.weapons[0];
    p.devices[p.power_socket[0]] = {0, 275};
    sys.recalc_player(e, 0);
    load_hand_weapons(e, 0, prior);
    for (int i = 0; i < 4; ++i) step();
    check(equipped(p) == 275, "dual pistol fixture");
    p.bank_devices.push_back({0, 200});
    check(book->learn(p, 200), "register paired design");
    book->looks[275] = 201;
    original = render();
    current = original;
    before = e.fingerprint();
    collection.apply(e, current, false);
    for (auto joint : {"RArm04", "LArm04"}) {
        const auto& a = hand(original, one, joint);
        const auto& b = hand(current, one, joint);
        check(a.geometry != b.geometry && a.attachment == b.attachment && b.state.texture, "both grips retained");
        for (int i = 0; i < 3; ++i) check(std::abs(a.model(3, i) - b.model(3, i)) < .001f, "same joint origin");
    }
    check(e.fingerprint() == before && p.weapons[0] == "w_common04", "shots keep original weapon");
}
} // namespace

int main(int argc, char** argv) try {
    const auto dir = fs::current_path() / ("appearance-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    files(dir);
    if (argc > 1 && argv[1][0]) field(argv[1], dir);
    else std::cout << "No disc, skipping live weapons\n";
    fs::remove(dir);
    std::cout << "Appearance: " << checks << " checks passed\n";
    return 0;
} catch (const std::exception& ex) {
    std::cerr << "Appearance test failed after " << checks << ": " << ex.what() << '\n';
    return 1;
}
