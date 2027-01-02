// Synthetic controller poses. No game assets or SteamVR runtime required.
#include "vr_avatar.hpp"

#include <iostream>
#include <stdexcept>

namespace {
using namespace dw4::engine;
using namespace dw4::game;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void check_pose(float units, bool left) {
    // Holding Touch level points its raw device axis above the aim ray.
    constexpr float tilt = 39.4f * std::numbers::pi_v<float> / 360.f;
    const auto raw = quaternion_matrix(std::sin(tilt), 0, 0, std::cos(tilt)) * translation(left ? -3.f : 3.f, 7.f, 2.f);
    const auto palm = vr_palm(raw, units, left);
    const auto grip = transform_point({}, palm);
    check(std::abs(grip.x - ((left ? -3.f : 3.f) + (left ? .007f : -.007f) * units)) < .0001f, "Grip offsets mirror");
    check(length(grip - transform_point({}, raw)) < .104f * units, "Grip offset uses physical scale");
    const auto view = translation(-grip.x, -grip.y, -grip.z - .4f * units);
    VrHand hand;
    hand.connected = true;
    check(!vr_hand_visible(hand, palm, view, units), "Lost controller hides even with a previous pose");
    hand.tracked = true;
    check(vr_hand_visible(hand, palm, view, units), "Valid tracking restores the hand");
    check(!vr_hand_visible(hand, palm, view * translation(0, 0, .35f * units), units), "Adjusting headset");
    check(!vr_hand_visible(hand, palm, view * translation(0, 0, -2.f * units), units), "Invalid reach");
    for (int skill = 0; skill < 6; ++skill) {
        for (bool positive : {false, true}) {
            const auto pose = vr_weapon_pose(palm, units, skill, positive, 20.f);
            check(length(transform_point({}, pose) - grip) < .0001f, "Weapon stays at grip");
            const auto axis = [&](Vec3f p) { return normalize(transform_point(p, pose) - grip); };
            const auto x = axis({1, 0, 0}), y = axis({0, 1, 0}), z = axis({0, 0, 1});
            check(dot(cross(x, y), z) > .9999f, "Both hands keep winding");
            const auto ray = skill >= 4 ? x * (positive ? 1.f : -1.f) : z;
            const auto expected = skill >= 4 ? Vec3f{0, 0, -1} : Vec3f{0, .8660254f, -.5f};
            check(length(ray - expected) < .0001f, "Muzzle aims ahead and blade follows grip");
            const auto point = skill >= 4 ? Vec3f{20, 0, 0} : Vec3f{0, 0, 20};
            const float size = length(transform_point(point, pose) - grip) / units;
            check(std::abs(size - (skill == 4 ? .35f : skill == 5 ? .42f : .89f)) < .0001f, "Physical reach cap");
            const auto turn = quaternion_matrix(0, .70710678f, 0, .70710678f) * translation(-12, 8, 24);
            const auto rotated = vr_weapon_pose(vr_palm(raw * turn, units, left), units, skill, positive, 20.f);
            check(length(transform_point(point, rotated) - transform_point(point, pose * turn)) < .0001f,
                  "Controller turn and room motion apply exactly once");
        }
    }
}
} // namespace

int main() {
    try {
        for (float scale : {4.f, 8.f, 16.f})
            for (bool left : {false, true}) check_pose(scale, left);
    } catch (const std::exception& e) {
        std::cerr << "VR avatar: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
