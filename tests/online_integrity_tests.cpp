// The host brackets a poll or a confirmed step with check() and begin().
// The observation spans the remaining time, including presentation.
#include "online/integrity.hpp"

#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
using namespace dw4::game::online;
static_assert(std::is_trivially_copyable_v<IntegritySample>);

int checks{};
void check(bool ok, const char* message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}

struct Change {
    int kind;
    std::int64_t expected, observed;
    bool operator==(const Change&) const = default;
};

struct Rig {
    dw4::engine::GameSystem sys;
    dw4::engine::ModelCtrlManager::ModelRam body;
    IntegritySample::Point at{Mode::sealed, 2, 33, 7, 42, 4, 680};
    IntegrityWatch watch;
    std::vector<Change> seen;

    Rig() {
        sys.game_started = true;
        auto& player = sys.players[2];
        player.joined = player.stats.ready = true;
        player.stats.species = 3;
        player.unique = 718;
        player.hp = 150;
        player.mp = 80;
        player.stats.exp = 7400;
        player.bits = 5000;
        player.bank_bits = 800;
        body.generated = body.is_player = true;
        body.index = 2;
        body.info_name = player.digimon;
        body.hp = 149; // A transient difference between sources is not a change.
    }

    auto sample() const { return IntegritySample::own(at, 0b0101, sys, &body); }
    void begin() { watch.begin(sample()); }
    void finish() {
        watch.check(sample(), [&](int kind, std::int64_t expected, std::int64_t observed) { seen.push_back({kind, expected, observed}); });
    }
};

void changes() {
    Rig r;
    auto& p = r.sys.players[2];
    r.begin();
    check(r.watch.armed(), "an active player opens the interval");
    p.hp = 120;
    p.mp = 0;
    p.stats.exp += 1;
    p.bank_bits -= 30;
    r.body.hp = 155;
    r.finish();
    check(r.seen == std::vector<Change>{{1, 150, 120}, {2, 80, 0}, {3, 7400, 7401}, {4, 5800, 5770}, {5, 149, 155}},
          "independent changes to the local player");
    r.finish();
    check(!r.watch.armed() && r.seen.size() == 5 && p.hp == 120 && p.mp == 0 && r.body.hp == 155, "single observation, no correction");
    r.seen.clear();
    r.begin();
    p.hp += 1;
    p.mp += 3;
    p.stats.exp -= 1;
    p.bits += 60;
    r.finish();
    check(r.seen == std::vector<Change>{{1, 120, 121}, {2, 0, 3}, {3, 7401, 7400}, {4, 5770, 5830}}, "both directions");
    r.seen.clear();
    p.bits = p.bank_bits = std::numeric_limits<std::int32_t>::max();
    r.begin();
    p.bits = p.bank_bits = std::numeric_limits<std::int32_t>::min();
    r.finish();
    check(r.seen == std::vector<Change>{{4, 4294967294LL, -4294967296LL}}, "sum widened before adding");
}

void repeated() {
    Rig r;
    auto& p = r.sys.players[2];
    // Both an immediate replacement after a single short tick and the
    // same replacement many confirmed ticks after another spend and gain.
    for (int wait : {0, 600}) {
        ++r.at.tick;
        ++r.at.frame;
        p.hp -= 10;
        p.mp -= 6;
        p.stats.exp += 9;
        p.bits -= 15;
        r.begin();
        for (int i = 0; i < wait; ++i) {
            r.finish();
            ++r.at.tick;
            ++r.at.frame;
            r.begin();
        }
        check(r.seen.empty(), "constant values do not count as a freeze");
        p.hp = 150;
        p.mp = 80;
        p.stats.exp = 7400;
        p.bits = 5000;
        r.finish();
        check(r.seen == std::vector<Change>{{1, 140, 150}, {2, 74, 80}, {3, 7409, 7400}, {4, 5785, 5800}},
              "each overwritten value counts once");
        r.seen.clear();
    }
}

void allowed() {
    Rig r;
    auto& p = r.sys.players[2];
    for (auto mode : {Mode::solo, Mode::sealed}) {
        r.at.mode = mode;
        r.begin();
        ++r.sys.players[0].hp;
        ++r.sys.players[0].stats.exp;
        std::swap(p.bits, p.bank_bits);
        r.finish();
        // A staff edit, a heal, an award or a purchase during a real step
        // establishes the next expectation, even at the same clock reading.
        p.hp += 2;
        ++p.mp;
        p.stats.exp += 55;
        p.bits -= 10;
        r.begin();
        const auto saved = p;
        p.hp = p.mp = p.stats.exp = p.bits = 0; // guessed picture
        p = saved;                               // back to the confirmed state
        r.finish();
        check(r.seen.empty(), "legitimate activity and restored predictions");
    }
}

void boundaries() {
    Rig r;
    auto& p = r.sys.players[2];
    const auto base = r.at;
    for (auto mode : {Mode::connecting, Mode::parked, Mode::transition, Mode::waiting_state, Mode::catching_up, Mode::observing, Mode::lost, Mode::closed}) {
        r.at.mode = mode;
        check(!r.sample(), "no observation outside live play");
    }
    r.at = base;
    for (int slot : {-1, 1, 4, 33}) {
        r.at.slot = slot;
        check(!r.sample(), "invalid or absent local slot");
    }
    r.at = base;
    check(!IntegritySample::own(r.at, 1, r.sys, &r.body), "live character absent from the roster");
    for (bool* required : {&r.sys.game_started, &p.joined, &p.stats.ready}) {
        *required = false;
        check(!r.sample(), "unready character");
        *required = true;
    }
    const auto sample = r.sample();
    check(sample && sample->model_hp == 149, "live model");
    r.body.index = 0;
    const auto other = r.sample();
    check(other && !other->model_hp, "a different member's model");
    r.body.index = 2;
    r.body.generated = false;
    const auto retired = r.sample();
    check(retired && !retired->model_hp, "retired model");
    r.body.generated = true;
    for (int change = 0; change < 12; ++change) {
        r.at = base;
        r.begin();
        ++p.hp;
        switch (change) {
        case 0: ++r.at.instance; break;
        case 1: ++r.at.visit; break;
        case 2: ++r.at.tick; break;
        case 3: ++r.at.load; break;
        case 4: ++r.at.frame; break;
        case 5: ++p.unique; break;
        case 6: ++p.stats.species; break;
        case 7: r.at.mode = Mode::solo; break;
        case 8: r.watch.reset(); break; // same slot and clock after replacement
        case 9: r.watch.begin(std::nullopt); break;
        case 10: r.at.mode = Mode::observing; break;
        case 11: r.sys.players[0] = p; r.at.slot = 0; break;
        }
        r.finish();
        r.at = base;
        r.finish();
        check(r.seen.empty(), "a different state discards the old observation");
    }
}
} // namespace

int main() try {
    changes();
    repeated();
    allowed();
    boundaries();
    std::cout << checks << " integrity checks passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "online integrity: " << e.what() << '\n';
    return 1;
}
