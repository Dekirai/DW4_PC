#include "rollback_picture.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <stdexcept>
#include <string>
#include <utility>

namespace dw4::game {
namespace {

online::Hold hold(engine::Engine& engine) {
    using Stop = engine::Engine::PreviewHold;
    using online::Hold;
    switch (engine.preview_hold()) {
    case Stop::none: return Hold::none;
    case Stop::gate: return Hold::gate;
    case Stop::loading: return Hold::loading;
    case Stop::fork: return Hold::fork;
    case Stop::movie: return Hold::movie;
    case Stop::card: return Hold::card;
    }
    return Hold::loading;
}

PartnerMotion::Positions feet(engine::Engine& engine, const online::Session& session) {
    PartnerMotion::Positions out{};
    auto* models = engine.get<engine::ModelCtrlManager>();
    if (!models || !engine.stage_active() || engine.loading() || !engine.presenting() || engine.held()) return out;
    const int watched = engine.picture_slot();
    for (int i = 0; i < 4; ++i) {
        if (i == session.own_slot() || i == watched || !(session.present() & (1u << i))) continue;
        const auto member = session.slot_member(i);
        const auto* ram = models->player(i);
        if (!member || !ram || !ram->node || !ram->generated || ram->hp <= 0 || engine.own_scene_running(i)) continue;
        const auto& m = ram->node->matrix;
        const bool walking = !ram->ride && (ram->seq_name == "SQ_WALK" || ram->seq_name == "SQ_WAIT");
        out[std::size_t(i)] = PartnerMotion::Sample{{m(3, 0), m(3, 1), m(3, 2)}, *member, ram->life, walking};
    }
    return out;
}

} // namespace

// Only fresh host draw lists. The shadow proxy and held weapons keep the
// actor's owner, even after form substitution. Leave projectiles alone.
void RollbackDisplay::place_partners(engine::Engine& engine, std::vector<engine::DrawItem>& items, engine::ShadowFrame& shadow) const {
    const auto& by = partners.offsets();
    for (std::size_t i = 0; i < by.size(); ++i) {
        if (by[i].x == 0.f && by[i].z == 0.f) continue;
        auto* models = engine.get<engine::ModelCtrlManager>();
        const auto* actor = models ? models->player(int(i)) : nullptr;
        if (!actor || !actor->node) continue;
        auto move = [&](const engine::Node* owner, std::vector<engine::DrawItem>& list) {
            for (auto& item : list) {
                if (item.owner != owner) continue;
                item.model(3, 0) += by[i].x;
                item.model(3, 2) += by[i].z;
            }
        };
        move(actor->node, items);
        move(actor->node, shadow.casters);
        if (actor->status) {
            // The status work stores a model index per icon, including its frame (status.cpp).
            static constexpr const char* names[]{"i_stdownic01", "i_stdownic02", "i_stdownic03", "i_stdownic04",
                                                  "i_stdownic05", "i_stdownic09", "i_stdownic10", "i_stdownic06",
                                                  "i_stdownic07", "i_stdownic08", "i_rareicon", "i_stdownic00"};
            for (std::size_t k = 0; k < std::size(names); ++k) {
                const int id = actor->status->icon[k];
                if (id < 0) continue;
                const auto* icon = models->find(names[k], id);
                if (icon && icon->generated && icon->node) move(icon->node, items);
            }
        }
    }
}

bool RollbackPicture::begin(online::Session& session, bool draw, double elapsed, double frame_ms, double work_ms) {
    if (!session.rollback_active() || !home_.in_arena() || !home_.confirmed())
        throw std::logic_error("rollback: no confirmed session engine");
    session_ = &session;
    if (!draw && !session.rollback_redraw()) {
        session.rollback_reuse();
        session.rollback_end_pass(elapsed, frame_ms, work_ms);
        return false;
    }

    work_ms += std::exchange(display_.restore_ms, 0.0);
    auto& engine = home_.engine();
    auto& cost = session.rollback_cost();
    // Includes host writes since the preceding pass even if the relay did
    // not seal a tick. All confirmed steps have had their traversal.
    const auto commit = Clock::now();
    home_.commit();
    const double committed = ms(commit);
    work_ms += committed;
    // The telemetry still gives wall time, including scans. The adaptive
    // budget measures what a player runs. A full heap scan after every
    // commit would otherwise prevent the very predictions it must check.
    const double checks = std::exchange(display_.restore_checks, 0.0) + home_.diagnostic_ms();
    cost.commit(std::max(0.0, committed - home_.diagnostic_ms()));

    std::string failure;
    PartnerMotion::Positions replayed{}, first{};
    bool first_step = true;
    try {
        for (;;) {
            const auto tick = session.rollback_shown();
            if (draw && display_.shown == tick) replayed = feet(engine, session);
            const auto stop = hold(engine);
            const auto pads = session.next_guess(stop, std::chrono::duration<double>(Clock::now().time_since_epoch()).count());
            if (!pads) break;
            const auto start = Clock::now();
            if (home_.confirmed()) {
                display_.effects.begin_preview(engine);
                home_.predict();
            }
            engine.step(*pads);
            if (!engine.held()) engine.traverse_scene();
            display_.effects.predict(engine, tick);
            if (draw && first_step) first = feet(engine, session);
            first_step = false;
            const double step = ms(start);
            cost.step(step);
            work_ms += step;
        }
    } catch (const std::exception& e) {
        failure = std::string("rollback: prediction failed: ") + e.what();
    } catch (...) {
        failure = "rollback: prediction failed";
    }
    // Never rewind storage still owned by an exception.
    if (!failure.empty()) {
        std::fprintf(stderr, "%s\n", failure.c_str());
        display_.effects.reset();
        restore();
        session.rollback_failed();
    }
    const auto shown = session.rollback_shown();
    const bool moved = display_.shown != shown;
    if (draw && failure.empty() && session.rollback_active())
        display_.partners.update(shown, session.visits(), replayed, feet(engine, session), first);
    else
        display_.partners = {};
    display_.shown = shown;
    session.rollback_end_pass(elapsed, frame_ms, work_ms, checks);
    return moved;
}

void RollbackPicture::restore() {
    if (!session_ || home_.confirmed()) return;
    const auto start = Clock::now();
    home_.restore(); // drops draw lists and other borrowed pointers
    display_.restore_ms = ms(start);
    display_.restore_checks = home_.diagnostic_ms();
    session_->rollback_cost().restore(std::max(0.0, display_.restore_ms - display_.restore_checks));
    session_->rollback_restored();
}

void RollbackPicture::finish() {
    restore();
    session_ = nullptr;
}

} // namespace dw4::game
