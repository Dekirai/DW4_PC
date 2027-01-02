#include "comfort_rig.hpp"
#include "../src/game/hud_challenge_clock.hpp"
#include "dw4/engine/difficulty.hpp"
#include "../src/game/timed_hud.hpp"
#include "dw4/engine/online_membership.hpp"
#include "dw4/engine/state_archive.hpp"
#include "dw4/engine/weekly_rules.hpp"
#include "dw4/save_data.hpp"

#include <array>
#include <stdexcept>

namespace {
using namespace comfort;
namespace t = dw4::engine::timed;

auto read(std::span<const std::uint8_t> bytes) {
    eng::StateArchive a(bytes);
    t::State r;
    t::archive(a, r);
    if (!a.at_end()) throw std::runtime_error("trailing bytes");
    return r;
}

bool rejected(std::span<const std::uint8_t> bytes) {
    try { (void)read(bytes); }
    catch (const std::exception&) { return true; }
    return false;
}

auto write(t::State r) {
    std::vector<std::uint8_t> bytes;
    eng::StateArchive a(bytes);
    t::archive(a, r);
    return bytes;
}

void rules() {
    t::Rules weekly{t::Kind::weekly, 1, 0, 20, 1, 42, 20261228};
    check(!t::weekly_rules(weekly).no_healing && !t::weekly_rules(weekly).one_life, "legacy weeks retain their original rules");
    weekly.week = 20270104;
    const auto healing = t::weekly_rules(weekly);
    check(healing.no_healing && !healing.one_life && healing.blocks_disk(0) && healing.blocks_disk(2) &&
          healing.blocks_disk(9) && !healing.blocks_disk(3) && !healing.blocks_disk(6) &&
          healing.blocks_tech(40) && healing.blocks_tech(49) && !healing.blocks_tech(50), "no HP healing leaves MP and cures available");
    weekly.week = 20270111;
    check(!t::weekly_rules(weekly).no_healing && t::weekly_rules(weekly).one_life, "one life rotates to ordinary routes");
    weekly.week = 20270118;
    check(!t::weekly_rules(weekly).no_healing && !t::weekly_rules(weekly).one_life, "classic rules return");
    weekly.week = 20270125;
    check(t::weekly_rules(weekly).no_healing && t::weekly_rules(weekly).one_life, "both conditions");
    weekly.week = 20270201;
    check(t::weekly_rules(weekly).no_healing && !t::weekly_rules(weekly).one_life, "monthly boundary keeps the cycle");
    t::State inactive;
    inactive.rules = weekly;
    inactive.phase = t::Phase::summary;
    check(!t::active_weekly_rules(inactive).no_healing, "weekly effects end before the summary");
    check(write({}) == std::vector<std::uint8_t>(4), "ordinary snapshot keeps the zero extension");
    check(t::milliseconds(60000) == 1001000, "NTSC clock");
    for (std::uint8_t d = 0; d < t::caps.size(); ++d) {
        const t::Rules finals{t::Kind::finals, 1, d, std::uint8_t(t::caps[d]), 4};
        check(finals.valid() && finals.first() == "stagbs01" && finals.goal("stagbs06"), "finals order");
        check(!finals.accepts("stagis20") && !finals.accepts("stagml11"), "neither credits nor lobby is an arena");
        const t::Rules all{t::Kind::finals, 2, d, std::uint8_t(t::caps[d]), 4};
        check(all.bosses() == 13 && all.visits() == 15 && all.first() == "dng101b2", "all thirteen bosses");
        for (const auto& arena : t::story) {
            check(all.accepts(arena.stage) && finals.accepts(arena.stage) == arena.mat.empty(), "course contains the right arenas");
        }
        for (int course : {1, 3, 4, 7, 8}) {
            t::Rules w{t::Kind::weekly, std::uint8_t(course), d, 50, 2, 42, 20270104, 123456, 0};
            const auto entrance = "dngq" + std::to_string(course) + "b1" + (course == 4 ? "ehvv"[d] : 'e');
            auto other = entrance;
            other[6] = '2';
            auto end = course == 3 ? entrance : other;
            if (course == 8) end = std::string("dngq8b3") + "ehvv"[d];
            check(w.first() == entrance && w.accepts(other) && w.accepts(end) && w.goal(end), "all floors and correct goal");
            check(w.one_life() == (course == 3 || course == 4), "one-life courses");
            if (course >= 7) check(w.goal_flag() == (d == 3 ? 883 : 447 + 2 * d) + course - 7, "side dungeon goal");
            check(!w.accepts("dngq5b1e") && !w.accepts("stag0101"), "no exit into another quest");
            t::State r;
            r.rules = w;
            r.phase = t::Phase::fight;
            r.ticks[0] = 123;
            const auto bytes = write(r);
            const auto restored = read(bytes);
            check(restored.rules == w && restored.total() == 123 && !restored.home, "online clock without private values");
        }
    }
    for (std::size_t n = 0; n < t::story.size(); ++n) {
        t::State s;
        s.rules = {t::Kind::finals, std::uint8_t(t::kFirstPractice + n), 3, 0, 1, 42};
        s.phase = t::Phase::fight;
        check(s.rules.valid() && s.practice() && !s.competitive() && s.rules.visits() == 1 && s.rules.bosses() == 0,
              "private single visit has neither a cap nor a ranked boss result");
        const auto first = t::story[n].stage;
        check(s.rules.first() == first && s.rules.goal(first) && s.rules.accepts(first) &&
              !s.rules.accepts(t::story[(n + 1) % t::story.size()].stage), "practice never links two arenas");
        check(read(write(s)).rules == s.rules, "practice remains a private visit across snapshots");
    }
    check(!t::Rules{t::Kind::finals, 101, 0, 0, 1}.valid(), "practice needs relay approval");
    check(!t::Rules{t::Kind::finals, 115, 3, 0, 2, 42}.valid(), "practice rejects groups");
    check(!t::Rules{t::Kind::finals, 101, 0, 26, 1, 42}.valid(), "practice rejects a ranked cap");
    check(!t::Rules{t::Kind::finals, 116, 0, 0, 1, 42}.valid(), "no sixteenth practice arena");
    check(t::Rules{t::Kind::finals, 1, 3, 125, 1}.valid(), "Ultimate Boss Rush cap");
    check(!t::Rules{t::Kind::finals, 1, 3, 90, 1}.valid(), "no Very Hard cap on Ultimate");
    check(!t::Rules{t::Kind::finals, 1, 4, 125, 1}.valid(), "no fifth difficulty");
    check(!t::Rules{t::Kind::weekly, 8, 2, 100, 1, 42, 20270104}.valid(), "weekly limit remains 99 below Ultimate");
    check(!t::Rules{t::Kind::weekly, 8, 3, 126, 1, 42, 20270104}.valid(), "weekly limit on Ultimate");
    t::State r;
    r.phase = t::Phase::fight;
    r.rules = {t::Kind::finals, 1, 1, 55, 1};
    auto& h = r.home.emplace();
    h.difficulty = 1;
    h.capsules[0].stage = "stag0201";
    h.flags[610] = 1;
    h.folder[11] = 1;
    h.counters[2] = 904;
    r.ticks[0] = 34;
    r.falls = 4;
    auto bytes = write(r);
    const auto copy = read(bytes);
    check(copy.home && copy.home->flags == h.flags && copy.home->folder == h.folder &&
          copy.home->counters == h.counters && copy.home->capsules[0].stage == h.capsules[0].stage &&
          copy.ticks == r.ticks && copy.falls == 4, "offline archive keeps the original story and the attempt");
    for (std::size_t n = 0; n < bytes.size(); ++n) check(rejected(std::span(bytes).first(n)), "truncated extension");
    bytes[4] = 2;
    check(rejected(bytes), "newer challenge version");
    bytes[4] = 1;
    bytes[7] = 255;
    check(rejected(bytes), "bogus difficulty");
    bytes[3] = 1;
    check(rejected(bytes), "oversized extension");
}

void display() {
    using namespace dw4::game;
    check(timed_delta(60001, 0) == "--", "first finish has no invented difference");
    check(timed_delta(60001, 60009) == "0:00.00", "same displayed hundredth");
    check(timed_delta(59005, 60015) == "-0:01.01" && timed_delta(60015, 59005) == "+0:01.01", "signed time differences");
    check(timed_text(60000010) == "1000:00.01", "long runs keep all minute digits");
    TimedBest best;
    best.total = 90000;
    best.bosses[3] = 5400;
    t::State r;
    r.rules = {t::Kind::finals, 1, 0, 26, 1};
    r.phase = t::Phase::fight;
    r.ticks[0] = 400;
    r.ticks[3] = r.ticks[4] = r.ticks[5] = 100;
    r.won = r.index = 5;
    auto info = timed_display(r, best);
    check(info.rows == 4 && info.done == 3 && !info.splits[3].done && info.splits[3].elapsed == 5005,
          "all three Daemon visits form a single running split");
    r.phase = t::Phase::summary;
    check(timed_display(r, best).rows == 3, "a partial Daemon fight is not a result");
    r.won = 6;
    r.cleared = true;
    const auto copy = write(r);
    info = timed_display(r, best);
    check(info.finished && info.rows == info.done && info.done == 4 && info.best == 90000 &&
          info.splits[3].best == 5400 && info.splits[3].name == "Daemon", "show pre-finish bests");
    check(copy == write(r), "the panel never modifies a run");
    r.rules = {t::Kind::weekly, 3, 0, 20, 1, 42, 20270104, 123456, 0};
    r.won = 1;
    r.index = 0;
    info = timed_display(r, best);
    check(info.rows == 0 && info.done == 0 && info.finished && info.title == "Forbidden Shrine", "weekly result has no boss table");
}

template<class F> bool wait(Rig& rig, F done, int limit = 4000) {
    for (int i = 0; i < limit; ++i) {
        if (done()) return true;
        rig.step();
    }
    return done();
}

bool fight(Rig& rig, int intermediate = 0);

void challenge_clock(Rig& rig) {
    auto& e = *rig.engine;
    const auto* numbers = e.get<eng::NumberCtrlManager>();
    auto shown = [&] {
        const auto* clock = e.get<eng::ModelCtrlManager>()->find("i_timenm0", 0);
        return clock && clock->generated && clock->node;
    };
    for (int i = 0; i < 900 && !shown(); ++i) rig.step(i % 40 < 3 ? b::a : 0u);
    if (!check(numbers && shown(), "weekly Cave scripts still start their own clock")) return;
    rig.idle(90);
    std::vector<eng::DrawItem> picture;
    eng::FrameCamera camera;
    eng::Vec4f clear;
    e.render(picture, camera, clear);
    const auto visible = [&](const char* key) {
        const auto* node = numbers->geometry_node(key, 0);
        return node && std::any_of(picture.begin(), picture.end(), [=](const auto& item) { return item.node == node; });
    };
    check(visible("timenm0") && visible("timenm1"), "weekly Cave picture has the original minutes and seconds");
    const auto before = e.net_fingerprint();
    dw4::game::hide_quest_clock(e, picture);
    check(!visible("timenm0") && !visible("timenm1") && visible("hpnm"), "only the challenge HUD shows a time, HP remains");
    check(e.net_fingerprint() == before && e.timed_run().total() > 0, "hiding the duplicate clock leaves the simulation unchanged");
}

void weekly(const std::filesystem::path& data, std::uint8_t course, std::uint8_t difficulty) {
    Rig rig(data, "timed_weekly");
    auto& e = *rig.engine;
    for (int f : {4, 67, 406, 501, 502, 610}) e.flags()[f] = 1;
    if (!check(rig.enter("stagml11", 1), "enter own lobby")) return;
    e.flags()[377] = e.flags()[385] = 1;
    e.counters()[2] = 902;
    rig.sys().bit_chips[0].stage = "stag0201";
    rig.sys().bit_chips[0].bits = 4321;
    rig.sys().flag_folder[5] = 1;
    eng::OnlineRules online;
    online.enabled = true;
    online.present = 1;
    e.set_online(online);
    t::Home home;
    const t::Rules rules{t::Kind::weekly, course, difficulty, std::uint8_t(difficulty == 3 ? 125 : 20), 1, 42,
                         course == 7 ? 20270118u : 20270104u, 123456, 0};
    if (difficulty == 3) {
        e.flags().erase(408);
        e.flags().erase(81);
        check(!t::weekly_unlocked(e, difficulty) && !e.begin_timed_run(rules, &home), "Ultimate weekly needs own Very Hard clear");
        e.flags()[81] = 1;
        check(t::weekly_unlocked(e, difficulty), "Very Hard story fallback unlocks the Ultimate weekly");
    }
    if (!check(e.begin_timed_run(rules, &home), "start a weekly challenge")) return;
    const auto context = course < 7 ? 2u * course : 0u;
    check(e.session_context_hash() == context && home.counters[2] == 902 && home.flags[385],
          "the relay sees only the week's quest before the first barrier");
    if (!check(wait(rig, [&] { return e.pending_stage().has_value(); }), "reach requested first barrier")) return;
    check(e.pending_stage() == rules.first() && e.session_context_hash() == context, "first barrier has correct route and context");
    eng::BarrierResult door;
    door.rules = online;
    const auto load = [&](std::string_view stage) {
        e.set_barrier(door);
        return wait(rig, [&] {
            return e.stage_name() == stage && !e.pending_stage() && e.timed_run().phase == t::Phase::fight;
        });
    };
    if (!check(load(rules.first()), "first floor hands back control")) return;
    if (course == 1) challenge_clock(rig);
    if ((course == 1 || course == 7) && difficulty == 0) {
        auto& p = rig.player(0);
        const auto level = p.stats.level;
        rig.sys().change_hp(e, 0, -1);
        rig.sys().change_mp(e, 0, -1);
        const auto wounded = p.hp;
        p.stats.exp = p.stats.next_exp;
        check(rig.sys().apply_level_ups(e, 0) && p.stats.level > level && p.mp == p.max_mp,
              "both weekly rules retain level gains and full MP");
        check(p.hp == (course == 1 ? wounded : p.max_hp) && rig.model() && rig.model()->hp == p.hp,
              "only the no-healing week prevents a free level-up HP refill");
    }
    if (course == 1 && difficulty == 0) {
        const auto hp = rig.player(0).hp;
        if (check(hp > 1, "the challenge starts alive")) {
            rig.sys().change_hp(e, 0, -1);
            rig.sys().change_hp(e, 0, 1);
            check(rig.player(0).hp == hp - 1, "incoming damage works and direct HP recovery stays blocked");
        }
        // Even a well-formed relay event may not grant gear in a ranked run.
        const auto initial = rig.sys().make_record(e, 0);
        e.online_staff({19, 0, std::uint8_t(eng::StaffOpKind::best_equip), -1, 0, 0, 0, 0});
        for (int i = 0; i < 120 && !e.online().staff.pending.empty(); ++i) rig.step();
        const auto done = e.take_staff_results();
        const auto current = rig.sys().make_record(e, 0);
        check(done.size() == 1 && done.front().second.id == 19 &&
                  done.front().second.result == std::uint8_t(eng::StaffResult::invalid) &&
                  current.devices == initial.devices && current.base_skill == initial.base_skill,
              "a running weekly challenge refuses best equip without changing gear or skills");
    }
    check(!e.joinable(), "late join disabled even before the boss room");
    const auto snapshot = eng::decode_snapshot(e.snapshot_bytes(eng::SnapshotForm::raw));
    check(!snapshot.timed_run.home && snapshot.timed_run.rules == rules && !snapshot.flags.contains(385),
          "no private return values in shared snapshot");
    const auto before = e.timed_run().total();
    auto next = std::string(rules.first());
    next[6] = '2';
    e.request_stage(next);
    if (!check(load(next), "second floor hands back control")) return;
    check(e.timed_run().total() > before, "the weekly clock survives the floor change");
    if (course == 3) {
        check(rig.sys().flag_folder[11] == 1, "the Shrine supplies its own quest item");
        check(rig.sys().control_item("DEVICE", "CLR", 0, "weapon", 0, 0, 0, &e) == 0,
              "the Shrine cannot consume a player's weapon");
        check(rig.sys().control_item("FLAG", "CLR", 0, "", 11, 0, 0, &e) != 0,
              "the pedestal can consume its own quest item");
        // The podium acknowledges the offering and starts the 15-minute
        // return timer. Setting the flag without the timer is an instant loss.
        e.counters()[0] = 900;
        e.flags()[121] = 1;
        e.request_stage(std::string(rules.first()));
        if (!check(load(rules.first()), "the Shrine returns to floor one")) return;
    }
    if (course == 8) {
        next = std::string("dngq8b3") + "ehvv"[difficulty];
        e.request_stage(next);
        if (!check(load(next), "the Cursed Dungeon reaches its final floor")) return;
    }
    if (course == 3) {
        rig.idle(240);
        const auto where = e.get<eng::MatCtrlManager>()->mat_centre("matz01");
        if (!check(where.has_value(), "Shrine exit mat")) return;
        if (!check(rig.model() && rig.model()->node, "Shrine runner alive")) return;
        auto& m = rig.model()->node->matrix;
        m(3, 0) = where->x;
        m(3, 1) = where->y;
        m(3, 2) = where->z;
        for (int i = 0; i < 1800 && !e.timed_run().cleared && !e.pending_stage(); ++i)
            rig.step(i % 45 < 3 ? b::a : 0u);
        if (!check(e.timed_run().cleared, "the Shrine exit script sets its goal flag")) return;
    } else if (course == 8) {
        // A separate LordKnightmon behind each door. On Hard and Very
        // Hard the first death opens the second room, not the exit.
        rig.idle(240);
        for (int n = 0; n <= eng::content_difficulty(difficulty); ++n) {
            std::string trigger;
            const auto wave = "GENE-" + std::to_string(22 + n);
            e.for_each_script([&](std::string_view name, std::string_view chunk) {
                if (name.starts_with("matg") && chunk.find(wave) != std::string_view::npos)
                    trigger = name.substr(0, name.find('.'));
            });
            const auto where = e.get<eng::MatCtrlManager>()->mat_centre(trigger);
            const auto step = std::string(e.stage_name()) + " " + wave;
            if (!check(where.has_value(), "LordKnightmon trigger in " + step)) return;
            if (!check(rig.model() && rig.model()->node, "runner alive in " + step)) return;
            auto& m = rig.model()->node->matrix;
            m(3, 0) = where->x;
            m(3, 1) = where->y;
            m(3, 2) = where->z;
            const int door_flag = n == eng::content_difficulty(difficulty) ? 0 : n ? 250 : 208;
            if (!check(fight(rig, door_flag), "Cursed Dungeon script completes " + step)) return;
            if (door_flag) {
                check(!e.timed_run().cleared, "the fight is not over at an intermediate door");
                for (int i = 0; i < 900; ++i) rig.step(i % 45 < 3 ? b::a : 0u);
            }
        }
    } else {
        // Start the stage's own boss wave and exercise its real goal script.
        // Crossing the dungeon on foot is outside this regression test.
        rig.idle(240);
        eng::Packet packet;
        packet.strings.emplace_back(course == 1 ? "GENE-06" : course == 4 ? "GENE-11" : "GENE-22");
        {
            const eng::Messenger::PortOnly scope(e.messenger());
            e.messenger().send(e, "GENERATER", std::nullopt, -1, "START", packet);
        }
        if (!check(fight(rig), "weekly boss sets its goal flag in " + std::string(e.stage_name()))) return;
    }
    check(e.session_context_hash() == (course < 7 ? context + 1 : 0) && e.timed_run().cleared, "the exact goal context stops the clock");
    e.request_stage("stagml11");
    door.decision = eng::Decision::dissolve;
    e.set_barrier(door);
    e.timed_dissolve(home);
    if (!check(wait(rig, [&] { return e.timed_run().summary(); }), "weekly DISSOLVE")) return;
    check(rig.sys().difficulty == home.difficulty && e.flag_on(385) && e.counter(2) == 902 &&
          !e.flag_on(rules.goal_flag()) && rig.sys().flag_folder[5] == 1 && !rig.sys().flag_folder.contains(11) &&
          rig.sys().bit_chips[0].bits == 4321, "return with own difficulty, quest, folder and capsule");
    if (course == 1) {
        if (!check(rig.settle(), "ready after weekly return")) return;
        auto next = rules;
        ++next.week;
        e.timed_notice(next, 0);
        e.timed_choice(t::kRetrySolo);
        check(!e.take_timed_choice().action, "a new week requires a new selection");
        e.timed_notice(rules, 0);
        e.timed_notice(rules, 1);
        e.timed_choice(t::kRetrySolo);
        check(!e.take_timed_choice().action, "an invitation cannot turn retry into a group action");
        e.timed_choice(t::kFirstChoice + 4);
        check(e.take_timed_choice().action == 3, "guest can accept the invitation");
        e.timed_notice(rules, 2);
        e.timed_choice(t::kFirstChoice + 6);
        check(!e.timed_lobby().leading && !e.take_timed_choice().action, "ready guest cannot start early");
        e.timed_notice(rules, 4);
        e.timed_choice(t::kFirstChoice + 3);
        check(e.take_timed_choice().action == 2, "leader requests the weekly party");
        e.timed_notice(rules, 2);
        e.timed_notice(next, 0);
        e.timed_choice(t::kFirstChoice + 6);
        const auto early = e.take_timed_choice();
        check(early.leading && early.action == 6 && early.id == rules.id, "only the leader can start the pending group");
        e.timed_notice(rules, 0);
        e.timed_notice(rules, 5);
        e.timed_choice(t::kRetrySolo);
        const auto request = e.take_timed_choice();
        check(request.action == 1 && request.kind == t::Kind::weekly && request.id == rules.week &&
              e.timed_run().summary() && !e.pending_stage(), "weekly retry waits for a new solo approval");
    }
}

// As in boss_counts_tests, drive the ordinary hit scripts at each enemy's
// body boxes. A clean EXP callback and the real stage departure, including
// the end of Daemon, matter here more than a human-equivalent attack input.
bool fight(Rig& rig, int intermediate) {
    auto& e = *rig.engine;
    const auto* models = e.get<eng::ModelCtrlManager>();
    for (int step = 0; step < 30000 && e.timed_run().phase == t::Phase::fight; ++step) {
        const auto* player = rig.model();
        if (player && player->node && player->control_enabled && e.pad_input_enabled()) {
            rig.player().stats.meichuritsu = rig.player().stats.tsuyosa = 100000;
            for (const auto& ram : models->rams()) {
                if (!ram->generated || !ram->node || ram->category != "ENEMY" || ram->hp <= 0 ||
                    ram->muteki != 0.0f || ram->staff_spawned) continue;
                const auto& m = ram->node->matrix;
                const int before = ram->hp;
                const auto hit = [&](float x, float y, float z) {
                    eng::Packet packet;
                    packet.ints = {10001, 0};
                    packet.vectors = {eng::Vec3f{x - 2, y - 2, z - 2}, eng::Vec3f{x + 2, y + 2, z + 2}};
                    packet.matrices.push_back(player->node->matrix);
                    packet.strings.emplace_back(player->info_name);
                    const eng::Messenger::PortOnly scope(e.messenger());
                    e.messenger().send(e, "MODELCTRL", ram->info_name, ram->index, "CHKBULLET", packet);
                };
                if (!ram->hit || ram->hit->boxes.empty()) hit(m(3, 0), m(3, 1), m(3, 2));
                else {
                    const auto boxes = ram->hit->boxes;
                    for (const auto& [lo, hi] : boxes) {
                        const float x = (lo.x + hi.x) * .5f, y = (lo.y + hi.y) * .5f, z = (lo.z + hi.z) * .5f;
                        const auto world = [&](int j) { return x * m(0, j) + y * m(1, j) + z * m(2, j) + m(3, j); };
                        hit(world(0), world(1), world(2));
                        if (before != ram->hp) break;
                    }
                }
            }
        }
        rig.step(intermediate && step % 45 < 3 ? b::a : 0u);
        if (intermediate && e.flag_on(intermediate)) return true;
    }
    return !intermediate && e.timed_run().phase == t::Phase::won;
}

// Check the native menu, stage loaders, control, rest and return home.
// The long solo run drives the hit scripts. Other runs inject EXP callbacks
// so the four-player test also checks the remaining stages on a slow host.
void stages(const std::filesystem::path& data, int players, bool all = false, int difficulty = 0) {
    Rig rig(data, "timed_finals", players);
    auto& e = *rig.engine;
    for (int f : {4, 67, 406, 501, 502, 610}) e.flags()[f] = 1;
    if (!check(rig.enter("stagml11", 1), "enter lobby")) return;
    rig.sys().difficulty = difficulty;
    if (difficulty == 3) {
        e.flags().erase(408);
        e.flags().erase(81);
        e.timed_choice(t::kFirstChoice);
        check(!e.timed_run().active(), "Ultimate Boss Rush needs the host's Very Hard clear");
        // A legacy save may have only the last boss copy. Exercise native
        // selection, arena admission and the solo retry without flag 406.
        e.flags().erase(406);
        e.flags()[players == 1 ? 81 : 408] = 1;
    }
    e.counters()[2] = 902;
    e.flags()[377] = e.flags()[385] = 1;
    rig.sys().flag_folder[11] = 1;
    rig.sys().bit_chips[0].stage = "stag0101";
    rig.sys().bit_chips[0].bits = 1234;
    const auto before = rig.sys().make_record(e, 0);
    // Player one opens the native menu for the whole couch group.
    rig.press(b::down, 60, true);
    if (!check(rig.window(), players == 1 ? "native fast travel" : "native fast travel with four local players")) return;
    for (int i = 0; i < 3; ++i) rig.press(b::right, 30);
    if (all) rig.press(b::down, 30);
    rig.press(b::a, 0);
    for (std::size_t i = 0; i < (all ? 15u : 6u); ++i) {
        if (!check(wait(rig, [&] { return e.timed_run().phase == t::Phase::fight; }), "control in arena " + std::to_string(i + 1))) return;
        const auto& r = e.timed_run();
        const auto& arena = r.rules.arena(i);
        check(r.rules.difficulty == difficulty && r.rules.cap == t::caps[difficulty] && rig.sys().difficulty == difficulty,
              "course keeps the actual difficulty and level cap");
        check(r.index == i && e.stage_name() == arena.stage && r.rules.course == (all ? 2 : 1), "correct arena");
        if (!arena.mat.empty()) check(r.placed, "entered the arena through its own mat");
        check(!e.flag_on(377) && !e.flag_on(406) && rig.sys().bit_chips[0].stage.empty(), "clean fight");
        check(rig.player().mp == rig.player().max_mp && rig.player().hp == rig.player().max_hp, "full at control");
        const auto current = rig.sys().make_record(e, 0);
        check(current.flags == before.flags && current.counters == before.counters && current.flag_folder == before.flag_folder,
              "saving during the fight uses the original story");
        const auto s = eng::decode_snapshot(e.snapshot_bytes(eng::SnapshotForm::raw));
        if (all) std::cout << "control " << arena.stage << " P" << players
                           << " tick=" << (e.frame() - s.frame - 1) << '\n';
        check(s.timed_run.home && s.timed_run.index == i && s.timed_run.rules.players == players, "arena load is replayable");
        rig.idle(5);
        e.timed_boss(999, "e_goburi");
        rig.step();
        check(r.phase == t::Phase::fight && r.ticks[i] >= 7, "an add does not finish a fight");
        if (players == 1 && all) {
            if (!check(fight(rig), "the real death script ends " + std::string(arena.stage))) return;
        } else {
            for (int n = 0; n < arena.count; ++n) {
                if (n) rig.step();
                check(r.phase == t::Phase::fight, "all members of the wave must fall");
                constexpr std::array<int, 6> very_hard{112, 211, 304, 362, 365, 368};
                if (difficulty == 3 && !all) {
                    e.timed_boss(arena.record, arena.model);
                    check(r.defeats == 0, "a Normal record cannot end an Ultimate arena");
                    e.timed_boss(very_hard.at(i), arena.model);
                } else e.timed_boss(arena.record, arena.model);
            }
            rig.step();
        }
        if (!check(r.phase == t::Phase::won && r.won == i + 1, "stop on exact boss callback")) return;
        const auto ticks = r.total();
        rig.idle(120);
        check(r.total() == ticks, "no extra time during cheer or rest");
    }
    if (!check(wait(rig, [&] { return e.timed_run().summary(); }), "automatic return")) return;
    check(e.timed_run().cleared && e.stage_name() == "stagml11", "no credits");
    if (difficulty == 3) check(!e.flag_on(406) && e.flag_on(players == 1 ? 81 : 408), "preserve the original clear flags");
    check(e.flag_on(377) && e.flag_on(385) && e.flag_on(406) == (difficulty != 3) && e.flag_on(610) && e.counter(2) == 902 &&
          rig.sys().flag_folder[11] && rig.sys().bit_chips[0].bits == 1234, "story, quest and capsule restored");
    if (players == 1) {
        if (!check(rig.settle(), "wait for lobby control before retry")) return;
        check(t::solo_retry(e) == t::kFirstChoice + (all ? 7 : 0), "retry selects the completed course");
        rig.press(b::down, 60, true);
        if (!check(rig.window() && e.timed_run().summary(), "retry asks before leaving")) return;
        rig.press(b::a, 0);
        if (!check(wait(rig, [&] { return e.timed_run().active(); }), "confirmed solo retry starts")) return;
        check(e.timed_run().rules.course == (all ? 2 : 1) && e.timed_run().rules.players == 1 &&
              e.timed_run().total() == 0 && !e.timed_run().won, "retry starts at zero with the same course");
    } else {
        e.timed_choice(t::kRetrySolo);
        check(t::solo_retry(e) < 0 && !e.timed_run().active(), "never restart a group");
    }
}
// Only the leader's engine survives the lobby. A co-arrival receives the
// arena's stage snapshot and replays the same inputs on a fresh engine.
// NETFP can agree even if the previous menu left private checkpoint values.
void menu_checkpoint(const std::filesystem::path& data) {
    Rig rig(data, "timed_menu_checkpoint");
    auto& e = *rig.engine;
    // Match the common bank order on a normal boot and a restored load.
    if (auto* sound = e.get<eng::SoundManager>()) (void)sound->missing_cues(e, {});
    for (int f : {4, 67, 406, 501, 502, 610}) e.flags()[f] = 1;
    if (!check(rig.enter("stagml11", 1), "checkpoint test lobby")) return;
    eng::BarrierResult door;
    door.rules.enabled = true;
    door.rules.present = 1;
    e.set_online(door.rules);
    e.set_split_identity(0);

    // Take the native Challenges > Boss Rush party row. Calling
    // begin_timed_run directly would skip the state that caused the mismatch.
    rig.press(b::down, 60, true);
    if (!check(rig.window(), "checkpoint leader opens fast travel")) return;
    for (std::size_t i = 0; i < eng::travel::kParts; ++i) rig.press(b::right, 30);
    rig.press(b::down, 30);
    rig.press(b::a, 0);
    if (!check(wait(rig, [&] { return !rig.window() && e.timed_lobby().action; }, 240),
               "checkpoint leader chooses a party through the menu")) return;
    const auto pick = e.take_timed_choice();
    if (!check(pick.action == 2 && pick.kind == t::Kind::finals && pick.id == 0, "the party chose The Finals")) return;

    t::Home home;
    const t::Rules rules{t::Kind::finals, 1, 0, 26, 2, 42};
    if (!check(e.begin_timed_run(rules, &home), "checkpoint party starts")) return;
    if (!check(wait(rig, [&] { return e.pending_stage().has_value(); }), "reach checkpoint barrier")) return;
    auto guest = e.carry_player(0);
    ++guest.slot.unique;
    door.co_arrivals.emplace_back(1, guest);
    door.rules.present = 3;
    e.set_barrier(door);
    rig.players = 2;
    rig.keep_prints = true;
    if (!check(wait(rig, [&] {
            return e.timed_run().phase == t::Phase::fight && e.state_safe();
        }), "first safe fight checkpoint")) return;
    if (!check(e.stage_name() == rules.first() && rig.player(1).joined, "both players reached the first arena")) return;
    const auto expected = e.save_tick_state(eng::TickForm::canonical);
    const auto snapshot = eng::decode_snapshot(e.snapshot_bytes(eng::SnapshotForm::raw));
    const auto steps = rig.log;
    const bool drawn = rig.load_drawn;
    rig.engine.reset(); // one online engine per process
    check(rig.replay_differences(snapshot, steps, drawn) == 0, "co-arrival matches the leader's fingerprints");
    if (!check(rig.engine->state_safe(), "co-arrival can checkpoint on the same tick")) return;
    check(rig.engine->save_tick_state(eng::TickForm::canonical) == expected,
          "co-arrival matches the whole checkpoint after the leader used Challenges");
}

void practice(const std::filesystem::path& data) {
    Rig rig(data, "boss_practice");
    auto& e = *rig.engine;
    for (int f : {4, 67, 501, 502, 610}) e.flags()[f] = 1;
    if (!check(rig.enter("stagml11", 1), "boss practice lobby")) return;
    e.flags()[377] = 1;
    rig.sys().difficulty = 3;
    const t::Rules rules{t::Kind::finals, 115, 3, 0, 1, 42};
    check(!e.begin_timed_run(rules), "offline UI cannot start a server practice visit");
    eng::BarrierResult door;
    door.rules.enabled = true;
    door.rules.present = 1;
    e.set_online(door.rules);
    t::Home home;
    if (!check(e.begin_timed_run(rules, &home), "server-approved Ultimate practice without story clears")) return;
    if (!check(wait(rig, [&] { return e.pending_stage().has_value(); }), "reach practice barrier")) return;
    check(e.pending_stage() == "stagbs06" && e.session_context_hash() == 0, "go directly to Daemon's third arena");
    e.set_barrier(door);
    if (!check(wait(rig, [&] { return e.timed_run().phase == t::Phase::fight; }), "practice hands back control")) return;
    e.cheats().god = false;
    e.online_staff({20, 0, std::uint8_t(eng::StaffOpKind::auto_revive), 1, 0, 0, 0, 0});
    if (!check(wait(rig, [&] { return e.online().staff.auto_revive == 1; }, 600), "enable auto revive inside practice")) return;
    rig.sys().change_hp(e, 0, -rig.player().max_hp);
    check(rig.player().hp == rig.player().max_hp && rig.model() && rig.model()->hp == rig.player().max_hp,
          "practice refills the player and model after lethal damage");
    const auto exp = rig.player().stats.exp;
    const auto before = rig.sys().make_record(e, 0);
    check(!e.joinable() && !rig.player().stats.level_cap && e.timed_run().practice(), "solo, uncapped practice");
    check(rig.sys().experience_up(e, 0, 368, 100) == 0 && exp == rig.player().stats.exp, "no practice EXP");
    check(!rig.sys().control_item("BIT", "ADD", 0, "", 100, 0, 0, &e), "no practice Bits");
    e.flags()[408] = 1;
    if (!check(fight(rig), "the real Ultimate Daemon death script ends practice")) return;
    const auto after = rig.sys().make_record(e, 0);
    check(e.timed_run().cleared && rig.player().stats.exp == exp && after.base_skill == before.base_skill &&
          after.devices == before.devices, "no practice XP, technique growth or drops after a real boss fight");
    e.request_stage("stagis20");
    check(e.pending_stage() == "stagml11", "practice never follows a story ending");
    door.decision = eng::Decision::dissolve;
    door.story_mode = eng::StoryMode::replace; // the relay's timed DISSOLVE always restores the home story
    door.story = eng::RoomStory{};
    e.set_barrier(door);
    e.timed_dissolve(home);
    if (!check(wait(rig, [&] { return e.timed_run().summary(); }), "practice returns to lobby")) return;
    check(e.online().staff.auto_revive == 0, "return to lobby clears practice auto revive");
    check(e.flag_on(377) && !e.flag_on(408) && t::solo_retry(e) < 0 && !dw4::game::timed_display(e.timed_run(), {}).finished,
          "practice leaves the original story and cannot create a scored result or retry");
}

void rescue(const std::filesystem::path& data) {
    Rig rig(data, "timed_rescue", 2);
    auto& e = *rig.engine;
    for (int f : {4, 67, 406, 501, 502, 610}) e.flags()[f] = 1;
    if (!check(rig.enter("stagml11", 1), "rescue test lobby")) return;
    eng::BarrierResult door;
    door.rules.enabled = true;
    door.rules.present = 3;
    e.set_online(door.rules);
    t::Home home;
    rig.player(1).bits = 4321;
    rig.sys().bit_chips[1].bits = 789;
    const t::Rules rules{t::Kind::finals, 1, 0, 26, 2, 42};
    if (!check(e.begin_timed_run(rules, &home), "begin a two-player run")) return;
    if (!check(wait(rig, [&] { return e.pending_stage().has_value(); }), "reach rescue barrier")) return;
    e.set_barrier(door);
    if (!check(wait(rig, [&] { return e.timed_run().phase == t::Phase::fight; }), "get control before rescue")) return;
    e.online_test_hook(1, 1, 0);
    auto* models = e.get<eng::ModelCtrlManager>();
    if (!check(wait(rig, [&] {
            const auto* capsule = models->find("g_000bcaps", 1);
            return capsule && capsule->generated && capsule->capsule_age >= 10;
        }, 600), "a fallen teammate can still be targeted by Raise")) return;
    check(e.timed_run().falls == 1 && e.timed_run().phase == t::Phase::fight && rig.player(1).bits == 4321,
          "the surviving member continues, without a death penalty");
    eng::Packet packet;
    packet.ints = {100, 25};
    packet.matrices.push_back(rig.model()->node->matrix);
    e.messenger().send(e, "MODELCTRL", "g_000bcaps", 1, "RAISE", packet);
    rig.step();
    check(rig.player(1).hp > 0 && rig.player(1).bits == 4321 && home.capsules[1].bits == 789 &&
          rig.sys().bit_chips[1].stage.empty(), "Raise brings the player back without paying an old capsule");
}

void leave(const std::filesystem::path& data, bool wipe) {
    Rig rig(data, "timed_leave");
    auto& e = *rig.engine;
    for (int f : {4, 67, 406, 501, 502, 610}) e.flags()[f] = 1;
    if (!check(rig.enter("stagml11", 1), "leave test lobby")) return;
    const t::Rules rules{t::Kind::finals, 1, 0, 26, 1, wipe ? 42u : 0u};
    rig.sys().bit_chips[0].bits = 4321;
    e.flags()[377] = 1;
    t::Home home;
    eng::BarrierResult door;
    if (wipe) {
        door.rules.enabled = true;
        door.rules.present = 1;
        e.set_online(door.rules);
    }
    if (!check(e.begin_timed_run(rules, wipe ? &home : nullptr), "begin a run to abort")) return;
    if (wipe) {
        if (!check(wait(rig, [&] { return e.pending_stage().has_value(); }), "reach the first barrier before defeat")) return;
        e.set_barrier(door);
    }
    if (!check(wait(rig, [&] { return e.timed_run().phase == t::Phase::fight; }), "get control before abort")) return;
    if (wipe) {
        e.cheats().god = false;
        e.online_test_hook(0, 1, 0);
        if (!check(wait(rig, [&] { return e.pending_stage().has_value(); }), "a wipe returns to the lobby")) return;
        check(e.pending_stage() == "stagml11" && e.timed_run().falls == 1, "one fall and no game-over detour");
        door.decision = eng::Decision::dissolve;
        e.set_barrier(door);
        e.timed_dissolve(home);
    } else {
        for (int i = 1; i < t::kLeave; ++i) rig.step(b::down);
        check(e.timed_run().phase == t::Phase::fight, "no early leave");
        rig.step(b::down);
        check(e.timed_run().phase == t::Phase::returning, "two seconds of Down ends the attempt");
    }
    if (!check(wait(rig, [&] { return e.timed_run().summary(); }), "return after abort")) return;
    check(!e.timed_run().cleared && e.flag_on(377) && e.flag_on(406) && rig.sys().bit_chips[0].bits == 4321,
          "the unsuccessful run keeps the prior story and capsule");
}
} // namespace

int main(int argc, char** argv) {
    try {
        rules();
        display();
        const auto data = comfort::test_data(argc, argv);
        if (!data.empty()) {
            practice(data);
            stages(data, 1);
            stages(data, 4);
            stages(data, 1, true);
            stages(data, 4, true);
            stages(data, 1, true, 1);
            stages(data, 1, true, 2);
            stages(data, 1, true, 3);
            stages(data, 4, false, 3);
            leave(data, false);
            leave(data, true);
            rescue(data);
            menu_checkpoint(data);
            weekly(data, 1, 0);
            weekly(data, 3, 0);
            weekly(data, 4, 0);
            weekly(data, 4, 1);
            weekly(data, 4, 2);
            weekly(data, 7, 0);
            weekly(data, 7, 1);
            weekly(data, 7, 2);
            weekly(data, 8, 0);
            weekly(data, 8, 1);
            weekly(data, 8, 2);
            for (int course : {1, 3, 4, 7, 8}) weekly(data, std::uint8_t(course), 3);
        }
    } catch (const std::exception& e) {
        comfort::check(false, e.what());
    }
    return comfort::finish("timed_run");
}
