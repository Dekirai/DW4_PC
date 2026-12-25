#pragma once

// The headless engine the comfort update's tests (0.3.2) run on the game
// data: one engine without cards, a window or sound, fresh level 1 players,
// each step as the host makes it (the step, then the scene's traversal), and
// the step log a save state would keep, so that a test can replay it.
//
// Test code only (header, no source of its own).
#include "dw4/engine/engine.hpp"
#include "dw4/engine/lobby_travel.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/pad.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace comfort {

namespace eng = dw4::engine;
namespace b = dw4::pad_button;

inline int failures = 0, checks = 0;
inline bool check(bool ok, const std::string& what) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
    return ok;
}
// The test's result: 0 or 1.
inline int finish(const char* name) {
    if (failures) {
        std::cerr << name << ": " << failures << " of " << checks << " checks failed\n";
        return 1;
    }
    std::cout << name << ": " << checks << " checks passed\n";
    return 0;
}

// The game data of a data test: argument 1 or DW4_TEST_DATA, empty for none.
inline std::filesystem::path test_data(int argc, char** argv) {
    if (argc > 1 && *argv[1]) return argv[1];
    if (const char* value = std::getenv("DW4_TEST_DATA"); value && *value) return value;
    return {};
}

inline std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return out;
}

inline float flat(const eng::Vec3f& p, const eng::Vec3f& q) { return std::hypot(p.x - q.x, p.z - q.z); }

struct Rig {
    // `cards`: a folder name of this test's own (tests may run side by side).
    Rig(std::filesystem::path data_root, const char* cards, int joined = 1) : data(std::move(data_root)), players(joined) {
        card_root = std::filesystem::temp_directory_path() / "dw4_comfort_tests" / cards;
        std::filesystem::create_directories(card_root / "Card A");
        std::filesystem::create_directories(card_root / "Card B");
        fresh();
        sys().direct_start = true;
        sys().ninzu = players;
        for (std::size_t slot = 0; slot < 4; ++slot) sys().players[slot].joined = int(slot) < players;
    }
    // The game's one system generator belongs to the process, not to an
    // engine, and a new engine seeds it: a rig made while another one is in
    // play (a replay beside it) gives it back as it was.
    ~Rig() { eng::fight::generator() = outside_; }
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    std::filesystem::path data, card_root;
    std::unique_ptr<eng::Engine> engine;
    int players = 1;

    // What a save state keeps: the steps since the running stage's load.
    struct Step {
        std::array<dw4::PadSample, 4> pads{};
        bool travel = false, drawn = false;
        std::uint64_t print = 0; // Engine::net_fingerprint after the step, with keep_prints
    };
    std::vector<Step> log;
    bool load_drawn = false, keep_prints = false;
    // The port events of the last step. `collect_events` counts from fresh() on.
    std::vector<eng::PortEvent> events;
    bool collect_events = true;
    // A drawn step's picture, in place of the traversal alone (the presentation
    // tests: the host's render and what is laid over it).
    std::function<void()> picture;

    eng::GameSystem& sys() { return *engine->get<eng::GameSystem>(); }
    eng::GameSystem::PlayerSlot& player(int slot = 0) { return sys().players[std::size_t(slot)]; }
    const eng::ModelCtrlManager::ModelRam* model(int slot = 0) { return engine->get<eng::ModelCtrlManager>()->player(slot); }
    bool window() { return engine->get<eng::SubWindowManager>()->window_open(); }
    eng::Vec3f position(int slot = 0) {
        const auto* ram = model(slot);
        if (!ram || !ram->node) return {};
        const auto& m = ram->node->matrix;
        return {m(3, 0), m(3, 1), m(3, 2)};
    }
    // Degrees, 0 = +Z, 90 = +X (lobby_travel.hpp).
    float yaw(int slot = 0) {
        const auto* ram = model(slot);
        if (!ram || !ram->node) return 0;
        return std::atan2(ram->node->matrix(2, 0), ram->node->matrix(2, 2)) * 180.0f / 3.14159265f;
    }

    // An engine in the state before its first stage.
    void fresh() {
        engine = std::make_unique<eng::Engine>(data);
        engine->set_card_root(card_root);
        eng::CardSetting none;
        none.mode = eng::CardSetting::Mode::none;
        engine->set_card_setting(0, none);
        engine->set_card_setting(1, none);
        engine->cheats() = eng::Cheats{};
        engine->cheats().fast_loading = true;
        engine->cheats().god = true;
        engine->set_port_events(collect_events);
        log.clear();
        serial_ = 0;
        load_drawn = false;
    }

    std::array<dw4::PadSample, 4> pads(std::uint32_t buttons = 0, int slot = 0) const {
        std::array<dw4::PadSample, 4> out{};
        for (int i = 0; i < players; ++i) out[std::size_t(i)].connected = true;
        out[std::size_t(slot)].buttons = buttons;
        return out;
    }
    void step(const std::array<dw4::PadSample, 4>& samples, bool travel = false) {
        engine->step(samples, false, travel);
        const bool drawn = !engine->held();
        events = engine->take_port_events();
        if (drawn) picture ? picture() : engine->traverse_scene();
        const auto* snapshot = engine->stage_snapshot();
        if (snapshot && snapshot->serial != serial_) {
            serial_ = snapshot->serial;
            log.clear();
            load_drawn = drawn;
        } else {
            log.push_back({samples, travel, drawn, keep_prints ? engine->net_fingerprint() : 0});
        }
    }
    void step(std::uint32_t buttons = 0, bool travel = false, int slot = 0) { step(pads(buttons, slot), travel); }
    void idle(int steps) {
        for (int i = 0; i < steps; ++i) step();
    }
    // A press of 3 steps, then `wait` idle ones.
    void press(std::uint32_t button, int wait = 40, bool travel = false, int slot = 0) {
        for (int i = 0; i < 3; ++i) step(button, travel, slot);
        idle(wait);
    }

    // Every joined player stands with its own control and nothing runs.
    bool settled() {
        if (engine->loading() || !engine->stage_active() || engine->pending_stage() || engine->demo().running() || window()) return false;
        for (int slot = 0; slot < players; ++slot) {
            const auto* ram = model(slot);
            if (!ram || !ram->generated || !ram->node || !ram->control_enabled || ram->panel_open) return false;
            if (ram->seq_name != "SQ_WAIT" && ram->seq_name != "SQ_WALK") return false;
        }
        return true;
    }
    // Until everybody stands (30 steps in a row). A talk that started by
    // itself waits for a button: after 10 seconds without control it is paged
    // through with A (not earlier, or the press would talk to the keeper in
    // front of an arrival). False when it never comes to that.
    bool settle(int limit = 6000) {
        int calm = 0, busy = 0;
        for (int i = 0; i < limit; ++i) {
            const bool running = !engine->loading() && engine->stage_active() && !settled();
            busy = running ? busy + 1 : 0;
            step(busy > 600 && busy % 40 < 3 ? b::a : 0u);
            calm = settled() ? calm + 1 : 0;
            if (calm >= 30) return true;
        }
        return false;
    }
    // A stage from the outside, at an arrival point; the flags are the
    // caller's (engine->flags(), before this).
    bool enter(const std::string& stage, int point = 0) {
        engine->get<eng::PlayerPointManager>()->set_point_no(point);
        engine->request_stage(stage);
        step();
        return settle() && lower(engine->stage_name()) == lower(stage);
    }

    // What the game carries into its next stage: that stage's snapshot.
    std::vector<std::uint8_t> carried() {
        const auto before = serial_;
        engine->get<eng::PlayerPointManager>()->set_point_no(1);
        engine->request_stage("stagml11");
        for (int i = 0; i < 600 && serial_ == before; ++i) step();
        return serial_ == before ? std::vector<std::uint8_t>{} : engine->snapshot_bytes(eng::SnapshotForm::raw);
    }

    // The log again on a new engine, as a save state file's load does.
    // Returns the steps whose fingerprint differs from the recorded one
    // (keep_prints), -1 when there is nothing to replay.
    int replay_differences(const eng::StageSnapshot& snapshot, const std::vector<Step>& steps, bool drawn) {
        fresh();
        engine->restore(snapshot);
        if (drawn) engine->traverse_scene();
        if (steps.empty()) return -1;
        int different = 0;
        for (const auto& s : steps) {
            engine->step(s.pads, false, s.travel);
            if (s.drawn) engine->traverse_scene();
            (void)engine->take_port_events();
            if (engine->net_fingerprint() != s.print) ++different;
        }
        serial_ = engine->stage_snapshot() ? engine->stage_snapshot()->serial : 0;
        return different;
    }

private:
    eng::SystemRandom outside_ = eng::fight::generator(); // (read before fresh())
    std::uint64_t serial_ = 0;
};

} // namespace comfort
