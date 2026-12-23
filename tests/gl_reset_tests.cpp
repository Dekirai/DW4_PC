// The guard of a graphics reset (src/game/gl_reset.hpp) with a made-up driver
// and clock: the status that clears after some asks or never, no new context,
// objects that cannot be made again, a new context that is lost as well (at
// once, or while its objects are made), two resets within and beyond five
// minutes; the strategy a context answers, and the test switch's list. The game
// itself: a test run's DW4_TEST_GL_RESET.
#include "../src/game/gl_reset.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4::game;
using Outcome = ResetGuard::Outcome;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

struct Driver {
    unsigned status = 0;       // what it answers
    int clears_after = -1;     // ... for so many more asks (-1: for ever)
    bool context = true;       // a new context can be made
    bool lost_again = false;   // ... but is lost at once
    bool lost_while_rebuilding = false;
    std::string rebuild_error; // the objects' failure
    double clock = 1000.0;
    int asks = 0, contexts = 0, rebuilds = 0;
    std::string order; // what was called: w(ait), c(ontext), r(ebuild)
    std::vector<std::string> lines;

    void reset(unsigned as, int asks_until_clear) {
        status = as;
        clears_after = asks_until_clear;
    }
    ResetHost host() {
        ResetHost h;
        h.status = [this] {
            ++asks;
            if (status && clears_after == 0) status = 0;
            if (clears_after > 0) --clears_after;
            return status;
        };
        h.new_context = [this](std::string& why) {
            ++contexts;
            order += 'c';
            if (!context) why = "refused";
            if (lost_again) reset(0x8255, -1);
            return context;
        };
        h.rebuild = [this] {
            ++rebuilds;
            order += 'r';
            if (lost_while_rebuilding) reset(0x8255, -1);
            if (!rebuild_error.empty()) throw std::runtime_error(rebuild_error);
        };
        h.now = [this] { return clock; };
        h.wait = [this](double seconds) {
            order += 'w';
            clock += seconds;
        };
        h.log = [this](const std::string& line) { lines.push_back(line); };
        h.where = [] { return std::string("stage staggf01, frame 1234"); };
        return h;
    }
    bool logged(const std::string& part) const {
        for (const auto& line : lines)
            if (line.find(part) != std::string::npos) return true;
        return false;
    }
};

void rebuilds() {
    Driver d;
    ResetGuard guard;
    const auto host = d.host();
    for (int i = 0; i < 1000; ++i) check(guard.check(host) == Outcome::none, "no reset");
    check(d.asks == 1000 && d.lines.empty() && d.order.empty(), "one ask per pass and nothing else");
    // The driver is back after three more asks.
    d.reset(0x8253, 4);
    check(guard.check(host) == Outcome::rebuilt && guard.count() == 1, "rebuilt once the status is clear");
    check(d.order == "wwwcr", "it waits, then the context, then the objects: " + d.order);
    check(d.logged("this game's commands (0x8253) at stage staggf01, frame 1234") && d.logged("the game goes on"), "the log says whose, where and what");
    check(guard.check(host) == Outcome::none, "and the game goes on");
    // Beyond five minutes: again.
    d.clock += ResetGuard::kQuietSeconds + 1;
    d.reset(0x8254, 1);
    d.order.clear();
    check(guard.check(host) == Outcome::rebuilt && d.order == "cr" && guard.count() == 2, "a reset ten minutes later is rebuilt too");
    check(d.logged("another program"), "an innocent context");
    // Within five minutes: the end, without another try.
    d.clock += ResetGuard::kQuietSeconds - 1;
    d.reset(0x8255, 1);
    d.order.clear();
    check(guard.check(host) == Outcome::ended && d.order.empty() && guard.reason().find("second reset") != std::string::npos, "two within five minutes: the end");
    check(d.logged("an unknown cause") && d.logged("the game ends"), "the end is in the log");
}

void failures() {
    {
        Driver d; // the status never clears
        ResetGuard guard;
        d.reset(0x8253, -1);
        const double before = d.clock;
        check(guard.check(d.host()) == Outcome::ended && d.contexts == 0 && d.rebuilds == 0, "stuck: no context, no rebuild");
        check(d.clock - before >= ResetGuard::kWaitSeconds && d.clock - before < ResetGuard::kWaitSeconds + 0.2, "stuck: two seconds at most");
    }
    {
        Driver d; // an error function that answers the same for ever (GL_CONTEXT_LOST)
        ResetGuard guard;
        d.reset(0x0507, -1);
        check(guard.check(d.host()) == Outcome::ended && d.asks < 100, "an answer that never ends ends the wait, not the program");
    }
    {
        Driver d;
        ResetGuard guard;
        d.context = false;
        d.reset(0x8253, 1);
        check(guard.check(d.host()) == Outcome::ended && d.rebuilds == 0 && guard.reason().find("refused") != std::string::npos, "no context: the end with SDL's words");
    }
    {
        Driver d;
        ResetGuard guard;
        d.rebuild_error = "shader: no";
        d.reset(0x8253, 1);
        check(guard.check(d.host()) == Outcome::ended && guard.reason().find("shader: no") != std::string::npos, "a rebuild that throws: the end with its words");
    }
    {
        Driver d;
        ResetGuard guard;
        d.lost_again = true;
        d.reset(0x8253, 1);
        check(guard.check(d.host()) == Outcome::ended && d.rebuilds == 0 && guard.reason().find("lost too") != std::string::npos,
              "the new context lost as well: the end, and nothing is made in it");
    }
    {
        Driver d;
        ResetGuard guard;
        d.lost_while_rebuilding = true;
        d.reset(0x8253, 1);
        check(guard.check(d.host()) == Outcome::ended && d.rebuilds == 1 && guard.reason().find("lost too") != std::string::npos,
              "lost while its objects are made: the end");
    }
}

void test_switch() {
    using Kind = ResetTest::Kind;
    check(parse_reset_tests("").empty(), "nothing set");
    check(parse_reset_tests("300") == std::vector<ResetTest>{{300, Kind::plain}}, "one frame");
    check(parse_reset_tests("900:stuck,300,600:nocontext,700:noshader,100:memory") ==
              std::vector<ResetTest>{{100, Kind::memory}, {300, Kind::plain}, {600, Kind::nocontext}, {700, Kind::noshader}, {900, Kind::stuck}},
          "in frame order with their kinds");
    check(parse_reset_tests("x,-5,10:other,:stuck,status,status:stuck,,20") == std::vector<ResetTest>{{20, Kind::plain}}, "what is no entry is left out");
    check(parse_reset_tests("300,status5:stuck,status2") == std::vector<ResetTest>{{2, Kind::plain, true}, {5, Kind::stuck, true}, {300, Kind::plain}},
          "a screen before the game");
}

void strategies() {
    check(tells_resets(0x8252, 0), "lose the context on a reset");
    check(!tells_resets(0x8261, 0), "no notification");
    check(!tells_resets(-1, 0x0500), "a context that does not know the question");
    check(tells_resets(-1, 0x0507) && tells_resets(-1, 0), "a context lost before it was asked is asked on");
}
} // namespace

int main() {
    try {
        rebuilds();
        failures();
        test_switch();
        strategies();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "gl_reset: " << checks << " checks passed\n";
    return 0;
}
