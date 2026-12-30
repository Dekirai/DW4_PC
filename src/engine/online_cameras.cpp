// Seamless online co-op, the camera side (docs/SEAMLESS.md 4): per-slot box
// cameras at membership steps, the leash rule, the picture's camera and the
// picture filter of a multi-member instance. Every path here is inert while
// Engine::online() is all off (the original game).
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <bit>
#include <limits>

namespace dw4::engine {

bool Engine::online_shared() const { return online_.enabled && std::popcount(online_.present) >= 2; }

// (Engine::set_online and the membership steps call these through
// online_rules_changed, online.cpp.)

// SEAMLESS.md 4.1: when the mask changes, the slots that leave it lose their
// box; when an instance goes from the shared camera to per-slot cameras, the
// members present so far take over the shared box state (no cut), every
// other new slot starts with SETBOXCAMERA's first run (a direct cut).
void Engine::apply_online_cameras(const OnlineRules& before) {
    if (before.player_cameras == online_.player_cameras) return;
    if (auto* cameras = get<CameraManager>()) cameras->set_player_cameras(*this, before.player_cameras, online_.player_cameras, before.present);
    union_frame_ = ~0ull; // the next picture runs the union pass with the new mask
}

// SEAMLESS.md 4.6: no leash online. While OnlineRules::leash_off is set the
// players' ring (limit_Circle, a child hit under beChangePosTransform) stays
// off; a stage load brings it back from the stage data, so the step after
// the load (once the HitLand infos are registered) switches it off again.
void Engine::apply_leash_rule() {
    if (!online_.leash_off) return;
    if (auto* hitland = get<HitLandManager>(); hitland && hitland->child_hit("limit_Circle").value_or(false))
        hitland->set_child_hit("limit_Circle", false);
}

// SEAMLESS.md 4.1: the picture follows the local member's camera; while its
// player is defeated (no generated player: the capsule is out) the nearest
// living member's camera, measured from where the defeated member's box
// camera stands. Presentation only: the simulation never reads it.
int Engine::picture_slot() const {
    const int view = view_slot_;
    const auto mask = online_.player_cameras;
    if (!(mask & (1u << view))) return view;
    const auto* models = get<ModelCtrlManager>();
    if (!models) return view;
    if (models->player(view)) return view;
    const auto* cameras = get<CameraManager>();
    const Vec3f* from = cameras ? cameras->player_box_centre(view) : nullptr;
    int best = view;
    float best_d2 = std::numeric_limits<float>::infinity();
    for (int slot = 0; slot < 4; ++slot) {
        if (slot == view || !(mask & (1u << slot))) continue;
        const auto* other = models->player(slot);
        if (!other || !other->node) continue;
        const auto& m = other->node->matrix;
        const float dx = from ? m(3, 0) - from->x : 0.0f, dz = from ? m(3, 2) - from->z : 0.0f;
        const float d2 = dx * dx + dz * dz;
        if (d2 < best_d2) {
            best_d2 = d2;
            best = slot;
        }
    }
    return best;
}

// SEAMLESS.md 4.3 / 5.2: what this machine's picture leaves out in a
// multi-member instance. Every member simulates the same scene; these parts
// are another member's: the item name line of another owner (positioned for
// that owner's camera), another member's exit prompt window and, while an
// exit prompt runs, its half fade and prompt text unless this member sees
// the prompt.
void Engine::picture_hidden_roots(std::vector<const Node*>& out) {
    out.clear();
    // Own windows and scenes (5.3, online_scenes.cpp): the other members'
    // window copies and the layers this member's own window hides, also in a
    // one-member instance.
    if (online_.enabled) scoped_picture_hidden(out);
    if (!online_shared()) return;
    const int picture = picture_slot();
    const int view = view_slot_;
    // Only a private START menu can run alongside another player's quick
    // panel. Keep that panel running and visible on the other screens.
    const auto* windows = get<SubWindowManager>();
    const bool own_status = windows && windows->own_status_open(view);
    if (auto* text = get<TextCtlManager>()) {
        static constexpr const char* kLines[] = {"font00", "font01", "font02", "font03", "font04", "font05", "font06", "font07",
                                                "font08", "font09", "font10", "font11", "font12", "font13", "font14", "font15"};
        for (int line = 0; line < 4; ++line)
            if (line != picture)
                if (const Node* node = text->line_node("ITNAMEFONT", kLines[line])) out.push_back(node);
        if (exit_view_.active && exit_view_.asking != view)
            if (const Node* node = text->line_node("STCHGFONT00", "font00")) out.push_back(node);
        if (own_status) {
            // PanelManager::display uses four rows per player but just one MP line.
            for (int slot = 0; slot < 4; ++slot) {
                if (slot == view) continue;
                if (const Node* node = text->line_node("WZMPFONT", kLines[slot])) out.push_back(node);
                for (int row = 0; row < 4; ++row)
                    for (const char* layer : {"WZSELFONT", "WZXFONT"})
                        if (const Node* node = text->line_node(layer, kLines[4 * slot + row])) out.push_back(node);
            }
        }
    }
    if (auto* models = get<ModelCtrlManager>()) {
        for (int slot = 0; slot < 4; ++slot) {
            if (slot == view) continue;
            for (const char* name : {"i_zzstchgwb", "i_zzstchgwn"})
                if (const auto* ram = models->find(name, slot); ram && ram->node) out.push_back(ram->node);
            if (own_status)
                for (const char* name : {"i_wzslbase00", "i_wzslcursel"})
                    if (const auto* ram = models->find(name, slot); ram && ram->node) out.push_back(ram->node);
        }
        if (exit_view_.active && !(exit_view_.sees_fade & (1u << view)))
            if (const auto* ram = models->find("i_fadewn01", 0); ram && ram->node) out.push_back(ram->node);
    }
}

// The floor map with per-slot cameras (round fix-map's review,
// docs/ROUND_FIX_MAP_NOTES.md section 8). The original's map class
// (beNDMWMdlMapBase) centres a dungeon floor's map (j_map<floor>) on all
// players, and its frame shows only a small part of the floor around that
// centre: the leash keeps the players near each other, so every cursor stays
// in it. Online the leash is off and every member follows his own camera, so
// two members a few hundred units apart saw neither marker, their own
// included. This machine's picture centres every floor map it draws (the
// instance's and its own member's copy) on its picture slot's player, whose
// camera it shows: the map and every cursor on it move by the same offset,
// so that player's cursor stands in the frame's middle and the others at
// their places around it. The simulation keeps the original's centre.
//
// The offset is taken from that player's own open cursor on the map: the
// two map classes update before the players move (update ranks 6 and 7, the
// players 8), so the map and its cursors stand on the places the step began
// with, while the player's node already holds the step's end. Moving the
// cursor's translation to the frame's middle puts the map at -(the place the
// step began with), the original's timing, and the own marker exactly in the
// middle, also while the player walks or is set elsewhere (a respawn, PLAYER
// MOVETRANS: the map follows one step later, as the original's does). Only
// while that cursor is not open (the step a script generates the map, before
// the class update opens its cursors) the player's present place stands in.
void Engine::picture_map_shifts(std::vector<std::pair<const Node*, Vec3f>>& out) const {
    out.clear();
    if (!online_.enabled || !online_.player_cameras) return;
    const auto* models = get<ModelCtrlManager>();
    const auto* own = models ? models->player(picture_slot()) : nullptr;
    if (!own || !own->node) return;
    for (const auto& map : models->rams()) {
        if (!map->generated || !map->node || map->info.str(7) != "KIND_MAPBASE") continue;
        const int owner = own_copy_slot(map->info_name);
        if (owner >= 0 && owner != view_slot_) continue; // (another member's own map: not in this picture)
        // The map stands at -(the players' centre); in this picture at
        // -(the slot's player), its cursor at (0, 0).
        Vec3f by{-own->node->matrix(3, 0) - map->node->matrix(3, 0), 0.0f, -own->node->matrix(3, 2) - map->node->matrix(3, 2)};
        for (const auto& cursor : models->rams())
            if (cursor->generated && cursor->node && cursor->index == own->index && cursor->seq_name.starts_with("SQ_OPEN") &&
                cursor->info.str(7) == "KIND_MAPCURSOR" && own_copy_slot(cursor->info_name) == owner) {
                by = {-cursor->node->matrix(3, 0), 0.0f, -cursor->node->matrix(3, 2)};
                break;
            }
        if (by.x == 0.0f && by.z == 0.0f) continue;
        out.emplace_back(map->node, by);
        for (const auto& cursor : models->rams())
            if (cursor->generated && cursor->node && cursor->info.str(7) == "KIND_MAPCURSOR" && own_copy_slot(cursor->info_name) == owner)
                out.emplace_back(cursor->node, by);
    }
}

} // namespace dw4::engine
