// The DW4R2 client against an in-process fake hub (tests/online_fake_hub.hpp,
// the relay's layout) on a simulated clock with 20 ms one-way latency:
// WELCOME, solo-led play with LOG, a mid-stage join by snapshot + replay
// (READY, JOIN_REQ / JOIN_AT, the JOIN event, then sealed ticks with
// identical net fingerprints), an exit fork (REASSIGN, LEAD_FROM), a
// co-arrival (one entry for both, sealed from tick 0), a reconnect with
// RESUME, the barrier timeout of a solo group, the 1 -> 2 pads and the room
// story (STORY / STORY_ACK, the barrier merge, the dropped set).
#include "online_fake_hub.hpp"
#include "online/live_look.hpp"
#include "online/vr_wire.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::game::online;
namespace w = dw4::game::online::wire;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

struct World {
    fake::Hub hub;
    std::vector<std::unique_ptr<fake::Client>> clients;
    double now = 0;
    static constexpr double kPass = 1.0 / 240.0;

    fake::Client& add(const std::string& name, std::uint32_t id, const std::function<void(SessionConfig&)>& tweak = {}) {
        auto c = std::make_unique<fake::Client>();
        c->name = name;
        SessionConfig config;
        config.ticket = "t-" + name;
        config.protocol = 44;
        config.data_hash = 1;
        config.settings_hash = 2;
        config.own_name = name;
        config.replay_budget = 0.004;
        config.trace = std::getenv("DW4_SESSION_TEST_TRACE") != nullptr; // (debugging a test: the client trace on stdout)
        if (tweak) tweak(config);
        c->session = std::make_unique<Session>(c->engine, config);
        c->engine.take_load_snapshot();
        c->session->attach(hub.connect(id, name), now);
        clients.push_back(std::move(c));
        return *clients.back();
    }
    void run(double seconds) {
        const double end = now + seconds;
        while (now < end) {
            now += kPass;
            hub.tick(now);
            for (auto& c : clients) {
                c->frame(now, kPass);
                // (Fast loading: a step over an undecided stage change loads the stage behind the relay's back. In no order of events.)
                if (c->engine.undecided_loads) throw std::runtime_error(c->name + " loaded a stage the relay had not decided");
            }
        }
    }
    template <class F> bool run_until(double limit, F&& done) {
        const double end = now + limit;
        while (now < end) {
            run(0.05);
            if (done()) return true;
        }
        describe();
        return false;
    }
    void describe() const {
        for (const auto& line : hub.log_lines) std::cout << "  hub: " << line << '\n';
        for (const auto& c : clients)
            std::printf("  %s: mode %s stage %s inst %u visit %u tick %u slot %d present %x steps %d restores %d replayed %d\n", c->name.c_str(),
                        mode_name(c->session->mode()), c->engine.stage().c_str(), c->session->inst(), c->session->visit(), c->session->tick(),
                        c->session->own_slot(), c->session->present(), c->steps, c->engine.restores, c->engine.replayed);
        for (const auto& c : clients)
            if (c->session->closed()) std::printf("  %s closed: %s\n", c->name.c_str(), c->session->close_reason().c_str());
    }
};

// Press `button` for one tick at `tick` of the visit in `stage`.
std::function<std::uint32_t(const fake::Client&)> press_in(std::map<std::string, std::uint32_t> at, std::uint32_t button) {
    return [at, button](const fake::Client& c) -> std::uint32_t {
        const auto it = at.find(c.engine.stage());
        return it != at.end() && c.session->tick() == it->second ? button : 0u;
    };
}

void challenge_session(bool weekly, std::uint8_t course, bool withdrawal = false, std::uint8_t difficulty = 0) {
    namespace t = dw4::engine::timed;
    World world;
    auto& hub = world.hub;
    auto& a = world.add("kim", 1, [](SessionConfig& config) {
        config.protocol = 68;
        config.plan_new_instance = true;
    });
    a.input = press_in({{"stagis10", 30}}, fake::kExitButton);
    check(world.run_until(8, [&] { return a.engine.stage() == "stagml11" && a.session->mode() == Mode::solo; }), "challenge lobby");
    const auto kind = std::uint8_t(weekly ? 2 : 1);
    const auto week = weekly ? 20270104u : 0u;
    const auto key = weekly ? week : course == 2 ? 2u : 0u;
    auto& menu = a.engine.challenge_menu;
    auto& run = a.engine.challenge;
    const auto notice = [&](std::uint8_t state, bool rollover = false) {
        w::Writer out;
        out.u8(state); out.u8(kind); out.u32(state ? 42u : 0u); out.u32(rollover ? 20270111u : week);
        out.u8(course); out.u8(difficulty); out.u8(std::uint8_t(t::caps.at(difficulty))); out.u32(123); out.u32(0);
        out.u8(1); out.u32(state == 0 ? 3660000u : state == 1 ? 20000u : state == 3 ? 123456u : 0u); out.str8("Go");
        hub.send(1, w::Type::run_state, out.out, world.now);
    };
    if (weekly) {
        notice(1);
        notice(0);
        world.run(0.25);
        check(menu.weekly.week == week && menu.weekly.course == course, "weekly offer in the private lobby");
        check(menu.notice == 1 && menu.offer_seconds == 20 && menu.week_minutes == 61,
              "weekly refresh keeps the invitation and its separate countdown");
        world.run(1.1);
        check(menu.offer_seconds == 19, "invitation counts down in the lobby");
        notice(4);
        world.run(0.25);
        check(menu.offer_seconds == 0 && menu.week_minutes == 61, "invitation closed without losing the weekly clock");
    }
    menu.action = 1;
    menu.kind = t::Kind(kind);
    menu.id = key;
    world.run(0.3);
    check(hub.challenge_ops.size() == 1 && hub.challenge_ops[0] == w::encode(w::RunOp{1, kind, key}) &&
          !run.active() && a.engine.stage() == "stagml11", "one request, no departure before GO");
    notice(3);
    check(world.run_until(8, [&] { return run.active() && a.engine.stage() == run.rules.first() && a.session->mode() == Mode::solo; }),
          "GO leads directly to a regular barrier");
    check(run.rules.difficulty == difficulty && run.rules.cap == t::caps.at(difficulty), "GO preserves difficulty and cap");
    check(a.session->weekly_target(42) == (weekly ? 123456u : 0u) && !a.session->weekly_target(43),
          "only a weekly GO supplies a pace target for the matching run");
    const auto context = weekly && course < 7 ? std::uint64_t(2u * course) : 0ull;
    const auto& door = hub.barriers.back().second;
    check(door.stage == run.rules.first() && door.context == context && !door.plan, "clean challenge route without a join plan");
    const auto before = hub.stories;
    a.engine.story.flags[19] = 1;
    run.phase = t::Phase::fight;
    notice(3); // delivery repeated after the stage transition
    if (weekly) notice(0, true);
    world.run(0.75);
    if (weekly) check(menu.weekly.week == 20270111u && run.rules.week == week && run.active() && a.session->weekly_target(42) == 123456u,
                      "a new week while away refreshes the lobby but keeps this run in its original week");
    check(hub.challenge_ops.size() == 1 && hub.challenge_marks.size() == (weekly ? 0u : 1u), "one control mark for each boss only");
    if (withdrawal) {
        // This fake reports the state seen after catch-up. Do not send
        // commands from the replay itself. The fake relay only records them.
        const auto leave = w::encode(w::RunOp{5, kind, 42});
        run.leave[1] = t::kLeave;
        run.leave[0] = t::kLeave - 1;
        world.run(0.25);
        check(hub.challenge_ops.size() == 1, "other slot and short hold cannot withdraw this player");
        run.leave[0] = t::kLeave + 1;
        world.run(0.5);
        check(hub.challenge_ops.size() == 2 && hub.challenge_ops.back() == leave,
              "first live observation after the threshold withdraws once");
        run.leave[0] = 0;
        world.run(0.25);
        run.leave[0] = t::kLeave;
        world.run(0.25);
        run.leave[0] = t::kLeave + 1;
        world.run(0.5);
        check(hub.challenge_ops.size() == 3 && hub.challenge_ops.back() == leave,
              "a fresh hold still fires at the exact threshold without repeats");
        return;
    }
    const auto tick = a.session->tick();
    const auto inst = a.session->inst();
    const auto visit = a.session->visit();
    a.engine.context = context ? context + 1 : 0;
    run.phase = t::Phase::won;
    run.won = 1;
    run.cleared = weekly;
    if (weekly) a.engine.home_at_ = a.engine.frame_ + 1; // Shrine goal and departure together
    const auto order = hub.challenge_order.size();
    world.run(0.5);
    check(hub.challenge_marks.size() == (weekly ? 1u : 2u), "one victory mark");
    w::Reader r{hub.challenge_marks.back()};
    check(r.u32() == 42 && r.u32() == inst && r.u32() == visit && r.u32() == tick &&
          r.u8() == 0 && r.u8() == 2, "victory identifies this exact committed step");
    if (weekly) {
        check(hub.challenge_order.size() >= order + 3 && hub.challenge_order[order] == w::Type::state &&
              hub.challenge_order[order + 1] == w::Type::run_mark && hub.challenge_order[order + 2] == w::Type::barrier,
              "goal STATE and mark before the barrier on the exit tick");
        check(hub.states.back().second.tick == tick && hub.states.back().second.context == (context ? context + 1 : 0),
              "goal STATE is sent even for the side dungeons with context zero");
    }
    check(hub.stories == before && !hub.room_story.flags[19], "challenge story never reaches the room");
}

// Round I1b's integration (W7e): SNAPSHOT_ASK for the current visit uploads the
// engine's load snapshot again (the relay's named uploader dropped before its
// upload); an ask for another visit uploads nothing.
void snapshot_ask() {
    World world;
    auto& a = world.add("kim", 1);
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "snapshot ask: A reaches stag0101 solo");
    world.run(1);
    const auto inst = a.session->inst();
    auto& hub_inst = world.hub.instances[inst];
    check(!hub_inst.snapshot.empty(), "snapshot ask: A uploaded its load snapshot");
    const auto size = hub_inst.snapshot.size();
    hub_inst.snapshot.clear();
    world.hub.send(1, w::Type::snapshot_ask, w::encode(w::SnapshotAsk{inst, a.session->visit() + 1}), world.now);
    world.run(0.3);
    check(hub_inst.snapshot.empty(), "snapshot ask: an ask for another visit uploads nothing");
    world.hub.send(1, w::Type::snapshot_ask, w::encode(w::SnapshotAsk{inst, a.session->visit()}), world.now);
    world.run(0.3);
    check(hub_inst.snapshot.size() == size, "snapshot ask: the visit's load snapshot uploaded again (" + std::to_string(hub_inst.snapshot.size()) + " bytes)");
}

void print_log(const fake::Hub& hub) {
    for (const auto& line : hub.log_lines) std::cout << "  hub: " << line << '\n';
}

void solo_join_fork() {
    World world;
    world.hub.co_arrival_hold = 0.5;
    world.hub.suggested_delay = 4; // 20 ms one way: ceil((40 ms + one playout tick + a host pass) / 16.7 ms)
    auto& a = world.add("kim", 1);
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "A reaches stag0101 solo");
    check(a.session->inst() >= 100 && !a.session->hub(), "a registered field instance");
    world.run(8);
    const auto inst_a = a.session->inst();
    auto& hub_inst = world.hub.instances[inst_a];
    check(hub_inst.log.size() + 20 > a.session->tick() && hub_inst.log.size() > 400, "the server has A's log (LOG every 100 ms)");
    check(!hub_inst.snapshot.empty(), "A uploaded its load snapshot");

    auto& b = world.add("lee", 2);
    b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(20, [&] { return b.session->mode() == Mode::sealed && a.session->mode() == Mode::sealed; }),
          "B joins A's stag0101 by catch-up; both sealed");
    world.run(0.5); // both past J
    print_log(world.hub);
    check(b.engine.restores >= 1 && b.engine.replayed > 400, "B replayed A's log as an observer");
    check(b.engine.audio_steps == std::uint64_t(b.engine.replayed), "the replay kept the music position");
    check(b.session->own_slot() == 1 && a.session->own_slot() == 0, "slots");
    check(a.session->present() == 0b11 && b.session->present() == 0b11, "both present (" + std::to_string(a.session->present()) + ", " + std::to_string(b.session->present()) + ")");
    check(world.hub.netfp_mismatches == 0 && world.hub.netfp_compared >= 1, "READY's fingerprint equals A's");
    const auto compared = world.hub.netfp_compared;
    // The joiner's first pads come late by design (the server fills them).
    world.run(1);
    const auto late_after_join = world.hub.late_pads;
    const dw4::engine::BonusRates rates{.exp = 200, .bits = 150, .color = {25, 5}, .party = 50, .flags = 5};
    world.hub.stamp_bonus(1, rates);
    world.run(1);
    check(a.engine.bonus_calls.size() == 1 && a.engine.bonus_calls == b.engine.bonus_calls &&
              a.engine.bonus_calls.front().second == rates, "both clients activate the event on the same frame");
    world.hub.stamp_bonus(1, {});
    world.run(29);
    check(a.engine.bonus_calls.size() == 2 && a.engine.bonus_calls == b.engine.bonus_calls &&
              a.engine.bonus_calls.back().second == dw4::engine::BonusRates{}, "both clients reset rates on the same frame");
    check(world.hub.netfp_mismatches == 0, "identical net fingerprints every 60 ticks while sealed");
    check(world.hub.netfp_compared >= compared + 25, "about one comparison per second");
    check(a.engine.net_fingerprint() != 0 && a.session->tick() > 1500, "A played on");
    check(world.hub.late_pads == late_after_join, "with the delay from the round trip plus the playout tick no pad is late (" +
                                                      std::to_string(world.hub.late_pads - late_after_join) + ")");
    // (Round I1b's integration: the stage group's JOIN says nothing; the relay's
    // WORLD_NOTICE joined is the one "<name> joined." of 19.5.6, which this
    // fake hub sends only below. Before, A got "lee joined" from the JOIN too.)
    const auto notices_a = a.session->take_notices();
    bool joined = false;
    for (const auto& n : notices_a) joined |= n.find("joined") != std::string::npos;
    check(!joined, "no join toast from the stage group's JOIN");
    world.hub.send(1, w::Type::world_notice, w::encode(w::WorldNotice{w::NoticeKind::joined, 2, "lee", 0, {}}), world.now);
    world.run(0.2);
    const auto told = a.session->take_notices();
    check(std::count(told.begin(), told.end(), std::string("lee joined.")) == 1 &&
              std::none_of(told.begin(), told.end(), [](const std::string& n) { return n == "lee joined" || n == "A player joined"; }),
          "A is told about the joiner once: \"lee joined.\"");
    // The server's restart warning (DW4Online 0.2.5): the relay's WORLD_NOTICE 12 as
    // its C# side writes it (RestartWarningTests' golden bytes: kind 12, member 0,
    // no name, the seconds left, no text) is the toast "Server restart in N s." on
    // this client, which the server release did not change.
    world.hub.send(1, w::Type::world_notice, {0x0c, 0, 0, 0, 0, 0, 0x3c, 0, 0, 0, 0}, world.now);
    world.hub.send(1, w::Type::world_notice, {0x0c, 0, 0, 0, 0, 0, 0x58, 0x02, 0, 0, 0}, world.now);
    world.run(0.2);
    const auto restart = a.session->take_notices();
    check(restart == std::vector<std::string>{"Server restart in 60 s.", "Server restart in 600 s."},
          "the server's restart notices read \"Server restart in 60 s.\" and \"... 600 s.\"");
    check(a.session->mode() == Mode::sealed, "a notice changes nothing else");
    // B forks away (an exit-type fork): both sides go on alone.
    // The fork executes on a multiple of 60 (a pad sampled at tick t runs at
    // t + d): the two sides' net fingerprints differ from the fork tick on,
    // so neither may report that tick's as the instance's (S2 on real game
    // clients: the relay resynced the stayer).
    const std::uint32_t fork_at = (b.session->tick() / 60 + 2) * 60 - std::uint32_t(b.session->delay());
    b.input = [fork_at](const fake::Client& c) -> std::uint32_t { return c.session->tick() == fork_at ? fake::kForkButton : 0u; };
    const auto mismatches_before_fork = world.hub.netfp_mismatches;
    check(world.run_until(10, [&] { return a.session->mode() == Mode::solo && b.session->mode() == Mode::solo; }),
          "both solo after the fork (LEAD_FROM)");
    check(world.hub.netfp_mismatches == mismatches_before_fork, "no fingerprint vote at the fork tick (" +
                                                                    std::to_string(world.hub.netfp_mismatches - mismatches_before_fork) + ")");
    world.run(0.2); // the SPLIT frames reach the hub
    check(world.hub.splits == 2, "both members reported the SPLIT (" + std::to_string(world.hub.splits) + ")");
    check(world.hub.reassigns == 1 && b.session->inst() != a.session->inst(), "B continues under a new instance id (REASSIGN)");
    check(a.session->present() == 0b01 && b.session->present() == 0b10, "each side despawned the other");
    world.run(3);
    check(a.session->mode() == Mode::solo && b.session->mode() == Mode::solo, "still solo");
    // Two instances of one stage: each sees the other as a remote name tag.
    const auto tags = a.session->remote_tags(world.now);
    check(tags.size() == 1 && tags[0].name == "lee" && tags[0].stage == "stag0101" && tags[0].level == 3, "A sees B's tag from PRESENCE");
}

// Round 026's JT2 (protocol 55): the travel JOIN on the wire. The hub stamps
// B's JOIN with spawn 0 (next to A's player); both sessions read it from the
// ticks (B's from its state and LIVE, A's from SEALED), hand it to the engine
// and hold it alike while the engine has nobody ready to stand next to
// (Engine::join_spawn_waits; the fake's member is ready `ready_after` ticks
// after the JOIN's tick, never later than 180): both apply it in the same
// step and the net fingerprints stay equal. A walk-in (0xFF) never waits.
void travel_join_hold(bool rollback = false) {
    struct Case {
        const char* name;
        std::uint8_t spawn;
        std::uint32_t ready_after, held;
    };
    for (const Case& k : {Case{"next to A, ready", 0, 0, 0}, Case{"next to A, ready after 50 ticks", 0, 50, 50},
                          Case{"staff visit in a boss fight", 0x80, 50, 50},
                          Case{"next to A, never ready: the entrance after 180 ticks", 0, 100000, 180},
                          Case{"walk-in", w::kSpawnEntrance, 100000, 0}}) {
        const std::string name = std::string("travel JOIN, ") + k.name + ": ";
        World world;
        world.hub.co_arrival_hold = 0.5;
        world.hub.suggested_delay = 4;
        world.hub.join_spawn = k.spawn;
        auto& a = world.add("kim", 1);
        a.session->set_rollback(rollback);
        a.engine.spawn_ready_after = k.ready_after;
        a.engine.boss_locked = w::staff_spawn(k.spawn);
        a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), name + "A reaches stag0101 solo");
        world.run(3);
        auto& b = world.add("lee", 2);
        b.session->set_rollback(rollback);
        b.engine.spawn_ready_after = k.ready_after;
        b.engine.boss_locked = a.engine.boss_locked;
        b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        if (w::staff_spawn(k.spawn)) {
            check(world.run_until(25, [&] { return world.hub.last_join_tick != 0; }), name + "staff JOIN scheduled");
            world.hub.stamp_staff(2, 91, 10, {0, 1, 0, 0});
            world.hub.stamp_staff(1, 92, 10, {1, 1, 0, 0});
        }
        check(world.run_until(25, [&] { return b.session->mode() == Mode::sealed && a.session->mode() == Mode::sealed; }), name + "B joins A; both sealed");
        world.run(1);
        const auto last_join = [](const fake::Engine& e) {
            std::optional<fake::Engine::Joined> found;
            for (const auto& x : e.joined)
                if (x.slot == 1) found = x;
            return found;
        };
        const auto ja = last_join(a.engine), jb = last_join(b.engine);
        const int expected = w::staff_spawn(k.spawn) ? k.spawn & 3 : k.spawn;
        check(ja && jb && ja->spawn == expected && jb->spawn == expected, name + "both engines got the JOIN's spawn " + std::to_string(expected));
        const auto stamped = world.hub.last_join_tick;
        std::printf("  %s stamped at %u, applied at frame %llu (A) / %llu (B)\n", name.c_str(), stamped, (unsigned long long)ja->frame,
                    (unsigned long long)jb->frame);
        check(ja->frame == jb->frame, name + "both applied it in the same step");
        check(ja->frame == std::uint64_t(stamped) + k.held, name + "applied " + std::to_string(k.held) + " ticks after its tick");
        if (w::staff_spawn(k.spawn)) {
            for (const auto* e : {&a.engine, &b.engine})
                check(e->staff_calls.size() == 2 && e->staff_calls[0].frame == ja->frame && e->staff_calls[1].frame == ja->frame &&
                          e->staff_calls[0].late && e->staff_calls[1].late,
                      name + "both exact placements wait for the missing member");
        }
        check(a.session->present() == 0b11 && b.session->present() == 0b11 && b.session->own_slot() == 1, name + "both present");
        const auto compared = world.hub.netfp_compared;
        world.run(5);
        check(world.hub.netfp_mismatches == 0 && world.hub.netfp_compared > compared, name + "equal net fingerprints after the JOIN");
    }
}

void presence_tracks() {
    PresenceTracks tracks;
    w::Presence p;
    p.member = 5;
    p.stage = "stagml11";
    p.inst = 1;
    p.level = 7;
    p.hp = p.max_hp = 40;
    for (int i = 0; i <= 5; ++i) {
        p.x = float(i * 10);
        tracks.add(p, "kim", i * 0.2);
    }
    // At t = 1.1 the tag is drawn at t = 0.9: between the packets of 0.8 and 1.0.
    auto s = tracks.sample(1.1);
    check(s.size() == 1 && std::abs(s[0].x - 45.0f) < 0.01f && s[0].name == "kim" && s[0].level == 7, "interpolated one interval behind");
    s = tracks.sample(1.25);
    check(s.size() == 1 && std::abs(s[0].x - 50.0f) < 0.01f, "holds the last packet after it");
    check(tracks.sample(3.1).empty(), "stale after two seconds");
    p.stage = "stag0101";
    p.x = 500;
    tracks.add(p, "kim", 1.3);
    s = tracks.sample(1.4);
    check(s.size() == 1 && s[0].x == 500.0f && s[0].stage == "stag0101", "a stage change does not glide");
    p.stage.clear();
    tracks.add(p, "kim", 1.5);
    check(tracks.sample(1.6).empty(), "hidden (an empty stage): no tag");
    p.stage = "stag0101";
    p.hp = 0;
    tracks.add(p, "kim", 1.7);
    check(tracks.sample(1.8).empty(), "defeated (hp 0): no tag");
}

// PRESENCE2 (round 60): the sender's clock spaces the packets, a held-up
// packet does not shift the others, jumps never glide, a short way past the
// newest packet, the clip at the drawn time, busy and the weapon.
void presence2_tracks() {
    PresenceTracks tracks;
    w::Presence p;
    p.member = 2;
    p.stage = "stagml11";
    p.inst = 1;
    p.level = 7;
    p.hp = p.max_hp = 40;
    p.version = w::kPresenceVersion;
    p.flags = w::Presence::loop;
    p.weapon = "w_test01";
    // Ten a second, x 10 per packet (100 units per second); the network
    // delays them 50 ms, the fourth 130 ms (jitter). The clock offset is
    // 15.05 s (the smallest delay); drawn 0.16 s behind on the sender's clock.
    for (int i = 0; i <= 8; ++i) {
        p.x = float(i * 10);
        p.sent_ms = std::uint32_t(5000 + i * 100);
        p.clip = i < 5 ? "waitD" : "runD";
        tracks.add(p, "kim", 20.0 + i * 0.1 + (i == 3 ? 0.13 : 0.05));
    }
    auto s = tracks.sample(20.9); // drawn time 5.69
    check(s.size() == 1 && std::abs(s[0].x - 69.0f) < 0.05f, "drawn on the sender's clock (" + std::to_string(s.empty() ? -1 : s[0].x) + ")");
    check(s[0].v2 && s[0].clip == "runD" && s[0].loop && s[0].weapon == "w_test01" && !s[0].busy, "the clip at the drawn time, the weapon");
    check(std::abs(s[0].speed - 100.0f) < 0.5f, "the speed between the packets");
    s = tracks.sample(20.8); // 5.59
    check(std::abs(s[0].x - 59.0f) < 0.05f && s[0].clip == "runD", "evenly spaced through the late packet");
    s = tracks.sample(20.66); // 5.45
    check(std::abs(s[0].x - 45.0f) < 0.05f && s[0].clip == "waitD", "the clip of the packet before the drawn time");
    // Past the newest packet: on for at most kExtrapolate, then it holds.
    s = tracks.sample(21.2); // 5.99
    check(std::abs(s[0].x - (80.0f + 100.0f * float(PresenceTracks::kExtrapolate))) < 0.05f, "a short way past the newest packet, then it holds");
    // A warp: the next packet's warp counter changed, far away. No glide.
    p.warp = 1;
    p.x = 500;
    p.sent_ms = 5900;
    tracks.add(p, "kim", 20.95);
    const auto before = tracks.sample(21.0); // 5.79
    check(std::abs(before[0].x - 79.0f) < 0.05f, "before the warp's packet time: the old way");
    const auto after = tracks.sample(21.06); // 5.85
    check(after[0].x == 80.0f && after[0].segment == before[0].segment, "between the last old packet and the warp: it holds there");
    const auto warped = tracks.sample(21.12); // 5.91
    check(warped[0].x == 500.0f && warped[0].segment != before[0].segment, "at the warp's time: the new place, a new segment");
    // A step faster than any walk without a warp counter change snaps too.
    p.x = 900;
    p.sent_ms = 6000;
    tracks.add(p, "kim", 21.05);
    check(tracks.sample(21.3)[0].segment != warped[0].segment, "a jump of 400 units in 0.1 s is a new segment");
    // Busy: the tag hides, the figure stays.
    p.flags = w::Presence::busy;
    p.sent_ms = 6100;
    tracks.add(p, "kim", 21.15);
    s = tracks.sample(21.4);
    check(s.size() == 1 && s[0].busy && !s[0].loop, "busy and the clip's loop flag come along");
    // A restarted sender clock starts the track over.
    p.sent_ms = 10;
    p.x = 0;
    tracks.add(p, "kim", 21.3);
    s = tracks.sample(21.35);
    check(s.size() == 1 && s[0].x == 0.0f, "a sender clock that went back starts over");
    // Yaw goes the short way round.
    PresenceTracks turn;
    p.flags = 0;
    p.yaw = 3.0f;
    p.sent_ms = 100;
    turn.add(p, "kim", 1.0);
    p.yaw = -3.0f;
    p.sent_ms = 200;
    turn.add(p, "kim", 1.1);
    const float yaw = turn.sample(1.21)[0].yaw; // halfway
    check(std::abs(yaw) > 3.0f, "yaw turns through pi, not through 0 (" + std::to_string(yaw) + ")");
}

// PRESENCE2 end to end over the fake hub: only after a WELCOME that
// announces it; else PRESENCE as before (an older hub).
void presence2_session() {
    for (const bool v2 : {false, true}) {
        World world;
        world.hub.presence_v2 = v2;
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        b.engine.figure_clip = "runD";
        world.run(3);
        check(a.session->presence_v2() == v2 && b.session->presence_v2() == v2, "the WELCOME flag decides");
        check(world.hub.unknown_frames == 0, "no PRESENCE2 to a hub that does not take it");
        if (v2) check(world.hub.presence2_frames > 10 && world.hub.presence_frames == 0, "PRESENCE2 only");
        else check(world.hub.presence_frames > 10 && world.hub.presence2_frames == 0, "PRESENCE only");
        const auto tags = a.session->remote_tags(world.now);
        check(tags.size() == 1 && tags[0].name == "lee", "A has B's sample");
        check(tags[0].v2 == v2 && tags[0].clip == (v2 ? "runD" : "") && tags[0].weapon == (v2 ? "w_test01" : ""),
              "PRESENCE2 brings the clip and the weapon");
    }
    // Ten a second while the figure changes, five while it stands.
    World world;
    world.hub.presence_v2 = true;
    auto& a = world.add("kim", 1);
    a.engine.figure_x = 5.0f;
    world.run(2);
    const auto standing = world.hub.presence2_frames;
    world.run(4);
    const auto still = world.hub.presence2_frames - standing;
    check(still >= 19 && still <= 21, "five a second while nothing changes (" + std::to_string(still) + ")");
    a.engine.figure_x.reset();
    const auto moving_from = world.hub.presence2_frames;
    world.run(4);
    const auto moving = world.hub.presence2_frames - moving_from;
    check(moving >= 36 && moving <= 41, "ten a second while it moves (" + std::to_string(moving) + ")");
}

// A desktop client receives its teammate's poses over the normal session
// transport. Only the authenticated member prefix is supplied by the test.
void vr_pose_session() {
    World world;
    world.hub.presence_v2 = true;
    world.hub.co_arrival_hold = 3.0;
    const auto current = [](SessionConfig& config) { config.protocol = 68; };
    auto& a = world.add("kim", 1, current);
    auto& b = world.add("lee", 2, current);
    a.input = press_in({{"stagis10", 20}, {"stagml11", 200}}, fake::kExitButton);
    b.input = press_in({{"stagis10", 20}, {"stagml11", 260}}, fake::kExitButton);
    b.engine.figure_x = 5.f;
    dw4::game::VrPose hands;
    hands.mask = 7;
    hands.pose[1](3, 0) = -.2f;
    hands.pose[2](3, 0) = .2f;
    const auto inject = [&](const w::VrMessage& msg) {
        world.hub.send(1, w::Type::vr_pose_of, w::encode_vr(msg, true), world.now);
    };
    const auto relay = [&](const dw4::game::VrPose& pose) {
        world.hub.tick(world.now); // collect the regular traffic before the one pose
        b.session->send_vr_pose(pose);
        std::vector<std::uint8_t> bytes;
        const auto* conn = world.hub.members.at(2).conn;
        check(conn && conn->pipe->receive(bytes), "VR sender is connected");
        w::FrameReader reader;
        reader.feed(bytes);
        auto frame = reader.next();
        check(frame && frame->type == w::Type::vr_pose && !reader.buffered(), "one VR_POSE from the sender");
        auto msg = w::decode_vr(frame->payload, false);
        check(msg && msg->inst == b.session->inst() && msg->visit == b.session->visit(), "sender uses its own visit");
        msg->member = 2;
        inject(*msg);
        world.run(.08);
    };
    const auto visible = [&] {
        const auto pose = a.session->vr_pose(2, world.now);
        return pose && pose->mask == 7 && std::abs(pose->pose[1](3, 0) + .2f) < .001f && std::abs(pose->pose[2](3, 0) - .2f) < .001f;
    };
    check(world.run_until(8, [&] { return a.engine.stage() == "stagml11" && b.engine.stage() == "stagml11"; }), "VR players in the lobby");
    world.run(.6);
    check(a.session->hub() && a.session->inst() != b.session->inst() && a.session->remote_tags(world.now).size() == 1,
          "the lobby figure is in its own instance");
    inject({2, a.session->inst(), b.session->visit(), hands});
    inject({99, b.session->inst(), b.session->visit(), hands});
    world.run(.08);
    check(!a.session->vr_pose(2, world.now) && !a.session->vr_pose(99, world.now), "only a matching lobby figure accepts tracking");
    relay(hands);
    check(visible(), "a visible lobby teammate can move both hands across instances");
    relay({});
    check(!a.session->vr_pose(2, world.now), "a stop restores the lobby animation immediately");

    const w::Style look{std::uint8_t(a.session->remote_tags(world.now).front().species), 4, 3, 0, 0, 0, 276, 258};
    const auto inject_style = [&](const w::StyleMessage& msg) {
        world.hub.send(1, w::Type::style_of, w::encode_style(msg, true), world.now);
    };
    inject_style({2, a.session->inst(), b.session->visit(), look});
    inject_style({99, b.session->inst(), b.session->visit(), look});
    world.run(.08);
    check(!a.session->style(2, world.now) && !a.session->style(99, world.now), "a look cannot reveal a hidden figure");
    {
        world.hub.tick(world.now);
        b.session->send_style(look);
        std::vector<std::uint8_t> bytes;
        const auto* conn = world.hub.members.at(2).conn;
        check(conn && conn->pipe->receive(bytes), "style sender is connected");
        w::FrameReader reader;
        reader.feed(bytes);
        auto frame = reader.next();
        check(frame && frame->type == w::Type::style && !reader.buffered(), "one STYLE from the sender");
        auto msg = w::decode_style(frame->payload, false);
        check(msg && msg->inst == b.session->inst() && msg->visit == b.session->visit(), "style uses sender visit");
        msg->member = 2;
        inject_style(*msg);
        world.run(.08);
        check(a.session->style(2, world.now) == look, "visible hub teammate wears the relayed style");
    }

    check(world.run_until(15, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }),
          "VR players co-arrive in the field");
    world.run(.5);
    check(a.session->slot_member(1) == 2, "the receiver knows the teammate in slot 1");
    const auto inst = b.session->inst(), visit = b.session->visit();
    inject_style({2, inst + 1, visit, look});
    inject_style({2, inst, visit + 1, look});
    inject_style({99, inst, visit, look});
    inject({2, inst + 1, visit, hands});
    inject({2, inst, visit + 1, hands});
    inject({1, inst, visit, hands});
    inject({99, inst, visit, hands});
    world.run(.08);
    check(!a.session->vr_pose(2, world.now) && !a.session->vr_pose(1, world.now) && !a.session->vr_pose(99, world.now),
          "the field rejects foreign instances, visits, self and strangers");
    check(!a.session->style(2, world.now) && !a.session->style(99, world.now),
          "no style persists across visits or comes from an unrelated slot");
    const auto compared = world.hub.netfp_compared;
    inject_style({2, inst, visit, look});
    relay(hands);
    check(a.session->style(2, world.now) == look && !a.session->style(2, world.now + 3.1),
          "the field accepts the current style and expires it without a stop");
    check(visible(), "a desktop teammate receives both hands in the field");
    inject({2, inst, visit + 1, {}});
    world.run(.08);
    check(visible(), "an unrelated stop cannot clear this visit");
    relay({});
    check(!a.session->vr_pose(2, world.now), "the field stop restores native animation");
    relay(hands);
    world.run(2);
    check(!a.session->vr_pose(2, world.now), "lost tracking expires without a stop");
    check(world.hub.netfp_mismatches == 0 && world.hub.netfp_compared > compared, "poses leave both simulations in agreement");
}

// How evenly a figure walks: the steps of the samples drawn at `rate`
// pictures a second against the even step (speed / rate): the mean, the
// standard deviation and the largest difference from 1 of their ratios.
struct Evenness {
    double mean{}, sd{}, worst{};
    std::size_t frames{};
};
Evenness evenness(const std::vector<double>& xs, double speed, double rate) {
    Evenness e;
    double sum = 0, squares = 0;
    for (std::size_t i = 1; i < xs.size(); ++i) {
        const double r = (xs[i] - xs[i - 1]) / (speed / rate);
        sum += r;
        squares += r * r;
        e.worst = std::max(e.worst, std::abs(r - 1.0));
        ++e.frames;
    }
    if (e.frames == 0) return e;
    e.mean = sum / double(e.frames);
    e.sd = std::sqrt(std::max(0.0, squares / double(e.frames) - e.mean * e.mean));
    return e;
}
std::string describe(const Evenness& e) {
    char text[160];
    std::snprintf(text, sizeof text, "%zu frames, mean %.3f, sd %.3f, worst %.3f", e.frames, e.mean, e.sd, e.worst);
    return text;
}

// The review of round 60 measured the walk of a ghost figure per picture:
// the clock offset rose 2 ms a packet and dropped back at every new smallest
// one (a saw: 8.5 % standard deviation, single pictures 1.85x, with 30+-20 ms
// of jitter 3.65x), and a sender at 144 Hz stamped its poll time (+-13 %).
// Now the offset moves at most kOffsetSlew towards the smallest lag of the
// last packets and the packets carry the time of their step: a walk at a
// steady speed moves the same way every picture, for any sender and
// receiver picture rate and with the network's jitter (the relay is TCP:
// a held-up packet holds up the ones after it).
void presence2_smooth() {
    struct Case {
        double sender_hz, present_hz, delay, jitter;
    };
    for (const Case c : {Case{60, 60, 0.0005, 0}, Case{60, 144, 0.0005, 0}, Case{144, 60, 0.0005, 0}, Case{144, 144, 0.0005, 0},
                         Case{60, 60, 0.03, 0.01}, Case{60, 144, 0.03, 0.02}, Case{144, 144, 0.03, 0.04}, Case{144, 60, 0.03, 0.04},
                         Case{30, 144, 0.08, 0.04}}) {
        std::uint32_t seed = 12345;
        auto uniform = [&seed] {
            seed = seed * 1664525u + 1013904223u;
            return double(seed >> 8) / double(1u << 24);
        };
        const double speed = 42.0; // units per second (a run in the lobby)
        struct Packet {
            double arrives;
            w::Presence p;
        };
        std::vector<Packet> packets;
        // The sender: a pass every 1 / sender_hz (with a little scheduling
        // noise); the poll before the pass's steps sends the place of the
        // last step, stamped with that step's time (Session::track_figure).
        double presence_at = -100, accumulator = 0, last_pass = 0, arrives = 0;
        int executed = -1;
        for (int j = 0;; ++j) {
            const double pass = j / c.sender_hz + uniform() * 0.0005;
            if (pass > 30.0) break;
            if (pass - presence_at >= 0.1 && executed >= 0) {
                w::Presence p;
                p.member = 1;
                p.stage = "stagml11";
                p.inst = 1;
                p.hp = p.max_hp = 10;
                p.version = w::kPresenceVersion;
                p.x = float(speed * executed * kFieldSeconds);
                p.sent_ms = std::uint32_t(std::llround(executed * kFieldSeconds * 1000.0)) + 1000000u;
                presence_at = pass;
                arrives = std::max(arrives, pass + c.delay + uniform() * c.jitter);
                packets.push_back({arrives, p});
            }
            accumulator += pass - last_pass;
            last_pass = pass;
            while (accumulator >= kFieldSeconds) {
                accumulator -= kFieldSeconds;
                ++executed;
            }
        }
        // The receiver: the packets that came by a picture's pass, then the
        // sample of the picture (online_now, a little later).
        PresenceTracks tracks;
        std::size_t next = 0;
        std::vector<double> xs;
        for (int i = 0;; ++i) {
            const double q = i / c.present_hz;
            if (q > 30.0) break;
            while (next < packets.size() && packets[next].arrives <= q) tracks.add(packets[next++].p, "kim", q);
            const auto s = tracks.sample(q + 0.002);
            if (q >= 3.0) xs.push_back(s.empty() ? -1.0 : s[0].x);
        }
        const auto e = evenness(xs, speed, c.present_hz);
        char name[96];
        std::snprintf(name, sizeof name, "sender %.0f Hz, pictures %.0f Hz, %.0f+%.0f ms: ", c.sender_hz, c.present_hz, c.delay * 1000,
                      c.jitter * 1000);
        check(std::find(xs.begin(), xs.end(), -1.0) == xs.end(), std::string(name) + "a sample every picture");
        check(e.sd < 0.015 && e.worst < 0.06, std::string(name) + "an even walk (" + describe(e) + ")");
    }
    // The route gets faster by 60 ms (the packets come that much earlier
    // from the twentieth on) or slower: the drawn time moves over at most
    // kOffsetSlew faster or slower, it never jumps.
    for (const double change : {-0.06, 0.06}) {
        PresenceTracks tracks;
        w::Presence p;
        p.member = 1;
        p.stage = "stagml11";
        p.inst = 1;
        p.hp = p.max_hp = 10;
        p.version = w::kPresenceVersion;
        int k = 0;
        std::vector<double> xs;
        for (int i = 0; i < 144 * 8; ++i) {
            const double q = i / 144.0;
            while (k * 0.1 + 0.09 + (k >= 20 ? change : 0.0) <= q) {
                p.x = float(k * 4.2);
                p.sent_ms = std::uint32_t(1000 + k * 100);
                tracks.add(p, "kim", q);
                ++k;
            }
            const auto s = tracks.sample(q + 0.002);
            if (q > 1.0) xs.push_back(s.empty() ? -1.0 : s[0].x);
        }
        const auto e = evenness(xs, 42.0, 144.0);
        check(std::find(xs.begin(), xs.end(), -1.0) == xs.end() && e.worst < 0.05,
              std::string(change < 0 ? "a faster" : "a slower") + " route: no jump (" + describe(e) + ")");
    }
}

// The same over the fake hub: PRESENCE2's clock is the time of the step
// whose place it carries (the polls come at any time between the steps),
// and the walk A draws of B is even at every pass.
void presence2_walk() {
    World world;
    world.hub.presence_v2 = true;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    b.engine.figure_walk = 0.7f; // units a step: 42 a second
    world.run(3);
    const double speed = 0.7 / kFieldSeconds;
    const w::Presence* before = nullptr;
    double worst = 0;
    int pairs = 0;
    for (const auto& p : world.hub.presence2_seen) {
        if (p.member != 2 || p.stage.empty()) continue;
        if (before && p.x > before->x && p.warp == before->warp) {
            const double seconds = double(std::int32_t(p.sent_ms - before->sent_ms)) / 1000.0;
            worst = std::max(worst, std::abs((p.x - before->x) / seconds / speed - 1.0));
            ++pairs;
        }
        before = &p;
    }
    // (sent_ms has whole milliseconds: up to 1 % of 100 ms.)
    check(pairs > 20 && worst < 0.015, "PRESENCE2's clock is the step's (" + std::to_string(pairs) + " pairs, worst " + std::to_string(worst) + ")");
    std::vector<double> xs;
    for (int i = 0; i < 480; ++i) {
        world.run(World::kPass * 0.999);
        const auto tags = a.session->remote_tags(world.now);
        if (tags.size() == 1) xs.push_back(tags[0].x);
    }
    const auto e = evenness(xs, speed, 1.0 / World::kPass);
    check(xs.size() == 480 && e.sd < 0.02 && e.worst < 0.08, "A draws B's walk evenly at every pass (" + describe(e) + ")");
}

// Leaving a hub stage (the round 60 review): B's figure faded out at the mat
// (its scene), came back there about three seconds later when B answered
// the barrier and stood two seconds until its last packet turned stale. A
// departure (HEADING) or a barrier now hides B at once until its next stage
// load.
void presence2_departure() {
    World world;
    world.hub.presence_v2 = true;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    b.engine.figure_x = 30.0f;
    world.run(2);
    auto sees = [&](const char* stage) {
        for (const auto& t : a.session->remote_tags(world.now))
            if (t.name == "lee" && (!stage || t.stage == stage)) return true;
        return false;
    };
    const std::string first = b.engine.stage();
    check(sees(nullptr), "A sees B");
    // The mat's scene: B's model is not shown.
    b.engine.figure_hidden = true;
    world.run(0.5);
    check(!sees(nullptr), "B is hidden while its model is not shown");
    // Its NEXTSTAGE is due (HEADING); the scene ends, B's model shows on its
    // own screen again until the stage changes: not on A's.
    b.engine.heading = HeadingInfo{"stag0101", 1};
    world.run(0.1);
    b.engine.figure_hidden = false;
    bool seen = false;
    for (int i = 0; i < 300; ++i) {
        world.run(0.01);
        seen |= sees(nullptr);
    }
    check(!seen, "after a departure B stays hidden on A's screen");
    // NEXTSTAGE and a slow load: still nothing, then B in its next stage.
    b.engine.transition_steps = 120;
    bool exit = true;
    b.input = [&exit](const fake::Client& c) -> std::uint32_t { return exit && c.engine.frame_ >= 20 ? fake::kExitButton : 0u; };
    check(world.run_until(5, [&] { return b.engine.pending_.has_value(); }), "B takes the exit");
    exit = false;
    for (int i = 0; i < 100; ++i) {
        world.run(0.01);
        seen |= sees(nullptr);
    }
    check(!seen, "nothing while B loads");
    check(world.run_until(10, [&] { return b.engine.stage() != first && sees(b.engine.stage().c_str()); }), "B shows in its next stage");

    // A barrier without a departure (an exit without a scene): B goes from
    // A's screen at once, not when its last packet turns stale.
    World world2;
    world2.hub.presence_v2 = true;
    auto& c = world2.add("kim", 1);
    auto& d = world2.add("lee", 2);
    d.engine.figure_x = 30.0f;
    d.engine.transition_steps = 600;
    world2.run(2);
    auto c_sees_d = [&] { return !c.session->remote_tags(world2.now).empty(); };
    check(c_sees_d(), "C sees D");
    bool take = true;
    d.input = [&take](const fake::Client& client) -> std::uint32_t { return take && client.engine.frame_ >= 20 ? fake::kExitButton : 0u; };
    check(world2.run_until(5, [&] { return d.engine.pending_.has_value(); }), "D takes the exit");
    take = false;
    const double parked = world2.now;
    check(world2.run_until(3, [&] { return !c_sees_d(); }) && world2.now - parked < 0.2,
          "D goes from C's screen at once (" + std::to_string(world2.now - parked) + " s)");

    // HP above the maximum (MDLaddHp allows it): shown full, never dropped.
    d.engine.figure_hp = 80;
    check(world2.run_until(15, [&] {
              const auto tags = c.session->remote_tags(world2.now);
              return tags.size() == 1 && tags[0].hp == 50 && tags[0].max_hp == 50;
          }),
          "HP above the maximum goes as the maximum");
}

// Release 0.3.0, the AFK mark: a member whose machine had no input for five
// minutes (Session::set_away, the loop's IdleTracker) says so in PRESENCE2's
// flag 4, at once when it changes, also while a window is open or its figure
// is hidden; the others read it with the sample. The members of the own stage
// group get no PRESENCE of each other: INSTANCE_INFO's row flag 32 tells them.
void away_mark() {
    {
        PresenceTracks tracks;
        w::Presence p;
        p.member = 2;
        p.stage = "stagml11";
        p.hp = p.max_hp = 40;
        p.version = w::kPresenceVersion;
        p.flags = w::Presence::loop | w::Presence::away;
        p.sent_ms = 1000;
        tracks.add(p, "kim", 1.0);
        auto s = tracks.sample(1.05);
        check(s.size() == 1 && s[0].away && !s[0].busy && s[0].loop, "away comes with the sample");
        p.flags = w::Presence::busy | w::Presence::away;
        p.sent_ms = 1100;
        tracks.add(p, "kim", 1.1);
        s = tracks.sample(1.11);
        check(s.size() == 1 && s[0].away && s[0].busy, "away beside busy, from the newest packet");
        p.flags = w::Presence::loop;
        p.sent_ms = 1200;
        tracks.add(p, "kim", 1.2);
        s = tracks.sample(1.21);
        check(s.size() == 1 && !s[0].away && !s[0].busy, "back with the newest packet, not with the drawn time");
        p.flags = w::Presence::away;
        p.sent_ms = 1300;
        tracks.add(p, "kim", 1.3);
        check(tracks.sample(1.4).size() == 1 && tracks.sample(1.3 + PresenceTracks::kStale + 0.1).empty(), "a silent member's mark goes with its track");
    }
    World world;
    world.hub.presence_v2 = true;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    b.engine.figure_x = 30.0f; // (it stands: five packets a second while nothing changes)
    world.run(2);
    // B's newest PRESENCE2 at the hub.
    const auto newest = [&]() -> const w::Presence* {
        const auto& seen = world.hub.presence2_seen;
        for (auto i = seen.rbegin(); i != seen.rend(); ++i)
            if (i->member == 2) return &*i;
        return nullptr;
    };
    const auto says = [&](bool away) {
        const auto* p = newest();
        return p && ((p->flags & w::Presence::away) != 0) == away;
    };
    const auto shown = [&] {
        const auto tags = a.session->remote_tags(world.now);
        return tags.size() == 1 ? std::optional(tags[0].away) : std::nullopt;
    };
    check(!b.session->away() && says(false) && shown() == false, "nobody is away at first");
    // A change goes out within the moving interval (0.1 s), not with the next of the five a second: at nine phases.
    double slowest = 0;
    bool away = false;
    for (int i = 0; i < 9; ++i) {
        away = !away;
        b.session->set_away(away);
        const double from = world.now;
        while (!says(away) && world.now - from < 1) world.run(World::kPass * 0.999);
        slowest = std::max(slowest, world.now - from);
        world.run(0.33 + 0.017 * i);
        check(says(away) && shown() == away, away ? "A sees B away" : "A sees B back");
    }
    check(slowest < 0.15, "a change is sent at once (" + std::to_string(slowest) + " s)");
    check(b.session->away() && !a.session->away(), "B is away, A is not");
    // A window open (START, a shop): busy and away. Its figure hidden (an own talk): the stage empty, the flag still told,
    // since the relay passes it on to B's own stage group.
    b.engine.figure_busy = true;
    world.run(0.5);
    const auto busy = a.session->remote_tags(world.now);
    check(busy.size() == 1 && busy[0].busy && busy[0].away, "away with a window open");
    b.engine.figure_busy = false;
    b.engine.figure_hidden = true;
    world.run(0.5);
    check(newest()->stage.empty() && says(true) && !shown(), "hidden: no tag, the flag still goes to the relay");
    b.session->set_away(false);
    world.run(0.5);
    check(newest()->stage.empty() && says(false), "back while hidden");
    b.engine.figure_hidden = false;
    world.run(0.5);
    check(shown() == false, "B shows again, not away");
    // An older hub takes PRESENCE only: no flag, nothing breaks.
    {
        World older;
        auto& c = older.add("kim", 1);
        auto& d = older.add("lee", 2);
        d.session->set_away(true);
        older.run(2);
        const auto tags = c.session->remote_tags(older.now);
        check(older.hub.presence2_frames == 0 && tags.size() == 1 && !tags[0].away, "PRESENCE says nothing about it");
    }
    // The own stage group: INSTANCE_INFO's rows, full state at every one.
    const auto info = [&](std::vector<std::pair<std::uint32_t, int>> rows) {
        w::InstanceInfo i;
        i.wid = rows.empty() ? 0 : 7;
        i.host = rows.empty() ? 0 : 1;
        for (const auto& [m, flags] : rows) i.members.push_back({m, "stag0101", 5, std::uint8_t(flags)});
        i.taken = std::uint8_t(rows.size());
        world.hub.send(1, w::Type::instance_info, w::encode(i), world.now);
        world.run(0.2);
    };
    constexpr int here = w::InstanceMember::connected | w::InstanceMember::same_group, gone = w::InstanceMember::away;
    check(!a.session->member_away(2), "no INSTANCE_INFO yet: nobody is away");
    info({{1, here | gone}, {2, here | gone}, {3, here}});
    check(a.session->member_away(2) && !a.session->member_away(3) && !a.session->member_away(9), "INSTANCE_INFO names who is away");
    check(!a.session->member_away(1) && !a.session->away(), "the own row is not asked: this machine knows it first");
    info({{1, here}, {2, here | w::InstanceMember::lagging}, {3, here | gone}});
    check(!a.session->member_away(2) && a.session->member_away(3), "the next one says who is back");
    info({{1, here}, {2, here | gone}, {3, here | gone}});
    world.hub.send(1, w::Type::world_notice, w::encode(w::WorldNotice{w::NoticeKind::left, 3, "sam", 0, {}}), world.now);
    world.run(0.2);
    check(a.session->member_away(2) && !a.session->member_away(3), "a member that left is not away any more");
    info({});
    check(!a.session->member_away(2), "home: nobody is");
}

// The same while the member has no figure in a stage (a defeated player's
// capsule, a load, a barrier): its tag is hidden once, but the relay hears at
// once that it is back, so the mark does not come up again with the tag.
void away_without_figure() {
    World world;
    world.hub.presence_v2 = true;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    b.engine.figure_x = 30.0f;
    world.run(2);
    // B's PRESENCE2 at the hub: how many, the newest, and (from `first` on) whether one showed it away in a stage.
    const auto sent = [&] {
        std::vector<w::Presence> out;
        for (const auto& p : world.hub.presence2_seen)
            if (p.member == 2) out.push_back(p);
        return out;
    };
    const auto away_in_stage = [&](std::size_t first) {
        const auto all = sent();
        return std::any_of(all.begin() + std::ptrdiff_t(first), all.end(),
                           [](const w::Presence& p) { return !p.stage.empty() && (p.flags & w::Presence::away) != 0; });
    };
    const auto hidden = [&](bool away) {
        const auto all = sent();
        return !all.empty() && all.back().stage.empty() && ((all.back().flags & w::Presence::away) != 0) == away;
    };
    // The capsule: hidden with the flag it had, then one packet for each change and none between.
    b.session->set_away(true);
    world.run(0.5);
    check(away_in_stage(0), "B is away in its stage");
    b.engine.figure_gone = true;
    world.run(0.5);
    check(hidden(true) && a.session->remote_tags(world.now).empty(), "no figure: B is hidden, still away");
    const auto before = sent().size();
    world.run(1);
    check(sent().size() == before, "and nothing more is sent");
    for (const bool away : {false, true, false}) {
        const auto count = sent().size();
        b.session->set_away(away);
        world.run(0.15);
        check(hidden(away), away ? "away without a figure is told at once" : "back without a figure is told at once");
        world.run(1);
        check(sent().size() == count + 1, "once");
    }
    b.engine.figure_gone = false;
    world.run(0.5);
    const auto tags = a.session->remote_tags(world.now);
    check(tags.size() == 1 && !tags[0].away && !away_in_stage(before), "B's tag comes back without the mark");
    // A field barrier that the server holds, and the load after it.
    b.session->set_away(true);
    world.run(0.5);
    world.hub.wait_hold = 2.0;
    b.engine.transition_steps = 240;
    bool exit = true;
    b.input = [&exit](const fake::Client& c) -> std::uint32_t { return exit && c.engine.frame_ >= 20 ? fake::kExitButton : 0u; };
    check(world.run_until(5, [&] { return b.session->mode() == Mode::parked; }), "B is parked at a barrier");
    exit = false;
    world.run(0.2);
    check(b.session->mode() == Mode::parked && hidden(true), "hidden at the barrier, still away");
    const auto parked = sent().size();
    b.session->set_away(false);
    world.run(0.1);
    check(b.session->mode() == Mode::parked && hidden(false) && sent().size() == parked + 1, "back at the barrier is told at once, once");
    check(world.run_until(15, [&] { return !b.engine.pending_ && b.session->mode() == Mode::solo && !sent().back().stage.empty(); }), "B is in its next stage");
    check(!away_in_stage(parked), "and never showed the mark there");
    // Back while the connection is lost and no figure stands there: told after the reconnect.
    b.session->set_away(true);
    world.run(0.5);
    b.engine.figure_gone = true;
    world.run(0.5);
    check(hidden(true), "away without a figure before the connection drops");
    world.hub.drop(2);
    world.run(0.5);
    b.session->set_away(false);
    world.run(1);
    check(hidden(true) && b.session->wants_transport(), "nothing goes without a connection");
    b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    check(world.run_until(5, [&] { return hidden(false); }), "back is told after the reconnect");
    // An older hub: hidden once as ever, no word of it.
    World older;
    auto& c = older.add("kim", 1);
    auto& d = older.add("lee", 2);
    older.run(1);
    d.engine.figure_gone = true;
    older.run(0.5);
    const auto frames = older.hub.presence_frames;
    d.session->set_away(true);
    c.engine.figure_gone = true;
    older.run(0.5);
    const auto after = older.hub.presence_frames;
    older.run(1);
    check(older.hub.presence_frames == after && after <= frames + 3 && older.hub.presence2_frames == 0, "PRESENCE: nothing more once hidden");
}

// A gesture in the lobby (docs/SEAMLESS.md 12.1): PRESENCE2 names it in the
// clip's place, the same name in every packet of it; only in a hub stage and
// only to a hub that takes PRESENCE2.
void presence2_gestures() {
    World world;
    world.hub.presence_v2 = true;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    b.engine.figure_x = 30.0f;
    b.engine.figure_clip_loops = false; // (a one-shot clip: its flag must not reach the made-up name)
    // B's packets from here on: the clips, each once while it stays the same.
    std::size_t from = 0;
    int packets = 0;
    std::string stage; // (of the last one)
    bool away = false; // (of the last one)
    const auto clips = [&] {
        std::vector<std::string> out;
        packets = 0;
        for (std::size_t k = from; k < world.hub.presence2_seen.size(); ++k) {
            const auto& p = world.hub.presence2_seen[k];
            if (p.member != 2 || p.stage.empty()) continue;
            ++packets;
            stage = p.stage;
            away = (p.flags & w::Presence::away) != 0;
            const bool named = parse_gesture_name(p.clip).has_value();
            check(((p.flags & w::Presence::loop) != 0) == named, "the loop flag: set for a gesture's name, the clip's own else");
            if (out.empty() || out.back() != p.clip) out.push_back(p.clip);
        }
        return out;
    };
    const auto show = [&](const dw4::game::GestureShown& gesture, double seconds) {
        from = world.hub.presence2_seen.size();
        b.engine.figure_gesture = gesture;
        world.run(seconds);
        return clips();
    };
    world.run(2);
    check(clips() == std::vector<std::string>{"waitD"}, "no gesture: the clip");

    // A start: named once, at its step's time, and kept.
    const double begun = world.now;
    auto seen = show({3, false, 1}, 3);
    check(seen.size() == 1 || (seen.size() == 2 && seen[0] == "waitD"), "one name for the whole gesture (" + std::to_string(seen.size()) + ")");
    const auto start = parse_gesture_name(seen.back());
    check(start && start->id == 3 && !start->up, "the gesture's name: " + seen.back());
    const double late = double(start->at_ms) - begun * 1000.0;
    check(late > -60 && late < 30, "its time is the step's (" + std::to_string(late) + " ms)");
    check(packets >= 12 && packets <= 18, "five a second as for one that stands (" + std::to_string(packets) + " in 3 s)");
    auto tags = a.session->remote_tags(world.now);
    check(tags.size() == 1 && tags[0].gesture == 3 && tags[0].gesture_up < 0 && tags[0].clip.empty() && tags[0].loop, "A sees B's gesture");
    // (Drawn 0.16 s behind, and the way over the hub.)
    check(tags[0].gesture_frame > 155 && tags[0].gesture_frame < 180, "as old as it is (" + std::to_string(tags[0].gesture_frame) + " frames)");

    // The same gesture again, its get-up, its end: a name each, the end the clip again.
    seen = show({3, false, 2}, 1);
    const auto again = parse_gesture_name(seen.back());
    check(again && again->id == 3 && !again->up && again->at_ms != start->at_ms && seen.size() <= 2, "a second start has its own time");
    seen = show({3, true, 2}, 1);
    const auto up = parse_gesture_name(seen.back());
    check(up && up->id == 3 && up->up && std::int32_t(up->at_ms - again->at_ms) > 900 && seen.size() <= 2, "it gets up: named with that time");
    tags = a.session->remote_tags(world.now);
    check(tags.size() == 1 && tags[0].gesture == 3 && tags[0].gesture_up > 40 && std::abs(tags[0].gesture_frame - 60) < 5,
          "A sees since when, and how old it was");
    seen = show({}, 1);
    check(seen.back() == "waitD" && seen.size() <= 2, "over: the clip again");
    tags = a.session->remote_tags(world.now);
    check(tags.size() == 1 && tags[0].gesture == 0 && tags[0].clip == "waitD", "A sees B stand");

    // The AFK mark and a gesture share the packet: neither takes the other away, and the mark is no new start.
    seen = show({9, false, 3}, 1);
    const auto resting = seen.back();
    b.session->set_away(true);
    seen = show({9, false, 3}, 1);
    check(seen == std::vector<std::string>{resting} && away, "away in a gesture: the same name, with the mark");
    tags = a.session->remote_tags(world.now);
    check(tags.size() == 1 && tags[0].gesture == 9 && tags[0].away, "A sees both");
    b.session->set_away(false);
    seen = show({9, false, 3}, 1);
    tags = a.session->remote_tags(world.now);
    check(seen == std::vector<std::string>{resting} && !away && tags.size() == 1 && tags[0].gesture == 9 && !tags[0].away, "back: the gesture goes on");
    seen = show({}, 1);
    check(seen.back() == "waitD", "and ends");

    // Outside a hub stage the members of the instance hear of it another way: the clip goes out.
    bool exit = true;
    b.input = [&exit](const fake::Client& c) -> std::uint32_t { return exit && c.engine.frame_ >= 20 ? fake::kExitButton : 0u; };
    check(world.run_until(20, [&] { return b.engine.stage() == "stag0101" && b.session->mode() == Mode::solo; }), "B plays a field alone");
    exit = false;
    world.run(1);
    seen = show({2, false, 3}, 1);
    check(seen == std::vector<std::string>{"waitD"} && stage == "stag0101", "no gesture's name from a field");

    // An older hub: PRESENCE, with no word of it.
    World old;
    auto& c = old.add("kim", 1);
    old.add("lee", 2).engine.figure_gesture = {3, false, 1};
    old.run(3);
    check(old.hub.presence_frames > 10 && old.hub.presence2_frames == 0 && old.hub.unknown_frames == 0, "an older hub: PRESENCE only");
    tags = c.session->remote_tags(old.now);
    check(tags.size() == 1 && tags[0].gesture == 0 && tags[0].clip.empty(), "nothing of a gesture in it");
}

void co_arrival() {
    World world;
    world.hub.co_arrival_hold = 3.0;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    a.input = press_in({{"stagis10", 20}, {"stagml11", 200}}, fake::kExitButton);
    b.input = press_in({{"stagis10", 20}, {"stagml11", 260}}, fake::kExitButton); // one second later
    check(world.run_until(20, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }),
          "a co-arrival: both start stag0101 sealed");
    print_log(world.hub);
    check(a.engine.stage() == "stag0101" && b.engine.stage() == "stag0101", "same stage");
    check(b.engine.restores == 1 && b.engine.replayed == 0, "B restored the base's load snapshot, nothing to replay");
    check(a.session->inst() == b.session->inst(), "one instance");
    check(world.hub.snaphash_mismatches == 0, "the canonical snapshot hashes agree");
    world.run(20);
    check(world.hub.netfp_mismatches == 0 && world.hub.netfp_compared > 15, "identical fingerprints");

    // A reconnect: B's connection drops for two seconds.
    world.hub.drop(2);
    world.run(0.5);
    check(b.session->mode() == Mode::lost && b.session->overlay(world.now).connection_lost, "B freezes with the overlay");
    const auto b_tick = b.session->tick();
    world.run(1.5);
    check(b.session->tick() == b_tick, "a sealed member runs no unsealed ticks");
    check(b.session->wants_transport(), "B asks for a new connection");
    b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    check(world.run_until(5, [&] { return b.session->mode() == Mode::sealed && b.session->tick() + 4 >= a.session->tick(); }),
          "B resumes and catches up");
    world.run(10);
    check(world.hub.netfp_mismatches == 0, "identical fingerprints after the reconnect");
    check(world.hub.fills_total > 60, "the server filled B's pads meanwhile");
}

// Round I1a's integration (W7d): a member cut for 45 s resumes into its sealed
// group and runs the ~2,700 ticks it missed at once. The pads it samples for
// ticks the relay sealed meanwhile go together, up to 32 in one INPUT (before:
// one frame each, which broke the relay's frame budget of 400 a second with a
// burst of 2,000 and closed the resumed member as abuse).
void long_cut_resume_pads(bool rollback = false) {
    World world;
    world.hub.co_arrival_hold = 3.0;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    b.session->set_rollback(rollback);
    a.input = press_in({{"stagis10", 20}, {"stagml11", 200}}, fake::kExitButton);
    b.input = press_in({{"stagis10", 20}, {"stagml11", 260}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }), "both sealed");
    world.run(2.0);
    world.hub.drop(2);
    world.run(45.0);
    check(b.session->mode() == Mode::lost && b.session->wants_transport(), "B waits for a new connection");
    const auto frames_before = world.hub.input_frames[2], pads_before = world.hub.input_pads[2];
    b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    check(world.run_until(10, [&] { return b.session->mode() == Mode::sealed && b.session->tick() + 8 >= a.session->tick(); }),
          "B resumes and catches up 45 s");
    world.run(1.0); // (the frames reach the hub after its latency)
    const auto frames = world.hub.input_frames[2] - frames_before, pads = world.hub.input_pads[2] - pads_before;
    check(pads >= 2500, "B's pads of the missed ticks went (" + std::to_string(pads) + ")");
    check(frames * 8 < pads, "in few INPUT frames (" + std::to_string(frames) + " frames for " + std::to_string(pads) + " pads)");
    world.run(5.0);
    check(b.session->mode() == Mode::sealed && world.hub.netfp_mismatches == 0, "B plays on sealed with identical fingerprints");
    if (rollback) check(b.session->rollback_active() && b.guesses > 50, "B uses predictions in the recovered session");
}

bool has_notice(std::vector<std::string> notices, const std::string& part);

// The target leaves the stage while the joiner still waits for its state:
// the joiner restores its own load snapshot and plays the stage as NEW.
void target_moves_on() {
    World world;
    world.hub.kuzuhamon_members = {2};
    world.hub.co_arrival_hold = 0.5;
    world.hub.suggested_delay = 4;
    auto& a = world.add("kim", 1);
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "A in stag0101");
    world.run(4);
    world.hub.state_delay = 3.0; // the state transfer is slow
    auto& b = world.add("lee", 2);
    b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return b.session->mode() == Mode::waiting_state; }), "B waits for A's state");
    // (The event rates and the level cap of the BARRIER_OK that ends the join:
    // the relay's own for the fallback's stage group, not those of the failed
    // join.)
    const dw4::engine::BonusRates rates{.exp = 200, .bits = 150, .color = {25, 5}, .party = 50, .flags = 5};
    const dw4::engine::GuestLevel level{33, 30, dw4::engine::GuestLevel::no_slot, 1};
    check(b.engine.guest_level_.none(), "a JOIN names no level cap: B's own load has none");
    check(b.engine.kuzuhamon() == 1, "the solo fallback remaps the joining member's form grant to slot zero");
    world.hub.shape_ok = [&](std::uint32_t member, w::BarrierOk& ok) {
        if (member != 2) return;
        ok.bonus = rates;
        ok.guest_level = level;
    };
    const auto a_tick = a.session->tick();
    a.input = [a_tick](const fake::Client& c) -> std::uint32_t {
        return c.engine.stage() == "stag0101" && c.session->tick() == a_tick + 30 ? fake::kExitButton : 0u;
    };
    check(world.run_until(10, [&] { return b.session->mode() == Mode::solo && a.engine.stage() == "stag0102"; }),
          "B falls back to its own stag0101 when A leaves");
    print_log(world.hub);
    check(b.engine.stage() == "stag0101" && b.session->own_slot() == 0 && b.session->present() == 1, "B alone in slot 0 of its own load");
    check(b.engine.restores >= 1 && b.session->inst() != 0, "restored from the fallback, a registered instance");
    check(b.engine.bonus_ == rates, "the fallback takes the event rates of its BARRIER_OK");
    check(b.engine.guest_level_ == level, "and its level cap");
    world.run(2);
    fake::Engine uploaded;
    check(uploaded.restore(world.hub.instances[b.session->inst()].snapshot, nullptr, 1) && uploaded.kuzuhamon() == 1,
          "the fallback upload carries B's form under its own relay grant");
    check(uploaded.bonus_ == rates && uploaded.guest_level_ == level, "with the rates and the level cap in it");
    bool notice = false;
    for (const auto& n : b.session->take_notices()) notice |= n.find("on your own") != std::string::npos;
    check(notice, "B is told why");
    check(b.session->overlay(world.now).loading.empty(), "\"Joining...\" goes with the join");
}

// The BARRIER_OK that ends a failed join brings the rules of the joiner's own
// stage group: the event rates and the level cap, which a JOIN never names, and
// its equipment grant, which may have changed meanwhile. They belong to the group's load
// snapshot, not only to the running engine: the joiner uploads that snapshot,
// and a third member who joins it by snapshot and log (checkpoints off, whose
// tick state would hide a difference) has nothing else to take them from.
void failed_join_rules() {
    struct Case {
        const char* name;
        dw4::engine::BonusRates rates;
        dw4::engine::GuestLevel level;
        bool equip_before, equip_after; // the joiner's grant in the JOIN and in the BARRIER_OK that ends it
        bool as_member;                 // given up after its engine applied the JOIN
    };
    const dw4::engine::BonusRates event{.exp = 200, .bits = 150, .color = {25, 5}, .party = 50, .flags = 5};
    const dw4::engine::GuestLevel level{33, 30, dw4::engine::GuestLevel::no_slot, 1};
    std::string failed; // (every case runs: each rule is its own)
    for (const auto& c : {Case{"event rates", event, {}, false, false, false}, Case{"level cap", {}, level, false, false, false},
                          Case{"equip_any granted", {}, {}, false, true, false}, Case{"equip_any taken back", {}, {}, true, false, false},
                          Case{"all, given up as a member", event, level, false, true, true}}) {
        const std::string name = std::string("failed join, ") + c.name + ": ";
        World world;
        world.hub.co_arrival_hold = 0.5;
        world.hub.suggested_delay = 4;
        world.hub.shape_ok = [&](std::uint32_t member, w::BarrierOk& ok) {
            if (member != 2) return;
            if (ok.decision == w::Decision::join) ok.equip_any = std::uint8_t(c.equip_before ? 1u << ok.own_slot : 0u);
            if (ok.decision != w::Decision::new_instance) return;
            ok.equip_any = c.equip_after ? 1 : 0;
            ok.bonus = c.rates;
            ok.guest_level = c.level;
        };
        auto& a = world.add("kim", 1);
        a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), name + "A in stag0101");
        world.run(4);
        if (!c.as_member) world.hub.state_delay = 3.0;
        auto& b = world.add("lee", 2);
        b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        if (c.as_member) {
            check(world.run_until(20, [&] { return b.session->mode() == Mode::sealed; }), name + "B is a member");
            world.hub.give_up_join(2, b.session->visit(), world.now);
        } else {
            check(world.run_until(10, [&] { return b.session->mode() == Mode::waiting_state; }), name + "B waits for A's state");
            const auto a_tick = a.session->tick();
            a.input = [a_tick](const fake::Client& k) -> std::uint32_t {
                return k.engine.stage() == "stag0101" && k.session->tick() == a_tick + 30 ? fake::kExitButton : 0u;
            };
        }
        check(world.run_until(10, [&] { return b.session->mode() == Mode::solo && b.session->inst() != a.session->inst(); }),
              name + "B plays its own load of stag0101");
        world.hub.state_delay = 0;
        world.run(4);
        const auto inst = b.session->inst();
        check(b.engine.stage() == "stag0101" && b.engine.bonus_ == c.rates && b.engine.guest_level_ == c.level &&
                  b.engine.equip_any() == (c.equip_after ? 1 : 0),
              name + "B's engine runs with the rules of the BARRIER_OK");
        const auto compared = world.hub.netfp_compared, mismatches = world.hub.netfp_mismatches;
        auto& d = world.add("max", 3);
        d.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(20, [&] { return d.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }) &&
                  d.session->inst() == inst && b.session->inst() == inst,
              name + "C joins B's stage group");
        world.run(3);
        check(d.engine.tick_state_applies == 0 && d.engine.replayed > 200, name + "C came by snapshot and log");
        check(world.hub.netfp_compared >= compared + 2, name + "B's and C's fingerprints were compared");
        // The uploaded bytes themselves: the relay hands them to every later joiner.
        fake::Engine load;
        check(load.restore(world.hub.instances[inst].snapshot), name + "the uploaded snapshot restores");
        const auto differ = world.hub.netfp_mismatches - mismatches;
        if (differ || d.engine.bonus_ != c.rates || d.engine.equip_any() != b.engine.equip_any() || load.bonus_ != c.rates ||
            d.engine.guest_level_ != c.level || load.guest_level_ != c.level || load.equip_any() != (c.equip_after ? 1 : 0))
            failed += "\n  " + name + std::to_string(differ) + " of " + std::to_string(world.hub.netfp_compared - compared) +
                      " fingerprints of B and C differ; EXP rate " + std::to_string(b.engine.bonus_.exp) + " in B's engine, " +
                      std::to_string(load.bonus_.exp) + " in its uploaded snapshot, " + std::to_string(d.engine.bonus_.exp) +
                      " in C's engine; level cap " + std::to_string(b.engine.guest_level_.cap) + ", " + std::to_string(load.guest_level_.cap) + ", " +
                      std::to_string(d.engine.guest_level_.cap) + "; equip_any " + std::to_string(b.engine.equip_any()) + ", " +
                      std::to_string(load.equip_any()) + ", " + std::to_string(d.engine.equip_any());
    }
    check(failed.empty(), "a joiner of a failed join's stage group runs with other rules than its first member:" + failed);
}

// The target moves on while the joiner's engine still loads its own stage (a
// short window in the game, 0.2-0.3 s; long here): the relay's answer comes in
// Mode::transition and never again. Dropped there, the joiner waited in
// "Joining..." for good. The old visit's state came before it, during the load
// too, and counts no more.
void target_moves_on_during_load() {
    // The target leaves for another stage. The answer names the visit the join
    // was for, or the next one (the target's stage group went on under its id).
    for (const std::uint32_t ahead : {0u, 1u}) {
        const std::string name = "target left during the load (visit + " + std::to_string(ahead) + "): ";
        World world;
        world.hub.co_arrival_hold = 0.5;
        world.hub.suggested_delay = 4;
        auto& a = world.add("kim", 1);
        a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), name + "A in stag0101");
        world.run(4);
        const dw4::engine::BonusRates rates{.exp = 200, .bits = 150, .color = {25, 5}, .party = 50, .flags = 5};
        bool answered_in_load = false;
        auto& b = world.add("lee", 2);
        world.hub.shape_ok = [&](std::uint32_t member, w::BarrierOk& ok) {
            if (member != 2 || ok.notice != w::Notice::hold_expired) return;
            answered_in_load = b.session->mode() == Mode::transition;
            ok.visit += ahead;
            ok.bonus = rates;
        };
        b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        // (Not from the start: B's first loads are quick.)
        check(world.run_until(10, [&] { return b.engine.stage() == "stagml11"; }), name + "B in the lobby");
        b.engine.transition_steps = 300;
        check(world.run_until(10, [&] { return b.session->mode() == Mode::transition; }), name + "B loads after the JOIN");
        const auto a_tick = a.session->tick();
        a.input = [a_tick](const fake::Client& c) -> std::uint32_t {
            return c.engine.stage() == "stag0101" && c.session->tick() == a_tick + 30 ? fake::kExitButton : 0u;
        };
        check(world.run_until(4, [&] { return a.session->mode() == Mode::solo && a.engine.stage() == "stag0102"; }), name + "A went on to stag0102");
        check(answered_in_load && b.session->mode() == Mode::transition && b.engine.stage() == "stagml11", name + "the answer came during B's load");
        check(world.run_until(10, [&] { return b.session->mode() == Mode::solo; }), name + "B plays on its own after the load");
        check(b.engine.stage() == "stag0101" && b.session->own_slot() == 0 && b.session->present() == 1 && b.session->inst() != a.session->inst(),
              name + "alone in slot 0 of its own load");
        check(b.engine.restores == 1 && b.engine.replayed == 0, name + "the old visit's state was not used");
        check(b.engine.bonus_ == rates, name + "with the event rates of its BARRIER_OK");
        const auto tick = b.session->tick();
        world.run(2);
        check(b.session->tick() > tick + 60 && !world.hub.instances[b.session->inst()].snapshot.empty(), name + "B plays and uploaded its load");
        check(b.session->overlay(world.now).loading.empty(), name + "no loading line stays");
        check(has_notice(b.session->take_notices(), "on your own"), name + "B is told why");
    }
    // The target enters the same stage again: the joiner is a co-arrival of
    // the new visit, whose state comes before the joiner's load ends.
    World world;
    world.hub.co_arrival_hold = 0.5;
    world.hub.suggested_delay = 4;
    auto& a = world.add("kim", 1);
    a.engine.route = {"stagis10", "stagml11", "stag0101", "stag0101"};
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "same stage again: A in stag0101");
    world.run(4);
    auto& b = world.add("lee", 2);
    b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return b.engine.stage() == "stagml11"; }), "same stage again: B in the lobby");
    b.engine.transition_steps = 300;
    check(world.run_until(10, [&] { return b.session->mode() == Mode::transition; }), "same stage again: B loads after the JOIN");
    const auto a_inst = a.session->inst();
    const auto a_tick = a.session->tick();
    a.input = [a_tick, a_inst](const fake::Client& c) -> std::uint32_t {
        return c.session->inst() == a_inst && c.session->tick() == a_tick + 30 ? fake::kExitButton : 0u;
    };
    check(world.run_until(4, [&] { return a.session->inst() != a_inst && !world.hub.instances[a.session->inst()].snapshot.empty(); }),
          "same stage again: A's new visit");
    world.run(0.5);
    check(b.session->mode() == Mode::transition && b.session->inst() == a.session->inst(), "same stage again: B took the answer and its state during its load");
    check(world.run_until(10, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }), "same stage again: both sealed");
    world.run(5);
    check(b.session->inst() == a.session->inst() && b.session->own_slot() == 1 && b.session->present() == 0b11 && b.engine.stage() == "stag0101",
          "same stage again: B in slot 1 of A's new visit");
    check(b.engine.restores == 1 && world.hub.snaphash_mismatches == 0 && world.hub.netfp_mismatches == 0 && world.hub.netfp_compared >= 2,
          "same stage again: one state, equal fingerprints");
}

// Release 0.2.10: the relay gives a join up (none of its pads came yet) while
// the joiner's engine has just applied the JOIN: no tick of the visit comes any
// more, so the member takes the fallback too instead of waiting for good.
void join_given_up_as_member() {
    World world;
    world.hub.co_arrival_hold = 0.5;
    world.hub.suggested_delay = 4;
    auto& a = world.add("kim", 1);
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "given up: A in stag0101");
    world.run(4);
    auto& b = world.add("lee", 2);
    b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(20, [&] { return b.session->mode() == Mode::sealed; }), "given up: B is a member");
    const auto inst = b.session->inst();
    const int restores = b.engine.restores;
    world.hub.give_up_join(2, b.session->visit() + 1, world.now);
    world.run(1);
    check(b.session->mode() == Mode::sealed && b.session->inst() == inst && b.engine.restores == restores, "given up: a NEW of another visit changes nothing");
    world.hub.give_up_join(2, b.session->visit(), world.now);
    check(world.run_until(5, [&] { return b.session->mode() == Mode::solo; }), "given up: B takes the fallback");
    check(b.engine.restores == restores + 1 && b.session->inst() != inst && b.session->own_slot() == 0 && b.session->present() == 1 &&
              b.engine.stage() == "stag0101",
          "given up: alone in slot 0 of its own load");
    const auto tick = b.session->tick();
    world.run(3);
    check(b.session->tick() > tick + 100 && !world.hub.instances[b.session->inst()].snapshot.empty(), "given up: B plays on in its own stage group");
    bool told = false;
    for (const auto& n : b.session->take_notices()) told |= n.find("failed; you play this stage on your own.") != std::string::npos;
    check(told, "given up: B is told");
}

// The relay sends a joiner the target's state and LIVE ticks at once, while
// the joiner still runs its own transition steps (a real stage load: about
// 750 steps, 12 s): the LIVE ticks belong to the new visit and must be kept
// although the joiner's tick count still runs on the old one (S17b on real
// game clients waited for good at the first tick after the state's log).
void live_during_transition() {
    World world;
    world.hub.co_arrival_hold = 0.5;
    world.hub.suggested_delay = 4;
    // Both start together; B stays in its lobby longer than A has been in the
    // field, so B's tick count is past A's when the JOIN comes.
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    a.input = press_in({{"stagis10", 30}, {"stagml11", 700}}, fake::kExitButton);
    b.input = press_in({{"stagis10", 30}, {"stagml11", 2400}}, fake::kExitButton);
    b.engine.transition_steps = 300;
    world.hub.state_pacing = 0.3;
    check(world.run_until(80, [&] { return b.session->mode() == Mode::transition && b.engine.stage() == "stagml11"; }),
          "B in its transition steps after the JOIN");
    check(b.session->tick() > a.session->tick(), "B's tick count (the lobby's) is past A's (" + std::to_string(b.session->tick()) + " / " +
                                                     std::to_string(a.session->tick()) + ")");
    check(world.run_until(20, [&] { return b.session->mode() == Mode::sealed && a.session->mode() == Mode::sealed; }),
          "B catches up with the LIVE ticks that came during its transition and joins");
    world.run(5);
    check(world.hub.netfp_mismatches == 0 && world.hub.netfp_compared >= 1, "identical net fingerprints");
}

void barrier_timeout() {
    World world;
    world.hub.answer_barriers = false;
    auto& a = world.add("kim", 1);
    a.input = press_in({{"stagis10", 30}}, fake::kExitButton);
    check(world.run_until(3, [&] { return a.session->mode() == Mode::parked; }), "parked after the barrier tick");
    const auto steps = a.steps;
    world.run(2);
    check(a.steps == steps && a.session->mode() == Mode::parked, "nothing runs while parked");
    check(world.run_until(5, [&] { return a.session->mode() == Mode::solo && a.engine.stage() == "stagml11"; }),
          "a solo group goes on as NEW after five seconds");
    check(a.session->inst() == 0, "unregistered");
}

// A held barrier (BARRIER_WAIT every second, as the relay's join hold) is an
// answer: the solo group keeps waiting past the five-second timeout and takes
// the server's decision.
void barrier_hold() {
    World world;
    world.hub.wait_hold = 9.0;
    auto& a = world.add("kim", 1);
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.session->mode() == Mode::parked && a.engine.stage() == "stagml11"; }), "parked at the field barrier");
    world.run(7);
    check(a.session->mode() == Mode::parked, "still parked after seven seconds: the server holds the barrier");
    check(a.session->overlay(world.now).loading.find("Joining") != std::string::npos, "the loading line names the hold");
    check(world.run_until(5, [&] { return a.session->mode() == Mode::solo && a.engine.stage() == "stag0101"; }), "the server's NEW after the hold");
    check(a.session->inst() >= 100, "a registered instance, not the timeout's");
}

// 0.2.1 (W4b's failed run of 0.2.0): the five seconds of a solo group at a
// barrier are the relay's silence while this client listens. A stall of the
// whole machine (the hub stops with the client: the client's pass takes 6.3 s,
// and the hub's next hold is still 20 ms away when the client polls) is not
// the relay's silence: the held barrier waits on and takes the relay's
// decision. Counted in full (barrier_pass_limit 1000, as before 0.2.1) the
// client goes on alone: the counter-proof. A relay that does not answer at all
// still gets the fallback, after five seconds of listening.
void barrier_stall() {
    // The machine stalls: neither the hub nor the clients run in between.
    const auto stall = [](World& world, double seconds) {
        world.now += seconds;
        world.hub.tick(world.now);
        for (auto& c : world.clients) c->frame(world.now, seconds);
    };
    for (const double limit : {0.5, 1000.0}) {
        World world;
        world.hub.wait_hold = 14.0;
        auto& a = world.add("kim", 1, [&](SessionConfig& config) { config.barrier_pass_limit = limit; });
        a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(10, [&] { return a.session->mode() == Mode::parked && a.engine.stage() == "stagml11"; }), "stall: parked at the field barrier");
        world.run(2.5);
        check(a.session->mode() == Mode::parked, "stall: parked before the stall (the hold speaks every second)");
        stall(world, 6.3);
        if (limit > 100) {
            check(a.session->mode() != Mode::parked, "stall counted in full (before 0.2.1): the client goes on alone");
            continue;
        }
        check(a.session->mode() == Mode::parked, "stall: still parked after a 6.3 s pass of the machine");
        check(world.run_until(10, [&] { return a.session->mode() == Mode::solo && a.engine.stage() == "stag0101"; }),
              "stall: the relay's decision after the hold");
        check(a.session->inst() >= 100, "stall: a registered instance, not the timeout's");
    }
    {
        World world;
        world.hub.answer_barriers = false;
        auto& a = world.add("kim", 1);
        a.input = press_in({{"stagis10", 30}}, fake::kExitButton);
        check(world.run_until(3, [&] { return a.session->mode() == Mode::parked; }), "stall, no answer: parked");
        const double parked = world.now;
        world.run(1.0);
        stall(world, 6.3);
        check(a.session->mode() == Mode::parked, "stall, no answer: still parked after the stall");
        check(world.run_until(6, [&] { return a.session->mode() != Mode::parked; }), "stall, no answer: the fallback");
        const double listened = world.now - parked - (6.3 - 0.5);
        check(listened > 4.9 && listened < 5.3, "stall, no answer: after five seconds of listening (" + std::to_string(listened) + " s)");
        check(has_notice(a.session->take_notices(), "The server did not answer; you continue on your own."), "stall, no answer: told");
    }
}

// The room story through the client (SEAMLESS.md 8.3-8.6): the confirmed
// story comes after WELCOME; nothing goes from the title (its character
// select holds a record's own story); a flag and a key the guest's engine
// makes in its lobby reach the room story within about a second (STORY), the
// other member's confirmed story follows (STORY_ACK on the revision) but its
// engine gets them only at its next barrier; an additive counter both engines
// of a shared instance grow counts once (one engine line); with the room
// owner away (drop) the guest's new flag is refused and the next barrier
// removes it from the guest's engine with the notice.
void room_story() {
    World world;
    world.hub.co_arrival_hold = 3.0;
    world.hub.suggested_delay = 6; // (no pad comes late with 20 ms one way: the exit press is not filled away)
    world.hub.room_story.flags[392] = 1;
    world.hub.room_story.revision = 5;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    a.input = press_in({{"stagis10", 20}}, fake::kExitButton);
    b.input = press_in({{"stagis10", 600}}, fake::kExitButton);
    b.engine.story.flags[426] = 1; // (the character select's own record)
    check(world.run_until(10, [&] { return a.engine.stage() == "stagml11" && a.session->mode() == Mode::solo; }), "A in its lobby");
    check(a.session->confirmed_story() && a.session->confirmed_story()->revision == 5 && a.session->confirmed_story()->flags[392] == 1,
          "the confirmed story after WELCOME");
    world.run(3);
    check(b.engine.stage() == "stagis10" && world.hub.stories == 0, "no STORY from the title");
    // Round G-core: the Game Start's hold (OnlineRun holds the title until the
    // confirmed story came): no live step, the loading line, and B's title
    // goes on once it is released.
    b.session->hold_for_story(true);
    check(!b.session->step_ready() && b.session->overlay(world.now).loading == "Loading your story...", "the hold stops the steps");
    const auto held_tick = b.session->tick();
    world.run(1);
    check(b.session->tick() == held_tick && world.hub.stories == 0, "no step and no STORY while held");
    b.session->hold_for_story(false);
    check(b.session->step_ready(), "released"); 
    check(world.run_until(10, [&] { return b.engine.stage() == "stagml11" && b.session->mode() == Mode::solo; }), "B in its lobby");
    check(world.run_until(3, [&] { return world.hub.room_story.flags[426] == 1; }), "B's value goes from the lobby");
    b.engine.story.flags[19] = 1;  // a persistent flag (a talk)
    b.engine.story.flags[23] = 1;  // a temporary: never sent
    b.engine.story.folder[2] = 1;  // a key item
    const double t0 = world.now;
    check(world.run_until(5, [&] { return world.hub.room_story.flags[19] && world.hub.room_story.folder[2]; }), "B's progress reaches the room story");
    check(world.now - t0 < 1.6, "within about a second (" + std::to_string(world.now - t0) + " s)");
    check(!world.hub.room_story.flags[23], "temporaries are never sent");
    check(world.hub.room_story.flags[706] && world.hub.room_story.flags[520], "the normal copies follow the working set and the keys");
    check(world.run_until(2, [&] { return a.session->confirmed_story()->revision == world.hub.room_story.revision; }),
          "A's confirmed story follows (STORY_ACK on the revision)");
    check(!a.engine.story.flags.count(19), "A's engine does not get it mid-stage");
    const auto stories = world.hub.stories;
    world.run(12);
    check(world.hub.stories == stories, "an empty pending set sends nothing (" + std::to_string(world.hub.stories - stories) + ")");
    // The server lets a value wait (B's visit is too young, 8.7): it goes
    // again within a few seconds, not ten seconds later or at the barrier.
    world.hub.story_wait = 1;
    b.engine.story.flags[394] = 1;
    const double t_wait = world.now;
    check(world.run_until(8, [&] { return world.hub.room_story.flags[394] == 1; }), "a value the server let wait goes again");
    check(world.now - t_wait < 5.0, "within a few seconds (" + std::to_string(world.now - t_wait) + " s)");
    // Round G-core: a queued value (earned, the server merges it when due) is
    // not sent again before the next barrier, and nobody is told.
    world.hub.story_queued = 1;
    (void)b.session->take_notices();
    b.engine.story.flags[396] = 1;
    check(world.run_until(3, [&] { return world.hub.story_queued == 0; }), "the value goes once and is queued");
    const auto stories_queued = world.hub.stories;
    world.run(12);
    check(world.hub.stories == stories_queued, "a queued value is not sent again (" + std::to_string(world.hub.stories - stories_queued) + ")");
    check(b.session->take_notices().empty(), "a queued value needs no notice");
    check(!world.hub.room_story.flags[396], "the fake hub never merged it (the real one does when due)");
    // Both take the gate to stag0101 half a second apart: a co-arrival, the
    // load step merges the room story into both engines.
    const auto ta = a.session->tick(), tb = b.session->tick();
    a.input = [ta](const fake::Client& c) -> std::uint32_t { return c.engine.stage() == "stagml11" && c.session->tick() == ta + 60 ? fake::kExitButton : 0u; };
    b.input = [tb](const fake::Client& c) -> std::uint32_t { return c.engine.stage() == "stagml11" && c.session->tick() == tb + 90 ? fake::kExitButton : 0u; };
    check(world.run_until(20, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }), "both sealed in stag0101");
    check(a.engine.story.flags.count(19) && a.engine.story.flags.at(19) == 1 && a.engine.story.folder.at(2) == 1 && a.engine.story.flags.at(392) == 1,
          "A's load merged the room story");
    // stag0001's attempts: both engines of the instance grow COUNTER 7 alike.
    a.engine.story.counters[7] = 1;
    b.engine.story.counters[7] = 1;
    check(world.run_until(4, [&] { return world.hub.room_story.counters[7] == 1; }), "the counter's growth reaches the room story");
    world.run(3);
    check(world.hub.room_story.counters[7] == 1 && world.hub.story_lines.size() == 1, "one engine line, counted once");
    // (Round I1a, 19.8.5: the owner-away policy and its dropped sets are
    // retired; the host is in his instance or in his grace.)
    (void)a.session->take_notices();
    (void)b.session->take_notices();
    // B's STORY with new growth is lost with its dying connection (never
    // answered): after the reconnect the pending set goes again at once, not
    // ten seconds after the lost one.
    world.hub.story_lost = true;
    const auto lost_before = world.hub.stories;
    b.engine.story.counters[7] = 3;
    check(world.run_until(3, [&] { return world.hub.stories > lost_before; }), "B sends the growth");
    world.hub.drop(2);
    world.hub.story_lost = false;
    world.run(1.0);
    check(b.session->wants_transport(), "B asks for a new connection");
    b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-3");
    const double t1 = world.now;
    check(world.run_until(8, [&] { return world.hub.room_story.counters[7] == 3; }), "the growth reaches the room story after the reconnect");
    check(world.now - t1 < 4.0, "soon after the reconnect (" + std::to_string(world.now - t1) + " s)");
    world.run(12);
    check(world.hub.room_story.counters[7] == 3, "counted once");
}

// Two co-arrived members; returns once both play sealed.
// (Delay 6: no pad of theirs comes late with 20 ms one way.)
void co_arrive(World& world, fake::Client& a, fake::Client& b) {
    a.input = press_in({{"stagis10", 20}, {"stagml11", 200}}, fake::kExitButton);
    b.input = press_in({{"stagis10", 20}, {"stagml11", 230}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }), "both sealed");
}

// B opens a prompt that only its own pad answers (an exit prompt has no time
// limit) and leaves the room: its LEAVE waits for a membership-safe step.
// From the LEAVE's tick B's slot is marked leaving (6.5) and its prompt closes
// as No by itself, the step comes and the LEAVE applies; without the mark
// nobody could close it and A kept B's player for good (A does not even see
// B's prompt: its pad must not answer it, second S1 review).
void leave_with_open_prompt() {
    World world;
    world.hub.co_arrival_hold = 3.0;
    world.hub.suggested_delay = 6;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    co_arrive(world, a, b);
    world.run(3);
    const std::uint32_t at = b.session->tick() + 30;
    b.input = [at](const fake::Client& c) -> std::uint32_t { return c.session->tick() == at ? fake::kPromptButton : 0u; };
    a.input = [](const fake::Client&) -> std::uint32_t { return fake::kAnswerButton; }; // A presses B all the time
    check(world.run_until(5, [&] { return a.engine.prompt_owner_ == 1; }), "B's prompt is open on A's machine (B: " + std::to_string(b.engine.prompt_owner_) + ", at " + std::to_string(at) + ")");
    world.run(1);
    check(a.engine.prompt_owner_ == 1, "A's pad does not answer B's prompt");
    a.input = nullptr; // A only walks
    world.hub.stamp_leave(2);
    world.hub.drop(2);
    check(world.run_until(10, [&] { return a.session->present() == 0b01 && a.engine.prompt_owner_ < 0; }),
          "the leaving member's prompt closes by itself and the LEAVE applies");
    check(a.session->mode() == Mode::solo && a.engine.present_ == 0b01, "A leads alone");
}

// A member that lost the fingerprint vote (6.9) catches up from the state
// and goes back to sending its pads as a member: no JOIN comes for a resync
// (the relay ignores READY of members; S1 review: the client stayed an
// observer for good and was lag-removed).
void resync_back_to_member(bool rollback = false) {
    World world;
    world.hub.kuzuhamon_members = {2};
    world.hub.co_arrival_hold = 3.0;
    world.hub.suggested_delay = 6;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    b.session->set_rollback(rollback);
    co_arrive(world, a, b);
    world.run(10);
    check(world.hub.netfp_mismatches == 0, "equal before");
    check(a.engine.kuzuhamon() == 2 && b.engine.kuzuhamon() == 2, "the co-arrival grants only its own slot");
    b.engine.state_ ^= 0x55; // a desync on B's machine
    world.run(2);
    check(world.hub.netfp_mismatches > 0, "the fingerprints differ");
    const auto restores = b.engine.restores;
    world.hub.resync(2, world.now);
    check(world.run_until(10, [&] { return b.engine.restores > restores && b.session->mode() == Mode::sealed; }), "B caught up and is a member again");
    check(world.hub.resync_ready == 1, "B told the relay (READY)");
    check(a.engine.kuzuhamon() == 2 && b.engine.kuzuhamon() == 2, "a resync retains the relay's visit-start grant");
    world.run(1);
    const auto mismatches = world.hub.netfp_mismatches;
    const auto compared = world.hub.netfp_compared;
    const auto fills = world.hub.fills_total;
    world.run(15);
    check(world.hub.netfp_mismatches == mismatches && world.hub.netfp_compared >= compared + 10, "equal fingerprints after the resync");
    check(world.hub.fills_total == fills && !world.hub.members[2].lagging, "B sends its pads again (none filled)");
    check(b.session->present() == 0b11 && a.session->present() == 0b11, "both still present");
    bool notice = false;
    for (const auto& n : b.session->take_notices()) notice |= n.find("Back in sync") != std::string::npos;
    check(notice, "B is told");
    if (rollback) check(b.session->rollback_active() && b.guesses > 50, "B uses predictions in the recovered session");
}

// A RESYNC that reaches a member parked after its barrier is no resync: the
// visit it was about ended there (second S1 review: the state threw the
// member back into the stage it had left, restored as its load).
void resync_while_parked() {
    World world;
    world.hub.co_arrival_hold = 3.0;
    world.hub.suggested_delay = 6;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    co_arrive(world, a, b);
    world.run(3);
    const std::uint32_t at = a.session->tick() + 30;
    a.input = [at](const fake::Client& c) -> std::uint32_t { return c.engine.stage() == "stag0101" && c.session->tick() == at ? fake::kExitButton : 0u; };
    world.hub.answer_barriers = false;
    check(world.run_until(5, [&] { return b.session->mode() == Mode::parked && a.session->mode() == Mode::parked; }), "both park at the group's barrier");
    world.run(0.2);
    // B's fingerprint lost a vote just before the relay saw its BARRIER: RESYNC reaches it parked, the group's
    // decision (B is the base: NEW) comes right after, the old visit's state after that.
    world.hub.members[2].parked_at = 0;
    world.hub.state_pacing = 0.3;
    world.hub.resync(2, world.now);
    world.hub.co_arrival_hold = 0.05;
    world.hub.answer_barriers = true;
    check(world.run_until(20, [&] { return b.engine.stage() == "stag0102" && b.session->mode() == Mode::sealed && a.session->mode() == Mode::sealed; }),
          "B ignores the RESYNC and goes on to the next stage with A");
    world.run(5);
    check(b.engine.stage() == "stag0102" && b.session->inst() == a.session->inst(), "one instance in stag0102");
}

// The partner leaves while a member catches up after a RESYNC: the LEAD_FROM
// is in the ticks the replay runs, and the member leads alone afterwards
// (second S1 review: it went back to sealed and waited for good).
void resync_then_alone(bool rollback = false) {
    World world;
    world.hub.co_arrival_hold = 3.0;
    world.hub.suggested_delay = 6;
    auto& a = world.add("kim", 1);
    a.session->set_rollback(rollback);
    auto& b = world.add("lee", 2);
    b.session->set_rollback(rollback);
    co_arrive(world, a, b);
    world.run(5);
    b.engine.state_ ^= 0x55; // a desync on B's machine
    world.hub.state_pacing = 0.6; // the state comes after the partner's LEAVE and LEAD_FROM
    world.hub.resync(2, world.now);
    world.run(0.05);
    world.hub.stamp_leave(1);
    world.hub.drop(1);
    check(world.run_until(10, [&] { return b.session->mode() == Mode::solo; }), "B leads alone after the resync");
    const auto tick = b.session->tick();
    world.run(2);
    check(b.session->mode() == Mode::solo && b.session->tick() > tick + 60, "B plays on");
    check(world.hub.resync_ready == 1, "B ended its resync (READY)");
}

// The state of a RESYNC does not decode: the member plays on alone from its own
// engine, in its own slot. (Before, it restored the shared visit's load as slot
// 0 alone, another member's player, and stayed marked as resyncing: its next
// join ended as a resync does, without its JOIN.)
void resync_with_a_damaged_state(bool rollback = false) {
    World world;
    world.hub.co_arrival_hold = 0.5;
    world.hub.suggested_delay = 6;
    auto& a = world.add("kim", 1);
    a.session->set_rollback(rollback);
    auto& b = world.add("lee", 2);
    b.session->set_rollback(rollback);
    a.input = press_in({{"stagis10", 20}, {"stagml11", 200}}, fake::kExitButton);
    b.input = press_in({{"stagis10", 20}, {"stagml11", 210}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }), "damaged resync: both sealed");
    world.run(3);
    const auto restores = b.engine.restores;
    const auto state = b.engine.state_;
    const auto tick = b.session->tick();
    check(b.session->own_slot() == 1, "damaged resync: B in slot 1");
    world.hub.instances[b.session->inst()].snapshot = {1, 2, 3};
    world.hub.resync(2, world.now);
    check(world.run_until(5, [&] { return b.session->mode() == Mode::solo && b.engine.present_ == 0b10; }), "damaged resync: B plays on with its own player only");
    check(b.engine.restores == restores && b.session->own_slot() == 1 && b.session->present() == 0b10 && b.session->inst() == 0,
          "damaged resync: its own engine, in slot 1, unregistered");
    check(b.session->tick() >= tick && b.engine.state_ != state && b.session->overlay(world.now).loading.empty(), "damaged resync: from where it stood");
    check(has_notice(b.session->take_notices(), "on your own"), "damaged resync: B is told");
    // The next join is a join: A goes on, B follows and becomes a member by its JOIN.
    world.hub.stamp_leave(2);
    check(world.run_until(5, [&] { return a.session->mode() == Mode::solo; }), "damaged resync: A leads alone");
    const auto exit_at = [](std::uint32_t at) {
        return [at](const fake::Client& c) -> std::uint32_t { return c.engine.stage() == "stag0101" && c.session->tick() == at ? fake::kExitButton : 0u; };
    };
    a.input = exit_at(a.session->tick() + 30);
    check(world.run_until(5, [&] { return a.session->mode() == Mode::solo && a.engine.stage() == "stag0102"; }), "damaged resync: A in stag0102");
    world.run(3);
    const auto readies = world.hub.resync_ready;
    const auto compared = world.hub.netfp_compared, mismatches = world.hub.netfp_mismatches;
    b.input = exit_at(b.session->tick() + 30);
    check(world.run_until(15, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed && b.session->inst() == a.session->inst(); }),
          "damaged resync: B joins A in stag0102");
    world.run(4);
    check(a.engine.present_ == 0b11 && b.engine.present_ == 0b11 && !b.engine.joined.empty() && b.engine.joined.back().slot == b.session->own_slot(),
          "damaged resync: by its JOIN");
    check(world.hub.resync_ready == readies && world.hub.netfp_mismatches == mismatches && world.hub.netfp_compared >= compared + 2,
          "damaged resync: equal fingerprints after it");
}

// The server took a member out while it plays (its own LEAVE comes as a
// sealed tick): it continues alone from its own state, the others' players
// go, nothing more is sealed for it (before, it removed its own player and
// waited for ticks nobody sent).
void taken_out_continues_alone() {
    World world;
    world.hub.co_arrival_hold = 3.0;
    world.hub.suggested_delay = 6;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    co_arrive(world, a, b);
    world.run(3);
    world.hub.stamp_leave(2);
    check(world.run_until(5, [&] { return b.session->mode() == Mode::solo && b.engine.present_ == 0b10; }),
          "B continues alone with its own player only (present " + std::to_string(b.engine.present_) + ")");
    const auto steps = b.steps;
    world.run(2);
    check(b.steps > steps + 100 && b.session->present() == 0b10, "B plays on");
    check(b.session->inst() == 0, "unregistered until its next barrier (a lone arrival, answered as instance 0)");
    check(a.session->mode() == Mode::solo && a.engine.present_ == 0b01, "A leads alone");
    bool notice = false;
    for (const auto& n : b.session->take_notices()) notice |= n.find("on your own") != std::string::npos;
    check(notice, "B is told");
}

// Release 0.2.7: smooth motion in a group. A sealed pass draws its picture at
// the pace's phase between the previous step and the last one (before, the
// host's accumulator, which a paced session keeps at 0: every picture of a
// group stood at the previous step); solo the host's own accumulator as
// before. Within one field, never beyond (no extrapolation).
void present_phase_sealed() {
    {
        World world;
        auto& a = world.add("kim", 1);
        a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "A plays solo");
        bool same = true;
        for (int i = 0; i < 480; ++i) {
            world.run(World::kPass);
            same = same && a.session->present_phase() == 0 && a.present == a.accumulator;
        }
        check(same, "solo: the picture takes the host's accumulator, as before");
    }
    World world;
    world.hub.co_arrival_hold = 3.0;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    a.input = press_in({{"stagis10", 20}, {"stagml11", 100}}, fake::kExitButton);
    b.input = press_in({{"stagis10", 20}, {"stagml11", 120}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }), "sealed");
    world.run(2);
    for (auto* c : {&a, &b}) {
        std::size_t passes = 0, at_step = 0, beyond = 0, moved_back = 0;
        std::array<std::size_t, 4> quarters{};
        double sum = 0, last = 0;
        int last_steps = c->steps;
        for (int i = 0; i < 2400 && c->session->mode() == Mode::sealed; ++i) { // 10 s of passes at 240 Hz
            world.run(World::kPass);
            const double alpha = c->present / kFieldSeconds;
            ++passes;
            sum += alpha;
            if (alpha < 0.001) ++at_step;
            if (alpha < 0 || alpha > 1.0) ++beyond;
            ++quarters[std::size_t(std::clamp(int(alpha * 4.0), 0, 3))];
            // (A pass without a step moves on between the two, or holds at the step when its tick is late.)
            if (c->steps == last_steps && alpha < last) ++moved_back;
            last = alpha;
            last_steps = c->steps;
            if (c->accumulator != 0) ++beyond; // (the host's own stays 0: the session runs the steps)
        }
        const std::string who = c->name + ": ";
        check(passes == 2400, who + "sealed throughout");
        check(beyond == 0, who + "every picture within the two steps, never beyond");
        check(at_step * 50 < passes, who + "almost no picture at the previous step (" + std::to_string(at_step) + " of " + std::to_string(passes) + ")");
        check(moved_back == 0, who + "a pass without a step never goes back");
        check(sum / double(passes) > 0.25 && sum / double(passes) < 0.75, who + "the pictures stand between the steps (mean " + std::to_string(sum / double(passes)) + ")");
        for (const auto q : quarters) check(q * 8 > passes, who + "the places spread over the whole field");
    }
    // A mode without steps holds the picture: B's connection drops (lost,
    // the engine stands with the overlay over it). The host's accumulator
    // runs on there; a blend over it rocked the frozen scene by one step.
    world.hub.drop(2);
    check(world.run_until(2, [&] { return b.session->mode() == Mode::lost; }), "B lost");
    const double held = b.present;
    const int b_steps = b.steps;
    bool holds = true, host_runs = false;
    double host_first = b.accumulator;
    for (int i = 0; i < 240; ++i) { // 1 s of passes
        world.run(World::kPass);
        holds = holds && b.session->mode() == Mode::lost && b.present == held;
        host_runs = host_runs || b.accumulator != host_first;
    }
    check(b.steps == b_steps, "lost: no steps");
    check(host_runs, "lost: the host's accumulator runs on");
    check(holds, "lost: the picture holds where it stood");
    check(held >= 0 && held <= kFieldSeconds, "lost: within the two steps");
    b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    check(world.run_until(5, [&] { return b.session->mode() == Mode::sealed && b.session->tick() + 4 >= a.session->tick(); }), "B resumes");
    bool within = true;
    for (int i = 0; i < 480; ++i) {
        world.run(World::kPass);
        within = within && b.present >= 0 && b.present <= kFieldSeconds;
    }
    check(within, "resumed: every picture within the two steps");
}

void pacing_and_lag() {
    World world;
    world.hub.co_arrival_hold = 3.0;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    a.input = press_in({{"stagis10", 20}, {"stagml11", 100}}, fake::kExitButton);
    b.input = press_in({{"stagis10", 20}, {"stagml11", 120}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }), "sealed");
    world.run(30);
    // Round I1a: the own instance as the relay describes it (INSTANCE_INFO).
    {
        w::InstanceInfo info;
        info.wid = 7;
        info.host = 1;
        info.area = "death_valley";
        info.members = {{1, "stag0101", 12, 1 | 8 | 16}, {2, "stag0101", 9, 1 | 2 | 16}};
        info.taken = 2;
        info.role = w::Role::host;
        world.hub.send(1, w::Type::instance_info, w::encode(info), world.now);
        world.run(0.5);
        const auto& seen = a.session->instance();
        check(seen && seen->wid == 7 && seen->members.size() == 2 && seen->members[0].level == 12 && seen->members[1].flags == 19 &&
                  a.session->instance_players() == 2,
              "INSTANCE_INFO reaches the Online menu");
    }
    {
        // An informational frame that does not decode (round 62 review: round 60's PRESENCE2 to clients on 0x8F, the
        // number NETSTAT holds since 0.1.2) is skipped; the session stays connected and sealed.
        std::vector<std::uint8_t> other(40, 0x55);
        world.hub.send(1, w::Type::netstat, other, world.now);
        world.hub.send(1, w::Type::instance_info, {0x07}, world.now);
        world.hub.send(1, w::Type::presence2_of, {0x02, 0x00}, world.now);
        world.run(0.5);
        check(a.session->mode() == Mode::sealed && a.session->net().reconnects == 0 && a.session->net().skipped_frames == 3,
              "undecodable NETSTAT / INSTANCE_INFO / PRESENCE2 frames are skipped, not a lost connection");
        world.hub.send(1, w::Type::netstat, w::encode(w::NetStat{30, 4, 3, 12, 900, 2, 1, w::NetStat::in_stream}), world.now);
        world.run(0.5);
        const auto& net = a.session->net();
        check(net.from_relay && net.rtt_ms == 30 && net.sealed == 900, "the next NETSTAT counts");
        // A PING waits here for the next pass: half the gap between passes (1/240 s here), which the network's round
        // trip leaves out (round 62 review: "Ping 34 ms" at 24 ms of network with 60 passes a second).
        check(net.pass_wait_ms > 1.5 && net.pass_wait_ms < 2.6, "the pass wait: " + std::to_string(net.pass_wait_ms));
        check(std::abs(net.network_rtt_ms() - (30 - net.pass_wait_ms)) < 1e-9, "the network's round trip");
    }
    const double ratio = a.session->audio_ratio();
    check(ratio >= 0.999 && ratio <= 1.001, "the audio ratio stays within 0.1 %");
    // Lag: the server fills B's pads when they stop (B's uplink gone, its downlink alive).
    world.hub.latency = 0.02;
    auto* conn = world.hub.members[2].conn;
    conn->inbound.clear();
    const double cut_until = world.now + 1.0;
    while (world.now < cut_until) {
        world.now += World::kPass;
        conn->inbound.clear();
        std::vector<std::uint8_t> drain;
        conn->pipe->receive(drain); // B's frames are lost
        world.hub.tick(world.now);
        for (auto& c : world.clients) c->frame(world.now, World::kPass);
    }
    check(a.session->overlay(world.now).lagging[1], "A sees B lagging (ROOM lagging after 30 filled pads)");
    check(b.session->overlay(world.now).slow_uplink, "B sees its own pads filled");
}
// Round I1a (docs/SEAMLESS.md 19): the world session over the fake hub. A
// leaves home and hosts a new instance (the toast once INSTANCE_INFO came);
// B arrives from home and is joined automatically (I1a's first row): its own
// load takes the host's story (replace) and settings, its toasts name the
// host; its STORY carries the host's owner key; *Leave instance* sends INTENT
// 3; the relay's HOME for B's slot forks B off and takes it home (a DISSOLVE
// with the own story replaced, the own settings back, the redirect's point);
// A's instance is forgotten by the relay (a WELCOME without it): A takes the
// home departure itself.
bool has_notice(std::vector<std::string> notices, const std::string& part) {
    for (const auto& n : notices)
        if (n.find(part) != std::string::npos) return true;
    return false;
}

// Round I1b, the arrival prompt (docs/SEAMLESS.md 19.7.4-19.7.5): the gate
// form holds the confirming press (the engine sees neutral pads), PLAN, and
// releases it one round trip later when OPTIONS has nothing to choose; with
// rows the overlay opens without a time limit, the cursor on the
// preselection, kept on its instance through a refresh; A sends CHOICE
// before the press and the BARRIER names the plan; B closes the gate's menu
// by the game's own cancel, no BARRIER; no OPTIONS within the wait:
// the press goes out anyway and the BARRIER has plan 0; the connection lost
// while it holds: the press is dropped and the menu closed. The
// loading-screen form: BARRIER_WAIT choice + OPTIONS, no five-second
// fallback, B *Back to the lobby* (the relay's redirect), A a new instance;
// the automatic answer of test runs.
w::Options prompt_rows() {
    w::Options o;
    o.preselected = 0;
    o.rtt = 35;
    w::OptionRow kim;
    kim.wid = 7;
    kim.host = 9;
    kim.host_name = "Kim";
    kim.host_stage = "stag0101";
    kim.players = 1;
    kim.here = 1;
    kim.taken = 1;
    kim.story_label = "Chapter 4, Hard";
    kim.ping = 41;
    w::OptionRow rin = kim;
    rin.wid = 8;
    rin.host = 10;
    rin.host_name = "Rin";
    rin.host_stage = "dng101b1";
    rin.here = 0;
    w::OptionRow mo = kim;
    mo.wid = 11;
    mo.host_name = "Mo";
    mo.state = w::RowState::full;
    mo.players = 4;
    o.rows = {kim, rin, mo};
    return o;
}

// To the lobby (stagml11) with its gate menu open.
fake::Client& at_gate(World& world, const std::string& name, std::uint32_t id, const std::function<void(SessionConfig&)>& tweak = {}) {
    auto& c = world.add(name, id, tweak);
    c.input = press_in({{"stagis10", 20}}, fake::kExitButton);
    check(world.run_until(10, [&] { return c.engine.stage() == "stagml11" && c.session->mode() == Mode::solo && c.session->hub(); }),
          name + " in its lobby");
    c.engine.gate_menu = true;
    return c;
}

// The own player presses A in the lobby for a few ticks from `tick` on.
std::function<std::uint32_t(const fake::Client&)> press_a_at(std::uint32_t tick) {
    return [tick](const fake::Client& c) -> std::uint32_t {
        return c.engine.stage() == "stagml11" && c.session->tick() >= tick && c.session->tick() < tick + 8 ? dw4::pad_button::a : 0u;
    };
}

void key(fake::Client& c, std::uint32_t button, double now) {
    c.session->prompt_input(button, now);
    c.session->prompt_input(0, now);
}

// Protocol 64. Use both actual arrival paths. Only the test relay provides rows;
// no calls to the session's internal decision or question handlers.
fake::Client& run_prompt(World& world, bool gate, bool ask = true) {
    auto o = prompt_rows();
    auto& host = o.rows[0];
    host.settings = w::OptionRow::randomizer;
    if (ask) host.settings |= w::OptionRow::ask_rules;
    host.rules = 2;
    host.options = gate ? 9u : 25u; // Light / Full, without the character's start weapon
    world.hub.prompt = o;
    world.hub.hold_choices = true;
    auto& c = at_gate(world, "lee", 2, [gate](SessionConfig& cfg) {
        cfg.protocol = 64;
        cfg.gate_form = gate;
    });
    c.input = press_a_at(c.session->tick() + 30);
    check(world.run_until(5, [&] { return c.session->prompt().has_value(); }), "run: arrival prompt");
    check(c.session->prompt()->form == (gate ? PromptForm::gate : PromptForm::loading), "run: correct arrival path");
    key(c, dw4::pad_button::a, world.now);
    check(c.session->prompt() && c.session->prompt()->in_step(), "run: opened Kim's row");
    return c;
}

// The same LOOK_OF and MEMBER_INFO drive the arrival list and the open
// player card. A change of appearance cannot move the cursor or accept a row.
void live_member_looks() {
    for (bool gate : {false, true}) {
        World world;
        auto& c = run_prompt(world, gate);
        auto& s = *c.session;
        auto row = s.prompt()->rows.front();
        const auto info = [&](std::uint8_t flags) {
            world.hub.send(2, w::Type::member_info, w::encode(w::MemberInfo{row.host, row.host_name, 5, flags}), world.now);
        };
        const auto show = [&](std::uint32_t bits) {
            world.hub.send(2, w::Type::look_of, w::encode(w::LookOf{row.host, bits}), world.now);
            world.run(.1);
        };
        const auto card = [&](bool others) { return look::card_style(s, row.host, row.host_name, others); };
        info(w::MemberInfo::friend_);
        show(0x53u);
        check(look::host_style(s, row, true) == card(true) && look::name_ink(card(true)) == 0x6EB4FFFFu &&
                  look::marks(card(true)) == 2, "the host and card show a friend's blue name, star and R");
        check(look::host_style(s, row, false) == card(false) && !look::symbol(card(false)) &&
                  (card(false) & look::randomizer) && look::name_ink(card(false)) == 0x6EB4FFFFu,
              "hiding looks keeps the friend colour and R on both screens");
        check(!look::card_style(s, row.host, "another", true), "a reused id cannot dress a different player's old card");
        row.state = w::RowState::host_away;
        check(look::host_style(s, row, true) == card(false), "a reconnecting host has no decoration");
        row.state = w::RowState::joinable;
        info(w::MemberInfo::friend_ | w::MemberInfo::party);
        show(1);
        check(look::host_style(s, row, true) == card(true) && look::name_ink(card(true)) == 0x7DE67DFFu &&
                  look::marks(card(true)) == 1, "an expired look keeps the party's green and R");
        row.relation = w::OptionRow::friends_in;
        info(0);
        show(0x14u);
        check(look::host_style(s, row, true) == card(true) && look::symbol(card(true)) == 2 &&
                  look::name_ink(card(true)) == 0x60C0A8FFu && !(card(true) & look::randomizer),
              "a friend in the instance and its world rules do not change the host's own renewed look");
        check(s.prompt() && s.prompt()->step == 0 && s.prompt()->cursor == 0 && world.hub.choices.empty(),
              "look updates leave the open prompt alone");
    }
}

void run_consent_arrival() {
    constexpr auto a = dw4::pad_button::a, b = dw4::pad_button::b, down = dw4::pad_button::down;
    for (bool gate : {false, true}) {
        for (bool travel : {false, true}) {
            World world;
            auto& c = run_prompt(world, gate);
            auto& s = *c.session;
            const auto inst = s.inst(), visit = s.visit();
            if (!travel) key(c, down, world.now);
            key(c, a, world.now);
            const auto* q = s.follow_prompt();
            check(q && q->arrival && q->travel == travel && q->wid == 7 && q->host == 9 && q->name == "Kim" &&
                      q->rules == 2 && q->options == (gate ? 9u : 25u) && q->cursor == 1, "run: ask about the selected row, default Back");
            check(!s.follow_click(true, world.now + 0.49), "run: no early click");
            s.prompt_input(a, world.now);
            world.run(0.7);
            s.prompt_input(a, world.now);
            check(s.follow_prompt() && !s.follow_prompt()->released && world.hub.choices.empty(), "run: the held A cannot agree");
            s.prompt_input(0, world.now);
            key(c, a, world.now);
            world.run(0.1);
            check(!s.follow_prompt() && s.prompt() && s.prompt()->in_step() && world.hub.choices.empty(),
                  "run: default Back goes back to the row without CHOICE");
            key(c, a, world.now);
            world.run(0.6);
            s.prompt_input(0, world.now);
            key(c, down, world.now);
            key(c, b, world.now);
            check(!s.follow_prompt() && s.prompt() && s.prompt()->in_step(), "run: B goes back even while Join is selected");
            key(c, a, world.now);
            world.run(0.6);
            check(s.follow_prompt() && s.follow_prompt()->cursor == 1 && world.hub.choices.empty(), "run: a fresh question after Back");
            if (travel) {
                s.prompt_input(0, world.now);
                key(c, down, world.now);
                check(s.follow_prompt() && s.follow_prompt()->cursor == 0, "run: Down chooses Join");
                key(c, a, world.now);
            } else {
                check(s.follow_click(true, world.now), "run: click Join");
            }
            check(!s.follow_click(true, world.now), "run: the same click cannot be repeated");
            world.run(0.2);
            check(world.hub.choices.size() == 1 && world.hub.party_ops.empty(), "run: exactly one CHOICE, no PARTY_OP");
            const auto& choice = world.hub.choices.front();
            check(choice.wid == 7 && choice.flags == w::PromptChoice::rules_accepted &&
                      choice.choice == (travel ? w::ChoiceKind::travel : w::ChoiceKind::join), "run: consent belongs to the chosen route");
            check(gate ? !world.hub.plans.empty() && choice.plan == world.hub.plans.front().plan && choice.inst == 0 && choice.visit == 0
                       : choice.plan == 0 && choice.inst == inst && choice.visit == visit, "run: only for that plan or held barrier");
            check(!s.follow_prompt() && !s.prompt(), "run: both questions cleared");
        }
        World world;
        auto& c = run_prompt(world, gate, false);
        key(c, a, world.now);
        world.run(0.1);
        check(!c.session->follow_prompt() && world.hub.choices.size() == 1 && world.hub.choices[0].flags == 0 &&
                  world.hub.choices[0].choice == w::ChoiceKind::travel, "run: already accepted on this login, no new grant");
    }
}

void run_consent_refresh() {
    enum class Change { reorder, other_host, other_run, full, unreachable, removed, no_rows, menu_closed };
    for (auto change : {Change::reorder, Change::other_host, Change::other_run, Change::full, Change::unreachable, Change::removed,
                        Change::no_rows, Change::menu_closed}) {
        World world;
        const bool gate = change != Change::no_rows;
        auto& c = run_prompt(world, gate);
        auto& s = *c.session;
        key(c, dw4::pad_button::a, world.now);
        check(s.follow_prompt() && s.follow_prompt()->travel, "run refresh: Go to Kim waits for an answer");
        const auto opened = s.follow_prompt()->shown_at;
        world.run(0.6);
        if (change == Change::menu_closed) {
            c.engine.gate_menu = false;
            world.run(0.2);
            check(!s.follow_prompt() && !s.prompt() && world.hub.choices.size() == 1 &&
                      world.hub.choices[0].choice == w::ChoiceKind::back && world.hub.choices[0].flags == 0,
                  "run refresh: closing the underlying menu withdraws the plan even inside the question");
            continue;
        }
        auto o = *world.hub.prompt;
        o.flags = w::Options::refresh;
        o.stage = "stag0101";
        if (gate) o.plan = world.hub.plans.back().plan;
        else {
            o.inst = s.inst();
            o.visit = s.visit();
        }
        switch (change) {
        case Change::reorder: std::swap(o.rows[0], o.rows[1]); break;
        case Change::other_host: ++o.rows[0].host; break;
        case Change::other_run: o.rows[0].options = 25; break;
        case Change::full:
            o.rows[0].state = w::RowState::full;
            o.rows[0].players = o.rows[0].taken = 4;
            o.rows[0].travel = w::TravelState::busy; // generally choosable, but not a full row
            break;
        case Change::unreachable: o.rows[0].travel = w::TravelState::hub; break;
        case Change::removed: o.rows.erase(o.rows.begin()); break;
        case Change::no_rows:
            o.preselected = w::Options::kNewInstance;
            o.flags |= w::Options::nothing;
            o.rows.clear();
            break;
        case Change::menu_closed: break;
        }
        world.hub.send(2, w::Type::options, w::encode(o), world.now);
        world.run(0.2);
        if (change == Change::reorder) {
            check(s.follow_prompt() && s.follow_prompt()->shown_at == opened && s.prompt() && s.prompt()->cursor == 1,
                  "run refresh: the same host and rules keep the original question");
            check(s.follow_click(true, world.now), "run refresh: moved row remains selectable");
            world.run(0.1);
            check(world.hub.choices.size() == 1 && world.hub.choices[0].wid == 7 &&
                      world.hub.choices[0].flags == w::PromptChoice::rules_accepted, "run refresh: only Kim, not the new first row");
        } else {
            check(!s.follow_prompt() && !s.follow_click(true, world.now),
                  "run refresh: stale question discarded, change " + std::to_string(int(change)));
            if (change == Change::no_rows) {
                check(!s.prompt() && world.hub.choices.size() == 1 && world.hub.choices[0].choice == w::ChoiceKind::new_instance &&
                          world.hub.choices[0].flags == 0, "run refresh: empty loading prompt resolves once without any grant");
            } else {
                check(s.prompt() && world.hub.choices.empty(), "run refresh: still at the gate without a grant");
            }
        }
    }
}

// The FOLLOW request names a party member, the separate rules question names
// the host of that member's world. /tp has a question but no follow request.
void run_consent_follow() {
    using O = w::FollowOp;
    using K = w::PartyOpKind;
    using R = w::FollowReason;
    constexpr auto state = std::uint8_t(w::FollowState::rules);
    World world;
    auto& c = at_gate(world, "lee", 2, [](SessionConfig& cfg) { cfg.protocol = 64; });
    c.engine.gate_menu = false;
    auto& s = *c.session;
    s.set_follow_popup(false); // suppress ordinary party offers, never a required rules question
    const auto receive = [&](const w::Follow& m) {
        world.hub.send(2, w::Type::follow, w::encode(m), world.now);
        world.run(0.1);
    };
    const auto& ops = world.hub.party_ops;
    const w::Follow status{O::status, 45, 10, 0, 0, state, R::none, 120, "Rin", "stag0101"};
    const w::Follow ask{O::ask, 45, 9, 7, 96, state, R::none, 0, "Kim", "stag0101", 2, 25};
    receive(ask);
    check(!s.follow_prompt() && ops.empty(), "run follow: no question for a stale request");
    receive(status);
    check(s.follow_request() && s.follow_request()->cancellable() && s.follow_line().find("Randomizer") != std::string::npos,
          "run follow: the request is waiting for consent");
    auto bad = ask;
    bad.options |= 256; // a private starting weapon is not a world option
    receive(bad);
    bad = ask;
    bad.visit = 0;
    receive(bad);
    check(s.connected() && !s.follow_prompt() && ops.empty(), "run follow: invalid rules or missing question id ignored");
    receive(ask);
    const auto* q = s.follow_prompt();
    check(q && !q->arrival && q->request == 45 && q->id == 96 && q->host == 9 && q->wid == 7 &&
              q->name == "Kim" && q->options == 25 && q->rules == 2 && q->cursor == 1, "run follow: host, rules and Back");
    const auto shown = q->shown_at;
    check(!s.follow_click(true, world.now), "run follow: first click guarded");
    world.run(0.6);
    s.prompt_input(0, world.now);
    key(c, dw4::pad_button::down, world.now);
    receive(ask);
    check(s.follow_prompt() && s.follow_prompt()->shown_at == shown && s.follow_prompt()->cursor == 0,
          "run follow: the relay's repeated question does not reset the clock or selection");
    key(c, dw4::pad_button::b, world.now);
    world.run(0.1);
    check(!s.follow_prompt() && ops.size() == 1 && ops.back().second == w::PartyOp{K::rules_no, 96, ""} &&
              c.engine.homes == 0, "run follow: B replies No to the question, not to the request");
    receive(ask);
    check(!s.follow_prompt() && ops.size() == 1, "an ASK in flight after No does not reopen the popup");
    receive({O::end, 45, 10, 0, 0, 0, R::stayed, 0, "Rin", "stag0101"});
    check(!s.follow_request() && !Session::follow_end_text(R::stayed, "Rin", false).empty(), "run follow: stayed, no request left");

    auto next = status;
    auto second = ask;
    next.id = second.id = 46;
    second.visit = 97;
    receive(next);
    receive(second);
    receive({O::end, 45, 10, 0, 0, 0, R::stayed, 0, "Rin", "stag0101"});
    receive(ask);
    check(s.follow_prompt() && s.follow_prompt()->id == 97, "run follow: stale END and ASK cannot replace the later question");
    world.run(0.6);
    check(s.follow_click(true, world.now), "run follow: accept the later question");
    world.run(0.1);
    check(ops.size() == 2 && ops.back().second == w::PartyOp{K::rules_yes, 97, ""} && c.engine.homes == 0,
          "run follow: a Yes does not leave the lobby before the relay's DEPART");
    receive({O::end, 46, 10, 0, 0, 0, R::moved_on, 0, "Rin", "stag0101"});

    next.id = second.id = 47;
    second.visit = 98;
    receive(next);
    receive(second);
    world.run(0.6);
    receive({O::end, 47, 10, 0, 0, 0, R::timed_out, 0, "Rin", "stag0101"});
    check(!s.follow_prompt() && !s.follow_click(true, world.now) && ops.size() == 2,
          "run follow: a matching END dismisses the pending question without answering");

    const w::Follow tp{O::ask, 0, 9, 8, 201, state, R::none, 0, "Kim", "stag0101", 2, 9};
    receive(tp);
    check(!s.follow_request() && s.follow_prompt() && s.follow_prompt()->options == 9 && s.follow_prompt()->id == 201,
          "run tp: a Light question without a party request");
    world.run(0.6);
    auto changed = tp;
    changed.inst = 12;
    changed.visit = 202;
    receive(changed);
    check(s.follow_prompt() && s.follow_prompt()->id == 202 && s.follow_prompt()->cursor == 1 && !s.follow_click(true, world.now),
          "run tp: a new target gets a fresh guard and defaults to Back");
    world.run(0.6);
    s.prompt_input(0, world.now);
    key(c, dw4::pad_button::right, world.now);
    key(c, dw4::pad_button::a, world.now);
    world.run(0.1);
    check(ops.size() == 3 && ops.back().second == w::PartyOp{K::rules_yes, 202, ""} && c.engine.homes == 0 &&
              world.hub.choices.empty(), "run tp: answer only the new question, no local teleport or gate choice");

    changed.visit = 203;
    receive(changed);
    world.hub.drop(2);
    world.run(0.3);
    s.attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    world.run(0.6);
    check(s.connected() && !s.follow_prompt() && !s.follow_click(true, world.now) && ops.size() == 3,
          "run tp: an old popup cannot consent on a new connection");
}

void prompt_gate_form() {
    {
        // Nothing to choose: the press goes out one round trip later; the BARRIER names the plan.
        World world;
        world.hub.co_arrival_hold = 0.2;
        auto& a = at_gate(world, "lee", 2);
        const auto t = a.session->tick() + 30;
        a.input = press_a_at(t);
        check(world.run_until(5, [&] { return !world.hub.plans.empty(); }), "PLAN sent at the press");
        check(world.hub.plans[0].stage == "stag0101" && world.hub.plans[0].purpose == w::PlanPurpose::gate && world.hub.plans[0].plan != 0,
              "PLAN names the gate's destination");
        check(world.run_until(5, [&] { return a.engine.gate_confirms == 1; }), "the held press confirmed the menu");
        check(world.run_until(5, [&] { return a.engine.stage() == "stag0101"; }), "departed");
        check(world.hub.barrier_plans.size() == 1 && world.hub.barrier_plans[0] == world.hub.plans[0].plan, "the BARRIER names the plan");
        check(!a.session->prompt(), "no overlay");
    }
    {
        // Rows: the overlay opens and waits for the player; the game sees neutral pads (the menu stays open).
        World world;
        world.hub.co_arrival_hold = 0.2;
        world.hub.prompt = prompt_rows();
        auto& a = at_gate(world, "lee", 2);
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(5, [&] { return a.session->prompt().has_value(); }), "the gate form opened");
        {
            const auto& p = *a.session->prompt();
            check(p.form == PromptForm::gate && p.rows.size() == 3 && p.cursor == 0 && p.rtt_ms == 35 && p.stage == "stag0101",
                  "rows in the relay's order, the cursor on the preselection");
        }
        world.run(20.0); // (no time limit)
        check(a.session->prompt() && a.engine.gate_menu && a.engine.gate_confirms == 0 && a.session->holding_press(), "it waits for the player");
        check(world.hub.barrier_plans.empty(), "nothing left");
        // Decision 40 through a refresh (round I1b's second review): Kim's player left the arrival stage, so the relay preselects
        // New instance; the cursor the player never moved follows it (a quick A never makes him a guest of a stranger elsewhere).
        auto gone = prompt_rows();
        gone.rows[0].here = 0;
        gone.plan = world.hub.plans.back().plan;
        gone.flags = w::Options::refresh;
        gone.preselected = w::Options::kNewInstance;
        gone.stage = "stag0101";
        world.hub.send(2, w::Type::options, w::encode(gone), world.now);
        world.run(0.2);
        check(a.session->prompt() && a.session->prompt()->new_instance() && !a.session->prompt()->moved,
              "an unmoved cursor takes the refresh's preselection (New instance)");
        // The player moves up to Kim's row himself: a refresh with Rin's row first keeps the cursor he moved on Kim's.
        key(a, dw4::pad_button::up, world.now);
        key(a, dw4::pad_button::up, world.now);
        key(a, dw4::pad_button::up, world.now);
        check(a.session->prompt()->cursor == 0 && a.session->prompt()->moved, "moved to Kim's row");
        auto refresh = prompt_rows();
        std::swap(refresh.rows[0], refresh.rows[1]);
        refresh.plan = world.hub.plans.back().plan;
        refresh.flags = w::Options::refresh;
        refresh.preselected = w::Options::kNewInstance;
        refresh.stage = "stag0101";
        world.hub.send(2, w::Type::options, w::encode(refresh), world.now);
        world.run(0.2);
        check(a.session->prompt() && a.session->prompt()->cursor == 1 && a.session->prompt()->rows[1].wid == 7, "the moved cursor stays on Kim's row");
        // Down: Mo's full row, where A does nothing; down to New instance, right: Friends; up twice to Kim's row, A.
        key(a, dw4::pad_button::down, world.now);
        key(a, dw4::pad_button::a, world.now);
        check(a.session->prompt() && a.session->prompt()->cursor == 2 && world.hub.choices.empty(), "a greyed row is not choosable");
        key(a, dw4::pad_button::down, world.now);
        key(a, dw4::pad_button::right, world.now);
        check(a.session->prompt()->new_instance() && a.session->prompt()->visibility == w::Visibility::friends, "New instance, Friends");
        key(a, dw4::pad_button::up, world.now);
        key(a, dw4::pad_button::up, world.now);
        world.run(0.1);
        // (JT4: A opens the row's second step, *Go to Kim* preselected; down: *Enter at*, the walk-in.)
        key(a, dw4::pad_button::a, world.now);
        check(a.session->prompt() && a.session->prompt()->in_step() && world.hub.choices.empty(), "A: Kim's second step, nothing sent");
        key(a, dw4::pad_button::down, world.now);
        key(a, dw4::pad_button::a, world.now);
        world.run(0.1);
        check(world.hub.choices.size() == 1 && world.hub.choices[0].choice == w::ChoiceKind::join && world.hub.choices[0].wid == 7 &&
                  world.hub.choices[0].plan == refresh.plan,
              "Enter at: CHOICE join Kim's instance for the plan");
        check(world.run_until(5, [&] { return a.engine.gate_confirms == 1; }), "then the held press");
        check(world.run_until(5, [&] { return !world.hub.barrier_plans.empty(); }), "the departure's BARRIER");
        check(world.hub.barrier_plans[0] == refresh.plan, "the BARRIER names the plan");
    }
    {
        // An unmoved cursor follows a refresh's preselection back to a row (the row regained players at the arrival stage), and
        // the notice line stays only while no row of the instance it names can be chosen (round I1b's second review).
        World world;
        auto first = prompt_rows();
        first.rows[0].here = 0;
        first.preselected = w::Options::kNewInstance;
        world.hub.prompt = first;
        auto& a = at_gate(world, "lee", 2);
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(5, [&] { return a.session->prompt().has_value(); }), "the gate form opened");
        check(a.session->prompt()->new_instance(), "New instance preselected");
        const auto plan = world.hub.plans.back().plan;
        auto back = prompt_rows();
        back.plan = plan;
        back.flags = w::Options::refresh;
        back.stage = "stag0101";
        world.hub.send(2, w::Type::options, w::encode(back), world.now);
        world.run(0.2);
        check(a.session->prompt()->cursor == 0 && a.session->prompt()->rows[0].wid == 7, "the unmoved cursor on the refresh's preselection");
        // Kim's instance full now (a refresh naming it), then a refresh without a line while it is still full, then one where it
        // has a seat again.
        auto full = prompt_rows();
        full.plan = plan;
        full.flags = w::Options::refresh;
        full.stage = "stag0101";
        full.rows[0].state = w::RowState::full;
        full.preselected = 1;
        full.notice = 1;
        full.notice_name = "Kim";
        world.hub.send(2, w::Type::options, w::encode(full), world.now);
        world.run(0.2);
        check(a.session->prompt()->notice == "Kim's instance is full now.", "the notice line");
        full.notice = 0;
        full.notice_name.clear();
        world.hub.send(2, w::Type::options, w::encode(full), world.now);
        world.run(0.2);
        check(a.session->prompt()->notice == "Kim's instance is full now.", "kept while Kim's row is greyed");
        world.hub.send(2, w::Type::options, w::encode(back), world.now);
        world.run(0.2);
        check(a.session->prompt()->notice.empty(), "gone once Kim's row can be chosen again");
    }
    {
        // B: the game's own cancel closes the menu; no BARRIER, nothing loaded.
        World world;
        world.hub.prompt = prompt_rows();
        auto& a = at_gate(world, "lee", 2);
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(5, [&] { return a.session->prompt().has_value(); }), "the gate form opened");
        key(a, dw4::pad_button::b, world.now);
        world.run(2.0);
        check(a.engine.gate_cancels == 1 && a.engine.gate_confirms == 0 && a.engine.stage() == "stagml11" && !a.session->prompt() &&
                  !a.session->holding_press() && world.hub.barrier_plans.empty(),
              "B leaves the player standing at the gate");
        check(!world.hub.choices.empty() && world.hub.choices.back().choice == w::ChoiceKind::back, "the relay is told (its plan closes)");
    }
    {
        // PLAN's throttle: B, then the gate again within the second: the second PLAN waits until a second after the
        // first, and the wait counts from it (the press is not released early).
        World world;
        world.hub.prompt = prompt_rows();
        auto& a = at_gate(world, "lee", 2);
        const auto t = a.session->tick() + 30;
        a.input = press_a_at(t);
        check(world.run_until(5, [&] { return a.session->prompt().has_value(); }), "the gate form opened");
        const double first_plan = world.now;
        key(a, dw4::pad_button::b, world.now);
        world.run(0.2);
        check(a.engine.gate_cancels == 1, "B closed the menu");
        a.engine.gate_menu = true; // (the player stands on the mat again: the menu opens again)
        a.input = press_a_at(a.session->tick() + 2);
        world.run(0.3);
        check(world.hub.plans.size() == 1 && a.session->holding_press() && a.engine.gate_confirms == 0, "the second press waits for the throttle");
        check(world.run_until(3, [&] { return world.hub.plans.size() == 2; }), "the second PLAN");
        check(world.now - first_plan >= 0.95, "a second after the first");
        check(world.run_until(3, [&] { return a.session->prompt().has_value(); }), "its prompt");
        check(a.engine.gate_confirms == 0, "the press still held");
    }
    {
        // W2b: the relay drops the PLAN: the press goes out after the wait; the BARRIER has no plan.
        World world;
        world.hub.co_arrival_hold = 0.2;
        world.hub.drop_plans = true;
        auto& a = at_gate(world, "lee", 2);
        const auto t = a.session->tick() + 30;
        a.input = press_a_at(t);
        check(world.run_until(5, [&] { return !world.hub.plans.empty(); }), "PLAN sent at the press");
        const double pressed_at = world.now;
        check(world.run_until(5, [&] { return a.engine.gate_confirms == 1; }), "the press went out anyway");
        check(world.now - pressed_at >= 0.95 && world.now - pressed_at < 1.3, "after about a second");
        check(world.run_until(5, [&] { return !world.hub.barrier_plans.empty(); }) && world.hub.barrier_plans[0] == 0, "BARRIER plan 0");
        check(!world.hub.choices.empty() && world.hub.choices[0].choice == w::ChoiceKind::back && world.hub.choices[0].plan == world.hub.plans[0].plan,
              "the timed-out plan withdrawn (CHOICE back)");
    }
    {
        // The menu closes otherwise while the overlay is open: the overlay closes and the plan is withdrawn (CHOICE back), so the
        // relay sends no more refreshes for it (round I1b's review).
        World world;
        world.hub.prompt = prompt_rows();
        auto& a = at_gate(world, "lee", 2);
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(5, [&] { return a.session->prompt().has_value(); }), "the gate form opened");
        a.engine.gate_menu = false;
        world.run(0.2);
        check(!a.session->prompt() && !a.session->holding_press() && a.engine.gate_confirms == 0, "closed with the menu");
        check(world.hub.choices.size() == 1 && world.hub.choices[0].choice == w::ChoiceKind::back && world.hub.choices[0].plan == world.hub.plans[0].plan,
              "the plan withdrawn");
    }
    {
        // The connection lost while the overlay is open: closed, the press dropped, the menu closed, the notice.
        World world;
        world.hub.prompt = prompt_rows();
        auto& a = at_gate(world, "lee", 2);
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(5, [&] { return a.session->prompt().has_value(); }), "the gate form opened");
        world.hub.drop(2);
        world.run(1.0);
        check(!a.session->prompt() && a.engine.gate_cancels == 1 && a.engine.gate_confirms == 0 && a.engine.stage() == "stagml11",
              "closed, the menu cancelled");
        check(has_notice(a.session->take_notices(), "Connection lost. Try the gate again in a moment."), "the notice");
    }
    {
        // DW4_ONLINE_AUTOCHOICE=first: the first choosable row, without a person.
        World world;
        world.hub.co_arrival_hold = 0.2;
        auto rows = prompt_rows();
        rows.rows[0].state = w::RowState::story_not_here;
        rows.preselected = w::Options::kNewInstance;
        world.hub.prompt = rows;
        auto& a = at_gate(world, "lee", 2, [](SessionConfig& c) { c.auto_choice = AutoChoice::first; });
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(5, [&] { return !world.hub.choices.empty(); }), "answered");
        check(world.hub.choices[0].choice == w::ChoiceKind::join && world.hub.choices[0].wid == 8, "the first choosable row (Rin's)");
        check(world.run_until(5, [&] { return a.engine.gate_confirms == 1; }), "and the press");
    }
    for (const bool any : {true, false}) {
        // Protocol 55, DW4_ONLINE_AUTOCHOICE=travel: CHOICE 4 travel for the first row whose travel is choosable (Kim's row
        // says "other quest", Rin's "busy": waits); none: as first (a join).
        World world;
        world.hub.co_arrival_hold = 0.2;
        auto rows = prompt_rows();
        rows.rows[0].travel = w::TravelState::other_quest;
        rows.rows[1].travel = any ? w::TravelState::busy : w::TravelState::hub;
        rows.rows[2].travel = w::TravelState::too_long;
        world.hub.prompt = rows;
        auto& a = at_gate(world, "lee", 2, [](SessionConfig& c) { c.auto_choice = AutoChoice::travel; });
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(5, [&] { return !world.hub.choices.empty(); }), "travel: answered");
        check(any ? world.hub.choices[0].choice == w::ChoiceKind::travel && world.hub.choices[0].wid == 8
                  : world.hub.choices[0].choice == w::ChoiceKind::join && world.hub.choices[0].wid == 7,
              any ? "travel: CHOICE travel to Rin's row (the first whose travel is choosable)" : "travel: no row to travel to, a join (as first)");
        check(world.run_until(5, [&] { return a.engine.gate_confirms == 1; }), "travel: and the press");
    }
    for (const bool any : {true, false}) {
        // TR3, DW4_ONLINE_AUTOCHOICE=enter: the first row whose travel is choosable, answered through the second step's
        // keys (A on the row, Down, A): CHOICE 1 join (*Enter at*) for that row, not CHOICE travel; none: as first.
        World world;
        world.hub.co_arrival_hold = 0.2;
        auto rows = prompt_rows();
        rows.rows[0].travel = w::TravelState::other_quest;
        rows.rows[1].travel = any ? w::TravelState::now : w::TravelState::hub;
        rows.rows[2].travel = w::TravelState::too_long;
        world.hub.prompt = rows;
        auto& a = at_gate(world, "lee", 2, [](SessionConfig& c) { c.auto_choice = AutoChoice::enter; });
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(5, [&] { return !world.hub.choices.empty(); }), "enter: answered");
        check(world.hub.choices.size() == 1 && world.hub.choices[0].choice == w::ChoiceKind::join && world.hub.choices[0].wid == (any ? 8u : 7u),
              any ? "enter: CHOICE join for Rin's row (the first whose travel is choosable), through its second step"
                  : "enter: no row to travel to, a join (as first)");
        check(!a.session->prompt(), "enter: the prompt closed");
        check(world.run_until(5, [&] { return a.engine.gate_confirms == 1; }), "enter: and the press");
    }
}

void prompt_loading_form() {
    {
        // The gate form off: the relay holds the barrier for the prompt, the five-second rule waits; B: back to the lobby.
        World world;
        world.hub.co_arrival_hold = 0.2;
        world.hub.prompt = prompt_rows();
        auto& a = at_gate(world, "lee", 2, [](SessionConfig& c) { c.gate_form = false; });
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(5, [&] { return a.session->prompt().has_value(); }), "the loading-screen form opened");
        check(world.hub.plans.empty() && world.hub.barrier_plans.size() == 1 && world.hub.barrier_plans[0] == 0, "no PLAN, BARRIER plan 0");
        check(a.session->prompt()->form == PromptForm::loading && a.session->mode() == Mode::parked, "parked, on its loading screen");
        world.run(12.0);
        check(a.session->prompt() && a.session->mode() == Mode::parked, "no five-second fallback while it prompts");
        key(a, dw4::pad_button::b, world.now);
        check(world.hub.choices.empty(), "(sent, on its way)");
        world.run(0.1);
        check(world.hub.choices.size() == 1 && world.hub.choices[0].choice == w::ChoiceKind::back && world.hub.choices[0].plan == 0,
              "CHOICE back at the held barrier");
        check(world.run_until(5, [&] { return a.engine.stage() == "stagml11" && a.session->mode() == Mode::solo; }), "back in the lobby");
        check(world.hub.choices[0].back_point == 1 && a.engine.redirected_point && *a.engine.redirected_point == 1,
              "next to the gate (the census's point, stagML11 point 1)");
    }
    {
        // A departure the census names no point for: B leaves the point to the relay (stagML11 point 3).
        World world;
        world.hub.co_arrival_hold = 0.2;
        world.hub.prompt = prompt_rows();
        auto& a = at_gate(world, "lee", 2, [](SessionConfig& c) {
            c.gate_form = false;
            c.auto_choice = AutoChoice::back;
        });
        a.engine.gate_back_point = -1;
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(8, [&] { return !world.hub.choices.empty(); }), "B at the held barrier");
        check(world.hub.choices[0].choice == w::ChoiceKind::back && world.hub.choices[0].back_point == 0xFF, "no back point named");
        check(world.run_until(5, [&] { return a.engine.stage() == "stagml11" && a.session->mode() == Mode::solo; }), "back in the lobby");
        check(a.engine.redirected_point && *a.engine.redirected_point == 3, "at the relay's default (stagML11 point 3)");
    }
    {
        // A on New instance at a held barrier: CHOICE new; the relay's NEW.
        World world;
        world.hub.co_arrival_hold = 0.2;
        world.hub.prompt = prompt_rows();
        auto& a = at_gate(world, "lee", 2, [](SessionConfig& c) {
            c.gate_form = false;
            c.auto_choice = AutoChoice::new_instance;
        });
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(8, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "a new instance");
        check(world.hub.choices.size() == 1 && world.hub.choices[0].choice == w::ChoiceKind::new_instance && world.hub.choices[0].plan == 0,
              "CHOICE new at the held barrier");
    }
    {
        // "Joining <host>..." only for a row with players at the arrival stage (19.5.3): Rin's row (nobody here) starts the stage as
        // a guest, Kim's (here 1) joins.
        for (const bool kim : {false, true}) {
            World world;
            world.hub.co_arrival_hold = 0.2;
            world.hub.prompt = prompt_rows();
            auto& a = at_gate(world, "lee", 2, [](SessionConfig& c) { c.gate_form = false; });
            a.input = press_a_at(a.session->tick() + 30);
            check(world.run_until(5, [&] { return a.session->prompt().has_value(); }), "the loading-screen form opened");
            if (!kim) key(a, dw4::pad_button::down, world.now);
            key(a, dw4::pad_button::a, world.now);
            key(a, dw4::pad_button::down, world.now); // (JT4: *Enter at*, the walk-in)
            key(a, dw4::pad_button::a, world.now);
            const auto loading = a.session->overlay(world.now).loading;
            check(kim ? loading == "Joining Kim..." : loading.find("Joining") == std::string::npos,
                  kim ? "Kim's row: Joining Kim..." : "Rin's row (nobody here): no Joining line");
        }
    }
    {
        // The connection lost at the held barrier closes the prompt (the relay forgot the hold).
        World world;
        world.hub.co_arrival_hold = 0.2;
        world.hub.prompt = prompt_rows();
        auto& a = at_gate(world, "lee", 2, [](SessionConfig& c) { c.gate_form = false; });
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(5, [&] { return a.session->prompt().has_value(); }), "the loading-screen form opened");
        world.hub.drop(2);
        world.run(0.5);
        check(!a.session->prompt(), "closed at the loss");
    }
}

// Round 026's JT4 (join design 1.3, 1.5): the prompt's second step. A on an
// instance row opens *Go to <host>* (the travel, preselected) and *Enter at
// <arrival place>* (the walk-in) in the same window; B goes back to the list;
// a *Story not here yet* row opens by its travel with *Go to* only; a full
// row never opens; a refresh keeps the step on its row with the row's new
// travel words (a *Go to* that can no longer be chosen moves the cursor to
// *Enter at*) and closes it when the row goes. The loading screen's boss
// question after a travel ("Kim is in a boss fight. A: Wait  B: Enter at
// ..."): A waits without a time limit and the question stays for B; B enters
// where the player walked in; the relay's answers read "You entered at ..."
// and "Kim was busy; you entered at ...". A walk-in's question names A and B
// too.
void prompt_travel_step() {
    {
        // The words of the travel's states and which rows open.
        const std::pair<w::TravelState, std::string> words[] = {
            {w::TravelState::now, ""},
            {w::TravelState::boss_fight, "boss fight: waits"},
            {w::TravelState::reconnecting, "reconnecting: waits"},
            {w::TravelState::busy, "busy: waits"},
            {w::TravelState::other_quest, "other quest"},
            {w::TravelState::too_long, "too far to catch up"},
            {w::TravelState::hub, "saving"}};
        for (const auto& [state, word] : words) check(travel_word(state) == word, "travel word " + std::to_string(int(state)) + ": \"" + word + "\"");
        // (3.7: a host on a dungeon's later floor is on no quest, and a friend a quest keeps apart opens nothing.)
        w::OptionRow host;
        host.travel = w::TravelState::other_quest;
        for (const auto& [stage, word] : {std::pair<std::string, std::string>{"dng101b2", "on a later floor"}, {"dng206f3", "on a later floor"},
                                          {"dngq1b2e", "on a later floor"}, {"dng101b1", "other quest"}, {"dngq6b01", "other quest"},
                                          {"stag0401", "other quest"}, {"", "other quest"}}) {
            host.host_stage = stage;
            check(std::string(travel_word(host)) == word, "the host in " + stage + ": " + word);
        }
        host.host_stage = "dngq1b2e";
        host.state = w::RowState::other_quest;
        check(std::string(travel_word(host)) == "other quest" && !row_openable(host), "kept apart by a quest: the row never opens");
        w::OptionRow r;
        r.state = w::RowState::story_not_here;
        check(row_openable(r), "Story not here yet, travel now: opens");
        r.travel = w::TravelState::hub;
        check(!row_openable(r), "Story not here yet, travel saving: greyed");
        r.state = w::RowState::joinable;
        check(row_openable(r), "joinable, travel saving: opens (Enter at)");
        r.state = w::RowState::full;
        r.travel = w::TravelState::now;
        check(!row_openable(r), "full: never");
        r.state = w::RowState::host_away;
        r.travel = w::TravelState::reconnecting;
        check(row_openable(r), "host reconnecting, travel waits: opens (Go to only)");
    }
    {
        // The gate form: the step, B back, Story not here yet, a full row, refreshes, then *Go to*: CHOICE travel.
        World world;
        world.hub.co_arrival_hold = 0.2;
        auto rows = prompt_rows();
        rows.rows[1].state = w::RowState::story_not_here;
        world.hub.prompt = rows;
        auto& a = at_gate(world, "lee", 2);
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(5, [&] { return a.session->prompt().has_value(); }), "step: the gate form opened");
        const auto p = [&]() -> const PromptView& { return *a.session->prompt(); };
        key(a, dw4::pad_button::a, world.now);
        check(p().in_step() && p().step == 0 && p().cursor == 0 && p().step_cursor == 0, "step: A on Kim's row opens its step, Go to preselected");
        check(p().step_header == "Kim's instance - Kim is in stag0101" && p().go_to == "Go to Kim" && p().go_to_choosable &&
                  p().enter_at == "Enter at stag0101",
              "step: \"Kim's instance - Kim is in ...\", \"Go to Kim\", \"Enter at ...\"");
        key(a, dw4::pad_button::down, world.now);
        check(p().step_cursor == 1 && p().step_moved, "step: down to Enter at");
        key(a, dw4::pad_button::up, world.now);
        check(p().step_cursor == 0, "step: up to Go to");
        key(a, dw4::pad_button::b, world.now);
        world.run(0.2);
        check(a.session->prompt() && !p().in_step() && p().cursor == 0 && world.hub.choices.empty() && a.session->holding_press() &&
                  a.engine.gate_confirms == 0,
              "step: B back to the list (the cursor on Kim's row, nothing sent, the press still held)");
        key(a, dw4::pad_button::down, world.now);
        key(a, dw4::pad_button::a, world.now);
        check(p().in_step() && p().step == 1 && p().go_to == "Go to Rin" && p().enter_at.empty() && p().step_cursor == 0,
              "step: Rin's Story not here yet row opens by its travel: Go to only");
        key(a, dw4::pad_button::down, world.now);
        check(p().step_cursor == 0, "step: no Enter at to move to");
        key(a, dw4::pad_button::b, world.now);
        key(a, dw4::pad_button::down, world.now);
        key(a, dw4::pad_button::a, world.now);
        check(!p().in_step() && p().cursor == 2 && world.hub.choices.empty(), "step: Mo's full row does not open");
        key(a, dw4::pad_button::up, world.now);
        key(a, dw4::pad_button::up, world.now);
        key(a, dw4::pad_button::a, world.now);
        check(p().in_step() && p().step == 0, "step: Kim's step again");
        const auto refresh = [&](w::Options o) {
            o.plan = world.hub.plans.back().plan;
            o.flags = w::Options::refresh;
            o.stage = "stag0101";
            world.hub.send(2, w::Type::options, w::encode(o), world.now);
            world.run(0.2);
        };
        auto boss = rows;
        boss.rows[0].travel = w::TravelState::boss_fight;
        refresh(boss);
        check(p().in_step() && p().step == 0 && p().go_to == "Go to Kim (boss fight: waits)" && p().go_to_choosable && p().step_cursor == 0,
              "step: a refresh keeps the step: \"Go to Kim (boss fight: waits)\", choosable");
        auto saving = rows;
        saving.rows[0].travel = w::TravelState::hub;
        refresh(saving);
        check(p().in_step() && p().go_to == "Go to Kim (saving)" && !p().go_to_choosable && p().step_cursor == 1,
              "step: \"Go to Kim (saving)\" greyed, the cursor on Enter at");
        key(a, dw4::pad_button::up, world.now);
        check(p().step_cursor == 1, "step: the cursor never rests on the greyed Go to");
        refresh(rows);
        check(p().in_step() && p().go_to_choosable && p().step_cursor == 0, "step: Go to possible again: preselected again");
        auto without = rows;
        without.rows.erase(without.rows.begin());
        refresh(without);
        check(!p().in_step() && p().rows.size() == 2, "step: Kim's row gone: back to the list");
        refresh(rows);
        while (p().cursor != 0) key(a, dw4::pad_button::up, world.now);
        key(a, dw4::pad_button::a, world.now);
        key(a, dw4::pad_button::a, world.now);
        world.run(0.1);
        check(world.hub.choices.size() == 1 && world.hub.choices[0].choice == w::ChoiceKind::travel && world.hub.choices[0].wid == 7 &&
                  world.hub.choices[0].plan == world.hub.plans.back().plan,
              "step: Go to: CHOICE travel to Kim's instance for the plan");
        check(world.run_until(5, [&] { return a.engine.gate_confirms == 1; }), "step: then the held press");
    }
    // The loading-screen form: a travel's (and a walk-in's) boss question and the relay's answers.
    struct Case {
        const char* name;
        bool travel, boss;
        w::Notice notice;
        std::string line, waiting, after_b, told;
    };
    for (const Case& k :
         {Case{"travel, boss: B", true, true, w::Notice::went_alone, "Kim is in a boss fight. A: Wait  B: Enter at stag0101",
               "Kim is in a boss fight. Waiting.  B: Enter at stag0101", "Entering at stag0101...", "You entered at stag0101."},
          Case{"travel, busy", true, false, w::Notice::hold_expired, "", "", "", "Kim was busy; you entered at stag0101."},
          Case{"walk-in, boss: B", false, true, w::Notice::went_alone, "Kim fights a boss. A: Wait  B: Go alone",
               "Kim fights a boss. Waiting for the fight to end.  B: Go alone", "Going alone...", "You went alone."},
          Case{"walk-in, busy", false, false, w::Notice::hold_expired, "", "", "", "The scene did not end in time; you play this stage on your own."}}) {
        const std::string name = std::string("boss question, ") + k.name + ": ";
        World world;
        world.hub.co_arrival_hold = 0.2;
        world.hub.prompt = prompt_rows();
        world.hub.hold_choices = true;
        auto& a = at_gate(world, "lee", 2, [](SessionConfig& c) { c.gate_form = false; });
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(5, [&] { return a.session->prompt().has_value(); }), name + "the loading-screen form opened");
        key(a, dw4::pad_button::a, world.now);
        if (!k.travel) key(a, dw4::pad_button::down, world.now);
        key(a, dw4::pad_button::a, world.now);
        world.run(0.2);
        check(world.hub.choices.size() == 1 && world.hub.choices[0].choice == (k.travel ? w::ChoiceKind::travel : w::ChoiceKind::join),
              name + (k.travel ? "CHOICE travel" : "CHOICE join"));
        check(a.session->overlay(world.now).loading == "Joining Kim...", name + "\"Joining Kim...\"");
        auto& m = world.hub.members[2];
        if (k.boss) {
            world.hub.send(2, w::Type::barrier_wait,
                           w::encode(w::BarrierWait{m.parked->inst, w::WaitReason::boss_lock, 0, {"Kim"}, w::BarrierWait::choice_needed}), world.now);
            world.run(0.2);
            check(a.session->boss_choice() && a.session->overlay(world.now).boss_choice && a.session->overlay(world.now).loading == k.line,
                  name + "\"" + k.line + "\"");
            world.run(12.0);
            check(a.session->mode() == Mode::parked && a.session->boss_choice(), name + "no five-second fallback while it asks");
            key(a, dw4::pad_button::a, world.now);
            world.run(0.2);
            check(world.hub.boss_choices.size() == 1 && world.hub.boss_choices[0].choice == w::Choice::wait, name + "A: BARRIER_CHOICE wait");
            check(a.session->boss_choice() && a.session->overlay(world.now).loading == k.waiting, name + "\"" + k.waiting + "\"");
            world.run(12.0);
            key(a, dw4::pad_button::a, world.now);
            world.run(0.2);
            check(a.session->mode() == Mode::parked && world.hub.boss_choices.size() == 1, name + "it waits on (no fallback, a second A sends nothing)");
            key(a, dw4::pad_button::b, world.now);
            world.run(0.2);
            check(world.hub.boss_choices.size() == 2 && world.hub.boss_choices[1].choice == w::Choice::alone && !a.session->boss_choice() &&
                      a.session->overlay(world.now).loading == k.after_b,
                  name + "B: BARRIER_CHOICE alone, \"" + k.after_b + "\"");
        }
        (void)a.session->take_notices();
        world.hub.next_notice = k.notice;
        world.hub.next_names = {"Kim"};
        world.hub.prompt_held.erase(2);
        world.hub.decide(m, world.now);
        check(world.run_until(5, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), name + "plays stag0101");
        check(has_notice(a.session->take_notices(), k.told), name + "told \"" + k.told + "\"");
    }
}

// JT4 with the fake hub (join design 1.5 / 1.7, the notes' open point): a
// travel into another stage. Kim plays stag0102; Lee takes the lobby's gate
// to stag0101 and chooses *Go to Kim*: the relay joins him into Kim's
// instance with spawn 0 while his BARRIER_OK keeps stag0101 (his own
// fallback load); his engine loads stag0101, restores Kim's stag0102 and
// both play it sealed (equal net fingerprints), no notice names a fallback,
// and the two go on together through the next exit.
void travel_other_stage() {
    World world;
    world.hub.co_arrival_hold = 0.2;
    world.hub.suggested_delay = 4;
    auto& a = world.add("kim", 1);
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}, {"stag0101", 40}}, fake::kExitButton);
    check(world.run_until(15, [&] { return a.engine.stage() == "stag0102" && a.session->mode() == Mode::solo; }), "travel: Kim plays stag0102 solo");
    world.run(3);
    auto rows = prompt_rows();
    rows.rows.resize(1);
    rows.rows[0].host_stage = "stag0102";
    rows.rows[0].here = 0;
    world.hub.prompt = rows;
    world.hub.travel_to[7] = a.session->inst();
    auto& b = at_gate(world, "lee", 2);
    b.input = press_a_at(b.session->tick() + 30);
    check(world.run_until(5, [&] { return b.session->prompt().has_value(); }), "travel: Lee's gate form opened");
    key(b, dw4::pad_button::a, world.now);
    check(b.session->prompt()->in_step() && b.session->prompt()->step_header == "Kim's instance - Kim is in stag0102" &&
              b.session->prompt()->enter_at == "Enter at stag0101",
          "travel: \"Kim's instance - Kim is in stag0102\", \"Enter at stag0101\"");
    key(b, dw4::pad_button::a, world.now);
    world.run(0.1);
    check(world.hub.choices.size() == 1 && world.hub.choices[0].choice == w::ChoiceKind::travel, "travel: CHOICE travel");
    check(world.run_until(30, [&] { return b.session->mode() == Mode::sealed && a.session->mode() == Mode::sealed; }), "travel: both sealed");
    world.run(1);
    print_log(world.hub);
    check(b.engine.stage() == "stag0102" && b.engine.restores >= 1 && b.session->inst() == a.session->inst(),
          "travel: Lee's engine restored Kim's stag0102 over its own stag0101 load, in Kim's instance");
    std::optional<fake::Engine::Joined> ja, jb;
    for (const auto& x : a.engine.joined)
        if (x.slot == 1) ja = x;
    for (const auto& x : b.engine.joined)
        if (x.slot == 1) jb = x;
    if (ja && jb) std::printf("  travel: JOIN stamped at %u, spawn %d / %d, applied at frame %llu (Kim) / %llu (Lee)\n", world.hub.last_join_tick, ja->spawn,
                             jb->spawn, (unsigned long long)ja->frame, (unsigned long long)jb->frame);
    check(ja && jb && ja->spawn == 0 && jb->spawn == 0 && ja->frame == jb->frame, "travel: the JOIN's spawn 0 (next to Kim), applied in the same step");
    check(a.session->present() == 0b11 && b.session->present() == 0b11 && b.session->own_slot() == 1, "travel: both present, Lee in slot 1");
    const auto notices = b.session->take_notices();
    check(!has_notice(notices, "on your own") && !has_notice(notices, "entered at") && !has_notice(notices, "went alone") &&
              !has_notice(notices, "did not answer"),
          "travel: no fallback notice for Lee");
    const auto compared = world.hub.netfp_compared;
    world.run(5);
    check(world.hub.netfp_mismatches == 0 && world.hub.netfp_compared > compared, "travel: equal net fingerprints after the JOIN");
    const auto tick = a.session->tick();
    a.input = [tick](const fake::Client& c) -> std::uint32_t {
        return c.engine.stage() == "stag0102" && c.session->tick() >= tick + 20 && c.session->tick() < tick + 28 ? fake::kExitButton : 0u;
    };
    check(world.run_until(20, [&] {
        return a.engine.stage() == "dng101b1" && b.engine.stage() == "dng101b1" && a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed;
    }), "travel: both go on to dng101b1 together, sealed");
    const auto compared2 = world.hub.netfp_compared;
    world.run(3);
    check(world.hub.netfp_mismatches == 0 && world.hub.netfp_compared > compared2 && b.session->inst() == a.session->inst(),
          "travel: one instance there, equal net fingerprints");
}

void world_session() {
    World world;
    world.hub.co_arrival_hold = 3.0;
    world.hub.suggested_delay = 6;
    w::Settings host_settings{1, 1, 0, 1, {4242, 2, 9}};
    world.hub.shape_ok = [&](std::uint32_t member, w::BarrierOk& ok) {
        if (ok.decision == w::Decision::dissolve) {
            ok.owner = member;
            ok.story_mode = w::StoryMode::replace;
            if (member == 2) {
                ok.redirect_stage = "stagml11";
                ok.redirect_point = 3;
            }
            return;
        }
        ok.wid = 7;
        ok.host = 1;
        ok.owner = 1;
        ok.settings = host_settings;
        ok.arrival = member == 1 ? w::Arrival::new_instance : w::Arrival::auto_join;
        if (member != 1) ok.story_mode = w::StoryMode::replace;
    };
    auto& a = world.add("kim", 1);
    a.input = press_in({{"stagis10", 20}, {"stagml11", 100}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "A leaves home");
    check(a.session->in_instance() && a.session->wid() == 7 && a.session->is_host(), "A hosts instance 7");
    w::InstanceInfo info;
    info.wid = 7;
    info.host = 1;
    info.area = "death_valley";
    info.members = {{1, "stag0101", 5, 1 | 8 | 16}};
    info.taken = 1;
    world.hub.send(1, w::Type::instance_info, w::encode(info), world.now);
    world.run(0.3);
    check(has_notice(a.session->take_notices(), "New instance (Public).  {MENU} Online menu"), "A's toast: a new instance");
    auto& b = world.add("lee", 2);
    b.input = press_in({{"stagis10", 20}, {"stagml11", 100}}, fake::kExitButton);
    check(world.run_until(30, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }), "B joined A");
    check(b.session->wid() == 7 && b.session->host() == 1 && !b.session->is_host() && b.engine.story_replaces >= 1 && b.engine.host_settings &&
              *b.engine.host_settings == host_settings,
          "B's own load took the host's story (replace) and settings");
    info.members = {{1, "stag0101", 5, 1 | 8 | 16}, {2, "stag0101", 3, 1 | 16}};
    info.taken = 2;
    info.role = w::Role::guest;
    world.hub.send(2, w::Type::member_info, w::encode(w::MemberInfo{1, "kim", 5, w::MemberInfo::own_instance}), world.now);
    world.hub.send(2, w::Type::instance_info, w::encode(info), world.now);
    world.run(0.3);
    const auto b_notices = b.session->take_notices();
    check(has_notice(b_notices, "You joined kim's instance. kim is in stag0101.  Leave: {MENU} Online menu") &&
              has_notice(b_notices, "You're a guest in kim's story. Your level, items and Digimon stay yours."),
          "B's toasts name the host and where he is");
    // (Round I1b's integration review: the JOIN's toast names the stage group
    // once INSTANCE_INFO has B in it, "You joined kim.", not the old one's or
    // none's "You joined the group".)
    check(has_notice(b_notices, "You joined kim."), "B's JOIN toast names the stage group from INSTANCE_INFO");
    // B's STORY goes to the host's keeper (the host's owner key).
    const auto stories = world.hub.stories;
    b.engine.story.flags[19] = 1;
    check(world.run_until(5, [&] { return world.hub.stories > stories; }) && world.hub.last_story_owner == 1, "B's STORY carries the host's key");
    // *Leave instance*: INTENT 3.
    check(b.session->leave_instance(), "B may leave");
    world.run(0.3);
    check(world.hub.leave_intents == 1, "the relay got INTENT leave");
    // The relay's HOME for B's slot (19.6.5): B forks off, goes home on its own
    // story and settings; A plays on alone in the instance.
    {
        auto& inst = world.hub.instances[a.session->inst()];
        w::Event home{w::EventKind::home};
        home.mask = std::uint8_t(1u << b.session->own_slot());
        home.reason = std::uint8_t(w::HomeReason::leave);
        inst.events[inst.next_seal + 12].push_back(home);
    }
    check(world.run_until(20, [&] { return b.engine.stage() == "stagml11" && b.session->mode() == Mode::solo && b.session->wid() == 0; }),
          "B is home");
    check(b.engine.homes == 1 && b.engine.own_settings_set_back && b.engine.redirected_point == 3 && b.engine.story_replaces >= 2,
          "the home departure, the own settings back, the redirect, the own story replaced");
    {
        const auto home_notices = b.session->take_notices();
        std::string all;
        for (const auto& n : home_notices) all += " [" + n + "]";
        check(has_notice(home_notices, "Back on your own story."), "B's toast at home:" + all);
    }
    check(a.engine.stage() == "stag0101" && a.session->present() == std::uint8_t(1u << a.session->own_slot()) && a.session->in_instance(),
          "A plays on alone in its instance");
    // The relay forgets A's instance (it restarted or ended it while A was
    // away): the WELCOME of A's reconnect names none, A goes home by itself.
    world.hub.wid_forgotten.insert(1);
    world.hub.drop(1);
    world.run(1.0);
    check(a.session->wants_transport(), "A reconnects");
    a.session->attach(world.hub.connect(1, "kim"), world.now, "t-kim-2");
    check(world.run_until(20, [&] { return a.engine.stage() == "stagml11" && a.session->mode() == Mode::solo && !a.session->going_home(); }),
          "A took the home departure itself");
    check(a.engine.homes == 1 && !a.session->in_instance(), "one local departure, home");
    const auto a_notices = a.session->take_notices();
    check(has_notice(a_notices, "The instance has ended."), "A is told the instance ended");
}

int value(const std::map<std::int32_t, std::uint8_t>& values, std::int32_t key) {
    const auto it = values.find(key);
    return it == values.end() ? 0 : int(it->second);
}

// Round I1a's review: B (member `id`) alone; its departure from home is an
// automatic join into host 9's instance 7 as a guest (the replace brings the
// host's story: flag 19, key 4); every barrier into a hub stage is a DISSOLVE
// with B's own story (the hub's room story: flag 20, key 1) by the replace.
// `level`: the level cap of its BARRIER_OKs, for a player of `own_level`.
fake::Client& guest_of_nine(World& world, std::uint32_t id = 2, const std::function<void(SessionConfig&)>& tweak = {},
                            const dw4::engine::GuestLevel& level = {}, int own_level = 3, w::Settings settings = {}) {
    dw4::engine::RoomStory host;
    host.flags[19] = 1;
    host.folder[4] = 1;
    host.revision = 40;
    world.hub.room_story = {};
    world.hub.room_story.flags[20] = 1;
    world.hub.room_story.folder[1] = 1;
    world.hub.room_story.revision = 3;
    world.hub.shape_ok = [host, level, settings](std::uint32_t member, w::BarrierOk& ok) {
        if (ok.decision == w::Decision::dissolve) {
            ok.owner = member;
            ok.story_mode = w::StoryMode::replace;
            return;
        }
        ok.guest_level = level;
        ok.settings = settings;
        ok.wid = 7;
        ok.host = 9;
        ok.owner = 9;
        ok.box = 1;
        ok.arrival = w::Arrival::guest_new;
        ok.story_mode = w::StoryMode::replace;
        ok.story = dw4::engine::story::encode_story(host);
        ok.story_revision = host.revision;
    };
    auto& b = world.add("lee", id, tweak);
    b.engine.own_level = own_level;
    b.input = press_in({{"stagis10", 20}, {"stagml11", 100}}, fake::kExitButton);
    check(world.run_until(20, [&] { return b.engine.stage() == "stag0101" && b.session->mode() == Mode::solo; }), "B in the field");
    check(b.session->wid() == 7 && b.session->host() == 9 && !b.session->is_host() && !b.session->holds_own_story() &&
              b.session->visit_owner() == std::make_pair(std::uint32_t(9), std::uint8_t(1)),
          "B is a guest in 9's instance");
    check(value(b.engine.story.flags, 19) == 1 && value(b.engine.story.flags, 20) == 0 && value(b.engine.story.folder, 4) == 1,
          "B's engine holds the host's story");
    world.run(0.5);
    return b;
}

// Round I1a's review (blocker): a server restart while a guest plays in a
// field of someone else's instance. A restarted relay numbers its members
// from 1 again, so the guest may get its host's former id (9): a STORY with
// the old owner key would then name the guest's own story, and the relay
// would write the host's values into it. No STORY goes while the engine holds
// the host's story; the local way home's DISSOLVE replaces it with the own,
// and from home the STORY carries the new own key.
void restart_story_key(std::uint32_t new_id) {
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.suggested_delay = 6;
    auto& b = guest_of_nine(world);
    // The field's progress on the host's story, made while the connection drops (the host's keeper never sees it).
    b.engine.story.flags[393] = 1;
    world.hub.drop(2);
    world.run(1.0);
    check(b.session->wants_transport(), "B reconnects");
    const auto seen = world.hub.story_frames.size();
    b.session->attach(world.hub.connect(new_id, "lee"), world.now, "t-lee-2");
    check(world.run_until(25, [&] { return b.engine.stage() == "stagml11" && b.session->mode() == Mode::solo && !b.session->going_home(); }),
          "B took the local way home");
    for (std::size_t i = seen; i < world.hub.story_frames.size(); ++i) {
        const auto& f = world.hub.story_frames[i];
        const bool foreign = std::find(f.delta.flags.begin(), f.delta.flags.end(), 19) != f.delta.flags.end() ||
                             std::find(f.delta.flags.begin(), f.delta.flags.end(), 393) != f.delta.flags.end() ||
                             std::find(f.delta.folder.begin(), f.delta.folder.end(), 4) != f.delta.folder.end();
        check(!foreign, "a STORY after the restart carried the host's values (owner " + std::to_string(f.owner) + ")");
    }
    check(!world.hub.room_story.flags[19] && !world.hub.room_story.flags[393] && !world.hub.room_story.folder[4],
          "B's own keeper got none of the host's values");
    check(b.session->wid() == 0 && b.session->holds_own_story() && b.session->visit_owner() == std::make_pair(new_id, std::uint8_t(1)),
          "home on the new own key");
    check(value(b.engine.story.flags, 19) == 0 && value(b.engine.story.flags, 393) == 0 && value(b.engine.story.flags, 20) == 1 &&
              value(b.engine.story.folder, 1) == 1 && value(b.engine.story.folder, 4) == 0,
          "B's lobby engine holds its own story (the DISSOLVE's replace)");
    check(has_notice(b.session->take_notices(), "The server restarted. Back on your own story."), "B is told");
    // Lobby progress goes up under the new own key.
    const auto before = world.hub.story_frames.size();
    b.engine.story.flags[22] = 1;
    check(world.run_until(5, [&] { return world.hub.story_frames.size() > before; }) && world.hub.story_frames.back().owner == new_id,
          "the lobby's STORY carries the new own key");
    check(world.run_until(5, [&] { return world.hub.room_story.flags[22] == 1; }), "and reaches the own keeper");
}

// Round I1a's integration (W24): an ordered server stop sends CLOSE stopping.
// The server comes back on the same address, so the session reconnects as
// after a lost link (before: closed for good, the guest stayed in the field
// on the host's story); the new process's WELCOME without the wid starts the
// local way home (19.6.10).
void close_stopping_reconnects() {
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.suggested_delay = 6;
    auto& b = guest_of_nine(world);
    world.hub.send(2, w::Type::close, w::encode(w::Close{w::CloseReason::stopping, ""}), world.now);
    world.run(0.5);
    world.hub.drop(2);
    world.run(1.0);
    check(!b.session->closed(), "B's session is not closed by CLOSE stopping");
    check(b.session->wants_transport(), "B reconnects after CLOSE stopping");
    b.session->attach(world.hub.connect(5, "lee"), world.now, "t-lee-2");
    check(world.run_until(25, [&] { return b.engine.stage() == "stagml11" && b.session->mode() == Mode::solo && !b.session->going_home(); }),
          "B took the local way home after the restart");
    check(b.session->wid() == 0 && b.session->holds_own_story() && b.session->visit_owner() == std::make_pair(std::uint32_t(5), std::uint8_t(1)),
          "home on the new own key");
    check(value(b.engine.story.flags, 19) == 0 && value(b.engine.story.flags, 20) == 1 && value(b.engine.story.folder, 4) == 0,
          "B's lobby engine holds its own story");
    check(has_notice(b.session->take_notices(), "The server restarted. Back on your own story."), "B is told");
}

// Release 0.2.6: the chat in the world session (presentation only): a line
// becomes CHAT_SEND, CHAT lines and the answers go into the log ring, a line
// with no answer says "Not sent." after 5 s, the client's own refusals send
// nothing, WORLD_NOTICE toasts are log lines too, an undecodable CHAT is
// skipped, a waiting line goes again with its req after a reconnect.
std::size_t chat_count(const Session& s, const std::string& text) {
    std::size_t n = 0;
    for (const auto& line : s.chat_log().lines())
        if (chat::display(line) == text) ++n;
    return n;
}
void chat_session() {
    {
        World isolated;
        auto& user = guest_of_nine(isolated, 2, [](SessionConfig& config) { config.test_account = true; });
        check(user.session->chat_enter("/help", isolated.now), "test accounts can request their command list");
        isolated.run(0.2);
        check(isolated.hub.chat_sends.size() == 1 && isolated.hub.chat_sends[0].second.text == "/help" &&
                  chat_count(*user.session, chat::kGestureHelp) == 0,
              "only the server supplies test account help");
    }
    World world;
    auto& b = guest_of_nine(world);
    auto& s = *b.session;
    using S = w::ChatSendChannel;
    const auto answer = [&](std::uint32_t req, w::ChatResultCode code, std::uint32_t seconds = 0, std::string name = {}) {
        world.hub.send(2, w::Type::chat_result, w::encode(w::ChatResult{req, code, seconds, std::move(name)}), world.now);
    };
    check(s.chat_context().in_instance && !s.chat_context().home && s.chat_label("") == "stag0101" && s.chat_label("/w kim ") == "To kim",
          "the room of the instance's stage, the labels");
    // A room line: CHAT_SEND say, the echo and CHAT_RESULT done; no "Not sent." later.
    check(s.chat_enter("  hello   room ", world.now), "Enter sends");
    world.run(0.2);
    check(world.hub.chat_sends.size() == 1 && world.hub.chat_sends[0].first == 2 && world.hub.chat_sends[0].second.channel == S::say &&
              world.hub.chat_sends[0].second.text == "hello room" && world.hub.chat_sends[0].second.target.empty(),
          "CHAT_SEND say with the cleaned line");
    const auto req0 = world.hub.chat_sends[0].second.req;
    world.hub.send(2, w::Type::look_of, w::encode(w::LookOf{2, 0x153}), world.now);
    world.hub.send(2, w::Type::look_of, w::encode(w::LookOf{1, 0x3D3}), world.now);
    world.hub.send(2, w::Type::entrance_of, w::encode(w::EntranceOf{2}), world.now);
    world.hub.send(2, w::Type::chat, w::encode(w::Chat{w::ChatChannel::room, w::Chat::own, 2, "lee", "", "hello room"}), world.now);
    world.hub.send(2, w::Type::look_of, {1, 2, 3}, world.now);
    world.hub.send(2, w::Type::entrance_of, {1}, world.now);
    answer(req0, w::ChatResultCode::done);
    world.run(6.0);
    check(chat_count(s, "lee: hello room") == 1 && chat_count(s, chat::kNotSent) == 0, "the echo in the log, answered");
    using dw4::game::GestureAccess;
    check(s.gesture_access() == GestureAccess::booster && s.own_style() == 0x153 && s.style(1) == 0xD3,
          "look bits are private and a malformed style is harmless");
    check(s.take_entrances() == std::vector<std::uint32_t>{2} && s.take_entrances().empty(), "an entrance is consumed once");
    constexpr auto wings = 0x7C01u; // Wings, Arc, Storm Wake, Thunder Gate and R
    constexpr auto staff = look::staff_extras | look::extras;
    world.hub.send(2, w::Type::look_of, w::encode(w::LookOf{1, wings | look::self_flags | 0xFFFF0000u}), world.now);
    world.hub.send(2, w::Type::look_of, w::encode(w::LookOf{2, wings | staff}), world.now);
    world.hub.send(2, w::Type::chat, w::encode(w::Chat{w::ChatChannel::room, w::Chat::own, 2, "lee", "", "welcome"}), world.now);
    world.run(.2);
    check(s.gesture_access() == GestureAccess::staff && s.own_style() == (wings | staff) && s.style(1) == wings,
          "both members show the extended look, only the local member has private grants");
    world.hub.send(2, w::Type::look_of, w::encode(w::LookOf{2, staff}), world.now);
    world.hub.send(2, w::Type::entrance_of, w::encode(w::EntranceOf{2}), world.now);
    world.run(.2);
    check(s.gesture_access() == GestureAccess::staff && !look::marks(s.own_style()) && s.take_entrances().empty(),
          "No look hides even arrivals while the staff gesture grant remains active");
    world.hub.send(2, w::Type::look_of, w::encode(w::LookOf{2, 1}), world.now);
    world.run(.2);
    check(s.gesture_access() == GestureAccess::online && s.own_style() == 1, "an expired look keeps the mode mark");
    check(std::any_of(s.chat_log().lines().begin(), s.chat_log().lines().end(),
                      [=](const auto& line) { return line.text == "welcome" && line.style == wings; }),
          "chat remembers the extended public look without its grants");
    bool preserved = false;
    for (const auto& line : s.chat_log().lines())
        if (line.text == "hello room" && line.style == 0x53) preserved = true;
    check(preserved, "a change leaves the old chat line alone");
    // A whisper nobody can get: "kim is not available.".
    check(s.chat_enter("/w Kim psst", world.now), "a whisper");
    world.run(0.2);
    check(world.hub.chat_sends.size() == 2 && world.hub.chat_sends[1].second == w::ChatSend{world.hub.chat_sends[1].second.req, S::whisper, "kim", "psst"} &&
              world.hub.chat_sends[1].second.req != req0,
          "CHAT_SEND whisper to kim with a new req");
    answer(world.hub.chat_sends[1].second.req, w::ChatResultCode::not_available, 0, "kim");
    world.run(0.2);
    check(chat_count(s, "kim is not available.") == 1, "not available");
    // No answer in 5 s: "Not sent." once; a late answer changes nothing.
    check(s.chat_enter("/i team", world.now), "an instance line");
    world.run(0.2);
    check(world.hub.chat_sends.size() == 3 && world.hub.chat_sends[2].second.channel == S::instance && world.hub.chat_sends[2].second.text == "team",
          "CHAT_SEND instance");
    world.run(4.0);
    check(chat_count(s, chat::kNotSent) == 0, "not yet after 4 s");
    world.run(1.5);
    check(chat_count(s, chat::kNotSent) == 1, "Not sent. after 5 s");
    answer(world.hub.chat_sends[2].second.req, w::ChatResultCode::not_here);
    world.run(0.2);
    check(chat_count(s, chat::kNotSent) == 1 && chat_count(s, chat::kNotInInstance) == 0, "a late answer is dropped");
    // A whisper from Ann, the reply, Tab's names.
    world.hub.send(2, w::Type::chat, w::encode(w::Chat{w::ChatChannel::whisper_from, w::Chat::friend_, 4, "Ann", "", "psst back"}), world.now);
    world.run(0.2);
    check(chat_count(s, "From Ann: psst back") == 1 && s.chat_context().last_whisperer == "Ann", "a whisper arrives");
    check(s.chat_tab("/w a") == "/w Ann " && s.chat_tab("/w Ann ") == "/w Ann ", "Tab completes a name the chat introduced");
    s.chat_tab_reset();
    s.chat_enter("/r ok", world.now);
    world.run(0.2);
    check(world.hub.chat_sends.size() == 4 && world.hub.chat_sends[3].second.channel == S::whisper && world.hub.chat_sends[3].second.target == "ann" &&
              world.hub.chat_sends[3].second.text == "ok",
          "/r whispers to Ann");
    answer(world.hub.chat_sends[3].second.req, w::ChatResultCode::done);
    // Tab without a command: the channel (the room, Instance, the whisper partner Ann).
    check(s.chat_tab("") == "" && s.chat_channel().channel == chat::Channel::instance, "Tab: Instance");
    s.chat_tab("");
    check(s.chat_channel() == chat::Current{chat::Channel::whisper, "ann"} && s.chat_label("") == "To ann", "Tab: To ann");
    s.chat_tab("");
    check(s.chat_channel() == chat::Current{}, "Tab: the room again");
    // The client's own refusals send nothing.
    check(s.chat_enter("/p hi", world.now) && s.chat_enter("5 \xE2\x82\xAC", world.now) && !s.chat_enter("   ", world.now), "local lines");
    world.run(0.2);
    check(world.hub.chat_sends.size() == 4 && chat_count(s, chat::kNotInParty) == 1 && chat_count(s, chat::kCharacters) == 1,
          "a party line and an undrawable character send nothing");
    // A mute's answer; a WORLD_NOTICE toast in the log too.
    s.chat_enter("still here", world.now);
    world.run(0.2);
    check(world.hub.chat_sends.size() == 5, "the muted line goes out");
    answer(world.hub.chat_sends[4].second.req, w::ChatResultCode::muted, 2520);
    world.hub.send(2, w::Type::world_notice, w::encode(w::WorldNotice{w::NoticeKind::joined, 4, "Ann", 0, ""}), world.now);
    world.run(0.2);
    check(chat_count(s, "You're muted for 42 more minutes.") == 1, "muted");
    check(has_notice(s.take_notices(), "Ann joined.") && chat_count(s, "Ann joined.") == 1, "the toast and its log line");
    // An undecodable CHAT (channel 10) is skipped; the connection stays.
    {
        auto bad = w::encode(w::Chat{w::ChatChannel::notice, 0, 0, "", "", "x"});
        bad[0] = 10;
        world.hub.send(2, w::Type::chat, bad, world.now);
        world.hub.send(2, w::Type::chat, w::encode(w::Chat{w::ChatChannel::notice, 0, 0, "", "", "Restart at 18:00."}), world.now);
        world.run(0.3);
        check(s.connected() && !s.closed() && chat_count(s, "Notice: Restart at 18:00.") == 1, "an undecodable CHAT is skipped, the next one shows");
    }
    // A line waiting for its answer goes again with its req after a reconnect.
    s.chat_enter("/help", world.now);
    check(chat_count(s, chat::kGestureHelp) == 1, "regular accounts retain local gesture help");
    world.run(0.1);
    check(world.hub.chat_sends.size() == 6 && world.hub.chat_sends[5].second.channel == S::command && world.hub.chat_sends[5].second.text == "/help",
          "a command line");
    const auto help = world.hub.chat_sends[5].second;
    world.hub.drop(2);
    world.run(1.0);
    check(s.wants_transport(), "B reconnects");
    s.attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    check(world.run_until(3, [&] { return world.hub.chat_sends.size() == 7; }), "the line goes again after the reconnect");
    check(world.hub.chat_sends[6].second == help, "with the same req");
    world.hub.send(2, w::Type::chat, w::encode(w::Chat{w::ChatChannel::system, 0, 0, "", "", "Unknown command. Type /help."}), world.now);
    answer(help.req, w::ChatResultCode::done);
    world.run(6.0);
    check(chat_count(s, chat::kNotSent) == 1 && chat_count(s, "Unknown command. Type /help.") == 1, "answered once, no second Not sent.");
    // Offline: "Not sent." at once, nothing queued.
    world.hub.drop(2);
    world.run(0.3);
    s.chat_enter("anyone?", world.now);
    check(chat_count(s, chat::kNotSent) == 2 && world.hub.chat_sends.size() == 7, "offline: Not sent.");
    // Addendum G: /g goes to Global (the line's channel stays); a Global line
    // shows with its mark; [chat] global off drops arriving Global lines and
    // refuses /g here, nothing sent.
    world.run(1.0);
    check(s.wants_transport(), "B reconnects for the Global lines");
    s.attach(world.hub.connect(2, "lee"), world.now, "t-lee-3");
    check(world.run_until(3, [&] { return s.connected(); }), "B is back");
    const auto before = s.chat_channel();
    check(s.chat_submit("/g Anyone selling a Gold Floppy?", world.now) == chat::Action::send && s.chat_channel() == before, "/g sends");
    world.run(0.2);
    check(world.hub.chat_sends.size() == 8 && world.hub.chat_sends[7].second.channel == S::global &&
              world.hub.chat_sends[7].second.text == "Anyone selling a Gold Floppy?",
          "CHAT_SEND global");
    answer(world.hub.chat_sends[7].second.req, w::ChatResultCode::too_fast, 9);
    world.hub.send(2, w::Type::chat, w::encode(w::Chat{w::ChatChannel::global, 0, 6, "kim", "", "WTB Gold Floppy"}), world.now);
    world.run(0.2);
    check(chat_count(s, "You can write in Global chat again in 9 seconds.") == 1 && chat_count(s, "(G) kim: WTB Gold Floppy") == 1,
          "Global's wait and a Global line");
    s.set_chat_global(false);
    check(s.chat_submit("/g hi", world.now) == chat::Action::local && chat_count(s, chat::kGlobalOff) == 1, "off: /g refused here");
    world.hub.send(2, w::Type::chat, w::encode(w::Chat{w::ChatChannel::global, 0, 6, "kim", "", "still selling"}), world.now);
    world.run(0.2);
    check(world.hub.chat_sends.size() == 8 && chat_count(s, "(G) kim: still selling") == 0 && s.connected(),
          "off: nothing sent, the Global line dropped");
    s.set_chat_global(true);
    // CH4: the channel buttons and Y (the place, Instance when B's
    // INSTANCE_INFO is back after the reconnect, the whisper partner ann),
    // the card's Whisper, Block (a command line; the line's channel stays)
    // and Report (REPORT reason 5 with no shared instance).
    {
        const auto list = s.chat_channels();
        check(list.size() == (s.chat_context().in_instance ? 3u : 2u) && list.front() == chat::Current{} &&
                  list.back() == chat::Current{chat::Channel::whisper, "ann"},
              "the channel buttons: the place, (Instance,) To ann");
        s.chat_set_channel(chat::Current{});
        s.chat_cycle();
        check(s.chat_channel() == list[1], "Y: the next button");
        s.chat_whisper("Kim");
        check(s.chat_channel() == chat::Current{chat::Channel::whisper, "kim"} && s.chat_label("") == "To kim" &&
                  s.chat_context().whisper_partner == "Kim",
              "Whisper: the line whispers to kim");
        s.chat_whisper("no way");
        check(s.chat_channel().whisper_to == "kim", "Whisper ignores a name the relay never has");
        const std::size_t sends = world.hub.chat_sends.size();
        check(s.chat_block("Kim", world.now) == chat::Action::send && s.chat_channel().whisper_to == "kim", "Block sends, the channel stays");
        world.run(0.2);
        check(world.hub.chat_sends.size() == sends + 1 && world.hub.chat_sends.back().second.channel == S::command &&
                  world.hub.chat_sends.back().second.text == "/block kim",
              "Block: CHAT_SEND command /block kim");
        answer(world.hub.chat_sends.back().second.req, w::ChatResultCode::done);
        const std::size_t reports = world.hub.reports.size();
        check(s.chat_report(6) && !s.chat_report(s.member_id()), "Report: another member only");
        world.run(0.2);
        check(world.hub.reports.size() == reports + 1 && world.hub.reports.back().second.member == 6 &&
                  world.hub.reports.back().second.reason == w::ReportReason::chat && world.hub.reports.back().second.wid == 0,
              "REPORT member 6, reason 5, no shared instance");
        s.chat_set_channel(chat::Current{});
    }
}

// Release 0.2.6, the chat design's C4 (3: chat is presentation only): two
// members sealed in one instance play the same pads twice, once with chat
// lines both ways while they play (CHAT_SEND, the echo to both, CHAT_RESULT)
// and once without. Every pass's ticks and net fingerprints are the same in
// both runs, and the two machines agree at every tick (CH4S / CH4N play the
// same on real clients in a solo instance).
void chat_keeps_ticks() {
    using Trace = std::vector<std::array<std::uint64_t, 4>>; // per pass: a's tick and fingerprint, b's
    const auto play = [](bool chat, std::size_t& lines) {
        World world;
        auto& a = world.add("a", 1);
        auto& b = world.add("b", 2);
        co_arrive(world, a, b);
        // (Pads by the tick alone: the same in both runs.)
        a.input = [](const fake::Client& c) { return (c.session->tick() / 7) % 3 == 0 ? dw4::pad_button::a : 0u; };
        b.input = [](const fake::Client& c) { return (c.session->tick() / 5) % 4 == 1 ? dw4::pad_button::b : 0u; };
        Trace trace;
        std::map<std::uint64_t, std::uint64_t> fa, fb;
        std::size_t answered = 0;
        for (int pass = 0; pass < int(12.0 / World::kPass); ++pass) {
            if (chat && pass % 90 == 0) {
                check(a.session->chat_enter("a line " + std::to_string(pass), world.now), "a's Enter sends");
                check(b.session->chat_enter("/i b line " + std::to_string(pass), world.now), "b's Enter sends");
            }
            // The relay's part: every line echoed to both, then answered.
            for (; answered < world.hub.chat_sends.size(); ++answered) {
                const auto& [member, send] = world.hub.chat_sends[answered];
                const auto channel = send.channel == w::ChatSendChannel::instance ? w::ChatChannel::instance : w::ChatChannel::room;
                for (const std::uint32_t to : {1u, 2u})
                    world.hub.send(to, w::Type::chat,
                                   w::encode(w::Chat{channel, std::uint8_t(to == member ? w::Chat::own : 0), member, member == 1 ? "a" : "b", "",
                                                     send.text}),
                                   world.now);
                world.hub.send(member, w::Type::chat_result, w::encode(w::ChatResult{send.req, w::ChatResultCode::done, 0, {}}), world.now);
            }
            world.run(World::kPass);
            trace.push_back({a.session->tick(), a.engine.net_fingerprint(), b.session->tick(), b.engine.net_fingerprint()});
            fa[a.session->tick()] = a.engine.net_fingerprint();
            fb[b.session->tick()] = b.engine.net_fingerprint();
        }
        check(a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed, "both still sealed");
        std::size_t common = 0;
        for (const auto& [tick, fp] : fa)
            if (const auto it = fb.find(tick); it != fb.end()) {
                ++common;
                check(it->second == fp, "a and b agree at tick " + std::to_string(tick));
            }
        check(common > 500, "a and b share ticks (" + std::to_string(common) + ")");
        lines = world.hub.chat_sends.size();
        for (const auto* c : {&a, &b})
            check(chat_count(*c->session, chat::kNotSent) == 0, "every line answered");
        return trace;
    };
    std::size_t with = 0, without = 0;
    const Trace chatting = play(true, with);
    const Trace quiet = play(false, without);
    check(with >= 20 && without == 0, "lines in one run only (" + std::to_string(with) + ")");
    check(chatting.size() == quiet.size() && chatting.back()[0] > 600, "the same passes, ticks played");
    for (std::size_t i = 0; i < chatting.size(); ++i)
        check(chatting[i] == quiet[i], "pass " + std::to_string(i) + ": the same ticks and fingerprints with and without chat (tick " +
                                           std::to_string(chatting[i][0]) + ")");
}

// Round I1a's integration (W6, W7b): HOME for a member that leads its stage
// group alone comes through JOIN_REQ home; the relay seals only J (HOME,
// LEAD_FROM J + 1) and the member leads alone again after it. That one sealed
// tick never filled the pacer's playout buffer (two waiting ticks), so the
// member froze at J for good (W6: b in dng101b1 after a's gate disc).
// Release 0.2.6's small party (the chat design 6, SEAMLESS.md 6.3): the
// session keeps the relay's whole PARTY_STATE (also the connect's empty one,
// replaced at every state), shows one invite at a time for its seconds,
// answers it with PARTY_OP, sends leave, promote and remove, opens /p and the
// Party channel in a party; MEMBER_INFO's relation 2 is the green tag's flag.
void party_session() {
    World world;
    world.hub.party_at_connect = true;
    auto& b = guest_of_nine(world);
    auto& s = *b.session;
    using K = w::PartyOpKind;
    using R = w::PartyRow;
    const auto state = [&](const w::PartyState& st) {
        world.hub.send(2, w::Type::party_state, w::encode(st), world.now);
        world.run(0.2);
    };
    const auto system = [&](const char* text) {
        world.hub.send(2, w::Type::chat, w::encode(w::Chat{w::ChatChannel::system, 0, 0, "", "", text}), world.now);
        world.run(0.2);
    };
    const auto last_op = [&] { return world.hub.party_ops.empty() ? w::PartyOp{} : world.hub.party_ops.back().second; };
    check(!s.in_party() && s.party() == w::PartyState{} && !s.party_invite(world.now) && !s.party_leave(),
          "the connect's empty state: no party, no invite, nothing to leave");
    // A cached HTTP role or a staff tag never grants practice access.
    const auto grant = [&](std::uint32_t id, std::uint8_t flags) {
        world.hub.send(2, w::Type::member_info, w::encode(w::MemberInfo{id, "", 0, flags}), world.now);
        world.run(0.2);
    };
    check(!s.can_inspect_enemy(), "inspection closed until the relay grants it");
    grant(9, w::MemberInfo::enemy_stats);
    grant(s.member_id(), w::MemberInfo::staff);
    check(!s.can_inspect_enemy(), "a peer flag and moderator tag cannot open enemy stats");
    grant(s.member_id(), w::MemberInfo::enemy_stats);
    check(s.can_inspect_enemy(), "own permission opens enemy stats");
    grant(s.member_id(), 0);
    check(!s.can_inspect_enemy(), "a live demotion closes enemy stats");
    // Invite: by a typed name (lower case) and from the card; never oneself; an impossible name stays here.
    check(s.party_invite_name("Kim", world.now) && s.party_invite_member(9) && !s.party_invite_member(2) &&
              !s.party_invite_name("k!m", world.now),
          "invite by name and from the card");
    world.run(0.2);
    check(world.hub.party_ops.size() == 2 && world.hub.party_ops[0] == std::make_pair(std::uint32_t(2), w::PartyOp{K::invite, 0, "kim"}) &&
              world.hub.party_ops[1].second == w::PartyOp{K::invite, 9, ""} && chat_count(s, "k!m is not available.") == 1,
          "PARTY_OP invite by name and by member; the impossible name answered here");
    system("Invite sent.");
    check(chat_count(s, "Invite sent.") == 1, "the relay's answer is a system line");
    // An invite: the notice (who, 60 s) and its line in the log.
    const std::string kim_line = "kim invites you to a party. Answer it in F1 > Online.";
    state({0, {}, 11, 9, "kim", 1, 60});
    const auto* invite = s.party_invite(world.now);
    check(invite && invite->id == 11 && invite->from == 9 && Session::party_invite_text(*invite) == "kim invites you to a party." &&
              chat_count(s, kim_line) == 1,
          "the invite's notice and its line");
    // The same invite again (another state): the relay's newer seconds, no second line.
    state({0, {}, 11, 9, "kim", 1, 50});
    check(chat_count(s, kim_line) == 1 && s.party_invite(world.now + 49.5) && !s.party_invite(world.now + 50.5), "the same invite again");
    // B declines: PARTY_OP 3, the notice hides at once; a state the relay sent before the answer does not bring it back.
    check(s.party_answer(false, world.now) && !s.party_invite(world.now) && !s.party_answer(true, world.now), "B declines");
    world.run(0.2);
    check(last_op() == w::PartyOp{K::decline, 11, ""}, "PARTY_OP decline 11");
    state({0, {}, 11, 9, "kim", 1, 49});
    check(!s.party_invite(world.now), "a state from before the answer does not show it again");
    // Expiry: an invite nobody answers goes after its seconds; A then sends nothing.
    state({0, {}, 12, 4, "ann", 2, 60});
    invite = s.party_invite(world.now);
    check(invite && invite->id == 12 && Session::party_invite_text(*invite) == "ann invites you to a party (2 members).", "an invite into a party of two");
    const auto ops_before = world.hub.party_ops.size();
    world.run(60.5);
    check(!s.party_invite(world.now) && !s.party_answer(true, world.now) && world.hub.party_ops.size() == ops_before, "the invite ran out");
    state({});
    // A second invite waits at the relay and comes with the next state (one at a time).
    state({0, {}, 13, 9, "kim", 1, 60});
    check(s.party_invite(world.now) && s.party_invite(world.now)->id == 13 && chat_count(s, kim_line) == 2, "the next invite shows");
    // A accepts: PARTY_OP 2; MEMBER_INFO 2 and the party's state; not the leader.
    check(s.party_answer(true, world.now), "A accepts");
    world.run(0.2);
    check(last_op() == w::PartyOp{K::accept, 13, ""}, "PARTY_OP accept 13");
    world.hub.send(2, w::Type::member_info, w::encode(w::MemberInfo{9, "kim", 5, w::MemberInfo::own_instance | w::MemberInfo::party}), world.now);
    const w::PartyState three{77,
                              {{9, "kim", "stag0101", 7, 5, 300, 450, R::leader | R::connected},
                               {2, "lee", "stag0101", 7, 3, 100, 120, R::connected | R::you},
                               {4, "ann", "stagml11", 0, 8, 90, 90, R::connected}},
                              0, 0, "", 0, 0};
    state(three);
    check(s.in_party() && s.party() == three && !s.party_leader() && (s.member_flags(9) & w::MemberInfo::party) && !s.party_invite(world.now),
          "in kim's party, the green tag's flag");
    check(!s.party_promote(4) && !s.party_remove(4), "not the leader: no promote, no remove");
    // /p and the Party channel.
    check(s.chat_enter("/p  hi all", world.now), "/p in the party");
    world.run(0.2);
    check(world.hub.chat_sends.back().second.channel == w::ChatSendChannel::party && world.hub.chat_sends.back().second.text == "hi all",
          "CHAT_SEND party");
    s.chat_tab("");
    s.chat_tab("");
    check(s.chat_channel().channel == chat::Channel::party && s.chat_label("") == "Party", "Tab: Instance, then Party");
    // The leader leaves: the relay's lines and state; the own row leads now.
    system("kim left the party.");
    system("lee leads the party now.");
    world.hub.send(2, w::Type::member_info, w::encode(w::MemberInfo{9, "kim", 5, w::MemberInfo::own_instance}), world.now);
    const w::PartyState led{77, {{2, "lee", "stag0101", 7, 3, 100, 120, R::leader | R::connected | R::you}, {4, "ann", "", 0, 8, 0, 0, 0}}, 0, 0, "", 0, 0};
    state(led);
    check(s.party_leader() && s.party().rows.size() == 2 && !(s.member_flags(9) & w::MemberInfo::party) && chat_count(s, "lee leads the party now.") == 1,
          "the hand-over: the own row leads, kim's tag is plain again");
    // Promote takes a connected row only; remove any other row; never the own.
    check(!s.party_promote(4) && !s.party_promote(2) && !s.party_remove(2) && !s.party_remove(9), "promote offline, the own row, a stranger");
    check(s.party_remove(4), "remove ann");
    world.run(0.2);
    check(last_op() == w::PartyOp{K::remove, 4, ""}, "PARTY_OP remove 4");
    state({77, {{2, "lee", "stag0101", 7, 3, 100, 120, R::leader | R::connected | R::you}, {4, "ann", "stagml11", 0, 8, 90, 90, R::connected}}, 0, 0, "", 0, 0});
    check(s.party_promote(4), "promote ann, connected again");
    world.run(0.2);
    check(last_op() == w::PartyOp{K::promote, 4, ""}, "PARTY_OP promote 4");
    // Leave: PARTY_OP 4; the relay's line and the empty state end the Party channel.
    check(s.party_leave(), "Leave");
    world.run(0.2);
    check(last_op() == w::PartyOp{K::leave, 0, ""}, "PARTY_OP leave");
    system("You left the party.");
    state({});
    check(!s.in_party() && s.chat_channel() == chat::Current{} && !s.party_leave() && chat_count(s, "You left the party.") == 1,
          "out of the party: back to the place's channel");
    check(s.chat_enter("/p still?", world.now), "/p after the party");
    world.run(0.2);
    check(chat_count(s, chat::kNotInParty) == 1 && world.hub.chat_sends.back().second.text == "hi all", "/p outside a party sends nothing");
    // Removed while the link was down: the reconnect's state replaces the whole party, and brings a new invite.
    state(three);
    check(s.in_party(), "in a party again");
    world.hub.party_states[2] = w::PartyState{0, {}, 21, 4, "ann", 1, 30};
    world.hub.drop(2);
    world.run(1.0);
    check(s.in_party() && s.wants_transport(), "the party stays while the link is down");
    s.attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    check(world.run_until(5, [&] { return !s.in_party(); }), "the connect's state replaces the party");
    check(s.party() == world.hub.party_states[2] && s.party_invite(world.now) && s.party_invite(world.now)->id == 21 && s.party_leave() == false,
          "... and brings its open invite");
    // The empty state at the next connect clears the invite too.
    world.hub.party_states.erase(2);
    world.hub.drop(2);
    world.run(1.0);
    s.attach(world.hub.connect(2, "lee"), world.now, "t-lee-3");
    check(world.run_until(5, [&] { return !s.party_invite(world.now); }) && s.party() == w::PartyState{}, "an empty connect state ends the invite");
    // Review fixes: a restarted relay numbers its invites from 1 again; the
    // number answered last does not hide the next invite that carries it
    // (a state without it, or the next WELCOME, forgets it).
    state({0, {}, 3, 9, "kim", 1, 60});
    check(s.party_answer(false, world.now) && !s.party_invite(world.now), "fix: kim's invite 3 declined");
    state({0, {}, 3, 9, "kim", 1, 59});
    check(!s.party_invite(world.now), "fix: ... a state from before the answer still does not show it");
    state({});
    state({0, {}, 3, 4, "ann", 1, 60});
    check(s.party_invite(world.now) && s.party_invite(world.now)->from == 4, "fix: the next invite 3 (another relay run) shows");
    check(s.party_answer(false, world.now), "fix: ann's invite 3 declined");
    world.hub.party_states[2] = w::PartyState{0, {}, 3, 9, "kim", 1, 60};
    world.hub.drop(2);
    world.run(1.0);
    s.attach(world.hub.connect(2, "lee"), world.now, "t-lee-4");
    check(world.run_until(5, [&] { return s.party_invite(world.now) != nullptr; }) && s.party_invite(world.now)->from == 9,
          "fix: after a reconnect the connect's invite 3 shows (the relay restarted)");
    // A block of the inviter (the card's Block or /block: the relay's answer)
    // hides the shown invite without a decline, also when a state or the
    // reconnect's state brings it again; the unblock lets the next one show.
    const auto ops_block = world.hub.party_ops.size();
    system("You block kim now: neither of you sees the other's chat.");
    world.run(0.2);
    check(!s.party_invite(world.now) && world.hub.party_ops.size() == ops_block, "fix: blocking kim hides kim's invite, nothing sent");
    state({0, {}, 3, 9, "kim", 1, 50});
    check(!s.party_invite(world.now), "fix: ... a later state does not show it");
    world.hub.drop(2);
    world.run(1.0);
    s.attach(world.hub.connect(2, "lee"), world.now, "t-lee-5");
    world.run(1.0);
    check(s.connected() && !s.party_invite(world.now), "fix: ... nor the reconnect's state");
    state({0, {}, 4, 4, "ann", 1, 60});
    check(s.party_invite(world.now) && s.party_invite(world.now)->from == 4, "fix: another player's invite shows");
    check(s.party_answer(false, world.now), "fix: ann's invite 4 declined");
    system("You no longer block Kim.");
    state({0, {}, 5, 9, "kim", 1, 60});
    check(s.party_invite(world.now) && s.party_invite(world.now)->id == 5, "fix: after the unblock kim's next invite shows");
    world.hub.party_states.erase(2);
    state({});
    check(!s.party_invite(world.now) && s.party() == w::PartyState{}, "fix: back to no party, no invite");
    // P2: the invites sent from here (the Party page's pending invites; the
    // relay answers each in order) and the card's grey.
    world.run(11.0);
    check(s.party_sent(world.now).empty() && s.party_invite_grey(9, world.now).empty() && s.party_invite_grey(2, world.now) == "That's you.",
          "P2: nothing sent; kim may be invited, oneself not");
    check(s.party_invite_member(9, world.now), "P2: the card's invite");
    world.run(0.2);
    auto sent = s.party_sent(world.now);
    check(sent.size() == 1 && sent[0].member == 9 && sent[0].name == "kim" && !sent[0].taken &&
              s.party_invite_grey(9, world.now) == "Invite sent: waiting for an answer.",
          "P2: sending; kim's Invite to party greyed");
    system("Invite sent.");
    sent = s.party_sent(world.now);
    check(sent.size() == 1 && sent[0].taken && sent[0].until > world.now + 55, "P2: the relay took it (its 60 s)");
    check(s.party_invite_name("Ann", world.now) && s.chat_enter("/invite Sam now", world.now), "P2: a typed invite, then /invite in the chat");
    world.run(0.2);
    system("ann is not available.");
    system("Invite sent.");
    sent = s.party_sent(world.now);
    check(sent.size() == 2 && sent[0].name == "kim" && sent[1].name == "sam" && sent[1].taken, "P2: the refusal took ann's, the next answer sam's");
    system("You already invited kim.");
    system("kim joined the party.");
    sent = s.party_sent(world.now);
    check(sent.size() == 1 && sent[0].name == "sam", "P2: a stray answer changes nothing; kim joined");
    system("Your invite to sam is closed.");
    check(s.party_sent(world.now).empty(), "P2: sam's invite closed");
    check(s.party_invite_member(4, world.now), "P2: an invite the relay never answers");
    world.run(10.5);
    check(s.party_sent(world.now).empty(), "P2: ... goes after 10 s");
    const w::PartyState four{88,
                             {{2, "lee", "stag0101", 7, 3, 100, 120, R::leader | R::connected | R::you},
                              {9, "kim", "stag0101", 7, 5, 300, 450, R::connected},
                              {4, "ann", "", 0, 8, 0, 0, 0},
                              {6, "sam", "stagml11", 0, 2, 60, 60, R::connected}},
                             0, 0, "", 0, 0};
    state(four);
    check(s.party_invite_grey(9, world.now) == "Already in your party." && s.party_invite_grey(12, world.now) == "Your party is full.",
          "P2: a member greyed, a stranger greyed while the party is full");
    world.hub.drop(2);
    world.run(1.0);
    check(s.party_invite_grey(12, world.now) == "Not connected to the server.", "P2: no link, no invite");
}

void solo_leader_home() {
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.suggested_delay = 4;
    auto& b = guest_of_nine(world);
    world.run(2.0);
    check(b.session->mode() == Mode::solo, "B leads its stage group alone");
    world.hub.ask_home(2, std::uint8_t(1u << b.session->own_slot()), w::HomeReason::ended, world.now);
    check(world.run_until(20, [&] { return b.engine.stage() == "stagml11" && b.session->mode() == Mode::solo && !b.session->going_home(); }),
          "B took the home departure from the one sealed tick J");
    check(b.session->wid() == 0 && b.session->holds_own_story(), "B is home on its own story");
}

// Round I1b (moderation, 19.6.6, 19.16): the host's *Remove* and the player
// card's *Report* go out as INSTANCE_OP remove and REPORT (only who may; never
// about oneself); the relay's answers are 19.5.6's toasts; the removed guest
// reads whose instance it was removed from. A guest may remove nobody; staff
// playing in the instance may.
void moderation_session() {
    World world;
    auto& b = guest_of_nine(world);
    world.run(1.0);
    w::InstanceInfo info;
    info.wid = 7;
    info.host = 9;
    info.area = "death_valley";
    info.members = {{9, "dng101b1", 5, 1 | 8}, {2, "stag0101", 3, 1 | 16}, {4, "dng101b1", 7, 1}};
    info.taken = 3;
    info.role = w::Role::guest;
    world.hub.send(2, w::Type::member_info, w::encode(w::MemberInfo{9, "kim", 5, w::MemberInfo::own_instance}), world.now);
    world.hub.send(2, w::Type::member_info, w::encode(w::MemberInfo{4, "Ann", 7, w::MemberInfo::own_instance}), world.now);
    world.hub.send(2, w::Type::instance_info, w::encode(info), world.now);
    world.run(0.3);
    check(b.session->member_by_name("ANN") == 4 && b.session->member_by_name("kim") == 9 && b.session->member_by_name("nobody") == 0xFFFFFFFFu,
          "names resolve to member ids");
    // A guest may not remove; he may report anyone but himself, with the instance they share.
    check(!b.session->may_remove() && !b.session->remove_member(4), "a guest removes nobody");
    check(b.session->report(4, w::ReportReason::griefing) && !b.session->report(2, w::ReportReason::name), "a report, never about oneself");
    check(b.session->report(77, w::ReportReason::name), "a report about a member outside the instance");
    world.run(0.3);
    check(world.hub.instance_ops.empty() && world.hub.reports.size() == 2 && world.hub.reports[0].second.member == 4 &&
              world.hub.reports[0].second.reason == w::ReportReason::griefing && world.hub.reports[0].second.wid == 7 &&
              world.hub.reports[1].second.wid == 0,
          "REPORT carries the member, the reason and the shared instance");
    // The relay's answers (WORLD_NOTICE 14).
    world.hub.send(2, w::Type::world_notice, w::encode(w::WorldNotice{w::NoticeKind::report, 4, "Ann", std::uint32_t(w::ReportResult::sent), ""}), world.now);
    world.hub.send(2, w::Type::world_notice, w::encode(w::WorldNotice{w::NoticeKind::report, 4, "Ann", std::uint32_t(w::ReportResult::limit), ""}), world.now);
    world.hub.send(2, w::Type::world_notice,
                   w::encode(w::WorldNotice{w::NoticeKind::report, 77, "Zed", std::uint32_t(w::ReportResult::not_available), ""}), world.now);
    world.hub.send(2, w::Type::world_notice, w::encode(w::WorldNotice{w::NoticeKind::report, 4, "Ann", std::uint32_t(w::ReportResult::failed), ""}), world.now);
    world.run(0.3);
    {
        const auto notices = b.session->take_notices();
        check(has_notice(notices, "Report sent. Thank you.") && has_notice(notices, "You can't send more reports today.") &&
                  has_notice(notices, "Zed is not available.") && has_notice(notices, "Couldn't send the report. Try again later."),
              "the report's answers as toasts");
    }
    // Staff playing in the instance may remove (not the host, not himself).
    info.role = w::Role::staff;
    world.hub.send(2, w::Type::instance_info, w::encode(info), world.now);
    world.run(0.3);
    check(b.session->may_remove() && b.session->remove_member(4) && !b.session->remove_member(9) && !b.session->remove_member(2) &&
              !b.session->remove_member(77) && !b.session->remove_member(0xFFFFFFFFu),
          "staff remove a guest, never the host, themselves or a member the instance does not list");
    world.run(0.3);
    check(world.hub.instance_ops.size() == 1 && world.hub.instance_ops[0].second.op == w::InstanceOpKind::remove &&
              world.hub.instance_ops[0].second.argument == 4,
          "INSTANCE_OP remove of member 4");
    // Removed: the notice names the host (it comes before INSTANCE_INFO's wid 0).
    world.hub.send(2, w::Type::world_notice, w::encode(w::WorldNotice{w::NoticeKind::removed, 9, "kim", 0, ""}), world.now);
    world.run(0.3);
    check(has_notice(b.session->take_notices(), "You were removed from kim's instance."), "the removed guest's toast");
}

// Round I1b's W10c hook (DW4_ONLINE_TEST_IGNORE_HOME): a JOIN_REQ home goes
// unanswered (no JOIN_AT), so the removed guest keeps playing apart, as a
// modified client would; without the hook it is answered (solo_leader_home).
void ignore_home_hook() {
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.suggested_delay = 4;
    auto& b = guest_of_nine(world, 2, [](SessionConfig& c) { c.test_ignore_home = true; });
    world.run(2.0);
    const auto join_ats = world.hub.join_ats;
    world.hub.ask_home(2, std::uint8_t(1u << b.session->own_slot()), w::HomeReason::removed, world.now);
    world.run(3.0);
    check(world.hub.join_ats == join_ats && b.engine.stage() == "stag0101" && b.session->mode() == Mode::solo,
          "the hook leaves JOIN_REQ home unanswered: B plays on in the field");
}

// Round I1a's review: a restart while the member is at home. Its engine holds
// its own story: the STORY goes under the new member id (before: the old key,
// which the relay refuses as reason owner until the next BARRIER_OK).
void restart_at_home() {
    World world;
    world.hub.room_story.flags[20] = 1;
    world.hub.room_story.revision = 3;
    auto& b = world.add("lee", 2);
    b.input = press_in({{"stagis10", 20}}, fake::kExitButton);
    check(world.run_until(20, [&] { return b.engine.stage() == "stagml11" && b.session->mode() == Mode::solo; }), "B at home");
    world.run(0.5);
    world.hub.drop(2);
    world.run(1.0);
    check(b.session->wants_transport(), "B reconnects");
    b.session->attach(world.hub.connect(5, "lee"), world.now, "t-lee-2");
    world.run(1.0);
    check(b.session->member_id() == 5 && b.session->holds_own_story() && b.session->visit_owner() == std::make_pair(std::uint32_t(5), std::uint8_t(1)),
          "the own story's key follows the new id");
    check(b.session->visit_story() && b.session->visit_story()->revision == 3, "the visit's confirmed story is the own");
    const auto before = world.hub.story_frames.size();
    b.engine.story.flags[22] = 1;
    check(world.run_until(5, [&] { return world.hub.story_frames.size() > before; }) && world.hub.story_frames.back().owner == 5,
          "the lobby's STORY carries the new own key");
}

// Round I1a's review: the client's own answer to a barrier the relay left
// unanswered (3.4: a solo group goes on as NEW after five seconds) keeps
// what the engine holds in the world. A guest's move between fields stays a
// guest's in its instance (host, owner key, the host's confirmed story, no
// replace, no own settings); a guest's way home is the DISSOLVE the relay
// would give: the own settings and the own story in place of the host's.
void fallback_in_world() {
    const w::Settings full{1, 1, 0, 1, {4242, 2, 25}};
    {
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 6;
        auto& b = guest_of_nine(world, 2, {}, {}, 3, full);
        check(b.session->mixed_world(), "normal guest in a Full world");
        world.hub.answer_barriers = false;
        b.engine.own_settings_set_back = false;
        const int replaces = b.engine.story_replaces;
        b.input = press_in({{"stag0101", b.session->tick() + 30}}, fake::kExitButton);
        check(world.run_until(5, [&] { return b.session->mode() == Mode::parked; }), "B parked at its field exit");
        check(world.run_until(10, [&] { return b.engine.stage() == "stag0102" && b.session->mode() == Mode::solo; }), "B's own NEW after the timeout");
        check(b.session->mixed_world() && b.engine.last_barrier_settings == full, "local NEW keeps the host's Full rules and seed");
        check(b.session->wid() == 7 && b.session->host() == 9 && b.session->in_instance() && !b.session->is_host() &&
                  b.session->visit_owner() == std::make_pair(std::uint32_t(9), std::uint8_t(1)) && !b.session->holds_own_story(),
              "still a guest in 9's instance");
        check(b.session->visit_story() && b.session->visit_story()->revision == 40, "the host's confirmed story stays the visit's");
        check(b.engine.story_replaces == replaces && !b.engine.own_settings_set_back && value(b.engine.story.flags, 19) == 1,
              "the engine keeps the host's story and settings");
        check(has_notice(b.session->take_notices(), "The server did not answer; you continue on your own."), "B is told");
    }
    {
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 6;
        auto& b = guest_of_nine(world, 2, {}, {}, 3, full);
        check(b.session->mixed_world(), "normal guest in a Full world");
        world.hub.answer_barriers = false;
        b.engine.own_settings_set_back = false;
        const int replaces = b.engine.story_replaces;
        b.engine.home(b.session->present()); // (the gate disc: a departure into stagML11)
        check(world.run_until(5, [&] { return b.session->mode() == Mode::parked; }), "B parked at its barrier home");
        check(world.run_until(10, [&] { return b.engine.stage() == "stagml11" && b.session->mode() == Mode::solo; }), "B home after the timeout");
        check(!b.session->mixed_world() && !b.engine.last_barrier_settings.run.active(), "timeout home leaves the host rules behind");
        check(b.session->wid() == 0 && b.session->host() == 0 && b.session->holds_own_story(), "home, on the own story");
        check(b.engine.story_replaces == replaces + 1 && b.engine.own_settings_set_back && value(b.engine.story.flags, 19) == 0 &&
                  value(b.engine.story.flags, 20) == 1 && value(b.engine.story.folder, 4) == 0,
              "the lobby loaded on the own story and settings (the local DISSOLVE)");
        const auto notices = b.session->take_notices();
        check(has_notice(notices, "The server did not answer; you continue on your own.") && has_notice(notices, "Back on your own story."),
              "B is told");
    }
}

// The initial GET, a conflict reload and a restarted relay's WELCOME
// must never leave a character playing under a different grant.
void form_grant_changes() {
    {
        World world;
        auto& a = world.add("kim", 1);
        check(a.session->check_kuzuhamon_grant(false) && world.run_until(2, [&] { return a.session->mode() == Mode::solo; }),
              "locked character at the title");
        world.hub.room_story.flags[406] = 1;
        ++world.hub.room_story.revision;
        world.hub.broadcast_story(world.now);
        check(world.run_until(2, [&] { return a.session->confirmed_story() && a.session->confirmed_story()->flags[406]; }) &&
              !a.session->take_earned_kuzuhamon() && !a.engine.kuzuhamon(), "the story alone cannot grant the form");
        world.hub.kuzuhamon_members.insert(1);
        a.input = press_in({{"stagis10", 60}}, fake::kExitButton);
        check(world.run_until(10, [&] { return a.engine.stage() == "stagml11" && a.session->mode() == Mode::solo; }) &&
              a.engine.kuzuhamon() == 1 && a.session->check_kuzuhamon_grant(true), "the lobby placement brings the server grant without a restart");
        check(a.session->take_earned_kuzuhamon() && !a.session->take_earned_kuzuhamon(), "the newly earned form is announced once");
    }
    for (const bool granted : {false, true}) {
        const auto requires_login = [](const Session& session) {
            return session.closed() && session.replaced() && !session.connected() &&
                   session.close_reason().find("Sign in again") != std::string::npos;
        };
        {
            World world;
            if (!granted) world.hub.kuzuhamon_members.insert(1);
            auto& a = world.add("kim", 1);
            check(a.session->check_kuzuhamon_grant(granted), "the GET precedes WELCOME");
            check(world.run_until(2, [&] { return requires_login(*a.session); }) && a.engine.kuzuhamon() == 0,
                  "a mismatching WELCOME closes without granting the form or uploading");
        }
        {
            World world;
            if (granted) world.hub.kuzuhamon_members.insert(1);
            auto& a = world.add("kim", 1);
            check(world.run_until(2, [&] { return a.session->mode() == Mode::solo; }), "WELCOME arrived");
            check(a.session->check_kuzuhamon_grant(granted), "a matching reload keeps the game running");
            check(!a.session->check_kuzuhamon_grant(!granted) && requires_login(*a.session),
                  "a changed grant on a 409 reload ends this session");
        }
        {
            World world;
            if (granted) world.hub.kuzuhamon_members.insert(1);
            auto& a = world.add("kim", 1);
            check(a.session->check_kuzuhamon_grant(granted) &&
                      world.run_until(2, [&] { return a.session->mode() == Mode::solo; }),
                  "matching grants at login");
            world.hub.drop(1);
            check(world.run_until(2, [&] { return a.session->wants_transport(); }), "the relay disconnected");
            if (granted) world.hub.kuzuhamon_members.clear();
            else world.hub.kuzuhamon_members.insert(1);
            a.session->attach(world.hub.connect(1, "kim"), world.now, "t-kim-2");
            check(world.run_until(2, [&] { return requires_login(*a.session); }) && a.engine.kuzuhamon() == int(granted),
                  "a changed reconnect grant closes before modifying the old engine");
        }
    }
}

// A granted character arrives after the visit started. A third player sees
// the resulting permissions by replaying the JOIN or restoring a checkpoint.
void form_grants() {
    for (const bool checkpoints : {false, true}) {
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 6;
        world.hub.checkpoints = checkpoints;
        world.hub.kuzuhamon_members = {1, 2};
        auto enter = [&](const char* name, unsigned member) -> fake::Client& {
            auto& c = world.add(name, member);
            c.engine.tick_states = checkpoints;
            c.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
            return c;
        };
        auto& a = enter("kim", 1);
        check(world.run_until(2, [&] { return a.session->mode() == Mode::solo; }) && a.engine.kuzuhamon() == 1,
              "WELCOME grants the character permission in the title");
        check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }),
              "the granted host enters a solo field");
        world.run(3);
        auto& b = enter("lee", 2);
        check(world.run_until(20, [&] { return b.session->mode() == Mode::sealed && a.session->mode() == Mode::sealed; }),
              "the second granted member joins");
        world.run(2);
        check(a.engine.kuzuhamon() == 3 && b.engine.kuzuhamon() == 3, "the stamped JOIN adds the guest's permission");
        world.hub.checkpoint_joins = checkpoints;
        auto& c = enter("max", 3);
        check(world.run_until(20, [&] { return c.session->mode() == Mode::sealed; }), "the ordinary third member joins");
        world.run(3);
        check((c.engine.tick_state_applies > 0) == checkpoints && c.engine.kuzuhamon() == 3 && b.engine.kuzuhamon() == 3 &&
              a.engine.kuzuhamon() == 3 && c.engine.equip_any() == 0, "replay and checkpoint restore only the first two grants");
        check(world.hub.netfp_compared > 0 && world.hub.netfp_mismatches == 0, "the three members agree after the late JOIN");
    }
}

// Protocol 59, the level sync: the relay's order (LEVEL_CAP) reaches every
// engine of the stage group before the same step, a late joiner by the log or
// the checkpoint, and it does not wait behind a held membership event; a member
// who leads alone gets it by a sealed step.
void level_cap_event() {
    using dw4::engine::GuestLevel;
    const GuestLevel order{33, 30, 0, 1};
    for (const bool checkpoints : {false, true}) {
        const std::string name = std::string("level cap, joiner by ") + (checkpoints ? "checkpoint: " : "log: ");
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        world.hub.checkpoints = world.hub.checkpoint_joins = checkpoints;
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        for (auto* c : {&a, &b}) c->engine.tick_states = checkpoints;
        co_arrive(world, a, b);
        world.run(3);
        const auto compared = world.hub.netfp_compared;
        world.hub.stamp_level(1, order);
        world.run(1);
        check(a.engine.level_calls.size() == 1 && a.engine.level_calls == b.engine.level_calls && a.engine.level_calls.front().second == order,
              name + "both engines take the order before the same step");
        auto& d = world.add("max", 3);
        d.engine.tick_states = checkpoints;
        d.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(20, [&] { return d.session->mode() == Mode::sealed; }), name + "C joins");
        check(d.engine.guest_level_ == order && (d.engine.tick_state_applies > 0) == checkpoints, name + "C has the order");
        if (!checkpoints) check(d.engine.level_calls == a.engine.level_calls, name + "C replayed it before the same step");
        world.hub.stamp_level(1, {});
        world.run(3);
        check(a.engine.guest_level_.none() && b.engine.guest_level_.none() && d.engine.guest_level_.none(), name + "the order ends for all");
        check(world.hub.netfp_mismatches == 0 && world.hub.netfp_compared >= compared + 4, name + "equal net fingerprints");
    }
    {
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        co_arrive(world, a, b);
        world.run(3);
        a.input = [at = a.session->tick() + 20](const fake::Client& c) -> std::uint32_t {
            return c.session->tick() == at ? fake::kPromptButton : c.session->tick() == at + 150 ? fake::kAnswerButton : 0u;
        };
        check(world.run_until(2, [&] { return a.engine.prompt_owner_ == 0 && b.engine.prompt_owner_ == 0; }), "level cap: A's prompt is open");
        auto& inst = world.hub.instances[a.session->inst()];
        w::Event intent{w::EventKind::intent};
        intent.intent_kind = std::uint8_t(w::IntentKind::go_without);
        inst.events[inst.next_seal + 8].push_back(intent);
        world.hub.stamp_level(1, order);
        world.run(1);
        check(a.engine.intents == 0 && b.engine.intents == 0, "level cap: a membership event waits for a safe step");
        check(a.engine.guest_level_ == order && b.engine.guest_level_ == order, "level cap: the order behind it does not");
        world.run(2);
        check(a.engine.intents == 1 && a.engine.level_calls.size() == 1 && a.engine.level_calls == b.engine.level_calls &&
                  world.hub.netfp_mismatches == 0,
              "level cap: once, on both engines alike");
    }
    {
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 6;
        auto& b = guest_of_nine(world);
        world.hub.ask_level(2, {40, 37, GuestLevel::no_slot, 1}, world.now);
        world.run(2);
        check(b.session->mode() == Mode::solo && b.engine.level_calls.size() == 1 && b.engine.guest_level_.cap == 40,
              "level cap: a guest alone on a floor gets the host's new level and leads on alone");
    }
}

// The way of the order through a load the member plays alone in slot 0
// (level_alone): the exempt slot of the group's order is another slot there. A
// co-arrival's own load, a barrier without an answer, and a member taken out.
void level_cap_alone() {
    using dw4::engine::GuestLevel;
    constexpr auto none = GuestLevel::no_slot;
    // The host is the first (slot 0) or the co-arrival (slot 1). `moved`: the
    // order names another slot before member 2 is taken out.
    struct Course {
        std::uint32_t host;
        bool moved;
    };
    for (const Course course : {Course{1, false}, Course{1, true}, Course{2, true}}) {
        const std::uint32_t host = course.host;
        const bool moved = course.moved;
        const std::string name = "level cap, the host is member " + std::to_string(host) + (moved ? ", another order" : "") + ": ";
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        const GuestLevel order{33, 30, std::uint8_t(host - 1), 1};
        world.hub.shape_ok = [&](std::uint32_t member, w::BarrierOk& ok) {
            if (ok.decision == w::Decision::dissolve) return;
            ok.wid = 7;
            ok.host = host;
            ok.owner = host;
            ok.arrival = member == host ? w::Arrival::new_instance : w::Arrival::co_arrival;
            ok.guest_level = order;
        };
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        std::optional<GuestLevel> own_load;
        a.input = press_in({{"stagis10", 20}, {"stagml11", 200}}, fake::kExitButton);
        b.input = press_in({{"stagis10", 20}, {"stagml11", 230}}, fake::kExitButton);
        for (const double end = world.now + 20; world.now < end && b.session->mode() != Mode::sealed;) {
            world.run(World::kPass);
            if (!own_load && b.engine.stage() == "stag0101" && b.engine.restores == 0) own_load = b.engine.guest_level_;
        }
        check(b.session->mode() == Mode::sealed && b.session->own_slot() == 1, name + "the co-arrival plays in slot 1");
        check(own_load == order.exempting(host == 2 ? std::uint8_t(0) : none), name + "its own load exempts only the host himself");
        check(a.engine.guest_level_ == order && b.engine.guest_level_ == order, name + "the group plays with the group's order");
        world.run(3);
        check(world.hub.netfp_mismatches == 0 && world.hub.netfp_compared >= 1, name + "equal net fingerprints");
        // Member 2 is taken out: the host after an order that has him elsewhere
        // already, the guest also after one with the host in the guest's slot.
        const auto last = !moved ? order : order.exempting(host == 2 ? none : std::uint8_t(1));
        if (moved) world.hub.stamp_level(1, last);
        world.hub.stamp_leave(2);
        check(world.run_until(5, [&] { return b.session->mode() == Mode::solo; }), name + "member 2 plays on alone");
        world.run(0.5);
        check(a.engine.guest_level_ == last, name + "the group has the relay's last order");
        check(b.engine.guest_level_ == (moved && host == 1 ? order.exempting(none) : order) && b.engine.level_calls.size() == (moved ? 2u : 0u),
              name + "alone a guest keeps the order and is never the exempt one, the host exempts his own slot");
    }
    // No answer at a barrier: into a field with the present order, home without
    // one. (The order comes from a group in which the host had slot 0.)
    for (const bool to_hub : {false, true}) {
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 6;
        auto& b = guest_of_nine(world, 2, {}, {33, 30, none, 1}, 300);
        world.hub.ask_level(2, {40, 37, 0, 1}, world.now);
        world.run(1);
        world.hub.answer_barriers = false;
        if (to_hub) b.engine.home(b.session->present());
        else b.input = press_in({{"stag0101", b.session->tick() + 30}}, fake::kExitButton);
        const std::string stage = to_hub ? "stagml11" : "stag0102";
        check(world.run_until(15, [&] { return b.engine.stage() == stage && b.session->mode() == Mode::solo; }), "level cap, no answer: into " + stage);
        check(b.engine.guest_level_ == (to_hub ? GuestLevel{} : GuestLevel{40, 37, none, 1}),
              to_hub ? "level cap, no answer: home without one" : "level cap, no answer: the present order, and nobody is exempt");
    }
    {
        // The host himself, who had slot 1 of the group he comes from.
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 6;
        world.hub.shape_ok = [](std::uint32_t, w::BarrierOk& ok) {
            if (ok.decision == w::Decision::dissolve) return;
            ok.wid = 7;
            ok.host = ok.owner = 1;
            ok.arrival = w::Arrival::new_instance;
        };
        auto& a = world.add("kim", 1);
        a.input = press_in({{"stagis10", 20}, {"stagml11", 100}}, fake::kExitButton);
        check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "level cap: the host in the field");
        world.run(0.5);
        world.hub.ask_level(1, {33, 30, 1, 1}, world.now);
        world.run(1);
        world.hub.answer_barriers = false;
        a.input = press_in({{"stag0101", a.session->tick() + 30}}, fake::kExitButton);
        check(world.run_until(15, [&] { return a.engine.stage() == "stag0102" && a.session->mode() == Mode::solo; }), "level cap, no answer: the host goes on");
        check(a.engine.guest_level_ == GuestLevel{33, 30, 0, 1}, "level cap, no answer: the host stays exempt in his slot 0");
    }
}

// The level sync's texts (level_texts): by the level the player plays at, once
// each, when he is in control, the new ones in the chat log too.
void level_cap_texts() {
    using dw4::engine::GuestLevel;
    constexpr auto none = GuestLevel::no_slot;
    const auto count = [](const std::vector<std::string>& notices, const std::string& part) {
        return std::count_if(notices.begin(), notices.end(), [&](const std::string& n) { return n.find(part) != std::string::npos; });
    };
    const auto logged = [](const fake::Client& c, const std::string& text) {
        const auto& lines = c.session->chat_log().lines();
        return std::count_if(lines.begin(), lines.end(), [&](const chat::Line& l) { return l.toast && l.text.find(text) != std::string::npos; });
    };
    const auto all = [](const std::vector<std::string>& notices) {
        std::string out;
        for (const auto& n : notices) out += " [" + n + "]";
        return out;
    };
    // Kim's instance as the relay describes it to a guest.
    const auto info = [](World& world, std::uint32_t host) {
        w::InstanceInfo i;
        i.wid = 7;
        i.host = host;
        i.members = {{host, "stag0101", 5, 1 | 8 | 16}, {2, "stag0101", 3, 1 | 16}};
        i.taken = 2;
        i.role = w::Role::guest;
        world.hub.send(2, w::Type::member_info, w::encode(w::MemberInfo{host, "kim", 30, w::MemberInfo::own_instance}), world.now);
        world.hub.send(2, w::Type::instance_info, w::encode(i), world.now);
    };
    // (guest_of_nine names an arrival at every barrier; the relay only at the first.)
    const auto arrived = [](World& world) {
        world.hub.shape_ok = [shape = world.hub.shape_ok](std::uint32_t member, w::BarrierOk& ok) {
            shape(member, ok);
            ok.arrival = w::Arrival::none;
        };
    };
    const std::string guest = "You're a guest in kim's story. ", usual = "Your level, items and Digimon stay yours.",
                      lowered = "You play at level 33 here. Your own level 300 and your items stay yours.",
                      items = "Your level and items stay yours, but strong items and X-Data boosts count only up to about level 30 here.",
                      released = "You play at your own level again.";
    {
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 6;
        auto& b = guest_of_nine(world, 2, {}, {33, 30, none, 1}, 300);
        b.engine.figure_hidden = true; // (the entry scene)
        info(world, 9);
        world.run(1);
        auto told = b.session->take_notices();
        check(count(told, "You joined kim's instance.") == 1 && count(told, "guest in") == 0 && count(told, "You play at") == 0,
              "level texts: the level waits until the player is in control:" + all(told));
        b.engine.figure_hidden = false;
        world.run(1);
        told = b.session->take_notices();
        check(told == std::vector<std::string>{guest + lowered} && logged(b, lowered) == 1, "level texts: the lowered arrival, in the chat log too:" + all(told));
        check(notice_seconds(guest + lowered) == 10 && notice_seconds(lowered) == 9 && notice_seconds("lee joined.") == 5,
              "level texts: a long sentence stays longer");
        // The next stage of the same instance says nothing new; the way home names the own level.
        arrived(world);
        b.input = press_in({{"stag0101", b.session->tick() + 30}}, fake::kExitButton);
        check(world.run_until(15, [&] { return b.engine.stage() == "stag0102" && b.session->mode() == Mode::solo; }), "level texts: the next stage");
        world.run(2);
        told = b.session->take_notices();
        check(count(told, "level") == 0, "level texts: nothing new in the next stage:" + all(told));
        b.engine.home(b.session->present());
        check(world.run_until(15, [&] { return b.engine.stage() == "stagml11" && b.session->mode() == Mode::solo; }), "level texts: home");
        world.run(1);
        told = b.session->take_notices();
        check(count(told, "Back on your own story, at your own level 300.") == 1 && count(told, released) == 0, "level texts: at home:" + all(told));
    }
    {
        // Above the host, not above the cap: the usual text, also with the item caps for everybody.
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 6;
        auto& b = guest_of_nine(world, 2, {}, {330, 300, none, 1}, 310);
        info(world, 9);
        world.run(1);
        auto told = b.session->take_notices();
        check(count(told, guest + usual) == 1 && count(told, "You play at") == 0 && logged(b, "You play at") == 0,
              "level texts: 310 beside a host of 300 is not lowered:" + all(told));
        world.hub.ask_level(2, {331, 301, none, 1}, world.now); // (the host's level-up)
        world.run(1);
        told = b.session->take_notices();
        check(told.empty(), "level texts: none for the host's level-up:" + all(told));
        b.engine.own_level = 332;
        b.engine.figure_hidden = true;
        world.run(1);
        check(b.session->take_notices().empty(), "level texts: not in a scene");
        b.engine.figure_hidden = false;
        world.run(1);
        told = b.session->take_notices();
        check(told == std::vector<std::string>{"You are above kim's range now. You play at level 331 here."} && logged(b, "above kim's range") == 1,
              "level texts: passing the cap by a level-up:" + all(told));
        world.hub.ask_level(2, {333, 303, none, 1}, world.now);
        world.run(1);
        told = b.session->take_notices();
        check(told == std::vector<std::string>{released} && logged(b, released) == 1, "level texts: the own level again:" + all(told));
        b.engine.own_level = 334;
        world.run(1);
        world.hub.ask_level(2, {334, 304, none, 1}, world.now);
        world.run(1);
        told = b.session->take_notices();
        check(told.empty(), "level texts: crossing it again and again is told once per instance:" + all(told));
        b.engine.home(b.session->present());
        check(world.run_until(15, [&] { return b.engine.stage() == "stagml11" && b.session->mode() == Mode::solo; }), "level texts: home, not lowered");
        told = b.session->take_notices();
        check(std::count(told.begin(), told.end(), std::string("Back on your own story.")) == 1, "level texts: the usual text at home:" + all(told));
    }
    // Not lowered, but something he wears counts less: said once, in the chat log too.
    {
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 6;
        auto& b = guest_of_nine(world, 2, {}, {33, 30, none, 1}, 20);
        b.engine.strong_items = true;
        info(world, 9);
        world.run(1);
        auto told = b.session->take_notices();
        check(count(told, guest + items) == 1 && count(told, usual) == 0 && count(told, "You play at") == 0 && logged(b, items) == 1,
              "level texts: strong items of a guest below the host:" + all(told));
        check(notice_seconds(guest + items) == 10, "level texts: this one stays 10 seconds too");
        world.hub.ask_level(2, {34, 31, none, 1}, world.now); // (the host's level-up)
        world.run(1);
        told = b.session->take_notices();
        check(told.empty(), "level texts: the items' limit is told on arrival only:" + all(told));
    }
    // A co-arrival: its own sentence, then only what is new; the host is told nothing.
    for (const bool strong : {false, true}) {
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        world.hub.shape_ok = [](std::uint32_t member, w::BarrierOk& ok) {
            if (ok.decision == w::Decision::dissolve) return;
            ok.wid = 7;
            ok.host = ok.owner = 1;
            ok.arrival = member == 1 ? w::Arrival::new_instance : w::Arrival::co_arrival;
            ok.guest_level = {33, 30, 0, 1};
        };
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        a.engine.own_level = 30;
        b.engine.own_level = 20;
        a.engine.strong_items = b.engine.strong_items = strong;
        co_arrive(world, a, b);
        info(world, 1);
        world.run(1);
        const auto told = b.session->take_notices();
        check(count(told, "You arrived together with kim: you're a guest in kim's story.") == 1 &&
                  std::count(told.begin(), told.end(), items) == (strong ? 1 : 0) && count(told, "level") == (strong ? 1 : 0) &&
                  logged(b, items) == (strong ? 1 : 0),
              std::string("level texts: a co-arrival below the host, ") + (strong ? "strong items:" : "ordinary items:") + all(told));
        check(count(a.session->take_notices(), "level") == 0, "level texts: the host's items count in full");
    }
    for (const int own : {300, 3}) {
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        world.hub.shape_ok = [](std::uint32_t member, w::BarrierOk& ok) {
            if (ok.decision == w::Decision::dissolve) return;
            ok.wid = 7;
            ok.host = ok.owner = 1;
            ok.arrival = member == 1 ? w::Arrival::new_instance : w::Arrival::co_arrival;
            ok.guest_level = {33, 30, 0, 1};
        };
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        a.engine.own_level = 300; // (never lowered in his own instance)
        b.engine.own_level = own;
        co_arrive(world, a, b);
        info(world, 1);
        world.run(1);
        const auto told = b.session->take_notices();
        check(count(told, "You arrived together with kim: you're a guest in kim's story.") == 1 && count(told, "level") == (own > 33 ? 1 : 0) &&
                  std::count(told.begin(), told.end(), lowered) == (own > 33 ? 1 : 0),
              "level texts: a co-arrival of level " + std::to_string(own) + ":" + all(told));
        const auto host_told = a.session->take_notices();
        check(count(host_told, "level") == 0, "level texts: the host is told nothing:" + all(host_told));
    }
}

// Protocol 58, party follow in the client session: the popup's life (when it
// shows, what answers it, its clock), DEPART, the texts and the Party page's
// greys. The relay's side is FollowTests.cs.
void follow_session() {
    using O = w::FollowOp;
    using K = w::PartyOpKind;
    using R = w::FollowReason;
    using S = w::FollowState;
    using P = w::PartyRow;
    constexpr auto kA = dw4::pad_button::a, kB = dw4::pad_button::b, kDown = dw4::pad_button::down, kUp = dw4::pad_button::up;
    World world;
    world.hub.party_at_connect = true;
    auto& b = world.add("lee", 2, [](SessionConfig& c) { c.area_name = [](std::string_view s) { return s == "stag0201" ? "Dry Land" : std::string(s); }; });
    auto& s = *b.session;
    std::uint32_t pad = 0; // the same buttons for the popup and the lobby's pad, as in the game
    b.input = press_in({{"stagis10", 30}}, fake::kExitButton);
    check(world.run_until(5, [&] { return b.engine.stage() == "stagml11" && s.mode() == Mode::solo && !b.engine.pending_stage(); }), "B in the lobby");
    const w::PartyState party{77, {{258, "kim", "stag0201", 7, 5, 300, 450, P::leader | P::connected},
                                   {2, "lee", "stagml11", 0, 3, 100, 120, P::connected | P::you},
                                   {4, "ann", "stag0101", 9, 8, 90, 90, P::connected}}, 0, 0, "", 0, 0};
    world.hub.send(2, w::Type::party_state, w::encode(party), world.now);
    world.run(0.3);
    b.input = [&](const fake::Client&) { return pad; };
    const auto run = [&](double seconds) {
        for (const double end = world.now + seconds; world.now < end;) {
            s.prompt_input(pad, world.now);
            world.run(World::kPass);
        }
    };
    const auto tap = [&](std::uint32_t button) {
        pad = button;
        run(0.1);
        pad = 0;
        run(0.1);
    };
    std::uint32_t offer_id = 0;
    const auto offer = [&] {
        world.hub.send(2, w::Type::follow, w::encode(w::Follow{O::offer, ++offer_id, 258, 0, 0, 0, R::none, 20, "kim", "stag0201"}), world.now);
        run(0.1);
    };
    const auto follow = [&](const w::Follow& m) {
        world.hub.send(2, w::Type::follow, w::encode(m), world.now);
        run(0.1);
    };
    const auto last_op = [&] { return world.hub.party_ops.empty() ? w::PartyOp{} : world.hub.party_ops.back().second; };
    const auto ops = [&] { return world.hub.party_ops.size(); };
    const std::string stayed = "kim left for Dry Land. Join any time on the Party page or with /follow.";

    // It waits until the player is free: a scene, then a host menu.
    b.engine.figure_busy = true;
    offer();
    run(3);
    check(!s.follow_prompt() && ops() == 0, "follow: no popup while the player is busy");
    b.engine.figure_busy = false;
    s.set_follow_blocked(true);
    run(1);
    check(!s.follow_prompt(), "follow: no popup over a menu");
    s.set_follow_blocked(false);
    pad = kA; // (held from before it opens)
    run(0.1);
    const auto* v = s.follow_prompt();
    check(v && v->name == "kim" && v->stage == "stag0201" && v->cursor == 0 && v->until > world.now + 19, "follow: the popup with all its seconds");
    run(1.0);
    check(s.follow_prompt() && ops() == 0, "follow: a held A does not answer");
    check(!s.follow_click(true, s.follow_prompt()->shown_at + 0.4), "follow: no click in the first half second");
    pad = 0;
    run(0.1);
    tap(kDown);
    check(s.follow_prompt()->cursor == 1, "follow: Down moves to Stay");
    tap(kUp);
    check(s.follow_prompt()->cursor == 0, "follow: Up moves back");
    // A menu over it: the clock stands still, the half second starts again.
    const double left = s.follow_prompt()->until - world.now;
    s.set_follow_blocked(true);
    run(5);
    check(!s.follow_prompt(), "follow: hidden under a menu");
    s.set_follow_blocked(false);
    run(0.1);
    check(s.follow_prompt() && std::abs((s.follow_prompt()->until - world.now) - left) < 0.3, "follow: its clock stood still");
    // A answers; the lobby never sees the press, until the pad was up once.
    run(0.7);
    pad = kA;
    run(0.05);
    check(!s.follow_prompt(), "follow: A closes it");
    run(0.2);
    check(last_op() == w::PartyOp{K::follow_yes, offer_id, ""} && ops() == 1, "follow: PARTY_OP follow_yes");
    // The lobby's menu does not take that A (the fake gate's destination list would depart).
    b.engine.gate_menu = true;
    run(0.5);
    check(b.engine.gate_confirms == 0 && b.engine.gate_menu, "follow: the answering A never reaches the lobby");
    b.engine.gate_menu = false;
    pad = 0;
    run(0.2);
    check(chat_count(s, stayed) == 0, "follow: no chat line after Follow");
    // B stays, with the line; the time running out too.
    offer();
    run(0.8);
    tap(kB);
    check(!s.follow_prompt() && last_op() == w::PartyOp{K::follow_no, offer_id, ""} && chat_count(s, stayed) == 1, "follow: B stays");
    offer();
    run(20.5);
    check(!s.follow_prompt() && last_op() == w::PartyOp{K::follow_no, offer_id, ""} && chat_count(s, stayed) == 2, "follow: 20 seconds stay");
    // The relay closes it: no answer.
    offer();
    check(s.follow_prompt() != nullptr, "follow: shown again");
    const auto before = ops();
    follow({O::offer_closed, offer_id, 0, 0, 0, 0, R::not_out, 0, "", ""});
    check(!s.follow_prompt() && ops() == before && chat_count(s, stayed) == 2, "follow: closed by the relay");
    // Switched off: answered at once, with the line.
    s.set_follow_popup(false);
    offer();
    run(0.2);
    check(!s.follow_prompt() && last_op() == w::PartyOp{K::follow_no, offer_id, ""} && chat_count(s, stayed) == 3, "follow: the popup switched off");
    s.set_follow_popup(true);
    // The D-pad is the popup's cursor: a direction still held when A or B answers never reaches the lobby either (there
    // Left and Right change the weapon, Down opens the fast travel); pressed again it does.
    for (const auto held : {dw4::pad_button::right, dw4::pad_button::left, kDown, kUp}) {
        const std::string what = "follow: direction " + std::to_string(held);
        offer();
        run(0.8);
        pad = held;
        run(0.1);
        pad = held | kA;
        run(0.1);
        check(!s.follow_prompt(), what + ": A answers while it is held");
        pad = held;
        run(0.3);
        check(b.engine.gate_previous == 0, what + ": held on, the lobby sees no button");
        pad = 0;
        run(0.1);
        pad = held;
        run(0.1);
        check(b.engine.gate_previous == held, what + ": a new press is the lobby's");
        pad = 0;
        run(0.1);
    }
    s.take_notices();

    // *Join* on the Party page and its greys.
    check(s.party_join_grey(258).empty() && s.party_join_grey(99) == "That player is not in your party.", "follow: who can be joined");
    check(!s.follow_join(2) && s.follow_join(258), "follow: Join kim, never oneself");
    run(0.2);
    check(last_op() == w::PartyOp{K::follow_join, 258, ""}, "follow: PARTY_OP follow_join");
    const auto status = [&](S state) { follow({O::status, 40, 258, 0, 0, std::uint8_t(state), R::none, 90, "kim", "stag0201"}); };
    const std::pair<S, const char*> lines[] = {{S::waiting, "Following kim. Waiting until the way is free..."},
                                               {S::boss, "Following kim. Waiting for the end of the boss fight..."},
                                               {S::menu, "Following kim. Waiting for kim's START menu..."},
                                               {S::leaving, "On the way to kim..."},
                                               {S::joining, "On the way to kim..."},
                                               {S::no_slot, "Following kim. Waiting for a free place..."},
                                               {S::nobody_alive, "Following kim. Everyone there is defeated..."},
                                               {S(42), "Following kim. Waiting until the way is free..."}};
    for (const auto& [state, line] : lines) {
        status(state);
        check(s.follow_request() && s.follow_line() == line, std::string("follow: ") + line);
    }
    check(s.party_join_grey(4) == "You're already following someone." && s.party_join_grey(258).empty(), "follow: one at a time");
    offer();
    check(!s.follow_prompt(), "follow: no popup while a request runs");
    follow({O::offer_closed, offer_id, 0, 0, 0, 0, R::not_out, 0, "", ""});
    status(S::leaving);
    check(!s.follow_cancel(), "follow: no cancel on the way");
    status(S::waiting);
    check(s.follow_cancel(), "follow: Cancel");
    run(0.2);
    check(last_op() == w::PartyOp{K::follow_cancel, 0, ""}, "follow: PARTY_OP follow_cancel");
    follow({O::end, 40, 258, 0, 0, 0, R::cancelled, 0, "kim", ""});
    check(!s.follow_request() && s.follow_line().empty() && s.take_notices().empty(), "follow: cancelled says nothing");
    check(s.follow_join_leader(), "follow: the leader");
    run(0.2);
    check(last_op() == w::PartyOp{K::follow_join, 0, ""}, "follow: PARTY_OP follow_join the leader");
    // A refusal before a request, and every text.
    follow({O::end, 0, 258, 0, 0, 0, R::full, 0, "kim", ""});
    check(has_notice(s.take_notices(), "kim's instance is full.") && chat_count(s, "kim's instance is full.") == 1, "follow: END's toast and line");
    const std::pair<R, const char*> texts[] = {{R::arrived, ""}, {R::cancelled, ""}, {R::not_in_party, "You're no longer in a party with Kim."},
        {R::not_out, "Kim is not out in a field or dungeon."}, {R::offline, "Kim is offline."}, {R::full, "Kim's instance is full."},
        {R::removed, "You were removed from that instance. Try again later."}, {R::not_available, "You can't join Kim right now."},
        {R::other_data, "Your game data differs from Kim's."}, {R::already_there, "You're already in Kim's instance."},
        {R::others_with_you, "Others play in your instance. Go back to the lobby first."}, {R::guest_elsewhere, "Leave this instance first."},
        {R::busy, "You can't travel right now."}, {R::timed_out, "Kim could not take you in time. Try Join again."},
        {R::too_long, "Kim has been on this floor too long. Join after the next stage change."}, {R::failed, "Joining Kim failed."},
        {R::moved_on, "Kim moved on. Try Join again."}, {R::yourself, "You can't follow yourself."}, {R(77), "You can't join Kim right now."}};
    for (const auto& [reason, text] : texts)
        check(Session::follow_end_text(reason, "Kim", false) == text, "follow: the text of reason " + std::to_string(int(reason)));
    check(Session::follow_end_text(R::not_in_party, "Kim", true) == "That player is not in your party.", "follow: refused at the start");

    // DEPART: only the running request, in this hub visit, and while the player is free.
    status(S::waiting);
    const auto depart = [&](std::uint32_t id, std::uint32_t visit) { follow({O::depart, id, 0, s.inst(), visit, 0, R::none, 0, "", ""}); };
    const auto moved = [&](std::uint32_t id) { return last_op() == w::PartyOp{K::follow_moved, id, ""} && b.engine.homes == 0; };
    depart(41, s.visit());
    run(0.1);
    check(moved(41), "follow: DEPART for another request: moved");
    depart(40, s.visit() + 1);
    run(0.1);
    check(moved(40), "follow: DEPART for another visit: moved");
    const auto count = ops();
    b.engine.figure_busy = true;
    depart(40, s.visit());
    run(0.1);
    check(moved(40) && ops() == count + 1, "follow: DEPART while busy: moved");
    b.engine.figure_busy = false;
    status(S::leaving);
    depart(40, s.visit());
    check(ops() == count + 1 && b.engine.homes == 1, "follow: DEPART leaves the lobby");
    check(world.run_until(5, [&] { return world.hub.log_lines.size() && world.hub.log_lines.back().find("dissolve lee") == 0; }),
          "follow: its barrier names the lobby (the relay answers it with the JOIN)");

    // A new connection starts empty.
    status(S::waiting);
    world.hub.drop(2);
    run(0.5);
    check(s.follow_line().empty(), "follow: no line while the link is down");
    s.attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    run(0.5);
    check(!s.follow_request() && !s.follow_prompt(), "follow: a new connection starts empty");

    // The server does not take the running game back (a trade on the website meanwhile): out of the world with a text that says what to do.
    world.hub.drop(2);
    run(0.5);
    world.hub.refuse_hello = "ERR ticket\n";
    s.attach(world.hub.connect(2, "lee"), world.now, "t-lee-3");
    run(0.5);
    check(s.closed() && s.close_reason().find("a trade. Press Play again") != std::string::npos, "ERR ticket at a reconnect: load the character again");
}

// The server was updated while the game ran and speaks another protocol: its
// relay says so at the reconnect (WorldService.TicketAsync lets such a game get
// that far). The session ends with a text, alone and in a group, whose member
// stands still until then.
void outdated_at_a_reconnect() {
    for (const bool grouped : {false, true}) {
        const std::string name = grouped ? "outdated, in a group: " : "outdated, alone: ";
        World world;
        world.hub.co_arrival_hold = grouped ? 3.0 : 0.2;
        world.hub.suggested_delay = 6;
        auto& a = world.add("kim", 1);
        if (grouped) {
            co_arrive(world, a, world.add("lee", 2));
        } else {
            a.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
            check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), name + "in the field");
        }
        world.run(0.5);
        world.hub.drop(1);
        world.run(1.0);
        check(a.session->wants_transport() && !a.session->closed() && a.session->mode() == (grouped ? Mode::lost : Mode::solo), name + "it reconnects");
        world.hub.refuse_hello = "ERR protocol\n";
        a.session->attach(world.hub.connect(1, "kim"), world.now, "t-kim-2");
        world.run(0.5);
        check(a.session->closed(), name + "the session ends");
        check(a.session->close_reason().find("needs an update") != std::string::npos, name + "with a text that says why");
    }
}

// An END on the way: the failed join's own notices stay away until the way
// home is over (the player read END's text); the next failed join speaks again.
void follow_end_is_quiet() {
    for (const bool quiet : {false, true}) {
        World world;
        world.hub.co_arrival_hold = 0.5;
        world.hub.suggested_delay = 4;
        auto& a = world.add("kim", 1);
        a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "quiet: A in stag0101");
        world.run(4);
        world.hub.state_delay = 3.0;
        auto& b = world.add("lee", 2);
        b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(10, [&] { return b.session->mode() == Mode::waiting_state; }), "quiet: B waits for A's state");
        b.session->take_notices();
        const auto send = [&](const w::Follow& m) { world.hub.send(2, w::Type::follow, w::encode(m), world.now); };
        if (quiet) {
            send({w::FollowOp::status, 5, 1, 0, 0, std::uint8_t(w::FollowState::joining), w::FollowReason::none, 0, "kim", "stag0101"});
            send({w::FollowOp::end, 5, 1, 0, 0, 0, w::FollowReason::moved_on, 0, "kim", ""});
        }
        world.hub.shape_ok = [](std::uint32_t member, w::BarrierOk& ok) {
            if (member == 2 && ok.decision == w::Decision::new_instance) ok.notice = w::Notice::join_failed;
        };
        const auto a_tick = a.session->tick();
        a.input = [a_tick](const fake::Client& c) -> std::uint32_t {
            return c.engine.stage() == "stag0101" && c.session->tick() == a_tick + 30 ? fake::kExitButton : 0u;
        };
        check(world.run_until(10, [&] { return b.session->mode() == Mode::solo && b.engine.restores >= 1; }), "quiet: B falls back");
        const auto notices = b.session->take_notices();
        check(has_notice(notices, "on your own") != quiet && has_notice(notices, "kim moved on. Try Join again.") == quiet,
              quiet ? "quiet: only END's text" : "quiet: an ordinary failed join says it");
    }
}

// 3.7: the loading screen's line says whose quest it is: theirs for
// a player on none, the own one (whatever theirs is) for a player on one.
void other_context_notice() {
    for (const auto& [context, names, text] :
         {std::tuple<std::uint64_t, std::vector<std::string>, std::string>{0, {"kim"}, "kim is on a quest; you play this stage on your own."},
          {0, {"kim", "rin"}, "kim and rin are on a quest; you play this stage on your own."},
          {0, {}, "The group is on a quest; you play this stage on your own."},
          {4, {"kim"}, "You are on a quest, and kim is not at the same point of it; you play this stage on your own."},
          {4, {}, "You are on a quest, and the group is not at the same point of it; you play this stage on your own."}}) {
        World world;
        world.hub.co_arrival_hold = 0.2;
        auto& a = world.add("lee", 2);
        a.engine.context = context;
        const auto said = names;
        world.hub.shape_ok = [said](std::uint32_t, w::BarrierOk& ok) {
            if (ok.decision != w::Decision::new_instance) return;
            ok.notice = w::Notice::other_context;
            ok.names = said;
        };
        a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "notice: in stag0101 alone");
        check(has_notice(a.session->take_notices(), text), "notice: \"" + text + "\"");
    }
}

// Protocol 58, the START window makes way (Session::menu_yield): a due JOIN or
// the relay's KNOCK backs a lone member out of its own window with B presses
// of its own pad, and START does not open it again meanwhile. Everything goes
// through the recorded pads: the joiner replays the same window closing.
void menu_yields() {
    using O = w::FollowOp;
    constexpr auto kStart = dw4::pad_button::start, kB = dw4::pad_button::b;
    // The JOIN decided before anybody knew of the window (no KNOCK): A opens it three pages deep and stays in it.
    {
        World world;
        world.hub.co_arrival_hold = 0.5;
        world.hub.suggested_delay = 4;
        auto& a = world.add("kim", 1);
        a.engine.status_pages = 3;
        a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "yield: A in stag0101");
        world.run(3);
        const auto open_at = a.session->tick() + 5;
        a.input = press_in({{"stag0101", open_at}}, kStart);
        world.run(1);
        check(a.engine.shared_status_open() && a.engine.status_opens == 1, "yield: A's START window is open");
        world.run(3);
        check(a.engine.status_depth_ == 3, "yield: nobody waits, the window stays");
        auto& b = world.add("lee", 2);
        b.engine.status_pages = 3;
        b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(20, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed && b.session->present() == 3; }),
              "yield: B joins although A never touched the window");
        check(a.engine.status_opens == 1 && !a.engine.shared_status_open() && has_notice(a.session->take_notices(), "A player is joining you."),
              "yield: the window closed, A is told once");
        world.run(5);
        check(world.hub.netfp_mismatches == 0 && world.hub.netfp_compared >= 2, "yield: B replayed the same closing (equal fingerprints)");
    }
    // The KNOCK, alone in the field.
    World world;
    auto& a = world.add("kim", 1);
    auto& s = *a.session;
    a.engine.status_pages = 2;
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && s.mode() == Mode::solo; }), "knock: A in stag0101");
    world.run(3);
    const auto knock = [&](std::uint32_t inst, std::uint32_t visit) {
        world.hub.send(1, w::Type::follow, w::encode(w::Follow{O::knock, 0, 258, inst, visit, 1, w::FollowReason::none, 0, "lee", ""}), world.now);
    };
    std::uint32_t held = 0;
    a.input = [&held](const fake::Client&) { return held; };
    const auto tap = [&](std::uint32_t button) {
        held = button;
        world.run(0.1);
        held = 0;
        world.run(0.1);
    };
    tap(kStart);
    check(a.engine.status_depth_ == 2, "knock: the window is open");
    knock(s.inst(), s.visit() + 1);
    knock(s.inst() + 1, s.visit());
    world.run(2);
    check(a.engine.status_depth_ == 2, "knock: a KNOCK for another stage group changes nothing");
    s.take_notices();
    knock(s.inst(), s.visit());
    world.run(1.5);
    check(!a.engine.shared_status_open() && has_notice(s.take_notices(), "lee is joining you."), "knock: the window closed, with who waits");
    // Still wanted: START is masked out, everything else goes through.
    knock(s.inst(), s.visit());
    world.run(0.1);
    held = kStart | kB;
    world.run(3.5);
    check(a.engine.status_opens == 1, "knock: START opens nothing while somebody waits, nor by the same press afterwards");
    held = 0;
    world.run(0.2);
    tap(kStart);
    check(a.engine.status_opens == 2 && a.engine.shared_status_open(), "knock: the next press after it opens the window again");
    // At most 15 s: then the pad is the player's until 5 s without a wish.
    a.engine.status_depth_ = 1000;
    for (int i = 0; i < 8; ++i) {
        knock(s.inst(), s.visit());
        world.run(2);
    }
    const int depth = a.engine.status_depth_;
    check(depth < 990 && depth > 960, "knock: B every half second (" + std::to_string(1000 - depth) + " pages)");
    knock(s.inst(), s.visit());
    world.run(2);
    check(a.engine.status_depth_ == depth, "knock: after 15 s the player's own pad");
    world.run(9);
    knock(s.inst(), s.visit());
    world.run(1);
    check(a.engine.status_depth_ < depth, "knock: and again after 5 s without a wish");
    world.run(4);
    // Another program of the window (a shop) is not closed.
    a.engine.status_depth_ = 0;
    a.engine.shop_open = true;
    const auto state = a.engine.frame_;
    s.take_notices();
    world.run(6);
    knock(s.inst(), s.visit());
    held = dw4::pad_button::x;
    world.run(1);
    held = 0;
    check(a.engine.frame_ > state && s.take_notices().empty(), "knock: a shop window keeps the player's pad");
}

// Round I1a's review: *Leave instance* while the INTENT cannot go is kept and
// sent once it can: at a barrier (sent in the next stage), and for an engine
// playing on apart from its instance after a reconnect (the relay files its
// INTENT under the home instance and ignores it) until its next stage. The
// host's countdown is a running line, not a toast every few seconds; the
// instance's end takes such an engine home by itself (19.6.10: WORLD_NOTICE
// ended, as no stage group of the instance sends it HOME).
void leave_and_end_in_world() {
    {
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 6;
        auto& b = guest_of_nine(world);
        b.input = press_in({{"stag0101", b.session->tick() + 30}}, fake::kExitButton);
        check(world.run_until(5, [&] { return b.session->mode() == Mode::parked; }), "B parked at its field exit");
        check(!b.session->leave_instance(true) && !b.session->leave_pending(), "idle return never queues across a floor change");
        check(b.session->leave_instance() && b.session->leave_pending(), "the leave is kept while parked");
        check(has_notice(b.session->take_notices(), "You leave the instance as soon as this stage allows it."), "B is told");
        world.run(0.1);
        check(world.hub.leave_intents == 0, "no INTENT at the barrier");
        check(world.run_until(10, [&] { return b.engine.stage() == "stag0102" && world.hub.leave_intents == 1; }), "the INTENT goes in the next stage");
        check(!b.session->leave_pending(), "sent once");
    }
    {
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 6;
        auto& b = guest_of_nine(world);
        // A reconnect the relay does not resume, its WELCOME still naming the instance: B plays on apart from it.
        world.hub.welcome_wid[2] = 7;
        world.hub.wid_forgotten.insert(2);
        world.hub.drop(2);
        world.run(1.0);
        b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
        world.run(1.0);
        check(b.session->mode() == Mode::solo && b.session->wid() == 7 && b.engine.stage() == "stag0101", "B plays on apart from its instance");
        b.session->take_notices();
        check(!b.session->leave_instance(true) && !b.session->leave_pending(), "idle return waits for a connected instance");
        check(b.session->leave_instance() && b.session->leave_pending(), "the leave is kept");
        world.run(0.5);
        check(world.hub.leave_intents == 0, "no INTENT the relay would ignore");
        world.hub.send(2, w::Type::world_notice, w::encode(w::WorldNotice{w::NoticeKind::host_away, 9, "kim", 52, {}}), world.now);
        world.run(0.3);
        const auto status = b.session->overlay(world.now).status;
        check(status.find("kim lost the connection. Waiting for kim... 5") == 0, "the host's countdown is a running line: " + status);
        check(!has_notice(b.session->take_notices(), "lost the connection"), "not a toast");
        world.hub.send(2, w::Type::world_notice, w::encode(w::WorldNotice{w::NoticeKind::ended, 9, "kim", std::uint32_t(w::EndReason::host_lost), {}}),
                       world.now);
        world.run(0.3);
        check(b.session->overlay(world.now).status.empty(), "the countdown ends");
        check(has_notice(b.session->take_notices(), "kim did not come back. The instance ends."), "B is told");
        check(world.run_until(20, [&] { return b.engine.stage() == "stagml11" && b.session->mode() == Mode::solo && b.session->wid() == 0; }),
              "B took the home departure itself");
        check(b.session->holds_own_story() && value(b.engine.story.flags, 19) == 0 && value(b.engine.story.flags, 20) == 1 && !b.session->leave_pending() &&
                  world.hub.leave_intents == 0,
              "home on the own story; the kept leave is done");
    }
}

// Round I1b's go along (docs/SEAMLESS.md 19.30.7), the client side: a GO
// stamped in a sealed group of two departs the going slot on both machines at
// one tick (a fork; the other copy stays); two GOs of one step make one
// Engine::online_go with their mask (applied one by one, the first fork left
// the second slot behind); a GO held by an open prompt expires after 300
// ticks on both machines and the goer withdraws; a solo leader's GO comes
// through JOIN_REQ go; the offers, the notice's wait, INTENT 4 and its
// withdraw, the refusals' texts; STATE's flag 16 (no living member).
void go_along_session() {
    {
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        co_arrive(world, a, b);
        world.run(3);
        const int bs = b.session->own_slot();
        world.hub.stamp_go(2, "dng101b1", 0);
        check(world.run_until(5, [&] { return !a.engine.go_calls.empty() && !b.engine.go_calls.empty(); }), "the GO reached both engines");
        check(a.engine.go_calls.size() == 1 && b.engine.go_calls.size() == 1 && a.engine.go_calls[0].mask == (1u << bs) &&
                  b.engine.go_calls[0].mask == (1u << bs) && a.engine.go_calls[0].frame == b.engine.go_calls[0].frame &&
                  a.engine.go_calls[0].stage == "dng101b1",
              "one call with B's slot, at the same frame on both");
        check(b.engine.gos == 1 && a.engine.gos == 0, "B's copy departs, A's stays");
        check(b.session->go_state() == GoState::going, "B is going along");
        check(world.run_until(10, [&] { return b.engine.stage() == "dng101b1"; }), "B arrived at the GO's stage as named");
        check(a.engine.stage() == "stag0101" && a.engine.present_ == (1u << a.session->own_slot()), "A plays on alone in stag0101");
        check(b.session->go_state() == GoState::none, "B's request is done at its barrier");
    }
    {
        // Two GOs of one step: one call with both slots (the group move, no fork).
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        co_arrive(world, a, b);
        world.run(3);
        auto& inst = world.hub.instances[world.hub.members[1].inst];
        const std::uint32_t j = inst.next_seal + 8;
        for (const std::uint32_t id : {1u, 2u}) {
            w::Event go{w::EventKind::go};
            go.slot = std::uint8_t(world.hub.members[id].slot);
            go.stage = "dng101b1";
            inst.events[j].push_back(go);
        }
        check(world.run_until(5, [&] { return !a.engine.go_calls.empty() && !b.engine.go_calls.empty(); }), "the GOs reached both engines");
        check(a.engine.go_calls.size() == 1 && a.engine.go_calls[0].mask == 0b11 && b.engine.go_calls.size() == 1 && b.engine.go_calls[0].mask == 0b11,
              "one Engine::online_go with both slots");
        check(a.engine.gos == 1 && b.engine.gos == 1, "both copies depart together");
    }
    {
        // A GO that waits 300 ticks for a membership-safe step expires on both machines.
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        co_arrive(world, a, b);
        world.run(3);
        const std::uint32_t at = a.session->tick() + 20;
        a.input = [at](const fake::Client& c) -> std::uint32_t { return c.session->tick() == at ? fake::kPromptButton : 0u; };
        check(world.run_until(5, [&] { return a.engine.prompt_owner_ >= 0 && b.engine.prompt_owner_ >= 0; }), "A's prompt is open on both");
        b.session->take_notices();
        const auto stamp = world.hub.stamp_go(2, "dng101b1", 0);
        check(world.run_until(12, [&] { return b.session->tick() > stamp + dw4::engine::kGoExpiryTicks + 5 && a.session->tick() > stamp + dw4::engine::kGoExpiryTicks + 5; }),
              "300 ticks past the stamp");
        check(a.engine.go_calls.empty() && b.engine.go_calls.empty(), "the GO never applied");
        check(has_notice(b.session->take_notices(), "Couldn't go along: a scene here took too long."), "B is told");
        check(!world.hub.go_intents.empty() && world.hub.go_intents.back().first == "lee" &&
                  world.hub.go_intents.back().second.argument == w::kGoEndedArgument,
              "B reports its GO ended (INTENT 4, -1)");
        a.input = [](const fake::Client&) -> std::uint32_t { return fake::kAnswerButton; };
        world.run(1);
        a.input = nullptr;
        world.run(1);
        check(a.engine.go_calls.empty() && b.engine.go_calls.empty() && a.engine.prompt_owner_ < 0, "the prompt closed; the expired GO stays gone");
        check(a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed && a.engine.stage() == "stag0101", "both play on");
    }
    {
        // A solo leader's GO through JOIN_REQ kind go.
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 4;
        auto& b = guest_of_nine(world);
        world.run(2.0);
        check(b.session->mode() == Mode::solo, "B leads its stage group alone");
        world.hub.ask_go(2, "dng101b1", 0, world.now);
        check(world.run_until(20, [&] { return b.engine.stage() == "dng101b1"; }), "B took the GO's departure from the one sealed tick J");
        check(b.engine.go_calls.size() == 1 && b.engine.gos == 1, "one GO");
    }
    {
        // The side rule (W31d): a defeated partner goes along with the last living member (the group move, no game over);
        // a GO for a defeated slot does nothing on every machine ("Couldn't go along: you were defeated.", the withdraw).
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        co_arrive(world, a, b);
        world.run(3);
        const std::uint8_t abit = std::uint8_t(1u << a.session->own_slot()), bbit = std::uint8_t(1u << b.session->own_slot());
        a.engine.dead = b.engine.dead = abit;
        world.hub.stamp_go(2, "dng101b1", 0);
        check(world.run_until(5, [&] { return a.engine.gos == 1 && b.engine.gos == 1; }), "both copies depart: the defeated partner is taken along");
        check(a.engine.go_calls.size() == 1 && a.engine.go_calls[0].mask == bbit, "the GO named only the living member");
        World other;
        other.hub.co_arrival_hold = 3.0;
        other.hub.suggested_delay = 6;
        auto& c = other.add("kim", 1);
        auto& d = other.add("lee", 2);
        co_arrive(other, c, d);
        other.run(3);
        d.session->take_notices();
        const std::uint8_t dbit = std::uint8_t(1u << d.session->own_slot());
        c.engine.dead = d.engine.dead = dbit;
        other.hub.stamp_go(2, "dng101b1", 0);
        check(other.run_until(5, [&] { return !c.engine.go_calls.empty() && !d.engine.go_calls.empty(); }), "the GO reached both");
        check(c.engine.gos == 0 && d.engine.gos == 0, "the GO did nothing on either machine");
        other.run(0.3);
        check(has_notice(d.session->take_notices(), "Couldn't go along: you were defeated."), "the defeated member is told");
        check(!other.hub.go_intents.empty() && other.hub.go_intents.back().second.argument == w::kGoEndedArgument, "and reports it (-1)");
    }
    {
        // Round I1b's scenario hooks (W31d, W31i): a TEST defeat right before a GO at its tick makes the GO do nothing on
        // both machines; a TEST busy at the GO's tick holds it past its expiry. Development builds apply TEST events,
        // the others skip them (the GO then runs).
        for (const auto hook : {w::TestHook::defeat, w::TestHook::busy}) {
            World world;
            world.hub.co_arrival_hold = 3.0;
            world.hub.suggested_delay = 6;
            auto& a = world.add("kim", 1);
            auto& b = world.add("lee", 2);
            co_arrive(world, a, b);
            world.run(3);
            b.session->take_notices();
            const auto test_at = world.hub.stamp_test(2, hook, hook == w::TestHook::busy ? 600 : 0);
            const auto go_at = world.hub.stamp_go(2, "dng101b1", 0);
            check(test_at == go_at, "the TEST event and the GO share their tick");
            world.run(8);
#ifdef DW4_ONLINE_DEV
            check(a.engine.test_calls.size() == 1 && b.engine.test_calls.size() == 1 && a.engine.test_calls[0].frame == b.engine.test_calls[0].frame &&
                      a.engine.test_calls[0].slot == b.session->own_slot(),
                  "the TEST event applied once on both machines at the same frame");
            check(a.engine.gos == 0 && b.engine.gos == 0, "the GO did nothing / never applied on either machine");
            if (hook == w::TestHook::defeat)
                check(has_notice(b.session->take_notices(), "Couldn't go along: you were defeated."), "the fallen member is told");
            else
                check(a.engine.go_calls.empty() && b.engine.go_calls.empty() &&
                          has_notice(b.session->take_notices(), "Couldn't go along: a scene here took too long."),
                      "the busy group let the GO expire on both machines");
#else
            check(a.engine.test_calls.empty() && b.engine.test_calls.empty(), "a release build skips the TEST event");
            check(b.engine.gos == 1, "and the GO runs");
#endif
        }
    }
    {
        // Release 0.2.6, the GM tools (GM3a): a STAFF event reaches both engines once, at its tick and the same frame, with its
        // payload, and never waits behind a membership event (a GO the busy hook holds; development builds).
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        co_arrive(world, a, b);
        world.run(3);
        b.session->take_notices();
#ifdef DW4_ONLINE_DEV
        const auto busy_at = world.hub.stamp_test(2, w::TestHook::busy, 600);
        const auto go_at = world.hub.stamp_go(2, "dng101b1", 0);
#endif
        const auto staff_at = world.hub.stamp_staff(2, 77, 1, {0, 10, 50, 2});
#ifdef DW4_ONLINE_DEV
        check(busy_at == staff_at && go_at == staff_at, "the busy hook, the GO and the STAFF event share their tick");
#else
        (void)staff_at;
#endif
        world.run(2);
        check(a.engine.staff_calls.size() == 1 && b.engine.staff_calls.size() == 1, "the STAFF event reached both engines once");
        const auto& sa = a.engine.staff_calls[0];
        const auto& sb = b.engine.staff_calls[0];
        check(sa.frame == sb.frame && sa.late == 0 && sb.late == 0, "at its tick, at the same frame on both machines");
        check(sa.id == 77 && sa.slot == b.session->own_slot() && sa.op == 1 && sa.args == std::array<std::int32_t, 4>{0, 10, 50, 2} &&
                  sb.id == 77 && sb.args == sa.args,
              "with its id, slot, op and arguments");
#ifdef DW4_ONLINE_DEV
        check(a.engine.go_calls.empty() && b.engine.go_calls.empty(), "while the GO before it still waits");
#endif
    }
    {
        // The offers, the notice, INTENT 4, the withdraw and the refusals.
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 4;
        auto& b = guest_of_nine(world);
        world.run(2.0);
        b.session->take_notices();
        world.hub.send(2, w::Type::member_info, w::encode(w::MemberInfo{9, "kim", 12, 8}), world.now);
        w::Offer offer{3, w::OfferOp::open, w::Offer::notice, {9}, "dng101b1", 20, w::OfferClose::none};
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        world.run(0.3);
        check(b.session->go_offers().size() == 1 && b.session->go_offers()[0].id == 3, "the offer is kept");
        const auto shown = b.session->go_notices(world.now);
        check(shown.size() == 1 && b.session->go_notice_text(*shown[0]).find("kim went into dng101b1. Go along?") == 0,
              "the notice shows: " + (shown.empty() ? std::string("none") : b.session->go_notice_text(*shown[0])));
        check(b.session->go_row_text(b.session->go_offers()[0]) == "kim is in dng101b1.", "the row");
        world.run(21);
        check(b.session->go_notices(world.now).empty() && b.session->go_offers().size() == 1, "after 20 s the notice is gone, the offer stays");
        check(b.session->go_along(3), "A goes along");
        world.run(0.3);
        check(!world.hub.go_intents.empty() && world.hub.go_intents.back().second.kind == w::IntentKind::go_along &&
                  world.hub.go_intents.back().second.argument == 3,
              "INTENT 4 with the offer id");
        check(!b.session->go_along(3), "one request at a time");
        offer.op = w::OfferOp::changed;
        offer.flags = w::Offer::waiting;
        offer.stage = "dng101b2";
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        world.run(0.3);
        check(b.session->go_state() == GoState::waiting && b.session->go_line() == "Going along when kim's floor is ready...",
              "the waiting line: " + b.session->go_line());
        check(b.session->go_row_text(b.session->go_offers()[0]) == "kim is in dng101b2 now.", "the entrants moved deeper");
        check(b.session->go_notices(world.now).empty(), "a change makes no notice");
        offer.flags = w::Offer::waiting | w::Offer::boss;
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        world.run(0.3);
        check(b.session->go_line() == "kim is in a boss fight. Going along when it ends.", "the boss line");
        check(b.session->cancel_go_along(), "Cancel");
        world.run(0.3);
        check(world.hub.go_intents.back().second.argument == 0 && b.session->go_state() == GoState::none, "the withdraw");
        check(b.session->go_along(3), "A again");
        world.run(0.3);
        world.hub.send(2, w::Type::world_notice,
                       w::encode(w::WorldNotice{w::NoticeKind::go_refused, 9, "kim", std::uint32_t(w::GoRefused::busy), "dng101b2"}), world.now);
        world.run(0.3);
        check(has_notice(b.session->take_notices(), "Couldn't go along: kim's floor stayed busy.") && b.session->go_state() == GoState::none,
              "the refusal's text, the request ends");
        offer.op = w::OfferOp::closed;
        offer.flags = 0;
        offer.close = w::OfferClose::left;
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        world.run(0.3);
        check(b.session->go_offers().size() == 1 && !b.session->go_offers()[0].open &&
                  b.session->go_row_text(b.session->go_offers()[0]) == "kim left dng101b2.",
              "the closing line in the box");
        world.run(3.5);
        check(b.session->go_offers().empty(), "gone after 3 s");
        // A notice waits while the member is defeated; B closes another one with B.
        b.engine.dead = std::uint8_t(1u << b.session->own_slot());
        w::Offer second{4, w::OfferOp::open, w::Offer::notice, {9}, "dng101b1", 20, w::OfferClose::none};
        world.hub.send(2, w::Type::offer, w::encode(second), world.now);
        world.run(1.0);
        check(b.session->go_notices(world.now).empty() && b.session->go_grey(b.session->go_offers()[0]) == "(defeated)", "no notice while defeated");
        const bool flagged = std::any_of(world.hub.states.begin(), world.hub.states.end(),
                                         [](const auto& s) { return s.first == "lee" && (s.second.flags & w::state_flag::no_living); });
        check(flagged, "STATE flag 16: no living member");
        b.engine.dead = 0;
        world.run(0.5);
        check(b.session->go_notices(world.now).size() == 1, "the notice shows once B lives again");
        b.session->close_go_notices(4);
        check(b.session->go_notices(world.now).empty(), "B closed it");
        offer.op = w::OfferOp::changed;
        second.op = w::OfferOp::changed;
        second.entrants = {9, 1};
        world.hub.send(2, w::Type::offer, w::encode(second), world.now);
        world.run(0.5);
        check(b.session->go_notices(world.now).empty() && b.session->go_offers().size() == 1, "no further notice for it, new entrants included");
    }
}

// A lone member in stag0101 of instance 7: its host (`host` 9: kim, a guest
// then; or itself) is set by every BARRIER_OK, as guest_of_nine.
fake::Client& lone_in_instance(World& world, std::uint32_t host) {
    world.hub.shape_ok = [host](std::uint32_t member, w::BarrierOk& ok) {
        if (ok.decision == w::Decision::dissolve) {
            ok.owner = member;
            ok.story_mode = w::StoryMode::replace;
            return;
        }
        ok.wid = 7;
        ok.host = host;
        ok.owner = host;
        ok.box = 1;
    };
    auto& b = world.add("lee", 2);
    b.input = press_in({{"stagis10", 20}, {"stagml11", 100}}, fake::kExitButton);
    check(world.run_until(20, [&] { return b.engine.stage() == "stag0101" && b.session->mode() == Mode::solo; }), "B in the field");
    world.hub.send(2, w::Type::member_info, w::encode(w::MemberInfo{9, "kim", 12, 8}), world.now);
    world.run(0.5);
    return b;
}

// Another exit before the stamped GO's step: the member's own prompt held the
// GO, and its Yes takes it elsewhere. The request ends on both sides, and the
// relay hears it before the BARRIER (its own floor would be taken for the GO's
// arrival). Also when the stamp came while the BARRIER was on its way. (Before:
// "Going along..." stayed until the member was home, and no other offer could
// be taken.)
void go_overtaken_session() {
    for (const bool crossed : {false, true}) {
        const std::string which = crossed ? "GO overtaken, stamped meanwhile: " : "GO overtaken: ";
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 4;
        auto& b = lone_in_instance(world, 9);
        b.input = nullptr;
        const auto offer = [&](std::uint16_t id, w::OfferOp op, std::uint8_t flags) {
            world.hub.send(2, w::Type::offer, w::encode(w::Offer{id, op, flags, {9}, "dng101b1", 20, w::OfferClose::none}), world.now);
            world.run(0.3);
        };
        offer(3, w::OfferOp::open, 0);
        check(b.session->go_along(3), which + "asked");
        offer(3, w::OfferOp::changed, w::Offer::waiting);
        if (!crossed) {
            b.engine.test_busy = 200; // (the prompt)
            offer(3, w::OfferOp::changed, w::Offer::stamped);
            world.hub.ask_go(2, "dng101b1", 0, world.now);
            world.run(1.0);
            check(b.session->go_state() == GoState::stamped && b.session->go_line() == "Going along..." && b.engine.go_calls.empty(), which + "the GO waits");
        }
        world.hub.answer_barriers = false;
        b.engine.go_stage_ = "stag0102";
        b.engine.go_at_ = b.engine.frame_ + 5;
        check(world.run_until(5, [&] { return b.session->mode() == Mode::parked; }), which + "the own exit");
        world.run(0.2);
        const auto line = [&](const std::string& text) {
            const auto& lines = world.hub.log_lines;
            return std::find(lines.begin(), lines.end(), text) - lines.begin();
        };
        const auto lines = std::ptrdiff_t(world.hub.log_lines.size());
        if (crossed) {
            offer(3, w::OfferOp::changed, w::Offer::stamped);
            check(b.session->go_state() == GoState::stamped, which + "the stamp comes at the barrier");
        } else {
            check(b.session->go_state() == GoState::none && b.session->go_line().empty(), which + "the request ends");
            check(line("go intent lee -1") < line("barrier lee stag0102") && line("barrier lee stag0102") < lines, which + "the relay hears it before the BARRIER");
        }
        world.hub.answer_barriers = true;
        check(world.run_until(10, [&] { return b.engine.stage() == "stag0102" && b.session->mode() == Mode::solo; }), which + "the next stage");
        world.run(6.0); // (longer than the GO would have waited)
        check(b.session->go_state() == GoState::none && b.session->go_line().empty() && b.engine.go_calls.empty(), which + "nothing is left of it");
        check(std::count(world.hub.log_lines.begin(), world.hub.log_lines.end(), "go intent lee -1") == 1, which + "told once");
        offer(4, w::OfferOp::open, 0);
        check(b.session->go_along(4), which + "another offer can be taken");
    }
}

// Round I1b's review (2026-11-12), the client's part: the host's question on
// the held GO screen, a Cancel that crossed the stamp, the client's own
// report of a GO that ended without a departure (-1), the membership events
// behind a GO, "went on to" and the late form of a notice that waited.
// Round I1b's integration review: the world's toasts (WORLD_NOTICE ended and
// left of one member, went_to with the floor, apart), a BARRIER_OK notice
// without names, and the go-along notice once answered.
void review_toasts() {
    {
        World world;
        world.hub.co_arrival_hold = 0.3;
        auto& b = guest_of_nine(world, 2, [](SessionConfig& c) {
            c.floor_name = [](std::string_view s) { return s == "dng101b2" ? std::string("Sand Labyrinth B2") : std::string(s); };
        });
        world.run(1.0);
        b.session->take_notices();
        world.hub.send(2, w::Type::member_info, w::encode(w::MemberInfo{9, "kim", 12, 8}), world.now);
        world.hub.send(2, w::Type::world_notice, w::encode(w::WorldNotice{w::NoticeKind::went_to, 9, "kim", 0, "dng101b2"}), world.now);
        world.run(0.2);
        auto told = b.session->take_notices();
        check(has_notice(told, "kim went to Sand Labyrinth B2."), "went_to names the floor");
        world.hub.send(2, w::Type::world_notice, w::encode(w::WorldNotice{w::NoticeKind::apart, 9, "kim", 0, {}}), world.now);
        world.run(0.2);
        told = b.session->take_notices();
        check(has_notice(told, "kim plays apart for now."), "apart: the member left the stage group, not the instance");
        // The host leaves: "kim left. The instance ends." once; the seat's
        // "kim left." right after says nothing new.
        world.hub.send(2, w::Type::world_notice,
                       w::encode(w::WorldNotice{w::NoticeKind::ended, 9, "kim", std::uint32_t(w::EndReason::host_left), {}}), world.now);
        world.hub.send(2, w::Type::world_notice, w::encode(w::WorldNotice{w::NoticeKind::left, 9, "kim", 0, {}}), world.now);
        world.run(0.2);
        told = b.session->take_notices();
        check(has_notice(told, "kim left. The instance ends.") && std::count(told.begin(), told.end(), std::string("kim left.")) == 0,
              "one toast for the host's leave");
    }
    {
        // A notice without names (W7e's fallback): "the group", never "Your friends is ...".
        World world;
        world.hub.shape_ok = [](std::uint32_t, w::BarrierOk& ok) {
            if (ok.decision != w::Decision::new_instance) return;
            ok.notice = w::Notice::join_failed;
            ok.names.clear();
        };
        auto& a = world.add("kim", 1);
        a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        std::vector<std::string> notices;
        world.run_until(10, [&] {
            for (auto& n : a.session->take_notices()) notices.push_back(n);
            return has_notice(notices, "failed");
        });
        check(has_notice(notices, "Joining the group failed; you play this stage on your own.") && !has_notice(notices, "Your friends"),
              "the fallback's notice without names");
    }
    {
        // The notice goes once answered: the own request's line stands where it was.
        World world;
        world.hub.co_arrival_hold = 0.3;
        auto& b = guest_of_nine(world);
        world.run(1.0);
        world.hub.send(2, w::Type::member_info, w::encode(w::MemberInfo{9, "kim", 12, 8}), world.now);
        w::Offer offer{5, w::OfferOp::open, w::Offer::notice, {9}, "dng101b1", 20, w::OfferClose::none};
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        world.run(0.3);
        check(b.session->go_notices(world.now).size() == 1, "the notice shows");
        check(b.session->go_along(5), "A goes along");
        check(b.session->go_notices(world.now).empty() && !b.session->go_line().empty(), "the notice gave way to the own request's line");
        check(b.session->cancel_go_along() && b.session->go_notices(world.now).size() == 1, "after Cancel the notice runs on");
    }
}

void go_along_review() {
    for (const bool host : {false, true}) {
        // A GO's barrier held over 10 s: the guest's B goes back to the lobby
        // at once; the host's B asks "End the instance for everyone?" first.
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 4;
        auto& b = lone_in_instance(world, host ? 2 : 9);
        check(b.session->is_host() == host, std::string("B is ") + (host ? "the host" : "a guest"));
        w::Offer offer{3, w::OfferOp::open, 0, {9}, "dng101b1", 20, w::OfferClose::none};
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        world.run(0.3);
        check(b.session->go_along(3), "A goes along");
        world.run(0.3);
        world.hub.wait_hold = 60; // (the GO's floor turns busy in the second of the departure)
        world.hub.ask_go(2, "dng101b1", 0, world.now);
        check(world.run_until(10, [&] { return b.session->mode() == Mode::parked; }), "B departed and waits at its barrier");
        world.run(11);
        const auto held = b.session->overlay(world.now);
        check(held.go_back && held.loading == "Waiting for kim's floor..." && held.go_back_line == "{B} Back to the lobby",
              "after 10 s: " + held.loading + " / " + held.go_back_line);
        const int leaves = world.hub.leave_intents;
        const bool sent = b.session->go_back_press(false, true);
        world.run(0.3);
        if (!host) {
            check(sent && world.hub.leave_intents == leaves + 1, "the guest's B leaves at once");
            continue;
        }
        check(!sent && world.hub.leave_intents == leaves, "the host's B only asks");
        check(b.session->overlay(world.now).go_back_line == "End the instance for everyone?   {A} Yes   {B} No",
              "the question: " + b.session->overlay(world.now).go_back_line);
        check(!b.session->go_back_press(false, true) && b.session->overlay(world.now).go_back_line == "{B} Back to the lobby",
              "B there keeps waiting");
        check(!b.session->go_back_press(false, true), "B asks again");
        check(!b.session->go_back_press(false, false), "nothing pressed: nothing");
        check(b.session->go_back_press(true, false), "A ends the instance");
        world.run(0.3);
        check(world.hub.leave_intents == leaves + 1, "one leave");
    }
    {
        // A Cancel that crossed the stamp: the relay's OFFER with flag 16
        // says the GO runs ("Going along..."); one it answered without flags
        // took the cancel. A GO whose step did nothing reports -1.
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 4;
        auto& b = lone_in_instance(world, 9);
        w::Offer offer{3, w::OfferOp::open, 0, {9}, "dng101b1", 20, w::OfferClose::none};
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        world.run(0.3);
        check(b.session->go_along(3) && b.session->cancel_go_along(), "A, then Cancel before the relay's answer");
        offer.op = w::OfferOp::changed;
        offer.flags = w::Offer::stamped;
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        world.run(0.3);
        check(b.session->go_state() == GoState::stamped && b.session->go_line() == "Going along...",
              "the cancel crossed the stamp: " + b.session->go_line());
        offer.flags = 0;
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        world.run(0.3);
        check(b.session->go_state() == GoState::none, "the relay holds no request any more");
        check(b.session->go_along(3) && b.session->cancel_go_along(), "A and Cancel again");
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now); // (the withdraw's answer: no flags)
        world.run(0.3);
        offer.flags = w::Offer::stamped;
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        world.run(0.3);
        check(b.session->go_state() == GoState::none, "after the withdraw's answer no stale flag takes it back");
    }
    {
        // The side rule's dropped own slot: the GO did nothing, the client
        // reports -1 (not 0, the player's Cancel).
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        co_arrive(world, a, b);
        world.run(3);
        a.engine.dead = b.engine.dead = std::uint8_t(1u << b.session->own_slot());
        world.hub.stamp_go(2, "dng101b1", 0);
        check(world.run_until(5, [&] { return !b.engine.go_calls.empty(); }), "the GO reached B");
        world.run(0.3);
        check(!world.hub.go_intents.empty() && world.hub.go_intents.back().second.argument == w::kGoEndedArgument, "B reports -1");
    }
    {
        // An INTENT behind a GO in the same step waits for a step its engine
        // allows (6.5): never in the leavers' copy, a step later in the
        // stayers'.
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        co_arrive(world, a, b);
        world.run(3);
        auto& inst = world.hub.instances[world.hub.members[1].inst];
        const std::uint32_t j = inst.next_seal + 8;
        w::Event go{w::EventKind::go};
        go.slot = std::uint8_t(world.hub.members[2].slot);
        go.stage = "dng101b1";
        w::Event intent{w::EventKind::intent};
        intent.slot = std::uint8_t(world.hub.members[1].slot);
        intent.intent_kind = std::uint8_t(w::IntentKind::go_without);
        inst.events[j].push_back(go);
        inst.events[j].push_back(intent);
        check(world.run_until(5, [&] { return a.engine.gos + b.engine.gos > 0 || !a.engine.go_calls.empty(); }), "the GO applied");
        world.run(1.0);
        check(b.engine.gos == 1 && b.engine.intents == 0, "the leavers' copy never applies the INTENT behind the GO (" + std::to_string(b.engine.intents) + ")");
        check(a.engine.intents == 1, "the stayers' copy applies it once its fork is reported (" + std::to_string(a.engine.intents) + ")");
    }
    for (const bool moved : {true, false}) {
        // The GO's barrier becomes a new stage group: "kim went on to
        // dng101b2." while the offer is open deeper; else "kim left dng101b1
        // before you arrived.".
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 4;
        auto& b = lone_in_instance(world, 9);
        w::Offer offer{3, w::OfferOp::open, 0, {9}, "dng101b1", 20, w::OfferClose::none};
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        world.run(0.3);
        check(b.session->go_along(3), "A goes along");
        world.hub.ask_go(2, "dng101b1", 0, world.now);
        offer.op = moved ? w::OfferOp::changed : w::OfferOp::closed;
        offer.flags = moved ? w::Offer::stamped : 0;
        offer.close = moved ? w::OfferClose::none : w::OfferClose::left;
        offer.stage = moved ? "dng101b2" : "dng101b1";
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        b.session->take_notices();
        check(world.run_until(15, [&] { return b.engine.stage() == "dng101b1" && b.session->mode() != Mode::parked; }), "B arrived");
        world.run(0.5);
        const auto notices = b.session->take_notices();
        const std::string want = moved ? "kim went on to dng101b2." : "kim left dng101b1 before you arrived.";
        check(has_notice(notices, want), "the arrival's line: " + want);
    }
    {
        // A notice that waited (B defeated) while the entrants moved deeper
        // shows the late form: where they are now.
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 4;
        auto& b = lone_in_instance(world, 9);
        b.engine.dead = std::uint8_t(1u << b.session->own_slot());
        w::Offer offer{3, w::OfferOp::open, w::Offer::notice, {9}, "dng101b1", 20, w::OfferClose::none};
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        world.run(0.5);
        check(b.session->go_notices(world.now).empty(), "no notice while defeated");
        offer.op = w::OfferOp::changed;
        offer.flags = 0;
        offer.stage = "dng101b2";
        world.hub.send(2, w::Type::offer, w::encode(offer), world.now);
        world.run(0.3);
        b.engine.dead = 0;
        world.run(0.5);
        const auto shown = b.session->go_notices(world.now);
        check(shown.size() == 1 && b.session->go_notice_text(*shown[0]) == "kim is in dng101b2. Go along?",
              "the late form: " + (shown.empty() ? std::string("none") : b.session->go_notice_text(*shown[0])));
    }
}

// The input delay a member needs so that its pads reach the server before
// their tick is sealed: two members co-arrive, then 20 s sealed play; late
// pads counted from the second second on. Returns the late fraction.
double late_fraction(double one_way, double jitter, int delay) {
    World world;
    world.hub.co_arrival_hold = 3.0;
    world.hub.latency = one_way;
    world.hub.jitter = jitter;
    world.hub.suggested_delay = delay;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    a.input = press_in({{"stagis10", 20}, {"stagml11", 100}}, fake::kExitButton);
    b.input = press_in({{"stagis10", 20}, {"stagml11", 120}}, fake::kExitButton);
    if (!world.run_until(30, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; })) return 1.0;
    world.run(1.0);
    const auto late0 = world.hub.late_pads;
    const auto t0 = a.session->tick();
    world.run(20.0);
    const double pads = 2.0 * double(a.session->tick() - t0);
    return pads > 0 ? double(world.hub.late_pads - late0) / pads : 1.0;
}

// The smallest delay without late pads for each one-way time and jitter, and
// what the design formula d = ceil((RTT + J) / field) gives; the client
// executes a tick one playout tick plus up to one host pass after it arrives.
// Round J's review, the client side of the checkpoints: a solo leader tells
// only its load end (no hash, nobody to compare with); every member's
// STATEHASH stays on the 600-tick raster, a classic joiner's too (it kept
// begin_visit's 600 and reported its first member tick, off the raster); a
// tick state writer's error stops the visit's reports instead of leaving the
// step (it closed every member's game in the same STATEHASH tick).
void checkpoint_reports() {
    World world;
    world.hub.checkpoints = true;
    auto& a = world.add("kim", 1);
    a.engine.tick_states = true;
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "A reaches stag0101 solo");
    world.run(11.5);
    check(a.session->tick() > 650, "A played past tick 600 alone");
    check(a.engine.tick_state_hashes == 0, "a solo leader computes no tick state hash");
    check(world.hub.statehashes.size() == 1 && (world.hub.statehashes[0].second.flags & w::StateHash::load_end_only) &&
              world.hub.statehashes[0].second.hash == 0 && world.hub.statehashes[0].second.load_end > 0,
          "a solo leader tells its load end once, without a hash (" + std::to_string(world.hub.statehashes.size()) + " reports)");
    auto& b = world.add("lee", 2);
    b.engine.tick_states = true;
    b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(20, [&] { return b.session->mode() == Mode::sealed && a.session->mode() == Mode::sealed; }), "B joins (classic)");
    check(b.session->tick() > 600 && b.session->tick() < 1200, "B became a member between 600 and 1200 (" + std::to_string(b.session->tick()) + ")");
    world.run(25);
    int from_a = 0, from_b = 0;
    for (const auto& [name, sh] : world.hub.statehashes) {
        if (sh.flags & w::StateHash::load_end_only) continue;
        check(sh.tick % 600 == 0, name + "'s STATEHASH of tick " + std::to_string(sh.tick) + " is on the raster");
        (name == "kim" ? from_a : from_b) += 1;
    }
    check(from_a >= 2 && from_b >= 2 && from_a == from_b, "both report every period (" + std::to_string(from_a) + ", " + std::to_string(from_b) + ")");
    const auto before = world.hub.statehashes.size();
    a.engine.tick_state_throws = b.engine.tick_state_throws = true;
    std::string error;
    try {
        world.run(25);
    } catch (const std::exception& e) {
        error = e.what();
    }
    check(error.empty(), "a tick state error stays in the session (" + error + ")");
    check(world.hub.statehashes.size() == before, "no STATEHASH after it in this visit");
    check(a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed && world.hub.netfp_mismatches == 0, "both play on together");
}

// Round J's review: after a READY the relay answers with the state again (a
// READY mismatch; from a checkpoint the classic state follows), the joiner
// catches up again and sends READY again (ready_sent_ stayed set: no READY,
// "Joining..." for good).
void ready_after_a_refused_ready() {
    World world;
    world.hub.refuse_ready = 1;
    auto& a = world.add("kim", 1);
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "A reaches stag0101 solo");
    world.run(4);
    auto& b = world.add("lee", 2);
    b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    const bool joined = world.run_until(30, [&] { return b.session->mode() == Mode::sealed && a.session->mode() == Mode::sealed; });
    check(world.hub.ready_refused == 1, "the first READY was answered with the state again");
    check(joined, "B sent READY again after the second catch-up and joined");
    check(b.engine.restores >= 2, "B restored the state twice");
}

// Protocol 48 (SEAMLESS.md 6.13.5): a checkpoint upload of tick T is followed
// by the donor's NETFP of the check tick T + kReadyCheckTicks - 1 (a joiner
// from that checkpoint names it in READY; on a multiple of 60 the ordinary
// NETFP is that report); no other NETFP leaves the 60-tick raster.
void checkpoint_check_tick() {
    World world;
    world.hub.checkpoints = true;
    auto& a = world.add("kim", 1);
    a.engine.tick_states = true;
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "A reaches stag0101 solo");
    world.run(2);
    auto& b = world.add("lee", 2);
    b.engine.tick_states = true;
    b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(20, [&] { return b.session->mode() == Mode::sealed && a.session->mode() == Mode::sealed; }), "B joins; both sealed");
    world.run(1);
    world.hub.netfps.clear();
    // (The last two asks 0.1 s apart: the second upload comes before the
    // first one's check tick, and both check NETFPs go out; lane jready's
    // review: one slot dropped the first.)
    for (const auto& [donor, wait] : std::initializer_list<std::pair<const char*, double>>{{"kim", 0.77}, {"lee", 0.77}, {"kim", 0.1}, {"kim", 0.77}}) {
        world.hub.ask_checkpoint(donor, world.now);
        world.run(wait);
    }
    world.run(1);
    check(world.hub.uploads.size() == 4, "four uploads (" + std::to_string(world.hub.uploads.size()) + ")");
    check(world.hub.uploads[3].second > world.hub.uploads[2].second && world.hub.uploads[3].second < w::check_tick(world.hub.uploads[2].second),
          "the fourth upload before the third one's check tick");
    for (const auto& [donor, tick] : world.hub.uploads) {
        const auto at = w::check_tick(tick);
        int from_donor = 0, from_other = 0;
        for (const auto& [name, n] : world.hub.netfps)
            if (n.tick == at) (name == donor ? from_donor : from_other) += 1;
        check(from_donor == 1, donor + "'s NETFP of the check tick " + std::to_string(at) + " of its upload of " + std::to_string(tick));
        check(from_other == (at % 60 == 0 ? 1 : 0), "the other's NETFP of " + std::to_string(at) + " only on the raster");
    }
    for (const auto& [name, n] : world.hub.netfps) {
        if (n.tick % 60 == 0) continue;
        bool upload = false;
        for (const auto& [donor, tick] : world.hub.uploads) upload = upload || (donor == name && w::check_tick(tick) == n.tick);
        check(upload, name + "'s NETFP of " + std::to_string(n.tick) + " off the raster is the check tick of its own upload");
    }
    check(world.hub.netfp_mismatches == 0, "no mismatch");
}

// Protocol 48, the joiner's side (SEAMLESS.md 6.13.5): a join from a fresh
// checkpoint of tick T catches up to the live tip within a few ticks, but its
// READY waits until it replayed the check tick T + kReadyCheckTicks - 1 and
// names it (or a later multiple of 60), so the relay compares the rebuild with
// the donor's NETFP of that tick (lane jready's review: only the real-client
// scenarios covered this side). Three joins, one after the other.
void checkpoint_join_ready_at_check_tick() {
    World world;
    world.hub.checkpoints = true;
    world.hub.checkpoint_joins = true;
    auto& a = world.add("kim", 1);
    a.engine.tick_states = true;
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "A reaches stag0101 solo");
    world.run(3);
    std::vector<fake::Client*> joiners;
    for (const auto* name : {"lee", "max", "ned"}) {
        auto& b = world.add(name, std::uint32_t(2 + joiners.size()));
        b.engine.tick_states = true;
        b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        joiners.push_back(&b);
        check(world.run_until(20, [&] { return b.session->mode() == Mode::sealed; }), std::string(name) + " joins from a checkpoint");
        world.run(1.5);
    }
    check(world.hub.uploads.size() == 3, "one upload per join (" + std::to_string(world.hub.uploads.size()) + ")");
    for (std::size_t n = 0; n < joiners.size() && n < world.hub.uploads.size(); ++n) {
        const auto& b = *joiners[n];
        const auto t = world.hub.uploads[n].second;
        const auto at = w::check_tick(t);
        check(b.engine.tick_state_applies == 1, b.name + " rebuilt from the checkpoint of " + std::to_string(t));
        const fake::Hub::ReadySeen* ready = nullptr;
        for (const auto& r : world.hub.readies)
            if (r.name == b.name) ready = &r;
        check(ready && ready->from_checkpoint, b.name + "'s READY from the checkpoint");
        if (!ready) continue;
        check(ready->tick == at || (ready->tick > at && ready->tick % 60 == 0),
              b.name + "'s READY names the check tick " + std::to_string(at) + " or a later multiple of 60 (" + std::to_string(ready->tick) + ")");
        // (In a sealed instance the READY may come before the donor's report:
        // the relay waits for it, ready_deferred.)
        int reports = 0, equal = 0;
        for (const auto& [name, report] : world.hub.netfps)
            if (name == "kim" && report.tick == ready->tick) {
                ++reports;
                equal += report.hash == ready->fingerprint ? 1 : 0;
            }
        check(reports == 1 && equal == 1, b.name + "'s READY of " + std::to_string(ready->tick) + " equals the donor's NETFP of that tick");
    }
    check(world.hub.netfp_mismatches == 0, "no mismatch");
}

// SEAMLESS.md 6.13.2: a tick state is taken between a step and its traversal,
// so a joiner makes it up before it replays the ticks from T. It was left to
// the host's next picture, and a joiner that read its state and those ticks
// in one pass (its load held it up) replayed them before any picture: a motion
// that began in that step ran one step late, and the joiner parted from its
// partners when it ended (scenario M1).
void checkpoint_join_in_one_pass() {
    for (const bool stalled : {false, true}) {
        const std::string name = stalled ? "state and ticks in one pass: " : "state and ticks as they come: ";
        World world;
        world.hub.checkpoints = world.hub.checkpoint_joins = true;
        auto& a = world.add("kim", 1);
        a.engine.tick_states = true;
        a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), name + "A reaches stag0101 solo");
        world.run(3);
        auto& b = world.add("lee", 2);
        b.engine.tick_states = true;
        b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        const auto sent = [&] {
            return std::any_of(world.hub.log_lines.begin(), world.hub.log_lines.end(),
                               [](const std::string& line) { return line.starts_with("checkpoint state for lee"); });
        };
        // (Pass by pass: B stands still from the state's way out on, a quarter of a second.)
        double stall = 0;
        const double end = world.now + 20;
        while (world.now < end && b.session->mode() != Mode::sealed) {
            world.now += World::kPass;
            world.hub.tick(world.now);
            a.frame(world.now, World::kPass);
            if (stalled && sent() && stall < 0.25) stall += World::kPass;
            else b.frame(world.now, World::kPass);
        }
        check(b.session->mode() == Mode::sealed && b.engine.tick_state_applies == 1, name + "B joins from the checkpoint");
        world.run(3);
        check(a.engine.lost_traversals == 0 && b.engine.lost_traversals == 0,
              name + "every step has its traversal (" + std::to_string(b.engine.lost_traversals) + " lost)");
        check(world.hub.netfp_mismatches == 0 && world.hub.netfp_compared >= 2 && b.engine.restores == 1,
              name + "no mismatch, no second state (" + std::to_string(world.hub.netfp_mismatches) + ", " + std::to_string(b.engine.restores) + ")");
    }
}

// The same place, the other thing the engine's state does not hold: a
// membership event that waits for a step the instance allows it (6.5; a scene
// runs) is the session's. A joiner gets the events from T on, so a state taken
// while one of an earlier tick still waits would lose it: no upload until then.
void checkpoint_waits_for_a_held_event() {
    World world;
    world.hub.checkpoints = world.hub.checkpoint_joins = true;
    world.hub.co_arrival_hold = 3.0;
    world.hub.suggested_delay = 6;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    for (auto* c : {&a, &b}) c->engine.tick_states = true;
    co_arrive(world, a, b);
    world.run(3);
    auto& inst = world.hub.instances[a.session->inst()];
    const auto from = inst.next_seal + 8;
    // (A's prompt, without a time limit, stands for the scene.)
    a.input = [from](const fake::Client& c) -> std::uint32_t {
        return c.session->tick() == from ? fake::kPromptButton : c.session->tick() == from + 90 ? fake::kAnswerButton : 0u;
    };
    w::Event intent{w::EventKind::intent};
    intent.intent_kind = std::uint8_t(w::IntentKind::go_without);
    inst.events[from + 20].push_back(intent);
    check(world.run_until(3, [&] { return a.session->tick() > from + 30 && b.session->tick() > from + 30; }), "held event: the scene runs");
    check(a.engine.intents == 0 && b.engine.intents == 0 && a.engine.state_safe(), "held event: the event waits, the tick is state-safe");
    const auto uploads = world.hub.uploads.size();
    world.hub.ask_checkpoint("kim", world.now);
    world.run(0.3);
    check(a.engine.intents == 0 && world.hub.uploads.size() == uploads, "held event: no checkpoint while it waits");
    check(world.run_until(3, [&] { return world.hub.uploads.size() > uploads; }), "held event: the checkpoint follows");
    check(a.engine.intents == 1 && b.engine.intents == 1 && world.hub.uploads.back().second > from + 90, "held event: after the event");
    world.run(1);
    check(world.hub.netfp_mismatches == 0, "held event: equal net fingerprints");
}

void delay_table(bool print) {
    struct Row {
        double one_way, jitter;
    };
    for (const Row row : {Row{0.005, 0}, Row{0.010, 0}, Row{0.020, 0}, Row{0.030, 0.010}, Row{0.050, 0}, Row{0.050, 0.020}}) {
        int needed = 0;
        for (int d = 1; d <= 10 && !needed; ++d)
            if (late_fraction(row.one_way, row.jitter, d) == 0.0) needed = d;
        const double field = kFieldSeconds;
        // J = the round trip spread: the jitter of both directions.
        const int design = int(std::ceil((2 * row.one_way + 2 * row.jitter) / field));
        const int with_playout = int(std::ceil((2 * row.one_way + 2 * row.jitter) / field + 1.5));
        if (print)
            std::printf("  one way %2.0f ms, jitter %2.0f ms: needs d = %d (design formula %d, with the playout tick %d)\n", row.one_way * 1000,
                        row.jitter * 1000, needed, design, with_playout);
        std::fflush(stdout);
        check(needed > 0 && needed <= with_playout, "the delay with the playout tick is enough");
    }
}
// Release 0.2.6, the name tags (owner decision 19.12, option A): the member
// in each slot of the own stage group, as the session hands it to the labels
// (Session::slot_member). Each INSTANCE_INFO row names the member's slot in
// the receiver's stage group (0xFF: none); the session takes it only for a
// present slot whose engine membership agrees: no JOIN, LEAVE, HOME or GO of
// it waits or came after that INSTANCE_INFO, which names this engine's own
// slot. A JOIN before the INSTANCE_INFO that names its slot is named by it;
// the third member of a running group names the two before it; two JOINs
// before one INSTANCE_INFO are both named; a held LEAVE never hands the
// leaver's player to another member, nor does a slot freed and taken again
// before the engine applied both; an INSTANCE_INFO whose own row names no
// slot (a spectator's, a joiner's before its JOIN went out, one before the
// link resumed) or that does not fit this engine names nobody; a reconnect
// the relay does not resume keeps the own member in the own slot.
void slot_names() {
    constexpr int none = w::InstanceMember::no_slot;
    using Row = std::pair<std::uint32_t, int>; // member, its slot in the receiver's stage group (none: 0xFF)
    const auto shape = [](std::uint32_t member, w::BarrierOk& ok) {
        if (ok.decision == w::Decision::dissolve) {
            ok.owner = member;
            ok.story_mode = w::StoryMode::replace;
            return;
        }
        ok.wid = 7;
        ok.host = 1;
        ok.owner = 1;
        ok.arrival = member == 1 ? w::Arrival::new_instance : w::Arrival::auto_join;
        if (member != 1) ok.story_mode = w::StoryMode::replace;
    };
    // INSTANCE_INFO of instance 7 to `to`: `group` in its stage group (flag 16) with their slots, `apart` elsewhere (0xFF).
    const auto info = [](World& world, std::uint32_t to, const std::vector<Row>& group, const std::vector<std::uint32_t>& apart = {},
                         w::Role role = w::Role::guest) {
        w::InstanceInfo i;
        i.wid = 7;
        i.host = 1;
        i.area = "death_valley";
        for (const auto& [m, slot] : group) i.members.push_back({m, "stag0101", 5, std::uint8_t(1 | (m == 1 ? 8 : 0) | 16), std::uint8_t(slot)});
        for (const auto m : apart) i.members.push_back({m, "stag0102", 5, std::uint8_t(1 | (m == 1 ? 8 : 0))});
        i.taken = std::uint8_t(i.members.size());
        i.role = to == 1 ? w::Role::host : role;
        world.hub.send(to, w::Type::instance_info, w::encode(i), world.now);
    };
    const auto named = [](const fake::Client& c, int slot) { return c.session->slot_member(slot).value_or(0); };
    const auto walk_in = [](fake::Client& c) { c.input = press_in({{"stagis10", 20}, {"stagml11", 100}}, fake::kExitButton); };
    {
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        world.hub.shape_ok = shape;
        auto& a = world.add("kim", 1);
        walk_in(a);
        check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "names: A hosts instance 7");
        info(world, 1, {{1, 0}});
        world.run(0.3);
        auto& b = world.add("lee", 2);
        walk_in(b);
        check(world.run_until(30, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }), "names: B joined A");
        world.run(0.3);
        check(b.session->own_slot() == 1 && named(a, 1) == 0 && named(b, 0) == 0 && named(a, 0) == 1 && named(b, 1) == 2,
              "names: no INSTANCE_INFO names B's slot yet: A's slot 1 and B's slot 0 unknown, the own slots named");
        // An INSTANCE_INFO whose own row names no slot (a spectator's, a link not resumed, a JOIN not sent yet) names nobody,
        // nor does one that does not fit this engine (another member in the own slot, the own member in another slot).
        info(world, 1, {{1, none}, {2, 1}});
        info(world, 2, {{1, 0}, {2, none}}, {}, w::Role::spectator);
        world.run(0.3);
        check(named(a, 1) == 0 && named(b, 0) == 0, "names: an INSTANCE_INFO that names no own slot names nobody");
        info(world, 1, {{1, 0}, {2, 0}});
        info(world, 2, {{1, 1}, {2, 0}});
        world.run(0.3);
        check(named(a, 1) == 0 && named(b, 0) == 0, "names: an INSTANCE_INFO that does not fit the engine's slots names nobody");
        info(world, 1, {{1, 0}, {2, 1}});
        info(world, 2, {{1, 0}, {2, 1}});
        world.run(0.3);
        check(named(a, 1) == 2 && named(b, 0) == 1, "names: the JOIN came before the INSTANCE_INFO: that INSTANCE_INFO names the slot");
        // C joins as the third member. The relay's INSTANCE_INFO once C holds its seat names C's slot 0xFF (its JOIN is not
        // sealed yet), to C too (its own row); the next, after the JOIN went out, names every slot.
        auto& c = world.add("sam", 3);
        walk_in(c);
        check(world.run_until(30, [&] { return c.session->wid() == 7; }), "names: C's BARRIER_OK (JOIN)");
        info(world, 1, {{1, 0}, {2, 1}, {3, none}});
        info(world, 2, {{1, 0}, {2, 1}, {3, none}});
        info(world, 3, {{1, 0}, {2, 1}, {3, none}});
        check(world.run_until(30, [&] {
                  return a.session->present() == 0b111 && b.session->present() == 0b111 && c.session->present() == 0b111 &&
                         c.session->mode() == Mode::sealed;
              }),
              "names: C joined");
        world.run(0.3);
        check(c.session->own_slot() == 2 && named(a, 2) == 0 && named(b, 2) == 0 && named(c, 0) == 0 && named(c, 1) == 0,
              "names: no INSTANCE_INFO names C's slot or C's own slot yet: those slots unknown");
        for (const std::uint32_t to : {1u, 2u, 3u}) info(world, to, {{1, 0}, {2, 1}, {3, 2}});
        world.run(0.3);
        check(named(c, 0) == 1 && named(c, 1) == 2 && named(c, 2) == 3,
              "names: the third member names the two before it by their slots (before: the saves' names)");
        check(named(a, 2) == 3 && named(a, 1) == 2 && named(b, 2) == 3 && named(b, 0) == 1, "names: A and B name C");
        // C leaves while every engine holds membership events (a busy step); the relay's INSTANCE_INFO without C comes while
        // the LEAVE waits: C's player keeps C's name until the LEAVE applies. (The busy step is a TEST event: development
        // builds apply it, the others skip it, so there the LEAVE applies at its tick.)
#ifdef DW4_ONLINE_DEV
        const auto busy_at = world.hub.stamp_test(2, w::TestHook::busy, 900);
        check(world.run_until(10, [&] { return a.session->tick() > busy_at + 2 && b.session->tick() > busy_at + 2; }), "names: the busy steps began");
#endif
        const auto leave_at = world.hub.stamp_leave(3);
        world.hub.drop(3);
        check(world.run_until(10, [&] { return a.session->tick() > leave_at + 2 && b.session->tick() > leave_at + 2; }), "names: the LEAVE's tick passed");
#ifdef DW4_ONLINE_DEV
        check(a.session->present() == 0b111 && b.session->present() == 0b111, "names: the LEAVE waits for the busy step's end");
        info(world, 1, {{1, 0}, {2, 1}});
        info(world, 2, {{1, 0}, {2, 1}});
        world.run(0.3);
        check(named(a, 2) == 3 && named(b, 2) == 3 && named(a, 1) == 2 && named(b, 0) == 1,
              "names: while the LEAVE waits, nothing moves (the INSTANCE_INFO without C names nobody in slot 2)");
#else
        check(world.run_until(10, [&] { return a.session->present() == 0b011 && b.session->present() == 0b011; }),
              "names: a release build skips the TEST event: the LEAVE applies at its tick");
        info(world, 1, {{1, 0}, {2, 1}});
        info(world, 2, {{1, 0}, {2, 1}});
        world.run(0.3);
        check(named(a, 2) == 0 && named(b, 2) == 0 && named(a, 1) == 2 && named(b, 0) == 1,
              "names: after C's LEAVE slot 2 names nobody, the others keep their names");
#endif
        // Slot 2 freed and taken again: D walks in once the relay freed C's slot, while A and B still hold C's LEAVE. The relay's
        // INSTANCE_INFO names D in slot 2 at once (as a relay that ran ahead would): until A and B applied both C's LEAVE and
        // D's JOIN, slot 2 never takes D's name.
        const auto inst = a.session->inst();
        check(world.run_until(10, [&] { return !world.hub.instances[inst].slots.contains(2); }), "names: the relay freed slot 2");
        auto& d = world.add("max", 4);
        walk_in(d);
        check(world.run_until(30, [&] { return d.session->wid() == 7; }), "names: D's BARRIER_OK (JOIN into slot 2)");
        check(d.session->own_slot() == 2, "names: D takes the freed slot 2");
        for (const std::uint32_t to : {1u, 2u, 4u}) info(world, to, {{1, 0}, {2, 1}, {4, 2}});
        // (The engine's joins of slot 2 so far: C's. D's JOIN applies after C's LEAVE, maybe in the same step.)
        const auto joins_of_2 = [](const fake::Client& x) {
            return std::count_if(x.engine.joined.begin(), x.engine.joined.end(), [](const auto& j) { return j.slot == 2; });
        };
        const auto before_a = joins_of_2(a), before_b = joins_of_2(b);
        bool wrong = false;
        check(world.run_until(60, [&] {
                  if ((joins_of_2(a) == before_a && named(a, 2) == 4) || (joins_of_2(b) == before_b && named(b, 2) == 4)) wrong = true;
                  return joins_of_2(a) > before_a && joins_of_2(b) > before_b && d.session->mode() == Mode::sealed;
              }),
              "names: A and B applied C's LEAVE and D's JOIN");
        check(!wrong, "names: slot 2 never named D before D's JOIN applied (C's player stood in it, or nobody)");
        world.run(0.3);
        for (const std::uint32_t to : {1u, 2u, 4u}) info(world, to, {{1, 0}, {2, 1}, {4, 2}});
        world.run(0.3);
        check(named(a, 2) == 4 && named(b, 2) == 4 && named(d, 0) == 1 && named(d, 1) == 2,
              "names: the INSTANCE_INFO after D's JOIN names D in the reused slot, and D names A and B");
        // A reconnect the relay does not resume, its WELCOME still naming the instance: B plays on apart, in slot 1.
        world.hub.welcome_wid[2] = 7;
        world.hub.wid_forgotten.insert(2);
        world.hub.drop(2);
        world.run(1.0);
        b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
        world.run(1.0);
        check(b.session->mode() == Mode::solo && b.session->wid() == 7 && b.session->own_slot() == 1, "names: B plays on apart in slot 1");
        check(named(b, 1) == 2 && named(b, 0) == 0, "names: B's own member stays in its own slot (before: slot 0 took it)");
    }
    {
        // Two JOINs before one INSTANCE_INFO: B and C walk into A's stage group one after the other, no INSTANCE_INFO in
        // between; A's next one names both (before: two unknown slots stayed unknown).
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        world.hub.shape_ok = shape;
        auto& a = world.add("kim", 1);
        walk_in(a);
        check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "names 2: A hosts");
        info(world, 1, {{1, 0}});
        auto& b = world.add("lee", 2);
        walk_in(b);
        check(world.run_until(30, [&] { return a.session->present() == 0b11 && b.session->mode() == Mode::sealed; }), "names 2: B joined");
        auto& c = world.add("sam", 3);
        walk_in(c);
        check(world.run_until(30, [&] { return a.session->present() == 0b111 && c.session->mode() == Mode::sealed; }), "names 2: C joined");
        world.run(0.3);
        check(named(a, 1) == 0 && named(a, 2) == 0, "names 2: no INSTANCE_INFO named them yet");
        for (const std::uint32_t to : {1u, 2u, 3u}) info(world, to, {{1, 0}, {2, b.session->own_slot()}, {3, c.session->own_slot()}});
        world.run(0.3);
        check(named(a, b.session->own_slot()) == 2 && named(a, c.session->own_slot()) == 3 && named(b, 0) == 1 && named(c, 0) == 1,
              "names 2: one INSTANCE_INFO after both JOINs names both slots");
        check(named(b, c.session->own_slot()) == 3 && named(c, b.session->own_slot()) == 2, "names 2: B and C name each other");
    }
}

// Pass by pass: some moments last for one only.
template <class F> bool run_passes(World& world, double limit, F&& done) {
    for (const double end = world.now + limit; world.now < end;) {
        world.run(World::kPass * 0.999);
        if (done()) return true;
    }
    world.describe();
    return false;
}

// The script of the stage takes a member's engine on to another stage.
void script_exit(fake::Client& c, const std::string& stage) {
    c.engine.go_stage_ = stage;
    c.engine.go_at_ = c.engine.frame_ + 5;
}

// A host that stood in slot 1 of a guest's stage group comes back not resumed:
// the relay has it alone in slot 0, its engine plays it in slot 1. The relay
// reads the next BARRIER's masks by its own slots and takes a host with nobody
// alive in them for defeated, which ends the instance for everyone. (Before:
// whenever the figure in slot 0 had gone or fallen meanwhile. And a host that
// fell itself was not seen as defeated while that figure stood.) `at_gate`:
// alone, its link goes with the BARRIER of that stage change, which goes again.
enum class Slot0 { stands, fell, left, taken_out, stands_host_fell };

void unresumed_host_in_slot_1(Slot0 slot0, bool at_gate = false) {
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.suggested_delay = 6;
    world.hub.shape_ok = [](std::uint32_t member, w::BarrierOk& ok) {
        if (ok.decision == w::Decision::dissolve) {
            ok.owner = member;
            ok.story_mode = w::StoryMode::replace;
            return;
        }
        ok.wid = 7;
        ok.host = ok.owner = 2;
        ok.box = 1;
        ok.arrival = w::Arrival::none;
    };
    auto& a = world.add("kim", 1);
    a.engine.who[0] = 1;
    a.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "the guest is there first");
    world.run(1.0);
    auto& b = world.add("lee", 2);
    b.engine.who[0] = 2;
    b.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.session->present() == 0b11 && b.session->present() == 0b11 && b.session->mode() == Mode::sealed; }), "the host joins");
    world.run(1.0);
    check(b.session->is_host() && b.session->own_slot() == 1 && b.engine.player(0) == 1 && b.engine.player(1) == 2, "the host in slot 1");
    a.input = b.input = nullptr;
    if (slot0 == Slot0::left || slot0 == Slot0::taken_out) {
        world.hub.stamp_leave(slot0 == Slot0::left ? 1 : 2);
        check(world.run_until(5, [&] { return b.session->mode() == Mode::solo && b.engine.present_ == 0b10; }), "the host alone in slot 1");
    }
    if (at_gate) {
        script_exit(b, "stag0102");
        check(run_passes(world, 5, [&] { return b.engine.pending_.has_value(); }), "at the gate");
    }
    world.hub.welcome_wid[2] = 7;
    world.hub.wid_forgotten.insert(2);
    world.hub.drop(2);
    world.run(1.0);
    b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    if (at_gate) {
        check(world.run_until(10, [&] { return b.engine.stage() != "stag0101" && b.session->mode() == Mode::solo; }), "the gate's stage");
        world.run(0.5);
        check(world.hub.hosts_defeated == 0 && b.engine.stage() == "stag0102" && b.session->wid() == 7, "nobody was defeated at the gate");
        check(b.session->own_slot() == 0 && b.engine.player(0) == 2 && b.engine.present_ == 1 && b.engine.undecided_loads == 0, "its own character");
        const auto& [who, last] = world.hub.barriers.back();
        check(who == "lee" && last.present == 1 && last.alive == 1, "the masks of the relay's slot");
        return;
    }
    check(world.run_until(5, [&] { return b.session->connected() && b.session->mode() == Mode::solo; }), "back, not resumed");
    world.run(0.5);
    check(b.session->own_slot() == 1 && b.session->wid() == 7 && world.hub.members[2].slot == 0, "slot 1 here, slot 0 at the relay");
    // (It is the host: "playing apart from" would name itself.)
    const auto told = b.session->take_notices();
    check(has_notice(told, "Reconnected. You play this stage on your own; others can join you at the next one.") && !has_notice(told, "playing apart"),
          "the host reads what it means for the host");
    if (slot0 == Slot0::fell) b.engine.dead = 0b01;
    if (slot0 == Slot0::stands_host_fell) b.engine.dead = 0b10;
    script_exit(b, "stag0102");
    check(world.run_until(10, [&] { return b.engine.stage() != "stag0101" && b.session->mode() == Mode::solo; }), "the next stage");
    world.run(0.5);
    check(b.session->own_slot() == 0 && b.engine.player(0) == 2 && b.engine.present_ == 1, "as its own character");
    if (slot0 == Slot0::stands_host_fell)
        check(world.hub.hosts_defeated == 1 && b.engine.stage() == "stagml11" && b.session->wid() == 0, "a host that fell is defeated, whoever stands beside it");
    else
        check(world.hub.hosts_defeated == 0 && b.engine.stage() == "stag0102" && b.session->wid() == 7, "nobody was defeated: the instance goes on");
}

// A member in slot 1 that was taken out of its group (lag) comes to the next
// stage change before any step could let the others' players go (a scene, the
// exit's fade): with its link, after a reconnect that was not resumed, and
// with its instance gone. The next stage has its own player in slot 0, and it
// stays. (Before: the first safe step there removed "the other" of slot 0.)
void others_wait_until_the_next_stage(bool link, bool gone, bool rollback = false) {
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.suggested_delay = 6;
    bool ended = false;
    world.hub.shape_ok = [&ended](std::uint32_t member, w::BarrierOk& ok) {
        if (member == 2 && ended && ok.decision != w::Decision::dissolve) {
            ok.decision = w::Decision::dissolve;
            ok.mode = w::Mode::hub;
            ok.redirect_stage = "stagml11";
            ok.redirect_point = 3;
        }
        if (ok.decision == w::Decision::dissolve) {
            ok.owner = member;
            ok.story_mode = w::StoryMode::replace;
            return;
        }
        ok.wid = 7;
        ok.host = ok.owner = 1;
        ok.box = 1;
        ok.arrival = w::Arrival::none;
    };
    auto& a = world.add("kim", 1);
    a.session->set_rollback(rollback);
    a.engine.who[0] = 1;
    a.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "the host in the field");
    world.run(1.0);
    auto& b = world.add("lee", 2);
    b.session->set_rollback(rollback);
    b.engine.who[0] = 2;
    b.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.session->present() == 0b11 && b.session->present() == 0b11 && b.session->mode() == Mode::sealed; }), "the guest joined");
    world.run(1.0);
    a.input = b.input = nullptr;
    b.engine.test_busy = 1 << 20;
    world.hub.stamp_leave(2);
    check(world.run_until(5, [&] { return b.session->mode() == Mode::solo; }) && b.engine.present_ == 0b11 && b.engine.player(1) == 2,
          "taken out, the host's player still stands there");
    if (!link) {
        if (!gone) world.hub.welcome_wid[2] = 7;
        world.hub.wid_forgotten.insert(2);
        world.hub.drop(2);
        world.run(0.5);
        ended = gone;
        b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
        check(world.run_until(5, [&] { return b.session->connected(); }), "back, not resumed");
        world.run(0.5);
        check(b.engine.present_ == 0b11, "no step let it go");
    }
    script_exit(b, "stag0102");
    check(world.run_until(10, [&] { return b.engine.stage() != "stag0101" && b.session->mode() == Mode::solo; }), "the next stage");
    check(b.engine.stage() == (gone ? "stagml11" : "stag0102") && b.session->own_slot() == 0 && b.engine.player(0) == 2, "its own character in slot 0");
    b.engine.test_busy = 0;
    world.run(1.0);
    check(b.engine.present_ == 1 && b.engine.player(0) == 2, "which stays at the first step that lets players go");
}

// The new link breaks in the middle of its own WELCOME (the first frame after
// it finds it closed): the client still reconnects. (Before: it took the
// reconnect for done and stayed without a link until the player went offline.)
class ShortLink final : public Transport {
public:
    ShortLink(std::unique_ptr<Transport> inner, int sends) : inner_(std::move(inner)), sends_(sends) {}
    bool send(std::span<const std::uint8_t> bytes) override { return sends_-- > 0 && inner_->send(bytes); }
    bool receive(std::vector<std::uint8_t>& into) override { return inner_->receive(into); }
    void close() override { inner_->close(); }

private:
    std::unique_ptr<Transport> inner_;
    int sends_;
};

void link_breaks_in_the_welcome(bool resumed) {
    World world;
    world.hub.co_arrival_hold = 3.0;
    world.hub.suggested_delay = 6;
    world.hub.shape_ok = [](std::uint32_t member, w::BarrierOk& ok) {
        if (ok.decision == w::Decision::dissolve) {
            ok.owner = member;
            return;
        }
        ok.wid = 7;
        ok.host = ok.owner = 1;
        ok.box = 1;
        ok.arrival = w::Arrival::none;
    };
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    co_arrive(world, a, b);
    world.run(1.0);
    world.hub.welcome_wid[2] = 7;
    world.hub.drop(2);
    world.run(0.5);
    if (!resumed) world.hub.wid_forgotten.insert(2);
    check(b.session->mode() == Mode::lost && b.session->wants_transport(), "the link is gone");
    b.session->attach(std::make_unique<ShortLink>(world.hub.connect(2, "lee"), 1), world.now, "t-lee-2"); // (HELLO alone gets through)
    check(world.run_until(3, [&] { return !b.session->connected() && b.session->mode() != Mode::lost; }), "its WELCOME came, the answer to it did not go");
    check(!b.session->closed() && b.session->wants_transport(), "it reconnects");
    b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-3");
    check(world.run_until(5, [&] { return b.session->connected() && b.session->mode() == (resumed ? Mode::sealed : Mode::solo); }), "and is back");
    world.run(1.0);
    check(b.session->connected() && !b.session->wants_transport() && b.session->wid() == 7, "for good");
}

void after_an_unresumed_reconnect() {
    std::string failed; // (every case runs: each is its own)
    const auto run = [&](const std::string& name, auto&& test) {
        try {
            test();
        } catch (const std::exception& error) {
            failed += "\n  " + name + ": " + error.what();
        }
    };
    for (const auto& [name, slot0] : std::initializer_list<std::pair<const char*, Slot0>>{{"the guest's figure stands in slot 0", Slot0::stands},
                                                                                         {"the guest's figure fell", Slot0::fell},
                                                                                         {"the guest left before", Slot0::left},
                                                                                         {"the host was taken out before", Slot0::taken_out},
                                                                                         {"the host fell itself", Slot0::stands_host_fell}})
        run(std::string("a host in slot 1, ") + name, [&] { unresumed_host_in_slot_1(slot0); });
    run("a host in slot 1, the link goes at the gate", [] { unresumed_host_in_slot_1(Slot0::taken_out, true); });
    run("no step let the others go, the link stayed", [] { others_wait_until_the_next_stage(true, false); });
    run("no step let the others go, not resumed", [] { others_wait_until_the_next_stage(false, false); });
    run("no step let the others go, the instance is gone", [] { others_wait_until_the_next_stage(false, true); });
    run("the link breaks in its WELCOME, resumed", [] { link_breaks_in_the_welcome(true); });
    run("the link breaks in its WELCOME, not resumed", [] { link_breaks_in_the_welcome(false); });
    check(failed.empty(), "after a reconnect the relay does not resume:" + failed);
}

// A reconnect the relay does not resume (a server restart, an instance that
// ended, a link gone for longer than the window) finds this member in slot 1
// of a shared stage, or with a join, a co-arrival or a resync on its way. The
// relay files it in slot 0 of a hub group of its own and answers its next
// barrier with that slot (the fake hub's take_out), while the engine goes on
// in the slot it had. In every case the member plays on alone with its own
// character, its pad and no "Joining..." on the screen: at its stage and into
// the next one while its instance lives, else home on its own story. (Before:
// a guest was its host's character from the next stage load on; a join that
// broke waited in "Joining..." for good or ran a stage without its player.)
enum class Broke {
    member, taken_out, transition, load_ends_offline, waiting_state, refused_checkpoint, catching_up, observing, co_arrival, resync_waiting, resync_catching_up
};

void unresumed_reconnect(Broke at, bool known) {
    World world;
    world.hub.co_arrival_hold = at == Broke::co_arrival ? 3.0 : 0.3;
    world.hub.suggested_delay = 6;
    dw4::engine::RoomStory host;
    host.flags[19] = 1;
    host.revision = 40;
    world.hub.room_story.flags[20] = 1;
    world.hub.room_story.revision = 3;
    world.hub.shape_ok = [host](std::uint32_t member, w::BarrierOk& ok) {
        if (ok.decision == w::Decision::dissolve) {
            ok.owner = member;
            ok.story_mode = w::StoryMode::replace;
            return;
        }
        ok.wid = 7;
        ok.host = ok.owner = 1;
        ok.box = 1;
        ok.arrival = member == 1 ? w::Arrival::new_instance : w::Arrival::auto_join;
        if (member == 1) return;
        ok.story_mode = w::StoryMode::replace;
        ok.story = dw4::engine::story::encode_story(host);
        ok.story_revision = host.revision;
    };
    const auto in_field = [](const fake::Client& c, Mode mode) { return c.engine.stage() == "stag0101" && c.session->mode() == mode; };
    const bool resync = at == Broke::resync_waiting || at == Broke::resync_catching_up;
    if (at == Broke::refused_checkpoint) world.hub.checkpoints = world.hub.checkpoint_joins = true;
    auto& a = world.add("kim", 1);
    a.engine.who[0] = 1;
    a.engine.tick_states = at == Broke::refused_checkpoint; // (B's engine takes none: CHECKPOINT_BAD)
    a.input = press_in({{"stagis10", 20}, {"stagml11", at == Broke::co_arrival ? 200u : 60u}}, fake::kExitButton);
    if (at != Broke::co_arrival) {
        check(world.run_until(20, [&] { return in_field(a, Mode::solo); }), "A hosts");
        world.run(at == Broke::catching_up || at == Broke::resync_catching_up ? 4.0 : 1.0); // (a long replay)
    }
    auto& b = world.add("lee", 2);
    b.engine.who[0] = 2;
    b.engine.slow_replay = at == Broke::catching_up;
    b.input = press_in({{"stagis10", 20}, {"stagml11", at == Broke::co_arrival ? 230u : 60u}}, fake::kExitButton);
    check(world.run_until(20, [&] { return b.engine.stage() == "stagml11"; }), "B at home");
    if (at == Broke::transition) b.engine.transition_steps = 180;
    if (at == Broke::load_ends_offline) b.engine.transition_steps = 45;
    if (at == Broke::waiting_state) world.hub.state_delay = 60;
    if (at == Broke::co_arrival) a.engine.transition_steps = 600; // (the base's snapshot, and so B's state, comes late)
    if (at == Broke::observing) {
        // (The own JOIN waits for a member ready to stand next to.)
        world.hub.join_spawn = 0;
        a.engine.spawn_ready_after = b.engine.spawn_ready_after = 180;
    }
    const auto until = [&](Mode mode) { // (pass by pass: some of these modes last for a few only)
        for (int passes = 0; passes < 20 * 240 && b.session->mode() != mode; ++passes) world.run(World::kPass * 0.999);
        return b.session->mode() == mode;
    };
    const auto broken_join = [&](Mode mode) { return until(mode) && b.session->wid() == 7; };
    int slot = 0; // the own slot of B's engine once the reconnect is through
    switch (at) {
    case Broke::transition:
    case Broke::load_ends_offline: check(broken_join(Mode::transition), "B loads its own stage for the join"); break;
    case Broke::waiting_state: check(broken_join(Mode::waiting_state) && b.engine.player(0) == 2, "B waits for the state"); break;
    case Broke::co_arrival: check(broken_join(Mode::waiting_state) && b.engine.player(0) == 2, "B waits for the base's state"); break;
    case Broke::refused_checkpoint:
        check(broken_join(Mode::waiting_state) && world.run_until(5, [&] { return b.engine.restores == 1; }) &&
                  b.session->mode() == Mode::waiting_state && b.engine.player(0) == 1,
              "B refused the checkpoint and waits for the classic state, the host's load in its engine");
        break;
    case Broke::catching_up: check(broken_join(Mode::catching_up) && b.engine.player(0) == 1, "B catches up"); break;
    case Broke::observing: check(broken_join(Mode::observing) && b.engine.player(1) == 0, "B waits for its JOIN"); break;
    default:
        check(broken_join(Mode::sealed) && world.run_until(5, [&] { return a.session->present() == 0b11 && b.session->present() == 0b11; }), "B joined A");
        world.run(1.0);
        check(b.engine.player(0) == 1 && b.engine.player(1) == 2, "A's character in slot 0, B's own in slot 1");
        slot = 1;
        break;
    }
    check(b.session->own_slot() == 1, "the join names slot 1");
    if (resync) {
        if (at == Broke::resync_waiting) world.hub.state_pacing = 60;
        b.engine.slow_replay = at == Broke::resync_catching_up;
        world.hub.resync(2, world.now);
        check(until(at == Broke::resync_waiting ? Mode::waiting_state : Mode::catching_up), "B's resync runs");
        check(at == Broke::resync_waiting || b.engine.player(1) == 0, "its replay did not reach the own JOIN yet");
    }
    if (at == Broke::taken_out) {
        // The relay took B out before (lag): the others' player waits for a step that lets it go, still there at the reconnect.
        b.engine.test_busy = 180;
        world.hub.stamp_leave(2);
        check(world.run_until(5, [&] { return b.session->mode() == Mode::solo; }) && b.engine.player(0) == 1, "B was taken out, A's player still stands there");
    }
    // The link goes and comes back, and the relay resumes nothing.
    if (known) world.hub.welcome_wid[2] = 7;
    world.hub.wid_forgotten.insert(2);
    world.hub.drop(2);
    b.session->take_notices();
    world.run(at == Broke::transition || at == Broke::taken_out ? 0.3 : 1.0);
    check(b.session->wants_transport(), "B reconnects");
    check((b.session->mode() == Mode::transition) == (at == Broke::transition), "the own load still runs (or ended meanwhile)");
    b.input = nullptr;
    world.hub.state_delay = world.hub.state_pacing = 0;
    world.hub.resumes.clear();
    b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    const auto alone = [&](int own) {
        return b.session->own_slot() == own && b.engine.identity_ == own && b.engine.player(own) == 2 && !b.engine.replay_ &&
               b.session->overlay(world.now).loading.empty() && !b.session->closed();
    };
    const auto text = [&] {
        return std::string(" (mode ") + mode_name(b.session->mode()) + ", stage " + b.engine.stage() + ", slot " + std::to_string(b.session->own_slot()) +
               ", characters " + std::to_string(b.engine.player(0)) + " " + std::to_string(b.engine.player(1)) + ", \"" +
               b.session->overlay(world.now).loading + "\")";
    };
    if (known) {
        check(world.run_until(10, [&] { return in_field(b, Mode::solo); }), "B plays its stage alone" + text());
        world.run(0.3);
        check(b.session->wid() == 7 && b.session->host() == 1 && alone(slot), "with its own character in its own slot" + text());
        check(has_notice(b.session->take_notices(), "You're playing apart from kim until the next stage."), "B is told");
        const auto& resumes = world.hub.resumes;
        check(!resumes.empty() && resumes.back().second.stage == "stag0101" && resumes.back().second.slot == slot, "RESUME tells the relay the stage");
        // Its pad reaches its own player, and a script's exit goes on into the next stage.
        world.run(1.0);
        const auto t = b.session->tick() + 10;
        b.input = [t](const fake::Client& c) -> std::uint32_t {
            return c.session->tick() == t ? fake::kPromptButton : c.session->tick() == t + 60 ? fake::kAnswerButton : 0u;
        };
        check(world.run_until(5, [&] { return b.engine.prompt_owner_ == slot; }), "B's pad reaches its player" + text());
        check(world.run_until(5, [&] { return b.engine.prompt_owner_ < 0; }), "and answers its prompt");
        b.engine.go_stage_ = "stag0102";
        b.engine.go_at_ = b.engine.frame_ + 5;
        check(world.run_until(10, [&] { return b.engine.stage() == "stag0102" && b.session->mode() == Mode::solo; }), "B goes on into the next stage" + text());
        world.run(0.5);
        check(b.session->wid() == 7 && b.session->present() == 1 && !b.session->hub() && alone(0), "and is its own character there (NEW)" + text());
        check(value(b.engine.story.flags, 19) == 1, "still on the host's story");
        return;
    }
    check(world.run_until(25, [&] { return b.engine.stage() == "stagml11" && b.session->mode() == Mode::solo && !b.session->going_home(); }),
          "B takes the way home itself" + text());
    world.run(0.3);
    check(b.session->wid() == 0 && b.session->hub() && b.session->present() == 1 && alone(0), "and is its own character there (DISSOLVE)" + text());
    check(b.session->holds_own_story() && value(b.engine.story.flags, 19) == 0 && value(b.engine.story.flags, 20) == 1, "on its own story");
    check(has_notice(b.session->take_notices(), "The instance has ended."), "B is told");
}

void unresumed_reconnects() {
    std::string failed; // (every case runs: each is its own)
    for (const auto& [name, at] : std::initializer_list<std::pair<const char*, Broke>>{
             {"a member in slot 1", Broke::member},
             {"taken out of the group just before", Broke::taken_out},
             {"a join, its own load runs", Broke::transition},
             {"a join, its own load ends without the link", Broke::load_ends_offline},
             {"a join that waits for the state", Broke::waiting_state},
             {"a join after a refused checkpoint", Broke::refused_checkpoint},
             {"a join that catches up", Broke::catching_up},
             {"a join that waits for its JOIN", Broke::observing},
             {"a co-arrival that waits for the state", Broke::co_arrival},
             {"a resync that waits for the state", Broke::resync_waiting},
             {"a resync that catches up", Broke::resync_catching_up}})
        for (const bool known : {true, false}) {
            try {
                unresumed_reconnect(at, known);
            } catch (const std::exception& error) {
                failed += std::string("\n  ") + name + (known ? ", the instance is there: " : ", the instance is gone: ") + error.what();
            }
        }
    check(failed.empty(), "a reconnect the relay does not resume:" + failed);
}

// STATE goes when something in it changes. One that went down with a link, or was due while there was none, never went again: the relay
// knew what it had heard before (a boss fight it does not know of lets somebody join in the middle of it). Back in its stage group the
// member tells its state anew.
void state_after_a_resume(bool offline) {
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.shape_ok = [](std::uint32_t member, w::BarrierOk& ok) {
        ok.owner = member;
        if (ok.decision == w::Decision::dissolve) return;
        ok.wid = 7;
        ok.host = 1;
        ok.box = 1;
    };
    auto& a = world.add("kim", 1);
    a.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "the host in the field");
    world.run(3.0);
    const auto told = [&] {
        return std::any_of(world.hub.states.begin(), world.hub.states.end(), [](const auto& s) { return (s.second.flags & w::state_flag::boss_lock) != 0; });
    };
    world.hub.welcome_wid[1] = 7;
    if (offline) {
        world.hub.drop(1);
        world.run(0.2);
    }
    a.engine.boss_locked = true;
    const auto tick = a.session->tick();
    check(run_passes(world, 1, [&] { return a.session->tick() > tick; }), "a step in the fight");
    if (!offline) world.hub.drop(1);
    world.run(0.3);
    check(!told() && a.session->wants_transport(), "its STATE did not get through");
    const auto inst = a.session->inst();
    a.session->attach(world.hub.connect(1, "kim"), world.now, "t-kim-2");
    world.run(1.0);
    check(a.session->connected() && a.session->mode() == Mode::solo && a.session->inst() == inst && !a.session->hub(), "back in its stage group");
    check(told(), std::string("the relay hears of the fight (") + (offline ? "begun without a link)" : "its STATE went down with the link)"));
}

// The link goes while the next stage loads (an ordinary stage change, no join), and the relay does not resume the member but knows its
// instance: it files the member at the stage RESUME names. The engine names the stage it leaves until the load is done, so RESUME waits
// for the load. (Before, only a join's did: the member was listed in the stage it had left, and its next barrier decided from there.)
void unresumed_in_a_load() {
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.shape_ok = [](std::uint32_t member, w::BarrierOk& ok) {
        ok.owner = member;
        if (ok.decision == w::Decision::dissolve) return;
        ok.wid = 7;
        ok.host = 1;
        ok.box = 1;
    };
    auto& a = world.add("kim", 1);
    a.engine.who[0] = 1;
    a.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "the host in the field");
    world.run(1.0);
    a.engine.transition_steps = 180;
    script_exit(a, "stag0102");
    check(run_passes(world, 5, [&] { return a.session->mode() == Mode::transition; }), "the next stage loads");
    world.hub.welcome_wid[1] = 7;
    world.hub.wid_forgotten.insert(1);
    world.hub.drop(1);
    world.run(0.3);
    world.hub.resumes.clear();
    a.session->attach(world.hub.connect(1, "kim"), world.now, "t-kim-2");
    world.run(0.3);
    check(a.session->connected() && a.session->mode() == Mode::transition && a.engine.stage() == "stag0101", "back while it still loads");
    check(world.run_until(10, [&] { return a.engine.stage() == "stag0102" && a.session->mode() == Mode::solo; }), "it arrives");
    world.run(0.5);
    std::string named;
    for (const auto& [who, r] : world.hub.resumes) named += " " + r.stage;
    check(named == " stag0102", "one RESUME, with the stage it plays in (named:" + named + ")");
    check(a.session->wid() == 7 && a.session->host() == 1 && a.engine.player(0) == 1 && a.engine.undecided_loads == 0, "in its instance, its own character");
}

// A join the relay does not resume ends in the member's own load of the stage. A JOIN names neither the event's rates nor the level
// sync's order, so that load has none; but the member stays in the host's instance until its next barrier, and the engine it gives back
// holds the group's. (Before, a guest far above the host's level played such a stage at its full strength, and without the event.)
void own_load_rules(bool catching_up) {
    const dw4::engine::BonusRates rates{.exp = 200, .bits = 150, .color = {25, 5}, .party = 50, .flags = 5};
    const dw4::engine::GuestLevel level{33, 30, 0, 1};
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.suggested_delay = 6;
    world.hub.kuzuhamon_members = {2};
    world.hub.shape_ok = [&](std::uint32_t member, w::BarrierOk& ok) {
        ok.owner = member;
        if (ok.decision == w::Decision::dissolve) return;
        ok.wid = 7;
        ok.host = ok.owner = 1;
        ok.box = 1;
        if (ok.decision == w::Decision::join) {
            ok.equip_any = std::uint8_t(1u << ok.own_slot);
            return;
        }
        ok.bonus = rates;
        ok.guest_level = level;
    };
    auto& a = world.add("kim", 1);
    a.engine.who[0] = 1;
    a.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "the host in the field");
    check(a.engine.bonus_ == rates && a.engine.guest_level_ == level, "with the event's rates and the order of its group");
    world.run(4.0);
    auto& b = world.add("lee", 2);
    b.engine.who[0] = 2;
    b.engine.slow_replay = catching_up;
    if (!catching_up) world.hub.hold_joins = true;
    b.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(run_passes(world, 20, [&] { return b.session->mode() == (catching_up ? Mode::catching_up : Mode::observing); }), "the guest joins");
    world.hub.welcome_wid[2] = 7;
    world.hub.wid_forgotten.insert(2);
    world.hub.drop(2);
    world.run(0.5);
    b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    check(world.run_until(5, [&] { return b.session->mode() == Mode::solo && b.session->wid() == 7; }) && b.engine.stage() == "stag0101" &&
              b.engine.player(0) == 2,
          "it plays its own load of the stage");
    world.run(0.5);
    const auto& has = b.engine.guest_level_;
    const std::string text = " (level cap " + std::to_string(has.cap) + ", exempt slot " + std::to_string(has.host) + ", EXP rate " +
                             std::to_string(b.engine.bonus_.exp) + ")";
    check(has.cap == 33 && has.grade == 30 && has.flags == 1 && has.host == dw4::engine::GuestLevel::no_slot, "with the group's order, which exempts no guest" + text);
    check(b.engine.bonus_ == rates, "and the group's rates" + text);
    check(b.engine.equip_any() == 1 && b.engine.kuzuhamon() == 1, "and its own grants in slot 0");
}

// The same between two stages of the instance: the JOIN of the next stage group names no order, and until its state comes the engine has
// only the own load. The order is the instance's, so that load takes the one it had. (The rates are a stage's: they come with the state.)
void own_load_rules_inside() {
    const dw4::engine::GuestLevel level{33, 30, 0, 1};
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.suggested_delay = 6;
    world.hub.shape_ok = [&](std::uint32_t member, w::BarrierOk& ok) {
        ok.owner = member;
        if (ok.decision == w::Decision::dissolve) return;
        ok.wid = 7;
        ok.host = ok.owner = 1;
        ok.box = 1;
        if (ok.decision == w::Decision::join) return;
        ok.guest_level = level;
        if (member != 1) ok.guest_level.host = dw4::engine::GuestLevel::no_slot;
    };
    const auto in = [](const fake::Client& c, const char* stage) { return c.engine.stage() == stage && c.session->mode() == Mode::solo; };
    auto& a = world.add("kim", 1);
    a.engine.who[0] = 1;
    a.input = press_in({{"stagis10", 20}, {"stagml11", 60}, {"stag0101", 30}}, fake::kExitButton);
    check(world.run_until(20, [&] { return in(a, "stag0102"); }), "the host in the second stage");
    world.run(1.0);
    auto& b = world.add("lee", 2);
    b.engine.who[0] = 2;
    b.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return in(b, "stag0101"); }) && b.engine.guest_level_.cap == 33, "the guest in the first, under the order");
    world.run(0.5);
    world.hub.state_delay = 60;
    script_exit(b, "stag0102");
    check(world.run_until(10, [&] { return b.session->mode() == Mode::waiting_state; }), "it waits for the host's state");
    const auto cap = [&] { return " (level cap " + std::to_string(b.engine.guest_level_.cap) + ")"; };
    check(b.engine.guest_level_.cap == 33 && b.engine.guest_level_.host == dw4::engine::GuestLevel::no_slot, "its own load has the order" + cap());
    world.hub.welcome_wid[2] = 7;
    world.hub.wid_forgotten.insert(2);
    world.hub.drop(2);
    world.run(0.5);
    world.hub.state_delay = 0;
    b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    check(world.run_until(5, [&] { return in(b, "stag0102"); }), "not resumed, it plays that load");
    check(b.engine.guest_level_.cap == 33 && b.engine.player(0) == 2, "still under the order" + cap());
}

// A member that plays apart after a reconnect (not resumed, its instance lives) still has the others' figures in its engine, so when it
// falls the game waits for a rescue and offers to give up. The relay has it in no stage group: an INTENT from there is stamped nowhere,
// and no figure ever comes to help. Its own engine takes the wish. The fork is a matter of this engine too: no SPLIT names a stage group
// the relay does not have, and no line of counters waits for the REASSIGN that would answer it.
void give_up_apart() {
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.suggested_delay = 6;
    world.hub.shape_ok = [](std::uint32_t member, w::BarrierOk& ok) {
        ok.owner = member;
        if (ok.decision == w::Decision::dissolve) return;
        ok.wid = 7;
        ok.host = ok.owner = 1;
        ok.box = 1;
    };
    auto& a = world.add("kim", 1);
    a.engine.who[0] = 1;
    a.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "the host in the field");
    world.run(1.0);
    auto& b = world.add("lee", 2);
    b.engine.who[0] = 2;
    b.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.session->present() == 0b11 && b.session->present() == 0b11 && b.session->mode() == Mode::sealed; }), "the guest joined");
    world.run(1.0);
    // In the stage group the INTENT goes to the relay, which stamps it for everyone.
    b.session->send_intent(w::IntentKind::give_up, 0);
    world.run(0.3);
    check(world.hub.give_up_intents == 1 && b.engine.intents == 0, "in the group the relay gets the wish");
    world.hub.welcome_wid[2] = 7;
    world.hub.wid_forgotten.insert(2);
    world.hub.drop(2);
    world.run(1.0);
    b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
    check(world.run_until(5, [&] { return b.session->connected() && b.session->mode() == Mode::solo; }), "back, it plays apart");
    world.run(0.5);
    check(b.engine.present_ == 0b11 && b.session->own_slot() == 1, "the host's figure still stands there");
    b.engine.dead = 0b10;
    b.engine.test_busy = 30; // (no step for a membership change now: the wish waits for one, as a stamped one does)
    const auto splits = world.hub.splits;
    b.session->send_intent(w::IntentKind::give_up, 0);
    world.run(0.2);
    check(b.engine.intents == 0, "not in the middle of a scene");
    check(world.run_until(3, [&] { return b.engine.intents == 1; }), "the engine takes the wish");
    world.run(1.0);
    check(b.engine.present_ == 0b10 && b.session->present() == 0b10 && b.session->mode() == Mode::solo && b.engine.player(1) == 2, "it is alone: the game over runs");
    check(world.hub.give_up_intents == 1 && world.hub.splits == splits, "nothing of it goes to the relay");
    // What it earns from here on still counts for the visit.
    const auto counter = dw4::engine::story::additive_counters()[0];
    b.engine.story.counters[counter] += 3;
    world.hub.story_frames.clear();
    world.run(2.0);
    check(std::any_of(world.hub.story_frames.begin(), world.hub.story_frames.end(),
                      [&](const w::Story& s) {
                          return std::any_of(s.delta.counters.begin(), s.delta.counters.end(), [&](const auto& g) { return g.counter == counter && g.growth == 3; });
                      }),
          "its counters go on in the visit's line");
}

// A member alone whose link dies in the very step it parks in: its BARRIER never went, so nothing was decided about it. It goes on after
// five seconds, as one does that walks to the gate without a link (3.4). (Before, it stood at the gate for as long as the server was away.)
void lone_gate_without_a_link() {
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.shape_ok = [](std::uint32_t member, w::BarrierOk& ok) {
        ok.owner = member;
        if (ok.decision == w::Decision::dissolve) return;
        ok.wid = 7;
        ok.host = 1;
        ok.box = 1;
    };
    auto& a = world.add("kim", 1);
    a.engine.who[0] = 1;
    a.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "the host alone in the field");
    world.run(1.0);
    const auto at = a.session->tick() + 40;
    a.input = [&world, at](const fake::Client& c) -> std::uint32_t {
        if (c.engine.stage() != "stag0101" || c.session->tick() != at) return 0u;
        world.hub.drop(1);
        return fake::kExitButton;
    };
    check(run_passes(world, 5, [&] { return a.engine.pending_.has_value(); }), "at the gate");
    a.session->take_notices();
    const auto barriers = world.hub.barriers.size();
    const auto serial = a.engine.serial_;
    world.run(4.5);
    check(a.engine.pending_ && a.engine.serial_ == serial && a.session->wants_transport(), "it waits for the link first");
    check(world.run_until(3, [&] { return a.engine.stage() == "stag0102" && a.session->mode() == Mode::solo; }), "then it goes on alone");
    world.run(0.5);
    check(a.session->wid() == 7 && a.session->host() == 1 && a.engine.player(0) == 1 && a.engine.undecided_loads == 0, "a new stage group in its instance");
    check(world.hub.barriers.size() == barriers && has_notice(a.session->take_notices(), "you continue on your own"), "without a BARRIER, and it is told");
    // Back, the relay hears where it is.
    world.hub.welcome_wid[1] = 7;
    world.hub.wid_forgotten.insert(1);
    a.session->attach(world.hub.connect(1, "kim"), world.now, "t-kim-2");
    world.run(1.0);
    check(a.session->connected() && a.session->mode() == Mode::solo && a.session->wid() == 7 && !world.hub.resumes.empty() &&
              world.hub.resumes.back().second.stage == "stag0102",
          "the new link names the stage it plays in");
}

std::vector<std::string> targets_of(const World& world, const std::string& name);

// A joiner's replay ends exactly at the group's gate: the last sealed tick it holds is the exit, and its READY goes out from there. The
// relay takes the READY for a joiner that stands in the stage, seats it and waits for its BARRIER with everybody else's. The joiner
// waited for an answer instead (whoever reaches the gate in a live step reports it): it stood there for good, and its group
// waited until the relay gave the late one up. Without an answer it reports the gate too, and the relay ends the join.
void replay_ends_at_the_gate() {
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.suggested_delay = 6;
    auto& a = world.add("kim", 1);
    a.engine.who[0] = 1;
    a.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "the first in the field");
    world.run(1.0);
    auto& c = world.add("lee", 2);
    c.engine.who[0] = 2;
    c.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return a.session->mode() == Mode::sealed && c.session->mode() == Mode::sealed; }), "a group of two");
    world.run(1.0);
    a.input = c.input = nullptr;
    auto& b = world.add("max", 3);
    b.engine.who[0] = 3;
    b.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return b.engine.stage() == "stagml11"; }), "the third at home");
    b.engine.transition_steps = 180;
    check(run_passes(world, 20, [&] { return b.session->mode() == Mode::transition && world.hub.members[3].observing != 0; }), "it loads its own stage for the join");
    // The exit is the last tick the relay seals. (The two lose their links before their BARRIERs, so the READY comes first; on the
    // server a few milliseconds are enough for that.)
    auto& group = world.hub.instances[a.session->inst()];
    const std::uint32_t gate = group.next_seal;
    group.pads[gate][0].buttons = std::uint16_t(fake::kExitButton);
    world.hub.drop(1);
    world.hub.drop(2);
    check(run_passes(world, 1, [&] { return group.next_seal > gate; }), "the exit is sealed");
    group.s0 += 1000;
    const auto serial = a.engine.serial_;
    const auto from_b = [&] { return targets_of(world, "max").size(); };
    const auto before = from_b();
    check(run_passes(world, 10, [&] { return b.engine.pending_.has_value() && b.engine.serial_ == serial && b.session->mode() == Mode::observing; }),
          "its replay ends at the gate");
    check(run_passes(world, 1, [&] { return group.slots.contains(2) && group.slots.at(2) == 3; }), "the relay has its READY and seats it");
    check(b.session->tick() == gate + 1 && from_b() == before, "no BARRIER at once: an answer may be on its way");
    check(world.run_until(4, [&] { return from_b() == before + 1; }), "without one it reports the gate");
    const auto& sent = world.hub.barriers.back().second;
    check(sent.stage == "stag0102" && sent.tick == gate && !(sent.present & 0b100), "the group's gate, at the tick it stands at, without its own figure");
    check(world.hub.unjoined_barriers == 1, "the relay ends the join");
    check(world.run_until(5, [&] { return b.session->mode() == Mode::solo && b.engine.stage() == "stag0101"; }), "it plays its own load of the stage");
    world.run(0.5);
    check(b.session->own_slot() == 0 && b.engine.player(0) == 3 && b.session->inst() == world.hub.members[3].inst && b.engine.undecided_loads == 0,
          "its own character, where the relay has it");
    check(b.session->overlay(world.now).loading.empty(), "nothing waits any more");
}

// The link goes while a member stands at a gate (a barrier), in every order: its BARRIER still on the way, failing in the very
// send, there but not decided, decided with the answer on its way, or the member walked to the gate without a link. Online the
// engine loads in the step after NEXTSTAGE (fast loading, no held field of the module reload), so a step over an undecided stage
// change is a stage loaded behind the relay's back: "playing apart" from a group it stood next to, or the next stage of an
// instance that is gone, on another's story. In every case not one step runs until the relay decided, the relay gets the BARRIER
// on the new link, and the member arrives where its group went, else goes home from the gate.
enum class Cut { barrier_lost, in_the_send, undecided, answer_lost, walked_offline };
enum class Return { resumed, unresumed, ended, restarted };

std::vector<std::string> targets_of(const World& world, const std::string& name) {
    std::vector<std::string> to;
    for (const auto& [who, b] : world.hub.barriers)
        if (who == name) to.push_back(b.stage);
    return to;
}

void gate_reconnect(Cut cut, Return back, bool guest, bool alone) {
    World world;
    world.hub.co_arrival_hold = 0.3;
    world.hub.suggested_delay = 6;
    dw4::engine::RoomStory host;
    host.flags[19] = 1;
    host.revision = 40;
    world.hub.room_story.flags[20] = 1;
    world.hub.room_story.revision = 3;
    world.hub.shape_ok = [host](std::uint32_t member, w::BarrierOk& ok) {
        if (ok.decision == w::Decision::dissolve || member > 2) {
            ok.owner = member;
            ok.story_mode = w::StoryMode::replace;
            return;
        }
        ok.wid = 7;
        ok.host = ok.owner = 1;
        ok.box = 1;
        ok.arrival = w::Arrival::none;
        ok.story = dw4::engine::story::encode_story(host);
        ok.story_revision = host.revision;
        if (member == 2 && !is_hub_stage(ok.stage)) ok.story_mode = w::StoryMode::replace;
    };
    auto& kim = world.add("kim", 1);
    kim.engine.who[0] = 1;
    kim.engine.story.flags[20] = 1;
    kim.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
    check(world.run_until(20, [&] { return kim.engine.stage() == "stag0101" && kim.session->mode() == Mode::solo; }), "the host in the field");
    world.run(1.0);
    fake::Client* lee = nullptr;
    if (!alone) {
        lee = &world.add("lee", 2);
        lee->engine.who[0] = 2;
        lee->input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
        check(world.run_until(20, [&] { return lee->session->mode() == Mode::sealed && kim.session->mode() == Mode::sealed; }), "the guest joined");
        world.run(4.0); // (their barrier lies far past the next visit's first ticks)
    }
    fake::Client& me = guest ? *lee : kim;
    fake::Client* other = alone ? nullptr : guest ? &kim : lee;
    const std::uint32_t id = guest ? 2 : 1;
    const int slot = me.session->own_slot();
    check(me.engine.player(slot) == id && me.session->wid() == 7, "in the instance, the own character in the own slot");
    // The leading slot's exit takes both to the gate.
    const auto serial = me.engine.serial_;
    const std::uint32_t at = kim.session->tick() + 40;
    const auto pressed = [at](const fake::Client& c) { return c.engine.stage() == "stag0101" && c.session->tick() == at; };
    kim.input = [pressed](const fake::Client& c) -> std::uint32_t { return pressed(c) ? fake::kExitButton : 0u; };
    if (lee) lee->input = nullptr;
    const bool both = back == Return::resumed && other; // (resumed: the relay got nobody's BARRIER)
    world.hub.answer_barriers = false;
    switch (cut) {
    case Cut::walked_offline:
        world.hub.drop(id);
        world.run(0.1);
        break;
    case Cut::in_the_send: {
        // (In the step that takes the exit: park()'s first frame finds the link closed. A sealed pad runs the delay later.)
        const std::uint32_t exit = at + std::uint32_t(alone ? 0 : kim.session->delay());
        const auto dying = [&world, exit](std::uint32_t member, std::function<std::uint32_t(const fake::Client&)> pad) {
            return [&world, exit, member, pad](const fake::Client& c) -> std::uint32_t {
                if (c.engine.stage() == "stag0101" && c.session->tick() == exit) world.hub.drop(member);
                return pad ? pad(c) : 0u;
            };
        };
        me.input = dying(id, me.input);
        if (both) other->input = dying(3 - id, other->input);
        break;
    }
    default: break;
    }
    const auto at_gate = [](const fake::Client& c) { return c.engine.pending_.has_value(); };
    check(run_passes(world, 5, [&] {
              // (Cut at the park: in the pass the member parked in, before the relay read its BARRIER.)
              if (cut == Cut::barrier_lost) {
                  if (at_gate(me)) world.hub.drop(id);
                  if (both && at_gate(*other)) world.hub.drop(3 - id);
              }
              return at_gate(me) && (!other || at_gate(*other));
          }),
          "at the gate");
    if (cut == Cut::undecided || cut == Cut::answer_lost)
        check(run_passes(world, 2, [&] { return world.hub.members[1].parked && (!other || world.hub.members[2].parked); }), "the relay has the BARRIERs");
    if (cut == Cut::undecided) world.hub.drop(id);
    if (cut == Cut::answer_lost) {
        // The relay decides (the others are the base: they upload), the answer dies with the link.
        if (other) world.hub.members[3 - id].parked_at = 0;
        world.hub.answer_barriers = true;
        check(run_passes(world, 5, [&] { return !world.hub.members[id].parked; }), "decided");
        world.hub.drop(id);
    }
    world.run(0.1);
    check(me.engine.pending_ && me.engine.serial_ == serial, "it stands at the gate");
    const auto reported = targets_of(world, me.name).size();
    if (back != Return::resumed && cut != Cut::answer_lost) world.hub.take_out(world.hub.members[id]); // (WorldHub's Disconnect at a barrier: at once)
    const bool known = back == Return::resumed || back == Return::unresumed;
    if (known) world.hub.welcome_wid[id] = 7;
    if (!known || (back == Return::unresumed && cut != Cut::answer_lost)) world.hub.wid_forgotten.insert(id);
    world.hub.answer_barriers = true;
    if (cut != Cut::walked_offline) {
        // (Longer than a member alone waits for an answer. One whose BARRIER never went, because its link was gone before or went in the
        // very send, does go on after those five seconds, lone_gate_without_a_link; one whose BARRIER went waits for the new link: the
        // relay may have it.)
        world.run(back == Return::resumed || (alone && cut == Cut::in_the_send) ? 1.0 : 6.0);
        check(me.engine.serial_ == serial && me.engine.pending_, "without a link nothing loads");
        check(other == nullptr || both || other->engine.stage() == "stag0102", "the others go on without it");
    }
    check(me.session->wants_transport(), "it reconnects");
    me.session->take_notices();
    const std::uint32_t back_as = back == Return::restarted ? 5 : id;
    if (back == Return::restarted) world.hub.members.erase(id);
    me.session->attach(world.hub.connect(back_as, me.name), world.now, "t-" + me.name + "-2");
    if (both) {
        world.hub.welcome_wid[3 - id] = 7;
        other->session->attach(world.hub.connect(3 - id, other->name), world.now, "t-" + other->name + "-2");
    }
    // (Text and state of the moment the condition was read in.)
    const auto expect = [&](bool ok, const std::string& what) {
        std::string s = std::string(" (mode ") + mode_name(me.session->mode()) + ", stage " + me.engine.stage() + ", inst " + std::to_string(me.session->inst()) +
                        ", barriers";
        for (const auto& t : targets_of(world, me.name)) s += " " + t;
        check(ok, what + s + ")");
    };
    if (known) {
        expect(world.run_until(12, [&] {
                  return me.engine.stage() == "stag0102" && me.session->mode() == (other ? Mode::sealed : Mode::solo) &&
                         (!other || other->session->mode() == Mode::sealed);
              }),
              "it arrives where the others are");
        const auto to = targets_of(world, me.name);
        expect(to.size() == reported + 1 && to.back() == "stag0102", "one BARRIER on the new link");
        const auto told = me.session->take_notices();
        expect(!has_notice(told, "playing apart") && !has_notice(told, "did not answer") && !has_notice(told, "removed"), "nobody plays apart");
        world.run(3.0);
        expect(me.session->inst() != 0 && me.session->wid() == 7 && me.session->host() == 1 && !me.session->hub(), "a registered stage group of the instance");
        const int own = me.session->own_slot();
        expect(me.engine.player(own) == id && me.engine.identity_ == own, "with its own character");
        expect(value(me.engine.story.flags, 19) == 1, "on the instance's story");
        if (other) {
            expect(me.session->inst() == other->session->inst() && me.session->present() == other->session->present() &&
                      std::popcount(unsigned(me.session->present())) == 2,
                  "in one stage group");
            const auto compared = world.hub.netfp_compared, mismatches = world.hub.netfp_mismatches;
            world.run(3.0);
            expect(world.hub.netfp_mismatches == mismatches && world.hub.netfp_compared >= compared + 2, "with equal fingerprints");
        }
        return;
    }
    expect(world.run_until(12, [&] { return me.engine.stage() == "stagml11" && me.session->mode() == Mode::solo && !me.session->going_home(); }),
          "it goes home from the gate");
    const auto to = targets_of(world, me.name);
    expect(to.size() == reported + 1 && to.back() == "stagml11", "its BARRIER names the lobby");
    expect(me.engine.serial_ == serial + 1 && me.engine.redirected_point == 3, "straight, no stage of the gone instance in between");
    expect(has_notice(me.session->take_notices(), back == Return::restarted ? "The server restarted. Back on your own story." : "The instance has ended."), "it is told");
    world.run(0.5);
    expect(me.session->wid() == 0 && me.session->hub() && me.session->present() == 1 && me.session->own_slot() == 0 && me.engine.player(0) == id,
          "its own character");
    expect(me.session->holds_own_story() && value(me.engine.story.flags, 19) == 0 && value(me.engine.story.flags, 20) == 1, "on its own story");
}

void gate_reconnects() {
    std::string failed; // (every case runs: each is its own)
    const auto run = [&](const std::string& name, Cut cut, Return back, bool guest, bool alone) {
        try {
            gate_reconnect(cut, back, guest, alone);
        } catch (const std::exception& error) {
            failed += "\n  " + name + ": " + error.what();
        }
    };
    const std::pair<const char*, Cut> cuts[] = {{"its BARRIER lost", Cut::barrier_lost},
                                                {"the link dies as it parks", Cut::in_the_send},
                                                {"before the answer", Cut::undecided},
                                                {"the answer lost", Cut::answer_lost},
                                                {"it walked there without a link", Cut::walked_offline}};
    const std::pair<const char*, Return> returns[] = {{"resumed", Return::resumed},
                                                      {"not resumed", Return::unresumed},
                                                      {"the instance is gone", Return::ended},
                                                      {"the server restarted", Return::restarted}};
    struct Who {
        const char* name;
        bool guest, alone;
    };
    for (const auto& who : {Who{"a guest", true, false}, Who{"the host of a group", false, false}, Who{"a host alone", false, true}})
        for (const auto& [cut_name, cut] : cuts)
            for (const auto& [back_name, back] : returns) {
                // (Resumed: only while the relay got no BARRIER of the stage group. Without a link only a member alone goes on playing.)
                if (back == Return::resumed && (cut == Cut::undecided || cut == Cut::answer_lost)) continue;
                if (cut == Cut::walked_offline && !who.alone) continue;
                run(std::string(who.name) + ", " + cut_name + ", " + back_name, cut, back, who.guest, who.alone);
            }
    check(failed.empty(), "a link lost at a gate:" + failed);
}

// The same at the lobby's gate, for what only a departure from home has. The gate form's answer: a BARRIER lost with the link goes
// again with its plan (the relay keeps the CHOICE for it; before, the relay asked a second time). A guest whose arrival was decided
// but not heard comes back with its seat, and the relay's second answer is one inside the instance, a merge: the host's story takes
// the place of the own one all the same (else the own one's progress went on as the host's).
void lobby_gate_reconnect() {
    {
        World world;
        world.hub.co_arrival_hold = 0.2;
        world.hub.prompt = prompt_rows();
        auto& a = at_gate(world, "lee", 2);
        a.input = press_a_at(a.session->tick() + 30);
        check(world.run_until(5, [&] { return a.session->prompt().has_value(); }), "the gate form opened");
        const auto plan = world.hub.plans.back().plan;
        for (int i = 0; i < 3; ++i) key(a, dw4::pad_button::down, world.now);
        check(a.session->prompt()->new_instance(), "New instance");
        key(a, dw4::pad_button::a, world.now);
        check(run_passes(world, 5, [&] { return world.hub.choices.size() == 1; }), "the relay has the CHOICE");
        world.hub.drop(2);
        world.run(1.0);
        check(a.engine.pending_ && world.hub.barrier_plans.empty(), "it stands at the gate, its BARRIER went with the link");
        a.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
        check(world.run_until(5, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "it departs");
        check(world.hub.barrier_plans == std::vector<std::uint16_t>{plan}, "its BARRIER names the answered plan");
        check(a.engine.undecided_loads == 0 && !a.session->prompt(), "nobody asks again");
    }
    {
        World world;
        world.hub.co_arrival_hold = 0.2;
        dw4::engine::RoomStory host;
        host.flags[19] = 1;
        host.revision = 40;
        world.hub.room_story.flags[20] = 1;
        world.hub.room_story.revision = 3;
        world.hub.shape_ok = [&world, host, arrived = false](std::uint32_t member, w::BarrierOk& ok) mutable {
            if (ok.decision == w::Decision::dissolve) {
                ok.owner = member;
                ok.story_mode = w::StoryMode::replace;
                return;
            }
            ok.wid = 7;
            ok.host = ok.owner = 9;
            ok.box = 1;
            ok.arrival = arrived ? w::Arrival::none : w::Arrival::guest_new;
            ok.story_mode = arrived ? w::StoryMode::merge : w::StoryMode::replace;
            ok.story = dw4::engine::story::encode_story(host);
            ok.story_revision = host.revision;
            arrived = true;
        };
        auto& b = world.add("lee", 2);
        b.engine.who[0] = 2;
        b.input = press_in({{"stagis10", 20}, {"stagml11", 200}}, fake::kExitButton);
        check(world.run_until(5, [&] { return b.engine.stage() == "stagml11" && value(b.engine.story.flags, 20) == 1; }), "at home on the own story");
        check(run_passes(world, 10, [&] { return world.hub.barriers.size() >= 2 && !world.hub.members[2].parked; }), "decided");
        world.hub.drop(2);
        world.hub.welcome_wid[2] = 7;
        world.run(1.0);
        b.session->attach(world.hub.connect(2, "lee"), world.now, "t-lee-2");
        check(world.run_until(5, [&] { return b.engine.stage() == "stag0101" && b.session->mode() == Mode::solo; }), "it arrives");
        world.run(0.5);
        check(b.session->wid() == 7 && b.session->host() == 9 && !b.session->holds_own_story() && b.engine.undecided_loads == 0, "a guest in 9's instance");
        check(value(b.engine.story.flags, 19) == 1 && value(b.engine.story.flags, 20) == 0, "the host's story in place of the own");
        check(b.engine.host_settings.has_value(), "and the host's settings");
        const auto frames = world.hub.story_frames.size();
        world.run(2.0);
        check(world.hub.story_frames.size() == frames, "nothing of the own story goes into the host's");
    }
    {
        // The OK line of the reconnect came, its WELCOME not yet: a barrier reached in between waits for it (the WELCOME names the
        // group the BARRIER goes under; one sent before it was answered under a group the session no longer had).
        World world;
        world.hub.co_arrival_hold = 0.2;
        auto& a = world.add("kim", 1);
        a.input = press_in({{"stagis10", 20}, {"stagml11", 60}}, fake::kExitButton);
        check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "in the field");
        world.run(1.0);
        world.hub.drop(1);
        world.hub.wid_forgotten.insert(1);
        world.hub.welcome_delay = 0.5;
        world.run(0.2);
        a.session->attach(world.hub.connect(1, "kim"), world.now, "t-kim-2");
        check(run_passes(world, 2, [&] { return a.session->connected(); }), "the OK came");
        a.input = press_in({{"stag0101", a.session->tick() + 2}}, fake::kExitButton);
        check(run_passes(world, 0.2, [&] { return a.engine.pending_.has_value(); }), "at the gate before the WELCOME");
        const auto sent = world.hub.barriers.size();
        world.run(0.2);
        check(world.hub.barriers.size() == sent && a.engine.pending_, "no BARRIER, no step");
        check(world.run_until(3, [&] { return a.engine.stage() == "stag0102" && a.session->mode() == Mode::solo; }), "it goes on after the WELCOME");
        world.run(0.2);
        check(world.hub.barriers.size() == sent + 1 && a.session->inst() != 0 && a.engine.undecided_loads == 0, "with one BARRIER, registered");
    }
}

// The target of a join walks to its next gate while the joiner's engine, a copy of the target's, still replays (the ticks the
// relay sealed after that barrier are there too) or waits for its JOIN. The joiner's engine never loads the target's next stage: it
// takes its own load as the relay answers, whatever number the target's visit has by then. That load is of the joined stage, or, for
// a traveller ("Go to Kim", who plays elsewhere), of the stage behind the gate it left by, which the relay's answer then names.
// (Before: an answer that named another stage than the target's was dropped, and the traveller stood at the target's gate for good.)
void target_leaves_a_waiting_joiner(bool travel, bool replaying, std::uint32_t ahead) {
    const std::string name = std::string("the target leaves while the ") + (travel ? "traveller " : "joiner ") +
                             (replaying ? "replays" : "waits for its JOIN") + ", visit + " + std::to_string(ahead) + ": ";
    const std::string joined = travel ? "stag0102" : "stag0101";
    World world;
    world.hub.co_arrival_hold = 0.5;
    world.hub.suggested_delay = 4;
    world.hub.hold_joins = true;
    world.hub.shape_ok = [&](std::uint32_t member, w::BarrierOk& ok) {
        if (member == 2 && ok.notice == w::Notice::hold_expired) ok.visit += ahead;
    };
    auto& a = world.add("kim", 1);
    a.engine.who[0] = 1;
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), name + "A in stag0101");
    if (travel) {
        a.input = press_in({{"stag0101", a.session->tick() + 20}}, fake::kExitButton);
        check(world.run_until(10, [&] { return a.engine.stage() == joined && a.session->mode() == Mode::solo; }), name + "A went on");
        a.input = nullptr;
        world.hub.traveling[2] = a.session->inst();
    }
    world.run(4);
    auto& b = world.add("lee", 2);
    b.engine.who[0] = 2;
    b.engine.slow_replay = replaying;
    b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    // (The replay: the ticks are there before it starts, with its state.)
    check(run_passes(world, 20,
                     [&] {
                         return replaying ? b.session->mode() == Mode::transition && world.hub.members[2].observing != 0
                                          : b.session->mode() == Mode::observing;
                     }),
          name + "it does");
    const auto serial = a.engine.serial_; // (the copy's)
    world.hub.target_left_delay = 2;
    if (replaying) {
        // The leader's exit, then ticks of the visit the relay had sealed when the BARRIER came. (No more of the leader's own.)
        world.hub.drop(1);
        auto& inst = world.hub.instances[b.session->inst()];
        const std::uint32_t next = inst.log.rbegin()->first + 1;
        std::vector<w::TickBody> late(40);
        for (auto& t : late) t.present = 1;
        late[0].pads[0].buttons = std::uint16_t(fake::kExitButton);
        world.hub.send_ticks(2, w::Type::live, inst, next, late, world.now);
    } else {
        const auto at = a.session->tick() + 20;
        a.input = [at](const fake::Client& c) -> std::uint32_t { return c.session->tick() == at ? fake::kExitButton : 0u; };
    }
    check(run_passes(world, 10, [&] { return b.engine.pending_.has_value() && b.engine.serial_ >= serial; }),
          name + "its engine reaches the target's gate");
    world.run(1.0);
    check(b.engine.pending_ && b.engine.stage() == joined && b.engine.serial_ == serial && b.engine.undecided_loads == 0,
          name + "and stands there");
    if (replaying) return;
    check(world.hub.members[2].observing == 0 && world.hub.barriers_while_joining == 1, name + "its BARRIER is none of the target's");
    check(world.run_until(10, [&] { return b.session->mode() == Mode::solo; }), name + "it plays on its own");
    world.run(1.0);
    check(b.engine.stage() == "stag0101" && b.session->own_slot() == 0 && b.session->present() == 1 && b.engine.player(0) == 2 &&
              b.session->inst() != 0 && b.session->inst() != a.session->inst(),
          name + "its own character in its own load of the stage (" + mode_name(b.session->mode()) + ", " + b.engine.stage() + ", character " +
              std::to_string(b.engine.player(0)) + ")");
    check(b.engine.undecided_loads == 0 && world.hub.members[2].inst == b.session->inst(), name + "where the relay has it");
    check(has_notice(b.session->take_notices(), "on your own"), name + "it is told");
}

void targets_leave_waiting_joiners() {
    std::string failed; // (every case runs: each is its own)
    for (const bool travel : {false, true})
        for (const bool replaying : {true, false})
            for (const std::uint32_t ahead : {0u, 1u}) {
                try {
                    target_leaves_a_waiting_joiner(travel, replaying, ahead);
                } catch (const std::exception& error) {
                    failed += std::string("\n  ") + error.what();
                }
            }
    check(failed.empty(), "a target that leaves:" + failed);
}

// The same with a target that loads the joined stage again: the joiner's engine stands at that barrier, and the relay's answer makes
// it a co-arrival of the new visit (it names the reused stage group, whose visit counts on already), or, given up, ends its join.
void target_loads_the_stage_again() {
    for (const bool given_up : {false, true}) {
        const std::string name = std::string("the target loads the stage again, the joiner ") + (given_up ? "goes on alone: " : "follows: ");
        World world;
        world.hub.co_arrival_hold = 0.5;
        world.hub.suggested_delay = 4;
        world.hub.hold_joins = true;
        world.hub.target_left_delay = 2;
        if (given_up)
            world.hub.shape_ok = [](std::uint32_t member, w::BarrierOk& ok) {
                if (member != 2 || ok.decision != w::Decision::co_arrive) return;
                ok.decision = w::Decision::new_instance;
                ok.mode = w::Mode::solo;
                ok.notice = w::Notice::hold_expired;
                ok.new_inst = 900;
                ok.new_visit = 1;
                ok.own_slot = 0;
                ok.slot_map = {-1, 0, -1, -1};
                ok.co_arrivals.clear();
            };
        auto& a = world.add("kim", 1);
        a.engine.who[0] = 1;
        a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), name + "A in stag0101");
        world.run(4);
        auto& b = world.add("lee", 2);
        b.engine.who[0] = 2;
        b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(run_passes(world, 20, [&] { return b.session->mode() == Mode::observing; }), name + "B waits for its JOIN");
        const auto serial = b.engine.serial_;
        a.engine.route = b.engine.route = {"stagis10", "stagml11", "stag0101", "stag0101"};
        const auto at = a.session->tick() + 20;
        const auto inst = a.session->inst();
        a.input = [at, inst](const fake::Client& c) -> std::uint32_t { return c.session->inst() == inst && c.session->tick() == at ? fake::kExitButton : 0u; };
        check(run_passes(world, 10, [&] { return b.engine.pending_.has_value(); }), name + "its engine reaches the target's gate");
        world.run(1.0);
        check(b.session->mode() == Mode::parked && b.engine.serial_ == serial, name + "and stands there");
        if (given_up) {
            check(world.run_until(10, [&] { return b.session->mode() == Mode::solo; }), name + "it plays on its own");
            check(b.session->inst() == 900 && b.session->own_slot() == 0 && b.session->present() == 1 && b.engine.player(0) == 2, name + "its own character");
            continue;
        }
        check(world.run_until(10, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }), name + "both sealed");
        world.run(1.0);
        check(b.session->inst() == a.session->inst() && b.session->own_slot() == 1 && b.engine.player(1) == 2 && b.engine.player(0) == 1,
              name + "each character in its slot of the new visit");
        check(world.hub.netfp_mismatches == 0, name + "equal fingerprints");
    }
}

// Release 0.2.6 (GM4): the GM ops' paths on the client. A hub's STAFF_OP goes
// into the engine's staff queue and is answered after the step that applied
// it; one that comes in a UI stage (stagIS*, the title) waits unanswered and
// is answered moved once the stage group changed; one for another instance or
// visit, while parked at a barrier, or into a field group never reaches the
// engine and is answered moved; a sealed
// group's STAFF event is answered by its target alone, and a resync's replay
// of it answers nothing, while one the replay ran first is answered at the
// resync's end (GM4's review); JOIN_REQ kind 4 seals J for a solo leader; an answer
// made while the link is down goes after the next WELCOME.
void staff_session() {
    const auto applied = std::uint8_t(dw4::engine::StaffResult::applied);
    const auto moved = std::uint8_t(dw4::engine::StaffResult::moved);
    const auto dones = [](const fake::Hub& hub, std::uint32_t id) {
        std::vector<std::pair<std::string, w::StaffDoneMsg>> out;
        for (const auto& d : hub.staff_dones)
            if (d.second.id == id) out.push_back(d);
        return out;
    };
    const auto only = [&](const fake::Hub& hub, std::uint32_t id, const std::string& name, const w::StaffDoneMsg& want) {
        const auto d = dones(hub, id);
        return d.size() == 1 && d[0].first == name && d[0].second == want;
    };
    {
        // The hub path. First the UI stage (the fake's start, stagis10, as the title).
        World world;
        auto& a = world.add("kim", 1);
        check(world.run_until(5, [&] { return a.session->mode() == Mode::solo && a.session->hub(); }), "kim is in the title's hub group");
        world.run(0.5);
        world.hub.send_staff_load(1, 804, 21, world.now);
        world.run(0.5);
        check(a.engine.spawn_reads.empty() && world.hub.staff_loads.empty(), "no reads in the lobby");
        world.hub.send_staff_op(1, 40, 6, {0, 0, 0, 0}, world.now);
        world.run(0.5);
        check(a.engine.staff_calls.empty() && dones(world.hub, 40).empty(), "an op in a UI stage waits, unanswered");
        const auto title_inst = a.session->inst(), title_visit = a.session->visit();
        a.input = press_in({{"stagis10", a.session->tick() + 20}}, fake::kExitButton);
        check(world.run_until(5, [&] { return a.engine.stage() == "stagml11" && a.session->mode() == Mode::solo &&
                                                    (a.session->inst() != title_inst || a.session->visit() != title_visit); }),
              "kim goes on to the hub stagml11");
        world.run(0.3);
        check(a.engine.staff_calls.empty() && only(world.hub, 40, "kim", {40, moved, 0, 0}), "then it is answered moved, never applied");
        const auto inst = a.session->inst(), visit = a.session->visit();
        world.hub.send_staff_op(1, 41, 6, {7, 0, 0, 0}, world.now);
        world.run(0.5);
        check(a.engine.staff_calls.size() == 1 && a.engine.staff_calls[0].id == 41 && a.engine.staff_calls[0].slot == a.session->own_slot() &&
                  a.engine.staff_calls[0].op == 6 && a.engine.staff_calls[0].args == std::array<std::int32_t, 4>{7, 0, 0, 0} &&
                  a.engine.staff_calls[0].late == 0,
              "the hub's STAFF_OP reached the engine once, with its id, slot, op and arguments");
        check(only(world.hub, 41, "kim", {41, applied, 0, 7}), "answered applied once, after the step that applied it");
        check(a.session->take_staff_applied().empty(), "GM4b: a presence op (6, heal) is not named in an upload");
        world.hub.send_staff_op(1, 42, 6, {0, 0, 0, 0}, world.now, std::make_pair(inst, visit + 1));
        world.hub.send_staff_op(1, 43, 6, {0, 0, 0, 0}, world.now, std::make_pair(inst + 100, visit));
        world.run(0.5);
        check(a.engine.staff_calls.size() == 1, "an op for another visit or instance never reaches the engine");
        check(only(world.hub, 42, "kim", {42, moved, 0, 0}) && only(world.hub, 43, "kim", {43, moved, 0, 0}), "both are answered moved");
        // An op that waits (the slot is not staff-safe) is answered when it applies; the link breaks meanwhile: the
        // answer goes after the next WELCOME, once.
        a.engine.staff_hold = true;
        world.hub.send_staff_op(1, 44, 6, {3, 0, 0, 0}, world.now);
        world.run(0.5);
        check(a.engine.staff_calls.size() == 2 && dones(world.hub, 44).empty(), "a waiting op is not answered yet");
        world.hub.drop(1);
        world.run(0.5);
        a.engine.staff_hold = false;
        world.run(0.5);
        check(a.session->mode() == Mode::solo && a.session->wants_transport() && dones(world.hub, 44).empty(),
              "applied while the link is down: the answer waits");
        a.session->attach(world.hub.connect(1, "kim"), world.now, "t-kim-2");
        check(world.run_until(5, [&] { return !dones(world.hub, 44).empty(); }), "the answer goes after the next WELCOME");
        world.run(1.0);
        check(only(world.hub, 44, "kim", {44, applied, 0, 3}), "applied, once");
        // At a barrier (parked, the relay's answer not there yet) the hub's op is answered moved.
        world.hub.answer_barriers = false;
        a.input = press_in({{"stagml11", a.session->tick() + 20}}, fake::kExitButton);
        check(world.run_until(5, [&] { return a.session->mode() == Mode::parked; }), "kim parks at the hub's exit");
        const auto parked_inst = a.session->inst(), parked_visit = a.session->visit();
        world.hub.send_staff_op(1, 45, 6, {0, 0, 0, 0}, world.now, std::make_pair(parked_inst, parked_visit));
        world.run(0.3);
        check(a.session->mode() == Mode::parked && a.engine.staff_calls.size() == 2 && only(world.hub, 45, "kim", {45, moved, 0, 0}),
              "an op that reaches a parked member is answered moved, never applied");
        world.hub.answer_barriers = true;
    }
    {
        // A private hub TP starts HOME only in the addressed visit. Its
        // success comes later, from the destination's placement.
        World world;
        auto& a = world.add("kim", 1);
        a.input = press_in({{"stagis10", 30}}, fake::kExitButton);
        check(world.run_until(5, [&] { return a.engine.stage() == "stagml11" && a.session->mode() == Mode::solo; }), "TP: in the lobby");
        world.run(0.5);
        const auto inst = a.session->inst(), visit = a.session->visit();
        world.hub.send_staff_op(1, 46, 10, {-2, 0, 0, 0}, world.now, std::make_pair(inst, visit + 1));
        a.engine.figure_busy = true;
        world.hub.send_staff_op(1, 47, 10, {-1, 0, 0, 0}, world.now);
        world.run(0.3);
        check(only(world.hub, 46, "kim", {46, moved, 0, 0}) && only(world.hub, 47, "kim", {47, moved, 0, 0}) &&
                  a.engine.staff_calls.empty() && a.engine.homes == 0, "TP: stale departure and busy arrival are retried");
        a.engine.figure_busy = false;
        world.hub.send_staff_op(1, 48, 10, {-1, 123, 456, 789}, world.now);
        world.run(0.3);
        check(a.engine.staff_calls.size() == 1 && a.engine.staff_calls[0].args == std::array<std::int32_t, 4>{-1, 123, 456, 789},
              "TP: only the current hub accepts a fresh position");
        world.hub.answer_barriers = false;
        world.hub.send_staff_op(1, 49, 10, {-2, 0, 0, 0}, world.now);
        check(world.run_until(5, [&] { return a.session->mode() == Mode::parked; }) && a.engine.homes == 1 &&
                  dones(world.hub, 49).empty() && a.engine.staff_calls.size() == 1, "TP: HOME leads to the barrier without a false success");
    }
    {
        // A solo-led field group: STAFF_OP is answered moved (the group is logged); JOIN_REQ kind 4 seals J with the
        // STAFF event, the leader leads alone again from J + 1.
        World world;
        world.hub.co_arrival_hold = 0.3;
        world.hub.suggested_delay = 4;
        auto& b = guest_of_nine(world);
        world.run(2.0);
        check(b.session->mode() == Mode::solo && !b.session->hub(), "lee leads a field group alone");
        using dw4::engine::SpawnRead;
        world.hub.send_staff_load(2, 805, 21, world.now, true);
        world.run(0.5);
        check(b.engine.spawn_reads.empty() && world.hub.staff_loads.empty(), "no reads across stage visits");
        b.engine.spawn_read = SpawnRead::pending;
        const auto load = world.hub.send_staff_load(2, 806, 22, world.now);
        world.run(0.5);
        check(!b.engine.spawn_reads.empty() && b.engine.spawn_reads.front() == 22 && world.hub.staff_loads.empty(), "the read is still pending");
        b.engine.spawn_read = SpawnRead::ready;
        world.run(0.5);
        check(world.hub.staff_loads == std::vector<w::StaffLoaded>{{load.inst, load.visit, load.id, 0}}, "one report of a completed read");
        b.engine.spawn_read = SpawnRead::failed;
        world.hub.send_staff_load(2, 807, 23, world.now);
        world.run(0.5);
        check(world.hub.staff_loads.size() == 2 && world.hub.staff_loads.back() == w::StaffLoaded{load.inst, load.visit, 807, 2} &&
              b.engine.staff_calls.empty(), "a failed read is reported without a staff action");
        world.hub.send_staff_op(2, 51, 6, {0, 0, 0, 0}, world.now);
        world.run(0.5);
        check(b.engine.staff_calls.empty() && only(world.hub, 51, "lee", {51, moved, 0, 0}),
              "a STAFF_OP into a field group never reaches the engine and is answered moved");
        const auto joins = world.hub.join_ats;
        world.hub.ask_staff(2, 52, 4, {500, 0, 1, 0}, world.now);
        check(world.run_until(10, [&] { return !dones(world.hub, 52).empty(); }), "the op of JOIN_REQ staff is answered");
        check(world.hub.join_ats == joins + 1, "lee answered JOIN_AT");
        check(b.engine.staff_calls.size() == 1 && b.engine.staff_calls[0].id == 52 && b.engine.staff_calls[0].late == 0,
              "SEALED(J)'s STAFF event reached the engine at its tick");
        check(only(world.hub, 52, "lee", {52, applied, 0, 500}), "answered applied");
        check(b.session->take_staff_applied() == std::vector<std::uint32_t>{52}, "GM4b: the applied data op (4, bits) is named");
        check(world.run_until(5, [&] { return b.session->mode() == Mode::solo; }), "lee leads alone again from J + 1");
        check(!b.session->take_kit_change(), "ordinary staff edits have no separate kit save");
        world.hub.ask_staff(2, 53, 19, {-1, 0, 0, 0}, world.now);
        check(world.run_until(10, [&] { return !dones(world.hub, 53).empty(); }), "the loadout is answered on its sealed tick");
        check(b.session->take_kit_change() && !b.session->take_kit_change() && b.session->take_staff_applied().empty(),
              "best equip asks for a single early save without a database merge ID");
    }
    {
        // A sealed group: only the target answers; a resync replays the STAFF event and answers nothing.
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        co_arrive(world, a, b);
        world.run(3);
        world.hub.stamp_staff(2, 77, 1, {9, 10, 50, 2});
        world.run(3);
        check(a.engine.staff_calls.size() == 1 && b.engine.staff_calls.size() == 1, "the STAFF event reached both engines");
        check(only(world.hub, 77, "lee", {77, applied, 0, 9}), "only its target answers, applied");
        check(b.session->take_staff_applied() == std::vector<std::uint32_t>{77} && a.session->take_staff_applied().empty(),
              "GM4b: only the target's uploads name it");
        check(world.hub.netfp_mismatches == 0, "equal fingerprints");
        b.engine.state_ ^= 0x55; // a desync on B's machine
        world.run(2);
        const auto restores = b.engine.restores;
        world.hub.resync(2, world.now);
        check(world.run_until(10, [&] { return b.engine.restores > restores && b.session->mode() == Mode::sealed; }), "B resynced");
        check(b.engine.staff_calls.size() == 2, "the replay applied the STAFF event again");
        world.run(3);
        check(only(world.hub, 77, "lee", {77, applied, 0, 9}), "a replayed step answers nothing");
        check(b.session->take_staff_applied() == std::vector<std::uint32_t>{77}, "GM4b: the replay's applied op is named again (kept once)");
        check(world.hub.staff_dones.size() == 1, "no other answer");
    }
    {
        // GM4's review: the relay stamps a resyncing member's op too. Its
        // engine runs it first in the catch-up's replay; nobody else answers
        // for the slot, so the resync's end does (from the engine's ring).
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        co_arrive(world, a, b);
        world.run(3);
        b.engine.state_ ^= 0x55; // a desync on B's machine
        world.run(2);
        const auto restores = b.engine.restores;
        world.hub.state_pacing = 1.0; // (the sealed ticks go first, the stamped one among them)
        world.hub.resync(2, world.now);
        world.hub.stamp_staff(2, 78, 4, {500, 0, 0, 0});
        check(world.run_until(10, [&] { return b.engine.restores > restores && b.session->mode() == Mode::sealed; }), "B resynced");
        world.run(3);
        check(b.engine.staff_calls.size() == 1 && b.engine.staff_calls[0].id == 78 && b.engine.staff_calls[0].replay,
              "B's engine met the op first in the replay");
        check(a.engine.staff_calls.size() == 1 && !a.engine.staff_calls[0].replay, "A's engine ran it live");
        check(only(world.hub, 78, "lee", {78, applied, 0, 500}), "the resync's end answered it, once, as its target");
        check(b.session->take_staff_applied() == std::vector<std::uint32_t>{78} && a.session->take_staff_applied().empty(),
              "GM4b: the target's uploads name it once");
        check(world.hub.staff_dones.size() == 1, "no other answer");
        // A second resync replays it again: answered already, nothing more.
        b.engine.state_ ^= 0x55;
        world.run(2);
        const auto restores2 = b.engine.restores;
        world.hub.resync(2, world.now);
        check(world.run_until(10, [&] { return b.engine.restores > restores2 && b.session->mode() == Mode::sealed; }), "B resynced again");
        world.run(3);
        check(world.hub.staff_dones.size() == 1, "a second resync answers nothing again");
    }
    const auto line_of = [](const fake::Hub& hub, const std::string& text) {
        for (std::size_t i = 0; i < hub.log_lines.size(); ++i)
            if (hub.log_lines[i].rfind(text, 0) == 0) return int(i);
        return -1;
    };
    {
        // The 0.2.6 security round (relay-1, 026_SECURITY_carry.md): a JOIN
        // replaces the member's engine and its carry holds no staff part. The
        // own slot's op that waits there goes back as STAFF_DONE moved at
        // BARRIER_OK, before READY (the relay stamps it again in the new
        // group); the fallback's engine holds none of it.
        World world;
        world.hub.co_arrival_hold = 0.5;
        world.hub.suggested_delay = 4;
        auto& a = world.add("kim", 1);
        a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
        check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "kim leads stag0101 alone");
        world.run(3);
        auto& b = world.add("lee", 2);
        b.input = press_in({{"stagis10", 30}}, fake::kExitButton);
        check(world.run_until(10, [&] { return b.engine.stage() == "stagml11" && b.session->mode() == Mode::solo && b.session->hub(); }),
              "lee is in the hub");
        world.run(0.5);
        b.engine.staff_hold = true;
        world.hub.send_staff_op(2, 60, 4, {500, 0, 0, 0}, world.now);
        world.run(0.5);
        check(b.engine.staff_calls.size() == 1 && b.engine.staff_waiting_.size() == 1 && dones(world.hub, 60).empty(),
              "lee's op waits in its engine (not staff-safe)");
        b.input = press_in({{"stagml11", b.session->tick() + 20}}, fake::kExitButton);
        check(world.run_until(20, [&] { return b.session->mode() == Mode::sealed && a.session->mode() == Mode::sealed; }),
              "lee joins kim's stag0101");
        check(only(world.hub, 60, "lee", {60, moved, 0, 0}), "the waiting op went back as moved, once");
        const int handed = line_of(world.hub, "staff_done lee 60"), ready = line_of(world.hub, "ready lee");
        check(handed >= 0 && ready > handed, "the moved went before lee's READY");
        check(b.engine.staff_waiting_.empty() && b.engine.staff_calls.size() == 1 && b.session->take_staff_applied().empty(),
              "nothing of it waits or applied on lee's side");
        check(world.hub.netfp_mismatches == 0, "equal fingerprints");
    }
    {
        // A co-arrival: lee's op waits in its hub engine when it leaves; at
        // BARRIER_OK co_arrive it goes back as moved, once. A co-arrival has no
        // catch-up (on_state's co_arrival branch: the base's load snapshot, a
        // member from tick 0, the group sealed after every SNAPHASH), so an op
        // the relay stamps for it while it waits for that state runs live on
        // both engines and only lee answers it, once.
        World world;
        world.hub.co_arrival_hold = 3.0;
        world.hub.suggested_delay = 6;
        auto& a = world.add("kim", 1);
        auto& b = world.add("lee", 2);
        a.input = press_in({{"stagis10", 20}, {"stagml11", 200}}, fake::kExitButton);
        b.input = press_in({{"stagis10", 20}}, fake::kExitButton);
        check(world.run_until(10, [&] { return b.engine.stage() == "stagml11" && b.session->mode() == Mode::solo && b.session->hub(); }),
              "lee is in the hub");
        b.engine.staff_hold = true;
        world.hub.send_staff_op(2, 61, 4, {300, 0, 0, 0}, world.now);
        world.run(0.5);
        check(b.engine.staff_waiting_.size() == 1 && dones(world.hub, 61).empty(), "lee's op waits in its engine");
        check(world.run_until(10, [&] { return a.session->mode() == Mode::parked; }), "kim parks first (the base)");
        b.input = press_in({{"stagml11", b.session->tick() + 10}}, fake::kExitButton);
        check(world.run_until(20, [&] { return b.session->mode() == Mode::waiting_state; }), "lee co-arrives and waits for the state");
        check(only(world.hub, 61, "lee", {61, moved, 0, 0}), "the waiting op went back as moved at BARRIER_OK co_arrive, once");
        b.engine.staff_hold = false;
        world.hub.stamp_staff(2, 79, 4, {500, 0, 0, 0});
        check(world.run_until(20, [&] { return a.session->mode() == Mode::sealed && b.session->mode() == Mode::sealed; }), "both sealed");
        world.run(3);
        check(line_of(world.hub, "co-arrival kim + lee") >= 0, "a co-arrival");
        check(b.engine.staff_calls.size() == 2 && b.engine.staff_calls[1].id == 79 && !b.engine.staff_calls[1].replay && a.engine.staff_calls.size() == 1 &&
                  a.engine.staff_calls[0].id == 79 && !a.engine.staff_calls[0].replay,
              "the op stamped for the co-arriver ran live on both engines (no catch-up)");
        std::string answers;
        for (const auto& d : world.hub.staff_dones)
            answers += " " + d.first + ":" + std::to_string(d.second.id) + "/" + std::to_string(unsigned(d.second.result));
        check(only(world.hub, 79, "lee", {79, applied, 0, 500}) && world.hub.staff_dones.size() == 2, "only lee answered it, once (" + answers + ")");
        check(b.session->take_staff_applied() == std::vector<std::uint32_t>{79} && a.session->take_staff_applied().empty(),
              "GM4b: the target's uploads name it once");
        check(world.hub.netfp_mismatches == 0, "equal fingerprints");
    }
}

// The real Session against the same fake relay. No settings or protocol
// differences on the wire, including with a peer on the old clock.
void rollback_play(bool both) {
    World world;
    world.hub.co_arrival_hold = 0.25;
    world.hub.suggested_delay = 7;
    auto& a = world.add("kim", 1);
    a.session->set_rollback(true);
    a.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(10, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == Mode::solo; }), "rollback leader solo");
    world.run(3);
    check(!a.session->rollback_active() && !a.guesses, "no guesses on a solo leader");
    auto& b = world.add("lee", 2);
    b.session->set_rollback(both);
    b.input = press_in({{"stagis10", 30}, {"stagml11", 40}}, fake::kExitButton);
    check(world.run_until(20, [&] { return b.session->mode() == Mode::sealed && a.session->mode() == Mode::sealed; }), "rollback after JOIN");
    check(a.session->rollback_active() && b.session->rollback_active() == both, "only opting members predict");
    check(b.engine.replayed > 100 && b.session->own_slot() == 1, "late arrival caught up and owns the right slot");
    const auto pass = [&] {
        constexpr double elapsed = 1.0 / 144;
        world.now += elapsed;
        world.hub.tick(world.now);
        a.frame(world.now, elapsed);
        b.frame(world.now, elapsed);
    };
    for (int i = 0; i < 144 * 6; ++i) pass();
    check(a.guesses > 200 && a.reused > 20 && (b.guesses > 0) == both, "real predictions and unchanged subfield pictures");
    const auto& latency = a.session->stats().delayed_total();
    check(latency.samples > 240 && latency.exec_quantile(0.5) <= kFieldSeconds, "execution latency measured at the first displayed prediction");
    check(world.hub.netfp_compared >= 4 && !world.hub.netfp_mismatches, "fingerprints use sealed inputs only");

    constexpr auto key = dw4::pad_button::right;
    bool pressed = false;
    int seen = 0;
    std::uint32_t shown = 0, played = 0;
    a.input = [&](const fake::Client& c) {
        if (pressed || c.session->rollback_redraw()) return 0u;
        pressed = true;
        return std::uint32_t(key);
    };
    a.guessed = [&](std::uint32_t tick, const auto& pads) {
        if ((pads[0].buttons & key) && !shown) shown = tick;
    };
    a.played = [&](const fake::Client& c, const auto& pads) {
        if (pads[0].buttons & key) {
            ++seen;
            played = c.session->tick();
        }
    };
    for (int i = 0; i < 144; ++i) pass();
    check(pressed && shown && seen == 1 && played == shown, "a tap with no sealed step was shown, sent and confirmed exactly once");

    auto& instance = world.hub.instances.at(a.session->inst());
    for (const int delay : {11, 6}) {
        w::Event change{w::EventKind::delay};
        change.slot = 0;
        change.delay = std::uint8_t(delay);
        instance.events[instance.next_seal + 8].push_back(change);
        for (int i = 0; i < 144 * 2; ++i) pass();
        check(a.session->delay() == delay, "DELAY follows the pad clock");
    }
    check(!world.hub.netfp_mismatches && seen == 1, "no second press or divergence across DELAY");
    // A one-frame tap sent for a tick that will never be sealed. The
    // previous picture has already shown it when LEAD_FROM arrives.
    a.input = [&](const fake::Client& c) {
        if (pressed && c.session->mode() == Mode::sealed) {
            pressed = false;
            return std::uint32_t(key);
        }
        return 0u;
    };
    shown = played = 0;
    const auto lead = instance.next_seal + 2;
    w::Event end{w::EventKind::lead_from};
    end.tick = lead;
    instance.events[lead - 1].push_back(end);
    instance.lead_from = lead;
    for (int i = 0; i < 144 && a.session->mode() != Mode::solo; ++i) pass();
    check(!a.session->rollback_active() && a.session->mode() == Mode::solo, "the last tick handed the leader back to its own clock");
    check(shown >= lead && shown == played && a.session->tick() > shown, "shown lead pads ran on the same pass, in their original ticks");
    for (int i = 0; i < 30; ++i) pass();
    check(seen == 2 && !a.engine.lost_traversals, "no duplicate after taking the stream back");
}

void rollback_cases() {
    rollback_play(false);
    rollback_play(true);
    travel_join_hold(true);
    long_cut_resume_pads(true);
    resync_back_to_member(true);
    resync_then_alone(true);
    resync_with_a_damaged_state(true);
    others_wait_until_the_next_stage(false, true, true);
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--delay-table") {
        try {
            delay_table(true);
        } catch (const std::exception& error) {
            std::fflush(stdout);
            std::cerr << "FAIL: " << error.what() << '\n';
            return 1;
        }
        return 0;
    }
    try {
        std::cout << "rollback: joining, delay, high refresh, lead, reconnect, resync\n";
        rollback_cases();
        if (argc > 1 && std::string(argv[1]) == "--rollback") return 0;
        std::cout << "solo, join, fork\n";
        solo_join_fork();
        std::cout << "travel JOIN: the spawn and the hold\n";
        travel_join_hold();
        snapshot_ask();
        std::cout << "challenge sessions\n";
        challenge_session(false, 1);
        challenge_session(false, 2);
        challenge_session(true, 3);
        challenge_session(true, 3, true);
        challenge_session(true, 8);
        challenge_session(false, 1, false, 3);
        challenge_session(false, 2, false, 3);
        challenge_session(true, 8, false, 3);
        presence_tracks();
        presence2_tracks();
        presence2_session();
        vr_pose_session();
        presence2_smooth();
        presence2_walk();
        presence2_gestures();
        presence2_departure();
        std::cout << "the AFK mark\n";
        away_mark();
        away_without_figure();
        std::cout << "co-arrival, reconnect\n";
        co_arrival();
        std::cout << "a 45 s cut, the resume's pads\n";
        long_cut_resume_pads();
        std::cout << "target moves on\n";
        target_moves_on();
        join_given_up_as_member();
        std::cout << "target moves on during the joiner's load\n";
        target_moves_on_during_load();
        std::cout << "a failed join's stage group takes a joiner\n";
        failed_join_rules();
        std::cout << "live during transition\n";
        live_during_transition();
        std::cout << "barrier timeout\n";
        barrier_timeout();
        std::cout << "barrier hold\n";
        barrier_hold();
        std::cout << "barrier: a stall of the machine\n";
        barrier_stall();
        std::cout << "leave with an open prompt\n";
        leave_with_open_prompt();
        std::cout << "resync\n";
        resync_back_to_member();
        std::cout << "resync while parked\n";
        resync_while_parked();
        std::cout << "resync, then alone\n";
        resync_then_alone();
        std::cout << "resync with a damaged state\n";
        resync_with_a_damaged_state();
        std::cout << "taken out, continues alone\n";
        taken_out_continues_alone();
        std::cout << "room story\n";
        room_story();
        std::cout << "world session\n";
        world_session();
        std::cout << "world: the members in the slots (name tags)\n";
        slot_names();
        std::cout << "world: consent to Randomizer rules\n";
        live_member_looks();
        run_consent_arrival();
        run_consent_refresh();
        run_consent_follow();
        std::cout << "world: the arrival prompt, gate form\n";
        prompt_gate_form();
        std::cout << "world: the arrival prompt's second step (JT4)\n";
        prompt_travel_step();
        std::cout << "world: a travel into another stage (JT4)\n";
        travel_other_stage();
        std::cout << "world: the arrival prompt, loading-screen form\n";
        prompt_loading_form();
        std::cout << "world: a restart's story key\n";
        restart_story_key(9);
        restart_story_key(3);
        restart_at_home();
        std::cout << "world: after a reconnect that is not resumed: the masks, the others' players, the next link\n";
        after_an_unresumed_reconnect();
        std::cout << "world: a reconnect that is not resumed: the own character, no join left behind\n";
        unresumed_reconnects();
        std::cout << "STATE after a reconnect\n";
        for (const bool offline : {false, true}) state_after_a_resume(offline);
        std::cout << "a load the relay does not resume\n";
        unresumed_in_a_load();
        std::cout << "the rules of the own load after a join that ended\n";
        for (const bool catching_up : {true, false}) own_load_rules(catching_up);
        own_load_rules_inside();
        std::cout << "giving up while playing apart\n";
        give_up_apart();
        std::cout << "a member alone at a gate, its BARRIER never went\n";
        lone_gate_without_a_link();
        std::cout << "a replay that ends at a gate\n";
        replay_ends_at_the_gate();
        std::cout << "a link lost at a gate\n";
        gate_reconnects();
        lobby_gate_reconnect();
        targets_leave_waiting_joiners();
        target_loads_the_stage_again();
        std::cout << "world: HOME through JOIN_REQ home\n";
        solo_leader_home();
        std::cout << "world: remove and report (round I1b)\n";
        moderation_session();
        ignore_home_hook();
        std::cout << "world: CLOSE stopping reconnects\n";
        close_stopping_reconnects();
        std::cout << "world: the chat (release 0.2.6)\n";
        chat_session();
        chat_keeps_ticks();
        std::cout << "world: the small party (release 0.2.6)\n";
        party_session();
        std::cout << "world: the GM ops' paths (release 0.2.6, GM4)\n";
        staff_session();
        std::cout << "a lone START window makes way (protocol 58)\n";
        menu_yields();
        std::cout << "party follow (protocol 58)\n";
        follow_session();
        follow_end_is_quiet();
        other_context_notice();
        outdated_at_a_reconnect();
        std::cout << "world: the barrier fallback\n";
        fallback_in_world();
        std::cout << "level sync: the order's tick, its way through own loads, the texts\n";
        level_cap_event();
        form_grant_changes();
        form_grants();
        level_cap_alone();
        level_cap_texts();
        std::cout << "world: a kept leave, the host away, the end\n";
        leave_and_end_in_world();
        std::cout << "world: go along\n";
        go_along_session();
        go_overtaken_session();
        std::cout << "world: go along, the review's cases\n";
        go_along_review();
        std::cout << "world: the toasts, round I1b's integration review\n";
        review_toasts();
        std::cout << "checkpoint reports\n";
        checkpoint_reports();
        std::cout << "READY after a refused READY\n";
        ready_after_a_refused_ready();
        std::cout << "checkpoint check tick\n";
        checkpoint_check_tick();
        std::cout << "checkpoint join: READY at the check tick\n";
        checkpoint_join_ready_at_check_tick();
        std::cout << "checkpoint join: the state and its ticks in one pass, a held event\n";
        checkpoint_join_in_one_pass();
        checkpoint_waits_for_a_held_event();
        std::cout << "smooth motion in a group (release 0.2.7)\n";
        present_phase_sealed();
        std::cout << "pacing, lag\n";
        pacing_and_lag();
        std::cout << "input delay\n";
        delay_table(false);
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
