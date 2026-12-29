#pragma once

// Local observations only. A poll can restore an engine and a live step can
// spend, award, heal or rescale anything. Compare two reads of the *same*
// confirmed state between those operations. A guessed picture in between
// must have been restored before the second read. Keep no engine pointers.
#include "session.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace dw4::game::online {

struct IntegritySample {
    struct Point {
        Mode mode{};
        int slot = -1;
        std::uint32_t instance{}, visit{}, tick{};
        std::uint64_t load{}, frame{};
        bool operator==(const Point&) const = default;
        bool active(unsigned present) const {
            return (mode == Mode::solo || mode == Mode::sealed) && slot >= 0 && slot < 4 && (present & (1u << slot)) != 0;
        }
    };

    Point point;
    std::uint32_t unique{};
    int species{}, hp{}, mp{}, exp{};
    std::int64_t bits{};
    std::optional<int> model_hp;

    static std::optional<IntegritySample> own(Point at, unsigned present, const engine::GameSystem& game,
                                               const engine::ModelCtrlManager::ModelRam* model) {
        if (!at.active(present) || !game.game_started) return std::nullopt;
        const auto& player = game.players[std::size_t(at.slot)];
        if (!player.joined || !player.stats.ready) return std::nullopt;
        // A hit can change the model before publishing HP to the slot.
        // Never compare the two sources to one another.
        std::optional<int> body;
        if (model && model->generated && model->is_player && model->index == at.slot && model->info_name == player.digimon)
            body = model->hp;
        return IntegritySample{at, player.unique, player.stats.species, player.hp, player.mp, player.stats.exp,
                               std::int64_t(player.bits) + player.bank_bits, body};
    }

    static std::optional<IntegritySample> read(const engine::Engine& game, const Session& session, bool confirmed) {
        if (!confirmed || !session.connected() || game.replay() || !game.online().enabled || !game.stage_active() ||
            game.loading() || !game.presenting() || is_ui_stage(game.stage_name()))
            return std::nullopt;
        const auto* stage = game.stage_snapshot();
        if (!stage) return std::nullopt;
        const auto& rules = game.online();
        const unsigned present = session.present() & rules.present & ~unsigned(rules.leaving);
        const Point at{session.mode(), session.own_slot(), session.inst(), session.visit(), session.tick(), stage->serial, game.frame()};
        if (!at.active(present)) return std::nullopt;
        const auto* system = game.get<engine::GameSystem>();
        if (!system) return std::nullopt;
        const auto* models = game.get<engine::ModelCtrlManager>();
        return own(at, present, *system, models ? models->player(at.slot) : nullptr);
    }
};

class IntegrityWatch {
public:
    void begin(std::optional<IntegritySample> sample) { expected_ = sample; }
    bool armed() const { return expected_.has_value(); }
    void reset() { expected_.reset(); }

    template <class Report>
    void check(const std::optional<IntegritySample>& observed, Report report) {
        const auto expected = std::exchange(expected_, std::nullopt);
        if (!expected || !observed || expected->point != observed->point ||
            expected->unique != observed->unique || expected->species != observed->species)
            return;
        // One observation per changed value per interval. A later spend or
        // hit opens another interval, even if the same value is put back.
        if (expected->hp != observed->hp) report(1, expected->hp, observed->hp);
        if (expected->mp != observed->mp) report(2, expected->mp, observed->mp);
        if (expected->exp != observed->exp) report(3, expected->exp, observed->exp);
        if (expected->bits != observed->bits) report(4, expected->bits, observed->bits);
        if (expected->model_hp && observed->model_hp && expected->model_hp != observed->model_hp)
            report(5, *expected->model_hp, *observed->model_hp);
    }

private:
    std::optional<IntegritySample> expected_;
};

} // namespace dw4::game::online
