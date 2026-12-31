#pragma once

#include "address_key.hpp"
#include "map_floor.hpp"
#include "map_markers.hpp"
#include "hud_zones.hpp"
#include "map_options.hpp"
#include "rollback_counts.hpp"
#include "dw4/engine/scene_graph.hpp"

#include <unordered_set>

namespace dw4::game {

struct Viewport;

class GlobalMap {
public:
    ~GlobalMap();
    void reset_context() { texture_ = 0; }
    void new_stage();
    float below() const { return below_; }
    void hide() {
        below_ = 0;
        box_ = {};
    }
    // Where it stands in this picture, ImGui units (empty: not drawn).
    const HudBox& box() const { return box_; }
    // The host lets go of the engine's pointers (HostView's drop listener,
    // docs/ROLLBACK_D1.md): the filtered copy of the last picture, its memory
    // too. The floor's picture stays.
    void drop_picture() {
        nodes_.clear();
        release_list(filtered_);
    }
    static void legend(const MapLayer& layer);
    // Filter the recorder's floor and cursors only in the presented copy.
    // The originals keep following their players while this map is on.
    const std::vector<engine::DrawItem>& replace_floor(engine::Engine& engine, const std::vector<engine::DrawItem>& items);
    void draw(engine::Engine& engine, int own_slot, std::span<const online::RemoteSample> remote,
              const MapOptions& options, const Viewport& viewport, int window_height, const std::optional<HudPart>& results, HudPlacement placement);

private:
    void upload(engine::Engine& engine);
    MapMarkers reader_;
    std::vector<MapMarker> markers_;
    std::unordered_set<AddressKey> nodes_; // the recorder's floor and cursors in this picture
    std::vector<engine::DrawItem> filtered_;
    std::vector<std::uint32_t> groups_;
    std::vector<bool> states_;
    MapFloor floor_;
    SerialMark mark_; // the stage load the floor is from
    bool built_ = false;
    unsigned texture_ = 0;
    float below_ = 0;
    HudBox box_;
};

} // namespace dw4::game
