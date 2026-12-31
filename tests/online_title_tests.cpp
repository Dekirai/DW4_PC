// Round I1a (docs/SEAMLESS.md 19.5.1): Play's title driver. Without game
// data: the decisions per screen and the press rhythm. With the game data
// (DW4_TEST_DATA): the real title, the character select and the online
// card, driven from different start offsets into stagML11 with the card
// box's character, and the difficulty dialog (answered by a test run's
// difficulty, or handed to the player and back).

#include "dw4/card_store.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/extra_forms.hpp"
#include "dw4/engine/game_options.hpp"
#include "dw4/engine/scene_graph.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online.hpp"
#include "dw4/engine/save_menu.hpp"
#include "dw4/pad.hpp"
#include "dw4/save_data.hpp"
#include "online/character.hpp"
#include "online/engine_link.hpp"
#include "online/title_driver.hpp"
#include "title_entry.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace dw4::game::online;
namespace button = dw4::pad_button;

namespace {
int checks = 0;
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

TitleView title_view() {
    TitleView v;
    v.stage = "stagis10";
    v.ready = true;
    return v;
}

TitleView panel_view(int state, int sub, int detail) {
    auto v = title_view();
    v.title_state = 8;
    v.ctrl_state = 2;
    dw4::engine::LoadIntf2Manager::PanelView p;
    p.state = state;
    p.sub = sub;
    p.detail = detail;
    v.panel = p;
    return v;
}

using Kind = TitleDriver::Want::Kind;

void decisions() {
    const dw4::game::TitleEntry entry;
    check(!entry.enabled(-1, true, true, false), "no Online entry outside TITLE2");
    check(entry.enabled(2, true, false, false) && entry.enabled(2, true, true, false), "Online opens the screens before and during a session");
    check(!entry.enabled(2, true, false, true) && !entry.enabled(2, true, true, true), "LAN keeps the Online entry out");
    check(!entry.enabled(2, false, false, false) && !entry.enabled(2, false, true, false), "no Online entry without the screens");
    check(entry.enabled(2, false, false, false, true) && !entry.enabled(2, false, true, false, true), "the picture test is offline only");
    TitleDriver d;
    d.start({2, std::nullopt, 5400});
    auto v = title_view();
    v.title_state = 1;
    v.title_sub = 2;
    v.title_step = 1;
    check(d.decide(v).kind == Kind::press && d.decide(v).button == button::start, "press start: START");
    v.title_detail = 1000; // the prompt timed out: the attract demo
    check(d.decide(v).kind == Kind::wait, "the attract demo: nothing");
    v = title_view();
    v.title_state = 2;
    v.title_sub = 1;
    v.title_step = 1;
    check(d.decide(v).button == button::a, "Game Start under the cursor: A");
    v.title_cursor = 2;
    check(d.decide(v).button == button::up, "the cursor on Online: up");
    v.ready = false;
    check(d.decide(v).kind == Kind::wait, "a load: nothing");
    v.ready = true;
    v.stage = "stagis09";
    check(d.decide(v).kind == Kind::wait, "another stage: nothing");

    auto p = panel_view(3, 2, 0);
    check(d.decide(p).button == button::down, "Create Digimon under the cursor: down");
    p.panel->cursor = 1;
    check(d.decide(p).button == button::a, "Call Digimon: A");
    p.panel->detail = 1;
    check(d.decide(p).kind == Kind::wait, "the cursor moving: nothing");
    TitleDriver fresh;
    fresh.start({std::nullopt, std::nullopt, 5400});
    check(fresh.decide(panel_view(3, 2, 0)).kind == Kind::hand_over, "no online character: the original new-character flow");
    check(d.decide(panel_view(4, 2, 0)).kind == Kind::hand_over, "the partner selection: the player's");

    p = panel_view(6, 1, 0);
    p.panel->slot_phase = 1;
    p.panel->slot_cursor = 1;
    check(d.decide(p).button == button::up, "slot B under the cursor: up");
    p.panel->slot_cursor = 0;
    check(d.decide(p).button == button::a, "slot A: A");
    p.panel->slot_step = 1;
    check(d.decide(p).kind == Kind::wait, "the slot cursor moving: nothing");
    p = panel_view(6, 1, 1);
    p.panel->message_prompt = true;
    p.panel->message_step = 1;
    check(d.decide(p).kind == Kind::hand_over, "a card message: the player's");
    p = panel_view(6, 1, 1);
    p.entry_state = 5;
    check(d.decide(p).kind == Kind::wait, "the card read: nothing");

    // The boxes 0 1 / 2 3: box 2 from 1 (left, then down), box 3, box 0.
    p = panel_view(7, 1, 3);
    p.panel->box_cursor = 1;
    check(d.decide(p).button == button::down, "box 2 from box 1: down first");
    p.panel->box_cursor = 3;
    check(d.decide(p).button == button::left, "box 2 from box 3: left");
    p.panel->box_cursor = 2;
    check(d.decide(p).button == button::a, "box 2: A");
    p.panel->box_step = 1;
    check(d.decide(p).kind == Kind::wait, "the box cursor moving: nothing");
    TitleDriver zero;
    zero.start({0, std::nullopt, 5400});
    p = panel_view(7, 1, 3);
    p.panel->box_cursor = 3;
    check(zero.decide(p).button == button::up, "box 0 from box 3: up");
    p.panel->box_cursor = 1;
    check(zero.decide(p).button == button::left, "box 0 from box 1: left");

    // The difficulty dialog: the player's, or a test run's answer.
    p = panel_view(8, 0, 0);
    p.panel->detail2 = 1;
    p.panel->diff_done = false;
    p.panel->diff_count = 3;
    p.panel->diff_phase = 1;
    check(d.decide(p).kind == Kind::player, "the difficulty dialog: the player's");
    TitleDriver hard;
    hard.start({0, 2, 5400});
    check(hard.decide(p).button == button::down, "Very Hard from Normal: down");
    p.panel->diff_cursor = 2;
    check(hard.decide(p).button == button::a, "Very Hard: A");
    p.panel->diff_count = 2; // (a box with one clear: Normal / Hard)
    p.panel->diff_cursor = 1;
    check(hard.decide(p).button == button::a, "Very Hard asked, Hard the last row: A");
    p = panel_view(8, 3, 1);
    check(d.decide(p).button == button::start, "the status window, controller 1: START");
    check(d.decide(panel_view(8, 1, 1)).kind == Kind::wait, "waiting for the other panels: nothing");
}

void rhythm() {
    TitleDriver d;
    d.start({0, std::nullopt, 200});
    check(d.covering() && d.changed(), "started: the loading screen");
    auto v = title_view();
    v.title_state = 1;
    v.title_sub = 2;
    v.title_step = 1;
    check(d.step(v) == button::start, "the first step presses");
    check(d.step(v) == 0, "then one step up");
    int pressed_at = -1;
    for (int i = 0; i < 40 && pressed_at < 0; ++i)
        if (d.step(v) == button::start) pressed_at = i;
    check(pressed_at >= 25 && pressed_at <= 30, "the same screen again after half a second (" + std::to_string(pressed_at) + ")");
    (void)d.step(v);
    v.title_state = 2;
    v.title_sub = 1;
    v.title_step = 1;
    check(d.step(v) == button::a, "a new screen: at once");
    // The dialog lifts the loading screen and gives it back.
    auto p = panel_view(8, 0, 0);
    p.panel->detail2 = 1;
    p.panel->diff_done = false;
    check(d.step(p) == 0 && d.phase() == TitleDriver::Phase::player && !d.covering() && d.active() && d.changed(), "the dialog: the player's");
    p.panel->diff_done = true;
    (void)d.step(p);
    check(d.phase() == TitleDriver::Phase::driving && d.covering() && d.changed(), "after the dialog: driving again");
    auto lobby = title_view();
    lobby.stage = "stagml11";
    lobby.game_started = true;
    lobby.ready = false;
    (void)d.step(lobby);
    check(d.active(), "the lobby loading: still driving");
    lobby.ready = true;
    (void)d.step(lobby);
    check(d.phase() == TitleDriver::Phase::done && !d.active() && d.changed(), "the lobby plays: done (" + d.note() + ")");
    check(d.step(lobby) == 0, "done: nothing more");

    TitleDriver slow;
    slow.start({0, std::nullopt, 50});
    for (int i = 0; i < 60; ++i) (void)slow.step(title_view());
    check(slow.phase() == TitleDriver::Phase::gave_up && !slow.covering(), "no lobby in time: the player takes over");
    TitleDriver none;
    none.start({std::nullopt, std::nullopt, 50});
    (void)none.step(panel_view(3, 2, 0));
    check(none.phase() == TitleDriver::Phase::handed_over, "no online character: handed over at Create Digimon");
}

// The host's extra exit line (19.5.4) for a stage group of one: an exit
// mat's script leads home when every stage it names is a hub stage.
void exit_scripts() {
    using namespace std::string_literals;
    check(chunk_leads_home("\x1b\0\0\0funcStageChange\0\x09\0\0\0stagML11\0"s), "a mat naming stagML11 leads home");
    check(chunk_leads_home("x stagml02 y STAGML11"s), "two hub stages lead home");
    check(!chunk_leads_home("funcStageChange stag0102"s), "a field does not");
    check(!chunk_leads_home("stagML11 dng101b1"s), "a hub and a dungeon: not only home");
    check(!chunk_leads_home("stagML11 dngq3b1e"s), "a hub and a quest dungeon: not only home");
    check(!chunk_leads_home("funcStageChange stageNo"s), "no stage named: no line");
    check(!chunk_leads_home("xstagML11"s) && !chunk_leads_home("stagML112"s), "only whole names count");
    check(chunk_leads_home("stagIS12"s), "a UI stage is a hub stage too");
}

// ---------------------------------------------------------------------------
// With the game data.
// Read the active line's source text from the game's title scene. A label
// left behind on a disabled switch does not count as a visible row.
const dw4::engine::GeometryData* title_geometry(const dw4::engine::Node* node, int depth = 0) {
    if (!node || depth > 8) return nullptr;
    if (node->runtime_geometry) return node->runtime_geometry.get();
    for (auto* child : node->children)
        if (const auto* found = title_geometry(child, depth + 1)) return found;
    return nullptr;
}

bool title_visible(const dw4::engine::Node* at, const dw4::engine::Node* target, int depth = 0) {
    if (!at || depth > 64) return false;
    if (at == target) return true;
    for (std::size_t i = 0; i < at->children.size(); ++i)
        if (at->child_enabled(i) && title_visible(at->children[i], target, depth + 1)) return true;
    return false;
}

// Open both pages on the original j_optionwin02. Test the same sequence
// with different local settings and with and without a host observing it.
std::vector<std::uint64_t> title_options(const std::filesystem::path& data, bool observe) {
    using namespace dw4::engine;
    using game_options::Key;
    Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_title_tests_cards");
    CardSetting none;
    none.mode = CardSetting::Mode::none;
    engine.set_card_setting(0, none);
    engine.set_card_setting(1, none);
    engine.set_port_events(observe);
    engine.request_stage("stagis10");
    const auto* title = engine.get<Title2Manager>();
    auto* text = engine.get<TextCtlManager>();
    const auto step = [&](std::uint32_t buttons) {
        std::array<dw4::PadSample, 4> pads{};
        pads[0].connected = true;
        pads[0].buttons = buttons;
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    };
    for (int i = 0; i < 3000 && !title->menu_waiting(); ++i)
        step(title->state() == 1 && title->sub() == 2 && title->step() == 1 ? button::start : 0);
    check(title->menu_waiting(), "options: title ready");
    std::vector<std::string> values(static_cast<std::size_t>(Key::count));
    values[int(Key::quick_menus)] = observe ? "Fast" : "Original";
    values[int(Key::map_enabled)] = observe ? "On" : "Off";
    values[int(Key::volume)] = observe ? "60%" : "80%";
    text->set_option_values(engine, values);
    std::vector<std::uint64_t> prints;
    const auto press = [&](std::uint32_t buttons, int wait = 40) {
        for (int i = 0; i < 3; ++i) step(buttons);
        for (int i = 0; i < wait; ++i) step(0);
        prints.push_back(engine.net_fingerprint());
    };
    const auto changes = [&](Key key = Key::count, int delta = 0) {
        int count = 0;
        for (const auto& event : engine.take_port_events()) {
            if (event.kind != PortEvent::Kind::option_changed) continue;
            check(event.slot == -1 && event.value == int(key) && event.extra == delta, "options: title key and direction");
            ++count;
        }
        check(count == int(observe && key != Key::count), "options: exactly one change per adjustment and none on navigation");
    };
    const auto line = [&](int index) -> std::u16string {
        const auto* node = text->line_node("TITLEFONT01", "font10" + std::to_string(index));
        check(node != nullptr, "options: original title font line " + std::to_string(index));
        if (!title_visible(engine.global_root(), node)) return {};
        const auto* geometry = title_geometry(node);
        const auto source = text->line_of(geometry);
        check(source && source->text && !geometry->positions.empty(), "options: visible text geometry " + std::to_string(index));
        return *source->text;
    };
    const auto main_page = [&] {
        return title->state() == 4 && title->sub() == 1 && title->step() == 0 &&
               line(0) == u"Dungeon camera" && line(1) == u"Light" && line(2) == u"More options" &&
               line(5) == u"Open" && line(6) == u"Return to Menu";
    };
    const auto more_page = [&] {
        check(title->state() == 4 && title->step() == 0 && line(0) == u"Game menus" &&
                  line(1) == u"Global map" && line(2) == u"Master volume" && line(6) == u"Return",
              "options: all four native rows on page two");
        int index = 3;
        for (const auto key : {Key::quick_menus, Key::map_enabled, Key::volume}) {
            const auto token = game_options::token(key, true);
            check(line(index++) == std::u16string(token.begin(), token.end()), "options: right field holds only the shared value token");
        }
    };
    press(button::down);
    press(button::a, 180);
    check(main_page(), "options: More options on the unused language row");
    const auto camera = line(3), light = line(4);
    press(button::right);
    press(button::down);
    press(button::left);
    press(button::down);
    const auto edited_camera = line(3), edited_light = line(4);
    check(edited_camera != camera && edited_light != light, "options: original edits still work");
    press(button::right);
    check(main_page(), "options: no language selector on More options");
    press(button::a);
    changes();
    more_page();
    if (observe) {
        const auto* label = text->line_node("TITLEFONT01", "font103");
        const auto size = title_geometry(label)->positions.size();
        values[int(Key::quick_menus)] = "Original";
        text->set_option_values(engine, values);
        check(title_geometry(label)->positions.size() > size, "options: live value changed from Fast to Original");
        more_page();
    }
    for (const auto key : {Key::quick_menus, Key::map_enabled, Key::volume}) {
        press(button::a);
        changes(key, 1);
        press(button::left);
        changes(key, -1);
        press(button::right);
        changes(key, 1);
        press(button::down);
    }
    press(button::right); // Return is not a value
    press(button::a);
    changes();
    check(main_page() && line(3) == edited_camera && line(4) == edited_light, "options: Return restores the original edits");
    press(button::a); // back on More options
    more_page();
    press(button::down);
    press(button::b);
    changes();
    check(main_page() && line(3) == edited_camera && line(4) == edited_light, "options: B only closes page two");
    press(button::down);
    press(button::a, 180);
    changes();
    check(title->menu_waiting(), "options: Return to Menu still works");
    for (int i = 0; i <= 6; ++i) check(line(i).empty(), "options: title lines close");

    step(0);
    press(button::down);
    press(button::a, 180);
    check(main_page() && line(3) == edited_camera && line(4) == edited_light, "options: camera and light edits committed");
    press(button::down);
    press(button::down);
    press(button::b, 180);
    changes();
    check(title->menu_waiting(), "options: B leaves the original option menu");
    return prints;
}

// The extra form's progress (every account that may have it carries it from the first load on), and playing her.
enum class Extra { none, progress, active };
CharacterRecord record_for(std::uint32_t unique, const char* name, bool cleared, Extra extra, int ultimate_flag = 0) {
    dw4::save::Record r;
    r.blank = false;
    r.used = true;
    r.unique = unique;
    r.digimon = "p_dorumon";
    r.name = dw4::save::name_to_card(name);
    r.level = 12;
    r.hp = r.max_hp = 160;
    r.devices.fill(-1);
    r.disks.fill(-1);
    r.bank.fill(-1);
    r.power_socket.fill(-1);
    r.power_pocket.fill(-1);
    r.main_slot = r.sub_slot = -1;
    r.main_pocket.fill(-1);
    r.base_level.fill(1);
    // A box with a clear: hostLoad.lua's LISsetDifficultMax offers the dialog
    // (flag 77, found by bisecting the 1,024 story flags against the dialog;
    // flag 711 alone does too).
    if (cleared) r.flags[77] = 1;
    if (ultimate_flag) {
        r.flags[std::size_t(ultimate_flag)] = 1;
        r.flags[88] = r.flags[78] = r.flags[547] = 1; // Very Hard phase 7, first boss and a key
    }
    if (extra != Extra::none) {
        r.extra = dw4::save::ExtraForm{extra == Extra::active, 7, 111};
        r.extra->skill.fill(1);
        if (extra == Extra::active) { // (the retail record beside her: Agumon's, at her level)
            r.digimon = "p_agumon";
            r.base_isuse[0] = 1;
            r.extra->level = r.level;
        }
    }
    CharacterRecord out{};
    const auto bytes = dw4::save::encode(r);
    std::copy(bytes.begin(), bytes.end(), out.begin());
    out.extra = r.extra;
    return out;
}

struct Drive {
    bool reached = false;
    std::string stage;
    int frames = 0, presses = 0, difficulty = -1, player_steps = 0;
    std::uint32_t unique = 0;
    std::string phase, note;
    bool dialog = false, ultimate_layout = false;
    int species = -1;
};

// From the online lobby, save the called character over its own box and
// decline Continue. The room stays connected on the way back to TITLE2.
void save_and_return(dw4::engine::Engine& engine, const TitleDriver& driver) {
    dw4::game::TitleEntry entry;
    engine.title_game_start = false;
    engine.set_port_events(true);
    engine.request_stage("stagis12");
    bool wrote = false;
    for (int i = 0; i < 4500 && !engine.title_online_request(); ++i) {
        std::array<dw4::PadSample, 4> pads{};
        pads[0].connected = true;
        const auto v = read_title(engine);
        engine.set_title_online_entry(entry.enabled(v.title_state, !driver.active(), engine.online().enabled, false));
        if (v.ready && v.stage == "stagis12") {
            // Confirm through Done saving. After the box closes, move to
            // No in the Continue prompt before the next confirmation.
            if (i % 45 == 0) pads[0].buttons = button::a;
            if (wrote && i % 45 == 23) {
                auto* ctrl = engine.get<dw4::engine::SaveCtrlManager>();
                if (ctrl && !ctrl->common().players[0].card) pads[0].buttons = button::down;
            }
        } else if (v.ready && v.stage == "stagis10" && i % 30 == 0) {
            if (v.title_state == 1) pads[0].buttons = button::start;
            if (v.title_state == 2 && v.title_sub == 1 && v.title_step == 1)
                pads[0].buttons = v.title_cursor == 2 ? button::a : button::down;
        }
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
        for (const auto& event : engine.take_port_events())
            if (event.kind == dw4::engine::PortEvent::Kind::card_written && event.extra == 0) wrote = true;
    }
    const auto v = read_title(engine);
    check(wrote, "the manual save wrote the online character to box 0");
    check(v.stage == "stagis10" && engine.online().enabled, "Continue: No returns to the title in the same room");
    check(v.title_cursor == 2 && engine.title_online_request() && !engine.title_game_start,
          "after saving, Start, Down, Down, A opens Online without starting another game");
}

// The title from stagIS10 with the online card (box `box` holds the
// character) and the online rules; `idle` steps before the driver starts;
// `player` answers the dialog as a player would when the driver hands it over.
Drive drive(const std::filesystem::path& data, int box, int idle, std::optional<int> difficulty, bool cleared,
            const std::function<std::uint32_t(const TitleView&, int)>& player = nullptr, Extra extra = Extra::none, int ultimate_flag = 0, bool tester = false) {
    Drive out;
    const auto folder = std::filesystem::temp_directory_path() / ("dw4_title_tests_" + std::to_string(box) + "_" + std::to_string(idle));
    std::filesystem::create_directories(folder);
    const auto card_a = folder / "online_card.dat", card_b = folder / "never_written.dat";
    std::filesystem::remove(card_b);
    const auto gci = card_with_record(nullptr, record_for(4242u + std::uint32_t(box), "Kim", cleared, extra, ultimate_flag), box, false, 0);
    {
        auto store = dw4::save::CardStore::single_file(card_a, card_b);
        std::string error;
        if (!store.write(0, gci, &error)) throw std::runtime_error("the test card: " + error);
    }
    dw4::engine::Engine engine(data);
    engine.set_card_store(dw4::save::CardStore::single_file(card_a, card_b));
    engine.set_card_setting(0, {});
    dw4::engine::CardSetting absent;
    absent.mode = dw4::engine::CardSetting::Mode::none;
    engine.set_card_setting(1, absent);
    dw4::engine::OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0001;
    rules.kuzuhamon = extra == Extra::none ? 0 : 0b0001;
    engine.set_online(rules);
    engine.title_test_account = tester;
    engine.set_split_identity(0);
    engine.set_view_slot(0);
    engine.request_stage("stagis10");
    TitleDriver driver;
    const auto found = character_box(gci, 0); // (as Play asks it)
    int player_step = 0;
    for (int i = 0; i < 9000; ++i) {
        std::array<dw4::PadSample, 4> pads{};
        pads[0].connected = true;
        const auto view = read_title(engine);
        if (!out.ultimate_layout && view.panel && view.panel->diff_count == 4 &&
            view.panel->diff_phase == 1 && view.panel->diff_step == 0) {
            const auto* text = engine.get<dw4::engine::TextCtlManager>();
            const auto row = [&](const char* name, const char16_t* expected) {
                const auto* node = text->line_node("CHRSELFONT08", name);
                const auto* geometry = title_geometry(node);
                if (!geometry || geometry->positions.empty() || !title_visible(engine.global_root(), node)) return false;
                const auto line = text->line_of(geometry);
                return line && line->align == 3 && line->text && *line->text == expected;
            };
            out.ultimate_layout = row("font000", u"Normal") && row("font001", u"Hard") &&
                                  row("font002", u"Very Hard") && row("font003", u"Ultimate");
        }
        if (i == idle) driver.start({found, difficulty, 5400});
        if (i >= idle) {
            pads[0].buttons = driver.step(view);
            if (driver.phase() == TitleDriver::Phase::player) {
                out.dialog = true;
                ++out.player_steps;
                if (player) pads[0].buttons = player(view, player_step++);
            }
            if (view.panel && view.panel->state == 8 && view.panel->detail2 == 1) out.dialog = true;
            if (!driver.active() && i > idle) break;
        }
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    }
    out.frames = int(engine.frame());
    out.presses = driver.presses();
    out.phase = title_phase_name(driver.phase());
    out.note = driver.note();
    out.stage = engine.stage_name();
    if (const auto* sys = engine.get<dw4::engine::GameSystem>()) {
        out.reached = driver.phase() == TitleDriver::Phase::done && sys->game_started && sys->players[0].joined;
        out.unique = sys->players[0].unique;
        out.species = sys->players[0].stats.species;
        out.difficulty = sys->difficulty;
        if (out.reached && tester)
            for (int id : {406, 407, 408, 81, 875}) check(!engine.flag_on(id), "test access awards no clears");
        if (out.reached && ultimate_flag && (out.difficulty == 2 || out.difficulty == 3)) {
            const bool vh = out.difficulty == 2;
            check(engine.flag_on(88) && engine.flag_on(78) && engine.flag_on(547), "retain Very Hard storage");
            check(engine.flag_on(86) == vh && engine.flag_on(67) == vh && (sys->flag_folder.contains(5) && sys->flag_folder.at(5)) == vh,
                  "gameStart.lua restores only the selected difficulty's gates, phase and keys");
        }
    }
    if (out.reached && box == 0 && idle == 0 && extra == Extra::none) save_and_return(engine, driver);
    engine.set_online(dw4::engine::OnlineRules{});
    std::filesystem::remove_all(folder);
    return out;
}

// The exit mats (funcStageChange) of a field and of a dungeon's last floor:
// stag0101's lead to dng101b1, stagGF01 and stag0102 (none home), dng101b2's
// matz02 leads home (a scan of every stage of areas.json found 29 such mats,
// all on dungeons' last floors, boss stages, quest dungeons and stag0401's
// mats00; TITLE_TESTS_SCAN=stage,... repeats it).
std::pair<int, std::string> exit_mats(const std::filesystem::path& data, const char* stage, int& away) {
    dw4::engine::Engine engine(data);
    engine.request_stage(stage);
    for (int i = 0; i < 600 && !(engine.presenting() && !engine.loading()); ++i) engine.step({});
    int home = 0;
    away = 0;
    std::string names;
    engine.for_each_script([&](std::string_view name, std::string_view chunk) {
        if (chunk.find("funcStageChange") == std::string_view::npos || name.rfind("mat", 0) != 0) return;
        const bool leads = chunk_leads_home(chunk);
        (leads ? home : away) += 1;
        names += " " + std::string(name) + (leads ? " (home)" : "");
    });
    std::cout << "  " << stage << " exit mats:" << names << '\n';
    return {home, names};
}

// The gate disk under the disk panel's cursor (the host's line, 19.5.4):
// stag0101 with a healing disk and a gate disk, L opens the disk panel on
// the first, down moves to the gate disk; the getter follows, and nothing
// while the panel is closed.
void gate_disk_cursor(const std::filesystem::path& data) {
    dw4::engine::Engine engine(data);
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_title_tests_cards");
    auto* sys = engine.get<dw4::engine::GameSystem>();
    sys->direct_start = true;
    sys->players[0].joined = true;
    sys->players[0].digimon = "p_agumon";
    sys->players[0].disk_count(0) = 2;
    sys->players[0].disk_count(8) = 1;
    engine.request_stage("stag0101");
    std::optional<int> first, after_down;
    bool closed_none = true;
    int control_at = -1;
    for (int i = 0; i < 3000; ++i) {
        std::array<dw4::PadSample, 4> pads{};
        pads[0].connected = true;
        const auto* models = engine.get<dw4::engine::ModelCtrlManager>();
        const auto* player = models ? models->player(0) : nullptr;
        if (control_at < 0 && player && player->control_enabled && engine.presenting() && !engine.loading()) control_at = i;
        const auto* panels = engine.get<dw4::engine::PanelManager>();
        const auto under = panels ? panels->disk_under_cursor(0) : std::nullopt;
        const int t = control_at < 0 ? -1 : i - control_at; // (steps since the player took control)
        if (t < 60 && under) closed_none = false;
        if (t >= 60 && t < 260) pads[0].buttons = button::l;
        if (t >= 160 && t < 163) pads[0].buttons |= button::down;
        if (t == 155) first = under;
        if (t == 250) after_down = under;
        if (t > 300) break;
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
    }
    std::cout << "  gate disk: under the cursor " << (first ? std::to_string(*first) : "-") << ", after down "
              << (after_down ? std::to_string(*after_down) : "-") << '\n';
    check(closed_none && first == 0 && after_down == 8, "the disk panel's cursor: the healing disk, then the gate disk (8)");
}

void scan_exits(const std::filesystem::path& data, const std::string& list) {
    std::size_t at = 0;
    while (at < list.size()) {
        const auto comma = list.find(',', at);
        const std::string stage = list.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
        at = comma == std::string::npos ? list.size() : comma + 1;
        dw4::engine::Engine engine(data);
        engine.request_stage(stage);
        for (int i = 0; i < 600 && !(engine.presenting() && !engine.loading()); ++i) engine.step({});
        engine.for_each_script([&](std::string_view name, std::string_view chunk) {
            if (chunk.find("funcStageChange") == std::string_view::npos || name.rfind("mat", 0) != 0) return;
            if (chunk_leads_home(chunk)) std::cout << "HOME " << stage << " " << name << std::endl;
        });
    }
}

void with_data(const std::filesystem::path& data) {
    if (const char* scan = std::getenv("TITLE_TESTS_SCAN")) {
        scan_exits(data, scan);
        return;
    }
    {
        int away = 0;
        const auto field = exit_mats(data, "stag0101", away);
        check(field.first == 0 && away == 3, "stag0101's three exit mats lead elsewhere");
        const auto floor = exit_mats(data, "dng101b2", away);
        check(floor.first >= 1 && floor.second.find("matz02.lua (home)") != std::string::npos && away >= 1,
              "dng101b2: matz02 leads home, another mat elsewhere");
    }
    check(title_options(data, true) == title_options(data, false), "options: local choices and event observers leave the same fingerprints");
    gate_disk_cursor(data);
    // Box 0 and box 3 (the grid's far corner), at once and after the title
    // idled for a while (the press-start prompt's own timing, the attract
    // demo's way back).
    for (const auto& [box, idle] : {std::pair{0, 0}, std::pair{3, 0}, std::pair{0, 777}, std::pair{2, 2400}}) {
        const auto t0 = std::chrono::steady_clock::now();
        const auto r = drive(data, box, idle, std::nullopt, false);
        std::cout << "  box " << box << ", start after " << idle << " steps: " << r.phase << " (" << r.note << ") in " << r.stage << " at frame "
                  << r.frames << ", " << r.presses << " presses, unique " << r.unique << ", "
                  << std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() << " s\n";
        check(r.reached && r.unique == 4242u + std::uint32_t(box) && (r.stage == "stagML11" || r.stage == "stagml11") && !r.dialog,
              "Play's drive reaches the lobby with box " + std::to_string(box) + "'s character (start after " + std::to_string(idle) + ")");
    }
    // Kuzuhamon Maid Mode: her progress beside another form, and she herself.
    for (const auto extra : {Extra::progress, Extra::active}) {
        const auto r = drive(data, extra == Extra::active ? 0 : 1, 0, std::nullopt, false, nullptr, extra);
        std::cout << "  the extra form's " << (extra == Extra::active ? "own character" : "progress") << ": " << r.phase << " (" << r.note << ") in " << r.stage
                  << ", species " << r.species << ", unique " << r.unique << '\n';
        check(r.reached && !r.dialog && r.unique == (extra == Extra::active ? 4242u : 4243u) &&
                  (r.species == dw4::engine::extra_forms::kuzuhamon) == (extra == Extra::active),
              "Play's drive reaches the lobby with a character that has the extra form");
    }
    {   // The usual one: who may play her has finished the story, so the difficulty dialog comes too.
        const auto r = drive(data, 1, 0, 1, true, nullptr, Extra::progress);
        check(r.reached && r.dialog && r.difficulty == 1 && r.unique == 4243u, "Play's drive with the extra form's progress and the difficulty dialog");
    }
    for (const int flag : {408, 81}) {
        const auto r = drive(data, 1, 0, 3, true, nullptr, Extra::none, flag);
        check(r.reached && r.dialog && r.difficulty == 3 && r.unique == 4243u, "Ultimate from flag " + std::to_string(flag));
        check(r.ultimate_layout, "all four difficulties are visible together");
    }
    {
        const auto r = drive(data, 1, 0, 2, true, nullptr, Extra::none, 408);
        check(r.reached && r.dialog && r.difficulty == 2, "Very Hard is still reachable on a completed save");
    }
    {
        int confirms = 0;
        const auto player = [&](const TitleView& view, int step) -> std::uint32_t {
            if (!view.panel || view.panel->diff_phase != 1 || view.panel->diff_step != 0 || step % 12 != 0) return 0;
            const auto& panel = *view.panel;
            check(panel.diff_count == 4, "no intermediate difficulty screen");
            if (panel.diff_cursor == 0) return button::down;
            if (panel.diff_cursor == 2) return button::right;
            check(panel.diff_cursor == 3, "the fourth option is Ultimate");
            ++confirms;
            return button::a;
        };
        const auto r = drive(data, 1, 0, std::nullopt, true, player, Extra::none, 408);
        check(r.reached && confirms == 1 && r.difficulty == 3, "choose Ultimate with a single confirmation");
    }
    {
        const auto r = drive(data, 1, 0, 3, false, nullptr, Extra::none, 0, true);
        check(r.reached && r.dialog && r.difficulty == 3, "test account without clears starts Ultimate");
    }
    // The difficulty dialog of a box with the story's end: a test run's
    // answer (Hard), and the player's (down, A) while the loading screen
    // is lifted.
    {
        const auto r = drive(data, 1, 0, 1, true);
        std::cout << "  the dialog answered by the run: " << r.phase << " (" << r.note << "), difficulty " << r.difficulty << ", dialog " << r.dialog
                  << '\n';
        check(r.reached && r.dialog && r.difficulty == 1, "the difficulty dialog: a test run's Hard");
    }
    {
        const auto player = [](const TitleView& view, int step) -> std::uint32_t {
            if (!view.panel || view.panel->diff_phase != 1 || view.panel->diff_step != 0) return 0;
            if (view.panel->diff_cursor == 0) return step % 10 == 0 ? button::down : 0;
            return step % 10 == 5 ? button::a : 0;
        };
        const auto r = drive(data, 1, 0, std::nullopt, true, player);
        std::cout << "  the dialog answered by the player: " << r.phase << " (" << r.note << "), difficulty " << r.difficulty << ", "
                  << r.player_steps << " steps the player's\n";
        check(r.reached && r.dialog && r.player_steps > 0 && r.difficulty == 1, "the difficulty dialog: the player's choice, then the drive");
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        decisions();
        rhythm();
        exit_scripts();
        if (argc > 1 && argv[1][0] && std::filesystem::exists(argv[1])) with_data(argv[1]);
        else std::cout << "  (no game data: the title drives skipped)\n";
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
    std::cout << "online_title: " << checks << " checks passed\n";
    return 0;
}
