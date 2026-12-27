// What the results after a boss read of the engine and of the online session
// after a step (src/game/run_step.hpp), without game data: who plays and
// under which name, the flags of a fresh visit, the first side quest's clock;
// online the members by the names of their tags, those on another floor, who
// came late; whose steps count, and that a resync stays in its visit. The
// session plays against the fake hub (online_fake_hub.hpp).
#include "online_achievements.hpp"
#include "online_fake_hub.hpp"
#include "run_step.hpp"
#include "run_totals_link.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace dw4::game;
namespace on = dw4::game::online;
namespace w = dw4::game::online::wire;

using achievements_queue = on::achievements::RequestQueue;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

// An engine without data whose players the test writes, and the achievements' step as the game makes it.
struct Machine {
    dw4::engine::Engine engine{dw4::MountedResources{}};
    AchievementStep step;

    Machine() {
        step.stage = "dng101b1";
        step.live = true;
        step.stage_serial = 5;
        step.difficulty = 2;
    }
    void join(int slot, std::u16string name, bool local) {
        engine.get<dw4::engine::GameSystem>()->players[std::size_t(slot)].name = std::move(name);
        step.players[std::size_t(slot)].joined = true;
        step.players[std::size_t(slot)].local = local;
    }
    RunStep see(const on::Session* session = nullptr, bool state_loaded = false) const { return run_step(engine, step, session, state_loaded); }
};

void offline() {
    Machine machine;
    machine.join(0, u"Kim", true);
    machine.join(2, u"", true);
    auto seen = machine.see();
    check(seen.stage == "dng101b1" && seen.visit == 5 && seen.live && seen.difficulty == 2 && seen.tick == machine.engine.frame(), "the step's facts");
    check(seen.rules == kOriginalRunRules, "the original engine has its own list");
    check(!seen.late && seen.story == 0 && !seen.state_loaded && !seen.silent && seen.quest_seconds == -1, "nothing online, no clock");
    const auto& kim = seen.members[0];
    check(kim.present && kim.here && kim.own && kim.id == 1 && kim.name == "Kim", "the save's name");
    check(!seen.members[1].present && seen.members[2].name == "Player 3" && seen.members[2].id == 3, "a save without a name");
    // On LAN only one of them plays here.
    machine.step.players[2].local = false;
    check(!machine.see().members[2].own && machine.see().members[2].here, "another machine's player");
    check(machine.see(nullptr, true).state_loaded, "a loaded save state");
    machine.step.live = false;
    check(!machine.see().live && !machine.see().members[0].present, "nobody while a stage loads");
    machine.step.live = true;
    machine.step.stage = "stagml11";
    check(!machine.see().members[0].present && !machine.see().clean, "nobody outside the dungeons");
}

void flags() {
    Machine machine;
    machine.join(0, u"Kim", true);
    auto& engine = machine.engine;
    const auto clean = [&](const char* stage) {
        machine.step.stage = stage;
        return machine.see().clean;
    };
    check(clean("dng101b1") && engine.flags().empty() && engine.counters().empty(), "fresh, and the look makes no entry");
    engine.flags()[99] = engine.flags()[300] = engine.flags()[508] = 1;
    engine.flags()[150] = 0;
    check(clean("dng101b1"), "the story's flags are not the visit's");
    for (const int flag : {100, 119, 299}) {
        engine.flags()[flag] = 1;
        check(!clean("dng101b1") && !clean("dngq1b1e"), "flag " + std::to_string(flag) + " is a visit's");
        check(clean("stagBS04"), "Zone X has none of its own");
        engine.flags()[flag] = 0;
    }
    engine.flags()[108] = engine.flags()[109] = 1;
    check(clean("dngq1b1e") && !clean("dngq8b1e") && !clean("dng101b1"), "the first side quest sets two in its start script");
    engine.flags()[108] = engine.flags()[109] = 0;
    engine.flags()[143] = 1;
    check(clean("DNGQ8B1E") && !clean("dngq1b1e"), "the last one sets one");
    // The first side quest's clock.
    engine.counters()[0] = 292;
    machine.step.stage = "dngq1b2e";
    check(machine.see().quest_seconds == 292, "the clock on the screen");
    machine.step.stage = "dngq2b1e";
    check(machine.see().quest_seconds == -1, "the second one counts down: not a run's time");
}

struct World {
    fake::Hub hub;
    std::vector<std::unique_ptr<fake::Client>> clients;
    double now = 0;

    fake::Client& add(const std::string& name, std::uint32_t id) {
        auto c = std::make_unique<fake::Client>();
        c->name = name;
        on::SessionConfig config;
        config.ticket = "t-" + name;
        config.protocol = 44;
        config.data_hash = 1;
        config.settings_hash = 2;
        config.own_name = name;
        config.replay_budget = 0.004;
        c->session = std::make_unique<on::Session>(c->engine, config);
        c->engine.take_load_snapshot();
        c->session->attach(hub.connect(id, name), now);
        c->input = [](const fake::Client& self) -> std::uint32_t {
            const auto& stage = self.engine.stage();
            return (stage == "stagis10" && self.session->tick() == 20) || (stage == "stagml11" && self.session->tick() == 100) ? fake::kExitButton : 0u;
        };
        clients.push_back(std::move(c));
        return *clients.back();
    }
    void run(double seconds) {
        constexpr double kPass = 1.0 / 240.0;
        for (const double end = now + seconds; now < end;) {
            now += kPass;
            hub.tick(now);
            for (auto& c : clients) c->frame(now, kPass);
        }
    }
    bool run_until(double limit, const std::function<bool()>& done) {
        for (const double end = now + limit; now < end;) {
            run(0.05);
            if (done()) return true;
        }
        return false;
    }
};

void members_online() {
    World world;
    world.hub.co_arrival_hold = 3.0;
    world.hub.suggested_delay = 6;
    world.hub.shape_ok = [](std::uint32_t member, w::BarrierOk& ok) {
        ok.wid = 7;
        ok.host = ok.owner = 1;
        ok.arrival = member == 1 ? w::Arrival::new_instance : w::Arrival::auto_join;
        if (member != 1) ok.story_mode = w::StoryMode::replace;
    };
    // Kim (1) and Lee (2) stand together, Sam (3) on another floor, Rin (4) in the town.
    const auto info = [&](std::uint32_t to, const char* floor) {
        constexpr auto here = std::uint8_t(w::InstanceMember::connected | w::InstanceMember::same_group);
        w::InstanceInfo i;
        i.wid = 7;
        i.host = 1;
        i.area = "death_valley";
        i.members = {{1, "dng101b1", 5, here, 0}, {2, "dng101b1", 5, here, 1}, {3, floor, 5, w::InstanceMember::connected}, {4, "stagml11", 5, w::InstanceMember::connected}};
        i.taken = 4;
        i.role = to == 1 ? w::Role::host : w::Role::guest;
        world.hub.send(to, w::Type::instance_info, w::encode(i), world.now);
    };
    auto& a = world.add("kim", 1);
    check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == on::Mode::solo; }), "Kim hosts");
    auto& b = world.add("lee", 2);
    check(world.run_until(30, [&] { return a.session->mode() == on::Mode::sealed && b.session->mode() == on::Mode::sealed; }), "Lee joined");
    world.run(0.3);

    Machine kim, lee;
    kim.join(0, u"SaveK", true);
    kim.join(1, u"SaveL", false);
    lee.join(0, u"SaveK", false);
    lee.join(1, u"SaveL", true);
    // Lee's slot is not named yet: the save's name, no id.
    auto seen = kim.see(a.session.get());
    check(seen.members[0].id == 1 && seen.members[0].name == "kim" && seen.members[0].own && seen.members[0].here, "the own account's name");
    check(seen.members[1].present && seen.members[1].here && !seen.members[1].own && seen.members[1].id == 0 && seen.members[1].name == "SaveL",
          "a member nobody named yet");
    // The instance's list of before the arrival still has Lee on another floor: not a third player.
    w::InstanceInfo before;
    before.wid = 7;
    before.host = 1;
    before.area = "death_valley";
    before.members = {{1, "dng101b1", 5, std::uint8_t(w::InstanceMember::connected | w::InstanceMember::same_group), 0},
                      {2, "dng101b2", 5, w::InstanceMember::connected}};
    before.taken = 2;
    before.role = w::Role::host;
    world.hub.send(1, w::Type::instance_info, w::encode(before), world.now);
    world.run(0.3);
    seen = kim.see(a.session.get());
    check(a.session->instance() && a.session->instance()->members.size() == 2 && seen.members[1].present && seen.members[1].id == 0, "still without a name");
    check(!seen.members[2].present && !seen.members[3].present, "a member who has just arrived is one player, not two");
    info(1, "dng101b2");
    info(2, "dng101b2");
    for (const std::uint32_t to : {1u, 2u}) world.hub.send(to, w::Type::member_info, w::encode(w::MemberInfo{3, "sam", 5, w::MemberInfo::own_instance}), world.now);
    world.run(0.3);
    seen = kim.see(a.session.get());
    check(seen.members[1].id == 2 && seen.members[1].name == "lee" && seen.members[1].here, "the name of the tag");
    check(seen.members[2].present && seen.members[2].id == 3 && seen.members[2].name == "sam" && !seen.members[2].here && !seen.members[2].own,
          "on another floor of the dungeon: there, not here");
    check(!seen.members[3].present, "in the town: no part of the run");
    check(!seen.late && seen.story == kim.see(a.session.get()).story && seen.story != 0, "the host was there from the first tick");
    const auto guest = lee.see(b.session.get());
    check(guest.members[1].own && guest.members[1].id == 2 && guest.members[1].name == "lee" && guest.members[0].name == "kim" && !guest.members[0].own,
          "the guest's own slot is its own");
    check(guest.late && guest.story == seen.story, "the guest came late, into the host's story");
    // Sam goes into another dungeon.
    info(1, "dng102b1");
    world.run(0.3);
    check(!kim.see(a.session.get()).members[2].present, "another dungeon is another run");
    // A player the engine still has, whose member left the session's slots, is nobody.
    kim.join(3, u"SaveX", false);
    check(!kim.see(a.session.get()).members[3].present, "a slot without a member");
}

// The step that asks for the next stage: its events count (the second and the
// fifth side quest are done in it), though the session is parked already when
// the host looks. An observer's steps never count, its last one neither.
void last_step_counts() {
    using Kind = dw4::engine::PortEvent::Kind;
    struct Queue final : achievements_queue {
        std::uint64_t submit(on::HttpRequest) override { return ++sent; }
        std::optional<std::pair<std::uint64_t, on::HttpResponse>> poll() override { return std::nullopt; }
        std::uint64_t sent = 0;
    };
    World world;
    world.hub.co_arrival_hold = 0.2;
    OnlineAchievements online(std::make_unique<Queue>(), {});
    auto& a = world.add("kim", 1);
    int leaving = 0, parked = 0;
    a.stepped = [&](fake::Client& c) {
        if (c.engine.stage() != "stag0101" || !c.engine.pending_stage() || leaving) return;
        ++leaving;
        parked += c.session->mode() == on::Mode::parked ? 1 : 0;
        if (!c.session->own_step()) return;
        Machine kim;
        kim.join(0, u"Kim", true);
        kim.step.stage = "dngq2b1e";
        const std::vector<dw4::engine::PortEvent> events{{Kind::quest_done, -1, 2, 0, {}}};
        (void)online.observe(kim.step, events, AchievementGate::open, false, 1'766'000'000, world.now);
    };
    check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == on::Mode::solo; }), "Kim plays alone");
    const auto visits = a.session->visits();
    a.input = [](const fake::Client& self) -> std::uint32_t { return self.engine.stage() == "stag0101" && self.session->tick() == 200 ? fake::kExitButton : 0u; };
    check(world.run_until(20, [&] { return a.engine.stage() == "stag0102" && a.session->mode() == on::Mode::solo; }), "Kim leaves for the next stage");
    check(leaving == 1 && parked == 1, "the session is parked right after that step");
    check(online.tracker().profile().stat("quest_mask") == 2, "the quest of the last step is the account's");
    check(a.session->visits() == visits + 1, "the next stage is another visit");

    // Lee joins: from the own load to the JOIN nothing it sees is its own play.
    auto& b = world.add("lee", 2);
    int seen = 0, own = 0;
    b.stepped = [&](fake::Client& c) {
        if (c.session->mode() != on::Mode::observing) return;
        ++seen;
        own += c.session->own_step() ? 1 : 0;
    };
    a.input = nullptr;
    b.input = [](const fake::Client& self) -> std::uint32_t {
        const auto& stage = self.engine.stage();
        return (stage == "stagis10" && self.session->tick() == 20) || (stage == "stagml11" && self.session->tick() == 100) || (stage == "stag0101" && self.session->tick() == 200)
                   ? fake::kExitButton : 0u;
    };
    check(world.run_until(40, [&] { return b.session->mode() == on::Mode::sealed && b.engine.stage() == a.engine.stage(); }), "Lee joined");
    check(seen > 0 && own == 0, "an observer's steps are nobody's here (" + std::to_string(own) + " of " + std::to_string(seen) + ")");
}

// A guest's way from an own stage into a running one: a visit has one story
// from its first step to its last (the server's answer names the next one's
// while the old stage still stands), and the joined one is late from the first.
void story_of_a_visit() {
    World world;
    world.hub.co_arrival_hold = 0.2;
    world.hub.shape_ok = [](std::uint32_t member, w::BarrierOk& ok) {
        const bool joins = member == 1 || ok.decision == w::Decision::join;
        ok.wid = joins ? 7 : 8;
        ok.host = ok.owner = joins ? 1 : member;
    };
    auto& a = world.add("kim", 1);
    check(world.run_until(20, [&] { return a.engine.stage() == "stag0101" && a.session->mode() == on::Mode::solo; }), "Kim plays alone");
    auto& b = world.add("lee", 2);
    Machine lee;
    lee.join(1, u"Lee", true);
    std::map<std::uint64_t, std::set<std::uint64_t>> stories;
    std::map<std::uint64_t, bool> late;
    b.stepped = [&](fake::Client& c) {
        if (!c.session->own_step()) return;
        lee.step.stage_serial = c.session->visits();
        const auto step = lee.see(c.session.get());
        late.try_emplace(step.visit, step.late);
        if (step.story) stories[step.visit].insert(step.story);
    };
    check(world.run_until(40, [&] { return b.session->mode() == on::Mode::sealed && b.engine.stage() == a.engine.stage(); }), "Lee joined");
    world.run(0.3);
    const auto joined = b.session->visits();
    for (const auto& [visit, owners] : stories) check(owners.size() == 1, "visit " + std::to_string(visit) + " of " + std::to_string(joined) + " has one story");
    const auto owner = [&](std::uint64_t visit) { return stories.contains(visit) ? *stories.at(visit).begin() >> 8 : 0; };
    check(late.at(joined) && owner(joined) == 1 && owner(joined - 1) == 2,
          "late from the first own step, in the host's story; the stage before was the own story's");
}

// A resync brings another engine into the same visit and replays it without
// events: the run goes on with its whole time, and the others get a dash.
void resync_in_a_run() {
    using Kind = dw4::engine::PortEvent::Kind;
    World world;
    world.hub.co_arrival_hold = 3.0;
    world.hub.suggested_delay = 6;
    auto& a = world.add("kim", 1);
    auto& b = world.add("lee", 2);
    check(world.run_until(40, [&] { return a.session->mode() == on::Mode::sealed && b.session->mode() == on::Mode::sealed; }), "both in one stage");
    Machine kim;
    kim.join(0, u"Kim", true);
    kim.join(1, u"Lee", false);
    RunTracker tracker;
    std::optional<RunResult> result;
    std::vector<dw4::engine::PortEvent> events;
    std::uint64_t first = 0, last = 0;
    std::set<std::uint64_t> visits;
    a.stepped = [&](fake::Client& c) {
        if (!c.session->own_step() || result) return;
        kim.step.stage_serial = c.session->visits();
        auto step = kim.see(c.session.get());
        step.tick = c.engine.frame_;
        visits.insert(step.visit);
        if (!first) first = step.tick;
        last = step.tick;
        result = tracker.observe(step, std::exchange(events, {}));
    };
    const auto hit = [](int slot, int hp, const char* model = "e_goburi", bool fell = false) {
        dw4::engine::PortEvent e{Kind::damage_dealt, slot, hp, hp, model};
        e.last = fell;
        return e;
    };
    events = {hit(0, 10), hit(1, 20)};
    world.run(2);
    check(events.empty() && !result, "the run began");
    const auto restores = a.engine.restores;
    const auto before = last;
    world.hub.resync(1, world.now);
    check(world.run_until(10, [&] { return a.engine.restores > restores && a.session->mode() == on::Mode::sealed && last > before; }), "Kim is back in sync");
    check(visits.size() == 1, "the same visit");
    events = {hit(0, 5, "e_blosso", true), {Kind::boss_defeated, -1, 0, 0, "blosso"}};
    check(world.run_until(2, [&] { return result.has_value(); }), "the boss fell");
    check(result->rows.size() == 2 && result->rows[0].counted && result->rows[0].damage == 15, "the own numbers are whole");
    check(!result->rows[1].counted && result->rows[1].damage == 0, "what Lee did meanwhile nobody saw here: a dash");
    check(result->milliseconds == std::int64_t(last - first + 1) * 1001 / 60, "the time goes on through the resync");
}

// Everybody's own row at the end of a run (RUN_TOTALS): Kim hosts from the
// start, Lee and Sam join later, and Sam has an older game that tells nothing.
void rows_of_the_others() {
    using Kind = dw4::engine::PortEvent::Kind;
    World world;
    world.hub.suggested_delay = 6;
    world.hub.no_run_totals = {3};
    world.hub.shape_ok = [](std::uint32_t member, w::BarrierOk& ok) {
        ok.wid = 7;
        ok.host = ok.owner = 1;
        ok.arrival = member == 1 ? w::Arrival::new_instance : w::Arrival::auto_join;
        if (member != 1) ok.story_mode = w::StoryMode::replace;
    };
    struct Player {
        fake::Client* client = nullptr;
        Machine machine;
        RunTracker tracker;
        RunTotalsLink link;
        std::vector<dw4::engine::PortEvent> events;
        std::optional<RunResult> result, told;
        bool old_game = false;
        void step(double now) {
            if (!client->session->own_step() || client->engine.stage() != "stag0101") return;
            machine.step.stage_serial = client->session->visits();
            auto seen = machine.see(client->session.get());
            seen.tick = client->engine.frame_;
            auto ended = tracker.observe(seen, std::exchange(events, {}));
            if (ended) result = ended;
            if (old_game) return;
            if (auto rows = link.step(*client->session, ended ? &*ended : nullptr, now)) told = rows, (void)tracker.update(*rows);
        }
    };
    Player kim, lee, sam;
    sam.old_game = true;
    const auto play = [&](Player& player, const char* name, std::uint32_t id) {
        player.client = &world.add(name, id);
        player.client->stepped = [&player, &world](fake::Client&) { player.step(world.now); };
        for (int slot = 0; slot < 3; ++slot) player.machine.join(slot, u"Save", slot + 1 == int(id));
    };
    const auto hit = [](int slot, int hp, const char* model = "e_goburi", bool fell = false) {
        dw4::engine::PortEvent e{Kind::damage_dealt, slot, hp, hp, model};
        e.last = fell;
        return e;
    };
    play(kim, "kim", 1);
    check(world.run_until(20, [&] { return kim.client->engine.stage() == "stag0101" && kim.client->session->mode() == on::Mode::solo; }), "Kim hosts");
    kim.events = {hit(0, 100)};
    world.run(1);
    play(lee, "lee", 2);
    check(world.run_until(30, [&] { return lee.client->session->mode() == on::Mode::sealed; }), "Lee joined");
    play(sam, "sam", 3);
    check(world.run_until(30, [&] { return sam.client->session->mode() == on::Mode::sealed; }), "Sam joined");
    // The instance's list names the slots.
    for (const std::uint32_t to : {1u, 2u, 3u}) {
        constexpr auto here = std::uint8_t(w::InstanceMember::connected | w::InstanceMember::same_group);
        w::InstanceInfo i;
        i.wid = 7;
        i.host = 1;
        i.area = "death_valley";
        i.members = {{1, "dng101b1", 5, here, 0}, {2, "dng101b1", 5, here, 1}, {3, "dng101b1", 5, here, 2}};
        i.taken = 3;
        i.role = to == 1 ? w::Role::host : w::Role::guest;
        world.hub.send(to, w::Type::instance_info, w::encode(i), world.now);
    }
    world.run(0.5);
    // Everybody sees the same blows; the last one is Lee's.
    const std::vector<dw4::engine::PortEvent> blows{hit(0, 10), hit(1, 20), hit(2, 30), hit(1, 7, "e_blosso", true), {Kind::boss_defeated, -1, 0, 0, "blosso"}};
    kim.events = lee.events = sam.events = blows;
    check(world.run_until(5, [&] { return kim.result && lee.result && sam.result && kim.told && lee.told; }), "the boss fell, the rows came");
    world.run(1);
    check(world.hub.run_totals.size() == 2 && !sam.told, "each new game told its row once, the old one none");
    const auto& mine = *kim.told;
    check(!kim.result->rows[1].counted && !kim.result->rows[2].counted, "alone Kim's game knows only its own row");
    check(mine.rows.size() == 3 && mine.rows[0].damage == 110 && !joined_later(mine, mine.rows[0]), "Kim's own row is untouched");
    check(mine.rows[1].counted && mine.rows[1].damage == 27 && mine.rows[1].defeated == 1 && mine.rows[1].best_hit == 20 && joined_later(mine, mine.rows[1]),
          "Lee's row from Lee's game, joined later");
    check(!mine.rows[2].counted && mine.rows[2].damage == 0, "Sam's stays a dash");
    check(mine.milliseconds == kim.result->milliseconds && mine.start == RunStart::from_start, "the longest clock is Kim's own");
    const auto& theirs = *lee.told;
    check(lee.result->start == RunStart::since_joined && lee.result->milliseconds < kim.result->milliseconds, "alone Lee's game knows the time since the join");
    check(theirs.milliseconds == mine.milliseconds && theirs.start == RunStart::from_start && !theirs.ranked, "told, it is the whole run's, and no best time");
    check(theirs.rows.size() == 3, "three rows");
    for (std::size_t i = 0; i < 3; ++i)
        check(theirs.rows[i].counted == mine.rows[i].counted && theirs.rows[i].damage == mine.rows[i].damage && theirs.rows[i].defeated == mine.rows[i].defeated &&
                  theirs.rows[i].best_hit == mine.rows[i].best_hit && joined_later(theirs, theirs.rows[i]) == joined_later(mine, mine.rows[i]),
              "both tables are the same, row " + std::to_string(i + 1));
    check(kim.tracker.results().front().rows == mine.rows, "the list has it too");

    // Broken or stale ones change nothing.
    kim.told.reset();
    const auto stale = [&](const std::string& what, const auto& change) {
        w::RunTotalsOf row{2, 1, world.hub.run_totals.back().second};
        row.row.inst = kim.client->session->inst();
        row.row.visit = std::uint32_t(kim.client->session->visit());
        change(row);
        world.hub.send(1, w::Type::run_totals_of, w::encode(row), world.now);
        world.run(0.2);
        check(!kim.told && kim.client->session->mode() == on::Mode::sealed, what);
    };
    stale("another instance's", [](w::RunTotalsOf& m) { ++m.row.inst; });
    stale("another visit's", [](w::RunTotalsOf& m) { ++m.row.visit; });
    stale("the own row", [](w::RunTotalsOf& m) { m.member = 1, m.slot = 0; });
    stale("another dungeon's", [](w::RunTotalsOf& m) { m.row.dungeon = "dng105"; });
    stale("nobody's", [](w::RunTotalsOf& m) { m.member = 9, m.slot = 3; });
}

// A row that comes before the own result waits for it, for a while; numbers above the wire's are cut.
void rows_that_wait() {
    RunResult result;
    result.dungeon = "dng101";
    result.milliseconds = 60'000;
    result.rows = {{"Kim", 0, true, true, 5, 1, 5, 1}, {"Lee", 1, false, false, 0, 0, 0, 2}};
    const RunTotals row{2, "dng101", 3600, true, 2, 9, 2, 4};
    RunTotalsLink early;
    check(!early.take({row}, nullptr, 100) && !early.take({}, nullptr, 110), "no result yet");
    const auto taken = early.take({}, &result, 120);
    check(taken && taken->rows[1].counted && taken->rows[1].damage == 9 && !early.take({}, nullptr, 121), "with the result, once");
    RunTotalsLink forgotten;
    check(!forgotten.take({row}, nullptr, 100) && !forgotten.take({}, &result, 131), "a row nobody waited for goes");
    check(!forgotten.take({row}, nullptr, 162) && forgotten.take({row}, &result, 163).has_value(), "and so does an old result");
    RunTotals huge{2, "dng101", 1ll << 40, false, 9, 1ll << 33, -4, 1ll << 32};
    const auto wire = run_totals_wire(huge);
    check(wire.ticks == 0xFFFFFFFFu && wire.damage == 0xFFFFFFFFu && wire.defeated == 0 && wire.best_hit == 0xFFFFFFFFu && wire.players == 4 && wire.flags == 0,
          "cut to the wire's numbers");
    check(run_totals_of_wire({2, 1, run_totals_wire(row)}) == row, "there and back");
}

} // namespace

// What administrators did for anybody in the stage; a refused one helped nobody.
void staff() {
    using namespace dw4::engine;
    Machine machine;
    machine.join(0, u"Kim", true);
    check(machine.see().staff_ops.empty(), "nothing done");
    OnlineRules rules;
    const auto done = [](std::uint32_t id, StaffOpKind kind, StaffResult result) { return StaffDone{id, std::uint8_t(kind), std::uint8_t(result), 0, 0}; };
    rules.staff.done[0] = {done(7, StaffOpKind::heal, StaffResult::applied), done(8, StaffOpKind::teleport, StaffResult::gone)};
    rules.staff.done[2] = {done(9, StaffOpKind::set_level, StaffResult::applied)};
    machine.engine.set_online(rules);
    check(machine.see().staff_ops == std::vector<std::uint32_t>{7, 9}, "the applied ones of every slot");
    machine.step.stage = "stagml11";
    check(machine.see().staff_ops.empty(), "asked for in the dungeons only");
}

int main() {
    try {
        offline();
        flags();
        staff();
        members_online();
        last_step_counts();
        story_of_a_visit();
        resync_in_a_run();
        rows_of_the_others();
        rows_that_wait();
        std::cout << "run_step: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "run_step: " << error.what() << '\n';
        return 1;
    }
}
