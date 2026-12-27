// The stage group's gestures between machines (protocol 63, docs/SEAMLESS.md
// 6.3 "Round 040", 12.2): real sessions and real Gestures against the
// in-process fake hub (tests/online_fake_hub.hpp, the relay's rules), tied
// together by gesture_link.hpp in the order of the game's loop.
//
//  - a start and an end show at the same step on both machines, and nothing of
//    it is in the simulation: the same run without gestures has the same
//    sealed pads, the same engine states and the same fingerprints;
//  - who joins sees what stays, before the first own step;
//  - a slot's news go with its player: gone in the middle of a gesture, a new
//    one in the slot, a fork, a stage's end;
//  - what is told again after a lost connection and after a resync;
//  - what nobody hears: from a lobby, from an engine alone, of another visit;
//  - a simulated protocol 61 member in the fake group (legacy decoder coverage).
#include "gesture_link.hpp"
#include "ghost_figures.hpp"
#include "online_fake_hub.hpp"
#include "online_run.hpp"

#include <algorithm>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace {
using namespace dw4::game;
using namespace dw4::game::online;
namespace w = dw4::game::online::wire;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
std::string text(std::uint64_t value) { return std::to_string(value); }

enum Id { wave = 2, dance = 3, help = 8, rest = 9 };

// When a slot's figure walks: the same on every machine, as the simulation has it.
struct Walk {
    std::string stage;
    int slot;
    std::uint32_t from, to;
};

// One machine: the game's loop around the session and the gestures.
struct Machine {
    fake::Client client;
    GhostFigures figures;
    Gestures gestures{figures};
    const std::vector<Walk>* walks = nullptr;
    bool old_game = false; // a game of protocol 61: it has no gestures
    int restores = 0;
    double now = 0;
    // What each step showed: the stage's load (visits are counted per instance), tick, the four slots' gestures.
    struct Seen {
        std::string stage;
        std::uint32_t tick;
        std::array<int, 4> id;
    };
    std::vector<Seen> seen;
    std::vector<std::tuple<std::uint32_t, std::uint32_t, std::uint64_t>> states; // visit, tick, the engine's fingerprint
    std::function<void(Machine&)> asks;                                          // the own player, before a step's look

    Session& session() { return *client.session; }
    const Session& session() const { return *client.session; }
    fake::Engine& engine() { return client.engine; }
    int slot() const { return client.session->own_slot(); }
    std::uint32_t tick() const { return client.session->tick(); }
    bool in(const char* stage, Mode mode) const { return client.engine.stage() == stage && client.session->mode() == mode; }
    int shown(int slot) const { return gestures.shown(slot).id; }
    // The first tick in the present stage at which the slot showed it.
    std::optional<std::uint32_t> first(int of, int id) const {
        for (const auto& s : seen)
            if (s.stage == client.engine.stage() && s.id[std::size_t(of)] == id) return s.tick;
        return std::nullopt;
    }
    std::optional<std::uint32_t> last(int of, int id) const {
        for (auto s = seen.rbegin(); s != seen.rend(); ++s)
            if (s->stage == client.engine.stage() && s->id[std::size_t(of)] == id) return s->tick;
        return std::nullopt;
    }
    GestureStanding figure(int of) {
        GestureStanding f;
        f.present = (engine().present_ & (1u << of)) != 0;
        f.control = f.alive = true;
        f.life = 1;
        f.frame = engine().frame_;
        f.load = engine().serial_;
        f.species = 0;
        f.weapon = "w_first";
        f.idle_clip = "waitD";
        f.sequence = "SQ_WAIT";
        f.serial = 1;
        for (const auto& walk : *walks)
            if (walk.slot == of && walk.stage == engine().stage()) {
                f.serial += (tick() >= walk.from) + (tick() >= walk.to);
                if (tick() >= walk.from && tick() < walk.to) f.sequence = "SQ_WALK";
            }
        return f;
    }
    void stepped() {
        states.emplace_back(session().visit(), tick(), engine().net_fingerprint());
        if (old_game) return;
        if (std::exchange(restores, engine().restores) != engine().restores) gestures.clear(); // (hooks.fresh_engine)
        GesturePlace place;
        place.lobby = session().hub();
        place.limited = true;
        place.lead = gesture_lead(session());
        place.local = std::uint8_t(1u << slot());
        gestures.set_place(place);
        if (asks) asks(*this);
        gesture_news_in(gestures, session());
        for (int s = 0; s < 4; ++s) gestures.step(s, figure(s), tick(), now);
        gesture_news_out(gestures, session());
        seen.push_back({engine().stage(), tick(), {shown(0), shown(1), shown(2), shown(3)}});
    }
    void ask(int id) { check(gestures.request(slot(), id, now) == GestureAnswer::accepted, client.name + " asks for gesture " + std::to_string(id)); }
};

struct World {
    fake::Hub hub;
    std::vector<Walk> walks;
    std::vector<std::unique_ptr<Machine>> machines;
    double now = 0;
    static constexpr double kPass = 1.0 / 240.0;

    World() {
        hub.co_arrival_hold = 3.0;
        hub.suggested_delay = 6;
    }
    Machine& add(const std::string& name, std::uint32_t id) {
        auto m = std::make_unique<Machine>();
        m->walks = &walks;
        m->client.name = name;
        SessionConfig config;
        config.ticket = "t-" + name;
        config.protocol = dw4::game::kOnlineProtocol;
        config.data_hash = 1;
        config.settings_hash = 2;
        config.own_name = name;
        config.replay_budget = 0.004;
        config.trace = std::getenv("DW4_SESSION_TEST_TRACE") != nullptr;
        m->client.session = std::make_unique<Session>(m->client.engine, config);
        m->client.engine.take_load_snapshot();
        m->client.figures = [machine = m.get()](fake::Client&) { machine->stepped(); };
        m->client.session->attach(hub.connect(id, name), now);
        machines.push_back(std::move(m));
        return *machines.back();
    }
    void run(double seconds) {
        const double end = now + seconds;
        while (now < end) {
            now += kPass;
            hub.tick(now);
            for (auto& m : machines) {
                m->now = now;
                m->client.frame(now, kPass);
            }
        }
    }
    template <class F> bool run_until(double limit, F&& done) {
        const double end = now + limit;
        while (now < end) {
            run(0.02);
            if (done()) return true;
        }
        for (const auto& line : hub.log_lines) std::cout << "  hub: " << line << '\n';
        for (const auto& m : machines)
            std::cout << "  " << m->client.name << ": mode " << mode_name(m->session().mode()) << " stage " << m->engine().stage() << " inst "
                      << m->session().inst() << " visit " << m->session().visit() << " tick " << m->tick() << " slot " << m->slot() << " shows "
                      << m->shown(0) << ' ' << m->shown(1) << ' ' << m->shown(2) << ' ' << m->shown(3) << '\n';
        return false;
    }
    // GESTURE_OF as the relay sends it.
    void tell(std::uint32_t to, const w::GestureOf& m) { hub.send(to, w::Type::gesture_of, w::encode(m), now); }
    std::vector<w::GestureWire> told_by(const std::string& name) const {
        std::vector<w::GestureWire> out;
        for (const auto& [who, message] : hub.gestures)
            if (who == name) out.push_back(message);
        return out;
    }
};

std::function<std::uint32_t(const fake::Client&)> press_in(std::map<std::string, std::uint32_t> at, std::uint32_t button) {
    return [at, button](const fake::Client& c) -> std::uint32_t {
        const auto it = at.find(c.engine.stage());
        return it != at.end() && c.session->tick() == it->second ? button : 0u;
    };
}
void walk_in(Machine& m, std::uint32_t lobby_tick) { m.client.input = press_in({{"stagis10", 20}, {"stagml11", lobby_tick}}, fake::kExitButton); }
// Both into stag0101 together, sealed from its first tick.
void co_arrive(World& world, Machine& a, Machine& b) {
    walk_in(a, 200);
    walk_in(b, 230);
    check(world.run_until(20, [&] { return a.in("stag0101", Mode::sealed) && b.in("stag0101", Mode::sealed); }), "both sealed in stag0101");
    world.run(0.5);
}
// The message carries what this machine's session names now.
w::GestureOf message_of(const Machine& to, std::uint32_t member, int slot, GestureOp op, int id, std::uint32_t tick) {
    return {member, std::uint8_t(slot), std::uint8_t(op), std::uint8_t(id), to.session().inst(), to.session().visit(), tick, 0};
}

// Start, stop, a walk that ends it: at the same steps on both machines.
void shown_by_both() {
    World world;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    co_arrive(world, a, b);
    check(a.session().gestures_shared() && b.session().gestures_shared(), "others see it: a start is announced");
    a.ask(dance);
    world.run(1);
    const auto told = world.told_by("kim");
    check(told.size() == 1 && told[0].op == 2 && told[0].gesture == dance && told[0].inst == a.session().inst() && told[0].visit == a.session().visit(),
          "one message, with the instance and the visit");
    check(a.first(0, dance) == told[0].tick && b.first(0, dance) == told[0].tick,
          "both show it from its step on (" + text(told[0].tick) + ", kim " + text(a.first(0, dance).value_or(0)) + ", lee " +
              text(b.first(0, dance).value_or(0)) + ")");
    check(a.shown(0) == dance && b.shown(0) == dance && b.shown(1) == 0, "and go on");
    // Both at once, the other way round.
    b.ask(wave);
    world.run(0.5);
    check(a.shown(1) == wave && a.first(1, wave) == b.first(1, wave), "lee's Wave as well, while kim dances");
    // Stopped: the message has the step, the others are a little late.
    a.gestures.stop(0);
    world.run(1);
    check(a.shown(0) == 0 && b.shown(0) == 0, "stopped on both");
    check(world.told_by("kim").size() == 2 && world.told_by("kim")[1].op == 0 && world.told_by("kim")[1].gesture == dance, "by one message");
    // The simulation ends one: no message is needed for the same step.
    a.ask(dance);
    world.run(0.7);
    const auto walks_at = a.tick() + 40;
    world.walks.push_back({"stag0101", 0, walks_at, walks_at + 20});
    world.run(1.5);
    const auto a_last = a.last(0, dance), b_last = b.last(0, dance);
    check(a_last && a_last == b_last && *a_last >= walks_at - 1 && *a_last <= walks_at + 15,
          "kim walks: over at the same step on both (" + text(a_last.value_or(0)) + ", " + text(b_last.value_or(0)) + ", walk at " + text(walks_at) + ")");
    check(world.hub.gesture_of(world.hub.members[1]) == nullptr, "the hub knows that nothing stays");
    check(world.hub.gestures_stale == 0 && world.hub.netfp_mismatches == 0, "no message was late, the fingerprints are equal");
    check(a.session().take_notices().empty() && b.session().take_notices().empty(), "and nobody reads a line about it");
}

// The run of every machine and what the hub sealed for it, with and without
// gestures: the same.
struct Track {
    std::vector<decltype(Machine::states)> states;
    std::vector<std::vector<std::uint8_t>> log; // instance, visit, tick, the tick's pads and events
    std::size_t messages = 0, compared = 0;
    int steps = 0;
};
Track play(bool with_gestures) {
    World world;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    if (with_gestures) {
        // (More than a player could ask for: every 40 steps another one, a stop between.)
        const auto asks = [](Machine& m) {
            const auto t = m.tick();
            const int slot = m.slot();
            if (t % 40 == std::uint32_t(7 + slot * 5)) (void)m.gestures.request(slot, t % 120 < 40 ? dance : t % 120 < 80 ? wave : help, m.now);
            if (t % 200 == 190) m.gestures.stop(slot);
            m.session().send_gesture(GestureOp::by_itself, wave, t); // (and one at every step past the game's own limit)
        };
        a.asks = b.asks = asks;
    }
    co_arrive(world, a, b);
    auto& c = world.add("ray", 3);
    c.client.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(30, [&] { return c.in("stag0101", Mode::sealed); }), "a third one joins by catch-up");
    world.run(4);
    world.hub.drop(2);
    world.run(1);
    b.session().attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    world.run(4);
    a.client.input = press_in({{"stag0101", a.tick() + 30}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.in("stag0102", Mode::sealed) && b.in("stag0102", Mode::sealed) && c.in("stag0102", Mode::sealed); }),
          "all three in the next stage");
    world.run(3);
    check(world.hub.netfp_mismatches == 0 && world.hub.netfp_compared >= 8, "equal fingerprints");
    Track track;
    for (const auto& m : world.machines) {
        track.states.push_back(m->states);
        track.steps += m->client.steps;
    }
    for (auto& [id, inst] : world.hub.instances)
        for (auto& [tick, body] : inst.log) {
            w::Writer line;
            line.u32(id);
            line.u32(inst.visit);
            line.u32(tick);
            w::write_tick(line, body);
            track.log.push_back(std::move(line.out));
        }
    track.messages = world.hub.gestures.size();
    track.compared = std::size_t(world.hub.netfp_compared);
    return track;
}
void nothing_in_the_simulation() {
    const auto without = play(false), with = play(true);
    // (Without one: that nothing stays, after lee's RESUME.)
    check(without.messages == 1 && with.messages > 300, "gestures went (" + text(with.messages) + " messages) or did not (" + text(without.messages) + ")");
    check(with.steps == without.steps && with.compared == without.compared, "as many steps and comparisons (" + text(std::uint64_t(with.steps)) + ")");
    check(with.log.size() == without.log.size() && with.log == without.log, "the same sealed ticks (" + text(with.log.size()) + ")");
    check(with.states == without.states, "the same engine after every step of every machine");
}

// Who joins later sees what stays, from the first own step on, and hears it
// before that; who leads alone tells the hub for them.
void joiner() {
    World world;
    world.hub.co_arrival_hold = 0.5;
    auto& a = world.add("kim", 1);
    walk_in(a, 40);
    check(world.run_until(10, [&] { return a.in("stag0101", Mode::solo); }), "kim leads alone");
    world.run(2);
    check(!a.session().gestures_shared() && gesture_lead(a.session()) == 0, "alone: it starts at once");
    a.ask(dance);
    const auto at = a.tick();
    world.run(1);
    check(a.first(0, dance) == at && world.told_by("kim").size() == 1, "at once, and the hub hears of it (" + text(a.first(0, dance).value_or(0)) + ")");
    const auto a_serial = a.gestures.shown(0).serial;
    auto& b = world.add("lee", 2);
    walk_in(b, 40);
    check(world.run_until(20, [&] { return b.in("stag0101", Mode::sealed) && a.in("stag0101", Mode::sealed); }), "lee joins by catch-up");
    check(b.client.engine.replayed > 60, "over the replayed steps");
    // (Before the state lee loads the stage with an own engine: ticks from 0. As a member lee goes on from the JOIN.)
    const auto join = world.hub.last_join_tick;
    const auto own = std::find_if(b.seen.begin(), b.seen.end(), [&](const Machine::Seen& s) { return s.stage == "stag0101" && s.tick >= join; });
    check(own != b.seen.end() && own->tick <= join + 1 && own->id[0] == dance, "the first own step as a member shows it");
    check(b.gestures.shown(0).serial == 1, "it began once there");
    check(a.gestures.shown(0).serial == a_serial, "kim's own goes on as it was");
    // The one that ends by itself is not told to ray, one stopped neither.
    b.ask(help);
    world.run(1);
    check(a.shown(1) == help, "kim sees lee's");
    a.gestures.stop(0);
    world.run(1);
    b.ask(wave);
    world.run(0.2);
    auto& c = world.add("ray", 3);
    walk_in(c, 40);
    check(world.run_until(20, [&] { return c.in("stag0101", Mode::sealed); }), "ray joins");
    check(!c.first(0, dance) && !c.first(1, help) && !c.first(1, wave), "nothing stays any more: ray sees nobody's");
    check(world.hub.netfp_mismatches == 0, "equal fingerprints");
}

// A slot's news are its player's: the next one in the slot starts clean, and
// an own first message may come before the JOIN applies.
void slots_change_hands() {
    World world;
    world.hub.co_arrival_hold = 0.5;
    auto& a = world.add("kim", 1);
    walk_in(a, 40);
    check(world.run_until(10, [&] { return a.in("stag0101", Mode::solo); }), "kim leads alone");
    world.run(2);
    auto& b = world.add("lee", 2);
    walk_in(b, 40);
    check(world.run_until(20, [&] { return world.hub.last_join_tick != 0; }), "lee's JOIN has its tick");
    const auto join = world.hub.last_join_tick;
    check(a.session().present() == 0b01 && a.tick() < join, "kim's engine is not there yet");
    int handed_over = 0;
    a.asks = [&](Machine& m) { // (what gesture_news_in does)
        for (const auto& news : m.session().take_gestures()) {
            check((m.session().present() & (1u << news.slot)) != 0, "nothing comes for a slot without a player");
            m.gestures.apply_remote(news);
            ++handed_over;
        }
    };
    world.tell(1, message_of(a, 2, 1, GestureOp::stays, dance, join + 2));
    check(world.run_until(5, [&] { return a.session().present() == 0b11 && a.tick() > join + 4; }), "lee is there");
    check(a.first(1, dance) == join + 2, "the early message counts from its step (" + text(a.first(1, dance).value_or(0)) + ", " + text(join + 2) + ")");
    check(handed_over == 1, "handed over once, with the JOIN");
    check(world.run_until(5, [&] { return b.in("stag0101", Mode::sealed); }), "both sealed");
    world.run(1);

    // lee goes in the middle of a gesture, with another one announced.
    b.ask(help);
    world.run(1);
    check(a.shown(1) == help, "lee needs help");
    world.hub.stamp_leave(2);
    check(world.run_until(5, [&] { return a.session().mode() == Mode::solo && a.session().present() == 0b01; }), "lee is taken out");
    world.tell(1, message_of(a, 2, 1, GestureOp::stays, dance, a.tick() - 30)); // (one still on its way)
    world.hub.drop(2);
    world.run(1);
    check(a.shown(1) == 0 && !a.session().gestures_shared(), "the gesture went with lee, and kim is alone");
    auto& c = world.add("ray", 3);
    walk_in(c, 40);
    check(world.run_until(20, [&] { return c.in("stag0101", Mode::sealed) && a.in("stag0101", Mode::sealed); }), "ray takes the slot");
    check(c.slot() == 1, "the same slot (" + text(std::uint64_t(c.slot())) + ")");
    world.run(2);
    check(a.shown(1) == 0 && c.shown(1) == 0 && a.last(1, dance) <= a.last(1, help), "the last one's message is not ray's");
    // Not even for another engine, which does not know since when ray stands.
    const auto restores = a.engine().restores;
    a.engine().state_ ^= 0x55;
    world.run(1.5);
    world.hub.resync(1, world.now);
    check(world.run_until(10, [&] { return a.engine().restores > restores && a.in("stag0101", Mode::sealed); }), "kim is back in sync");
    world.run(1);
    check(a.shown(1) == 0, "nor after a resync");
}

// One forks away: each side forgets the other, what stays goes on, and the
// messages of the new instance count.
void fork() {
    World world;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    co_arrive(world, a, b);
    a.ask(dance);
    b.ask(dance);
    world.run(1);
    check(a.shown(1) == dance && b.shown(0) == dance, "both dance on both machines");
    const auto a_serial = a.gestures.shown(0).serial, b_serial = b.gestures.shown(1).serial;
    b.client.input = [at = b.tick() + 30](const fake::Client& c) -> std::uint32_t { return c.session->tick() == at ? fake::kForkButton : 0u; };
    check(world.run_until(10, [&] { return a.in("stag0101", Mode::solo) && b.in("stag0101", Mode::solo) && world.hub.reassigns == 1; }), "lee forks away");
    world.run(0.5);
    check(a.session().inst() != b.session().inst(), "two instances of the stage");
    check(a.shown(0) == dance && a.shown(1) == 0 && b.shown(1) == dance && b.shown(0) == 0, "each goes on with its own player's only");
    check(a.gestures.shown(0).serial == a_serial && b.gestures.shown(1).serial == b_serial, "and it does not begin anew");
    check(world.hub.gesture_of(world.hub.members[1]) && world.hub.gesture_of(world.hub.members[2]), "the hub has both for later joiners");
    const auto count = world.hub.gestures.size();
    a.gestures.stop(0);
    b.gestures.stop(1);
    world.run(0.5);
    check(world.hub.gestures.size() == count + 2 && world.hub.gestures_stale == 0, "their stops name the right instances");
    check(!world.hub.gesture_of(world.hub.members[1]) && !world.hub.gesture_of(world.hub.members[2]), "and take both back");
}

// The next stage begins without anybody's; a message for it may come while
// this machine still loads.
void next_stage() {
    World world;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    co_arrive(world, a, b);
    a.ask(dance);
    b.ask(dance);
    world.run(1);
    const auto inst = a.session().inst(), visit = a.session().visit();
    a.client.input = press_in({{"stag0101", a.tick() + 30}}, fake::kExitButton);
    a.engine().transition_steps = 90; // (a real load: kim's machine is slow)
    check(world.run_until(10, [&] { return a.session().inst() != inst && a.session().mode() == Mode::transition; }), "kim loads the next stage");
    const auto count = world.hub.gestures.size();
    world.tell(1, message_of(a, 2, 1, GestureOp::stays, help, 3));
    check(world.run_until(20, [&] { return a.in("stag0102", Mode::sealed) && b.in("stag0102", Mode::sealed) && a.tick() > 5; }), "both in stag0102");
    check(a.first(1, help) == 3u, "the early message is there at its step (" + text(a.first(1, help).value_or(999)) + ")");
    world.run(0.5);
    check(!a.first(0, dance) && !a.first(1, dance) && !b.first(0, dance) && !b.first(1, dance), "nobody dances any more");
    for (std::size_t i = count; i < world.hub.gestures.size(); ++i)
        check(world.hub.gestures[i].second.op == 0, "at most a stop goes over the change");
    // A message of the old visit is nobody's.
    auto old = message_of(a, 2, 1, GestureOp::stays, dance, a.tick());
    old.inst = inst;
    old.visit = visit;
    world.tell(1, old);
    world.run(0.3);
    check(!a.first(1, dance), "one of the old visit is ignored");
    a.ask(wave);
    world.run(0.5);
    check(a.shown(0) == wave && b.first(0, wave) == a.first(0, wave), "and the new visit has its own");
}

// After a lost connection: what stays is told again, with its first step, and
// it does not begin anew; what ended meanwhile ends.
void reconnect() {
    World world;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    co_arrive(world, a, b);
    a.ask(dance);
    b.ask(dance);
    world.run(1);
    check(a.shown(1) == dance && b.shown(0) == dance, "both dance on both machines");
    const auto lees = world.told_by("lee");
    const auto on_a = a.gestures.shown(1), on_b = b.gestures.shown(0);
    const auto cut = [&](double seconds, const std::function<void()>& meanwhile) {
        world.hub.drop(2);
        world.run(seconds / 2);
        check(b.session().mode() == Mode::lost, "lee's connection is gone");
        meanwhile();
        world.run(seconds / 2);
        b.session().attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
        check(world.run_until(5, [&] { return b.session().mode() == Mode::sealed && b.tick() + 8 >= a.tick(); }), "lee resumes");
        world.run(0.5);
    };
    cut(1, [] {});
    const auto again = world.told_by("lee");
    check(again.size() == lees.size() + 1 && again.back().op == 2 && again.back().gesture == dance && again.back().tick == lees.back().tick,
          "lee tells the own one again, with its first step");
    check(a.gestures.shown(1) == on_a && b.gestures.shown(0) == on_b, "neither machine begins it anew");
    // kim stops while lee is away, and starts something else.
    cut(1, [&] { a.gestures.stop(0); });
    check(b.shown(0) == 0, "lee sees that kim stopped meanwhile");
    cut(1, [&] { a.ask(help); });
    check(b.shown(0) == help && b.gestures.shown(0).serial == on_b.serial + 1, "and that kim started another one");
    check(a.gestures.shown(1) == on_a, "lee danced all the time");
    // Nothing of lee stays: that is told too.
    b.gestures.stop(1);
    world.run(0.5);
    const auto before = world.told_by("lee").size();
    cut(1, [] {});
    check(world.told_by("lee").size() == before + 1 && world.told_by("lee").back().op == 0, "without one lee tells that nothing stays");
    check(world.hub.netfp_mismatches == 0 && world.hub.gestures_stale == 0, "equal fingerprints, no stale message");

    // Who leads alone plays on without a connection: told after it.
    World alone;
    alone.hub.co_arrival_hold = 0.5;
    auto& c = alone.add("ray", 3);
    walk_in(c, 40);
    check(alone.run_until(10, [&] { return c.in("stag0101", Mode::solo); }), "ray leads alone");
    alone.run(1);
    c.ask(dance);
    alone.run(0.5);
    check(alone.hub.gesture_of(alone.hub.members[3]) != nullptr, "the hub has the dance");
    alone.hub.drop(3);
    alone.run(0.5);
    const auto sent = alone.hub.gestures.size();
    c.gestures.stop(0);
    alone.run(0.5);
    c.ask(help);
    alone.run(0.5);
    check(alone.hub.gestures.size() == sent && c.shown(0) == help, "ray goes on without a connection");
    c.session().attach(alone.hub.connect(3, "ray"), alone.now, "t-ray-2");
    alone.run(1);
    const auto* told = alone.hub.gesture_of(alone.hub.members[3]);
    check(alone.hub.gestures.size() == sent + 1 && told && told->gesture == help && told->tick == *c.first(0, help), "then the hub hears what stays now");
}

// A resync puts another engine in: the own gesture ends for everybody, the
// others' are shown again.
void resync() {
    World world;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    co_arrive(world, a, b);
    world.run(6);
    a.ask(dance);
    b.ask(help);
    world.run(1);
    check(a.shown(1) == help && b.shown(0) == dance, "both show both");
    const auto count = world.told_by("lee").size();
    const auto restores = b.engine().restores;
    b.engine().state_ ^= 0x55; // a desync on lee's machine
    world.run(1.5);
    world.hub.resync(2, world.now);
    check(world.run_until(10, [&] { return b.engine().restores > restores && b.session().mode() == Mode::sealed; }), "lee is back in sync");
    world.run(1.5); // (Help! gets up on kim's machine)
    check(b.shown(0) == dance, "the new engine shows kim's again");
    check(b.shown(1) == 0 && a.shown(1) == 0, "lee's own ended with the old one, on both machines");
    const auto told = world.told_by("lee");
    check(told.size() == count + 1 && told.back().op == 0 && told.back().gesture == help && world.hub.gestures_stale == 0, "by one stop");
    check(world.hub.gesture_of(world.hub.members[2]) == nullptr && world.hub.gesture_of(world.hub.members[1]) != nullptr, "the hub knows");
    b.ask(wave);
    world.run(0.5);
    check(a.shown(1) == wave && a.first(1, wave) == b.first(1, wave), "and the next one goes as ever");
}

// What nobody hears of, and what is nobody's here.
void unheard() {
    World world;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    a.client.input = press_in({{"stagis10", 20}, {"stagml11", 400}}, fake::kExitButton);
    b.client.input = press_in({{"stagis10", 20}, {"stagml11", 430}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.in("stagml11", Mode::solo) && a.session().hub() && a.tick() > 60; }), "kim stands in the lobby");
    a.ask(rest);
    world.run(1);
    check(a.shown(0) == rest && !a.session().gestures_shared() && world.hub.gestures.empty(), "a lobby's figures come with the presence: no message");
    check(world.run_until(20, [&] { return a.in("stag0101", Mode::sealed) && b.in("stag0101", Mode::sealed); }), "both in stag0101");
    world.run(0.5);
    // (One at a time: the newest of a slot replaces the one before.)
    const auto nothing = [&](const std::string& what, const auto& change) {
        auto m = message_of(a, 2, 1, GestureOp::stays, dance, a.tick());
        change(m);
        world.tell(1, m);
        world.run(0.2);
        check(a.shown(0) == 0 && a.shown(1) == 0 && a.shown(3) == 0 && a.session().mode() == Mode::sealed, what + ": it does not show, and nothing breaks");
    };
    nothing("another instance's", [](w::GestureOf& m) { ++m.inst; });
    nothing("no instance's", [](w::GestureOf& m) { m.inst = 0; });
    nothing("another visit's", [](w::GestureOf& m) { ++m.visit; });
    nothing("the own slot's", [](w::GestureOf& m) { m.slot = 0; });
    nothing("the own member number's", [](w::GestureOf& m) { m.member = 1; });
    nothing("nobody's slot", [](w::GestureOf& m) { m.member = 9, m.slot = 3; });
    nothing("one this game does not have", [](w::GestureOf& m) { m.gesture = 77; });
    nothing("one of the lobby's", [](w::GestureOf& m) { m.gesture = rest; });
    auto bytes = w::encode(message_of(a, 2, 1, GestureOp::stays, dance, a.tick()));
    bytes[4] = 7; // (slot 7)
    world.hub.send(1, w::Type::gesture_of, bytes, world.now);
    bytes[4] = 1;
    bytes.resize(bytes.size() - 1);
    world.hub.send(1, w::Type::gesture_of, bytes, world.now);
    world.hub.send(1, w::Type::run_totals_of, {1, 2, 3}, world.now); // (a later game's)
    world.run(0.3);
    check(a.shown(0) == 0 && a.shown(1) == 0 && a.shown(3) == 0 && a.session().mode() == Mode::sealed, "broken ones are skipped");

    // The refusals.
    (void)a.session().take_notices();
    world.hub.gesture_refusal = w::GestureOf::too_fast;
    a.ask(wave);
    world.run(0.5);
    check(a.shown(0) == wave && b.shown(0) == 0 && a.session().take_notices().empty(), "too many: the own picture goes on, without a line");
    world.hub.gesture_refusal = w::GestureOf::not_available;
    a.ask(dance);
    world.run(0.5);
    check(a.session().take_notices() == std::vector<std::string>{"The others can't see this gesture."} && a.shown(0) == dance, "a gesture the server does not pass on");
    world.hub.gesture_refusal = 0;
    a.gestures.stop(0);
    world.run(0.5);

    // Taken out, lee goes on alone and tells nobody.
    b.ask(dance);
    world.run(1);
    const auto count = world.hub.gestures.size();
    check(b.shown(1) == dance, "lee dances");
    world.hub.instances[b.session().inst()].snapshot = {1, 2, 3};
    world.hub.resync(2, world.now); // (a state that does not load)
    check(world.run_until(5, [&] { return b.session().inst() == 0 && b.session().mode() == Mode::solo; }), "lee plays on alone");
    world.run(0.5);
    check(!b.session().gestures_shared() && b.shown(1) == dance && b.shown(0) == 0, "with an own engine and the own gesture");
    b.gestures.stop(b.slot());
    world.run(0.5);
    b.ask(help);
    world.run(0.5);
    check(b.shown(b.slot()) == help && world.hub.gestures.size() == count, "and nobody is told");
}

// Historical mixed group in the fake hub only. A protocol 61 peer hears
// nothing and says nothing. A live server requires 63 from all members.
void older_game() {
    World world;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    b.old_game = true;
    world.hub.old_games.insert(2);
    co_arrive(world, a, b);
    auto& c = world.add("ray", 3);
    walk_in(c, 40);
    check(world.run_until(30, [&] { return c.in("stag0101", Mode::sealed); }), "ray joins");
    a.ask(dance);
    world.run(0.5);
    c.ask(help);
    world.run(1);
    check(c.shown(0) == dance && a.shown(c.slot()) == help, "kim and ray see each other's");
    check(a.shown(1) == 0 && c.shown(1) == 0 && world.told_by("lee").empty(), "nothing of lee");
    world.hub.drop(2);
    world.run(0.5);
    b.session().attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    world.run(3);
    check(b.session().mode() == Mode::sealed && world.hub.netfp_mismatches == 0 && world.hub.netfp_compared > 2, "lee plays on, equal fingerprints");
}

} // namespace

int main() {
    const std::pair<const char*, void (*)()> runs[] = {
        {"both show it at its step", shown_by_both},
        {"nothing of it in the simulation", nothing_in_the_simulation},
        {"a joiner", joiner},
        {"a slot changes hands", slots_change_hands},
        {"a fork", fork},
        {"the next stage", next_stage},
        {"a lost connection", reconnect},
        {"a resync", resync},
        {"what nobody hears", unheard},
        {"a game of protocol 61", older_game},
    };
    int failed = 0;
    for (const auto& [name, run] : runs) {
        std::cout << name << '\n';
        try {
            run();
        } catch (const std::exception& error) {
            ++failed;
            std::cout << "FAIL: " << name << ": " << error.what() << '\n';
        }
    }
    if (failed) return 1;
    std::cout << checks << " checks passed\n";
    return 0;
}
