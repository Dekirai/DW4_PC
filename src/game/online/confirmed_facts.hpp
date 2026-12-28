#pragma once

// What the session reads from the engine in every pass (stage E, docs/ROLLBACK_E.md): the reads of Session::poll and of
// the texts the menus ask for at any time. With rollback the engine shows a guess between two sealed ticks, and a guess
// must reach neither the relay nor a friend's list. So the driver copies these values once per pass, after the last
// sealed tick and before the commit, and those readers take them from here. Every other call of EngineLink belongs to
// the confirmed lane, or it brings the confirmed state back first.
#include "engine_link.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace dw4::game::online {

struct ConfirmedFacts {
    std::uint32_t tick{}; // Session::tick() of this state: the next tick to run
    std::string stage;
    std::optional<std::string> pending_stage; // the gate this state stands at
    int pending_point{};                      // (only with a pending stage)
    std::uint64_t load_serial{};
    // STATE
    bool joinable{}, membership_safe{}, boss_lock{};
    wire::NotJoinable reason{};
    std::uint8_t present{}, alive{};
    std::uint64_t context{};
    // PRESENCE
    PresenceFacts own;
    // The prompts and the notices
    bool own_scene{}, shared_status_open{};
    std::optional<engine::DepartureChoice> departure; // (hub stages only)
    // STORY: three maps, so only when the session's story check is due.
    std::optional<engine::StoryValues> story;

    static ConfirmedFacts of(const EngineLink& engine, int slot, std::uint32_t tick, bool with_story) {
        ConfirmedFacts f;
        f.tick = tick;
        f.stage = engine.stage();
        f.pending_stage = engine.pending_stage();
        if (f.pending_stage) f.pending_point = engine.pending_point();
        f.load_serial = engine.load_serial();
        f.joinable = engine.joinable(f.reason);
        f.membership_safe = engine.membership_safe();
        f.boss_lock = engine.boss_lock();
        f.present = engine.present_mask();
        f.alive = engine.alive_mask();
        f.context = engine.session_context_hash();
        f.own = engine.presence(slot);
        f.own_scene = engine.own_scene(slot);
        f.shared_status_open = engine.shared_status_open();
        if (is_hub_stage(f.stage)) f.departure = engine.pending_departure_choice();
        if (with_story) f.story = engine.story_values();
        return f;
    }
};

} // namespace dw4::game::online
