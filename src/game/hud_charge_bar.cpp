#include "hud_charge_bar.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>

namespace dw4::game {
namespace {
// The normal attack's sequence and the waits of its charge (ModelCtrlManager::
// player_wait): Atck02 while the charge action runs, Atck03 while A stays held
// after it. Atck01 is the first swing: no bar, or every normal hit would blink.
constexpr std::string_view kSequence = "SQ_ATCK1", kCharging = "Atck02", kFull = "Atck03";

// (ActionManager's ISCOMEND, asked without a message.)
bool action_ended(const engine::ActionManager::ActionRam& action) {
    return action.current && action.wait_state == 0 && action.cursor == action.current->commands.size();
}
} // namespace

ChargeState charge_state(std::string_view sequence, std::string_view wait, bool waiting, double elapsed, double end) {
    if (sequence != kSequence) return {};
    if (wait == kFull) return {ChargeState::Phase::full, 1.0f};
    if (wait != kCharging || !waiting || !(end > 0)) return {};
    return {ChargeState::Phase::charging, float(std::clamp(elapsed / end, 0.0, 1.0))};
}

ChargeState player_charge(const engine::Engine& engine, int slot, double behind) {
    const auto* models = engine.get<engine::ModelCtrlManager>();
    const auto* model = models ? models->player(slot) : nullptr;
    if (!model || !model->wait_name || model->seq_name != kSequence) return {};
    const auto* actions = engine.get<engine::ActionManager>();
    const auto* action = actions ? actions->find(model->info_name, slot) : nullptr;
    if (!action) return charge_state(model->seq_name, *model->wait_name, false, 0, 0);
    if (*model->wait_name == kCharging && action_ended(*action)) return {ChargeState::Phase::charging, 1.0f};
    double elapsed = 0, end = 0;
    if (const auto timer = action->timers.find("WAIT"); timer != action->timers.end()) {
        // timer_time only: timer_frames writes into the timer. A frozen
        // action's timer has scale 0, so its bar stands still.
        elapsed = double(engine::timer_time(timer->second, engine.time())) - behind * 1e9 * double(timer->second.scale);
        end = double(timer->second.end);
    }
    return charge_state(model->seq_name, *model->wait_name, action->wait_state == 1, elapsed, end);
}

std::array<ChargeBarPart, 6> charge_bar_parts(const ChargeState& state, bool flash, const ChargeBarLook& look) {
    std::array<ChargeBarPart, 6> parts{};
    if (state.phase == ChargeState::Phase::none) return parts;
    const bool full = state.phase == ChargeState::Phase::full;
    // The inner box stays, the flash's frame grows outwards.
    const PanelBox in{look.left + look.frame, look.bottom + look.frame, look.right - look.frame, look.top - look.frame};
    const float grow = full && flash ? look.frame : 0.0f;
    const PanelBox out{look.left - grow, look.bottom - grow, look.right + grow, look.top + grow};
    parts[0] = {{out.left, in.top, out.right, out.top}, look.edge};
    parts[1] = {{out.left, out.bottom, out.right, in.bottom}, look.edge};
    parts[2] = {{out.left, in.bottom, in.left, in.top}, look.edge};
    parts[3] = {{in.right, in.bottom, out.right, in.top}, look.edge};
    const float share = full ? 1.0f : std::clamp(state.share, 0.0f, 1.0f);
    const float mark = share >= 1.0f ? in.right : in.left + (in.right - in.left) * share;
    parts[4] = {{in.left, in.bottom, mark, in.top}, full ? look.full : look.fill};
    parts[5] = {{mark, in.bottom, in.right, in.top}, look.back};
    return parts;
}

void ChargeBarHud::collect(const HudContext& hud, std::vector<HudInsert>& inserts) {
    const auto* models = hud.engine.get<engine::ModelCtrlManager>();
    const auto* numbers = hud.engine.get<engine::NumberCtrlManager>();
    for (int slot = 0; slot < 4; ++slot) {
        double& since = full_since_[std::size_t(slot)];
        const ChargeState state = hud.slots(slot) ? player_charge(hud.engine, slot, hud.behind) : ChargeState{};
        if (state.phase != ChargeState::Phase::full) since = -1;
        else if (since < 0 || since > hud.now) since = hud.now; // (a loaded state sets a test run's clock back)
        if (state.phase == ChargeState::Phase::none || !models || !numbers) continue;
        if (const auto* model = models->player(slot); !model || model->panel_open) continue;
        const engine::Node* node = numbers->geometry_node("hpnm", slot);
        const engine::DrawItem* anchor = drawn_item(hud.items, node);
        if (!anchor) continue; // the panel is not drawn: no bar either
        const bool flash = since >= 0 && hud.now - since < kChargeFullFlash;
        std::uint64_t part_number = 0x4348415247453000ull; // ("CHARGE0": the bar's own placements)
        for (const auto& part : charge_bar_parts(state, flash)) {
            ++part_number;
            if (!part.empty()) inserts.push_back({node, panel_rect(*anchor, part.box, part.colour, part_number)});
        }
    }
}

void ChargeBarHud::reset() { full_since_.fill(-1); }

} // namespace dw4::game
