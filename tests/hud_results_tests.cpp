// The panel with the results after a boss (src/game/hud_results.hpp): when it
// opens and goes, what stands where, its box, and its place in the draw list.
#include "hud_results.hpp"
#include "next_level_mode.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace dw4::game;
using Place = ResultsScene::Place;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
bool near(float a, float b, float room = 0.01f) { return std::fabs(a - b) <= room; }

RunResult result_of(RunMoment moment, int members = 4) {
    RunResult r;
    r.serial = 1;
    r.dungeon = "dng101";
    r.title = "Humid Cave";
    r.members = members;
    r.moment = moment;
    r.milliseconds = 292300;
    const RunRow rows[] = {{"Kim", 0, true, true, 4812, 31, 204},
                           {"Lee", 1, false, true, 3697, 38, 180},
                           {"Sam", 2, false, true, 3940, 22, 265},
                           {"Rin", 3, false, true, 1702, 9, 112}};
    for (int i = 0; i < members; ++i) r.rows.push_back(rows[i]);
    return r;
}

// ---- When it stands: a picture every 0.1 s

struct Play {
    HudResults panel;
    ResultsScene scene;
    double now = 100;
    bool busy = false;

    explicit Play(RunMoment moment) {
        scene.place = Place::field;
        panel.offer(result_of(moment), now);
    }
    void run(double seconds) {
        for (int i = int(std::lround(seconds * 10)); i > 0; --i) {
            now += 0.1;
            panel.step(scene, now, busy);
        }
    }
    void load() { // (the host's order: the new stage, then its first pictures)
        scene = {};
        panel.new_stage();
        run(0.5);
    }
};

void dungeon_boss() {
    Play p(RunMoment::cheer);
    p.run(4);
    check(!p.panel.open() && p.panel.waiting(), "not before the cheer: the camera goes to the boss first");
    p.scene.cheer = true;
    p.run(0.1);
    check(p.panel.open(), "with the cheer");
    p.run(3.5);
    p.scene.cheer = false;
    check(p.panel.open(), "it stays while nobody has the control");
    p.scene.control = true;
    p.run(5.9);
    check(p.panel.open(), "six seconds from the control on");
    p.run(0.5);
    check(!p.panel.open() && !p.panel.waiting(), "then it goes, for good");
}

void without_a_cheer() {
    Play p(RunMoment::cheer);
    p.run(8);
    check(!p.panel.open(), "no cheer yet");
    p.scene.control = true;
    p.run(0.1);
    check(p.panel.open(), "at the latest when the control is back");
}

void control_never_gone() {
    Play p(RunMoment::cheer);
    p.scene.control = true;
    p.run(0.5);
    check(!p.panel.open(), "the control right after the blow is not the control back");
    p.run(0.7);
    check(p.panel.open(), "but it opens when nobody takes it");
}

void quest_boss() {
    Play p(RunMoment::after_message);
    p.scene.cheer = true;
    p.run(4);
    check(!p.panel.open(), "a quest's boss: not with the cheer, the message comes right after it");
    p.scene.cheer = false;
    p.run(3);
    p.scene.control = true;
    p.scene.window = true;
    p.run(1);
    check(!p.panel.open(), "not over a window");
    p.scene.window = false;
    p.run(0.1);
    check(p.panel.open(), "after it, with the control back");
}

void way_out() {
    Play p(RunMoment::lobby);
    p.scene.control = true;
    p.run(3);
    check(!p.panel.open() && p.panel.waiting(), "quests 3 and 6: not in the quest any more");
    p.load();
    check(p.panel.waiting(), "it goes on waiting through the load");
    p.scene.place = Place::lobby;
    p.scene.control = true;
    p.run(0.2);
    p.scene.control = false; // (a talk of the lobby begins)
    p.run(4);
    check(!p.panel.open(), "not in a scene of the lobby");
    p.scene.control = true;
    p.scene.window = true;
    p.run(1);
    check(!p.panel.open(), "nor over its window");
    p.scene.window = false;
    p.run(0.7);
    check(p.panel.open(), "in the lobby, with the control and no window");
    p.load();
    check(!p.panel.open() && !p.panel.waiting(), "the next stage closes it for good");

    Play other(RunMoment::lobby);
    other.load();
    other.scene.place = Place::field;
    other.scene.control = true;
    other.run(1);
    check(!other.panel.open() && !other.panel.waiting(), "another stage than the lobby: only the menu has it");
}

void open_with_control(Play& p) {
    p.scene.cheer = true;
    p.run(1);
    p.scene.cheer = false;
    p.scene.control = true;
    p.run(1);
    check(p.panel.open(), "open");
}

void what_closes_it() {
    {
        Play p(RunMoment::cheer);
        open_with_control(p);
        p.scene.window = true;
        p.run(0.1);
        check(!p.panel.open(), "the START menu or a shop closes it at once");
    }
    {
        Play p(RunMoment::cheer);
        open_with_control(p);
        p.scene.control = false;
        p.run(0.1);
        check(!p.panel.open(), "a talk takes the control: it goes at once");
    }
    {
        Play p(RunMoment::cheer);
        p.scene.boss_bar = true;
        open_with_control(p);
        check(p.panel.open(), "the old boss's bar does not close it");
        p.scene.boss_bar = false;
        p.run(0.1);
        p.scene.boss_bar = true;
        p.run(0.1);
        check(!p.panel.open(), "a new boss's bar does");
    }
    {
        Play p(RunMoment::cheer);
        open_with_control(p);
        p.scene = {};
        p.run(0.1);
        check(!p.panel.open() && !p.panel.waiting(), "a load, a movie, the title");
    }
    {
        Play p(RunMoment::cheer);
        p.run(1);
        p.load();
        check(!p.panel.waiting(), "a stage change before it opened: only the menu has it");
    }
    {
        Play p(RunMoment::cheer);
        p.scene.cheer = true;
        p.run(19);
        check(p.panel.open(), "a long scene without the control");
        p.run(2);
        check(!p.panel.open(), "but not for ever");
    }
    {
        Play p(RunMoment::cheer);
        open_with_control(p);
        p.panel.offer(result_of(RunMoment::cheer), p.now);
        check(!p.panel.open() && p.panel.waiting(), "never two at once: the new one takes its place");
    }
    {
        Play p(RunMoment::cheer);
        open_with_control(p);
        p.now -= 50; // (a test run's clock after a loaded state)
        p.panel.step(p.scene, p.now, false);
        check(!p.panel.open(), "a clock that went back");
    }
    {
        Play p(RunMoment::cheer);
        open_with_control(p);
        p.panel.reset();
        check(!p.panel.open() && !p.panel.waiting(), "the switch went off");
    }
}

void offers_come_first() {
    {
        Play p(RunMoment::cheer);
        p.busy = true;
        p.scene.cheer = true;
        p.run(4.5);
        check(!p.panel.open() && p.panel.waiting(), "a go-along offer stands: it waits");
        p.busy = false;
        p.run(0.1);
        check(p.panel.open(), "and comes after it");
        p.busy = true;
        p.run(0.1);
        check(!p.panel.open() && !p.panel.waiting(), "an offer while it stands: it makes room");
    }
    {
        Play p(RunMoment::cheer);
        p.busy = true;
        p.scene.cheer = true;
        p.run(5.5);
        p.busy = false;
        p.scene.control = true;
        p.run(3);
        check(!p.panel.open() && !p.panel.waiting(), "after five seconds only the menu has it");
    }
}

void fingers_and_buttons() {
    const HudFrame frame{{0, 0, 1280, 720}, {160, 0, 1120, 720}};
    Play p(RunMoment::cheer);
    check(!p.panel.box(frame) && !p.panel.tap(640, 60, HudBox{0, 0, 1280, 720}), "waiting: no box, no tap");
    p.scene.cheer = true;
    p.run(0.5);
    const auto box = p.panel.box(frame);
    check(box && near(box->left, 300.25f) && near(box->right, 979.75f) && near(box->top, 13.5f) && near(box->bottom, 160.5f),
          "four rows in a 16:9 window: the accepted picture's box");
    check(!p.panel.tap(640, 300, box) && p.panel.open(), "a click beside it");
    check(!p.panel.tap(640, 60, std::nullopt) && p.panel.open(), "no box, no tap");
    check(p.panel.tap(640, 60, box) && !p.panel.open(), "a click on it closes it");

    Play b(RunMoment::cheer);
    b.scene.cheer = true;
    b.run(0.5);
    b.panel.cancel();
    check(!b.panel.open(), "{B} while nobody has the control");
    Play c(RunMoment::cheer);
    open_with_control(c);
    c.panel.cancel();
    check(c.panel.open(), "with the control {B} is the game's");
}

void fades() {
    Play p(RunMoment::cheer);
    p.scene.control = true;
    p.run(1.1);
    const double opened = p.now;
    check(p.panel.open() && near(p.panel.alpha(opened), 0), "it fades in");
    check(near(p.panel.alpha(opened + kResultsFade), 1) && near(p.panel.alpha(opened + 3), 1), "stands");
    check(near(p.panel.alpha(opened + kResultsSeconds), 1) && near(p.panel.alpha(opened + kResultsSeconds + kResultsFade / 2), 0.5f) &&
              near(p.panel.alpha(opened + kResultsSeconds + kResultsFade), 0),
          "and fades out");
}

// ---- What stands where

// Every character as wide as 0.7 of the capitals, a translated text in capitals.
ResultsText fake_text(std::string_view text, bool translate) {
    ResultsText out;
    for (char c : text) out.text += char16_t(translate && c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    out.width = 0.7f * float(text.size());
    return out;
}
const ResultsLayout::Word* word(const ResultsLayout& l, std::u16string_view text) {
    const auto found = std::find_if(l.words.begin(), l.words.end(), [&](const auto& w) { return w.text == text; });
    return found == l.words.end() ? nullptr : &*found;
}
bool apart(const ResultsLayout& l) {
    const auto box = [](const ResultsLayout::Word& w) { return HudBox{w.left, w.foot - w.cap, w.right, w.foot}; };
    for (std::size_t i = 0; i < l.words.size(); ++i) {
        const auto a = box(l.words[i]);
        if (a.left < l.box.left || a.right > l.box.right || a.top < l.box.top || a.bottom > l.box.bottom) return false;
        for (std::size_t k = i + 1; k < l.words.size(); ++k)
            if (a.overlaps(box(l.words[k]))) return false;
    }
    return true;
}

void four_rows() {
    const ResultsPanelLook look;
    const auto l = results_layout(result_of(RunMoment::cheer), false, look, fake_text);
    check(near(l.box.width(), 453) && near(l.box.height(), 98) && near(l.box.top, 9) && near(l.box.left + l.box.right, 640), "98 high, centred");
    check(l.bars.size() == 4 && l.lines.size() == 4, "four colours, a line under the head and three between the rows");
    for (int i = 0; i < 4; ++i) check(l.bars[std::size_t(i)].slot == i, "the HUD's own order");
    const auto* place = word(l, u"HUMID CAVE");
    const auto* state = word(l, u"NORMAL");
    const auto *label = word(l, u"TIME"), *time = word(l, u"4:52.3");
    check(place && state && label && time, "place, difficulty and time, in the display language");
    check(l.tab_top > place->right && l.tab_foot > l.tab_top && state->left > l.tab_foot && label->left > state->right && time->left > label->right,
          "the title in its tab");
    check(word(l, u"DAMAGE") && word(l, u"DEFEATED") && word(l, u"BEST HIT") && word(l, u"Kim") && word(l, u"Rin"), "headings, names as they are");
    const auto *damage = word(l, u"4,812"), *defeated = word(l, u"38"), *hit = word(l, u"265");
    check(damage && defeated && hit, "the numbers");
    check(damage->ink == ResultsInk::gold && defeated->ink == ResultsInk::gold && hit->ink == ResultsInk::gold, "the best of each column in gold");
    check(std::count_if(l.words.begin(), l.words.end(), [](const auto& w) { return w.ink == ResultsInk::gold; }) == 3, "and nothing else");
    check(near(damage->right, word(l, u"3,697")->right) && near(damage->right, word(l, u"DAMAGE")->right), "a column ends in one line");
    check(near(l.box.right - hit->right, look.best_hit), "at the panel's right edge");
    check(near(word(l, u"Lee")->foot - word(l, u"Kim")->foot, 16), "16 for a row");
    check(apart(l), "nothing on anything else");
}

void one_row() {
    const ResultsPanelLook look;
    auto alone = result_of(RunMoment::after_message, 1);
    alone.dungeon = "dngq1";
    alone.title = "Barbarian Cave";
    alone.milliseconds = 309900;
    const auto l = results_layout(alone, true, look, fake_text);
    check(near(l.box.height(), 50) && l.lines.size() == 1, "one row: 50 high, only the head's line");
    check(near(l.box.left, 126.5f) && near(l.box.right, 546.5f), "right of the quest's clock, the right edge stays");
    check(word(l, u"TIME") && word(l, u"5:09"), "that clock counts whole seconds");
    check(std::none_of(l.words.begin(), l.words.end(), [](const auto& w) { return w.ink == ResultsInk::gold; }), "alone: nothing in gold");
    const auto centred = results_layout(alone, false, look, fake_text);
    check(near(word(l, u"4,812")->right, word(centred, u"4,812")->right), "the columns stay where they are");
    check(apart(l), "nothing on anything else");
}

void rows_without_numbers() {
    const ResultsPanelLook look;
    auto joined = result_of(RunMoment::cheer, 3);
    joined.start = RunStart::since_joined;
    joined.rows[0].own = false;
    joined.rows[0].counted = joined.rows[1].counted = false;
    joined.rows[2].own = true;
    auto l = results_layout(joined, false, look, fake_text);
    check(word(l, u"SINCE YOU JOINED") && !word(l, u"NORMAL"), "since when, in the difficulty's place");
    check(std::count_if(l.words.begin(), l.words.end(), [](const auto& w) { return w.text == u"-"; }) == 6, "a dash for what this machine cannot know");
    check(word(l, u"Kim") && word(l, u"Lee") && word(l, u"3,940"), "nobody is left out");
    check(std::none_of(l.words.begin(), l.words.end(), [](const auto& w) { return w.ink == ResultsInk::gold; }), "no half comparison");
    check(!results_note_text(joined).empty() && near(l.box.height(), 34 + 3 * 16 + 10), "a line says why");
    check(apart(l), "nothing on anything else");

    auto split = result_of(RunMoment::cheer);
    split.rows[3].counted = false;
    l = results_layout(split, false, look, fake_text);
    check(results_note_text(split).empty() && near(l.box.height(), 98), "a split group: the dash alone");
    check(word(l, u"NORMAL") && results_state_text(split) == "Normal", "its own run is whole");
    // Told by the others' games: the whole run's table, and who came later says so behind the name.
    auto told = joined;
    told.start = RunStart::from_start;
    for (auto& row : told.rows) row.counted = true;
    told.rows[2].late = true;
    l = results_layout(told, false, look, fake_text);
    check(word(l, u"JOINED LATER") && word(l, u"NORMAL") && near(word(l, u"JOINED LATER")->foot, word(l, u"Sam")->foot), "behind the name, in its line");
    check(results_note_text(told).empty() && near(l.box.height(), 34 + 3 * 16) && apart(l), "nothing on anything else");
    told.rows[2].name = "Maximilian the Great and more";
    check(!word(results_layout(told, false, look, fake_text), u"JOINED LATER"), "a name that fills the line keeps it");
    joined.rows.resize(1);
    joined.rows[0].counted = true;
    check(results_note_text(joined).empty(), "alone there is nothing to explain");
    joined.start = RunStart::not_from_start;
    check(results_state_text(joined) == "Not from the start", "an old visit");
}

void new_best_time() {
    const ResultsPanelLook look;
    auto best = result_of(RunMoment::cheer);
    best.new_best = 292300;
    best.best_before = 304700;
    auto l = results_layout(best, false, look, fake_text);
    const auto *line = word(l, u"NEW BEST TIME"), *gain = word(l, u"-0:12.4"), *time = word(l, u"4:52.3");
    check(line && gain && time && line->ink == ResultsInk::gold && gain->ink == ResultsInk::gold && time->ink == ResultsInk::gold, "said in gold, and how much faster");
    check(near(l.box.height(), 98 + 14) && line->foot > word(l, u"Rin")->foot && gain->left > line->right && apart(l), "a line below the rows");
    best.best_before = 0;
    best.rows.resize(1);
    l = results_layout(best, true, look, fake_text);
    check(word(l, u"NEW BEST TIME") && results_gain_text(best).empty() && near(l.box.height(), 50 + 14) && apart(l), "the first one: nothing to compare");
    best.dungeon = "dngq1";
    best.new_best = 297000;
    best.best_before = 309000;
    check(results_gain_text(best) == "-0:12", "the quest's clock counts whole seconds");
    best.new_best = 0;
    check(results_gain_text(best).empty() && near(results_layout(best, false, look, fake_text).box.height(), 50), "no new best time, no line");
}

// More of the same result while the panel waits or stands.
void refreshed() {
    Play p(RunMoment::cheer);
    p.scene.control = p.scene.cheer = true;
    auto more = result_of(RunMoment::cheer);
    more.new_best = 292300;
    p.run(0.1);
    check(p.panel.open(), "it stands");
    const auto box = [&] { return p.panel.box({{0, 0, 640, 480}, {0, 0, 640, 480}}).value_or(HudBox{}); };
    const float high = box().height();
    p.run(3);
    p.panel.refresh(more);
    check(p.panel.open() && near(box().height(), high + 14), "it shows more and stands on");
    p.run(4);
    check(!p.panel.open(), "but no longer");
    p.panel.refresh(more);
    check(!p.panel.open() && !p.panel.waiting(), "a closed one stays closed");
    Play other(RunMoment::cheer);
    more.serial = 2;
    other.scene.control = other.scene.cheer = true;
    other.run(0.1);
    other.panel.refresh(more);
    check(near(box().height(), 0) && near(other.panel.box({{0, 0, 640, 480}, {0, 0, 640, 480}})->height(), high), "another result's changes nothing");
}

void widest() {
    const ResultsPanelLook look;
    auto wide = result_of(RunMoment::cheer);
    wide.title = "Main Lobby: Central Area and more";
    wide.start = RunStart::not_from_start;
    wide.milliseconds = 3600000 * 3 + 7;
    for (auto& row : wide.rows) {
        row.name = "WWWWWWWWWWWWWWWWWWWW";
        row.damage = 88888888;
        row.defeated = 88888888;
        row.best_hit = 88888888;
    }
    for (const bool clock : {false, true}) {
        const auto l = results_layout(wide, clock, look, fake_text);
        check(apart(l), "the longest words are squeezed, nothing leaves the panel");
        const auto* number = word(l, u"88,888,888");
        check(number && near(number->x_scale, 1), "eight digits fit as they are");
        check(std::count_if(l.words.begin(), l.words.end(), [](const auto& w) { return w.ink == ResultsInk::gold; }) == 12, "equal ones are all the best");
    }
}

void notices() {
    const std::optional<HudBox> panel = HudBox{300, 13.5f, 980, 160};
    const HudBox narrow{1000, 12, 1268, 60}, wide{888, 12, 1268, 60};
    check(near(clear_of_results(narrow, panel, 6), 12), "a notice beside the panel stays");
    check(near(clear_of_results(wide, panel, 6), 166), "one that would stand on it goes below");
    check(near(clear_of_results(wide, std::nullopt, 6), 12), "without a panel none moves");
    check(near(clear_of_results({888, 166, 1268, 210}, panel, 6), 166), "below is below");
    // The ping box in the upper left of a 960 x 720 window: below the quest's
    // column, and below the panel of three players or more (net_indicator_top_y).
    const auto ping = [](float bottom) {
        const float top = net_indicator_top_y(960, 720, 12, 212, 12);
        return clear_of_results({12, top, 224, top + 28}, HudBox{140, 13.5f, 820, bottom}, 6);
    };
    check(near(ping(160.5f), 166.5f) && near(ping(136.5f), 144), "the ping box keeps off the players' names");
}

// What the other overlays and the lists make of a result.
void part_and_line() {
    HudResults panel;
    check(!results_part(panel), "a closed panel takes no room");
    const auto result = result_of(RunMoment::cheer);
    panel.offer(result, 0);
    for (double now = 0; now < 5 && !panel.open(); now += 0.05) panel.step({Place::field, true, true}, now, false);
    const auto part = results_part(panel);
    check(part && near(part->left, 93.5f) && near(part->top, 9) && near(part->right, 546.5f) && near(part->bottom, 107), "the panel in the original's pixels");
    const auto whole = results_line_text(result);
    const auto line = [&](std::size_t most) { return results_line_text(result, [most](const std::string& text) { return text.size() <= most; }); };
    check(line(whole.size()) == whole, "a line with room is whole");
    for (std::size_t most = 3; most < whole.size(); ++most)
        check(line(most).size() == most && line(most).ends_with("...") && whole.starts_with(line(most).substr(0, most - 3)), "one without is cut");
    check(line(0).empty() && line(2).empty(), "no room, no text");
}

// ---- Its place in the draw list

void insert_places() {
    using dw4::engine::DrawItem;
    dw4::engine::Node a, b;
    const auto item = [](const dw4::engine::Node* node, unsigned order) {
        DrawItem out;
        out.node = node;
        out.order = order;
        return out;
    };
    const std::vector<DrawItem> in{item(&a, 1), item(&b, 2), item(&b, 3)};
    std::vector<DrawItem> out;
    std::vector<HudInsert> inserts{{&a, item(nullptr, 10)}, {nullptr, item(nullptr, 11), 2}, {nullptr, item(nullptr, 12), 2}, {nullptr, item(nullptr, 13), 3},
                                   {nullptr, item(nullptr, 14), 4}, {nullptr, item(nullptr, 15)}};
    check(insert_after_anchors(in, inserts, out) == 4, "by a node, before an item, at the end; none beyond the list and none without a place");
    std::vector<unsigned> order;
    for (const auto& i : out) order.push_back(i.order);
    check(order == std::vector<unsigned>{1, 10, 2, 11, 12, 3, 13}, "each where it was asked for, in their order");
}

} // namespace

int main() {
    try {
        HudResults none;
        const HudFrame frame{{0, 0, 1280, 720}, {160, 0, 1120, 720}};
        none.step({Place::field, true}, 1, false);
        none.cancel();
        none.new_stage();
        check(!none.open() && !none.waiting() && !none.box(frame), "no result, no panel");
        dungeon_boss();
        without_a_cheer();
        control_never_gone();
        quest_boss();
        way_out();
        what_closes_it();
        offers_come_first();
        fingers_and_buttons();
        fades();
        new_best_time();
        refreshed();
        four_rows();
        one_row();
        rows_without_numbers();
        widest();
        notices();
        part_and_line();
        insert_places();
        std::cout << "hud_results: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "hud_results: after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
