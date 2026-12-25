// The charge bar (0.3.2, src/game/hud_charge_bar.hpp): the rule from the
// player's sequence, wait and action timer, the bar's rectangles beside the
// portrait ring, and what it leaves alone. No game data; the held attack in
// a real stage is comfort_observe_tests'.
#include "comfort_rig.hpp"
#include "hud_charge_bar.hpp"

#include <map>
#include <set>
#include <string>
#include <vector>

using namespace comfort;
using namespace dw4::game;
using Phase = ChargeState::Phase;

namespace {

bool near(double a, double b, double e = 1e-4) { return std::fabs(a - b) <= e; }

void rule() {
    // One stage of 60 frames, the timer in any unit.
    for (const double unit : {1.0, 1e9 / 60}) {
        const auto at = [&](double frame) { return charge_state("SQ_ATCK1", "Atck02", true, frame * unit, 60 * unit); };
        check(at(0).phase == Phase::charging && at(0).share == 0, "frame 0: charging, empty");
        check(at(30).phase == Phase::charging && near(at(30).share, 0.5), "frame 30: half");
        check(at(60).phase == Phase::charging && near(at(60).share, 1), "frame 60: the whole bar, not yet the full charge");
        check(at(75).phase == Phase::charging && at(75).share == 1, "past the end: no more than the whole");
        check(at(-0.4).phase == Phase::charging && at(-0.4).share == 0, "a picture behind the first step: empty, never negative");
    }
    check(charge_state("SQ_ATCK1", "Atck03", false, 0, 0).phase == Phase::full && charge_state("SQ_ATCK1", "Atck03", true, 5, 60).share == 1,
          "Atck03: full, whatever the old timer says");
    check(charge_state("SQ_ATCK1", "Atck02", true, 10, 0).phase == Phase::none, "a timer without an end: nothing to show");
    check(charge_state("SQ_ATCK1", "Atck02", false, 10, 60).phase == Phase::none, "the timer an ended wait left in the map");
    check(charge_state("SQ_ATCK1", "Atck01", true, 10, 60).phase == Phase::none && charge_state("SQ_ATCK1", "", true, 10, 60).phase == Phase::none,
          "the first swing and no wait at all");
    // The wait's name stays behind when the sequence changes.
    for (const char* sequence : {"SQ_WAIT", "SQ_WALK", "SQ_ATCK2", "SQ_DAMAGE", "SQ_JUMP", "SQ_DIE", ""})
        for (const char* wait : {"Atck02", "Atck03"})
            check(charge_state(sequence, wait, true, 30, 60).phase == Phase::none, std::string("not in ") + sequence + " with " + wait + " left over");
}

float area(const PanelBox& box) { return std::max(0.0f, box.right - box.left) * std::max(0.0f, box.top - box.bottom); }
float common(const PanelBox& a, const PanelBox& c) {
    const PanelBox both{std::max(a.left, c.left), std::max(a.bottom, c.bottom), std::min(a.right, c.right), std::min(a.top, c.top)};
    return both.right > both.left && both.top > both.bottom ? area(both) : 0;
}

void bar() {
    const ChargeBarLook look;
    check(look.left >= 37 && look.bottom - look.frame >= -8 && look.right <= 104 && look.top <= 30, "in the free place between the ring and the HP digits");
    for (const auto& part : charge_bar_parts({}, false)) check(part.empty(), "no charge: nothing to draw");
    float last = -1;
    for (const float share : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        const auto parts = charge_bar_parts({Phase::charging, share}, false, look);
        float whole = 0, covered = 0;
        PanelBox all{1e9f, 1e9f, -1e9f, -1e9f};
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (parts[i].empty()) continue;
            whole += area(parts[i].box);
            all = {std::min(all.left, parts[i].box.left), std::min(all.bottom, parts[i].box.bottom), std::max(all.right, parts[i].box.right), std::max(all.top, parts[i].box.top)};
            for (std::size_t j = 0; j < i; ++j)
                if (!parts[j].empty()) covered += common(parts[i].box, parts[j].box);
        }
        check(near(covered, 0), "no part covers another (a fading panel would show it)");
        check(near(all.left, look.left) && near(all.right, look.right) && near(all.top, look.top) && near(all.bottom, look.bottom) && near(whole, area(all), 1e-2),
              "the parts fill the bar's box and nothing beside it");
        const float fill = parts[4].empty() ? 0 : parts[4].box.right - parts[4].box.left, inner = look.right - look.left - 2 * look.frame;
        check(near(fill, inner * share, 1e-3), "the charged part is " + std::to_string(share) + " of the inside");
        check(fill > last, "and grows");
        last = fill;
    }
    const auto full = charge_bar_parts({Phase::full, 1}, false, look), flash = charge_bar_parts({Phase::full, 1}, true, look);
    const auto same = [](const dw4::engine::Vec4f& a, const dw4::engine::Vec4f& c) { return a.x == c.x && a.y == c.y && a.z == c.z && a.w == c.w; };
    check(same(full[4].colour, look.full) && !same(look.full, look.fill) && full[5].empty(), "the full charge has a colour of its own");
    PanelBox grown{1e9f, 1e9f, -1e9f, -1e9f};
    for (const auto& part : flash)
        if (!part.empty())
            grown = {std::min(grown.left, part.box.left), std::min(grown.bottom, part.box.bottom), std::max(grown.right, part.box.right), std::max(grown.top, part.box.top)};
    check(grown.left < look.left && grown.right > look.right && grown.left >= 37 && grown.bottom >= -8.001f, "the flash: a wider frame, still in the free place");
    check(near(flash[4].box.left, full[4].box.left) && near(flash[4].box.top, full[4].box.top), "the bar itself keeps its place");
}

void nothing_without_a_game() {
    const dw4::engine::Engine engine{dw4::MountedResources{}};
    check(player_charge(engine, 0).phase == Phase::none && player_charge(engine, -1).phase == Phase::none && player_charge(engine, 4).phase == Phase::none,
          "no player, no charge");
    std::vector<dw4::engine::DrawItem> items;
    std::vector<HudInsert> inserts;
    const LocalSlots slots;
    ChargeBarHud hud;
    hud.collect({engine, items, slots, 1.0, 0.0}, inserts);
    check(inserts.empty(), "no panel, no bar");
}

} // namespace

int main() {
    rule();
    bar();
    nothing_without_a_game();
    return finish("comfort_charge");
}
