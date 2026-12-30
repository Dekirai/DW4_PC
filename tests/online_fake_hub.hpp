#pragma once

// Test doubles for the DW4R2 client: a deterministic fake engine (its state
// is a hash of every pad it executed, stage loads, joins, leaves and forks)
// and an in-process fake hub that speaks the relay's layout (docs/SEAMLESS.md
// 6.3 and the appendix "DW4R2 wire layout") over memory pipes on a simulated
// clock: WELCOME with a solo hub instance, solo-led and sealed instances,
// server-paced sealing at 59.94 Hz with immediate fill, barrier decisions
// (DISSOLVE for hubs, NEW, co-arrival, JOIN by catch-up), JOIN_REQ / JOIN_AT,
// state delivery with LIVE ticks for observers, SPLIT with REASSIGN and
// LEAD_FROM, RESUME, PING with a suggested delay, ROOM lag notices, NETFP
// collection, the room story (STORY merged with the C++ story rules, STORY_ACK
// after WELCOME and on every revision, the story and the dropped set in every
// BARRIER_OK; owner away with the drop policy refuses and records), the
// gestures (GESTURE to the others of the stage group, one that stays told to
// a joiner and after a RESUME). The real hub is the server's.
#include "dw4/engine/online.hpp"
#include "online/engine_link.hpp"
#include "online/pacing.hpp"
#include "online/session.hpp"
#include "online/transport.hpp"
#include "online/wire.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace fake {
using namespace dw4::game::online;
namespace w = dw4::game::online::wire;

inline std::uint64_t mix(std::uint64_t h, std::uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    return h * 0x100000001b3ull;
}

// Buttons the fake engine reacts to (from the lowest present slot for Z, any
// slot for X): Z takes the stage's exit (NEXTSTAGE to the next stage of the
// route), X makes that slot fork away (exit-type fork).
inline constexpr std::uint32_t kExitButton = dw4::pad_button::z;
inline constexpr std::uint32_t kForkButton = dw4::pad_button::x;
// Y opens a prompt owned by that slot (an exit prompt without a time limit:
// no membership step while it is open); B on the owner's pad closes it. A
// leaving owner's prompt closes by itself as No in the next step (6.5,
// Engine::close_leaving_prompt): nobody else's pad answers it.
inline constexpr std::uint32_t kPromptButton = dw4::pad_button::y;
inline constexpr std::uint32_t kAnswerButton = dw4::pad_button::b;

class Engine final : public EngineLink {
public:
    std::vector<std::string> route{"stagis10", "stagml11", "stag0101", "stag0102", "dng101b1"};
    std::string stage_ = "stagis10";
    std::uint64_t serial_ = 1, state_ = 7, frame_ = 0;
    std::uint8_t present_ = 1;
    std::optional<std::string> pending_;
    int transition_left_ = 0;
    int transition_steps = 3; // steps from a decided NEXTSTAGE to the end of its load (the load's time: some tests need something to come during it)
    std::optional<w::BarrierOk> barrier_;
    std::optional<SplitInfo> split_;
    std::vector<std::uint8_t> load_snapshot_;
    int identity_ = 0;
    int prompt_owner_ = -1;
    std::uint8_t leaving_ = 0;
    bool replay_ = false;
    dw4::engine::StoryValues story; // FLAG / FLAGFOLDER / COUNTER (tests set values as a script would)
    int story_merges = 0;
    int story_replaces = 0; // round I1a: barriers whose story replaced the subset
    int restores = 0, replayed = 0;
    std::uint64_t audio_steps = 0;

    // The visit's rules from the relay (engine::OnlineRules::equip_any, bonus
    // and guest_level): part of the load snapshot and, unless neutral, of the
    // net fingerprint, as in the engine; an absent slot has no equip_any bit.
    std::uint8_t equip_any_ = 0;
    std::uint8_t kuzuhamon_ = 0;
    dw4::engine::BonusRates bonus_;
    dw4::engine::GuestLevel guest_level_;
    std::uint8_t equip_any() const { return std::uint8_t(equip_any_ & present_); }
    std::uint8_t kuzuhamon() const { return std::uint8_t(kuzuhamon_ & present_); }

    // Whose character stands in each slot (0: the test named none): a barrier
    // moves them by its slot map, a co-arrival's or a joiner's carry brings
    // one, as Engine::apply_barrier and join_player move the save's players.
    // A test names its own with who[0] = its member id before the first stage.
    std::array<std::uint8_t, 4> who{};
    bool slow_replay = false; // a slow machine: a catch-up takes several passes
    std::uint8_t player(int slot) const { return present_ & (1u << slot) ? who[std::size_t(slot)] : std::uint8_t(0); }
    static std::uint8_t carried(std::span<const std::uint8_t> carry) { return carry.size() > 3 ? carry[3] : std::uint8_t(0); }
    void move_players(const w::BarrierOk& b) {
        std::array<std::uint8_t, 4> moved{};
        if (b.decision == w::Decision::dissolve) {
            int own = identity_ >= 0 && identity_ < 4 ? identity_ : 0;
            for (int s = 3; s >= 0; --s)
                if (b.slot_map[std::size_t(s)] == 0) own = s;
            moved[0] = who[std::size_t(own)];
        } else {
            for (int s = 0; s < 4; ++s)
                if (const int to = b.slot_map[std::size_t(s)]; to >= 0 && to < 4) moved[std::size_t(to)] = who[std::size_t(s)];
            for (const auto& c : b.co_arrivals) moved[c.slot & 3u] = carried(c.carry);
        }
        who = moved;
        identity_ = b.decision == w::Decision::dissolve ? 0 : int(b.own_slot);
    }

    std::vector<std::uint8_t> serialize() const {
        w::Writer wr;
        wr.str8(stage_);
        wr.u64(serial_);
        wr.u64(state_);
        wr.u64(frame_);
        wr.u8(present_);
        wr.u8(std::uint8_t(equip_any() | (kuzuhamon() << 4)));
        write_rates(wr);
        wr.u16(guest_level_.cap);
        wr.u16(guest_level_.grade);
        wr.u8(guest_level_.host);
        wr.u8(guest_level_.flags);
        for (const auto id : who) wr.u8(id);
        return wr.out;
    }
    void deserialize(std::span<const std::uint8_t> bytes) {
        w::Reader r{bytes};
        stage_ = r.str8();
        serial_ = r.u64();
        state_ = r.u64();
        frame_ = r.u64();
        present_ = r.u8();
        const auto permissions = r.u8();
        equip_any_ = permissions & 15;
        kuzuhamon_ = permissions >> 4;
        for (auto* rate : {&bonus_.exp, &bonus_.bits, &bonus_.drop, &bonus_.xdata, &bonus_.mods}) *rate = r.u16();
        for (auto& chance : bonus_.color) chance = r.u16();
        for (auto* value : {&bonus_.mods_min, &bonus_.party, &bonus_.boss, &bonus_.flags}) *value = r.u8();
        for (auto* value : {&guest_level_.cap, &guest_level_.grade}) *value = r.u16();
        for (auto* value : {&guest_level_.host, &guest_level_.flags}) *value = r.u8();
        for (auto& id : who) id = r.u8();
    }
    void write_rates(w::Writer& wr) const {
        for (const auto rate : {bonus_.exp, bonus_.bits, bonus_.drop, bonus_.xdata, bonus_.mods}) wr.u16(rate);
        for (const auto chance : bonus_.color) wr.u16(chance);
        for (const auto value : {bonus_.mods_min, bonus_.party, bonus_.boss, bonus_.flags}) wr.u8(value);
    }
    void take_load_snapshot() { load_snapshot_ = serialize(); }

    // Round I1b: the lobby gate's destination menu (in stagml11 while set): A
    // on it departs to gate_target (the press is a rising edge of the menu's
    // reader, the own slot), B closes it. pending_departure_choice names it.
    bool gate_menu = false;
    std::string gate_target = "stag0101";
    int gate_point = 0;
    int gate_back_point = 1; // (the lobby's point next to the gate, as the engine's census names it; -1 none)
    int gate_confirms = 0, gate_cancels = 0;
    std::uint32_t gate_previous = 0;
    std::optional<dw4::engine::DepartureChoice> pending_departure_choice() const override {
        if (!gate_menu || stage_ != "stagml11" || pending_) return std::nullopt;
        dw4::engine::DepartureChoice d;
        d.stage = gate_target;
        d.point = gate_point;
        d.purpose = dw4::engine::DepartureChoice::Purpose::gate;
        d.menu = "i_zzstchgcur";
        d.items = 4;
        d.reader = identity_;
        d.back_point = gate_back_point;
        return d;
    }

    std::string stage() const override { return stage_; }
    std::optional<std::string> pending_stage() const override { return pending_; }
    int pending_point() const override { return 1; }
    bool supports_barriers() const override { return true; }
    std::uint64_t load_serial() const override { return serial_; }
    std::vector<std::uint8_t> snapshot_bytes(bool canonical) const override {
        auto bytes = load_snapshot_;
        if (!canonical) bytes.push_back(0xAA); // a presentation-only byte that differs between machines
        return bytes;
    }
    std::uint64_t net_fingerprint() override {
        std::uint64_t h = mix(mix(mix(state_, frame_), present_), std::hash<std::string>{}(stage_));
        if (equip_any()) h = mix(h, equip_any());
        if (kuzuhamon()) h = mix(h, 0x4000 + kuzuhamon());
        if (bonus_ != dw4::engine::BonusRates{}) {
            w::Writer wr;
            write_rates(wr);
            h = mix(h, w::fnv1a64(wr.out));
        }
        if (const auto& level = guest_level_; !level.none())
            h = mix(h, 0xD000 + (std::uint64_t(level.cap) << 32 | std::uint64_t(level.grade) << 16 | std::uint64_t(level.host) << 8 | level.flags));
        return h;
    }
    // (A fork this step, not yet reported, and a GO's departure on its way are
    // not safe, as Engine::membership_safe's pending fork and the departure's
    // fade: the membership events behind a GO wait, 6.5.)
    bool membership_safe() const override {
        return !pending_ && prompt_owner_ < 0 && test_busy <= 0 && !split_ && go_at_ == 0 && status_depth_ == 0 && !shop_open;
    }
    // Protocol 58: the lone member's START window (the original shared one):
    // with status_pages > 0 a START press opens it that many pages deep, each
    // B press leaves one; open, it holds the membership steps. shop_open:
    // another program of the shared window, which menu_yield leaves alone.
    int status_pages = 0, status_depth_ = 0;
    std::uint32_t status_previous_ = 0;
    bool shop_open = false;
    int status_opens = 0;
    bool shared_status_open() const override { return status_depth_ > 0; }
    bool joinable(w::NotJoinable& reason) const override {
        if (is_hub_stage(stage_)) {
            reason = w::NotJoinable::hub;
            return false;
        }
        if (pending_) {
            reason = w::NotJoinable::loading;
            return false;
        }
        if (prompt_owner_ >= 0 || status_depth_ > 0 || shop_open) {
            reason = w::NotJoinable::menu;
            return false;
        }
        // The entry scene: the first 120 frames of a visit.
        if (frame_ < 120) {
            reason = w::NotJoinable::entry_scene;
            return false;
        }
        if (boss_locked) {
            reason = w::NotJoinable::boss;
            return false;
        }
        return true;
    }
    bool boss_locked{};
    bool boss_lock() const override { return boss_locked; }
    dw4::engine::timed::State challenge;
    dw4::engine::timed::Lobby challenge_menu;
    const dw4::engine::timed::State* timed_run() const override { return challenge.active() ? &challenge : nullptr; }
    dw4::engine::timed::Lobby timed_choice() override {
        const auto choice = challenge_menu;
        challenge_menu.action = 0;
        return choice;
    }
    void timed_notice(const dw4::engine::timed::Rules& rules, std::uint8_t notice) override {
        if (!notice) challenge_menu.weekly = rules;
        else {
            challenge_menu.offer = rules;
            challenge_menu.notice = notice;
        }
    }
    void timed_clock(std::uint32_t minutes, std::uint32_t seconds) override {
        challenge_menu.week_minutes = minutes;
        challenge_menu.offer_seconds = seconds;
    }
    bool timed_start(const dw4::engine::timed::Rules& rules) override {
        if (stage_ != "stagml11" || challenge.active()) return false;
        challenge.rules = rules;
        challenge.phase = dw4::engine::timed::Phase::departing;
        context = rules.kind == dw4::engine::timed::Kind::weekly && rules.course < 7 ? 2 * rules.course : 0;
        go_stage_ = rules.first();
        go_at_ = frame_ + 3;
        return true;
    }
    std::uint64_t context = 0x1234;
    std::uint64_t session_context_hash() const override { return context; }
    std::uint8_t alive_mask() const override { return std::uint8_t(present_ & ~dead); }
    std::uint8_t present_mask() const override { return present_; }
    std::vector<std::uint8_t> carry(int slot) const override {
        std::vector<std::uint8_t> bytes{std::uint8_t(slot), 0xC0, 0xDE};
        if (const auto id = who[std::size_t(slot & 3)]) bytes.push_back(id);
        return bytes;
    }
    std::optional<SplitInfo> take_split() override { return std::exchange(split_, std::nullopt); }
    dw4::engine::StoryValues story_values() const override { return story; }
    PresenceFacts presence(int slot) const override {
        PresenceFacts f;
        f.in_stage = !pending_ && !figure_gone;
        f.x = figure_x ? *figure_x : figure_walk ? float(frame_) * *figure_walk : float(state_ & 0xFF);
        f.z = float(slot);
        f.level = own_level;
        f.max_hp = 50;
        f.hp = figure_hp.value_or(f.max_hp);
        f.clip = figure_clip;
        f.clip_loops = figure_clip_loops;
        f.gesture = figure_gesture;
        f.weapon = "w_test01";
        f.busy = figure_busy;
        f.figure_hidden = figure_hidden;
        return f;
    }
    // The level sync: the level this engine's player has (every slot's here;
    // the session reads only its own), lowered at once by the order's rule
    // (Engine::wanted_level_cap); the real engine waits for a safe step.
    int own_level = 3;
    dw4::engine::GuestLevel guest_level() const override { return guest_level_; }
    dw4::engine::BonusRates bonus_rates() const override { return bonus_; }
    LevelFacts level_facts(int slot) const override {
        const auto& order = guest_level_;
        const bool capped = !order.none() && slot != order.host && (own_level > order.cap || (order.flags & dw4::engine::GuestLevel::gear_for_all));
        return {own_level, capped ? order.cap : 0};
    }
    // Something it wears is too strong for the order's grade (any cap counts here).
    bool strong_items = false;
    int items_capped_at(int slot) const override { return strong_items && level_facts(slot).cap > 0 ? guest_level_.grade : 0; }
    // PRESENCE2's figure facts (round 60); figure_x holds the figure still,
    // figure_walk moves it this far every step (else it follows the state, a
    // new place every step); figure_hidden: the model is not shown (a
    // scene); figure_gone: no figure in the stage (a defeated player's
    // capsule); figure_hp: HP other than the maximum (a script may raise it
    // above); figure_gesture: what EngineHooks::gesture reports.
    std::optional<float> figure_x, figure_walk;
    std::optional<int> figure_hp;
    std::string figure_clip = "waitD";
    bool figure_clip_loops = true;
    dw4::game::GestureShown figure_gesture;
    bool figure_busy = false, figure_hidden = false, figure_gone = false;
    // A departure the stage announces (Engine::take_heading: its NEXTSTAGE
    // is due after a scene; a test sets it, the next step reports it).
    std::optional<HeadingInfo> heading;
    std::optional<HeadingInfo> take_heading() override { return std::exchange(heading, std::nullopt); }
    // Round J (checkpoint tests): a tick state of state_ and frame_, state-safe
    // and past the visit's load end from frame 10; tick_state_throws makes its
    // writer fail as a TickStateError does (a node outside the serializer's lists).
    bool tick_states = false;
    bool tick_state_throws = false;
    int tick_state_hashes = 0;
    bool state_safe() const override { return tick_states && !pending_; }
    bool load_ended() const override { return tick_states && !pending_ && frame_ >= 10; }
    // (With what holds a membership event: a state-safe tick is not always a membership-safe one, e.g. in a scene.)
    std::vector<std::uint8_t> save_tick_state(bool canonical) override {
        (void)canonical;
        if (tick_state_throws) throw std::runtime_error("tick state: a node outside the scene cache");
        auto bytes = serialize();
        bytes.push_back(std::uint8_t(std::int8_t(prompt_owner_)));
        bytes.push_back(leaving_);
        return bytes;
    }
    std::uint64_t tick_state_hash() override {
        if (tick_state_throws) throw std::runtime_error("tick state: a node outside the scene cache");
        ++tick_state_hashes;
        return mix(state_, frame_);
    }
    // The traversal after a step is simulation (Engine::traverse_scene): a step that starts without the last one's goes
    // another way, as a motion that starts one step late. A tick state is taken between a step and its traversal.
    bool traversed_ = true;
    int lost_traversals = 0;
    void traverse_scene() override { traversed_ = true; }
    int tick_state_applies = 0;
    std::string apply_tick_state(std::span<const std::uint8_t> bytes, std::uint8_t authorized_kuzuhamon = 0) override {
        if (!tick_states || bytes.size() < 2) return "unsupported";
        const auto held = bytes.last(2);
        try {
            deserialize(bytes.first(bytes.size() - 2));
            if (kuzuhamon_ != authorized_kuzuhamon) return "permissions";
        } catch (const w::WireError&) {
            return "header";
        }
        prompt_owner_ = std::int8_t(held[0]);
        leaving_ = held[1];
        traversed_ = false;
        ++tick_state_applies;
        return "";
    }

    void step(const std::array<dw4::PadSample, 4>& pads) {
        if (!std::exchange(traversed_, false)) {
            ++lost_traversals;
            state_ = mix(state_, 0xE000);
        }
        ++frame_;
        if (test_busy > 0) --test_busy;
        apply_staff();
        if (home_at_ && frame_ >= home_at_ && !pending_) {
            home_at_ = 0;
            pending_ = "stagml11";
            transition_left_ = transition_steps;
            return;
        }
        if (go_at_ && frame_ >= go_at_ && !pending_) {
            // (Round I1b: the GO's departure ends with its NEXTSTAGE, the stage as named.)
            go_at_ = 0;
            pending_ = go_stage_;
            transition_left_ = transition_steps;
            return;
        }
        if (pending_) {
            // (Online the engine loads in the step after NEXTSTAGE: fast loading, no held field of the module reload. A step over a
            // stage change without a decision has loaded the stage, solo, with whoever stands in the engine.)
            if (barrier_ && --transition_left_ > 0) return;
            if (!barrier_) ++undecided_loads;
            // The load step: the barrier's membership, the new stage, the snapshot.
            stage_ = *pending_;
            pending_.reset();
            ++serial_;
            frame_ = 0;
            prompt_owner_ = -1;
            status_depth_ = 0;
            status_previous_ = 0;
            leaving_ = 0;
            if (barrier_) {
                // The story first (8.5; round I1a: merged, or replaced at the
                // return home and a guest's NEW), as Engine::apply_barrier.
                if (!barrier_->story.empty()) {
                    const auto room = dw4::engine::story::decode_story(barrier_->story, barrier_->story_revision);
                    if (barrier_->story_mode == w::StoryMode::replace) {
                        dw4::engine::story::replace(story, room);
                        ++story_replaces;
                    } else {
                        dw4::engine::story::apply(story, room, {});
                    }
                    ++story_merges;
                }
                present_ = barrier_->present();
                move_players(*barrier_);
                const auto rules = VisitRules::of(*barrier_);
                equip_any_ = rules.equip_any;
                kuzuhamon_ = rules.kuzuhamon;
                bonus_ = rules.bonus;
                guest_level_ = rules.guest_level;
                for (const auto& c : barrier_->co_arrivals) state_ = mix(state_, 0x5000 + c.slot + c.carry.size());
                barrier_.reset();
            }
            state_ = mix(state_, serial_);
            take_load_snapshot();
            return;
        }
        auto masked = pads;
        for (int s = 0; s < 4; ++s)
            if (leaving_ & (1u << s)) masked[std::size_t(s)] = dw4::PadSample{true, {}, {}, 0}; // leaving: neutral and connected (6.5)
        if (stage_ == "stagml11" && identity_ >= 0 && identity_ < 4) {
            const std::uint32_t held = masked[std::size_t(identity_)].buttons;
            const std::uint32_t pressed = held & ~gate_previous;
            gate_previous = held;
            if (gate_menu && (pressed & dw4::pad_button::a)) {
                gate_menu = false;
                ++gate_confirms;
                state_ = mix(state_, 0x8000 + std::uint64_t(gate_point));
                pending_ = gate_target;
                transition_left_ = transition_steps;
                return;
            }
            if (gate_menu && (pressed & dw4::pad_button::b)) {
                gate_menu = false;
                ++gate_cancels;
                state_ = mix(state_, 0x8100);
            }
        }
        for (int s = 0; s < 4; ++s) {
            const auto& p = masked[std::size_t(s)];
            const bool here = (present_ & (1u << s)) != 0;
            if (!here || !p.connected) continue; // absent slots play the neutral pad (6.5)
            state_ = mix(state_, std::uint64_t(s) << 40 | std::uint64_t(p.buttons) << 8 | std::uint64_t(std::uint8_t(std::int8_t(p.left.x * 74.0f))));
        }
        if (prompt_owner_ < 0) {
            for (int s = 0; s < 4; ++s)
                if ((present_ & (1u << s)) && masked[std::size_t(s)].connected && (masked[std::size_t(s)].buttons & kPromptButton)) {
                    prompt_owner_ = s;
                    state_ = mix(state_, 0x6000 + std::uint64_t(s));
                    break;
                }
        } else if (leaving_ & (1u << prompt_owner_)) {
            state_ = mix(state_, 0x6200 + std::uint64_t(prompt_owner_)); // closed as No
            prompt_owner_ = -1;
        } else {
            const int reader = prompt_owner_;
            if (masked[std::size_t(reader)].connected && (masked[std::size_t(reader)].buttons & kAnswerButton)) {
                prompt_owner_ = -1;
                state_ = mix(state_, 0x6100 + std::uint64_t(reader));
            }
        }
        if (status_pages > 0 && std::popcount(unsigned(present_)) == 1) {
            const std::uint32_t held = masked[std::size_t(std::countr_zero(unsigned(present_)))].buttons;
            const std::uint32_t pressed = held & ~status_previous_;
            status_previous_ = held;
            if (status_depth_ == 0 && (pressed & dw4::pad_button::start)) {
                status_depth_ = status_pages;
                ++status_opens;
                state_ = mix(state_, 0xC000);
            } else if (status_depth_ > 0 && (pressed & dw4::pad_button::b)) {
                state_ = mix(state_, 0xC100 + std::uint64_t(--status_depth_));
            }
        }
        const int lead = present_ ? std::countr_zero(unsigned(present_)) : 0;
        // (The first ticks of a visit take no exit: a sealed start repeats the
        // barrier tick's pad for its first d ticks, as the transition steps.)
        if (frame_ >= 16 && masked[std::size_t(lead)].connected && (masked[std::size_t(lead)].buttons & kExitButton)) {
            const auto it = std::find(route.begin(), route.end(), stage_);
            if (it != route.end() && it + 1 != route.end()) {
                pending_ = *(it + 1);
                transition_left_ = transition_steps;
                return;
            }
        }
        if (std::popcount(unsigned(present_)) >= 2)
            for (int s = 0; s < 4; ++s)
                if ((present_ & (1u << s)) && masked[std::size_t(s)].connected && (masked[std::size_t(s)].buttons & kForkButton)) {
                    SplitInfo split{std::uint8_t(1u << s), false, identity_ == s};
                    const std::uint8_t side = split.local_leaves ? split.leavers : std::uint8_t(present_ & ~split.leavers);
                    present_ &= side;
                    state_ = mix(state_, 0x7000 + side);
                    split_ = split;
                    break;
                }
    }
    void replay_step(const std::array<dw4::PadSample, 4>& pads) override {
        ++replayed;
        if (slow_replay && replayed % 64 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(5)); // (more than World's budget of a pass)
        ++audio_steps; // the music position
        step(pads);
        traverse_scene();
    }
    bool restore(std::span<const std::uint8_t> bytes, const VisitRules* rules = nullptr,
                 std::uint8_t authorized_kuzuhamon = 0) override {
        try {
            deserialize(bytes);
        } catch (const w::WireError&) {
            return false;
        }
        if (rules) {
            equip_any_ = rules->equip_any;
            kuzuhamon_ = rules->kuzuhamon;
            bonus_ = rules->bonus;
            guest_level_ = rules->guest_level;
        } else if (kuzuhamon_ != authorized_kuzuhamon) return false;
        traversed_ = true; // (GameEngineLink::restore makes the load step's)
        pending_.reset();
        barrier_.reset();
        split_.reset();
        prompt_owner_ = -1;
        status_depth_ = 0;
        status_previous_ = 0;
        leaving_ = 0;
        take_load_snapshot();
        ++restores;
        staff_waiting_.clear();
        staff_results_.clear();
        staff_ring_ = {};
        return true;
    }
    void set_replay(bool on) override { replay_ = on; }
    void start_online(int slot, std::uint8_t) override { identity_ = slot; }
    void set_split_identity(int slot) override { identity_ = slot; }
    void set_fork_sides(std::span<const w::Fork>) override {}
    void set_barrier(const w::BarrierOk& ok, bool join_redirect = false) override {
        barrier_ = ok;
        last_barrier_settings = ok.settings;
        // Round I1a (19.8.3, M2): a DISSOLVE redirected: the pending stage replaced.
        if ((ok.decision == w::Decision::dissolve || join_redirect) && !ok.redirect_stage.empty() && pending_) {
            pending_ = ok.redirect_stage;
            redirected_point = ok.redirect_point;
        }
        if (ok.decision == w::Decision::dissolve) own_settings_set_back = true;
        if (ok.story_mode == w::StoryMode::replace && ok.wid != 0 && ok.decision != w::Decision::dissolve) host_settings = ok.settings;
    }
    // Round I1a (19.6.5, 19.6.10): HOME for a mask (a fork of exactly the
    // mask, the leavers' copy departs for the lobby) and the local way home.
    void home(std::uint8_t mask) override {
        mask &= present_;
        if (!mask) return;
        state_ = mix(state_, 0x8000 + mask);
        if (mask != present_) {
            SplitInfo split{mask, false, (mask & (1u << identity_)) != 0};
            present_ = split.local_leaves ? mask : std::uint8_t(present_ & ~mask);
            split_ = split;
            if (!split.local_leaves) return;
        }
        // (The departure's records take a while, as the real one's fade:
        // the NEXTSTAGE comes 30 frames later.)
        home_at_ = frame_ + 30;
        ++homes; // (this copy departs)
    }
    bool depart_home() override {
        if (std::popcount(unsigned(present_)) != 1 || !membership_safe() || home_at_) return false;
        ++homes;
        home_at_ = frame_ + 30;
        return true;
    }
    std::uint64_t home_at_ = 0;
    int homes = 0;
    // The stage change the engine stands at leads home instead (GameEngineLink::pending_home).
    bool pending_home() override {
        if (!pending_) return false;
        pending_ = "stagml11";
        redirected_point = 3;
        ++pending_homes;
        return true;
    }
    int pending_homes = 0;
    int undecided_loads = 0; // stage loads without a BARRIER_OK (none in a session but its start's)
    // Round I1b (19.30.7): GO for a mask (the step's GOs together): the slots
    // that are present, not leaving and alive (`dead` marks the fallen) go;
    // the exit's side rule; part of the present slots: a fork, the leavers'
    // copy departs to the stage as named.
    struct GoCall {
        std::uint8_t mask{};
        std::string stage;
        int point{};
        std::uint64_t frame{};
    };
    std::vector<GoCall> go_calls;
    std::uint8_t dead = 0;
    bool go(std::uint8_t mask, const std::string& stage, int point) override {
        go_calls.push_back({mask, stage, point, frame_});
        const std::uint8_t alive = std::uint8_t(present_ & ~dead);
        mask &= std::uint8_t(alive & ~leaving_);
        if (!mask) return false;
        const std::uint8_t leavers = dw4::engine::exit_leavers(present_, alive, mask);
        if (!leavers) return false;
        state_ = mix(state_, 0x9000 + leavers);
        if (leavers != present_) {
            SplitInfo split{leavers, false, (leavers & (1u << identity_)) != 0};
            present_ = split.local_leaves ? leavers : std::uint8_t(present_ & ~leavers);
            split_ = split;
            if (!split.local_leaves) return false;
        }
        go_stage_ = stage;
        go_at_ = frame_ + 30;
        ++gos;
        return true;
    }
    std::uint64_t go_at_ = 0;
    std::string go_stage_;
    int gos = 0;
    // Round I1b's scenario hooks (the TEST event; the session applies them in
    // development builds only): defeat marks the slot fallen, busy keeps the
    // engine not membership-safe for that many steps.
    struct TestCall {
        int slot{};
        w::TestHook hook{};
        int argument{};
        std::uint64_t frame{};
    };
    std::vector<TestCall> test_calls;
    int test_busy = 0;
    void test_hook(int slot, w::TestHook hook, int argument) override {
        test_calls.push_back({slot, hook, argument, frame_});
        if (hook == w::TestHook::defeat) dead = std::uint8_t(dead | (1u << (slot & 3)));
        if (hook == w::TestHook::busy) test_busy = argument;
    }
    // Release 0.2.6, the GM tools: the STAFF events the session passed on
    // (the queue itself is the engine's: online_staff_tests.cpp).
    struct StaffCall {
        std::uint32_t id{};
        int slot{}, op{};
        std::array<std::int32_t, 4> args{};
        std::uint32_t late{};
        std::uint64_t frame{};
        bool replay{}; // a replayed step's (catch-up, resync)
    };
    std::vector<std::pair<std::uint64_t, dw4::engine::BonusRates>> bonus_calls;
    void set_bonus_rates(dw4::engine::BonusRates rates) override {
        bonus_ = rates;
        bonus_calls.emplace_back(frame_, rates);
    }
    std::vector<std::pair<std::uint64_t, dw4::engine::GuestLevel>> level_calls;
    void set_guest_level(const dw4::engine::GuestLevel& level) override {
        guest_level_ = level;
        level_calls.emplace_back(frame_, level);
    }
    void set_equip_any(int slot, bool enabled) override {
        const auto bit = std::uint8_t(1u << slot);
        equip_any_ = std::uint8_t(enabled ? equip_any_ | bit : equip_any_ & ~bit);
    }
    void set_kuzuhamon(int slot, bool enabled) override {
        const auto bit = std::uint8_t(1u << slot);
        kuzuhamon_ = std::uint8_t(enabled ? kuzuhamon_ | bit : kuzuhamon_ & ~bit);
    }
    std::vector<StaffCall> staff_calls;
    dw4::engine::SpawnRead spawn_read = dw4::engine::SpawnRead::present;
    std::vector<int> spawn_reads;
    dw4::engine::SpawnRead prepare_spawn(int monster) override {
        spawn_reads.push_back(monster);
        return spawn_read;
    }
    void staff(const w::Event& event, std::uint32_t late) override {
        staff_calls.push_back({event.staff_id, event.slot, event.staff_op, event.staff_args, late, frame_, replay_});
        state_ = mix(state_, 0xA000 + event.staff_id);
        // (GM4: as Engine::online_staff, an op for a slot that is not here is
        // answered moved at once; the others wait for a step.)
        if (!(present_ & (1u << (event.slot & 3)))) {
            staff_results_.push_back({event.slot, {event.staff_id, std::uint8_t(dw4::engine::StaffResult::moved), 0, 0}, event.staff_op});
            return;
        }
        staff_waiting_.push_back(
            {event.slot, {event.staff_id, std::uint8_t(dw4::engine::StaffResult::applied), 0, event.staff_args[0]}, event.staff_op});
    }
    // GM4: the waiting ops apply at the next step outside a stage change
    // (value = the op's a) while staff_hold is off (a slot that is not
    // staff-safe, e.g. its Device Folder open); a restore is a fresh engine.
    bool staff_hold = false;
    std::vector<StaffFinished> staff_waiting_, staff_results_;
    std::vector<StaffFinished> take_staff_results() override { return std::exchange(staff_results_, {}); }
    // The 0.2.6 security round (relay-1, Engine::staff_hand_back): the slot's
    // waiting ops end as moved, in queue order.
    int staff_hand_back(int slot) override {
        int count = 0;
        for (auto it = staff_waiting_.begin(); it != staff_waiting_.end();) {
            if ((it->slot & 3) != slot) {
                ++it;
                continue;
            }
            staff_results_.push_back({it->slot, {it->done.id, std::uint8_t(dw4::engine::StaffResult::moved), 0, 0}, it->op});
            it = staff_waiting_.erase(it);
            ++count;
        }
        return count;
    }
    // (GM4's review: the engine's ring, the last 16 final results per slot; a
    // restore starts empty, as the fake's visit-start snapshots hold none.)
    std::array<std::vector<StaffFinished>, 4> staff_ring_;
    std::vector<StaffFinished> staff_finished(int slot) const override {
        return slot >= 0 && slot <= 3 ? staff_ring_[std::size_t(slot)] : std::vector<StaffFinished>{};
    }
    void apply_staff() {
        if (staff_hold || pending_ || staff_waiting_.empty()) return;
        for (auto& r : staff_waiting_) {
            state_ = mix(state_, 0xB000 + r.done.id);
            staff_results_.push_back(r);
            auto& ring = staff_ring_[std::size_t(r.slot & 3)];
            ring.push_back(r);
            if (ring.size() > 16) ring.erase(ring.begin());
        }
        staff_waiting_.clear();
    }
    std::optional<int> redirected_point;
    bool own_settings_set_back = false;
    std::optional<w::Settings> host_settings;
    w::Settings last_barrier_settings;
    // The travel JOIN (protocol 55; the placement itself: online_tests.cpp):
    // a spawn next to a slot waits until a member there is ready, here
    // spawn_ready_after ticks after the JOIN's tick (every machine alike: the
    // same JOIN, the same ticks), at most engine::kJoinSpawnWaitTicks.
    std::uint32_t spawn_ready_after = 0;
    struct Joined {
        int slot, spawn;
        std::uint64_t frame;
    };
    std::vector<Joined> joined;
    bool join_spawn_waits(int spawn, std::uint32_t waited) const override {
        return spawn >= 0 && spawn <= 3 && waited < std::min(spawn_ready_after, dw4::engine::kJoinSpawnWaitTicks);
    }
    bool join_player(int slot, std::span<const std::uint8_t> carry, int point, int spawn, bool granted = false) override {
        if (carry.empty()) return false; // (a carry the engine cannot read)
        present_ |= std::uint8_t(1u << slot);
        who[std::size_t(slot & 3)] = carried(carry);
        equip_any_ &= std::uint8_t(~(1u << slot)); // (the JOIN names the joiner's own)
        set_kuzuhamon(slot, granted);
        state_ = mix(mix(state_, 0x1000 + std::uint64_t(slot) + std::uint64_t(point)), carry.size());
        if (spawn != w::kSpawnEntrance) state_ = mix(state_, 0x5000 + std::uint64_t(spawn)); // (the spot next to the member)
        joined.push_back({slot, spawn, frame_});
        return true;
    }
    void remove_player(int slot) override {
        present_ &= std::uint8_t(~(1u << slot));
        kuzuhamon_ &= present_;
        leaving_ &= std::uint8_t(~(1u << slot));
        state_ = mix(state_, 0x2000 + std::uint64_t(slot));
    }
    void mark_leaving(int slot) override {
        if (!(present_ & (1u << slot)) || (leaving_ & (1u << slot))) return;
        leaving_ |= std::uint8_t(1u << slot);
        state_ = mix(state_, 0x4000 + std::uint64_t(slot));
    }
    int intents = 0; // INTENT events applied
    void intent(int slot, w::IntentKind kind, int argument) override {
        ++intents;
        state_ = mix(state_, 0x3000 + slot * 16 + int(kind) + argument);
        // (A fallen member that gives up forks off alone, Engine::online_split: nobody lives in its copy, the game over runs.)
        const std::uint8_t own = std::uint8_t(1u << (slot & 3));
        if (kind != w::IntentKind::give_up || !(present_ & own) || !(dead & own) || present_ == own) return;
        split_ = SplitInfo{own, false, identity_ == slot};
        present_ = split_->local_leaves ? own : std::uint8_t(present_ & ~own);
    }
    void set_view_slot(int) override {}
};

// One client: engine, session and the host loop's own 59.94 Hz clock.
struct Client {
    std::string name;
    Engine engine;
    std::unique_ptr<Session> session;
    double accumulator = 0;
    // The buttons this client holds in a step (stage, mode and tick known).
    std::function<std::uint32_t(const Client&)> input;
    // What the host does after each step (game_main.cpp observe_step).
    std::function<void(Client&)> stepped;
    int steps = 0;
    std::uint64_t pictures = 0;
    // What the pass's picture gives present_scene as its accumulator
    // (Session::present_accumulator, as game_main.cpp does).
    double present = 0;
    // What a step plays, called before the engine runs it (the session's tick is the step's).
    std::function<void(const Client&, const std::array<dw4::PadSample, 4>&)> played;
    // Between the engine's step and the session's after_step, where the game
    // looks at its gestures.
    std::function<void(Client&)> figures;
    // Only opt-in clients draw from disposable predictions. The real
    // session still works against engine, the authoritative fake.
    std::uint64_t guesses = 0, reused = 0;
    std::function<void(std::uint32_t, const std::array<dw4::PadSample, 4>&)> guessed;

    void frame(double now, double elapsed) {
        session->poll(now);
        if (session->take_engine_replaced()) accumulator = 0;
        accumulator += elapsed;
        int host = 0;
        while (accumulator >= kFieldSeconds && host < 4) {
            accumulator -= kFieldSeconds;
            ++host;
        }
        if (session->paces()) accumulator = 0;
        const int n = session->steps_allowed(host, elapsed);
        const auto read = [&] { return dw4::PadSample{true, {0.25f, 0}, {}, input ? input(*this) : 0u}; };
        const bool sampling = session->rollback_active();
        dw4::PadSample sample{};
        if (sampling) {
            sample = read();
            session->sample_pass(sample, now);
        }
        int real = 0;
        for (int i = 0; i < n; ++i) {
            if (!session->step_ready()) break;
            const auto local = sampling ? sample : read();
            if (i > 0) engine.traverse_scene();
            const auto pads = session->before_step(local, now);
            if (played) played(*this, pads);
            engine.step(pads);
            if (figures) figures(*this);
            session->after_step(now);
            if (stepped) stepped(*this);
            ++steps;
            ++real;
        }
        if (session->rollback_active()) {
            engine.traverse_scene();
            auto& costs = session->rollback_cost();
            for (int i = 0; i < real; ++i) costs.step(0.08);
            if (real) costs.commit(0.03);
            const auto before = guesses;
            if (!session->rollback_redraw()) {
                session->rollback_reuse();
                ++reused;
            } else {
                Engine picture = engine;
                for (;;) {
                    const auto tick = session->rollback_shown();
                    const auto hold = picture.pending_stage() ? Hold::gate : picture.split_ ? Hold::fork : Hold::none;
                    const auto pads = session->next_guess(hold);
                    if (!pads) break;
                    if (guessed) guessed(tick, *pads);
                    picture.step(*pads);
                    picture.traverse_scene();
                    costs.step(0.08);
                    ++guesses;
                }
            }
            present = session->present_accumulator(accumulator);
            session->presented(now);
            const auto predicted = guesses - before;
            const auto ms = real * 0.08 + (real ? 0.03 : 0) + double(predicted) * 0.08 + (predicted ? 0.05 : 0);
            session->rollback_end_pass(elapsed, elapsed * 1000, ms);
            if (predicted) {
                costs.restore(0.05);
                session->rollback_restored();
            }
            session->poll(now);
            return;
        }
        present = session->present_accumulator(accumulator);
        session->poll(now);
        engine.traverse_scene(); // (the pass's picture)
    }
};

class Hub {
public:
    struct Conn {
        std::unique_ptr<Transport> pipe;
        std::uint32_t member = 0;
        bool hello = false;
        std::string line;
        w::FrameReader reader;
        std::deque<std::pair<double, std::vector<std::uint8_t>>> inbound, outbound; // (due time, bytes)
        bool dropped = false;
    };
    struct Member {
        std::uint32_t id = 0;
        std::string name;
        std::uint8_t travel_spawn = w::kSpawnEntrance; // JT4: the travel's JOIN stamps this spawn (the host's slot)
        std::uint32_t inst = 0;
        int slot = 0;
        Conn* conn = nullptr;
        std::uint32_t observing = 0; // instance being caught up on
        int observe_slot = 0;
        int old_slot = 0;            // its slot in the group it arrived with (a fallback's slot map)
        std::string arrived_to;      // the stage it arrived for (a fallback's; a traveller joins another one)
        std::vector<std::uint8_t> carry;
        std::optional<w::Barrier> parked;
        double parked_at = 0;
        double last_wait = -10;
        bool lagging = false;
        bool resyncing = false;
        std::uint32_t parent_inst = 0; // the instance before its last fork
        bool apart = false; // its barrier is of another timeline than its stage group's
    };
    struct Instance {
        std::uint32_t id = 0, visit = 0;
        std::string stage;
        std::map<int, std::uint32_t> slots; // slot -> member
        bool hub = false;
        bool sealed = false;
        std::vector<std::uint8_t> snapshot;
        std::uint8_t kuzuhamon_start = 0; // the relay's view, never read from the snapshot
        std::map<std::uint32_t, w::TickBody> log; // ticks since the snapshot
        double s0 = 0;                      // S(t) = s0 + t * field
        std::uint32_t next_seal = 0;
        std::optional<std::uint32_t> lead_from; // sealing ends before this tick (one member left)
        std::map<std::uint32_t, std::map<int, w::WirePad>> pads; // tick -> slot -> pad
        std::map<int, w::WirePad> last;
        std::map<int, int> fills;
        // Hub::late_presses: the newest tick a slot's pad came for (in time or late), its last sealed buttons and those late pads bring.
        struct Late {
            std::uint32_t newest = 0;
            std::uint16_t sealed = 0, carry = 0;
        };
        std::map<int, Late> late;
        std::map<std::uint32_t, std::vector<w::Event>> events; // tick -> events
        std::set<std::uint32_t> observers;
        std::optional<std::uint32_t> pending_joiner;
        double joiner_asked_at = 0;
        std::optional<std::pair<std::uint8_t, std::uint8_t>> pending_home; // JOIN_REQ home asked of the solo leader: mask, reason
        std::optional<w::Event> pending_go;                               // round I1b: JOIN_REQ go asked of the solo leader
        std::vector<w::Event> pending_staff;                              // 0.2.6 GM: JOIN_REQ staff asked of the solo leader
        std::map<std::uint32_t, std::map<std::uint32_t, std::uint64_t>> netfp; // tick -> member -> hash
        std::map<std::uint32_t, std::uint64_t> snaphash; // member -> hash
        std::set<std::uint32_t> splits;                  // fork ticks already processed
        std::map<int, std::uint32_t> leave_at;           // slot -> its LEAVE's tick (sealed through it)
        std::uint8_t present() const {
            std::uint8_t m = 0;
            for (const auto& [s, _] : slots) m |= std::uint8_t(1u << s);
            return m;
        }
        w::Mode mode() const { return hub ? w::Mode::hub : slots.size() >= 2 || sealed ? w::Mode::sealed : w::Mode::solo; }
    };

    double latency = 0.02; // one way
    double jitter = 0.0;   // extra one-way delay, uniform in [0, jitter], order kept (TCP)
    std::uint64_t jitter_state = 88172645463325252ull;
    double delay_of(std::deque<std::pair<double, std::vector<std::uint8_t>>>& queue, double now) {
        jitter_state ^= jitter_state << 13;
        jitter_state ^= jitter_state >> 7;
        jitter_state ^= jitter_state << 17;
        const double extra = jitter * double(jitter_state % 10000) / 10000.0;
        const double due = now + latency + extra;
        return queue.empty() ? due : std::max(due, queue.back().first);
    }
    int suggested_delay = 3;
    // Late pads as SEAMLESS.md 6.4 has them: a press is not lost with a late pad. Its buttons go with the next sealed pad, and a
    // missing pad is filled with the newest one, in time or late. (Off: a late pad is dropped.)
    bool late_presses = false;
    bool answer_barriers = true;
    // Round I1b, the arrival prompt: the rows PLAN is answered with (none:
    // nothing to choose) and a barrier from a hub stage without a plan is
    // held for (BARRIER_WAIT choice + OPTIONS); PLANs dropped unanswered
    // (W2b's hook); what came.
    std::optional<w::Options> prompt;
    bool drop_plans = false;
    std::vector<w::Plan> plans;
    std::vector<w::PromptChoice> choices;
    std::vector<std::uint16_t> barrier_plans; // the plan id of every BARRIER from a hub stage into a field
    std::vector<std::pair<std::string, w::Barrier>> barriers; // every BARRIER that came (member name, message)
    int barriers_apart = 0;                                   // those of another timeline (RoomHub.BarrierApart)
    int unjoined_barriers = 0;                                // those of joiners whose JOIN no engine applied (RoomHub.TakeUnjoined)
    std::set<std::uint32_t> prompt_held;
    // Round 026's JT4: a CHOICE recorded but not decided (the test holds the
    // barrier itself, e.g. with a boss question, and calls decide); the
    // BARRIER_CHOICE answers that came; the notice and names the next
    // decision carries (then none again).
    bool hold_choices = false;
    std::vector<w::BarrierChoice> boss_choices;
    w::Notice next_notice = w::Notice::none;
    std::vector<std::string> next_names;
    // JT4: a CHOICE travel to a row in travel_to (wid -> instance id) joins
    // that instance wherever it plays, next to its lowest slot (the host),
    // as JT3's relay does; the arrival's BARRIER_OK keeps the arrival stage
    // (the joiner's own fallback load) and the state is the target's.
    std::map<std::uint32_t, std::uint32_t> travel_to;
    std::map<std::uint32_t, std::uint32_t> traveling; // member -> instance
    double co_arrival_hold = 3.0;
    // Round 60: WELCOME announces PRESENCE2 (a hub of this round), and what came.
    bool presence_v2 = false;
    // Round J: WELCOME's flag 4 (this hub takes STATEHASH) and the reports that came (member name, report).
    bool checkpoints = false;
    std::vector<std::pair<std::string, w::StateHash>> statehashes;
    // Protocol 48: the checkpoint uploads that began (member name, tick) and every NETFP (member name, report).
    std::vector<std::pair<std::string, std::uint32_t>> uploads;
    std::vector<std::pair<std::string, w::NetFp>> netfps;
    // Protocol 48, the joiner's side: with checkpoint_joins a JOIN asks the
    // target's lowest member for a checkpoint and the joiner's state is that
    // checkpoint (codec 2: the load ticks [0, K), the tick state of T, the
    // ticks from T) once its upload is complete; every READY is noted.
    bool checkpoint_joins = false;
    struct StoredUpload {
        std::uint32_t visit{}, tick{}, load_end{}, total{};
        std::uint64_t hash{};
        std::vector<std::uint8_t> bytes;
    };
    std::map<std::uint32_t, StoredUpload> stored_checkpoints, running_uploads; // instance -> upload
    std::map<std::uint32_t, std::vector<std::uint32_t>> checkpoint_waiters;     // instance -> joiners
    struct ReadySeen {
        std::string name;
        std::uint32_t tick{};
        std::uint64_t fingerprint{};
        bool from_checkpoint{};
    };
    std::vector<ReadySeen> readies;
    // CHECKPOINT_ASK to a member (a join's ask: its next state-safe tick).
    void ask_checkpoint(const std::string& name, double now) {
        for (auto& [id, m] : members)
            if (m.name == name && instances.contains(m.inst))
                send(id, w::Type::checkpoint_ask, w::encode(w::CheckpointAsk{m.inst, instances[m.inst].visit, 0, 0}), now);
    }
    // A joiner's first READYs answered with its whole state again, as the relay answers a READY mismatch.
    int refuse_ready = 0, ready_refused = 0;
    std::vector<std::pair<std::uint32_t, w::Frame>> waiting_readies;
    bool hold_joins = false;   // a joiner's READY gets no JOIN (the relay asks a solo leader who reaches the exit first)
    double target_left_delay = 0; // the answer to a joiner whose target left takes this long (the relay decides the target first)
    std::map<std::uint32_t, double> joining_until; // meanwhile its own BARRIER counts for nothing (the relay: barrier_while_parked)
    int barriers_while_joining = 0;
    double welcome_delay = 0;  // WELCOME this much later than the OK line
    // Protocol 55 (the 0.2.6 travel): the spawn byte of the JOINs this hub
    // stamps (w::kSpawnEntrance a walk-in, 0-3 next to that slot) and the
    // tick of the last one.
    std::uint8_t join_spawn = w::kSpawnEntrance;
    std::uint32_t last_join_tick = 0;
    std::uint64_t presence_frames = 0, presence2_frames = 0, unknown_frames = 0; // (unknown: PRESENCE2 without presence_v2)
    std::vector<w::Presence> presence2_seen; // every PRESENCE2 that came, its member set
    double state_delay = 0.0; // extra delay of STATE_DATA (a slow state transfer)
    double state_pacing = 0.0; // STATE_DATA paced like the relay's state delivery: sent this much later, LIVE ticks go first
    std::vector<std::tuple<double, std::uint32_t, std::vector<std::uint8_t>>> paced_state;
    double wait_hold = 0.0;   // a field barrier is held this long with BARRIER_WAIT every second (a join hold), then decided
    std::vector<std::string> log_lines;
    std::map<std::uint32_t, Member> members;
    std::map<std::uint32_t, Instance> instances;
    std::vector<std::unique_ptr<Conn>> conns;
    std::uint32_t next_inst = 100;
    std::uint64_t netfp_compared = 0, netfp_mismatches = 0, late_pads = 0, fills_total = 0, splits = 0, snaphash_mismatches = 0, reassigns = 0;
    std::map<std::uint32_t, std::uint64_t> input_frames, input_pads; // INPUT frames and the pads in them, per member
    double last_ping = 0;
    std::uint32_t ping_nonce = 0;
    // The room story (8.3-8.6).
    dw4::engine::RoomStory room_story;
    dw4::engine::story::StoryLines story_lines;
    dw4::engine::StoryKeys dropped;
    bool owner_away = false; // with the drop policy: pending values are refused and recorded in `dropped`
    bool not_started = false; // the owner has no story yet (8.6): refused not_started and recorded in `dropped`
    bool story_lost = false; // STORY frames are counted and then lost (no merge, no answer), as on a dying connection
    int story_wait = 0;      // the next STORY frames are answered "wait" for every key (a visit too young, 8.7)
    int story_queued = 0;    // the next STORY frames are answered "queued" for every key (earned, merged later; round G-core)
    int stories = 0, story_acks = 0;
    std::string refuse_hello; // the answer to every HELLO ("ERR ticket\n"; empty: OK)
    // Round I1a: every BARRIER_OK passes shape_ok (a test makes it a world
    // decision: wid, host, arrival, owner, story mode, settings, redirect).
    std::function<void(std::uint32_t member, w::BarrierOk&)> shape_ok;
    std::set<std::uint32_t> kuzuhamon_members;
    void stamp_permissions(w::BarrierOk& ok, std::uint32_t member) {
        auto it = instances.find(ok.new_inst);
        if (it != instances.end()) {
            for (const auto& [slot, id] : it->second.slots)
                if (kuzuhamon_members.contains(id)) ok.kuzuhamon |= std::uint8_t(1u << slot);
        }
        if (kuzuhamon_members.contains(member)) ok.kuzuhamon |= std::uint8_t(1u << ok.own_slot);
        if (shape_ok) shape_ok(member, ok);
        if (ok.decision == w::Decision::new_instance && it != instances.end()) it->second.kuzuhamon_start = ok.kuzuhamon;
    }
    w::BarrierOk with_story(w::BarrierOk ok, std::uint32_t member) {
        ok.story_revision = room_story.revision;
        ok.story = dw4::engine::story::encode_story(room_story);
        stamp_permissions(ok, member);
        if (ok.wid != 0) world_host = ok.host;
        return ok;
    }
    // The instance's host as the answers name it, and how often its barrier
    // had nobody of its stage group alive (decide): its defeat, for the relay
    // the end of the instance.
    std::uint32_t world_host = 0;
    int hosts_defeated = 0;
    void broadcast_story(double now) {
        w::StoryAck ack{room_story.revision, dw4::engine::story::encode_story(room_story), 0, {}};
        for (auto& [id, _] : members) send(id, w::Type::story_ack, w::encode(ack), now);
    }
    // Round I1a: the last STORY's owner key, the INTENT leaves, the wid the
    // next WELCOME of a member names (0: the relay knows none).
    std::uint32_t last_story_owner = 0;
    std::vector<w::Story> story_frames; // every STORY that came (its owner key and delta)
    int leave_intents = 0;
    // Round I1b (moderation): the INSTANCE_OPs and REPORTs that came, and the
    // JOIN_ATs (a JOIN_REQ home answered or not).
    std::vector<std::pair<std::uint32_t, w::InstanceOp>> instance_ops;
    std::vector<std::pair<std::uint32_t, w::Report>> reports;
    std::vector<std::pair<std::uint32_t, w::ChatSend>> chat_sends; // release 0.2.6: the chat lines that came (member, line)
    std::vector<w::StaffLoaded> staff_loads;
    std::vector<std::pair<std::string, w::StaffDoneMsg>> staff_dones; // release 0.2.6 (GM4): STAFF_DONE as received (member name, message)
    // Release 0.2.6: the PARTY_OPs that came (member, op); with party_at_connect
    // every WELCOME ends with the member's PARTY_STATE in `party_states` (the
    // empty one without an entry), as the relay since W-R1.
    std::vector<std::pair<std::uint32_t, w::PartyOp>> party_ops;
    bool party_at_connect = false;
    std::map<std::uint32_t, w::PartyState> party_states;
    int join_ats = 0;
    // Protocol 62: every GESTURE that came (member name, message); what a
    // member's stage group was told last;
    // `gesture_refusal`: every start is refused with this reason; old_games:
    // the members with a game of protocol 61.
    struct GestureTold {
        std::uint32_t inst{}, visit{};
        int slot{};
        std::uint8_t op{}, gesture{};
        std::uint32_t tick{};
        bool operator==(const GestureTold&) const = default;
    };
    std::vector<std::pair<std::string, w::GestureWire>> gestures;
    std::map<std::uint32_t, GestureTold> gesture_told;
    std::uint8_t gesture_refusal = 0;
    std::set<std::uint32_t> old_games;
    int gestures_stale = 0, gesture_frames = 0;
    const GestureTold* gesture_of(const Member& m) const {
        const auto told = gesture_told.find(m.id);
        const auto inst = instances.find(m.inst);
        if (told == gesture_told.end() || inst == instances.end()) return nullptr;
        return told->second.inst == m.inst && told->second.visit == inst->second.visit && told->second.slot == m.slot ? &told->second : nullptr;
    }
    void tell_gesture(std::uint32_t to, const Member& of, std::uint8_t op, std::uint8_t gesture, std::uint32_t tick, double now) {
        if (to == of.id || old_games.contains(to)) return;
        ++gesture_frames;
        send(to, w::Type::gesture_of, w::encode(w::GestureOf{of.id, std::uint8_t(of.slot), op, gesture, of.inst, instances[of.inst].visit, tick, 0}), now);
    }
    // What stays of the others (stop: also that nothing does).
    void tell_what_stays(const Member& to, bool stop, double now) {
        const auto& inst = instances[to.inst];
        for (const auto& [slot, id] : inst.slots) {
            const auto& of = members[id];
            if (const auto* g = gesture_of(of); g && g->op == 2) tell_gesture(to.id, of, g->op, g->gesture, g->tick, now);
            else if (stop) tell_gesture(to.id, of, 0, 0, inst.next_seal, now);
        }
    }
    void on_gesture(Member& m, const w::GestureWire& g, double now) {
        gestures.emplace_back(m.name, g);
        const auto it = instances.find(m.inst);
        // (After a fork the frames in flight name the old id.)
        const bool own = it != instances.end() && (g.inst == m.inst || (m.parent_inst != 0 && g.inst == m.parent_inst)) && g.visit == it->second.visit;
        if (!own || it->second.hub || m.parked ||
            g.tick > (it->second.sealed ? it->second.next_seal : std::uint32_t(it->second.log.size()) + 30) + 119) {
            ++gestures_stale;
            return;
        }
        if (g.op != 0 && gesture_refusal) {
            send(m.id, w::Type::gesture_of, w::encode(w::GestureOf{m.id, std::uint8_t(m.slot), w::GestureOf::refused, g.gesture, m.inst, g.visit, g.tick, gesture_refusal}), now);
            return;
        }
        const auto* told = gesture_of(m);
        if (g.op == 0) {
            if (!told) return;
            gesture_told.erase(m.id);
        } else {
            const GestureTold next{m.inst, g.visit, m.slot, g.op, g.gesture, g.tick};
            if (told && *told == next) return;
            gesture_told[m.id] = next;
        }
        for (const auto& [slot, id] : it->second.slots) tell_gesture(id, m, g.op, g.gesture, g.tick, now);
    }
    // RUN_TOTALS, as DW4Online.Relay/World/Gestures.cs passes it on: to the
    // others of the stage group whose game knows it. All that came: run_totals.
    std::vector<std::pair<std::string, w::RunTotals>> run_totals;
    std::vector<std::vector<std::uint8_t>> challenge_ops, challenge_marks;
    std::vector<w::Type> challenge_order;
    std::set<std::uint32_t> no_run_totals; // members with an older game
    void on_run_totals(Member& m, w::RunTotals row, double now) {
        run_totals.emplace_back(m.name, row);
        const auto it = instances.find(m.inst);
        if (it == instances.end() || it->second.hub || row.visit != it->second.visit || (row.inst != m.inst && (m.parent_inst == 0 || row.inst != m.parent_inst))) return;
        row.inst = m.inst;
        for (const auto& [slot, id] : it->second.slots)
            if (id != m.id && !no_run_totals.contains(id)) send(id, w::Type::run_totals_of, w::encode(w::RunTotalsOf{m.id, std::uint8_t(m.slot), row}), now);
    }
    std::map<std::uint32_t, std::uint32_t> welcome_wid;
    std::uint8_t welcome_box = 1; // the box every WELCOME names
    std::set<std::uint32_t> wid_forgotten; // members whose next WELCOME is not resumable (the relay restarted, or the link was away too long)
    std::vector<std::pair<std::string, w::Resume>> resumes; // RESUME as received (member name, message)
    void on_story(Member& m, const w::Story& s, double now) {
        ++stories;
        last_story_owner = s.owner;
        story_frames.push_back(s);
        if (story_lost) return;
        w::StoryAck answer{0, {}, w::StoryAck::answer, {}};
        using K = dw4::engine::StoryRefused::Kind;
        bool changed = false;
        if (story_wait > 0 || story_queued > 0) {
            const auto reason = story_wait > 0 ? dw4::engine::StoryRefusal::wait : dw4::engine::StoryRefusal::queued;
            if (story_wait > 0) --story_wait;
            else --story_queued;
            const auto wait = [&](K kind, std::int32_t index) { answer.refused.push_back({kind, index, reason}); };
            if (s.delta.phase) wait(K::phase, s.delta.phase);
            for (const auto f : s.delta.flags) wait(K::flag, f);
            for (const auto k : s.delta.folder) wait(K::folder, k);
            for (const auto& g : s.delta.counters) wait(K::counter, g.counter);
        } else if (owner_away || not_started) {
            const auto why = not_started ? dw4::engine::StoryRefusal::not_started : dw4::engine::StoryRefusal::owner_away;
            const auto refuse = [&](K kind, std::int32_t index) { answer.refused.push_back({kind, index, why}); };
            if (s.delta.phase) {
                refuse(K::phase, s.delta.phase);
                dropped.flags.push_back(dw4::engine::story::phase_flags()[std::size_t(s.delta.phase - 1)]);
            }
            for (const auto f : s.delta.flags) {
                refuse(K::flag, f);
                if (std::find(dropped.flags.begin(), dropped.flags.end(), f) == dropped.flags.end()) dropped.flags.push_back(f);
            }
            for (const auto k : s.delta.folder) {
                refuse(K::folder, k);
                if (std::find(dropped.folder.begin(), dropped.folder.end(), k) == dropped.folder.end()) dropped.folder.push_back(k);
            }
            for (const auto& g : s.delta.counters) {
                refuse(K::counter, g.counter);
                if (std::find(dropped.counters.begin(), dropped.counters.end(), g.counter) == dropped.counters.end()) dropped.counters.push_back(g.counter);
            }
        } else {
            auto r = dw4::engine::story::merge(room_story, s.delta, 0, story_lines);
            answer.refused = r.refused;
            changed = r.changed;
            room_story = r.story;
        }
        answer.revision = room_story.revision;
        answer.story = dw4::engine::story::encode_story(room_story);
        send(m.id, w::Type::story_ack, w::encode(answer), now);
        ++story_acks;
        if (changed) {
            log_lines.push_back("story " + m.name + " -> revision " + std::to_string(room_story.revision));
            broadcast_story(now);
        }
    }

    std::unique_ptr<Transport> connect(std::uint32_t member, const std::string& name) {
        auto pipe = make_memory_pipe();
        auto conn = std::make_unique<Conn>();
        conn->pipe = std::move(pipe.server);
        conn->member = member;
        auto& m = members[member];
        m.id = member;
        m.name = name;
        m.conn = conn.get();
        conns.push_back(std::move(conn));
        return std::move(pipe.client);
    }
    void drop(std::uint32_t member) {
        auto& m = members[member];
        if (m.conn) {
            m.conn->dropped = true;
            m.conn->pipe->close();
        }
        m.conn = nullptr;
    }

    void send(std::uint32_t member, w::Type type, const std::vector<std::uint8_t>& payload, double now) {
        auto it = members.find(member);
        if (it == members.end() || !it->second.conn || !it->second.conn->hello) return; // nothing before the OK line
        auto& queue = it->second.conn->outbound;
        queue.emplace_back(delay_of(queue, now), w::encode_frame(type, payload));
    }
    void send_ticks(std::uint32_t member, w::Type type, const Instance& inst, std::uint32_t first, std::vector<w::TickBody> ticks, double now) {
        send(member, type, w::encode(w::Ticks{inst.id, inst.visit, first, std::move(ticks)}), now);
    }

    // The relay takes a member that does not resume out of whatever it is in
    // (WorldHub.Connect: RoomHub.DetachLocked, then slot 0 of a new hub
    // instance): a sealed group with others gets its LEAVE, a join or a
    // co-arrival that runs is given up. (Before, the member kept its slot here:
    // the next barrier's slot map fitted its engine, which the relay's does not.)
    void take_out(Member& m) {
        for (auto& [id, inst] : instances) {
            inst.observers.erase(m.id);
            if (inst.pending_joiner == m.id) inst.pending_joiner.reset();
        }
        for (auto& [id, waiters] : checkpoint_waiters) std::erase(waiters, m.id);
        std::erase_if(pending_co_arrival, [&](const auto& p) { return p.second == m.id; });
        if (auto it = instances.find(m.inst); it != instances.end()) {
            auto& inst = it->second;
            if (const auto at = inst.slots.find(m.slot); at != inst.slots.end() && at->second == m.id) {
                if (inst.sealed && inst.slots.size() >= 2) {
                    if (!inst.leave_at.contains(m.slot)) stamp_leave(m.id);
                } else {
                    inst.slots.erase(at);
                    if (inst.slots.empty()) inst.sealed = false;
                }
            }
        }
        m.parked.reset();
        m.observing = 0;
        m.resyncing = false;
        m.inst = 0;
        m.slot = 0;
    }

    // A join of `target` ends without its JOIN: the member plays its own load of the stage it arrived for, as NEW.
    void end_join(Instance& target, std::uint32_t joiner, double now) {
        auto& m = members[joiner];
        auto& own = new_instance(m.arrived_to, 1); // (RoomHub.FallbackNew: the stage of its own load, not the target's)
        own.slots[0] = joiner;
        w::BarrierOk ok;
        ok.inst = target.id;
        ok.visit = target.visit;
        ok.decision = w::Decision::new_instance;
        ok.new_inst = own.id;
        ok.new_visit = 1;
        ok.stage = m.arrived_to;
        ok.own_slot = 0;
        ok.slot_map[std::size_t(m.old_slot)] = 0;
        ok.mode = w::Mode::solo;
        ok.notice = w::Notice::hold_expired;
        stamp_permissions(ok, joiner);
        send(joiner, w::Type::barrier_ok, w::encode(ok), now + target_left_delay);
        joining_until[joiner] = now + target_left_delay;
        m.inst = own.id;
        m.slot = 0;
        m.observing = 0;
        target.observers.erase(joiner);
        log_lines.push_back("join ended: " + m.name + " -> own " + own.stage);
    }

    void welcome(Conn& c, double now) {
        auto& m = members[c.member];
        if (wid_forgotten.contains(m.id)) take_out(m);
        // A reconnect within the window keeps the slot (RESUME follows).
        const bool resumable = m.inst != 0 && instances.contains(m.inst) && !instances[m.inst].hub && instances[m.inst].slots.contains(m.slot) &&
                               instances[m.inst].slots.at(m.slot) == m.id;
        if (!resumable) {
            auto& hub = new_instance("", 1);
            hub.hub = true;
            hub.slots[0] = m.id;
            m.inst = hub.id;
            m.slot = 0;
        }
        const auto& inst = instances[m.inst];
        w::Welcome welcome{m.id, inst.id, inst.visit, std::uint8_t(m.slot), inst.mode(), inst.stage, w::kNoTick, 0, 30,
                           std::uint8_t((resumable ? w::Welcome::resumable : 0) | (presence_v2 ? w::Welcome::presence_v2 : 0) |
                                        (checkpoints ? w::Welcome::checkpoints : 0))};
        welcome.wid = welcome_wid.contains(m.id) ? welcome_wid.at(m.id) : 0;
        if (kuzuhamon_members.contains(m.id)) welcome.flags |= w::Welcome::kuzuhamon;
        welcome.box = welcome_box;
        send(m.id, w::Type::welcome, w::encode(welcome), now);
        send(m.id, w::Type::story_ack, w::encode(w::StoryAck{room_story.revision, dw4::engine::story::encode_story(room_story), 0, {}}), now);
        // Protocol 49: the names come with MEMBER_INFO (19.18).
        for (auto& [id, other] : members)
            if (id != c.member) {
                send(id, w::Type::member_info, w::encode(w::MemberInfo{c.member, m.name, 1, w::MemberInfo::own_instance}), now);
                send(c.member, w::Type::member_info, w::encode(w::MemberInfo{id, other.name, 1, w::MemberInfo::own_instance}), now);
            }
        if (party_at_connect)
            send(m.id, w::Type::party_state, w::encode(party_states.contains(m.id) ? party_states.at(m.id) : w::PartyState{}), now);
    }

    void tick(double now) {
        for (auto it = paced_state.begin(); it != paced_state.end();)
            if (std::get<0>(*it) <= now) {
                send(std::get<1>(*it), w::Type::state_data, std::get<2>(*it), now);
                it = paced_state.erase(it);
            } else {
                ++it;
            }
        for (auto& c : conns) {
            if (c->dropped) continue;
            std::vector<std::uint8_t> bytes;
            const bool open = c->pipe->receive(bytes);
            if (!bytes.empty()) c->inbound.emplace_back(delay_of(c->inbound, now), std::move(bytes));
            while (!c->inbound.empty() && c->inbound.front().first <= now) {
                auto data = std::move(c->inbound.front().second);
                c->inbound.pop_front();
                std::size_t at = 0;
                while (!c->hello && at < data.size()) {
                    const char ch = char(data[at++]);
                    if (ch != '\n') {
                        c->line += ch;
                        continue;
                    }
                    const auto hello = w::parse_hello(c->line);
                    if (hello && !refuse_hello.empty()) {
                        c->outbound.emplace_back(now + latency, std::vector<std::uint8_t>(refuse_hello.begin(), refuse_hello.end()));
                        continue;
                    }
                    const std::string answer = hello ? "OK " + std::to_string(c->member) + " 1000\n" : "ERR protocol\n";
                    c->outbound.emplace_back(now + latency, std::vector<std::uint8_t>(answer.begin(), answer.end()));
                    c->hello = hello.has_value();
                    if (c->hello) welcome(*c, now + welcome_delay);
                }
                if (at < data.size()) c->reader.feed(std::span(data).subspan(at));
                while (auto f = c->reader.next()) handle(c->member, *f, now);
            }
            while (!c->outbound.empty() && c->outbound.front().first <= now) {
                c->pipe->send(c->outbound.front().second);
                c->outbound.pop_front();
            }
            if (!open) c->dropped = true;
        }
        if (now - last_ping >= 1.0) {
            last_ping = now;
            for (auto& [id, m] : members) send(id, w::Type::ping, w::encode(w::Ping{++ping_nonce, 0, 1, std::uint8_t(suggested_delay)}), now);
        }
        for (auto& [id, inst] : instances) seal(inst, now);
        for (const auto& [id, frame] : std::exchange(waiting_readies, {})) handle(id, frame, now);
        // A solo leader that did not answer JOIN_REQ (it still ran sealed ticks as it came) is asked again, as the relay does.
        for (auto& [id, inst] : instances)
            if (inst.pending_joiner && !inst.sealed && !inst.slots.empty() && now - inst.joiner_asked_at > 5) {
                inst.joiner_asked_at = now;
                send(inst.slots.begin()->second,
                     w::Type::join_req,
                     w::encode(w::JoinReq{inst.id, inst.visit, std::uint8_t(members[*inst.pending_joiner].observe_slot), std::uint8_t(suggested_delay)}),
                     now);
            }
        // Held barriers: BARRIER_WAIT every second, then the decision.
        for (auto& [id, m] : members)
            if (m.parked && answer_barriers && wait_hold > 0 && !is_hub_stage(m.parked->stage)) {
                if (now - m.parked_at >= wait_hold) decide(m, now);
                else if (now - m.last_wait >= 1.0) {
                    m.last_wait = now;
                    send(id, w::Type::barrier_wait, w::encode(w::BarrierWait{m.parked->inst, w::WaitReason::not_joinable,
                                                                             std::uint16_t(wait_hold - (now - m.parked_at)), {"kim"}, 0}),
                         now);
                }
            }
        // Co-arrival holds that ran out: NEW.
        for (auto& [id, m] : members)
            if (m.parked && answer_barriers && wait_hold <= 0 && now - m.parked_at > co_arrival_hold && !prompt_held.contains(id)) decide(m, now);
    }

    void lag(std::uint32_t member, bool on, double now) {
        auto& m = members[member];
        if (m.lagging == on) return;
        m.lagging = on;
        for (auto& [id, other] : members)
            send(id, w::Type::world_notice, w::encode(w::WorldNotice{on ? w::NoticeKind::lagging : w::NoticeKind::lag_over, member, m.name, 0, {}}), now);
    }

    void seal(Instance& inst, double now) {
        if (!inst.sealed) return;
        while (inst.sealed && inst.s0 + double(inst.next_seal) * kFieldSeconds <= now) {
            if (inst.lead_from && inst.next_seal >= *inst.lead_from) {
                // One member left: it leads alone from here (LEAD_FROM was sealed before).
                inst.sealed = false;
                inst.lead_from.reset();
                for (const auto& [slot, _] : inst.leave_at) inst.slots.erase(slot); // (the slot is free for the next joiner)
                inst.leave_at.clear();
                break;
            }
            const std::uint32_t t = inst.next_seal++;
            for (auto it = inst.leave_at.begin(); it != inst.leave_at.end();)
                if (t > it->second) {
                    inst.slots.erase(it->first);
                    it = inst.leave_at.erase(it);
                } else {
                    ++it;
                }
            w::TickBody body;
            body.present = inst.present();
            for (const auto& [slot, member] : inst.slots) {
                auto& pads = inst.pads[t];
                if (const auto p = pads.find(slot); p != pads.end()) {
                    body.pads[std::size_t(slot)] = p->second;
                    inst.last[slot] = p->second;
                    inst.late[slot].newest = t;
                    inst.fills[slot] = 0;
                    lag(member, false, now);
                } else {
                    // Filled at once: the last sealed pad (six ticks), then neutral.
                    body.pads[std::size_t(slot)] = ++inst.fills[slot] <= 6 ? inst.last[slot] : w::WirePad{};
                    ++fills_total;
                    if (inst.fills[slot] >= 30) lag(member, true, now);
                }
                if (late_presses) {
                    auto& late = inst.late[slot];
                    auto& pad = body.pads[std::size_t(slot)];
                    pad.buttons = std::uint16_t(pad.buttons | std::exchange(late.carry, std::uint16_t(0)));
                    late.sealed = pad.buttons;
                }
            }
            inst.pads.erase(t);
            if (const auto e = inst.events.find(t); e != inst.events.end()) {
                body.events = e->second;
                inst.events.erase(e);
            }
            inst.log[t] = body;
            std::set<std::uint32_t> members_now;
            for (const auto& [slot, member] : inst.slots) members_now.insert(member);
            for (const auto member : members_now) send_ticks(member, w::Type::sealed, inst, t, {body}, now);
            for (const auto observer : inst.observers)
                if (!members_now.contains(observer)) send_ticks(observer, w::Type::live, inst, t, {body}, now);
        }
    }

    Instance& new_instance(const std::string& stage, std::uint32_t visit) {
        auto& inst = instances[next_inst];
        inst.id = next_inst++;
        inst.visit = visit;
        inst.stage = stage;
        return inst;
    }

    void decide(Member& m, double now) {
        const auto b = *m.parked;
        // (A barrier apart is decided alone: the stage group it names is none it leaves, and may be the one it joins.)
        const bool apart = std::exchange(m.apart, false);
        auto* from = !apart && instances.contains(b.inst) ? &instances[b.inst] : nullptr;
        w::BarrierOk ok;
        ok.inst = b.inst;
        ok.visit = b.visit;
        ok.stage = b.stage;
        ok.point = b.point;
        ok.notice = next_notice;
        ok.names = next_names;
        next_notice = w::Notice::none;
        next_names.clear();
        if (is_hub_stage(b.stage)) {
            // DISSOLVE: its own solo hub instance, slot 0.
            auto& hub = new_instance(b.stage, 1);
            hub.hub = true;
            hub.slots[0] = m.id;
            ok.decision = w::Decision::dissolve;
            ok.new_inst = hub.id;
            ok.new_visit = 1;
            ok.own_slot = 0;
            ok.slot_map[std::size_t(m.slot)] = 0;
            ok.mode = w::Mode::hub;
            m.inst = hub.id;
            m.slot = 0;
            m.parked.reset();
            send(m.id, w::Type::barrier_ok, w::encode(with_story(ok, m.id)), now);
            log_lines.push_back("dissolve " + m.name + " " + b.stage);
            leave_instance_if_empty(from);
            return;
        }
        // The host's barrier into a field with nobody of its stage group alive (RoomHub.Decide): the BARRIER's alive mask, read by
        // the slots the relay has the members in, whatever slot their engines play them in. Its defeat: home.
        if (m.id == world_host) {
            const bool seated = from && from->slots.contains(m.slot) && from->slots.at(m.slot) == m.id;
            if ((b.alive & (seated ? from->present() : std::uint8_t(1u << m.slot))) == 0) {
                ++hosts_defeated;
                auto& hub = new_instance("stagml11", 1);
                hub.hub = true;
                hub.slots[0] = m.id;
                ok.decision = w::Decision::dissolve;
                ok.new_inst = hub.id;
                ok.new_visit = 1;
                ok.own_slot = 0;
                ok.slot_map[std::size_t(m.slot)] = 0;
                ok.mode = w::Mode::hub;
                ok.redirect_stage = "stagml11";
                ok.redirect_point = 3;
                m.inst = hub.id;
                m.slot = 0;
                m.parked.reset();
                send(m.id, w::Type::barrier_ok, w::encode(with_story(ok, m.id)), now);
                log_lines.push_back("host defeated " + m.name);
                leave_instance_if_empty(from);
                return;
            }
        }
        // Joinable instance of the target stage? (JT4: a travel's instance wherever it plays.)
        Instance* target = nullptr;
        std::uint8_t spawn = w::kSpawnEntrance;
        if (const auto t = traveling.find(m.id); t != traveling.end()) {
            if (auto it = instances.find(t->second);
                it != instances.end() && !it->second.hub && !it->second.slots.empty() && it->second.slots.size() < 4 && !it->second.snapshot.empty()) {
                target = &it->second;
                spawn = std::uint8_t(it->second.slots.begin()->first);
            }
            traveling.erase(t);
        }
        if (!target)
            for (auto& [id, inst] : instances)
                if (inst.stage == b.stage && (id != b.inst || apart) && !inst.hub && !inst.slots.empty() && inst.slots.size() < 4 && !inst.snapshot.empty()) target = &inst;
        // Another member parked for the same stage: co-arrival (the first parked is the base).
        Member* partner = nullptr;
        for (auto& [id, other] : members)
            if (id != m.id && other.parked && other.parked->stage == b.stage) partner = &other;
        if (partner && !target) {
            Member& base = partner->parked_at <= m.parked_at ? *partner : m;
            Member& late = &base == &m ? *partner : m;
            auto* late_from = instances.contains(late.parked->inst) ? &instances[late.parked->inst] : nullptr;
            auto& inst = new_instance(b.stage, 1);
            inst.slots[0] = base.id;
            inst.slots[1] = late.id;
            w::BarrierOk base_ok = ok;
            base_ok.inst = base.parked->inst;
            base_ok.visit = base.parked->visit;
            base_ok.decision = w::Decision::new_instance;
            base_ok.new_inst = inst.id;
            base_ok.new_visit = 1;
            base_ok.own_slot = 0;
            base_ok.slot_map = {-1, -1, -1, -1};
            base_ok.slot_map[std::size_t(base.slot)] = 0;
            base_ok.mode = w::Mode::sealed;
            base_ok.delay = std::uint8_t(suggested_delay);
            base_ok.co_arrivals = {{1, late.id, late.parked->carry}};
            w::BarrierOk late_ok = base_ok;
            late_ok.inst = late.parked->inst;
            late_ok.visit = late.parked->visit;
            late_ok.decision = w::Decision::co_arrive;
            late_ok.own_slot = 1;
            late_ok.slot_map = {-1, -1, -1, -1};
            late_ok.co_arrivals.clear();
            base.inst = late.inst = inst.id;
            base.slot = 0;
            late.slot = 1;
            base.parked.reset();
            late.parked.reset();
            pending_co_arrival[inst.id] = late.id;
            send(base.id, w::Type::barrier_ok, w::encode(with_story(base_ok, base.id)), now);
            send(late.id, w::Type::barrier_ok, w::encode(with_story(late_ok, late.id)), now + (joining_until.contains(late.id) ? target_left_delay : 0));
            log_lines.push_back("co-arrival " + base.name + " + " + late.name + " in " + b.stage);
            leave_instance_if_empty(from);
            leave_instance_if_empty(late_from);
            return;
        }
        if (target) {
            int slot = 0;
            while (target->slots.contains(slot)) ++slot;
            ok.decision = w::Decision::join;
            m.travel_spawn = spawn;
            ok.new_inst = target->id;
            ok.new_visit = target->visit;
            ok.own_slot = std::uint8_t(slot);
            ok.mode = target->mode();
            ok.delay = std::uint8_t(suggested_delay);
            m.old_slot = m.slot;
            m.arrived_to = b.stage;
            m.inst = target->id;
            m.slot = slot;
            m.observing = target->id;
            m.resyncing = false; // (a new place ends a resync, as at the relay)
            m.observe_slot = slot;
            m.carry = b.carry;
            m.parked.reset();
            send(m.id, w::Type::barrier_ok, w::encode(with_story(ok, m.id)), now);
            if (checkpoint_joins) {
                // The state comes with the donor's upload (send_checkpoint_states).
                running_uploads.erase(target->id);
                checkpoint_waiters[target->id].push_back(m.id);
                send(target->slots.begin()->second, w::Type::checkpoint_ask, w::encode(w::CheckpointAsk{target->id, target->visit, 0, 0}), now);
                log_lines.push_back("join " + m.name + " -> " + target->stage + " slot " + std::to_string(slot) + " from a checkpoint");
                leave_instance_if_empty(from);
                return;
            }
            // The state: snapshot and every tick since; LIVE / SEALED keep coming.
            w::StateData state;
            state.purpose = w::StatePurpose::join;
            state.slot = std::uint8_t(slot);
            state.snapshot = target->snapshot;
            state.kuzuhamon = target->kuzuhamon_start;
            state.first = 0;
            for (std::uint32_t t = 0; target->log.contains(t); ++t) state.ticks.push_back(target->log.at(t));
            const auto body = w::encode_state_body(state);
            for (const auto& c : w::make_chunks(target->id, target->visit, body)) {
                // A slow transfer (state_delay) holds everything behind it too (TCP order);
                // a paced one (state_pacing) lets the LIVE ticks go first.
                if (state_pacing > 0) {
                    paced_state.emplace_back(now + state_pacing, m.id, w::encode(c));
                } else if (state_delay > 0 && m.conn) {
                    auto& queue = m.conn->outbound;
                    queue.emplace_back(std::max(delay_of(queue, now), now + state_delay), w::encode_frame(w::Type::state_data, w::encode(c)));
                } else {
                    send(m.id, w::Type::state_data, w::encode(c), now);
                }
            }
            target->observers.insert(m.id);
            log_lines.push_back("join " + m.name + " -> " + target->stage + " slot " + std::to_string(slot) + " after " +
                                std::to_string(target->log.size()) + " ticks");
            leave_instance_if_empty(from);
            return;
        }
        // NEW: the instance keeps its id with the next visit when the whole
        // group arrived, else a new one.
        const bool reuse = from && from->slots.size() == 1;
        auto& inst = reuse ? *from : new_instance(b.stage, 1);
        if (reuse) {
            inst.stage = b.stage;
            inst.visit += 1;
            inst.hub = false;
            inst.snapshot.clear();
            inst.log.clear();
            inst.snaphash.clear();
            inst.netfp.clear();
            inst.slots.clear();
        }
        inst.slots[0] = m.id;
        ok.decision = w::Decision::new_instance;
        ok.new_inst = inst.id;
        ok.new_visit = inst.visit;
        ok.own_slot = 0;
        ok.slot_map = {-1, -1, -1, -1};
        ok.slot_map[std::size_t(m.slot)] = 0;
        ok.mode = w::Mode::solo;
        m.inst = inst.id;
        m.slot = 0;
        m.parked.reset();
        send(m.id, w::Type::barrier_ok, w::encode(with_story(ok, m.id)), now);
        log_lines.push_back("new " + m.name + " " + b.stage);
        if (!reuse) leave_instance_if_empty(from);
    }
    std::map<std::uint32_t, std::uint32_t> pending_co_arrival; // instance -> late member

    // The relay stamps a member's LEAVE (its connection timed out, or it
    // left): at the next seal + 8, its pads end with that tick, the remaining
    // member leads alone after it (LEAD_FROM).
    // HOME for a solo-led stage group (19.6.5, the relay's TrySoloHome): JOIN_REQ
    // kind home to its leader; its JOIN_AT(J) seals J alone with HOME and
    // LEAD_FROM(J + 1), so the leader leads alone again after it.
    void ask_home(std::uint32_t member, std::uint8_t mask, w::HomeReason reason, double now) {
        auto& m = members[member];
        auto& inst = instances[m.inst];
        inst.pending_home = std::make_pair(mask, std::uint8_t(reason));
        w::JoinReq req{inst.id, inst.visit, mask, std::uint8_t(suggested_delay)};
        req.kind = w::JoinKind::home;
        send(member, w::Type::join_req, w::encode(req), now);
        log_lines.push_back("join_req home " + m.name);
    }

    // Round I1b (19.30.7): GO for a member: sealed, stamped at the next seal +
    // `ahead` (the relay's stamp tick); solo-led: JOIN_REQ kind go to its
    // leader, whose JOIN_AT(J) seals J alone with GO and LEAD_FROM(J + 1).
    // Round I1b's scenario hook: a TEST event in
    // the member's stage group at `ahead` ticks (before a GO stamped there).
    std::uint32_t stamp_test(std::uint32_t member, w::TestHook hook, int argument, std::uint32_t ahead = 8) {
        auto& m = members[member];
        auto& inst = instances[m.inst];
        w::Event test{w::EventKind::test};
        test.slot = std::uint8_t(m.slot);
        test.hook = std::uint8_t(hook);
        test.argument = argument;
        const std::uint32_t j = inst.next_seal + ahead;
        inst.events[j].push_back(test);
        return j;
    }
    void stamp_bonus(std::uint32_t member, dw4::engine::BonusRates rates) {
        auto& inst = instances[members[member].inst];
        w::Event event{w::EventKind::bonus};
        event.bonus = rates;
        inst.events[inst.next_seal + 8].push_back(event);
    }
    // The level sync (LEVEL_CAP): the member's whole stage group, as BONUS.
    void stamp_level(std::uint32_t member, dw4::engine::GuestLevel level) {
        auto& inst = instances[members[member].inst];
        w::Event event{w::EventKind::level_cap};
        event.guest_level = level;
        inst.events[inst.next_seal + 8].push_back(event);
    }
    // (And to a member who leads alone, on the way of the GM ops: JOIN_REQ kind staff.)
    void ask_level(std::uint32_t member, dw4::engine::GuestLevel level, double now) {
        auto& m = members[member];
        auto& inst = instances[m.inst];
        w::Event event{w::EventKind::level_cap};
        event.guest_level = level;
        inst.pending_staff.push_back(event);
        w::JoinReq req{inst.id, inst.visit, std::uint8_t(1u << m.slot), std::uint8_t(suggested_delay)};
        req.kind = w::JoinKind::staff;
        send(member, w::Type::join_req, w::encode(req), now);
    }
    // Release 0.2.6, the GM tools (GM2 stamps it like HOME, beyond every
    // member's horizon): a STAFF event for `member`'s slot.
    std::uint32_t stamp_staff(std::uint32_t member, std::uint32_t id, std::uint8_t op, std::array<std::int32_t, 4> args, std::uint32_t ahead = 8) {
        auto& m = members[member];
        auto& inst = instances[m.inst];
        w::Event staff{w::EventKind::staff};
        staff.slot = std::uint8_t(m.slot);
        staff.staff_id = id;
        staff.staff_op = op;
        staff.staff_args = args;
        const std::uint32_t j = inst.next_seal + ahead;
        inst.events[j].push_back(staff);
        return j;
    }
    // GM4, the relay's other two paths: STAFF_OP straight to a member in a hub
    // (its instance and visit unless given), and JOIN_REQ kind staff to a solo
    // leader, whose JOIN_AT(J) seals J alone with the STAFF events and
    // LEAD_FROM(J + 1).
    w::StaffLoad send_staff_load(std::uint32_t member, std::uint32_t id, std::uint8_t monster, double now, bool stale = false) {
        const auto& inst = instances[members[member].inst];
        const w::StaffLoad msg{inst.id, inst.visit + (stale ? 1u : 0u), id, monster};
        send(member, w::Type::staff_load, w::encode(msg), now);
        return msg;
    }
    void send_staff_op(std::uint32_t member, std::uint32_t id, std::uint8_t op, std::array<std::int32_t, 4> args, double now,
                       std::optional<std::pair<std::uint32_t, std::uint32_t>> inst_visit = std::nullopt) {
        auto& m = members[member];
        const auto& inst = instances[m.inst];
        w::StaffOpMsg msg{inst.id, inst.visit, id, std::uint8_t(m.slot), op, args};
        if (inst_visit) std::tie(msg.inst, msg.visit) = *inst_visit;
        send(member, w::Type::staff_op, w::encode(msg), now);
        log_lines.push_back("staff_op " + m.name + " " + std::to_string(id));
    }
    void ask_staff(std::uint32_t member, std::uint32_t id, std::uint8_t op, std::array<std::int32_t, 4> args, double now) {
        auto& m = members[member];
        auto& inst = instances[m.inst];
        w::Event staff{w::EventKind::staff};
        staff.slot = std::uint8_t(m.slot);
        staff.staff_id = id;
        staff.staff_op = op;
        staff.staff_args = args;
        inst.pending_staff.push_back(staff);
        w::JoinReq req{inst.id, inst.visit, std::uint8_t(1u << m.slot), std::uint8_t(suggested_delay)};
        req.kind = w::JoinKind::staff;
        send(member, w::Type::join_req, w::encode(req), now);
        log_lines.push_back("join_req staff " + m.name);
    }
    std::uint32_t stamp_go(std::uint32_t member, const std::string& stage, std::uint8_t point, std::uint32_t ahead = 8) {
        auto& m = members[member];
        auto& inst = instances[m.inst];
        w::Event go{w::EventKind::go};
        go.slot = std::uint8_t(m.slot);
        go.point = point;
        go.stage = stage;
        const std::uint32_t j = inst.next_seal + ahead;
        inst.events[j].push_back(go);
        log_lines.push_back("go " + m.name + " at " + std::to_string(j));
        return j;
    }
    void ask_go(std::uint32_t member, const std::string& stage, std::uint8_t point, double now) {
        auto& m = members[member];
        auto& inst = instances[m.inst];
        w::Event go{w::EventKind::go};
        go.slot = std::uint8_t(m.slot);
        go.point = point;
        go.stage = stage;
        inst.pending_go = go;
        w::JoinReq req{inst.id, inst.visit, std::uint8_t(m.slot), std::uint8_t(suggested_delay)};
        req.kind = w::JoinKind::go;
        req.stage = stage;
        req.point = point;
        send(member, w::Type::join_req, w::encode(req), now);
        log_lines.push_back("join_req go " + m.name);
    }
    std::vector<std::pair<std::string, w::Intent>> go_intents; // INTENT 4 as received (member name, message)
    std::vector<std::pair<std::string, w::State>> states;     // STATE as received
    int give_up_intents = 0; // (counted only: no test's relay stamps one)
    std::vector<std::pair<std::string, w::Heading>> headings; // HEADING as received

    std::uint32_t stamp_leave(std::uint32_t member) {
        auto& m = members[member];
        auto& inst = instances[m.inst];
        const std::uint32_t j = inst.next_seal + 8;
        inst.events[j].push_back(w::Event{w::EventKind::leave, std::uint8_t(m.slot)});
        inst.leave_at[m.slot] = j;
        if (inst.slots.size() == 2) {
            const std::uint32_t lead = j + 1;
            w::Event e{w::EventKind::lead_from};
            e.tick = lead;
            inst.events[lead - 1].push_back(e);
            inst.lead_from = lead;
        }
        log_lines.push_back("leave " + m.name + " at " + std::to_string(j));
        return j;
    }

    // The states of the joins that waited for a checkpoint of this instance.
    void send_checkpoint_states(std::uint32_t inst_id, double now) {
        auto& inst = instances[inst_id];
        const auto& cp = stored_checkpoints.at(inst_id);
        if (cp.visit != inst.visit) return;
        for (const auto id : std::exchange(checkpoint_waiters[inst_id], {})) {
            auto& m = members[id];
            w::StateData state;
            state.purpose = w::StatePurpose::join;
            state.slot = std::uint8_t(m.observe_slot);
            state.snapshot = inst.snapshot;
            state.kuzuhamon = inst.kuzuhamon_start;
            state.checkpoint_kuzuhamon = state.kuzuhamon;
            for (const auto& [tick, body] : inst.log) {
                if (tick >= cp.tick) break;
                for (const auto& event : body.events) {
                    if (event.kind != w::EventKind::join && event.kind != w::EventKind::leave) continue;
                    const auto bit = std::uint8_t(1u << event.slot);
                    state.checkpoint_kuzuhamon &= std::uint8_t(~bit);
                    if (event.kind == w::EventKind::join && event.kuzuhamon) state.checkpoint_kuzuhamon |= bit;
                }
            }
            for (std::uint32_t t = 0; t < cp.load_end && inst.log.contains(t); ++t) state.load_ticks.push_back(inst.log.at(t));
            state.checkpoint_tick = cp.tick;
            state.checkpoint_hash = cp.hash;
            state.checkpoint = cp.bytes;
            state.first = cp.tick;
            for (std::uint32_t t = cp.tick; inst.log.contains(t); ++t) state.ticks.push_back(inst.log.at(t));
            for (const auto& c : w::make_chunks(inst.id, inst.visit, w::encode_state_body(state))) send(id, w::Type::state_data, w::encode(c), now);
            inst.observers.insert(id); // (LIVE from here, after the state, as the relay pumps)
            log_lines.push_back("checkpoint state for " + m.name + " from tick " + std::to_string(cp.tick) + " with " +
                                std::to_string(state.ticks.size()) + " ticks");
        }
    }

    // A fingerprint vote the member lost (6.9): RESYNC, then the state with
    // every tick since the snapshot; its pads are filled until it sends again.
    void resync(std::uint32_t member, double now) {
        auto& m = members[member];
        auto& inst = instances[m.inst];
        send(member, w::Type::resync, w::encode(w::InstVisit{inst.id, inst.visit}), now);
        w::StateData state;
        state.purpose = w::StatePurpose::resync;
        state.slot = std::uint8_t(m.slot);
        state.snapshot = inst.snapshot;
        state.kuzuhamon = inst.kuzuhamon_start;
        state.first = 0;
        for (std::uint32_t t = 0; inst.log.contains(t); ++t) state.ticks.push_back(inst.log.at(t));
        for (const auto& c : w::make_chunks(inst.id, inst.visit, w::encode_state_body(state))) {
            // (A paced one lets the sealed ticks go first, as the relay builds the state outside its lock.)
            if (state_pacing > 0) paced_state.emplace_back(now + state_pacing, member, w::encode(c));
            else send(member, w::Type::state_data, w::encode(c), now);
        }
        m.resyncing = true;
        log_lines.push_back("resync " + m.name + " after " + std::to_string(state.ticks.size()) + " ticks");
    }
    std::uint32_t resync_ready = 0;

    // Release 0.2.10: the relay gives a decided join up (RoomHub's join_never_applied): the fallback, as NEW.
    void give_up_join(std::uint32_t member, std::uint32_t visit, double now) {
        auto& m = members[member];
        w::BarrierOk ok;
        ok.inst = m.inst;
        ok.visit = visit;
        ok.decision = w::Decision::new_instance;
        ok.stage = instances[m.inst].stage;
        ok.own_slot = 0;
        ok.slot_map[std::size_t(m.old_slot)] = 0;
        ok.mode = w::Mode::solo;
        ok.notice = w::Notice::join_failed;
        if (visit == instances[m.inst].visit) {
            auto& from = instances[m.inst];
            from.slots.erase(m.slot);
            from.observers.erase(member);
            auto& own = new_instance(from.stage, 1);
            own.slots[0] = member;
            ok.new_inst = own.id;
            ok.new_visit = 1;
            m.inst = own.id;
            m.slot = 0;
            m.observing = 0;
        } else {
            ok.new_inst = 9999;
            ok.new_visit = 1;
        }
        stamp_permissions(ok, member);
        send(member, w::Type::barrier_ok, w::encode(ok), now);
    }

    void leave_instance_if_empty(Instance* inst) {
        if (!inst) return;
        for (auto it = inst->slots.begin(); it != inst->slots.end();) {
            const auto& m = members[it->second];
            it = m.inst != inst->id ? inst->slots.erase(it) : std::next(it);
        }
        if (inst->slots.empty()) inst->sealed = false;
    }

    void handle(std::uint32_t id, const w::Frame& f, double now) {
        auto& m = members[id];
        switch (f.type) {
        case w::Type::log: {
            const auto l = w::decode_log(f.payload);
            auto it = instances.find(m.inst); // routed by the member (after a fork the id may be the old one)
            if (it == instances.end()) break;
            auto& inst = it->second;
            std::vector<w::TickBody> fresh;
            std::uint32_t first = 0;
            for (std::size_t i = 0; i < l.pads.size(); ++i) {
                const std::uint32_t t = l.first + std::uint32_t(i);
                if (inst.log.contains(t)) continue;
                w::TickBody body;
                body.present = std::uint8_t(1u << m.slot);
                body.pads[std::size_t(m.slot)] = l.pads[i];
                inst.log[t] = body;
                if (fresh.empty()) first = t;
                fresh.push_back(body);
            }
            if (!fresh.empty())
                for (const auto observer : inst.observers) send_ticks(observer, w::Type::live, inst, first, fresh, now);
            break;
        }
        case w::Type::input: {
            const auto in = w::decode_input(f.payload);
            ++input_frames[id];
            input_pads[id] += in.pads.size();
            auto it = instances.find(m.inst);
            if (it == instances.end()) break;
            auto& inst = it->second;
            for (std::size_t k = 0; k < in.pads.size(); ++k) {
                const std::uint32_t t = in.first + std::uint32_t(k);
                if (t < inst.next_seal && inst.sealed) {
                    ++late_pads;
                    if (late_presses) {
                        auto& late = inst.late[m.slot];
                        late.carry = std::uint16_t(late.carry | (in.pads[k].buttons & ~late.sealed));
                        if (t > late.newest) {
                            late.newest = t;
                            inst.last[m.slot] = in.pads[k];
                            inst.fills[m.slot] = 0;
                        }
                    }
                    continue;
                }
                inst.pads[t][m.slot] = in.pads[k];
            }
            break;
        }
        case w::Type::plan: {
            const auto plan = w::decode_plan(f.payload);
            plans.push_back(plan);
            if (drop_plans) break;
            w::Options o = prompt.value_or(w::Options{});
            o.plan = plan.plan;
            o.inst = o.visit = 0;
            o.stage = plan.stage;
            if (!prompt) o.flags = w::Options::nothing;
            send(id, w::Type::options, w::encode(o), now);
            break;
        }
        case w::Type::barrier_choice: boss_choices.push_back(w::decode_barrier_choice(f.payload)); break;
        case w::Type::choice: {
            const auto c = w::decode_choice(f.payload);
            choices.push_back(c);
            if (c.choice == w::ChoiceKind::travel && travel_to.contains(c.wid)) traveling[id] = travel_to.at(c.wid);
            if (c.plan != 0 || !m.parked || !prompt_held.contains(id) || hold_choices) break;
            prompt_held.erase(id);
            if (c.choice == w::ChoiceKind::back) {
                // *Back to the lobby*: a DISSOLVE redirected to the lobby (19.7.5).
                auto& hub = new_instance("stagml11", 1);
                hub.hub = true;
                hub.slots[0] = m.id;
                w::BarrierOk ok;
                ok.inst = m.parked->inst;
                ok.visit = m.parked->visit;
                ok.stage = m.parked->stage;
                ok.point = m.parked->point;
                ok.decision = w::Decision::dissolve;
                ok.new_inst = hub.id;
                ok.new_visit = 1;
                ok.own_slot = 0;
                ok.slot_map[std::size_t(m.slot)] = 0;
                ok.mode = w::Mode::hub;
                ok.redirect_stage = "stagml11";
                ok.redirect_point = c.back_point == 0xFF ? 3 : c.back_point;
                m.inst = hub.id;
                m.slot = 0;
                m.parked.reset();
                send(m.id, w::Type::barrier_ok, w::encode(ok), now);
                log_lines.push_back("prompt back: " + m.name);
                break;
            }
            decide(m, now);
            break;
        }
        case w::Type::barrier: {
            challenge_order.push_back(f.type);
            const auto b = w::decode_barrier(f.payload);
            if (const auto until = joining_until.find(id); until != joining_until.end() && now < until->second) {
                ++barriers_while_joining;
                break;
            }
            barriers.emplace_back(m.name, b);
            // A BARRIER past every tick its sealed group sealed is of another timeline (the member's link went with the answer
            // that made this visit, RoomHub.BarrierApart): it leaves by LEAVE, a group that waited for its hash starts without
            // it, and its barrier is decided alone.
            if (auto it = instances.find(b.inst); it != instances.end() && m.inst == b.inst && it->second.visit == b.visit && it->second.slots.size() >= 2 &&
                                                  b.tick > it->second.next_seal + 120) {
                auto& inst = it->second;
                if (!inst.sealed) {
                    inst.sealed = true;
                    inst.s0 = now + 2 * latency + 2 * kFieldSeconds;
                    inst.next_seal = 0;
                }
                stamp_leave(id);
                ++barriers_apart;
                m.apart = true;
                m.parked = b;
                m.parked_at = now;
                decide(m, now);
                break;
            }
            // A joiner that holds its slot already, but no engine applied its JOIN (its present mask lacks the slot): its join ends, as
            // one's does whose target moved on (RoomHub.TakeUnjoined and FallbackNew, release 0.3.0).
            if (auto it = instances.find(b.inst); it != instances.end() && m.observing == b.inst && it->second.slots.contains(m.observe_slot) &&
                                                  it->second.slots.at(m.observe_slot) == id && !(b.present & (1u << m.observe_slot))) {
                ++unjoined_barriers;
                it->second.slots.erase(m.observe_slot);
                end_join(it->second, id, now);
                break;
            }
            m.parked = b;
            const bool from_hub = instances.contains(b.inst) && instances[b.inst].hub && !is_hub_stage(b.stage);
            if (from_hub) barrier_plans.push_back(b.plan);
            log_lines.push_back("barrier " + m.name + " " + b.stage);
            if (from_hub && prompt && b.plan == 0 && answer_barriers) {
                // The loading-screen form: held without a time limit, OPTIONS with it.
                m.parked_at = now;
                prompt_held.insert(id);
                send(id, w::Type::barrier_wait, w::encode(w::BarrierWait{b.inst, w::WaitReason::choice, 0, {}, 0}), now);
                w::Options o = *prompt;
                o.plan = 0;
                o.inst = b.inst;
                o.visit = b.visit;
                o.stage = b.stage;
                send(id, w::Type::options, w::encode(o), now);
                log_lines.push_back("prompt hold: " + m.name);
                break;
            }
            // The instance leaves its stage while joiners still catch up on it:
            // they go back to their own fallback as NEW (6.6).
            if (auto it = instances.find(b.inst); it != instances.end()) {
                const auto observers = it->second.observers;
                for (const auto obs : observers) {
                    auto& om = members[obs];
                    if (it->second.slots.contains(om.observe_slot) && it->second.slots.at(om.observe_slot) == obs) continue; // a member already
                    if (b.stage == it->second.stage) {
                        // Into the same stage again: a co-arrival of the new visit (decide, below, with the base).
                        // (The relay's answer names the reused stage group, whose visit counts on already.)
                        w::Barrier follow;
                        follow.inst = b.inst;
                        follow.visit = b.visit + 1;
                        follow.stage = b.stage;
                        follow.carry = om.carry;
                        om.parked = follow;
                        om.parked_at = now + kFieldSeconds; // (the base parked first)
                        joining_until[obs] = now + target_left_delay;
                        om.observing = 0;
                        it->second.observers.erase(obs);
                        continue;
                    }
                    end_join(it->second, obs, now);
                }
            }
            m.parked_at = now;
            if (auto it = instances.find(b.inst); it != instances.end()) {
                // The old visit ends at B: nothing is sealed after it.
                auto& inst = it->second;
                inst.sealed = false;
                inst.log.erase(inst.log.upper_bound(b.tick), inst.log.end());
            }
            if (!answer_barriers) break;
            // Hubs at once; fields wait a little for a partner (co-arrival).
            if (is_hub_stage(b.stage)) decide(m, now);
            else {
                bool partner = false;
                for (auto& [oid, other] : members)
                    if (oid != id && other.parked && other.parked->stage == b.stage) partner = true;
                bool target = false;
                for (auto& [iid, inst] : instances)
                    if (inst.stage == b.stage && iid != b.inst && !inst.hub && !inst.slots.empty() && !inst.snapshot.empty()) target = true;
                if (wait_hold <= 0 && (partner || target || co_arrival_hold <= 0)) decide(m, now);
            }
            break;
        }
        case w::Type::snapshot: {
            const auto c = w::decode_chunk(f.payload);
            auto it = instances.find(c.inst);
            if (it == instances.end()) break;
            auto& inst = it->second;
            if (c.offset == 0) {
                inst.snapshot.clear();
                inst.log.clear();
            }
            inst.snapshot.insert(inst.snapshot.end(), c.bytes.begin(), c.bytes.end());
            if (inst.snapshot.size() == c.total) {
                if (const auto co = pending_co_arrival.find(inst.id); co != pending_co_arrival.end()) {
                    w::StateData state;
                    state.purpose = w::StatePurpose::co_arrival;
                    state.slot = std::uint8_t(members[co->second].slot);
                    state.snapshot = inst.snapshot;
                    state.kuzuhamon = inst.kuzuhamon_start;
                    const auto body = w::encode_state_body(state);
                    for (const auto& ch : w::make_chunks(inst.id, inst.visit, body)) send(co->second, w::Type::state_data, w::encode(ch), now);
                    pending_co_arrival.erase(co);
                }
            }
            break;
        }
        case w::Type::snaphash: {
            const auto h = w::decode_snaphash(f.payload);
            auto it = instances.find(h.inst);
            if (it == instances.end()) break;
            auto& inst = it->second;
            inst.snaphash[id] = h.hash;
            for (const auto& [other, hash] : inst.snaphash)
                if (hash != h.hash) ++snaphash_mismatches;
            if (inst.slots.size() >= 2 && inst.snaphash.size() == inst.slots.size() && !inst.sealed) {
                // Every hash is in: S(0) after the largest round trip plus two ticks.
                inst.sealed = true;
                inst.s0 = now + 2 * latency + 2 * kFieldSeconds;
                inst.next_seal = 0;
                log_lines.push_back("sealed " + inst.stage + " from tick 0");
            }
            break;
        }
        case w::Type::ready: {
            const auto r = w::decode_ready(f.payload);
            auto it = instances.find(r.inst);
            if (it == instances.end()) break;
            auto& inst = it->second;
            if (m.resyncing) {
                // A resync ends without a JOIN: the member sends its pads again.
                m.resyncing = false;
                ++resync_ready;
                log_lines.push_back("resynced " + m.name + " at tick " + std::to_string(r.tick));
                break;
            }
            if (refuse_ready > 0 && m.observing == r.inst) {
                --refuse_ready;
                ++ready_refused;
                w::StateData state;
                state.purpose = w::StatePurpose::join;
                state.slot = std::uint8_t(m.observe_slot);
                state.snapshot = inst.snapshot;
                state.kuzuhamon = inst.kuzuhamon_start;
                state.first = 0;
                for (std::uint32_t t = 0; inst.log.contains(t); ++t) state.ticks.push_back(inst.log.at(t));
                for (const auto& c : w::make_chunks(inst.id, inst.visit, w::encode_state_body(state))) send(id, w::Type::state_data, w::encode(c), now);
                log_lines.push_back("ready of " + m.name + " at tick " + std::to_string(r.tick) + " refused: the state again");
                break;
            }
            // Compare with the members' fingerprint of that tick.
            const auto fp = inst.netfp.find(r.tick);
            readies.push_back({m.name, r.tick, r.fingerprint, (r.flags & w::Ready::from_checkpoint) != 0});
            if (fp != inst.netfp.end())
                for (const auto& [member, hash] : fp->second) {
                    ++netfp_compared;
                    if (hash != r.fingerprint) ++netfp_mismatches;
                }
            if (hold_joins) break;
            if (inst.sealed && inst.lead_from) {
                // (A LEAD_FROM is sealed already: the leader is asked once it leads alone, as the relay's housekeeping does.)
                waiting_readies.emplace_back(id, f);
                break;
            }
            w::Event join{w::EventKind::join, std::uint8_t(m.observe_slot), 1, r.carry};
            join.kuzuhamon = kuzuhamon_members.contains(m.id);
            join.spawn = m.travel_spawn != w::kSpawnEntrance ? m.travel_spawn : join_spawn;
            if (inst.sealed) m.travel_spawn = w::kSpawnEntrance; // (solo-led: JOIN_AT stamps it)
            if (!inst.sealed) {
                // Solo-led: the leader chooses J.
                inst.pending_joiner = id;
                inst.joiner_asked_at = now;
                const auto leader = inst.slots.begin()->second;
                send(leader, w::Type::join_req, w::encode(w::JoinReq{inst.id, inst.visit, std::uint8_t(m.observe_slot), std::uint8_t(suggested_delay)}), now);
            } else {
                const std::uint32_t j = inst.next_seal + 8;
                inst.events[j].push_back(join);
                last_join_tick = j;
                inst.slots[m.observe_slot] = id;
                inst.observers.erase(id);
                tell_what_stays(m, false, now);
            }
            log_lines.push_back("ready " + m.name + " at tick " + std::to_string(r.tick) + " rate " + std::to_string(r.rate));
            break;
        }
        case w::Type::join_at: {
            ++join_ats;
            const auto j = w::decode_join_at(f.payload);
            auto it = instances.find(j.inst);
            if (it != instances.end() && it->second.pending_go) {
                auto& inst = it->second;
                inst.events[j.tick].push_back(*inst.pending_go);
                inst.pending_go.reset();
                w::Event lead{w::EventKind::lead_from};
                lead.tick = j.tick + 1;
                inst.events[j.tick].push_back(lead);
                inst.lead_from = j.tick + 1;
                inst.sealed = true;
                inst.next_seal = j.tick;
                const double logged = inst.log.empty() ? 0.0 : double(inst.log.rbegin()->first + 1);
                inst.s0 = now - double(j.tick) * kFieldSeconds + std::max(0.0, double(j.tick) - logged) * kFieldSeconds + latency;
                log_lines.push_back("go at " + std::to_string(j.tick));
                break;
            }
            if (it != instances.end() && !it->second.pending_staff.empty()) {
                auto& inst = it->second;
                for (auto& e : inst.pending_staff) inst.events[j.tick].push_back(e);
                inst.pending_staff.clear();
                w::Event lead{w::EventKind::lead_from};
                lead.tick = j.tick + 1;
                inst.events[j.tick].push_back(lead);
                inst.lead_from = j.tick + 1;
                inst.sealed = true;
                inst.next_seal = j.tick;
                const double logged = inst.log.empty() ? 0.0 : double(inst.log.rbegin()->first + 1);
                inst.s0 = now - double(j.tick) * kFieldSeconds + std::max(0.0, double(j.tick) - logged) * kFieldSeconds + latency;
                log_lines.push_back("staff at " + std::to_string(j.tick));
                break;
            }
            if (it != instances.end() && it->second.pending_home) {
                auto& inst = it->second;
                w::Event home{w::EventKind::home};
                home.mask = inst.pending_home->first;
                home.reason = inst.pending_home->second;
                inst.pending_home.reset();
                inst.events[j.tick].push_back(home);
                w::Event lead{w::EventKind::lead_from};
                lead.tick = j.tick + 1;
                inst.events[j.tick].push_back(lead);
                inst.lead_from = j.tick + 1;
                inst.sealed = true;
                inst.next_seal = j.tick;
                const double logged = inst.log.empty() ? 0.0 : double(inst.log.rbegin()->first + 1);
                inst.s0 = now - double(j.tick) * kFieldSeconds + std::max(0.0, double(j.tick) - logged) * kFieldSeconds + latency;
                log_lines.push_back("home at " + std::to_string(j.tick));
                break;
            }
            if (it == instances.end() || !it->second.pending_joiner) break;
            auto& inst = it->second;
            const auto joiner = *inst.pending_joiner;
            inst.pending_joiner.reset();
            auto& jm = members[joiner];
            w::Event join{w::EventKind::join, std::uint8_t(jm.observe_slot), 1, jm.carry};
            join.kuzuhamon = kuzuhamon_members.contains(jm.id);
            join.spawn = jm.travel_spawn != w::kSpawnEntrance ? jm.travel_spawn : join_spawn;
            jm.travel_spawn = w::kSpawnEntrance;
            inst.events[j.tick].push_back(join);
            last_join_tick = j.tick;
            inst.slots[jm.observe_slot] = joiner; // stays an observer too: the leader's LOG until J comes as LIVE
            tell_what_stays(jm, false, now);
            inst.sealed = true;
            inst.next_seal = j.tick;
            // S(J) when the leader reaches J: its log end plus the ticks to go.
            const double logged = inst.log.empty() ? 0.0 : double(inst.log.rbegin()->first + 1);
            const double ticks_to_go = double(j.tick) - logged;
            inst.s0 = now - double(j.tick) * kFieldSeconds + std::max(0.0, ticks_to_go) * kFieldSeconds + latency;
            log_lines.push_back("join_at " + std::to_string(j.tick));
            break;
        }
        case w::Type::netfp: {
            const auto n = w::decode_netfp(f.payload);
            netfps.emplace_back(m.name, n);
            auto it = instances.find(n.inst);
            if (it == instances.end()) break;
            auto& per = it->second.netfp[n.tick];
            for (const auto& [member, hash] : per)
                if (member != id) {
                    ++netfp_compared;
                    if (hash != n.hash) ++netfp_mismatches;
                }
            per[id] = n.hash;
            break;
        }
        case w::Type::split: {
            const auto s = w::decode_split(f.payload);
            ++splits;
            auto it = instances.find(s.inst);
            if (it == instances.end()) break; // the reporter moved to the child already
            auto& inst = it->second;
            if (!inst.splits.insert(s.tick).second) break; // the other side's report of the same fork
            // The leaver side becomes a child instance (REASSIGN) on the same
            // schedule; a side with one member leads alone after LEAD_FROM.
            auto& child = new_instance(inst.stage, inst.visit);
            child.snapshot = inst.snapshot;
            child.kuzuhamon_start = inst.kuzuhamon_start;
            child.log.insert(inst.log.begin(), inst.log.end());
            child.sealed = inst.sealed;
            child.s0 = inst.s0;
            child.next_seal = inst.next_seal;
            for (int slot = 0; slot < 4; ++slot) {
                if (!(s.leavers & (1u << slot)) || !inst.slots.contains(slot)) continue;
                const auto member = inst.slots.at(slot);
                child.slots[slot] = member;
                inst.slots.erase(slot);
                for (auto& [t, pads] : inst.pads)
                    if (const auto p = pads.find(slot); p != pads.end()) {
                        child.pads[t][slot] = p->second;
                        pads.erase(p);
                    }
                child.last[slot] = inst.last[slot];
                if (gesture_of(members[member])) gesture_told[member].inst = child.id;
                members[member].parent_inst = inst.id;
                members[member].inst = child.id;
                ++reassigns;
                send(member, w::Type::reassign,
                     w::encode(w::Reassign{inst.id, inst.visit, child.id, child.next_seal, child.slots.size() >= 2 ? w::Mode::sealed : w::Mode::solo, 1}),
                     now);
                log_lines.push_back("fork " + members[member].name + " -> " + std::to_string(child.id));
            }
            for (auto* side : {&inst, &child})
                if (side->sealed && side->slots.size() == 1) {
                    const std::uint32_t lead = side->next_seal + 1;
                    w::Event e{w::EventKind::lead_from};
                    e.tick = lead;
                    side->events[lead - 1].push_back(e);
                    side->lead_from = lead;
                }
            break;
        }
        case w::Type::resume: {
            const auto r = w::decode_resume(f.payload);
            resumes.emplace_back(m.name, r);
            auto it = instances.find(r.inst);
            if (it == instances.end()) break;
            auto& inst = it->second;
            for (auto t = inst.log.upper_bound(r.last_tick); t != inst.log.end(); ++t) send_ticks(id, w::Type::sealed, inst, t->first, {t->second}, now);
            log_lines.push_back("resume " + m.name + " from " + std::to_string(r.last_tick + 1));
            tell_what_stays(m, true, now);
            break;
        }
        case w::Type::story: on_story(m, w::decode_story(f.payload), now); break;
        case w::Type::state:
            challenge_order.push_back(f.type);
            states.emplace_back(m.name, w::decode_state(f.payload));
            break;
        case w::Type::heading: headings.emplace_back(m.name, w::decode_heading(f.payload)); break;
        case w::Type::intent: {
            const auto in = w::decode_intent(f.payload);
            if (in.kind == w::IntentKind::give_up) ++give_up_intents;
            if (in.kind == w::IntentKind::leave) ++leave_intents;
            if (in.kind == w::IntentKind::go_along) {
                go_intents.emplace_back(m.name, in);
                log_lines.push_back("go intent " + m.name + " " + std::to_string(in.argument));
            }
            break;
        }
        case w::Type::instance_op: instance_ops.emplace_back(id, w::decode_instance_op(f.payload)); break;
        case w::Type::report: reports.emplace_back(id, w::decode_report(f.payload)); break;
        case w::Type::chat_send: chat_sends.emplace_back(id, w::decode_chat_send(f.payload)); break;
        case w::Type::staff_loaded: staff_loads.push_back(w::decode_staff_loaded(f.payload)); break;
        case w::Type::staff_done: {
            staff_dones.emplace_back(m.name, w::decode_staff_done(f.payload));
            log_lines.push_back("staff_done " + m.name + " " + std::to_string(staff_dones.back().second.id) + " result " +
                                std::to_string(unsigned(staff_dones.back().second.result)));
            break;
        }
        case w::Type::party_op: party_ops.emplace_back(id, w::decode_party_op(f.payload)); break;
        case w::Type::gesture: on_gesture(m, w::decode_gesture(f.payload), now); break;
        case w::Type::run_totals: on_run_totals(m, w::decode_run_totals(f.payload), now); break;
        case w::Type::run_op: challenge_ops.push_back(f.payload); break;
        case w::Type::run_mark:
            challenge_order.push_back(f.type);
            challenge_marks.push_back(f.payload);
            break;
        case w::Type::statehash: statehashes.emplace_back(m.name, w::decode_statehash(f.payload)); break;
        case w::Type::checkpoint: {
            const auto c = w::decode_checkpoint(f.payload);
            if (c.offset == 0) uploads.emplace_back(m.name, c.tick);
            if (!checkpoint_joins) break;
            auto& u = running_uploads[c.inst];
            if (c.offset == 0) u = StoredUpload{c.visit, c.tick, c.load_end, c.total, c.hash, {}};
            if (u.tick != c.tick || u.bytes.size() != c.offset) break;
            u.bytes.insert(u.bytes.end(), c.bytes.begin(), c.bytes.end());
            if (u.bytes.size() < u.total) break;
            stored_checkpoints[c.inst] = std::move(u);
            running_uploads.erase(c.inst);
            send_checkpoint_states(c.inst, now);
            break;
        }
        case w::Type::presence: {
            ++presence_frames;
            auto p = w::decode_presence(f.payload, false);
            p.member = std::uint8_t(id);
            for (auto& [oid, other] : members)
                if (oid != id && other.inst != m.inst) send(oid, w::Type::presence_of, w::encode(p, true), now);
            break;
        }
        case w::Type::presence2: {
            // (An older hub refuses a frame type it does not know: counted.)
            if (!presence_v2) {
                ++unknown_frames;
                break;
            }
            ++presence2_frames;
            auto p = w::decode_presence2(f.payload, false);
            p.member = std::uint8_t(id);
            presence2_seen.push_back(p);
            for (auto& [oid, other] : members)
                if (oid != id && other.inst != m.inst) send(oid, w::Type::presence2_of, w::encode_presence2(p, true), now);
            break;
        }
        default: break;
        }
    }
};

} // namespace fake
