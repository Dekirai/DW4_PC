// The X-Data shop (dw4/engine/boost_price.hpp, src/engine/subwnd_shop.cpp):
// with the game data (argument 1 or DW4_TEST_DATA), the engine headless,
// stagml12, the Data Keeper's windows by scripted pads (SUBWND GENERATE XDATA
// as his talk sends it). The prices alone have boost_price_tests.
//  - shop: for a form's own values no point is dearer than in 0.2.10. The
//    list, the help bar, the amounts, the preview and what is paid agree; +1,
//    +10 and the most; a full wallet; one point asks no amount; too little
//    X-Data and a value at its limit refuse; B at every window costs nothing;
//    the level, the weapon and running buffs do not matter, a found point
//    counts; each form has its own boosts. Once offline and once under the
//    online rules: the same texts in the same order;
//  - couch: two players at the keeper at once: the first one's shop opens, the
//    other one's talk is dropped and his pad does nothing; player 2 pays with
//    his own X-Data for his own boosts, then player 1 with his. The same pads
//    in a second engine give the same state after every step (a LAN game is
//    two of these);
//  - states: a save state of 0.2.10 (snapshot 47) replays its purchases, one
//    point each, at the old prices in the old windows, also when it is saved
//    again in that stage; the next stage load ends it and the new rule counts
//    the old boosts. A new state replays the new windows.
// Argument 2 names one section: shop, couch, states.
#include "dw4/engine/boost_price.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace dw4::engine;
using dw4::PadSample;
namespace b = dw4::pad_button;
using Slot = GameSystem::PlayerSlot;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void set_env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value); // (an empty value removes it)
#else
    if (!*value) unsetenv(name);
    else setenv(name, value, 1);
#endif
}

// The engine's log (every text of every window) off: a failure names what
// was on the screen itself.
struct Quiet {
    std::streambuf* before = std::cerr.rdbuf(nullptr);
    ~Quiet() {
        std::cerr.rdbuf(before);
        std::cerr.clear();
    }
};

// The shop's list from top to bottom.
struct Value {
    const char* name;
    BoostStat stat;
    int limit;
};
constexpr std::array<Value, 7> kValues{{{"Strength", BoostStat::strength, 9999},
                                        {"Defense", BoostStat::defense, 9999},
                                        {"Wisdom", BoostStat::wisdom, 9999},
                                        {"Spirit", BoostStat::spirit, 9999},
                                        {"Speed", BoostStat::speed, 9999},
                                        {"HP Max", BoostStat::hp_max, 99999},
                                        {"MP Max", BoostStat::mp_max, 99999}}};
constexpr int kStrength = 0, kDefense = 1, kSpeed = 4, kHp = 5, kMp = 6;

int value_of(const Slot& p, int v) {
    const std::array<int, 7> values{p.stats.tsuyosa, p.stats.mamori, p.stats.kashikosa, p.stats.seishin, p.stats.subayasa, p.max_hp, p.max_mp};
    return values[std::size_t(v)];
}
int& boosts_of(Slot& p, int v) { return p.upcnt[std::size_t(kValues[std::size_t(v)].stat)]; }

// The price of 0.2.10 and before (80394814), written down a second time: a
// fifth of the value shown above 45, rounded up, at most 400.
int old_price(int value) {
    const int x = value - 45;
    const int cost = x / 5 + (x % 5 != 0 ? 1 : 0);
    return cost > 400 ? 400 : cost >= 0 ? cost : 1;
}

std::string grouped(int value) {
    std::string out = std::to_string(value);
    for (int at = int(out.size()) - 3; at > 0; at -= 3) out.insert(std::size_t(at), ",");
    return out;
}

// What a purchase may change.
struct Purse {
    int xdata{};
    std::array<int, 11> boosts{};
    bool operator==(const Purse&) const = default;
};
Purse purse(const Slot& p) { return {p.xdata, p.upcnt}; }

// The cursors of the shop's windows: a choice of two or three lines, a
// message (A goes on), the list of the seven values.
const std::string kChoice = "i_stmesscr", kNote = "i_stmessky", kList = "i_stcursor01";
// txt_shop.lua's calls of the windows (GameSystem::text_call).
constexpr int kMenuCall = 1150, kTooLittle = 1161, kAtLimit = 1162, kQuestion = 1163, kPaid = 1165, kAnother = 1166;
constexpr int preview_call(int v) { return 11730 + 5 * v; }

// One engine step: the players whose talk opens the shop before it, the pads.
struct Act {
    std::vector<int> talks;
    std::array<PadSample, 4> pads{};
};

struct Rig {
    std::unique_ptr<Engine> engine;
    int players = 1;
    int slot = 0;                                                // whose pad press() uses, whose shop is open
    std::vector<int> talks;                                      // for the next step
    std::vector<Act> acts;                                       // every step
    std::vector<std::uint64_t> states;                           // the players after every step
    std::map<std::string, std::string> shown;                    // the last text of every window line, "STWINFONT19/font000"
    std::vector<std::pair<std::string, std::string>> texts, all; // every text since the last clear, since the last tour
    const std::string* seen{};

    GameSystem& sys() { return *engine->get<GameSystem>(); }
    Slot& p() { return sys().players[std::size_t(slot)]; }
    Slot& p(int s) { return sys().players[std::size_t(s)]; }

    void take(const Act& act) {
        for (const int player : act.talks) {
            Packet open;
            open.strings.emplace_back("XDATA");
            open.ints.push_back(player);
            engine->messenger().send(*engine, "SUBWND", std::nullopt, -1, "GENERATE", open);
        }
        engine->step(act.pads);
        if (!engine->held()) engine->traverse_scene();
        read_texts();
        acts.push_back(act);
        states.push_back(state());
    }
    void step(std::uint32_t buttons = 0) {
        Act act;
        act.talks = std::exchange(talks, {});
        for (int s = 0; s < players; ++s) act.pads[std::size_t(s)].connected = true;
        act.pads[std::size_t(slot)].buttons = buttons;
        take(act);
    }
    void idle(int steps) {
        for (int i = 0; i < steps; ++i) step();
    }
    void press(std::uint32_t button) {
        for (int i = 0; i < 3; ++i) step(button);
        step();
    }

    // The window texts of the log (DW4_TRACE_TEXT; the engine keeps the last 400 lines).
    void read_texts() {
        const auto& log = engine->log_lines();
        auto it = log.begin();
        if (seen)
            for (auto at = log.begin(); at != log.end(); ++at)
                if (&*at == seen) {
                    it = std::next(at);
                    break;
                }
        for (; it != log.end(); ++it) {
            if (it->rfind("text STWINFONT", 0) != 0) continue;
            const auto colon = it->find(": ");
            if (colon == std::string::npos) continue;
            std::pair<std::string, std::string> text{it->substr(5, colon - 5), it->substr(colon + 2)};
            shown[text.first] = text.second;
            texts.push_back(text);
            all.push_back(std::move(text));
        }
        if (!log.empty()) seen = &log.back();
    }
    std::string line(const char* layer, int n) {
        char key[32];
        std::snprintf(key, sizeof key, "%s/font%03d", layer, n);
        return shown[key];
    }

    // Everything a purchase touches, of every player.
    std::uint64_t state() {
        std::uint64_t h = 0xcbf29ce484222325ull;
        const auto mix = [&](int value) { h = (h ^ std::uint32_t(value)) * 0x100000001b3ull; };
        for (int s = 0; s < 4; ++s) {
            const auto& who = p(s);
            mix(who.joined);
            mix(who.xdata);
            for (const int n : who.upcnt) mix(n);
            for (int v = 0; v < 7; ++v) mix(value_of(who, v));
            mix(who.hp);
            mix(who.mp);
        }
        mix(open());
        return h;
    }
    bool open() { return engine->get<SubWindowManager>()->window_open(); }

    // The shop window that takes input now.
    std::optional<SelectCtrlManager::OpenSelect> window() {
        for (auto& select : engine->get<SelectCtrlManager>()->open_selects())
            if (select.taking_input && (select.name == kChoice || select.name == kNote || select.name == kList)) return select;
        return std::nullopt;
    }
    std::string screen() {
        std::string out = "\n  text call " + std::to_string(sys().text_call) + ", X-Data " + std::to_string(p().xdata) + ", texts since the last step:";
        for (const auto& [where, text] : texts) out += "\n    " + where + ": " + text;
        for (const auto& select : engine->get<SelectCtrlManager>()->open_selects())
            out += "\n  cursor " + select.name + " " + std::to_string(select.index) + ", line " + std::to_string(select.cursor) + " of " +
                   std::to_string(select.items) + (select.taking_input ? "" : ", busy");
        return out;
    }
    void expect(bool condition, const std::string& what) { check(condition, condition ? what : what + screen()); }
    // Waits for the next window: its cursor, its number of lines, the text
    // call that filled it (0: the port's own texts).
    void next(const std::string& cursor, int lines, int call, const std::string& what) {
        for (int i = 0; i < 600 && !window(); ++i) step();
        const auto select = window();
        expect(select && select->name == cursor && select->items == lines && select->index == slot, what + ": the window");
        if (call) expect(sys().text_call == call, what + ": text call " + std::to_string(call));
        idle(2);
    }
    // Moves the cursor to a line and takes it; `texts` starts again.
    void choose(int line_wanted, const std::string& what) {
        point(line_wanted, what);
        texts.clear();
        press(b::a);
    }
    void point(int line_wanted, const std::string& what) {
        for (int i = 0; i < 20 && window() && window()->cursor != line_wanted; ++i) {
            press(window()->cursor < line_wanted ? b::down : b::up);
            idle(20);
        }
        expect(window() && window()->cursor == line_wanted, what + ": the cursor on line " + std::to_string(line_wanted));
    }
    void back() {
        texts.clear();
        press(b::b);
    }
};

// ---------------------------------------------------------------------------
// Stages
// ---------------------------------------------------------------------------
std::filesystem::path card_dir() {
    auto dir = std::filesystem::temp_directory_path() / "dw4_xdata_shop_tests_cards";
    std::filesystem::create_directories(dir / "Card A");
    std::filesystem::create_directories(dir / "Card B");
    return dir;
}

// A new engine in the rig (the old one ends first: the system generator is
// the process's).
Engine& fresh_engine(Rig& rig, const std::filesystem::path& data) {
    rig.engine.reset();
    rig.seen = nullptr;
    rig.shown.clear();
    rig.texts.clear();
    rig.all.clear();
    rig.acts.clear();
    rig.states.clear();
    rig.talks.clear();
    rig.engine = std::make_unique<Engine>(data);
    auto& engine = *rig.engine;
    engine.set_card_root(card_dir());
    CardSetting none;
    none.mode = CardSetting::Mode::none;
    engine.set_card_setting(0, none);
    engine.set_card_setting(1, none);
    engine.set_port_events(false);
    return engine;
}

void wait_players(Rig& rig, const std::string& what) {
    auto& engine = *rig.engine;
    const auto ready = [&] {
        if (engine.loading() || !engine.stage_active()) return false;
        for (int s = 0; s < rig.players; ++s)
            if (const auto* self = engine.get<ModelCtrlManager>()->player(s); !self || !self->generated) return false;
        return true;
    };
    int frames = 0;
    for (; frames < 6000 && !ready(); ++frames) rig.step();
    check(frames < 6000, what + ": the players are up");
    rig.idle(240); // (the stage's start demo)
    check(!rig.open(), what + ": no window is open");
}

void start(Rig& rig, const std::filesystem::path& data, int players) {
    rig.players = players;
    rig.slot = 0;
    auto& engine = fresh_engine(rig, data);
    engine.cheats() = Cheats{};
    engine.cheats().fast_loading = true;
    auto& sys = rig.sys();
    sys.direct_start = true;
    sys.players[0].digimon = "p_agumon";
    sys.players[1].digimon = "p_dorumon";
    for (int s = 0; s < 4; ++s) rig.p(s).joined = s < players;
    sys.ninzu = players;
    engine.request_stage("stagml12");
    wait_players(rig, "start");
}

// stagml12 loads again, as after a way through the lobby.
void load_again(Rig& rig, const std::string& what) {
    const auto serial = rig.engine->stage_snapshot()->serial;
    rig.engine->request_stage("stagml12");
    int frames = 0;
    for (; frames < 3000 && rig.engine->stage_snapshot()->serial == serial; ++frames) rig.step();
    check(frames < 3000, what + ": the stage loads");
    wait_players(rig, what);
}

void restore(Rig& rig, const std::filesystem::path& data, std::span<const std::uint8_t> state) {
    rig.slot = 0;
    auto& engine = fresh_engine(rig, data);
    engine.restore(decode_snapshot(state));
    if (!engine.held()) engine.traverse_scene();
}

// The recorded steps in the rig's engine; `states` must come out the same.
bool replay(Rig& rig, const std::vector<Act>& acts, const std::vector<std::uint64_t>& states) {
    rig.engine->set_replay(true);
    bool same = acts.size() == states.size();
    for (std::size_t i = 0; i < acts.size(); ++i) {
        rig.take(acts[i]);
        same = same && rig.states.back() == states[i];
    }
    return same;
}

// The player's X-Data and boosts, everything else as at the start.
void give(Rig& rig, int slot, int xdata, std::initializer_list<std::pair<int, int>> boosts) {
    auto& p = rig.p(slot);
    p.xdata = xdata;
    p.upcnt.fill(0);
    for (const auto& [v, n] : boosts) boosts_of(p, v) = n;
    rig.sys().recalc_player(*rig.engine, slot);
    p.hp = p.max_hp;
    p.mp = p.max_mp;
}

// ---------------------------------------------------------------------------
// The windows
// ---------------------------------------------------------------------------
int limit_of(Rig& rig, int v) { return rig.sys().difficulty == 3 ? 99999 : kValues[std::size_t(v)].limit; }
int most_points(Rig& rig, int v) {
    auto& p = rig.p();
    return boost_payable(kValues[std::size_t(v)].stat, boosts_of(p, v), p.xdata,
                         std::min(kBoostsAtOnce, limit_of(rig, v) - value_of(p, v)));
}

// The port's own lines: the shop's font has no slash, semicolon or percent
// sign, and 40 characters fit.
void own_line(Rig& rig, const std::string& text) {
    rig.expect(!text.empty() && text.size() <= 40 && text.find_first_of("/;%") == std::string::npos, "an own line fits: \"" + text + "\"");
}

// The help bar under the list: the boosts of the line the cursor is on and
// the rule they follow.
void expect_help(Rig& rig, int v, const std::string& what) {
    auto& p = rig.p();
    const auto& value = kValues[std::size_t(v)];
    const std::string help = rig.line("STWINFONT29", 100);
    if (rig.engine->classic_xdata()) {
        rig.expect(help.find("Boosts:") == std::string::npos, what + ": an old state's help bar has no boosts: " + help);
        return;
    }
    own_line(rig, help);
    rig.expect(help.rfind("Boosts: " + grouped(boosts_of(p, v)) + ".", 0) == 0, what + ": the help bar counts the boosts: " + help);
    if (value_of(p, v) < limit_of(rig, v) && boost_price(value.stat, boosts_of(p, v)) < kBoostPriceMost)
        rig.expect(help.find("every " + std::to_string(boost_step(value.stat)) + ".") != std::string::npos, what + ": the help bar's rule: " + help);
}

// The list on the screen: seven prices, and the help bar.
void expect_list(Rig& rig, int cursor, const std::string& what) {
    rig.next(kList, 7, 0, what);
    rig.expect(rig.window()->cursor == cursor, what + ": the cursor on line " + std::to_string(cursor));
    auto& p = rig.p();
    const bool old = rig.engine->classic_xdata();
    for (int v = 0; v < 7; ++v) {
        const auto& value = kValues[std::size_t(v)];
        const int price = old ? old_price(value_of(p, v)) : boost_price(value.stat, boosts_of(p, v));
        const std::string wanted = value_of(p, v) >= limit_of(rig, v) ? "----" : std::to_string(price);
        const std::string text = rig.line("STWINFONT19", v);
        rig.expect(text == wanted, what + ": " + value.name + " costs " + wanted + ", the list says " + text);
    }
    expect_help(rig, cursor, what);
}

// The Data Keeper's talk opens the shop: its first menu, three lines, Exit last.
void open_shop(Rig& rig, int slot, const std::string& what) {
    rig.slot = slot;
    rig.talks.push_back(slot);
    rig.texts.clear();
    rig.step();
    rig.next(kChoice, 3, kMenuCall, what);
}
void open_list(Rig& rig, int slot, const std::string& what) {
    open_shop(rig, slot, what);
    rig.choose(0, what);
    expect_list(rig, 0, what);
}
void close_shop(Rig& rig, const std::string& what) {
    const auto before = purse(rig.p());
    if (rig.window() && rig.window()->name == kList) {
        rig.back();
        rig.next(kChoice, 3, kMenuCall, what + ": back to the menu");
    }
    rig.back();
    for (int i = 0; i < 600 && rig.open(); ++i) rig.step();
    rig.expect(!rig.open(), what + ": the shop closes");
    rig.expect(purse(rig.p()) == before && rig.p().hp == rig.p().max_hp && rig.p().mp == rig.p().max_mp, what + ": leaving costs nothing and refills");
}

// The amount window's lines since the last choice: points and price.
std::vector<std::pair<int, int>> amounts(Rig& rig) {
    std::vector<std::pair<int, int>> out;
    for (const auto& [where, text] : rig.texts) {
        static const std::regex amount(R"re(\+(\d+) for ([\d,]+) X-Data)re");
        std::smatch match;
        if (!std::regex_match(text, match, amount)) continue;
        std::string price = match[2].str();
        std::erase(price, ',');
        own_line(rig, text);
        rig.expect(where == "STWINFONT29/font00" + std::to_string(out.size()), "an amount on its line: " + where);
        out.emplace_back(std::stoi(match[1].str()), std::stoi(price));
        rig.expect(match[2].str() == grouped(out.back().second), "an amount's thousands: " + text);
    }
    return out;
}

// From the list: `points` of a value up to its preview.
void to_preview(Rig& rig, int v, int points, const std::string& what) {
    auto& p = rig.p();
    const auto& value = kValues[std::size_t(v)];
    const auto before = purse(p);
    const int boosts = boosts_of(p, v), most = most_points(rig, v);
    rig.point(v, what);
    expect_help(rig, v, what);
    rig.choose(v, what);
    if (most > 1) {
        std::vector<std::pair<int, int>> wanted{{1, boost_price(value.stat, boosts)}};
        if (most > 10) wanted.emplace_back(10, boost_total(value.stat, boosts, 10));
        wanted.emplace_back(most, boost_total(value.stat, boosts, most));
        rig.next(kChoice, int(wanted.size()), 0, what + ": the amounts");
        rig.expect(amounts(rig) == wanted, what + ": +1, +10 above ten points, and the most, " + std::to_string(most));
        const std::string title = rig.line("STWINFONT29", 100);
        own_line(rig, title);
        rig.expect(title.find(value.name) != std::string::npos, what + ": the value's name over the amounts: " + title);
        const auto at = std::find_if(wanted.begin(), wanted.end(), [&](const auto& offer) { return offer.first == points; });
        check(at != wanted.end(), what + ": +" + std::to_string(points) + " is offered");
        rig.choose(int(at - wanted.begin()), what);
    } else {
        check(most == 1 && points == 1, what + ": one point");
    }
    rig.next(kNote, 1, preview_call(v), what + ": the preview");
    if (most == 1) rig.expect(amounts(rig).empty(), what + ": one point asks no amount");
    rig.expect(rig.line("STWINFONT41", 11) == "+" + std::to_string(points), what + ": the preview's points: " + rig.line("STWINFONT41", 11));
    rig.expect(rig.line("STWINFONT41", 12) == std::to_string(before.xdata - boost_total(value.stat, boosts, points)),
               what + ": the preview's X-Data left: " + rig.line("STWINFONT41", 12));
    rig.expect(purse(p) == before, what + ": nothing is paid before the yes");
}

// From the preview: the question, yes, and back to the list.
void say_yes(Rig& rig, int v, int points, int price, const std::string& what) {
    auto& p = rig.p();
    const int shown = value_of(p, v);
    auto wanted = purse(p);
    rig.choose(0, what);
    rig.next(kChoice, 2, kQuestion, what + ": the question");
    rig.expect(purse(p) == wanted, what + ": nothing is paid before the yes");
    rig.choose(0, what);
    rig.next(kNote, 1, kPaid, what + ": paid");
    wanted.xdata -= price;
    wanted.boosts[std::size_t(kValues[std::size_t(v)].stat)] += points;
    rig.expect(purse(p) == wanted, what + ": " + std::to_string(points) + " points for " + std::to_string(price) + " X-Data");
    rig.expect(value_of(p, v) == shown + points && p.hp == p.max_hp && p.mp == p.max_mp, what + ": the value rises by the points, HP and MP are full");
    rig.expect(rig.line("STWINFONT06", 49) == std::to_string(p.xdata), what + ": the status page's X-Data: " + rig.line("STWINFONT06", 49));
    rig.choose(0, what);
    rig.next(kChoice, 2, kAnother, what + ": another one?");
    rig.choose(0, what);
    expect_list(rig, v, what + ": the list again");
}

// A whole purchase, list to list; the price it had to be, if the test names one.
void buy(Rig& rig, int v, int points, int price = -1) {
    const auto& value = kValues[std::size_t(v)];
    const std::string what = "player " + std::to_string(rig.slot + 1) + ", " + value.name + " " + std::to_string(boosts_of(rig.p(), v)) + "+" + std::to_string(points);
    const int cost = boost_total(value.stat, boosts_of(rig.p(), v), points);
    if (price >= 0) check(cost == price, what + " costs " + std::to_string(price));
    to_preview(rig, v, points, what);
    say_yes(rig, v, points, cost, what);
}

// From the list: the shop sells nothing, says why (`call`), and the list again.
void refused(Rig& rig, int v, int call, const std::string& what) {
    const auto before = purse(rig.p());
    rig.choose(v, what);
    rig.next(kNote, 1, call, what);
    rig.expect(amounts(rig).empty(), what + ": no amounts");
    rig.choose(0, what);
    expect_list(rig, v, what + ": the list again");
    rig.expect(purse(rig.p()) == before, what + ": nothing changed");
}

// Against 0.2.10: for a form's own values, nothing worn, no point is dearer
// than it was, at any level and with any number of boosts.
void never_dearer(Rig& rig) {
    static constexpr std::array<int, 22> kBoosts{0,   1,   4,   5,   9,    10,   24,   25,   49,   50,   99,
                                                 100, 200, 313, 500, 1000, 1994, 1995, 5000, 9974, 9975, 20000};
    int cases = 0;
    for (int form = 0; form < 16; ++form)
        for (int level = 1; level <= 999; ++level) {
            const auto own = GameSystem::grown_stats(*rig.engine, form, level, {}); // (in the order of BoostStat)
            for (const auto& value : kValues)
                for (const int boosts : kBoosts) {
                    const int shown = own[std::size_t(value.stat)] + boosts;
                    if (shown >= value.limit) break; // (nothing more is sold)
                    ++cases;
                    if (boost_price(value.stat, boosts) > old_price(shown))
                        check(false, "form " + std::to_string(form) + ", level " + std::to_string(level) + ", " + value.name + " with " +
                                         std::to_string(boosts) + " boosts: " + std::to_string(boost_price(value.stat, boosts)) + " X-Data, before " +
                                         std::to_string(old_price(shown)));
                }
        }
    check(cases > 1000000, "every form, level and value was compared: " + std::to_string(cases) + " cases");
}

// ---------------------------------------------------------------------------
// The shop of one player, the same checks in every mode.
// ---------------------------------------------------------------------------
void tour(Rig& rig, const std::string& mode) {
    auto& p = rig.p(0);
    check(!rig.engine->classic_xdata(), mode + ": the new rule after a live load");

    // The amounts of 24 boosts and 2,000 X-Data, word for word.
    give(rig, 0, 2000, {{kStrength, 24}, {kHp, 24}});
    rig.all.clear();
    open_list(rig, 0, mode);
    check(rig.line("STWINFONT19", kStrength) == "5" && rig.line("STWINFONT19", kDefense) == "1" && rig.line("STWINFONT19", kHp) == "1",
          mode + ": 24 boosts: Strength costs 5, HP Max 1, no boosts 1");
    rig.choose(kStrength, mode);
    rig.next(kChoice, 3, 0, mode + ": the amounts");
    rig.expect(rig.line("STWINFONT29", 0) == "+1 for 5 X-Data" && rig.line("STWINFONT29", 1) == "+10 for 63 X-Data" &&
                   rig.line("STWINFONT29", 2) == "+100 for 1,530 X-Data",
               mode + ": +1 for 5, +10 for 63, +100 for 1,530");
    // B at every window: the list again, nothing paid.
    const auto untouched = purse(p);
    rig.back();
    expect_list(rig, kStrength, mode + ": B on the amounts");
    to_preview(rig, kStrength, 10, mode + ": B on the preview");
    rig.back();
    expect_list(rig, kStrength, mode + ": B on the preview");
    for (const bool other_line : {false, true}) {
        to_preview(rig, kStrength, 100, mode + ": no");
        rig.choose(0, mode);
        rig.next(kChoice, 2, kQuestion, mode + ": the question");
        if (other_line) rig.choose(1, mode); // Select another one.
        else rig.back();
        expect_list(rig, kStrength, mode + ": no");
    }
    rig.expect(purse(p) == untouched, mode + ": B and no cost nothing");

    // One, ten, the most; two values do not share their boosts.
    buy(rig, kStrength, 1, 5);
    buy(rig, kStrength, 10, 65);
    buy(rig, kStrength, 100, 1750);
    buy(rig, kHp, 1, 1);
    buy(rig, kHp, 10, 20);
    buy(rig, kMp, 1, 1);
    buy(rig, kSpeed, 10, 15);
    check(p.upcnt == std::array<int, 11>{35, 1, 135, 0, 0, 0, 10, 0, 0, 0, 0}, mode + ": the boosts bought");

    // Small wallets: the most between the round numbers, exactly ten (one
    // line, not two), one point, none.
    const auto wallet = [&](int xdata) {
        close_shop(rig, mode);
        give(rig, 0, xdata, {});
        open_list(rig, 0, mode + ", " + std::to_string(xdata) + " X-Data");
    };
    wallet(10);
    buy(rig, kStrength, 7, 9);
    refused(rig, kStrength, kTooLittle, mode + ": 1 X-Data for a price of 2");
    wallet(15);
    buy(rig, kDefense, 10, 15);
    refused(rig, kDefense, kTooLittle, mode + ": no X-Data");
    wallet(18);
    buy(rig, kDefense, 11, 18);
    wallet(1);
    buy(rig, kSpeed, 1, 1);
    close_shop(rig, mode);

    // The limits of the value shown, not of the boosts.
    give(rig, 0, 9999, {});
    boosts_of(p, kStrength) += 9999 - 3 - value_of(p, kStrength);
    boosts_of(p, kHp) += 99999 - 1 - value_of(p, kHp);
    rig.sys().recalc_player(*rig.engine, 0);
    p.hp = p.max_hp;
    check(value_of(p, kStrength) == 9996 && value_of(p, kHp) == 99998, mode + ": three points and one point below the limits");
    open_list(rig, 0, mode + ", near the limits");
    buy(rig, kStrength, 3, 1200);
    refused(rig, kStrength, kAtLimit, mode + ": Strength at its limit");
    buy(rig, kHp, 1, 400);
    refused(rig, kHp, kAtLimit, mode + ": HP Max at its limit");
    close_shop(rig, mode);

    // A full wallet: four rounds in an attribute, seven in HP Max.
    for (const auto& [v, rounds, points] : {std::array<int, 3>{kStrength, 4, 313}, {kHp, 7, 694}}) {
        give(rig, 0, 9999, {});
        open_list(rig, 0, mode + ", a full wallet");
        for (int i = 0; i < rounds; ++i) buy(rig, v, most_points(rig, v));
        check(boosts_of(p, v) == points, mode + ": " + std::to_string(points) + " points for a full wallet");
        refused(rig, v, kTooLittle, mode + ": the wallet is empty");
        close_shop(rig, mode);
    }
}

// Only the boosts make the price: not the level, not the weapon, not a buff.
// A found point (a Plug raises the same counter, items.cpp) counts.
void only_boosts(Rig& rig) {
    auto& p = rig.p(0);
    auto& sys = rig.sys();
    const auto prices = [&](const std::string& what) {
        open_list(rig, 0, what);
        std::vector<std::string> out;
        for (int v = 0; v < 7; ++v) out.push_back(rig.line("STWINFONT19", v));
        close_shop(rig, what);
        return out;
    };
    give(rig, 0, 500, {{kStrength, 24}, {kDefense, 9}, {kHp, 24}});
    const auto plain = prices("plain");
    check(plain == std::vector<std::string>{"5", "2", "1", "1", "1", "1", "1"}, "plain: the prices of 24, 9 and 24 boosts");
    const int level = p.stats.level, strength = p.stats.tsuyosa, hp = p.max_hp;
    p.stats.level = 60;
    check(p.device(p.power_socket[0]) != nullptr, "a weapon in the hand");
    auto& weapon = p.devices[std::size_t(p.power_socket[0])];
    weapon.value += 100;
    const int buff = std::exchange(p.updata[4], 50); // (a Strength buff)
    sys.recalc_player(*rig.engine, 0);
    check(p.stats.tsuyosa > strength + 150 && p.max_hp > hp, "the values shown are others");
    check(prices("level 60, a better weapon and a buff") == plain, "the level, the weapon and a buff leave the prices alone");
    p.stats.level = level;
    weapon.value -= 100;
    p.updata[4] = buff;
    ++boosts_of(p, kStrength);
    ++boosts_of(p, kHp);
    sys.recalc_player(*rig.engine, 0);
    check(prices("a found point") == std::vector<std::string>{"6", "2", "1", "1", "1", "2", "1"}, "a found point makes the next one dearer by the rule");

    // Another form has its own boosts, and buying there leaves these alone.
    const auto first = purse(p);
    const int form = p.stats.species, other = form == 1 ? 2 : 1;
    const std::string model = p.digimon;
    p.base_level[std::size_t(other)] = std::max(p.base_level[std::size_t(other)], 1);
    for (int& skill : p.base_skill[std::size_t(other)]) skill = std::max(skill, 1);
    sys.store_species(0);
    sys.load_species(*rig.engine, 0, other);
    sys.recalc_player(*rig.engine, 0);
    check(p.upcnt == std::array<int, 11>{}, "the other form has no boosts yet");
    open_list(rig, 0, "another form");
    buy(rig, kStrength, 10, 15);
    close_shop(rig, "another form");
    sys.store_species(0);
    sys.load_species(*rig.engine, 0, form);
    sys.recalc_player(*rig.engine, 0);
    check(p.digimon == model && p.upcnt == first.boosts && p.xdata == first.xdata - 15 && p.base_upcnt[std::size_t(other)][2] == 10,
          "each form keeps its own boosts, the X-Data are the player's");
    open_list(rig, 0, "the first form again");
    check(rig.line("STWINFONT19", kStrength) == "6", "and its own price");
    close_shop(rig, "the first form again");
}

void shop(const std::filesystem::path& data) {
    Rig rig;
    start(rig, data, 1);
    never_dearer(rig);
    tour(rig, "offline");
    const auto offline = rig.all;
    const auto left = purse(rig.p());
    only_boosts(rig);

    // The same player's own lobby online.
    OnlineRules rules;
    rules.enabled = true;
    rules.present = 1;
    rig.engine->set_online(rules);
    rig.engine->set_split_identity(0);
    rig.idle(10);
    tour(rig, "online");
    check(rig.all.size() == offline.size() && purse(rig.p()) == left, "online: as many texts as offline, the same purse");
    for (std::size_t i = 0; i < offline.size(); ++i)
        check(rig.all[i] == offline[i], "online: text " + std::to_string(i) + " " + rig.all[i].first + " \"" + rig.all[i].second + "\", offline " +
                                            offline[i].first + " \"" + offline[i].second + "\"");
    rig.engine->set_online(OnlineRules{});
    std::cout << "  shop: the same " << offline.size() << " texts offline and online\n";
    auto& p = rig.p(0);
    rig.sys().difficulty = 3;
    give(rig, 0, 9999, {});
    boosts_of(p, kStrength) += 99996 - value_of(p, kStrength);
    rig.sys().recalc_player(*rig.engine, 0);
    open_list(rig, 0, "Ultimate");
    buy(rig, kStrength, 3, 1200);
    rig.expect(rig.line("STWINFONT06", 40) == "99999", "five digits in the status window");
    refused(rig, kStrength, kAtLimit, "Ultimate Strength at its limit");
    close_shop(rig, "Ultimate");
}

// ---------------------------------------------------------------------------
// Two players on one machine, and the same pads on a second one.
// ---------------------------------------------------------------------------
void two_wallets(Rig& rig) {
    give(rig, 0, 500, {{kDefense, 40}});
    give(rig, 1, 300, {{kStrength, 24}});
    rig.acts.clear();
    rig.states.clear();
}

void couch(const std::filesystem::path& data) {
    Rig rig;
    start(rig, data, 2);
    two_wallets(rig);
    const auto one = purse(rig.p(0));

    // Both talk to the keeper in the same frame, player 2 first: his shop.
    rig.slot = 1;
    rig.talks = {1, 0};
    rig.step();
    rig.next(kChoice, 3, kMenuCall, "couch: player 2's shop");
    // The other player's pad does nothing in it, and his talk opens nothing.
    const auto stays = [&](const std::string& what) {
        const auto before = *rig.window();
        const std::array purses{purse(rig.p(0)), purse(rig.p(1))};
        const int owner = rig.slot;
        rig.slot = 1 - owner;
        for (const auto button : {b::down, b::a, b::b}) {
            rig.press(button);
            rig.idle(40);
        }
        rig.talks.push_back(1 - owner);
        rig.idle(40);
        rig.slot = owner;
        const auto now = rig.window();
        rig.expect(now && now->name == before.name && now->index == owner && now->cursor == before.cursor && now->items == before.items &&
                       purse(rig.p(0)) == purses[0] && purse(rig.p(1)) == purses[1],
                   what + ": the other player's pad and talk change nothing");
    };
    stays("couch, the menu");
    rig.choose(0, "couch");
    expect_list(rig, 0, "couch: player 2's prices");
    stays("couch, the list");
    rig.choose(kStrength, "couch");
    rig.next(kChoice, 3, 0, "couch: the amounts");
    stays("couch, the amounts");
    rig.back();
    expect_list(rig, 0, "couch: the list again");
    buy(rig, kStrength, 10, 63);
    buy(rig, kHp, 96, 234); // (the most for the 237 X-Data left)
    close_shop(rig, "couch: player 2");
    rig.idle(120);
    check(!rig.open(), "couch: the dropped talks open no shop later");
    const auto two = purse(rig.p(1));
    check(two == Purse{3, {96, 0, 34}} && purse(rig.p(0)) == one, "couch: player 2 paid for his boosts, player 1 has his X-Data and boosts");

    open_list(rig, 0, "couch: player 1");
    check(rig.line("STWINFONT19", kStrength) == "1" && rig.line("STWINFONT19", kDefense) == "9", "couch: player 1's own prices");
    stays("couch, player 1's list");
    buy(rig, kDefense, 10, 95);
    close_shop(rig, "couch: player 1");
    check(purse(rig.p(0)) == Purse{405, {0, 0, 0, 50}} && purse(rig.p(1)) == two, "couch: player 1 paid for his, player 2 has what he had");

    // The second machine of a LAN game: the same pads, the same purchases.
    const auto acts = std::exchange(rig.acts, {});
    const auto states = std::exchange(rig.states, {});
    const auto fingerprint = rig.engine->net_fingerprint();
    start(rig, data, 2);
    two_wallets(rig);
    check(replay(rig, acts, states) && rig.engine->net_fingerprint() == fingerprint, "couch: the same pads, the same state after every step");
    std::cout << "  couch: two players, " << acts.size() << " steps the same in a second engine\n";
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------
// One point as 0.2.10 sold it: no amounts, a price by the value shown, and B
// on the preview still asks.
void old_buy(Rig& rig, int v) {
    auto& p = rig.p();
    const std::string what = std::string("an old state, ") + kValues[std::size_t(v)].name;
    const int price = old_price(value_of(p, v));
    check(price != boost_price(kValues[std::size_t(v)].stat, boosts_of(p, v)) && price <= p.xdata && most_points(rig, v) > 10,
          what + ": the new rule would ask another price and offer amounts");
    const auto before = purse(p);
    const auto preview = [&] {
        rig.choose(v, what);
        rig.next(kNote, 1, preview_call(v), what + ": the preview at once");
        rig.expect(amounts(rig).empty() && rig.line("STWINFONT41", 11) == "+1" && rig.line("STWINFONT41", 12) == std::to_string(p.xdata - price),
                   what + ": one point for " + std::to_string(price));
    };
    preview();
    rig.back();
    rig.next(kChoice, 2, kQuestion, what + ": B on the preview");
    rig.back();
    expect_list(rig, v, what + ": B on the question");
    rig.expect(purse(p) == before, what + ": nothing is paid before the yes");
    preview();
    say_yes(rig, v, 1, price, what);
}

void states(const std::filesystem::path& data) {
    Rig rig;
    start(rig, data, 1);
    check(!rig.engine->classic_xdata(), "a live load has the new rule");
    // (A strong weapon: the old price follows the value shown.)
    check(rig.p().device(rig.p().power_socket[0]) != nullptr, "a weapon in the hand");
    rig.p().devices[std::size_t(rig.p().power_socket[0])].value += 100;
    give(rig, 0, 2000, {{kStrength, 24}, {kHp, 30}});
    load_again(rig, "with X-Data"); // (its snapshot has the X-Data and the boosts)
    const auto given = purse(rig.p());
    check(given == Purse{2000, {30, 0, 24}}, "the X-Data and the boosts outlive the stage load");
    const auto state = rig.engine->snapshot_bytes(SnapshotForm::raw);
    const auto old_state = encode_snapshot_as(*rig.engine->stage_snapshot(), 47);
    check(!decode_snapshot(state).classic_xdata && decode_snapshot(old_state).classic_xdata, "only a state of 47 has the old prices");

    // The game in the old release's state: old prices, old windows.
    restore(rig, data, old_state);
    check(rig.engine->classic_xdata(), "an old state has the old prices");
    wait_players(rig, "an old state");
    open_list(rig, 0, "an old state");
    old_buy(rig, kStrength);
    old_buy(rig, kStrength);
    old_buy(rig, kHp);
    close_shop(rig, "an old state");
    const auto bought = purse(rig.p());
    const auto acts = rig.acts;
    const auto steps = rig.states;
    const auto saved_again = rig.engine->snapshot_bytes(SnapshotForm::raw);
    check(bought.boosts == Purse{0, {31, 0, 26}}.boosts && decode_snapshot(saved_again).classic_xdata, "saved again in that stage it keeps them");

    // Loading replays the presses: the same points for the same X-Data.
    for (const auto* bytes : {&old_state, &saved_again}) {
        restore(rig, data, *bytes);
        check(replay(rig, acts, steps) && purse(rig.p()) == bought && !rig.open(),
              std::string(bytes == &old_state ? "an old state" : "saved again") + ": the replay buys what was bought");
    }
    // The next stage load ends it; the boosts bought there count by the rule.
    check(rig.engine->classic_xdata(), "the old prices last while the stage runs");
    load_again(rig, "after an old state");
    check(!rig.engine->classic_xdata() && !rig.engine->stage_snapshot()->classic_xdata && purse(rig.p()) == bought, "the next stage load ends them");
    open_list(rig, 0, "after an old state");
    buy(rig, kStrength, 10, 67);
    close_shop(rig, "after an old state");

    // The counter-proof: the same presses under the new rule buy something else.
    restore(rig, data, state);
    check(!rig.engine->classic_xdata() && !replay(rig, acts, steps) && purse(rig.p()) != bought, "without the byte the old presses go wrong");

    // A state of this release replays the new windows.
    restore(rig, data, state);
    wait_players(rig, "a new state");
    open_list(rig, 0, "a new state");
    buy(rig, kStrength, 10, 63);
    buy(rig, kHp, 100);
    close_shop(rig, "a new state");
    const auto new_bought = purse(rig.p());
    const auto new_acts = rig.acts;
    const auto new_steps = rig.states;
    restore(rig, data, state);
    check(replay(rig, new_acts, new_steps) && purse(rig.p()) == new_bought, "a new state: the replay buys what was bought");
    std::cout << "  states: " << acts.size() << " old and " << new_acts.size() << " new steps replayed\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        const char* env = std::getenv("DW4_TEST_DATA");
        const std::filesystem::path data = argc > 1 && argv[1][0] ? argv[1] : env ? env : "";
        if (data.empty() || !std::filesystem::exists(data)) {
            std::cout << "xdata_shop: no game data, skipped\n";
            return 0;
        }
        set_env("DW4_TRACE_TEXT", "1");
        for (const char* name : {"DW4_CARD_RECORD", "DW4_XDATA", "DW4_LEVEL", "DW4_DEVICES", "DW4_FORMS"}) set_env(name, "");
        const std::string only = argc > 2 ? argv[2] : "";
        const Quiet quiet;
        if (only.empty() || only == "shop") shop(data);
        if (only.empty() || only == "couch") couch(data);
        if (only.empty() || only == "states") states(data);
        std::cout << "xdata_shop: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "xdata_shop FAILED: " << error.what() << '\n';
        return 1;
    }
}
