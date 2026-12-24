#pragma once

// The results after a boss or a dungeon (run_tracker.hpp) on the game screen:
// a panel at the top where the boss's HP bar was, in the look of the game's
// own list windows, with a row for each member and the best number of each
// column in gold. The game runs on below it and never waits for it.
//
// Presentation only (hud_insert.hpp): the engine is read, the items go into
// the copy of the picture's list, so the original's windows and fades cover
// it. The same table without the engine is F1 > Achievements > Results.
#include "game_font.hpp"
#include "hud_insert.hpp"
#include "hud_zones.hpp"
#include "local_slots.hpp"
#include "run_tracker.hpp"

#include <optional>
#include <string>
#include <vector>

namespace dw4::game {

inline constexpr double kResultsSeconds = 6.0;     // on after the control is back
inline constexpr double kResultsWaitSeconds = 5.0; // for a go-along offer or a staff message, then only F1 has it

// In pixels of the original 640 x 480 picture, from its upper left corner.
struct ResultsPanelLook {
    float width = 453, top = 9;
    float height_one = 50, height_four = 98; // with one row, with four
    float beside_clock = 0;                  // the left edge when the first side quest's clock stands (0: centred)
};

class HudResults {
public:
    // A run ended. It replaces what still waits or stands.
    void offer(const RunResult& result, double now);
    // Once a picture, before collect: whether it opens, stays or goes, by the
    // result's moment (RunMoment). `busy`: a go-along offer or a staff
    // message stands, which come first.
    void update(const engine::Engine& engine, const LocalSlots& slots, double now, bool busy);
    void collect(const HudContext& hud, std::vector<HudInsert>& inserts);
    bool open() const { return open_; }
    // Its box while it is open (hud_zones.hpp, zone results).
    std::optional<HudBox> box(const HudFrame& frame) const;
    // A click or a tap (ImGui units); true: it was on the panel and closes it.
    bool tap(float x, float y, const HudFrame& frame);
    // {B} went down on an own pad: closes it while nobody has the control.
    void cancel(const engine::Engine& engine);
    // A new stage: an open one closes for good, one for the lobby
    // (RunMoment::lobby) goes on waiting.
    void new_stage();
    // At once and for good (the switch went off).
    void reset();

private:
    std::optional<RunResult> result_; // waits or stands
    bool open_ = false;
    ResultsPanelLook look_;
};

} // namespace dw4::game
