// The four floor switches in front of the Dread Note's gate (stag0304) and
// their like (floor_switches.hpp), with the game data:
//   alone    on every difficulty: no power while one enemy of the two waves is
//            left, then one switch for one player, and the gate opens;
//   waves    where the enemies of both waves go, that one lured away sleeps
//            out of sight, and that they end;
//   past     the player ran past the enemies on the way: the first wave cannot
//            come, and what the notice says;
//   forms    every form walks onto the switch and sets it off;
//   again    a second visit starts anew;
//   members  online: two players hold two switches; one who leaves, goes home,
//            gives up or goes on alone leaves none behind that nobody can
//            take; three and four players; a member who joins between the
//            waves or after them;
//   others   the other four gates with such switches when a member leaves;
//   floors   the five dungeon floors with switches of the same kind;
//   bridge   Dread Bridge floors, including switches pressed by another group;
//   lan      a LAN game whose guest has left: the slot stays joined;
//   copies   an engine from the load's snapshot and one from a tick state stay
//            the same as the first one when a member leaves.
// Without the data only the rules of the notices (switch_notice.hpp).
// Usage: dw4_floor_switches_tests DATA_ROOT [part]
#include "comfort_rig.hpp"
#include "dw4/engine/bridge_flags.hpp"
#include "dw4/engine/floor_switches.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/online_membership.hpp"
#include "switch_notice.hpp"

#include <map>

using namespace comfort;

namespace {

constexpr const char* kStage = "stag0304";
constexpr int kGate = 62;
constexpr std::array<eng::Vec3f, 4> kSwitch{{{240, 280, -185}, {220, 280, -165}, {220, 280, -205}, {200, 280, -185}}};
constexpr eng::Vec3f kMiddle{155, 280, -185};
constexpr const char* kWaves[2] = {"GENE-21", "GENE-31"};
const char* const kDifficulty[3] = {"Normal", "Hard", "Very Hard"};

std::string text(const eng::Vec3f& v) {
    return std::to_string(int(v.x)) + ", " + std::to_string(int(v.y)) + ", " + std::to_string(int(v.z));
}

using dw4::game::SwitchNotices;
using dw4::game::SwitchStep;

eng::Vec3f place_of(const eng::ModelCtrlManager::ModelRam& ram) {
    const auto& m = ram.node->matrix;
    return {m(3, 0), m(3, 1), m(3, 2)};
}

struct Gate : Rig {
    bool online;

    Gate(const std::filesystem::path& root, int difficulty, int joined = 1, bool with_members = false)
        : Rig(root, "floor_switches", joined), online(with_members) {
        story(difficulty);
        if (!online) return;
        eng::OnlineRules rules;
        rules.enabled = true;
        rules.present = std::uint8_t((1 << joined) - 1);
        engine->set_online(rules);
        engine->set_split_identity(0);
    }
    void story(int difficulty) {
        sys().difficulty = difficulty;
        engine->flags()[5] = 1;   // (phase 5)
        engine->flags()[333] = 1; // (Gekomon has let them through)
        for (int key = 0; key <= 8; ++key) sys().flag_folder[key] = 1;
    }
    eng::ModelCtrlManager& models() { return *engine->get<eng::ModelCtrlManager>(); }
    eng::GeneraterManager& generators() { return *engine->get<eng::GeneraterManager>(); }
    bool flag(int index) {
        const auto found = engine->flags().find(index);
        return found != engine->flags().end() && found->second;
    }
    bool open() { return flag(kGate); }
    bool wall() { return engine->get<eng::HitLandManager>()->child_hit("hitbossgatez03").value_or(false); }
    bool here(int slot) const { return online ? (engine->online().present >> slot & 1) != 0 : slot < players; }
    eng::FloorSwitches switches() { return eng::floor_switches(*engine).value_or(eng::FloorSwitches{}); }

    // What the test does between two steps, by the frame before the step: a
    // second engine does the same (copies).
    using Act = std::function<void(Gate&)>;
    std::map<std::uint64_t, std::vector<Act>> acts;
    std::map<std::uint64_t, std::uint64_t> prints; // the net fingerprint after each step
    void act(Act what) {
        what(*this);
        acts[engine->frame()].push_back(std::move(what));
    }

    // A step in which nothing happens to the players (god mode is off online).
    void tick(const std::array<std::uint32_t, 4>& buttons = {}) {
        std::array<dw4::PadSample, 4> samples{};
        for (int slot = 0; slot < 4; ++slot) {
            samples[std::size_t(slot)].connected = here(slot);
            samples[std::size_t(slot)].buttons = buttons[std::size_t(slot)];
            if (auto* ram = const_cast<eng::ModelCtrlManager::ModelRam*>(model(slot)); ram && here(slot) && ram->generated && ram->hp > 0) {
                ram->hp = 1000000;
                ram->muteki = 600.0f;
            }
        }
        step(samples);
        if (online) prints[engine->frame()] = engine->net_fingerprint();
    }
    void ticks(int count) {
        for (int i = 0; i < count; ++i) tick();
    }
    bool ready() {
        if (engine->loading() || !engine->stage_active() || engine->pending_stage() || engine->demo().running() || window()) return false;
        for (int slot = 0; slot < 4; ++slot) {
            if (!here(slot)) continue;
            const auto* ram = model(slot);
            if (!ram || !ram->generated || !ram->node || !ram->control_enabled) return false;
        }
        return true;
    }
    bool arrive() {
        engine->get<eng::PlayerPointManager>()->set_point_no(0);
        engine->request_stage(kStage);
        tick();
        for (int i = 0, calm = 0; i < 4000; ++i) {
            tick();
            calm = ready() && lower(engine->stage_name()) == kStage ? calm + 1 : 0;
            if (calm >= 30) return true;
        }
        return false;
    }
    void place(int slot, const eng::Vec3f& at) {
        act([slot, at](Gate& gate) {
            eng::Packet packet;
            eng::parse_packet_arguments("V<" + std::to_string(at.x) + "," + std::to_string(at.y) + "," + std::to_string(at.z) + ">/V<0,90,0>", packet);
            const eng::Messenger::PortOnly port(gate.engine->messenger());
            gate.engine->messenger().send(*gate.engine, "PLAYER", std::nullopt, slot, "MOVETRANS", packet);
        });
    }
    void stand(int slot, int button) { place(slot, kSwitch[std::size_t(button)]); }
    // Off all of them (the waves' middle).
    void aside(int slot) { place(slot, {kMiddle.x, kMiddle.y, kMiddle.z + 6.0f * float(slot)}); }

    eng::GeneraterManager::Status wave(const char* name) {
        for (const auto& s : generators().status())
            if (s.name == name) return s;
        return {};
    }
    std::vector<eng::ModelCtrlManager::ModelRam*> members(const std::string& name) {
        std::vector<eng::ModelCtrlManager::ModelRam*> out;
        for (const auto& w : generators().waves()) {
            if (w.name != name) continue;
            for (std::size_t i = 0; i < w.members.size(); ++i)
                if (auto* ram = models().find(i < w.models.size() ? w.models[i] : w.enemy, w.members[i]); ram && ram->generated && ram->node) out.push_back(ram);
        }
        return out;
    }
    // A member's weapon meets the middle of the enemy.
    void strike(const eng::ModelCtrlManager::ModelRam& target, int by) {
        act([name = target.info_name, index = target.index, by](Gate& gate) {
            if (const auto* ram = gate.models().find(name, index); ram && ram->node) gate.hit(*ram, by);
        });
    }
    void hit(const eng::ModelCtrlManager::ModelRam& target, int by) {
        auto& stats = sys().players[std::size_t(by)].stats;
        stats.meichuritsu = 100000;
        stats.tsuyosa = 100000;
        const auto* who = model(by);
        if (!who || !who->node) return;
        const auto& m = target.node->matrix;
        eng::Vec3f at{m(3, 0), m(3, 1), m(3, 2)};
        if (target.hit && !target.hit->boxes.empty()) {
            const auto& [lo, hi] = target.hit->boxes.front();
            const float x = (lo.x + hi.x) * 0.5f, y = (lo.y + hi.y) * 0.5f, z = (lo.z + hi.z) * 0.5f;
            const auto world = [&](int j) { return x * m(0, j) + y * m(1, j) + z * m(2, j) + m(3, j); };
            at = {world(0), world(1), world(2)};
        }
        eng::Packet packet;
        packet.ints = {10001, by};
        packet.vectors = {eng::Vec3f{at.x - 2, at.y - 2, at.z - 2}, eng::Vec3f{at.x + 2, at.y + 2, at.z + 2}};
        packet.matrices.push_back(who->node->matrix);
        packet.strings.emplace_back(who->info_name);
        const eng::Messenger::PortOnly port(engine->messenger());
        engine->messenger().send(*engine, "MODELCTRL", target.info_name, target.index, "CHKBULLET", packet);
    }
    // Defeats a wave's enemies by hits until it is over, or `leave` stay.
    bool defeat(const std::string& name, int leave = 0, int by = 0) {
        for (int i = 0; i < 12000; ++i) {
            const auto state = wave(name.c_str());
            if (state.done) return leave == 0;
            const auto out = members(name);
            if (leave && state.filled && int(out.size()) <= leave) return true;
            if (i % 10 == 0)
                for (std::size_t n = std::size_t(leave); n < out.size(); ++n) strike(*out[n], by);
            tick();
        }
        return false;
    }
    // Into any stage at its first point, until everybody has control (a board
    // quest starts with a message that A closes).
    bool enter_floor(const std::string& stage) {
        engine->get<eng::PlayerPointManager>()->set_point_no(0);
        engine->request_stage(stage);
        tick();
        const bool quest = stage.starts_with("dngq");
        for (int i = 0, calm = 0; i < 4000; ++i) {
            const std::uint32_t a = quest && !ready() && i % 40 < 3 ? b::a : 0u;
            tick({a, a, a, a});
            calm = ready() && lower(engine->stage_name()) == stage ? calm + 1 : 0;
            if (calm >= 30) return true;
        }
        return false;
    }
    // Everybody at the waves, both of them started.
    bool begin() {
        for (int slot = 0; slot < 4; ++slot)
            if (here(slot)) aside(slot);
        for (int i = 0; i < 600; ++i) {
            tick();
            if (!members(kWaves[0]).empty() && !members(kWaves[1]).empty()) return true;
        }
        return false;
    }
    // Both waves beaten with everybody at the middle.
    bool beaten() { return begin() && defeat(kWaves[0]) && defeat(kWaves[1]); }
    // Steps until the gate is open, at most that many.
    bool opens(int limit = 400) {
        for (int i = 0; i < limit && !open(); ++i) tick();
        return open();
    }
    // The LEAVE as every engine applies it (6.5): marked, then at the next
    // membership-safe step.
    bool leave(int slot) {
        act([slot](Gate& gate) { gate.engine->online_mark_leaving(slot); });
        for (int i = 0; i < 600 && !engine->membership_safe(); ++i) tick();
        if (!engine->membership_safe()) return false;
        act([slot](Gate& gate) { gate.engine->online_remove_player(slot); });
        return true;
    }
    bool join(int slot) {
        for (int i = 0; i < 600 && !engine->joinable(); ++i) tick();
        if (!engine->joinable()) return false;
        act([slot](Gate& gate) {
            const auto* sys = gate.engine->get<eng::GameSystem>();
            int from = 0;
            while (from < 3 && !sys->players[std::size_t(from)].joined) ++from;
            gate.engine->online_join_player(slot, gate.engine->carry_player(from), 0);
        });
        ticks(200);
        aside(slot);
        ticks(30);
        return here(slot);
    }
    // What the notices say in that many steps (switch_notice.hpp), "" nothing.
    std::string notice(int count, int slot = 0) {
        std::string out;
        for (int i = 0; i < count; ++i) {
            tick();
            const auto step = dw4::game::switch_step(*engine, engine->stage_snapshot() ? engine->stage_snapshot()->serial : 0, ready(), [&](int s) { return s == slot; });
            if (const auto told = notices.observe(step)) out += told->title + " | " + told->text + "\n";
        }
        return out;
    }
    SwitchNotices notices;
    std::string state() { return text(switches()); }
    static std::string text(const eng::FloorSwitches& s) {
        std::string out;
        for (int i = 0; i < 4; ++i) out += s.waiting >> i & 1 ? 'P' : s.lit >> i & 1 ? 'L' : '-'; // power, lit, no power
        return out;
    }
};

// --- rules, without the data ------------------------------------------------
void rules() {
    SwitchNotices notices;
    // How many steps until something is said (0: nothing in 300).
    const auto told = [&](const SwitchStep& step, std::string* what = nullptr) {
        for (int i = 1; i <= 300; ++i)
            if (const auto notice = notices.observe(step)) {
                if (what) *what = notice->title + " | " + notice->text;
                return i;
            }
        return 0;
    };
    std::string what;
    SwitchStep dark{.visit = 1, .ready = true, .fight = true};
    check(!told(dark), "far from the switches: nothing");
    dark.near_dark = true;
    dark.ready = false;
    check(!told(dark), "while a window or a talk is open: nothing");
    dark.ready = true;
    check(told(dark, &what) == SwitchNotices::kSteps && what.find("Defeat every enemy here first") != std::string::npos, "on a switch without power: " + what);
    check(!told(dark), "once a visit");
    dark.beaten = dark.held_back = true;
    dark.near_dark = false;
    check(told(dark, &what) && what.find("ran past") != std::string::npos, "nobody left here, the rest cannot come: " + what);
    check(!told(dark), "that once a visit too");
    const SwitchStep two{.visit = 1, .ready = true, .needed = 2, .near_waiting = true};
    check(told(two, &what) && what.starts_with("2 switches, 2 players"), "two switches: " + what);
    check(!told(two), "once as well");
    check(!told({.visit = 2, .ready = true, .needed = 1, .near_waiting = true}), "a single switch needs no words");
    check(told({.visit = 2, .ready = true, .needed = 4, .near_waiting = true}, &what) && what.starts_with("4 switches, 4 players"), "four switches: " + what);
    check(!told({.visit = 3, .ready = true, .near_dark = true}), "no power for another reason (a stage without the two waves): nothing");
    check(told({.visit = 4, .ready = true, .fight = true, .near_dark = true}), "a new visit: told again");
    SwitchStep across{.visit = 5, .ready = true, .fight = true};
    int count = 0;
    for (int i = 0; i < 600; ++i) {
        across.near_dark = i % 40 < 20;
        count += notices.observe(across) ? 1 : 0;
    }
    check(count == 0, "nothing for somebody who runs across in a fight");
}

// --- alone -----------------------------------------------------------------
void alone(const std::filesystem::path& data, int difficulty, bool online) {
    const std::string name = std::string(kDifficulty[difficulty]) + (online ? ", online" : "") + ": ";
    Gate gate(data, difficulty, 1, online);
    if (!check(gate.arrive(), name + "the stage")) return;
    check(gate.state() == "----" && !gate.open() && gate.wall(), name + "no switch has power at the start");
    if (!check(gate.begin(), name + "both waves come")) return;
    std::string count;
    for (const auto* w : kWaves) {
        const auto out = gate.members(w);
        count += std::string(" ") + w + " " + std::to_string(out.size()) + " " + (out.empty() ? "" : out.front()->info_name);
    }
    check(gate.defeat(kWaves[0]), name + "the first wave ends");
    check(gate.state() == "----", name + "one wave alone gives no power");
    check(gate.defeat(kWaves[1], 1), name + "one enemy of the second wave is left");
    for (int i = 0; i < 4; ++i) {
        gate.stand(0, i);
        gate.ticks(90);
    }
    check(gate.state() == "----" && !gate.open(), name + "one enemy left: nothing happens on the switches");
    check(gate.notice(120).find("Defeat every enemy here first") != std::string::npos, name + "and the notice says why");
    check(gate.defeat(kWaves[1]), name + "the second wave ends");
    gate.aside(0);
    gate.ticks(60);
    check(gate.state() == "PLLL" && !gate.open(), name + "both beaten: one switch for one player, not open yet: " + gate.state());
    check(gate.notice(120).empty(), name + "nothing more to say");
    gate.stand(0, 0);
    check(gate.opens(), name + "standing on it opens the gate");
    gate.ticks(200);
    check(!gate.wall() && gate.state() == "LLLL", name + "the way is free and all four stay on");
    std::cout << "  " << name << count << "\n";
}

// --- waves -----------------------------------------------------------------
// Both waves follow the player about: where they stand after minutes, and
// that they end.
void waves(const std::filesystem::path& data, int difficulty) {
    const std::string name = std::string(kDifficulty[difficulty]) + ": ";
    Gate gate(data, difficulty);
    if (!check(gate.arrive() && gate.begin(), name + "both waves come")) return;
    struct Track {
        eng::Vec3f lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    };
    std::map<std::pair<std::string, int>, Track> tracks;
    // The middle, the gate, all edges of the plateau and the way down.
    for (const auto& spot : {kMiddle, eng::Vec3f{290, 280, -185}, eng::Vec3f{220, 280, -240}, eng::Vec3f{220, 280, -130}, eng::Vec3f{110, 280, -280},
                             eng::Vec3f{110, 280, -90}, eng::Vec3f{20, 280, -185}, eng::Vec3f{-60, 260, -185}, eng::Vec3f{70, 280, -185}}) {
        gate.place(0, spot);
        for (int i = 0; i < 1200; ++i) {
            gate.tick();
            for (const auto* w : kWaves)
                for (const auto* ram : gate.members(w)) {
                    auto& t = tracks[{ram->info_name, ram->index}];
                    const auto& m = ram->node->matrix;
                    t.lo = {std::min(t.lo.x, m(3, 0)), std::min(t.lo.y, m(3, 1)), std::min(t.lo.z, m(3, 2))};
                    t.hi = {std::max(t.hi.x, m(3, 0)), std::max(t.hi.y, m(3, 1)), std::max(t.hi.z, m(3, 2))};
                }
        }
    }
    check(tracks.size() == 13, name + "thirteen enemies: " + std::to_string(tracks.size()));
    eng::Vec3f lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (const auto& [who, t] : tracks) {
        lo = {std::min(lo.x, t.lo.x), std::min(lo.y, t.lo.y), std::min(lo.z, t.lo.z)};
        hi = {std::max(hi.x, t.hi.x), std::max(hi.y, t.hi.y), std::max(hi.z, t.hi.z)};
    }
    std::cout << "  " << name << "in three minutes they stood between " << text(lo) << " and " << text(hi) << "\n";
    check(lo.y > 215.0f, name + "none falls into the depth");
    gate.aside(0);
    gate.ticks(600);
    // Beyond the reach of its AI map an enemy stands still, is not drawn and
    // cannot be hit (SQ_SILENT, the original's) until somebody comes near: at
    // the switches nobody is to be seen, and they have no power.
    std::vector<eng::Vec3f> asleep;
    float nearest = 1e9f;
    for (const auto* w : kWaves)
        for (const auto* ram : gate.members(w))
            if (ram->seq_name == "SQ_SILENT") {
                asleep.push_back(place_of(*ram));
                nearest = std::min(nearest, flat(asleep.back(), gate.position()));
            }
    std::cout << "  " << name << asleep.size() << " of them wait asleep on the way down, the nearest " << nearest << " units from the player\n";
    check(!asleep.empty() && gate.state() == "----", name + "lured away they wait there, no power");
    if (asleep.empty()) return;
    // To each of them in turn.
    const auto hunt = [&](const char* w) {
        for (int i = 0; i < 40 && !gate.wave(w).done; ++i) {
            const auto out = gate.members(w);
            if (!out.empty()) {
                gate.place(0, place_of(*out.back()));
                gate.ticks(30);
                (void)gate.defeat(w, int(out.size()) - 1);
            }
            gate.ticks(60);
        }
        return gate.wave(w).done;
    };
    const bool first = hunt(kWaves[0]);
    check(hunt(kWaves[1]) && first, name + "with somebody near they wake, and both waves end");
    gate.ticks(30);
    check(gate.state() == "PLLL", name + "then the switch has power");
}

// The player runs past the enemies on the way up: ten of the first wave's
// kind, all the models the stage has of it. The wave cannot come, and nobody
// is left to fight at the switches (the original's rule). The notice says so;
// going back helps.
void run_past(const std::filesystem::path& data, int difficulty, int members) {
    const std::string name = std::string(kDifficulty[difficulty]) + ", " + std::to_string(members) + " running past: ";
    Gate gate(data, difficulty, members, members > 1);
    if (!check(gate.arrive(), name + "the stage")) return;
    const auto everybody = [&](const eng::Vec3f& at) {
        for (int slot = 0; slot < members; ++slot) gate.place(slot, {at.x, at.y, at.z + 5.0f * float(slot)});
    };
    for (const eng::Vec3f& at : {eng::Vec3f{335, 40, 145}, eng::Vec3f{275, 50, 95}, eng::Vec3f{95, 40, 115}, eng::Vec3f{75, 40, 175}}) {
        everybody(at);
        gate.ticks(120);
    }
    check(!gate.begin() && gate.members(kWaves[0]).empty() && !gate.members(kWaves[1]).empty(), name + "only the second wave comes");
    check(gate.defeat(kWaves[1]), name + "it is beaten");
    gate.ticks(600);
    check(gate.members(kWaves[0]).empty() && !gate.wave(kWaves[0]).done && gate.state() == "----", name + "nobody is left, and the switches have no power");
    gate.stand(0, 0);
    const auto told = gate.notice(200);
    check(told.find("ran past") != std::string::npos && told.find("Defeat every enemy here") == std::string::npos, name + "the notice sends the player back: " + told);
    // Back down, and up again.
    for (const char* w : {"GENE-03", "GENE-07", "GENE-11", "GENE-17"}) {
        everybody(gate.members(w).empty() ? kMiddle : place_of(*gate.members(w).front()));
        check(gate.defeat(w), name + w + " beaten");
    }
    for (int slot = 0; slot < members; ++slot) gate.aside(slot);
    check(gate.defeat(kWaves[0]), name + "the first wave comes and ends");
    gate.ticks(30);
    check(gate.state() == (members == 1 ? "PLLL" : "PPLL"), name + "the switches have power: " + gate.state());
    for (int slot = 0; slot < members; ++slot) gate.stand(slot, slot);
    check(gate.opens(), name + "the gate opens");
}

// --- forms -----------------------------------------------------------------
// Every form's player, the seventeenth too (without its model it plays all
// the same): a walk onto the first switch sets it off.
void forms(const std::filesystem::path& data) {
    int walked = 0;
    for (int form = 0; form < eng::extra_forms::count; ++form) {
        Gate gate(data, 0, 1, form == eng::extra_forms::kuzuhamon);
        auto& player = gate.player();
        if (form == eng::extra_forms::kuzuhamon) {
            gate.engine->set_kuzuhamon(0, true);
            player.base_isuse[form] = 1;
        }
        // (The form's model needs the database, which the first load brings.)
        const bool here = gate.arrive();
        gate.sys().load_species(*gate.engine, 0, form);
        const std::string name = "form " + std::to_string(form) + " " + player.digimon + ": ";
        if (!check(here && gate.arrive() && gate.beaten(), name + "the stage and both waves")) continue;
        const auto* ram = gate.model();
        check(ram && ram->info_name == player.digimon && player.stats.species == form, name + "plays as itself");
        // From the west: with the camera's heading, until the gate opens.
        gate.place(0, {215, 280, -185});
        gate.ticks(60);
        float nearest = 1e9f;
        for (int i = 0; i < 400 && !gate.open(); ++i) {
            eng::FrameCamera camera;
            gate.engine->get<eng::CameraManager>()->frame_camera(*gate.engine, camera, 0);
            eng::Mat4 inverse;
            if (!eng::invert(camera.view, inverse)) break;
            const auto at = gate.position();
            const float far = flat(at, kSwitch[0]);
            nearest = std::min(nearest, far);
            const float turn = std::atan2(kSwitch[0].x - at.x, kSwitch[0].z - at.z) - std::atan2(inverse(2, 0), inverse(2, 2));
            auto samples = gate.pads();
            if (far > 2.0f) samples[0].left = {std::sin(turn), -std::cos(turn)};
            gate.step(samples);
        }
        walked += check(gate.open(), name + "walks onto the switch and the gate opens (nearest " + std::to_string(nearest) + ")") ? 1 : 0;
    }
    std::cout << "  " << walked << " forms open the gate on foot\n";
}

// --- again -----------------------------------------------------------------
// Out and back in: the waves, the switches and the script's globals start anew.
void again(const std::filesystem::path& data) {
    for (const bool powered : {false, true}) {
        const std::string name = powered ? "back after both waves: " : "back after one wave: ";
        Gate gate(data, 2);
        if (!check(gate.arrive() && gate.begin() && gate.defeat(kWaves[0]) && (!powered || gate.defeat(kWaves[1])), name + "the first visit")) return;
        gate.ticks(30);
        if (powered) {
            gate.stand(0, 0);
            check(gate.opens(), name + "open");
        }
        check(gate.enter("stag0303", 1), name + "the swamp before it");
        check(gate.arrive() && gate.begin(), name + "the second visit: both waves come again");
        // (Leaving the zone's stages keeps flag 62: an open gate stays open.)
        check(gate.open() == powered && gate.wall() != powered && gate.state() == (powered ? "LLLL" : "----"), name + "the switches: " + gate.state());
        if (powered) continue;
        // Left over globals would give the power after the first wave.
        check(gate.defeat(kWaves[1]), name + "one wave again");
        gate.ticks(30);
        check(gate.state() == "----", name + "one wave gives no power: nothing is left over of the first visit");
        check(gate.defeat(kWaves[0]), name + "and the other");
        gate.ticks(30);
        gate.stand(0, 0);
        check(gate.opens(), name + "the gate opens");
    }
    // Two were there the first time, one comes back alone.
    Gate gate(data, 2, 2, true);
    if (!check(gate.arrive() && gate.beaten(), "back alone: two beat both waves")) return;
    gate.ticks(30);
    check(gate.state() == "PPLL" && gate.leave(1) && gate.arrive() && gate.state() == "----", "back alone: everything starts anew");
    check(gate.beaten(), "back alone: both waves again");
    gate.ticks(30);
    check(gate.state() == "PLLL", "back alone: one switch for one player");
}

// --- members ----------------------------------------------------------------
// An instance of that many with both waves beaten.
struct Group : Gate {
    std::string name;
    Group(const std::filesystem::path& data, std::string what, int members, int difficulty = 2) : Gate(data, difficulty, members, true), name(what + ": ") {}
    bool start() { return check(arrive(), name + "the stage") && check(beaten(), name + "both waves are beaten"); }
    bool is(const char* wanted, const std::string& what) {
        const auto now = state();
        return check(now == wanted, name + what + ": " + now + ", expected " + wanted);
    }
    bool shut(const std::string& what) { return check(!open() && wall(), name + what + ": the gate stays shut"); }
    bool opened(const std::string& what) {
        const bool open = opens();
        ticks(200);
        return check(open && !wall(), name + what + ": the gate opens") && is("LLLL", "all four stay on");
    }
};

void together(const std::filesystem::path& data) {
    Group two(data, "two members", 2);
    if (!two.start()) return;
    two.is("PPLL", "two switches for two");
    two.stand(0, 0);
    check(two.notice(120).starts_with("2 switches, 2 players"), "two members: the notice at the first");
    two.shut("one stands on the first");
    two.stand(0, 1);
    two.ticks(120);
    two.shut("the same one goes on to the second");
    two.stand(1, 0);
    two.opened("both at the same time");
    // A member who leaves behind the open gate changes nothing.
    check(two.leave(1), "two members: one leaves later");
    two.ticks(60);
    two.is("LLLL", "open for good");
}

// Two are there when the second wave falls, one goes away as `how` says.
struct Way {
    const char* name;
    std::function<bool(Group&, int)> go;
};
bool apart(Group& group, int slot) {
    for (int i = 0; i < 600 && group.here(slot); ++i) group.tick();
    return !group.here(slot);
}
const std::vector<Way>& ways() {
    static const std::vector<Way> all{
        {"leaves or loses the connection", [](Group& g, int slot) { return g.leave(slot); }},
        {"goes home",
         [](Group& g, int slot) {
             g.act([slot](Gate& gate) { (void)gate.engine->online_home(std::uint8_t(1u << slot)); });
             return apart(g, slot);
         }},
        {"travels away",
         [](Group& g, int slot) {
             g.act([slot](Gate& gate) { (void)gate.engine->online_go(std::uint8_t(1u << slot), "stag0303", 1); });
             return apart(g, slot);
         }},
        {"is defeated and gives up",
         [](Group& g, int slot) {
             g.act([slot](Gate& gate) { gate.engine->online_test_hook(slot, 1, 0); });
             g.ticks(400);
             g.is("PPLL", "a defeated member can be raised: the switches wait");
             const auto* other = g.model(1 - slot);
             if (!other || !other->generated) return false;
             g.stand(1 - slot, 0);
             g.ticks(120);
             g.shut("one alone beside a capsule");
             g.aside(1 - slot);
             g.ticks(120);
             g.act([slot](Gate& gate) { gate.engine->online_intent(slot, eng::IntentKind::give_up, 0); });
             return apart(g, slot);
         }},
    };
    return all;
}

void left_alone(const std::filesystem::path& data) {
    for (const auto& way : ways())
        for (int gone = 1; gone >= 0; --gone) {
            const int stays = 1 - gone;
            Group group(data, "player " + std::to_string(gone + 1) + " " + way.name, 2);
            group.engine->set_split_identity(stays);
            if (!group.start()) return;
            group.is("PPLL", "two switches for two");
            if (!check(way.go(group, gone), group.name + "gone")) continue;
            group.ticks(60);
            group.is("PLLL", "the one that is left has one switch");
            group.shut("nobody stands there");
            group.stand(stays, 0);
            group.opened("on the one that waits");
        }
    // Where the two stand when one of them leaves (-1: nowhere).
    const struct {
        int stays, gone;
        bool opens;
        const char* what;
    } places[] = {{0, -1, true, "the other one stands on the first already"},
                  {1, -1, false, "the other one stands on the second"},
                  {-1, 0, false, "the leaver stood on the first"},
                  {-1, 1, false, "the leaver stood on the second"}};
    for (const auto& at : places) {
        Group group(data, at.what, 2);
        if (!group.start()) return;
        if (at.stays >= 0) group.stand(0, at.stays);
        if (at.gone >= 0) group.stand(1, at.gone);
        group.ticks(120);
        group.shut("one of two");
        check(group.leave(1), group.name + "it leaves");
        if (!at.opens) {
            group.ticks(200);
            group.is("PLLL", "one switch waits");
            group.shut("nobody stands on it");
            group.stand(0, 0);
        }
        group.opened("then");
    }
}

void more(const std::filesystem::path& data) {
    {
        Group three(data, "three members", 3);
        if (!three.start()) return;
        three.is("PPPL", "three switches for three");
        three.stand(0, 0);
        three.stand(2, 1);
        three.ticks(120);
        three.shut("two of three");
        check(three.leave(1), "three members: the one in the middle leaves");
        three.opened("the other two stand there already");
    }
    Group four(data, "four members", 4);
    if (!four.start()) return;
    four.is("PPPP", "four switches for four");
    for (const auto& [gone, now] : {std::pair{0, "PPPL"}, std::pair{2, "PPLL"}, std::pair{1, "PLLL"}}) {
        check(four.leave(gone), four.name + "player " + std::to_string(gone + 1) + " leaves");
        four.ticks(60);
        four.is(now, "one switch less");
        four.shut("nobody stands there");
    }
    four.stand(3, 0);
    four.opened("the last one alone");
}

void joining(const std::filesystem::path& data) {
    {
        Group group(data, "a member joins between the waves", 1);
        if (!check(group.arrive() && group.begin() && group.defeat(kWaves[0]), group.name + "one wave is beaten")) return;
        check(group.join(1), group.name + "it is there");
        check(group.defeat(kWaves[1]), group.name + "the other wave too");
        group.ticks(30);
        group.is("PPLL", "two switches for two");
        group.stand(0, 0);
        group.stand(1, 1);
        group.opened("both");
    }
    {
        Group group(data, "a member leaves between the waves", 2);
        if (!check(group.arrive() && group.begin() && group.defeat(kWaves[0]), group.name + "one wave is beaten")) return;
        check(group.leave(1) && group.defeat(kWaves[1]), group.name + "the other wave alone");
        group.ticks(30);
        group.is("PLLL", "one switch for one");
        group.stand(0, 0);
        group.opened("alone");
    }
    {
        Group group(data, "a member joins after the waves", 1);
        if (!group.start()) return;
        group.is("PLLL", "one switch for one");
        check(group.join(1), group.name + "it is there");
        group.is("PLLL", "still one: one of the two is enough");
        check(group.leave(0), group.name + "the first one leaves");
        group.ticks(60);
        group.is("PLLL", "still one");
        group.stand(1, 0);
        group.opened("the one that joined");
    }
    Group group(data, "a third member joins after the waves", 2);
    if (!group.start()) return;
    check(group.join(2), group.name + "it is there");
    check(group.leave(0), group.name + "the first one leaves");
    group.ticks(60);
    group.is("PPLL", "two are there for two switches");
    group.stand(1, 0);
    group.stand(2, 1);
    group.opened("both");
}

// --- others ----------------------------------------------------------------
// The same four switches before the other gates: two members, one leaves.
struct Other {
    const char* stage;
    int gate;                 // the flag of the open gate
    std::vector<int> flags;   // set before the arrival
    std::vector<const char*> waves;
    eng::Vec3f at;            // where they are fought
};

void others(const std::filesystem::path& data) {
    const std::vector<Other> all{{"stag0101", 37, {505}, {}, {}}, // (505: the scene before the gate has been seen)
                                 {"stag0104", 41, {}, {"GENE-07", "GENE-08"}, {135, 121, -275}},
                                 {"stag0202", 45, {}, {}, {}},
                                 {"stag0204", 55, {51, 52, 53, 54}, {}, {}}};
    for (const auto& other : all) {
        const std::string name = std::string(other.stage) + ": ";
        Gate gate(data, 0, 2, true);
        for (const int flag : other.flags) gate.engine->flags()[flag] = 1;
        gate.engine->request_stage(other.stage);
        for (int i = 0, calm = 0; i < 4000 && calm < 30; ++i) {
            gate.tick();
            calm = gate.ready() && lower(gate.engine->stage_name()) == other.stage ? calm + 1 : 0;
        }
        if (!check(eng::floor_switches(*gate.engine).has_value(), name + "four switches")) continue;
        const auto spot = [&](int i) { return place_of(*gate.models().find(eng::kFloorSwitch, i)); };
        const auto everybody = [&](const eng::Vec3f& at) {
            for (int slot = 0; slot < 2; ++slot) gate.place(slot, {at.x, at.y, at.z + 5.0f * float(slot)});
        };
        if (!other.waves.empty()) {
            check(gate.state() == "----", name + "no power before the waves");
            everybody(other.at);
            gate.ticks(300);
            for (const auto* w : other.waves) check(gate.defeat(w), name + w + " beaten");
            gate.ticks(60);
        } else if (gate.state() == "----") {
            // (A mat in front of them gives the power.)
            everybody(spot(0));
            gate.ticks(60);
            everybody(other.at);
        }
        check(gate.state() == "PPLL", name + "two switches for two: " + gate.state());
        check(gate.leave(1), name + "one leaves");
        gate.ticks(60);
        check(gate.state() == "PLLL" && !gate.flag(other.gate), name + "one is left: " + gate.state());
        gate.place(0, spot(0));
        for (int i = 0; i < 400 && gate.state() != "LLLL"; ++i) gate.tick();
        check(gate.state() == "LLLL" && gate.flag(other.gate), name + "the gate opens: " + gate.state());
    }
    // Single switches of the same name are another thing.
    for (const char* stage : {"stag0403", "stag0404"}) {
        Gate gate(data, 0);
        gate.engine->request_stage(stage);
        for (int i = 0, calm = 0; i < 4000 && calm < 30; ++i) {
            gate.tick();
            calm = gate.ready() && lower(gate.engine->stage_name()) == stage ? calm + 1 : 0;
        }
        check(!eng::floor_switches(*gate.engine), std::string(stage) + ": its switches do not count the players");
    }
}

// What a second engine of the instance needs: the load's snapshot, a tick
// state taken later, what the test did at which step, the fingerprints.
struct Taken {
    std::string name;
    int members = 0;
    std::vector<std::uint8_t> snapshot, state;
    std::map<std::uint64_t, std::vector<Gate::Act>> acts;
    std::map<std::uint64_t, std::uint64_t> prints;
    std::uint64_t load_end = 0, at = 0, end = 0;
    bool drawn = false;

    void arrival(Gate& gate) {
        snapshot = eng::encode_snapshot(*gate.engine->stage_snapshot());
        drawn = gate.load_drawn;
        load_end = gate.engine->load_end_frame();
    }
    // (As the session takes it: after a step, before its traversal.)
    void tick_state(Gate& gate) {
        gate.picture = [&] {
            if (state.empty() && gate.engine->state_safe()) {
                state = gate.engine->save_tick_state();
                at = gate.engine->frame();
            }
            gate.engine->traverse_scene();
        };
        gate.ticks(60);
        gate.picture = {};
        check(!state.empty(), name + "a tick state");
    }
    void finish(Gate& gate) {
        acts = gate.acts;
        prints = gate.prints;
        end = gate.engine->frame();
        gate.engine->set_online({});
    }
};
// Both ways in have to give the same steps to the end: from the snapshot with
// every step since, and from the tick state. `then` is what the tick state
// holds, `last` the end.
void replay(const std::filesystem::path& data, const Taken& taken, const std::function<bool(Gate&)>& then, const std::function<bool(Gate&)>& last) {
    for (const bool from_state : {false, true}) {
        const std::string name = taken.name + (from_state ? "from the tick state: " : "from the snapshot: ");
        Gate copy(data, 2, taken.members);
        copy.online = true;
        copy.engine->restore(eng::decode_snapshot(taken.snapshot));
        if (taken.drawn) copy.engine->traverse_scene();
        copy.engine->set_split_identity(taken.members - 1);
        int compared = 0, different = 0;
        while (copy.engine->frame() < taken.end) {
            if (from_state && copy.engine->frame() == taken.load_end) {
                copy.engine->apply_tick_state(taken.state);
                copy.engine->traverse_scene();
                check(copy.engine->frame() == taken.at && then(copy), name + "the switches as they were");
            }
            if (const auto now = taken.acts.find(copy.engine->frame()); now != taken.acts.end())
                for (const auto& what : now->second) what(copy);
            copy.tick();
            const auto print = taken.prints.find(copy.engine->frame());
            if (print == taken.prints.end()) continue;
            ++compared;
            different += copy.engine->net_fingerprint() == print->second ? 0 : 1;
        }
        check(compared > 200 && different == 0, name + std::to_string(different) + " of " + std::to_string(compared) + " steps differ");
        check(last(copy), name + "the way is open");
        std::cout << "  " << name << compared << " steps, the same fingerprints\n";
        copy.engine->set_online({});
    }
}

// --- floors ----------------------------------------------------------------
// The five dungeon floors whose start gives power to as many g_dbutton2 as
// there are players.
struct Floor {
    const char* stage;
    std::vector<const char*> doors;
    std::vector<int> switches;         // all of them that have to be on
    std::array<const char*, 2> states; // two came in: one left, both there ('.' one to press)
    const char* next;                  // another floor of the same dungeon
};
const std::vector<Floor>& all_floors() {
    static const std::vector<Floor> all{{"dngq1b1e", {"doorwall04"}, {0, 1, 2}, {"PLL", "PLP"}, "dngq1b2e"},
                                        {"dngq8b1e", {"doorwall09", "doorwall11"}, {0, 1, 2, 3}, {"LLLP", "LLPP"}, "dngq8b2e"},
                                        {"dng204b1", {"doorwall01"}, {0, 1}, {"PL", "PP"}, "dng204b2"},
                                        {"dng205b1", {"doorwall08"}, {0, 1}, {"PL", "PP"}, "dng205b2"},
                                        // (#1 is one to press then, as the start makes it for one player.)
                                        {"dng205b2", {"doorwall07"}, {0, 1, 2, 3}, {"..L.", ".PP."}, "dng205b3"}};
    return all;
}
struct OnFloor : Gate {
    const Floor& floor;
    std::string name;
    OnFloor(const std::filesystem::path& data, const Floor& f, int members, bool with_members = true)
        : Gate(data, 2, members, with_members), floor(f), name(std::string(f.stage) + ", " + std::to_string(members) + " members: ") {}
    std::string held() {
        std::string out;
        for (const int i : floor.switches) {
            const auto power = eng::switch_power(models(), "g_dbutton2", i);
            out += power == eng::SwitchPower::waiting ? 'P' : power == eng::SwitchPower::lit ? 'L' : power == eng::SwitchPower::dark ? '-' : '.';
        }
        return out;
    }
    bool shut() {
        for (const char* door : floor.doors)
            if (!engine->get<eng::HitLandManager>()->child_hit(door).value_or(false)) return false;
        return true;
    }
    bool unlocked(int limit = 600) {
        const auto open = [&] {
            for (const char* door : floor.doors)
                if (engine->get<eng::HitLandManager>()->child_hit(door).value_or(true)) return false;
            return true;
        };
        for (int i = 0; i < limit && !open(); ++i) tick();
        return open();
    }
    eng::Vec3f spot(int index) {
        const auto* held = models().find("g_dbutton2", index);
        return place_of(held && held->generated ? *held : *models().find("g_dbutton1", index));
    }
    void on(int slot, int index) { place(slot, spot(index)); }
    void beside(int slot) {
        const auto at = spot(floor.switches.front());
        place(slot, {at.x + 12.0f, at.y, at.z + 4.0f * float(slot)});
    }
    // The switches somebody has to hold down.
    std::vector<int> waiting() {
        std::vector<int> out;
        const auto now = held();
        for (std::size_t i = 0; i < now.size(); ++i)
            if (now[i] == 'P') out.push_back(floor.switches[i]);
        return out;
    }
    bool is(int members, const std::string& what) {
        const auto now = held();
        const std::string wanted = floor.states[std::size_t(members - 1)];
        return check(now == wanted, name + what + ": " + now + ", expected " + wanted);
    }
};

void floors(const std::filesystem::path& data) {
    for (const auto& floor : all_floors()) {
        // From four or three down to one, who opens it alone.
        for (const int members : {4, 3, 2}) {
            OnFloor group(data, floor, members);
            if (!check(group.enter_floor(floor.stage), group.name + "the floor")) return;
            // dng205b2: the switches to press, before anybody leaves.
            if (std::string_view(floor.stage) == "dng205b2")
                for (const int i : floor.switches)
                    if (const auto* press = group.models().find("g_dbutton1", i); press && press->generated) {
                        group.on(0, i);
                        group.ticks(60);
                    }
            for (int slot = 0; slot < members; ++slot) group.beside(slot);
            group.ticks(60);
            // (A switch to press shows as none to hold.)
            const auto at_first = group.held();
            check(int(group.waiting().size()) == std::min(members, int(floor.switches.size())) && group.shut(), group.name + "a switch for each: " + at_first);
            for (int left = members - 1; left >= 1; --left) {
                check(group.leave(left), group.name + "player " + std::to_string(left + 1) + " leaves");
                group.ticks(60);
                const auto now = group.waiting();
                const std::string what = std::to_string(left) + " left: " + group.held();
                if (left > 1 || std::string_view(floor.stage) != "dng205b2")
                    check(int(now.size()) == std::min(left, int(floor.switches.size())), group.name + what);
                check(group.shut(), group.name + what + ", shut");
                // One of them too few opens nothing.
                if (left < 2) continue;
                for (int slot = 0; slot + 1 < int(now.size()); ++slot) group.on(slot, now[std::size_t(slot)]);
                group.ticks(120);
                check(group.shut(), group.name + what + ", one switch free: shut");
                for (int slot = 0; slot < left; ++slot) group.beside(slot);
                group.ticks(120);
            }
            const auto last = group.waiting();
            group.on(0, last.empty() ? 1 : last.front());
            check(group.unlocked(), group.name + "the last one opens it alone");
            group.ticks(120);
            group.beside(0);
            group.ticks(200);
            check(group.unlocked(1), group.name + "open for good");
            check(group.enter_floor(floor.next) && group.enter_floor(floor.stage), group.name + "out and back in");
            check(group.unlocked(1), group.name + "still open at the next visit");
        }
        // Whoever is left stands on one already.
        for (int at = 0; at < 2; ++at) {
            OnFloor group(data, floor, 2);
            if (!check(group.enter_floor(floor.stage), group.name + "the floor again")) return;
            if (std::string_view(floor.stage) == "dng205b2")
                for (const int i : {0, 3}) {
                    group.on(0, i);
                    group.ticks(60);
                }
            group.is(2, "two switches for two");
            const auto two = group.waiting();
            if (two.size() != 2) continue;
            group.beside(1);
            group.on(0, two[std::size_t(at)]);
            group.ticks(200);
            check(group.shut() && group.leave(1), group.name + "one stands on #" + std::to_string(two[std::size_t(at)]) + ", the other one leaves");
            group.ticks(200);
            if (!group.unlocked(1)) {
                group.is(1, "one is left");
                const auto last = group.waiting();
                group.on(0, last.empty() ? 1 : last.front());
            }
            check(group.unlocked(), group.name + "it opens");
        }
        {
            OnFloor both(data, floor, 2);
            if (!check(both.enter_floor(floor.stage), both.name + "the floor for both")) return;
            if (std::string_view(floor.stage) == "dng205b2")
                for (const int i : {0, 3}) {
                    both.on(0, i);
                    both.ticks(60);
                }
            const auto two = both.waiting();
            for (int slot = 0; slot < 2 && slot < int(two.size()); ++slot) both.on(slot, two[std::size_t(slot)]);
            check(two.size() == 2 && both.unlocked(), both.name + "both together open it");
        }
        std::cout << "  " << floor.stage << " opens for whoever is left\n";
    }
    // Copies of the floor that gets another model for its last switch.
    const auto& floor = all_floors().back();
    Taken taken;
    taken.members = 2;
    {
        OnFloor group(data, floor, 2);
        taken.name = std::string(floor.stage) + ", ";
        if (!check(group.enter_floor(floor.stage), group.name + "the floor, copied")) return;
        taken.arrival(group);
        for (const int i : {0, 3}) {
            group.on(0, i);
            group.ticks(60);
        }
        group.beside(0);
        check(group.leave(1), group.name + "one leaves");
        group.ticks(30);
        taken.tick_state(group);
        group.on(0, 1);
        check(group.unlocked(), group.name + "open");
        group.ticks(120);
        taken.finish(group);
    }
    replay(data, taken,
           [](Gate& copy) {
               const auto* press = copy.models().find("g_dbutton1", 1);
               return press && press->generated && eng::switch_power(copy.models(), "g_dbutton2", 1) == eng::SwitchPower::none;
           },
           [](Gate& copy) { return !copy.engine->get<eng::HitLandManager>()->child_hit("doorwall07").value_or(true); });
}

// --- bridge ----------------------------------------------------------------
// The three floors share the same dungeon flags. An arrival runs start.lua;
// members already inside get only the new flags, without reloading the floor.
bool blocked(Gate& gate, const char* wall, bool expected) {
    return gate.engine->get<eng::HitLandManager>()->child_hit(wall) == expected;
}

// A model jumps straight from the power or silent command into SQ_WAIT.
// Check the selected label there (the security hole plays its own sequence).
bool waiting_at(Gate& gate, const char* name, int index, std::string_view expected) {
    const auto* ram = gate.models().find(name, index);
    if (!ram || !ram->generated || ram->seq_name != "SQ_WAIT") return false;
    const auto at = ram->labels.find("SQ_WAIT");
    return at == ram->labels.end() ? expected.empty() : at->second == expected;
}

std::uint32_t bridge_mask(std::initializer_list<int> flags) {
    std::uint32_t mask = 0;
    for (const int flag : flags) {
        const auto& ids = eng::kBridgeFlags;
        const auto at = std::find(ids.begin(), ids.end(), flag);
        if (!check(at != ids.end(), "shared bridge flag " + std::to_string(flag))) return 0;
        mask |= 1u << (at - ids.begin());
    }
    return mask;
}

void share(Gate& gate, std::initializer_list<int> flags) {
    gate.act([mask = bridge_mask(flags)](Gate& copy) { eng::apply_bridge_progress(*copy.engine, mask); });
}

void bridge(const std::filesystem::path& data) {
    // Neither 3F switch may restore the other one's path.
    for (const int flag : {183, 184}) {
        Gate gate(data, 0);
        gate.engine->counters()[2] = 310;
        gate.engine->flags()[flag] = 1;
        if (!check(gate.enter_floor("dng310f3"), "3F offline arrival")) return;
        check(blocked(gate, "doorwall04", flag != 183) && blocked(gate, "barrierwall03", flag != 184),
              "3F restores only switch " + std::to_string(flag));
    }
    // Inspect the start orders just before the models' first update.
    for (const int flag : {145, 146}) {
        Gate gate(data, 0);
        gate.engine->counters()[2] = 310;
        gate.engine->flags()[flag] = 1;
        gate.engine->get<eng::PlayerPointManager>()->set_point_no(0);
        gate.engine->request_stage("dng310f2");
        for (int i = 0; i < 4000 && gate.engine->loader_state() != "state 8"; ++i) gate.tick();
        if (!check(gate.engine->loader_state() == "state 8", "2F offline start")) return;
        for (int i : {2, 3, 10, 11}) {
            const bool powered = i < 10 ? flag != 145 : flag != 146;
            check(waiting_at(gate, "g_dbarrierp", i, powered ? "ON" : ""),
                  "2F switch " + std::to_string(flag) + ", post " + std::to_string(i));
        }
    }
    {
        Gate gate(data, 2, 2, true);
        gate.engine->counters()[2] = 310;
        for (const int id : {101, 102, 148, 185, 291}) gate.engine->flags()[id] = 1;
        if (!check(gate.enter_floor("dng310f1"), "1F online arrival")) return;
        check(gate.flag(102) && blocked(gate, "doorwall04", false) && eng::bridge_progress(*gate.engine) == bridge_mask({102}),
              "1F return in the same visit keeps progress and shares only local paths");
        eng::apply_bridge_progress(*gate.engine, 0x80000000u | bridge_mask({130}));
        check(!gate.flag(130), "an unknown bit rejects the entire report");
        share(gate, {144, 180});
        check(gate.flag(144) && gate.flag(180) && blocked(gate, "doorwall01", true) && blocked(gate, "doorwall03", true) &&
                  eng::bridge_progress(*gate.engine) == bridge_mask({102}), "other floors are remembered without opening 1F");
        share(gate, {100, 129});
        check(waiting_at(gate, "g_dbutton1", 0, "ON") && waiting_at(gate, "g_dtdoor", 2, "ON"),
              "1F lights the switch and opens its door");
        gate.ticks(60);
        const auto before = gate.engine->net_fingerprint();
        share(gate, {100, 129});
        check(before == gate.engine->net_fingerprint() && eng::bridge_progress(*gate.engine) == bridge_mask({100, 102, 129}),
              "repeating a report preserves old flags and does not restart the models");
        check(blocked(gate, "doorwall01", false) && blocked(gate, "doorwall02", false) && blocked(gate, "doorwall03", false) &&
                  blocked(gate, "doorwall10", true), "1F opens only the three new passages");
        gate.engine->counters()[2] = 309;
        share(gate, {130});
        check(!gate.flag(130) && eng::bridge_progress(*gate.engine) == 0 && blocked(gate, "doorwall10", true),
              "another dungeon's flag bank is never synchronized");
    }
    {
        Gate gate(data, 2, 2, true);
        gate.engine->counters()[2] = 310;
        if (!check(gate.enter_floor("dng310f2"), "2F online arrival")) return;
        share(gate, {133, 146});
        check(eng::bridge_progress(*gate.engine) == bridge_mask({133, 146}), "2F progress");
        const auto* hole = gate.models().find("g_security", 0);
        check(hole && hole->generated && hole->seq_name == "SQ_POWERON" && waiting_at(gate, "g_dbutton1", 2, "ON") &&
                  waiting_at(gate, "g_dbarrierp", 10, "OFF"), "2F security hole, switch and barrier post");
        gate.ticks(60);
        check(blocked(gate, "doorwall03", false) && blocked(gate, "doorwall02", false) && blocked(gate, "barrierwall06", false) &&
                  blocked(gate, "barrierwall02", true), "2F opens switch 146 and leaves 145 alone");
    }
    Taken taken;
    taken.name = "3F online switch sync: ";
    taken.members = 2;
    {
        Gate gate(data, 2, 2, true);
        gate.engine->counters()[2] = 310;
        if (!check(gate.enter_floor("dng310f3"), "3F online arrival")) return;
        taken.arrival(gate);
        share(gate, {158, 184, 187});
        check(waiting_at(gate, "g_dbutton1", 4, "ON") && waiting_at(gate, "g_dwbutton1", 1, "ON") &&
                  waiting_at(gate, "g_dbossgate", 0, ""), "3F floor and wall switch, boss gate still locked");
        gate.ticks(60);
        taken.tick_state(gate);
        share(gate, {159, 183});
        check(eng::bridge_progress(*gate.engine) == bridge_mask({158, 159, 183, 184, 187}), "3F progress");
        // The powered gate waits at OFF until somebody enters it.
        check(waiting_at(gate, "g_dbossgate", 0, "OFF"), "3F both conditions power the boss gate");
        gate.ticks(240);
        taken.finish(gate);
    }
    replay(data, taken,
           [](Gate& gate) { return blocked(gate, "doorwall04", true) && blocked(gate, "barrierwall03", false); },
           [](Gate& gate) {
               return blocked(gate, "doorwall04", false) && blocked(gate, "barrierwall01", false) &&
                      blocked(gate, "barrierwall02", true) && blocked(gate, "barrierwall03", false);
           });
}

// --- lan -------------------------------------------------------------------
// A LAN game's guest leaves: no online rules, the slot stays joined and its
// Digimon stands there without input (netplay.cpp).
void lan(const std::filesystem::path& data) {
    Gate gate(data, 2, 2);
    const std::string name = "LAN: ";
    if (!check(gate.arrive() && gate.beaten(), name + "two beat both waves")) return;
    gate.ticks(30);
    check(gate.state() == "PPLL", name + "two switches for two: " + gate.state());
    // Without a word to the engine the one that is left never opens it.
    for (const int i : {0, 1, 0}) {
        gate.stand(0, i);
        gate.ticks(120);
    }
    check(!gate.open() && gate.state() == "PPLL", name + "one alone on one switch after the other: shut");
    gate.aside(0);
    gate.ticks(60);
    const auto left = [&](int count) { // (as the game's loop: before every step)
        for (int i = 0; i < count; ++i) {
            gate.engine->lan_players_left(0b0001);
            gate.tick();
        }
    };
    gate.engine->lan_players_left(0b0011);
    check(gate.state() == "PPLL", name + "both play: nothing changes");
    left(60);
    check(gate.state() == "PLLL" && !gate.open(), name + "the guest has left, one switch waits: " + gate.state());
    gate.stand(0, 0);
    left(400);
    check(gate.open() && !gate.wall() && gate.state() == "LLLL", name + "the gate opens");
    // A floor entered later counts the slot that is gone as well.
    const auto& floor = all_floors()[3];
    OnFloor later(data, floor, 2, false);
    if (!check(later.enter_floor(floor.stage), later.name + "LAN, the floor")) return;
    later.is(2, "LAN, the start still counts two");
    for (int i = 0; i < 60; ++i) {
        later.engine->lan_players_left(0b0001);
        later.tick();
    }
    later.is(1, "LAN, one is left");
    later.on(0, 0);
    for (int i = 0; i < 400; ++i) {
        later.engine->lan_players_left(0b0001);
        later.tick();
    }
    check(later.unlocked(1), later.name + "LAN, the door opens");
}

// --- copies ----------------------------------------------------------------
// A second engine of the instance: from the load's snapshot with every step
// since, and from a tick state before the member leaves, with the same LEAVE
// (docs/SEAMLESS.md 6.6, 6.13). The same fingerprints to the end.
void copies(const std::filesystem::path& data) {
    Taken taken;
    taken.members = 3;
    {
        Group group(data, "the first engine", 3);
        if (!group.start()) return;
        group.is("PPPL", "three switches for three");
        taken.arrival(group);
        group.stand(0, 0);
        group.stand(2, 1);
        group.ticks(60);
        taken.tick_state(group);
        check(group.leave(1), group.name + "one leaves");
        group.opened("the other two stand there already");
        taken.finish(group);
    }
    replay(data, taken, [](Gate& copy) { return copy.state() == "PPPL"; }, [](Gate& copy) { return copy.open() && copy.state() == "LLLL"; });
}

} // namespace

int main(int argc, char** argv) try {
    rules();
    const auto data = test_data(argc, argv);
    if (data.empty()) {
        std::cout << "floor_switches: no game data, the gate is skipped\n";
        return finish("floor_switches");
    }
    const std::string part = argc > 2 ? argv[2] : "";
    const auto wants = [&](std::string_view name) { return part.empty() || part == name; };
    if (wants("alone")) {
        for (int difficulty = 0; difficulty < 3; ++difficulty) alone(data, difficulty, false);
        alone(data, 2, true);
    }
    if (wants("waves"))
        for (int difficulty = 0; difficulty < 3; ++difficulty) waves(data, difficulty);
    if (wants("past"))
        for (const auto& [difficulty, members] : {std::pair{0, 1}, std::pair{1, 1}, std::pair{2, 1}, std::pair{2, 2}}) run_past(data, difficulty, members);
    if (wants("forms")) forms(data);
    if (wants("again")) again(data);
    if (wants("members")) {
        together(data);
        left_alone(data);
        more(data);
        joining(data);
    }
    if (wants("others")) others(data);
    if (wants("floors")) floors(data);
    if (wants("bridge")) bridge(data);
    if (wants("lan")) lan(data);
    if (wants("copies")) copies(data);
    return finish("floor_switches");
} catch (const std::exception& e) {
    std::cerr << "floor_switches: " << e.what() << "\n";
    return 1;
}
