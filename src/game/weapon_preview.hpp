#pragma once

// The 3D weapon preview: beside every list with weapons (the shops, START, the
// bank, the Appraiser) stands a window in the style of the game's own, in it
// the 3D model of the weapon in the row under the cursor, turning slowly, and
// below it its name in the row's colour. The name is there at once, also for a
// weapon whose model is still loading, missing or damaged.
//
// Which weapon that is the engine's open window says itself, anew for every
// picture (SubWindowManager::weapon_row, managers.hpp). Between two pictures
// only a copy of the last settled answer stays, nothing of the engine's.
//
// Presentation only, like the ghost figures (ghost_figures.hpp): the weapon
// packages (_common/w_*.igb, the ones the engine loads for a player's weapon)
// are read and parsed on a worker thread from a copy of the resources, their
// nodes live in this class's own scene caches, and the draw items go into a
// copy of the presented frame's list. The simulation is only read; nothing
// enters a snapshot, a fingerprint or a replay.
//
// The frame is the picture's own: the window's title box stretched to the
// panel (its corners keep their size). The name is laid out here in the lists'
// font and size.
#include "weapon_preview_look.hpp"

#include "dw4/engine/actor.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/scene_graph.hpp"
#include "dw4/resources.hpp"

#include <array>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace dw4::game {

// The 2D layers' units: x -320..320 and y -240..240 are the 4:3 picture, y up.
struct PanelRect {
    float left{}, bottom{}, right{}, top{};
    float width() const { return right - left; }
    float height() const { return top - bottom; }
    bool operator==(const PanelRect&) const = default;
};
// Where the panel stands: the free field beside the open window's frames.
// `half_width` is half the visible picture in those units: 320 in 4:3, more in
// widescreen (426.7 at 16:9). Only the place beside the shops' prices depends
// on it; the others are free in 4:3 already and look the same everywhere.
using PanelPlace = engine::SubWindowManager::WeaponRow::Place;
PanelRect weapon_panel(float half_width, PanelPlace place);
// The panel's parts: what its frame line leaves, the model's room and the
// name's lines below it. The model's own viewport reaches almost `pad` past
// the room, so a turn that fills the room is never cut. The lines are fixed by
// the panel's width, so the model keeps its size from row to row: one, two in
// a panel under 150 wide, none under 90 (the shops in 4:3: there the name
// stands in full size right beside it, and most would have to shrink).
struct PanelAreas {
    PanelRect inside, room, name;
    float pad{};
    int name_lines{};
};
PanelAreas panel_areas(const PanelRect& panel);

// `window` (a game window's mesh in the units above) with its corners kept
// and its middle stretched to `to`.
engine::GeometryData stretch_window(const engine::GeometryData& window, const PanelRect& to);

// A text line's quads (four corners each, in the units above) as at most
// `max_lines` centred lines in `area`, broken at its spaces (`is_space` per
// quad). It shrinks to the area's width when it has to, never grows.
engine::GeometryData wrap_line(const engine::GeometryData& line, const std::vector<bool>& is_space, const PanelRect& area, float line_height,
                               int max_lines);

// A turning body: its largest distance from its own upright axis and half its
// height; the circles that reach furthest in its turn (radius, height above
// its middle; none: a cylinder's two), which alone decide what the turn covers
// on the screen; and its largest distance slice by slice from its foot to its
// top, for two bodies that pass each other (all 0: taken from the circles).
struct TurningBody {
    float radius{}, half_height{};
    std::array<float, 16> slices{};
    std::vector<std::array<float, 2>> rim{};
    float radius_at(float height) const; // -half_height..half_height
};
// Where one or two bodies stand in a room so that no turn leaves it or meets
// the other one: a pair side by side, one a step higher (two hammers' heads
// pass each other's handles) or one above the other, whatever shows them
// larger. `at` are their middles in model units around the camera's middle,
// `scale` room units per model unit, `lean` the tilt of a single slender one
// (radians, only when it `may_lean`), `distance` the camera's (model units),
// `shift` what puts the picture of the whole turn into the room's middle and
// `width` x `height` that picture's size (room units).
struct PreviewLayout {
    float scale{}, lean{}, distance{};
    std::array<engine::Vec3f, 2> at{};
    float shift_x{}, shift_y{}, width{}, height{};
};
PreviewLayout layout_bodies(const std::vector<TurningBody>& bodies, float room_width, float room_height, bool may_lean = true);

// The preview's window camera looks down on the model by this angle.
inline constexpr float kPreviewPitch = 0.16f;
inline constexpr float kPreviewTurn = 0.85f; // radians per second

class WeaponPreview {
public:
    // Weapon packages kept while a window is open: the row's own, the at most
    // 36 records around it (WeaponRow::around) and a form always fit, so
    // nothing is dropped and loaded again in a circle. (All 74 packages of the
    // disc are 1.8 MB.)
    static constexpr std::size_t kMaxWeapons = 40;
    static constexpr double kOpenSeconds = 0.12;
    // Two pictures: the game's own frames are gone after one or two.
    static constexpr double kCloseSeconds = 0.033;
    // How many pictures a new model waits for the scan of its textures while
    // a texture pack streams.
    static constexpr int kTextureWait = 3;

    WeaponPreview();
    ~WeaponPreview();
    WeaponPreview(const WeaponPreview&) = delete;
    WeaponPreview& operator=(const WeaponPreview&) = delete;

    // The frame's list with the panel in, `in` itself when no list with a
    // weapon is open. `seconds`: the picture's own game time; it may stand
    // still (F1), and another `look` acts all the same. Nothing in it
    // ends the game: a package that cannot be built or drawn is marked and
    // not tried again, its row shows the frame with the name.
    const std::vector<engine::DrawItem>& add(const engine::Engine& engine, const std::vector<engine::DrawItem>& in, double seconds,
                                             float half_width, WeaponLook look);
    // Documents let go since the last call: the renderer forgets their
    // textures (it knows them by address) before it draws again.
    std::vector<const void*> take_released();
    // The documents whose textures a texture pack may replace (the host hands
    // them to the renderer with the stage's).
    std::vector<std::shared_ptr<const IgbDocument>> documents() const;
    // Whether the textures of a document still wait for that scan; none: no
    // texture pack, nothing to wait for.
    std::function<bool(const IgbDocument*)> textures_wait;

    // The model the last picture showed ("" none; tests, traces).
    const std::string& shown() const { return shown_; }
    std::size_t kept() const { return packages_.size(); }
    // The panel stands in the last picture, opening and closing included.
    bool open() const { return open_ > 0; }
    // Packages the worker has read since this preview was made.
    std::size_t loads() const;
    // Tries at packages that could not be read, built or drawn since the
    // window opened: one for each.
    std::size_t failures() const { return failures_; }
    // Packages built and idle motions measured so far: at most one a picture.
    std::size_t built() const { return built_; }

private:
    struct Loaded;   // the worker's result
    struct Package;  // a loaded weapon or form with its nodes
    struct Body;     // the parts of a weapon at one hand
    struct Standing; // a body turned upright, with the room its turn takes
    struct Shown;    // how a weapon stands in one room
    struct Idle;     // a form's idle motion, measured over its whole length
    struct Loader;
    // What of the last settled answer stays between two pictures.
    struct Kept {
        int player{};
        std::optional<engine::ItemDevice> weapon; // by value; none: the empty frame
    };
    // The weapon table of this stage, one pass per column and stage.
    struct Table {
        std::string stage;
        std::uint64_t serial{};
        std::vector<std::string> models;   // MODEL by record
        std::vector<std::u16string> names; // NAME by record, the disc's own text
    };
    using Row = engine::SubWindowManager::WeaponRow;
    const std::vector<engine::DrawItem>& add_panel(const engine::Engine& engine, const std::vector<engine::DrawItem>& in, double seconds,
                                                   float half_width, WeaponLook look);
    void follow(const std::optional<Row>& row);
    void read_table(const engine::Engine& engine);
    const std::string& model_of(int record) const;
    void take_loaded(const engine::Engine& engine);
    void load_ahead(const engine::Engine& engine, const Row& row, WeaponLook look);
    // The kept weapon's name as a draw item; false: no lines for it, no font.
    bool caption(const engine::Engine& engine, const engine::DrawItem& style, const PanelAreas& areas, engine::DrawItem& out);
    // Null while it loads or waits for its turn (one is built per picture).
    Package* package(const std::string& name);
    static void build_form(Package& p);
    static void build_weapon(Package& p);
    const Idle* idle(Package& form, const std::string& label);
    void drop(const std::string& name);
    void drop_all();
    // The row's model for this picture; none while something loads or when a
    // package is damaged (it is marked, whatever it threw).
    void model_items(const engine::Engine& engine, WeaponLook look, const std::string& name, const PanelAreas& areas, double seconds,
                     std::vector<engine::DrawItem>& out);
    static Shown stand_in(const std::vector<Body>& bodies, float width, float height);
    // Whether a new model still waits for the scan of its textures.
    bool textures_missing(Package& p) const;
    void alone_items(Package& weapon, const PanelAreas& areas, double turn_seconds, double seconds, std::vector<engine::DrawItem>& out) const;
    // False: the form cannot hold it (or `waiting` for the form). The Digimon
    // turns about the middle of the room it and the weapon take.
    bool held_items(const engine::Engine& engine, const engine::ItemDevice& device, int player, Package& weapon, const PanelAreas& areas,
                    double turn_seconds, double seconds, std::vector<engine::DrawItem>& out, bool& waiting);
    void place(std::vector<engine::DrawItem>& items, const PanelAreas& areas, const PreviewLayout& layout) const;
    void trace(const engine::Engine& engine, const char* what, double milliseconds);

    std::unique_ptr<Loader> loader_;
    std::map<std::string, std::unique_ptr<Package>, std::less<>> packages_;
    std::uint64_t pass_{};
    const char* worked_{}; // what this picture has built or measured: one thing, null nothing
    std::string at_work_; // the package whose nodes are in use (what a failure names)
    std::size_t failures_{}, built_{};
    bool broken_{};       // something else failed: no panel until the window closes
    bool in_use_{};       // the panel has stood since the window opened: its packages may be there
    std::vector<const void*> released_;
    std::vector<engine::DrawItem> list_;
    std::array<engine::Attribute, 3> lights_;

    Table table_;
    std::optional<Kept> kept_;
    PanelPlace place_{};
    double last_seconds_{}, open_{};
    std::optional<WeaponLook> look_; // the last picture's, none before the first
    std::string shown_, turning_;
    double turn_start_{};
    // The panel's own geometry, kept until what it was made from changes.
    std::unique_ptr<engine::GeometryData> window_, mask_;
    std::array<float, 5> window_key_{}, mask_key_{};
    struct Name {
        int record = -1;
        const engine::FontImage* font{};
        const engine::Attribute* binding{};
        const void* catalog{}; // the display language's
        PanelRect area;
        bool operator==(const Name&) const = default;
    };
    Name name_key_;
    std::unique_ptr<engine::GeometryData> name_;
    // DW4_TRACE_WEAPON_PREVIEW
    bool trace_{};
    double cost_sum_{}, cost_max_{};
    int cost_count_{};
    std::string traced_;
};

} // namespace dw4::game
