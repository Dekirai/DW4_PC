#pragma once

#include "overhead_labels.hpp"
#include "vr_wrist.hpp"

namespace dw4::game {

class GlobalMap;
struct HudContext;
class VrDevice;
class VrSocial;

// For one stereo picture only. Each eye projects the same player samples
// using its own asymmetric frustum on its own bound render target.
struct VrLabels {
    std::vector<OverheadLabel> tags;
    LabelRule rule;
    int players{};
    int scale_percent = 100;
    bool numbers{};
    ImFont* font{};
    double seconds{};

    struct Vitals {
        int hp, max_hp, mp, max_mp, level;
        std::string next;
    };
    std::optional<Vitals> status;
    const GlobalMap* map = nullptr;
    float map_scale = 1.f;
    VrWrist left{}, right{};
    const VrDevice* device{};
    const VrSocial* social{};
    std::optional<engine::Mat4> laser;

    void move_status(const HudContext& hud, std::vector<engine::DrawItem>& items, bool next_lines);
    void add_preview(const engine::FrameCamera& center);
    void draw(const engine::FrameCamera& eye, int width, int height, const engine::Mat4& eye_to_head, const VrComfort& cfg) const;
};

} // namespace dw4::game
