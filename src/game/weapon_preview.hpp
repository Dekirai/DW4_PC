#pragma once

// The weapon shop's preview (a prototype): right of the buy list's prices
// stands a window in the style of the game's own, in it the 3D model of the
// weapon in the row under the cursor, turning slowly, and below it the row's
// icon and name.
//
// Presentation only, like the ghost figures (ghost_figures.hpp): the weapon
// packages (_common/w_*.igb, the ones the engine loads for a player's weapon)
// are read and parsed on a worker thread from a copy of the resources, their
// nodes live in this class's own scene caches, and the draw items go into a
// copy of the presented frame's list. The simulation is only read (the shop's
// row, the text line of its name); nothing enters a snapshot, a fingerprint
// or a replay.
//
// The frame, the font and the colours are the picture's own: the window is
// the shop's title box stretched to the panel (its corners keep their size),
// the name the glyph quads of the row's text line.
#include "dw4/engine/actor.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/scene_graph.hpp"
#include "dw4/resources.hpp"

#include <array>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace dw4::game {

// off: no panel. alone: the weapon by itself, a pair as a pair. held: the
// player's own Digimon stands idle with the weapon in its hands (the weapon
// alone when its form cannot hold that kind).
enum class WeaponPreviewLook { off, alone, held };
// THE switch of a normal run: off until the settings have a row for it.
inline constexpr WeaponPreviewLook kWeaponPreviewLook = WeaponPreviewLook::off;
// The switch; in a test run DW4_WEAPON_PREVIEW=off|alone|held, off without it
// (the reference pictures stay).
WeaponPreviewLook weapon_preview_look(bool test_run);

// The 2D layers' units: x -320..320 and y -240..240 are the 4:3 picture, y up.
struct PanelRect {
    float left{}, bottom{}, right{}, top{};
    float width() const { return right - left; }
    float height() const { return top - bottom; }
};
// The panel beside the shop's windows. `half_width` is half the visible
// picture in those units: 320 in 4:3, more in widescreen (426.7 at 16:9).
PanelRect weapon_panel(float half_width);

// `window` (a game window's mesh in the units above) with its corners kept
// and its middle stretched to `to`.
engine::GeometryData stretch_window(const engine::GeometryData& window, const PanelRect& to);

// A text line's quads (four corners each, in the units above) as at most
// `max_lines` centred lines in `area`, broken at its spaces (`is_space` per
// quad). It shrinks to the area's width when it has to, never grows.
engine::GeometryData wrap_line(const engine::GeometryData& line, const std::vector<bool>& is_space, const PanelRect& area, float line_height,
                               int max_lines);

// A turning body: its largest distance from its own upright axis, half its
// height, and that distance slice by slice from its foot to its top (all 0:
// `radius` everywhere).
struct TurningBody {
    float radius{}, half_height{};
    std::array<float, 16> slices{};
    float radius_at(float height) const; // -half_height..half_height
};
// Where one or two bodies stand in a room so that no turn leaves it or meets
// the other one: a pair side by side, one a step higher (two hammers' heads
// pass each other's handles) or one above the other, whatever shows them
// larger. `at` are their middles in model units around the room's middle,
// `scale` room units per model unit, `lean` the tilt of a single slender one
// (radians), `distance` the camera's (model units).
struct PreviewLayout {
    float scale{}, lean{}, distance{};
    std::array<engine::Vec3f, 2> at{};
};
PreviewLayout layout_bodies(const std::vector<TurningBody>& bodies, float room_width, float room_height);

// The preview's window camera looks down on the model by this angle.
inline constexpr float kPreviewPitch = 0.16f;
inline constexpr float kPreviewTurn = 0.85f; // radians per second

class WeaponPreview {
public:
    // Weapon packages kept while the shop is open (the page has 12 rows; all
    // 74 packages of the disc are 1.8 MB).
    static constexpr std::size_t kMaxWeapons = 24;
    static constexpr double kOpenSeconds = 0.12;

    WeaponPreview();
    ~WeaponPreview();
    WeaponPreview(const WeaponPreview&) = delete;
    WeaponPreview& operator=(const WeaponPreview&) = delete;

    // The frame's list with the panel in, `in` itself when the shop's buy
    // list is not open. `seconds`: the picture's own game time.
    const std::vector<engine::DrawItem>& add(const engine::Engine& engine, const std::vector<engine::DrawItem>& in, double seconds,
                                             float half_width, WeaponPreviewLook look);
    // Documents let go since the last call: the renderer forgets their
    // textures (it knows them by address) before it draws again.
    std::vector<const void*> take_released();

    // What the last picture showed ("" an empty panel or none; tests, traces).
    const std::string& shown() const { return shown_; }
    std::size_t kept() const { return packages_.size(); }

private:
    struct Loaded;  // the worker's result
    struct Package; // a loaded weapon or form with its nodes
    struct Body;    // the parts of a weapon at one hand
    struct Loader;
    Package* package(const std::string& name);
    void drop(const std::string& name);
    void drop_all();
    bool alone_items(Package& weapon, const PanelRect& room, double turn_seconds, double seconds, std::vector<engine::DrawItem>& out);
    // (The Digimon turns about the middle of the room it and the weapon take.)
    bool held_items(const engine::Engine& engine, const engine::ItemDevice& device, int player, Package& weapon, const PanelRect& room,
                    double turn_seconds, double seconds, std::vector<engine::DrawItem>& out, bool& waiting);
    void place(std::vector<engine::DrawItem>& items, const PanelRect& room, float scale, float distance) const;
    void trace(const engine::Engine& engine, double milliseconds);

    std::unique_ptr<Loader> loader_;
    std::map<std::string, std::unique_ptr<Package>, std::less<>> packages_;
    std::uint64_t pass_{};
    std::vector<const void*> released_;
    std::vector<engine::DrawItem> list_;
    std::array<engine::Attribute, 3> lights_;

    // The stock's packages by row (looked up when a row's device changes).
    std::vector<std::uint32_t> row_keys_;
    std::vector<std::string> row_models_;

    double last_seconds_{}, open_{};
    int player_{}, row_ = -1;
    std::optional<engine::ItemDevice> device_;
    std::string shown_, turning_;
    double turn_start_{};
    // The panel's own geometry, kept until what it was made from changes.
    std::unique_ptr<engine::GeometryData> window_, name_, mask_;
    std::array<float, 5> window_key_{}, mask_key_{};
    std::uint64_t name_serial_{};
    float name_key_{};
    // DW4_TRACE_WEAPON_PREVIEW
    bool trace_{};
    double cost_sum_{}, cost_max_{};
    int cost_count_{};
    std::string traced_;
};

} // namespace dw4::game
