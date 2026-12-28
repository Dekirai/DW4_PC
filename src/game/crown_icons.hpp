#pragma once

// The crown beside a crowned (rare) enemy: the game's own icon model
// i_rareicon at the enemy's place, a crown on a short red line, one colour
// per rarity (enemy table, RARITY 1..5).
//
// In the original the enemy's GENERATE does it (KIND_ENEMY hook 8034BB48,
// 0x8034BD18..0x8034BD74): it reads RARITY of the record and, when that is not
// 0, posts SETRAREICON <RARITY> to the enemy, 60 fields later. The status
// work's slot 10 then shows the icon (803ACD88 -> 803ACB30: position
// SQ_OPEN0<RARITY>) at the enemy's own position, moves it along every field
// and takes it away at 0 HP. (Its icon stands where the enemy was one step ago,
// as the status work runs before the enemies move; here it stands where the
// enemy is.)
//
// The port draws the same crown, but as presentation only, like the ghost
// figures (ghost_figures.hpp): the icon would be a model of the simulation,
// and every generated model is in Engine::fingerprint, the tick state and a
// snapshot, although nothing in the game ever asks for this one. So the
// simulation is only read here: nothing enters the tick
// state, a snapshot, a fingerprint or a replay, and a crown follows from what
// stands in the stage at this moment, also after a save state, a resync or a
// JOIN in the middle of a fight.
//
// The crowns go into the step's own draw list, before smooth motion takes it:
// they glide with their enemies at any frame rate.
#include "dw4/engine/scene_graph.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace dw4::engine {
class Engine;
}

namespace dw4::game {

class CrownIcons {
public:
    // Adds the crowns to the picture Engine::render has just made with
    // `camera`: beside every living crowned enemy, from 60 fields after this
    // object first saw it.
    void add(engine::Engine& engine, std::vector<engine::DrawItem>& items, const engine::FrameCamera& camera);
    // A stage load: every enemy is a new one.
    void reset();
    // Leave the placements in place for smooth motion, without the copied scene references.
    void drop_picture();
    // Crowns in the last picture.
    int shown() const { return shown_; }

    static constexpr int kDelayFields = 60; // SETRAREICON's delay (0x8034BD6C)

private:
    struct Enemy {
        std::uint32_t life{}; // ModelRam::life, the GENERATE it was seen in
        int record = -1;
        int rarity{};         // 0: no crown
        std::int64_t since{}; // the world time this life was first seen
        bool fallen{};        // was at 0 HP: no crown for the rest of this life
    };
    std::vector<Enemy> enemies_; // by the model's place in ModelCtrlManager::rams()
    std::int64_t last_{};        // the world time of the last picture
    // Each enemy's own placement of the icon model, by the same place, and the
    // picture's own copies of the nodes above the icon models, the scene's root
    // first: they carry the texture, the lights and the fog down. (Never freed
    // or moved: the items of the last pictures point at them, and smooth motion
    // knows a crown by them.)
    std::vector<std::unique_ptr<engine::Node>> crowns_;
    std::vector<std::unique_ptr<engine::Node>> above_;
    std::vector<engine::DrawItem> made_;
    int shown_{};
};

} // namespace dw4::game
