#pragma once

// What the port adds to the HUD inside the scene's draw list (the Next LV
// line, the charge bar, the weapon window, an item's needs): each part
// appends its draw items to one list of inserts, and present_scene puts all
// of them into one copy of the list this picture presents. An insert stands
// right after the item of the game's own it belongs to, so windows, talks
// and fades the original draws later still cover it, and a hidden HUD hides
// it too.
//
// Presentation only: a part takes the engine as const, sends no message,
// adds no TEXTCTL line or NUMBERCTRL RAM and never touches the engine's list.
// (Never ActionManager's timer_frames: it writes. timer_time is const.)
#include "local_slots.hpp"

#include "dw4/engine/scene_graph.hpp"

#include <cstddef>
#include <vector>

namespace dw4::engine {
class Engine;
}

namespace dw4::game {

// One item to insert right after the draw item of `anchor`. A part that must
// stand while its part of the HUD is hidden names a place of the list itself
// instead (`anchor` null): before the item with that index, its size: at the end.
struct HudInsert {
    const engine::Node* anchor{};
    engine::DrawItem item;
    std::ptrdiff_t at = -1;
    // The value columns sometimes need a shorter caption. Apply this to
    // the anchor in the presentation list only, once for the whole row.
    float anchor_scale = 1.0f;
    const engine::GeometryData* short_caption{};
};

// What a part reads: the engine after its step, the list this picture
// presents (the anchors' items: placement, layer and fade), the slots that
// play on this machine, and the time: `now` of the host's HUD clock
// (HostView::hud_clock, seconds) and how far the picture stands behind the
// last step (smooth motion, seconds; 0 without).
struct HudContext {
    const engine::Engine& engine;
    const std::vector<engine::DrawItem>& items;
    const LocalSlots& slots;
    double now = 0, behind = 0;
};

// The first item drawn from a node, null when it is not drawn.
inline const engine::DrawItem* drawn_item(const std::vector<engine::DrawItem>& items, const engine::Node* node) {
    if (!node) return nullptr;
    for (const auto& item : items)
        if (item.node == node) return &item;
    return nullptr;
}

// `in` with each insert placed directly after the first item drawn from its
// anchor node (or at its place of the list), in the inserts' order; an insert
// whose anchor or place is not in `in` is left out. `out` is replaced. Returns
// the number placed.
inline std::size_t insert_after_anchors(const std::vector<engine::DrawItem>& in, const std::vector<HudInsert>& inserts,
                                        std::vector<engine::DrawItem>& out) {
    out.clear();
    out.reserve(in.size() + inserts.size());
    std::vector<bool> placed(inserts.size(), false);
    std::size_t count = 0;
    const auto place_at = [&](std::size_t index) {
        for (std::size_t i = 0; i < inserts.size(); ++i) {
            if (inserts[i].anchor || inserts[i].at != std::ptrdiff_t(index)) continue;
            out.push_back(inserts[i].item);
            ++count;
        }
    };
    for (std::size_t index = 0; index < in.size(); ++index) {
        const auto& item = in[index];
        place_at(index);
        out.push_back(item);
        if (!item.node) continue;
        const auto anchor = out.size() - 1;
        for (std::size_t i = 0; i < inserts.size(); ++i) {
            if (placed[i] || inserts[i].anchor != item.node) continue;
            if (inserts[i].short_caption) out[anchor].geometry = inserts[i].short_caption;
            if (inserts[i].anchor_scale != 1.0f)
                out[anchor].model = engine::scaling(inserts[i].anchor_scale, 1, 1) * item.model;
            out.push_back(inserts[i].item);
            placed[i] = true;
            ++count;
        }
    }
    place_at(in.size());
    return count;
}

} // namespace dw4::game
