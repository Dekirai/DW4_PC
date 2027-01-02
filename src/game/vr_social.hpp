#pragma once

#include "vr_hand.hpp"
#include "vr_pose.hpp"

#include <array>
#include <memory>

struct ImDrawList;
namespace dw4::engine { class Engine; }

namespace dw4::game {
namespace online { class Session; }

// One host update, then any number of desktop or eye projections.
class VrSocial {
public:
    VrSocial();
    ~VrSocial();
    void suspend();
    void update(engine::Engine& engine, online::Session* session, const engine::FrameCamera& camera,
                bool voice_chat, bool voice_party, bool allowed, double now,
                const std::array<VrHand,2>* hands = nullptr, const engine::Mat4* head = nullptr,
                const VrPose* pose = nullptr);
    void draw(ImDrawList& list, const engine::FrameCamera& eye, float x, float y, float width,
              float height, float widen = 1.f) const;
private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace dw4::game
