#pragma once

// The engine is confirmed at every host boundary. Only make_picture and
// present_scene may see predicted state, never the network pump, the card,
// achievements, input helpers, or a confirmed audio mix.
#include "dw4/engine/effect_lane.hpp"
#include "engine_home.hpp"
#include "online/session.hpp"
#include "partner_motion.hpp"

#include <chrono>
#include <cstdint>
#include <optional>

namespace dw4::game {

struct RollbackDisplay {
    engine::EffectLane effects;
    PartnerMotion partners;
    void place_partners(engine::Engine& engine, std::vector<engine::DrawItem>& items, engine::ShadowFrame& shadow) const;
    std::optional<std::uint32_t> shown;
    double restore_ms{}, restore_checks{};
    PadSample scripted{};

    void reset() {
        effects.reset();
        partners = {};
        shown.reset();
        restore_ms = restore_checks = 0;
        scripted = {};
    }
};

class RollbackPicture {
public:
    using Clock = std::chrono::steady_clock;
    static double ms(Clock::time_point start) {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }

    RollbackPicture(EngineHome& home, RollbackDisplay& display) : home_(home), display_(display) {}
    RollbackPicture(const RollbackPicture&) = delete;
    RollbackPicture& operator=(const RollbackPicture&) = delete;
    ~RollbackPicture() { restore(); }

    // True when a new displayed tick replaces the last. A fast display can
    // have a new tick without a confirmation and the other way round.
    bool begin(online::Session& session, bool draw, double elapsed, double frame_ms, double work_ms);
    void finish();

private:
    void restore();
    EngineHome& home_;
    RollbackDisplay& display_;
    online::Session* session_{};
};

} // namespace dw4::game
