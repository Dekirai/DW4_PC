#pragma once

namespace dw4::engine { class Engine; }
namespace dw4::game {
struct AchievementProfile;

// Only committed steps update the on-device best times. The board and the
// weekly reward belong to the relay.
bool record_timed_result(const engine::Engine& game, AchievementProfile& profile, bool assisted);
void draw_timed_hud(const engine::Engine& game, int slot, const AchievementProfile& profile);
} // namespace dw4::game
