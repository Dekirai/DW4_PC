#include "rollback_picture.hpp"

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

} // namespace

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
    try {
        for (;;) {
            const auto tick = session.rollback_shown();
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
