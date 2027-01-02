#pragma once

#include "dw4/engine/managers.hpp"

#include <cmath>

namespace dw4::game {

// ModelCtrlManager::fire_hitbox / hit_check. Lobby A sends a talk box
// centred on {0, 4, 7}. Only the centre of each target box is transformed.
inline bool vr_talk_overlap(const engine::Mat4& player, const engine::Mat4& target,
                            const engine::ModelCtrlManager::HitBody& body) {
    if (!body.player_talk) return false;
    const auto talk = engine::transform_point({0, 4, 7}, player);
    for (const auto& [lo, hi] : body.boxes) {
        const auto center = engine::transform_point((lo + hi) * .5f, target);
        const auto half = (hi - lo) * .5f;
        if (std::abs(talk.x - center.x) <= 1.5f + half.x && std::abs(talk.y - center.y) <= 1.5f + half.y &&
            std::abs(talk.z - center.z) <= 1.5f + half.z) return true;
    }
    return false;
}

// ModelCtrlManager::pick_item falls through to a normal attack when the
// item cannot be stored. Check capacity without mutating the real folder.
inline bool vr_pickup_fits(const engine::GameSystem::PlayerSlot& player, int table, int record, bool bank) {
    if (table == 0) {
        for (const auto& disk : player.disks)
            if (disk.record == record) return disk.count < 9;
        return false;
    }
    if (table == 2) return true;
    return table >= 3 && table <= 6 &&
           (player.devices.size() < engine::GameSystem::kFolderDevices ||
            (bank && player.bank_devices.size() < engine::GameSystem::kBankDevices));
}

inline bool vr_can_interact(const engine::Engine& game, int slot) {
    const auto* models = game.get<engine::ModelCtrlManager>();
    const auto* sys = game.get<engine::GameSystem>();
    if (!models || !sys || slot < 0 || slot >= 4) return false;
    const auto* owner = models->player(slot);
    if (!owner || !owner->node || !owner->control_enabled || owner->panel_open || owner->hp <= 0 ||
        (owner->seq_name != "SQ_WAIT" && owner->seq_name != "SQ_WALK")) return false;
    if (game.main_lobby()) {
        for (const auto& other : models->rams()) {
            if (other.get() != owner && other->generated && other->control_enabled && other->node &&
                other->seq_name != "SQ_ERAS" && other->muteki == 0 && other->hit &&
                vr_talk_overlap(owner->node->matrix, other->node->matrix, *other->hit)) return true;
        }
    } else if (models->has_item_label()) {
        for (const auto& drop : models->rams()) {
            if (drop->generated && drop->category == "ITEM" && drop->item_label == slot &&
                vr_pickup_fits(sys->players[std::size_t(slot)], drop->item_table, drop->item_record,
                               (game.play_rules() & engine::play_rule::kBankOverflow) != 0)) return true;
        }
    }
    return false;
}

} // namespace dw4::game
