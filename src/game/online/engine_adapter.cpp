#include "engine_adapter.hpp"
#include "dw4/engine/bridge_flags.hpp"
#include "dw4/engine/difficulty.hpp"

#include "dw4/engine/level_sync.hpp"
#include "dw4/engine/managers.hpp"

#if __has_include("dw4/engine/online.hpp")
#include "dw4/engine/online.hpp"
#include "dw4/engine/online_membership.hpp"
#define DW4_ONLINE_ENGINE_API 1
#endif

#include "dw4/save_data.hpp"
#include "dw4/state_scope.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <sstream>
#include <utility>

namespace dw4::game::online {

namespace {
std::uint64_t mix(std::uint64_t h, std::uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    return h * 0x100000001b3ull;
}

// The output samples of the step that reached `frame` (one NTSC field at
// 48 kHz, game_main's step_samples).
int step_samples(std::uint64_t frame) {
    constexpr std::uint64_t rate = engine::SoundManager::kOutputRate;
    const auto upto = [](std::uint64_t f) { return f * rate * 1001 / 60000; };
    return int(upto(frame) - upto(frame ? frame - 1 : 0));
}

void advance_music(engine::Engine& engine, std::uint64_t& samples) {
    if (auto* sound = engine.get<engine::SoundManager>()) {
        // (Host memory: it grows here, before render opens the engine's own heap.)
        static thread_local std::vector<std::int16_t> scratch;
        const int n = step_samples(engine.frame());
        scratch.resize(std::size_t(n) * 2);
        if (!engine.rebooting()) sound->render(scratch.data(), std::size_t(n));
        samples += std::uint64_t(n);
    }
}
} // namespace

int gate_area(std::string_view stage) {
    // ("stag0202", "dng205b1": the area's digit is the sixth character of the one, the fourth of the other.)
    const auto digit = [&](std::size_t at) { return stage.size() > at && stage[at] >= '0' && stage[at] <= '9' ? stage[at] - '0' : -1; };
    const auto starts = [&](std::string_view head) {
        return stage.size() > head.size() && std::equal(head.begin(), head.end(), stage.begin(), [](char h, char c) {
                   return h == (c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c);
               });
    };
    if (starts("stag") && digit(4) == 0) return std::max(0, digit(5));
    if (starts("dng")) return std::max(0, digit(3));
    return 0;
}

std::string GameEngineLink::stage() const { return e().stage_name(); }

std::optional<std::string> GameEngineLink::pending_stage() const {
#ifdef DW4_ONLINE_ENGINE_API
    if (const auto p = e().pending_stage()) return std::string(*p);
#endif
    return std::nullopt;
}

int GameEngineLink::pending_point() const {
    // The player point the stage change leads to: PLAYERPOINT's point number,
    // which the exit's SETGENERATEPOS sets before its NEXTSTAGE (and a zone
    // remap of the randomizer with it). The stage snapshot holds the point the
    // current stage was entered at: at a barrier (the next stage pending) that
    // was the departing stage's, so a joiner who came through stag0401 point 3
    // was put in at point 0, across the field from its instance.
    if (const auto* points = e().get<engine::PlayerPointManager>()) return int(points->point_no());
    const auto* snapshot = e().stage_snapshot();
    return snapshot ? int(snapshot->point_no) : 0;
}

std::optional<engine::DepartureChoice> GameEngineLink::pending_departure_choice() const {
#ifdef DW4_ONLINE_ENGINE_API
    return e().pending_departure_choice(own_slot_);
#else
    return std::nullopt;
#endif
}

bool GameEngineLink::supports_barriers() const {
#ifdef DW4_ONLINE_ENGINE_API
    return true;
#else
    return false;
#endif
}

std::uint64_t GameEngineLink::load_serial() const {
    const auto* snapshot = e().stage_snapshot();
    return snapshot ? snapshot->serial : 0;
}

std::vector<std::uint8_t> GameEngineLink::snapshot_bytes(bool canonical) const {
#ifdef DW4_ONLINE_ENGINE_API
    return e().snapshot_bytes(canonical ? engine::SnapshotForm::canonical : engine::SnapshotForm::raw);
#else
    (void)canonical; // no canonical form yet: the raw bytes (frames_read included)
    const auto* snapshot = e().stage_snapshot();
    return snapshot ? engine::encode_snapshot(*snapshot) : std::vector<std::uint8_t>{};
#endif
}

const engine::timed::State* GameEngineLink::timed_run() const {
    const auto& run = e().timed_run();
    return run.active() ? &run : nullptr;
}

engine::timed::Lobby GameEngineLink::timed_choice() {
    return e().timed_lobby().action ? e().take_timed_choice() : engine::timed::Lobby{};
}

void GameEngineLink::timed_notice(const engine::timed::Rules& rules, std::uint8_t notice) {
    e().timed_notice(rules, notice);
}

void GameEngineLink::timed_clock(std::uint32_t minutes, std::uint32_t seconds) {
    const auto& menu = e().timed_lobby();
    if (menu.week_minutes != minutes || menu.offer_seconds != seconds) e().timed_clock(minutes, seconds);
}

bool GameEngineLink::timed_start(const engine::timed::Rules& rules) {
    if (timed_run() || timed_home_) return false;
    if (e().begin_timed_run(rules, &timed_home_.emplace())) return true;
    timed_home_.reset();
    return false;
}

std::uint64_t GameEngineLink::net_fingerprint() {
#ifdef DW4_ONLINE_ENGINE_API
    return e().net_fingerprint();
#else
    std::ostringstream random;
    random << engine::fight::generator();
    return mix(e().fingerprint(), std::hash<std::string>{}(random.str()));
#endif
}

// ---- Round J (docs/SEAMLESS.md 6.13).
bool GameEngineLink::state_safe() const { return e().state_safe(); }
bool GameEngineLink::load_ended() const { return e().load_end_frame() != 0; }
std::vector<std::uint8_t> GameEngineLink::save_tick_state(bool canonical) {
    return e().save_tick_state(canonical ? engine::TickForm::canonical : engine::TickForm::raw);
}
std::uint64_t GameEngineLink::tick_state_hash() { return e().tick_state_hash(); }
std::string GameEngineLink::apply_tick_state(std::span<const std::uint8_t> bytes, std::uint8_t authorized_kuzuhamon) {
    try {
        e().apply_tick_state(bytes, authorized_kuzuhamon);
        return {};
    } catch (const engine::TickStateError& error) {
        return error.section() + ": " + error.what();
    } catch (const std::exception& error) {
        return std::string("apply: ") + error.what();
    }
}

bool GameEngineLink::membership_safe() const {
#ifdef DW4_ONLINE_ENGINE_API
    return e().membership_safe();
#else
    return e().presenting() && !e().loading();
#endif
}

bool GameEngineLink::joinable(wire::NotJoinable& reason) const {
    if (is_hub_stage(e().stage_name())) {
        reason = wire::NotJoinable::hub;
        return false;
    }
    if (e().loading() || !e().presenting()) {
        reason = wire::NotJoinable::loading;
        return false;
    }
    // (A member's own talk or map recorder holds up no join, SEAMLESS.md 5.3.)
    if (e().demo().running_unscoped() > 0) {
        reason = wire::NotJoinable::scene;
        return false;
    }
#ifdef DW4_ONLINE_ENGINE_API
    if (e().online().boss_lock || timed_run()) {
        reason = wire::NotJoinable::boss;
        return false;
    }
    // (Round I1b's busy test hook stands in for a shared scene.)
    if (e().online_test_busy() > 0) {
        reason = wire::NotJoinable::scene;
        return false;
    }
    if (!e().joinable()) {
        reason = wire::NotJoinable::menu;
        return false;
    }
    return true;
#else
    reason = wire::NotJoinable::loading; // no joins without the membership API
    return false;
#endif
}

bool GameEngineLink::boss_lock() const {
#ifdef DW4_ONLINE_ENGINE_API
    return e().online().boss_lock;
#else
    return false;
#endif
}

std::uint64_t GameEngineLink::session_context_hash() const {
#ifdef DW4_ONLINE_ENGINE_API
    return e().session_context_hash();
#else
    return 0;
#endif
}

std::uint8_t GameEngineLink::alive_mask() const {
    std::uint8_t mask = 0;
    if (const auto* sys = e().get<engine::GameSystem>())
        for (int s = 0; s < 4; ++s)
            if (sys->players[std::size_t(s)].joined && sys->players[std::size_t(s)].hp > 0) mask |= std::uint8_t(1u << s);
    return mask;
}

std::uint8_t GameEngineLink::present_mask() const {
#ifdef DW4_ONLINE_ENGINE_API
    if (e().online().enabled) return e().online().present;
#endif
    return std::uint8_t(1u << (own_slot_ & 3));
}

bool GameEngineLink::shared_status_open() const {
    const auto* windows = e().get<engine::SubWindowManager>();
    return windows && windows->shared_status_open();
}

std::vector<std::uint8_t> GameEngineLink::carry(int slot) const {
#ifdef DW4_ONLINE_ENGINE_API
    return engine::encode_carry(e().carry_player(slot));
#else
    (void)slot;
    return {};
#endif
}

std::optional<SplitInfo> GameEngineLink::take_split() {
#ifdef DW4_ONLINE_ENGINE_API
    // The relay names the side that leaves the instance id (exit, give up:
    // the leavers; in-stage: the others), and whether this copy is on it.
    if (const auto split = e().take_split())
        return SplitInfo{split->child, split->in_stage, split->child == split->leavers ? split->local_leaves : !split->local_leaves};
#endif
    return std::nullopt;
}

std::optional<HeadingInfo> GameEngineLink::take_heading() {
#ifdef DW4_ONLINE_ENGINE_API
    if (auto heading = e().take_heading()) return HeadingInfo{std::move(heading->stage), heading->point, heading->asked};
#endif
    return std::nullopt;
}

PresenceFacts GameEngineLink::presence(int slot) const {
    PresenceFacts f;
    auto& engine = e();
    const auto* sys = engine.get<engine::GameSystem>();
    const auto* models = engine.get<engine::ModelCtrlManager>();
    if (!sys || !models || slot < 0 || slot > 3) return f;
    const auto& player = sys->players[std::size_t(slot)];
    const auto* ram = models->player(slot);
    if (!player.joined || !ram || !ram->node || engine.stage_name().rfind("stagis", 0) == 0) return f; // title screens: no tag
    f.in_stage = engine.presenting() && !engine.loading();
    f.x = ram->node->matrix(3, 0);
    f.y = ram->node->matrix(3, 1);
    f.z = ram->node->matrix(3, 2);
    f.yaw = std::atan2(ram->node->matrix(2, 0), ram->node->matrix(2, 2));
    f.species = player.stats.ready ? player.stats.species : 0;
    // (The own level, never the lowered one: the relay takes a host's level for
    // its guests from here, so a host lowered elsewhere must not lower others.
    // HP and MP as he plays: a tag shows their share.)
    f.level = player.stats.level;
    f.hp = player.hp;
    f.max_hp = player.max_hp;
    f.mp = player.mp;
    f.max_mp = player.max_mp;
    f.defeated = player.hp <= 0 || !ram->generated;
    f.hidden = hooks_.hidden ? hooks_.hidden() : false;
    // PRESENCE2 (the ghost figures): read only, nothing here changes the
    // engine. The figure hides where the tag hides, except for a status or
    // shop window (busy), and while the action switch does not show the
    // model (SQ_HIDE before the entry, a FADESET HIDE).
    f.busy = hooks_.busy ? hooks_.busy() : false;
    f.figure_hidden = hooks_.figure_hidden ? hooks_.figure_hidden() : f.hidden;
    if (const auto* actions = engine.get<engine::ActionManager>()) {
        if (!actions->drawn(ram->node)) f.figure_hidden = true;
        if (const auto* action = actions->find(player.digimon, slot)) {
            f.clip = action->motion.clip;
            f.clip_loops = !action->database || action->database->looping(f.clip);
        }
    }
    f.weapon = player.weapons[0];
    // (In a hub stage the session sends its name instead of the clip.)
    if (hooks_.gesture) f.gesture = hooks_.gesture();
    return f;
}

engine::GuestLevel GameEngineLink::guest_level() const { return e().online().guest_level; }
engine::BonusRates GameEngineLink::bonus_rates() const { return e().online().bonus; }

LevelFacts GameEngineLink::level_facts(int slot) const {
    const auto* sys = e().get<engine::GameSystem>();
    if (!sys || slot < 0 || slot > 3) return {};
    const auto& player = sys->players[std::size_t(slot)];
    if (!player.joined || !player.stats.ready) return {};
    return {player.stats.level, player.stats.level_cap};
}

int GameEngineLink::items_capped_at(int slot) const {
    const auto* sys = e().get<engine::GameSystem>();
    const auto* db = e().get<engine::DatabaseManager>();
    if (!sys || !db || slot < 0 || slot > 3) return 0;
    const auto& player = sys->players[std::size_t(slot)];
    return player.joined && player.stats.ready && engine::items_count_less(*db, player) ? player.stats.grade_cap : 0;
}

engine::StoryValues GameEngineLink::story_values() const {
    auto& engine = e();
    engine::StoryValues v;
    v.flags = engine.flags();
    v.counters = engine.counters();
    if (const auto* sys = engine.get<engine::GameSystem>()) v.folder.insert(sys->flag_folder.begin(), sys->flag_folder.end());
    return v;
}

// (As the host's loop: a held field has no traversal.)
void GameEngineLink::traverse_scene() {
    if (auto& engine = e(); !engine.held()) engine.traverse_scene();
}

void GameEngineLink::replay_step(const std::array<PadSample, 4>& pads) {
    auto& engine = e();
    engine_moved_ = true;
    engine.step(pads);
    // The picture's traversal (it advances simulation clocks) and the music
    // position (the sound rendered and dropped), as a save state replay.
    traverse_scene();
    advance_music(engine, replay_samples_);
}

// The engine masks and checks them itself (set_online, apply_barrier). What it
// would refuse is none here already: a snapshot with such a rule cannot be read.
static void put_rules(engine::OnlineRules& to, const VisitRules& rules) {
    to.equip_any = rules.equip_any;
    to.kuzuhamon = rules.kuzuhamon;
    to.bonus = rules.bonus.valid() ? rules.bonus : engine::BonusRates{};
    to.guest_level = rules.guest_level.valid() ? rules.guest_level : engine::GuestLevel{};
}

bool GameEngineLink::restore(std::span<const std::uint8_t> bytes, const VisitRules* rules, std::uint8_t authorized_kuzuhamon) {
    // Damaged bytes are refused while the running engine still stands. This
    // decoded copy goes no further: the new engine reads the bytes itself,
    // inside its own heap (docs/ROLLBACK_D1.md). Other rules go into the bytes.
    std::vector<std::uint8_t> with_rules;
    try {
        auto snapshot = engine::decode_snapshot(bytes);
        // Check the relay's grant before discarding the local engine. The
        // decoder has already checked rows against the mask in the bytes.
        if (!snapshot.online.enabled) return false;
        // A remote state must match this visit, even if the embedded preset is valid on its own.
        if (snapshot.cheats.randomizer != expected_run_) return false;
        if (snapshot.timed_run.active() != timed_home_.has_value() ||
            (timed_home_ && snapshot.timed_run.rules != e().timed_run().rules)) return false;
        // A guest can arrive from a different difficulty. Validate both
        // the remote load and its local fallback against the accepted
        // visit or timed challenge, never the guest's previous settings.
        if (timed_home_ || expected_difficulty_) {
            const auto* system = static_cast<const engine::GameSystem*>(snapshot.system.get());
            const int expected = timed_home_ ? snapshot.timed_run.rules.difficulty : *expected_difficulty_;
            if (!system || system->difficulty != expected) return false;
        }
        if (rules) {
            // Only our local fallback has replacement rules. It can receive
            // a new grant, but no revoked row may enter a new visit.
            authorized_kuzuhamon = rules->kuzuhamon & snapshot.online.present;
            if (snapshot.online.kuzuhamon & ~authorized_kuzuhamon) return false;
            put_rules(snapshot.online, *rules);
            snapshot.online.kuzuhamon = authorized_kuzuhamon;
            snapshot.extra_forms_enabled = authorized_kuzuhamon != 0;
            with_rules = engine::encode_snapshot(snapshot);
            bytes = with_rules;
        } else if (snapshot.online.kuzuhamon != authorized_kuzuhamon) return false;
    } catch (const std::exception&) {
        return false;
    }
    const auto weekly = e().timed_lobby().weekly;
    hooks_.fresh_engine();
    auto& engine = e();
    engine_moved_ = true;
    engine.restore_bytes(bytes, authorized_kuzuhamon);
    if (weekly.week) engine.timed_notice(weekly, 0);
    restored_ = true;
    // The restored load step's picture traversal (it advances simulation
    // clocks), as the members' live load step had it and as every replayed
    // step has it (replay_step; a save state's load_step_drawn).
    traverse_scene();
    start_online(own_slot_, 0);
    return true;
}

void GameEngineLink::set_replay(bool on) {
    replay_ = on;
    if (on) replay_samples_ = 0;
#ifdef DW4_ONLINE_ENGINE_API
    e().set_replay(on);
#endif
    if (on) e().set_port_events(false); // no achievement or story credit from a replay (7.5)
}

void GameEngineLink::start_online(int own_slot, std::uint8_t present) {
    own_slot_ = own_slot;
    auto& engine = e();
    // Round I1a (19.8.7, M1): the own cheats at the session's own start
    // only; after every restore the snapshot's cheats stay (they are the
    // stage group's, i.e. the host's; the online rules force the cheats and
    // the rebalancing off at every step). Before, the member's own room
    // settings went over the snapshot's here, which broke a join with other
    // settings.
    if (!restored_) {
        DW4_ENGINE_WRITE(engine);
        apply_room_cheats(settings_, engine.cheats());
    }
    if (!engine.set_creation_run(settings_.run)) throw wire::WireError("Invalid run for character creation.");
#ifdef DW4_ONLINE_ENGINE_API
    // The engine's online rules keep the console reset off (7.4); a restore
    // keeps the snapshot's members (present 0).
    auto rules = engine.online();
    rules.enabled = true;
    if (present) rules.present = present;
    engine.set_online(rules);
    engine.set_split_identity(own_slot);
    engine.set_view_slot(own_slot);
#else
    // Without the online rules: the console reset off at the start of the
    // member's own engine (present != 0), never after a restore, where it is
    // the snapshot's state (a save request turns it on again, 7.4).
    if (present) engine.set_reset_enabled(false);
#endif
}

void GameEngineLink::set_equip_any(int slot, bool enabled) {
#ifdef DW4_ONLINE_ENGINE_API
    e().set_equip_any(slot, enabled);
#endif
}

void GameEngineLink::set_kuzuhamon(int slot, bool enabled) {
    e().set_kuzuhamon(slot, enabled);
}

void GameEngineLink::set_split_identity(int slot) {
    if (slot >= 0 && slot < 4) own_slot_ = slot; // (a joiner's slot, after its JOIN)
#ifdef DW4_ONLINE_ENGINE_API
    e().set_split_identity(slot);
#else
    (void)slot;
#endif
}

void GameEngineLink::set_fork_sides(std::span<const wire::Fork> forks) {
#ifdef DW4_ONLINE_ENGINE_API
    // A fork at tick t happened in the step after the load step's frame + t
    // (tick 0 drives the first step after the load step, 6.7), and
    // ForkSide::frame is the engine's frame after that step.
    const auto* snapshot = e().stage_snapshot();
    const std::uint64_t load_frame = snapshot ? snapshot->frame : 0;
    std::vector<engine::ForkSide> sides;
    for (const auto& f : forks) sides.push_back(engine::ForkSide{load_frame + f.tick + 1, f.leavers, f.side != 0});
    e().set_fork_sides(sides);
#else
    (void)forks;
#endif
}

// SEAMLESS 3.7. Keep this on the local link, never in the shared
// snapshot. Capture it only on leaving the own world, not on a hop
// between two hosts. COUNTER 2 travels in own_dungeon_.
GameEngineLink::Board::Board(engine::Engine& e) {
    awaiting_reward = e.flag_on(385) && engine::Engine::hub_stage(e.stage_name());
    for (const int f : engine::session_value_tables().context_flags) flags[f] = e.flag_on(f);
    for (const int f : {409, 424, 571}) flags[f] = e.flag_on(f);
    for (const int c : {0, 3, 4, 5, 6}) counters[c] = e.counter(c);
    if (const auto* sys = e.get<engine::GameSystem>())
        if (const auto it = sys->flag_folder.find(11); it != sys->flag_folder.end()) item = it->second;
}

void GameEngineLink::Board::restore(engine::Engine& e) const {
    DW4_ENGINE_WRITE(e);
    for (const auto& [f, value] : flags) e.flags()[f] = value;
    for (const auto& [c, value] : counters) e.counters()[c] = value;
    // The visit's dungeon is not this quest's, even when both were in
    // 902. DISSOLVE must take the member's saved dungeon and door flags,
    // not fold the borrowed floor's score into a pending reward.
    e.counters()[2] = 0;
    if (auto* sys = e.get<engine::GameSystem>()) {
        if (item) sys->flag_folder[11] = item;
        else sys->flag_folder.erase(11);
    }
}

void GameEngineLink::set_barrier(const wire::BarrierOk& ok, bool join_redirect) {
#ifdef DW4_ONLINE_ENGINE_API
    engine::BarrierResult result;
    switch (ok.decision) {
    case wire::Decision::new_instance: result.decision = engine::Decision::new_instance; break;
    case wire::Decision::join: result.decision = engine::Decision::join; break;
    case wire::Decision::dissolve: result.decision = engine::Decision::dissolve; break;
    case wire::Decision::co_arrive: result.decision = engine::Decision::co_arrive; break;
    }
    for (int s = 0; s < 4; ++s) result.slot_map[std::size_t(s)] = ok.slot_map[std::size_t(s)];
    for (const auto& c : ok.co_arrivals) {
        // A co-arrival's carry is another member's BARRIER blob, passed on by
        // the relay unchecked: damaged bytes drop that co-arrival (on every
        // member of the base alike) instead of ending the game.
        try {
            result.co_arrivals.emplace_back(int(c.slot), engine::decode_carry(c.carry));
        } catch (const std::exception&) {
        }
    }
    // The engine's own slot: NEW and the others name the new slot; DISSOLVE
    // keeps the player of this machine's OLD slot (the relay names the new
    // slot 0 in own_slot, the old one is the slot map's source of 0).
    result.own_slot = ok.own_slot;
    if (ok.decision == wire::Decision::dissolve) {
        result.own_slot = own_slot_;
        for (int s = 0; s < 4; ++s)
            if (ok.slot_map[std::size_t(s)] == 0) {
                result.own_slot = s;
                break;
            }
    }
    // The story (SEAMLESS.md 8.5; round I1a, 19.8.3 / 19.30.4: merged, or in
    // place of the engine's story subset at the return home and a guest's
    // NEW): every member of the group gets the same bytes, so a damaged blob
    // fails alike on every member (no story this time) instead of ending the game.
    if (!ok.story.empty()) {
        try {
            result.story = engine::story::decode_story(ok.story, ok.story_revision);
        } catch (const std::exception&) {
            result.story.reset();
        }
    }
    result.story_mode = ok.story_mode == wire::StoryMode::replace ? engine::StoryMode::replace : engine::StoryMode::merge;
#ifdef DW4_ONLINE_DEV
    // DW4_ONLINE_TEST_NO_REPLACE=1 (development builds, the counter-proof of
    // W1 and W30, 19.24): the replace switched off; a barrier whose story
    // would replace the engine's brings no story at all.
    static const bool no_replace = [] {
        const char* text = std::getenv("DW4_ONLINE_TEST_NO_REPLACE");
        return text && *text && *text != '0';
    }();
    if (no_replace && result.story_mode == engine::StoryMode::replace) {
        result.story.reset();
        result.story_mode = engine::StoryMode::merge;
    }
#endif
    result.rules = e().online();
    result.rules.enabled = true;
    result.rules.present = ok.present();
    put_rules(result.rules, VisitRules::of(ok));
    result.bridge = ok.bridge;
    // The settings before the module reload (19.8.7, M1; 19.30.4): a DISSOLVE
    // sets the own back (the load then reads the files of a Game Start with
    // them); an arrival from home into an
    // instance takes the host's with the replace (a guest's NEW, and the own
    // load a join keeps as its fallback).
    auto& engine = e();
    if (ok.decision == wire::Decision::dissolve) {
        // The visit's quest flags come from the host. A helper must not
        // take those home or lose an unrelated quest. The score and timer
        // are specific to the difficulty that was played. Check it before
        // applying the member's own modes.
        if (own_board_) {
            const auto* sys = engine.get<engine::GameSystem>();
            const bool took = own_board_->flags.at(377) && own_board_->flags.at(409);
            // A wipe clears the flags while still on the quest floor.
            const bool visited = engine.stage_name().starts_with("dngq2b") || engine.flag_on(377) || engine.flag_on(385);
            if ((took || visited) && (!took || !visited || own_board_->awaiting_reward || !sys || sys->difficulty != settings_.difficulty))
                own_board_->restore(engine);
        }
        own_board_.reset();
        apply_room_modes(settings_, engine);
        {
            DW4_ENGINE_WRITE(engine);
            apply_room_cheats(settings_, engine.cheats());
        }
        // Both maps are the host's. On MSVC even moving a map can
        // allocate a new sentinel for the source before its reset.
        result.own_dungeon = std::exchange(own_dungeon_, std::nullopt);
    } else if (ok.story_mode == wire::StoryMode::replace && ok.wid != 0) {
        // (The own dungeon as the own settings: 3.7. From one host straight to
        // the next one the engine holds the first host's.)
        if (!own_dungeon_) {
            own_dungeon_ = engine.dungeon_state();
            own_board_.emplace(engine);
        }
        const auto host = from_wire(ok.settings);
        apply_room_modes(host, engine);
        DW4_ENGINE_WRITE(engine);
        apply_room_cheats(host, engine.cheats());
    }
    // Protocol 64. The host takes the relay's world rules too. A character's starting weapon stays personal.
    if (ok.wid != 0 && ok.decision != wire::Decision::dissolve) {
        DW4_ENGINE_WRITE(engine);
        // The relay can refuse an unconfirmed Ultimate clear even for the
        // host. Honour that decision before boot.lua chooses the encounter.
        if (ok.story_mode == wire::StoryMode::merge && ok.settings.difficulty == 2) {
            if (auto* sys = engine.get<engine::GameSystem>(); sys && engine::is_ultimate(sys->difficulty))
                sys->difficulty = 2;
        }
        engine.cheats().randomizer = ok.settings.run;
    }
    expect_world(ok);
    // Protocol 58: a guest that comes home brings its GATESTAGE along (a
    // personal session value), and the lobby's return mat leads there: into an
    // area the own story may not have opened. Forgotten then (areas 2 to 4 open
    // with the phases 4 to 6, as the lobby gate's rows); area 1, "Player" and
    // "GateOff" stay.
    if (ok.decision == wire::Decision::dissolve && result.story_mode == engine::StoryMode::replace && result.story)
        if (const auto gate = engine.personal_session(result.own_slot).gate_stage_name)
            if (const int area = gate_area(*gate); area >= 2 && engine::story::phase(*result.story) < area + 2)
                engine.online_forget_gate_stage(result.own_slot);
    engine.set_barrier(result);
    if (ok.decision == wire::Decision::dissolve && timed_home_) {
        engine.timed_dissolve(*timed_home_);
        timed_home_.reset();
    }
    if ((ok.decision == wire::Decision::dissolve || join_redirect) && !ok.redirect_stage.empty())
        engine.redirect_pending_stage(ok.redirect_stage, ok.redirect_point, join_redirect);
    own_slot_ = ok.own_slot;
#else
    (void)join_redirect;
    own_slot_ = ok.own_slot;
#endif
}

bool GameEngineLink::join_player(int slot, std::span<const std::uint8_t> carry, int point, int spawn, bool kuzuhamon) {
#ifdef DW4_ONLINE_ENGINE_API
    // The carry is the joiner's READY blob, passed on by the relay unchecked.
    engine::PlayerCarry decoded;
    try {
        decoded = engine::decode_carry(carry);
    } catch (const std::exception&) {
        return false;
    }
    return e().online_join_player(slot, decoded, point, spawn, kuzuhamon);
#else
    (void)slot, (void)carry, (void)point, (void)spawn, (void)kuzuhamon;
    return false;
#endif
}

bool GameEngineLink::join_spawn_waits(int spawn, std::uint32_t waited) const {
#ifdef DW4_ONLINE_ENGINE_API
    return e().join_spawn_waits(spawn, waited);
#else
    (void)spawn, (void)waited;
    return false;
#endif
}

int GameEngineLink::join_anchor(int spawn) const {
#ifdef DW4_ONLINE_ENGINE_API
    return e().join_anchor(spawn);
#else
    (void)spawn;
    return -1;
#endif
}

void GameEngineLink::mark_leaving(int slot) {
#ifdef DW4_ONLINE_ENGINE_API
    e().online_mark_leaving(slot);
#else
    (void)slot;
#endif
}

void GameEngineLink::remove_player(int slot) {
#ifdef DW4_ONLINE_ENGINE_API
    e().online_remove_player(slot);
#else
    (void)slot;
#endif
}

void GameEngineLink::intent(int slot, wire::IntentKind kind, int argument) {
#ifdef DW4_ONLINE_ENGINE_API
    // (Leave and go along never reach an engine as an INTENT: the relay stamps HOME / GO.)
    if (kind != wire::IntentKind::give_up && kind != wire::IntentKind::go_without) return;
    e().online_intent(slot, kind == wire::IntentKind::give_up ? engine::IntentKind::give_up : engine::IntentKind::go_without, argument);
#else
    (void)slot, (void)kind, (void)argument;
#endif
}

void GameEngineLink::home(std::uint8_t mask) { e().online_home(mask); }

bool GameEngineLink::depart_home() { return e().online_depart_home(); }

bool GameEngineLink::pending_home() {
    // (As Engine::redirect_pending_stage does after a DISSOLVE's redirect: the stage and the generate point a NEXTSTAGE
    // home would have set. The relay's own way home names the same place, RoomHub.HomeStage and HomePoint.)
    auto& engine = e();
    if (!engine.online().enabled || !engine.pending_stage()) return false;
    engine.request_stage("stagml11");
    if (auto* points = engine.get<engine::PlayerPointManager>()) points->set_point_no(3);
    return true;
}

bool GameEngineLink::go(std::uint8_t mask, const std::string& stage, int point) { return e().online_go(mask, stage, point); }

void GameEngineLink::test_hook(int slot, wire::TestHook hook, int argument) {
#ifdef DW4_ONLINE_DEV
    e().online_test_hook(slot, int(hook), argument);
#else
    (void)slot, (void)hook, (void)argument;
#endif
}

void GameEngineLink::set_bonus_rates(engine::BonusRates rates) { e().set_bonus_rates(rates); }

std::uint32_t GameEngineLink::bridge_progress() const { return engine::bridge_progress(e()); }

void GameEngineLink::merge_bridge(std::uint32_t mask) {
    auto& game = e();
    DW4_ENGINE_WRITE(game);
    engine::apply_bridge_progress(game, mask);
}

void GameEngineLink::set_guest_level(const engine::GuestLevel& level) { e().set_guest_level(level); }

void GameEngineLink::staff(const wire::Event& event, std::uint32_t late) {
    engine::StaffOp op;
    op.id = event.staff_id;
    op.slot = event.slot;
    op.op = event.staff_op;
    op.a = event.staff_args[0];
    op.b = event.staff_args[1];
    op.c = event.staff_args[2];
    op.d = event.staff_args[3];
    op.waited = late;
    e().online_staff(op);
}

std::vector<EngineLink::StaffFinished> GameEngineLink::take_staff_results() {
    std::vector<StaffFinished> out;
    for (const auto& [slot, done] : e().take_staff_results()) out.push_back({slot, {done.id, done.result, done.where, done.value}, done.op});
    return out;
}

engine::SpawnRead GameEngineLink::prepare_spawn(int monster) { return e().prepare_spawn(monster); }

int GameEngineLink::staff_hand_back(int slot) { return e().staff_hand_back(slot); }

std::vector<EngineLink::StaffFinished> GameEngineLink::staff_finished(int slot) const {
    std::vector<StaffFinished> out;
    if (slot < 0 || slot > 3) return out;
    for (const auto& done : e().online().staff.done[std::size_t(slot)]) out.push_back({slot, {done.id, done.result, done.where, done.value}, done.op});
    return out;
}

bool GameEngineLink::own_scene(int slot) const { return e().own_scene_running(slot); }

void GameEngineLink::set_view_slot(int slot) {
#ifdef DW4_ONLINE_ENGINE_API
    e().set_view_slot(slot);
#else
    (void)slot;
#endif
}

bool GameEngineLink::after_live_step() {
    auto& engine = e();
    if (!engine.title_game_start && !engine.common_rebuilt) return false;
    // (No Game Start without the confirmed room story: the host holds, 8.8.)
    if (!room_story_) return false;
    engine.clear_game_start();
    auto* sys = engine.get<engine::GameSystem>();
    if (!sys) return false;
    // (The character select wrote DIFFICULTY before GAMESTART, 0x803687D4;
    // gameStart.lua runs a few steps later, once the card worker is gone.)
    engine.apply_room_story(*room_story_);
    timed_home_.reset();
    own_dungeon_.reset();
    own_board_.reset();
    // Round I1a (19.8.7): the original difficulty dialog's choice stays and
    // is the own difficulty from here; the camera and light mode are the own
    // Online > Settings.
    DW4_ENGINE_WRITE(engine);
    if (forced_difficulty_) sys->difficulty = std::clamp(*forced_difficulty_, 0, engine::kMaxDifficulty);
    settings_.difficulty = std::clamp(sys->difficulty, 0, engine::kMaxDifficulty);
    sys->camera_mode = settings_.camera_mode;
    sys->light_mode = settings_.light_mode;
    return true;
}

bool GameEngineLink::game_start() const { return e().title_game_start || e().common_rebuilt; }

bool GameEngineLink::game_started() const {
    const auto* sys = e().get<engine::GameSystem>();
    return sys && sys->game_started;
}

std::optional<CharacterRecord> GameEngineLink::character_record(int slot) const {
    auto& engine = e();
    const auto* sys = engine.get<engine::GameSystem>();
    if (!sys || !sys->game_started || slot < 0 || slot > 3) return std::nullopt;
    const auto& player = sys->players[std::size_t(slot)];
    if (!player.joined || !player.stats.ready || player.unique == 0 || player.digimon.empty() || player.hp <= 0) return std::nullopt;
    // A copy: make_record runs CURRENT2BASE (store_species) first, which the
    // live engine of every member must not see.
    engine::GameSystem copy = *sys;
#ifdef DW4_ONLINE_ENGINE_API
    copy.players[std::size_t(slot)] = engine.carry_player(slot).slot;
#endif
    auto current = copy.make_record(engine, slot);
    // A guest's game may be a checkpoint of another player's engine.
    // Its save must use this account's private, pre-challenge values.
    const auto& home = timed_home_ ? timed_home_ : engine.timed_run().home;
    if (home) {
        const auto restore = [](auto& bytes, const auto& map) {
            bytes.fill(0);
            for (const auto& [key, value] : map)
                if (key >= 0 && std::size_t(key) < bytes.size()) bytes[std::size_t(key)] = value;
        };
        restore(current.flags, home->flags);
        restore(current.flag_folder, home->folder);
        restore(current.counters, home->counters);
    }
    return CharacterRecord{save::encode(current), current.extra};
}

Calibration calibrate_replay_rate(engine::Engine& engine, const std::string& stage, int max_steps, double max_seconds, bool music) {
    Calibration c;
    c.stage = stage;
    {
        DW4_ENGINE_WRITE(engine);
        engine.cheats().fast_loading = true;
        if (auto* sys = engine.get<engine::GameSystem>()) {
            sys->direct_start = true;
            for (auto& p : sys->players) p.joined = true;
        }
    }
    engine.request_stage(stage);
    std::array<PadSample, 4> pads{};
    for (auto& p : pads) p.connected = true;
    std::uint64_t samples = 0;
    // The load (bounded), then a few seconds in, timed.
    for (int i = 0; i < 4000 && !(engine.stage_snapshot() && engine.stage_active() && engine.presenting() && !engine.loading()); ++i) {
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    }
    if (!engine.stage_snapshot() || engine.loading()) return c;
    const auto start = std::chrono::steady_clock::now();
    int steps = 0;
    for (int i = 0; i < max_steps; ++i) {
        if ((i & 31) == 0 && std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() >= max_seconds) break;
        ++steps;
        // Every player walks in a slow circle and attacks now and then.
        for (int s = 0; s < 4; ++s) {
            const float angle = float(i + 90 * s) * 0.02f;
            pads[std::size_t(s)].left = {std::round(std::sin(angle) * 60.0f) / 74.0f, std::round(std::cos(angle) * 60.0f) / 74.0f};
            pads[std::size_t(s)].buttons = (i + 17 * s) % 45 < 3 ? std::uint32_t(dw4::pad_button::a) : 0u;
        }
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
        if (music) advance_music(engine, samples);
    }
    c.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    c.steps = steps;
    c.steps_per_second = c.seconds > 0 ? double(steps) / c.seconds : 0;
    c.ok = c.steps_per_second > 0;
    return c;
}

} // namespace dw4::game::online
