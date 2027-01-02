#pragma once

#include "vr_comfort.hpp"
#include "vr_hand.hpp"

#include <array>
#include <memory>
#include <vector>

struct ImFont;
namespace dw4::engine {
class Engine;
struct PictureOverrides;
}

namespace dw4::game {
struct VrCut;

// State shared by the two eyes of one display frame. The simulated scene
// and all its transforms stay unchanged, even for the local reflection.
class VrScene {
    struct State;
    std::unique_ptr<State> state_;
public:
    VrScene();
    ~VrScene();
    void release_picture(bool drop_storage = false);
    void inspect(bool active, int slot);
    bool tracked_body() const;
    const VrCut* cut() const;
    void prepare(engine::Engine& game, int slot, engine::PictureOverrides& picture,
                 const std::array<VrHand,2>& hands, float units, bool first, const VrComfort& cfg, double now,
                 bool preview_mirror = false);
    const std::vector<engine::DrawItem>& compose(const std::vector<engine::DrawItem>& raw);
    void overlay(const engine::FrameCamera& eye, int width, int height, const engine::Mat4& eye_to_head, ImFont* font) const;
};
} // namespace dw4::game
