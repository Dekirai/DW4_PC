// dw4_weekly_seed_tests DATA [COURSE [ENEMY_SEED [DIFFICULTY]]]
// The default run checks only approved seeds. Test Captive Dungeon explicitly
// with DATA 4 <seed> or use DATA 4 0 as the unshuffled control for the same bot.
// The test runs a weekly visit offline, without a randomizer save.
// The bot starts the floor's generators, hits the live enemies with the
// game's hit scripts, then exercises the boss or exit and its goal script.
// It requests each floor directly. It does not test walking every corridor.
#include "comfort_rig.hpp"
#include "dw4/engine/difficulty.hpp"
#include "dw4/engine/online_membership.hpp"
#include "dw4/engine/randomizer.hpp"

#include <charconv>
#include <stdexcept>

namespace {
using namespace comfort;
namespace t = dw4::engine::timed;
namespace rnd = dw4::engine::randomizer;

struct Trial {
    std::uint8_t course;
    std::uint32_t seed;
    const char* goal;
    const char* boss;
    std::array<std::uint64_t, 3> mixes{}; // Normal, Hard, Very Hard
};

// Pin the observed model order, including the floor and the original family.
// A change of generator, enemy pool or draw needs a new check on all four
// difficulties before updating the planner's data/online/timed_runs.json.
constexpr std::array<std::uint64_t, 3> same(std::uint64_t mix) { return {mix, mix, mix}; }
constexpr Trial trials[]{
    {1, 60101, "GENE-06", "e_mammos", same(11350509672314134627ull)},
    {3, 60301, "", "", same(681714332405988648ull)},
    {4, 0, "GENE-11", "e_anomalo"}, // No approved seed. Check the last room on foot first.
    {7, 60701, "GENE-22", "e_tonogeko", same(2310800545107699039ull)},
    {8, 60801, "GENE-22", "e_ldknight", {7512156561202566026ull, 672116442204055766ull, 18008499991261953909ull}},
};

void require(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}

void start(eng::Engine& e, const std::string& name) {
    eng::Packet packet;
    packet.strings.emplace_back(name);
    const eng::Messenger::PortOnly scope(e.messenger());
    e.messenger().send(e, "GENERATER", std::nullopt, -1, "START", packet);
}

void stand(Rig& rig, const eng::Vec3f& at) {
    require(rig.model() && rig.model()->node, "missing runner");
    auto& m = rig.model()->node->matrix;
    m(3, 0) = at.x;
    m(3, 1) = at.y;
    m(3, 2) = at.z;
}

// Distant rooms sleep while the player stands at the floor entrance.
// Approach on a real piece of floor, as in GeneraterManager::sweep_stand.
void approach(Rig& rig, const eng::ModelCtrlManager::ModelRam& target) {
    if (!target.node || !rig.model() || !rig.model()->node) return;
    const auto& m = target.node->matrix;
    const auto& p = rig.model()->node->matrix;
    if (std::abs(p(3, 0) - m(3, 0)) < 45 && std::abs(p(3, 2) - m(3, 2)) < 45 &&
        std::abs(p(3, 1) - m(3, 1)) < 12) return;
    const auto& world = rig.engine->get<eng::HitLandManager>()->world();
    constexpr float offsets[][2] = {{0, 24}, {24, 0}, {-24, 0}, {0, -24}, {0, 0},
                                    {0, 64}, {64, 0}, {-64, 0}, {0, -64}};
    const auto mats = rig.engine->get<eng::MatCtrlManager>()->mat_boxes();
    for (const auto& [dx, dz] : offsets) {
        const auto land = world.check_land({m(3, 0) + dx, m(3, 1) + 6, m(3, 2) + dz}, 2, 2, 20);
        if (!land.found) continue;
        const auto& at = land.position;
        const bool hazard = std::any_of(mats.begin(), mats.end(), [&](const auto& mat) {
            if (at.x < mat.min.x - 3 || at.x > mat.max.x + 3 || at.z < mat.min.z - 3 || at.z > mat.max.z + 3 ||
                at.y < mat.min.y - 5 || at.y > mat.max.y + 10) return false;
            const auto script = mat.name + ".lua";
            return rig.engine->script_mentions(script, "ADDHP") || rig.engine->script_mentions(script, "QuickSand") ||
                   rig.engine->script_mentions(script, "QUICKSAND");
        });
        if (!hazard) return stand(rig, {m(3, 0) + dx, at.y, m(3, 2) + dz});
    }
}

// As in timed_run_tests, use a small shot inside each transformed body box.
// No forced despawns, generator resets, death messages or boss flags.
void shoot(Rig& rig, const eng::ModelCtrlManager::ModelRam& target) {
    auto& e = *rig.engine;
    const auto* player = rig.model();
    if (!player || !player->node || !player->control_enabled || !e.pad_input_enabled() ||
        !target.generated || !target.node || target.hp <= 0 || target.muteki != 0.0f) return;
    rig.player().stats.meichuritsu = rig.player().stats.tsuyosa = 100000;
    const auto& m = target.node->matrix;
    const auto hit = [&](float x, float y, float z) {
        eng::Packet packet;
        packet.ints = {10001, 0};
        packet.vectors = {eng::Vec3f{x - 2, y - 2, z - 2}, eng::Vec3f{x + 2, y + 2, z + 2}};
        packet.matrices.push_back(player->node->matrix);
        packet.strings.emplace_back(player->info_name);
        const eng::Messenger::PortOnly scope(e.messenger());
        e.messenger().send(e, "MODELCTRL", target.info_name, target.index, "CHKBULLET", packet);
    };
    if (!target.hit || target.hit->boxes.empty()) return hit(m(3, 0), m(3, 1), m(3, 2));
    const auto boxes = target.hit->boxes;
    const int before = target.hp;
    for (const auto& [lo, hi] : boxes) {
        const float x = (lo.x + hi.x) * .5f, y = (lo.y + hi.y) * .5f, z = (lo.z + hi.z) * .5f;
        const auto world = [&](int j) { return x * m(0, j) + y * m(1, j) + z * m(2, j) + m(3, j); };
        hit(world(0), world(1), world(2));
        if (target.hp != before) break;
    }
}

struct Probe {
    Rig rig;
    eng::Engine& e;
    const Trial trial;
    const t::Rules rules;
    eng::BarrierResult door;
    int total{}, changed{}, bosses{};
    std::uint64_t mix{};

    Probe(const std::filesystem::path& data, Trial test, std::uint8_t difficulty)
        : rig(data, ("weekly_seed_" + std::to_string(test.course) + "_" + std::to_string(test.seed) +
                     "_" + std::to_string(difficulty)).c_str()),
          e(*rig.engine), trial(test),
          rules{t::Kind::weekly, test.course, difficulty, std::uint8_t(difficulty == 3 ? 125 : 20), 1, 42, 20270104, 123456, test.seed} {}

    template<class F> void wait(F done, const std::string& what) {
        for (int step = 0; step < 4000 && !done(); ++step) rig.step();
        require(done(), what);
    }

    void verify_enemies() const {
        for (const auto& line : e.log_lines())
            if (line.starts_with("randomizer: watchdog removes ") ||
                (line.starts_with("randomizer: enemy pool load ") && line.find(" failed:") != std::string::npos))
                throw std::runtime_error(e.stage_name() + " " + line);
    }

    // The test runner starts on a fresh card at level 1, even on Very
    // Hard. Keep just that bot safe. The enemies take normal hit messages
    // and their own invulnerability frames stay intact.
    void protect() {
        if (const auto* p = rig.model())
            if (auto* runner = e.get<eng::ModelCtrlManager>()->find(p->info_name, p->index))
                runner->muteki = 60.0f;
    }

    void load(const std::string& stage) {
        if (!e.pending_stage()) e.request_stage(stage);
        e.set_barrier(door);
        wait([&] { return e.stage_name() == stage && !e.pending_stage() && e.timed_run().phase == t::Phase::fight; },
             "no control on " + stage);
        const auto run = e.enemy_run();
        const auto expected = trial.seed ? rnd::Run{trial.seed, rnd::kRulesPlaces, rnd::option::enemies_wave} : rnd::Run{};
        require(run == expected && run.valid() && !e.cheats().randomizer.active(),
                "enemy seed changed the character's rules on " + stage);
        const auto snapshot = eng::decode_snapshot(e.snapshot_bytes(eng::SnapshotForm::raw));
        require(snapshot.timed_run.rules == rules && !snapshot.timed_run.home, "weekly rules lost on " + stage);
        require(rig.sys().difficulty == rules.difficulty, "wrong difficulty on " + stage);
        verify_enemies();
        rig.idle(240);
    }

    // Enumerate the stage's own live generator data. Skip unopened donor
    // families, containers and scripted bosses. A hidden change in a donor's
    // scripts must not silently turn the week's only test into an empty one.
    void waves() {
        auto* models = e.get<eng::ModelCtrlManager>();
        auto* generators = e.get<eng::GeneraterManager>();
        auto* db = e.get<eng::DatabaseManager>();
        std::vector<std::pair<std::string, std::string>> names;
        for (const auto& row : e.messenger().rows()) {
            if (row.category != "GENERATER" || !row.recipient || row.index < 0) continue;
            const auto data = row.recipient->info.list(7);
            if (std::size_t(row.index) >= data.size()) continue;
            const auto& entry = data[std::size_t(row.index)];
            const auto own = db->text("enemy", entry.i32(7), "MODEL");
            if (!own.starts_with("e_") || rnd::boss_family(own) || e.randomizer_donor(own) ||
                !models->find(own, 0) || e.has_script("ded_" + own + ".lua")) continue;
            names.emplace_back(entry.str(2), own);
        }
        int swaps = 0, rolls = 0;
        const std::string stage = e.stage_name();
        for (const auto& [name, own] : names) {
            const auto context = stage + "/" + name + " " + own;
            start(e, name);
            std::string first;
            bool done = false, switched = false, hit = false;
            bool returned = false;
            std::string stuck;
            // A full Ultimate wave can take more than 4800 ticks (Cursed
            // Dungeon GENE-15 has ten Mecha5). Extend only on actual damage
            // to this generator's members. Keep a hard limit even on healing.
            constexpr int stall = 4800;
            int deadline = stall;
            for (int tick = 0; tick < deadline; ++tick) {
                if (e.pending_stage() || e.timed_run().phase != t::Phase::fight)
                    throw std::runtime_error("premature exit at " + context + " to " +
                        std::string(e.pending_stage().value_or("none")) + " HP " + std::to_string(rig.player().hp) +
                        " falls " + std::to_string(e.timed_run().falls) + " phase " + std::to_string(int(e.timed_run().phase)) +
                        " tick " + std::to_string(e.frame()) + " age " + std::to_string(tick) +
                        " timer " + std::to_string(e.counter(0)) + " model " + (rig.model() ? rig.model()->seq_name : "none"));
                protect();
                for (const auto& radar : generators->radar_waiting())
                    if (radar.name == name) stand(rig, radar.base);
                for (const auto& wave : generators->waves()) {
                    if (wave.name != name) continue;
                    require(wave.enemy == own && wave.members.size() == wave.models.size(), "wrong source " + context);
                    bool near = false;
                    for (std::size_t n = 0; n < wave.members.size(); ++n) {
                        const auto& body = wave.models[n];
                        auto* actor = models->find(body, wave.members[n]);
                        if (!actor || !actor->generated || actor->hp <= 0) continue;
                        if (first.empty()) first = body;
                        if (!near && tick % 30 == 0) {
                            if (tick >= 150 && (trial.course != 4 ||
                                    (actor->on_ground && !e.demo().running() && rig.model() && rig.model()->control_enabled)))
                                approach(rig, *actor);
                            near = true;
                            stuck = " last " + body + " " + actor->seq_name + " HP " + std::to_string(actor->hp) +
                                    " ground " + std::to_string(actor->on_ground) + " immune " + std::to_string(actor->muteki) +
                                    " window " + std::to_string(rig.window()) + " control " + std::to_string(e.pad_input_enabled()) +
                                    " demo " + std::to_string(e.demo().running()) +
                                    " player " + (rig.model() ? rig.model()->seq_name : "none");
                        }
                        require(!rnd::boss_family(body) && db->text("enemy", actor->record, "MODEL") == own,
                                "replacement changed the record at " + context + " -> " + body);
                        // A shot through a falling enemy would hide an unsafe
                        // spawn over a pit. Let the watchdog reject it instead.
                        if (own != body && !actor->on_ground) continue;
                        const int hp = actor->hp;
                        shoot(rig, *actor);
                        if (actor->hp < hp) deadline = std::min(tick + stall, 4 * stall);
                        if (own != body) {
                            switched = true;
                            if (actor->hp < hp) hit = true;
                        }
                    }
                }
                for (const auto& status : generators->status()) {
                    if (status.name != name) continue;
                    done = status.done && status.clears > 0;
                    if (returned) require(!status.alive && status.clears <= 1, "wave repeated after re-entry at " + context);
                    // In Cursed Dungeon (60801, Ultimate), following the last
                    // Raremon can take the bot back across matg12's boundary.
                    // Its STOP lets the defeated enemies disappear but holds
                    // gene12.lua until a player steps into the room again.
                    if (!done && !returned && status.stopped && status.filled && !status.alive && name.starts_with("GENE-")) {
                        const auto mat = "matg" + name.substr(5);
                        const auto script = mat + ".lua";
                        const auto where = e.get<eng::MatCtrlManager>()->mat_centre(mat);
                        if (where && e.script_mentions(script, name) && e.script_mentions(script, "START")) {
                            stand(rig, *where);
                            returned = true;
                        }
                    }
                    if (tick + 1 == deadline) stuck += " stopped " + std::to_string(status.stopped) + " filled " +
                        std::to_string(status.filled) + " alive " + std::to_string(status.alive) + " re-entered " + std::to_string(returned);
                }
                if (done) break;
                const bool scene = rig.window() || !e.pad_input_enabled() ||
                                   (trial.course == 4 && (e.demo().running() || (rig.model() && !rig.model()->control_enabled)));
                rig.step(scene && tick % 45 < 3 ? b::a : 0u);
            }
            verify_enemies();
            require(done, "wave did not clear at " + context + " -> " + first + stuck);
            const auto shuffled = generators->shuffled_generators();
            if (std::find(shuffled.begin(), shuffled.end(), name) == shuffled.end()) continue;
            ++rolls;
            const auto& pool = generators->shuffle_pool();
            require(!pool.empty() && !first.empty(), "empty wave at " + context);
            const auto draw = rnd::draw(rnd::sub_seed(trial.seed, "enemies"), stage + "/" + name + "/wave", 0);
            require(first == pool[draw % pool.size()], "unexpected draw at " + context + " -> " + first);
            require(!switched || hit, "replacement vanished without a hit at " + context + " -> " + first);
            mix = rnd::draw(trial.seed, context + "/" + first, mix);
            swaps += switched;
        }
        std::cout << "  " << stage << " shuffled " << rolls << " changed " << swaps << std::endl;
        total += rolls;
        changed += swaps;
    }

    void boss(const std::string& name, int flag = 0) {
        bool seen = false;
        for (int i = 0; i < 30000 && e.timed_run().phase == t::Phase::fight; ++i) {
            protect();
            for (const auto& wave : e.get<eng::GeneraterManager>()->waves())
                if (wave.name == name)
                    for (const auto& body : wave.models) {
                        require(wave.enemy == trial.boss && body == trial.boss, "boss changed at " + name);
                        seen = true;
                    }
            for (const auto& actor : e.get<eng::ModelCtrlManager>()->rams())
                if (actor->category == "ENEMY") shoot(rig, *actor);
            rig.step(flag && i % 45 < 3 ? b::a : 0u);
            if (flag && e.flag_on(flag)) break;
        }
        require(seen && (flag ? e.flag_on(flag) : e.timed_run().cleared), "boss or door missing at " + name);
        ++bosses;
    }

    void goal() {
        if (trial.course == 3) {
            require(rig.sys().control_item("FLAG", "CLR", 0, "", 11, 0, 0, &e) != 0, "missing Shrine offering");
            e.counters()[0] = 900;
            e.flags()[121] = 1;
            load(std::string(rules.first()));
            stand(rig, e.get<eng::MatCtrlManager>()->mat_centre("matz01").value());
            for (int i = 0; i < 1800 && !e.timed_run().cleared && !e.pending_stage(); ++i)
                rig.step(i % 45 < 3 ? b::a : 0u);
        } else if (trial.course == 8) {
            for (int n = 0; n <= eng::content_difficulty(rules.difficulty); ++n) {
                const std::string wave = "GENE-" + std::to_string(22 + n);
                std::string trigger;
                e.for_each_script([&](std::string_view name, std::string_view chunk) {
                    if (name.starts_with("matg") && chunk.find(wave) != std::string_view::npos)
                        trigger = name.substr(0, name.find('.'));
                });
                stand(rig, e.get<eng::MatCtrlManager>()->mat_centre(trigger).value());
                const int flag = n == eng::content_difficulty(rules.difficulty) ? 0 : n ? 250 : 208;
                boss(wave, flag);
                if (flag) {
                    require(!e.timed_run().cleared, "intermediate door ended the run");
                    for (int i = 0; i < 900; ++i) rig.step(i % 45 < 3 ? b::a : 0u);
                }
            }
        } else {
            start(e, trial.goal);
            boss(trial.goal);
        }
        verify_enemies();
        require(e.timed_run().cleared && !e.timed_run().invalid, "run did not reach its scripted goal");
    }

    void run() {
        for (int f : {4, 67, 406, 501, 502, 610}) e.flags()[f] = 1;
        require(rig.enter("stagml11", 1), "enter own lobby");
        if (rules.difficulty == 3) e.flags()[408] = 1;
        door.rules.enabled = true;
        door.rules.present = 1;
        e.set_online(door.rules);
        t::Home home;
        require(e.begin_timed_run(rules, &home), "start weekly");
        wait([&] { return e.pending_stage().has_value(); }, "no first barrier");
        require(e.pending_stage() == rules.first(), "wrong entry");
        std::string floor(rules.first());
        load(floor);
        waves();
        floor[6] = '2';
        load(floor);
        waves();
        if (trial.course == 8) {
            load(std::string("dngq8b3") + "ehvv"[rules.difficulty]);
            waves();
        }
        if (trial.seed) require(changed > 0, "no changed waves in this run");
        else require(total == 0 && changed == 0, "the unshuffled control used an enemy mix");
        goal();
        e.request_stage("stagml11");
        door.decision = eng::Decision::dissolve;
        e.set_barrier(door);
        e.timed_dissolve(home);
        wait([&] { return e.timed_run().summary(); }, "no return");
        require(!e.enemy_run().active(), "enemy mix escaped into the lobby");
        std::cout << "  cleared " << total << " shuffled waves, " << changed << " changes, "
                  << bosses << " bosses, mix " << mix << std::endl;
        const auto expected = trial.mixes[eng::content_difficulty(rules.difficulty)];
        require(!expected || mix == expected, "the approved enemy mix changed");
    }
};

std::uint32_t number(std::string_view text) {
    std::uint32_t n{};
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), n);
    require(ec == std::errc{} && end == text.data() + text.size(), "invalid numeric argument");
    return n;
}
} // namespace

int main(int argc, char** argv) {
    try {
        const auto data = comfort::test_data(argc, argv);
        if (data.empty()) {
            std::cout << "weekly_seed: no game data, no seeds verified\n";
            return 77;
        }
        require(argc <= 5, "usage: dw4_weekly_seed_tests DATA [COURSE [ENEMY_SEED [DIFFICULTY]]]");
        const auto course = argc >= 3 ? number(argv[2]) : 0;
        const auto seed = argc >= 4 ? number(argv[3]) : 0;
        const auto diff = argc >= 5 ? number(argv[4]) : 0;
        require(seed <= rnd::kSeedLast && diff < t::caps.size(), "seed or difficulty out of range");
        require(course != 4 || argc >= 4, "Captive Dungeon has no approved seed. Supply DATA 4 <seed> or DATA 4 0.");
        bool found = false;
        for (auto trial : trials) {
            if (!trial.seed && argc < 4) continue;
            if (argc >= 3 && course != trial.course) continue;
            if (argc >= 4 && trial.seed != seed) {
                trial.seed = seed;
                trial.mixes = {};
            }
            found = true;
            for (std::uint8_t d = 0; d < t::caps.size(); ++d) {
                if (argc >= 5 && diff != d) continue;
                const auto label = std::to_string(trial.course) + " seed " + std::to_string(trial.seed) + " difficulty " +
                                   std::to_string(d);
                std::cout << "weekly " << label << std::endl;
                try {
                    Probe(data, trial, d).run();
                    comfort::check(true, label);
                } catch (const std::exception& ex) {
                    comfort::check(false, label + ": " + ex.what());
                }
            }
        }
        require(found, "unsupported dungeon");
    } catch (const std::exception& ex) {
        comfort::check(false, ex.what());
    }
    return comfort::finish("weekly_seed");
}
