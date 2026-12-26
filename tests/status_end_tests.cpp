// The end of the status effects (src/engine/status.cpp, 803B02F4) with the
// game data (argument 1, the CMake cache value DW4_TEST_DATA; without it the
// test is skipped; argument 2 names one part, icons, metal, rooms or lan):
//  - dng206f1: every way in which an enemy or a player leaves takes the status
//    icons along, and their models are free again for the next one;
//  - dng204b1 ... dng205b3 and stag0201: what slows the attacks there and the
//    values of a buff end with the stage;
//  - a stage group: only when every member's game does it, else as games up to
//    0.56.0 compute it (Engine::repairs_allowed).
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/online_membership.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
using ModelRam = ModelCtrlManager::ModelRam;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

struct Rig {
    Engine engine;
    GameSystem* sys{};
    ModelCtrlManager* models{};
    std::array<PadSample, 4> pads{};
    bool repairs = true; // (offline; online the marks decide)

    // members 0: offline with one player; else a stage group of that many.
    Rig(const std::filesystem::path& data, const std::string& stage, int members = 0) : engine(data) {
        engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_status_end_tests_cards");
        sys = engine.get<GameSystem>();
        models = engine.get<ModelCtrlManager>();
        sys->direct_start = true;
        OnlineRules rules;
        rules.enabled = members > 0;
        for (int s = 0; s < std::max(1, members); ++s) {
            sys->players[std::size_t(s)].joined = true;
            rules.present |= std::uint8_t(1u << s);
        }
        if (members > 0) {
            engine.set_online(rules);
            engine.set_split_identity(0);
        }
        engine.request_stage(stage);
        arrive(stage);
    }
    ~Rig() { engine.set_online({}); }

    GameSystem::PlayerSlot& slot(int s = 0) { return sys->players[std::size_t(s)]; }
    ModelRam* player(int s = 0) { return models->find(slot(s).digimon, s); }
    void step() {
        for (int s = 0; s < 4; ++s) {
            pads[std::size_t(s)].connected = slot(s).joined;
            if (auto* ram = slot(s).joined ? player(s) : nullptr; ram && ram->generated && ram->hp > 0) ram->muteki = 600.0f;
        }
        engine.step(pads, false, false, repairs);
        if (!engine.held()) engine.traverse_scene();
    }
    void steps(int count) {
        for (int i = 0; i < count; ++i) step();
    }
    void arrive(const std::string& stage) {
        for (int i = 0; i < 6000; ++i) {
            step();
            if (engine.stage_name() == stage && engine.stage_active() && !engine.loading() && !engine.pending_stage() && player() && player()->generated) return;
        }
        throw std::runtime_error(stage + " does not load");
    }
    // As through a door.
    void go(const std::string& stage) {
        send("SOUND", std::nullopt, -1, "SESTOP");
        send("SOUND", std::nullopt, -1, "ENVSTOP");
        engine.request_stage(stage);
        arrive(stage);
    }
    Packet send(std::string_view category, std::optional<std::string_view> name, int index, std::string_view command, Packet packet = {}) {
        engine.messenger().send(engine, category, name, index, command, packet);
        return packet;
    }
    void order(const ModelRam& ram, std::string_view command, std::vector<std::int32_t> ints = {}) {
        Packet packet;
        packet.ints.assign(ints.begin(), ints.end());
        send("MODELCTRL", ram.info_name, ram.index, command, std::move(packet));
    }
    // The stage's own start is over and the player has the pad.
    void settle() {
        for (int i = 0; i < 4000; ++i) {
            pads[0].buttons = i > 300 && i % 40 < 3 ? dw4::pad_button::a : 0;
            step();
            if (i > 60 && player()->control_enabled && engine.membership_safe()) break;
        }
        pads[0].buttons = 0;
        check(player()->control_enabled, engine.stage_name() + ": the player has the control");
    }
    int icons() const {
        return int(std::count_if(models->rams().begin(), models->rams().end(), [](const auto& ram) {
            return ram->generated && (ram->info_name.starts_with("i_stdownic") || ram->info_name == "i_rareicon");
        }));
    }
    std::vector<ModelRam*> enemies() const {
        std::vector<ModelRam*> out;
        for (const auto& ram : models->rams())
            if (ram->category == "ENEMY" && ram->generated) out.push_back(ram.get());
        return out;
    }
    void quiet() {
        send("GENERATER", std::nullopt, -1, "RESET");
        for (auto* ram : enemies()) send("MODELCTRL", ram->info_name, ram->index, "REMOVE");
        steps(2);
    }
    void tell_generator(const char* command, const std::string& name) {
        Packet packet;
        packet.strings.emplace_back(name);
        send("GENERATER", std::nullopt, -1, command, std::move(packet));
    }
    ModelRam* make(std::string_view model, int index) {
        auto* ram = models->find(model, index);
        check(ram != nullptr, "the stage has " + std::string(model));
        Packet packet;
        packet.matrices.push_back(player()->node->matrix);
        packet.strings.emplace_back("SQ_WAIT");
        packet.ints = {1, 500};
        send("MODELCTRL", model, index, "GENERATE", std::move(packet));
        check(ram->generated && ram->hp == 500, "an enemy stands");
        return ram;
    }
    // Every effect a player's technique puts on an enemy.
    void afflict(const ModelRam& ram) {
        order(ram, "SETPOISON", {1200, 1});
        order(ram, "SETBIND", {1200});
        order(ram, "SETATTACKDOWN", {1200, 1, 1, 1, 1});
        order(ram, "SETPOWERDOWN", {1200, 1, 1});
    }
};

// ---------------------------------------------------------------------------
// The icons
// ---------------------------------------------------------------------------
// The report: a room's enemies wear status icons, the player walks on, and the
// next room's floor field ends their wave (GENERATER STOPREVERS).
void walk_on(Rig& rig) {
    const std::string wave = "GENE-01";
    rig.quiet();
    check(!rig.icons(), "no icon before");
    for (int round = 0; round < 8; ++round) {
        rig.tell_generator("RESTART", wave);
        for (int i = 0; i < 600 && rig.enemies().size() < 3; ++i) rig.step();
        const auto wave_out = rig.enemies();
        check(wave_out.size() >= 3, wave + " brings its enemies: " + std::to_string(wave_out.size()));
        for (auto* ram : wave_out) rig.afflict(*ram);
        rig.steps(5);
        check(rig.icons() == 5 * int(wave_out.size()), "each wears four icons and the line: " + std::to_string(rig.icons()) + " of " +
                                                            std::to_string(wave_out.size()) + " enemies in round " + std::to_string(round));
        check(std::all_of(wave_out.begin(), wave_out.end(), [](const ModelRam* ram) { return ram->hp > 0; }), "and they live");
        rig.tell_generator("STOPREVERS", wave);
        rig.steps(4);
        check(rig.enemies().empty() && !rig.icons(), "the wave goes with its icons: " + std::to_string(rig.icons()) + " left in round " + std::to_string(round));
        rig.send("GENERATER", std::nullopt, -1, "RESET");
    }
    // "Afterwards my buffs do not display for my own line either": every place is free.
    rig.order(*rig.player(), "SETPOISON", {1200, 0});
    rig.order(*rig.player(), "SETSPEEDUP", {1200, 5, 5, 5, 5});
    rig.steps(5);
    check(rig.icons() == 3, "the player's own two icons and the line are shown: " + std::to_string(rig.icons()));
    rig.send("PLAYER", std::nullopt, 0, "ALLCLEARSTATUS");
    rig.steps(5);
    check(!rig.icons(), "and end with ALLCLEARSTATUS");
}

// Each single way out.
void ways_out(Rig& rig) {
    rig.quiet();
    const auto gone = [&](const std::string& how, auto leave, bool stands = false) {
        auto* ram = rig.make("e_mecha1", 0);
        rig.afflict(*ram);
        rig.order(*ram, "SETRAREICON", {1});
        rig.steps(3);
        check(rig.icons() == 6, how + ": the icons are shown: " + std::to_string(rig.icons()));
        leave(*ram);
        rig.steps(5);
        check(ram->generated == stands && !rig.icons(), how + ": " + std::to_string(rig.icons()) + " icons left");
        rig.quiet();
    };
    gone("a stage script erases the family", [&](ModelRam& ram) { rig.send("ENEMY", ram.info_name, -1, "SQ_ERAS"); });
    gone("its own sequence erases it", [&](ModelRam& ram) { rig.order(ram, "SQ_ERAS"); });
    gone("REMOVE", [&](ModelRam& ram) { rig.order(ram, "REMOVE"); });
    gone("made again while it stands", [&](ModelRam&) { rig.make("e_mecha1", 0); }, true);
    gone("a blow takes the last HP", [&](ModelRam& ram) {
        ram.hp = 0;
        rig.order(ram, "SQ_DDMG");
    }, true); // (its fall still plays)
    // Two of them, one after the other: the second keeps its own.
    auto* first = rig.make("e_mecha1", 0);
    auto* second = rig.make("e_mecha1", 1);
    rig.afflict(*first);
    rig.afflict(*second);
    rig.steps(3);
    rig.order(*first, "SQ_ERAS");
    rig.steps(5);
    check(rig.icons() == 5 && second->status && second->status->icon[0] != -1, "the other one's icons stay: " + std::to_string(rig.icons()));
    rig.quiet();
    check(!rig.icons(), "until it goes too");
}

// A pit: PLAYER REMOVE and a new GENERATE.
void pit(Rig& rig) {
    rig.quiet();
    auto& slot = rig.slot();
    const int speed = slot.stats.subayasa;
    const auto resist = slot.stats.resist;
    rig.order(*rig.player(), "SETSPEEDUP", {1200, 50, 5, 5, 5});
    rig.order(*rig.player(), "SETREFRACT", {1200, 300, 300, 300, 300});
    rig.steps(5);
    check(rig.icons() == 3 && slot.stats.subayasa == speed + 50 && slot.stats.resist[0] == resist[0] + 300, "two buffs run");
    const Mat4 at = rig.player()->node->matrix;
    rig.order(*rig.player(), "REMOVE");
    rig.steps(3);
    check(!rig.icons(), "a player who falls takes the icons along: " + std::to_string(rig.icons()) + " left");
    Packet back;
    back.matrices.push_back(at);
    rig.send("PLAYER", slot.digimon, 0, "GENERATE", std::move(back));
    rig.steps(3);
    check(rig.player()->generated && slot.stats.subayasa == speed && slot.stats.resist == resist, "and stands there without the buffs");
}

// ---------------------------------------------------------------------------
// The values
// ---------------------------------------------------------------------------
constexpr const char* kMetalStages[] = {"dng204b1", "dng204b2", "dng205b1", "dng205b2", "dng205b3"};

// Metal: the longer in these five stages, the longer the wait between two
// attacks. It is the stage's: elsewhere the weapon's own delay counts again.
void metal(const std::filesystem::path& data) {
    Rig rig(data, "stagml11");
    auto& slot = rig.slot();
    const int own = slot.stats.attack_delay;
    check(slot.downdata[6] == 0, "nothing slows the player at home");
    for (const std::string stage : kMetalStages) {
        rig.go(stage);
        rig.settle();
        // (Every ATTACKDELAY * 2 seconds four more; a short wait instead.)
        for (int i = 0; i < 3; ++i) {
            rig.player()->named_timers.erase("METAL");
            rig.steps(3);
        }
        const int slowed = slot.downdata[6];
        check(slowed >= 12 && slot.stats.attack_delay == std::min(70, own + slowed), stage + " slows the attacks: " + std::to_string(slowed));
        const std::string out = stage == "dng204b1" ? "stag0201" : "stagml11";
        rig.go(out);
        check(slot.downdata[6] == 0 && slot.stats.attack_delay == own,
              "from " + stage + " to " + out + ": the attacks are as quick as before, not " + std::to_string(slot.stats.attack_delay) + " for " + std::to_string(own));
    }
    // From one of them into the next it begins again.
    rig.go("dng205b1");
    rig.settle();
    for (int i = 0; i < 4; ++i) {
        rig.player()->named_timers.erase("METAL");
        rig.steps(3);
    }
    const int before = slot.downdata[6];
    rig.go("dng205b2");
    check(slot.downdata[6] < before, "the next floor begins anew");
    // The Undead Yard has no metal; what its enemies lower ends there too.
    rig.go("dngq2b1e");
    rig.settle();
    const int speed = slot.stats.subayasa, defence = slot.stats.mamori;
    rig.order(*rig.player(), "SETATTACKDOWN", {60000, 20, 20, 20, 20});
    rig.order(*rig.player(), "SETPOWERDOWN", {60000, 20, 20});
    rig.steps(3);
    check(slot.stats.subayasa < speed && slot.stats.mamori < defence, "lowered in the Undead Yard");
    rig.go("stagml11");
    check(slot.stats.subayasa == speed && slot.stats.mamori == defence && slot.stats.attack_delay == own, "and back at home");
    // The buffs of a support technique end with the stage as well.
    rig.go("stag0201");
    rig.settle();
    const auto resist = slot.stats.resist;
    rig.order(*rig.player(), "SETREFRACT", {1200, 300, 300, 300, 300});
    rig.steps(3);
    check(slot.stats.resist[3] == resist[3] + 300, "a Resist buff");
    rig.go("stagml11");
    check(slot.stats.resist == resist, "ends with the stage");
}

// ---------------------------------------------------------------------------
// A stage group
// ---------------------------------------------------------------------------
void rooms(const std::filesystem::path& data) {
    // The mark: the own lobby gives it, it travels in the player's slot.
    PlayerCarry fresh;
    {
        Rig home(data, "stagml11", 1);
        check(home.slot().downdata[kRepairsMark] == kRepairs && home.engine.repairs_allowed(), "the lobby marks its player");
        home.send("PLAYER", std::nullopt, 0, "ALLCLEARSTATUS");
        home.steps(2);
        check(home.engine.repairs_allowed(), "ALLCLEARSTATUS leaves the mark");
        fresh = decode_carry(encode_carry(home.engine.carry_player(0)));
        check(fresh.slot.downdata[kRepairsMark] == kRepairs, "the carry holds it");
    }
    PlayerCarry old = fresh;
    old.slot.downdata[kRepairsMark] = 0; // (as a game up to 0.56.0 sends it)

    Rig rig(data, "dng206f1", 1);
    auto& engine = rig.engine;
    check(!engine.repairs_allowed(), "a host without the mark");
    rig.slot().downdata[kRepairsMark] = kRepairs;
    check(engine.repairs_allowed(), "a host with it");
    rig.settle();
    const auto left = [&] {
        rig.quiet();
        auto* ram = rig.make("e_mecha1", 0);
        rig.afflict(*ram);
        rig.steps(3);
        rig.order(*ram, "SQ_ERAS");
        rig.steps(5);
        return rig.icons();
    };
    check(left() == 0, "alone: the icons go");
    check(engine.online_join_player(1, fresh, 0) && engine.repairs_allowed(), "a guest with the mark");
    rig.steps(3);
    check(left() == 0, "two new games: the icons go");
    // A member who leaves with buffs on.
    rig.order(*rig.player(1), "SETPOISON", {1200, 0});
    rig.steps(3);
    check(rig.icons() == 2, "the guest wears an icon and the line");
    engine.online_remove_player(1);
    rig.steps(3);
    check(rig.icons() == 0, "a member who leaves takes them along");
    // An older game in the group: every engine keeps to what that one computes.
    check(engine.online_join_player(1, old, 0) && !engine.repairs_allowed(), "a guest without the mark");
    rig.steps(3);
    check(left() == 5, "with an older game the icons stay, as there");
    rig.slot(1).updata[8] = 40;
    rig.send("PLAYER", rig.slot(1).digimon, 1, "GENERATE");
    check(rig.slot(1).updata[8] == 40, "and a Resist value too");
    engine.online_remove_player(1);
    check(engine.repairs_allowed(), "it leaves: the rule is back");
    rig.steps(3);
}

// Several machines without the online mode (LAN): the host program says it.
void lan(const std::filesystem::path& data) {
    Rig rig(data, "dng206f1");
    check(rig.engine.repairs_allowed(), "offline");
    rig.repairs = false;
    rig.step();
    check(!rig.engine.repairs_allowed(), "an older game in the LAN session");
    rig.quiet();
    auto* ram = rig.make("e_mecha1", 0);
    rig.afflict(*ram);
    rig.steps(3);
    rig.order(*ram, "SQ_ERAS");
    rig.steps(5);
    check(rig.icons() == 5, "as the older game computes it");
}
} // namespace

int main(int argc, char** argv) {
    try {
        const std::filesystem::path data = argc > 1 ? argv[1] : "";
        if (data.empty() || !std::filesystem::exists(data)) {
            std::cout << "status end: no game data, skipped\n";
            return 0;
        }
        const std::string only = argc > 2 ? argv[2] : "";
        const auto part = [&](const char* name, auto run) {
            if (!only.empty() && only != name) return;
            run();
            std::cout << name << " ok\n" << std::flush;
        };
        if (only.empty() || only == "icons") {
            Rig rig(data, "dng206f1");
            rig.settle();
            walk_on(rig);
            ways_out(rig);
            pit(rig);
            std::cout << "icons ok\n" << std::flush;
        }
        part("metal", [&] { metal(data); });
        part("rooms", [&] { rooms(data); });
        part("lan", [&] { lan(data); });
        std::cout << "status end: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "status end FAILED: " << error.what() << "\n";
        return 1;
    }
}
