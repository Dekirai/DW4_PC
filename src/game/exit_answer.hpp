#pragma once

// "Area changes: Go at once". The host adds an ordinary A press to this
// player's pad while the plain exit prompt stands on Yes. Nothing on the
// wire, in the save or in the simulation needs to know about the option.
#include "travel_host.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dw4::game {

inline bool owns_exit(const engine::ExitPromptView& exit, int slot, int trigger) {
    if (slot < 0 || slot > 3) return false;
    if (exit.active) return exit.owner == slot && exit.asking == slot && !exit.yes;
    // The original script can address pad zero on behalf of another
    // player. A couch partner must answer that question by hand.
    return trigger < 0 || trigger == slot;
}

struct ExitStep {
    bool left{}, answered{};
    FedPress press;

    std::uint32_t buttons(std::uint64_t since_arrival, bool on_mat, bool question, bool plain_yes, bool enabled = true) {
        if (!on_mat) {
            left = true;
            answered = false;
            press.clear();
            return 0;
        }
        // Never answer a question opened too early just because the player
        // lingered on it. One press per visit, stopped if the cursor moves.
        if (!enabled || !question || !plain_yes || !left || since_arrival < 180) {
            if (question) answered = true;
            press.clear();
            return 0;
        }
        if (!answered) {
            answered = true;
            press.press(pad_button::a);
        }
        return press.take();
    }
};

class ExitAnswer {
public:
    std::uint32_t step(const engine::Engine& engine, int slot, bool enabled) {
        if (slot < 0 || slot > 3) return 0;
        const auto* mats = engine.get<engine::MatCtrlManager>();
        const auto* selects = engine.get<engine::SelectCtrlManager>();
        if (engine.loading() || !engine.load_end_frame() || !mats || !selects) {
            clear();
            return 0;
        }
        if (visit_ != engine.load_end_frame() || stage_ != engine.stage_name() || engine.frame() < arrival_) {
            clear();
            visit_ = engine.load_end_frame();
            stage_ = engine.stage_name();
            arrival_ = engine.frame();
            // The same select also serves digivolution. An actual exit mat
            // is required, using the same script test as MATisAllPlayer.
            for (const auto& mat : mats->mat_boxes())
                if (engine.script_mentions(mat.name + ".lua", "funcStageChange")) exits_.push_back(mat.name);
        }
        auto& state = players_[std::size_t(slot)];
        const auto bit = 1u << slot;
        if (!(mats->settled_players() & bit)) {
            state = {};
            return 0;
        }
        const auto elapsed = engine.frame() - arrival_;
        for (const auto& mat : exits_) {
            if (!(mats->players_on(mat) & bit)) continue;
            for (const auto& menu : selects->open_selects()) {
                if (menu.name != "i_zzstchgwn" || !menu.taking_input || engine.pad_reader_slot(menu.index, menu.trigger) != slot) continue;
                const bool yes = menu.items == 2 && menu.cursor == 0 && (menu.enabled.empty() || menu.enabled.front());
                const bool own = owns_exit(engine.exit_prompt(), slot, menu.trigger);
                return state.buttons(elapsed, true, true, yes && own && selects->plain_exit_cursor(menu.index), enabled);
            }
            return state.buttons(elapsed, true, false, false);
        }
        return state.buttons(elapsed, false, false, false);
    }

    void cancel_press() {
        for (auto& player : players_) player.press.clear();
    }
    void clear() { *this = {}; }

private:
    std::uint64_t visit_{}, arrival_{};
    std::string stage_;
    std::vector<std::string> exits_;
    std::array<ExitStep, 4> players_{};
};

} // namespace dw4::game
