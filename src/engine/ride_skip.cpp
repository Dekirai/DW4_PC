// Repeat rides. The unlock belongs to the story, just like the rescues
// (player one offline, the confirmed room story in online co-op).
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/port_events.hpp"

namespace dw4::engine {
namespace {
constexpr int kRiver = 894, kTrain = 895, kNewRescue = 896;
constexpr int kFirstElf = 89, kNormalElves = 714;

bool all_elves(const Engine& game, int first) {
    // hit_g_numeprisonz01.lua uses ten flags. The eleventh byte in the
    // working group (99) has no cage.
    for (int i = 0; i < 10; ++i)
        if (!game.flag_on(first + i)) return false;
    return true;
}

bool unlocked(const Engine& game, bool river, bool normal) {
    // Before the port recorded ride finishes, the first boss and the
    // Power Plant switches proved arrival. Never use another difficulty's
    // active flags as evidence of a Normal clear.
    if (!river) return game.flag_on(kTrain) || game.flag_on(801) || (normal && game.flag_on(49));
    if (game.flag_on(kRiver)) return true;
    if (game.flag_on(kNewRescue)) return false;
    return (game.flag_on(708) && all_elves(game, kNormalElves)) ||
           (normal && game.flag_on(67) && all_elves(game, kFirstElf));
}

void mark(Engine& game, int flag) {
    if (game.flag_on(flag)) return;
    game.flags()[flag] = 1;
    game.online_personal_flag_set(flag, 1);
    port_flag_changed(game, flag, 0, 1);
}
} // namespace

void Engine::ride_rescue() {
    // A player can sink after opening the final cage. Do not treat
    // a later save of those elves and an earlier boss win as an old clear.
    if (!rules_071_ || stage_name_ != "stag0103" || timed_run_.active() || flag_on(kRiver)) return;
    const auto* sys = get<GameSystem>();
    if (sys && sys->difficulty == 0 && all_elves(*this, kFirstElf)) mark(*this, kNewRescue);
}

void Engine::ride_arrival(std::string_view target, int point) {
    // Only the actual matz00 / matz04 transition, never a GO, a shortcut,
    // the bomb, a wrong siding, a death or a manual stage request.
    const auto* sys = get<GameSystem>();
    if (!rules_071_ || !sys || sys->difficulty != 0 || point != 0 || timed_run_.active()) return;
    if (stage_name_ == "stag0103" && target == "stag0104" && all_elves(*this, kFirstElf)) mark(*this, kRiver);
    if (stage_name_ == "stag0203" && target == "stag0205") mark(*this, kTrain);
}

Engine::RideVote Engine::ride_vote() const {
    const bool river = stage_name_ == "stag0103";
    if ((!river && stage_name_ != "stag0203") || !rules_071_ || !stage_active_ || loading() ||
        !pad_input_enabled_ || !pending_stage_.empty() || demo_.running() || timed_run_.active() ||
        (online_.enabled && (online_.leaving || busy_slots()))) return {};
    const auto* sys = get<GameSystem>();
    const auto* models = get<ModelCtrlManager>();
    const auto* windows = get<SubWindowManager>();
    if (!sys || !models || !unlocked(*this, river, sys->difficulty == 0) || (windows && windows->window_open())) return {};
    RideVote v;
    v.progress = ride_hold_;
    for (int i = 0; i < 4; ++i) {
        if (online_.enabled ? !(online_.present & (1u << i)) : !sys->players[i].joined) continue;
        const auto* p = models->player(i);
        if (!p || !p->generated || p->hp <= 0 || !p->control_enabled || p->panel_open) return {};
        ++v.riders;
        if (player_pad(i).buttons.held == pad_button::down) ++v.holding;
    }
    return v;
}

void Engine::ride_step() {
    const auto vote = ride_vote();
    if (!vote.riders || vote.holding != vote.riders) {
        ride_hold_ = 0;
        return;
    }
    if (++ride_hold_ < kRideHold) return;
    ride_hold_ = 0;

    // Complete inside the original stage so the room merges exactly the
    // same rescue flags as ten broken cages. The transition takes the
    // normal stage barrier and save path. No drops, kills or key items.
    const bool river = stage_name_ == "stag0103";
    if (river)
        for (int i = 0; i < 10; ++i) mark(*this, kFirstElf + i);
    const Messenger::PortOnly scope(messenger_);
    Packet point, next;
    point.ints.push_back(0);
    next.strings.emplace_back(river ? "stag0104" : "stag0205");
    next.ints.push_back(1); // as named, never a new Normal finish
    messenger_.send(*this, "PLAYERPOINT", std::nullopt, -1, "SETGENERATEPOS", point);
    // Measured from the first presented field to the successful NEXTSTAGE
    // (excluded). Time already played includes the vote and any retries.
    // Only host clocks receive the difference. Nothing advances in-world.
    const std::uint64_t duration = river ? 11107 : 11250;
    if (load_end_frame_ && frame_ >= load_end_frame_) {
        const auto played = frame_ - load_end_frame_;
        if (played < duration)
            port_event({PortEvent::Kind::ride_skipped, -1, std::int32_t(duration - played), 0, stage_name_});
    }
    messenger_.send(*this, "STAGECTL", std::nullopt, -1, "NEXTSTAGE", next);
}
} // namespace dw4::engine
