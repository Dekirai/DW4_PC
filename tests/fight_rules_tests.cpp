// Usage: dw4_fight_rules_tests [DATA_ROOT]
#include "comfort_rig.hpp"
#include "dw4/engine/fight_rules.hpp"
#include "dw4/engine/random.hpp"
#include "pad_helper.hpp"
#include "touch_rapid.hpp"

#include <numbers>

namespace {
using namespace dw4::engine;
using namespace comfort;
using Model = ModelCtrlManager::ModelRam;
using dw4::game::PadHelper;
using dw4::PadSample;
constexpr float degree = std::numbers::pi_v<float> / 180.f;

void touch_control() {
    using namespace dw4::game;
    for (float width : {960.f, 1280.f}) {
        const auto pad_menu = pad_menu_rect(width, 720.f);
        const float unit = std::min(720.f, width / 1.65f);
        check(pad_menu.x0 > 0 && pad_menu.x1 < width * .5f - .159f * unit && pad_menu.y1 < 720.f - .543f * unit,
              "pad menu leaves Pad and the R shoulder clear");
        RapidTouch touch;
        check(!touch.down(2, 1, .9f, .6f), "hidden rapid button takes no touches");
        TouchRect menu{width - 54.f, 256.f, width - 10.f, 300.f};
        const auto rapid = touch.position(width, 720.f, menu);
        check(rapid && rapid->y0 > menu.y1 && rapid->x1 <= width && rapid->y1 < 720, "touch stays below menu and inside screen");
        if (!rapid) continue;
        const float x = (rapid->x0 + rapid->x1) / (2 * width), y = (rapid->y0 + rapid->y1) / 1440;
        check(!touch.down(2, 1, x, 280.f / 720), "menu never starts rapid");
        check(touch.down(2, 1, x, y) && touch.held(), "touch starts rapid attack");
        check(!touch.up(2, 3) && !touch.up(3, 1) && touch.held(), "other finger and device stay separate");
        check(touch.move(2, 1, x, y) && touch.held(), "motion inside keeps attacking");
        check(touch.move(2, 1, 0, y) && !touch.held(), "drag off cancels rapid");
        check(!touch.move(2, 1, x, y) && !touch.held(), "moving back in without down never starts attacks");
        check(touch.down(2, 1, x, y) && touch.up(2, 1) && !touch.held(), "release stops rapid attack");
        check(touch.down(2, 1, x, y) && !touch.position(width, 250, menu) && !touch.held(), "no room cancels touch");
        const auto beside = touch.position(width, 720.f, menu, true);
        check(beside && beside->y0 > 720.f * .84f && beside->y1 < 720 && beside->x1 < width - 150,
              "rapid sits below the right stick and clear of X when the touch pad is expanded");
    }
}

void numbers() {
    check(fight::charged_damage(1, 20000, 0) == 2, "round a charged hit up");
    check(fight::charged_damage(100, 29999, 1) == 125, "one quarter extra");
    check(fight::charged_damage(99999, 20000, 1) == 99999, "cap before variance");
    check(fight::charged_damage(100, 20000, -1) == 100, "no enemy record");
    for (int kind = 0; kind <= 9; ++kind)
        check(fight::charged_damage(100, kind * 10000, 1) == (kind == 2 ? 125 : 100), "only PCCA");
    std::uint8_t rest = 0;
    int gained = 0;
    for (int i = 0; i < 5; ++i) gained += fight::drain_share(20, 4, rest);
    check(gained == 4 && rest == 0, "five small Dread Ram hits");
    for (int percent : {4, 6, 8, 10, 12, 60}) {
        int total = 0;
        rest = 0;
        gained = 0;
        for (int i = 0; i < 1000; ++i) {
            total += i % 31;
            gained += fight::drain_share(i % 31, percent, rest);
        }
        check(gained == total * percent / 100 && rest == total * percent % 100, "fraction carried");
    }
    GameSystem sys;
    auto& p = sys.players[0];
    Engine engine{dw4::MountedResources{}};
    p.hp_rest = p.mp_rest = 95;
    sys.change_hp(engine, 0, 100);
    check(!p.hp_rest && p.mp_rest == 95, "full HP drops HP remainder only");
    sys.change_mp(engine, 0, 100);
    check(!p.mp_rest, "full MP");
    p.hp_rest = p.mp_rest = 32;
    sys.change_hp(engine, 0, -p.hp);
    check(!p.hp_rest && !p.mp_rest, "defeat");
}

void timing() {
    Model p;
    check(fight::buff_status(64) == -1 && fight::buff_status(65) == 5 && fight::buff_status(69) == 5 &&
          fight::buff_status(70) == -1 && fight::buff_status(74) == -1 && fight::buff_status(75) == 4 &&
          fight::buff_status(79) == 4 && fight::buff_status(80) == 6 && fight::buff_status(84) == 6 &&
          fight::buff_status(85) == -1, "only the three buff families");
    check(fight::buff_due(p, 5, 0) && !fight::buff_due(p, -1, 0), "only a missing buff");
    p.status.emplace();
    p.status->timer[5] = 1800;
    timer_start(p.named_timers["SPEEDUP"], 0, 30'000'000'000LL);
    check(!fight::buff_due(p, 5, 15'000'000'000LL), "at least half left");
    check(fight::buff_due(p, 5, 15'020'000'000LL), "less than half left");
    p.status->start[5] = true;
    check(!fight::buff_due(p, 5, 15'020'000'000LL), "just refreshed by a teammate");
}

void aim() {
    // Dorumon, starter Shot Pistol, Shot 1 vs the opening Goburimon.
    check(fight::pistol_accuracy(6256, -1) == 6256, "unassisted shot keeps the normal roll");
    check(fight::pistol_accuracy(6256, 0) == 9000 && fight::pistol_accuracy(6256, 12) == 9000,
          "close gun contacts have a 90 percent floor");
    check(fight::pistol_accuracy(6256, 21) == 7628 && fight::pistol_accuracy(6256, 30) == 6256 &&
          fight::pistol_accuracy(6256, 80) == 6256, "the chance tapers back to normal");
    check(fight::pistol_accuracy(9876, 3) == 9876 && fight::pistol_accuracy(10000, 25) == 10000,
          "better accuracy stays better");
    std::vector<std::unique_ptr<Model>> actors;
    Node first, second, box;
    ModelCtrlManager::HitBody body;
    body.player_bullet = true;
    body.boxes.push_back({{-2, 0, -2}, {2, 10, 2}});
    auto add = [&](Node& node, int slot) -> Model& {
        auto& m = *actors.emplace_back(std::make_unique<Model>());
        m.category = "ENEMY";
        m.node = &node;
        m.hit = &body;
        m.generated = true;
        m.index = slot;
        return m;
    };
    auto place = [](Node& node, float angle, float distance) {
        node.matrix(3, 0) = std::sin(angle * degree) * distance;
        node.matrix(3, 2) = std::cos(angle * degree) * distance;
    };
    auto& e = add(first, 1);
    auto hit = [&](std::string_view model = "x_100gunv01", std::string_view stage = "stag0101") {
        Mat4 shot;
        return fight::aim(shot, model, stage, actors);
    };
    for (const int angle : {-11, -10, -9, 0, 9, 10, 11, 170}) {
        place(first, float(angle), 99);
        check(hit() == (std::abs(angle) <= 10), "horizontal aim cone " + std::to_string(angle));
    }
    place(first, 5, 101);
    check(!hit(), "outside reach");
    place(first, 5, 99);
    check(hit("x_200bomb01") && hit("x_200cutter01") && !hit("x_100fire01"), "the intended weapons");
    check(!hit("x_100gunv01", "stag0103"), "river shots");
    e.muteki = -1;
    check(!hit(), "invulnerable");
    e.muteki = 0;
    e.generated = false;
    check(!hit(), "not yet spawned");
    e.generated = true;
    e.seq_name = "SQ_DDMG";
    check(!hit(), "defeated actor");
    e.seq_name.clear();
    auto& o = add(box, 2);
    ModelCtrlManager::HitBody hit_box;
    hit_box.player_bullet = true;
    hit_box.boxes.emplace_back();
    o.hit = &hit_box;
    o.info_name = "g_crate";
    o.category = "OBJECT";
    place(box, -2, 60);
    check(!hit(), "crate before the target");
    place(box, -11, 60);
    check(hit(), "crate outside the cone");
    o.generated = false;
    // The starter pistol on Dorumon generates the bullet one unit ahead,
    // 6.5 above the ground. Use the actual Goburimon body dimensions.
    Node player;
    Model owner;
    owner.node = &player;
    Mat4 pistol;
    const auto fire = [&] {
        pistol = translation(0, 6.5f, 1);
        return fight::aim(pistol, "x_100gunv01", "stag0101", actors, &owner);
    };
    for (float angle : {-30.f, -15.f, 15.f, 30.f}) {
        place(first, angle, 12);
        check(fire() && pistol(2, 0) * angle > 0 && pistol(2, 1) == 0, "follow a close target on either side");
        check(pistol(3, 0) == 0 && pistol(3, 1) == 6.5f && pistol(3, 2) == 1, "keep the actual muzzle origin");
    }
    place(first, 10, 40);
    check(fire(), "a target on the player's cone edge counts despite the forward muzzle");
    place(first, -35, 3);
    check(fire() && std::abs(std::atan2(pistol(2, 0), pistol(2, 2))) <= 35.01f * degree, "limit the turn at point blank");
    place(first, 40, 8);
    check(!fire(), "do not turn toward a side target outside the close cone");
    place(first, 160, 4);
    check(!fire(), "do not shoot backwards in a crowd");
    place(first, 20, 12);
    check(!hit("x_200bomb01") && !hit("x_200cutter01"), "other projectiles keep their narrow cone");
    o.generated = true;
    place(box, 0, 6);
    check(!fire(), "never deflect a shot away from a nearby crate");
    place(first, 30, 12);
    place(box, 0, 28);
    check(!fire(), "keep a clear shot at a switch past a nearby side target");
    o.generated = false;
    place(first, 0, 24);
    first.matrix(3, 1) = 8;
    check(fire() && pistol(2, 1) > 0, "aim up a slope");
    first.matrix(3, 1) = -12;
    check(fire() && pistol(2, 1) < 0, "aim down a slope");
    first.matrix(3, 1) = 40;
    check(!fire(), "a target on a different floor cannot draw a shot");
    first.matrix(3, 1) = 0;
    e.hit = nullptr;
    check(!fire(), "no target without a hit body");
    e.hit = &body;
    body.player_bullet = false;
    check(!fire(), "a target that cannot receive a bullet cannot draw one");
    body.player_bullet = true;
    add(second, 0);
    place(first, 20, 12);
    place(second, -2, 28);
    check(fire() && pistol(2, 0) < 0, "a side target never takes the shot from the enemy ahead");
    place(first, 5, 99);
    place(second, -5, 99);
    Mat4 shot;
    check(fight::aim(shot, "x_200bomb01", "stag0101", actors) && shot(2, 0) < 0, "equal range chooses lower index");
    place(first, 5, 98);
    shot = {};
    check(fight::aim(shot, "x_200bomb01", "stag0101", actors) && shot(2, 0) > 0, "nearer target");
}

void steering() {
    Engine engine{dw4::MountedResources{}};
    engine.set_pad_input_enabled(true);
    Model p;
    p.index = 0;
    dw4::MotionStep step;
    p.seq_name = "SQ_ATCK1";
    check(!fight::steer(engine, p, step, 1), "neutral stick");
    std::array<PadSample, 4> pads{};
    pads[0].connected = true;
    pads[0].left = {1, 0};
    engine.step(pads);
    for (const char* seq : {"SQ_ATCK1", "SQ_GUARD", "SQ_GUARD2"}) {
        p.seq_name = seq;
        check(fight::steer(engine, p, step, 1) && p.turn_rate_y == degree && !step.translation_updated, "one degree per frame");
    }
    for (const char* seq : {"SQ_ATCK2", "SQ_ATCK3", "SQ_ATCKTM", "SQ_ITEM", "SQ_WAZA", "SQ_LDMG"}) {
        p.seq_name = seq;
        check(!fight::steer(engine, p, step, 1), "no turn in special actions");
    }
    p.seq_name = "SQ_ATCK1";
    p.desired[1] = p.applied[1] = 0.75f;
    p.wait_name = "Atck02";
    for (int i = 0; i < 30; ++i) fight::steer(engine, p, step, 1);
    check(step.translation_updated && std::abs(std::hypot(step.translation[0], step.translation[2]) - 6.f) < 0.001f &&
          p.desired[1] == p.applied[1], "charge glide at 0.2 per frame, facing unchanged");
    step = {};
    p.wait_name = "Atck03";
    p.ride.emplace();
    fight::steer(engine, p, step, 1);
    check(!step.translation_updated, "no glide when riding");
    p.ride.reset();
    p.status.emplace();
    p.status->timer[3] = 1;
    fight::steer(engine, p, step, 1);
    check(!step.translation_updated, "bound");
    p.status->timer[3] = 0;
    fight::steer(engine, p, step, 1);
    check(step.translation_updated, "fully charged");
}

void controls() {
    PadHelper helper;
    auto press = [&](std::uint32_t buttons, bool rapid, bool blocked = false) {
        PadSample pad;
        pad.connected = true;
        pad.buttons = buttons;
        helper.apply(pad, {blocked, true}, rapid, true, 6);
        return pad.buttons;
    };
    for (int i = 0; i < 600; ++i) check(press(0, true) == (i % 4 < 2 ? b::a : 0), "hold, tap, release");
    check(press(0, false) == 0 && press(b::a, false) == b::a, "normal attack unchanged");
    check(press(b::l, true) == b::l && !press(0, true, true), "stop as soon as the disk menu is requested");
    for (int i = 0; i < 16; ++i) check(press(0, true) == 0, "delayed close guard");
    check(press(0, true) == b::a, "rapid attack resumes");
    check(press(b::b | b::x | b::start, true) == (b::b | b::x | b::start), "reset chord");
    // A centred stick, including drift below the activation radius, leaves
    // guard and attack in the original order. Check past the old wind-up.
    for (float x : {0.f, .39f}) {
        for (int attack : {0, 6, 30}) {
            helper = {};
            for (int i = 0; i < 80; ++i) {
                PadSample pad;
                pad.connected = true;
                pad.buttons = b::b | (i == attack ? b::a : 0u);
                pad.left.x = x;
                const auto raw = pad;
                helper.apply(pad, {false, true}, false, true, 6);
                check(pad.buttons == raw.buttons && pad.left == raw.left, "guard and attack never generate a circle or a late attack");
            }
        }
    }
    helper = {};
    for (int i = 0; i < 34; ++i) {
        PadSample pad;
        pad.connected = true;
        pad.buttons = b::b | (i == 0 ? b::a : 0);
        pad.left.x = 1.f;
        helper.apply(pad, {false, true}, false, true, 0);
        if (i >= 26) check(pad.left.x == ((i - 26) % 4 < 2 ? 0.f : 1.f), "slam double tap");
    }
    helper = {};
    // Press and release A entirely between two due pads, keeping B
    // and the stick down. Extra refreshes cannot eat the slam or speed
    // up its stick pulses, rapid attacks or the panel delay.
    for (int i = 0; i < 34; ++i) {
        for (int sample = 0; sample < 4; ++sample) {
            PadSample tap;
            tap.connected = true;
            tap.buttons = b::b | (i == 0 && sample == 1 ? b::a : 0);
            tap.left.x = 1.f;
            helper.apply(tap, {false, true}, false, true, 0, sample == 3);
            check(tap.buttons == b::b, "subframe press belongs to the slam");
            if (i >= 26) check(tap.left.x == ((i - 26) % 4 < 2 ? 0.f : 1.f), "slam follows input ticks");
        }
    }
    helper = {};
    for (int i = 0; i < 100; ++i) {
        for (int sample = 0; sample < 3; ++sample) {
            PadSample tap;
            tap.connected = true;
            helper.apply(tap, {false, true}, true, true, 0, sample == 2);
            check(tap.buttons == (i % 4 < 2 ? b::a : 0), "rapid follows input ticks");
        }
    }
    helper = {};
    PadSample start;
    start.connected = true;
    start.buttons = b::b | b::a;
    start.left.x = 1.f;
    helper.apply(start, {false, true}, false, true, 6);
    check(start.buttons == b::b, "directional slam takes the attack press");
    check(press(0, false) == 0, "releasing guard cancels");
    for (int i = 0; i < 45; ++i) check(press(b::b, false) == b::b, "no stray attack");
}

void panels(const std::filesystem::path& data) {
    Rig rig(data, "fight_panels");
    auto& engine = *rig.engine;
    engine.cheats().play_rules = play_rule::kFightRules;
    rig.player().digimon = "p_weregaru";
    if (!check(rig.enter("stag0101"), "loaded the panel stage")) return;
    auto& player = rig.player();
    player.stats.level = 200;
    player.stats.skill.fill(900);
    rig.sys().prepare_player(engine, 0);
    player.mp = player.max_mp;
    const auto* panels = engine.get<PanelManager>();
    const auto* db = engine.get<DatabaseManager>();
    if (!check(panels && db && rig.model(), "loaded spell and disk panel")) return;
    std::vector<int> costs;
    for (int row : player.wazalist)
        if (fight::buff_status(row) >= 0) costs.push_back(db->number("pcTech", row, "MP").value_or(0));
    if (!check(costs.size() == 2 && costs[0] + costs[1] <= player.mp, "two available buffs")) return;
    auto ban = [&](int value) {
        Packet p;
        p.ints.push_back(value);
        engine.messenger().send(engine, "NDMWPANEL", std::nullopt, 0, "NOPARAUP", p);
    };
    const int full = player.mp;
    ban(1);
    rig.press(b::buffs, 8);
    check(player.mp == full && !rig.model()->panel_open, "stage ban refuses the queue");
    ban(0);
    rig.press(b::r, 4);
    rig.step(b::right);
    rig.idle(6);
    check(player.mp == full - costs[0], "right on the technique list casts the first buff");
    rig.idle(47);
    check(player.mp == full - costs[0], "the second waits for its cooldown");
    rig.idle(16);
    check(player.mp == full - costs[0] - costs[1], "the second costs its own MP");
    rig.idle(20);
    check(!rig.model()->panel_open, "the last buff closes early");
    rig.idle(45);
    const int after = player.mp;
    rig.press(b::buffs, 7);
    check(player.mp == after && !rig.model()->panel_open, "both buffs still fresh");
    // Close during the disk delay and reopen before the next emergency heal.
    for (auto& disk : player.disks) disk.count = 0;
    player.disk_count(0) = player.disk_count(1) = 2;
    rig.press(b::l, 5);
    rig.press(b::a, 6);
    rig.press(b::down, 5);
    check(panels->disk_under_cursor(0) == 1, "move the cursor during a disk cooldown");
    rig.press(b::l, 8);
    check(!panels->disk_under_cursor(0), "L closes the disk panel during its cooldown");
    rig.press(b::l, 5);
    check(panels->disk_under_cursor(0) == 1, "reopen on the selected disk before the delay ends");
    rig.idle(46);
    rig.press(b::heal_technique, 10);
    check(player.disk_count(1) == 1 && player.mp == after, "Y on disks still uses the best disk");
    rig.idle(70);
    rig.press(b::l, 6);
    rig.press(b::heal_technique, 10);
    check(player.mp < after && player.disk_count(1) == 1, "Y prefers the learned technique");
    rig.idle(70);
    player.mp = 0;
    rig.press(b::heal_technique, 10);
    check(player.disk_count(1) == 0, "without MP the disk is used");
}

// All navigation and uses go through the pad. In particular ISCHECK would
// consume the player's decision, so only observe ISRUN and the disk cursor.
void panel_cooldowns(const std::filesystem::path& data, bool modern) {
    Rig rig(data, modern ? "fight_panel_delay" : "fight_panel_classic");
    auto& engine = *rig.engine;
    engine.cheats().play_rules = modern ? play_rule::kFightRules : 0;
    auto& player = rig.player();
    player.digimon = "p_weregaru";
    if (!check(rig.enter("stag0101"), "loaded the cooldown stage")) return;
    player.stats.level = 200;
    player.stats.skill.fill(900);
    rig.sys().prepare_player(engine, 0);
    player.mp = player.max_mp;
    for (auto& disk : player.disks) disk.count = 0;
    player.disk_count(0) = 4;
    const auto* panels = engine.get<PanelManager>();
    const auto* db = engine.get<DatabaseManager>();
    if (!check(panels && db && rig.model(), "loaded both quick panels")) return;
    const std::string rules = modern ? "new rules: " : "classic: ";
    const auto running = [&] {
        Packet p;
        engine.messenger().send(engine, "NDMWPANEL", std::nullopt, 0, "ISRUN", p);
        return !p.bools.empty() && p.bools[0];
    };
    const auto tap = [&](std::uint32_t key) {
        rig.step(key);
        rig.idle(3); // close states 2 and 3, or the new list's first display
    };
    const auto disk_open = [&] { return running() && panels->disk_under_cursor(0) == 0; };
    const auto tech_open = [&] { return running() && !panels->disk_under_cursor(0); };
    const auto until = [&](std::size_t start, int ticks) {
        const int elapsed = int(rig.log.size() - start);
        if (check(elapsed <= ticks, rules + "input sequence fits the cooldown")) rig.idle(ticks - elapsed);
    };

    const int full = player.mp;
    tap(b::l);
    if (!check(disk_open(), rules + "start on the healing disk")) return;
    rig.step(b::a);
    const auto used = rig.log.size();
    rig.idle(1);
    if (!check(player.disk_count(0) == 3, rules + "one use starts the disk delay")) return;
    tap(b::l);
    check(modern ? !running() : disk_open(), rules + "L during SQ_ITEM");
    if (modern) {
        tap(b::l);
        check(disk_open(), "L reopens the disk list during SQ_ITEM");
    }
    tap(b::r);
    check(modern ? tech_open() : disk_open(), rules + "R during the disk delay");
    tap(b::a);
    // Let the use animation finish before asking for an auto-cast. Only
    // the still-running FIRE timer should prevent it at this point.
    until(used, 38);
    if (modern) tap(b::buffs);
    tap(b::l);
    check(disk_open(), rules + "back on disks before FIRE expires");
    tap(b::a);
    if (modern) tap(b::y);
    until(used, 55);
    rig.step(b::a);
    until(used, 67);
    check(player.disk_count(0) == 3 && player.mp == full && disk_open() && rig.model()->panel_open,
          rules + "no early use or queued heal, technique or buff when the disk lock expires");
    rig.step(b::a);
    check(player.disk_count(0) == 2, rules + "fresh A uses exactly one disk after its original delay");
    rig.idle(70);
    tap(b::l);
    if (!check(!running() && !rig.model()->panel_open, rules + "disk list closes once ready")) return;

    // Use a manual, non-buff technique. Read its own delay from the disc;
    // the 20-frame shortcut for buffs must not be what makes this pass.
    int line = -1, delay = 0, cost = 0;
    for (int i = 0; i < int(player.wazalist.size()); ++i) {
        const int row = player.wazalist[std::size_t(i)];
        const int frames = db->number("pcTech", row, "DELAY").value_or(0);
        const int mp = db->number("pcTech", row, "MP").value_or(0);
        if (row < 50 && fight::buff_status(row) < 0 && mp > 0 && 2 * mp <= player.mp && frames > delay) {
            line = i;
            delay = frames;
            cost = mp;
        }
    }
    if (!check(line >= 0 && delay >= 24, "a learned ordinary technique with a measurable delay")) return;
    tap(b::r);
    for (int i = 0; i < line; ++i) tap(b::down);
    if (!check(tech_open(), rules + "techniques open before the cast")) return;
    const int before = player.mp;
    rig.step(b::a);
    const auto cast = rig.log.size();
    rig.idle(1);
    if (!check(player.mp == before - cost, rules + "one cast starts the technique delay")) return;
    tap(b::r);
    check(modern ? !running() : tech_open(), rules + "R during SQ_WAZA");
    if (modern) {
        tap(b::r);
        check(tech_open(), "R reopens techniques during SQ_WAZA");
    }
    tap(b::l);
    check(modern ? disk_open() : tech_open(), rules + "L during the technique delay");
    tap(b::a);
    tap(b::r);
    check(tech_open(), rules + "back on techniques before FIRE expires");
    until(cast, delay - 3);
    rig.step(b::a);
    until(cast, delay + 7);
    check(player.mp == before - cost && player.disk_count(0) == 2 && tech_open() && rig.model()->panel_open,
          rules + "switching never bypasses the shared timer or queues a second cast");
    rig.step(b::a);
    check(player.mp == before - 2 * cost && player.disk_count(0) == 2,
          rules + "a fresh A casts the same technique once after its original delay");
}

// Delay the actual samples after the helper. The simulation responds to
// earlier input, including a panel that the player has just asked to open.
struct DelayedInput {
    Rig& rig;
    PadHelper helper;
    std::array<PadSample, 16> pending{};
    int delay, frame = 0;

    DelayedInput(Rig& r, int d) : rig(r), delay(d) {
        pending.fill(rig.pads(0)[0]);
    }

    PadSample next(std::uint32_t buttons, bool rapid = false, dw4::PadStick left = {}) {
        auto sample = rig.pads(buttons)[0];
        sample.left = left;
        helper.step(sample, *rig.engine, 0, rapid, true, delay);
        pending[std::size_t(frame % 16)] = sample;
        const auto out = pending[std::size_t((frame + 16 - delay) % 16)];
        ++frame;
        return out;
    }
};

enum class SpecialInput { centred, manual_spin, slam };

void special(Rig& rig, const std::string& weapon, int delay, SpecialInput action) {
    DelayedInput input(rig, delay);
    bool spin = false, slam = false;
    std::string sequence = weapon + " delay=" + std::to_string(delay);
    for (int i = 0; i < 55 + delay; ++i) {
        auto pads = rig.pads(0);
        if (action == SpecialInput::manual_spin) {
            // Trace the original eight directions by hand, then attack.
            static constexpr std::array<dw4::PadStick, 8> turn{{
                {1, 0}, {.7f, .7f}, {0, 1}, {-.7f, .7f}, {-1, 0}, {-.7f, -.7f}, {0, -1}, {.7f, -.7f}
            }};
            const auto stick = i < 16 ? turn[std::size_t(i / 2)] : i == 16 ? turn.back() : dw4::PadStick{};
            pads[0] = input.next(i == 16 ? b::a : 0u, false, stick);
        } else {
            const auto stick = action == SpecialInput::slam ? dw4::PadStick{1, 0} : dw4::PadStick{};
            pads[0] = input.next(i >= 55 ? 0u : b::b | (i == 0 ? b::a : 0u), false, stick);
        }
        const auto previous = rig.model()->seq_name;
        if (pads[0].buttons & b::a) {
            sequence += " A@" + std::to_string(i) + " after";
            for (auto v : rig.model()->spin) sequence += " " + std::to_string(v);
        }
        rig.step(pads);
        if (rig.model()->seq_name != previous) sequence += " " + rig.model()->seq_name + "@" + std::to_string(i);
        spin |= rig.model()->seq_name == "SQ_ATCK2";
        slam |= rig.model()->seq_name == "SQ_ATCK3";
    }
    switch (action) {
    case SpecialInput::centred: check(!spin && !slam, "guard and attack alone trigger no special: " + sequence); break;
    case SpecialInput::manual_spin: check(spin && !slam, "a manual circle and attack still spin: " + sequence); break;
    case SpecialInput::slam: check(slam && !spin, "the directional shortcut still slams: " + sequence); break;
    }
    rig.idle(100);
}

void rapid_attack(Rig& rig, const std::string& weapon, int delay) {
    DelayedInput input(rig, delay);
    int attacks = 0, last = -600;
    std::string trace;
    bool charged = false, early = false;
    for (int frame = 0; frame < 600; ++frame) {
        auto pads = rig.pads(0);
        pads[0] = input.next(0, true);
        const auto previous = rig.model()->seq_name;
        rig.step(pads);
        const auto& model = *rig.model();
        if (model.seq_name == "SQ_ATCK1" && model.seq_name != previous) {
            early |= frame - last + 1 < rig.player().stats.attack_delay;
            ++attacks;
            last = frame;
        }
        if (frame < 55 && model.seq_name == "SQ_ATCK1")
            trace += " " + std::to_string(frame) + (pads[0].buttons & b::a ? "+" : "-") + model.wait_name.value_or("");
        charged |= model.wait_name == "Atck02" || model.wait_name == "Atck03" || model.seq_name == "SQ_ATCKTM";
    }
    const auto detail = weapon + " delay=" + std::to_string(delay) + " attacks=" + std::to_string(attacks);
    check(attacks >= 2 && !early, "rapid attack respects the weapon delay: " + detail);
    check(!charged, "rapid attacks never charge: " + detail + trace);
    rig.idle(100);
    // Keep rapid held while L opens the disk list. A delayed A would use
    // a disk here. The delay must also hold when the panel is closed again.
    const int disks = rig.player().disk_count(0);
    DelayedInput panel(rig, delay);
    bool opened = false;
    for (int frame = 0; frame < 80; ++frame) {
        auto pads = rig.pads(0);
        pads[0] = panel.next(frame == 0 || frame == 40 ? b::l : 0, true);
        rig.step(pads);
        opened |= rig.model()->panel_open;
    }
    check(opened && !rig.model()->panel_open && disks > 0 && rig.player().disk_count(0) == disks, "a delayed rapid attack never uses a disk: " + detail);
    rig.idle(100);
}

void weapons(const std::filesystem::path& data) {
    // All six retail skill families, identified by their actual weapon
    // package. Load the field after equipping so the character receives
    // the weapon's SETLABEL overrides, as in play.
    constexpr const char* names[] = {"w_axe", "w_sword", "w_dagger", "w_katana", "w_gun", "w_arm"};
    for (int skill = 0; skill < 6; ++skill) {
        Rig rig(data, "fight_weapons");
        auto& engine = *rig.engine;
        engine.cheats().play_rules = play_rule::kFightRules;
        if (!check(rig.enter("stagml12"), "loaded the weapon tables")) return;
        auto& p = rig.player();
        const auto* db = engine.get<DatabaseManager>();
        const std::string prefix = names[skill];
        int row = -1;
        for (int i = 1; i < db->rows("weapon"); ++i) {
            if (db->number("weapon", i, "SKILL").value_or(-1) != skill || !db->text("weapon", i, "MODEL").starts_with(prefix)) continue;
            row = i;
            break;
        }
        if (!check(row >= 0, "found the weapon family " + prefix)) continue;
        p.stats.level = 200;
        p.stats.skill.fill(900);
        p.devices = {{0, row, true}};
        p.power_socket = {0, -1, -1};
        for (auto& disk : p.disks) disk.count = 0;
        p.disk_count(0) = 2;
        rig.keep_prints = skill == 4;
        rig.sys().prepare_player(engine, 0);
        PadHelper lobby;
        auto sample = rig.pads(0)[0];
        lobby.step(sample, engine, 0, true, false, 0);
        check(!sample.buttons, "no rapid attacks in the lobby");
        if (!check(rig.enter("stag0101") && rig.model(), "loaded the attack stage")) return;
        const std::string weapon = rig.player().weapons[0];
        const auto* arms = engine.get<WeaponManager>();
        if (!check(weapon.starts_with(prefix) && arms && arms->labels(weapon) && rig.model()->labels.contains("SQ_ATCK1"),
                   "equipped the attack labels of " + prefix + " (" + weapon + ")")) continue;
        rapid_attack(rig, weapon, 6);
        if (skill == 2) {
            rapid_attack(rig, weapon, 0);
            rapid_attack(rig, weapon, 15);
        }
        for (int delay : {0, 6, 15})
            for (auto action : {SpecialInput::centred, SpecialInput::manual_spin, SpecialInput::slam})
                special(rig, weapon, delay, action);
        if (rig.keep_prints) {
            const auto snapshot = *engine.stage_snapshot();
            const auto steps = rig.log;
            check(rig.replay_differences(snapshot, steps, rig.load_drawn) == 0, "delayed rapid and special attacks replay identically");
        }
    }
}

void pistol_rolls(Engine& engine) {
    // Goburimon, enemy row 0. Check the real hit roll against a parallel
    // stream. An extra roll would also change subsequent drops and replays.
    GameSystem::Stats stats;
    stats.weapon_skill_no = 4;
    stats.meichuritsu = 80;
    stats.subayasa = 60;
    auto& dice = fight::generator();
    const auto saved = dice;
    for (auto [distance, threshold] : {std::pair{-1.f, 6256}, {7.f, 9000}, {21.f, 7628}, {30.f, 6256}}) {
        auto expected = dice = saved;
        bool correct = true;
        for (int i = 0; i < 1000; ++i) {
            const bool hit = fight::player_hits(engine, stats, 0, 10000, 0, distance);
            correct &= hit == (int(expected() % 10000u) < threshold);
        }
        check(correct && dice == expected, "one roll per pistol contact at distance " + std::to_string(distance));
    }
    dice = saved;
}

void in_play(const std::filesystem::path& data) {
    Rig rig(data, "fight_rules");
    auto& engine = *rig.engine;
    engine.cheats().play_rules = play_rule::kFightRules;
    rig.keep_prints = true;
    if (!check(rig.enter("stag0101"), "loaded the combat stage")) return;
    pistol_rolls(engine);
    const auto* actor = rig.model();
    if (!check(actor != nullptr, "has player")) return;
    rig.step(b::a);
    const auto original = actor->applied[1];
    bool charged = false;
    bool turned = false;
    float facing = 0;
    for (int i = 0; i < 112; ++i) {
        const float before = actor->applied[1];
        const bool glide = actor->wait_name == "Atck02" || actor->wait_name == "Atck03";
        const bool swing = actor->seq_name == "SQ_ATCK1" && !glide;
        auto pads = rig.pads(b::a);
        pads[0].left = i < 8 ? dw4::PadStick{1, 0} : dw4::PadStick{-1, 0};
        rig.step(pads);
        if (swing) {
            const float delta = std::remainder(actor->applied[1] - before, 360 * degree);
            check(std::abs(delta) < 1.1f * degree, "turn per swing frame");
            turned |= std::abs(original - actor->applied[1]) > 0.8f * degree;
        }
        if (glide) {
            if (!charged) facing = before;
            charged = true;
            check(actor->applied[1] == facing, "holding a charge keeps the heading");
        }
    }
    check(charged && turned, "turned before the charge");
    rig.idle(60);
    auto steps = rig.log;
    const auto snapshot = *engine.stage_snapshot();
    const bool drawn = rig.load_drawn;
    check(rig.replay_differences(snapshot, steps, drawn) == 0, "the fight replays identically");
}
} // namespace

int main(int argc, char** argv) {
    try {
        numbers();
        touch_control();
        timing();
        aim();
        steering();
        controls();
        const auto data = test_data(argc, argv);
        if (!data.empty() && std::filesystem::exists(data)) {
            in_play(data);
            panels(data);
            panel_cooldowns(data, true);
            panel_cooldowns(data, false);
            weapons(data);
        } else std::cout << "fight_rules: no game data, live combat checks skipped\n";
    } catch (const std::exception& e) {
        check(false, e.what());
    }
    return finish("fight_rules");
}
