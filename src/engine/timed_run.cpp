#include "dw4/engine/timed_run.hpp"
#include "dw4/engine/weekly_rules.hpp"

#include "dw4/engine/difficulty.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/lobby_travel.hpp"
#include "dw4/engine/online_story.hpp"
#include "dw4/host_alloc.hpp"

#include <algorithm>
#include <bit>
#include <numeric>
#include <utility>

namespace dw4::engine {
namespace timed {
namespace {
constexpr std::array<std::string_view, 3> captive1{"dngq4b1e", "dngq4b1h", "dngq4b1v"};
constexpr std::array<std::string_view, 3> captive2{"dngq4b2e", "dngq4b2h", "dngq4b2v"};
constexpr std::array<std::string_view, 3> cursed3{"dngq8b3e", "dngq8b3h", "dngq8b3v"};
} // namespace

const char* title(Kind kind, int course) {
    if (kind == Kind::finals && practice_course(course)) return "Boss practice";
    if (kind == Kind::finals) return course == 2 ? "All Story Bosses" : "The Finals";
    if (kind == Kind::weekly) {
        if (course == 1) return "Barbarian Cave";
        if (course == 3) return "Forbidden Shrine";
        if (course == 4) return "Captive Dungeon";
        if (course == 7) return "Item Road";
        if (course == 8) return "Cursed Dungeon";
    }
    return "Challenges";
}

bool ultimate_unlocked(const Engine& engine) {
    return engine.flag_on(408) || engine.flag_on(81);
}

// Older saves can have the last Very Hard boss copy without the Normal clear.
static bool rush_unlocked(const Engine& engine, int difficulty) {
    if (difficulty < 0 || difficulty >= int(caps.size())) return false;
    return is_ultimate(difficulty) ? ultimate_unlocked(engine) : engine.flag_on(406);
}

bool weekly_unlocked(const Engine& engine, int difficulty) {
    if (difficulty < 0 || difficulty >= int(caps.size())) return false;
    if (is_ultimate(difficulty)) return ultimate_unlocked(engine);
    return !difficulty || engine.flag_on(405 + difficulty);
}

bool Rules::valid() const {
    if (practice()) return difficulty < caps.size() && players == 1 && id && !cap && !enemies && !week;
    if (difficulty >= caps.size() || !players || players > 4 || !cap) return false;
    if (kind == Kind::finals) return (course == 1 || course == 2) && cap == caps[difficulty] && !enemies;
    return kind == Kind::weekly && week && id && cap <= weekly_max(difficulty) &&
           (course == 1 || course == 3 || course == 4 || course == 7 || course == 8);
}

int Rules::goal_flag() const {
    if (course < 7) return 383 + course;
    // The reused Very Hard scripts write through the same map in LuaHost.
    const int flag = 447 + 2 * content_difficulty(difficulty) + course - 7;
    return is_ultimate(difficulty) ? dw4::engine::story::ultimate_script_flag(flag) : flag;
}

std::string_view Rules::first() const {
    if (!valid()) return {};
    if (kind == Kind::finals) return arena(0).stage;
    if (course == 7) return "dngq7b1e";
    if (course == 8) return "dngq8b1e";
    return course == 1 ? "dngq1b1e" : course == 3 ? "dngq3b1e" : captive1[content_difficulty(difficulty)];
}

bool Rules::goal(std::string_view stage) const {
    if (!valid()) return false;
    if (practice()) return stage == first();
    if (kind == Kind::finals) return stage == story.back().stage;
    if (course == 7) return stage == "dngq7b2e";
    if (course == 8) return stage == cursed3[content_difficulty(difficulty)];
    return stage == (course == 1 ? "dngq1b2e" : course == 3 ? "dngq3b1e" : captive2[content_difficulty(difficulty)]);
}

bool Rules::accepts(std::string_view stage) const {
    if (!valid()) return false;
    if (kind == Kind::finals) {
        for (std::size_t n = 0; n < visits(); ++n)
            if (stage == arena(n).stage) return true;
        return false;
    }
    return stage == first() || goal(stage) || (course == 3 && stage == "dngq3b2e") ||
           (course == 8 && stage == "dngq8b2e");
}

std::uint32_t State::total() const { return std::accumulate(ticks.begin(), ticks.end(), std::uint32_t{}); }

int solo_retry(const Engine& e) {
    const auto& r = e.timed_run();
    if (!r.summary() || !r.wait || r.invalid || r.rules.practice() || r.rules.players != 1 || !r.rules.valid() ||
        e.lan_session() || e.online_shared() || e.pending_stage() || e.cheats().randomizer.active() ||
        !travel::part_of(e.stage_name()) || e.online().enabled != bool(r.rules.id)) return -1;
    const auto* sys = e.get<GameSystem>();
    if (!sys || !sys->players.front().joined ||
        std::any_of(sys->players.begin() + 1, sys->players.end(), [](const auto& p) { return p.joined; })) return -1;
    const auto& lobby = e.timed_lobby();
    if (e.online().enabled && (lobby.notice == 1 || lobby.notice == 2 || lobby.action)) return -1;
    if (r.rules.kind == Kind::weekly) {
        const auto& w = lobby.weekly;
        if (w.week != r.rules.week || w.course != r.rules.course || w.difficulty != r.rules.difficulty ||
            w.cap != r.rules.cap || w.enemies != r.rules.enemies || !weekly_unlocked(e, w.difficulty)) return -1;
        return kFirstChoice + 2;
    }
    if (sys->difficulty != r.rules.difficulty || !rush_unlocked(e, sys->difficulty)) return -1;
    return kFirstChoice + (r.rules.course == 2 ? 7 : 0);
}
} // namespace timed

void Engine::timed_clock(std::uint32_t minutes, std::uint32_t seconds) {
    DW4_ENGINE_ENTRY(write);
    timed_lobby_.week_minutes = minutes;
    timed_lobby_.offer_seconds = seconds;
}

void Engine::timed_notice(const timed::Rules& rules, std::uint8_t notice) {
    DW4_ENGINE_ENTRY(write);
    if (!notice) timed_lobby_.weekly = rules;
    else {
        if (notice != 2) timed_lobby_.leading = false;
        timed_lobby_.notice = notice;
        timed_lobby_.offer = rules;
    }
}

timed::Lobby Engine::take_timed_choice() {
    DW4_ENGINE_ENTRY(write);
    auto pick = timed_lobby_;
    timed_lobby_.action = 0;
    return pick;
}

void Engine::timed_choice(int choice) {
    DW4_ENGINE_ENTRY(write);
    // The local summary may expire or a party may arrive while the window
    // is closing. Resolve again here and only ever select a solo action.
    if (choice == timed::kRetrySolo) choice = timed::solo_retry(*this);
    if (choice < timed::kFirstChoice || choice > timed::kFirstChoice + 8 || !main_lobby() || timed_run_.active()) return;
    const auto* sys = get<GameSystem>();
    const int row = choice - timed::kFirstChoice;
    if (!sys || (row != 5 && cheats_.randomizer.active())) return;
    const bool boss = row < 2 || row >= 7;
    if (boss && !timed::rush_unlocked(*this, sys->difficulty)) return;
    if (!online_.enabled) {
        if (row != 0 && row != 7) return;
        const auto count = std::count_if(sys->players.begin(), sys->players.end(), [](const auto& p) { return p.joined; });
        begin_timed_run({timed::Kind::finals, std::uint8_t(row == 7 ? 2 : 1), std::uint8_t(sys->difficulty), std::uint8_t(timed::caps[sys->difficulty]),
                         std::uint8_t(count)});
        return;
    }
    constexpr std::array<std::uint8_t, 9> operations{1, 2, 1, 2, 3, 4, 6, 1, 2};
    auto& l = timed_lobby_;
    if ((row == 2 || row == 3) && !timed::weekly_unlocked(*this, l.weekly.difficulty)) return;
    if ((row == 4 || row == 6) && is_ultimate(l.offer.difficulty) && !timed::ultimate_unlocked(*this)) return;
    // Both the host and a ready guest receive state 2. A guest has no
    // authority to start early. An expired invitation is not a new run.
    if ((row == 4 || row == 5) != (l.notice == 1) || (row == 6) != (l.notice == 2) ||
        (row == 6 && !l.leading)) return;
    l.action = operations[row];
    if (l.action == 2) l.leading = true;
    l.kind = boss ? timed::Kind::finals : row < 4 ? timed::Kind::weekly : l.offer.kind;
    l.id = boss ? (row < 2 ? 0u : 2u) : row < 4 ? l.weekly.week : l.offer.id;
}

// The original story is never the working set of an arena. In particular,
// no guest can collect a regular quest by walking home with the week's flag.
void Engine::timed_clean() {
    auto* sys = get<GameSystem>();
    flags_.clear();
    counters_.clear();
    sys->flag_folder.clear();
    sys->bit_chips = {};
    sys->gate_stage_name.reset();
    sys->gate_stage_no = 0;
    online_.bonus = {};
    for (auto& side : personal_)
        if (side) side.emplace();
    sys->difficulty = timed_run_.rules.difficulty;
    if (timed_run_.rules.kind == timed::Kind::weekly && timed_run_.rules.course < 7) {
        const int course = timed_run_.rules.course;
        flags_[375 + course] = 1;
        if (course == 3) sys->flag_folder[11] = 1;
    }
}

bool Engine::begin_timed_run(const timed::Rules& rules, timed::Home* private_home) {
    DW4_ENGINE_ENTRY(write);
    auto* sys = get<GameSystem>();
    if (!sys || timed_run_.active() || !rules.valid() || !main_lobby() || !pending_stage_.empty() ||
        cheats_.randomizer.active() || online_.enabled != (private_home != nullptr) || online_.enabled != (rules.id != 0)) return false;
    if (!rules.practice() && is_ultimate(rules.difficulty) && !timed::ultimate_unlocked(*this)) return false;
    if (!online_.enabled && (sys->difficulty != rules.difficulty || !timed::rush_unlocked(*this, rules.difficulty))) return false;
    timed_run_ = {};
    const auto capture = [&](timed::Home& home) {
        home.flags = flags_;
        home.counters = counters_;
        home.folder = sys->flag_folder;
        home.capsules = sys->bit_chips;
        home.personal = personal_;
        home.gate = sys->gate_stage_name;
        home.point = sys->gate_stage_no;
        home.difficulty = sys->difficulty;
    };
    if (private_home) {
        DW4_HOST_HEAP_SCOPE();
        capture(*private_home);
    } else capture(timed_run_.home.emplace());
    timed_run_.rules = rules;
    timed_run_.phase = timed::Phase::departing;
    timed_clean();
    set_pad_input_enabled(false);
    lobby_depart(std::string(rules.first()), 0);
    return true;
}

void Engine::timed_dissolve(const timed::Home& private_home) {
    DW4_ENGINE_ENTRY(write);
    // Transfer only after DISSOLVE on this machine. A checkpoint received
    // while playing can never provide or replace the member's original story.
    timed_run_.home = private_home;
    // A server-side cancellation can dissolve a group at a barrier that
    // originally led to another fight. Never let a private Home reach it.
    timed_run_.phase = timed::Phase::returning;
    if (!pending_stage_.empty() && pending_stage_ != "stagml11") request_stage("stagml11");
}

void Engine::timed_stage() {
    auto& run = timed_run_;
    if (!run.active()) {
        if (run.summary()) run = {};
        return;
    }
    auto* sys = get<GameSystem>();
    if (!sys) return;
    if (run.rules.accepts(pending_stage_)) {
        // Even when the next floor happens to start during an event.
        online_.bonus = {};
        const bool start = run.phase == timed::Phase::departing;
        if (start || run.finals()) {
            timed_clean();
            if (start && !run.won && run.rules.seed) fight::generator().seed(run.rules.seed);
        }
        run.index = run.finals() ? std::min<std::uint8_t>(run.won, std::uint8_t(run.rules.visits() - 1)) : 0;
        if (run.finals()) {
            const auto& arena = run.rules.arena(run.index);
            if (arena.start_flag) flags_[arena.start_flag] = 1;
        }
        run.phase = timed::Phase::intro;
        run.leave = {};
        run.fallen = 0;
        run.placed = false;
        run.defeats = 0;
        run.wait = 0;
        return;
    }

    // Restore after the member has become slot 0 again, before the loader
    // takes its snapshot. Retain the actual character, EXP and spent disks.
    if (run.home) {
        auto& home = *run.home;
        flags_ = std::move(home.flags);
        counters_ = std::move(home.counters);
        sys->flag_folder = std::move(home.folder);
        sys->bit_chips = std::move(home.capsules);
        personal_ = std::move(home.personal);
        sys->gate_stage_name = std::move(home.gate);
        sys->gate_stage_no = home.point;
        sys->difficulty = home.difficulty;
    }
    run.home.reset();
    run.phase = timed::Phase::summary;
    run.wait = 600;
    run.leave = {};
}

void Engine::timed_boss(int record, std::string_view model) {
    DW4_ENGINE_ENTRY(write);
    auto& run = timed_run_;
    if (!run.finals() || run.phase != timed::Phase::fight) return;
    const auto& arena = run.rules.arena(run.index);
    // The six final arenas store the Normal enemy record. The first
    // three bosses have three rows per grade, Daemon has one per phase
    // and grade. Helpers in the same room also award EXP.
    const int grade = content_difficulty(run.rules.difficulty);
    const int expected = arena.record + grade * (arena.record < 360 ? 3 : 1);
    if ((arena.record ? expected == record : arena.model == model) && run.defeats < arena.count) ++run.defeats;
}

void Engine::timed_step(const std::array<PadSample, 4>& samples) {
    auto& r = timed_run_;
    if (r.summary()) {
        if (stage_active_ && pad_input_enabled_ && r.wait && --r.wait == 0) r = {};
        return;
    }
    if (!r.active() || r.phase == timed::Phase::departing || r.phase == timed::Phase::returning || !stage_active_) return;
    const auto* sys = get<GameSystem>();
    const auto* models = get<ModelCtrlManager>();
    if (!sys || !models) return;

    const auto* windows = get<SubWindowManager>();
    std::uint8_t fallen = 0;
    bool alive = false, control = false;
    for (int i = 0; i < 4; ++i) {
        const auto& player = sys->players[i];
        if (!player.joined) continue;
        if (player.hp <= 0) fallen |= std::uint8_t(1u << i);
        else alive = true;
        const auto* ram = models->player(i);
        control |= ram && ram->generated && ram->control_enabled && pad_input_enabled_;
        if (samples[i].buttons == pad_button::down && pad_input_enabled_ && (!ram || !ram->panel_open) &&
            !(windows && (windows->shared_window_open() || windows->own_window_open(i)))) {
            if (r.leave[i] <= timed::kLeave) ++r.leave[i];
        } else r.leave[i] = 0;
    }
    const auto depart = [&](bool home) {
        if (home) r.phase = timed::Phase::returning;
        set_pad_input_enabled(false);
        lobby_depart(home ? "stagML11" : std::string(r.rules.arena(r.won).stage), home ? 1 : 0);
    };
    if (!online_.enabled && r.leave.front() == timed::kLeave && pending_stage_.empty()) {
        depart(true);
        return;
    }
    if (r.phase == timed::Phase::intro && control) {
        if (r.finals() && !r.rules.arena(r.index).mat.empty()) {
            const auto& arena = r.rules.arena(r.index);
            // Put everyone on the real trigger once the arrival has handed
            // back control. The original script owns the door and cutscene.
            if (!r.placed) {
                const auto* mats = get<MatCtrlManager>();
                const auto where = mats ? mats->mat_centre(arena.mat) : std::nullopt;
                if (!where) {
                    r.invalid = true;
                    depart(true);
                    return;
                }
                for (int i = 0; i < 4; ++i) {
                    const auto* ram = models->player(i);
                    if (sys->players[i].joined && (!ram || !ram->generated || !ram->node)) return;
                }
                for (int i = 0; i < 4; ++i) {
                    if (!sys->players[i].joined) continue;
                    const auto* ram = models->player(i);
                    auto m = ram->node->matrix;
                    m(3, 0) = where->x;
                    m(3, 1) = where->y;
                    m(3, 2) = where->z;
                    Packet p;
                    p.matrices.push_back(m);
                    messenger().send(*this, "PLAYER", ram->info_name, i, "SETMATRIX", p);
                }
                r.placed = true;
                return;
            }
            if (std::none_of(models->rams().begin(), models->rams().end(), [&](const auto& ram) {
                    return ram->generated && !ram->staff_spawned && ram->info_name == arena.model;
                })) return;
        }
        r.phase = timed::Phase::fight;
        r.fallen = fallen;
    }
    if (r.phase == timed::Phase::fight) {
        const auto deaths = std::popcount(unsigned(fallen & ~r.fallen));
        r.falls = std::uint16_t(std::min<int>(65535, r.falls + deaths));
        r.fallen = fallen;
        if (r.ticks[r.index] < 60u * 60u * 24u * 60u) ++r.ticks[r.index];
        else r.invalid = true;
        if (!alive || (fallen && timed::weekly_rules(r.rules).one_life)) {
            if (pending_stage_.empty()) depart(true);
            else r.phase = timed::Phase::returning;
            return;
        }
        if (r.finals() ? r.defeats >= r.rules.arena(r.index).count : r.rules.goal(stage_name_) && flag_on(r.rules.goal_flag())) {
            r.phase = timed::Phase::won;
            ++r.won;
            r.cleared = r.won == r.rules.visits();
        }
        return;
    }
    if (!pending_stage_.empty()) return;
    if (r.phase == timed::Phase::won) {
        // Wait for the cheer and return of control. Daemon's last act and
        // the Shrine can also leave by script, handled by request_stage.
        if (++r.wait < 60 || (!control && r.wait < 2100)) return;
        if (r.cleared) depart(true);
        else {
            r.phase = timed::Phase::rest;
            r.wait = timed::kRest;
        }
    } else if (r.phase == timed::Phase::rest && r.wait && --r.wait == 0) {
        depart(false);
        r.phase = timed::Phase::departing;
    }
}
} // namespace dw4::engine
