// The clock of a session with rollback (docs/ROLLBACK_E.md) on a made-up link, without a network, an engine or game data:
// a relay that seals a tick every field and fills a pad that came late, two ways with jitter, loss and stalls (a stream:
// what is lost holds back what follows), a host loop at a display's rate, and an engine that only remembers which tick it
// ran with which pads. `--table` prints what the rows of the first test measure.
#include "confirmed_outputs.hpp"
#include "dw4/engine/sound_step.hpp"
#include "online/confirmed_facts.hpp"
#include "online/frontier.hpp"
#include "online/pad_stream.hpp"
#include "online/rollback_line.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <functional>
#include <iostream>
#include <map>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace dw4::game::online;

int checks = 0;
void check(bool ok, const std::string& what) {
    ++checks;
    if (!ok) throw std::runtime_error(what);
}
std::string num(double value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.2f", value);
    return text;
}

constexpr double kFieldMs = kFieldSeconds * 1000.0;
constexpr std::uint16_t kPress = 0x0100; // the button the press tests use

// The scenarios read this line: its text is a contract.
void line() {
    RollbackWindow w;
    w.p = 4, w.delay = 5;
    w.depth_avg = 3.4, w.depth_p95 = 4, w.depth_max = 9;
    w.ticks = 600, w.rerun = 2040, w.corrected = 212;
    w.cost_median = 2.1, w.cost_p95 = 3.0, w.cost_max = 5.2;
    w.restores = 598;
    const auto text = rollback_line(w);
    check(text == "rollback: on p 4 of 5, depth avg 3.4 p95 4 max 9, ticks 600 re-run 2040 corrected 212 own 0, stood 0, cost 2.1 / 3.0 / 5.2 ms, "
                  "restores 598, falls 0",
          "the log line: " + text);
}

// One direction of the link. Everything arrives in order.
struct Way {
    double delay{}, jitter{}, loss{};
    double again{};                                 // what a lost message costs: a round trip and three fields
    std::vector<std::pair<double, double>> stalls;  // nothing arrives in between
    std::mt19937 random{1};
    double last{};

    double arrival(double sent) {
        std::uniform_real_distribution<double> share(0.0, 1.0);
        double at = sent + delay + jitter * share(random);
        if (loss > 0 && share(random) < loss) at += again;
        for (const auto& [from, to] : stalls)
            if (at >= from && at < to) at = to;
        return last = std::max(last, at);
    }
};

struct Setup {
    double round_trip = 0.040, jitter = 0.002, loss = 0;
    double hz = 60000.0 / 1001.0;
    int delay = 5;
    bool rollback = true;
    std::uint32_t seed = 1;
    std::vector<std::pair<std::uint32_t, int>> delays;  // the relay's DELAY events
    double step_ms = 0.3;                               // what a step costs this machine (3.0: nothing is ever guessed)
    int together = 1;                                   // so many SEALED arrive at once
    double frame_ms = 1000.0 / 60.0;
};

class World {
public:
    explicit World(const Setup& setup) : setup_(setup), frontier(setup.rollback) {
        const double again = setup.round_trip + 3 * kFieldSeconds;
        up = {setup.round_trip / 2, setup.jitter, setup.loss, again, {}, std::mt19937(setup.seed * 7 + 1)};
        down = {setup.round_trip / 2, setup.jitter, setup.loss, again, {}, std::mt19937(setup.seed * 7 + 2)};
        partner_.seed(setup.seed * 7 + 3);
        // As a stage's start: the relay begins once the pads of the first ticks can be there.
        starts = setup.round_trip + 2 * kFieldSeconds;
        frontier.begin({0, setup.delay, 0, true, {0b11, {}}});
        send(frontier.fill({}));
        for (int k = 0; k < 400; ++k) measure(); // (so that the costs are known: not what most tests are about)
        frontier.cost().pass(0.25, setup_.frame_ms, 0);
    }

    Setup setup_;
    Frontier frontier;
    Way up, down;
    std::function<WirePad(World&)> pad = [](World& w) {
        WirePad p;
        p.lx = std::int8_t(int(std::lround(w.now * 37)) % 75); // (a stick that moves nearly every tick)
        return p;
    };
    std::function<Hold(World&, std::uint32_t)> hold = [](World&, std::uint32_t) { return Hold::none; }; // of the state after so many ticks
    std::function<void(World&)> each_pass = [](World&) {};

    double now = 0;
    double starts = 0;                       // when the relay seals tick 0
    std::uint32_t next_seal = 0;             // the relay's
    std::map<std::uint32_t, TickPads> log;   // ... and what it sealed
    std::uint64_t late = 0, own_pads = 0;    // own pads that came after their tick was sealed
    std::map<std::uint32_t, double> sampled; // an own pad's tick -> when it was read
    std::map<std::uint32_t, std::uint16_t> sent_buttons;
    std::vector<std::pair<double, double>> latency; // when a pad's tick first ran, and its age then (seconds)
    std::map<std::uint32_t, std::uint16_t> shown_buttons; // the own buttons as the picture first had them
    std::vector<std::uint16_t> ran_buttons;  // the own buttons of the confirmed ticks, in order
    std::uint64_t passes = 0, stood = 0, moves = 0;
    std::uint32_t largest_move = 0;
    double last_move = 0, longest_still = 0; // (seconds)
    std::uint64_t skipped = 0, held_up = 0;  // ticks without a picture of their own; pictures that came more than a pass late
    std::uint32_t farthest = 0;              // the most ticks an own pad was ahead of the newest sealed one here
    bool may_go_back = false;

    void run(double seconds) {
        for (const double end = now + seconds; now < end;) one_pass();
    }

    void one_pass() {
        const double elapsed = 1.0 / setup_.hz;
        now += elapsed;
        ++passes;
        relay();
        while (!on_the_way_.empty() && on_the_way_.front().first <= now) {
            for (const auto& [tick, d] : setup_.delays)
                if (tick == received_) frontier.delay_event(tick, d);
            ++received_;
            on_the_way_.pop_front();
        }
        const auto before = frontier.shown();
        const auto plan = frontier.pass({elapsed, received_});
        check(plan.confirm >= 0 && frontier.confirmed() + std::uint32_t(plan.confirm) <= received_, "only sealed ticks are confirmed");
        const auto live = pad(*this);
        const auto pads = frontier.sample(live);
        for (const auto& own : pads) sampled[own.tick] = now;
        send(pads);
        double cost = 0;
        if (plan.confirm > 0) {
            if (frontier.guessing()) {
                frontier.restored();
                frontier.cost().restore(setup_.step_ms * 1.2);
                cost += setup_.step_ms * 1.2;
            }
            for (int k = 0; k < plan.confirm; ++k) {
                const auto tick = frontier.confirmed();
                ran(tick, log.at(tick), true);
                frontier.confirm(log.at(tick), false);
                cost += measure();
            }
        }
        while (const auto guess = frontier.next_guess(hold(*this, frontier.shown()))) {
            check(guess->tick + 1 == frontier.shown() && guess->tick >= frontier.confirmed(), "the guesses follow each other");
            ran(guess->tick, guess->pads, false);
            frontier.cost().step(setup_.step_ms);
            cost += setup_.step_ms;
        }
        frontier.end_pass(cost);
        frontier.cost().pass(elapsed, setup_.frame_ms, frontier.guessing() ? cost : 0);
        const auto after = frontier.shown();
        check(may_go_back || after >= before, "the picture never goes back (" + std::to_string(before) + " to " + std::to_string(after) + ")");
        check(frontier.depth() >= 0 && frontier.depth() <= kMaxDepth, "at most " + std::to_string(kMaxDepth) + " guessed ticks");
        check(frontier.p() <= frontier.delay() + 1e-9 || !setup_.delays.empty(), "p is never above the delay");
        check(frontier.phase() >= 0 && frontier.phase() <= 1, "the phase stays within a field");
        if (after != before) {
            if (moves > 0 && now - last_move > kFieldSeconds + 1.01 * elapsed) ++held_up;
            ++moves, largest_move = std::max(largest_move, after - before), last_move = now;
            skipped += after - before - 1;
        } else if (moves > 0) longest_still = std::max(longest_still, now - last_move);
        farthest = std::max(farthest, frontier.input_next() - received_);
        check(frontier.input_next() < next_seal + 128, "no pad is so far ahead that the relay refuses it");
        each_pass(*this);
    }

    double latency_ms(double share, double from = 0) const {
        std::vector<double> v;
        for (const auto& [at, age] : latency)
            if (at >= from) v.push_back(age * 1000.0);
        if (v.empty()) return -1;
        std::sort(v.begin(), v.end());
        return v[std::min(v.size() - 1, std::size_t(share * double(v.size())))];
    }

private:
    double measure() {
        frontier.cost().step(setup_.step_ms);
        frontier.cost().commit(setup_.step_ms * 0.4);
        return setup_.step_ms * 1.4;
    }

    void send(const std::vector<OwnPad>& pads) {
        for (const auto& own : pads) {
            check(own.tick == next_input_, "one own pad per tick, in order (" + std::to_string(own.tick) + ")");
            ++next_input_;
            ++own_pads;
            sent_buttons[own.tick] = own.pad.buttons;
            at_relay_[own.tick] = {up.arrival(now), own.pad};
        }
    }

    void relay() {
        while (starts + next_seal * kFieldSeconds <= now) {
            const double due = starts + next_seal * kFieldSeconds;
            TickPads t{0b11, {}};
            const auto own = at_relay_.find(next_seal);
            // (A late pad's press goes with the next one, and the newest pad fills the ticks after it.)
            for (auto it = at_relay_.begin(); it != at_relay_.end() && it->first < next_seal;) {
                if (it->second.first > due) {
                    ++it;
                    continue;
                }
                ++late;
                carry_ = std::uint16_t(carry_ | (it->second.second.buttons & ~newest_.buttons));
                newest_ = it->second.second;
                it = at_relay_.erase(it);
            }
            if (own != at_relay_.end() && own->second.first <= due) {
                newest_ = own->second.second;
                at_relay_.erase(own);
            }
            t.pads[0] = newest_;
            t.pads[0].buttons = std::uint16_t(t.pads[0].buttons | std::exchange(carry_, std::uint16_t(0)));
            if (partner_() % 50 == 0) partner_pad_.buttons = std::uint16_t(partner_() & 0xF);
            t.pads[1] = partner_pad_;
            log[next_seal++] = t;
            if (next_seal % std::uint32_t(setup_.together) != 0) continue;
            for (const double at = down.arrival(due); on_the_way_.size() + received_ < next_seal;) on_the_way_.push_back({at, 0});
        }
    }

    // The engine: a confirmed state and maybe a guess on top of it. Every step is the next one.
    void ran(std::uint32_t tick, const TickPads& pads, bool confirmed) {
        const auto own = pads.pads[0].buttons;
        if (confirmed) {
            check(tick == ran_buttons.size(), "every sealed tick runs once, in order");
            ran_buttons.push_back(own);
        } else if (const auto it = sent_buttons.find(tick); it != sent_buttons.end()) {
            check(it->second == own, "a guess plays the own pad that was sent for its tick");
        }
        if (tick < first_unshown_) return;
        first_unshown_ = tick + 1;
        shown_buttons[tick] = own;
        if (const auto it = sampled.find(tick); it != sampled.end()) latency.push_back({now, now - it->second});
    }

    std::uint32_t received_ = 0, next_input_ = 0, first_unshown_ = 0;
    std::map<std::uint32_t, std::pair<double, WirePad>> at_relay_;
    std::deque<std::pair<double, int>> on_the_way_;
    WirePad newest_{}, partner_pad_{};
    std::uint16_t carry_ = 0;
    std::mt19937 partner_;
};

struct Row {
    double round_trip;
    int delay; // what the relay gives such a link
};
constexpr Row kRows[] = {{0.020, 3}, {0.040, 5}, {0.080, 7}, {0.120, 9}, {0.200, 14}};
constexpr double kRates[] = {60000.0 / 1001.0, 60.0, 144.0}; // in step with the relay, a 60.000 Hz display, a fast one

void remote_recovery() {
    // A long path with burst loss, a temporary outage and a delayed relay
    // schedule. The local view must return to the same lead after the gap.
    for (double hz : {60.0, 144.0}) {
        Setup net;
        net.round_trip = 0.200;
        net.delay = 14;
        net.hz = hz;
        net.frame_ms = 1000.0 / hz;
        net.jitter = 0.006;
        net.step_ms = 0.16;
        World link(net);
        link.down.stalls.emplace_back(3.0, 3.40);
        link.up.stalls.emplace_back(3.1, 3.44);
        link.down.stalls.emplace_back(7.0, 7.82);
        link.run(12);
        const auto first = link.now;
        const auto late = link.late;
        link.run(12);
        const auto p95 = link.latency_ms(0.95, first);
        check(link.frontier.p() == net.delay && link.frontier.held() == Hold::none,
              "long path: restored prediction after interruptions");
        check(p95 >= 0 && p95 <= 2 * kFieldMs && link.late == late,
              "long path: input delay recovered on a stable link");
    }
}

// The own press: 0 with p at the delay, the delay without rollback. The guesses on the screen: the delay, less up to
// a tick. The picture never stands without loss.
void table(bool print) {
    if (print) std::printf("round trip, loss, passes | delay | own press ms: median 95 %% 99 %% | today | guesses avg 95 %% max | stood %% | late pads %%, today\n");
    for (const double loss : {0.0, 0.01})
        for (const auto& row : kRows)
            for (const double hz : kRates) {
                Setup setup;
                setup.round_trip = row.round_trip;
                setup.delay = row.delay;
                setup.hz = hz;
                setup.loss = loss;
                setup.jitter = 0.002;
                World with(setup);
                setup.rollback = false;
                World today(setup);
                with.run(5), today.run(5);
                (void)with.frontier.take_window();
                const auto late0 = with.late, late1 = today.late, own0 = with.own_pads, own1 = today.own_pads;
                with.run(120), today.run(120);
                const auto w = with.frontier.take_window();
                const double late = 100.0 * double(with.late - late0) / double(with.own_pads - own0);
                const double late_today = 100.0 * double(today.late - late1) / double(today.own_pads - own1);
                const double stood = 100.0 * double(w.stood) / (120.0 / kFieldSeconds);
                const std::string name = num(row.round_trip * 1000) + " ms, loss " + num(loss * 100) + " %, " + num(hz) + " passes: ";
                if (print)
                    std::printf("%3.0f ms %3.0f %% %6.2f | %2d | %5.1f %5.1f %5.1f | %5.1f | %4.1f %2d %2d | %5.2f | %5.2f %5.2f\n", row.round_trip * 1000,
                                loss * 100, hz, row.delay, with.latency_ms(0.5, 5), with.latency_ms(0.95, 5), with.latency_ms(0.99, 5),
                                today.latency_ms(0.5, 5), w.depth_avg, w.depth_p95, w.depth_max, stood, late, late_today);
                std::fflush(stdout);
                check(std::abs(today.latency_ms(0.5, 5) - row.delay * kFieldMs) < 1000.0 / hz + 0.1, name + "without rollback a press takes the delay (" + num(today.latency_ms(0.5, 5)) + " ms)");
                check(with.latency_ms(0.5, 5) == 0, name + "an own press runs in the pass that read it");
                check(late <= late_today + 0.5, name + "no more late pads than without rollback (" + num(late) + ", " + num(late_today) + " %)");
                if (loss > 0) continue;
                check(with.latency_ms(1.0, 5) == 0, name + "every own press does (" + num(with.latency_ms(1.0, 5)) + " ms)");
                check(w.p == row.delay && w.stood == 0 && with.frontier.held() == Hold::none, name + "p is the delay and the picture never stands");
                check(w.depth_avg >= row.delay - 1.0 && w.depth_max <= row.delay, name + "the guesses are the delay, less up to a tick (" + num(w.depth_avg) + ")");
                check(with.largest_move <= 2, name + "the picture never jumps");
            }
}

// Where nothing is guessed (a slow machine, an observer, a movie) nothing covers a tick that comes late: the picture must be
// as smooth as without rollback, whatever the jitter, also where the sealed ticks come in pairs or threes.
void delayed(bool print) {
    if (print) std::printf("\nnothing guessed: jitter, together, passes | ticks without a picture %%, today | pictures late %%, today | own press ms, today | late pads %%, today\n");
    for (const auto& [jitter, together] : {std::pair{0.002, 1}, {0.008, 1}, {0.016, 1}, {0.020, 1}, {0.030, 1}, {0.040, 1}, {0.002, 2}, {0.002, 3}, {0.008, 2}})
        for (const double hz : kRates) {
            double skipped[2]{}, held_up[2]{}, press[2]{}, late[2]{};
            for (std::uint32_t seed = 1; seed <= 3; ++seed)
                for (const bool rollback : {true, false}) {
                    Setup setup;
                    setup.jitter = jitter;
                    setup.together = together;
                    setup.hz = hz;
                    setup.seed = seed;
                    setup.step_ms = 3.0;
                    setup.delay = 7;
                    setup.rollback = rollback;
                    World w(setup);
                    w.run(10);
                    w.skipped = w.held_up = w.moves = w.late = w.own_pads = 0;
                    const double from = w.now;
                    const auto shown = w.frontier.shown();
                    w.run(120);
                    check(!w.frontier.guessing() && w.frontier.p() == 0, "nothing is guessed");
                    skipped[!rollback] += 100.0 / 3 * double(w.skipped) / double(w.frontier.shown() - shown);
                    held_up[!rollback] += 100.0 / 3 * double(w.held_up) / double(w.frontier.shown() - shown);
                    press[!rollback] += w.latency_ms(0.5, from) / 3;
                    late[!rollback] += 100.0 / 3 * double(w.late) / double(w.own_pads);
                }
            if (print)
                std::printf("%2.0f ms %d %6.2f | %5.2f %5.2f | %5.2f %5.2f | %5.1f %5.1f | %5.2f %5.2f\n", jitter * 1000, together, hz, skipped[0], skipped[1], held_up[0], held_up[1],
                            press[0], press[1], late[0], late[1]);
            const std::string name = num(jitter * 1000) + " ms of jitter, " + std::to_string(together) + " at once, " + num(hz) + " passes, nothing guessed: ";
            check(skipped[0] <= skipped[1] + 1.0, name + "no more ticks without a picture than without rollback (" + num(skipped[0]) + ", " + num(skipped[1]) + " %)");
            check(held_up[0] <= held_up[1] + 1.0, name + "no more late pictures than without rollback (" + num(held_up[0]) + ", " + num(held_up[1]) + " %)");
            // (The pads leave earlier by about as much as the picture stays behind.)
            check(press[0] <= press[1] + (together + 1) * kFieldMs + 0.1, name + "an own press takes the delay and what the picture stays behind (" + num(press[0]) + ", " + num(press[1]) + " ms)");
        }
    // What a stall costs the picture is over with it.
    for (const double hz : kRates) {
        Setup setup;
        setup.hz = hz;
        setup.step_ms = 3.0;
        World w(setup);
        w.run(10);
        const double usual = w.latency_ms(0.5, 5);
        w.down.stalls.push_back({w.now, w.now + 1});
        w.run(4);
        const double from = w.now;
        w.run(5);
        check(w.latency_ms(1.0, from) <= usual + 2 * kFieldMs, "nothing guessed: three seconds after a stall a press takes as long as before (" + num(w.latency_ms(1.0, from)) + ", " + num(usual) + " ms)");
    }
}

// p goes from 0 to the delay by a tick in eight: 0.7 s at 40 ms, 0.9 at 80, 1.2 at 120, 1.9 at 200.
void growth() {
    for (const auto& row : kRows) {
        Setup setup;
        setup.round_trip = row.round_trip;
        setup.delay = row.delay;
        setup.hz = 144;
        World world(setup);
        check(world.frontier.p() == 0, "p starts at 0");
        double began = -1, full = -1;
        while (full < 0 && world.now < 10) {
            const auto shown = world.frontier.shown();
            world.one_pass();
            if (began < 0 && world.frontier.shown() > 0) began = world.now;
            check(world.frontier.shown() - shown <= 2, "growth: no leap");
            if (world.frontier.p() == row.delay) full = world.now;
        }
        const double expected = row.delay * kSlewTicks * kFieldSeconds;
        check(std::abs(full - began - expected) < 0.08, "growth to " + std::to_string(row.delay) + " takes " + num(expected) + " s (" + num(full - began) + ")");
    }
}

// ---- without rollback
// What Session does with the clock and the pads without stage E, written down once more: the steps of a pass, the pads
// that go out in each, DELAY in the step of its tick, the own JOIN.
struct Today {
    PaceController pace;
    bool member = true;
    int delay = 5;
    std::uint32_t tick = 0, input_next = 0;
    WirePad last;
    PadStream pads;
    std::map<std::uint32_t, int> delays;
    std::vector<OwnPad> sent;

    void send(std::uint32_t at, const WirePad& pad) {
        check(at == input_next++, "the reference session sends in order");
        sent.push_back({at, pad});
    }
    void begin() {
        pads.start(input_next, last);
        pads.sample(input_next, delay - 1, last, [&](std::uint32_t at, const WirePad& pad) { send(at, pad); });
    }
    int steps(double elapsed, std::uint32_t sealed, bool ends) {
        int due = pace.due_steps(elapsed, sealed - tick);
        if (due == 0 && sealed > tick && !pace.primed() && ends) due = 1;
        return due;
    }
    void step(const WirePad& own, bool joins) {
        if (joins) {
            member = true;
            input_next = tick + 1;
            begin();
        }
        // Session::step_pads since 0.5.0. DELAY applies to this sample, and
        // PadStream sees it even when the step has no free tick of its own.
        if (const auto d = delays.find(tick); member && d != delays.end()) delay = d->second;
        if (member) {
            pads.sample(tick, delay, own, [&](std::uint32_t at, const WirePad& pad) { send(at, pad); });
            last = own;
        }
        ++tick;
    }
};

// The same steps in the same passes with the same pads, over stalls, bursts, joins, DELAY events and an end in hand.
void same_as_today() {
    for (std::uint32_t seed = 1; seed <= 200; ++seed) {
        std::mt19937 random(seed);
        const auto one_in = [&](std::uint32_t n) { return random() % n == 0; };
        const double hz = seed % 3 == 0 ? 144.0 : seed % 3 == 1 ? 60.0 : 60000.0 / 1001.0;
        Today today;
        Frontier frontier(false);
        const bool observes = seed % 4 == 0;
        const std::uint32_t join = observes ? 30 + random() % 40 : 0;
        today.member = !observes;
        today.delay = 1 + int(random() % 15);
        frontier.begin({0, today.delay, 0, !observes, {}});
        if (!observes) {
            today.begin();
            check(frontier.fill({}) == today.sent, "the first pads");
        }
        double relay = 0;
        std::uint32_t sealed = 0, told = 0;
        const std::uint32_t end = seed % 5 == 0 ? 1 + random() % 200 : 100000; // (nothing is sealed from there on)
        int stall = 0;
        for (int pass = 0; pass < 3000; ++pass) {
            const double elapsed = (one_in(200) ? 1.0 + double(random() % 40) : 1.0) / hz * (0.98 + 0.0001 * double(random() % 400));
            relay += elapsed / kFieldSeconds;
            if (stall > 0) --stall;
            else if (one_in(300)) stall = 1 + int(random() % 90);
            else sealed = std::min(std::uint32_t(relay), end);
            for (; told < sealed; ++told)
                if (told != 0 && one_in(150)) {
                    const int d = 1 + int(random() % 15);
                    today.delays[told] = d;
                    frontier.delay_event(told, d);
                }
            today.sent.clear();
            const int due = today.steps(elapsed, sealed, sealed == end);
            const auto plan = frontier.pass({elapsed, sealed, sealed == end});
            check(plan.confirm == due && plan.backlog == today.pace.catching_up(), "the steps of a pass (" + std::to_string(plan.confirm) + ", " + std::to_string(due) + ")");
            check(frontier.phase() == today.pace.phase() && frontier.ratio() == today.pace.ratio(), "the phase and the rate");
            check(frontier.starved() == today.pace.starved() && frontier.drained() == today.pace.drained() && frontier.level() == today.pace.level(), "the link's numbers");
            std::vector<OwnPad> sent;
            for (int k = 0; k < due; ++k) {
                WirePad pad;
                pad.buttons = std::uint16_t(random() % 16);
                pad.lx = std::int8_t(random() % 100);
                const auto tick = frontier.confirmed();
                check(tick == today.tick, "the ticks that run");
                const bool joins = observes && tick == join;
                if (joins)
                    for (const auto& own : frontier.join(today.delay, today.last)) sent.push_back(own);
                for (const auto& own : frontier.sample(pad, tick)) sent.push_back(own);
                today.step(pad, joins);
                check(!frontier.confirm({}, false), "nothing was guessed");
            }
            check(!frontier.next_guess(Hold::none) && !frontier.guessing() && frontier.p() == 0, "no guess without rollback");
            frontier.end_pass(0);
            check(sent == today.sent, "the pads of a pass (seed " + std::to_string(seed) + ", tick " + std::to_string(today.tick) + ")");
            check(frontier.input_next() == today.input_next || !today.member, "the next pad");
        }
        check(today.tick > 100 || end < 200, "it ran");
    }
}

// A backlog runs in one pass. Check literal pad values as well as comparing
// against the current session above: no shared implementation as the oracle.
void pad_edges() {
    constexpr WirePad pressed{kPress, 62, -10, -5, -63};
    constexpr WirePad again{kPress};
    constexpr WirePad new_pad{0x0200, 0, 50, -60, 0};
    Frontier f(false);
    f.begin({0, 6, 0, true, {0b11, {}}});
    (void)f.fill({});
    check(f.sample(pressed).empty(), "a pass without a delayed step does not read a pad");
    f.delay_event(0, 2);  // no free ticks in steps 0..3
    f.delay_event(8, 5);  // ticks 10..13 get the sample of step 8
    f.delay_event(9, 1);
    f.delay_event(10, 3); // tick 13 has a pad already
    const auto plan = f.pass({kFieldSeconds, 14});
    check(plan.backlog && plan.confirm == 13, "all steps of the backlog, except the playout tick");
    for (int k = 0; k < plan.confirm; ++k) {
        const auto tick = f.confirmed();
        WirePad pad;
        if (tick == 0) pad = pressed;
        if (tick == 2) pad = again;
        if (tick == 8) pad = new_pad;
        const auto sent = f.sample(pad, tick);
        if (tick < 4 || tick == 9 || tick == 10) {
            check(sent.empty(), "there is no free tick to send");
        } else if (tick == 8) {
            check(sent == std::vector<OwnPad>{{10, new_pad}, {11, new_pad}, {12, new_pad}, {13, new_pad}},
                  "a rise fills the gap with this step's buttons and sticks");
        } else {
            const WirePad want = tick == 4 ? pressed : tick == 6 ? again : WirePad{};
            check(sent == std::vector<OwnPad>{{tick + (tick < 8 ? 2u : 3u), want}},
                  "both stick flicks and two button edges, one change per tick");
        }
        f.confirm({0b11, {}}, false);
    }
    f.end_pass(0);
    check(f.input_next() == 16 && !f.guessing(), "a rise after a fall sent no extra pads");
}

// The group saw the first press, then let go while this game stalled. A
// packet of late pads must not start that press again. The sticks and a new
// press remain, including in the ring from which LEAD_FROM plays.
void late_pads() {
    constexpr WirePad held{kPress};
    constexpr WirePad both{kPress | 0x0200, 60, 0, 0, -60};
    constexpr WirePad second{0x0200, 60, 0, 0, -60};
    Frontier f(false);
    f.begin({100, 2, 0, true, {0b11, {}}});
    (void)f.fill(held);
    f.sealed_pad(100, held);
    f.sealed_pad(101, {});
    f.sealed_pad(100, held); // a duplicate cannot put the button back down
    for (std::uint32_t t = 102; t < 110; ++t) f.sealed_pad(t, {});
    const auto plan = f.pass({kFieldSeconds, 110});
    check(plan.backlog && plan.confirm == 9, "a backlog while the button was down");
    std::vector<WirePad> batch;
    for (int k = 0; k < plan.confirm; ++k) {
        auto sent = f.sample(both, f.confirmed());
        check(sent.size() == 1 && sent.front().pad == both, "before the late packet is filtered");
        if (sent.front().tick < 110) {
            batch.push_back(sent.front().pad);
        } else {
            f.late(102, batch);
            f.late(sent.front().tick, {&sent.front().pad, 1});
            check(sent.front().pad == second, "the first free tick after the packet uses the same filter");
        }
        f.confirm({0b11, {}}, false);
    }
    f.end_pass(0);
    check(batch == std::vector<WirePad>(8, second), "only a new press and the sticks go with late pads");
    const auto remembered = f.shown_own(102);
    check(remembered.size() == 7, "the last picture ends at the playout tick");
    for (const auto& own : remembered)
        check(own.pad == second, "the ring contains the sent packet, without the press that would play twice");
}

// With prediction, the live pad can be neutral by the time the clock
// assigns the earlier pulses. A restore must use the exact same sent pads.
void guessed_edges(bool direct = false) {
    Frontier f(true);
    for (int k = 0; k < 10; ++k) f.cost().step(0.1), f.cost().commit(0.05);
    f.cost().pass(0.25, 16.6, 0);
    f.begin({0, 5, 1, true, {0b11, {}}});
    std::vector<OwnPad> sent = f.fill({});
    std::uint32_t sealed = 0;
    std::map<std::uint32_t, int> shown;
    const auto pass = [&](double elapsed, WirePad pad) {
        const auto plan = f.pass({elapsed, sealed});
        for (const auto& own : f.sample(pad)) {
            check(own.tick == sent.size(), "one pad per tick even after a gap");
            sent.push_back(own);
        }
        if (plan.confirm) f.restored();
        for (int k = 0; k < plan.confirm; ++k) {
            TickPads actual{0b11, {}};
            actual.pads[1] = sent.at(f.confirmed()).pad;
            // Do not change the first delayed ticks before prediction starts.
            if (direct && f.confirmed() > 45 && f.confirmed() < 90) actual.pads[0] = WirePad{kPress, -70};
            check(!f.confirm(actual, false), "a sealed pad exactly matches its earlier guess");
        }
        while (true) {
            TickPads peer{0b1111, {}};
            peer.pads.fill(WirePad{kPress, 99});
            peer.pads[0] = f.shown() > 45 && f.shown() < 90 ? WirePad{kPress, -70} : WirePad{};
            const auto guess = f.next_guess(Hold::none, direct && f.shown() < 95 ? &peer : nullptr);
            if (!guess) break;
            check(guess->pads.present == 0b11, "a direct hint cannot add players");
            if (direct) check(guess->pads.pads[0] == peer.pads[0], "only a present peer's hint contributes, then relay fallback");
            check(guess->pads.pads[1] == sent.at(guess->tick).pad, "a re-run uses the sent pad of the own slot");
            ++shown[guess->tick];
        }
        f.end_pass(1);
    };
    for (int k = 0; k < 100; ++k) {
        ++sealed;
        pass(kFieldSeconds, {});
    }
    check(f.guessing() && f.depth() >= 3, "the picture is ahead");
    const auto at = f.input_next();
    constexpr WirePad press{kPress, -70, 0, 0, 65};
    pass(0, press);
    pass(0, {});
    pass(0, {kPress});
    pass(0, {});
    check(f.input_next() == at, "no tick between the two presses");
    for (int k = 0; k < 12; ++k) {
        ++sealed;
        pass(kFieldSeconds, {});
    }
    const std::array<WirePad, 4> expected{press, WirePad{}, WirePad{kPress}, WirePad{}};
    for (std::uint32_t i = 0; i < expected.size(); ++i) {
        check(sent.at(at + i).pad == expected[i], "two short presses, both flicks and releases on the wire");
        check(shown[at + i] > 1, "the same pulse was predicted and re-run");
    }
}

// ---- stalls
// A button that is down for one pass now and then: it must come once, wherever it falls.
struct Presses {
    std::vector<double> made;
    double next = 0;
    WirePad operator()(World& w) {
        WirePad pad;
        pad.lx = 10;
        if (w.now >= next && w.now >= from && w.now < until) {
            pad.buttons = kPress;
            made.push_back(w.now);
            next = w.now + 0.21 + 0.013 * double(made.size() % 7);
        }
        return pad;
    }
    double from = 0, until = 1e9;
};
template<class Buttons> std::size_t edges(const Buttons& buttons) {
    std::size_t n = 0;
    bool down = false;
    for (const std::uint16_t b : buttons) {
        if ((b & kPress) && !down) ++n;
        down = (b & kPress) != 0;
    }
    return n;
}
std::vector<std::uint16_t> shown_of(const World& w) {
    std::vector<std::uint16_t> out;
    for (const auto& [tick, buttons] : w.shown_buttons) out.push_back(buttons);
    return out;
}

// Both hosts restore after drawing. At 144 Hz the headless one keeps
// identical pictures between ticks, then for most of a one-second outage.
// Those first refreshes are not stalls, the ones at the depth limit are.
void reused_stalls() {
    for (const int hz : {60, 144}) {
        Frontier draw(true), headless(true);
        for (auto* f : {&draw, &headless}) {
            for (int k = 0; k < 10; ++k) f->cost().step(0.1), f->cost().commit(0.05);
            f->cost().pass(0.25, 1000.0 / hz, 0);
            f->begin({0, 7, 0, true, {0b11, {}}});
            (void)f->fill({});
        }
        int reused = 0;
        const auto pass = [&](Frontier& f, std::uint32_t sealed, bool keep) {
            const auto plan = f.pass({1.0 / hz, sealed});
            (void)f.sample({});
            for (int i = 0; i < plan.confirm; ++i) f.confirm({0b11, {}}, false);
            if (keep && !plan.confirm && f.reusable()) {
                f.reuse();
                ++reused;
                f.end_pass(0);
            } else {
                while (f.next_guess(Hold::none)) {}
                f.end_pass(1);
                f.restored();
            }
            return f.settled();
        };
        for (int i = 1; i <= 5 * hz; ++i) {
            const auto sealed = std::uint32_t(double(std::min(i, 4 * hz)) / hz / kFieldSeconds);
            const auto shown = pass(draw, sealed, false);
            check(pass(headless, sealed, true) == shown, "reusing a picture cannot change the displayed tick");
            if (i == 4 * hz) {
                if (hz == 144) check(reused > hz, "the faster host skipped repeated pictures");
                check(headless.take_window().stood == 0 && draw.take_window().stood == 0, "subfield refreshes do not count as stalls");
                reused = 0;
            }
        }
        const auto drawn = draw.take_window(), kept = headless.take_window();
        check(kept.depth_max == kMaxDepth && reused > hz / 2 && kept.rerun < drawn.rerun, "reuse at the prediction limit saves work");
        check(drawn.stood > 40 && drawn.stood < 60 && kept.stood == drawn.stood, "the same fields stood with or without a redraw");
    }
}

// An interruption at the largest delay. The machines send the very same pads. Only one
// can afford the five extra steps and it can keep showing them instead of standing still.
void gap_reserve() {
    for (const double hz : kRates) {
        Setup setup;
        setup.hz = hz;
        setup.delay = kMaxInputDelay;
        setup.round_trip = 0.2;
        setup.frame_ms = 1000.0 / hz;
        const double scale = std::min(8.0, 0.6 * setup.frame_ms) / 8.0;
        setup.step_ms = 0.30 * scale;
        World spare(setup);
        setup.step_ms = 0.44 * scale; // 8 / .44 - 2.6 = 15.58 guesses
        World tight(setup);
        for (auto* w : {&spare, &tight}) {
            w->run(6);
            check(w->frontier.p() == kMaxInputDelay, "full lead before the gap");
            (void)w->frontier.take_window();
            // The first 100 ms of seals are already in flight.
            const double gap = w->now + 0.2;
            w->down.stalls.push_back({gap, gap + 0.26});
            w->pad = [at = gap](World& world) {
                WirePad press;
                if (world.now >= at + 0.04 && world.now < at + 0.08) press.buttons = 0x0100;
                return press;
            };
            w->run(2);
        }
        const auto a = spare.frontier.take_window(), b = tight.frontier.take_window();
        check(a.depth_max == kMaxDepth && b.depth_max == kMaxInputDelay, "only use reserve that fits");
        check(a.stood + 4 <= b.stood, "reserve covers at least four more fields");
        check(std::count(spare.ran_buttons.begin(), spare.ran_buttons.end(), 0x0100) >= 1, "press during the gap confirmed");
        check(spare.sampled == tight.sampled && spare.log == tight.log && spare.ran_buttons == tight.ran_buttons,
              "reserve does not change pad deadlines, relay input or confirmed presses");
        check(spare.frontier.confirmed() == tight.frontier.confirmed(), "both catch up after the gap");

        // A shorter budget while all 20 are on screen must not send the picture back to 15.
        spare.down.stalls.push_back({spare.now + 0.2, spare.now + 0.46});
        spare.run(0.35);
        const auto shown = spare.frontier.shown();
        check(spare.frontier.depth() == kMaxDepth, "at the extended limit");
        auto& cap = spare.frontier.cost();
        for (int k = 0; k < 300; ++k) cap.step(0.7 * scale);
        cap.pass(0.25, setup.frame_ms, 0);
        spare.run(0.05);
        check(cap.depth_limit() == kMaxInputDelay && spare.frontier.shown() == shown, "losing reserve holds the picture");
        spare.run(2);
        check(spare.frontier.confirmed() > shown, "subsequent seals release the picture");
    }
}

void stalls() {
    for (const double hz : kRates) {
        // Nothing comes down for 170 ms: the clock runs on, so the pads still go out in time.
        const auto run = [&](double stall, bool rollback) {
            Setup setup;
            setup.hz = hz;
            setup.rollback = rollback;
            World w(setup);
            w.run(4);
            w.late = 0;
            w.farthest = 0;
            w.down.stalls.push_back({w.now, w.now + stall});
            w.run(stall - 0.020); // (just before its end)
            return w;
        };
        auto shorter = run(0.170, true);
        const auto lead = shorter.frontier.input_next() - shorter.next_seal;
        shorter.run(2);
        check(shorter.late == 0, "a stall of 170 ms on the way down makes no pad late (" + std::to_string(shorter.late) + ")");
        check(lead >= 1 && lead <= 7, "... they stay as far ahead of the relay as before (" + std::to_string(lead) + ")");
        check(shorter.latency_ms(1.0, 4) == 0, "... and no own press waits (" + num(shorter.latency_ms(1.0, 4)) + " ms)");
        auto today = run(0.170, false);
        today.run(2);
        check(today.late > 0, "(without rollback it does)");

        // A second: the clock waits after half of one, the picture at the measured limit.
        auto longer = run(1.0, true);
        check(longer.frontier.depth() == kMaxDepth, "a second: the picture stands at the limit");
        check(longer.farthest <= std::uint32_t(kFreeRunTicks + kMaxInputDelay), "... the pads are at most 45 ticks past the last sealed one (" + std::to_string(longer.farthest) + ")");
        check(longer.frontier.clock() <= longer.frontier.confirmed() + kFreeRunTicks, "... and the clock 30");
        const double back = longer.now;
        longer.run(3);
        const auto w = longer.frontier.take_window();
        check(w.stood > 40 && w.stood < 60, "... and it stood for what is left of the second (" + std::to_string(w.stood) + ")");
        check(longer.latency_ms(1.0, back + 0.1) == 0, "... an own press is at once again after it (" + num(longer.latency_ms(1.0, back + 0.1)) + " ms)");
        const auto late = longer.late;
        longer.run(5);
        check(longer.late == late, "... and no pad is late any more");
    }
}

// Presses while the clock stands: each on its own, so no pad may carry two of them, and none of long ago goes out at all.
void presses_in_a_standstill() {
    constexpr std::uint16_t kButtons[] = {0x0100, 0x0200, 0x1000};
    const auto run = [&](const char* what, double hz, double stands_until, const std::array<double, 3>& at, World& w, bool dropped) {
        w.pad = [&](World& world) {
            WirePad pad;
            for (std::size_t k = 0; k < at.size(); ++k)
                if (world.now >= at[k] && world.now < at[k] + 0.08) pad.buttons = std::uint16_t(pad.buttons | kButtons[k]);
            return pad;
        };
        w.run(stands_until + 2 - w.now);
        const std::string name = std::string(what) + ", " + num(hz) + " passes: ";
        std::uint16_t sent = 0;
        for (const auto& [tick, buttons] : w.sent_buttons) {
            check((buttons & (buttons - 1)) == 0, name + "separate presses become a chord in pad " + std::to_string(tick));
            sent = std::uint16_t(sent | buttons);
        }
        for (const auto buttons : w.ran_buttons) check((buttons & (buttons - 1)) == 0, name + "... in a sealed tick");
        check(!dropped || sent == 0, name + "a press of long ago still goes out");
    };
    for (const double hz : kRates) {
        Setup setup;
        setup.hz = hz;
        // Ten seconds for a slow partner after a load.
        World load(setup);
        load.starts += 10;
        run("before the first sealed tick", hz, load.starts, {3.0, 6.0, 9.0}, load, true);
        // Nothing comes down for three seconds: the clock stands after half of one.
        World stall(setup);
        stall.run(4);
        stall.down.stalls.push_back({4, 7});
        run("a stall of 3 s", hz, 7, {5.0, 5.7, 6.5}, stall, true);
        // The relay stops for a second. The clock stands, runs a little, then waits for the relay.
        for (double first = 0.5; first < 1.6; first += 0.1) {
            World relay(setup);
            relay.run(4);
            relay.starts += 1.0;
            run("a stop of the relay", hz, 6, {4 + first, 4.25 + first, 4.5 + first}, relay, false);
        }
        // A press right before the clock goes on is one of now: it goes with the first pad.
        World now(setup);
        now.run(4);
        now.down.stalls.push_back({4, 7});
        run("right before the end of a stall", hz, 7, {6.9, 100, 100}, now, false);
        check(std::any_of(now.sent_buttons.begin(), now.sent_buttons.end(), [](const auto& pad) { return pad.second == 0x0100; }), "a press of now is not lost");
    }
}

// The relay itself stops for a second and goes on where it was: the clock ran half a second ahead of it. It waits for the
// relay instead of keeping that as a delay of the own presses. And the other way round.
void moved_schedule() {
    Setup setup;
    World w(setup);
    w.run(4);
    const auto lead = [&] { return double(w.frontier.input_next()) - (w.now - w.starts) / kFieldSeconds; };
    const double usual = lead();
    w.starts += 1.0;
    w.run(1.0);
    check(lead() > usual + 20, "the clock ran ahead");
    w.run(2.0);
    check(std::abs(lead() - usual) < 2, "it is back within two seconds (" + num(lead() - usual) + " ticks)");
    const double at = w.now;
    w.run(2);
    check(w.latency_ms(1.0, at) == 0, "... with the picture");
    w.starts -= 0.5; // (the relay catches up at once)
    w.run(2);
    check(std::abs(lead() - usual) < 2, "forward as well (" + num(lead() - usual) + " ticks)");
    // The way down becomes 60 ms longer for good.
    const double held = double(w.frontier.clock()) - double(w.frontier.confirmed());
    const int guessed = w.frontier.depth();
    w.down.delay += 0.060;
    w.up.delay -= 0.015;
    w.run(4);
    const double later = w.now;
    w.run(2);
    check(w.latency_ms(1.0, later) == 0 && w.frontier.p() == 5, "another way down");
    const double holds = double(w.frontier.clock()) - double(w.frontier.confirmed());
    check(std::abs(holds - held) <= 1 && std::abs(w.frontier.depth() - guessed) <= 1,
          "... and the clock has followed it (" + num(holds) + " past the sealed ticks, before " + num(held) + "; " + std::to_string(w.frontier.depth()) + " guesses, before " + std::to_string(guessed) + ")");
}

// What the link's log lines read.
void link_numbers() {
    for (const double hz : kRates) {
        Setup setup;
        setup.hz = hz;
        World w(setup);
        w.run(20);
        const auto& f = w.frontier;
        const auto starved = f.starved(), drained = f.drained();
        // (Passes nearly in step with the ticks see the same part of a tick for seconds: up to a tick more.)
        check(f.level() > 0.6 && f.level() < 2.0, "one or two ticks wait as a pass begins (" + num(f.level()) + ")");
        double least = f.level(), most = least;
        for (int k = 0; k < 200; ++k) {
            w.run(0.1);
            least = std::min(least, f.level()), most = std::max(most, f.level());
        }
        check(hz != 60.0 || most - least > 0.3, "a display a little faster than the ticks sees one more waiting now and then (" + num(least) + " to " + num(most) + ")");
        check(f.starved() == starved && f.drained() == drained, "a clean link: no tick is late (" + std::to_string(f.starved() - starved) + "), none is added");
        w.down.stalls.push_back({w.now, w.now + 1});
        w.run(1);
        check(f.starved() - starved >= std::size_t(kFreeRunTicks) - 1 && f.starved() - starved <= std::size_t(kFreeRunTicks), "a second without SEALED: the ticks the clock ran on (" + std::to_string(f.starved() - starved) + ")");
        w.run(5);
        const auto moved = f.drained();
        w.starts -= 0.5; // (half a second of ticks at once, for good)
        w.run(3);
        check(f.drained() - moved >= 29 && f.drained() - moved <= 31, "the clock is moved forward (" + std::to_string(f.drained() - moved) + ")");
        check(f.level() > 0.6 && f.level() < 2.3, "... and as many wait again (" + num(f.level()) + ")");
    }
}

// ---- DELAY
void delays() {
    for (const double hz : {60.0, 144.0})
        for (const bool rollback : {true, false})
            for (const int change : {+3, -3})
                for (const double stall : {0.0, 0.100, 0.170, 0.300})
                    for (std::uint32_t seed = 1; seed <= 6; ++seed) {
                        if (!rollback && (stall > 0 || hz > 100)) continue; // (only a step reads the pad there)
                        Setup setup;
                        setup.hz = hz;
                        setup.rollback = rollback;
                        setup.seed = seed;
                        setup.delay = 6;
                        setup.delays = {{300 + seed, setup.delay + change}};
                        const std::string name = "DELAY " + std::to_string(change) + (rollback ? "" : " without rollback") + ", stall " + num(stall * 1000) + " ms: ";
                        World w(setup);
                        Presses presses;
                        presses.next = 2.0 + 0.004 * seed;
                        presses.until = 9;
                        w.pad = [&](World& world) { return presses(world); };
                        w.run(300 * kFieldSeconds);
                        if (stall > 0) w.down.stalls.push_back({w.now, w.now + stall});
                        w.run(5);
                        check(!rollback || stall > 0 || (w.longest_still <= 1.2 * kFieldSeconds && w.largest_move <= 2), name + "the picture neither stands nor jumps (" + num(w.longest_still * 1000) + " ms)");
                        check(w.frontier.delay() == setup.delay + change, name + "it counts");
                        check(!rollback || w.frontier.p() == setup.delay + change, name + "p follows");
                        check(w.frontier.input_next() - w.frontier.clock() <= std::uint32_t(setup.delay + change + 1), name + "the lead follows");
                        w.run(4);
                        w.run(2);
                        check(edges(w.ran_buttons) == presses.made.size(), name + "every press runs once (" + std::to_string(edges(w.ran_buttons)) + " of " + std::to_string(presses.made.size()) + ")");
                        check(edges(shown_of(w)) == presses.made.size(), name + "... and is seen once (" + std::to_string(edges(shown_of(w))) + ")");
                        check(!rollback || w.latency_ms(1.0, 8) == 0, name + "the own press is at once again");
                    }
}

// ---- holds
void holds() {
    for (const double hz : kRates) {
        // A stage change in tick 400: the guesses stop before it, the sealed tick goes through it.
        Setup setup;
        setup.hz = hz;
        setup.delay = 7;
        setup.round_trip = 0.080;
        World w(setup);
        constexpr std::uint32_t kGate = 400;
        std::uint32_t asked = 0;
        w.hold = [&](World&, std::uint32_t state) {
            if (state == kGate) ++asked;
            return state == kGate ? Hold::gate : Hold::none;
        };
        std::uint32_t depth_at_gate = 99;
        w.each_pass = [&](World& world) {
            check(world.frontier.confirmed() > kGate || world.frontier.shown() <= kGate, "no guess goes through the gate");
            if (world.frontier.shown() == kGate) depth_at_gate = std::uint32_t(world.frontier.depth());
        };
        w.run(kGate * kFieldSeconds);
        while (w.frontier.shown() <= kGate) w.one_pass();
        check(asked > 1 && depth_at_gate <= 1, "the picture stood at the gate until its tick came sealed");
        check(w.frontier.take_window().stood == 0, "... which is no fault of the link");
        check(w.largest_move <= 2, "... and does not jump after it");
        w.run(2.5);
        check(w.largest_move <= 2 && w.frontier.p() == 7, "p grows again");
        const double at = w.now;
        w.run(1);
        check(w.latency_ms(1.0, at) == 0, "... up to the delay");

        // A movie from tick 400 to 700: sealed ticks only.
        World movie(setup);
        movie.hold = [](World&, std::uint32_t state) { return state >= 400 && state < 700 ? Hold::movie : Hold::none; };
        movie.each_pass = [&](World& world) {
            const auto shown = world.frontier.shown();
            check(shown <= 400 || shown > 700 || !world.frontier.guessing(), "no guess in the movie");
        };
        movie.run(9);
        check(movie.frontier.confirmed() < 700 && movie.frontier.p() == 0 && movie.frontier.held() == Hold::movie, "p is 0 in it");
        movie.run(6);
        check(movie.largest_move <= 2 && movie.frontier.p() == 7, "nothing jumps after it");
        check(movie.latency_ms(1.0, 14) == 0, "... and the own press is at once again");
    }
    // The group is gone while the picture stands at a gate (LEAD_FROM, nothing sealed after it): the pads of the shown ticks
    // end at the gate. The step behind it is the one that loads the next stage.
    for (const double hz : {30.0, 60000.0 / 1001.0, 60.0, 144.0})
        for (std::uint32_t ends = 393; ends <= 400; ++ends) {
            Frontier f(true);
            for (int k = 0; k < 10; ++k) f.cost().step(0.1), f.cost().commit(0.05);
            f.cost().pass(0.25, 16.6, 0);
            f.begin({0, 7, 0, true, {0b11, {}}});
            (void)f.fill({});
            bool stood = false;
            for (double t = 0; t < 7.2 && f.confirmed() < 400; t += 1.0 / hz) {
                const auto sealed = std::min(std::uint32_t(t / kFieldSeconds), ends);
                const auto plan = f.pass({1.0 / hz, sealed, sealed == ends});
                (void)f.sample({});
                if (plan.confirm > 0) {
                    f.restored();
                    for (int k = 0; k < plan.confirm; ++k) f.confirm({0b11, {}}, false);
                }
                if (stood) { // (here the caller would lead alone: the picture stood at the gate in the last pass)
                    Frontier alone = f;
                    alone.restored();
                    const auto own = alone.shown_own(alone.confirmed());
                    const auto end = own.empty() ? alone.confirmed() : own.back().tick + 1;
                    check(end == std::max(400u, alone.confirmed()), "the own pads of the shown ticks end at the gate (tick " + std::to_string(end) + ", " + num(hz) + " passes)");
                }
                while (f.next_guess(f.shown() >= 400 ? Hold::gate : Hold::none)) {}
                f.end_pass(1);
                stood = f.shown() == 400 && f.held() == Hold::gate;
            }
        }
    // The hold lies between two guesses of one pass, and a sealed tick that differed brings it earlier than the picture was.
    Frontier f(true);
    for (int k = 0; k < 10; ++k) f.cost().step(0.1), f.cost().commit(0.05);
    f.cost().pass(0.25, 16.6, 0);
    f.begin({0, 6, 0, true, {0b11, {}}});
    (void)f.fill({});
    std::uint32_t sealed = 0;
    const auto pass = [&](std::uint32_t hold_at) {
        const auto plan = f.pass({kFieldSeconds, ++sealed});
        (void)f.sample({});
        if (plan.confirm > 0) {
            f.restored();
            for (int k = 0; k < plan.confirm; ++k) f.confirm({0b11, {}}, false);
        }
        int guesses = 0;
        while (f.next_guess(f.shown() >= hold_at ? Hold::fork : Hold::none)) ++guesses;
        f.end_pass(1);
        return guesses;
    };
    for (int k = 0; k < 200; ++k) pass(100000);
    check(f.p() == 6 && f.depth() >= 5, "guesses run");
    const auto shown = f.shown();
    const auto at = f.confirmed() + 3;
    check(pass(at) == 2 && f.shown() == at && at < shown && f.held() == Hold::fork, "the picture stops exactly at a hold a re-run finds, though it was past it");
    check(pass(at) == 1 && f.shown() == at, "... and stands there");
    for (int k = 0; k < 10; ++k) check(pass(at) == 0 && f.shown() == std::max(at, f.confirmed()), "... until the sealed ticks go through");
}

// ---- what the machine can afford
void costs() {
    const double base_step = 0.65;
    struct Curve {
        CostCap cap;
        double time = 0;
        int changes = 0;
        DelayedBy last = DelayedBy::nothing;
        void run(double seconds, double step, double hz, double spike = 0) {
            for (const double end = time + seconds; time < end; time += 1.0 / hz) {
                const int p = cap.limit();
                cap.step(step);
                cap.commit(step * 0.4);
                double total = 0;
                if (p > 0) {
                    cap.restore(step * 1.2);
                    total = step * (1.4 + 1.2 + p) + spike;
                }
                cap.pass(1.0 / hz, 1000.0 / hz, total);
                if (cap.delayed() != last) ++changes, last = cap.delayed();
            }
        }
    };
    {
        Curve c;
        check(c.cap.limit() == 0 && c.cap.delayed() == DelayedBy::nothing, "no guess before the first measurement");
        c.run(10, base_step, 60);
        // 8 ms: a restore, a commit, the sealed step and 9 guesses of 0.65 ms.
        check(c.cap.limit() == int(std::floor((8.0 - 2.6 * base_step) / base_step)), "the limit is what fits into 8 ms (" + std::to_string(c.cap.limit()) + ")");
        c.run(20, base_step, 144);
        check(c.changes == 0, "another display alone is no reason for the delayed mode");
        check(c.cap.limit() == int(std::floor((0.6 * 1000 / 144.0 - 2.6 * base_step) / base_step)), "... or 60 % of the frame time (" + std::to_string(c.cap.limit()) + ")");
        c.run(10, 0.2, 60);
        check(c.cap.limit() == kMaxInputDelay, "... and never above the largest delay");
        check(c.cap.depth_limit() == kMaxDepth, "spare work covers a gap in SEALED");
        c.run(10, 0.4, 60);
        check(c.cap.limit() == 15 && c.cap.depth_limit() == 17, "only two more steps fit");
        c.run(10, 0.5, 60);
        check(c.cap.limit() < kMaxInputDelay && c.cap.depth_limit() == kMaxInputDelay, "no reserve on a slower machine");
    }
    {
        // Slower and slower, then fast again: one way into the delayed mode and one back.
        Curve c;
        for (double step = 0.5; step < 3.0; step += 0.05) c.run(2, step, 60);
        check(c.cap.delayed() == DelayedBy::cost && c.cap.limit() == 0 && c.changes == 1, "too slow: the delayed mode, once (" + std::to_string(c.changes) + ")");
        for (double step = 3.0; step > 0.5; step -= 0.05) c.run(2, step, 60);
        c.run(20, 0.5, 60);
        check(c.cap.delayed() == DelayedBy::nothing && c.changes == 2, "fast again: back, once (" + std::to_string(c.changes) + ")");
        check(c.cap.falls() == 1 && c.cap.limit() >= 4, "... with guesses worth having");
    }
    {
        // At high refresh, even modest load used to suppress prediction for the rest
        // of a visit. Two ticks fit here, including after a genuine overload.
        Curve partial;
        partial.run(8, 0.3, 144);
        partial.run(40, 0.85, 144);
        check(partial.cap.limit() == 2 && partial.changes == 0, "keep a partial lead at 144 Hz");
        partial.run(10, 3.0, 144);
        check(partial.cap.delayed() == DelayedBy::cost, "an actual overload still trips fallback");
        partial.run(6, 0.85, 144);
        check(partial.cap.limit() >= 1 && partial.changes == 2, "recover without four ticks of headroom, got "
              + std::to_string(partial.cap.limit()) + " of " + std::to_string(partial.cap.affordable()) + " after "
              + std::to_string(partial.changes) + " changes");
        partial.run(5, 0.85, 144);
        check(partial.cap.limit() == 2, "reclaim the second tick after the slow passes age out");
        partial.run(4, 0.3, 144);
        check(partial.cap.limit() >= 8, "full lead once the load lifts");

        // Repeated overloads have a bounded backoff. Short spikes of spare CPU
        // cannot repeatedly turn predictions on and off.
        Curve c;
        c.run(10, 3.0, 60);
        for (int k = 0; k < 20; ++k) {
            c.run(1, 0.5, 60);
            c.run(6, 3.0, 60);
        }
        check(c.changes == 1, "short spikes do not wake fallback");
        Curve d;
        for (int k = 0; k < 12; ++k) {
            d.run(12, 3.0, 60);
            d.run(10, 0.5, 60);
        }
        check(d.changes == 5 && d.cap.wait_seconds() <= 12, "avoid flapping but never wait minutes");
        d.run(d.cap.wait_seconds() + 10, 0.5, 60);
        check(d.cap.delayed() == DelayedBy::nothing, "there is always a way back");
        // In between, at three guesses, nothing changes.
        Curve e;
        e.run(60, 1.3, 60);
        const int limit = e.cap.limit();
        for (int k = 0; k < 200; ++k) e.run(1, k % 2 ? 1.25 : 1.35, 60);
        check(limit == 3 && e.changes == 0, "a limit of 3 keeps its mode (" + std::to_string(limit) + ")");
    }
    {
        // Costs right between two limits: one of them stays.
        Curve c;
        c.run(20, 0.940, 60);
        int moves = 0;
        for (int k = 0, limit = c.cap.limit(); k < 60; ++k) {
            c.run(10, k % 2 ? 0.925 : 0.935, 60); // (6.05 and 5.96 guesses)
            if (c.cap.limit() != limit) ++moves, limit = c.cap.limit();
        }
        check(c.cap.limit() == 5 && moves == 0, "the limit does not flicker (" + std::to_string(moves) + " changes)");
    }
    {
        // A moment ten times as slow: its restores must not count for the way back.
        Curve c;
        c.run(10, 0.3, 144);
        const int before = c.cap.limit();
        c.run(20, 3.0, 144);
        check(c.cap.delayed() == DelayedBy::cost, "a slow moment");
        c.run(60, 0.3, 144);
        check(c.cap.delayed() == DelayedBy::nothing && c.cap.limit() == before, "... has a way back (" + std::to_string(c.cap.limit()) + " of " + std::to_string(before) + ")");
    }
    {
        // A step is a spike now and then: the passes themselves say it.
        Curve c;
        c.run(10, 0.5, 60);
        const int before = c.cap.limit();
        c.run(30, 0.5, 60, 9.0);
        check(c.cap.limit() < before && c.cap.limit() >= 3, "passes over the frame time lower the limit (" + std::to_string(before) + ", " + std::to_string(c.cap.limit()) + ")");
        c.run(400, 0.5, 60);
        check(c.cap.limit() == before, "... and it comes back");
    }
    {
        CostCap cap;
        for (int k = 0; k < 20; ++k) cap.step(0.3), cap.commit(0.1);
        cap.pass(1, 16.6, 0);
        check(cap.limit() == kMaxInputDelay, "fast");
        cap.failed(), cap.pass(25, 16.6, 0), cap.failed(), cap.pass(40, 16.6, 0), cap.failed();
        check(cap.delayed() == DelayedBy::nothing, "three failures in more than a minute");
        cap.pass(5, 16.6, 0), cap.failed();
        check(cap.delayed() == DelayedBy::exceptions && cap.limit() == 0 && cap.falls() == 1, "three within one");
        cap.pass(600, 16.6, 0);
        check(cap.limit() == 0, "... count until the next stage");
        check(cap.depth_limit() == kMaxInputDelay, "no reserve during fallback");
        cap.new_stage();
        check(cap.limit() == kMaxInputDelay, "... which starts anew");
        cap.resynced();
        check(cap.delayed() == DelayedBy::nothing, "one resync is none too many");
        cap.resynced();
        check(cap.delayed() == DelayedBy::resyncs && cap.falls() == 2, "the second is");
    }
    // The picture through both ways: p slides, nothing jumps.
    for (double hz : {60.0, 144.0, 240.0}) {
        Setup group;
        group.hz = hz;
        group.frame_ms = 1000 / hz;
        group.round_trip = 0.027;
        group.delay = 8;
        group.step_ms = 0.2;
        World press(group);
        press.run(10);
        press.setup_.step_ms = 3.0;
        press.run(12);
        check(press.frontier.p() == 0, "group: overload reached delayed play");
        const auto start = press.now;
        press.run(4);
        const double before = press.latency_ms(0.5, start);
        press.setup_.step_ms = 0.2;
        press.run(9);
        const auto recovered = press.now;
        press.run(5);
        const double after = press.latency_ms(0.95, recovered);
        std::cout << "27 ms, buffer 8 at " << hz << " Hz: delayed median " << before << " ms, recovered p95 " << after << " ms\n";
        check(before >= 100 && after <= 2 * kFieldMs && press.late == 0, "group: low input latency returns without losing pads");
    }
    Setup setup;
    setup.delay = 7;
    setup.round_trip = 0.080;
    World w(setup);
    w.run(5);
    check(w.frontier.p() == 7, "guesses");
    w.setup_.step_ms = 3.0;
    w.run(12);
    check(w.frontier.p() == 0 && w.frontier.cost().delayed() == DelayedBy::cost && !w.frontier.guessing(), "the delayed mode");
    check(w.largest_move <= 2, "no jump into it");
    const double delayed = w.now;
    w.run(3);
    check(std::abs(w.latency_ms(0.5, delayed) - 7 * kFieldMs) < 17, "... where a press takes the delay (" + num(w.latency_ms(0.5, delayed)) + " ms)");
    w.down.stalls.push_back({w.now, w.now + 0.2});
    for (const double until = w.now + 1; w.now < until;) {
        w.one_pass();
        check(!w.frontier.guessing(), "... and nothing is guessed, not even while no SEALED comes");
    }
    w.largest_move = 0;
    w.setup_.step_ms = 0.3;
    w.run(8);
    check(w.frontier.p() == 7 && w.largest_move <= 2, "and back");
    const auto window = w.frontier.take_window();
    check(window.falls == 1 && w.frontier.take_window().falls == 0, "a window tells a fall once");
}

// ---- the beginnings and ends of a shared stretch, and what goes wrong
void stretches() {
    const auto ready = [](Frontier& f) {
        for (int k = 0; k < 10; ++k) f.cost().step(0.1), f.cost().commit(0.05);
        f.cost().pass(0.25, 16.6, 0);
    };
    WirePad pad;
    pad.ly = 50;
    // An observer guesses nothing and sends nothing until its own JOIN runs.
    Frontier f(true);
    ready(f);
    f.begin({500, 4, 2, false, {0b0011, {}}});
    std::uint32_t sealed = 500;
    std::vector<OwnPad> sent;
    const auto pass = [&](std::uint32_t join_at, int more = 1) {
        const auto plan = f.pass({kFieldSeconds * more, sealed += std::uint32_t(more)});
        for (const auto& own : f.sample(pad)) sent.push_back(own);
        if (plan.confirm > 0) f.restored();
        for (int k = 0; k < plan.confirm; ++k) {
            if (f.confirmed() == join_at)
                for (const auto& own : f.join(6, {})) sent.push_back(own);
            f.confirm({std::uint8_t(f.confirmed() > join_at ? 0b0111 : 0b0011), {}}, f.confirmed() == join_at);
        }
        while (const auto guess = f.next_guess(Hold::none)) check(guess->pads.present == 0b0111 && guess->pads.pads[2] == (guess->tick <= join_at + 6 ? WirePad{} : pad), "a guess has the own pad that was sent");
        f.end_pass(1);
    };
    for (int k = 0; k < 50; ++k) pass(560);
    check(sent.empty() && !f.guessing() && f.p() == 0 && f.confirmed() < 560, "an observer");
    while (f.confirmed() <= 560) pass(560);
    check(sent.size() >= 6 && sent[0].tick == 561 && sent[5].tick == 566 && sent[5].pad == WirePad{} && f.delay() == 6, "the pads after the own JOIN");
    for (int k = 0; k < 100; ++k) pass(560);
    for (std::size_t k = 0; k < sent.size(); ++k) check(sent[k].tick == 561 + k && sent[k].pad == (k < 6 ? WirePad{} : pad), "... go on without a gap");
    check(f.p() == 6 && f.depth() >= 5, "... and the member guesses");

    // LEAD_FROM: the others are gone. The leader plays the ticks the picture has shown again, alone, with the own pads.
    const auto shown = f.shown();
    f.restored();
    const auto again = f.shown_own(f.confirmed());
    check(!again.empty() && again.front().tick == f.confirmed() && again.back().tick + 1 == shown, "the own pads of the shown ticks");
    for (const auto& own : again) check(own.pad == pad, "... as they were sent");

    // The solo leader's first guest: pads already sent for ticks from the join on stay.
    Frontier leader(true);
    ready(leader);
    leader.begin({900, 5, 0, true, {0b01, {}}});
    for (std::uint32_t t = 900; t < 903; ++t) leader.sent({t, pad});
    const auto rest = leader.fill({});
    check(rest.size() == 2 && rest[0].tick == 903 && leader.input_next() == 905, "the leader's pads go on where they were");

    // A resync ends with sealed ticks in hand, and one of them holds a DELAY that was told before begin(). It counts at its
    // tick: the relay reckons with it from there on. One of another instance does not, nor one the start knows already.
    for (const bool rollback : {true, false})
        for (const bool goes_on : {true, false}) {
            Frontier g(rollback);
            ready(g);
            g.begin({100, 5, 0, true, {0b11, {}}});
            g.delay_event(990, 3);
            g.delay_event(1004, 9);
            Frontier::Start start{1000, 5, 0, true, {0b11, {}}};
            start.goes_on = goes_on;
            g.begin(start);
            (void)g.fill({});
            std::uint32_t in_hand = 1008;
            bool early = false;
            for (int k = 0; k < 300; ++k) {
                const auto plan = g.pass({kFieldSeconds, k % 2 ? in_hand : ++in_hand});
                (void)g.sample(pad);
                if (plan.confirm > 0) g.restored();
                for (int n = 0; n < plan.confirm; ++n) g.confirm({0b11, {}}, false);
                while (g.next_guess(Hold::none)) {}
                g.end_pass(1);
                early = early || (g.delay() != 5 && g.clock() <= 1004);
                if (g.clock() > 1005) break;
            }
            check(!early && g.clock() > 1005, "the DELAY waits for its tick");
            check(g.delay() == (goes_on ? 9 : 5), std::string(rollback ? "" : "without rollback: ") + "a DELAY told before begin() counts " + (goes_on ? "where the ticks go on (" : "in its instance only (") + std::to_string(g.delay()) + ")");
            check(g.input_next() - g.clock() >= std::uint32_t(g.delay()), "... for the pads as well");
        }

    // The end in hand before the playout buffer is full: its ticks run one a pass.
    for (const bool rollback : {true, false}) {
        Frontier end(rollback);
        end.begin({10, 5, 0, true, {}});
        for (int k = 0; k < 20; ++k) check(end.pass({kFieldSeconds, 11}).confirm == 0, "one tick waits");
        check(end.pass({kFieldSeconds, 11, true}).confirm == 1, "... and runs when it is the last");
    }

    // A guess that throws: the picture is the sealed state for this pass, and goes on in the next.
    Frontier broken(true);
    ready(broken);
    broken.begin({0, 6, 0, true, {0b11, {}}});
    (void)broken.fill({});
    sealed = 0;
    int throws = 0;
    const auto play = [&](bool fails) {
        const auto plan = broken.pass({kFieldSeconds, ++sealed});
        (void)broken.sample(pad);
        if (plan.confirm > 0) broken.restored();
        for (int k = 0; k < plan.confirm; ++k) broken.confirm({0b11, {}}, false);
        while (broken.next_guess(Hold::none))
            if (fails) {
                broken.failed();
                ++throws;
                check(!broken.guessing() && !broken.next_guess(Hold::none), "no further guess in this pass");
                break;
            }
        broken.end_pass(1);
    };
    for (int k = 0; k < 100; ++k) play(false);
    check(broken.p() == 6 && broken.depth() > 4, "it guesses");
    play(true);
    check(broken.depth() == 0, "a failed guess");
    play(false);
    check(broken.depth() > 4 && broken.p() == 6, "... costs one pass");
    for (int k = 0; k < 100; ++k) play(true);
    check(throws == 3 && broken.p() == 0 && broken.cost().delayed() == DelayedBy::exceptions, "three of them end the guesses (" + std::to_string(throws) + ")");

    // Sealed ticks run on the sealed state only.
    bool refused = false;
    Frontier wrong(true);
    ready(wrong);
    wrong.begin({0, 6, 0, true, {0b11, {}}});
    (void)wrong.fill({});
    for (std::uint32_t t = 1; !wrong.guessing(); ++t) {
        const auto plan = wrong.pass({kFieldSeconds, t});
        for (int k = 0; k < plan.confirm; ++k) wrong.confirm({0b11, {}}, false);
        while (wrong.next_guess(Hold::none)) {}
        wrong.end_pass(1);
    }
    try { wrong.confirm({0b11, {}}, false); } catch (const std::logic_error&) { refused = true; }
    check(refused, "a sealed tick on a guess is refused");
}

// ---- what the log line counts
void counts() {
    Setup setup;
    setup.delay = 5;
    World w(setup);
    w.run(5);
    (void)w.frontier.take_window();
    const auto confirmed = w.frontier.confirmed();
    std::uint64_t restores = 0;
    w.each_pass = [&, last = confirmed](World& world) mutable {
        if (world.frontier.confirmed() != last) ++restores;
        last = world.frontier.confirmed();
    };
    w.run(10);
    const auto a = w.frontier.take_window();
    check(a.ticks == w.frontier.confirmed() - confirmed && a.restores == restores, "ticks and restores");
    check(a.own == 0, "no own pad was guessed wrong on a link without loss");
    // The partner presses something else about every 50th tick, and the guesses after that one know it.
    check(a.corrected > 4 && a.corrected < 25, "corrected ticks (" + std::to_string(a.corrected) + " of " + std::to_string(a.ticks) + ")");
    check(a.rerun >= a.ticks * 4 && a.rerun <= a.ticks * 6 && a.depth_max == 5, "guessed steps (" + std::to_string(a.rerun) + ")");
    check(a.cost_median > 1.0 && a.cost_max < 4.0 && a.cost_p95 >= a.cost_median, "the costs of a pass");
    check(w.frontier.take_window().ticks == 0, "a window starts at 0");
    // The way up stalls: the relay fills the own pad, and the picture had it otherwise.
    w.up.stalls.push_back({w.now, w.now + 0.3});
    w.run(1);
    check(w.late > 0 && w.frontier.take_window().own > 0, "filled own pads count as own");
    // An event nobody can guess.
    Frontier f(true);
    f.begin({0, 1, 0, false, {0b01, {}}});
    check(!f.confirm({0b11, {}}, true), "a tick that was not guessed is not corrected");
    // A guess with the right pads is wrong all the same when the tick brought an event, or when somebody came or went.
    Frontier g(true);
    for (int k = 0; k < 10; ++k) g.cost().step(0.1), g.cost().commit(0.05);
    g.cost().pass(0.25, 16.6, 0);
    g.begin({0, 6, 0, true, {0b11, {}}});
    (void)g.fill({});
    std::uint32_t sealed = 0;
    std::uint8_t present = 0b11;
    const auto pass = [&](std::uint8_t now, bool event) { // one tick, how often a guess was wrong
        const auto plan = g.pass({kFieldSeconds, ++sealed});
        (void)g.sample({});
        int wrong = 0;
        if (plan.confirm > 0) g.restored();
        for (int k = 0; k < plan.confirm; ++k) wrong += g.confirm({now, {}}, event);
        while (const auto guess = g.next_guess(Hold::none)) check(guess->pads.present == now, "a guess has whoever was there last");
        g.end_pass(1);
        return plan.confirm == 1 ? wrong : -1;
    };
    for (int k = 0; k < 200; ++k) (void)pass(present, false);
    (void)g.take_window();
    check(g.depth() >= 5 && pass(present, false) == 0 && g.take_window().corrected == 0, "a right guess");
    check(pass(present, true) == 1 && g.take_window().corrected == 1, "the same pads with an event: the guess was wrong");
    check(pass(present, false) == 0 && g.take_window().corrected == 0, "... once");
    present = 0b01;
    check(pass(present, false) == 1 && g.take_window().corrected == 1, "the same pads, and one player less: the guess was wrong");
    check(pass(present, false) == 0 && g.take_window().corrected == 0, "... once as well");
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--table") {
        try { table(true), delayed(true); } catch (const std::exception& error) { std::cerr << "FAIL: " << error.what() << '\n'; return 1; }
        return 0;
    }
    try {
        line();
        growth();
        table(false);
        remote_recovery();
        delayed(false);
        same_as_today();
        pad_edges();
        late_pads();
        guessed_edges();
        guessed_edges(true);
        stalls();
        reused_stalls();
        gap_reserve();
        presses_in_a_standstill();
        moved_schedule();
        link_numbers();
        delays();
        holds();
        costs();
        stretches();
        counts();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "online frontier: " << checks << " checks\n";
    return 0;
}
