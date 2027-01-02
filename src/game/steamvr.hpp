#pragma once

#include "vr_camera.hpp"
#include "vr_wrist.hpp"
#include "vr_pose.hpp"
#include "vr_avatar.hpp"
#include "vr_controls.hpp"
#include "vr_targets.hpp"
#include "vr_performance.hpp"
#include "vr_device.hpp"
#include "vr_scene.hpp"
#include "vr_haptics.hpp"

#include <memory>
#include <string>

namespace dw4::game {

// Windows launch shortcut, sampled only for interactive starts without arguments.
bool steamvr_start_key();
class GlRenderer;
struct VrLabels;

// One session belongs to one game window. Only pose values survive the frame.
class SteamVr {
    struct Runtime;
    std::unique_ptr<Runtime> runtime_;
    VrCamera camera_;
    VrTracking tracking_;
    VrPose outgoing_;
    std::array<VrHand, 2> hands_{};
    VrControls controls_;
    VrComfort comfort_;
    VrMenuButton menu_;
    std::array<VrWatch, 2> watches_{};
    std::array<VrWrist, 2> wrists_{};
    VrAvatar avatar_;
    VrScene scene_;
    VrHaptics haptics_;
    std::optional<engine::Mat4> laser_;
    VrDevice device_;
    VrResolution resolution_;
    int ceiling_width_ = 0, ceiling_height_ = 0;
    engine::FrameCamera spectator_camera_;
    bool spectator_ok_ = false, shooting_ = false, can_start_ = false, charge_ = false;
    bool aiming_gun_ = false;
    VrTargets targets_;
    engine::FrameCamera center_, stage_;
    float scale_ = 8.f;
    int width_ = 0, height_ = 0;
    double hz_ = 90.;
    bool valid_ = false, centered_ = false, world_ = false, rendered_ = false;
    bool preview_ = false, panel_only_ = false;
    bool first_ = true;
    int preview_stroke_ = 0;
    std::string capture_;
    unsigned long long seq_ = 0;
    void submit();

public:
    SteamVr();
    ~SteamVr();
    bool start(bool smoke);
    bool begin();
    void recenter();
    void toggle_panel() { panel_only_ = !panel_only_; }
    void toggle_view() { first_ = !first_; }
    bool immersive() const { return valid_ && !panel_only_; }
    bool world() const { return world_; }
    bool mirrored() const { return rendered_; }
    const auto& wrists() const { return wrists_; }
    bool first_person() const { return immersive() && first_; }
    const VrPose& outgoing() const { return outgoing_; }
    const std::array<VrHand, 2>& hands() const { return hands_; }
    float heading() const { return first_person() ? camera_.heading(tracking_.head) : 0.f; }
    const engine::Mat4& head() const { return tracking_.head; }
    const VrDevice& device() const { return device_; }
    void combat_events(std::span<const engine::PortEvent> events, int slot) { haptics_.observe(events,slot); }
    HostPadInput read(VrPlace place, double now, VrComfort& cfg, engine::Engine& game, int slot,
                      online::OnlineLobby* lobby, online::Session* session, bool& changed);
    int aim_hand() const {
        const int hand = controls_.shooting_hand();
        return hand >= 0 && hand <= 1 ? hand : comfort_.left_handed ? 0 : 1;
    }
    float attack_heading() const;
    std::optional<float> attack_pitch() const;
    float take_smooth_turn() { return controls_.take_smooth_turn(); }
    bool input_focused() const;
    bool menu_pressed(double now, bool allowed) {
        return menu_.update(hands_, preview_ ? double(seq_) / hz_ : now, allowed);
    }
    float sample(PadSample& pad, bool can_fight, bool advance);
    double refresh() const { return hz_; }
    void rebuild();
    void prepare(engine::Engine& game, int slot, engine::PictureOverrides& picture);
    void collect_weapons(const std::vector<engine::DrawItem>& items, std::vector<HudInsert>& inserts) { avatar_.collect(items, inserts); }
    void release_weapons() { avatar_.clear(); scene_.release_picture(); }
    void drop_picture() { avatar_.drop_picture(); scene_.release_picture(true); }
    void restore(engine::FrameCamera& view) const;
    bool draw(GlRenderer& renderer, const std::vector<engine::DrawItem>& items, const engine::Vec4f& clear,
              int width, int height, VrLabels labels);
    void finish(int width, int height);
    void after_swap();
};

} // namespace dw4::game
