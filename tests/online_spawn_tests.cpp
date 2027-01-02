// The staff command /spawn (op 18, release 0.3.0; docs/SEAMLESS.md).
// Without the game data: the engine's monster list equals
// data/online/spawn_monsters.txt, which the server's test reads too (index,
// model, name), and the ordinary families of the enemy shuffle; the op's
// numbers and the sets of arguments it allows.
// With it (argument 1, the CMake cache value DW4_TEST_DATA):
//  - stag0101, one member: every refusal, which models are taken, the mark in
//    the tick state and the fingerprint, a rollback, what a fall pays beside
//    an ordinary one, a wave of the same family, /spawn clear, a monster that
//    never lands, the status icons of the ones that go;
//  - a boss (dng101b2), stag0404's Imperialdramon, Infermon's copies, the hub;
//  - two engines of one group side by side, step for step: a fight with a
//    join and a fork, copies and a fall into nothing;
//  - the previous local sweep, all additional areas, all borrowed families,
//    double checkpoint restore, and a complete matrix with DW4_SPAWN_SWEEP=1.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/online_membership.hpp"
#include "dw4/engine/randomizer.hpp"
#include "dw4/engine/tick_state.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
using ModelRam = ModelCtrlManager::ModelRam;
const std::filesystem::path kSource = DW4_SOURCE_DIR;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

// ---------------------------------------------------------------------------
// The list
// ---------------------------------------------------------------------------
void monster_list() {
    std::ifstream file(kSource / "data/online/spawn_monsters.txt");
    check(bool(file), "data/online/spawn_monsters.txt is readable");
    std::size_t next = 0;
    std::set<std::string> names;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::istringstream in(line);
        std::size_t index = 0;
        std::string model, name;
        check(bool(in >> index >> model) && bool(std::getline(in >> std::ws, name)), "a line has index, model and name: " + line);
        check(index == next && index < kSpawnModels.size(), "the indices count up from 0: " + line);
        check(kSpawnModels[index] == model, "the engine's model of index " + std::to_string(index) + ": " + line);
        check(!name.empty() && name.back() != ' ' && names.insert(name).second, "a name of its own: " + line);
        ++next;
    }
    check(next == kSpawnModels.size(), "the file has every monster of the engine's list");
    std::set<std::string> list(kSpawnModels.begin(), kSpawnModels.begin() + 21), ordinary;
    for (const auto& family : randomizer::families())
        if (!family.boss) ordinary.insert(std::string(family.name));
    check(list.size() == 21 && kSpawnModels.size() == 30 && list == ordinary, "the list is the ordinary families of the enemy shuffle");
}

// ---------------------------------------------------------------------------
// The op's numbers
// ---------------------------------------------------------------------------
void op_numbers() {
    // (On the wire: the server has the same ones in StaffLive.cs.)
    check(int(StaffOpKind::spawn) == 18 && int(StaffResult::not_here) == 9, "op 18 spawn, result 9 not_here");
    check(int(StaffOpKind::best_equip) == 19 && int(StaffOpKind::auto_revive) == 20, "op 19 best equip, op 20 auto revive");
    check(staff_presence_op(18) && staff_presence_op(19) && staff_presence_op(20), "spawn, best equip and auto revive are presence ops");
    check(!staff_presence_op(17) && !staff_presence_op(21), "disk set and an unknown op are not presence ops");
    check(int(StaffSpawnMode::spawn) == 0 && int(StaffSpawnMode::clear) == 1 && int(StaffSpawnMode::list) == 2, "spawn 0, clear 1, list 2");
    check(kSpawnMaxCount == 5 && kSpawnMaxAlive == 10 && kSpawnMarkMax == 361, "5 a command, 10 at once, the mark up to 361");
    check(kSpawnBossHere == 0x40000000 && kSpawnBossHere >= (1 << kSpawnModels.size()), "the boss bit is above the monsters' bits");

    auto valid = [](std::int32_t a, std::int32_t b, std::int32_t c, std::int32_t d = 0) {
        return spawn_op_valid({.id = 1, .slot = 0, .op = std::uint8_t(StaffOpKind::spawn), .a = a, .b = b, .c = c, .d = d});
    };
    constexpr auto low = std::numeric_limits<std::int32_t>::min(), high = std::numeric_limits<std::int32_t>::max();
    check(valid(0, 1, 0) && valid(20, 5, 0) && valid(-1, 0, 1) && valid(-1, 0, 2), "a spawn, a clear and a list");
    for (int a = 21; a <= 28; ++a) check(valid(a, 1, 0) && !valid(a, 2, 0), "only one guest boss");
    check(valid(29, 5, 0), "Imperialdramon has the ordinary count");
    for (const std::int32_t a : {low, -1, 30, high}) check(!valid(a, 1, 0), "no monster " + std::to_string(a));
    for (const std::int32_t b : {low, -1, 0, 6, high}) check(!valid(0, b, 0), "no count " + std::to_string(b));
    for (const std::int32_t c : {1, 2})
        check(!valid(0, 0, c) && !valid(-2, 0, c) && !valid(-1, 1, c) && !valid(-1, -1, c), "clear and list take no monster and no count");
    for (const std::int32_t c : {low, -1, 3, high}) check(!valid(0, 1, c) && !valid(-1, 0, c), "no mode " + std::to_string(c));
    for (const std::int32_t d : {low, -1, 1, high}) check(!valid(0, 1, 0, d) && !valid(-1, 0, 1, d) && !valid(-1, 0, 2, d), "the fourth argument is 0");
    check(!spawn_op_valid({.id = 1, .slot = 0, .op = std::uint8_t(StaffOpKind::drop), .a = 0, .b = 1}), "another op is no spawn");
}

// ---------------------------------------------------------------------------
// The game data: one engine and what the tests do with it
// ---------------------------------------------------------------------------
constexpr std::int32_t monster(std::string_view model) {
    const auto at = std::find(kSpawnModels.begin(), kSpawnModels.end(), model);
    return at == kSpawnModels.end() ? -1 : std::int32_t(at - kSpawnModels.begin());
}
constexpr std::int32_t kNume = monster("e_nume"), kGoburi = monster("e_goburi"), kOgre = monster("e_ogre"), kTyrano = monster("e_tyrano"),
                       kMecha3 = monster("e_mecha3"), kInfermo = monster("e_infermo");
static_assert(kNume == 0 && kGoburi == 1 && kOgre == 2 && kTyrano == 10 && kMecha3 == 13 && kInfermo == 17);

std::string text_of(const StaffDone& done) { return "result " + std::to_string(done.result) + " value " + std::to_string(done.value); }
bool is(const StaffDone& done, StaffResult result, std::int32_t value) { return done.result == std::uint8_t(result) && done.value == value; }

struct Answer {
    std::uint64_t frame{};
    int slot{};
    StaffDone done;
    bool operator==(const Answer&) const = default;
};

// What a monster's fall brought.
struct Fall {
    bool over{};
    int exp{}, defeats{}, criticals{}, items{};
};

struct Rig {
    Engine engine;
    GameSystem* sys{};
    ModelCtrlManager* models{};
    GeneraterManager* generators{};
    DatabaseManager* db{};
    std::array<PadSample, 4> pads{};
    std::vector<PortEvent> events;
    std::vector<Answer> answers;
    std::uint32_t last_op{};
    bool shield = true; // nothing hits the players; without it their HP is full again before every step

    // The host of a stage group, on its way into `stage`.
    Rig(const std::filesystem::path& data, const char* stage, int members) : engine(data) {
        prepare();
        // (A session's common sound banks before the stage's, as a restored engine has them: online_tests' cross_online.)
        if (auto* sound = engine.get<SoundManager>()) (void)sound->missing_cues(engine, {});
        sys->direct_start = true;
        OnlineRules rules;
        rules.enabled = true;
        for (int s = 0; s < members; ++s) {
            sys->players[std::size_t(s)].joined = true;
            rules.present |= std::uint8_t(1u << s);
        }
        engine.set_online(rules);
        engine.set_split_identity(0);
        engine.request_stage(stage);
    }
    // Another member's engine, from the group's load snapshot.
    Rig(const std::filesystem::path& data, const std::vector<std::uint8_t>& load) : engine(data) {
        prepare();
        engine.restore(decode_snapshot(load));
        if (!engine.held()) engine.traverse_scene();
        engine.set_split_identity(0);
    }
    ~Rig() { engine.set_online({}); }

    void prepare() {
        engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_online_spawn_tests_cards");
        sys = engine.get<GameSystem>();
        models = engine.get<ModelCtrlManager>();
        generators = engine.get<GeneraterManager>();
        db = engine.get<DatabaseManager>();
        engine.set_port_events(true);
    }
    bool here(int slot) const { return (engine.online().present & (1u << slot)) != 0; }
    ModelRam* player(int slot = 0) { return models->find(sys->players[std::size_t(slot)].digimon, slot); }

    void step() {
        for (int s = 0; s < 4; ++s) {
            pads[std::size_t(s)].connected = here(s);
            auto& p = sys->players[std::size_t(s)];
            auto* ram = here(s) ? player(s) : nullptr;
            if (!ram || !ram->generated || p.hp <= 0) continue;
            if (shield) ram->muteki = 600.0f;
            else ram->hp = p.hp = p.max_hp;
        }
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
        for (const auto& [slot, done] : engine.take_staff_results()) answers.push_back({engine.frame(), slot, done});
        for (auto& event : engine.take_port_events()) events.push_back(std::move(event));
    }
    void steps(int count) {
        for (int i = 0; i < count; ++i) step();
    }
    // Until the stage runs (its start script may go on).
    void arrive(const std::string& stage) {
        for (int i = 0; i < 6000; ++i) {
            step();
            if (engine.stage_name() == stage && engine.stage_active() && !engine.loading() && !engine.pending_stage()) return;
        }
        throw std::runtime_error(stage + " does not load");
    }
    // As through a door: NEXTSTAGE stops the effects and the ambience. (Else
    // a second ambience starts while the first fades, stays paused and keeps
    // a start talk waiting for the sound.)
    void load(const std::string& stage) {
        send("SOUND", std::nullopt, -1, "SESTOP");
        send("SOUND", std::nullopt, -1, "ENVSTOP");
        engine.request_stage(stage);
        arrive(stage);
    }
    // A member can be given a monster: loaded, no scene, on the ground.
    bool ready(int slot = 0) const { return engine.staff_safe(slot, true) && engine.join_spawn_ready(slot); }
    // One step towards it; after a while A leafs through a talk at the stage's start.
    bool get_ready(int age) {
        bool all = true;
        for (int s = 0; s < 4; ++s) all = all && (!here(s) || ready(s));
        for (int s = 0; s < 4; ++s) pads[std::size_t(s)].buttons = !all && age > 300 && age % 40 < 3 ? dw4::pad_button::a : 0;
        return all;
    }
    void wait_ready() {
        for (int i = 0; i < 4000; ++i) {
            if (get_ready(i)) return;
            step();
        }
        throw std::runtime_error(engine.stage_name() + ": the player never gets ready");
    }

    // The op's answer, none while it waits.
    const StaffDone* answer(std::uint32_t id) const {
        for (const auto& a : answers)
            if (a.done.id == id) return &a.done;
        return nullptr;
    }
    std::uint32_t ask(std::int32_t a, std::int32_t b, std::int32_t c, std::int32_t d = 0) {
        engine.online_staff({.id = ++last_op, .slot = 0, .op = std::uint8_t(StaffOpKind::spawn), .a = a, .b = b, .c = c, .d = d});
        return last_op;
    }
    StaffDone op(std::int32_t a, std::int32_t b, std::int32_t c, std::int32_t d = 0) {
        const auto id = ask(a, b, c, d);
        for (std::uint32_t i = 0; i < kStaffExpiryTicks + 5; ++i) {
            step();
            if (const auto* done = answer(id)) return *done;
        }
        throw std::runtime_error("an op without an answer");
    }
    StaffDone spawn(std::int32_t which, std::int32_t count = 1) { return op(which, count, std::int32_t(StaffSpawnMode::spawn)); }
    StaffDone clear() { return op(-1, 0, std::int32_t(StaffSpawnMode::clear)); }
    StaffDone list() { return op(-1, 0, std::int32_t(StaffSpawnMode::list)); }
    // The spawned monsters that stay.
    std::vector<ModelRam*> spawned() const {
        std::vector<ModelRam*> out;
        for (const auto& ram : models->rams())
            if (ram->generated && ram->staff_spawned && ram->seq_name != "SQ_ERAS") out.push_back(ram.get());
        return out;
    }

    std::size_t send(std::string_view category, std::optional<std::string_view> name, int index, std::string_view command, Packet packet = {}) {
        return engine.messenger().send(engine, category, name, index, command, packet);
    }
    void put(const Mat4& at) {
        Packet packet;
        packet.matrices.push_back(at);
        send("MODELCTRL", player()->info_name, 0, "SETMATRIX", std::move(packet));
    }
    // More monsters than there is room for at once: the player turns, then
    // goes on to the stage's other player points. How many came.
    int place(std::int32_t which, int count) {
        const auto* points = engine.get<PlayerPointManager>();
        int placed = 0;
        for (int n = 0; n < 96; ++n) {
            const auto done = spawn(which, std::min(kSpawnMaxCount, count - placed));
            if (done.result == std::uint8_t(StaffResult::applied)) placed += done.value;
            else if (!is(done, StaffResult::no_space, 0)) break;
            if (placed >= count) break;
            Mat4 turned = player()->node->matrix;
            for (int c = 0; c < 3; ++c) {
                const float x = turned(0, c);
                turned(0, c) = -turned(2, c);
                turned(2, c) = x;
            }
            if (n % 4 == 3)
                if (const auto point = points->point_matrix(n / 16, n / 4 % 4); point && ((*point)(3, 0) != 0.0f || (*point)(3, 2) != 0.0f)) turned = *point;
            put(turned);
        }
        return placed;
    }
    // An ordinary enemy, as a generator makes it.
    ModelRam* make(std::string_view model, int index, int row, const Mat4& at) {
        auto* ram = models->find(model, index);
        check(ram && !ram->generated, "a free model of " + std::string(model));
        Packet packet;
        packet.matrices.push_back(at);
        packet.strings.emplace_back("SQ_ENTR");
        packet.ints = {row, db->number("enemy", row, "HPMAX").value_or(1)};
        send("MODELCTRL", model, index, "GENERATE", std::move(packet));
        check(ram->generated && ram->record == row, "an ordinary " + std::string(model));
        return ram;
    }
    // No wave runs, no enemy stands, no item lies.
    void quiet() {
        send("GENERATER", std::nullopt, -1, "RESET");
        for (const auto& ram : models->rams())
            if (ram->category == "ENEMY" || ram->category == "ITEM") ram->generated = false;
    }

    // Slot 0's weapon hits that monster where it stands: always, hard and
    // critical. (Pharaohmon guards every hit that meets the box before it:
    // there it is a thrust into the middle.)
    void strike(const ModelRam& target) {
        const float wide = target.info_name == "e_pharaoh" ? 0.1f : 50.0f;
        auto& stats = sys->players[0].stats;
        // player_hits multiplies this by a skill and speed term in a signed int.
        stats.meichuritsu = 10000;
        stats.tsuyosa = 1000000;
        stats.chimeiritsu = 1000;
        const auto& at = target.node->matrix;
        Packet packet;
        packet.ints = {10001, 0};
        packet.vectors = {Vec3f{at(3, 0) - wide, at(3, 1) - 50, at(3, 2) - wide}, Vec3f{at(3, 0) + wide, at(3, 1) + 50, at(3, 2) + wide}};
        packet.matrices.push_back(player()->node->matrix);
        packet.strings.emplace_back(player()->info_name);
        send("MODELCTRL", target.info_name, target.index, "CHKBULLET", std::move(packet));
    }
    // Its status effects, and their icons above it.
    void afflict(const ModelRam& target) {
        const auto set = [&](std::string_view command, std::vector<std::int32_t> ints) {
            Packet packet;
            packet.ints.assign(ints.begin(), ints.end());
            send("MODELCTRL", target.info_name, target.index, command, std::move(packet));
        };
        set("SETPOISON", {1200, 1});
        set("SETBIND", {1200});
        set("SETSTUN", {1200});
        set("SQ_STUN", {});
    }
    int icons() const {
        return int(std::count_if(models->rams().begin(), models->rams().end(),
                                 [](const auto& ram) { return ram->generated && ram->info_name.starts_with("i_stdownic"); }));
    }
    int items() const {
        return int(std::count_if(models->rams().begin(), models->rams().end(), [](const auto& ram) { return ram->category == "ITEM" && ram->generated; }));
    }
    int events_of(PortEvent::Kind kind) const {
        return int(std::count_if(events.begin(), events.end(), [&](const PortEvent& event) { return event.kind == kind; }));
    }
    // Until its model is free again (or another copy of Infermon has it).
    Fall fell(const ModelRam& ram) {
        events.clear();
        const int exp = sys->players[0].stats.exp, lying = items();
        const auto life = ram.life;
        const auto stands = [&] { return ram.generated && ram.life == life; };
        bool down = false;
        for (int i = 0; i < 2400 && stands(); ++i) {
            if (ram.hp > 0 && ram.muteki == 0.0f) strike(ram);
            down = down || ram.hp <= 0;
            step();
        }
        Fall out;
        out.over = down && !stands();
        out.exp = sys->players[0].stats.exp - exp;
        out.defeats = events_of(PortEvent::Kind::enemy_defeated);
        out.criticals = events_of(PortEvent::Kind::critical_hit);
        out.items = items() - lying;
        return out;
    }

    GeneraterManager::Wave wave(std::string_view name) const {
        for (auto& w : generators->waves())
            if (w.name == name) return w;
        return {};
    }
    int clears(std::string_view name) const {
        for (const auto& s : generators->status())
            if (s.name == name) return s.clears;
        return -1;
    }
    // That generator's wave from its start; one that waits for a player
    // nearby sees slot 0 there for a moment.
    void restart(const std::string& name) {
        const auto tell = [&](const char* command) {
            Packet packet;
            packet.strings.emplace_back(name);
            send("GENERATER", std::nullopt, -1, command, std::move(packet));
        };
        tell("RESTART");
        generators->update(engine);
        for (const auto& radar : generators->radar_waiting()) {
            if (radar.name != name) continue;
            auto& at = player()->node->matrix;
            const Mat4 before = at;
            at(3, 0) = radar.base.x;
            at(3, 1) = radar.base.y;
            at(3, 2) = radar.base.z;
            generators->update(engine);
            at = before;
        }
    }
    // Its enemies fall as they come: how many until it is cleared, -1 never.
    int finish(const std::string& name) {
        const int before = clears(name);
        int count = 0;
        for (int i = 0; i < 4000 && clears(name) == before; ++i) {
            const auto w = wave(name);
            for (std::size_t k = 0; k < w.members.size(); ++k)
                if (auto* ram = models->find(w.models[k], w.members[k]); ram && ram->generated) {
                    ram->hp = 0;
                    ram->generated = false;
                    ++count;
                }
            step();
        }
        return clears(name) == before ? -1 : count;
    }
};

// The bits of the stage's ordinary families: the enemy shuffle's list, plus
// Tortomon in stag0302, minus the Pharaohmon whose scene waits for one.
std::uint32_t families_of(std::string_view stage) {
    std::uint32_t mask = 0;
    for (const auto& name : randomizer::stage_pool(0, stage, {}, 0)) mask |= 1u << monster(name);
    if (stage == "stag0302") mask |= 1u << monster("e_torta");
    if (stage == "dng205b2") mask &= ~(1u << monster("e_pharaoh"));
    return mask;
}

// ---------------------------------------------------------------------------
// stag0101, one member
// ---------------------------------------------------------------------------
void refusals(Rig& rig) {
    auto& engine = rig.engine;
    const auto here = std::int32_t(engine.spawnable_monsters());
    check(here == kSpawnBossHere - 1, "stag0101 permits the entire roster: " + std::to_string(here));
    constexpr std::array<std::array<std::int32_t, 4>, 7> wrong{{{30, 1, 0, 0}, {-1, 1, 0, 0}, {kGoburi, 0, 0, 0}, {kGoburi, 6, 0, 0},
                                                                {kGoburi, 1, 3, 0}, {-1, 1, 1, 0}, {kGoburi, 1, 0, 1}}};
    for (const auto& [a, b, c, d] : wrong) {
        const auto done = rig.op(a, b, c, d);
        check(is(done, StaffResult::invalid, 0) && !engine.spawned_monsters(), "wrong numbers: " + text_of(done));
    }
    check(is(rig.list(), StaffResult::applied, here), "the list is the stage's monsters");
    check(is(rig.spawn(21, 2), StaffResult::invalid, 0), "boss count checked by the engine");
    check(is(rig.clear(), StaffResult::applied, 0), "nothing to clear");

    // Somebody on every spot.
    rig.wait_ready();
    std::vector<ModelRam*> others;
    for (const auto& ram : rig.models->rams())
        if (ram->category == "ENEMY" && (ram->info_name == "e_nume" || ram->info_name == "e_ogre")) others.push_back(ram.get());
    for (auto spots = engine.spawn_spots(0, "e_goburi", 0, 12); !spots.empty(); spots = engine.spawn_spots(0, "e_goburi", 0, 12))
        for (const auto& spot : spots) {
            check(!others.empty(), "enough enemies for every spot");
            rig.make(others.back()->info_name, others.back()->index, engine.spawn_record(monster(others.back()->info_name)), spot);
            others.pop_back();
        }
    auto done = rig.spawn(kGoburi);
    check(is(done, StaffResult::no_space, 0) && !engine.spawned_monsters(), "no spot free: " + text_of(done));
    rig.quiet();
    // Every model of the family in use.
    rig.wait_ready();
    for (int i = 0; auto* ram = rig.models->find("e_goburi", i); ++i)
        rig.make("e_goburi", ram->index, engine.spawn_record(kGoburi), rig.player()->node->matrix);
    done = rig.spawn(kGoburi);
    check(is(done, StaffResult::no_space, 1) && !engine.spawned_monsters(), "no model free: " + text_of(done));
    rig.quiet();
}

void which_models(Rig& rig, const std::string& generator) {
    auto& engine = rig.engine;
    int last = -1;
    while (rig.models->find("e_goburi", last + 1)) ++last;
    // A model whose last enemy ended in the air (GENERATE keeps on_ground).
    rig.models->find("e_goburi", last)->on_ground = false;
    rig.wait_ready();
    const int one = rig.place(kGoburi, 1);
    const auto now = rig.spawned();
    check(one == 1 && now.size() == 1 && engine.spawned_monsters() == 1, "one Goburimon: " + text_of(rig.answers.back().done));
    const auto& first = *now[0];
    const int row = engine.spawn_record(kGoburi);
    const auto& a = first.node->matrix;
    const auto& p = rig.player()->node->matrix;
    const float away = std::hypot(a(3, 0) - p(3, 0), a(3, 2) - p(3, 2));
    check(first.info_name == "e_goburi" && first.index == last && first.staff_spawned == 1 && first.on_ground, "the highest model, marked, on the ground");
    check(row >= 0 && first.record == row && rig.db->text("enemy", row, "MODEL") == "e_goburi" && first.hp == rig.db->number("enemy", row, "HPMAX") &&
              first.max_hp == first.hp,
          "with the row and the HP of the strongest of the stage");
    check(away > 15 && away < 60, "in front of the player: " + std::to_string(away));
    rig.steps(int(kSpawnAirborneTicks) + 40);
    check(first.generated && first.staff_spawned == 1, "and it stays");
    check(rig.place(kGoburi, 2) == 2, "two more");
    std::set<int> taken;
    for (const auto* ram : rig.spawned()) taken.insert(ram->index);
    check(taken == std::set{last - 2, last - 1, last}, "each the highest one free");
    rig.quiet();

    // The only free model is one whose enemy has just fallen: its generator
    // still lists it, and would take a new monster there for its own.
    rig.wait_ready();
    rig.restart(generator);
    const auto wave = rig.wave(generator);
    check(!wave.members.empty() && *std::max_element(wave.members.begin(), wave.members.end()) < last, "the game's own wave takes the lowest models");
    for (int i = 0; i <= last; ++i)
        if (!rig.models->find("e_goburi", i)->generated) rig.make("e_goburi", i, row, rig.player()->node->matrix);
    rig.models->find("e_goburi", wave.members[0])->generated = false;
    check(rig.generators->lists_enemy("e_goburi", wave.members[0]), "the generator lists the model of its fallen enemy");
    const auto none = rig.spawn(kGoburi);
    check(is(none, StaffResult::no_space, 1), "a model a generator lists is not taken: " + text_of(none));
    rig.quiet();
}

void falls(Rig& rig) {
    auto& engine = rig.engine;
    const int row = engine.spawn_record(kGoburi);
    rig.wait_ready();
    const auto spots = engine.spawn_spots(0, "e_goburi", 0, 1);
    check(!spots.empty(), "a spot");
    const auto own = rig.fell(*rig.make("e_goburi", 0, row, spots[0]));
    check(own.over && own.exp > 0 && own.defeats == 1 && own.criticals > 0,
          "an ordinary enemy pays EXP and counts: EXP " + std::to_string(own.exp) + ", " + std::to_string(own.defeats) + " defeats, " +
              std::to_string(own.criticals) + " critical");
    // (Under an event with more EXP and finds and the bosses' extra weapon: the EXP alone counts for it.)
    engine.set_bonus_rates({.exp = 300, .drop = 1000, .boss = 3, .flags = BonusRates::level_bound});
    check(rig.place(kGoburi, 1) == 1, "a spawned one");
    const auto spawned = rig.fell(*rig.spawned().at(0));
    engine.set_bonus_rates({});
    check(spawned.over && spawned.exp == own.exp * 3,
          "a spawned one of the same row pays the same EXP, three times it in the event: " + std::to_string(spawned.exp) + " and " + std::to_string(own.exp));
    check(!spawned.defeats && !spawned.criticals && !spawned.items, "and nothing else: no defeat, no critical hit, no item");
    check(!engine.spawned_monsters(), "nothing of it is left");
    // Beside a guest the level sync lowers (he leads the stage alone here, so the order exempts nobody).
    auto& stats = rig.sys->players[0].stats;
    const int level = stats.level, exp_before = stats.exp;
    stats.level = 300;
    stats.exp = 39400000;
    engine.set_guest_level({33, 30, GuestLevel::no_slot, GuestLevel::gear_for_all});
    for (int i = 0; i < 600 && !stats.lowered(); ++i) rig.step();
    check(stats.lowered() && stats.fight_level() == 33, "the player is lowered");
    check(rig.place(kGoburi, 1) == 1, "a spawned one for a lowered player");
    const auto lowered = rig.fell(*rig.spawned().at(0));
    check(lowered.over && lowered.exp == own.exp, "a lowered player's EXP is the usual one: " + std::to_string(lowered.exp) + " and " + std::to_string(own.exp));
    check(!lowered.defeats && !lowered.criticals && !lowered.items, "and again no defeat, no critical hit, no item");
    engine.set_guest_level({});
    for (int i = 0; i < 600 && stats.level_cap; ++i) rig.step();
    check(stats.level_cap == 0, "the own values are back");
    stats.level = level;
    stats.exp = exp_before;
    rig.sys->recalc_player(engine, 0);

    // The model's next life is the stage's own.
    int last = 0;
    while (rig.models->find("e_goburi", last + 1)) ++last;
    rig.wait_ready();
    const auto* again = rig.make("e_goburi", last, row, spots[0]);
    check(again->staff_spawned == 0 && !engine.spawned_monsters(), "an ordinary enemy in the same model has no mark");
    rig.quiet();
}

void clearing(Rig& rig) {
    auto& engine = rig.engine;
    auto& player = rig.sys->players[0];
    check(rig.place(kGoburi, 2) == 2 && rig.place(kOgre, 1) == 1, "three monsters");
    rig.wait_ready();
    rig.events.clear();
    const int exp = player.stats.exp, lying = rig.items();
    // The admin has fallen; two clears and a spawn come in one step.
    const int hp = player.hp;
    player.hp = 0;
    const auto first = rig.ask(-1, 0, 1), second = rig.ask(-1, 0, 1), third = rig.ask(kGoburi, 1, 0);
    rig.step();
    player.hp = hp;
    const auto *one = rig.answer(first), *two = rig.answer(second);
    check(one && is(*one, StaffResult::applied, 3), "a fallen admin clears all three");
    check(two && is(*two, StaffResult::applied, 0), "a second clear of the same step finds nothing");
    check(!rig.answer(third), "a spawn waits until the player stands");
    for (int i = 0; i < 600 && !rig.answer(third); ++i) rig.step();
    check(rig.answer(third) && is(*rig.answer(third), StaffResult::applied, 1), "and comes then");
    rig.steps(3);
    check(rig.spawned().size() == 1 && engine.spawned_monsters() == 1, "the others are gone");
    (void)rig.clear();
    rig.steps(3);
    check(!engine.spawned_monsters() && player.stats.exp == exp && rig.items() == lying && !rig.events_of(PortEvent::Kind::enemy_defeated),
          "a clear pays nothing");
}

void in_the_air(Rig& rig) {
    auto& engine = rig.engine;
    check(rig.place(kGoburi, 1) == 1, "a monster");
    auto* ram = rig.spawned().at(0);
    // The mark counts the steps in the air, one after the other.
    const auto held_up = [&](int count) {
        for (int i = 1; i <= count; ++i) {
            ram->on_ground = false;
            rig.step();
            check(ram->generated && ram->seq_name != "SQ_ERAS" && ram->staff_spawned == 1 + i, "in the air for " + std::to_string(i) + " steps");
        }
    };
    held_up(5);
    ram->on_ground = true;
    rig.step();
    check(ram->staff_spawned == 1, "back on the ground: from the start");
    rig.events.clear();
    const int exp = rig.sys->players[0].stats.exp;
    held_up(kSpawnAirborneTicks);
    ram->on_ground = false;
    rig.steps(3);
    check(!ram->generated && !engine.spawned_monsters(), "after 360 steps it goes");
    check(rig.sys->players[0].stats.exp == exp && !rig.events_of(PortEvent::Kind::enemy_defeated), "without a reward");
    check(rig.place(kGoburi, 1) == 1, "the model is free again");
    // A guest can finish taking damage during a terrain-specific attack and
    // stall at zero HP with both feet on the floor. Exercise the last tick.
    ram = rig.spawned().at(0);
    ram->on_ground = true;
    ram->hp = 0;
    ram->staff_spawned = kSpawnMarkMax;
    rig.steps(3);
    check(!ram->generated && !engine.spawned_monsters(), "release a stalled guest at zero HP");
    check(rig.sys->players[0].stats.exp == exp && !rig.events_of(PortEvent::Kind::enemy_defeated), "no second payment on removal");
    rig.quiet();

    // (Held up by hand: beyond the stage's floor a model walks on at its
    // height and a falling one lands at height 0, in the game too.)
    rig.wait_ready();
    check(rig.place(kGoburi, 1) == 1, "one more");
    ram = rig.spawned().at(0);
    ram->node->matrix(3, 0) += 50000;
    rig.steps(int(kSpawnAirborneTicks) + 40);
    check(ram->generated && ram->on_ground && ram->staff_spawned == 1, "beyond the floor it stands as an ordinary enemy would");
    check(is(rig.clear(), StaffResult::applied, 1), "and a clear takes it");
    rig.steps(3);
    check(!engine.spawned_monsters(), "from there too");
}

// The icons are models of their own, which only the monster's status lists:
// they go with it, whoever takes it away (boss() has the third way).
void status_icons(Rig& rig) {
    auto& engine = rig.engine;
    rig.quiet();
    rig.wait_ready();
    rig.steps(3);
    check(!rig.icons(), "no status icon before");
    // (More rounds than the stage has models of an icon: each has to come back.)
    int models = 0;
    while (rig.models->find("i_stdownic04", models)) ++models;
    check(models > 0, "the stage has the icon of a bound model");
    for (int round = 0; round <= models; ++round) {
        check(rig.place(kGoburi, 1) == 1, "a monster");
        rig.afflict(*rig.spawned().at(0));
        rig.steps(5);
        const int shown = rig.icons();
        check(shown == 4, "poison, bind, stun and the frame are shown: " + std::to_string(shown));
        check(is(rig.clear(), StaffResult::applied, 1), "a clear");
        rig.steps(3);
        check(!engine.spawned_monsters() && !rig.icons(), "takes the icons too: " + std::to_string(rig.icons()) + " left in round " + std::to_string(round));
        rig.wait_ready();
    }
    check(rig.place(kGoburi, 1) == 1, "one that never lands");
    auto* ram = rig.spawned().at(0);
    rig.afflict(*ram);
    for (int i = 0; i < int(kSpawnAirborneTicks) + 3; ++i) {
        ram->on_ground = false;
        if (i == 5) check(rig.icons() == 4, "with its icons");
        rig.step();
    }
    rig.steps(3);
    check(!engine.spawned_monsters() && !rig.icons(), "goes with them: " + std::to_string(rig.icons()) + " left");
    rig.quiet();
}

// A wave of the same family: the same number of enemies clears it.
void beside_a_wave(Rig& rig, const std::string& generator, int plain) {
    auto& engine = rig.engine;
    rig.quiet();
    rig.wait_ready();
    rig.restart(generator);
    check(rig.place(kGoburi, 2) == 2, "two beside the wave");
    const int beside = rig.finish(generator);
    check(beside == plain, "the wave is cleared after " + std::to_string(beside) + " as without them after " + std::to_string(plain));
    check(engine.spawned_monsters() == 2, "with both still alive");
    rig.quiet();

    // Ten, and with them every model of the family.
    rig.wait_ready();
    const int ten = rig.place(kGoburi, kSpawnMaxAlive);
    check(ten == kSpawnMaxAlive && engine.spawned_monsters() == ten, "ten at once: " + std::to_string(ten));
    for (const auto which : {kGoburi, kNume}) {
        const auto done = rig.spawn(which);
        check(is(done, StaffResult::full, kSpawnMaxAlive), "no eleventh: " + text_of(done));
    }
    const int clears = rig.clears(generator);
    rig.restart(generator);
    rig.steps(60);
    check(rig.wave(generator).name == generator && rig.wave(generator).members.empty() && rig.clears(generator) == clears, "the wave waits for a free model");
    check(is(rig.clear(), StaffResult::applied, kSpawnMaxAlive), "all ten go");
    const int later = rig.finish(generator);
    check(later == plain, "then the wave comes whole and is cleared: " + std::to_string(later));
    rig.quiet();
}

void rollback(Rig& rig) {
    auto& engine = rig.engine;
    rig.quiet();
    rig.wait_ready();
    rig.shield = false; // (they fight the player)
    check(rig.place(kGoburi, 3) == 3, "three monsters");
    rig.steps(90);
    for (int i = 0; i < 600 && !engine.state_safe(); ++i) rig.step();
    const auto state = engine.save_tick_state();
    const int alive = engine.spawned_monsters();
    const auto op = rig.last_op;
    const auto run = [&] {
        rig.last_op = op;
        std::vector<std::uint64_t> out{engine.net_fingerprint()};
        for (int i = 0; i < 400; ++i) {
            const auto now = rig.spawned();
            if (i >= 60 && i < 200 && !now.empty() && now.front()->muteki == 0.0f) rig.strike(*now.front());
            if (i >= 100 && i < 300 && now.size() > 1) now.back()->on_ground = false;
            if (i == 320) (void)rig.ask(kOgre, 1, 0);
            rig.step();
            out.push_back(engine.net_fingerprint());
        }
        out.push_back(engine.state_safe() ? engine.tick_state_hash() : 0);
        return out;
    };
    const auto first = run();
    const int left = engine.spawned_monsters();
    engine.apply_tick_state(state);
    check(alive > 1 && engine.spawned_monsters() == alive, "the state brings them back");
    const auto second = run();
    const auto at = std::mismatch(first.begin(), first.end(), second.begin()).first - first.begin();
    check(first == second && engine.spawned_monsters() == left, "a rollback repeats itself, the first difference at step " + std::to_string(at));
    rig.shield = true;
    rig.quiet();
}

void mark(Rig& rig) {
    auto& engine = rig.engine;
    rig.wait_ready();
    check(rig.place(kGoburi, 1) == 1, "a monster");
    auto* ram = rig.spawned().at(0);
    for (int i = 0; i < 600 && !engine.state_safe(); ++i) rig.step();
    const auto with = [&](std::uint16_t value) {
        ram->staff_spawned = value;
        return engine.net_fingerprint();
    };
    const auto none = with(0), ground = with(1), air = with(2);
    check(none != ground && ground != air && with(1) == ground, "the mark is in the fingerprint");
    auto* unused = rig.models->find("e_goburi", 0);
    check(!unused->generated, "a model without a monster");
    unused->staff_spawned = 1;
    check(engine.net_fingerprint() == ground, "the mark of a model without a monster is not");
    unused->staff_spawned = 0;

    // The tick state: one byte tells 360 from 361; 362 is refused both ways.
    const auto state_with = [&](std::uint16_t value) {
        ram->staff_spawned = value;
        return engine.save_tick_state();
    };
    const auto refused = [](const std::function<void()>& what) {
        try {
            what();
        } catch (const TickStateError& error) {
            return error.section() == "models";
        }
        return false;
    };
    const auto lower = state_with(kSpawnMarkMax - 1), highest = state_with(kSpawnMarkMax);
    check(lower.size() == highest.size(), "states of one size");
    std::vector<std::size_t> differ;
    for (std::size_t i = 0; i < highest.size(); ++i)
        if (lower[i] != highest[i]) differ.push_back(i);
    check(differ.size() == 1, "the mark alone is another: " + std::to_string(differ.size()) + " bytes");
    ram->staff_spawned = 1;
    engine.apply_tick_state(highest);
    check(ram->staff_spawned == kSpawnMarkMax, "a state brings the mark back");
    check(refused([&] { (void)state_with(kSpawnMarkMax + 1); }), "362 is not saved");
    auto damaged = highest;
    damaged[differ[0]] = std::uint8_t(damaged[differ[0]] + 1);
    check(refused([&] { engine.apply_tick_state(damaged); }), "362 is refused in a state");
    engine.apply_tick_state(highest);
    ram->staff_spawned = 1;
    rig.quiet();
}

// Goburimon's first wave: the generator's name.
std::string goburi_generator(Rig& rig) {
    for (const auto& [name, cleared] : rig.generators->cleared()) {
        if (name.empty()) continue;
        rig.quiet();
        rig.restart(name);
        if (const auto w = rig.wave(name); w.enemy == "e_goburi" && !w.members.empty()) return name;
    }
    throw std::runtime_error("stag0101 has no wave of Goburimon");
}

void one_member(Rig& rig) {
    rig.arrive("stag0101");
    rig.wait_ready();
    rig.quiet();
    refusals(rig);
    const auto generator = goburi_generator(rig);
    const int plain = rig.finish(generator);
    std::cout << "  the wave of " << generator << ": " << plain << " Goburimon\n";
    check(plain > 0, "a wave without monsters of /spawn is cleared");
    rig.quiet();
    which_models(rig, generator);
    falls(rig);
    clearing(rig);
    in_the_air(rig);
    status_icons(rig);
    beside_a_wave(rig, generator, plain);
    rollback(rig);
    mark(rig); // (last: a refused state leaves an engine half applied)
}

// ---------------------------------------------------------------------------
// Bosses, Infermon, the hub
// ---------------------------------------------------------------------------
int row_of(const Rig& rig, std::string_view model) { return rig.db->find_row("enemy", "MODEL", model); }

void boss(Rig& rig) {
    auto& engine = rig.engine;
    rig.load("dng101b2");
    rig.wait_ready();
    rig.quiet();
    check(engine.spawnable_monsters() == std::uint32_t(kSpawnBossHere - 1 - (1 << 21)) && !engine.spawn_boss_here(), "the boss's floor without the boss");
    check(rig.place(kNume, 1) == 1, "ordinary monsters come there");
    rig.wait_ready();
    rig.afflict(*rig.spawned().at(0));
    rig.steps(5);
    check(rig.icons() == 4, "with status icons");
    rig.events.clear();
    const int exp = rig.sys->players[0].stats.exp;
    auto* blossomon = rig.make("e_blosso", 0, row_of(rig, "e_blosso"), rig.player()->node->matrix);
    check(engine.spawn_boss_here(), "Blossomon stands");
    const auto done = rig.spawn(kNume);
    check(is(done, StaffResult::not_here, kSpawnBossHere), "none beside a boss: " + text_of(done));
    rig.steps(3);
    check(!engine.spawned_monsters() && rig.sys->players[0].stats.exp == exp && !rig.events_of(PortEvent::Kind::enemy_defeated),
          "and the ones that were there go, without a reward");
    check(!rig.icons(), "and their status icons: " + std::to_string(rig.icons()) + " left");
    blossomon->generated = false;
    rig.quiet();
}

// Until Infermon has copied itself: its own attack does it, asked for here.
bool copies_itself(Rig& rig, int age, int wanted) {
    if (rig.engine.spawned_monsters() >= wanted) return true;
    if (age % 120 == 119)
        for (const auto* ram : rig.spawned())
            if (ram->info_name == "e_infermo") rig.send("MODELCTRL", ram->info_name, ram->index, "SQ_PART");
    return false;
}

// Use the height of a normal player attack, not Rig::strike's tall box.
// The same shape misses an unmarked target and a guest outside its reach.
void low_attacks(const std::filesystem::path& data) {
    Rig rig(data, "stag0101", 1);
    rig.arrive("stag0101");
    rig.wait_ready();
    rig.quiet();
    const auto done = rig.spawn(monster("e_impdra"));
    check(is(done, StaffResult::applied, 1), "borrow Imperialdramon: " + text_of(done));
    auto& target = *rig.spawned().at(0);
    const auto ready = [&] {
        return target.control_enabled && !target.muteki && target.seq_name != "SQ_ENTR" && target.seq_name != "SQ_NENTR";
    };
    for (int i = 0; i < 600 && !ready(); ++i) rig.step();
    check(ready() && target.generated && target.node && target.hp > 0, "guest ready to fight");
    auto& stats = rig.sys->players[0].stats;
    stats.meichuritsu = 10000;
    stats.tsuyosa = 1000000;
    stats.chimeiritsu = 1000;
    const auto hit = [&](float offset, float y) {
        const auto& m = target.node->matrix;
        const float x = m(3, 0) + offset, z = m(3, 2), base = m(3, 1) + y;
        Packet packet;
        packet.ints = {10001, 0};
        packet.vectors = {Vec3f{x - 3, base + 1, z - 3}, Vec3f{x + 3, base + 8, z + 3}};
        packet.matrices.push_back(rig.player()->node->matrix);
        packet.strings.emplace_back(rig.player()->info_name);
        rig.send("MODELCTRL", target.info_name, target.index, "CHKBULLET", std::move(packet));
    };
    const int hp = target.hp;
    const auto mark = target.staff_spawned;
    target.staff_spawned = 0;
    hit(0, 0);
    check(target.hp == hp, "the native encounter keeps its original height");
    target.staff_spawned = mark;
    hit(100, 0);
    hit(0, -20);
    check(target.hp == hp, "no wider footprint or hits through the floor");
    hit(0, 0);
    check(target.hp < hp, "an attack from ground level reaches a hovering guest");
}

void imperialdramon_and_infermon(Rig& rig) {
    auto& engine = rig.engine;
    rig.load("stag0404");
    rig.wait_ready();
    rig.quiet();
    check(rig.models->has_sequence("e_infermo", "SQ_PART"), "Infermon's copying attack");
    auto far_away = rig.player()->node->matrix;
    far_away(3, 1) += 200;
    auto* imperialdramon = rig.make("e_impdra", 0, row_of(rig, "e_impdra"), far_away);
    check(!engine.spawn_boss_here(), "stag0404's Imperialdramon is no boss");
    const int first = rig.place(kInfermo, 1);
    check(first == 1 && imperialdramon->generated, "Infermon beside it: " + text_of(rig.answers.back().done));
    imperialdramon->generated = false;
    const int row = rig.spawned().at(0)->record;
    int age = 0;
    while (age < 3000 && !copies_itself(rig, age, 3)) {
        rig.step();
        ++age;
    }
    const auto all = std::count_if(rig.models->rams().begin(), rig.models->rams().end(),
                                   [](const auto& ram) { return ram->generated && ram->info_name == "e_infermo"; });
    std::cout << "  Infermon: " << all << " after " << age << " steps\n";
    check(all >= 3 && engine.spawned_monsters() == all, "every copy has the mark: " + std::to_string(engine.spawned_monsters()) + " of " + std::to_string(all));
    const auto family = rig.spawned();
    check(std::all_of(family.begin(), family.end(), [&](const ModelRam* ram) { return ram->record == row; }), "and the row of the first");
    const auto fall = rig.fell(*family.front());
    check(fall.over && fall.exp > 0 && !fall.defeats && !fall.criticals && !fall.items, "a copy pays as the first: EXP and nothing else");
    const int left = int(rig.spawned().size());
    const auto done = rig.clear();
    rig.steps(3);
    check(done.result == std::uint8_t(StaffResult::applied) && done.value >= left && left > 0 && !engine.spawned_monsters(),
          "one clear takes them all: " + text_of(done));
    rig.quiet();
}

void hub(Rig& rig) {
    rig.load("stagml12");
    for (int i = 0; i < 2400 && !rig.engine.staff_safe(0, false); ++i) rig.step();
    const auto done = rig.list();
    check(!rig.engine.spawnable_monsters() && is(done, StaffResult::invalid, 0), "nothing in the hub: " + text_of(done));
}

// ---------------------------------------------------------------------------
// Two engines of one group
// ---------------------------------------------------------------------------
// A part of a run: asked before every step, with the steps since it began,
// until it is over. It decides from the engine alone, so every engine of the
// group does the same at the same frame.
using Part = std::function<bool(Rig&, int)>;

Part pause(int steps) {
    return [steps](Rig&, int age) { return age >= steps; };
}
// Ready, and slot 0 where the most monsters have room, at most 300 units
// away (the ways into the stages are narrow).
Part in_the_open(std::string_view model) {
    return [model, moved = false](Rig& rig, int age) mutable {
        if (!rig.get_ready(age)) return false;
        if (moved) return true;
        moved = true;
        const Mat4 before = rig.player()->node->matrix;
        const auto& world = rig.engine.get<HitLandManager>()->world();
        Mat4 best = before;
        std::size_t most = 0;
        for (int n = 0; n < 11 * 11; ++n) {
            const auto land = world.check_land({before(3, 0) + 60.0f * float(n % 11 - 5), before(3, 1), before(3, 2) + 60.0f * float(n / 11 - 5)}, 3.0f, 20.0f, 40.0f);
            if (!land.found || !land.in_range) continue;
            Mat4& at = rig.player()->node->matrix;
            at(3, 0) = land.position.x;
            at(3, 1) = land.position.y;
            at(3, 2) = land.position.z;
            if (const auto room = rig.engine.spawn_spots(0, model, 0, 12).size(); room > most) {
                most = room;
                best = at;
            }
            at = before;
        }
        // The narrow entrance of dngq6b01 cannot accommodate a Mammothmon. Try the central rooms
        // as well and stay off scripted mats when relocating the player.
        if (!most) {
            const auto mats = rig.engine.get<MatCtrlManager>()->mat_boxes();
            for (int n = 0; n < 49 * 49 && !most; ++n) {
                const auto land = world.check_land({50.0f * float(n % 49 - 24), before(3, 1), 50.0f * float(n / 49 - 24)}, 3.0f, 60.0f, 90.0f);
                if (!land.found || !land.in_range) continue;
                if (std::any_of(mats.begin(), mats.end(), [&](const auto& box) {
                        return land.position.x >= box.min.x - 12 && land.position.x <= box.max.x + 12 &&
                               land.position.z >= box.min.z - 12 && land.position.z <= box.max.z + 12;
                    })) continue;
                Mat4& at = rig.player()->node->matrix;
                at(3, 0) = land.position.x;
                at(3, 1) = land.position.y;
                at(3, 2) = land.position.z;
                most = rig.engine.spawn_spots(0, model, 0, 12).size();
                if (most) best = at;
                at = before;
            }
        }
        std::cout << "  room for " << most << " at (" << best(3, 0) << ", " << best(3, 1) << ", " << best(3, 2) << ")\n";
        rig.put(best);
        return false;
    };
}
Part order(std::int32_t a, std::int32_t b, StaffSpawnMode mode) {
    return [a, b, mode, id = std::uint32_t(0)](Rig& rig, int age) mutable {
        if (age == 0) id = rig.ask(a, b, std::int32_t(mode));
        return rig.answer(id) != nullptr;
    };
}

struct Track {
    std::vector<std::uint8_t> load;
    std::uint64_t first{}, last{};
    std::map<std::uint64_t, std::uint64_t> fingerprints, states;
    std::vector<Answer> answers;
    std::vector<int> alive; // the spawned monsters at the end of each part
};

// The host's run from the load on, or (until > 0) another engine's up to the same frame.
Track play(Rig& rig, const std::string& stage, std::vector<Part> parts, std::uint64_t until = 0) {
    Track out;
    for (int i = 0; !until && i < 6000 && !(rig.engine.stage_name() == stage && rig.engine.stage_snapshot()); ++i) rig.step();
    out.first = rig.engine.frame();
    out.load = rig.engine.snapshot_bytes(SnapshotForm::raw);
    rig.answers.clear();
    std::size_t part = 0;
    for (int age = 0; until ? rig.engine.frame() < until : part < parts.size();) {
        if (part < parts.size() && parts[part](rig, age++)) {
            out.alive.push_back(rig.engine.spawned_monsters());
            ++part;
            age = 0;
        }
        check(age < 6000, "part " + std::to_string(part) + " of the run ends");
        rig.step();
        const auto frame = rig.engine.frame();
        out.fingerprints[frame] = rig.engine.net_fingerprint();
        if (frame % 30 == 0 && rig.engine.state_safe()) out.states[frame] = rig.engine.tick_state_hash();
    }
    out.last = rig.engine.frame();
    out.answers = rig.answers;
    return out;
}

Track side_by_side(const std::filesystem::path& data, const char* stage, bool shield, const std::function<std::vector<Part>()>& parts) {
    Track host, mate;
    {
        Rig rig(data, stage, 2);
        rig.shield = shield;
        host = play(rig, stage, parts());
    }
    {
        Rig rig(data, host.load);
        rig.shield = shield;
        check(rig.engine.frame() == host.first && rig.engine.stage_name() == stage, "the second engine starts at the host's load");
        mate = play(rig, stage, parts(), host.last);
    }
    std::cout << "  " << stage << ": " << host.fingerprints.size() << " steps, " << host.states.size() << " tick states, monsters after each part:";
    for (const int n : host.alive) std::cout << ' ' << n;
    std::cout << '\n';
    for (const auto& answer : host.answers) std::cout << "    op " << answer.done.id << " at " << answer.frame << ": " << text_of(answer.done) << '\n';
    const auto same = [&](const auto& a, const auto& b, const char* what) {
        for (const auto& [frame, value] : a) {
            const auto it = b.find(frame);
            check(it != b.end() && it->second == value, std::string(stage) + ": another " + what + " at " + std::to_string(frame));
        }
        check(a.size() == b.size(), std::string(stage) + ": as many of each " + what);
    };
    same(host.fingerprints, mate.fingerprints, "fingerprint");
    same(host.states, mate.states, "tick state");
    check(host.states.size() > 10, std::string(stage) + ": tick states were compared");
    check(host.answers == mate.answers && host.alive == mate.alive, std::string(stage) + ": the same answers at the same frames");
    return host;
}

void groups(const std::filesystem::path& data) {
    // Goburimon fight two members; one falls, a third member joins, a fork takes the second away.
    const auto fight = side_by_side(data, "stag0101", false, [] {
        return std::vector<Part>{
            in_the_open("e_goburi"),
            order(kGoburi, 3, StaffSpawnMode::spawn),
            pause(150),
            [before = std::size_t(0)](Rig& rig, int age) mutable {
                const auto now = rig.spawned();
                if (age == 0) before = now.size();
                if (now.empty() || now.size() < before) return true;
                if (now.front()->hp > 0 && now.front()->muteki == 0.0f) rig.strike(*now.front());
                return false;
            },
            [](Rig& rig, int) {
                if (!rig.engine.joinable()) return false;
                rig.engine.online_join_player(2, rig.engine.carry_player(1), 0);
                return true;
            },
            pause(120),
            order(kOgre, 1, StaffSpawnMode::spawn),
            pause(60),
            [](Rig& rig, int) {
                if (!rig.engine.membership_safe()) return false;
                (void)rig.engine.online_split(0b0010, ForkKind::in_stage);
                return true;
            },
            pause(120),
            order(-1, 0, StaffSpawnMode::clear),
            pause(30),
        };
    });
    const auto applied = [](const Track& track, std::size_t n) {
        return n < track.answers.size() && track.answers[n].done.result == std::uint8_t(StaffResult::applied) ? track.answers[n].done.value : 0;
    };
    const int came = applied(fight, 0);
    check(fight.answers.size() == 3 && fight.alive.size() == 12 && came == 3 && applied(fight, 1) == 1,
          "three Goburimon came, later an Ogremon: " + std::to_string(came));
    // (Part 5 is the pause after the join: the one that fell counts until its model's next update.)
    check(fight.alive[5] == came - 1 && fight.alive[9] == came, "one fell; the join and the fork leave the others where they are");
    check(applied(fight, 2) == came && fight.alive[11] == 0, "the clear takes the rest");

    // Mecha Rogue 03 stays in the air until it goes, Infermon copies itself.
    const auto copies = side_by_side(data, "stag0401", true, [] {
        const auto rogue = [](const Rig& rig) {
            const auto now = rig.spawned();
            const auto at = std::find_if(now.begin(), now.end(), [](const ModelRam* ram) { return ram->info_name == "e_mecha3"; });
            return at == now.end() ? nullptr : *at;
        };
        return std::vector<Part>{
            in_the_open("e_infermo"),
            order(kMecha3, 1, StaffSpawnMode::spawn),
            order(kInfermo, 2, StaffSpawnMode::spawn),
            [](Rig& rig, int age) { return copies_itself(rig, age, 5) || age > 3000; },
            [rogue](Rig& rig, int) {
                auto* ram = rogue(rig);
                if (ram) ram->on_ground = false;
                return !ram;
            },
            order(-1, 0, StaffSpawnMode::clear),
            pause(30),
        };
    });
    check(copies.alive.size() == 7 && applied(copies, 0) == 1 && applied(copies, 1) > 0, "Mecha Rogue 03 and Infermon came");
    check(copies.alive[3] >= 5, "Infermon copied itself");
    check(applied(copies, 2) > 0 && copies.alive[6] == 0, "one clear takes them all");
}

// ---------------------------------------------------------------------------
// Every monster of every stage
// ---------------------------------------------------------------------------
constexpr std::array kStages{
    "dng101b1", "dng101b2", "dng102b1", "dng102b2", "dng102b3", "dng103f1", "dng103f2", "dng204b1", "dng204b2", "dng205b1", "dng205b2", "dng205b3",
    "dng206f1", "dng206f2", "dng307b1", "dng307b2", "dng308b1", "dng308b2", "dng308b3", "dng309b1", "dng309b2", "dng309b3", "dng309b4", "dng310f1",
    "dng310f2", "dng310f3", "dng411b1", "dng411b2", "dng411b3", "dng412b1", "dng412b2", "dng412b3", "dng412b4", "dngq1b1e", "dngq1b2e", "dngq6b01",
    "dngq7b1e", "dngq7b2e", "dngq8b1e", "dngq8b2e", "dngq8b3e", "dngq8b3h", "dngq8b3v", "stag0001", "stag0101", "stag0102", "stag0104", "stag0201",
    "stag0202", "stag0204", "stag0301", "stag0302", "stag0303", "stag0304", "stag0401", "stag0403", "stag0404", "staggf01", "staggf02", "staggf04",
};
constexpr std::array kAdditionalStages{
    "dngq2b1e", "dngq2b2e", "dngq2b2h", "dngq3b1e", "dngq3b2e", "dngq4b1e", "dngq4b1h", "dngq4b1v", "dngq4b2e", "dngq4b2h", "dngq4b2v",
    "stag0103", "stag0203", "dngq5b1e", "dngq5b1h", "dngq5b1v", "stag0205",
};
static_assert(kStages.size() + kAdditionalStages.size() == 77);
constexpr std::array kRefusedStages{
    "stag0000", "staggf03", "stagbs01", "stagbs02", "stagbs03", "stagbs04", "stagbs05", "stagbs06",
};

// One of them comes, runs and falls or is cleared: what was wrong, "" nothing.
// Inspect open scene branches. A working collision body alone is insufficient.
bool in_scene(Engine& engine, const Node* wanted) {
    std::set<const Node*> seen;
    std::vector<const Node*> todo{engine.global_root()};
    while (!todo.empty()) {
        const auto* node = todo.back();
        todo.pop_back();
        if (!node || node->hidden || !seen.insert(node).second) continue;
        if (node == wanted) return true;
        for (std::size_t i = 0; i < node->children.size(); ++i)
            if (node->child_enabled(i)) todo.push_back(node->children[i]);
    }
    return false;
}

std::string try_monster(Rig& rig, std::int32_t which, bool defeat) {
    auto& engine = rig.engine;
    const std::string model(kSpawnModels[std::size_t(which)]);
    const bool mecha = model == "e_mecha4" || model == "e_mecha5", pharaohmon = model == "e_pharaoh";
    const std::string_view entry = mecha || pharaohmon || (spawn_boss(which) && model != "e_arachne" && model != "e_tonogeko") ? "SQ_NENTR" : "SQ_ENTR";
    rig.quiet();
    rig.wait_ready();
    // (The log keeps its last 400 lines: only those after this one are the monster's.)
    const std::string begin = "test: " + engine.stage_name() + " " + model;
    engine.log(begin);
    std::string problem;
    const auto first = rig.spawn(which);
    if (is(first, StaffResult::no_space, 0)) {
        // The narrow entrance can be too small for a guest. Sample the floor with the actual
        // width of the newly loaded family before trying other entry points at the doors.
        auto walk = in_the_open(model);
        for (int i = 0; i < 300 && !walk(rig, i); ++i) rig.step();
        rig.quiet(); // Crossing a generator radius during the move can start the stage's own wave.
        if (rig.place(which, 1) != 1) return "does not come, " + text_of(rig.answers.back().done);
    } else if (!is(first, StaffResult::applied, 1)) return "does not come, " + text_of(first);
    const auto now = rig.spawned();
    if (now.size() != 1) return std::to_string(now.size()) + " marked models";
    const auto& ram = *now[0];
    const int row = engine.spawn_record(which);
    if (row < 0 || ram.record != row || ram.hp != rig.db->number("enemy", row, "HPMAX").value_or(0)) problem += " row " + std::to_string(ram.record);
    if (ram.info_name != model || ram.seq_name != entry) problem += " enters as " + ram.info_name + " with " + ram.seq_name;
    int age = 0;
    while (age < 600 && ram.generated && ram.seq_name == entry) {
        rig.step();
        ++age;
    }
    bool visible = false;
    // The train moves out of reach of a stationary enemy in under a second.
    // Strike as it lands, while it is still within the player's reach.
    const bool moving = engine.stage_name() == "stag0203" || engine.stage_name() == "stag0103";
    const int wait = moving ? 1 : pharaohmon ? 900 : 60;
    for (int i = 0; i < wait; ++i) {
        rig.step();
        if (!visible && i % 10 == 0) visible = in_scene(engine, ram.node);
    }
    if (!ram.generated || !ram.staff_spawned || !ram.seq || ram.seq_name == entry || ram.hp <= 0)
        return problem + " does not run: " + ram.seq_name + " after " + std::to_string(age) + " steps";
    if (!visible && !in_scene(engine, ram.node)) problem += " missing from the visible scene";
    if (!spawn_boss(which) && (ram.label == "BOSS" || std::any_of(ram.labels.begin(), ram.labels.end(), [](const auto& label) { return label.second == "BOSS"; })))
        problem += " is a boss";
    if (pharaohmon && std::any_of(rig.models->rams().begin(), rig.models->rams().end(),
                                  [&](const auto& other) {
                                      return other->generated && other->info_name == "e_mummy" &&
                                             !rig.generators->lists_enemy(other->info_name, other->index);
                                  }))
        problem += " calls Mummymon";
    if (defeat) {
        const auto fall = rig.fell(ram);
        if (!fall.over || fall.defeats || fall.criticals || fall.items || (fall.exp <= 0 && rig.db->number("enemy", row, "EXP").value_or(0) > 0))
            problem += " falls with over " + std::to_string(fall.over) + " EXP " + std::to_string(fall.exp) + " defeats " + std::to_string(fall.defeats) +
                       " critical " + std::to_string(fall.criticals) + " items " + std::to_string(fall.items) +
                       " seq " + ram.seq_name + " hp " + std::to_string(ram.hp) + " ctrl " + std::to_string(ram.control_enabled) +
                       " muteki " + std::to_string(ram.muteki) + " player " + rig.player()->seq_name + " pending " + std::to_string(bool(engine.pending_stage()));
    }
    (void)rig.clear();
    rig.steps(3);
    if (engine.spawned_monsters()) problem += " stays after a clear";
    const auto& lines = engine.log_lines();
    for (auto line = std::find(lines.rbegin(), lines.rend(), begin).base(); line != lines.end(); ++line)
        if (line->starts_with("script ") && (line->find(" stopped: ") != std::string::npos || line->find("decode failed") != std::string::npos))
            problem += " [" + *line + "]";
    return problem;
}

void extra_fields(Rig& rig) {
    for (const std::string stage : kAdditionalStages) {
        rig.load(stage);
        const auto mask = rig.engine.spawnable_monsters();
        check((mask & (1u << kGoburi)) != 0, "guest in " + stage);
        if (stage.starts_with("dngq4b2")) check(!(mask & (1u << monster("e_anomalo"))), "resident Scorpiomon");
        if (stage.starts_with("dngq2")) {
            const auto before = rig.engine.script_mentions("hit_e_mummy.lua", "g_counter_total");
            check(before, "quest has a scoring script");
            // g_counter_total in the three quest scripts sums COUNTERget(3) through COUNTERget(6).
            const auto counters = [&] { return std::array{rig.engine.counter(3), rig.engine.counter(4), rig.engine.counter(5), rig.engine.counter(6)}; };
            const auto original = counters();
            const auto problem = try_monster(rig, monster("e_mummy"), true);
            check(problem.empty(), stage + " neutral Mummymon: " + problem);
            check(original == counters(), stage + " gives no quest score for a marked kill");
            check(rig.engine.script_mentions("hit_e_mummy.lua", "g_counter_total"), "normal quest script still present");
        } else {
            const auto problem = try_monster(rig, kGoburi, true);
            check(problem.empty(), stage + " Goburimon: " + problem);
        }
    }
}

void sleeping_waves(Rig& rig) {
    for (const auto& [stage, name] : {std::pair{"stag0204", "e_mummy"}, std::pair{"stag0403", "e_mecha3"},
                                      std::pair{"stag0403", "e_megadra"}, std::pair{"dng206f1", "e_mummy"}}) {
        rig.load(stage);
        rig.quiet();
        rig.wait_ready();
        check(rig.place(monster(name), 1) == 1 && rig.engine.spawn_donor(name), std::string(stage) + " can borrow " + name);
        (void)rig.clear();
        rig.steps(5);
        // The generator's FIND_SPACE and an ordinary script's GENERATE must both see the pre-spawn inventory.
        Packet free;
        rig.engine.messenger().send(rig.engine, "MODELCTRL", name, -1, "FIND_SPACE", free);
        check(free.ints.empty(), std::string(stage) + " keeps its sleeping waves");
        Packet generate;
        generate.matrices.push_back(rig.player()->node->matrix);
        generate.strings.emplace_back("SQ_ENTR");
        generate.ints = {rig.engine.spawn_record(monster(name)), 100};
        check(!rig.send("MODELCTRL", name, 0, "GENERATE", std::move(generate)), "no stage script can take this family");
    }
}

// Start the shuffle after the staff action to exercise the first wave's
// scan of all loaded families. Neither the draw nor the pool may change.
void shuffle_after_spawn(const std::filesystem::path& data) {
    for (const char* stage : {"stag0001", "dngq6b01"}) {
        const auto run = [&](bool borrow) {
            Rig rig(data, stage, 1);
            rig.arrive(stage);
            rig.wait_ready();
            rig.quiet();
            if (borrow) {
                check(rig.place(kTyrano, 1) == 1 && rig.engine.spawn_donor("e_tyrano"), "a guest before the first shuffled wave");
                (void)rig.clear();
            }
            rig.quiet();
            rig.engine.cheats().randomizer = {617, dw4::engine::randomizer::kRulesPlaces, dw4::engine::randomizer::option::enemies_wave};
            std::vector<std::string> draws;
            for (const auto& [name, cleared] : rig.generators->cleared()) {
                if (name.empty()) continue;
                rig.quiet();
                rig.restart(name);
                const auto wave = rig.wave(name);
                if (wave.members.empty()) continue;
                draws.push_back(name);
                for (const auto& family : wave.models) draws.push_back(family);
                if (draws.size() >= 16) break;
            }
            check(!draws.empty() && !rig.generators->shuffle_pool().empty(), std::string(stage) + " has shuffled waves");
            return std::pair{rig.generators->shuffle_pool(), draws};
        };
        const auto control = run(false);
        check(control == run(true), std::string(stage) + " staff families stay out of the shuffle");
    }
}

void donor_matrix(const std::filesystem::path& data, bool full) {
    std::vector<std::string> stages{"stag0101", "dng101b1", "stag0001", "dngq2b2e", "dngq2b2h", "dngq3b1e", "stag0103", "stag0203"};
    if (full) {
        stages.assign(kStages.begin(), kStages.end());
        stages.insert(stages.end(), kAdditionalStages.begin(), kAdditionalStages.end());
    }
    int pairs = 0;
    std::vector<std::string> problems;
    for (const auto& stage : stages) {
        // Keep the synthetic character and the stage's story independent. Thousands of sequential
        // fights otherwise level up one player until its deliberately high test stats overflow.
        std::optional<Rig> visit;
        bool reload = false;
        for (int m = 0; m < int(kSpawnModels.size()); ++m) {
            std::string problem;
            try {
                // The opening runs its introduction on a direct start. A door from the
                // opening back into itself is not a route the game provides.
                if (m == 0 || reload || (stage == "stag0001" && m % kSpawnMaxBorrowed == 0)) {
                    // Only the first quest floor starts the timer. A direct load of the
                    // second would immediately run the time-out scene, disabling combat.
                    const bool second = stage.starts_with("dngq2b2");
                    const char* first = second ? "dngq2b1e" : stage.c_str();
                    visit.emplace(data, first, 1);
                    visit->arrive(first);
                    if (second) {
                        visit->wait_ready();
                        visit->load(stage);
                    }
                } else if (m % kSpawnMaxBorrowed == 0) visit->load(stage);
                auto& rig = *visit;
                rig.wait_ready();
                reload = false;
                if (!(rig.engine.spawnable_monsters() & (1u << m))) continue;
                ++pairs;
                problem = try_monster(rig, m, true);
                if (rig.engine.stage_name() != stage || rig.engine.pending_stage()) problem += " stage changed";
            } catch (const std::exception& error) {
                problem = error.what();
            }
            if (!problem.empty()) {
                const auto message = stage + " " + std::string(kSpawnModels[std::size_t(m)]) + ": " + problem;
                problems.push_back(message);
                std::cout << message << std::endl;
                reload = true;
            }
        }
    }
    std::cout << "  " << pairs << " guest fights in " << stages.size() << " stages\n";
    // The full roster has 22 reservations for the stage's own scripted fights.
    check(pairs == (full ? 77 * 30 - 22 : 8 * 30), "every guest fight in the selected stages");
    std::string extra;
    for (const auto& line : problems) extra += "\n   " + line;
    check(problems.empty(), std::to_string(problems.size()) + " guest fight problems" + extra);
}

void donor_checkpoint(const std::filesystem::path& data) {
    std::vector<std::uint8_t> load, state;
    std::uint64_t load_end = 0;
    std::vector<std::uint64_t> later;
    {
        Rig rig(data, "dng101b1", 2);
        rig.arrive("dng101b1");
        rig.wait_ready();
        rig.quiet();
        auto& e = rig.engine;
        load = e.snapshot_bytes(SnapshotForm::raw);
        load_end = e.load_end_frame();
        check(load_end != 0, "the host has a known end of the load");
        const auto before = e.net_fingerprint();
        auto status = e.prepare_spawn(kGoburi);
        while (status == SpawnRead::pending) status = e.prepare_spawn(kGoburi);
        check(status == SpawnRead::ready && before == e.net_fingerprint(), "prefetch changes no gameplay");
        for (const auto k : {kGoburi, kOgre, kTyrano}) {
            check(rig.place(k, 1) == 1, "a borrowed monster " + std::to_string(k));
            check(e.spawn_donor(kSpawnModels[std::size_t(k)]), "borrowed model recorded");
            check(e.prepare_spawn(k) == SpawnRead::present, "a repeated command needs no file");
        }
        check(rig.place(28, 1) == 1, "guest LordKnightmon");
        check(is(rig.spawn(23), StaffResult::no_space, 3), "only one guest boss");
        check(is(rig.spawn(kInfermo), StaffResult::no_space, 2), "four borrowed families per visit");
        check(e.spawn_record(28) == 97, "first area boss strength");
        check(std::count_if(e.topology_journal().begin(), e.topology_journal().end(), [](const auto& entry) {
            return entry.kind == Engine::TopologyEntry::spawn_donor;
        }) == 4, "journal names all four families");
        rig.steps(90);
        for (int i = 0; i < 500 && !e.state_safe(); ++i) rig.step();
        state = e.save_tick_state();
        for (int i = 0; i < 300; ++i) {
            rig.step();
            later.push_back(e.net_fingerprint());
        }
    }
    for (int join = 0; join < 2; ++join) {
        Rig rig(data, load);
        rig.engine.set_replay(true);
        while (rig.engine.frame() < load_end) rig.step();
        rig.engine.set_replay(false);
        check(rig.engine.load_end_frame() == load_end, "the joiner has loaded the stage first");
        rig.engine.apply_tick_state(state);
        const auto again = rig.engine.save_tick_state();
        check(again == state, "the joiner writes back the same checkpoint");
        state = again;
        if (!rig.engine.held()) rig.engine.traverse_scene();
        for (const auto expected : later) {
            rig.step();
            check(expected == rig.engine.net_fingerprint(), "checkpoint replay of borrowed families");
        }
    }
    side_by_side(data, "dng101b1", true, [] {
        return std::vector<Part>{in_the_open("e_nume"), order(kGoburi, 1, StaffSpawnMode::spawn),
                                 order(kOgre, 1, StaffSpawnMode::spawn), order(kTyrano, 1, StaffSpawnMode::spawn), pause(400)};
    });
}

void every_stage(Rig& rig) {
    auto& engine = rig.engine;
    std::vector<std::string> problems;
    std::set<std::int32_t> fallen;
    int pairs = 0;
    for (const std::string stage : kStages) {
        std::string_view doing = "load";
        try {
            rig.load(stage);
            const auto here = engine.spawnable_monsters(), expected = families_of(stage);
            if ((here & expected) != expected) problems.push_back(stage + ": the monsters " + std::to_string(here) + ", not " + std::to_string(expected));
            doing = "start";
            rig.wait_ready();
            for (std::int32_t m = 0; m < std::int32_t(kSpawnModels.size()); ++m) {
                if (!(expected & (1u << m))) continue;
                ++pairs;
                doing = kSpawnModels[std::size_t(m)];
                // (Each falls once, the three with an entrance of their own everywhere.)
                const bool own = doing == "e_mecha4" || doing == "e_mecha5" || doing == "e_pharaoh";
                if (const auto problem = try_monster(rig, m, fallen.insert(m).second || own); !problem.empty())
                    problems.push_back(stage + " " + std::string(doing) + ":" + problem);
                if (engine.stage_name() != stage || engine.pending_stage()) throw std::runtime_error("the stage changed");
            }
        } catch (const std::exception& error) {
            problems.push_back(stage + " " + std::string(doing) + ": " + error.what());
        }
    }
    for (const auto& note : engine.notes())
        if (note.text.find("ded_e_") != std::string::npos) problems.push_back("a boss's end: " + note.text);
    for (const std::string stage : kRefusedStages) {
        rig.load(stage);
        if (const auto here = engine.spawnable_monsters()) problems.push_back(stage + " has monsters: " + std::to_string(here));
    }
    std::string all;
    for (const auto& problem : problems) all += "\n    " + problem;
    std::cout << "  " << pairs << " monsters in " << kStages.size() << " stages, " << problems.size() << " problems" << all << '\n';
    check(problems.empty(), std::to_string(problems.size()) + " problems, listed above");
    check(pairs == 173 && fallen.size() == 21, "all 173 pairs, each monster fell once: " + std::to_string(pairs));
}
} // namespace

int main(int argc, char** argv) {
    try {
        std::string failures;
        monster_list();
        op_numbers();
        std::string data = argc > 1 ? argv[1] : "";
        if (data.empty())
            if (const char* path = std::getenv("DW4_TEST_DATA")) data = path;
        if (!data.empty() && std::filesystem::exists(data)) {
            const auto begin = std::chrono::steady_clock::now();
            // (Every part runs, so one failure does not hide the next.)
            const auto part = [&](const char* name, const auto& run) {
                std::cout << name << std::endl;
                try {
                    run();
                } catch (const std::exception& error) {
                    failures += std::string("\n  ") + name + ": " + error.what();
                    std::cout << "  FAIL: " << error.what() << '\n';
                }
                std::cout << "  (" << std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - begin).count() << " s)" << std::endl;
            };
            part("two engines", [&] { groups(data); });
            {
                Rig rig(data, "stag0101", 1);
                part("one member in stag0101", [&] { one_member(rig); });
                part("a boss", [&] { boss(rig); });
                part("Imperialdramon and Infermon", [&] { imperialdramon_and_infermon(rig); });
                part("the hub", [&] { hub(rig); });
                part("every stage", [&] { every_stage(rig); });
                part("new fields", [&] { extra_fields(rig); });
                part("sleeping waves", [&] { sleeping_waves(rig); });
            }
            part("ground attacks under Imperialdramon", [&] { low_attacks(data); });
            part("guest monsters", [&] { donor_matrix(data, std::getenv("DW4_SPAWN_SWEEP") != nullptr); });
            part("shuffle after a staff spawn", [&] { shuffle_after_spawn(data); });
            part("guest checkpoint", [&] { donor_checkpoint(data); });
        } else {
            std::cout << "the engine's part skipped (no game data: DW4_TEST_DATA)\n";
        }
        if (!failures.empty()) throw std::runtime_error(failures);
        std::cout << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL after " << checks << " checks: " << e.what() << "\n";
        return 1;
    }
}
