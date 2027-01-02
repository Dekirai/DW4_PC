#pragma once

#include "vr_camera.hpp"
#include "vr_hand.hpp"

#include <SDL3/SDL_filesystem.h>
#include <openvr.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <string>

namespace dw4::game {

// Read the same action set once per compositor frame. The device filter is
// essential: otherwise SteamVR combines matching actions from both hands.
class VrTouchRuntime {
    vr::IVRInput* input_ = nullptr;
    vr::VRActiveActionSet_t set_{};
    std::array<vr::VRInputValueHandle_t, 2> sources_{};
    vr::VRActionHandle_t pose_{}, stick_{}, click_{}, trigger_{}, grip_{}, primary_{}, secondary_{}, menu_{};
    vr::VRActionHandle_t haptic_{};

    bool bind(vr::IVRInput& input, const std::string& path) {
        const auto action = [&](const char* name, vr::VRActionHandle_t& handle) {
            const auto full = std::string("/actions/dw4/in/") + name;
            return input.GetActionHandle(full.c_str(), &handle) == vr::VRInputError_None &&
                   handle != vr::k_ulInvalidActionHandle;
        };
        const bool required =
            input.SetActionManifestPath(path.c_str()) == vr::VRInputError_None &&
            input.GetActionSetHandle("/actions/dw4", &set_.ulActionSet) == vr::VRInputError_None &&
            set_.ulActionSet != vr::k_ulInvalidActionSetHandle &&
            input.GetInputSourceHandle("/user/hand/left", &sources_[0]) == vr::VRInputError_None &&
            input.GetInputSourceHandle("/user/hand/right", &sources_[1]) == vr::VRInputError_None &&
            sources_[0] != vr::k_ulInvalidInputValueHandle && sources_[1] != vr::k_ulInvalidInputValueHandle &&
            sources_[0] != sources_[1] &&
            action("pose", pose_) && action("stick", stick_) && action("click", click_) &&
            action("trigger", trigger_) && action("grip", grip_) && action("primary", primary_) &&
            action("secondary", secondary_);
        // The system menu action is optional in the Touch manifest.
        if (required && !action("menu", menu_)) menu_ = vr::k_ulInvalidActionHandle;
        if (required && input.GetActionHandle("/actions/dw4/out/haptic", &haptic_) != vr::VRInputError_None)
            haptic_ = vr::k_ulInvalidActionHandle;
        return required;
    }

    static float axis(float value, float minimum = 0.f) {
        return std::isfinite(value) ? std::clamp(value, minimum, 1.f) : 0.f;
    }

    static void track(VrHand& hand, const vr::TrackedDevicePose_t& pose) {
        if (!pose.bDeviceIsConnected) return;
        hand.connected = true;
        if (!pose.bPoseIsValid || pose.eTrackingResult != vr::TrackingResult_Running_OK) return;
        const auto m = vr_matrix(pose.mDeviceToAbsoluteTracking.m);
        for (const float v : m.m) if (!std::isfinite(v)) return;
        hand.pose = m;
        hand.tracked = true;
    }

    bool controls(VrHand& hand, vr::VRInputValueHandle_t source) const {
        bool bound = false;
        const auto button = [&](vr::VRActionHandle_t action) {
            vr::InputDigitalActionData_t data{};
            if (input_->GetDigitalActionData(action, &data, sizeof(data), source) != vr::VRInputError_None ||
                !data.bActive) return false;
            bound = true;
            return data.bState;
        };
        const auto analog = [&](vr::VRActionHandle_t action) {
            vr::InputAnalogActionData_t data{};
            if (input_->GetAnalogActionData(action, &data, sizeof(data), source) != vr::VRInputError_None ||
                !data.bActive) return vr::InputAnalogActionData_t{};
            bound = true;
            return data;
        };
        const auto stick = analog(stick_);
        hand.stick_x = axis(stick.x, -1.f);
        hand.stick_y = axis(stick.y, -1.f);
        hand.trigger = axis(analog(trigger_).x);
        hand.grip = axis(analog(grip_).x);
        hand.click = button(click_);
        hand.primary = button(primary_);
        hand.secondary = button(secondary_);
        hand.menu = menu_ != vr::k_ulInvalidActionHandle && button(menu_);
        return bound;
    }

    // SteamVR's legacy_bindings_touch.json assigns X/A to A, Y/B to
    // ApplicationMenu and stick, trigger, grip to axes 0, 1, 2 respectively.
    static void legacy(VrHand& hand, vr::IVRSystem& system, vr::TrackedDeviceIndex_t index) {
        vr::VRControllerState_t state{};
        if (!system.GetControllerState(index, &state, sizeof(state))) return;
        const auto pressed = [&](vr::EVRButtonId button) {
            return (state.ulButtonPressed & vr::ButtonMaskFromId(button)) != 0;
        };
        hand.stick_x = axis(state.rAxis[0].x, -1.f);
        hand.stick_y = axis(state.rAxis[0].y, -1.f);
        hand.trigger = axis(state.rAxis[1].x);
        hand.grip = axis(state.rAxis[2].x);
        hand.click = pressed(vr::k_EButton_Axis0);
        hand.primary = pressed(vr::k_EButton_A);
        hand.secondary = pressed(vr::k_EButton_ApplicationMenu);
    }

public:
    void vibrate(vr::IVRSystem& system, std::size_t hand, float duration, float frequency, float strength) const {
        if (hand >= sources_.size() || !system.IsInputAvailable()) return;
        if (auto* overlay = vr::VROverlay(); overlay && overlay->IsDashboardVisible()) return;
        if (input_) {
            // A disabled or missing output in a user binding stays silent.
            if (haptic_ != vr::k_ulInvalidActionHandle)
                input_->TriggerHapticVibrationAction(haptic_, 0.f, duration, frequency, strength, sources_[hand]);
            return;
        }
        const auto role = hand ? vr::TrackedControllerRole_RightHand : vr::TrackedControllerRole_LeftHand;
        const auto index = system.GetTrackedDeviceIndexForControllerRole(role);
        if (index < vr::k_unMaxTrackedDeviceCount && system.IsTrackedDeviceConnected(index))
            system.TriggerHapticPulse(index, 0, static_cast<unsigned short>(axis(strength) * 3900.f));
    }

    // OpenVR requires the absolute manifest path before PollNextEvent.
    void init(std::string path = {}) {
        if (path.empty()) {
            const auto* base = SDL_GetBasePath();
            if (base && *base) path = std::string(base) + "input\\actions.json";
        }
        auto* input = vr::VRInput();
        input_ = !path.empty() && input && bind(*input, path) ? input : nullptr;
        if (input_) std::cout << "VR: SteamVR Input action set loaded\n";
        else std::cerr << "VR: SteamVR Input action set unavailable. Trying legacy Touch input.\n";
    }

    std::array<VrHand, 2> poll(vr::IVRSystem& system, const vr::TrackedDevicePose_t* poses, bool& focused) const {
        std::array<VrHand, 2> hands{};
        focused = false;
        if (!system.IsInputAvailable()) return hands;
        if (auto* overlay = vr::VROverlay(); overlay && overlay->IsDashboardVisible()) return hands;
        focused = true;
        auto active = set_;
        const auto status = input_ ? input_->UpdateActionState(&active, sizeof(active), 1) : vr::VRInputError_NoData;
        if (status != vr::VRInputError_None && status != vr::VRInputError_NoData) return hands;
        for (std::size_t i = 0; i < hands.size(); ++i) {
            auto& hand = hands[i];
            bool bound = false;
            if (status == vr::VRInputError_None) {
                vr::InputPoseActionData_t data{};
                if (input_->GetPoseActionDataForNextFrame(pose_, vr::TrackingUniverseSeated, &data, sizeof(data),
                                                          sources_[i]) == vr::VRInputError_None && data.bActive)
                    track(hand, data.pose);
                bound = controls(hand, sources_[i]);
            }
            // Only fall back for an entirely unbound hand. Never reactivate
            // individual controls disabled in a custom SteamVR binding.
            if (hand.connected && bound) continue;
            const auto role = i ? vr::TrackedControllerRole_RightHand : vr::TrackedControllerRole_LeftHand;
            const auto index = system.GetTrackedDeviceIndexForControllerRole(role);
            if (!poses || index >= vr::k_unMaxTrackedDeviceCount || !poses[index].bDeviceIsConnected) {
                // Active buttons and sticks remain usable without a pose.
                // Leave tracked false so motion cannot trigger an attack.
                if (bound) hand.connected = true;
                continue;
            }
            if (!hand.connected) track(hand, poses[index]);
            if (!bound) legacy(hand, system, index);
        }
        return hands;
    }
};

} // namespace dw4::game
