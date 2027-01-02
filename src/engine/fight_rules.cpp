#include "dw4/engine/fight_rules.hpp"
#include "dw4/engine/gekko_math.hpp"
#include "dw4/sim_math.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace dw4::engine::fight {
namespace {
using ModelRam = ModelCtrlManager::ModelRam;
constexpr float kDegree = std::numbers::pi_v<float> / 180.0f;
} // namespace

int pistol_accuracy(int normal, float distance) {
    // At most a floor, never a penalty to a player with better accuracy.
    // The overlap and invulnerability checks have already happened.
    if (!(distance >= 0 && distance < 30.f) || normal >= 9000) return normal;
    if (distance <= 12.f) return 9000;
    return normal + int((9000 - normal) * (30.f - distance) / 18.f + .5f);
}

int charged_damage(int damage, int kind, int enemy_record) {
    return kind / 10000 == 2 && enemy_record >= 0 ? std::min(99999, damage + (damage + 3) / 4) : damage;
}

int drain_share(int damage, int percent, std::uint8_t& rest) {
    const auto sum = std::int64_t(damage) * percent + rest;
    rest = std::uint8_t(sum % 100);
    return int(sum / 100);
}

float stick_heading(Engine& engine, int slot, const PadStick& stick) {
    const float sx = stick.x, sy = stick.y;
    // 8034C65C..8034C6B8: the desired heading. The inverse of the
    // viewer's view matrix (8012A92C into an identity, its status
    // ignored) turns +Z (8012D434, 804F8B10) into the camera's forward
    // direction; heading = frsp(atan2(fwd.x, fwd.z)) + frsp(atan2(stick
    // x, -stick y)) (double MSL atan2 800A2C74, fadds).
    FrameCamera camera;
    if (auto* cameras = engine.get<CameraManager>()) cameras->frame_camera(engine, camera, slot); // per-slot cameras: the player's own
    Mat4 inverse;
    gekko::invert(camera.view, inverse);
    const Vec3f forward = gekko::rotate({0.0f, 0.0f, 1.0f}, inverse);
    const float camera_yaw = float(gekko::atan2(forward.x, forward.z));
    const float stick_yaw = float(gekko::atan2(sx, -sy));
    const float heading = gekko::adds(camera_yaw, stick_yaw);
    // DW4_TRACE_STICK: the stick and the wanted yaw as float bits, in
    // the format of the Dolphin M log (hook 0x8034C6B8); DW4_TRACE_VIEW
    // adds the view matrix and the forward direction (V, hook 0x8034C690).
    if (static const bool trace = std::getenv("DW4_TRACE_STICK") != nullptr; trace)
        std::printf("[%llu] M %08x %08x %08x\n", static_cast<unsigned long long>(engine.frame()),
                    std::bit_cast<std::uint32_t>(sx), std::bit_cast<std::uint32_t>(sy),
                    std::bit_cast<std::uint32_t>(heading));
    if (static const bool trace = std::getenv("DW4_TRACE_VIEW") != nullptr; trace) {
        std::printf("[%llu] V", static_cast<unsigned long long>(engine.frame()));
        for (int row = 0; row < 4; ++row)
            for (int column = 0; column < 3; ++column)
                std::printf(" %08x", std::bit_cast<std::uint32_t>(camera.view(row, column)));
        for (float v : {forward.x, forward.y, forward.z}) std::printf(" %08x", std::bit_cast<std::uint32_t>(v));
        std::printf("\n");
    }
    return heading;
}

bool steer(Engine& engine, ModelRam& ram, MotionStep& step, float frames) {
    const bool attack = ram.seq_name == "SQ_ATCK1";
    if (!attack && ram.seq_name != "SQ_GUARD" && ram.seq_name != "SQ_GUARD2") return false;
    if (!ram.control_enabled || ram.frozen || ram.ride || !ram.on_ground || frames <= 0.0f) return false;
    if (ram.status && (ram.status->timer[3] || ram.status->timer[8] || ram.status->timer[9])) return false;
    const auto& pad = engine.player_pad(ram.index);
    if (!pad.left_directions.held) return false;
    const float heading = stick_heading(engine, ram.index, pad.left);
    if (attack && (ram.wait_name == "Atck02" || ram.wait_name == "Atck03")) {
        // Express the camera-relative step in the unturned model's axes.
        // This takes the same wall, floor and fall path as a walking step.
        const float local = heading - ram.applied[1];
        const float distance = 0.2f * frames;
        step.translation[0] += distance * sim::sin(local);
        step.translation[2] += distance * sim::cos(local);
        step.translation_updated = true;
        return false;
    }
    // A directed attack is already aligned. Backpedalling must not steer
    // the weapon backwards while the hit or projectile is still pending.
    if (attack && engine.strike_vector(ram.index) != PadStick{}) return false;
    ram.desired[1] = heading;
    ram.turn_rate_y = kDegree;
    return true;
}

bool aim(Mat4& shot, std::string_view model, std::string_view stage,
         const std::vector<std::unique_ptr<ModelRam>>& models, const ModelRam* shooter) {
    const bool gun = model == "x_100gunv01";
    if (!gun && model != "x_200cutter01" && model != "x_200bomb01") return false;
    // The river's targets are objects. A redirected shot may hit the boat.
    if (stage == "stag0103") return false;
    const auto& origin = gun && shooter && shooter->node ? shooter->node->matrix : shot;
    const ModelRam* target = nullptr;
    float nearest = 0, obstacle = 0, yaw = 0, rise = 0;
    bool centred = false;
    for (const auto& other : models) {
        if (!other->generated || !other->node || !other->control_enabled || other->hp <= 0 || other->muteki != 0 ||
            other->seq_name == "SQ_DDMG" || other->seq_name == "SQ_DEAD" || other->seq_name == "SQ_ERAS" ||
            other->seq_name == "SQ_ERAS2" || other->seq_name == "SQ_HIDE" || other->seq_name == "SQ_SILENT")
            continue;
        const bool enemy = other->category == "ENEMY";
        if (!other->hit || !other->hit->player_bullet || other->hit->boxes.empty()) continue;
        if (!enemy && (!other->info_name.starts_with("g_") || other->hit->player_talk)) continue;
        const auto& m = other->node->matrix;
        const float dx = m(3, 0) - shot(3, 0), dz = m(3, 2) - shot(3, 2);
        const float d2 = dx * dx + dz * dz;
        if (d2 > 100.0f * 100.0f) continue;
        const float along = shot(2, 0) * dx + shot(2, 2) * dz;
        const float across = shot(2, 2) * dx - shot(2, 0) * dz;
        if (along <= 0.0f) continue;
        constexpr float cone = 0.176327f; // tan 10 degrees, edges included
        if (!enemy) {
            // Keep the intended line to a chest, switch or breakable wall.
            if (std::abs(across) <= cone * along && (obstacle == 0 || d2 < obstacle)) obstacle = d2;
            continue;
        }
        // Choose from the player's stance. A step sideways during the firing
        // animation can put a close enemy well outside the narrow muzzle cone.
        // Taper the extra width to zero at 80, never turning beyond 35 degrees.
        const float x = m(3, 0) - origin(3, 0), z = m(3, 2) - origin(3, 2);
        const float front = shot(2, 0) * x + shot(2, 2) * z;
        const float side = std::abs(shot(2, 2) * x - shot(2, 0) * z);
        if (front <= 0) continue;
        const bool direct = side <= cone * front;
        if (!direct && (!gun || side > 0.700208f * front || side > cone * front + 0.1f * std::max(0.f, 80.f - front))) continue;
        // Never pull an aimed shot off a target straight ahead for a closer
        // enemy at the side. Within each cone keep distance and slot order.
        if (target && centred && !direct) continue;
        if (target && direct == centred && (d2 > nearest || (d2 == nearest && other->index >= target->index))) continue;

        float height = 0;
        if (gun && !(other->staff_spawned && other->info_name == "e_impdra")) {
            // A gun's contact volume extends five units down from the shot.
            // Aim its middle into the closest vertical span, leaving a flat
            // shot flat whenever that already lies inside the body.
            const float middle = shot(3, 1) - 2.5f;
            bool first = true;
            for (const auto& [lo, hi] : other->hit->boxes) {
                const Vec3f c{(lo.x + hi.x) * .5f, (lo.y + hi.y) * .5f, (lo.z + hi.z) * .5f};
                const float y = transform_point(c, m).y;
                const float half = std::max(0.f, (hi.y - lo.y) * .5f - 1.f);
                const float delta = std::clamp(middle, y - half, y + half) - middle;
                if (first || std::abs(delta) < std::abs(height)) height = delta;
                first = false;
            }
            // Ignore targets requiring a pitch steeper than 30 degrees.
            if (height * height > 0.333334f * d2) continue;
        }
        target = other.get();
        centred = direct;
        nearest = d2;
        yaw = sim::atan2(across, along);
        rise = height;
    }
    // A clear shot at a switch or a chest also beats a closer side target.
    if (!target || (obstacle > 0 && (!centred || obstacle < nearest))) return false;
    yaw = std::clamp(yaw, -35.f * kDegree, 35.f * kDegree);
    const float c = sim::cos(yaw), s = sim::sin(yaw);
    for (int i = 0; i < 3; ++i) {
        const float x = shot(i, 0), z = shot(i, 2);
        shot(i, 0) = c * x + s * z;
        shot(i, 2) = c * z - s * x;
    }
    if (rise != 0) {
        const float current = sim::atan2(shot(2, 1), std::sqrt(shot(2, 0) * shot(2, 0) + shot(2, 2) * shot(2, 2)));
        const float pitch = sim::atan2(rise, std::sqrt(nearest)) - current;
        const float cp = sim::cos(pitch), sp = sim::sin(pitch);
        for (int i = 0; i < 3; ++i) {
            const float up = shot(1, i), forward = shot(2, i);
            shot(1, i) = cp * up - sp * forward;
            shot(2, i) = cp * forward + sp * up;
        }
    }
    return true;
}

int buff_status(int row) {
    if (row >= 65 && row <= 69) return 5;
    if (row >= 75 && row <= 79) return 4;
    if (row >= 80 && row <= 84) return 6;
    return -1;
}

bool buff_due(const ModelRam& player, int status, std::int64_t now) {
    static constexpr std::string_view names[] = {"REFRACT", "SPEEDUP", "POWERUP"};
    if (status < 4 || status > 6) return false;
    if (!player.status || !player.status->timer[std::size_t(status)]) return true;
    if (player.status->start[std::size_t(status)]) return false;
    const auto timer = player.named_timers.find(names[status - 4]);
    return timer != player.named_timers.end() && timer_time(timer->second, now) > timer->second.end / 2;
}

} // namespace dw4::engine::fight
