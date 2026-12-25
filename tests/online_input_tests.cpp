// The own pads of an online member (docs/SEAMLESS.md 6.4): every press of a
// button is played exactly once, whatever the input delay does meanwhile.
// First the class that gives every tick its sample (PadStream), then the real
// Session against the in-process fake hub (online_fake_hub.hpp) on a simulated
// clock; what counts there is what a step plays for the own slot.
#include "online_fake_hub.hpp"

#include "online/pad_stream.hpp"

#include <cstdio>
#include <iostream>
#include <map>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::game::online;
namespace w = dw4::game::online::wire;
constexpr double kPass = kFieldSeconds;
constexpr std::uint32_t kPress = dw4::pad_button::right;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

WirePad pad_of(std::uint32_t buttons, int lx = 0, int ly = 0) {
    WirePad pad;
    pad.buttons = std::uint16_t(buttons);
    pad.lx = std::int8_t(lx);
    pad.ly = std::int8_t(ly);
    return pad;
}

// A PadStream and what its ticks play.
struct Line {
    PadStream stream;
    std::map<std::uint32_t, WirePad> ticks;
    std::uint32_t tick = 100;
    int delay;
    explicit Line(int d) : delay(d) {
        stream.start(tick);
        stream.sample(tick, delay - 1, {}, [&](std::uint32_t t, const WirePad& p) { ticks[t] = p; });
    }
    void step(const WirePad& own) {
        stream.sample(tick, delay, own, [&](std::uint32_t t, const WirePad& p) {
            check(!ticks.contains(t) && (ticks.empty() || ticks.rbegin()->first + 1 == t), "every tick gets one pad, in order");
            ticks[t] = p;
        });
        ++tick;
        check(ticks.contains(tick - 1 + std::uint32_t(delay)), "a sample leaves no tick of its delay without a pad");
    }
    // The ticks a button goes down at.
    std::vector<std::uint32_t> presses(std::uint32_t button = kPress) const {
        std::vector<std::uint32_t> out;
        bool was = false;
        for (const auto& [t, p] : ticks) {
            const bool down = (p.buttons & button) != 0;
            if (down && !was) out.push_back(t);
            was = down;
        }
        return out;
    }
};

// Every change of the delay, one press: once, and at the first tick that can
// have it (no later than the sample's own delay, and the ticks taken, ask for).
void stream_changes() {
    for (int from = 1; from <= 15; ++from)
        for (int to = 1; to <= 15; ++to)
            for (int length = 1; length <= 3; ++length)
                for (int offset = -6; offset <= 18; ++offset) {
                    Line line(from);
                    const std::uint32_t change = line.tick + 20, first = change + std::uint32_t(offset);
                    while (line.tick < change + 60) {
                        if (line.tick == change) line.delay = to;
                        const auto k = line.tick - first;
                        // (B held all the time, the stick to the right: neither may have a gap.)
                        line.step(pad_of(dw4::pad_button::b | (k < std::uint32_t(length) ? kPress : 0u), 74));
                    }
                    const auto presses = line.presses();
                    const std::uint32_t free = change + std::uint32_t(from); // the first tick without a pad at the change
                    const std::uint32_t at = first < change    ? first + std::uint32_t(from)
                                             : first == change ? free
                                                               : std::max(first + std::uint32_t(to), free);
                    check(presses.size() == 1 && presses[0] == at, "delay " + std::to_string(from) + " to " + std::to_string(to) + ": a press of " +
                                                                       std::to_string(length) + " at " + std::to_string(offset) + " is played once, in time");
                    check(line.presses(dw4::pad_button::b).size() == 1, "a held button stays held");
                    for (const auto& [t, p] : line.ticks) check(t < 100 + std::uint32_t(from) || p.lx == 74, "a held direction has no gap");
                }
}

// Any buttons, any changes, and the time alone after it (take_back): as many
// presses are played as were sampled, and the stream is back in step then.
void stream_at_random() {
    std::mt19937 random(7);
    for (int round = 0; round < 3000; ++round) {
        Line line(1 + int(random() % 15));
        std::array<int, 16> sampled{}, played{};
        std::uint16_t was = 0;
        const auto step = [&](std::uint16_t own) {
            for (int b = 0; b < 16; ++b) sampled[std::size_t(b)] += (own & ~was) >> b & 1;
            was = own;
            line.step(pad_of(own));
        };
        for (int i = 0; i < 60; ++i) {
            if (random() % 8 == 0) line.delay = 1 + int(random() % 15);
            step(std::uint16_t(random() % 3 ? was : random()));
        }
        const bool alone = round % 2;
        if (alone) {
            // From here the ticks handed out ahead are not played.
            const auto tick = line.tick;
            for (const auto& [t, p] : line.ticks)
                if (t < tick) line.stream.sealed(t, p.buttons);
            const auto before = line.ticks.at(tick - 1);
            line.ticks.erase(line.ticks.lower_bound(tick), line.ticks.end());
            line.stream.take_back(tick, before);
            line.delay = 0;
        }
        for (int i = 0; i < 80; ++i) step(0);
        for (int b = 0; b < 16; ++b) played[std::size_t(b)] = int(line.presses(1u << b).size());
        check(sampled == played, std::string("random changes") + (alone ? ", alone after them" : "") + ": every press once");
        step(0x1234);
        check(line.ticks.rbegin()->second.buttons == 0x1234, "back in step with the samples");
    }
}

// A push of the stick that began and ended in samples without a tick.
void stream_flick() {
    for (int from = 5; from <= 15; ++from)
        for (int length = 1; length <= 3; ++length) {
            Line line(from);
            const std::uint32_t change = line.tick + 20;
            while (line.tick < change + 40) {
                if (line.tick == change) line.delay = 1;
                const auto k = line.tick - change;
                line.step(pad_of(0, 0, k < std::uint32_t(length) ? 74 : 0));
            }
            int pushes = 0;
            for (const auto& [t, p] : line.ticks) pushes += p.ly == 74 && line.ticks.contains(t - 1) && line.ticks.at(t - 1).ly == 0;
            check(pushes == 1, "a push without a tick of its own goes with the next one");
        }
}

// The rest of a press in late pads.
void stream_late() {
    Line line(2);
    const auto held = pad_of(kPress);
    for (int i = 0; i < 3; ++i) line.step(held);
    std::array<WirePad, 3> run{held, held, WirePad{}};
    line.stream.sealed(101, 0);
    auto pads = run;
    line.stream.late(pads);
    check(pads == run, "a press the group has not seen goes with its late pads");
    line.stream.sealed(102, std::uint16_t(kPress));
    pads = run;
    line.stream.late(pads);
    check(pads == std::array<WirePad, 3>{}, "the rest of a press the group has seen, let go of here: not again");
    std::array<WirePad, 2> on{held, held};
    line.stream.late(on);
    check(on == std::array<WirePad, 2>{held, held}, "held here and there: it stays");
    line.stream.sealed(103, 0);
    line.stream.late(on);
    check(on == std::array<WirePad, 2>{}, "the group let go of it: no late pad presses it again");
}

// Two members in one stage; `a` is the one whose pads are looked at.
struct Pair {
    fake::Hub hub;
    std::vector<std::unique_ptr<fake::Client>> clients;
    double now = 0;
    double a_stalls_until = 0; // a's game stands: its next pass is a long one
    double a_last = 0;
    // a's samples (pressed or not) and what its steps played, by step.
    std::function<bool(std::uint32_t tick)> held = [](std::uint32_t) { return false; };
    int sampled_presses = 0, played_presses = 0;
    bool was_sampled = false, was_played = false;
    std::vector<std::pair<std::uint32_t, bool>> played; // (tick, held) since clear()

    fake::Client& add(const std::string& name, std::uint32_t id) {
        auto c = std::make_unique<fake::Client>();
        c->name = name;
        SessionConfig config;
        config.ticket = "t-" + name;
        config.protocol = 44;
        config.data_hash = 1;
        config.settings_hash = 2;
        config.own_name = name;
        config.replay_budget = 0.004;
        c->session = std::make_unique<Session>(c->engine, config);
        c->engine.take_load_snapshot();
        c->session->attach(hub.connect(id, name), now);
        clients.push_back(std::move(c));
        return *clients.back();
    }
    fake::Client& a() { return *clients.at(0); }
    fake::Client& b() { return *clients.at(1); }
    void pass() {
        now += kPass;
        hub.tick(now);
        for (std::size_t i = 0; i < clients.size(); ++i) {
            if (i == 0) {
                if (now < a_stalls_until) continue;
                clients[0]->frame(now, now - a_last);
                a_last = now;
            } else {
                clients[i]->frame(now, kPass);
            }
        }
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end;) pass();
    }
    template <class F> void until(double limit, const std::string& what, F&& done) {
        for (const double end = now + limit; now < end;) {
            pass();
            if (done()) return;
        }
        throw std::runtime_error("not reached: " + what);
    }
    static std::uint32_t leave_lobby(const fake::Client& c, std::uint32_t at) {
        return c.engine.stage() == "stagis10" && c.session->tick() == 30 ? fake::kExitButton
               : c.engine.stage() == "stagml11" && c.session->tick() == at ? fake::kExitButton
                                                                          : 0u;
    }
    // A alone in the field.
    void field(int delay) {
        hub.suggested_delay = delay;
        hub.late_presses = true;
        auto& first = add("kim", 1);
        first.input = [this](const fake::Client& c) -> std::uint32_t {
            if (c.engine.stage() != "stag0101") return leave_lobby(c, 40);
            const bool down = held(c.session->tick());
            sampled_presses += down && !was_sampled ? 1 : 0;
            was_sampled = down;
            return down ? kPress : 0u;
        };
        first.played = [this](const fake::Client& c, const std::array<dw4::PadSample, 4>& pads) {
            if (c.engine.stage() != "stag0101") return;
            const bool down = (pads[std::size_t(c.session->own_slot())].buttons & kPress) != 0;
            played_presses += down && !was_played ? 1 : 0;
            was_played = down;
            played.emplace_back(c.session->tick(), down);
        };
        until(20, "a alone in the field", [&] { return a().engine.stage() == "stag0101" && a().session->mode() == Mode::solo; });
        run(1);
    }
    void joiner() {
        add("lee", 2).input = [](const fake::Client& c) { return leave_lobby(c, 40); };
    }
    void sealed(int delay) {
        field(delay);
        joiner();
        until(30, "both sealed", [&] { return b().session->mode() == Mode::sealed && a().session->mode() == Mode::sealed; });
        run(2);
        clear();
    }
    void clear() {
        sampled_presses = played_presses = 0;
        was_sampled = was_played = false;
        played.clear();
        late_at_clear = hub.late_pads;
    }
    std::uint64_t late_at_clear = 0;
    auto& instance() { return hub.instances.at(a().session->inst()); }
    // The relay's tick event DELAY for a at tick `at`.
    void delay_at(std::uint32_t at, int delay) {
        w::Event e{w::EventKind::delay};
        e.slot = std::uint8_t(a().session->own_slot());
        e.delay = std::uint8_t(delay);
        instance().events[at].push_back(e);
    }
    void run_to(std::uint32_t tick) {
        for (const double end = now + 60; a().session->tick() < tick;) {
            pass();
            if (now > end) throw std::runtime_error("the tick was not reached");
        }
    }
    std::string picture() const {
        std::string text;
        for (const auto& [tick, down] : played) text += down ? 'R' : '.';
        return text;
    }
};

struct Tally {
    int cases = 0, lost = 0, doubled = 0;
    std::string first;
    void count(const std::string& name, const Pair& p) {
        ++cases;
        if (p.played_presses < p.sampled_presses) ++lost;
        if (p.played_presses > p.sampled_presses) ++doubled;
        if (p.played_presses != p.sampled_presses && first.empty())
            first = name + ": " + std::to_string(p.sampled_presses) + " pressed, " + std::to_string(p.played_presses) + " played " + p.picture();
    }
    void report(const std::string& what) const {
        std::printf("%s: %d cases, %d with a lost press, %d with a doubled one%s%s\n", what.c_str(), cases, lost, doubled, first.empty() ? "" : "; first: ",
                    first.c_str());
        std::fflush(stdout);
        check(lost == 0 && doubled == 0, what);
    }
};
bool failed = false;
template <class F> void part(const char* name, F&& run) {
    try {
        run();
    } catch (const std::exception& error) {
        failed = true;
        std::cerr << "FAIL: " << name << ": " << error.what() << '\n';
    }
}

// Every change of the delay from 1 to 15, presses of 1, 2 and 3 frames around
// it: one at a time with a link that makes the pads of a short delay late, and
// two in a row (`gap` frames up between them) with one that does not. (Late
// pads reach the group merged: two presses in them can be one there.)
void every_change(int gap) {
    Pair p;
    if (gap) p.hub.latency = 0;
    p.sealed(gap ? 4 : 3);
    Tally tally;
    const int shortest = gap ? 4 : 1;
    const auto late = p.hub.late_pads;
    for (int from = shortest; from <= 15; ++from)
        for (int to = shortest; to <= 15; ++to) {
            if (from == to) continue;
            for (int length = 1; length <= 3; ++length)
                for (int offset = -length - (gap ? length + gap : 0); offset <= std::max(from - to, 0) + 1; ++offset) {
                    const std::uint32_t start = p.instance().next_seal + 2, change = start + 22;
                    p.delay_at(start, from);
                    p.delay_at(change, to);
                    p.clear();
                    const auto first = std::int64_t(change) + offset;
                    p.held = [=](std::uint32_t tick) {
                        const auto k = std::int64_t(tick) - first;
                        return (k >= 0 && k < length) || (gap && k >= length + gap && k < 2 * length + gap);
                    };
                    p.run_to(change + 40);
                    tally.count("delay " + std::to_string(from) + " to " + std::to_string(to) + ", " + std::to_string(length) + " frames at " +
                                    std::to_string(offset),
                                p);
                }
        }
    if (gap) check(p.hub.late_pads == late, "two presses: no pad comes late (" + std::to_string(p.hub.late_pads - late) + ")");
    tally.report(gap ? "every change of the delay, two presses " + std::to_string(gap) + " apart" : std::string("every change of the delay, one press"));
}

// Several changes on the heels of each other.
void changes_in_a_row() {
    Pair p;
    p.sealed(3);
    std::mt19937 random(31);
    Tally tally;
    for (int round = 0; round < 1500; ++round) {
        const std::uint32_t start = p.instance().next_seal + 2;
        const int changes = 2 + int(random() % 4);
        std::string name = "changes";
        for (int i = 0; i < changes; ++i) {
            const auto at = start + random() % 12;
            const int d = 1 + int(random() % 15);
            p.delay_at(at, d);
            name += " " + std::to_string(at - start) + ":" + std::to_string(d);
        }
        p.clear();
        const auto first = start + random() % 14, length = 1 + random() % 3;
        name += ", " + std::to_string(length) + " frames at " + std::to_string(first - start);
        p.held = [=](std::uint32_t tick) { return tick >= first && tick < first + length; };
        p.run_to(start + 60);
        tally.count(name, p);
    }
    tally.report("several changes in a row");
}

// A guest joins a member that plays alone (JOIN_REQ, delayed pads until J), a
// PING names another delay meanwhile, and the last guest leaves (LEAD_FROM).
void joins_and_leaves(int ping_delay) {
    Tally joins, leaves;
    for (int delay = 2; delay <= 15; delay += delay < 6 ? 1 : 3)
        for (int length = 1; length <= 3; ++length)
            for (int offset = -length - 1; offset <= delay + 1; ++offset) {
                Pair p;
                p.field(delay);
                p.joiner();
                // The tick the join is asked at: the first with a delay of its own.
                std::optional<std::uint32_t> asked;
                std::uint32_t first = 0;
                p.held = [&](std::uint32_t tick) { return first && tick >= first && tick < first + std::uint32_t(length); };
                auto& a = p.a();
                // (The hub's JOIN_REQ is on its way for one pass at least: the presses before it are placed by a dry run.)
                static std::map<int, std::uint32_t> known;
                if (!known.contains(delay)) {
                    Pair dry;
                    dry.field(delay);
                    dry.joiner();
                    dry.until(30, "the guest's join", [&] { return dry.a().session->mode() == Mode::sealed; });
                    known[delay] = dry.a().session->tick();
                }
                const std::uint32_t request = known[delay] - std::uint32_t(delay);
                first = std::uint32_t(std::int64_t(request) + offset);
                if (ping_delay) {
                    p.run_to(request + 1);
                    p.hub.send(1, w::Type::ping, w::encode(w::Ping{99, 0, 1, std::uint8_t(ping_delay)}), p.now - p.hub.latency);
                }
                p.until(30, "the guest's join", [&] { return a.session->mode() == Mode::sealed && p.b().session->mode() == Mode::sealed; });
                p.run(1);
                const std::string name = "delay " + std::to_string(delay) + ", " + std::to_string(length) + " frames at " + std::to_string(offset);
                joins.count("join, " + name, p);
                if (ping_delay) continue;
                // The guest leaves at a tick of the relay's: LEAVE, then LEAD_FROM.
                const std::uint32_t lead = p.instance().next_seal + 20;
                w::Event e{w::EventKind::lead_from};
                e.tick = lead;
                p.instance().events[lead - 1].push_back(e);
                p.instance().lead_from = lead;
                p.clear();
                first = std::uint32_t(std::int64_t(lead) - delay - 1 + offset);
                p.until(10, "a leads alone", [&] { return a.session->mode() == Mode::solo && a.session->tick() > lead + 40; });
                leaves.count("lead alone, " + name, p);
            }
    joins.report(ping_delay ? "a guest joins, a PING names a delay of " + std::to_string(ping_delay) + " meanwhile" : std::string("a guest joins"));
    if (!ping_delay) leaves.report("the last guest leaves");
}

// A short visit: a press around the guest's join, who leaves at once.
void short_visit() {
    Tally tally;
    for (int delay = 2; delay <= 14; delay += 3) {
        std::uint32_t request = 0; // (from a run without a press)
        for (int offset = -99; offset <= delay + 8; offset = offset == -99 ? -30 : offset + 1) {
            Pair p;
            p.field(delay);
            p.joiner();
            const auto first = std::uint32_t(std::int64_t(request) + offset);
            p.held = [=](std::uint32_t tick) { return request && tick >= first && tick < first + 2; };
            p.until(30, "the guest's join", [&] { return p.a().session->mode() == Mode::sealed; });
            if (!request) {
                request = p.a().session->tick() - std::uint32_t(delay);
                continue;
            }
            p.until(5, "the guest in the group", [&] { return p.b().session->mode() == Mode::sealed; });
            const std::uint32_t lead = p.instance().next_seal + 4;
            w::Event e{w::EventKind::lead_from};
            e.tick = lead;
            p.instance().events[lead - 1].push_back(e);
            p.instance().lead_from = lead;
            p.until(10, "a leads alone", [&] { return p.a().session->mode() == Mode::solo && p.a().session->tick() > lead + 40; });
            tally.count("delay " + std::to_string(delay) + ", at " + std::to_string(offset), p);
        }
    }
    tally.report("a guest joins and leaves at once");
}

// The game stands for a while in a press (a long pass): the relay fills the
// missing pads, lets the button go after six of them, and the run through the
// backlog brings the rest of the press late. (A button that is still down when
// the game goes on is pressed again: the group saw it go up. That is all a
// client can do; the same goes for a press it lets go of in the run's end.)
void stalled_game() {
    Pair p;
    p.sealed(4);
    Tally tally;
    int held_on = 0;
    for (int stall = 2; stall <= 40; ++stall)
        for (int length : {1, 2, 3, 6, 10})
            for (int into = 0; into <= length; ++into) {
                p.run(0.5);
                p.clear();
                const std::uint32_t first = p.a().session->tick() + 3;
                p.held = [=](std::uint32_t tick) { return tick >= first && tick < first + std::uint32_t(length); };
                p.run_to(first + std::uint32_t(into));
                p.a_stalls_until = p.now + stall * kPass;
                while (p.now < p.a_stalls_until) p.pass(); // (the last of them is the run)
                // (Its release came late too, not in the run's last samples, whose ticks may still be open.)
                const bool over = p.a().session->tick() > first + std::uint32_t(length + p.a().session->delay());
                p.run(1);
                if (!over && p.played_presses == 2) {
                    ++held_on;
                    continue;
                }
                tally.count("a stall of " + std::to_string(stall) + " ticks, " + std::to_string(into) + " into a press of " + std::to_string(length), p);
            }
    std::printf("a stall of the game in a press: held through it and pressed again in %d cases\n", held_on);
    tally.report("a stall of the game in a press");
}

} // namespace

int main() {
    part("the stream, every change", stream_changes);
    part("the stream at random", stream_at_random);
    part("the stream, a push", stream_flick);
    part("the stream, late pads", stream_late);
    part("one press", [] { every_change(0); });
    part("two presses", [] { every_change(2); });
    part("changes in a row", changes_in_a_row);
    part("joins and leaves", [] { joins_and_leaves(0); });
    part("joins with a PING", [] { joins_and_leaves(1); });
    part("joins with a PING", [] { joins_and_leaves(15); });
    part("a short visit", short_visit);
    part("stalls", stalled_game);
    if (failed) return 1;
    std::cout << checks << " checks passed\n";
    return 0;
}
