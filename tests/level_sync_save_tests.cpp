// The level sync and the character save: whatever cap a slot has, the record
// holds the player's own values (GameSystem::real_player, make_record).
// Without the game data the conversion alone; with it (argument 1 or
// DW4_TEST_DATA):
//  - one online engine in stag0101, a guest of level 200 in slot 1 at the cap
//    33: the record at every step of a stage load, with and without the cap,
//    and after each part of a scripted run (kills, a skill-up, a level-up, the
//    staff tools, a defeat and standing up, other items, a JOIN, the way home);
//  - then one offline engine: the record before, during and after a cap byte
//    for byte, and every record of the run loaded and saved again.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/level_sync.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/online_membership.hpp"
#include "dw4/engine/save_menu.hpp"
#include "dw4/save_data.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
using dw4::save::Record;
using Bytes = std::array<std::uint8_t, dw4::save::kRecordSize>;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
std::string str(std::int64_t value) { return std::to_string(value); }

// The host in slot 0 plays level 30; the item caps for every guest are on.
constexpr GuestLevel kOrder{33, 30, 0, GuestLevel::gear_for_all};

// ---------------------------------------------------------------------------
// Without the game data
// ---------------------------------------------------------------------------
void without_a_cap() {
    GameSystem sys;
    auto& p = sys.players[1];
    p.stats.level = 300;
    p.hp = 20000;
    p.max_hp = 54071;
    p.mp = 7;
    p.max_mp = 900;
    const auto own = sys.real_player(1);
    check(own.hp == 20000 && own.max_hp == 54071 && own.mp == 7 && own.max_mp == 900 && own.stats.level == 300, "the slot as it is");
}

// Exercise the actual save room, including a direct load before the stage
// database exists. The original form and its new neighbor share an actor.
void offline_form() {
    Engine engine{dw4::MountedResources{}};
    auto& sys = *engine.get<GameSystem>();
    auto& p = sys.players[1];
    p.joined = p.stats.ready = true;
    p.unique = 42;
    p.base_isuse[0] = 1;
    p.stats.level = 8;
    p.stats.exp = GameSystem::level_start_exp(8);
    p.stats.skill[1] = 25;
    p.upcnt[7] = 10;
    constexpr int form = extra_forms::kuzuhamon;
    const auto normal = sys.make_record(engine, 1);
    check(!normal.extra, "an ordinary character has no extension");
    p.base_flags[extra_forms::normal_finished_flag] = 1; // its own story has finished Normal
    p.base_isuse[form] = 1;
    sys.load_species(engine, 1, form);
    p.stats.level = 12;
    p.stats.exp = GameSystem::level_start_exp(12) + 35;
    p.stats.skill[1] = 45;
    p.upcnt[7] = 26;
    const auto current = sys.make_record(engine, 1);
    check(current.extra && current.extra->active && current.extra->level == 12 && current.base_level[0] == 8,
          "the extra and original levels are separate");

    SaveCommon room;
    room.records[1] = current;
    check(room.write(engine, 1, 0, 3, 3) == 0, "write the last save box");
    room.io.buffer[4500] = 0xfe; // unrelated padding on a foreign card
    room.players[1].detail2 = 1;
    room.io.result = 2;
    room.io.done = true;
    check(room.read(engine, 1, 0, 3) == 1, "read the save room's box buffers");
    const auto& saved = room.players[1].card->records[3];
    check(saved.extra == current.extra && saved.original == current.original, "the menu keeps the complete extension");
    p = GameSystem::PlayerSlot{};
    p.joined = true;
    sys.apply_record(engine, 1, saved, false);
    check(p.stats.species == form && p.digimon == extra_forms::actor && p.stats.level == 12 && p.stats.exp == current.extra->exp &&
              p.stats.skill[1] == 45 && p.upcnt[7] == 26 && p.hp == current.hp && p.mp == current.mp,
          "the active extra form loads without the database");
    sys.load_species(engine, 1, 0);
    check(p.stats.level == 8 && p.stats.skill[1] == 25 && p.upcnt[7] == 10, "the shared actor's original progress is intact");
    const auto back = sys.make_record(engine, 1);
    check(back.extra && !back.extra->active && back.extra->exp == current.extra->exp && back.extra->upcnt[7] == 26,
          "changing back retains extra progress");
    sys.apply_record(engine, 1, back, false);
    check(p.stats.species == -1 && p.base_level[form] == 12 && p.base_isuse[form] == 1,
          "an original form still waits for the database and keeps the extra row");

    StageSnapshot stage;
    stage.system = std::make_shared<GameSystem>(sys);
    stage.extra_forms_enabled = true;
    const auto bytes = encode_snapshot(stage);
    const auto loaded = decode_snapshot(bytes);
    const auto& slot = static_cast<const GameSystem*>(loaded.system.get())->players[1];
    check(loaded.extra_forms_enabled && slot.base_exp[form] == current.extra->exp && slot.base_skill[form][1] == 45 &&
              slot.base_upcnt[form][7] == 26 && encode_snapshot(loaded) == bytes, "the extra row survives a save state");

    auto refused = [](auto action) {
        try { action(); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    PlayerCarry carry;
    carry.slot = slot;
    check(decode_carry(encode_carry(carry)).slot.base_level[form] == 12, "an extended carry preserves dormant progression");
    stage.online.enabled = true;
    check(refused([&] { (void)encode_snapshot(stage); }), "online snapshots refuse an offline extension");
    auto unfinished = saved;
    unfinished.flags[extra_forms::normal_finished_flag] = 0;
    sys.apply_record(engine, 1, unfinished, false);
    check(p.stats.species == -1 && !p.base_isuse.contains(form) && p.base_level[form] == 1 && p.stats.level == 8,
          "without a finished story of its own the character stays its original form");
    room.records[1] = normal;
    room.players[1].detail2 = 0;
    check(room.write(engine, 1, 0, 1, 3) == 0, "another box");
    const auto box = [&] { return dw4::save::decode_offline_box(std::span(room.io.buffer).subspan(3 * dw4::save::kRecordStride)); };
    check(box() && box()->extra == saved.extra && room.io.buffer[4500] == 0xfe, "a neighboring save keeps the box and padding");
    room.players[1].detail2 = 0;
    check(room.write(engine, 1, 0, 3, 3) == 0 && box() && !box()->extra, "and an ordinary character can be saved over it");
}

void with_a_cap() {
    Engine engine{dw4::MountedResources{}};
    auto& sys = *engine.get<GameSystem>();
    auto& p = sys.players[1];
    p.joined = p.stats.ready = true;
    p.digimon = "p_agumon";
    p.stats.level = 300;
    p.stats.exp = GameSystem::level_start_exp(300) + 5;
    p.stats.skill.fill(4000);
    p.upcnt.fill(100);
    p.stats.level_cap = 33;
    p.stats.grade_cap = 30;
    p.max_hp = 482;
    p.stats.real_max_hp = 54071;
    p.max_mp = 100;
    p.stats.real_max_mp = 9000;
    struct Share {
        int hp, mp, real_hp, real_mp;
    };
    for (const auto& s : {Share{482, 100, 54071, 9000}, Share{241, 50, 27036, 4500}, Share{1, 0, 112, 0}, Share{0, 0, 0, 0}}) {
        p.hp = s.hp;
        p.mp = s.mp;
        const auto real = sys.real_player(1);
        check(real.hp == s.real_hp && real.max_hp == 54071 && real.mp == s.real_mp && real.max_mp == 9000,
              "HP " + str(s.hp) + " of 482 are " + str(real.hp) + " of the own, MP " + str(real.mp));
        const auto r = sys.make_record(engine, 1);
        check(r.hp == s.real_hp && r.max_hp == 54071 && r.mp == s.real_mp && r.max_mp == 9000 && r.level == 300, "and so in the record");
        check(r.base_level[0] == 300 && r.base_exp[0] == p.stats.exp && r.base_skill[0] == p.stats.skill && r.base_upcnt[0] == p.upcnt,
              "the form's rows are the own ones");
        check(p.hp == s.hp && p.max_hp == 482 && p.mp == s.mp && p.max_mp == 100 && p.stats.level_cap == 33, "the slot plays on as it was");
    }
    // A Power Up of 146 HP: a save meanwhile holds the HP he has without it.
    p.updata[6] = 146;
    p.max_hp += 146;
    p.stats.real_max_hp += 146;
    for (const auto& [hp, real_hp] : {std::pair{482, 54071}, std::pair{241, 27036}, std::pair{600, 54189}, std::pair{628, 54217}, std::pair{0, 0}}) {
        p.hp = hp;
        const auto r = sys.make_record(engine, 1);
        check(r.hp == real_hp && r.max_hp == 54217, "with a Power Up HP " + str(hp) + " of 628 are " + str(r.hp) + " of " + str(r.max_hp));
    }
}

// ---------------------------------------------------------------------------
// Records
// ---------------------------------------------------------------------------
// The first field that differs ("" none).
std::string difference(const Record& a, const Record& b) {
    const std::pair<const char*, std::pair<std::int64_t, std::int64_t>> numbers[] = {
        {"level", {a.level, b.level}},     {"HP", {a.hp, b.hp}},       {"max HP", {a.max_hp, b.max_hp}},
        {"MP", {a.mp, b.mp}},              {"max MP", {a.max_mp, b.max_mp}}, {"X-Data", {a.xdata, b.xdata}},
        {"Bits", {a.bits, b.bits}},        {"bank", {a.bank_bits, b.bank_bits}}, {"Core", {a.main_slot, b.main_slot}},
        {"Board", {a.sub_slot, b.sub_slot}}};
    for (const auto& [name, values] : numbers)
        if (values.first != values.second) return std::string(name) + " " + str(values.first) + ", not " + str(values.second);
    if (a.devices != b.devices) return "the folder";
    if (a.power_socket != b.power_socket) return "the weapon sockets";
    if (a.base_level != b.base_level) return "the forms' levels";
    if (a.base_exp != b.base_exp) return "the forms' EXP";
    if (a.base_skill != b.base_skill) return "the forms' skills";
    if (a.base_upcnt != b.base_upcnt) return "the forms' boosts";
    return dw4::save::encode(a) == dw4::save::encode(b) ? std::string() : std::string("another field");
}
// Without what a stage itself writes: flags, key items, counters.
Record anywhere(Record r) {
    r.flags.fill(0);
    r.flag_folder.fill(0);
    r.counters.fill(0);
    return r;
}

// HP or MP of a form at a level, without items (no cap).
int grown(const DatabaseManager& db, int form, int level, const std::string& what, int boost) {
    // (upper level, origin, base, slope)
    static constexpr int rows[][4] = {{5, 1, 0, 10},      {10, 5, 40, 20},      {20, 10, 140, 50},     {30, 20, 640, 80},     {50, 30, 1440, 120},
                                      {70, 50, 3840, 180}, {110, 70, 7440, 260}, {150, 110, 17840, 180}, {230, 150, 25040, 120}, {999, 230, 34640, 80}};
    const int* row = rows[0];
    for (const auto& r : rows) {
        row = r;
        if (level <= r[0]) break;
    }
    const int base = (level - row[1]) * row[3] + row[2];
    return std::min(base * db.number("shinka", form, what + "_GROW").value_or(0) / 100 + boost + db.number("shinka", form, what + "_INI").value_or(0), 99999);
}

// ---------------------------------------------------------------------------
// The guest
// ---------------------------------------------------------------------------
struct Guest {
    int level = 200, hp_boost = 100, boost = 100, plus = 500;
};
// The slot's own form far above the cap, with items no shop sells; full HP
// and MP.
void grow_up(Engine& engine, int slot, const Guest& g) {
    auto& sys = *engine.get<GameSystem>();
    auto& p = sys.players[std::size_t(slot)];
    auto& s = p.stats;
    s.level = g.level;
    s.exp = GameSystem::level_start_exp(g.level);
    s.skill.fill(std::max(1, GameSystem::skill_limit(g.level) - 50)); // (room to train)
    p.upcnt.fill(g.boost);
    p.upcnt[0] = g.hp_boost;
    p.devices.clear();
    auto add = [&](int type, int record, int rank, int value) {
        p.devices.push_back(ItemDevice{type, record, true, rank, value});
        return int(p.devices.size()) - 1;
    };
    p.power_socket.assign(p.power_socket.size(), -1);
    p.power_pocket.assign(p.power_pocket.size(), -1);
    p.main_pocket.assign(p.main_pocket.size(), -1);
    p.power_socket[0] = add(0, 199, 1, g.plus);
    p.main_slot[0] = add(1, 8, 1, g.plus);
    p.sub_slot[0] = add(2, 26, 0, g.plus);
    p.power_pocket[0] = add(3, 59, 0, 0);
    p.main_pocket[0] = add(3, 14, 0, 0);
    p.devices.push_back(ItemDevice{1, 13, false, 0, 7}); // (a second Core in the folder)
    p.bits = 1000000;
    p.hp = p.mp = 0; // (the calculation fills them)
    sys.recalc_player(engine, slot);
    sys.store_species(slot);
}

// ---------------------------------------------------------------------------
// Online
// ---------------------------------------------------------------------------
// A record of the run and what the slot showed with it.
struct Kept {
    std::string label;
    Bytes bytes{};
    int level{}, exp{}, next_exp{}, cap{}, max_hp{};
};

struct World {
    Engine engine;
    std::vector<StaffDone> answers;
    std::vector<Kept> kept;
    std::uint32_t operation = 0;
    int guest = 1;

    explicit World(const std::filesystem::path& data) : engine(data) {}
    GameSystem& sys() { return *engine.get<GameSystem>(); }
    ModelCtrlManager& models() { return *engine.get<ModelCtrlManager>(); }
    GameSystem::PlayerSlot& p() { return sys().players[std::size_t(guest)]; }
    Record record() { return sys().make_record(engine, guest); }

    void step() {
        std::array<PadSample, 4> pads{};
        for (std::size_t s = 0; s < 4; ++s) pads[s].connected = (engine.online().present >> s & 1u) != 0;
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
        for (const auto& [slot, done] : engine.take_staff_results()) answers.push_back(done);
    }
    template <class Ready> void until(const std::string& what, Ready ready, int limit = 2400) {
        for (int i = 0; i < limit && !ready(); ++i) step();
        check(ready(), what);
    }
    bool up() {
        const auto* self = models().player(guest);
        return !engine.loading() && engine.stage_active() && self && self->generated;
    }
    bool quiet() { return engine.staff_safe(guest, true); }

    // HP and MP of the bar he plays with.
    void set_share(int percent) {
        auto& player = p();
        player.hp = std::max(1, int(std::int64_t(player.max_hp) * percent / 100));
        player.mp = int(std::int64_t(player.max_mp) * percent / 100);
        if (auto* model = models().find(player.digimon, guest)) {
            model->max_hp = player.max_hp;
            model->hp = player.hp;
        }
    }
    void order(const GuestLevel& level) {
        engine.set_guest_level(level);
        until("the order " + str(level.cap) + " takes effect", [&] { return quiet() && p().stats.level_cap == int(level.cap); });
    }
    void keep(const std::string& label) {
        const auto& s = p().stats;
        kept.push_back({label, dw4::save::encode(record()), s.level, s.exp, s.next_exp, s.level_cap, p().max_hp});
    }
    StaffDone staff(const std::string& label, StaffOpKind kind, int a, int b = 0, int c = 0) {
        StaffOp op;
        op.id = ++operation;
        op.slot = std::uint8_t(guest);
        op.op = std::uint8_t(kind);
        op.a = a;
        op.b = b;
        op.c = c;
        engine.online_staff(op);
        const StaffDone* answer = nullptr;
        until("staff " + label + " answers", [&] {
            for (const auto& done : answers)
                if (done.id == op.id) answer = &done;
            return answer != nullptr;
        });
        check(answer->result == std::uint8_t(StaffResult::applied), "staff " + label + " applies, result " + str(answer->result));
        keep("staff " + label);
        return *answer;
    }

    // The way into another stage: the record of every step, from the request
    // to the first picture, against the one before. The first difference.
    std::string travel(const std::string& stage, const BarrierResult& barrier, int arrives) {
        const auto before = anywhere(record());
        std::string wrong;
        int steps = 0;
        auto compare = [&] {
            if (!wrong.empty()) return;
            wrong = difference(anywhere(record()), before);
            if (!wrong.empty()) wrong += " at step " + str(steps);
        };
        engine.request_stage(stage);
        engine.set_barrier(barrier);
        compare();
        bool loaded = false;
        for (; steps < 12000 && !(loaded && !engine.pending_stage() && up()); ++steps) {
            step();
            if (!engine.barrier_set()) guest = arrives;
            loaded = loaded || (!engine.barrier_set() && engine.loading());
            compare();
        }
        check(loaded && up(), stage + ": the guest is there");
        return wrong;
    }
};

BarrierResult next_instance(const GuestLevel& level) {
    BarrierResult next;
    next.decision = Decision::new_instance;
    next.slot_map = {0, 1, -1, -1};
    next.own_slot = 1;
    next.rules.enabled = true;
    next.rules.guest_level = level;
    return next;
}

void loads(World& w) {
    int count = 0;
    const GuestLevel none;
    for (const int boost : {0, 500}) {
        auto order = kOrder;
        if (boost) order.flags = 0; // (that switch in its other position)
        for (const auto& [from, to] : {std::pair{none, none}, std::pair{none, order}, std::pair{order, order}, std::pair{order, none}}) {
            const auto what = "a load, HP boost " + str(boost) + ", cap " + str(from.cap) + " to " + str(to.cap);
            w.order({});
            grow_up(w.engine, w.guest, {200, boost});
            w.order(from);
            w.set_share(100);
            const int own = w.p().stats.real_max_hp;
            const auto wrong = w.travel("stag0101", next_instance(to), 1);
            check(wrong.empty(), what + ": " + wrong);
            const auto& p = w.p();
            check(p.stats.level_cap == int(to.cap) && p.stats.real_max_hp == own && (to.none() ? p.max_hp == own : p.max_hp < own),
                  what + ": the right values in the first picture, " + str(p.max_hp) + " of " + str(own) + " HP");
            w.until(what + ": in the stage", [&] { return w.quiet(); });
            ++count;
        }
    }
    // A wounded guest: the load does to the record what it does without a cap.
    std::array<std::string, 2> wrong, rest;
    std::array<double, 2> hp_change{}, mp_change{};
    int small_hp = 1, small_mp = 1;
    auto unhurt = [](Record r) {
        r.hp = r.mp = 0;
        return anywhere(r);
    };
    for (const bool capped : {false, true}) {
        const auto level = capped ? kOrder : none;
        w.order({});
        grow_up(w.engine, w.guest, {200, 500});
        w.order(level);
        w.set_share(37);
        const auto before = w.record();
        wrong[capped] = w.travel("stag0101", next_instance(level), 1);
        const auto after = w.record();
        rest[capped] = difference(unhurt(after), unhurt(before));
        hp_change[capped] = double(after.hp) / after.max_hp - double(before.hp) / before.max_hp;
        mp_change[capped] = double(after.mp) / after.max_mp - double(before.mp) / before.max_mp;
        if (capped) {
            small_hp = std::max(1, w.p().max_hp);
            small_mp = std::max(1, w.p().max_mp);
        }
        w.until("in the stage", [&] { return w.quiet(); });
    }
    check(wrong[1].empty() || !wrong[0].empty(), "a load with 37 percent HP: " + wrong[1]);
    // (Should the load change it without a cap too: the same with one, HP and
    // MP by the same share.)
    check(rest[1] == rest[0], "a load with 37 percent HP, all but HP and MP: " + rest[1] + "; without a cap " + rest[0]);
    check(std::abs(hp_change[1] - hp_change[0]) * small_hp <= 1.5 && std::abs(mp_change[1] - mp_change[0]) * small_mp <= 1.5,
          "a load with 37 percent HP: the same change of HP and MP as without a cap");
    std::cout << "  " << count + 2 << " loads" << (wrong[0].empty() ? "" : "; without a cap a wounded guest's record changes too: " + wrong[0])
              << '\n';
}

void scripted_run(World& w) {
    auto& engine = w.engine;
    auto& sys = w.sys();
    w.order({});
    grow_up(engine, w.guest, {});
    w.keep("his own values");
    // The host's level comes: the same record.
    const auto own = anywhere(w.record());
    const int own_hp = w.p().max_hp;
    w.order(kOrder);
    check(w.p().stats.lowered() && w.p().max_hp < own_hp, "the guest is lowered");
    auto wrong = difference(anywhere(w.record()), own);
    check(wrong.empty(), "lowered, the record stays: " + wrong);
    w.keep("lowered");
    // One defeated enemy.
    const int start = w.p().stats.exp;
    sys.experience_up(engine, w.guest, 213);
    check(w.p().stats.level == 200 && w.p().stats.next_exp == 13640000 && w.p().stats.exp > start && w.p().stats.exp < 13640000,
          "a K.O. at level 200: level " + str(w.p().stats.level) + ", the next at " + str(w.p().stats.next_exp));
    w.keep("a K.O.");
    // A skill-up: a technique's skill, one point.
    const auto skills = w.p().stats.skill;
    for (int hit = 0; hit < 100000 && w.p().stats.skill == skills; ++hit) fight::skill_up(engine, w.guest, 40000, 1, 1);
    check(w.p().stats.skill != skills, "a skill-up");
    w.keep("a skill-up");
    // A level-up.
    w.p().stats.exp = w.p().stats.next_exp - 1;
    sys.experience_up(engine, w.guest, 213);
    check(w.p().stats.level == 201 && w.p().stats.lowered() && w.p().hp == w.p().max_hp, "level 201, still lowered, full HP");
    w.keep("a level-up");
    for (int i = 0; i < 300; ++i) {
        w.step();
        if (i % 60 == 0) w.keep("an autosave in the fight");
    }
    // The staff tools: they work on the own values and answer in them.
    w.staff("level 205", StaffOpKind::set_level, 205, -1, 1);
    check(w.p().stats.level == 205 && w.p().stats.lowered(), "staff level 205: level " + str(w.p().stats.level));
    w.staff("level 150", StaffOpKind::set_level, 150, -1, 0);
    check(w.p().stats.level == 150 && w.p().stats.skill[0] <= GameSystem::skill_limit(150) && w.p().stats.skill[0] > GameSystem::skill_limit(33),
          "staff level 150: the skills go down to its limit, not to the cap's");
    w.staff("skill", StaffOpKind::skill, -1, 2, 1234);
    check(w.p().stats.skill[2] == 1234, "staff skill 1,234");
    const int before_boost = w.p().stats.real_max_hp, played = w.p().max_hp;
    w.staff("boost", StaffOpKind::boost, -1, 0, 500);
    check(w.p().upcnt[0] == 500 && w.p().stats.real_max_hp == before_boost + 400 && w.p().max_hp == played,
          "staff boost: the own HP rise by 400, those he plays with do not");
    {
        const auto done = w.staff("HP and MP", StaffOpKind::hp_mp, 5000, 300);
        const auto r = dw4::save::decode(w.kept.back().bytes);
        const auto& p = w.p();
        check(std::int64_t(std::abs(r.hp - 5000)) * p.max_hp <= r.max_hp && std::int64_t(std::abs(r.mp - 300)) * p.max_mp <= r.max_mp,
              "staff HP 5,000 and MP 300 are own ones: " + str(r.hp) + " and " + str(r.mp));
        check(done.value == r.hp, "and the answer too: " + str(done.value));
        const auto healed = w.staff("heal", StaffOpKind::heal, 0);
        const auto full = dw4::save::decode(w.kept.back().bytes);
        check(full.hp == full.max_hp && full.mp == full.max_mp && healed.value == full.max_hp, "staff heal answers the own HP: " + str(healed.value));
    }
    // A defeat, and somebody helps him up.
    engine.online_test_hook(w.guest, 1, 0);
    check(w.p().hp == 0 && w.record().hp == 0, "defeated: 0 HP in the record");
    w.keep("defeated");
    for (int i = 1; i < 3000 && w.p().hp == 0; ++i) {
        w.step();
        const auto* body = w.models().player(w.guest);
        const auto* helper = w.models().player(0);
        if (i % 20 || (body && body->generated) || !helper || !helper->node) continue;
        Packet raise;
        raise.matrices.push_back(helper->node->matrix);
        raise.ints = {59, 400};
        engine.messenger().send(engine, "PLAYER2", std::nullopt, w.guest, "RAISE", raise);
    }
    check(w.p().hp > 0 && w.p().stats.lowered(), "he stands up, lowered");
    w.keep("raised");
    w.until("he stands", [&] { return w.quiet(); });
    // Other items, as the equipment window sets them.
    const int weapon = w.p().power_socket[0], core = w.p().main_slot[0];
    auto wear = [&](std::vector<int>& place, int index, const std::string& label) {
        if (auto* old = place[0] >= 0 ? &w.p().devices[std::size_t(place[0])] : nullptr) old->flag = false;
        place[0] = index;
        if (index >= 0) w.p().devices[std::size_t(index)].flag = true;
        sys.recalc_player(engine, w.guest);
        w.keep(label);
        w.step();
    };
    int other = -1;
    for (std::size_t i = 0; i < w.p().devices.size(); ++i)
        if (w.p().devices[i].type == 1 && int(i) != core) other = int(i);
    check(weapon >= 0 && core >= 0 && other >= 0, "a weapon and two Cores");
    wear(w.p().power_socket, -1, "the weapon taken off");
    wear(w.p().power_socket, weapon, "the weapon on again");
    wear(w.p().main_slot, other, "another Core");
    // The host rises one level.
    w.order({34, 31, 0, GuestLevel::gear_for_all});
    w.keep("the host's next level");
    w.order(kOrder);
    // He leaves with his carry and comes back: into the same world, into one
    // without a cap, and into this one again.
    for (const auto& level : {kOrder, GuestLevel{}, kOrder}) {
        w.set_share(100);
        const auto before = anywhere(w.record());
        const auto carry = decode_carry(encode_carry(engine.carry_player(w.guest)));
        engine.online_remove_player(w.guest);
        engine.set_guest_level(level);
        for (int i = 0; i < 60; ++i) w.step();
        engine.online_join_player(w.guest, carry, 0);
        const auto label = "a JOIN at cap " + str(level.cap);
        wrong = difference(anywhere(w.record()), before);
        check(wrong.empty(), label + ": " + wrong);
        check(w.p().stats.level_cap == int(level.cap) && w.p().hp == w.p().max_hp, label + ": the right values at once");
        w.keep(label);
        w.until(label + ": he stands", [&] { return w.quiet(); });
    }
    // The way home.
    w.set_share(100);
    BarrierResult home;
    home.decision = Decision::dissolve;
    home.own_slot = 1;
    home.rules.enabled = true;
    wrong = w.travel("stagml11", home, 0);
    check(wrong.empty(), "the way home: " + wrong);
    check(w.p().stats.level_cap == 0 && w.p().stats.level == 150 && w.p().max_hp == w.p().stats.real_max_hp && w.p().hp == w.p().max_hp,
          "at home with his own values");
    w.keep("at home");
}

std::vector<Kept> online(const std::filesystem::path& data) {
    World w(data);
    auto& engine = w.engine;
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_level_sync_save_tests_cards");
    if (auto* sound = engine.get<SoundManager>()) (void)sound->missing_cues(engine, {});
    w.sys().direct_start = true;
    for (std::size_t s = 0; s < 4; ++s) w.sys().players[s].joined = s < 2;
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0011;
    engine.set_online(rules);
    engine.set_split_identity(1); // (the guest's own machine: it saves him)
    engine.request_stage("stag0101");
    w.until("stag0101: both players are there", [&] { return w.up() && w.quiet() && engine.staff_safe(0, true); }, 6000);
    std::cout << "loads" << std::endl;
    loads(w);
    std::cout << "scripted run" << std::endl;
    scripted_run(w);
    engine.set_online(OnlineRules{});
    return std::move(w.kept);
}

// ---------------------------------------------------------------------------
// Offline (slot 1, where nobody plays: no model, no fight)
// ---------------------------------------------------------------------------
constexpr int kSlot = 1;

std::unique_ptr<Engine> start(const std::filesystem::path& data) {
    auto engine = std::make_unique<Engine>(data);
    const auto cards = std::filesystem::temp_directory_path() / "dw4_level_sync_save_tests";
    std::filesystem::create_directories(cards);
    engine->set_card_root(cards);
    CardSetting none;
    none.mode = CardSetting::Mode::none;
    engine->set_card_setting(0, none);
    engine->set_card_setting(1, none);
    engine->cheats() = Cheats{};
    engine->cheats().fast_loading = true;
    engine->cheats().god = true;
    auto& sys = *engine->get<GameSystem>();
    sys.direct_start = true;
    for (std::size_t s = 0; s < 4; ++s) sys.players[s].joined = s == 0;
    sys.ninzu = 1;
    engine->request_stage("stag0101");
    bool up = false;
    for (int i = 0; i < 6000 && !up; ++i) {
        std::array<PadSample, 4> pads{};
        pads[0].connected = true;
        engine->step(pads);
        if (!engine->held()) engine->traverse_scene();
        const auto* self = engine->get<ModelCtrlManager>()->player(0);
        up = !engine->loading() && engine->stage_active() && self && self->generated;
    }
    check(up, "stag0101 offline: the player is up");
    return engine;
}

void byte_for_byte(Engine& engine) {
    auto& sys = *engine.get<GameSystem>();
    auto& p = sys.players[std::size_t(kSlot)];
    static_assert(dw4::save::kRecordSize == 3316);
    auto bytes = [&] { return dw4::save::encode(sys.make_record(engine, kSlot)); };
    auto same = [&](const Bytes& is, const Bytes& wanted, const std::string& at) {
        check(is == wanted, at + ": " + difference(dw4::save::decode(is), dw4::save::decode(wanted)));
    };
    int count = 0;
    for (const int form : {0, 6, 9, 15})
        for (const auto& g : {Guest{34, 0, 0, 0}, Guest{60, 500, 100, 30}, Guest{200, 0, 0, 500}, Guest{200, 500, 500, 500}, Guest{300, 100, 100, 150},
                              Guest{999, 4000, 4000, 1000}}) {
            p = GameSystem::PlayerSlot{};
            p.stats.ready = true;
            p.base_isuse[form] = 1;
            sys.load_species(engine, kSlot, form);
            for (const auto& [cap, grade] : {std::pair{33, 30}, std::pair{10, 10}, std::pair{1, 1}, std::pair{198, 180}}) {
                sys.set_level_cap(engine, kSlot, 0, 0);
                grow_up(engine, kSlot, g);
                const auto at = "form " + str(form) + " level " + str(g.level) + " at " + str(cap) + "/" + str(grade);
                const auto full = bytes();
                sys.set_level_cap(engine, kSlot, cap, grade);
                check(p.stats.level_cap == cap && p.max_hp <= p.stats.real_max_hp, at + ": the cap counts");
                same(bytes(), full, at + ", full HP, during it");
                sys.set_level_cap(engine, kSlot, 0, 0);
                same(bytes(), full, at + ", full HP, after it");
                // Wounded: HP and MP alone, within one HP of the small bar.
                for (const int percent : {37, 1, 99}) {
                    const int real_hp = p.max_hp, real_mp = p.max_mp;
                    p.hp = std::max(1, int(std::int64_t(real_hp) * percent / 100));
                    p.mp = int(std::int64_t(real_mp) * percent / 100);
                    const auto before = sys.make_record(engine, kSlot);
                    sys.set_level_cap(engine, kSlot, cap, grade);
                    const int small_hp = p.max_hp, small_mp = p.max_mp;
                    const auto during = sys.make_record(engine, kSlot);
                    auto rest = during;
                    rest.hp = before.hp;
                    rest.mp = before.mp;
                    const auto wounded = at + ", " + str(percent) + " percent";
                    same(dw4::save::encode(rest), dw4::save::encode(before), wounded + ", all but HP and MP");
                    check(std::int64_t(std::abs(during.hp - before.hp)) * small_hp <= real_hp &&
                              std::int64_t(std::abs(during.mp - before.mp)) * small_mp <= real_mp,
                          wounded + ": HP " + str(before.hp) + " to " + str(during.hp) + " of " + str(real_hp) + " (" + str(small_hp) + "), MP " +
                              str(before.mp) + " to " + str(during.mp));
                    sys.set_level_cap(engine, kSlot, 0, 0);
                    same(bytes(), dw4::save::encode(during), wounded + ", after it");
                    sys.set_level_cap(engine, kSlot, cap, grade);
                    same(bytes(), dw4::save::encode(during), wounded + ", during it again");
                    sys.set_level_cap(engine, kSlot, 0, 0);
                    p.hp = p.max_hp;
                    p.mp = p.max_mp;
                }
                // A Power Up while he is lowered, full and wounded, and its end:
                // the record has the HP he had without it, within one HP of
                // the small bar. (At the limit of 99,999 the maximum does not
                // take all of the buff: that many may be missing meanwhile.)
                for (const int percent : {100, 40}) {
                    constexpr int kBuff = 146;
                    p.hp = p.max_hp;
                    sys.set_level_cap(engine, kSlot, cap, grade);
                    const int small_hp = p.max_hp;
                    p.hp = std::max(1, small_hp * percent / 100);
                    const int hp = p.hp;
                    const auto before = sys.make_record(engine, kSlot);
                    p.updata[6] = kBuff;
                    sys.recalc_player(engine, kSlot);
                    const auto during = sys.make_record(engine, kSlot);
                    const auto raised = at + ", " + str(percent) + " percent and a Power Up";
                    const int limit = during.max_hp == 99999 ? kBuff : 0;
                    check(p.hp == hp && during.max_hp == std::min(before.max_hp + kBuff, 99999), raised + ": the maximum alone rises");
                    check(during.hp <= before.hp && during.hp >= before.hp - limit,
                          raised + ": HP " + str(before.hp) + " to " + str(during.hp) + " of " + str(during.max_hp));
                    auto rest = during;
                    rest.hp = before.hp;
                    rest.max_hp = before.max_hp;
                    same(dw4::save::encode(rest), dw4::save::encode(before), raised + ", all but the HP");
                    p.updata[6] = 0;
                    sys.recalc_player(engine, kSlot);
                    same(bytes(), dw4::save::encode(before), raised + ", after its end");
                    sys.set_level_cap(engine, kSlot, 0, 0);
                    p.hp = p.max_hp;
                }
                // A Core taken off and put on again: neither heals him nor costs HP.
                {
                    p.hp = std::max(1, p.max_hp / 4);
                    sys.set_level_cap(engine, kSlot, cap, grade);
                    const auto before = bytes();
                    const int core = p.main_slot[0];
                    p.main_slot[0] = -1;
                    sys.recalc_player(engine, kSlot);
                    p.main_slot[0] = core;
                    sys.recalc_player(engine, kSlot);
                    same(bytes(), before, at + ", the Core off and on again");
                    sys.set_level_cap(engine, kSlot, 0, 0);
                    p.hp = p.max_hp;
                }
                // Defeated: nothing is converted.
                p.hp = 0;
                const auto fallen = bytes();
                sys.set_level_cap(engine, kSlot, cap, grade);
                same(bytes(), fallen, at + ", defeated");
                p.hp = 1; // (for the next one's calculation)
                ++count;
            }
        }
    p = GameSystem::PlayerSlot{};
    std::cout << "  " << count << " characters and caps\n";
}

// What the run saved: a save that loads as itself, with the values of the
// level table and the formulas without a cap (the server checks them too).
void load_and_save_again(Engine& engine, const std::vector<Kept>& kept) {
    auto& sys = *engine.get<GameSystem>();
    const auto& db = *engine.get<DatabaseManager>();
    int lowered = 0;
    int repaired = 0;
    for (const auto& k : kept) {
        const auto r = dw4::save::decode(k.bytes);
        const int form = db.find_row("shinka", "MODEL_NAME", r.digimon);
        check(form >= 0 && form < 16, k.label + ": a form, " + r.digimon);
        const auto f = std::size_t(form);
        check(r.level == k.level && r.base_level[f] == k.level && r.base_exp[f] == k.exp, k.label + ": level " + str(r.level) + ", not " + str(k.level));
        const int next = (k.level + 140) * k.level * k.level + k.level * 200;
        check(k.next_exp == next && k.exp >= GameSystem::level_start_exp(k.level) && k.exp < next,
              k.label + ": EXP " + str(k.exp) + " belongs to level " + str(k.level));
        auto worn = [&](const char* table, int index, const char* column) {
            if (index < 0) return 0;
            return db.number(table, ItemDevice::unpack(std::uint32_t(r.devices[std::size_t(index)])).record, column).value_or(0);
        };
        const int hp = grown(db, form, r.level, "MHP", r.base_upcnt[f][0]) + worn("armor1", r.main_slot, "MAXHP") + worn("armor2", r.sub_slot, "MAXHP");
        const int mp = grown(db, form, r.level, "MMP", r.base_upcnt[f][1]) + worn("armor1", r.main_slot, "MAXMP") + worn("armor2", r.sub_slot, "MAXMP");
        check(r.max_hp == std::min(hp, 99999) && r.max_mp == std::min(mp, 99999),
              k.label + ": max HP " + str(r.max_hp) + " and MP " + str(r.max_mp) + ", without a cap " + str(hp) + " and " + str(mp));
        check(r.hp >= 0 && r.hp <= r.max_hp && r.mp >= 0 && r.mp <= r.max_mp, k.label + ": HP and MP within them");
        if (k.cap) check(k.max_hp < r.max_hp, k.label + ": he played with " + str(k.max_hp) + " HP");
        lowered += k.cap != 0;
        if (r.hp == 0) continue; // (a defeated player's save loads with full HP, as always)
        sys.players[std::size_t(kSlot)] = GameSystem::PlayerSlot{};
        sys.apply_record(engine, kSlot, r, false);
        const auto again = sys.make_record(engine, kSlot);
        auto expected = r;
        if (k.label == "the weapon taken off") {
            // Protocol 64 keeps the shared simulation intact. On private load only the
            // orphaned chip and its pocket change. Compare every other byte as before.
            check(r.power_socket == std::array<std::int32_t, 3>{-1, -1, -1} && r.power_pocket[0] == 3,
                  "the shared save still contains the original pocket without a weapon");
            auto chip = ItemDevice::unpack(std::uint32_t(r.devices[3]));
            check(chip.type == 3 && chip.record == 59 && chip.flag, "the guest's original chip is still equipped in the shared save");
            chip.flag = false;
            expected.devices[3] = std::int32_t(chip.pack());
            expected.power_pocket[0] = -1;
            ++repaired;
        }
        check(dw4::save::encode(again) == dw4::save::encode(expected), k.label + ", loaded and saved again: " + difference(again, expected));
    }
    check(repaired == 1, "exactly one shared record needed its chip released on private load");
    sys.players[std::size_t(kSlot)] = GameSystem::PlayerSlot{};
    check(lowered >= 20, "most of them were saved while he was lowered");
    std::cout << "  " << kept.size() << " records of the run, " << lowered << " while lowered\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        without_a_cap();
        offline_form();
        with_a_cap();
        std::filesystem::path data = argc > 1 && argv[1][0] ? argv[1] : "";
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (data.empty() || !std::filesystem::exists(data)) {
            std::cout << "no game data: the rest is skipped\n";
        } else {
            // (One engine at a time: an online one tolerates no other.)
            const auto kept = online(data);
            const auto engine = start(data);
            std::cout << "byte for byte" << std::endl;
            byte_for_byte(*engine);
            std::cout << "load and save again" << std::endl;
            load_and_save_again(*engine, kept);
        }
        std::cout << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
}
