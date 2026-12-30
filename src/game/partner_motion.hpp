#pragma once

// A display correction for partners in a predicted picture. A late turn can
// change a whole run of guessed steps. Compare the old and new predictions
// at the SAME tick, so motion from the next step stays responsive.
// Only values live across an engine restore.
#include "dw4/engine/math.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace dw4::game {

class PartnerMotion {
public:
    struct Sample {
        engine::Vec3f feet;
        std::uint32_t member{}, life{};
        bool walking{};
    };
    using Positions = std::array<std::optional<Sample>, 4>;
    using Offsets = std::array<engine::Vec3f, 4>;

    const Offsets& offsets() const { return offsets_; }

    void update(std::uint32_t tick, std::uint64_t visit, const Positions& replayed, const Positions& current,
                const Positions& first = {}) {
        const auto elapsed = tick - tick_;
        for (std::size_t i = 0; i < current.size(); ++i) {
            const auto& prior = last_[i];
            const auto& same = replayed[i];
            const auto& now = current[i];
            // The partner's stick is only known up to the last sealed step.
            // On a level walk, show at most the first guessed stride. Showing
            // the entire run would slide a stopped player backwards again.
            // Attacks, rides and jumps keep their own predicted motion.
            engine::Vec3f target{};
            const auto& start = first[i];
            if (start && now && start->walking && now->walking && start->member == now->member && start->life == now->life) {
                const auto lead = start->feet - now->feet;
                if (std::abs(lead.y) <= 1.f && engine::length(lead) < 40.f) target = {lead.x, 0.f, lead.z};
            }
            auto& shift = corrections_[i];
            const auto prior_shift = shift;
            auto& shown = offsets_[i];
            if (visit != visit_ || elapsed > 4 || !prior || !same || !now ||
                prior->member != same->member || prior->life != same->life || now->member != same->member || now->life != same->life ||
                engine::length(now->feet - same->feet) > 40.f) {
                shown = shift = target;
                continue;
            }

            // Pay down just the correction as the displayed clock advances.
            // A second redraw of this tick pays nothing. Keep the true floor
            // and cut on warps or a change of floor (as for a new life).
            const auto error = prior->feet - same->feet;
            shift = shift + engine::Vec3f{error.x, 0.f, error.z};
            const auto remaining = shift - target;
            const float distance = engine::length(remaining);
            const float advance = 1.4f * float(elapsed);
            if (!(distance > advance && distance <= 40.f) || std::abs(error.y) > 4.f)
                shift = target;
            else if (elapsed)
                shift = shift - remaining * (advance / distance);

            // Confirmations can arrive in pairs. Sample halfway between
            // consecutive corrected footsteps to avoid a stop-go cadence.
            // Never feed that half-step back into the next correction.
            if (start && start->walking && now->walking && prior->walking && same->walking &&
                start->member == now->member && start->life == now->life && elapsed <= 1 &&
                std::abs(now->feet.y - prior->feet.y) <= 1.f && std::abs(error.y) <= 4.f) {
                const auto back = prior->feet + (elapsed ? prior_shift : shown) - (now->feet + shift);
                if (engine::length(back) <= 6.f) {
                    shown = shift + engine::Vec3f{back.x, 0.f, back.z} * (elapsed ? .5f : 1.f);
                    continue;
                }
            }
            shown = shift;
        }
        last_ = current;
        visit_ = visit;
        tick_ = tick;
    }

private:
    Positions last_{};
    Offsets corrections_{};
    Offsets offsets_{};
    std::uint64_t visit_{};
    std::uint32_t tick_{};
};

} // namespace dw4::game
