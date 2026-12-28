// Stage E: a prediction may overwrite the live engine or replace it altogether.
// What Session::poll can publish in between must still be the last confirmed state.
#include "online/confirmed_facts.hpp"
#include "online_fake_hub.hpp"

#include <array>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace {
using namespace dw4::game::online;
namespace w = dw4::game::online::wire;

// Strings crossing the boundary must own their bytes even for short values.
static_assert(std::is_same_v<decltype(ConfirmedFacts::stage), std::string>);
static_assert(std::is_same_v<decltype(ConfirmedFacts::pending_stage), std::optional<std::string>>);
static_assert(std::is_same_v<decltype(ConfirmedFacts::story), std::optional<dw4::engine::StoryValues>>);
static_assert(std::is_same_v<decltype(ConfirmedFacts::departure), std::optional<dw4::engine::DepartureChoice>>);
static_assert(std::is_same_v<decltype(PresenceFacts::clip), std::string>);
static_assert(std::is_same_v<decltype(PresenceFacts::weapon), std::string>);

int checks = 0;
void check(bool ok, const char* message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}

void fields() {
    ConfirmedFacts before;
    {
        fake::Engine e;
        e.stage_ = "stag0101";
        e.frame_ = 135;
        e.present_ = 0b0111;
        e.dead = 0b0010;
        e.context = 17;
        e.figure_x = 31.5f;
        e.figure_hp = 43;
        e.figure_clip = "a motion longer than the short string buffer";
        e.figure_clip_loops = false;
        e.figure_gesture = {7, true, 95};
        e.figure_busy = true;
        e.own_level = 81;
        e.guest_level_ = {25, 20, 0, 0};
        e.strong_items = true;
        e.story.flags[377] = 1;
        e.story.folder[2] = 1;
        e.story.counters[3] = 14;
        e.heading = HeadingInfo{"stag0102", 3, 1};
        before = ConfirmedFacts::of(e, 2, 847, true);
        check(e.heading.has_value() && e.spawn_reads.empty(), "taking facts consumes no heading and prepares no spawn");
        check(e.level_facts(2).lowered() && before.own.level == 81, "PRESENCE keeps the real level of a capped guest");

        // A displayed future opens the status menu, moves the player, and
        // changes all three story maps. A fresh copy asks for no story.
        e.status_depth_ = 1;
        e.figure_x = 200;
        e.figure_hp = 4;
        e.figure_hidden = true;
        e.figure_clip.assign(256, 'x');
        e.figure_gesture = {};
        e.present_ = 0b0101;
        e.context = 0;
        e.story = {};
        const auto menu = ConfirmedFacts::of(e, 2, 848, false);
        check(menu.shared_status_open && !menu.membership_safe && !menu.joinable && menu.reason == w::NotJoinable::menu,
              "an open shared menu holds membership");
        check(!menu.story && menu.own.figure_hidden && menu.own.hp == 4, "a pass without a story check copies no maps");
        e.status_depth_ = 0;
        e.boss_locked = true;
        const auto boss = ConfirmedFacts::of(e, 2, 849, false);
        check(boss.boss_lock && !boss.joinable && boss.reason == w::NotJoinable::boss, "a boss lock is distinct from a menu");
        check(!ConfirmedFacts::of(e, 1, 849, false).own.in_stage, "a vacant slot cannot publish the previous figure");
    }
    // Even the original engine and its strings no longer exist.
    check(before.tick == 847 && before.slot == 2 && before.stage == "stag0101" && before.context == 17, "confirmed location");
    check(before.joinable && before.reason == w::NotJoinable::none && before.membership_safe && !before.boss_lock &&
              !before.shared_status_open && before.present == 0b0111 && before.alive == 0b0101, "confirmed membership");
    check(before.own.in_stage && before.own.x == 31.5f && before.own.z == 2 && before.own.hp == 43 &&
              before.own.busy && !before.own.figure_hidden, "confirmed position and visibility");
    check(!before.own.clip_loops && before.own.clip == "a motion longer than the short string buffer" &&
              before.own.weapon == "w_test01" && before.own.gesture == dw4::game::GestureShown{7, true, 95}, "owned figure and gesture");
    check(before.story && before.story->flags.at(377) == 1 && before.story->folder.at(2) == 1 && before.story->counters.at(3) == 14,
          "the story comes from the same confirmed state as PRESENCE");
}

void departure() {
    fake::Engine e;
    e.stage_ = "stagIS10";
    e.story.flags[3] = 1;
    const auto title = ConfirmedFacts::of(e, 0, 0, true);
    check(!title.story && !title.own.in_stage && !title.departure, "a selected save at the title has no public story or figure");

    e.stage_ = "stagml11";
    e.gate_menu = true;
    e.gate_point = 2;
    e.transition_steps = 1;
    const auto gate = ConfirmedFacts::of(e, 0, 0, false);
    check(gate.departure && gate.departure->point == 2 && gate.departure->reader == 0 && !gate.pending_stage, "lobby gate");

    std::array<dw4::PadSample, 4> pads{};
    pads[0].buttons = dw4::pad_button::a;
    e.step(pads);
    e.traverse_scene();
    const auto pending = ConfirmedFacts::of(e, 0, 1, false);
    check(!pending.departure && pending.pending_stage == "stag0101" && pending.pending_point == 1 &&
              !pending.own.in_stage && !pending.membership_safe, "a pending load replaces the menu");

    w::BarrierOk ok;
    ok.decision = w::Decision::new_instance;
    ok.stage = e.gate_target;
    ok.own_slot = 2;
    ok.slot_map[0] = 2;
    ok.wid = 7;
    ok.story_mode = w::StoryMode::replace;
    ok.settings.run = {4242, 2, 9};
    e.set_barrier(ok);
    e.step({});
    e.traverse_scene();
    e.gate_target = "stag0102";
    const auto loaded = ConfirmedFacts::of(e, ok.own_slot, 0, false);
    check(e.host_settings && e.host_settings->run.active() && loaded.slot == 2 && loaded.own.z == 2 && loaded.present == 4,
          "the host's mixed world moves the guest to its new slot");
    check(loaded.tick == gate.tick && loaded.load_serial == gate.load_serial + 1 && loaded.stage == "stag0101" &&
              !loaded.pending_stage && !loaded.pending_point && !loaded.departure && loaded.reason == w::NotJoinable::entry_scene,
          "the tick counter alone does not identify a visit");
    check(gate.departure->stage == "stag0101" && gate.departure->menu == "i_zzstchgcur" && pending.pending_stage == "stag0101",
          "the preceding views own both names after the load");
}
} // namespace

int main() {
    try {
        fields();
        departure();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "online confirmed facts: " << checks << " checks\n";
    return 0;
}
