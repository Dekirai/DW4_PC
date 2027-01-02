#pragma once

#include "vr_pose.hpp"

namespace dw4::engine {
struct ActorPose;
struct DrawItem;
class Engine;
struct Node;
struct PictureOverrides;
}

namespace dw4::game {

// Remote tracking is presentation only. For a ghost, pass a copy of the
// current animation pose before traversing the body, weapon and shadow.
bool vr_rig_pose(engine::ActorPose& copy, const engine::Mat4& actor_matrix, const VrPose& tracking, int skill);

// The caller keeps storage alive for this picture only. Never write into
// the motion combiner or replace an explicit gesture.
bool vr_rig_player(engine::Engine& game, int slot, const VrPose& tracking,
                   engine::PictureOverrides& picture, engine::ActorPose& storage);

// Call after ExtraFormView has replaced this Kuzuhamon's proxy draws.
// The view can share one source palette across pictures, eyes and shadows.
void vr_rig_extra(const VrPose& tracking, const engine::Node* owner, int skill,
                  std::vector<engine::DrawItem>& items);

} // namespace dw4::game
