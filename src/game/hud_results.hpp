#pragma once

// The results after a boss or a dungeon (run_tracker.hpp) on the game screen:
// a panel at the top where the boss's HP bar was, in the look of the game's
// own list windows, with a row for each member and the best number of each
// column in gold. The game runs on below it and never waits for it.
//
// Presentation only (hud_insert.hpp): the engine is read, the items go into
// the copy of the picture's list, so the original's windows and fades cover
// it. The same table without the engine is F1 > Achievements > Results.
//
// Three parts, so that each is tested alone: when it stands (ResultsScene and
// HudResults::step), what stands where (results_layout), and its two meshes.
#include "game_font.hpp"
#include "hud_insert.hpp"
#include "hud_zones.hpp"
#include "local_slots.hpp"
#include "map_markers.hpp"
#include "run_tracker.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game {

inline constexpr double kResultsSeconds = 6.0;     // on after the control is back
inline constexpr double kResultsWaitSeconds = 5.0; // for a go-along offer or a staff message, then only F1 has it
inline constexpr double kResultsFade = 0.25;       // in, and out after kResultsSeconds
// A control that never went away counts as back this long after the result.
inline constexpr double kResultsControlSeconds = 1.0;
// In the lobby the control and the closed windows have to last this long: a
// scene of the lobby may take the control right after its first steps.
inline constexpr double kResultsLobbySeconds = 0.5;
// The longest it stands while nobody gets the control (an end without one).
inline constexpr double kResultsSceneSeconds = 20.0;

// ---- When it stands

// What one picture tells about the moment (results_scene reads the engine).
struct ResultsScene {
    enum class Place : std::uint8_t {
        none, // a load, a menu stage, the title, a movie: nothing is drawn
        field,
        lobby,
    };
    Place place = Place::none;
    bool control = false;  // every player of this machine who is not defeated can move
    bool cheer = false;    // a figure cheers (SQ_ENJOY)
    bool window = false;   // the START menu, a shop, a talk window
    bool boss_bar = false; // a boss's HP bar stands
    bool clock = false;    // the quest stages' timer stands, upper left
};
ResultsScene results_scene(const engine::Engine& engine, const LocalSlots& slots);

// ---- What stands where

// In pixels of the original 640 x 480 picture, from its upper left corner.
struct ResultsPanelLook {
    float width = 453, top = 9;
    float head = 34, row = 16;   // its height: the head, a row for each member
    float note = 10;             // and the note's line below them
    float record = 14;           // or a new best time's
    float beside_clock = 126.5f; // the left edge when the quest clock stands (the right one stays)
    float edge = 1.4f, radius = 5.5f;
    // From the panel's left edge.
    float text_left = 7.6f, bar_left = 7.8f, bar_width = 4.2f, name_left = 17.6f;
    float tab_top = 9.0f, tab_foot = 17.8f, state_gap = 9.3f; // behind the title
    // The columns' right edges, from the panel's right edge.
    float damage = 187.4f, defeated = 100.7f, best_hit = 10.5f, time = 9.0f;
    float column_room = 80; // the widest number or heading of a column
    // Feet of the lines, from the panel's top.
    float head_foot = 13.0f, line = 16.7f, column_foot = 27.7f, row_foot = 41.4f, row_line = 45.0f, bar_top = 32.3f, bar_height = 10.9f;
    float note_foot = 13.0f, record_foot = 15.3f; // under the last row's foot
    // The capitals' heights.
    float cap_title = 8.9f, cap_state = 7.1f, cap_column = 6.7f, cap_row = 8.7f, cap_note = 6.4f, cap_record = 8.0f;
};

// A line as the panel prints it: in the display language and without
// characters the game's font lacks. `width` is its ink at a capital height of
// 1, x_scale included.
struct ResultsText {
    std::u16string text;
    float x_scale = 1, width = 0;
};
// `translate`: a text of the port or of the game's tables; false: a name or a number.
using ResultsTextOf = std::function<ResultsText(std::string_view text, bool translate)>;

enum class ResultsInk : std::uint8_t { plain, pale, gold };

struct ResultsLayout {
    struct Word {
        std::u16string text;
        float left = 0, right = 0, foot = 0, cap = 0, x_scale = 1;
        ResultsInk ink = ResultsInk::plain;
    };
    struct Bar {
        HudBox box;
        int slot = 0;
    };
    HudBox box;                      // the panel, y down
    float tab_top = 0, tab_foot = 0; // the title's tab: its slanted right edge
    std::vector<HudBox> lines;       // under the head (the first), then between the rows
    std::vector<Bar> bars;           // the members' colours
    std::vector<Word> words;
};
ResultsLayout results_layout(const RunResult& result, bool clock, const ResultsPanelLook& look, const ResultsTextOf& text_of);

// "4:52.3"; the first side quest's own clock counts whole seconds: "5:09".
std::string results_time_text(const RunResult& result);
std::string results_time_text(std::string_view dungeon, std::int64_t milliseconds);
// The words behind the place: the difficulty, or run_start_text in its place.
std::string results_state_text(const RunResult& result);
// The line under the rows of a member who joined later, "" for none.
std::string_view results_note_text(const RunResult& result);
// Behind "New best time" under the rows: how much it is faster ("-0:12.4"),
// "" for the first one.
std::string results_gain_text(const RunResult& result);
// For both menus: "Normal - Kim, Lee", "Normal - alone"; why there are rows
// without numbers ("" for none); and the page before the first result.
std::string results_line_text(const RunResult& result);
// The same cut to what `fits` lets through ("Normal - Kim, Maxi..."), for a
// line that holds the time as well.
std::string results_line_text(const RunResult& result, const std::function<bool(const std::string&)>& fits);
std::string_view results_dash_text(const RunResult& result);
// Behind the name of a member who came later than the run (joined_later).
inline constexpr const char* kResultsJoinedLater = "joined later";
inline constexpr const char* kNoResults = "No results yet. They come after a dungeon's boss and stay here until the program closes.";
// A member's colour, as the HUD's own order has it (R, G, B; 0..1).
std::array<float, 3> results_slot_colour(int slot);
// The top edge a window at the upper right gets, so that it does not stand on
// the panel: its own while their boxes keep apart, else below the panel.
float clear_of_results(const HudBox& window, const std::optional<HudBox>& results, float gap);

// The results both menus list: the tracker's, or in a development build with
// DW4_RESULTS_PREVIEW=NAME invented ones (for pictures; docs/DEVELOPMENT.md).
const std::deque<RunResult>& results_shown(const RunTracker* tracker);
const RunResult* result_shown(const RunTracker* tracker, std::uint32_t serial);

class HudResults {
public:
    // A run ended. It replaces what still waits or stands.
    void offer(const RunResult& result, double now);
    // The same result (its serial) with more in it, as another member's
    // totals: what waits or stands shows it, and stands no longer for it.
    void refresh(const RunResult& result);
    // Once a picture, before collect: whether it opens, stays or goes, by the
    // result's moment (RunMoment). `busy`: a go-along offer or a staff
    // message stands, which come first.
    void update(const engine::Engine& engine, const LocalSlots& slots, double now, bool busy);
    void step(const ResultsScene& scene, double now, bool busy); // (update, without the engine)
    void collect(const HudContext& hud, std::vector<HudInsert>& inserts);
    bool open() const { return open_; }
    bool waiting() const { return result_ && !open_; }
    float alpha(double now) const;
    // Its box while it is open (hud_zones.hpp, zone results).
    std::optional<HudBox> box(const HudFrame& frame) const;
    // A click or a tap at x, y, with the panel's box in the same units; true:
    // it was on the panel and closes it.
    bool tap(float x, float y, const std::optional<HudBox>& box);
    // {B} went down on this machine: closes it while nobody has the control.
    void cancel();
    // A new stage: an open one closes for good, one for the lobby
    // (RunMoment::lobby) goes on waiting.
    void new_stage();
    // At once and for good (the switch went off).
    void reset();

private:
    void drop();
    void wait(const ResultsScene& scene, double now, bool busy);
    void stay(const ResultsScene& scene, double now, bool busy);
    void build(const engine::Engine& engine, const engine::FontImage& font);

    ResultsPanelLook look_;
    std::optional<RunResult> result_; // waits or stands
    bool open_ = false;
    double last_ = 0; // the last step's time
    // Waiting.
    double offered_ = 0;
    double ready_ = -1;        // since when it could open (-1: it cannot)
    double held_ = -1;         // since when an offer or a staff message is in its way
    bool control_off_ = false; // the control was away since the result came
    bool moved_ = false;       // a new stage came since
    // Standing.
    double opened_ = 0, control_since_ = -1;
    bool control_ = false, bar_gone_ = false, clock_ = false;
    // The two meshes (the renderer keys them by address and serial, so each
    // uploads once), and the HUD's own placement they take.
    std::unique_ptr<engine::GeometryData> shapes_, texts_;
    const engine::FontImage* font_ = nullptr;
    const engine::Attribute* binding_ = nullptr;
    std::optional<engine::DrawItem> anchor_;
    bool previewed_ = false; // DW4_RESULTS_PREVIEW: offered since the control came
};

// The open panel's part of the original's 640 x 480 picture (the minimap makes room for it).
std::optional<HudPart> results_part(const HudResults& results);

} // namespace dw4::game
